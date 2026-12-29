// Project only fields backed by Builders. The self-reference in the field
// and local signatures must resolve to this exact CoreLib TypeDef.
bool builder_shape(std::string_view name, const Bytes& sig) {
    return ((name == "get_Length" || name == "get_Capacity" || name == "get_MaxCapacity") &&
            sig == Bytes{0x20, 0, 8}) || (name == "get_Chars" && sig == Bytes{0x20, 1, 3, 8}) ||
           (name == "set_Chars" && sig == Bytes{0x20, 2, 1, 8, 3});
}

bool builder_layout(const Module& module, uint32_t owner) {
    const auto& type = module.classes.at(owner);
    if (type.generic || type.enclosing || type.attributes != 0x102101u || type.base >> 24 != 2) return false;
    const auto& t = module.tables;
    const auto base = type.base & 0xffffffu;
    const auto rid = owner & 0xffffffu;
    if (!base || base > t.count(2) || t.string(t.get(2, base, 1)) != "Object" ||
        t.string(t.get(2, base, 2)) != "System" || t.string(t.get(2, rid, 1)) != "StringBuilder" ||
        t.string(t.get(2, rid, 2)) != "System.Text") return false;
    constexpr std::array<std::string_view, 5> names = {
        "m_ChunkChars", "m_ChunkPrevious", "m_ChunkLength", "m_ChunkOffset", "m_MaxCapacity"
    };
    const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    size_t index = 0;
    for (auto field = t.get(2, rid, 4); field < end; ++field) {
        const auto attrs = t.get(4, field, 0);
        if (attrs & 0x10u) continue;
        if (index >= names.size() || attrs != 3 || t.string(t.get(4, field, 1)) != names[index]) return false;
        const auto raw = blob(module, 4, field, 2);
        if (index == 1) {
            if (raw.size() < 3 || raw[0] != 6 || raw[1] != 0x12) return false;
            size_t pos = 2;
            if (metadata::accessor::compressed(metadata::ByteReader(raw), pos) != (rid << 2) ||
                pos != raw.size()) return false;
        } else if (raw != (index == 0 ? Bytes{6, 0x1d, 3} : Bytes{6, 8})) return false;
        ++index;
    }
    return index == names.size();
}

bool builder_signature(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.type != "System.Text.StringBuilder" || method.flags != 0x886u || method.impl_flags ||
        !method.il_size || method.has_sections || method.calling_convention != 0x20 ||
        !linked_core_module(module)) return false;
    const auto sig = signature(module.image, method);
    const auto owner = module.owners.at(method.token);
    if (!builder_shape(method.name, sig) || method.parameter_count != sig[1] ||
        !builder_layout(module, owner)) return false;
    if (sig[1]) {
        if (method.local_count != 2 || method.local_signature >> 24 != 17) return false;
        const auto raw = blob(module, 17, method.local_signature & 0xffffffu, 0);
        if (raw.size() < 5 || raw[0] != 7 || raw[1] != 2 || raw[2] != 0x12) return false;
        size_t pos = 3;
        if (metadata::accessor::compressed(metadata::ByteReader(raw), pos) != ((owner & 0xffffffu) << 2) ||
            pos + 1 != raw.size() || raw[pos] != 8) return false;
        if (sig[1] == 2) result = {{{}, {{Kind::I32}, {Kind::I32}}, true}, 1, {8, 3}};
        else result = {{{Kind::I32}, {{Kind::I32}}, true}, 3, {8}};
    } else {
        if (method.local_count || method.local_signature) return false;
        result = {{{Kind::I32}, {}, true}, 8, {}};
    }
    return true;
}

bool builder_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& module = *body.module;
    const auto& method = *body.function.method;
    const auto owner = module.owners.find(ins.operand);
    if (ins.op != 0x7b || ins.operand >> 24 != 4 || owner == module.owners.end() ||
        owner->second != body.function.owner || !valid_linked_internal(body) ||
        ins.il > method.il_size || method.il_size - ins.il < 5) return false;
    const metadata::ByteReader bytes(module.image.bytes);
    const auto at = method.il_offset + ins.il;
    if (bytes.read8(at) != ins.op || bytes.read32(at + 1) != ins.operand) return false;
    const auto& t = module.tables;
    const auto rid = ins.operand & 0xffffffu;
    if (t.get(4, rid, 0) != 3) return false;
    const auto name = t.string(t.get(4, rid, 1));
    const bool indexer = method.name == "get_Chars" || body.builder_writer();
    const bool capacity = method.name == "get_Capacity";
    const bool length = method.name == "get_Length";
    edge.kind = LinkedKind::LoadField;
    edge.signature = {{Kind::I32}, {body.receiver}, false};
    if (name == "m_ChunkChars" && (indexer || capacity)) {
        edge.field = LinkedField::BuilderChars;
        edge.signature.result = linked_builder_chars;
    } else if (name == "m_ChunkPrevious" && indexer) {
        edge.field = LinkedField::BuilderPrevious;
        edge.signature.result = body.receiver;
    } else if (name == "m_ChunkLength" && (indexer || length)) {
        edge.field = LinkedField::BuilderLength;
    } else if (name == "m_ChunkOffset" && (indexer || length || capacity)) {
        edge.field = LinkedField::BuilderOffset;
    } else if (name == "m_MaxCapacity" && method.name == "get_MaxCapacity") {
        edge.field = LinkedField::BuilderMaximum;
    } else return false;
    return true;
}
