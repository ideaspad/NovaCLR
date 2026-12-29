// ObjectHandleOnStack is a VM transition, not a portable pointer. Verify
// the actual Create<object> projection, including its Unsafe.AsPointer call
// and sole pointer field. Keep only the checked frame and slot in the VM.
bool monitor_handle(const Module& module, uint32_t token, const Method& method) {
    const auto& t = module.tables;
    const auto owner = token & 0xffffffu;
    const auto& type = module.classes.at(token);
    if (type.generic || !linked_time::named(module, type.base, "ValueType") || method.il_size != 12)
        return false;
    const auto field = t.get(2, owner, 4);
    const auto end = owner == t.count(2) ? t.count(4) + 1 : t.get(2, owner + 1, 4);
    if (!field || field > t.count(4) || field + 1 != end || t.get(4, field, 0) != 1 ||
        t.string(t.get(4, field, 1)) != "_ptr" || blob(module, 4, field, 2) != Bytes{6, 15, 1}) return false;
    for (uint32_t i = 1; i <= t.count(15); ++i)
        if (t.get(15, i, 2) == owner) return false;
    for (uint32_t i = 1; i <= t.count(16); ++i)
        if (t.get(16, i, 1) == field) return false;
    const metadata::ByteReader il(module.image.bytes);
    const auto start = method.il_offset;
    if (il.read8(start) != 0x02 || il.read8(start + 1) != 0x28 || il.read8(start + 6) != 0x73 ||
        il.read8(start + 11) != 0x2a) return false;
    const auto spec = il.read32(start + 2);
    const auto row = spec & 0xffffffu;
    if (spec >> 24 != 43 || !row || row > t.count(43) ||
        blob(module, 43, row, 1) != Bytes{10, 1, 0x1e, 0}) return false;
    const auto coded = t.get(43, row, 0);
    if ((coded & 1u) || !(coded >> 1) || (coded >> 1) > t.count(6)) return false;
    const auto& cast = definition(module.image, 0x06000000u | (coded >> 1));
    uint32_t bound = 0;
    if (cast.type != "System.Runtime.CompilerServices.Unsafe" || cast.name != "AsPointer" ||
        !timeout_class(module, module.owners.at(cast.token), "System.Runtime.CompilerServices", "Unsafe", 0x100181) ||
        !timeout_declaration(module, cast, 0x96, 0x10, 0x100) ||
        !timeout_generic(module, cast, bound, 0x20) || bound ||
        signature(module.image, cast) != Bytes{0x10, 1, 1, 15, 1, 16, 0x1e, 0}) return false;
    const auto ctor_token = il.read32(start + 7);
    if (ctor_token >> 24 != 6 || !(ctor_token & 0xffffffu) || (ctor_token & 0xffffffu) > t.count(6))
        return false;
    const auto& ctor = definition(module.image, ctor_token);
    const auto init = ctor.il_offset;
    return module.owners.at(ctor_token) == token && ctor.name == ".ctor" &&
        timeout_declaration(module, ctor, 0x1881, 0x20) && ctor.il_size == 8 &&
        signature(module.image, ctor) == Bytes{0x20, 1, 1, 15, 1} && il.read8(init) == 0x02 &&
        il.read8(init + 1) == 0x03 && il.read8(init + 2) == 0x7d &&
        il.read32(init + 3) == (0x04000000u | field) && il.read8(init + 7) == 0x2a;
}

// LibraryImport normalizes the QCall's I4 result to Boolean in a managed
// overload. Only this private signature can borrow the caller's handle.
bool monitor_wait_signature(const Module& module, const Method& method, LinkedSignature& result) {
    const auto& t = module.tables;
    Shape shape(module, t.blob(t.get(6, method.token & 0xffffffu, 4)));
    uint32_t handle = 0;
    if (!shape.take({0, 2, 2, 0x11}) || !shape.type_def(handle) || !shape.end({8}) ||
        !timeout_class(module, handle, "System.Runtime.CompilerServices", "ObjectHandleOnStack", 0x100108))
        return false;
    result = {{{Kind::I32}, {{Kind::ReadOnlyObjectAddress, handle}, {Kind::I32}}, false}, 2, {0x11, 8}};
    return true;
}

bool monitor_import(const Module& module, const Method& method, std::string_view name, uint16_t flags = 0x2091) {
    const auto& t = module.tables;
    const auto row = method.token & 0xffffffu;
    if (method.flags != flags || method.impl_flags != 0x80 || method.il_size || method.calling_convention ||
        t.get(6, row, 0) || t.get(6, row, 1) != 0x80 || t.get(6, row, 2) != flags ||
        t.string(t.get(6, row, 3)) != method.name) return false;
    const auto range = t.blob(t.get(6, row, 4));
    if (range.offset != method.signature_offset || range.size != method.signature_size) return false;
    bool found = false;
    for (uint32_t i = 1; i <= t.count(28); ++i) {
        if (t.get(28, i, 1) != ((row << 1) | 1u)) continue;
        const auto library = t.get(28, i, 3);
        if (found || !library || library > t.count(26) || t.get(28, i, 0) != 0x101 ||
            t.string(t.get(28, i, 2)) != name || t.string(t.get(26, library, 0)) != "QCall") return false;
        found = true;
    }
    return found;
}

