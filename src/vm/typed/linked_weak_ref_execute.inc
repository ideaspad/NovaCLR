    // Execute verified original .NET 10 CoreLib IL for System.WeakReference and
    // System.WeakReference<T> against NovaCLR's real GC weak-handle storage.
    void weak_ref_call(const LinkedWeakReference& graph, Frame& frame, const Instruction& entry,
                       const Call& bound, Value receiver, const std::vector<Value>& args, Location site) {
        using Edge = LinkedWeakReference::Edge;
        const bool construct = entry.op == 0x73;
        if (frames_.size() >= depth_) site.error(7, "weak reference call depth");
        if (!graph.matches(bound) || entry.constraint || entry.tail ||
            (construct ? !root_bind::reference_ctor(bound)
                       : (root_bind::reference_ctor(bound) || (entry.op != 0x28 && entry.op != 0x6f))) ||
            args.size() != bound.signature.parameters.size())
            site.error(3, "invalid linked weak reference call site");

        // On callvirt with null receiver, throw NullReferenceException before entering CoreLib IL.
        if (!construct && entry.op == 0x6f) site.nonnull(receiver);
        if (!construct && receiver.bits) {
            if (receiver.kind != Kind::WeakTarget ||
                heap_.weak_tables.wrapper_type(receiver.bits) != bound.owner)
                site.error(3, "invalid weak reference receiver");
        }

        CallbackFrame operation(callbacks_, receiver, args);
        const auto& core_image = graph.core->image;
        uint32_t created_descriptor = 0;
        bool handle_stored = false;

        // Cell preserves exact 64-bit IntPtr handles alongside managed Value slots.
        struct Cell {
            Value value{};
            uint64_t ptr = 0;
            uint32_t local_index = 0;
            bool is_ptr = false;
            bool is_this = false;
        };

        const auto compatible_target = [&](Value v) -> bool {
            if (!v.bits) return true;
            const auto expected = root_bind::element(bound.owner);
            if (expected == Type{Kind::Object}) return true;
            if (expected == root_bind::untyped) return v.kind == Kind::WeakTarget &&
                heap_.weak_tables.wrapper_type(v.bits) == root_bind::untyped;
            return v.kind == expected.kind;
        };

        auto run = [&](auto&& self, uint32_t body_idx, const std::vector<Cell>& call_args,
                       uint32_t depth) -> Cell {
            if (frames_.size() + depth >= depth_) site.error(7, "weak reference call depth");
            const auto& body = graph.bodies.at(body_idx);
            const auto& fn = body.fn;
            std::array<Cell, 8> stack{};
            std::array<Cell, 4> locals{};
            size_t sp = 0;
            const auto push = [&](Cell c) {
                if (sp >= stack.size()) site.error(3, "weak reference stack overflow");
                stack[sp++] = c;
            };
            const auto pop = [&]() -> Cell {
                if (!sp) site.error(3, "weak reference stack underflow");
                return stack[--sp];
            };

            for (size_t pc = 0; pc < fn.code.size();) {
                const auto edge = body.edges[pc];
                const auto target_id = body.targets[pc];
                const auto& ins = fn.code[pc++];
                if (!remaining_)
                    throw ir::Error{7, fn.method->token, ins.il, "instruction limit", &core_image};
                --remaining_;

                if (edge == Edge::UnsupportedBranch)
                    site.error(5, "unsupported weak reference COM or slow path");

                switch (ins.op) {
                case 0x00: break;
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: {
                    const uint32_t i = ins.op == 0x0e ? ins.operand : (ins.op - 0x02u);
                    push(call_args.at(i));
                    break;
                }
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: {
                    const uint32_t i = ins.op == 0x11 ? ins.operand : (ins.op - 0x06u);
                    push(locals.at(i));
                    break;
                }
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: {
                    const uint32_t i = ins.op == 0x13 ? ins.operand : (ins.op - 0x0au);
                    locals.at(i) = pop();
                    break;
                }
                case 0x12: {
                    Cell addr{};
                    addr.local_index = ins.operand;
                    push(addr);
                    break;
                }
                case 0x14: {
                    push(Cell{{0, Kind::Null}, 0, 0, false, false});
                    break;
                }
                case 0x16: case 0x17: case 0x18: case 0x19: {
                    push(Cell{Value::number(static_cast<int32_t>(ins.op - 0x16u)), 0, 0, false, false});
                    break;
                }
                case 0x25: {
                    if (!sp) site.error(3, "weak reference dup underflow");
                    push(stack[sp - 1]);
                    break;
                }
                case 0x26: {
                    (void)pop();
                    break;
                }
                case 0xd3: {
                    const auto v = pop();
                    const int64_t extended = static_cast<int64_t>(v.value.integer());
                    push(Cell{{}, static_cast<uint64_t>(extended), 0, true, false});
                    break;
                }
                case 0xe0: {
                    const auto v = pop();
                    const uint64_t extended = static_cast<uint64_t>(static_cast<uint32_t>(v.value.bits));
                    push(Cell{{}, extended, 0, true, false});
                    break;
                }
                case 0x66: {
                    auto v = pop();
                    if (!v.is_ptr) site.error(3, "invalid weak reference not operand");
                    v.ptr = ~v.ptr;
                    push(v);
                    break;
                }
                case 0x5f: case 0x60: {
                    const auto rhs = pop();
                    auto lhs = pop();
                    if (!lhs.is_ptr || !rhs.is_ptr) site.error(3, "invalid weak reference bitwise operand");
                    lhs.ptr = ins.op == 0x5f ? (lhs.ptr & rhs.ptr) : (lhs.ptr | rhs.ptr);
                    push(lhs);
                    break;
                }
                case 0xfe03: {
                    const auto rhs = pop();
                    const auto lhs = pop();
                    const uint64_t a = lhs.is_ptr ? lhs.ptr : static_cast<uint64_t>(lhs.value.bits);
                    const uint64_t b = rhs.is_ptr ? rhs.ptr : static_cast<uint64_t>(rhs.value.bits);
                    push(Cell{Value::number(a > b ? 1 : 0), 0, 0, false, false});
                    break;
                }
                case 0x2b: case 0x38: {
                    pc = ins.target;
                    break;
                }
                case 0x2c: case 0x2d: case 0x39: case 0x3a: {
                    const auto cond = pop();
                    const bool nonzero = cond.is_ptr ? (cond.ptr != 0) : (cond.value.bits != 0);
                    if (nonzero == (ins.op == 0x2d || ins.op == 0x3a)) pc = ins.target;
                    break;
                }
                case 0x33: case 0x40: {
                    const auto rhs = pop();
                    const auto lhs = pop();
                    const uint64_t a = lhs.is_ptr ? lhs.ptr : static_cast<uint64_t>(lhs.value.bits);
                    const uint64_t b = rhs.is_ptr ? rhs.ptr : static_cast<uint64_t>(rhs.value.bits);
                    if (a != b) pc = ins.target;
                    break;
                }
                case 0x50: {
                    if (edge != Edge::ServiceGetRef) site.error(3, "invalid weak reference ldind.ref");
                    const auto handle = pop();
                    if (!handle.is_ptr || construct || !receiver.bits ||
                        handle.ptr != (static_cast<uint64_t>(receiver.bits) << 2))
                        site.error(3, "invalid weak GC handle dereference");
                    const auto resolved = weak_output(heap_.weak_tables.target(receiver.bits));
                    push(Cell{Value::from(resolved), 0, 0, false, false});
                    break;
                }
                case 0x72: {
                    if (edge != Edge::ResourceKey) site.error(3, "invalid weak reference resource key");
                    push(Cell{{strings_.create(graph.resource_key), Kind::String}, 0, 0, false, false});
                    break;
                }
                case 0x75: {
                    if (edge != Edge::IsInstComObject) site.error(3, "invalid weak reference isinst");
                    (void)pop();
                    // NovaCLR managed objects never inherit System.__ComObject.
                    push(Cell{{0, Kind::Null}, 0, 0, false, false});
                    break;
                }
                case 0x7b: {
                    if (edge != Edge::FieldTaggedHandle) site.error(3, "invalid weak reference ldfld");
                    const auto self_cell = pop();
                    if (!self_cell.is_this) site.error(3, "invalid weak reference field receiver");
                    if (!construct) {
                        site.nonnull(self_cell.value);
                        const auto tagged = heap_.weak_tables.tagged_handle(self_cell.value.bits);
                        push(Cell{{}, tagged, 0, true, false});
                    } else {
                        if (!created_descriptor || !handle_stored)
                            site.error(3, "uninitialized weak reference field read");
                        push(Cell{{}, heap_.weak_tables.tagged_handle(created_descriptor), 0, true, false});
                    }
                    break;
                }
                case 0x7d: {
                    if (edge != Edge::FieldTaggedHandle) site.error(3, "invalid weak reference stfld");
                    const auto tagged = pop();
                    const auto self_cell = pop();
                    if (!construct || !self_cell.is_this || !tagged.is_ptr || !created_descriptor ||
                        handle_stored || (tagged.ptr & 2ull) != 0 ||
                        (tagged.ptr & ~3ull) != (static_cast<uint64_t>(created_descriptor) << 2) ||
                        ((tagged.ptr & 1ull) != 0) != heap_.weak_tables.tracks(created_descriptor))
                        site.error(3, "invalid weak reference handle commit");
                    handle_stored = true;
                    break;
                }
                case 0x7e: {
                    if (edge != Edge::FieldComCallback) site.error(3, "invalid weak reference ldsfld");
                    // ComWrappers callbacks are never installed in NovaCLR.
                    push(Cell{{}, 0, 0, true, false});
                    break;
                }
                case 0x81: {
                    if (edge != Edge::StoreTarget) site.error(3, "invalid weak reference stobj");
                    const auto val = pop();
                    const auto addr = pop();
                    if (addr.value.kind != Kind::ReferenceAddress || addr.value.read_only || !addr.value.frame)
                        site.error(3, "invalid weak reference output");
                    slot(addr.value, site) = val.value.bits ? val.value : Value::from({Kind::Null, 0});
                    break;
                }
                case 0x8c: {
                    if (edge != Edge::BoxTarget) site.error(3, "invalid weak reference box");
                    // Reference-type T box is identity on managed references.
                    break;
                }
                case 0xfe15: {
                    if (edge != Edge::InitTarget) site.error(3, "invalid weak reference initobj");
                    const auto addr = pop();
                    locals.at(addr.local_index) = Cell{{0, Kind::Null}, 0, 0, false, false};
                    break;
                }
                case 0x73: {
                    if (edge != Edge::ServiceExceptionCtor) site.error(3, "invalid weak reference newobj");
                    const auto msg = pop();
#ifdef NOVACLR_BCL_AUDIT
                    {
                        const auto* svc = graph.services.at(target_id);
                        const auto* sha = core_image.sha256.data();
                        priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, svc->token,
                                        svc->type.c_str(), svc->name.c_str(), "service");
                    }
#endif
                    const auto id = exception_id("System.InvalidOperationException", site);
                    auto& error = exception_types_.at(id - 1);
                    error.arity = 1;
                    error.original = msg.value.bits;
                    error.message = exception_text(strings_, error.reason, msg.value.bits, 0);
                    push(Cell{{id, Kind::Exception}, 0, 0, false, false});
                    break;
                }
                case 0x7a: {
                    const auto ex = pop();
                    const auto id = ex.value.bits;
#ifdef NOVACLR_BCL_AUDIT
                    {
                        const auto* sha = core_image.sha256.data();
                        priority_linked(sha, fn.method->token, ins.il, 0, sha, fn.method->token,
                                        fn.method->type.c_str(), fn.method->name.c_str(), "throw");
                    }
#endif
                    ir::Error failure{6, fn.method->token, ins.il,
                                      exception_types_.at(id - 1).reason, &core_image};
                    failure.caller_image = plan_.image;
                    failure.caller_token = frame.function->method->token;
                    failure.caller_il = entry.il;
                    throw Raised{failure, id};
                }
                case 0x28: {
                    if (edge == Edge::CallBody) {
                        const auto& child = graph.bodies.at(target_id);
                        const size_t n_params = child.fn.method->parameter_count +
                            ((child.fn.method->calling_convention & 0x20u) ? 1u : 0u);
                        std::vector<Cell> child_args(n_params);
                        for (size_t k = n_params; k-- > 0;) child_args[k] = pop();
#ifdef NOVACLR_BCL_AUDIT
                        const auto& callee_m = *child.fn.method;
                        const auto child_event = [&](const char* action) {
                            const auto* sha = core_image.sha256.data();
                            priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, callee_m.token,
                                            callee_m.type.c_str(), callee_m.name.c_str(), action);
                        };
                        child_event("enter");
                        try {
#endif
                            const auto child_res = self(self, target_id, child_args, depth + 1);
                            if (child.returns_value) push(child_res);
#ifdef NOVACLR_BCL_AUDIT
                        } catch (...) {
                            child_event("unwind");
                            throw;
                        }
                        child_event("return");
#endif
                        break;
                    }
#ifdef NOVACLR_BCL_AUDIT
                    {
                        const auto* svc = graph.services.at(target_id);
                        const auto* sha = core_image.sha256.data();
                        priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, svc->token,
                                        svc->type.c_str(), svc->name.c_str(), "service");
                    }
#endif
                    switch (edge) {
                    case Edge::ServiceAlloc: {
                        const auto handle_kind = pop();
                        const auto target_obj = pop();
                        const int32_t kind_val = handle_kind.value.integer();
                        if (!construct || created_descriptor || (kind_val != 0 && kind_val != 1))
                            site.error(3, "invalid weak GC handle allocation");
                        created_descriptor = heap_.weak_tables.create_weak(
                            weak_input(target_obj.value), kind_val == 1, bound.owner);
                        push(Cell{{}, static_cast<uint64_t>(created_descriptor) << 2, 0, true, false});
                        break;
                    }
                    case Edge::ServiceSet: {
                        const auto val = pop();
                        const auto handle = pop();
                        if (construct || !receiver.bits || !handle.is_ptr ||
                            handle.ptr != (static_cast<uint64_t>(receiver.bits) << 2))
                            site.error(3, "invalid weak GC handle retarget");
                        heap_.weak_tables.retarget(receiver.bits, weak_input(val.value));
                        break;
                    }
                    case Edge::ServiceUnsafeAs: {
                        const auto val = pop();
                        if (!compatible_target(val.value))
                            site.error(3, "invalid weak reference target cast");
                        push(val);
                        break;
                    }
                    case Edge::ServiceResource: {
                        const auto key = pop();
                        push(Cell{{linked_resource_id(*graph.core, core_image, key.value.bits, site),
                                   Kind::String}, 0, 0, false, false});
                        break;
                    }
                    default:
                        site.error(3, "invalid weak reference service edge");
                    }
                    break;
                }
                case 0x2a: {
                    if (body.returns_value) return pop();
                    return Cell{};
                }
                default:
                    site.error(3, "invalid weak reference instruction");
                }
            }
            site.error(3, "weak reference IL fallthrough");
        };

        std::vector<Cell> entry_args;
        entry_args.reserve(1 + args.size());
        entry_args.push_back(Cell{receiver, 0, 0, false, true});
        for (const auto& arg : args) entry_args.push_back(Cell{arg, 0, 0, false, false});

#ifdef NOVACLR_BCL_AUDIT
        const auto& root_method = *graph.entry().method;
        const auto root_event = [&](const char* action) {
            linked_event(frame, entry, core_image, root_method, action);
        };
        root_event("enter");
        try {
#endif
            Cell result;
            try {
                result = run(run, 0, entry_args, 1);
            } catch (...) {
                if (construct && created_descriptor) heap_.weak_tables.rollback_weak(created_descriptor);
                throw;
            }
            if (construct) {
                if (!created_descriptor || !handle_stored)
                    site.error(3, "incomplete weak reference construction");
                frame.stack.push_back({created_descriptor, Kind::WeakTarget});
            } else if (bound.signature.result.kind != Kind::Void) {
                frame.stack.push_back(result.value);
            }
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            root_event("unwind");
            priority_trace(root_method.type.c_str(), root_method.name.c_str(),
                           frame.function->method->token, entry.il, 0x20001u, root_method.token);
            throw;
        }
        root_event("return");
        priority_trace(root_method.type.c_str(), root_method.name.c_str(),
                       frame.function->method->token, entry.il, 0x20000u, root_method.token);
#endif
    }
