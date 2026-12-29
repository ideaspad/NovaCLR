// Included in ArrayMove::Execution. Verify every successor of both Buffer
// bodies and the backwards ClearWithReferences loop. Branches, batch sizes,
// direction and the tail stores all come from the loaded CoreLib.
Word transfer(Op op, uint32_t depth, const Args& input) {
    const auto& fn = plan.bodies[op];
    const auto& method = *fn.method;
    const bool clearing = op == ClearRefs;
    constexpr auto word = sizeof(gc::RefSlot);
    require(references && (clearing || op == Bulk || op == Batch), "invalid tracked array transfer");
    auto args = input;
    if (clearing) {
        require(args[0].tag == Tag::WordAddress && args[1].tag == Tag::WordCount, "invalid word range");
        args[1].tag = Tag::Native;
    } else {
        require(args[0].tag == Tag::To && args[1].tag == Tag::From && args[2].tag == Tag::ByteCount,
                "invalid barrier range");
        args[2].tag = Tag::Native;
    }

    struct State {
        std::array<Word, stack_limit> stack{};
        size_t top = 0;
        bool poll = false;
        bool reached = false;
    } state;
    std::vector<State> incoming;
    std::vector<size_t> pending;
    const auto merge = [&](size_t index) {
        require(index < fn.code.size(), "invalid barrier successor");
        auto& old = incoming[index];
        if (!old.reached) {
            old = state;
            old.reached = true;
            pending.push_back(index);
        } else {
            require(old.top == state.top && old.poll == state.poll, "invalid barrier stack join");
            for (size_t i = 0; i < old.top; ++i)
                require(old.stack[i].tag == state.stack[i].tag, "incompatible barrier stack");
        }
    };
    if (binder) {
        incoming.resize(fn.code.size());
        merge(0);
    }
    const auto push = [&](Tag tag, uintptr_t bits = 0) {
        require(state.top < method.max_stack && tag != Tag::Empty, "invalid barrier push");
        state.stack[state.top++] = {tag, bits};
    };
    const auto take = [&](Tag tag) {
        require(state.top && state.stack[state.top - 1].tag == tag, "invalid barrier operand");
        return state.stack[--state.top].bits;
    };
    const auto byref = [&] {
        require(state.top, "missing barrier address");
        const auto address = state.stack[--state.top];
        require(address.tag == Tag::From || address.tag == Tag::To, "invalid barrier address");
        return address;
    };

    size_t pc = 0;
    bool returned = false;
    while (binder ? !pending.empty() : pc < fn.code.size()) {
        if (binder) {
            pc = pending.back();
            pending.pop_back();
            state = incoming[pc];
        }
        const auto& ins = fn.code[pc++];
        if (result.steps >= options.budget) return fail(method, ins, "reference transfer instruction budget");
        ++result.steps;
        require(!ins.constraint && !ins.tail && !ins.alignment && !ins.read_only && !ins.is_volatile &&
                (!state.poll || ins.op == 0x28), "invalid barrier instruction");
        const auto slot = ins.operand;
        bool next = true;
        const auto branch = [&](bool taken) {
            require(!state.top && ins.target < fn.code.size(), "invalid barrier branch");
            if (binder) merge(ins.target);
            else if (taken) pc = ins.target;
        };
        switch (ins.op) {
        case 0x02: case 0x03: case 0x04:
            require(slot < method.parameter_count, "invalid barrier argument");
            push(args[slot].tag, args[slot].bits);
            break;
        case 0x10:
            require((op == Batch || (clearing && slot == 1)) && slot < method.parameter_count,
                    "invalid barrier argument store");
            args[slot].bits = take(args[slot].tag);
            break;
        case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
        case 0x1a: case 0x1e: case 0x1f: case 0x20:
            push(Tag::Constant, slot);
            break;
        case 0xd3:
            push(Tag::Native, static_cast<uintptr_t>(static_cast<int32_t>(take(Tag::Constant))));
            break;
        case 0x2b: case 0x38:
            branch(true);
            next = false;
            break;
        case 0x2c:
            branch(!take(Tag::Constant));
            break;
        case 0x34: case 0x35: case 0x37: case 0x41: {
            const auto rhs = take(Tag::Native);
            const auto lhs = take(Tag::Native);
            branch(ins.op == 0x35 ? lhs > rhs : ins.op == 0x37 ? lhs < rhs : lhs >= rhs);
            break;
        }
        case 0x59: {
            const auto rhs = take(Tag::Native);
            const auto lhs = take(Tag::Native);
            require(binder || lhs >= rhs, "negative barrier remainder");
            push(Tag::Native, binder ? 0 : lhs - rhs);
            break;
        }
        case 0xdf: {
            require(clearing && !take(Tag::Native), "nonzero root word store");
            const auto at = take(Tag::WordAddress);
            if (!binder) {
                extent(Tag::To, at, word);
                if (destination.objects) {
                    require(!destination.tracked && !(at % word), "invalid reference destination");
                    destination.objects->set_object_element(destination.id, static_cast<int32_t>(at / word),
                                                            {0, Kind::Null});
                } else {
                    require(destination.tracked, "untracked clear destination");
                    destination.tracked->transfer_root_words(destination.id, at, 0, 0, word);
                }
                ++stores;
            }
            break;
        }
        case 0x28: {
            const auto edge = binder ? binder->edge(slot) : plan.edges.at(slot);
            require(edge.method && (!state.poll || edge.op == FastPoll), "missing barrier poll");
            if (edge.op == Batch) {
                require(op == Bulk, "unexpected barrier recursion");
                Args values{};
                values[2] = {Tag::ByteCount, take(Tag::Native)};
                values[1] = {Tag::From, take(Tag::From)};
                values[0] = {Tag::To, take(Tag::To)};
                const auto value = call(method, ins, edge.op, depth, values);
                if (result.status) return {};
                require(value.tag == Tag::Empty, "nonvoid batch transfer");
                break;
            }
            event(method, ins, *edge.method, "service");
            switch (edge.op) {
            case Equal: case Distance: {
                require(op == Batch, "unexpected barrier distance");
                const auto to = take(Tag::To);
                const auto from = take(Tag::From);
                const auto distance = source.same(destination) ? to - from : UINTPTR_MAX;
                if (edge.op == Equal) push(Tag::Constant, !distance);
                else push(Tag::Native, distance);
                break;
            }
            case Offset: {
                require(op == Batch, "unexpected barrier byte offset");
                const auto delta = take(Tag::Native);
                const auto address = byref();
                if (!binder) {
                    require(delta <= UINTPTR_MAX - address.bits, "barrier offset overflow");
                    extent(address.tag, address.bits + delta, 0);
                }
                push(address.tag, binder ? 0 : address.bits + delta);
                break;
            }
            case AddNative: case AddNativeInt: {
                require(clearing, "unexpected barrier word offset");
                const bool narrow = edge.op == AddNativeInt;
                const auto offset = take(narrow ? Tag::Constant : Tag::Native);
                auto at = take(Tag::WordAddress);
                if (!binder) {
                    const auto index = static_cast<int32_t>(offset);
                    if (narrow && index < 0) {
                        const auto back = uintptr_t{0} - static_cast<uintptr_t>(index);
                        require(back <= at / word, "word offset underflow");
                        at -= back * word;
                    } else {
                        require(offset <= (UINTPTR_MAX - at) / word, "word offset overflow");
                        at += offset * word;
                    }
                    extent(Tag::To, at, 0);
                }
                push(Tag::WordAddress, at);
                break;
            }
            case BulkInternal: {
                require(!clearing && !state.poll, "invalid barrier store");
                const auto bytes = take(Tag::Native);
                const auto from = take(Tag::From);
                const auto to = take(Tag::To);
                if (!binder) {
                    extent(Tag::From, from, bytes);
                    extent(Tag::To, to, bytes);
                    require(from - first == to - last, "invalid barrier displacement");
                    if (destination.string_arrays) {
                        require(source.objects && !destination.objects && !destination.tracked &&
                                !(from % word) && !(to % word) && !(bytes % word), "partial string array transfer");
                        const auto count = bytes / word;
                        const auto src_at = from / word;
                        const auto dst_at = to / word;
                        for (size_t i = 0; i < count; ++i) {
                            const auto item = source.objects->object_element(source.id, static_cast<int32_t>(src_at + i));
                            require(!item.bits || item.kind == Kind::String, "invalid string queue element");
                            destination.string_arrays->set_element(destination.id, static_cast<int32_t>(dst_at + i), item.bits);
                        }
                        } else if (source.fresh && destination.fresh) {
                            require(!destination.tracked && !(from % word) && !(to % word) && !(bytes % word),
                                    "partial reference transfer");
                            if (bytes) {
                                std::memmove(destination.address(lists, to, bytes),
                                             source.address(lists, from, bytes), bytes);
                            }
                    } else {
                        require(source.objects == destination.objects && source.tracked == destination.tracked,
                                "invalid barrier owner");
                        if (destination.objects) {
                            require(!destination.tracked && !(from % word) && !(to % word) && !(bytes % word),
                                    "partial reference transfer");
                            destination.objects->copy_object_slots(destination.id, to / word, source.id, from / word,
                                                                   bytes / word);
                        } else {
                            require(destination.tracked, "untracked bulk destination");
                            destination.tracked->transfer_root_words(destination.id, to, source.id, from, bytes);
                        }
                    }
                    ++stores;
                }
                state.poll = true;
                break;
            }
            case FastPoll: {
                require(state.poll && !state.top, "unexpected barrier poll");
                state.poll = false;
                // FastPollGC is a self-call intrinsic. Service the VM poll
                // only after a complete batch, retaining both caller roots.
                if (!binder && options.on_safepoint) {
                    const ir::Instruction poll{ir::Op::Call, ins.il, 0, 0, 0, FastPoll, ins.operand};
                    options.on_safepoint(options.user, method, poll, depth);
                }
                break;
            }
            default: throw metadata::ParseError{5, 0, "unexpected tracked transfer target"};
            }
            break;
        }
        case 0x2a:
            require(!state.top && !state.poll, "invalid tracked transfer return");
            if (!binder) {
                require(!length || stores || (!clearing && source.same(destination) && first == last),
                        "missing tracked transfer stores");
                return {};
            }
            returned = true;
            next = false;
            break;
        default: throw metadata::ParseError{5, 0, "unsupported tracked transfer instruction"};
        }
        if (binder && next) merge(pc);
    }
    require(binder && returned &&
            std::all_of(incoming.begin(), incoming.end(), [](const State& entry) { return entry.reached; }),
            "incomplete tracked transfer graph");
    return {};
}
