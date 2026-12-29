// A constrained call to a slot inherited from ValueType boxes a copy. Keep it
// rooted through Object.GetType and the complete nested managed graph.
Value nullable_boxed(const LinkedNullable& graph, const Method& caller, const Instruction& ins,
                     uint32_t source, const std::vector<Value>& args, Location site) {
    if (frames_.size() >= depth_) site.error(7, "nullable boxed call depth");
    const auto& query = *graph.inherited();
    const Value box{values_.box(source), Kind::BoxedStruct};
    CallbackFrame roots(callbacks_, box, args);
    const auto type = values_.type(box.bits);
    const auto hash = query.entry() == LinkedTypeQuery::Entry::ValueHash;
    const auto bitwise = hash || query.entry() == LinkedTypeQuery::Entry::ValueEquals;
    LinkedTypeQuery::Comparison comparison;
    if (bitwise) {
        const auto other = hash ? Value{0, Kind::Null} : args.at(0);
        comparison.type = type;
        if (other.kind == Kind::BoxedStruct) {
            comparison.other = values_.type(other.bits);
        } else if (other.kind == Kind::String || other.kind == Kind::Null) {
            comparison.other = other.bits ? static_cast<uint32_t>(Kind::String) : 0;
        } else if (other.kind == Kind::Object) {
            const auto tag = other.bits ? storage_.type(other.bits) : 0;
            if (other.bits && !is_boxed_kind_tag(tag) && !plan_.classes.count(tag))
                site.error(5, "unavailable nullable equality argument type");
            comparison.other = is_boxed_kind_tag(tag) ? boxed_type_handle(static_cast<uint32_t>(boxed_kind(tag))) : tag;
        } else site.error(5, "unsupported nullable equality argument");
        const auto& fields = graph.comparison_fields();
        comparison.size = values_.size_of(type);
        if (fields.empty() || fields.back().offset + fields.back().size != comparison.size ||
            (comparison.other == type && other.kind != Kind::BoxedStruct))
            site.error(3, "inconsistent nullable bitwise layout");
        comparison.checked = comparable_types_.count(type) != 0;
        comparison.read = [&, other](uint32_t index, uint32_t offset) -> uint8_t {
            if ((hash ? index != 0 : index > 1 || comparison.other != type) || offset >= comparison.size)
                site.error(3, "invalid byte comparison offset");
            const auto after = std::upper_bound(fields.begin(), fields.end(), offset,
                [](uint32_t byte, const ValueMember& field) { return byte < field.offset; });
            if (after == fields.begin()) site.error(3, "missing comparison field");
            const auto& field = *(after - 1);
            if (offset - field.offset >= field.size) site.error(3, "inconsistent comparison field");
            const auto data = values_.read_bits(index ? other.bits : box.bits, field.token);
            return static_cast<uint8_t>(data >> (8 * (offset - field.offset)));
        };
    }
    interp::Options options;
    options.budget = remaining_;
    options.max_depth = depth_ - static_cast<uint32_t>(frames_.size());
    if (!type_runtime_) type_runtime_ = std::make_unique<LinkedTypeQuery::Runtime>();
    LinkedTypeQuery::Trace* events = nullptr;
#ifdef NOVACLR_BCL_AUDIT
    LinkedTypeQuery::Trace captured;
    events = &captured;
    const auto* sha = query.image().sha256.data();
    const auto event = [&](const char* action) {
        const auto& target = query.target();
        priority_linked(sha, caller.token, ins.il, ins.operand, sha, target.token,
                        target.type.c_str(), target.name.c_str(), action);
    };
    event("enter");
#endif
    const auto previous = nullable_displays_.find(type);
    const auto* cached = bitwise || previous == nullable_displays_.end() ? nullptr : &strings_.text(previous->second);
    const auto result = query.boxed(plan_, *type_runtime_, type, bitwise ? &comparison : nullptr,
                                    cached, options, events);
    const auto& outcome = result.execution;
    remaining_ -= outcome.steps;
#ifdef NOVACLR_BCL_AUDIT
    for (const auto& edge : captured)
        priority_linked(sha, edge.caller->token, edge.site->il, edge.site->op == 0x7a ? 0u : edge.site->operand,
                        sha, edge.callee->token, edge.callee->type.c_str(), edge.callee->name.c_str(), edge.kind);
    event(outcome.status ? "unwind" : "return");
#endif
    if (outcome.status)
        throw ir::Error{outcome.status, outcome.method->token, outcome.il_offset, outcome.reason,
                        outcome.image, &query.image(), caller.token, ins.il};
    if (bitwise) {
        if (comparison.checked) comparable_types_.insert(type);
        return Value::number(interp::signed_bits(result.value));
    }
    if (cached) return {previous->second, Kind::String};
    const auto id = strings_.create(result.message);
    nullable_displays_.emplace(type, id);
    return {id, Kind::String};
}

