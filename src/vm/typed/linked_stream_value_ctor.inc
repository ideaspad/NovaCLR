// Included inside stream_async. The constructor's field references are
// relative to its declaring type, including the !0 of ValueTask<TResult>.
bool value_field(const Module& m, uint32_t owner, uint32_t token, bool read, uint32_t& field) {
    const auto& t = m.tables;
    const auto row = token & 0xffffffu;
    if (!row || (read ? token >> 24 != 10 || row > t.count(10) : token >> 24 != 4 || row > t.count(4)))
        return false;
    if (read) {
        const auto parent = t.get(10, row, 0);
        const auto index = parent >> 3;
        if ((parent & 7u) != 4 || !index || index > t.count(27)) return false;
        Shape spec(m, t.blob(t.get(27, index, 0)));
        uint32_t type = 0;
        if (!spec.take({0x15, 0x11}) || !spec.type_def(type) || type != owner || !spec.end({1, 0x13, 0}))
            return false;
    } else if (m.owners.at(token) != owner) return false;
    const auto name = t.string(t.get(read ? 10 : 4, row, 1));
    const auto bytes = blob(m, read ? 10 : 4, row, 2);
    const auto rid = owner & 0xffffffu;
    const auto end = rid < t.count(2) ? t.get(2, rid + 1, 4) : t.count(4) + 1;
    bool found = false;
    for (auto i = t.get(2, rid, 4); i < end; ++i) {
        if (t.string(t.get(4, i, 1)) != name) continue;
        if (found || t.get(4, i, 0) != 0x23 || blob(m, 4, i, 2) != bytes) return false;
        found = true;
    }
    if (!found) return false;
    using Field = StreamValueField;
    if (name == "_obj" && bytes == Bytes{6, 0x1c}) field = static_cast<uint32_t>(Field::Object);
    else if (name == "_token" && bytes == Bytes{6, 6}) field = static_cast<uint32_t>(Field::Token);
    else if (read && name == "_result" && bytes == Bytes{6, 0x13, 0}) field = static_cast<uint32_t>(Field::Result);
    else if (name == "_continueOnCapturedContext" && bytes == Bytes{6, 2})
        field = static_cast<uint32_t>(Field::Continue);
    else return false;
    return true;
}

// Retain verified opcode/operand pairs. The decoder validates branches,
// and the field operands above are resolved before any execution.
bool constructor_body(const Module& m, const Method& ctor, bool read, bool immediate, LinkedEdge& edge) {
    Function fn;
    fn.method = &ctor;
    fn.owner = m.owners.at(ctor.token);
    fn.origin = &m.image;
    if (!ctor.il_size || ctor.il_size > 64 || ctor.local_count || ctor.local_signature ||
        ctor.max_stack > 8 || ctor.has_sections || ctor.impl_flags != 0x100 || ctor.flags != 0x1886)
        return false;
    decode(m, fn);
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        if (ins.constraint || ins.tail || ins.implementation || ins.alignment || ins.read_only || ins.is_volatile)
            return false;
        uint32_t operand = ins.operand;
        switch (ins.op) {
        case 0x02: case 0x03: case 0x14: case 0x16: case 0x17: case 0x1f: case 0x2a:
            break;
        case 0x7c: case 0x7d:
            if (!value_field(m, fn.owner, ins.operand, read, operand) ||
                (ins.op == 0x7c && (immediate || operand != static_cast<uint32_t>(StreamValueField::Result))))
                return false;
            break;
        case 0xfe15: {
            const auto row = ins.operand & 0xffffffu;
            if (!read || immediate || ins.operand >> 24 != 27 || !row || row > m.tables.count(27) ||
                blob(m, 27, row, 0) != Bytes{0x13, 0}) return false;
            break;
        }
        case 0x2d:
            if (immediate || ins.target <= i || ins.target >= fn.code.size()) return false;
            operand = static_cast<uint32_t>(ins.target);
            break;
        case 0x28: {
            // Task.From* never returns null. Bind the throw branch as well.
            bool generic = false;
            const auto* target = method_definition(m, ins.operand, generic);
            if (!target || generic || immediate || target->type != "System.ThrowHelper" ||
                target->name != "ThrowArgumentNullException" || target->flags != 0x93 ||
                target->impl_flags || !target->il_size) return false;
            Shape sig(m, {target->signature_offset, target->signature_size});
            uint32_t type = 0;
            if (!sig.take({0, 1, 1, 0x11}) || !sig.type_def(type) || !sig.end() ||
                !named(m, type, "System", "ExceptionArgument", 0x100)) return false;
            break;
        }
        default: return false;
        }
        edge.data.push_back(ins.op);
        edge.data.push_back(operand);
    }
    return !fn.code.empty() && fn.code.back().op == 0x2a;
}

bool value_constructor(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& m = *body.module;
    const auto& t = m.tables;
    const auto row = ins.operand & 0xffffffu;
    const bool read = body.function.signature.result == value_int;
    const Method* target = nullptr;
    bool immediate = false;
    if (read) {
        if (ins.operand >> 24 != 10 || !row || row > t.count(10) ||
            t.string(t.get(10, row, 1)) != ".ctor") return false;
        const auto parent = t.get(10, row, 0);
        if ((parent & 7u) != 4 || !(parent >> 3) || parent >> 3 > t.count(27)) return false;
        Shape spec(m, t.blob(t.get(27, parent >> 3, 0)));
        uint32_t type = 0;
        if (!spec.take({0x15, 0x11}) || !spec.type_def(type) || !named(m, type, tasks, "ValueTask`1", 0x100101, true) ||
            !(body.value_factory() ? spec.end({1, 0x1e, 0}) : spec.end({1, 8}))) return false;
        const auto raw = blob(m, 10, row, 2);
        immediate = raw == Bytes{0x20, 1, 1, 0x13, 0};
        Shape sig(m, t.blob(t.get(10, row, 2)));
        uint32_t task_owner = 0;
        if (immediate ? body.value_factory() :
            !sig.take({0x20, 1, 1, 0x15, 0x12}) || !sig.type_def(task_owner) ||
            !named(m, task_owner, tasks, "Task`1", 0x100001, true) || !sig.end({1, 0x13, 0})) return false;
        const auto rid = type & 0xffffffu;
        const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
        for (auto i = t.get(2, rid, 5); i < end; ++i) {
            const auto& candidate = definition(m.image, 0x06000000u | i);
            if (candidate.name != ".ctor" || signature(m.image, candidate) != raw) continue;
            if (target || m.owners.at(candidate.token) != type) return false;
            target = &candidate;
        }
        if (!target) return false;
        metadata::TypeNode word{};
        word.kind = metadata::ElementType::I4;
        metadata::validate_generic_method_constraints(m.pe, t, target->token, {word}, {});
    } else {
        bool generic = false;
        target = method_definition(m, ins.operand, generic);
        if (!target || generic || target->name != ".ctor" ||
            !named(m, m.owners.at(target->token), tasks, "ValueTask", 0x100101)) return false;
        Shape sig(m, {target->signature_offset, target->signature_size});
        if (!sig.take({0x20, 1, 1}) || !task_type(sig, false) || !sig.end()) return false;
    }
    return memory_operation(edge, MemoryOp::Construct, read ? value_int : value_void,
                            {immediate ? integer : read ? task_int : task}, target) &&
           constructor_body(m, *target, read, immediate, edge);
}
