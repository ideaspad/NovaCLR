// Included in linked_json_fields.inc. The reader contains mutable fields,
// the state contains their readonly counterparts. The IL operand selects
// the actual field on each side of the transfer.
struct JsonStateField {
    std::string_view name;
    LinkedField field;
    uint8_t tag;
    std::string_view type;
};

constexpr JsonStateField state_fields[] = {
    {"_lineNumber", LinkedField::JsonLine, 10, {}},
    {"_bytePositionInLine", LinkedField::JsonBytePosition, 10, {}},
    {"_inObject", LinkedField::JsonInObject, 2, {}},
    {"_isNotPrimitive", LinkedField::JsonContainer, 2, {}},
    {"_valueIsEscaped", LinkedField::JsonStateEscaped, 2, {}},
    {"_trailingCommaBeforeComment", LinkedField::JsonBeforeComment, 2, {}},
    {"_tokenType", LinkedField::JsonStateToken, 0x11, "JsonTokenType"},
    {"_previousTokenType", LinkedField::JsonPreviousToken, 0x11, "JsonTokenType"},
    {"_readerOptions", LinkedField::JsonStateOptions, 0x11, "JsonReaderOptions"},
    {"_bitStack", LinkedField::JsonStack, 0x11, "BitStack"}
};

bool json_state_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& module = *body.module;
    const auto& method = *body.function.method;
    const auto width = ins.op == 0xfe15 ? 6u : 5u;
    if (ins.il > method.il_size || method.il_size - ins.il < width) return false;
    const metadata::ByteReader bytes(module.image.bytes, {method.il_offset, method.il_size});
    const auto at = method.il_offset + ins.il;
    if (bytes.read32(at + width - 4) != ins.operand) return false;
    const bool init = body.json_ctor() && body.slots.parameters.size() == 1;
    if (ins.op == 0xfe15) {
        if (!init || bytes.read8(at) != 0xfe || bytes.read8(at + 1) != 0x15 ||
            !json_named_value(module, ins.operand, "BitStack")) return false;
        edge.kind = LinkedKind::StoreValue;
        edge.field = LinkedField::JsonStack;
        edge.signature = {{}, {{Kind::LinkedJsonStackAddress, ins.operand}}, false};
        return true;
    }
    if (bytes.read8(at) != ins.op || ins.operand >> 24 != 4) return false;
    const auto owner = module.owners.find(ins.operand);
    if (owner == module.owners.end() || owner->second != body.function.owner) return false;
    const auto& t = module.tables;
    const auto rid = ins.operand & 0xffffffu;
    if (t.get(4, rid, 0) != (body.json_capture() ? 1u : 0x23u)) return false;
    for (const auto& item : state_fields) {
        if (t.string(t.get(4, rid, 1)) != item.name) continue;
        uint32_t token = 0;
        Shape sig(module, t.blob(t.get(4, rid, 2)));
        if (!sig.take({6, item.tag}) ||
            (item.tag == 0x11 && (!sig.type_def(token) || !json_named_value(module, token, item.type))) ||
            !sig.end()) return false;
        edge.field = item.field;
        if (body.json_capture()) {
            if (ins.op != 0x7b || item.field == LinkedField::JsonStateEscaped) return false;
            edge.kind = LinkedKind::LoadField;
            edge.signature = {json_part_type(item.field), {body.receiver}, false};
        } else if (init && item.field == LinkedField::JsonStack) {
            if (ins.op != 0x7c) return false;
            edge.kind = LinkedKind::LoadField;
            edge.signature = {{Kind::LinkedJsonStackAddress, token}, {body.receiver}, false};
        } else {
            if (ins.op != 0x7d) return false;
            auto type = json_part_type(item.field);
            if (init && type.kind == Kind::LinkedJsonPart) type = {item.tag == 10 ? Kind::I64 : Kind::I32};
            edge.kind = LinkedKind::StoreField;
            edge.signature = {{}, {body.receiver, type}, false};
        }
        return true;
    }
    return false;
}

// Only same-module MethodDefs are admitted for this reader snapshot.
// Both a nested receiver borrow and an unpublished newobj destination must
// resolve to the very declaration named by the operand.
bool json_state_call(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    const auto* child = edge.target;
    if (!body.json_capture() || !valid_linked_internal(body) || !child || !valid_linked_internal(*child) ||
        child->module != body.module || child->bindings != body.bindings || ins.operand >> 24 != 6 ||
        child->function.method->token != ins.operand || edge.service || edge.exception ||
        edge.field != LinkedField::None || !edge.data.empty() || !edge.text.empty() || edge.element)
        return false;
    const auto& method = *child->function.method;
    if (!linked_module_access(method, child->function.owner == body.function.owner)) return false;
    if (ins.op == 0x28)
        return child->function.owner == body.function.owner && method.name == "get_ValueIsEscaped" &&
               edge.kind == LinkedKind::Call && indirect::equal(edge.signature, child->function.signature);
    return ins.op == 0x73 && child->json_ctor() && method.parameter_count == json_part_count &&
           edge.kind == LinkedKind::ValueCtor && !edge.signature.instance &&
           edge.signature.result == Type{Kind::JsonState} &&
           edge.signature.parameters == child->function.signature.parameters;
}
