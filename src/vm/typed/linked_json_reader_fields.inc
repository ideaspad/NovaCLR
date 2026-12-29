// Included by linked_json_fields.inc. Match the concrete byte sequence and
// its open static field independently. Empty has a backing array, unlike a
// zero-initialized sequence or a zero-initialized SequencePosition.
bool json_sequence_static(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& module = *body.module;
    const auto& t = module.tables;
    const auto row = ins.operand & 0xffffffu;
    if (ins.operand >> 24 != 10 || !row || row > t.count(10) ||
        t.string(t.get(10, row, 1)) != "Empty") return false;
    const auto owner = t.get(10, row, 0);
    if ((owner & 7u) != 4 || !(owner >> 3) || (owner >> 3) > t.count(27)) return false;
    Shape type(module, t.blob(t.get(27, owner >> 3, 0)));
    Shape sig(module, t.blob(t.get(10, row, 2)));
    uint32_t ref = 0, arg = 0, definition = 0;
    if (!json_sequence(type, ref) || !sig.take({6}) || !json_sequence(sig, arg, true) || ref != arg)
        return false;
    const auto* memory = body.bindings->memory_definition(module, ref, definition);
    if (!memory) return false;
    const auto& sequence = memory->classes.at(definition);
    if (!sequence.generic || sequence.enclosing || sequence.attributes != 0x100109u || !sequence.initializer)
        return false;
    const auto& mt = memory->tables;
    const auto id = definition & 0xffffffu;
    const auto end = id == mt.count(2) ? mt.count(4) + 1 : mt.get(2, id + 1, 4);
    bool found = false;
    for (auto f = mt.get(2, id, 4); f < end; ++f) {
        if (mt.string(mt.get(4, f, 1)) != "Empty") continue;
        Shape field(*memory, mt.blob(mt.get(4, f, 2)));
        uint32_t declaring = 0;
        if (found || mt.get(4, f, 0) != 0x36 || !field.take({6, 0x15, 0x11}) ||
            !field.type_def(declaring) || declaring != definition || !field.end({1, 0x13, 0}))
            return false;
        found = true;
    }
    if (!found) return false;
    edge.kind = LinkedKind::LoadField;
    edge.field = LinkedField::JsonEmptySequence;
    edge.signature = {byte_sequence::sequence, {}, false};
    return true;
}

bool json_reader_init(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& module = *body.module;
    const auto& t = module.tables;
    uint32_t ref = ins.operand, definition = 0;
    if (ref >> 24 == 27) {
        const auto row = ref & 0xffffffu;
        if (!row || row > t.count(27)) return false;
        Shape sig(module, t.blob(t.get(27, row, 0)));
        if (!json_sequence(sig, ref)) return false;
    } else if (byte_sequence::owner(module, ref) != byte_sequence::position) return false;
    if (!body.bindings->memory_definition(module, ref, definition)) return false;
    edge.kind = LinkedKind::StoreValue;
    edge.signature = {{}, {{Kind::LinkedJsonFieldAddress, ref}}, false};
    return true;
}

