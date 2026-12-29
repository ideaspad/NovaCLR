// Included in LinkedValueRead::Binder. The slow path has its own bounded
// closure. Nothing in it can call a user implementation, except for the
// existing scheduler wait, which may pump the invocation's continuations.
    struct WaitBinder {
        using Op = WaitOp;
        Binder& b;
        const Module& core;
        const metadata::Tables& t;
        uint32_t task_status, cancellation, holder, info, list, properties;
        uint32_t table, volatile_type, volatile_object, canceled, gc, null_error, helpers;

        uint32_t nested(uint32_t owner, const char* name, uint32_t flags) const {
            uint32_t nested_type = 0;
            for (uint32_t i = 1; i <= t.count(41); ++i) {
                if (t.get(41, i, 1) != (owner & mask)) continue;
                const auto row = t.get(41, i, 0);
                if (t.string(t.get(2, row, 1)) != name) continue;
                check(!nested_type && t.get(2, row, 0) == flags && t.string(t.get(2, row, 2)).empty());
                nested_type = 0x02000000u | row;
            }
            check(nested_type != 0);
            return nested_type;
        }

        explicit WaitBinder(Binder& parent)
            : b(parent), core(b.core), t(b.t),
              task_status(b.definition("System.Threading.Tasks", "TaskStatus", 0x101)),
              cancellation(b.definition("System.Threading", "CancellationToken", 0x100109)),
              holder(b.definition("System.Threading.Tasks", "TaskExceptionHolder", 0x100100)),
              info(b.definition("System.Runtime.ExceptionServices", "ExceptionDispatchInfo", 0x100101)),
              list(b.definition("System.Collections.Generic", "List`1", 0x102001)),
              properties(nested(b.task, "ContingentProperties", 0x100105)),
              table(b.definition("System.Runtime.CompilerServices", "MethodTable", 0x100110)),
              volatile_type(b.definition("System.Threading", "Volatile", 0x100181)),
              volatile_object(nested(volatile_type, "VolatileObject", 0x10010b)),
              canceled(b.definition("System.Threading.Tasks", "TaskCanceledException", 0x102001)),
              gc(b.definition("System", "GC", 0x100181)),
              null_error(b.definition("System", "ArgumentNullException", 0x102001)),
              helpers(b.definition("System.Runtime.CompilerServices", "RuntimeHelpers", 0x100181)) {
            const auto& finalizer = b.find(holder, "Finalize");
            check(finalizer.flags == 0xc4 && finalizer.il_size &&
                  Shape(core, {finalizer.signature_offset, finalizer.signature_size}).end({0x20, 0, 1}));
        }

        bool exception_list(Shape& sig) const {
            return sig.take({0x15, 0x12}) && named(sig, list) && sig.take({1, 0x12}) && named(sig, info);
        }

        void locals(Op op, const Method& m) const {
            const uint32_t count = op == Op::Handle ? 1 : op == Op::Fail ? 3 : op == Op::Status ? 2 : 0;
            check(m.local_count == count);
            if (!count) {
                check(!m.local_signature);
                return;
            }
            const auto row = m.local_signature & mask;
            check(m.local_signature >> 24 == 17 && row && row <= t.count(17));
            Shape sig(core, t.blob(t.get(17, row, 0)));
            check(sig.take({7, static_cast<uint8_t>(count)}));
            if (op == Op::Handle)
                check(sig.take({0x11}) && named(sig, cancellation) && sig.end());
            else if (op == Op::Status)
                check(sig.take({0x11}) && named(sig, task_status) && sig.end({8}));
            else
                check(sig.take({0x12}) && named(sig, info) && exception_list(sig) &&
                      sig.take({0x11}) && named(sig, task_status) && sig.end());
        }

        Op slot(Op op, const Instruction& ins) const {
            const auto token = ins.operand;
            const auto row = token & mask;
            if (token >> 24 == 10) {
                check((op == Op::Count || op == Op::Item) && row && row <= t.count(10) &&
                      ins.op == 0x7b && !ins.is_volatile);
                const auto parent = t.get(10, row, 0);
                const auto index = parent >> 3;
                check((parent & 7u) == 4 && index && index <= t.count(27) &&
                      generic_type(Shape(core, t.blob(t.get(27, index, 0))), list, true));
                const auto name = t.string(t.get(10, row, 1));
                const auto f = b.field(list, name);
                const auto data = t.blob(t.get(4, f, 2));
                b.same(data, t.blob(t.get(10, row, 2)));
                if (name == "_size" && Shape(core, data).end({6, 8})) return Op::Size;
                check(name == "_items" && op == Op::Item && Shape(core, data).end({6, 0x1d, 0x13, 0}));
                return Op::Items;
            }
            check(token >> 24 == 4 && row && row <= t.count(4));
            const auto name = t.string(t.get(4, row, 1));
            const auto owner = core.owners.at(token);
            const auto flags = t.get(4, row, 0);
            Shape sig(core, t.blob(t.get(4, row, 2)));
            check(b.field(owner, name) == row && sig.take({6}));
            if (ins.is_volatile) check(sig.take({0x1f}) && named(sig, b.modifier));
            if (ins.op == 0x7d) check(op == Op::Mark && name == "m_isHandled");
            if (ins.op == 0x7c) check(op == Op::Cancellation && name == "m_contingentProperties");
            if (owner == b.task && name == "m_stateFlags") {
                check((op == Op::Status || op == Op::Completed || op == Op::Enabled || op == Op::Success) &&
                      ins.is_volatile && flags == 3 && sig.end({8}));
                return Op::Flags;
            }
            if (owner == b.task && name == "m_contingentProperties") {
                check((op == Op::Infos || op == Op::Cancellation) && !ins.is_volatile && flags == 3 &&
                      sig.take({0x12}) && named(sig, properties) && sig.end());
                return Op::Properties;
            }
            if (owner == properties && name == "m_exceptionsHolder") {
                check((op == Op::Infos || op == Op::Cancellation) && ins.is_volatile && flags == 3 &&
                      sig.take({0x12}) && named(sig, holder) && sig.end());
                return Op::Holder;
            }
            if (owner == holder && flags == 1) {
                if (op == Op::List && name == "m_faultExceptions" && ins.is_volatile &&
                    exception_list(sig) && sig.end()) return Op::Errors;
                if (op == Op::CanceledInfo && name == "m_cancellationException" && !ins.is_volatile &&
                    sig.take({0x12}) && named(sig, info) && sig.end()) return Op::Cause;
                if (op == Op::Mark && name == "m_isHandled" && ins.is_volatile && sig.end({2})) return Op::Handled;
            }
            if (op == Op::Read && owner == volatile_object && name == "Value" &&
                ins.is_volatile && flags == 6 && sig.end({0x1c})) return Op::VolatileObject;
            check(op == Op::Finalizable && owner == table && name == "Flags" &&
                  !ins.is_volatile && flags == 1 && sig.end({9}));
            return Op::TableFlags;
        }

        WaitStep generic_call(Op caller, const Instruction& ins) const {
            const auto row = ins.operand & mask;
            check(ins.op == 0x28 && row && row <= t.count(43));
            const auto coded = t.get(43, row, 0);
            check(!(coded & 1u));
            const auto& m = awaiter_detail::at(core, 0x06000000u | (coded >> 1));
            const auto owner = core.owners.at(m.token);
            Shape args(core, t.blob(t.get(43, row, 1)));
            Shape sig(core, {m.signature_offset, m.signature_size});
            check(m.flags == 0x96 && m.il_size);
            if (caller == Op::Cancellation) {
                check(owner == volatile_type && !m.impl_flags && m.name == "Read" &&
                      args.take({10, 1, 0x12}) && named(args, properties) && args.end() &&
                      sig.end({0x10, 1, 1, 0x1e, 0, 0x10, 0x1e, 0}));
                return {Op::Read, &m};
            }
            check(caller == Op::Read && owner == b.intrinsic && m.impl_flags == 0x100);
            if (m.name == "AsRef") {
                check(args.end({10, 1, 0x1e, 0}) && sig.end({0x10, 1, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 0}));
                return {Op::AsRef, &m};
            }
            check(m.name == "As");
            if (sig.end({0x10, 1, 1, 0x1e, 0, 0x1c})) {
                check(args.end({10, 1, 0x1e, 0}));
                return {Op::As, &m};
            }
            check(args.take({10, 2, 0x1e, 0, 0x11}) && named(args, volatile_object) && args.end() &&
                  Shape(core, {m.signature_offset, m.signature_size}).end({0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0}));
            return {Op::Recast, &m};
        }

        WaitStep call(Op caller, const Instruction& ins) const {
            const auto token = ins.operand;
            const auto row = token & mask;
            if (token >> 24 == 43) return generic_call(caller, ins);
            if (token >> 24 == 10) {
                check(caller == Op::Fail && ins.op == 0x6f && row && row <= t.count(10));
                const auto parent = t.get(10, row, 0);
                const auto index = parent >> 3;
                check((parent & 7u) == 4 && index && index <= t.count(27));
                Shape type(core, t.blob(t.get(27, index, 0)));
                check(exception_list(type) && type.end());
                const auto& method = b.find(list, t.string(t.get(10, row, 1)));
                const metadata::FileRange range{method.signature_offset, method.signature_size};
                b.same(range, t.blob(t.get(10, row, 2)));
                check(method.flags == 0x9e6 && !method.impl_flags);
                if (method.name == "get_Count" && Shape(core, range).end({0x20, 0, 8}))
                    return {Op::Count, &method};
                check(method.name == "get_Item" && Shape(core, range).end({0x20, 1, 0x13, 0, 8}));
                return {Op::Item, &method};
            }
            const auto& m = awaiter_detail::at(core, token);
            const auto owner = core.owners.at(m.token);
            const auto& name = m.name;
            Shape sig(core, {m.signature_offset, m.signature_size});
            const auto step = [&](Op op, bool valid, uint32_t flags, uint32_t impl = 0u) {
                check(valid && m.flags == flags && m.impl_flags == impl);
                return WaitStep{op, &m};
            };
            if (ins.op == 0x73)
                return step(Op::AllocateCanceled, caller == Op::Fail && owner == canceled && name == ".ctor" &&
                            sig.take({0x20, 1, 1, 0x12}) && named(sig, b.task) && sig.end(), 0x1886);
            const bool virt = ins.op == 0x6f;
            if (owner == b.task) {
                if (caller == Op::Handle && virt && name == "get_IsCompleted")
                    return step(Op::Completed, sig.end({0x20, 0, 2}), 0x9e6);
                if (caller == Op::Completed && !virt && name == "IsCompletedMethod")
                    return step(Op::Bits, sig.end({0, 1, 2, 8}), 0x91);
                if (caller == Op::Handle && virt && name == "NotifyDebuggerOfWaitCompletionIfNecessary")
                    return step(Op::Notify, sig.end({0x20, 0, 2}), 0x83);
                if (caller == Op::Notify && !virt && name == "get_IsWaitNotificationEnabled")
                    return step(Op::Enabled, sig.end({0x20, 0, 2}), 0x883);
                if (caller == Op::Notify && virt && name == "get_ShouldNotifyDebuggerOfWaitCompletion")
                    return step(Op::Unreachable, sig.end({0x20, 0, 2}), 0xbc2);
                if (caller == Op::Notify && !virt && name == "NotifyDebuggerOfWaitCompletion")
                    return step(Op::Unreachable, sig.end({0x20, 0, 1}), 0x81, 0x48);
                if (caller == Op::Handle && virt && name == "get_IsCompletedSuccessfully")
                    return step(Op::Success, sig.end({0x20, 0, 2}), 0x886);
                if (caller == Op::Handle && virt && name == "MarkExceptionsAsHandled")
                    return step(Op::Unreachable, sig.end({0x20, 0, 1}), 0x83);
                if (caller == Op::Fail && virt && name == "get_Status")
                    return step(Op::Status, sig.take({0x20, 0, 0x11}) && named(sig, task_status) && sig.end(), 0x886);
                if (caller == Op::Fail && virt && name == "GetCancellationExceptionDispatchInfo")
                    return step(Op::Cancellation, sig.take({0x20, 0, 0x12}) && named(sig, info) && sig.end(), 0x83);
                if (caller == Op::Fail && virt && name == "GetExceptionDispatchInfos")
                    return step(Op::Infos, sig.take({0x20, 0}) && exception_list(sig) && sig.end(), 0x83);
                if (caller == Op::Fail && virt && name == "get_Exception")
                    return step(Op::Unreachable, sig.take({0x20, 0, 0x12}) &&
                                named(sig, b.definition("System", "AggregateException", 0x102001)) && sig.end(), 0x886);
                if ((caller == Op::Handle && virt && name == "InternalWait") ||
                    (caller == Op::Wait && !virt && name == "InternalWaitCore"))
                    return step(virt ? Op::Wait : Op::Pump, sig.take({0x20, 2, 2, 8, 0x11}) &&
                                named(sig, cancellation) && sig.end(), virt ? 0x83 : 0x81, virt ? 0x40 : 0);
            }
            if (caller == Op::Handle && !virt && owner == b.validator && name == "ThrowForNonSuccess")
                return step(Op::Fail, sig.take({0, 1, 1, 0x12}) && named(sig, b.task) && sig.end(), 0x91);
            if (caller == Op::Fail && virt && owner == info && name == "Throw")
                return step(Op::Dispatch, sig.end({0x20, 0, 1}), 0x86);
            if (owner == holder) {
                if (caller == Op::Infos && virt && name == "GetExceptionDispatchInfos")
                    return step(Op::List, sig.take({0x20, 0}) && exception_list(sig) && sig.end(), 0x83);
                if (caller == Op::Cancellation && !virt && name == "GetCancellationExceptionDispatchInfo")
                    return step(Op::CanceledInfo, sig.take({0x20, 0, 0x12}) && named(sig, info) && sig.end(), 0x83);
                if (caller == Op::List && !virt && name == "MarkAsHandled")
                    return step(Op::Mark, sig.end({0x20, 1, 1, 2}), 0x83);
            }
            check(!virt);
            if (caller == Op::Item && name == "ThrowArgumentOutOfRange_IndexMustBeLessException")
                return step(Op::Unreachable, owner == b.definition("System", "ThrowHelper", 0x100180) &&
                            sig.end({0, 0, 1}), 0x93);
            if (caller == Op::Mark && owner == gc && name == "SuppressFinalize")
                return step(Op::Suppress, sig.end({0, 1, 1, 0x1c}), 0x96);
            if (caller == Op::Suppress && owner == gc && name == "SuppressFinalizeInternal")
                return step(Op::SuppressInternal, sig.end({0, 1, 1, 0x1c}), 0x91, 0x1000);
            if (caller == Op::Suppress && owner == null_error && name == "ThrowIfNull")
                return step(Op::Guard, sig.end({0, 2, 1, 0x1c, 0x0e}), 0x96);
            if (caller == Op::Guard && owner == null_error && name == "Throw")
                return step(Op::Unreachable, sig.end({0, 1, 1, 0x0e}), 0x93);
            if (caller == Op::Suppress && owner == helpers && name == "GetMethodTable")
                return step(Op::GetTable, sig.take({0, 1, 0x0f, 0x11}) && named(sig, table) && sig.end({0x1c}), 0x93);
            if (caller == Op::Suppress && owner == table && name == "get_HasFinalizer")
                return step(Op::Finalizable, sig.end({0x20, 0, 2}), 0x886);
            check(false);
            return {};
        }

        // Each accepted signature has a one-byte argument count and, for
        // generic definitions, a one-byte arity. The return type follows.
        bool has_result(const Method& m) const {
            const size_t offset = m.calling_convention & 0x10u ? 3u : 2u;
            check(m.signature_size > offset && m.parameter_count <= 2);
            return core.image.bytes.at(m.signature_offset + offset) != 1;
        }

        // Prove stack heights and local initialization at every forward
        // merge before a wait can pump work or mark a fault as observed.
        void verify(const WaitBody& body) const {
            const auto& fn = body.fn;
            const auto& m = *fn.method;
            struct State {
                int height = -1;
                uint32_t written = 0;
            };
            std::vector<State> states(fn.code.size());
            states.front().height = 0;
            for (size_t i = 0; i < fn.code.size(); ++i) {
                auto state = states[i];
                const auto& ins = fn.code[i];
                check(state.height >= 0);
                const auto use = [&](int count, bool returns = false) {
                    check(state.height >= count);
                    state.height += (returns ? 1 : 0) - count;
                    check(state.height <= m.max_stack);
                };
                const auto merge = [&](size_t pc) {
                    check(pc > i && pc < states.size());
                    auto& next = states[pc];
                    if (next.height < 0) next = state;
                    else {
                        check(next.height == state.height);
                        next.written &= state.written;
                    }
                };
                switch (ins.op) {
                case 0: break;
                case 2: case 3: case 4:
                    check(ins.operand < m.parameter_count + ((m.flags & 0x10u) ? 0u : 1u));
                    use(0, true);
                    break;
                case 6: case 7: case 8:
                    check(ins.operand < m.local_count && (state.written & (1u << ins.operand)));
                    use(0, true);
                    break;
                case 10: case 11: case 12:
                    check(ins.operand < m.local_count);
                    use(1);
                    state.written |= 1u << ins.operand;
                    break;
                case 0x12:
                    check(!ins.operand && m.local_count && i + 1 < fn.code.size() && fn.code[i+1].op == 0xfe15);
                    use(0, true);
                    break;
                case 0xfe15:
                    check(i && fn.code[i-1].op == 0x12);
                    use(1);
                    state.written |= 1u;
                    break;
                case 0x25: check(state.height); use(0, true); break;
                case 0x26: use(1); break;
                case 0x28: case 0x6f: case 0x73: {
                    const auto& target = *body.steps[i].target;
                    const auto receiver = ins.op != 0x73 && !(target.flags & 0x10u);
                    use(static_cast<int>(target.parameter_count) + (receiver ? 1 : 0),
                        ins.op == 0x73 || has_result(target));
                    break;
                }
                case 0x2b: merge(ins.target); continue;
                case 0x2c: case 0x2d: use(1); merge(ins.target); break;
                case 0x2e: case 0x31: case 0x37: use(2); merge(ins.target); break;
                case 0x7b: case 0x7c: use(1, true); break;
                case 0x7d: use(2); break;
                case 0x5f: case 0xa3: case 0xfe01: case 0xfe03: use(2, true); break;
                case 0x2a: check(state.height == (has_result(m) ? 1 : 0)); continue;
                case 0x7a: check(state.height == 1); continue;
                default: use(0, true); break;
                }
                merge(i + 1);
            }
        }

        void bind(Op op, const Method& m) {
            auto& body = b.plan.wait_.at(static_cast<size_t>(op));
            auto& fn = body.fn;
            if (fn.method) {
                check(fn.method == &m);
                return;
            }
            check(m.il_size && m.il_size <= 128 && m.max_stack && m.max_stack <= 8 && !m.has_sections);
            locals(op, m);
            fn.method = &m;
            fn.owner = core.owners.at(m.token);
            fn.origin = &core.image;
            decode(core, fn);
            check(!fn.code.empty());
            b.plan.bytes_ += m.il_size;
            body.steps.resize(fn.code.size());
            for (size_t i = 0; i < fn.code.size(); ++i) {
                const auto& ins = fn.code[i];
                auto& step = body.steps[i];
                check(!ins.constraint && !ins.alignment && !ins.tail && !ins.read_only &&
                      (!ins.is_volatile || ins.op == 0x7b || ins.op == 0x7d));
                switch (ins.op) {
                case 0x28: case 0x6f: case 0x73:
                    step = call(op, ins);
                    if (step.op < Op::Dispatch) bind(step.op, *step.target);
                    break;
                case 0x7b: case 0x7c: case 0x7d:
                    step.op = slot(op, ins);
                    break;
                case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x31: case 0x37:
                    check(ins.target > i && ins.target < fn.code.size());
                    break;
                case 0x7a: check(op == Op::Fail); break;
                case 0xfe15: check(op == Op::Handle && ins.operand == cancellation); break;
                case 0x72: check(op == Op::Suppress && (ins.operand >> 24) == 0x70); break;
                case 0xa3: {
                    const auto row = ins.operand & mask;
                    check(op == Op::Item && ins.operand >> 24 == 27 && row && row <= t.count(27) &&
                          Shape(core, t.blob(t.get(27, row, 0))).end({0x13, 0}));
                    break;
                }
                case 0: case 2: case 3: case 4: case 6: case 7: case 8: case 10: case 11: case 12:
                case 0x12: case 0x14: case 0x25: case 0x26: case 0x2a: case 0x5f: case 0xfe01: case 0xfe03:
                    break;
                default: check(ins.op >= 0x15 && ins.op <= 0x20);
                }
            }
            verify(body);
        }
    };
