// Included in MaterialBinder. Check every edge before publishing the closure.
// Addresses denote live locals or argument zero. conv.u never exposes a native
// address, and the only consumers are checked scalar or reference loads.
        enum class Tag {
            Empty, Int, Scalar, Value, Source, Token, Task, Error, Cancel, Handle, Runtime, Box,
            PayloadAddress, HandleAddress, TaskAddress, CancelAddress, LargeAddress, Large, Array, Action
        };

        static Tag argument(Op op, uint32_t index) {
            if (op == Op::Source) return index ? Tag::Source : Tag::Value;
            if (op == Op::FromResult) return Tag::Scalar;
            if (op == Op::FromException || op == Op::Cancellation) return Tag::Error;
            if (op == Op::TypeEqual) return Tag::Runtime;
            if (op == Op::TypeFromHandle) return Tag::Handle;
            if (!index) return Tag::Task;
            if (op == Op::Ready) return Tag::Scalar;
            check(op == Op::Wrapper);
            return index == 1 ? Tag::Source : Tag::Token;
        }

        static Tag local(Op op, uint32_t index) {
            if (op == Op::Source) return !index ? Tag::Int : index == 1 ? Tag::Task : Tag::Error;
            if (op == Op::Ready) return Tag::Cancel;
            check(op == Op::FromResult);
            return index == 1 ? Tag::Int : index == 3 ? Tag::Large : Tag::Task;
        }

        void locals(Op op, const Method& m) const {
            const auto count = op == Op::Source || op == Op::FromResult ? 4u : op == Op::Ready ? 1u : 0u;
            check(m.local_count == count);
            if (!count) {
                check(!m.local_signature);
                return;
            }
            const auto row = m.local_signature & mask;
            check(m.local_signature >> 24 == 17 && row && row <= t.count(17));
            Shape sig(core, t.blob(t.get(17, row, 0)));
            check(sig.take({7, static_cast<uint8_t>(count)}));
            if (op == Op::Source)
                check(sig.take({0x11}) && named(sig, b.status) && result_task(sig) &&
                      sig.take({0x12}) && named(sig, error) && sig.take({0x12}) && named(sig, canceled) && sig.end());
            else if (op == Op::FromResult)
                check(task_of(sig, 2) && sig.take({8}) && task_of(sig, 8) && sig.take({0x11}) &&
                      named(sig, large) && sig.end());
            else check(sig.take({0x11}) && named(sig, token_type) && sig.end());
        }

        struct State {
            std::array<Tag, 5> stack{};
            size_t height = 0;
            uint32_t written = 0;
            bool live = false;

            void merge(const State& other) {
                if (!live) *this = other;
                else {
                    check(height == other.height && stack == other.stack);
                    written &= other.written;
                }
            }
            void push(Tag tag) {
                check(height < stack.size());
                stack[height++] = tag;
            }
            Tag pop() {
                check(height != 0);
                const auto tag = stack[--height];
                stack[height] = Tag::Empty;
                return tag;
            }
            void take(Tag tag) { check(pop() == tag); }
            void invoke(Op caller, const Instruction& ins, const MaterialStep& step, bool plain) {
                switch (step.op) {
                case Op::Completed: push(Tag::Task); break;
                case Op::FromResult: take(Tag::Scalar); push(Tag::Task); break;
                case Op::FromException: take(Tag::Error); push(Tag::Task); break;
                case Op::Cancellation: take(Tag::Error); push(Tag::Cancel); break;
                case Op::Wrapper: take(Tag::Token); take(Tag::Source); push(Tag::Task); break;
                case Op::Promise:
                    if (ins.op == 0x73) push(Tag::Task);
                    else take(Tag::Task);
                    break;
                case Op::Ready: take(Tag::Scalar); push(Tag::Task); break;
                case Op::TypeFromHandle: take(Tag::Handle); push(Tag::Runtime); break;
                case Op::TypeEqual: take(Tag::Runtime); take(Tag::Runtime); push(Tag::Int); break;
                case Op::SourceStatus: case Op::SourceResult:
                    take(Tag::Token); take(Tag::Source);
                    if (step.op == Op::SourceStatus) push(Tag::Int);
                    else if (!plain) push(Tag::Scalar);
                    break;
                case Op::Register:
                    take(Tag::Int); take(Tag::Token); take(Tag::Task); take(Tag::Action); take(Tag::Source);
                    break;
                case Op::Allocate:
                    if (ins.op == 0x73) push(Tag::Task);
                    else take(Tag::Task);
                    break;
                case Op::Initialize: take(Tag::Cancel); take(Tag::Int); take(Tag::Int); take(Tag::Task); break;
                case Op::SetFault: take(Tag::Error); take(Tag::Task); push(Tag::Int); break;
                case Op::SetCanceled: take(Tag::Error); take(Tag::Cancel); take(Tag::Task); push(Tag::Int); break;
                case Op::ContainsRefs: push(Tag::Int); break;
                case Op::Unreachable:
                    if (caller == Op::TypeEqual) {
                        take(Tag::Runtime); take(Tag::Runtime); push(Tag::Int);
                    } else if (caller == Op::Source && ins.op == 0x73) {
                        take(Tag::Int); push(Tag::Cancel);
                    } else if (caller == Op::Source) {
                        take(Tag::Cancel); push(Tag::Task);
                    } else if (caller == Op::FromException) take(Tag::Int);
                    else {
                        take(Tag::Large); take(Tag::Large); push(Tag::Int);
                    }
                    break;
                default: check(false);
                }
            }
        };

        void bind(Op op, const Method& m) {
            auto& body = b.plan.material_.at(static_cast<size_t>(op));
            auto& fn = body.fn;
            if (fn.method) {
                check(fn.method == &m);
                return;
            }
            check(m.il_size && m.il_size <= 256 && m.max_stack && m.has_sections == (op == Op::Source) &&
                  m.impl_flags == (op == Op::FromResult ? 0x100u : 0u));
            if (op == Op::Completed) {
                check(b.plain && core.owners.at(m.token) == b.task);
                fn = awaiter_detail::completed_body(core, m, false);
                b.plan.bytes_ += m.il_size;
                return;
            }
            if (op == Op::Source && !b.plain)
                metadata::validate_generic_method_constraints(core.pe, t, m.token, {scalar}, {});
            locals(op, m);
            fn.method = &m;
            fn.origin = &core.image;
            fn.owner = core.owners.at(m.token);
            decode(core, fn);
            check(!fn.code.empty());
            const Handler* handler = nullptr;
            if (op == Op::Source) {
                decode_handlers(core, fn);
                check(fn.handlers.size() == 1);
                handler = &fn.handlers.front();
                check(handler->catch_type == error && !handler->fault && handler->filter == UINT32_MAX &&
                      handler->end == handler->handler && handler->handler_end < fn.code.size());
            }
            b.plan.bytes_ += m.il_size;
            body.steps.resize(fn.code.size());
            std::vector<State> states(fn.code.size());
            states.front().live = true;
            bool catch_edge = false;
            for (size_t i = 0; i < fn.code.size(); ++i) {
                auto state = states[i];
                const auto& ins = fn.code[i];
                const auto arg = ins.operand;
                auto& step = body.steps[i];
                check(state.live && !ins.constraint && !ins.alignment && !ins.tail && !ins.read_only &&
                      (!ins.is_volatile || ins.op == 0x7e || ins.op == 0x80));
                const auto branch = [&](size_t pc) {
                    check(pc > i && pc < states.size());
                    if (handler && ins.op != 0xde) {
                        const auto region = [&](size_t n) {
                            return n >= handler->begin && n < handler->end ? 1u :
                                   n >= handler->handler && n < handler->handler_end ? 2u : 0u;
                        };
                        check(region(pc) == region(i) || (pc == i + 1 && pc == handler->begin && !state.height));
                    }
                    states[pc].merge(state);
                };
                switch (ins.op) {
                case 2: case 3: case 4:
                    state.push(argument(op, arg));
                    break;
                case 0x0f:
                    check(!arg && (op == Op::FromResult || op == Op::TypeFromHandle));
                    state.push(op == Op::FromResult ? Tag::PayloadAddress : Tag::HandleAddress);
                    break;
                case 6: case 7: case 8: case 9:
                    check(state.written & (1u << arg));
                    state.push(local(op, arg));
                    break;
                case 10: case 11: case 12: case 13:
                    state.take(local(op, arg));
                    state.written |= 1u << arg;
                    break;
                case 0x12: {
                    const auto tag = local(op, arg);
                    if (tag == Tag::Task) {
                        check(op == Op::FromResult && (state.written & (1u << arg)));
                        state.push(Tag::TaskAddress);
                    } else {
                        check((tag == Tag::Large || tag == Tag::Cancel) && i + 1 < fn.code.size() &&
                              fn.code[i + 1].op == 0xfe15);
                        state.push(tag == Tag::Cancel ? Tag::CancelAddress : Tag::LargeAddress);
                    }
                    break;
                }
                case 0x25: check(state.height); state.push(state.stack[state.height - 1]); break;
                case 0x26: static_cast<void>(state.pop()); break;
                case 0x28: case 0x6f: case 0x73:
                    step = call(op, ins);
                    if (step.op < Op::BodyCount) bind(step.op, *step.target);
                    if (step.op == Op::SourceResult) {
                        check(!catch_edge && handler && i >= handler->begin && i < handler->end);
                        State caught;
                        caught.live = true;
                        caught.written = state.written;
                        caught.push(Tag::Error);
                        states[handler->handler].merge(caught);
                        catch_edge = true;
                    }
                    state.invoke(op, ins, step, b.plain);
                    break;
                case 0x7b: case 0x7d: case 0x7e: case 0x80:
                    step.op = slot(op, ins);
                    switch (step.op) {
                    case Op::SourceToken: state.take(Tag::Value); state.push(Tag::Token); break;
                    case Op::SourceField: state.take(Tag::Source); state.take(Tag::Task); break;
                    case Op::TokenField: state.take(Tag::Token); state.take(Tag::Task); break;
                    case Op::CompletionAction: state.push(Tag::Action); break;
                    case Op::ResultField: state.take(Tag::Scalar); state.take(Tag::Task); break;
                    case Op::CancelField: state.take(Tag::Error); state.push(Tag::Cancel); break;
                    case Op::RuntimeType: state.take(Tag::HandleAddress); state.push(Tag::Runtime); break;
                    case Op::IntTasks: state.push(Tag::Array); break;
                    default:
                        if (ins.op == 0x80) state.take(Tag::Task);
                        else state.push(Tag::Task);
                    }
                    break;
                case 0x75:
                    check((op == Op::Source && arg == canceled) || (op == Op::TypeEqual && arg == runtime));
                    state.take(op == Op::Source ? Tag::Error : Tag::Runtime);
                    state.push(op == Op::Source ? Tag::Error : Tag::Runtime);
                    break;
                case 0x8c: case 0xd0: case 0xfe1c:
                    check(op == Op::FromResult);
                    if (ins.op == 0xd0 && arg == boolean) step.op = Op::BooleanType;
                    else if (ins.op == 0xd0 && arg == integer) step.op = Op::IntegerType;
                    else if (ins.op == 0xfe1c && arg == large) step.op = Op::LargeType;
                    else {
                        const auto rid = arg & mask;
                        check(arg >> 24 == 27 && rid && rid <= t.count(27) &&
                              Shape(core, t.blob(t.get(27, rid, 0))).end({0x1e, 0}));
                        step.op = Op::GenericType;
                    }
                    if (ins.op == 0x8c) state.take(Tag::Scalar);
                    state.push(ins.op == 0x8c ? Tag::Box : ins.op == 0xd0 ? Tag::Handle : Tag::Int);
                    break;
                case 0xe0:
                    check(state.height && (state.stack[state.height - 1] == Tag::PayloadAddress ||
                                           state.stack[state.height - 1] == Tag::TaskAddress));
                    break;
                case 0x47: case 0x49: case 0x4a: case 0x4b: case 0x4c:
                    state.take(Tag::PayloadAddress); state.push(Tag::Int); break;
                case 0x50: state.take(Tag::TaskAddress); state.push(Tag::Task); break;
                case 0x71:
                    check(arg == large);
                    state.take(Tag::PayloadAddress); state.push(Tag::Large);
                    break;
                case 0xfe15:
                    check(i && fn.code[i - 1].op == 0x12 && (op == Op::Ready ? arg == token_type : arg == large));
                    state.take(op == Op::Ready ? Tag::CancelAddress : Tag::LargeAddress);
                    state.written |= 1u << fn.code[i - 1].operand;
                    break;
                case 0x59: state.take(Tag::Int); state.take(Tag::Int); state.push(Tag::Int); break;
                case 0x9a: state.take(Tag::Int); state.take(Tag::Array); state.push(Tag::Task); break;
                case 0x2b: branch(ins.target); continue;
                case 0xde:
                    check(handler && i >= handler->begin && i < handler->handler_end &&
                          ins.target >= handler->handler_end && !state.height);
                    branch(ins.target);
                    continue;
                case 0x2c: case 0x2d: {
                    const auto tag = state.pop();
                    check(tag == Tag::Int || tag == Tag::Task || tag == Tag::Error ||
                          tag == Tag::Runtime || tag == Tag::Box);
                    branch(ins.target);
                    break;
                }
                case 0x33: case 0x34: {
                    const auto tag = state.pop();
                    check(tag == Tag::Int || (tag == Tag::Runtime && ins.op == 0x33));
                    state.take(tag);
                    branch(ins.target);
                    break;
                }
                case 0x2a:
                    if (op == Op::TypeFromHandle) state.take(Tag::Runtime);
                    else if (op == Op::TypeEqual) state.take(Tag::Int);
                    else if (op == Op::Cancellation) state.take(Tag::Cancel);
                    else if (op == Op::Source || op == Op::FromResult || op == Op::FromException) state.take(Tag::Task);
                    check(!state.height);
                    continue;
                default:
                    check(ins.op >= 0x15 && ins.op <= 0x20);
                    state.push(Tag::Int);
                }
                check(state.height <= m.max_stack);
                branch(i + 1);
            }
            check(catch_edge == (op == Op::Source));
        }