// Contended acquisition cannot proceed to a native wait. The ownership
// error on Exit needs no scheduler, and is handled by the same lock table.
bool monitor_boundary(const LinkedFunction& body, const Method& method, const Bytes& args, LinkedEdge& edge) {
    if (!body.monitor()) return false;
    const auto& caller = body.function.method->name;
    const bool leave = caller == "Exit_Slowpath";
    const bool enter = caller == "Enter_Slowpath";
    const bool pulse = caller == "Pulse" || caller == "PulseAll";
    const bool wait = body.monitor_wait_wrapper();
    const bool bridge = body.monitor_wait_bridge();
    if (!leave && !enter && !pulse && !wait && !bridge && caller != "TryEnter_Slowpath") return false;
    const auto& module = *body.module;
    const auto& t = module.tables;
    const auto row = method.token & 0xffffffu;
    Shape shape(module, t.blob(t.get(6, row, 4)));
    uint32_t token = 0;
    auto kind = LinkedKind::MonitorSlow;
    if (method.type == "System.Runtime.CompilerServices.ObjectHandleOnStack" && method.name == "Create") {
        uint32_t bound = 0;
        if (bridge || args != Bytes{10, 1, 28} || !timeout_declaration(module, method, 0x93, 0x10) ||
            !timeout_generic(module, method, bound, 4) || bound ||
            !shape.take({0x10, 1, 1, 0x11}) || !shape.type_def(token) || !shape.end({0x10, 0x1e, 0}) ||
            module.owners.at(method.token) != token || !monitor_handle(module, token, method)) return false;
        edge.signature = {{Kind::ReadOnlyObjectAddress, token}, {{Kind::ReadOnlyObjectAddress}}, false};
        if (leave || pulse || wait) kind = LinkedKind::MonitorHandle;
    } else if (method.type == monitor_type && !wait) {
        if (!args.empty() || module.owners.at(method.token) != body.function.owner ||
            (!bridge && method.name != caller)) return false;
        if (bridge) {
            if (method.name != "<Wait>g____PInvoke|24_0" ||
                !monitor_import(module, method, "Monitor_Wait", 0x2093) ||
                !shape.take({0, 2, 8, 0x11}) || !shape.type_def(token) || !shape.end({8}) ||
                token != body.function.signature.parameters.front().token) return false;
            edge.signature = {{Kind::I32}, {{Kind::ReadOnlyObjectAddress, token}, {Kind::I32}}, false};
            kind = LinkedKind::MonitorWait;
        } else if (pulse) {
            const bool all = caller == "PulseAll";
            if (!monitor_import(module, method, all ? "Monitor_PulseAll" : "Monitor_Pulse") ||
                !shape.take({0, 1, 1, 0x11}) || !shape.type_def(token) || !shape.end()) return false;
            edge.signature = {{}, {{Kind::ReadOnlyObjectAddress, token}}, false};
            kind = all ? LinkedKind::MonitorPulseAll : LinkedKind::MonitorPulse;
        } else if (leave) {
            uint32_t action = 0, parameter = 0;
            if (!monitor_import(module, method, "Monitor_Exit_Slowpath") || !shape.take({0, 2, 1, 0x11}) ||
                !shape.type_def(token) || !shape.take({0x11}) || !shape.type_def(action) || !shape.end() ||
                !monitor_leave_type(module, *body.function.method, parameter) || action != parameter) return false;
            edge.signature = {{}, {{Kind::ReadOnlyObjectAddress, token}, {Kind::I32}}, false};
            kind = LinkedKind::MonitorLeave;
        } else if (enter) {
            if (!monitor_import(module, method, "Monitor_Enter_Slowpath") || !shape.take({0, 1, 1, 0x11}) ||
                !shape.type_def(token) || !shape.end()) return false;
            edge.signature = {{}, {{Kind::ReadOnlyObjectAddress, token}}, false};
        } else {
            if (!monitor_import(module, method, "Monitor_TryEnter_Slowpath") || !shape.take({0, 2, 8, 0x11}) ||
                !shape.type_def(token) || !shape.end({8})) return false;
            edge.signature = {{Kind::I32}, {{Kind::ReadOnlyObjectAddress, token}, {Kind::I32}}, false};
        }
    } else return false;
    if (!timeout_class(module, token, "System.Runtime.CompilerServices", "ObjectHandleOnStack", 0x100108))
        return false;
    edge.kind = kind;
    if (kind != LinkedKind::MonitorSlow) edge.service = &method;
    return true;
}
