// Included by linked_binary.inc.
namespace novaclr::vm::typed {

LinkedBinaryPrimitives::Result LinkedBinaryPrimitives::run(
    const Span& span, uint64_t input_low, uint64_t input_high, uint64_t& budget,
    uint32_t depth, Observer trace) const {

    enum class Tag : uint8_t {
        Empty,
        Number,
        Half,
        Wide128,
        Span,
        Ref,
        Output,
        SlotRef,
        Self,
        Message,
        Range,
    };

    struct Cell {
        Tag tag = Tag::Empty;
        uint64_t low = 0;
        uint64_t high = 0;
        bool wide = false;
        Cell* slot = nullptr;
    };

    using Arguments = std::array<Cell, 3>;

    const auto require = [](bool ok) {
        if (!ok) throw StorageError{3, "invalid binary primitive operand"};
    };

    const auto normalize_scalar = [&](uint8_t tag, uint64_t lo, uint64_t hi) -> Cell {
        switch (tag) {
        case 4:  return {Tag::Number, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(lo))), 0, false};
        case 5:  return {Tag::Number, static_cast<uint8_t>(lo), 0, false};
        case 6:  return {Tag::Number, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(lo))), 0, false};
        case 7:  return {Tag::Number, static_cast<uint16_t>(lo), 0, false};
        case 8:
        case 9:
        case 12: return {Tag::Number, static_cast<uint32_t>(lo), 0, false};
        case 10:
        case 11:
        case 13:
        case 0x18:
        case 0x19: return {Tag::Number, lo, 0, true};
        case 0x81: return {Tag::Half, static_cast<uint16_t>(lo), 0, false};
        case 0x82:
        case 0x83: return {Tag::Wide128, lo, hi, true};
        default: throw StorageError{3, "invalid binary primitive tag"};
        }
    };

    const auto zero_cell = [&](uint8_t tag) -> Cell {
        return normalize_scalar(tag, 0, 0);
    };

    const auto literal = [&](uint64_t token) {
        const metadata::PeView pe(image().bytes);
        return metadata::UserStringHeap(pe).read(static_cast<uint32_t>(token), 0, 1024);
    };

    Result output{};

    const auto execute = [&](auto& self, const Node& node, Arguments frame_args, uint32_t frames) -> Cell {
        if (!frames) throw StorageError{7, "binary primitive call depth"};
        const auto& fn = node.body;
        const auto& method = *fn.method;
        std::array<Cell, 8> stack{};
        std::array<Cell, 2> locals{};
        Cell constructed{method.type == "System.Half" ? Tag::Half : Tag::Wide128, 0, 0,
                         method.type != "System.Half"};
        size_t top = 0;

        const auto push = [&](Cell item) {
            require(top < method.max_stack && top < stack.size() && item.tag != Tag::Empty);
            stack[top++] = item;
        };
        const auto pop = [&]() {
            require(top != 0);
            return stack[--top];
        };
        const auto take = [&](Tag tag) {
            const auto item = pop();
            require(item.tag == tag);
            return item;
        };
        const auto deref = [&](const Cell& item) -> const Cell& {
            if (item.tag == Tag::SlotRef) {
                require(item.slot != nullptr);
                return *item.slot;
            }
            return item;
        };

        for (size_t pc = 0; pc < fn.code.size();) {
            if (!budget) throw StorageError{7, "binary primitive instruction budget"};
            --budget;
            const auto& edge = node.edges.at(pc);
            const auto& ins = fn.code[pc++];
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04:
                push(frame_args.at(ins.op - 2));
                break;
            case 0x0f:
                require(ins.operand < frame_args.size());
                push({Tag::SlotRef, 0, 0, false, &frame_args[ins.operand]});
                break;
            case 0x06:
                push(locals.at(0));
                break;
            case 0x0a:
                locals.at(0) = pop();
                break;
            case 0x12:
                require(ins.operand < locals.size());
                push({Tag::SlotRef, 0, 0, false, &locals[ins.operand]});
                break;
            case 0x16: case 0x17: case 0x1e: case 0x1f: case 0x20:
                push({Tag::Number, ins.operand, 0, false});
                break;
            case 0x26:
                (void)pop();
                break;
            case 0x2c: case 0x2d: {
                const auto test = take(Tag::Number);
                if ((test.low != 0) == (ins.op == 0x2d)) pc = ins.target;
                break;
            }
            case 0x31: case 0x36: {
                const auto right = take(Tag::Number);
                const auto left = take(Tag::Number);
                const bool wide = left.wide || right.wide;
                bool jump = false;
                if (ins.op == 0x31) {
                    jump = wide ? static_cast<int64_t>(left.low) <= static_cast<int64_t>(right.low)
                                : static_cast<int32_t>(static_cast<uint32_t>(left.low)) <=
                                  static_cast<int32_t>(static_cast<uint32_t>(right.low));
                } else {
                    jump = wide ? left.low <= right.low
                                : static_cast<uint32_t>(left.low) <= static_cast<uint32_t>(right.low);
                }
                if (jump) pc = ins.target;
                break;
            }
            case 0x38:
                pc = ins.target;
                break;
            case 0x45: {
                const auto key = take(Tag::Number).low;
                if (key < ins.targets.size()) pc = ins.targets[static_cast<size_t>(key)];
                break;
            }
            case 0x58: case 0x59: case 0x5f: case 0x60: {
                const auto right = take(Tag::Number);
                const auto left = take(Tag::Number);
                const bool wide = left.wide || right.wide;
                uint64_t bits = 0;
                if (ins.op == 0x58) bits = left.low + right.low;
                else if (ins.op == 0x59) bits = left.low - right.low;
                else if (ins.op == 0x5f) bits = left.low & right.low;
                else bits = left.low | right.low;
                push({Tag::Number, wide ? bits : static_cast<uint32_t>(bits), 0, wide});
                break;
            }
            case 0x62: case 0x63: case 0x64: {
                const auto shift = take(Tag::Number);
                const auto left = take(Tag::Number);
                if (left.wide) {
                    const uint32_t amount = static_cast<uint32_t>(shift.low) & 63u;
                    uint64_t bits = 0;
                    if (ins.op == 0x62) bits = left.low << amount;
                    else if (ins.op == 0x63) bits = static_cast<uint64_t>(static_cast<int64_t>(left.low) >> amount);
                    else bits = left.low >> amount;
                    push({Tag::Number, bits, 0, true});
                } else {
                    const uint32_t amount = static_cast<uint32_t>(shift.low) & 31u;
                    const uint32_t val = static_cast<uint32_t>(left.low);
                    uint32_t bits = 0;
                    if (ins.op == 0x62) bits = val << amount;
                    else if (ins.op == 0x63) bits = static_cast<uint32_t>(static_cast<int32_t>(val) >> amount);
                    else bits = val >> amount;
                    push({Tag::Number, bits, 0, false});
                }
                break;
            }
            case 0x68: {
                const auto v = take(Tag::Number);
                push({Tag::Number, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v.low))), 0, false});
                break;
            }
            case 0xd1: {
                const auto v = take(Tag::Number);
                push({Tag::Number, static_cast<uint16_t>(v.low), 0, false});
                break;
            }
            case 0x6d: {
                const auto v = take(Tag::Number);
                push({Tag::Number, static_cast<uint32_t>(v.low), 0, false});
                break;
            }
            case 0x6a: case 0xd3: {
                const auto v = take(Tag::Number);
                const uint64_t bits = v.wide
                    ? v.low
                    : static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(v.low))));
                push({Tag::Number, bits, 0, true});
                break;
            }
            case 0x6e: case 0xe0: {
                const auto v = take(Tag::Number);
                const uint64_t bits = v.wide ? v.low : static_cast<uint32_t>(v.low);
                push({Tag::Number, bits, 0, true});
                break;
            }
            case 0x53: case 0x54: case 0x55: case 0x56: case 0x57: case 0xdf: {
                const auto val = take(Tag::Number);
                take(Tag::Output);
                const auto normalized = normalize_scalar(request_.tag, val.low, 0);
                output.out_low = normalized.low;
                output.out_high = 0;
                output.has_output = true;
                break;
            }
            case 0x71: {
                const auto ref = take(Tag::SlotRef);
                require(ref.slot != nullptr && ref.slot->tag != Tag::Empty);
                push(*ref.slot);
                break;
            }
            case 0x81: {
                const auto val = pop();
                const auto dest = pop();
                require(val.tag == Tag::Number || val.tag == Tag::Half || val.tag == Tag::Wide128);
                if (dest.tag == Tag::Output) {
                    const auto normalized = normalize_scalar(request_.tag, val.low, val.high);
                    output.out_low = normalized.low;
                    output.out_high = normalized.high;
                    output.has_output = true;
                } else {
                    require(dest.tag == Tag::SlotRef && dest.slot != nullptr);
                    *dest.slot = val;
                }
                break;
            }
            case 0xfe15: {
                const auto dest = pop();
                const auto zero = zero_cell(node.element_tag);
                if (dest.tag == Tag::Output) {
                    output.out_low = zero.low;
                    output.out_high = zero.high;
                    output.has_output = true;
                } else {
                    require(dest.tag == Tag::SlotRef && dest.slot != nullptr);
                    *dest.slot = zero;
                }
                break;
            }
            case 0xfe1c: {
                const auto* s = linked_binary_detail::find_scalar(node.element_tag);
                require(s != nullptr);
                push({Tag::Number, s->size, 0, false});
                break;
            }
            case 0x72:
                push({Tag::Message, ins.operand, 0, false});
                break;
            case 0x7e:
                require(edge.action == Action::LittleEndian);
                push({Tag::Number, 1, 0, false});
                break;
            case 0x7b: {
                const auto raw = pop();
                const auto& owner = deref(raw);
                switch (edge.action) {
                case Action::SpanLength:
                    require(owner.tag == Tag::Span);
                    push({Tag::Number, owner.low, 0, false});
                    break;
                case Action::SpanReference:
                    require(owner.tag == Tag::Span);
                    push({Tag::Ref, owner.low, 0, false});
                    break;
                case Action::HalfValue:
                    require(owner.tag == Tag::Half);
                    push({Tag::Number, static_cast<uint16_t>(owner.low), 0, false});
                    break;
                case Action::WideLower:
                    require(owner.tag == Tag::Wide128);
                    push({Tag::Number, owner.low, 0, true});
                    break;
                case Action::WideUpper:
                    require(owner.tag == Tag::Wide128);
                    push({Tag::Number, owner.high, 0, true});
                    break;
                default:
                    throw StorageError{3, "unexpected binary primitive field load"};
                }
                break;
            }
            case 0x7d: {
                const auto val = take(Tag::Number);
                take(Tag::Self);
                switch (edge.action) {
                case Action::HalfValue:
                    require(constructed.tag == Tag::Half);
                    constructed.low = static_cast<uint16_t>(val.low);
                    break;
                case Action::WideLower:
                    require(constructed.tag == Tag::Wide128);
                    constructed.low = val.low;
                    break;
                case Action::WideUpper:
                    require(constructed.tag == Tag::Wide128);
                    constructed.high = val.low;
                    break;
                default:
                    throw StorageError{3, "unexpected binary primitive field store"};
                }
                break;
            }
            case 0x7a: {
                const auto err = take(Tag::Range);
                const auto parameter = err.low ? literal(err.low) : std::u16string{};
                if (trace) trace(image(), method, ins, method, "throw");
                throw Failure{{6, method.token, ins.il, "System.ArgumentOutOfRangeException", &image()}, parameter};
            }
            case 0x28: case 0x73: {
                const auto& callee = *edge.callee;
                const auto event = [&](const char* phase) {
                    if (trace) trace(image(), method, ins, callee, phase);
                };
                if (edge.action == Action::Call || edge.action == Action::Construct) {
                    if (frames < 2) throw StorageError{7, "binary primitive call depth"};
                    event("enter");
                    try {
                        Arguments input{};
                        const bool instance = !(callee.flags & 0x10);
                        const bool create = edge.action == Action::Construct;
                        const size_t arity = callee.parameter_count + (instance ? 1u : 0u);
                        require(arity <= input.size() && (!create || instance));
                        for (size_t n = arity; n > (create ? 1u : 0u); --n) input[n - 1] = pop();
                        if (create) input[0] = {Tag::Self};
                        const auto res = self(self, nodes_.at(edge.child), input, frames - 1);
                        if (res.tag != Tag::Empty) push(res);
                    } catch (...) {
                        event("unwind");
                        throw;
                    }
                    event("return");
                    break;
                }
                require(edge.action != Action::Unreachable);
                event("service");
                switch (edge.action) {
                case Action::ContainsReferences:
                    push({Tag::Number, 0, 0, false});
                    break;
                case Action::ReadUnaligned: {
                    const auto ref = take(Tag::Ref);
                    const auto* s = linked_binary_detail::find_scalar(node.element_tag);
                    require(s && s->size <= ref.low && s->size <= span.length && span.read_byte);
                    uint64_t lo = 0, hi = 0;
                    for (uint32_t i = 0; i < s->size; ++i) {
                        const uint64_t b = span.read_byte(i);
                        if (i < 8) lo |= b << (8 * i);
                        else hi |= b << (8 * (i - 8));
                    }
                    push(normalize_scalar(node.element_tag, lo, hi));
                    break;
                }
                case Action::WriteUnaligned: {
                    const auto val = pop();
                    const auto ref = take(Tag::Ref);
                    const auto* s = linked_binary_detail::find_scalar(node.element_tag);
                    require((val.tag == Tag::Number || val.tag == Tag::Half || val.tag == Tag::Wide128) &&
                            s && s->size <= ref.low && s->size <= span.length && span.write_byte);
                    for (uint32_t i = 0; i < s->size; ++i) {
                        const uint8_t b = i < 8 ? static_cast<uint8_t>(val.low >> (8 * i))
                                                : static_cast<uint8_t>(val.high >> (8 * (i - 8)));
                        span.write_byte(i, b);
                    }
                    break;
                }
                case Action::BitCast: {
                    const auto val = take(Tag::Number);
                    push(val);
                    break;
                }
                case Action::NamedRangeException: {
                    const auto name = take(Tag::Message);
                    require(name.low != 0);
                    push({Tag::Range, name.low, 0, false});
                    break;
                }
                default:
                    throw StorageError{5, "unsupported binary primitive service"};
                }
                break;
            }
            case 0x2a:
                require(top <= 1);
                if (method.name == ".ctor") {
                    require(!top);
                    return constructed;
                }
                if (top) return pop();
                return {Tag::Empty};
            default:
                throw StorageError{3, "unexpected binary primitive instruction"};
            }
        }
        throw StorageError{3, "binary primitive return missing"};
    };

    Arguments args{};
    using Op = BinaryPrimitiveRequest::Op;
    switch (request_.op) {
    case Op::Reverse:
        args[0] = normalize_scalar(request_.tag, input_low, input_high);
        break;
    case Op::Read:
        args[0] = {Tag::Span, span.length, 0, false};
        break;
    case Op::TryRead:
        args[0] = {Tag::Span, span.length, 0, false};
        args[1] = {Tag::Output};
        break;
    case Op::Write:
    case Op::TryWrite:
        args[0] = {Tag::Span, span.length, 0, false};
        args[1] = normalize_scalar(request_.tag, input_low, input_high);
        break;
    }

    const auto res = execute(execute, nodes_.front(), args, depth);
    switch (request_.op) {
    case Op::Reverse:
    case Op::Read: {
        require(res.tag == Tag::Number || res.tag == Tag::Half || res.tag == Tag::Wide128);
        const auto norm = normalize_scalar(request_.tag, res.low, res.high);
        output.low = norm.low;
        output.high = norm.high;
        return output;
    }
    case Op::TryRead:
        require(res.tag == Tag::Number && (res.low == 0 || res.low == 1) && output.has_output);
        output.low = res.low;
        return output;
    case Op::Write:
        require(res.tag == Tag::Empty);
        return output;
    case Op::TryWrite:
        require(res.tag == Tag::Number && (res.low == 0 || res.low == 1));
        output.low = res.low;
        return output;
    }
    throw StorageError{3, "invalid binary primitive operation"};
}

}  // namespace novaclr::vm::typed
