// Included in ArrayMove::Execution. During binding merge both successors
// of each conditional. A loop may reuse a verified frame, never weaken it.
// During execution follow the decoded branches and charge each iteration.
Word span(Op op, uint32_t depth, const Args& input) {
    const auto& fn = plan.bodies[op];
    const auto& method = *fn.method;
    struct Frame {
        std::array<Word, stack_limit> stack{};
        std::array<Word, 5> locals{};
        size_t top = 0;
        bool reached = false;
    };
    Frame frame;
    frame.reached = true;
    std::vector<Frame> incoming;
    if (binder) {
        incoming.resize(fn.code.size());
        incoming.at(0) = frame;
    }
    const auto merge = [&](size_t pc, size_t target) {
        require(target < incoming.size(), "invalid block move target");
        auto& dest = incoming[target];
        if (!dest.reached) {
            require(target >= pc, "unverified block move loop");
            dest = frame;
            return;
        }
        require(dest.top == frame.top, "block move stack join");
        for (size_t i = 0; i < frame.top; ++i)
            require(dest.stack[i].tag == frame.stack[i].tag && dest.stack[i].tag != Tag::Payload,
                    "block move value join");
        for (size_t i = 0; i < frame.locals.size(); ++i) {
            if (dest.locals[i].tag == frame.locals[i].tag) continue;
            require(target >= pc || dest.locals[i].tag == Tag::Empty, "weaker block move loop frame");
            dest.locals[i] = {};
        }
    };
    auto args = input;
    if (op == Move) args[2].tag = Tag::Native;
    if (op == Wipe) args[1].tag = Tag::Native;
    const auto push = [&](Tag tag, uintptr_t bits = 0) {
        require(frame.top < method.max_stack && tag != Tag::Empty, "invalid block move push");
        frame.stack[frame.top++] = {tag, bits};
    };
    const auto pop = [&] {
        require(frame.top, "empty block move stack");
        return frame.stack[--frame.top];
    };
    const auto take = [&](Tag tag) {
        const auto value = pop();
        require(value.tag == tag, "invalid block move argument");
        return value.bits;
    };
    const auto location = [&] {
        const auto value = pop();
        require(value.tag == Tag::From || value.tag == Tag::To, "invalid block move byref");
        return value;
    };
    std::array<unsigned char, 64> payload{};
    size_t pc = 0;
    bool returned = false;
    while (pc < fn.code.size()) {
        if (binder) {
            frame = incoming[pc];
            require(frame.reached, "unreachable block move instruction");
        }
        const auto& ins = fn.code[pc++];
        if (result.steps >= options.budget) return fail(method, ins, "block move instruction budget");
        ++result.steps;
        require(!ins.constraint && !ins.tail && !ins.alignment && !ins.read_only && !ins.is_volatile,
                "unexpected block move prefix");
        const auto branch = [&](bool taken) {
            require(!frame.top && ins.target < fn.code.size(), "invalid block move branch");
            if (binder) merge(pc, ins.target);
            else if (taken) pc = ins.target;
        };
        const auto slot = ins.operand;
        const auto code = ins.op;
        bool next = true;
        switch (code) {
        case 0x02: case 0x03: case 0x04:
            require(slot < method.parameter_count, "invalid block move argument slot");
            push(args[slot].tag, args[slot].bits);
            break;
        case 0x10:
            require((op == Move || op == Wipe) && slot < method.parameter_count, "invalid block argument assignment");
            args[slot].bits = take(args[slot].tag);
            break;
        case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
            require(slot < method.local_count, "invalid block move local slot");
            push(frame.locals[slot].tag, frame.locals[slot].bits);
            break;
        case 0x12:
            require(op == Wipe && (slot == 2 || slot == 4), "invalid zero block local");
            push(Tag::BlockSlot, slot);
            break;
        case 0xfe15: {
            const auto local = take(Tag::BlockSlot);
            require(op == Wipe && slot == (local == 2 ? plan.block16 : plan.block64), "invalid block type");
            frame.locals[local] = {Tag::ZeroBlock, local == 2 ? 16u : 64u};
            break;
        }
        case 0x0a: case 0x0b: case 0x0c: case 0x0d: {
            require(slot < method.local_count, "invalid block move local assignment");
            const auto kind = op == Wipe ? (!slot ? Tag::To : Tag::Native) :
                              !slot ? Tag::From : slot == 1 ? Tag::To : Tag::Native;
            frame.locals[slot] = {kind, take(kind)};
            break;
        }
        case 0x16: case 0x17: case 0x18: case 0x1a: case 0x1c: case 0x1f: case 0x20:
            push(Tag::Constant, slot);
            break;
        case 0xd3:
            push(Tag::Native, static_cast<uintptr_t>(static_cast<int32_t>(take(Tag::Constant))));
            break;
        case 0x6a:
            require(op == Wipe && !take(Tag::Constant), "invalid zero integer conversion");
            push(Tag::ZeroBlock, 8);
            break;
        case 0x26:
            require(take(Tag::Payload) == 1, "invalid block move probe");
            break;
        case 0x2c: case 0x2d: {
            const auto value = pop();
            require(value.tag == Tag::Native || value.tag == Tag::Constant, "invalid block move test");
            branch(code == 0x2c ? !value.bits : !!value.bits);
            break;
        }
        case 0x36: case 0x37: case 0x42: case 0x44: {
            const auto b = take(Tag::Native);
            const auto a = take(Tag::Native);
            branch(code == 0x36 ? a <= b : code == 0x42 ? a > b : a < b);
            break;
        }
        case 0x59: case 0x5e: case 0x5f: case 0x64: {
            const auto b = pop();
            const auto a = pop();
            require((a.tag == Tag::Native || (a.tag == Tag::PointerBits && code == 0x5f)) &&
                    (b.tag == Tag::Native || ((code == 0x64 || code == 0x59) && b.tag == Tag::Constant)),
                    "invalid native block arithmetic");
            require(code != 0x5e || binder || b.bits, "invalid block remainder");
            if (!binder && a.tag == Tag::PointerBits)
                require(b.bits <= 63, "unsupported alignment mask");
            push(Tag::Native, binder ? 0 : code == 0x59 ? a.bits - b.bits :
                 code == 0x5e ? a.bits % b.bits : code == 0x5f ? a.bits & b.bits : a.bits >> (b.bits & 63));
            break;
        }
        case 0x47:
            if (binder) take(Tag::From);
            else {
                const auto at = take(Tag::From);
                extent(Tag::From, at, 1);
                source.read(lists, at, payload.data(), 1);
            }
            push(Tag::Payload, 1);
            break;
        case 0x52: {
            if (op == Wipe) {
                require(!take(Tag::Constant), "nonzero byte clear");
                payload[0] = 0;
            } else require(take(Tag::Payload) == 1, "invalid block move byte");
            const auto at = take(Tag::To);
            if (!binder) {
                extent(Tag::To, at, 1);
                destination.write_bytes(lists, at, payload.data(), 1);
                ++stores;
            }
            break;
        }
        case 0x28: {
            const auto edge = binder ? binder->edge(slot, op == Alignment) : plan.edges.at(slot);
            require(edge.method && ((op == Alignment) == (edge.op == Pointer)), "invalid block move call");
            if (edge.op == Pin || edge.op == Alignment || edge.op == ZeroPin) {
                Args values{};
                if (edge.op == Pin) {
                    require(op == Move, "unexpected move pin");
                    values[2] = {Tag::ByteCount, take(Tag::Native)};
                    values[1] = {Tag::From, take(Tag::From)};
                } else if (edge.op == ZeroPin) {
                    require(op == Wipe && !stores, "unexpected clear pin");
                    values[1] = {Tag::ByteCount, take(Tag::Native)};
                } else values[1] = {Tag::Native, take(Tag::Native)};
                values[0] = {Tag::To, take(Tag::To)};
                const auto value = call(method, ins, edge.op, depth, values);
                if (result.status) return {};
                if (edge.op == Alignment) push(value.tag, value.bits);
                break;
            }
            event(method, ins, *edge.method, "service");
            switch (edge.op) {
            case Distance: case Equal: {
                const auto end = location();
                const auto begin = location();
                require(begin.tag != end.tag, "invalid block move distance");
                // Disjoint VM objects occupy distinct address ranges. Only
                // unsigned distance vs length and address equality are used.
                const auto distance = source.same(destination) ? end.bits - begin.bits : UINTPTR_MAX / 2;
                if (edge.op == Equal) push(Tag::Constant, !distance);
                else push(Tag::Native, distance);
                break;
            }
            case AddSize: case AddInt: {
                const auto offset = edge.op == AddSize ? take(Tag::Native) :
                                    static_cast<uintptr_t>(static_cast<int32_t>(take(Tag::Constant)));
                const auto value = location();
                extent(value.tag, value.bits + offset, 0);
                push(value.tag, value.bits + offset);
                break;
            }
            case Pointer: {
                const auto at = take(Tag::To);
                extent(Tag::To, at, 0);
                // Model each VM destination as a 64-byte-aligned region, as
                // for an Int32 heap array. Keep validating borrowed storage,
                // but never let its host allocation select a managed IL branch.
                if (!binder && !destination.i32_dest) (void)destination.address(lists, at, 0);
                push(Tag::PointerBits, binder ? 0 : (at & 63));
                break;
            }
            case Read: {
                const auto at = location();
                require(at.tag == Tag::From || edge.width == 1, "invalid block probe");
                for (size_t i = 0; i < frame.top; ++i)
                    require(frame.stack[i].tag != Tag::Payload, "nested block values");
                if (!binder) {
                    extent(at.tag, at.bits, edge.width);
                    (at.tag == Tag::From ? source : destination).read(lists, at.bits, payload.data(), edge.width);
                }
                push(Tag::Payload, edge.width);
                break;
            }
            case Write: {
                if (op == Wipe) {
                    if (edge.width == 2 || edge.width == 4) require(!take(Tag::Constant), "nonzero integer clear");
                    else require(take(Tag::ZeroBlock) == edge.width, "mismatched zero block size");
                    payload.fill(0);
                } else require(take(Tag::Payload) == edge.width, "mismatched unaligned block size");
                const auto at = take(Tag::To);
                if (!binder) {
                    extent(Tag::To, at, edge.width);
                    destination.write_bytes(lists, at, payload.data(), edge.width);
                    ++stores;
                }
                break;
            }
            default: throw metadata::ParseError{5, 0, "unsupported block move service"};
            }
            break;
        }
        case 0x2a: {
            Word value;
            if (op == Alignment) value = {Tag::Native, take(Tag::Native)};
            require(!frame.top, "invalid block move return");
            if (!binder) {
                require(op == Alignment || !length || stores ||
                        (op == Move && source.same(destination) && first == last), "missing block move store");
                return value;
            }
            returned = true;
            next = false;
            break;
        }
        default: throw metadata::ParseError{5, 0, "unexpected block move instruction"};
        }
        if (binder && next) merge(pc, pc);
    }
    require(binder && returned, "missing block move return");
    return op == Alignment ? Word{Tag::Native} : Word{};
}
