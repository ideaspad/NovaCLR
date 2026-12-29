// CoreLib's handle contains a single void*. The VM keeps only the checked
// active frame and slot. Neither Unsafe.AsPointer nor the QCall receives a
// host pointer, and the original constructor must still execute its stfld.
bool string_handle_layout(const Module& module, uint32_t owner) {
    if (!timeout_class(module, owner, "System.Runtime.CompilerServices", "StringHandleOnStack", 0x100108))
        return false;
    const auto& type = module.classes.at(owner);
    if (type.generic || !linked_time::named(module, type.base, "ValueType")) return false;
    const auto& t = module.tables;
    const auto row = owner & 0xffffffu;
    const auto field = t.get(2, row, 4);
    const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
    if (!field || field > t.count(4) || field + 1 != end || t.get(4, field, 0) != 1 ||
        t.string(t.get(4, field, 1)) != "_ptr" || blob(module, 4, field, 2) != Bytes{6, 15, 1}) return false;
    for (uint32_t i = 1; i <= t.count(15); ++i)
        if (t.get(15, i, 2) == row) return false;
    for (uint32_t i = 1; i <= t.count(16); ++i)
        if (t.get(16, i, 1) == field) return false;
    return true;
}

bool string_handle_signature(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.name != ".ctor" || method.type != "System.Runtime.CompilerServices.StringHandleOnStack" ||
        !timeout_declaration(module, method, 0x1883, 0x20) || method.parameter_count != 1 ||
        signature(module.image, method) != Bytes{0x20, 1, 1, 0x10, 14} || method.il_size != 13 ||
        !string_handle_layout(module, module.owners.at(method.token))) return false;
    const metadata::ByteReader il(module.image.bytes);
    const auto at = method.il_offset;
    if (il.read8(at) != 2 || il.read8(at + 1) != 3 || il.read8(at + 2) != 0x28 ||
        il.read8(at + 7) != 0x7d || il.read8(at + 12) != 0x2a) return false;
    result = {{{}, {linked_string_slot}, true}, 1, {0x10}};
    return true;
}

bool string_pool_service(const LinkedFunction& body, const Method& method, const Bytes& args, LinkedEdge& edge) {
    const auto& module = *body.module;
    if (body.string_handle_ctor()) {
        uint32_t bound = 0;
        if (args != Bytes{10, 1, 14} || method.name != "AsPointer" ||
            method.type != "System.Runtime.CompilerServices.Unsafe" ||
            !timeout_class(module, module.owners.at(method.token), "System.Runtime.CompilerServices", "Unsafe", 0x100181) ||
            !timeout_declaration(module, method, 0x96, 0x10, 0x100) ||
            !timeout_generic(module, method, bound, 0x20) || bound ||
            signature(module.image, method) != Bytes{0x10, 1, 1, 15, 1, 16, 0x1e, 0}) return false;
        edge.kind = LinkedKind::StringPointer;
        edge.signature = {{Kind::NativeAddress, body.function.owner}, {linked_string_slot}, false};
    } else if (body.string_pool_call()) {
        if (!args.empty() || method.type != "System.String" || method.name != body.function.method->name ||
            module.owners.at(method.token) != body.function.owner ||
            !monitor_import(module, method, method.name == "Intern" ? "String_Intern" : "String_IsInterned"))
            return false;
        const auto& t = module.tables;
        Shape sig(module, t.blob(t.get(6, method.token & 0xffffffu, 4)));
        uint32_t handle = 0;
        if (!sig.take({0, 1, 1, 0x11}) || !sig.type_def(handle) || !sig.end() ||
            !string_handle_layout(module, handle)) return false;
        edge.kind = LinkedKind::StringPoolCall;
        edge.signature = {{}, {{Kind::ReadOnlyObjectAddress, handle}}, false};
    } else return false;
    edge.service = &method;
    return true;
}
