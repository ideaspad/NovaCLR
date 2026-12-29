// The scalar stored in a ValueTask is a bit pattern, not an object identity.
// All addresses below are private to one verified body. No VM pointer or
// reference into TaskValues is held while allocating or reading a source.
uint32_t run_value_material(const LinkedValueRead& program, const Function& parent, const Instruction& call,
                            Value value, uint64_t input, bool convert, Location site, size_t initial_depth) {
    using Op = LinkedValueRead::MaterialOp;
    using Step = LinkedValueRead::MaterialStep;
    using Args = std::array<uint64_t, 5>;
    const auto& image = *program.entry().origin;
    const auto* family = async_scalar(program.owner());
    const auto require = [&](bool condition) {
        if (!condition) site.error(3, "invalid value task conversion");
    };
    const bool plain = program.owner() == Type{Kind::ValueTaskInt, 1};
    require(plain || (family && (family->wide() || family->element == 2 || family->element == 8)));
    const auto width = plain ? 0u : family->wide() ? 8u : family->element == 2 ? 1u : 4u;
    const auto id = convert ? value.bits : 0u;
    const auto word = [&](uint64_t bits) {
        require(bits <= UINT32_MAX);
        return static_cast<uint32_t>(bits);
    };
    const auto service = [&](Op op, const Args& args, Location here) -> uint64_t {
        switch (op) {
        case Op::ContainsRefs:
            // Recursive CoreLib intrinsic. Only closed non-reference scalars
            // have a projection in this graph.
            return 0;
        case Op::SourceStatus: {
            require(id && args[0] == id && args[1] == id);
            const auto state = task_values_.get(id);
            const auto& status = program.status();
            if (state.pending) return status.pending_source;
            if (state.canceled) return status.canceled_source;
            return state.fault ? status.fault_source : status.success_source;
        }
        case Op::SourceResult: {
            require(id && args[0] == id && args[1] == id && !task_values_.get(id).pending);
            consume_value_source(value, false, here);
            const auto result = task_result(id, plain ? Kind::Void : family->payload.kind, true, here);
            return uint64_t{result.bits} | (uint64_t{result.high} << 32);
        }
        case Op::Register: {
            const auto child = word(args[2]);
            require(id && args[0] == id && args[1] && args[3] == id && !args[4]);
            consume_value_source(value, true, here);
            register_async_wait(id, {{}, {}, child, false, false, 0, true}, here);
            return 0;
        }
        case Op::Allocate: case Op::Initialize:
            // Base Task construction reserves an invocation-local scheduler
            // identity. Task<T>'s original constructor writes the result.
            require(!args[0] && !args[1] && !args[2] && !args[3]);
            return task_values_.pending();
        case Op::SetFault:
            require(args[1] && args[1] <= exception_types_.size());
            return task_values_.complete(word(args[0]), 0, word(args[1]));
        case Op::SetCanceled:
            require(is_cancellation_error(word(args[2])) && cancellation_token(word(args[2])) == args[1]);
            return task_values_.complete(word(args[0]), 0, word(args[2]), true, word(args[1]));
        default: here.error(5, "unsupported value task service");
        }
    };
    const auto evaluate = [&](auto&& self, const Function& caller, const Instruction& entry,
                              Step edge, Args args, size_t depth) -> uint64_t {
        if (frames_.size() + depth >= depth_) site.error(7, "value task conversion depth");
        const auto op = edge.op;
        const Location here{caller.method->token, entry.il, &image};
        require(edge.target != nullptr);
        if (op == Op::Unreachable) here.error(5, "unsupported value task conversion branch");
#ifdef NOVACLR_BCL_AUDIT
        const auto event = [&](const char* action) {
            const auto* sha = image.sha256.data();
            priority_linked(sha, caller.method->token, entry.il, entry.operand, sha, edge.target->token,
                            edge.target->type.c_str(), edge.target->name.c_str(), action);
        };
        event(op < Op::BodyCount ? "enter" : "service");
#endif
        if (op >= Op::BodyCount) return service(op, args, here);
#ifdef NOVACLR_BCL_AUDIT
        try {
#endif
            const auto& body = program.material(op);
            const auto& fn = body.fn;
            require(fn.method == edge.target);
            if (op == Op::Completed) {
                const auto result = run_value_completed(fn, Kind::TaskValue, here);
#ifdef NOVACLR_BCL_AUDIT
                event("return");
#endif
                return result.bits;
            }
            Args stack{};
            std::array<uint64_t, 4> locals{};
            size_t top = 0;
            const auto push = [&](uint64_t bits) { stack.at(top++) = bits; };
            const auto pop = [&]() { return stack.at(--top); };
            uint32_t source = 0, token = 0;
            for (size_t pc = 0; pc < fn.code.size();) {
                const auto& step = body.steps[pc];
                const auto& ins = fn.code[pc++];
                if (!remaining_) throw ir::Error{7, fn.method->token, ins.il, "instruction limit", &image};
                --remaining_;
                switch (ins.op) {
                case 2: case 3: case 4: case 0x0f:
                    push(args.at(ins.operand));
                    break;
                case 6: case 7: case 8: case 9:
                    push(locals.at(ins.operand));
                    break;
                case 10: case 11: case 12: case 13:
                    locals.at(ins.operand) = pop();
                    break;
                case 0x12: push(ins.operand); break;
                case 0x25: push(stack.at(top - 1)); break;
                case 0x26: static_cast<void>(pop()); break;
                case 0x28: case 0x6f: case 0x73: {
                    Args child{};
                    const auto first = ins.op == 0x73 ? 1u : 0u;
                    const auto count = step.target->parameter_count + ((step.target->flags & 0x10u) ? 0u : 1u);
                    for (auto index = count; index > first; --index) child.at(index - 1) = pop();
                    if (step.op == Op::Register)
                        require(child[0] == source && child[2] == args[0] && child[3] == token);
                    uint64_t result = 0;
                    try {
                        result = self(self, fn, ins, step, child, depth + 1);
                    } catch (const Raised& raised) {
                        // The source read is a VM service. Only its managed
                        // failure enters the decoded catch. Never intercept a
                        // budget, verification, or infrastructure error.
                        if (step.op != Op::SourceResult || op != Op::Source || !raised.id) throw;
                        const auto& handler = fn.handlers.at(0);
                        if (pc - 1 < handler.begin || pc - 1 >= handler.end) throw;
                        top = 0;
                        push(raised.id);
                        pc = handler.handler;
                        break;
                    }
                    if (!first && (step.op == Op::Allocate || step.op == Op::Initialize ||
                                   step.op == Op::Promise)) {
                        require(!args[0] && result);
                        args[0] = result;
                    } else if (step.op != Op::Register && !(plain && step.op == Op::SourceResult)) push(result);
                    break;
                }
                case 0x7b: case 0x7d: case 0x7e: case 0x80:
                    switch (step.op) {
                    case Op::SourceToken: require(pop() == id && id); push(id); break;
                    case Op::SourceField: source = word(pop()); require(pop() == args[0] && source == id); break;
                    case Op::TokenField: token = word(pop()); require(pop() == args[0] && token == id); break;
                    case Op::CompletionAction: push(ins.operand); break;
                    case Op::ResultField: {
                        const auto bits = pop();
                        const auto task = word(pop());
                        require(task == args[0] && bits == args[1] &&
                                task_values_.complete(task, static_cast<uint32_t>(bits), 0, false, 0,
                                                      static_cast<uint32_t>(bits >> 32)));
                        break;
                    }
                    case Op::CancelField: {
                        const auto cause = word(pop());
                        require(is_cancellation_error(cause));
                        push(cancellation_token(cause));
                        break;
                    }
                    case Op::RuntimeType:
                        // ldarga of RuntimeTypeHandle carried its type identity.
                        require(top && stack[top - 1] == args[0]);
                        break;
                    case Op::IntTasks: require(family->element == 8); push(ins.operand); break;
                    case Op::TrueTask: case Op::FalseTask:
                        require(family->element == 2);
                        push(task_values_.from_boolean(step.op == Op::TrueTask ? 1u : 0u));
                        break;
                    case Op::DefaultTask:
                        require(!args[0]);
                        push(task_values_.from_scalar(*family, 0, 0));
                        break;
                    default: here.error(5, "unsupported value task static field");
                    }
                    break;
                case 0x75: {
                    const auto obj = word(pop());
                    push(op == Op::TypeEqual || is_cancellation_error(obj) ? obj : 0u);
                    break;
                }
                case 0x8c:
                    // A box of a non-nullable scalar is always non-null. The
                    // verifier permits only a truth test on that box.
                    static_cast<void>(pop());
                    push(1);
                    break;
                case 0xd0:
                    push(step.op == Op::BooleanType ? 2 : step.op == Op::IntegerType ? 8 : family->element);
                    break;
                case 0xfe1c: push(step.op == Op::LargeType ? 16u : width); break;
                case 0xe0: break;
                case 0x47: case 0x49: case 0x4a: case 0x4b: case 0x4c: {
                    const auto size = ins.op == 0x47 ? 1u : ins.op == 0x49 ? 2u : ins.op == 0x4c ? 8u : 4u;
                    require(width == size);
                    const auto bits = pop();
                    push(size == 1 ? bits & 0xffu : size == 2 ? bits & 0xffffu :
                         size == 4 ? bits & UINT32_MAX : bits);
                    break;
                }
                case 0x50: push(locals.at(word(pop()))); break;
                case 0xfe15:
                    require(op == Op::Ready);
                    locals.at(word(pop())) = 0;
                    break;
                case 0x59: {
                    const auto right = word(pop());
                    push(word(pop()) - right);
                    break;
                }
                case 0x9a: {
                    const auto index = word(pop());
                    require(pop() && index < 10 && family->element == 8);
                    push(task_values_.from_result(index - 1u));
                    break;
                }
                case 0x2b: case 0xde: pc = ins.target; break;
                case 0x2c: case 0x2d:
                    if ((pop() != 0) == (ins.op == 0x2d)) pc = ins.target;
                    break;
                case 0x33: case 0x34: {
                    const auto right = pop();
                    const auto left = pop();
                    if (ins.op == 0x33 ? left != right : left >= right) pc = ins.target;
                    break;
                }
                case 0x2a: {
                    const bool ctor = op == Op::Promise || op == Op::Wrapper || op == Op::Ready;
                    require(top == (ctor ? 0u : 1u));
                    if (ctor) require(args[0] && task_values_.get(word(args[0])).pending == (op != Op::Ready));
#ifdef NOVACLR_BCL_AUDIT
                    event("return");
#endif
                    return ctor ? args[0] : pop();
                }
                default:
                    require(ins.op >= 0x15 && ins.op <= 0x20);
                    push(ins.operand);
                }
            }
            here.error(3, "value task conversion falls through");
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            event("unwind");
            throw;
        }
#endif
    };
    const auto op = convert ? Op::Source : plain ? Op::Completed : Op::FromResult;
    const Step root{op, program.material(op).fn.method};
    const Args args{input, id};
    const auto result = word(evaluate(evaluate, parent, call, root, args, initial_depth));
    require(result != 0);
    return result;
}
