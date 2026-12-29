Value run_inline_value(const LinkedValueAwaiter& graph, Value arg, Location site) {
    using Field = LinkedValueAwaiter::Field;
    if (frames_.size() >= depth_) site.error(7, "value task initializer depth");
    if (arg.kind != graph.argument().kind ||
        (graph.input() == async_bool.value && arg.bits > 1)) site.error(3, "invalid inline task payload");
    const auto& fn = graph.getter();
    std::array<Value, 2> stack{};
    size_t n = 0;
    Value value{0, Kind::ValueTaskInt, graph.input().token};
    uint32_t token = 0, capture = 0;
    for (size_t pc = 0; pc < fn.code.size(); ++pc) {
        const auto& ins = fn.code[pc];
        if (!remaining_) throw ir::Error{7, fn.method->token, ins.il, "instruction limit", &graph.image()};
        --remaining_;
        switch (ins.op) {
        case 0: break;
        case 0x02: case 0x03: case 0x0e: case 0xfe09:
            stack.at(n++) = ins.operand ? arg : Value{0, Kind::ValueTaskAddress};
            break;
        case 0x14: stack.at(n++) = {0, Kind::Object}; break;
        case 0x16: case 0x17: case 0x1f: case 0x20:
            stack.at(n++) = {ins.operand, Kind::I32};
            break;
        case 0x7d:
            if (n != 2 || stack[0].kind != Kind::ValueTaskAddress) site.error(3, "invalid value task store");
            switch (graph.store(pc)) {
            case Field::Result:
                value.bits = stack[1].bits;
                value.count = stack[1].high;
                break;
            case Field::Object: value.high = stack[1].bits; break;
            case Field::Token: token = stack[1].bits; break;
            case Field::Capture: capture = stack[1].bits; break;
            default: site.error(3, "unbound value task field");
            }
            n = 0;
            break;
        case 0x2a:
            if (n || value.high || token || capture != 1) site.error(3, "invalid inline task layout");
            return value;
        default: site.error(3, "invalid task initializer opcode");
        }
    }
    site.error(3, "task initializer falls through");
}
