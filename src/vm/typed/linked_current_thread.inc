// CoreLib uses the same Thread TypeDef in its static field, its two
// managed return signatures and the single local borrowed by the QCall.
constexpr Type current_thread_type{Kind::SyncPrimitive, sync_primitive::ActiveThread};

bool current_thread_method(const Module& module, const Method& method, bool initialize) {
    if (method.type != "System.Threading.Thread" || !linked_static_body(method) ||
        method.name != (initialize ? "InitializeCurrentThread" : "get_CurrentThread") ||
        method.flags != (initialize ? 0x91u : 0x896u) || method.impl_flags != (initialize ? 8u : 0u) ||
        method.calling_convention || method.parameter_count || method.has_sections) return false;
    const auto owner = module.owners.at(method.token);
    const auto& t = module.tables;
    const auto row = method.token & 0xffffffu;
    const auto range = t.blob(t.get(6, row, 4));
    Shape sig(module, range);
    uint32_t type = 0;
    if (!timeout_class(module, owner, "System.Threading", "Thread", 0x100101) ||
        module.classes.at(owner).generic || range.offset != method.signature_offset ||
        range.size != method.signature_size || t.get(6, row, 1) != method.impl_flags ||
        t.get(6, row, 2) != method.flags || t.string(t.get(6, row, 3)) != method.name ||
        !sig.take({0, 0, 0x12}) || !sig.type_def(type) || type != owner || !sig.end()) return false;
    if (!initialize) return !method.local_count && !method.local_signature;
    const auto local = method.local_signature & 0xffffffu;
    if (method.local_count != 1 || method.local_signature >> 24 != 17 || !local || local > t.count(17))
        return false;
    Shape locals(module, t.blob(t.get(17, local, 0)));
    return locals.take({7, 1, 0x12}) && locals.type_def(type) && type == owner && locals.end();
}

// The attribute constructor in CoreLib is a MethodDef, unlike an
// application's ThreadStaticAttribute MemberRef.
bool current_thread_static(const Module& module, uint32_t row) {
    const auto& t = module.tables;
    bool found = false;
    for (uint32_t i = 1; i <= t.count(12); ++i) {
        if (t.get(12, i, 0) != ((row << 5) | 1u)) continue;
        const auto ctor = t.get(12, i, 1);
        if ((ctor & 7u) != 2 || !(ctor >> 3) || (ctor >> 3) > t.count(6)) return false;
        const auto& attr = definition(module.image, 0x06000000u | (ctor >> 3));
        if (found || attr.name != ".ctor" || !timeout_declaration(module, attr, 0x1886, 0x20) ||
            !timeout_class(module, module.owners.at(attr.token), "System", "ThreadStaticAttribute", 0x100001) ||
            signature(module.image, attr) != Bytes{0x20, 0, 1} || blob(module, 12, i, 2) != Bytes{1, 0, 0, 0})
            return false;
        found = true;
    }
    return found;
}

bool current_thread_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const bool store = body.current_thread(true);
    const auto& module = *body.module;
    const auto& method = *body.function.method;
    const auto& t = module.tables;
    const auto row = ins.operand & 0xffffffu;
    const metadata::ByteReader bytes(module.image.bytes, {method.il_offset, method.il_size});
    if (ins.op != (store ? 0x80u : 0x7eu) || ins.operand >> 24 != 4 || !row || row > t.count(4) ||
        !valid_linked_internal(body) || ins.il > method.il_size || method.il_size - ins.il < 5 ||
        bytes.read8(method.il_offset + ins.il) != ins.op ||
        bytes.read32(method.il_offset + ins.il + 1) != ins.operand ||
        module.owners.at(ins.operand) != body.function.owner || t.get(4, row, 0) != 0x11 ||
        t.string(t.get(4, row, 1)) != "t_currentThread") return false;
    Shape field(module, t.blob(t.get(4, row, 2)));
    uint32_t type = 0;
    if (!field.take({6, 0x12}) || !field.type_def(type) || type != body.function.owner ||
        !field.end() || !current_thread_static(module, row)) return false;
    edge.kind = store ? LinkedKind::StoreField : LinkedKind::LoadField;
    edge.field = LinkedField::CurrentThread;
    if (store) edge.signature.parameters = {current_thread_type};
    else edge.signature.result = current_thread_type;
    return true;
}

// Reuse Monitor's checked ObjectHandleOnStack transition. A writable
// Thread local stays a frame slot throughout. No raw pointer is exposed.
bool current_thread_transition(const LinkedFunction& body, const Instruction& ins, const Method& method,
                               const Bytes& args, LinkedEdge& edge) {
    if (!body.current_thread(true) || ins.op != 0x28 || ins.tail || ins.constraint) return false;
    const auto& module = *body.module;
    const auto& t = module.tables;
    Shape sig(module, {method.signature_offset, method.signature_size});
    uint32_t handle = 0;
    if (method.type == "System.Runtime.CompilerServices.ObjectHandleOnStack" && method.name == "Create") {
        uint32_t bound = 0, type = 0;
        const auto row = ins.operand & 0xffffffu;
        if (ins.operand >> 24 != 43 || !row || row > t.count(43) || args.empty() ||
            t.get(43, row, 0) != ((method.token & 0xffffffu) << 1) ||
            !timeout_declaration(module, method, 0x93, 0x10) || !timeout_generic(module, method, bound, 4) ||
            bound || !sig.take({0x10, 1, 1, 0x11}) || !sig.type_def(handle) || !sig.end({0x10, 0x1e, 0}) ||
            module.owners.at(method.token) != handle || !monitor_handle(module, handle, method)) return false;
        Shape spec(module, t.blob(t.get(43, row, 1)));
        if (!spec.take({10, 1, 0x12}) || !spec.type_def(type) || type != body.function.owner || !spec.end())
            return false;
        edge.kind = LinkedKind::ThreadHandle;
        edge.signature = {{Kind::ReferenceAddress, handle}, {{Kind::ReferenceAddress, type}}, false};
    } else if (method.type == "System.Threading.Thread" && method.name == "GetCurrentThread") {
        if (!args.empty() || ins.operand != method.token || module.owners.at(method.token) != body.function.owner ||
            !monitor_import(module, method, "ThreadNative_GetCurrentThread") ||
            !sig.take({0, 1, 1, 0x11}) || !sig.type_def(handle) || !sig.end()) return false;
        edge.kind = LinkedKind::GetCurrentThread;
        edge.signature.parameters = {{Kind::ReferenceAddress, handle}};
    } else return false;
    if (!timeout_class(module, handle, "System.Runtime.CompilerServices", "ObjectHandleOnStack", 0x100108))
        return false;
    edge.service = &method;
    return true;
}
