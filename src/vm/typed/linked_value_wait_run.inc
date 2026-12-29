// The TaskValues entry owns the exception. Cache the dispatch state separately
// for each task so that a second observation restores the same original stack.
// These handles are local to this VM, just like exception_dispatch_.
std::map<uint32_t, uint32_t> awaited_dispatch_;
std::set<uint32_t> handled_task_holders_;

[[noreturn]] void dispatch_wait_fault(const Image& image, const Method& target, uint32_t id,
                                      uint32_t cause, Location site) {
    const auto& body = dispatch_body(site, image, false);
    if (&image != body.image || body.token != target.token || !cause || task_values_.get(id).fault != cause)
        site.error(3, "invalid awaited dispatch state");
    auto& capture = awaited_dispatch_[id];
    if (!capture) {
        Call call{};
        call.builtin = Builtin::ExceptionExtra;
        call.id = static_cast<uint32_t>(ExceptionOp::Capture);
        capture = exception_extra(call, {}, {{cause, Kind::Exception}}, site).bits;
    }
    if (exception_dispatch_.at(capture - 1).id != cause)
        site.error(3, "changed awaited dispatch state");
    DispatchObserver observe = nullptr;
#ifdef NOVACLR_BCL_AUDIT
    // Report the verified RestoreDispatchState call and throw instruction
    // from the executing EDI body, never the call to ValidateEnd.
    observe = [](const DispatchCode& code, const Instruction& ins) {
        const auto* sha = code.image->sha256.data();
        const bool throwing = ins.op == 0x7a;
        const auto token = throwing ? code.token : ins.operand;
        const auto& method = code.image->methods.at((token & 0xffffffu) - 1);
        priority_linked(sha, code.token, ins.il, throwing ? 0u : ins.operand, sha, token,
                        method.type.c_str(), method.name.c_str(), throwing ? "throw" : "service");
    };
#endif
    run_dispatch_body(body, capture, false, observe);
}

