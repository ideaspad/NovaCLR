// Internal ThreadHandle values are checked managed IDs. Only the original
// IsAlive graph may observe the terminal-state projection, never a host
// pointer or a public ThreadState result.
bool thread_handle_layout(const Module& module, uint32_t owner) {
    if (!timeout_class(module, owner, "System.Threading", "ThreadHandle", 0x100108)) return false;
    const auto& type = module.classes.at(owner);
    if (type.generic || !linked_time::named(module, type.base, "ValueType")) return false;
    const auto& t = module.tables;
    const auto row = owner & 0xffffffu;
    const auto field = t.get(2, row, 4);
    const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
    if (!field || field > t.count(4) || end != field + 1 || t.get(4, field, 0) != 0x21 ||
        t.string(t.get(4, field, 1)) != "_ptr" || blob(module, 4, field, 2) != Bytes{6, 0x18}) return false;
    for (uint32_t i = 1; i <= t.count(15); ++i)
        if (t.get(15, i, 2) == row) return false;
    for (uint32_t i = 1; i <= t.count(16); ++i)
        if (t.get(16, i, 1) == field) return false;
    return true;
}

bool thread_state_signature(const Module& module, const Method& method, LinkedSignature& slots, Type& receiver) {
    if (sizeof(void*) != 8 || !linked_core_module(module)) return false;
    const auto owner = module.owners.at(method.token);
    if (method.type == "System.Threading.ThreadHandle" && method.name == ".ctor") {
        if (!timeout_declaration(module, method, 0x1883, 0x20) || method.parameter_count != 1 ||
            !thread_handle_layout(module, owner) || signature(module.image, method) != Bytes{0x20, 1, 1, 0x18})
            return false;
        slots = {{{}, {{Kind::I64}}, true}, 1, {0x18}};
        receiver = {Kind::ReadOnlyObjectAddress, owner};
        return true;
    }
    if (method.type == "System.GC" && method.name == "KeepAlive") {
        if (!timeout_class(module, owner, "System", "GC", 0x100181) || method.parameter_count != 1 ||
            !timeout_declaration(module, method, 0x96, 0, 8) || signature(module.image, method) != Bytes{0, 1, 1, 28})
            return false;
        // A private specialization of the object parameter. Retain the
        // tagged Thread until the real managed KeepAlive frame returns.
        slots = {{{}, {current_thread_type}, false}, 1, {28}};
        receiver = {};
        return true;
    }
    if (method.type != "System.Threading.Thread" || method.parameter_count ||
        !timeout_class(module, owner, "System.Threading", "Thread", 0x100101) || module.classes.at(owner).generic)
        return false;
    const bool handle = method.name == "GetNativeHandle";
    if (!timeout_declaration(module, method, handle ? 0x83 : 0x886, 0x20)) return false;
    if (method.name == "get_IsAlive") {
        if (signature(module.image, method) != Bytes{0x20, 0, 2}) return false;
        slots = {{{Kind::I32}, {}, true}, 2, {}};
    } else {
        Shape sig(module, {method.signature_offset, method.signature_size});
        uint32_t type = 0;
        if (!sig.take({0x20, 0, 0x11}) || !sig.type_def(type) || !sig.end()) return false;
        if (handle ? !thread_handle_layout(module, type) :
            method.name != "get_ThreadState" || !timeout_class(module, type, "System.Threading", "ThreadState", 0x101) ||
            !linked_time::named(module, module.classes.at(type).base, "Enum")) return false;
        slots = {{{Kind::I32}, {}, true}, 0x11, {}};
    }
    receiver = current_thread_type;
    return true;
}

bool thread_state_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    if (!valid_linked_internal(body)) return false;
    const auto& module = *body.module;
    const auto& t = module.tables;
    const auto& method = *body.function.method;
    const auto row = ins.operand & 0xffffffu;
    const metadata::ByteReader il(module.image.bytes, {method.il_offset, method.il_size});
    if (ins.operand >> 24 != 4 || !row || row > t.count(4) || ins.il > method.il_size ||
        method.il_size - ins.il < 5 || il.read8(method.il_offset + ins.il) != ins.op ||
        il.read32(method.il_offset + ins.il + 1) != ins.operand || blob(module, 4, row, 2) != Bytes{6, 0x18})
        return false;
    const auto owner = module.owners.at(ins.operand);
    const auto flags = t.get(4, row, 0);
    const auto name = t.string(t.get(4, row, 1));
    if (body.thread_native() && ins.op == 0x7b && owner == body.function.owner &&
        name == "_DONT_USE_InternalThread" && flags == 1) {
        edge.kind = LinkedKind::LoadField;
        edge.field = LinkedField::ThreadIdentity;
        edge.signature = {{Kind::I64}, {current_thread_type}, false};
    } else if (body.thread_native() && ins.op == 0x7e && name == "Zero" && flags == 0x36 &&
               timeout_class(module, owner, "System", "IntPtr", 0x102109)) {
        edge.kind = LinkedKind::LoadField;
        edge.field = LinkedField::NativeZero;
        edge.signature.result = {Kind::I64};
    } else if (body.thread_handle_ctor() && ins.op == 0x7d && owner == body.function.owner &&
               name == "_ptr" && flags == 0x21) {
        edge.kind = LinkedKind::StoreField;
        edge.field = LinkedField::ThreadHandleValue;
        edge.signature.parameters = {body.receiver, {Kind::I64}};
    } else return false;
    return true;
}

