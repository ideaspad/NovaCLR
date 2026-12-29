// Included in Executor by execute.cpp. Runs verified original CoreLib IL for
// KeyValuePair<TKey, TValue> .ctor, KeyValuePair.Create, get_Key, get_Value
// and Deconstruct while preserving value-type copies, narrow storage, GC roots
// and exact audit events.
    Value kvp_default_value(Type type) {
        if (type.kind == Kind::Struct) return {values_.create(type.token), Kind::Struct};
        if (type.kind == Kind::ClosedPair) return {0u, Kind::ClosedPair, type.token};
        if (type.kind == Kind::IntPair) return {0u, Kind::IntPair};
        return {0u, type.kind};
    }

    Value kvp_clone_value(Value value) {
        if (value.kind == Kind::Struct || value.kind == Kind::NullableStruct) {
            if (value.bits) value.bits = values_.clone(value.bits);
            return value;
        }
        if (value.kind == Kind::ClosedPair && value.bits) {
            const auto copy = closed_pairs_.at(value.bits - 1);
            return make_closed_pair(copy.token, kvp_clone_value(copy.key), kvp_clone_value(copy.value));
        }
        return value;
    }

    Value make_closed_pair(uint32_t token, Value key, Value value) {
        if (closed_pairs_.size() >= 65536) throw StorageError{7, "closed KeyValuePair pool exhausted"};
        closed_pairs_.push_back({token, key, value});
        return {static_cast<uint32_t>(closed_pairs_.size()), Kind::ClosedPair, token};
    }

    void kvp_unpack_receiver(const LinkedKeyValuePair& graph, Value receiver, Value& out_key,
                             Value& out_val, Location site) {
        const auto pair_t = graph.pair_type();
        if (pair_t.kind == Kind::IntPair) {
            if (pair_t.token && !receiver.frame) site.error(3, "invalid wide pair receiver");
            const auto pair = receiver.frame ? slot(receiver, site)
                                             : map_pair(pair_element(receiver.bits, receiver.index, site));
            if (pair.kind != Kind::IntPair) site.error(3, "invalid IntPair receiver");
            out_key = Value{pair.bits, graph.key_type().kind};
            if (graph.key_type().kind == Kind::I64) out_key.high = pair.index;
            out_val = Value{pair.high, graph.val_type().kind};
            if (graph.val_type().kind == Kind::I64) out_val.high = pair.count;
            return;
        }
        if (!receiver.frame) site.error(3, "invalid closed KeyValuePair receiver");
        const auto pair = slot(receiver, site);
        if (pair.kind != Kind::ClosedPair) site.error(3, "invalid closed KeyValuePair slot");
        if (!pair.bits) {
            out_key = kvp_default_value(graph.key_type());
            out_val = kvp_default_value(graph.val_type());
        } else {
            const auto& entry = closed_pairs_.at(pair.bits - 1);
            if (entry.token != pair_t.token) site.error(3, "KeyValuePair closed identity mismatch");
            out_key = entry.key;
            out_val = entry.value;
        }
    }

    Value kvp_pack_result(const LinkedKeyValuePair& graph, Value key, Value value, Location site) {
        const auto pair_t = graph.pair_type();
        if (pair_t.kind == Kind::IntPair) {
            if (key.kind != graph.key_type().kind || value.kind != graph.val_type().kind)
                site.error(3, "invalid IntPair elements");
            Value result{key.bits, Kind::IntPair};
            result.high = value.bits;
            if (key.kind == Kind::I64) result.index = key.high;
            if (value.kind == Kind::I64) result.count = value.high;
            return result;
        }
        if (key.kind == Kind::Null && !key.bits) key.kind = graph.key_type().kind;
        if (value.kind == Kind::Null && !value.bits) value.kind = graph.val_type().kind;
        return make_closed_pair(pair_t.token, kvp_clone_value(key), kvp_clone_value(value));
    }

    void kvp_write_out(Value dest, Value value, uint8_t narrow, Location site) {
        if (narrow) narrow_closed(value, narrow, site);
        value = kvp_clone_value(value);
        if (dest.read_only) site.error(3, "write through readonly KeyValuePair out address");
        if (dest.kind == Kind::StructAddress) {
            values_.copy_into(dest.bits, value.bits);
            return;
        }
        write(dest, value, site);
    }

    void kvp_call(Frame& frame, const Instruction& entry, Location site, const Call& bound,
                  Value receiver, const std::vector<Value>& args) {
        using Op = LinkedKeyValuePair::Op;
        using Step = LinkedKeyValuePair::Step;
        const auto* graph = plan_.dependencies
            ? plan_.dependencies->kvp(*plan_.image, bound.method, *frame.function) : nullptr;
        const bool create_op = entry.op == 0x73;
        const auto pair_t = bound.signature.instance ? bound.owner : bound.signature.result;
        const auto expected_addr = kvp_slot::address_type(pair_t);
        if (!graph || !graph->matches(bound) || entry.constraint || entry.tail ||
            (create_op && !graph->constructs()) ||
            (!create_op && entry.op != 0x28) ||
            (bound.signature.instance && !create_op && receiver.kind != expected_addr.kind) ||
            args.size() != bound.signature.parameters.size()) {
            site.error(3, "invalid linked KeyValuePair call site");
        }

        CallbackFrame operation(callbacks_, receiver, args);
        const auto& image = graph->core().image;
        Value field_key{};
        Value field_val{};
        if (!graph->constructs() && !graph->creates()) {
            kvp_unpack_receiver(*graph, receiver, field_key, field_val, site);
        }

        const auto run_ctor = [&](size_t body_index, const std::vector<Value>& ctor_args) -> Value {
            if (frames_.size() + body_index >= depth_) site.error(7, "KeyValuePair ctor call depth");
            const auto& body = graph->body(body_index);
            const auto& fn = body.fn;
            Value key_slot{};
            Value val_slot{};
            std::array<Value, 8> stack{};
            size_t top = 0;
            for (size_t pc = 0; pc < fn.code.size(); ++pc) {
                if (!remaining_) throw ir::Error{7, fn.method->token, fn.code[pc].il, "instruction limit", &image};
                --remaining_;
                const auto& ins = fn.code[pc];
                const auto step = body.steps[pc];
                switch (ins.op) {
                case 0x00: break;
                case 0x02: stack.at(top++) = Value{0u, expected_addr.kind}; break;
                case 0x03: stack.at(top++) = kvp_clone_value(ctor_args.at(0)); break;
                case 0x04: stack.at(top++) = kvp_clone_value(ctor_args.at(1)); break;
                case 0x7d: {
                    auto item = stack.at(--top);
                    const auto recv = stack.at(--top);
                    if (recv.kind != expected_addr.kind) site.error(3, "invalid KeyValuePair stfld receiver");
                    if (step == Step::FieldKey) {
                        if (graph->key_narrow()) narrow_closed(item, graph->key_narrow(), site);
                        key_slot = item;
                    } else if (step == Step::FieldValue) {
                        if (graph->val_narrow()) narrow_closed(item, graph->val_narrow(), site);
                        val_slot = item;
                    } else site.error(3, "invalid KeyValuePair stfld step");
                    break;
                }
                case 0x2a:
                    return kvp_pack_result(*graph, key_slot, val_slot, site);
                default:
                    site.error(3, "invalid KeyValuePair ctor instruction");
                }
            }
            site.error(3, "KeyValuePair ctor fallthrough");
        };

        const auto run_getter = [&](size_t body_index) -> Value {
            if (frames_.size() + body_index >= depth_) site.error(7, "KeyValuePair getter call depth");
            const auto& body = graph->body(body_index);
            const auto& fn = body.fn;
            std::array<Value, 8> stack{};
            size_t top = 0;
            for (size_t pc = 0; pc < fn.code.size(); ++pc) {
                if (!remaining_) throw ir::Error{7, fn.method->token, fn.code[pc].il, "instruction limit", &image};
                --remaining_;
                const auto& ins = fn.code[pc];
                const auto step = body.steps[pc];
                switch (ins.op) {
                case 0x00: break;
                case 0x02: stack.at(top++) = Value{0u, expected_addr.kind}; break;
                case 0x7b: {
                    const auto recv = stack.at(--top);
                    if (recv.kind != expected_addr.kind) site.error(3, "invalid KeyValuePair ldfld receiver");
                    if (step == Step::FieldKey) stack.at(top++) = kvp_clone_value(field_key);
                    else if (step == Step::FieldValue) stack.at(top++) = kvp_clone_value(field_val);
                    else site.error(3, "invalid KeyValuePair ldfld step");
                    break;
                }
                case 0x2a:
                    return stack.at(--top);
                default:
                    site.error(3, "invalid KeyValuePair getter instruction");
                }
            }
            site.error(3, "KeyValuePair getter fallthrough");
        };

#ifdef NOVACLR_BCL_AUDIT
        const auto& root_method = *graph->body(0).fn.method;
        auto call_ins = entry;
        call_ins.operand = bound.method;
        const auto root_event = [&](const char* action) {
            linked_event(frame, call_ins, image, root_method, action);
        };
        const auto child_event = [&](const Instruction& site_ins, const Method& callee, const char* action) {
            const auto* sha = image.sha256.data();
            priority_linked(sha, root_method.token, site_ins.il, site_ins.operand, sha, callee.token,
                            callee.type.c_str(), callee.name.c_str(), action);
        };
        root_event("enter");
        try {
#endif
            switch (graph->op()) {
            case Op::Ctor: {
                const auto constructed = run_ctor(0, args);
                if (create_op) frame.stack.push_back(constructed);
                else write(receiver, constructed, site);
                break;
            }
            case Op::Key:
            case Op::Value: {
                frame.stack.push_back(run_getter(0));
                break;
            }
            case Op::Create: {
                if (frames_.size() >= depth_) site.error(7, "KeyValuePair.Create call depth");
                const auto& body = graph->body(0);
                const auto& fn = body.fn;
                std::array<Value, 8> stack{};
                size_t top = 0;
                Value created{};
                bool returned = false;
                for (size_t pc = 0; pc < fn.code.size(); ++pc) {
                    if (!remaining_) throw ir::Error{7, fn.method->token, fn.code[pc].il, "instruction limit", &image};
                    --remaining_;
                    const auto& ins = fn.code[pc];
                    switch (ins.op) {
                    case 0x00: break;
                    case 0x02: stack.at(top++) = args.at(0); break;
                    case 0x03: stack.at(top++) = args.at(1); break;
                    case 0x73: {
                        if (body.steps[pc] != Step::CallCtor) site.error(3, "invalid KeyValuePair.Create step");
                        const auto v_arg = stack.at(--top);
                        const auto k_arg = stack.at(--top);
                        const std::vector<Value> ctor_args{k_arg, v_arg};
#ifdef NOVACLR_BCL_AUDIT
                        const auto& ctor_method = *graph->body(1).fn.method;
                        child_event(ins, ctor_method, "enter");
                        try {
#endif
                            stack.at(top++) = run_ctor(1, ctor_args);
#ifdef NOVACLR_BCL_AUDIT
                        } catch (...) {
                            child_event(ins, ctor_method, "unwind");
                            throw;
                        }
                        child_event(ins, ctor_method, "return");
#endif
                        break;
                    }
                    case 0x2a:
                        created = stack.at(--top);
                        returned = true;
                        break;
                    default:
                        site.error(3, "invalid KeyValuePair.Create instruction");
                    }
                }
                if (!returned) site.error(3, "KeyValuePair.Create fallthrough");
                frame.stack.push_back(created);
                break;
            }
            case Op::Deconstruct: {
                if (frames_.size() >= depth_) site.error(7, "KeyValuePair.Deconstruct call depth");
                const auto& body = graph->body(0);
                const auto& fn = body.fn;
                std::array<Value, 8> stack{};
                size_t top = 0;
                bool returned = false;
                for (size_t pc = 0; pc < fn.code.size(); ++pc) {
                    if (!remaining_) throw ir::Error{7, fn.method->token, fn.code[pc].il, "instruction limit", &image};
                    --remaining_;
                    const auto& ins = fn.code[pc];
                    const auto step = body.steps[pc];
                    switch (ins.op) {
                    case 0x00: break;
                    case 0x02: stack.at(top++) = Value{0u, expected_addr.kind}; break;
                    case 0x03: stack.at(top++) = args.at(0); break;
                    case 0x04: stack.at(top++) = args.at(1); break;
                    case 0x28: {
                        const auto recv = stack.at(--top);
                        if (recv.kind != expected_addr.kind) site.error(3, "invalid KeyValuePair.Deconstruct recv");
                        const size_t child_idx = step == Step::CallKey ? 1u :
                                                 step == Step::CallValue ? 2u : 0u;
                        if (!child_idx) site.error(3, "invalid KeyValuePair.Deconstruct call step");
#ifdef NOVACLR_BCL_AUDIT
                        const auto& child_method = *graph->body(child_idx).fn.method;
                        child_event(ins, child_method, "enter");
                        try {
#endif
                            stack.at(top++) = run_getter(child_idx);
#ifdef NOVACLR_BCL_AUDIT
                        } catch (...) {
                            child_event(ins, child_method, "unwind");
                            throw;
                        }
                        child_event(ins, child_method, "return");
#endif
                        break;
                    }
                    case 0x81: {
                        const auto val = stack.at(--top);
                        const auto dst = stack.at(--top);
                        if (step == Step::StoreKey) kvp_write_out(dst, val, graph->key_narrow(), site);
                        else if (step == Step::StoreValue) kvp_write_out(dst, val, graph->val_narrow(), site);
                        else site.error(3, "invalid KeyValuePair.Deconstruct store step");
                        break;
                    }
                    case 0x2a:
                        returned = true;
                        break;
                    default:
                        site.error(3, "invalid KeyValuePair.Deconstruct instruction");
                    }
                }
                if (!returned) site.error(3, "KeyValuePair.Deconstruct fallthrough");
                break;
            }
            }
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            root_event("unwind");
            throw;
        }
        root_event("return");
        priority_trace(root_method.type.c_str(), root_method.name.c_str(),
                       frame.function->method->token, entry.il, 0x20000u, root_method.token);
#endif
    }
