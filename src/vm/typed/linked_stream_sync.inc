// Included by linked_stream_overrides.inc. Authenticate the inner field and
// the public slot before projecting a synchronized stream's managed frame.
bool sync_stream_entry(const Method& method) {
    if (method.type != "System.IO.MemoryStream") return false;
    return method.name == "Flush" || method.name == "ReadByte" || method.name == "WriteByte" ||
        ((method.name == "Read" || method.name == "Write") && method.parameter_count == 3);
}

bool sync_stream_signature(const Module& m, const Method& method, LinkedSignature& result) {
    const auto owner = m.owners.at(method.token);
    if (!nested_stream_type(m, owner, "SyncStream") || !method.il_size || !method.has_sections ||
        method.impl_flags || method.flags != 0xc6 || method.calling_convention != 0x20) return false;
    const auto base = m.classes.at(owner).base;
    const auto* peer = matching_stream_slot(m, stream_implementation(m, base), method);
    if (!peer || !sync_stream_entry(*peer) || peer->flags != method.flags ||
        !stream_signature(m, *peer, result)) return false;
    const bool read = result.signature.result == Type{Kind::I32};
    const auto local = method.local_signature & 0xffffffu;
    if (method.local_count != (read ? 3u : 2u) || method.local_signature >> 24 != 17 ||
        !local || local > m.tables.count(17)) return false;
    Shape sig(m, m.tables.blob(m.tables.get(17, local, 0)));
    uint32_t inner = 0;
    return sig.take({7, static_cast<uint8_t>(method.local_count), 0x12}) && sig.type_def(inner) &&
           inner == base && sig.take({2}) && (!read || sig.take({8})) && sig.end();
}

std::vector<Type> sync_stream_locals(const LinkedFunction& body) {
    std::vector<Type> result{io_record::stream_type, {Kind::I32}};
    if (body.slots.signature.result.kind == Kind::I32) result.push_back({Kind::I32});
    return result;
}

bool sync_stream_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& m = *body.module;
    const auto& t = m.tables;
    const auto owner = body.function.owner & 0xffffffu;
    const auto rid = ins.operand & 0xffffffu;
    const auto end = owner == t.count(2) ? t.count(4) + 1 : t.get(2, owner + 1, 4);
    const bool store = body.sync_initializer();
    if (ins.op != (store ? 0x7du : 0x7bu) || ins.operand >> 24 != 4 || !rid || rid > t.count(4) ||
        rid != t.get(2, owner, 4) || rid + 1 != end ||
        t.get(4, rid, 0) != 0x21 || t.string(t.get(4, rid, 1)) != "_stream") return false;
    Shape sig(m, t.blob(t.get(4, rid, 2)));
    uint32_t type = 0;
    if (!sig.take({6, 0x12}) || !sig.type_def(type) || type != m.classes.at(body.function.owner).base ||
        !sig.end()) return false;
    edge.kind = store ? LinkedKind::StoreField : LinkedKind::LoadField;
    edge.field = LinkedField::SynchronizedStream;
    if (store) edge.signature = {{}, {body.receiver, io_record::stream_type}, false};
    else edge.signature = {io_record::stream_type, {body.receiver}, false};
    return true;
}

const Method* sync_stream_override(const LinkedFunction& body, const Method& slot, uint32_t base) {
    const auto& m = *body.module;
    const auto& wrapper = *body.function.method;
    const bool concrete = wrapper.name == "ReadByte" || wrapper.name == "WriteByte";
    if (slot.type != "System.IO.Stream" || m.owners.at(slot.token) != base || slot.impl_flags ||
        slot.flags != (concrete ? 0x1c6u : 0x5c6u) || bool(slot.il_size) != concrete ||
        slot.name != wrapper.name || signature(m.image, slot) != signature(m.image, wrapper) ||
        !valid_linked_internal(body)) return nullptr;
    const auto type = body.stream_route == StreamRoute::SyncNull ? null_stream_implementation(m, base)
                                                                 : stream_implementation(m, base);
    const auto* target = matching_stream_slot(m, type, slot);
    LinkedSignature checked;
    return target && stream_signature(m, *target, checked) ? target : nullptr;
}

// The wrapper must enter and exit one monitor around its only forwarded call.
// The verifier also checks the Boolean address, the exit branch and EH edges.
bool sync_stream_lock(const LinkedFunction& body) {
    const auto& fn = body.function;
    if (fn.handlers.size() != 1 || body.edges.size() != 5) return false;
    const auto& h = fn.handlers.front();
    if (h.catch_type || h.filter != UINT32_MAX || h.fault || h.end != h.handler ||
        h.begin >= h.end || h.handler >= h.handler_end || h.handler_end > fn.code.size() ||
        h.handler_end - h.handler != 5) return false;
    const auto& code = fn.code;
    const auto release = h.handler + 3;
    if (code[h.handler].op != 0x07 || code[h.handler + 1].op != 0x2c ||
        code[h.handler + 1].target != release + 1 || code[h.handler + 2].op != 0x06 ||
        code[release].op != 0x28 || code[release + 1].op != 0xdc) return false;
    bool entered = false, called = false, exited = false;
    unsigned fields = 0;
    for (size_t i = 0; i < code.size(); ++i) {
        const auto& ins = code[i];
        // No store to the gate or lockTaken local after the protected
        // region starts. Only Enter may publish through ldloca.s.
        if (i >= h.begin && (ins.op == 0x0a || ins.op == 0x0b || ins.op == 0x13 || ins.op == 0xfe0e ||
            ins.op == 0xfe0d || (ins.op == 0x12 && (entered || ins.operand != 1)))) return false;
        const auto edge = body.edges.find(ins.il);
        if (edge == body.edges.end()) continue;
        const auto& binding = edge->second;
        if (binding.field == LinkedField::SynchronizedStream) {
            if (called || ++fields != (entered ? 2u : 1u)) return false;
            continue;
        }
        const auto* target = binding.target;
        if (!target || target->stream_route != body.stream_route) return false;
        if (i == release) {
            exited = called && target->monitor() && target->function.method->name == "Exit";
        } else if (i < h.begin || i >= h.end) return false;
        else if (target->monitor()) {
            if (entered || ins.op != 0x28 || fields != 1 || target->function.method->name != "Enter") return false;
            entered = true;
        } else {
            if (!entered || called || fields != 2 || ins.op != 0x6f || !target->stream_receiver()) return false;
            called = true;
        }
    }
    return exited;
}