// Read the two observable state constants from the exact enum returned
// by the caller. The managed IsAlive body owns the terminal-state mask.
bool thread_state_values(const LinkedFunction& body, std::vector<uint32_t>& values) {
    const auto& module = *body.module;
    const auto& method = *body.function.method;
    Shape sig(module, {method.signature_offset, method.signature_size});
    uint32_t type = 0;
    if (!sig.take({0x20, 0, 0x11}) || !sig.type_def(type) || !sig.end()) return false;
    const auto& t = module.tables;
    const auto row = type & 0xffffffu;
    const auto first = t.get(2, row, 4);
    const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
    if (!first || first >= end || end > t.count(4) + 1 || t.get(4, first, 0) != 0x606 ||
        t.string(t.get(4, first, 1)) != "value__" || blob(module, 4, first, 2) != Bytes{6, 8}) return false;
    for (const auto* name : {"Running", "Stopped"}) {
        const auto count = values.size();
        for (auto field = first + 1; field < end; ++field) {
            if (t.string(t.get(4, field, 1)) != name) continue;
            Shape value(module, t.blob(t.get(4, field, 2)));
            uint32_t owner = 0;
            if (t.get(4, field, 0) != 0x8056 || !value.take({6, 0x11}) || !value.type_def(owner) ||
                owner != type || !value.end()) return false;
            for (uint32_t i = 1; i <= t.count(11); ++i) {
                if (t.get(11, i, 1) != (field << 2)) continue;
                const auto data = t.blob(t.get(11, i, 2));
                if (t.get(11, i, 0) != 8 || data.size != 4) return false;
                values.push_back(metadata::ByteReader(module.image.bytes).read32(data.offset));
            }
        }
        if (values.size() != count + 1) return false;
    }
    return values.size() == 2 && values.front() != values.back();
}

bool thread_state_edge(const LinkedFunction& body, const Instruction& ins, const Method& method, LinkedEdge& edge) {
    const auto& module = *body.module;
    const auto& caller = *body.function.method;
    if (ins.operand != method.token || ins.constraint || ins.tail ||
        (ins.op != 0x28 && ins.op != 0x73) || ins.il > caller.il_size || caller.il_size - ins.il < 5)
        return false;
    const metadata::ByteReader il(module.image.bytes, {caller.il_offset, caller.il_size});
    if (il.read8(caller.il_offset + ins.il) != ins.op ||
        il.read32(caller.il_offset + ins.il + 1) != ins.operand) return false;
    const bool same = module.owners.at(method.token) == body.function.owner;
    if (body.thread_state() && same && ins.op == 0x28 && method.name == "GetThreadState") {
        Shape sig(module, {method.signature_offset, method.signature_size});
        uint32_t handle = 0;
        if (!monitor_import(module, method, "ThreadNative_GetThreadState") ||
            !sig.take({0, 1, 8, 0x11}) || !sig.type_def(handle) || !sig.end() ||
            !thread_handle_layout(module, handle) || !thread_state_values(body, edge.data)) return false;
        edge.kind = LinkedKind::ThreadStateQuery;
        edge.signature = {{Kind::I32}, {{Kind::I32}}, false};
        edge.service = &method;
        return true;
    }
    // Every Thread available to this projection has already started. Even
    // an exited Thread retains its nonzero identity. If that invariant ever
    // changes, stop at the resource/exception path before native dispatch.
    if (body.thread_native() && method.type == "System.SR" && method.name == "get_Argument_InvalidHandle") {
        if (ins.op != 0x28 || !timeout_declaration(module, method, 0x893, 0) ||
            signature(module.image, method) != Bytes{0, 0, 14}) return false;
        edge.kind = LinkedKind::UnsupportedBranch;
        edge.signature.result = {Kind::String};
        return true;
    }
    if (body.thread_native() && method.type == "System.Threading.ThreadStateException" && method.name == ".ctor") {
        if (ins.op != 0x73 || !timeout_declaration(module, method, 0x1886, 0x20) ||
            signature(module.image, method) != Bytes{0x20, 1, 1, 14}) return false;
        edge.kind = LinkedKind::UnsupportedBranch;
        edge.signature = {{Kind::Exception}, {{Kind::String}}, false};
        return true;
    }
    const bool ctor = body.thread_native() && method.type == "System.Threading.ThreadHandle" &&
                      method.name == ".ctor" && ins.op == 0x73;
    if (!ctor && (ins.op != 0x28 || !((same && body.thread_alive() && method.name == "get_ThreadState") ||
        (body.thread_state() && ((same && method.name == "GetNativeHandle") ||
         (method.type == "System.GC" && method.name == "KeepAlive")))))) return false;
    LinkedSignature slots;
    Type receiver;
    if (!thread_state_signature(module, method, slots, receiver)) return false;
    if (ctor) {
        edge.kind = LinkedKind::ValueCtor;
        edge.signature = {{Kind::I32}, slots.signature.parameters, false};
    } else {
        edge.signature = slots.signature;
    }
    return true;
}

bool checked_thread_state_call(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    const auto& module = *body.module;
    const auto row = ins.operand & 0xffffffu;
    if (ins.operand >> 24 != 6 || !row || row > module.image.methods.size() ||
        edge.field != LinkedField::None || !edge.text.empty() || edge.element || edge.exception ||
        !valid_linked_internal(body)) return false;
    const auto& method = definition(module.image, ins.operand);
    LinkedEdge expected;
    if (!linked_module_access(method, module.owners.at(method.token) == body.function.owner) ||
        !thread_state_edge(body, ins, method, expected) || expected.kind != edge.kind ||
        expected.service != edge.service || expected.data != edge.data ||
        !indirect::equal(expected.signature, edge.signature)) return false;
    if (edge.kind != LinkedKind::Call && edge.kind != LinkedKind::ValueCtor) return !edge.target;
    return edge.target && edge.target->module == &module && edge.target->bindings == body.bindings &&
        edge.target->function.method == &method && edge.target->thread_state_frame() &&
        valid_linked_internal(*edge.target);
}
