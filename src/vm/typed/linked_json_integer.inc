// Each pair of reader entry points shares the exact out slot with its private core.
// Verify the parameter metadata independently of the byref signature.
bool json_integer_out(const Module& module, const Method& method) {
    const auto& tables = module.tables;
    const auto row = method.token & 0xffffffu;
    const auto first = tables.get(6, row, 5);
    const auto end = row == tables.count(6) ? tables.count(8) + 1 : tables.get(6, row + 1, 5);
    return first && end > first && end <= tables.count(8) + 1 && end - first == method.parameter_count &&
           tables.get(8, first, 1) == 1 &&
           tables.get(8, first, 0) == 2 && (method.parameter_count == 1 ||
           (tables.get(8, first + 1, 1) == 2 && !tables.get(8, first + 1, 0)));
}

bool json_integer_locals(const Module& module, const Method& method, uint8_t first) {
    const auto row = method.local_signature & 0xffffffu;
    if (method.local_signature >> 24 != 17 || !row || row > module.tables.count(17)) return false;
    Shape local(module, module.tables.blob(module.tables.get(17, row, 0)));
    return first == 14 ? method.local_count == 1 && local.end({7, 1, 14}) :
                         method.local_count == 2 && local.end({7, 2, first, 8});
}

bool json_integer_core(const Module& module, const Method& method, LinkedSignature& slots) {
    const auto tag = linked_integer_text::reader_tag(method.name, &linked_integer_text::Overload::core);
    if (method.type != "System.Text.Json.Utf8JsonReader" || !tag ||
        method.flags != 0x93 || method.impl_flags != 0x100 || method.calling_convention ||
        method.has_sections || !method.il_size || method.parameter_count != 2 ||
        metadata::token_identity(module.pe, module.tables) != json_identity ||
        !json_named_value(module, module.owners.at(method.token), "Utf8JsonReader") ||
        !json_integer_out(module, method) || !json_integer_locals(module, method, tag)) return false;
    Shape sig(module, {method.signature_offset, method.signature_size});
    if (!sig.take({0, 2, 2, 0x10, tag}) || !json_bytes(sig) || !sig.end()) return false;
    slots = {{{Kind::I32}, {linked_integer_text::output(tag), {Kind::ReadOnlyByteSpan}}, false}, 2, {0x10, 0x15}};
    slots.out_parameters = 1;
    return true;
}

bool json_format_signature(const Module& module, const Method& method, LinkedSignature& slots) {
    if (method.type != "System.Text.Json.ThrowHelper" || method.name != "ThrowFormatException" ||
        method.flags != 0x96 || method.impl_flags || method.calling_convention || method.parameter_count != 1 ||
        method.has_sections || !method.il_size || metadata::token_identity(module.pe, module.tables) != json_identity ||
        !json_integer_locals(module, method, 14)) return false;
    Shape sig(module, {method.signature_offset, method.signature_size});
    uint32_t token = 0;
    if (!sig.take({0, 1, 1, 0x11}) || !sig.type_def(token) || !sig.end() || enum_tag(module, token, true) != 8)
        return false;
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if (t.string(t.get(2, row, 1)) != "NumericType" || t.string(t.get(2, row, 2)) != "System.Text.Json")
        return false;
    slots = {{{}, {{Kind::I32}}, false}, 1, {0x11}};
    return true;
}