// Constrained Object.Equals / Object.GetHashCode on Nullable<LocalEnum>
// executes CoreLib System.Nullable<T> and then System.Enum IL directly.
Value nullable_enum_dispatch(const LinkedNullable& graph, [[maybe_unused]] const Method& caller,
                             [[maybe_unused]] const Instruction& ins, uint64_t payload_bits,
                             const std::vector<Value>& args, Location site) {
    if (frames_.size() >= depth_) site.error(7, "nullable enum call depth");
    const auto& op = *graph.equality_operation();
    const bool equals = args.size() == 1;
    uint32_t other_handle = 0;
    uint64_t other_bits = 0;
    if (equals) {
        const auto other = args.at(0);
        if (other.bits) {
            if (other.kind == Kind::Object) {
                const auto found = boxed_enums_.find(other.bits);
                if (found != boxed_enums_.end()) {
                    other_handle = found->second | 0x80000000u;
                    if (found->second == graph.call().owner.token) {
                        const auto kind = enum_box_storage(plan_, graph.call().owner);
                        if (kind == Kind::Void || !storage_.boxed(other.bits, kind))
                            site.error(3, "inconsistent boxed enum equality argument");
                        other_bits = boxable(kind) ? static_cast<uint32_t>(storage_.unbox(other.bits, kind))
                                                   : storage_.unbox_i64(other.bits, kind);
                    }
                } else {
                    const auto tag = storage_.type(other.bits) & 0x7fffffffu;
                    other_handle = tag ? tag : 1u;
                }
            } else {
                const auto tag = (other.kind == Kind::BoxedStruct ? values_.type(other.bits)
                                                                  : static_cast<uint32_t>(other.kind)) & 0x7fffffffu;
                other_handle = tag ? tag : 1u;
            }
        }
    }
    LinkedTimeDefault::Trace* events = nullptr;
#ifdef NOVACLR_BCL_AUDIT
    LinkedTimeDefault::Trace captured;
    events = &captured;
    const auto* sha = op.image().sha256.data();
    const auto& slot_method = op.enum_slot();
    const auto event = [&](const char* action) {
        priority_linked(sha, caller.token, ins.il, ins.operand, sha, slot_method.token,
                        slot_method.type.c_str(), slot_method.name.c_str(), action);
    };
    event("enter");
#endif
    uint32_t answer = 0;
    try {
        const auto max_depth = depth_ - static_cast<uint32_t>(frames_.size());
        answer = equals
            ? op.enum_equals(plan_, payload_bits, other_handle, other_bits, remaining_, max_depth, events)
            : op.enum_hash(plan_, payload_bits, remaining_, max_depth, events);
    } catch (const metadata::ParseError& error) {
#ifdef NOVACLR_BCL_AUDIT
        event("unwind");
#endif
        site.error(error.status, error.reason);
    }
#ifdef NOVACLR_BCL_AUDIT
    for (const auto& edge : captured)
        priority_linked(sha, edge.caller->token, edge.site->il, edge.site->operand,
                        sha, edge.callee->token, edge.callee->type.c_str(), edge.callee->name.c_str(), edge.kind);
    event("return");
#endif
    return Value::number(interp::signed_bits(answer));
}

