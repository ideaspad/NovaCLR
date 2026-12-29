// The completion getters use separate storage. A default ValueTask has no
// backing object. Task's static field uses the invocation's shared task id.
Value run_value_completed(const Function& fn, Kind output, Location site) {
    Value local{};
    Value top{};
    bool address = false;
    for (const auto& ins : fn.code) {
        if (!remaining_) throw ir::Error{7, fn.method->token, ins.il, "instruction limit", fn.origin};
        --remaining_;
        switch (ins.op) {
        case 0x12: address = true; break;
        case 0xfe15:
            if (!address || ins.operand != fn.owner) site.error(3, "invalid completed value local");
            local = {0, Kind::ValueTaskInt, 1};
            address = false;
            break;
        case 6: top = local; break;
        case 0x7e: top = {task_values_.completed(), Kind::TaskValue}; break;
        case 0x2a:
            if (address || top.kind != output) site.error(3, "invalid completed task type");
            return top;
        default: site.error(3, "invalid task completion instruction");
        }
    }
    site.error(3, "task completion falls through");
}

// Preserve copies the entire value when its object field is null. Otherwise
// the original AsTask consumes a source at most once, and the new ValueTask
// stores a task, independent of the source generation and its lifetime.
Value run_value_preserve(const LinkedValueAwaiter& graph, Value receiver, Location site) {
    using Field = LinkedValueAwaiter::Field;
    const std::vector<Value> args;
    CallbackFrame operation(callbacks_, receiver, args);
    const auto load = [&](Value address) {
        if (address.kind != Kind::ValueTaskAddress) site.error(3, "invalid preserve receiver");
        const auto value = read(address, site);
        if (value.kind != Kind::ValueTaskInt || value.high > 2) site.error(3, "invalid preserve value");
        if (value.high) static_cast<void>(task_values_.get(value.bits));
        return value;
    };
    const auto tick = [&](const Function& fn, const Instruction& ins) {
        if (!remaining_) throw ir::Error{7, fn.method->token, ins.il, "instruction limit", fn.origin};
        --remaining_;
    };
    const auto construct = [&](Value task) -> Value {
        if (task.kind != Kind::TaskValue || !task.bits) site.error(3, "missing preserved task");
        static_cast<void>(task_values_.get(task.bits));
        const auto& ctor = graph.constructor();
        Value result{0, Kind::ValueTaskInt, graph.output().token};
        uint32_t token = 0, capture = 0;
        std::array<Value, 2> stack{};
        size_t top = 0;
        for (size_t pc = 0; pc < ctor.code.size();) {
            const auto field = graph.store(pc);
            const auto& ins = ctor.code[pc++];
            tick(ctor, ins);
            switch (ins.op) {
            case 2: stack.at(top++) = {0, Kind::ValueTaskAddress}; break;
            case 3: stack.at(top++) = task; break;
            case 0x2d:
                if (stack.at(--top).bits) pc = ins.target;
                break;
            case 0x16: case 0x17: stack.at(top++) = {ins.operand, Kind::I32}; break;
            case 0x7c:
                if (top != 1 || field != Field::Result || stack[0].kind != Kind::ValueTaskAddress)
                    site.error(3, "invalid preserved result address");
                stack[0].kind = Kind::ByRef;
                break;
            case 0xfe15:
                if (stack.at(--top).kind != Kind::ByRef) site.error(3, "invalid preserved result initializer");
                result.count = 0;
                break;
            case 0x7d:
                if (top != 2 || stack[0].kind != Kind::ValueTaskAddress)
                    site.error(3, "invalid preserved task store");
                if (field == Field::Object) {
                    result.bits = stack[1].bits;
                    result.high = 1;
                } else if (field == Field::Token) token = stack[1].bits;
                else if (field == Field::Capture) capture = stack[1].bits;
                else site.error(3, "invalid preserved task slot");
                top = 0;
                break;
            case 0x2a:
                if (top || result.bits != task.bits || result.high != 1 || token || capture != 1)
                    site.error(3, "invalid preserved task layout");
                return result;
            default: site.error(3, "invalid preserved task construction");
            }
        }
        site.error(3, "preserved constructor falls through");
    };
    Value top{};
    const auto& fn = graph.getter();
    for (size_t pc = 0; pc < fn.code.size();) {
        const auto& ins = fn.code[pc++];
        tick(fn, ins);
        switch (ins.op) {
        case 2: top = receiver; break;
        case 0x7b: {
            const auto current = load(top);
            top = {current.high ? current.bits : 0u, Kind::Object};
            break;
        }
        case 0x2c: case 0x2d:
            if ((top.bits != 0) == (ins.op == 0x2d)) pc = ins.target;
            top = {};
            break;
        case 0x71: top = load(top); break;
        case 0x28: case 0x73: {
            if (frames_.size() + 1 >= depth_) site.error(7, "preserved task call depth");
#ifdef NOVACLR_BCL_AUDIT
            const auto event = [&](const char* action) {
                const auto* sha = fn.origin->sha256.data();
                const auto& child = ins.op == 0x28 ? graph.read_program()->entry() : graph.constructor();
                priority_linked(sha, fn.method->token, ins.il, ins.operand, sha, child.method->token,
                                child.method->type.c_str(), child.method->name.c_str(), action);
            };
            event("enter");
            try {
#endif
                top = ins.op == 0x28 ? run_value_read(*graph.read_program(), top, site, 1) : construct(top);
#ifdef NOVACLR_BCL_AUDIT
            } catch (...) {
                event("unwind");
                throw;
            }
            event("return");
#endif
            break;
        }
        case 0x2a:
            if (top.kind != Kind::ValueTaskInt) site.error(3, "invalid preserved result");
            return top;
        default: site.error(3, "invalid preserve opcode");
        }
    }
    site.error(3, "preserve falls through");
}
