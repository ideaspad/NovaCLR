// Included by linked_span.cpp. A foreign table getter owns the FieldRVA,
// whereas its constructor, GetReference and Unsafe.Add belong to CoreLib.
// Resolve every TypeRef in the caller, including the span in the parameter.
bool linked_external_bytes(const Module& module, const Method& method, const LinkedModules& bindings,
                           LinkedSignature& slots) {
    if (!xml_table_owner(module, method)) return false;
    if (method.name == "get_CharProperties") {
        LinkedByteTable table;
        if (!byte_table(module, method, &bindings, table)) return false;
        slots = {{linked_byte_span, {}, false}, 0x15, {}};
        return true;
    }
    if (method.name != "GetCharProperties" || method.flags != 0x91u || method.impl_flags != 0x100u ||
        method.local_count || method.has_sections || method.calling_convention || method.parameter_count != 1)
        return false;
    Slots sig(module, {method.signature_offset, method.signature_size});
    if (!sig.take({0, 1, 9, 3}) || !sig.end()) return false;
    slots = {{{Kind::I32}, {{Kind::I32}}, false}, 9, {3}};
    return true;
}

LinkedTarget linked_byte_helper(const LinkedFunction& body, const Instruction& ins) {
    if (!body.bindings || !body.module || !body.function.method ||
        body.function.method->name != "GetCharProperties" || !valid_linked_internal(body) ||
        ins.op != 0x28 || ins.operand >> 24 != 43) return {};
    const auto& source = *body.module;
    const auto& t = source.tables;
    const auto spec = ins.operand & rid_mask;
    if (!spec || spec > t.count(43)) return {};
    const auto member = t.get(43, spec, 0);
    const auto row = member >> 1;
    Slots arguments(source, t.blob(t.get(43, spec, 1)));
    if (!(member & 1u) || !row || row > t.count(10) ||
        !arguments.take({0x0a, 1, 5}) || !arguments.end()) return {};
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1) return {};
    const auto name = t.string(t.get(10, row, 1));
    const bool reference = name == "GetReference";
    const auto ns = reference ? "System.Runtime.InteropServices" : "System.Runtime.CompilerServices";
    const auto type = reference ? "MemoryMarshal" : "Unsafe";
    if ((!reference && name != "Add") || !runtime_type(source, parent >> 3, type, ns)) return {};
    uint32_t declaring = 0;
    const auto* core = body.bindings->runtime_definition(source, 0x01000000u | (parent >> 3), declaring);
    if (!core || !linked_core_module(*core) || !top_level(*core, declaring, ns, type, 0x100181u, "Object"))
        return {};
    Slots sig(source, t.blob(t.get(10, row, 2)));
    if (reference) {
        if (!sig.take({0x10, 1, 1, 0x10, 0x1e, 0, 0x15, 0x11})) return {};
        const auto token = external_span_token(source, sig);
        uint32_t span = 0;
        if (!token || !sig.take({1, 0x1e, 0}) || !sig.end() ||
            body.bindings->runtime_definition(source, token, span) != core || !span_type(*core, span)) return {};
    } else if (!sig.take({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8}) || !sig.end()) return {};

    const auto rid = declaring & rid_mask;
    const auto& ct = core->tables;
    const auto end = rid == ct.count(2) ? ct.count(6) + 1 : ct.get(2, rid + 1, 5);
    const Method* found = nullptr;
    for (auto i = ct.get(2, rid, 5); i < end; ++i) {
        const auto& method = core->image.methods.at(i - 1);
        if (method.name != name) continue;
        if (reference) {
            LinkedSignature expected;
            if (!linked_byte_reference_signature(*core, method, expected)) continue;
        } else {
            Slots target(*core, ct.blob(ct.get(6, i, 4)));
            if (!target.take({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8}) || !target.end()) continue;
            if (method.flags != 0x96u || method.impl_flags != 0x100u || method.calling_convention != 0x10 ||
                method.parameter_count != 2 || method.local_count || method.has_sections) return {};
        }
        if (found || owner(*core, method) != declaring || &body.bindings->checked(core->image, method) != core)
            return {};
        found = &method;
    }
    return found ? LinkedTarget{&core->image, found, {}} : LinkedTarget{};
}

bool linked_byte_helper_call(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    if (!body.bindings || body.function.method->name != "GetCharProperties" || !valid_linked_internal(body) ||
        ins.op != 0x28 || edge.exception) return false;
    const auto* target = edge.target;
    if (ins.operand >> 24 == 6) {
        return edge.kind == LinkedKind::Call && !edge.service && target &&
            target->bindings == body.bindings && target->module == body.module &&
            target->function.owner == body.function.owner && target->function.method &&
            target->function.method->token == ins.operand && valid_linked_internal(*target) &&
            target->function.signature.result == linked_byte_span &&
            indirect::equal(edge.signature, target->function.signature);
    }
    const auto selected = linked_byte_helper(body, ins);
    if (!selected.method) return false;
    if (selected.method->name == "GetReference") {
        return edge.kind == LinkedKind::Call && !edge.service && target &&
            target->bindings == body.bindings && target->function.origin == selected.image &&
            target->function.method == selected.method && valid_linked_internal(*target) &&
            target->function.signature.result == linked_byte_reference &&
            indirect::equal(edge.signature, target->function.signature);
    }
    const Signature expected{linked_byte_reference, {linked_byte_reference, {Kind::I32}}, false};
    return edge.kind == LinkedKind::ByteElementOffset && edge.service == selected.method && !target &&
           indirect::equal(edge.signature, expected);
}