void run_value_wait(const LinkedValueRead& program, const Function& parent, const Instruction& call,
                    uint32_t id, Location site, size_t initial_depth) {
    using Op = LinkedValueRead::WaitOp;
    using Step = LinkedValueRead::WaitStep;
    const auto& image = *program.entry().origin;
    enum class Tag {
        Void, Number, Task, Token, Local, Properties, Address, Holder, List, Items, Info,
        Table, Text, Error, Null
    };
    struct Word {
        Tag tag = Tag::Void;
        uint32_t bits = 0;
    };
    using Args = std::array<Word, 3>;
    const auto require = [&](bool condition) {
        if (!condition) site.error(3, "invalid awaited task operation");
    };
    const auto number = [](uint32_t bits) { return Word{Tag::Number, bits}; };
    const auto task_flags = [&]() {
        const auto state = task_values_.get(id);
        const auto& status = program.status();
        if (state.pending) return 0u;
        if (state.canceled) return status.canceled;
        return state.fault ? status.fault : status.success;
    };
    const auto evaluate = [&](auto&& self, const Function& caller, const Instruction& entry, Step edge,
                              const Args& args, size_t depth) -> Word {
        if (frames_.size() + depth >= depth_) site.error(7, "value task wait depth");
        const auto op = edge.op;
        require(edge.target && op != Op::Unreachable);
        const Location here{caller.method->token, entry.il, &image};
#ifdef NOVACLR_BCL_AUDIT
        const auto event = [&](const char* action) {
            const auto* sha = image.sha256.data();
            priority_linked(sha, caller.method->token, entry.il, entry.operand, sha, edge.target->token,
                            edge.target->type.c_str(), edge.target->name.c_str(), action);
        };
        event(op < Op::BodyCount ? "enter" : "service");
#endif
        if (op >= Op::BodyCount) {
            switch (op) {
            case Op::Pump:
                require(args[0].tag == Tag::Task && args[0].bits == id &&
                        args[1].tag == Tag::Number && args[1].bits == UINT32_MAX &&
                        args[2].tag == Tag::Token && !args[2].bits);
                pump_task(id, site);
                if (task_values_.get(id).pending)
                    site.error(5, "pending task cannot block the current invocation");
                return number(1);
            case Op::AllocateCanceled:
                require(args[0].tag == Tag::Task && args[0].bits == id &&
                        task_values_.get(id).canceled && !task_values_.get(id).fault);
                return {Tag::Error, task_canceled_error(id, here).bits};
            case Op::GetTable:
                require(args[0].tag == Tag::Holder && args[0].bits == id);
                return {Tag::Table, id};
            case Op::SuppressInternal:
                require(args[0].tag == Tag::Holder && args[0].bits == id);
                observe_child(id);
                return {Tag::Void, 0};
            case Op::AsRef: case Op::Recast:
                require(args[0].tag == Tag::Address && args[0].bits == id);
                return args[0];
            case Op::As:
                require(args[0].tag == Tag::Properties);
                return args[0];
            default: here.error(3, "invalid task wait service");
            }
        }
#ifdef NOVACLR_BCL_AUDIT
        try {
#endif
            if (op == Op::Dispatch) {
                require(args[0].tag == Tag::Info && args[0].bits);
                observe_child(id);
                dispatch_wait_fault(image, *edge.target, id, args[0].bits, here);
            }
            const auto& body = program.wait(op);
            const auto& fn = body.fn;
            require(fn.method == edge.target && fn.origin == &image);
            std::array<Word, 8> stack{};
            std::array<Word, 3> locals{};
            size_t top = 0;
            const auto push = [&](Word word) {
                require(top < fn.method->max_stack && word.tag != Tag::Void);
                stack.at(top++) = word;
            };
            const auto pop = [&]() {
                require(top != 0);
                return stack.at(--top);
            };
            const auto take = [&](Tag tag) {
                const auto word = pop();
                require(word.tag == tag);
                return word.bits;
            };
            const auto properties = [&]() {
                const auto state = task_values_.get(id);
                return Word{Tag::Properties, state.fault || state.cancellation ? id : 0u};
            };
            for (size_t pc = 0; pc < fn.code.size();) {
                const auto step = body.steps.at(pc);
                const auto& ins = fn.code.at(pc++);
                if (!remaining_) throw ir::Error{7, fn.method->token, ins.il, "instruction limit", &image};
                --remaining_;
                switch (ins.op) {
                case 0: break;
                case 2: case 3: case 4: push(args.at(ins.operand)); break;
                case 6: case 7: case 8: push(locals.at(ins.operand)); break;
                case 10: case 11: case 12: locals.at(ins.operand) = pop(); break;
                case 0x12:
                    require(op == Op::Handle && !ins.operand);
                    push({Tag::Local});
                    break;
                case 0xfe15:
                    require(take(Tag::Local) == 0);
                    locals[0] = {Tag::Token};
                    break;
                case 0x14: push({Tag::Null}); break;
                case 0x25: require(top != 0); push(stack.at(top - 1)); break;
                case 0x26: pop(); break;
                case 0x72: push({Tag::Text, ins.operand}); break;
                case 0x2b: pc = ins.target; break;
                case 0x2c: case 0x2d:
                    if ((pop().bits != 0) == (ins.op == 0x2d)) pc = ins.target;
                    break;
                case 0x2e: case 0x31: case 0x37: {
                    const auto right = take(Tag::Number);
                    const auto left = take(Tag::Number);
                    if (ins.op == 0x2e ? left == right : ins.op == 0x37 ? left < right :
                        static_cast<int32_t>(left) <= static_cast<int32_t>(right)) pc = ins.target;
                    break;
                }
                case 0x5f: case 0xfe01: case 0xfe03: {
                    const auto right = take(Tag::Number);
                    const auto left = take(Tag::Number);
                    push(number(ins.op == 0x5f ? left & right : ins.op == 0xfe01 ? left == right : left > right));
                    break;
                }
                case 0x7c:
                    require(step.op == Op::Properties && take(Tag::Task) == id);
                    push({Tag::Address, id});
                    break;
                case 0x7b:
                    switch (step.op) {
                    case Op::Flags:
                        require(take(Tag::Task) == id);
                        push(number(task_flags()));
                        break;
                    case Op::Properties:
                        require(take(Tag::Task) == id);
                        push(properties());
                        break;
                    case Op::VolatileObject:
                        require(take(Tag::Address) == id);
                        push(properties());
                        break;
                    case Op::Holder:
                        require(take(Tag::Properties) == id);
                        push({Tag::Holder, task_values_.get(id).fault ? id : 0u});
                        break;
                    case Op::Errors:
                        require(take(Tag::Holder) == id && !task_values_.get(id).canceled);
                        push({Tag::List, id});
                        break;
                    case Op::Cause:
                        require(take(Tag::Holder) == id && task_values_.get(id).canceled);
                        push({Tag::Info, task_values_.get(id).fault});
                        break;
                    case Op::Handled:
                        require(take(Tag::Holder) == id);
                        push(number(handled_task_holders_.count(id) != 0));
                        break;
                    case Op::Size:
                        require(take(Tag::List) == id);
                        push(number(static_cast<uint32_t>(task_values_.errors(id).size())));
                        break;
                    case Op::Items:
                        require(take(Tag::List) == id);
                        push({Tag::Items, id});
                        break;
                    case Op::TableFlags:
                        // The binder verified TaskExceptionHolder.Finalize.
                        require(take(Tag::Table) == id);
                        push(number(0x00100000u));
                        break;
                    default: here.error(3, "invalid task wait field");
                    }
                    break;
                case 0x7d:
                    require(step.op == Op::Handled && take(Tag::Number) == 1 && take(Tag::Holder) == id);
                    handled_task_holders_.insert(id);
                    break;
                case 0xa3: {
                    const auto index = take(Tag::Number);
                    require(take(Tag::Items) == id);
                    const auto errors = task_values_.errors(id);
                    require(index < errors.size());
                    push({Tag::Info, errors.at(index)});
                    break;
                }
                case 0x28: case 0x6f: case 0x73: {
                    require(step.target != nullptr);
                    const size_t count = step.target->parameter_count +
                        ((step.target->flags & 0x10) || ins.op == 0x73 ? 0u : 1u);
                    Args child{};
                    require(count <= child.size() && count <= top);
                    for (auto i = count; i; --i) child.at(i - 1) = pop();
                    const auto result = self(self, fn, ins, step, child, depth + 1);
                    if (result.tag != Tag::Void) push(result);
                    break;
                }
                case 0x7a: {
                    const auto cause = take(Tag::Error);
                    require(!top && cause && task_values_.get(id).canceled);
                    observe_child(id);
#ifdef NOVACLR_BCL_AUDIT
                    const auto* sha = image.sha256.data();
                    priority_linked(sha, fn.method->token, ins.il, 0, sha, fn.method->token,
                                    fn.method->type.c_str(), fn.method->name.c_str(), "throw");
#endif
                    throw Raised{{6, fn.method->token, ins.il, exception_types_.at(cause - 1).reason, &image}, cause};
                }
                case 0x2a: {
                    const bool empty = op == Op::Handle || op == Op::Fail || op == Op::Guard ||
                                       op == Op::Mark || op == Op::Suppress;
                    require(top == (empty ? 0u : 1u));
                    if (op == Op::Handle) {
                        const auto state = task_values_.get(id);
                        require(!state.pending && !state.fault && !state.canceled);
                    }
#ifdef NOVACLR_BCL_AUDIT
                    event("return");
#endif
                    return empty ? Word{Tag::Void, 0} : pop();
                }
                default:
                    require(ins.op >= 0x15 && ins.op <= 0x20);
                    push(number(ins.operand));
                    break;
                }
            }
            here.error(3, "task wait falls through");
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            event("unwind");
            throw;
        }
#endif
    };
    const Step root{Op::Handle, program.wait(Op::Handle).fn.method};
    require(root.target && root.target->token == call.operand);
    evaluate(evaluate, parent, call, root, Args{{{Tag::Task, id}, number(0), {}}}, initial_depth);
}