// Execute CoreLib System.Nullable::Equals<E> IL, invoking Nullable<E>::get_HasValue,
// EqualityComparer<E>::get_Default (cached in static scope) and EnumEqualityComparer<E>::Equals.
void nullable_static_equality(Frame& frame, const Instruction& entry, Location site, const Call& bound,
                              const LinkedNullable& graph, const std::vector<Value>& args) {
    using Edge = LinkedNullable::Edge;
    if (entry.op != 0x28 || entry.constraint || bound.signature.instance || args.size() != 2 ||
        !graph.equality_default() || !graph.equality_operation() ||
        bound.owner.kind != Kind::NullableNumeric || bound.id < 4 || bound.id > 11)
        site.error(3, "invalid static nullable equality site");
    const auto payload_kind = bound.id >= 10 ? Kind::I64 : Kind::I32;
    std::array<bool, 2> present{};
    std::array<uint64_t, 2> payloads{};
    for (size_t i = 0; i < 2; ++i) {
        const auto bits = optional_bits(args[i], true, site);
        present[i] = bits.has_value();
        payloads[i] = bits.value_or(0);
    }
    const auto& image = graph.core().image;
    const auto* getter = graph.equality_default();
    const auto* comparer_op = graph.equality_operation();
    const auto identity = getter->type().token + 1u;

    const auto run_has_value = [&](size_t index) -> Value {
        if (frames_.size() + 1 >= depth_) site.error(7, "nullable equality call depth");
        const auto& body = graph.body(1);
        const auto& fn = body.fn;
        std::array<Value, 2> stack{};
        size_t n = 0;
        const auto push = [&](Value item) { stack.at(n++) = item; };
        const auto pop = [&]() { return stack.at(--n); };
        for (size_t pc = 0; pc < fn.code.size();) {
            const auto edge = body.edges[pc];
            const auto& ins = fn.code[pc++];
            if (!remaining_) throw ir::Error{7, fn.method->token, ins.il, "instruction limit", &image};
            --remaining_;
            switch (ins.op) {
            case 0: break;
            case 0x02: push({static_cast<uint32_t>(index), Kind::NullableNumericAddress}); break;
            case 0x7b:
                if (edge != Edge::Present || pop().kind != Kind::NullableNumericAddress)
                    site.error(3, "invalid nullable equality field read");
                push(Value::number(present[index] ? 1 : 0));
                break;
            case 0x2a: return pop();
            default: site.error(3, "invalid nullable equality helper instruction");
            }
        }
        site.error(3, "nullable equality helper fallthrough");
    };

    const auto run_body = [&]() -> Value {
        if (frames_.size() >= depth_) site.error(7, "nullable equality call depth");
        const auto& body = graph.body(0);
        const auto& fn = body.fn;
        std::array<Value, 3> stack{};
        size_t n = 0;
        const auto push = [&](Value item) { stack.at(n++) = item; };
        const auto pop = [&]() { return stack.at(--n); };
        for (size_t pc = 0; pc < fn.code.size();) {
            const auto edge = body.edges[pc];
            const auto& ins = fn.code[pc++];
            if (!remaining_) throw ir::Error{7, fn.method->token, ins.il, "instruction limit", &image};
            --remaining_;
            switch (ins.op) {
            case 0: break;
            case 0x02: case 0x03:
                push({ins.operand, Kind::NullableNumeric});
                break;
            case 0x0f: case 0xfe0a:
                push({ins.operand, Kind::NullableNumericAddress});
                break;
            case 0x16: case 0x17:
                push(Value::number(ins.op - 0x16));
                break;
            case 0x7b: {
                const auto receiver = pop();
                if (edge != Edge::Payload || receiver.kind != Kind::NullableNumeric || receiver.bits >= 2)
                    site.error(3, "invalid nullable equality payload read");
                push(Value::from({payload_kind, payloads[receiver.bits]}));
                break;
            }
            case 0x28: {
                if (edge == Edge::Present) {
                    const auto receiver = pop();
                    if (receiver.kind != Kind::NullableNumericAddress || receiver.bits >= 2)
                        site.error(3, "invalid nullable equality address");
#ifdef NOVACLR_BCL_AUDIT
                    const auto& callee = *graph.body(1).fn.method;
                    const auto* sha = image.sha256.data();
                    const auto event = [&](const char* action) {
                        priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, callee.token,
                                        callee.type.c_str(), callee.name.c_str(), action);
                    };
                    event("enter");
                    try {
#endif
                        push(run_has_value(receiver.bits));
#ifdef NOVACLR_BCL_AUDIT
                    } catch (...) {
                        event("unwind");
                        throw;
                    }
                    event("return");
#endif
                    break;
                }
                if (edge != Edge::DefaultComparer) site.error(3, "invalid nullable equality call");
                if (!state_.arrays) site.error(3, "missing comparer static scope");
                auto& stored = state_.arrays->field(getter->field_image(), getter->field_key());
                if (stored.id && (stored.kind != Kind::IntComparer || stored.id != identity))
                    site.error(3, "inconsistent comparer static reference");
                LinkedTimeDefault::Trace* events = nullptr;
#ifdef NOVACLR_BCL_AUDIT
                LinkedTimeDefault::Trace captured;
                events = &captured;
                const auto* sha = image.sha256.data();
                const auto& callee = getter->getter();
                const auto event = [&](const char* action) {
                    priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, callee.token,
                                    callee.type.c_str(), callee.name.c_str(), action);
                };
                event("enter");
#endif
                try {
                    const auto max_depth = depth_ - static_cast<uint32_t>(frames_.size());
                    getter->invoke(plan_, stored.id != 0, remaining_, max_depth, events);
                    stored.kind = Kind::IntComparer;
                    stored.id = identity;
                } catch (const metadata::ParseError& error) {
#ifdef NOVACLR_BCL_AUDIT
                    event("unwind");
#endif
                    site.error(error.status, error.reason);
                }
#ifdef NOVACLR_BCL_AUDIT
                for (const auto& item : captured)
                    priority_linked(sha, item.caller->token, item.site->il, item.site->operand,
                                    sha, item.callee->token, item.callee->type.c_str(),
                                    item.callee->name.c_str(), item.kind);
                event("return");
#endif
                push({stored.id, stored.kind});
                break;
            }
            case 0x6f: {
                if (edge != Edge::Compare) site.error(3, "invalid nullable equality compare");
                const auto right = pop();
                const auto left = pop();
                const auto receiver = pop();
                if (receiver.kind != Kind::IntComparer || receiver.bits != identity ||
                    left.kind != payload_kind || right.kind != payload_kind)
                    site.error(3, "invalid nullable equality compare operands");
                LinkedTimeDefault::Trace* events = nullptr;
#ifdef NOVACLR_BCL_AUDIT
                LinkedTimeDefault::Trace captured;
                events = &captured;
                const auto* sha = image.sha256.data();
                const auto& callee = comparer_op->getter();
                const auto event = [&](const char* action) {
                    priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, callee.token,
                                    callee.type.c_str(), callee.name.c_str(), action);
                };
                event("enter");
#endif
                uint32_t answer = 0;
                try {
                    const auto max_depth = depth_ - static_cast<uint32_t>(frames_.size());
                    answer = comparer_op->apply_scalar(plan_, {left.numeric().bits, right.numeric().bits},
                                                       remaining_, max_depth, events);
                } catch (const metadata::ParseError& error) {
#ifdef NOVACLR_BCL_AUDIT
                    event("unwind");
#endif
                    site.error(error.status, error.reason);
                }
#ifdef NOVACLR_BCL_AUDIT
                for (const auto& item : captured)
                    priority_linked(sha, item.caller->token, item.site->il, item.site->operand,
                                    sha, item.callee->token, item.callee->type.c_str(),
                                    item.callee->name.c_str(), item.kind);
                event("return");
#endif
                push(Value::number(interp::signed_bits(answer)));
                break;
            }
            case 0x2c: case 0x2d: case 0x39: case 0x3a:
                if ((pop().bits != 0) == (ins.op == 0x2d || ins.op == 0x3a)) pc = ins.target;
                break;
            case 0x2a:
                return pop();
            default: site.error(3, "invalid nullable equality instruction");
            }
        }
        site.error(3, "nullable equality fallthrough");
    };

