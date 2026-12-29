// Included in novaclr::vm::typed. Only the closed .ctor(!0) is eligible.
// The constructor accepting Task<T> has a different side-effect graph.
void LinkedValueAwaiter::bind_initializer(const Module& core, uint32_t getter, uint32_t type) {
    using namespace awaiter_detail;
    const auto& t = core.tables;
    const auto owner_row = type & mask;
    const auto& m = at(core, getter);
    require((getter & mask) >= t.get(2, owner_row, 5) && (getter & mask) < end(core, owner_row, 5, 6) &&
            m.name == ".ctor" && m.flags == 0x1886 && !(m.impl_flags & ~0x100u) &&
            m.calling_convention == 0x20 && m.parameter_count == 1 &&
            Shape(core, {m.signature_offset, m.signature_size}).end({0x20, 1, 1, 0x13, 0}) &&
            m.il_size && m.il_size <= 128 && m.max_stack && !m.has_sections && !m.local_signature && !m.local_count);
    entry_.method = &m;
    entry_.owner = type;
    entry_.origin = &core.image;
    decode(core, entry_);
    stores_.resize(entry_.code.size());
    // An inline carrier represents the default token and capture mode.
    // Check these representability constraints before exposing the value.
    enum class Slot { Address, Payload, Null, Zero, One };
    std::array<Slot, 2> stack{};
    size_t n = 0;
    const auto push = [&](Slot item) {
        require(n < stack.size() && n < m.max_stack);
        stack[n++] = item;
    };
    std::array<bool, 5> written{};
    bool returned = false;
    for (size_t pc = 0; pc < entry_.code.size(); ++pc) {
        const auto& ins = entry_.code[pc];
        require(!returned && !ins.constraint && !ins.tail && !ins.alignment && !ins.is_volatile && !ins.read_only);
        switch (ins.op) {
        case 0: break;
        case 0x02: case 0x03: case 0x0e: case 0xfe09:
            require(ins.operand <= 1);
            push(ins.operand ? Slot::Payload : Slot::Address);
            break;
        case 0x14: push(Slot::Null); break;
        case 0x16: case 0x17: case 0x1f: case 0x20:
            require(ins.operand <= 1);
            push(ins.operand ? Slot::One : Slot::Zero);
            break;
        case 0x7d: {
            const auto field = value_slot(core, type, ins.operand, false);
            const auto index = static_cast<size_t>(field);
            require(n == 2 && !written[index] && stack[0] == Slot::Address &&
                    stack[1] == (field == Field::Result ? Slot::Payload : field == Field::Object ? Slot::Null :
                                 field == Field::Capture ? Slot::One : Slot::Zero));
            written[index] = true;
            stores_[pc] = field;
            n = 0;
            break;
        }
        case 0x2a:
            require(!n && std::all_of(written.begin() + 1, written.end(), [](bool set) { return set; }));
            returned = true;
            break;
        default: require(false);
        }
    }
    require(returned);
}
