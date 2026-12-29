// Included in ArrayMove::Execution. The CLI header and component data have
// distinct logical addresses. Only the original bounds calculation can turn
// a matrix header into a payload address. No host pointer is exposed.
Word clear(Op op, uint32_t depth, const Args& args) {
    const auto& fn = plan.bodies[op];
    const auto& method = *fn.method;
    std::array<Word, stack_limit> stack{};
    std::array<Word, 8> locals{};
    const Method* constructor = nullptr;
    size_t top = 0;
    const auto push = [&](Tag tag, uintptr_t bits = 0) {
        require(top < method.max_stack && tag != Tag::Empty, "invalid clear stack push");
        stack[top++] = {tag, bits};
    };
    const auto pop = [&] {
        require(top, "empty clear stack");
        return stack[--top];
    };
    const auto take = [&](Tag expected) {
        const auto value = pop();
        require(value.tag == expected, "invalid clear operand");
        return value.bits;
    };
    const auto resolve = [&](uint32_t token) {
        return binder ? binder->edge(token) : plan.edges.at(token);
    };
    size_t pc = 0;
    while (pc < fn.code.size()) {
        const auto& ins = fn.code[pc++];
        if (result.steps >= options.budget) return fail(method, ins, "array clear instruction budget");
        ++result.steps;
        require(!ins.constraint && !ins.tail && !ins.alignment && !ins.read_only && !ins.is_volatile,
                "unexpected clear prefix");
        const auto branch = [&](bool taken) {
            require(!top && ins.target >= pc && ins.target < fn.code.size(), "invalid clear branch");
            if (taken) pc = ins.target;
        };
        const auto slot = ins.operand;
        switch (ins.op) {
        case 0x02: case 0x03: case 0x04:
            require(slot < method.parameter_count, "invalid clear argument");
            push(args[slot].tag, args[slot].bits);
            break;
        case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
            require(slot < method.local_count, "invalid clear local read");
            push(locals[slot].tag, locals[slot].bits);
            break;
        case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: {
            require(slot < method.local_count, "invalid clear local write");
            auto value = pop();
            if (op == ZeroPin) {
                if (value.tag == Tag::To) {
                    require(!stores && locals[0].tag == Tag::Empty, "duplicate clear pin");
                    value.tag = Tag::PinTo;
                } else {
                    require(value.tag == Tag::Constant && !value.bits && stores == 1 &&
                            locals[0].tag == Tag::PinTo, "invalid clear unpin");
                    value = {};
                }
            } else if (op == Clear) {
                require(value.tag == (slot ? Tag::To : Tag::ByteCount), "wrong whole array local");
            } else {
                constexpr Tag types[] = {Tag::Start, Tag::Constant, Tag::Type, Tag::Dst,
                                         Tag::Width, Tag::To, Tag::ByteCount, Tag::Rank};
                const bool header = !slot && destination.rank && value.tag == Tag::Bounds;
                require(op == ClearRange && slot < 8 && (header || value.tag == types[slot]),
                        "wrong clear range local");
            }
            locals[slot] = value;
            break;
        }
        case 0x16: case 0x18: case 0x1e: case 0x20:
            push(Tag::Constant, slot);
            break;
        case 0x25:
            require(top && stack[top - 1].tag == Tag::Type, "invalid table duplication");
            push(Tag::Type, stack[top - 1].bits);
            break;
        case 0x2c: case 0x2d: {
            const auto value = pop();
            require(value.tag == Tag::Array || value.tag == Tag::Constant, "invalid clear condition");
            const bool truth = value.tag == Tag::Array || value.bits;
            branch(ins.op == 0x2d ? truth : !truth);
            break;
        }
        case 0x32: {
            const auto bound = static_cast<int32_t>(take(Tag::Constant));
            const auto value = pop();
            require(value.tag == Tag::Dst || value.tag == Tag::Count, "invalid signed range check");
            branch(static_cast<int32_t>(value.bits) < bound);
            break;
        }
        case 0x36: {
            const auto capacity = take(Tag::Capacity);
            const auto end = take(Tag::End);
            branch(binder || end <= capacity);
            break;
        }
        case 0x58: {
            const auto count = take(Tag::Count);
            push(Tag::End, take(Tag::Dst) + count);
            break;
        }
        case 0x59: {
            const auto subtrahend = take(Tag::Constant);
            if (op == ArrayData) push(Tag::Constant, take(Tag::Constant) - subtrahend);
            else {
                require(op == ClearRange && subtrahend == static_cast<uint32_t>(destination.lower),
                        "incorrect array origin");
                push(Tag::Dst, static_cast<uint32_t>(take(Tag::Dst) - subtrahend));
            }
            break;
        }
        case 0x5a: {
            const auto right = pop();
            const auto left = pop();
            if (op == ArrayData) {
                require(left.tag == Tag::Constant && right.tag == Tag::Constant, "invalid header product");
                push(Tag::Constant, left.bits * right.bits);
            } else if (right.tag == Tag::Rank) {
                require(op == ClearRange && left.tag == Tag::Constant && left.bits == 2 * sizeof(int32_t),
                        "invalid matrix dimension width");
                push(Tag::HeaderBytes, left.bits * right.bits);
            } else if (op == Clear) {
                require(left.tag == Tag::Width && right.tag == Tag::Capacity, "invalid whole clear size");
                push(Tag::ByteCount, left.bits * right.bits);
            } else {
                require(right.tag == Tag::Width && (left.tag == Tag::Dst || left.tag == Tag::Count),
                        "invalid range clear size");
                push(left.tag == Tag::Dst ? Tag::DstOffset : Tag::ByteCount, left.bits * right.bits);
            }
            break;
        }
        case 0x5c: {
            require(references && take(Tag::Constant) == sizeof(gc::RefSlot), "invalid GC slot width");
            const auto bytes = take(Tag::ByteCount);
            require(bytes % sizeof(gc::RefSlot) == 0, "partial clear word");
            push(Tag::WordCount, bytes / sizeof(gc::RefSlot));
            break;
        }
        case 0xd3: case 0xe0: {
            auto value = pop();
            if (op == ZeroPin && value.tag == Tag::PinTo) value.tag = Tag::PtrTo;
            else require(value.tag == Tag::Constant || value.tag == Tag::Width || value.tag == Tag::Count ||
                         value.tag == Tag::Dst || value.tag == Tag::End, "invalid clear pointer conversion");
            push(value.tag, value.bits);
            break;
        }
        case 0xfe1c:
            require(op == ArrayData && (!binder || Run::system_type(binder->core, slot, "IntPtr")),
                    "unexpected array pointer size");
            push(Tag::Constant, sizeof(uintptr_t));
            break;
        case 0x4a:
            require(op == ClearRange && destination.rank && take(Tag::FirstLower) == destination.rank,
                    "invalid array lower bound load");
            push(Tag::Constant, static_cast<uint32_t>(destination.lower));
            break;
        case 0x7b: case 0x7c: {
            const auto field = resolve(slot).op;
            if (ins.op == 0x7c) {
                require((field == Data && op == ClearRange) || (field == HeaderData && op == ArrayData),
                        "invalid array base field");
                take(Tag::Raw);
                push(op == ArrayData ? Tag::Header : destination.rank ? Tag::Bounds : Tag::Start);
            } else {
                take(Tag::Type);
                if (field == Component) push(Tag::Width, destination.stride);
                else {
                    require(field == BaseSize && op == ArrayData, "invalid array base size");
                    push(Tag::Constant, destination.base_size());
                }
            }
            break;
        }
        case 0x73: {
            require(op == ThrowIndex && !top && !constructor, "invalid array exception construction");
            const auto edge = resolve(slot);
            require(edge.op == IndexCtor && edge.method, "incorrect array exception constructor");
            constructor = edge.method;
            if (!binder && destination.rank) {
                require(invalid_matrix && index_constructor, "missing matrix range constructor");
                (*index_constructor)(fn, ins, depth);
                if (result.status) return {};
            } else event(method, ins, *constructor, "service");
            push(Tag::Fault);
            break;
        }
        case 0x7a:
            require(op == ThrowIndex && constructor && top == 1 && pc == fn.code.size(),
                    "invalid array range throw");
            take(Tag::Fault);
            result.status = 6;
            result.image = fn.origin;
            result.method = &method;
            result.il_offset = ins.il;
            result.reason = exception_reason(constructor->type);
            event(method, ins, method, "throw");
            return {};
        case 0x28: case 0x6f: {
            const auto edge = resolve(slot);
            require(edge.method && (ins.op == 0x6f) == (edge.op == Length), "invalid clear invocation");
            if (edge.op < BodyCount) {
                Args input{};
                if (edge.op == ThrowIndex) {
                    require(op == ClearRange && !moved && !stores && !top, "unexpected array range failure");
                } else if (edge.op == Vector || edge.op == Contains || edge.op == MatrixRank) {
                    input[0] = {Tag::Type, take(Tag::Type)};
                } else if (edge.op == Length || (op == Clear && edge.op == ArrayData)) {
                    input[0] = {Tag::Array, take(Tag::Array)};
                } else {
                    require(!invalid_matrix && edge.op == (references ? ClearRefs : Wipe) &&
                            (op == Clear || op == ClearRange) && !moved,
                            "unexpected array clear target");
                    const auto count = references ? Tag::WordCount : Tag::ByteCount;
                    const auto start = references ? Tag::WordAddress : Tag::To;
                    input[1] = {count, take(count)};
                    input[0] = {start, take(start)};
                    require(binder || (input[0].bits == last &&
                            input[1].bits == (references ? length / sizeof(gc::RefSlot) : length)),
                            "changed clear extent");
                    moved = true;
                }
                const auto value = call(method, ins, edge.op, depth, input);
                if (result.status) return {};
                if (value.tag != Tag::Empty) push(value.tag, value.bits);
                break;
            }
            event(method, ins, *edge.method, "service");
            switch (edge.op) {
            case AsBounds:
                require(op == ClearRange && destination.rank, "unexpected matrix bounds");
                take(Tag::Bounds);
                push(Tag::Dimensions);
                break;
            case AddDimension:
                require(op == ClearRange && destination.rank && take(Tag::Rank) == destination.rank,
                        "unexpected matrix dimension");
                take(Tag::Dimensions);
                push(Tag::FirstLower, destination.rank);
                break;
            case AddInt:
                require(op == ClearRange && destination.rank &&
                        take(Tag::HeaderBytes) == 2 * sizeof(int32_t) * destination.rank,
                        "invalid matrix payload displacement");
                take(Tag::Bounds);
                push(Tag::Start);
                break;
            case AsNative:
                require(references, "untracked word projection");
                push(Tag::WordAddress, take(Tag::To));
                break;
            case Raw: case RawHeader:
                require((edge.op == RawHeader) == (op == ArrayData), "invalid raw array projection");
                push(Tag::Raw, take(Tag::Array));
                break;
            case Table:
                take(Tag::Array);
                push(Tag::Type);
                break;
            case Offset:
                if (op == ArrayData) {
                    // RawData starts at the length field. Only the checked
                    // header displacement exposes the component bytes.
                    require(take(Tag::Constant) == destination.base_size() - 2 * sizeof(uintptr_t),
                            "invalid array data displacement");
                    take(Tag::Header);
                    push(Tag::To);
                } else {
                    const auto offset = take(Tag::DstOffset);
                    take(Tag::Start);
                    push(Tag::To, offset);
                }
                break;
            case ZeroImport: {
                require(op == ZeroPin && !stores && locals[0].tag == Tag::PinTo, "clear without pin");
                const auto count = take(Tag::ByteCount);
                const auto start = take(Tag::PtrTo);
                require(binder || (start == last && count == length), "invalid pinned clear extent");
                if (!binder && count) {
                    extent(Tag::To, start, count);
                    std::memset(destination.address(lists, start, count), 0, count);
                }
                ++stores;
                break;
            }
            default: throw metadata::ParseError{5, 0, "unexpected clear service"};
            }
            break;
        }
        case 0x2a: {
            Word result_value;
            if (op == ArrayData) result_value = {Tag::To, take(Tag::To)};
            else if (op == ZeroPin) require(stores == 1 && locals[0].tag == Tag::Empty, "incomplete clear pin");
            else require(moved, "incomplete array clear");
            require(!top, "unexpected clear result");
            return result_value;
        }
        default: throw metadata::ParseError{5, 0, "unsupported array clear instruction"};
        }
    }
    throw metadata::ParseError{5, 0, "missing array clear return"};
}