#ifdef NOVACLR_BCL_AUDIT
    auto call = entry;
    call.operand = bound.method;
    const auto event = [&](const char* action) {
        linked_event(frame, call, image, *graph.body(0).fn.method, action);
    };
    event("enter");
    try {
#endif
        frame.stack.push_back(run_body());
#ifdef NOVACLR_BCL_AUDIT
    } catch (...) {
        event("unwind");
        throw;
    }
    event("return");
#endif
}

// Retain the receiver and argument roots across the constrained dispatch.
void nullable_call(Frame& frame, const Instruction& entry, Location site, const Call& bound,
                   Value receiver, const std::vector<Value>& args) {
    using Edge = LinkedNullable::Edge;
    const auto* graph = plan_.dependencies
        ? plan_.dependencies->nullable(*plan_.image, bound.method, *frame.function, entry.constraint) : nullptr;
    if (graph && graph->matches(bound) && graph->equality_default()) {
        nullable_static_equality(frame, entry, site, bound, *graph, args);
        return;
    }
    const bool create = entry.op == 0x73;
    const auto address = address_kind(bound.owner.kind);
    const bool scalar = nullable_integer_array(bound.owner) != Type{};
    // Enum optionals use the two-word carrier even when T has an I4 stack
    // representation. Their exact storage tag belongs to the checked call.
    const bool wide = bound.owner.kind == Kind::NullableNumeric;
    const auto payload = wide && (!bound.id || bound.id >= 10) ? Kind::I64 : Kind::I32;
    if (!graph || !graph->matches(bound) || (create && !graph->constructor()) ||
        (entry.constraint != 0) != graph->dispatch() ||
        (!create && (entry.op != (entry.constraint ? 0x6fu : 0x28u) ||
                     receiver.kind != address)) ||
        args.size() != bound.signature.parameters.size()) site.error(3, "invalid linked nullable site");

    CallbackFrame operation(callbacks_, receiver, args);
    const auto type = bound.owner.token;
    const auto& image = graph->core().image;
    if (!graph->dispatch() && !args.empty() &&
        (scalar ? args.front().kind != payload :
                  args.front().kind != Kind::Struct || values_.type(args.front().bits) != type))
        site.error(3, "invalid nullable argument layout");
    Value value{0, bound.owner.kind};
    bool present = false;
    if (!graph->constructor()) {
        value = scalar ? read(receiver, site) : slot(receiver, site);
        if (scalar) {
            // Presence is separate from both payload words, even for zero.
            const auto bits = optional_bits(value, wide, site);
            present = bits.has_value();
            value = Value::from({payload, bits.value_or(0)});
        } else {
            if (value.kind != Kind::NullableStruct || (value.bits && values_.type(value.bits) != type))
                site.error(3, "invalid nullable receiver layout");
            present = value.bits != 0;
        }
    }

    const auto run = [&](auto&& self, size_t depth) -> Value {
        if (frames_.size() + depth >= depth_) site.error(7, "nullable call depth");
        const auto& body = graph->body(depth);
        const auto& fn = body.fn;
        std::array<Value, 2> stack{};
        size_t n = 0;
        const auto push = [&](Value item) { stack.at(n++) = item; };
        const auto pop = [&]() { return stack.at(--n); };
        for (size_t pc = 0; pc < fn.code.size();) {
            const auto edge = body.edges[pc];
            const auto& ins = fn.code[pc++];
            if (!remaining_) throw ir::Error{7, fn.method->token, ins.il, "instruction limit", &image};
            --remaining_;
            switch (ins.op) {
            case 0: break;
            case 0x02: case 0x03: case 0x0e: case 0xfe09:
                if (ins.operand) {
                    auto item = load(args.at(0));
                    if (bound.id && !graph->dispatch()) narrow_closed(item, static_cast<uint8_t>(bound.id), site);
                    push(item);
                } else push({0, address});
                break;
            case 0x14:
                push({0, Kind::Null});
                break;
            case 0xfe01: {
                const auto right = pop();
                push(Value::number(pop().bits == right.bits));
                break;
            }
            case 0x16: case 0x17:
                push(Value::number(ins.op - 0x16));
                break;
            case 0x7b:
                if (pop().kind != address) site.error(3, "invalid nullable field read");
                if (edge == Edge::Present) push(Value::number(present ? 1 : 0));
                else if (scalar) push(value);
                else push({value.bits ? values_.clone(value.bits) : values_.create(type), Kind::Struct});
                break;
            case 0x7c:
                if (edge != Edge::Payload || pop().kind != address)
                    site.error(3, "invalid nullable payload address");
                if (scalar) push(value);
                else push({value.bits ? value.bits : values_.create(type), Kind::StructAddress});
                break;
            case 0x7d: {
                const auto item = pop();
                if (pop().kind != address) site.error(3, "invalid nullable field write");
                if (edge == Edge::Present) present = item.bits != 0;
                else if (scalar) value = item;
                else value.bits = item.bits;
                break;
            }
            case 0x2c: case 0x2d: case 0x39: case 0x3a:
                if ((pop().bits != 0) == (ins.op == 0x2d || ins.op == 0x3a)) pc = ins.target;
                break;
            case 0x72:
                push({strings_.create(graph->key()), Kind::String});
                break;
            case 0x6f: {
                if (edge != Edge::Override || depth != 0 || !graph->dispatch())
                    site.error(3, "invalid nullable dispatch");
                std::vector<Value> input(1 + args.size());
                if (input.size() == 2) input.back() = pop();
                input.front() = pop();
                // ldflda aliases the actual payload. Reserve the intervening
                // CoreLib frame for all nested calls, including on unwind.
                struct Restore {
                    uint32_t& depth;
                    ~Restore() { ++depth; }
                } restore{depth_};
                --depth_;
                auto callsite = ins;
                callsite.il += 6; // The constrained. prefix precedes callvirt.
                if (graph->equality_operation()) {
                    if (!scalar || input.front().kind != payload)
                        site.error(3, "invalid nullable enum receiver");
                    push(nullable_enum_dispatch(*graph, *fn.method, callsite,
                                                input.front().numeric().bits, args, site));
                    break;
                }
                if (input.front().kind != Kind::StructAddress || values_.type(input.front().bits) != type)
                    site.error(3, "invalid nullable override receiver");
                if (graph->inherited()) {
                    push(nullable_boxed(*graph, *fn.method, callsite, input.front().bits, args, site));
                    break;
                }
                const SequenceServiceSite origin{&image, fn.method, &callsite};
                const auto key = bound.specialization ? bound.specialization : graph->callback();
                const auto& callback = plan_.methods.at(key);
                if (callback.origin || callback.method->token != graph->callback())
                    site.error(3, "incorrect nullable callback definition");
                const auto result = sequence_callback(key, std::move(input), site, &origin);
                if (result.kind != bound.signature.result.kind &&
                    !(result.kind == Kind::Null && bound.signature.result.kind == Kind::String))
                    site.error(3, "invalid nullable override result");
                push(result);
                break;
            }
            case 0x28: {
                if (edge == Edge::Resource) {
                    push({linked_resource_id(graph->core(), image, pop().bits, site), Kind::String});
                    break;
                }
#ifdef NOVACLR_BCL_AUDIT
                {
                    const auto& callee = *graph->body(depth + 1).fn.method;
                    const auto event = [&](const char* action) {
                        const auto* sha = image.sha256.data();
                        priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, callee.token,
                                        callee.type.c_str(), callee.name.c_str(), action);
                    };
                    event("enter");
                    try {
#endif
                        const auto result = self(self, depth + 1);
                        if (result.kind != Kind::Void) push(result);
#ifdef NOVACLR_BCL_AUDIT
                    } catch (...) {
                        event("unwind");
                        throw;
                    }
                    event("return");
                }
#endif
                break;
            }
            case 0x73: {
                const auto message = pop();
                const auto id = exception_id("System.InvalidOperationException", site);
                auto& error = exception_types_.at(id - 1);
                error.arity = 1;
                error.original = message.bits;
                error.message = exception_text(strings_, error.reason, message.bits, 0);
                push({id, Kind::Exception});
                break;
            }
            case 0x7a: {
                const auto id = pop().bits;
                ir::Error failure{6, fn.method->token, ins.il, exception_types_.at(id - 1).reason, &image};
                failure.caller_image = plan_.image;
                failure.caller_token = frame.function->method->token;
                failure.caller_il = entry.il;
                throw Raised{failure, id};
            }
            case 0x2a:
                return n ? pop() : Value{0, Kind::Void};
            default: site.error(3, "invalid nullable instruction");
            }
        }
        site.error(3, "nullable fallthrough");
    };

#ifdef NOVACLR_BCL_AUDIT
    auto call = entry;
    call.operand = bound.method;
    if (entry.constraint) call.il += 6;
    const auto event = [&](const char* action) {
        linked_event(frame, call, image, *graph->body(0).fn.method, action);
    };
    event("enter");
    try {
#endif
        const auto result = run(run, 0);
        if (graph->constructor()) {
            if (scalar) {
                if (!present) value = Value{0, bound.owner.kind};
                else value = wide ? present_numeric(value) : optional_number(value);
            }
            else if (!present) value.bits = 0;
            if (create) frame.stack.push_back(value);
            else write(receiver, value, site);
        } else {
            frame.stack.push_back(result);
        }
#ifdef NOVACLR_BCL_AUDIT
    } catch (...) {
        event("unwind");
        throw;
    }
    event("return");
#endif
}