bool json_reader_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& module = *body.module;
    const auto& method = *body.function.method;
    const auto width = ins.op == 0xfe15 ? 6u : 5u;
    if (ins.il > method.il_size || method.il_size - ins.il < width) return false;
    const metadata::ByteReader bytes(module.image.bytes, {method.il_offset, method.il_size});
    const auto at = method.il_offset + ins.il;
    if (bytes.read32(at + width - 4) != ins.operand) return false;
    if (ins.op == 0xfe15)
        return body.reader_ctor() && bytes.read8(at) == 0xfe && bytes.read8(at + 1) == 0x15 &&
               json_reader_init(body, ins, edge);
    if (bytes.read8(at) != ins.op) return false;
    if (ins.op == 0x7e) return body.reader_ctor() && json_sequence_static(body, ins, edge);
    const auto it = module.owners.find(ins.operand);
    if (ins.operand >> 24 != 4 || it == module.owners.end()) return false;
    const auto& t = module.tables;
    const auto id = ins.operand & 0xffffffu;
    const auto name = t.string(t.get(4, id, 1));
    const auto flags = t.get(4, id, 0);
    Shape sig(module, t.blob(t.get(4, id, 2)));
    if (!sig.take({6})) return false;
    const bool state = it->second != body.function.owner;
    if (state && (!body.reader_ctor() || body.slots.parameters.size() != 3 || ins.op != 0x7b ||
                  flags != 0x23 || !json_named_value(module, it->second, "JsonReaderState"))) return false;
    for (const auto& part : state_fields) {
        if (name != part.name) continue;
        uint32_t token = 0;
        if (!sig.take({part.tag}) ||
            (part.tag == 0x11 && (!sig.type_def(token) || !json_named_value(module, token, part.type))) ||
            !sig.end() || (!state && flags != 1)) return false;
        edge.field = part.field;
        const auto value = json_part_type(part.field);
        if (state) {
            edge.kind = LinkedKind::LoadField;
            edge.signature = {value, {{Kind::JsonState}}, false};
        } else if (ins.op == 0x7c && part.field == LinkedField::JsonStateOptions && body.reader_ctor()) {
            edge.kind = LinkedKind::LoadField;
            edge.signature = {{Kind::JsonReadSettingsAddress}, {body.receiver}, false};
        } else if (ins.op == 0x7d && body.reader_ctor()) {
            edge.kind = LinkedKind::StoreField;
            edge.signature = {{}, {body.receiver, value}, false};
        } else return false;
        return true;
    }
    if (state) return false;
    struct Storage {
        std::string_view name;
        LinkedField field;
        Type type;
        uint8_t flags;
        uint8_t tag;
    };
    static constexpr Storage fields[] = {
        {"_buffer", LinkedField::JsonBuffer, {Kind::ReadOnlyByteSpan}, 1, 0x15},
        {"_isFinalBlock", LinkedField::JsonIsFinal, {Kind::I32}, 0x21, 2},
        {"_isInputSequence", LinkedField::JsonInputSequence, {Kind::I32}, 0x21, 2},
        {"_consumed", LinkedField::JsonUsed, {Kind::I32}, 1, 8},
        {"_totalConsumed", LinkedField::JsonEarlierBytes, {Kind::I64}, 1, 10},
        {"_isLastSegment", LinkedField::JsonLastSegment, {Kind::I32}, 1, 2},
        {"_isMultiSegment", LinkedField::JsonMultiSegment, {Kind::I32}, 0x21, 2},
        {"_nextPosition", LinkedField::JsonNext, byte_sequence::position, 1, 0x11},
        {"_currentPosition", LinkedField::JsonPosition, byte_sequence::position, 1, 0x11},
        {"_sequence", LinkedField::JsonSource, byte_sequence::sequence, 0x21, 0x15},
        {"<ValueSpan>k__BackingField", LinkedField::JsonValueSpan, {Kind::ReadOnlyByteSpan}, 1, 0x15},
        {"<TokenStartIndex>k__BackingField", LinkedField::JsonTokenStart, {Kind::I64}, 1, 10},
        {"<HasValueSequence>k__BackingField", LinkedField::JsonHasSequence, {Kind::I32}, 1, 2},
        {"<ValueIsEscaped>k__BackingField", LinkedField::JsonStateEscaped, {Kind::I32}, 1, 2},
        {"<ValueSequence>k__BackingField", LinkedField::JsonValueSequence, byte_sequence::sequence, 1, 0x15},
    };
    for (const auto& desc : fields) {
        if (name != desc.name) continue;
        if (flags != desc.flags) return false;
        uint32_t ref = 0;
        if (desc.type == byte_sequence::sequence) {
            if (!json_sequence(sig, ref)) return false;
        } else if (desc.type == byte_sequence::position) {
            if (!sig.take({0x11}) || !sig.type_ref(ref) || !sig.end() ||
                byte_sequence::owner(module, ref) != byte_sequence::position) return false;
        } else if (desc.type.kind == Kind::ReadOnlyByteSpan) {
            if (!json_bytes(sig) || !sig.end()) return false;
        } else if (!sig.end({desc.tag})) return false;
        edge.field = desc.field;
        if (ins.op == 0x7c && body.reader_ctor() &&
            (desc.type == byte_sequence::position || desc.field == LinkedField::JsonSource)) {
            edge.kind = LinkedKind::LoadField;
            edge.signature = {{Kind::LinkedJsonFieldAddress, ref}, {body.receiver}, false};
        } else if (ins.op == 0x7b && body.reader_ctor() && desc.field == LinkedField::JsonIsFinal) {
            edge.kind = LinkedKind::LoadField;
            edge.signature = {desc.type, {body.receiver}, false};
        } else if (ins.op == 0x7d && (body.reader_ctor() || body.reader_writer()) &&
                   (desc.flags == 1 || body.reader_ctor())) {
            edge.kind = LinkedKind::StoreField;
            edge.signature = {{}, {body.receiver, desc.type}, false};
        } else return false;
        return true;
    }
    return false;
}
