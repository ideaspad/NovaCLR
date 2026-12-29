    // Helpers for original generic iterator bodies in the sequence interpreter.
    // Object id 1 refers to the reusable iterator. Clone may allocate one
    // more iterator, private to this particular enumeration. Id 3 is
    // the upstream iterator used by the filter or projection. The
    // borrowed fields may be read only while constructing a fused result.
    SequenceProjection::Fields& fields(SequenceFrame& f, uint64_t id) {
        if (id == 3 && input.upstream) return input.upstream->initial;
        f.require(projection && (id == 1 || id == 2));
        return id == 1 ? projection->initial : clone;
    }

    bool bound_list() const noexcept {
        if (graph.value_cursor) return input.source == SpanSource::List;
        return input.list.identity && (projection ? projection->list_id == input.list.identity
                                                 : (graph.direct.caller || graph.indexes) && input.source == SpanSource::List);
    }

    // The interface call boxes the enumerator initialized by List.GetEnumerator.
    // It is owned by this Run so callbacks and nested counts cannot overwrite it.
    bool list_interface(SequenceFrame& f, const Instruction& ins, Operation op, uint32_t depth) {
        const bool open = op == Op::GetEnumerator;
        if (!open && op != Op::MoveNext && op != Op::Current && op != Op::Dispose) return false;
        if (open) {
            f.require(!opened() && bound_list() && input.list.count && input.list.version && input.list.item);
            // Empty lists use the existing shared empty cursor service.
            if (!input.list.count()) return false;
        } else if (!boxed_list) return false;
        const auto& slots = graph.direct;
        const auto* body = open ? slots.open : op == Op::MoveNext ? slots.move :
                           op == Op::Current ? slots.current : slots.dispose;
        f.require(body && ins.op == 0x6f && f.pop(open ? Tag::Source : Tag::Cursor).bits == 1);
        const auto record = [&](const char* event) {
            if (audit) audit(f.image, f.method, ins.il, ins.operand, graph.core.image, *body->fn.method, event);
        };
        record("enter");
        try {
            const Slot receiver = open ? Slot{Tag::Source, 1} : Slot{Tag::ListAddress};
            const auto result = run(*body, {{receiver}}, depth - 1);
            f.require(result.kind == (open ? Tag::Cursor : op == Op::Dispose ? Tag::Empty : Tag::Integer));
            if (open) boxed_list = true;
            if (op == Op::Dispose) boxed_list = false;
            else f.push(result);
            record("return");
        } catch (...) {
            record("unwind");
            throw;
        }
        return true;
    }

    // GetEnumerator returns a value, copied into the managed iterator field.
    // Its constructor initializes a temporary. Later ldflda operations address
    // the actual field on the receiver or on this enumeration's private clone.
    SequenceProjection::Enumerator& list_cursor(SequenceFrame& f, uint64_t id) {
        if (!id) return temporary;
        auto& object = fields(f, id);
        f.require(id == current_iterator && object.list);
        return object.enumerator;
    }

    // Reuse the override selected by callvirt. Neither a method with a
    // matching name nor an accessor from another iterator is sufficient.
    bool in_endpoint_override(const SequenceFrame& f) const {
        if (!graph.value_lookup || !graph.endpoint_slot || !projection) return false;
        const auto slot = graph.iterator.overrides.find(projection->initial.owner);
        return slot != graph.iterator.overrides.end() && slot->second.op == Op::EndpointOverride &&
               slot->second.method == &f.method;
    }

    // A predicate may resize or clear the list before the next index.
    // The closed CoreLib reader owns the bounds check and the full
    // ThrowHelper chain. No view into a prior backing array survives here.
    void list_index(SequenceFrame& f, const Instruction& ins, const Edge& edge, uint32_t depth) {
        f.require(bound_list() && input.list.storage && graph.indexes && graph.indexes->reader);
        if (projection) {
            const auto& fields = projection->initial;
            f.require(in_endpoint_override(f) && fields.list && fields.selector && !fields.predicate);
        }
        const auto& reader = *graph.indexes->reader;
        const auto index = f.i4();
        f.require(f.pop(Tag::Source).bits && edge.method == &reader.target());
        const Activation active(input, reader.function());
        interp::Options options;
        options.budget = fuel;
        options.max_depth = depth - 1;
        LinkedListItem::Trace trace;
        const auto result = reader.execute(*input.list.storage, input.list.identity, index, options,
                                           audit ? &trace : nullptr);
        index_result(f, ins, reader.target(), reader, result, trace);
    }

    void array_bounds(SequenceFrame& f, const Instruction& ins, const Edge& edge, uint32_t depth) {
        f.require(graph.indexes && graph.indexes->reader && &f.image == &graph.core.image &&
                  edge.method == graph.indexes->reader->exception_helper());
        const auto& reader = *graph.indexes->reader;
        interp::Options options;
        options.budget = fuel;
        options.max_depth = depth;
        LinkedListItem::Trace trace;
        const auto result = reader.execute_bounds(f.method, ins, options, audit ? &trace : nullptr);
        f.require(result.status != 0);
        index_result(f, ins, f.method, reader, result, trace);
    }

    void index_result(SequenceFrame& f, const Instruction& ins, const Method& caller, const LinkedListItem& reader,
                      const interp::Result& result, LinkedListItem::Trace& trace) {
        f.require(result.steps <= fuel);
        fuel -= result.steps;
        const bool thrown = result.status == 6 && result.method == reader.exception_helper();
        const auto report = [&](size_t i) {
            const auto& image = reader.image();
            const auto& event = trace.at(i);
            audit(image, *event.caller, event.site->il, event.site->operand, image, *event.callee, event.event);
        };
        if (audit) {
            // The synchronous reader returned a completed trace. Keep
            // ThrowHelper active through first-pass search in the caller.
            if (thrown) {
                f.require(trace.used != 0);
                const auto& tail = trace.at(trace.used - 1);
                f.require(tail.caller == &caller && tail.callee == result.method &&
                          std::string_view(tail.event) == "unwind");
            }
            for (size_t i = 0; i < trace.used - thrown; ++i) report(i);
        }
        if (result.status) {
            const ir::Error error{result.status, result.method->token, result.il_offset, result.reason, result.image,
                                  &f.image, f.method.token, ins.il};
            if (!thrown) throw error;
            try {
                const Activation helper(input, reader.exception_function());
                raise({error, reader.parameter(), reader.message()});
            } catch (...) {
                if (audit) report(trace.used - 1);
                throw;
            }
        }
        f.number(result.value);
    }

    void list_child(SequenceFrame& f, const Edge& edge, uint32_t depth) {
        f.require(bound_list());
        std::array<Slot, 4> args{};
        const bool construct = edge.op == Op::ListConstruct;
        if (construct) {
            args[1] = f.pop(Tag::Source);
            f.require(args[1].bits != 0 || graph.value_cursor);
            temporary = {};
            args[0] = {Tag::ListAddress, 0};
        } else {
            const auto& name = edge.method->name;
            args[0] = f.pop(name == "GetEnumerator" || name == "get_Count" ? Tag::Source : Tag::ListAddress);
            f.require(args[0].bits != 0);
        }
        const auto result = run(*edge.local, args, depth - 1);
        if (construct) {
            f.require(result.kind == Tag::Empty && temporary.source);
            f.push({Tag::ListValue});
        } else {
            f.require(result.kind == (edge.method->name == "GetEnumerator" ? Tag::ListValue : Tag::Integer));
            f.push(result);
        }
    }

    void list_field(SequenceFrame& f, uint32_t op, Operation field) {
        if (field == Op::ListVersion || field == Op::ListSize || field == Op::ListItems) {
            f.require(op == 0x7b && bound_list());
            if (!f.pop(Tag::Source).bits) {
                if (audit) audit(f.image, f.method, f.il, 0, f.image, f.method, "throw");
                raise({{6, f.method.token, f.il, "System.NullReferenceException", &f.image}, {}});
            }
            if (field == Op::ListVersion) f.push({Tag::Integer, input.list.version()});
            else if (field == Op::ListSize) f.number(input.list.count());
            else f.push({Tag::ListArray});
            return;
        }
        const auto data = op == 0x7d ? f.take() : Slot{};
        const auto id = f.pop(Tag::ListAddress).bits;
        auto& value = list_cursor(f, id);
        if (field == Op::CursorSource) {
            if (op == 0x7b) f.push({Tag::Source, value.source ? 1u : 0u});
            else {
                f.require(op == 0x7d && data.kind == Tag::Source && (data.bits || graph.value_cursor));
                value.source = data.bits != 0;
            }
            return;
        }
        if (op == 0x7c) {
            f.require(field == Op::CursorCurrent);
            f.push({Tag::ListCurrent, id});
            return;
        }
        f.require(field == Op::CursorCurrent || field == Op::CursorVersion || field == Op::CursorIndex);
        auto& item = field == Op::CursorCurrent ? value.current :
                     field == Op::CursorVersion ? value.version : value.index;
        if (op == 0x7b) f.push({Tag::Integer, item});
        else {
            f.require(op == 0x7d && data.kind == Tag::Integer);
            item = static_cast<uint32_t>(data.bits);
        }
    }

    void iterator_field(SequenceFrame& f, uint32_t op, Operation field) {
        const auto data = op == 0x7d ? f.take() : Slot{};
        const auto id = f.pop(Tag::Iterator).bits;
        auto& object = fields(f, id);
        const auto current_tag = projection->program->wide() ? Tag::Wide : Tag::Integer;
        const bool current_nullable = projection->program->nullable;
        f.require(id != 3 || (op == 0x7b && (field == Op::IteratorSource || field == Op::IteratorPredicate ||
                                              field == Op::IteratorSelector)));
        if (field == Op::ListCursor) {
            f.require(id == current_iterator && id && object.list);
            if (op == 0x7c) f.push({Tag::ListAddress, id});
            else {
                f.require(op == 0x7d && data.kind == Tag::ListValue && temporary.source);
                object.enumerator = temporary;
            }
            return;
        }
        if (op == 0x7c) {
            f.require(field == Op::IteratorCurrent);
            f.push({Tag::CurrentAddress, id});
            return;
        }
        if (op == 0x7b) {
            switch (field) {
            case Op::IteratorState: f.push({Tag::Integer, object.state}); return;
            case Op::IteratorThread: f.push({Tag::Integer, object.thread}); return;
            case Op::IteratorCurrent:
                if (current_nullable) f.push(Slot::optional(object.current));
                else f.push({current_tag, object.current.value_or(0)});
                return;
            case Op::IteratorSource:
                if (object.nested) f.push({Tag::Iterator, object.source ? 3u : 0u});
                else f.push({Tag::Source, object.source ? 1u : 0u});
                return;
            case Op::IteratorPredicate: f.push({Tag::Predicate, object.predicate}); return;
            case Op::IteratorSelector: f.push({Tag::Selector, object.selector}); return;
            case Op::IteratorCursor: f.push({Tag::Cursor, object.cursor}); return;
            default: f.fail(3, "invalid iterator field load");
            }
        }
        f.require(op == 0x7d);
        switch (field) {
        case Op::IteratorState:
            f.require(data.kind == Tag::Integer);
            object.state = static_cast<uint32_t>(data.bits);
            break;
        case Op::IteratorThread:
            f.require(data.kind == Tag::Integer);
            object.thread = static_cast<uint32_t>(data.bits);
            break;
        case Op::IteratorCurrent:
            f.require(data.kind == (current_nullable ? Tag::Optional : current_tag));
            object.current = !current_nullable || data.present ? OptionalInteger(data.bits) : std::nullopt;
            break;
        case Op::IteratorSource:
            f.require(object.nested ? data.kind == Tag::Iterator && data.bits == 3 : data.kind == Tag::Source);
            object.source = data.bits != 0;
            break;
        case Op::IteratorPredicate:
            f.require(data.kind == Tag::Predicate);
            object.predicate = data.bits;
            break;
        case Op::IteratorSelector:
            f.require(data.kind == Tag::Selector);
            object.selector = data.bits;
            break;
        case Op::IteratorCursor:
            f.require(data.kind == Tag::Cursor && (object.small || object.nested) && data.bits <= 2);
            object.cursor = static_cast<uint32_t>(data.bits);
            break;
        default: f.fail(3, "invalid iterator field store");
        }
    }

    void projection_static(SequenceFrame& f, const Instruction& ins, const Edge& edge, uint32_t depth) {
        const bool empty_queue = queue && edge.op == Op::EmptyArray;
        const bool size_switch = graph.size_switch && edge.op == Op::SizeSwitch;
        f.require((input.statics && (projection || size_switch)) || empty_queue);
        auto& state = input.statics ? *input.statics : queue->statics;
        auto& optimized = state.size_optimized;
        const auto& owner = projection ? *projection->program : graph;
        const auto closed = (owner.nullable ? 2u : 0u) + (owner.wide() ? 1u : 0u);
        auto& empty = state.empty_initialized[closed];
        const bool flag = edge.op == Op::SizeSwitch;
        if (ins.op == 0x80) {
            if (flag) optimized = f.i4() != 0;
            else {
                f.pop(Tag::EmptyArray);
                empty = true;
            }
            return;
        }
        if (flag ? !optimized.has_value() : !empty) {
            f.require(edge.local && edge.method && edge.local->fn.origin == &f.image);
            const auto record = [&](const char* event) {
                if (audit) audit(f.image, f.method, ins.il, ins.operand, f.image, *edge.method, event);
            };
            record("enter");
            try {
                const auto result = run(*edge.local, {}, depth - 1);
                f.require(result.kind == Tag::Empty && (flag ? optimized.has_value() : empty));
                record("return");
            } catch (...) {
                record("unwind");
                throw;
            }
        }
        if (flag) f.number(*optimized);
        else f.push({Tag::EmptyArray, 1});
    }

    void projection_instruction(SequenceFrame& f, uint32_t op, Operation bound) {
        f.require(projection || (queue && op == 0x8d && f.method.name == ".cctor") ||
                  (bound == Op::ArrayAccess && input.source == SpanSource::Array) ||
                  (bound_list() && (op == 0xa3 || op == 0xfe15)));
        switch (op) {
        case 0x14: f.push({Tag::Cursor}); return;
        case 0x75: {
            const auto object = f.pop(Tag::Source);
            const bool iterator = input.upstream && !input.upstream->empty;
            f.require(input.source == SpanSource::Array || input.source == SpanSource::List || input.upstream);
            const bool list = input.list.identity != 0;
            const bool match = bound == Op::ListInterface || (list ? bound == Op::ConcreteList :
                                                                    bound == Op::ArraySource);
            if (bound == Op::IteratorInput) f.push({Tag::Iterator, iterator ? 3u : 0u});
            else f.push({Tag::Source, !iterator && match ? object.bits : 0u});
            return;
        }
        case 0x8d:
            f.require(f.i4() == 0);
            f.push({Tag::EmptyArray, 1});
            return;
        case 0x8e:
            f.require(f.pop(Tag::Source).bits && input.array_length <= INT32_MAX);
            f.push({Tag::Native, input.array_length});
            return;
        case 0x69: f.number(static_cast<int32_t>(f.pop(Tag::Native).bits)); return;
        case 0xa3: {
            const auto index = f.pop(Tag::Integer).bits;
            const auto array = f.take();
            if (array.kind == Tag::ListArray) {
                f.require(input.list.item && index <= INT32_MAX);
                f.number(input.list.item(static_cast<int32_t>(index)));
            } else {
                f.require(array.kind == Tag::Source && array.bits && input.array_item && index < input.array_length);
                f.number(input.array_item(static_cast<uint32_t>(index)));
            }
            return;
        }
        case 0xfe15: {
            const auto target = f.take();
            if (target.kind == Tag::ListCurrent) list_cursor(f, target.bits).current = 0;
            else {
                f.require(target.kind == Tag::CurrentAddress);
                fields(f, target.bits).current.reset();
            }
            return;
        }
        case 0x25: {
            const auto object = f.take();
            f.push(object);
            f.push(object);
            return;
        }
        default: f.fail(5, "unsupported projection operation");
        }
    }

    void projected_child(SequenceFrame& f, const Edge& edge, uint32_t depth) {
        f.require(edge.local && edge.method->parameter_count <= 3 &&
                  (projection || (bound_list() && edge.op == Op::ProjectedCall && (edge.method->flags & 0x10u))));
        const bool instance = !(edge.method->flags & 0x10u);
        const bool create = edge.op == Op::NewIterator || edge.op == Op::NewSmallIterator;
        std::array<Slot, 4> args{};
        for (auto i = edge.method->parameter_count; i; --i) args[i - (instance ? 0u : 1u)] = f.take();
        if (create) {
            f.require(instance);
            const auto id = projection->initial.source ? 2u : 1u;
            auto& object = fields(f, id);
            f.require(!object.source && !object.selector && !object.predicate);
            object.owner = edge.local->fn.owner;
            object.small = edge.op == Op::NewSmallIterator;
            const auto& slots = projection->program->iterator;
            const auto* wrapper = slots.nested_move;
            object.list = slots.list_move->fn.owner == edge.local->fn.owner ||
                          (slots.list_fused_move && slots.list_fused_move->fn.owner == edge.local->fn.owner);
            object.nested = wrapper && wrapper->fn.owner == edge.local->fn.owner;
            args[0] = {Tag::Iterator, id};
        } else if (instance) {
            if (edge.method->type == "System.Object" && !f.stack.empty() && f.stack.back().kind == Tag::Closure)
                args[0] = f.pop(Tag::Closure);
            else args[0] = f.pop(Tag::Iterator);
            if (edge.method->name == "Select" || edge.method->name == "Where")
                f.require(args[0].bits == 3 && input.upstream);
        }
        const auto result = run(*edge.local, args, depth - 1);
        if (create) {
            f.require(result.kind == Tag::Empty);
            f.push(args[0]);
        } else if (result.kind != Tag::Empty) f.push(result);
    }

    bool virtual_projection(SequenceFrame& f, const Instruction& ins, const Edge& edge, uint32_t depth) {
        const auto& slots = projection->program->iterator;
        // Only the wrapper's verified interface calls target the upstream
        // iterator. A nonvirtual call to base.Dispose stays on this receiver.
        if (projection->upstream && slots.nested_move && slots.nested_dispose &&
            (slots.nested_move->fn.method == &f.method || slots.nested_dispose->fn.method == &f.method ||
             in_endpoint_override(f)) &&
            (edge.op == Op::GetEnumerator || edge.op == Op::MoveNext ||
             edge.op == Op::Current || edge.op == Op::Dispose)) {
            if (!inner) {
                f.require(edge.op == Op::GetEnumerator);
                inner.reset(new Run{*projection->upstream->program, input, fuel, audit,
                                    nullptr, nullptr, {}, {}, {}});
                inner->projection = projection->upstream.get();
            }
            return inner->iterator_slot(f, ins, edge, depth, true);
        }
        if (edge.op != Op::Clone && (f.method.type != "System.Linq.Enumerable" || !input.projection))
            return false;
        return iterator_slot(f, ins, edge, depth, false);
    }

    bool iterator_slot(SequenceFrame& f, const Instruction& ins, const Edge& edge, uint32_t depth, bool nested) {
        const bool cloning = edge.op == Op::Clone;
        const auto& slots = projection->program->iterator;
        const Body* body = nullptr;
        uint32_t id = current_iterator;
        const auto implementation = [&](bool copy) {
            const auto& object = fields(f, id);
            if (object.nested) return copy ? slots.nested_clone : slots.nested_move;
            if (object.small) return copy ? slots.small_clone : slots.small_move;
            if (object.list) {
                if (object.predicate && object.selector) return copy ? slots.list_fused_clone : slots.list_fused_move;
                return copy ? slots.list_clone : slots.list_move;
            }
            if (object.predicate && object.selector) return copy ? slots.fused_clone : slots.fused_move;
            return copy ? slots.clone : slots.move;
        };
        if (cloning) {
            id = static_cast<uint32_t>(f.pop(Tag::Iterator).bits);
            body = implementation(true);
        } else if (edge.op == Op::GetEnumerator) {
            f.require(!opened() && (nested ? f.pop(Tag::Iterator).bits == 3 : f.pop(Tag::Source).bits != 0));
            id = 1;
            body = slots.open;
        } else if (edge.op == Op::Current || edge.op == Op::MoveNext || edge.op == Op::Dispose) {
            f.require(id && f.pop(Tag::Cursor).bits == id);
            if (edge.op == Op::Current) body = slots.current;
            else if (edge.op == Op::Dispose) body = fields(f, id).nested ? slots.nested_dispose : slots.dispose;
            else body = implementation(false);
        } else return false;
        f.require(body && ins.op == 0x6f && body->fn.origin == &graph.linq.image);
        const auto record = [&](const char* event) {
            if (audit) audit(f.image, f.method, ins.il, ins.operand, graph.linq.image, *body->fn.method, event);
        };
        record("enter");
        try {
            auto value = run(*body, {{{Tag::Iterator, id}}}, depth - 1);
            if (edge.op == Op::GetEnumerator) {
                f.require(value.kind == Tag::Iterator && (value.bits == 1 || value.bits == 2));
                current_iterator = static_cast<uint32_t>(value.bits);
                value.kind = Tag::Cursor;
            } else if (edge.op == Op::Dispose) {
                f.require(value.kind == Tag::Empty);
                current_iterator = 0;
                cursor.reset();
            }
            if (value.kind != Tag::Empty) f.push(value);
            record("return");
        } catch (...) {
            record("unwind");
            throw;
        }
        return true;
    }
