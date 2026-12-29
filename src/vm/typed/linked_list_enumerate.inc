        // Use the same verified Add / Insert / Grow bodies as direct calls.
        // Resolve the current storage only after user code has returned.
        void nested(const Instruction& site, uint32_t depth, bool grow, uint32_t index, uint32_t value) {
            const auto& method = list.target();
            if (depth >= options.max_depth) {
                fail(7, method, site.il, "list range call depth");
                return;
            }
            const auto start = grow ? LinkedListAdd::Grow : LinkedListAdd::Add;
            const auto& child = plan.add ? *plan.add->bodies_[start].fn.method : plan.insert->target();
            const ir::Instruction call_site{ir::Op::Call, site.il, 0, 0, child.parameter_count, 0, site.operand};
            if (options.on_safepoint) options.on_safepoint(options.user, method, call_site, depth);
            if (options.on_call) options.on_call(options.user, method, call_site, child);
            event(method, site, child, "enter");
            auto child_options = options;
            child_options.budget = cursor ? cursor->remaining : options.budget - result.steps;
            interp::Result outcome;
            if (plan.add) {
                auto storage = lists->add_storage(receiver);
                outcome = plan.add->run_entry(&storage, static_cast<int32_t>(value), child_options, trace,
                                               start, depth + 1);
            } else {
                const auto& single = *plan.insert;
                outcome = single.insertion_->execute(single, *lists, receiver, static_cast<int32_t>(index),
                                                     static_cast<int32_t>(value), Kind::Null, 0, nullptr,
                                                     child_options, trace, nullptr, depth + 1);
            }
            require(outcome.steps <= child_options.budget, "invalid range child budget");
            if (cursor) cursor->remaining -= outcome.steps;
            result.steps += outcome.steps;
            event(method, site, child, outcome.status ? "unwind" : "return");
            if (cursor && trace) cursor->flush(*trace);
            if (outcome.status == 6 && cursor) cursor->raise(plan.insert ? *plan.insert : list, outcome);
            if (outcome.status) fail(outcome.status, *outcome.method, outcome.il_offset, outcome.reason);
        }

        // Validate the evaluation stack and both successors of the loop
        // before running the original instructions with a live iterator.
        // All incoming edges to a block carry an empty evaluation stack.
        uint32_t enumerate(uint32_t index, uint32_t depth) {
            const auto& fn = list.body_;
            const auto& method = list.target();
            const auto& eh = fn.handlers[0];
            enum class Value { Self, Source, Cursor, Index, One, Next, Item, More };
            struct Cell { Value type; uint32_t bits; };
            std::array<Cell, stack_limit> stack{};
            size_t top = 0, resume = 0, test = 0;
            const auto push = [&](Value type, uint32_t bits = 0) {
                require(top < method.max_stack, "list enumerator stack overflow");
                stack[top++] = {type, bits};
            };
            const auto pop = [&](Value type) {
                require(top && stack[top - 1].type == type, "invalid list enumerator operand");
                return stack[--top].bits;
            };
            bool stored = false, advanced = false;
            std::exception_ptr pending;
            uint32_t local = 0;
            auto pc = plan.fallback;
            while (pc < fn.code.size()) {
                const auto& ins = fn.code[pc++];
                const bool in_try = pc > eh.begin && pc <= eh.end;
                const bool cleanup = pc > eh.handler && pc <= eh.handler_end;
                if (binder) {
                    if (pc - 1 == eh.begin || pc - 1 == test || pc - 1 == eh.handler || pc - 1 == eh.handler_end)
                        require(!top && stored, "invalid list enumerator join");
                } else {
                    if (!cursor->remaining) return fail(7, method, ins.il, "list enumerator instruction budget");
                    --cursor->remaining;
                    ++result.steps;
                }
                switch (ins.op) {
                case 0x02:
                    require(in_try && !top, "invalid range mutation target");
                    push(Value::Self);
                    break;
                case 0x03: case 0x04:
                    if (ins.op == 3 && !list.append()) {
                        require(in_try, "invalid range index load");
                        push(Value::Index, index);
                    } else {
                        require(pc == plan.fallback + 1 && ins.op == (list.append() ? 3u : 4u),
                                "invalid range source load");
                        push(Value::Source);
                    }
                    break;
                case 0x08:
                    require(stored && ins.operand == 2 && (in_try || cleanup), "uninitialized list enumerator");
                    push(Value::Cursor, local);
                    break;
                case 0x0c:
                    require(!stored && ins.operand == 2 && pc == eh.begin, "invalid list enumerator store");
                    local = pop(Value::Cursor);
                    stored = true;
                    break;
                case 0x25:
                    require(top && stack[top - 1].type == Value::Index, "invalid list enumerator duplicate");
                    push(Value::Index, stack[top - 1].bits);
                    break;
                case 0x17:
                    require(in_try && !list.append(), "invalid list enumerator constant");
                    push(Value::One, ins.operand);
                    break;
                case 0x58: {
                    const auto one = pop(Value::One);
                    require(one == 1, "wrong insertion increment");
                    push(Value::Next, pop(Value::Index) + one);
                    break;
                }
                case 0x10:
                    require(in_try && !list.append() && ins.operand == 1 && !advanced, "invalid range index store");
                    index = pop(Value::Next);
                    advanced = true;
                    break;
                case 0x2b:
                    require(pc == eh.begin + 1 && !top && ins.target > pc && ins.target < eh.end &&
                            fn.code[ins.target].op == 8, "invalid list enumerator loop entry");
                    test = ins.target;
                    if (!binder) pc = test;
                    break;
                case 0x2d: {
                    const auto more = pop(Value::More);
                    require(in_try && !top && ins.target == eh.begin + 1 && pc > test &&
                            pc < eh.end && fn.code[pc].op == 0xde, "invalid list enumerator loop");
                    if (!binder && more) pc = ins.target;
                    break;
                }
                case 0x2c: {
                    const auto present = pop(Value::Cursor);
                    require(cleanup && !top && ins.target + 1 == eh.handler_end &&
                            fn.code[ins.target].op == 0xdc, "invalid list enumerator cleanup guard");
                    if (!binder && !present) pc = ins.target;
                    break;
                }
                case 0xde:
                    require(pc == eh.end && ins.target == eh.handler_end && !top && !pending,
                            "invalid list enumerator exit");
                    resume = ins.target;
                    pc = eh.handler;
                    break;
                case 0xdc:
                    require(pc == eh.handler_end && !top, "invalid list enumerator endfinally");
                    if (pending) std::rethrow_exception(pending);
                    pc = resume;
                    break;
                case 0x2a:
                    require(pc == fn.code.size() && !top && !pending, "invalid list enumerator return");
                    return 0;
                case 0x28: case 0x6f: {
                    const auto edge = std::find_if(plan.slots.begin(), plan.slots.end(),
                        [&](const Edge& candidate) { return candidate.site == &ins; });
                    require(edge != plan.slots.end(), "unbound list enumerator call");
                    const auto slot = static_cast<Slot>(edge - plan.slots.begin());
                    try {
                        if (slot == Put) {
                            const auto item = pop(Value::Item);
                            const auto at = list.append() ? 0u : pop(Value::Index);
                            pop(Value::Self);
                            require(in_try && pc == test && !top && advanced != list.append(),
                                    "invalid list enumerator mutation");
                            advanced = false;
                            if (!binder) {
                                nested(ins, depth, false, at, item);
                                if (result.status) return 0;
                            }
                            break;
                        }
                        if (slot == Open) {
                            pop(Value::Source);
                            require(pc < eh.begin && !stored, "invalid list enumerator acquisition");
                        } else {
                            pop(Value::Cursor);
                            require(slot == Close ? cleanup : in_try, "list cursor call outside protected region");
                            if (slot == Move) require(pc == test + 2, "invalid list enumerator test");
                            if (slot == Current) require(pc < test, "invalid list enumerator current");
                        }
                        uint32_t value = 0;
                        if (!binder) {
                            event(method, ins, *edge->method, "service");
                            // One query advance can invoke many predicates and re-enter
                            // managed code. Preserve the real MoveNext service site.
                            const bool query = trace && slot == Move && source == Kind::IntEnumerable;
                            if (query) event(method, ins, *edge->method, "iterator");
                            if (trace) cursor->flush(*trace);
                            try {
                                value = static_cast<uint32_t>(cursor->invoke(static_cast<Enumeration::Action>(slot), ins));
                            } catch (...) {
                                if (query) event(method, ins, *edge->method, "iterator-unwind");
                                throw;
                            }
                            if (query) event(method, ins, *edge->method, "iterator-return");
                        }
                        if (slot == Open) push(Value::Cursor, value);
                        if (slot == Current) push(Value::Item, value);
                        if (slot == Move) push(Value::More, value);
                    } catch (const ir::Error& error) {
                        if (error.status != 6 || !in_try) throw;
                        pending = std::current_exception();
                    } catch (const std::bad_alloc&) {
                        throw;
                    } catch (...) {
                        if (binder || !in_try) throw;
                        pending = std::current_exception();
                    }
                    if (pending && in_try) {
                        top = 0;
                        pc = eh.handler;
                    }
                    break;
                }
                default: throw metadata::ParseError{5, 0, "unsupported list enumerator instruction"};
                }
            }
            throw metadata::ParseError{5, 0, "missing list enumerator return"};
        }
