    // A closed cursor is a value. bits owns the immutable multicast snapshot
    // already visited by the GC. high is null or an entry in that same list,
    // and index stores the actual Int32 field, including the initial -1.
    Value run_delegate_iteration(const LinkedDelegateIteration& graph, LinkedDelegateIteration::Part part,
                                 Value& cursor, Value first, Value second, Location site, size_t depth) {
        using Graph = LinkedDelegateIteration;
        const auto& fn = graph.bodies.at(part);
        if (frames_.size() + depth >= depth_) site.error(7, "invocation list depth limit");
        std::array<Value, 3> stack{};
        std::array<Value, 2> locals{};
        size_t height = 0;
        const auto push = [&](Value value) { stack.at(height++) = value; };
        const auto pop = [&]() {
            if (!height) site.error(3, "invocation list stack underflow");
            return stack.at(--height);
        };
        const auto reference = [&](Value value) {
            if (value.bits && (value.kind != Kind::Delegate || delegates_.type(value.bits) != graph.delegate_type))
                site.error(3, "mismatched invocation list delegate");
            return Value{value.bits, Kind::Delegate};
        };
        const auto address = [](Value value) { return value.kind == Kind::DelegateEnumeratorAddress; };
        if (part == Graph::Equal && second.bits) site.error(3, "unexpected invocation list comparison");
        for (size_t pc = 0; pc < fn.code.size();) {
            const auto& op = fn.code[pc++];
            if (!remaining_) throw ir::Error{7, fn.method->token, op.il, "instruction limit", fn.origin};
            --remaining_;
#ifdef NOVACLR_BCL_AUDIT
            const auto event = [&](const Method& callee, const char* state) {
                const auto* digest = fn.origin->sha256.data();
                priority_linked(digest, fn.method->token, op.il, op.operand, digest, callee.token,
                                callee.type.c_str(), callee.name.c_str(), state);
            };
#endif
            switch (op.op) {
            case 2: push(first); break;
            case 3: push(second); break;
            case 6: case 7: push(locals.at(op.operand)); break;
            case 0x0a: case 0x0b: locals.at(op.operand) = pop(); break;
            case 0x14: push({0, Kind::Null}); break;
            case 0x15: case 0x16: case 0x17: push({op.operand, Kind::I32}); break;
            case 0x25: push(stack.at(height - 1)); break;
            case 0x26: pop(); break;
            case 0x2b: pc = op.target; break;
            case 0x2c: if (!pop().bits) pc = op.target; break;
            case 0x2d: if (pop().bits) pc = op.target; break;
            case 0x37: {
                const auto right = pop();
                if (pop().bits < right.bits) pc = op.target;
                break;
            }
            case 0x58: {
                const auto right = pop();
                push({pop().bits + right.bits, Kind::I32});
                break;
            }
            case 0xfe01: {
                const auto right = pop();
                push(Value::number(pop().bits == right.bits));
                break;
            }
            case 0x71:
                if (!address(pop())) site.error(3, "invalid invocation list copy");
                push(cursor);
                break;
            case 0x7b: {
                const auto owner = pop();
                if (op.operand == graph.list || op.operand == graph.length) {
                    const auto id = reference(owner).bits;
                    if (!id) site.error(3, "missing multicast source");
                    const auto length = delegates_.invocation_count(id);
                    // A single-target delegate has a null _invocationList.
                    // An array view keeps the owner handle and cannot escape.
                    if (op.operand == graph.list) push({length > 1 ? id : 0u, Kind::ObjectArray});
                    else push({length, Kind::I32});
                } else {
                    if (!address(owner)) site.error(3, "invalid invocation list read");
                    if (op.operand == graph.current) push({cursor.high, Kind::Delegate});
                    else if (op.operand == graph.source) push({cursor.bits, Kind::Delegate});
                    else if (op.operand == graph.index) push({cursor.index, Kind::I32});
                    else site.error(3, "unknown invocation list field");
                }
                break;
            }
            case 0x7c:
                if (!address(pop()) || op.operand != graph.current) site.error(3, "invalid current address");
                push({op.operand, Kind::ReferenceAddress});
                break;
            case 0xfe15:
                if (pop().bits != graph.current) site.error(3, "invalid invocation list initialization");
                cursor.high = 0;
                break;
            case 0x7d: {
                const auto value = pop();
                if (!address(pop())) site.error(3, "invalid invocation list write");
                if (op.operand == graph.current) cursor.high = reference(value).bits;
                else if (op.operand == graph.source) cursor.bits = reference(value).bits;
                else if (op.operand == graph.index) cursor.index = value.bits;
                else site.error(3, "unknown invocation list destination");
                break;
            }
            case 0x6d: push({pop().bits, Kind::I32}); break;
            case 0x75: {
                const auto value = pop();
                push({value.kind == Kind::ObjectArray ? value.bits : 0u, Kind::ObjectArray});
                break;
            }
            case 0x8c: push(reference(pop())); break; // box of a closed reference type
            case 0x9a: {
                const auto index = pop().bits;
                const auto array = pop();
                if (array.kind != Kind::ObjectArray || !array.bits || index >= delegates_.invocation_count(array.bits))
                    site.error(3, "invalid invocation list array element");
                push(reference({delegates_.invocation_at(array.bits, index), Kind::Delegate}));
                break;
            }
            case 0x28: case 0x73: {
                if (op.operand >> 24 == 43) {
                    // Both checked Unsafe.As MethodSpecs reinterpret a managed
                    // reference. No ordinary BCL method is replaced here.
                    push(reference(pop()));
#ifdef NOVACLR_BCL_AUDIT
                    event(*graph.as, "service");
#endif
                    break;
                }
                const auto target = op.op == 0x73 ? Graph::Construct :
                    op.operand == graph.bodies[Graph::GetAt].method->token ? Graph::GetAt : Graph::Equal;
                const auto arg = pop();
                const auto owner = target == Graph::Construct ? Value{0, Kind::DelegateEnumeratorAddress} : pop();
#ifdef NOVACLR_BCL_AUDIT
                const auto& callee = *graph.bodies[target].method;
                event(callee, "enter");
                try {
#endif
                    const auto value = run_delegate_iteration(graph, target, cursor, owner, arg, site, depth + 1);
                    push(target == Graph::Construct ? cursor : value);
#ifdef NOVACLR_BCL_AUDIT
                } catch (...) {
                    event(callee, "unwind");
                    throw;
                }
                event(callee, "return");
#endif
                break;
            }
            case 0x2a:
                if (height != (part == Graph::Construct ? 0u : 1u)) site.error(3, "invalid invocation list return");
                return height ? pop() : Value{};
            default: site.error(3, "unreachable invocation list operation");
            }
        }
        site.error(3, "invocation list fell through");
    }

    void delegate_iteration_call(Frame& frame, const Instruction& ins, const Call& call, Value receiver,
                                 const std::vector<Value>& args, Location site) {
        const auto* graph = plan_.dependencies ? plan_.dependencies->delegate_iteration(*plan_.image, ins.operand)
                                               : nullptr;
        if (!graph || !graph->matches(call) || ins.op != 0x28 || ins.tail || ins.constraint ||
            args.size() != call.signature.parameters.size()) site.error(3, "invalid invocation list site");
        const bool factory = graph->entry == LinkedDelegateIteration::Factory;
        if (!factory && (receiver.kind != Kind::DelegateEnumeratorAddress || receiver.read_only))
            site.error(3, "invalid invocation list receiver");
        Value fresh{0, Kind::DelegateEnumerator};
        auto& cursor = factory ? fresh : slot(receiver, site);
        if (cursor.kind != Kind::DelegateEnumerator ||
            (cursor.bits && delegates_.type(cursor.bits) != graph->delegate_type))
            site.error(3, "wrong invocation list snapshot");
#ifdef NOVACLR_BCL_AUDIT
        const auto& root = graph->root();
        linked_event(frame, ins, *root.origin, *root.method, "enter");
        try {
#endif
            frame.stack.push_back(run_delegate_iteration(*graph, graph->entry, cursor,
                                                          factory ? args.at(0) : receiver, {}, site, 0));
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            linked_event(frame, ins, *root.origin, *root.method, "unwind");
            throw;
        }
        linked_event(frame, ins, *root.origin, *root.method, "return");
        priority_trace(root.method->type.c_str(), root.method->name.c_str(), frame.function->method->token,
                       ins.il, 0x20000u, root.method->token);
#endif
    }
