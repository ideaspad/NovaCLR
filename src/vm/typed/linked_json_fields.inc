// Included in linked_scalar.cpp. Bind a value-type receiver to an existing
// JSON pool slot. The field token in the original IL selects the storage,
// including for getters which combine two fields or branch on a null string.
constexpr std::string_view json_identity =
    "System.Text.Json, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";

uint8_t json_member_tag(std::string_view type, std::string_view name) {
    if (type == "System.Text.Json.JsonReaderState" && name == "get_Options") return 0x11;
    if (type == "System.Text.Json.JsonReaderOptions") {
        if (name == "get_CommentHandling") return 0x11;
        if (name == "get_MaxDepth") return 8;
        if (name == "set_MaxDepth") return 1;
        if (name == "get_AllowTrailingCommas" || name == "get_AllowMultipleValues") return 2;
        if (name == "set_AllowTrailingCommas" || name == "set_AllowMultipleValues") return 1;
        return 0;
    }
    if (type == "System.Text.Json.JsonEncodedText" && name == "get_Value") return 14;
    if (type != "System.Text.Json.Utf8JsonReader") return 0;
    if (name == "get_CurrentState") return 0x11;
    if (name == "get_TokenType") return 0x11;
    if (name == "get_IsFinalBlock" || name == "get_ValueIsEscaped" || name == "get_HasValueSequence")
        return 2;
    if (name == "get_TokenStartIndex" || name == "get_BytesConsumed") return 10;
    return 0;
}

std::string_view json_result_name(const Method& method) {
    if (method.name == "get_CurrentState") return "JsonReaderState";
    if (method.name == "get_Options") return "JsonReaderOptions";
    if (method.name == "get_CommentHandling") return "JsonCommentHandling";
    if (method.name == "get_TokenType") return "JsonTokenType";
    return {};
}

bool json_named_value(const Module& module, uint32_t token, std::string_view expected) {
    const auto& t = module.tables;
    const auto rid = token & 0xffffffu;
    if (token >> 24 != 2 || !rid || rid > t.count(2) || t.string(t.get(2, rid, 1)) != expected ||
        t.string(t.get(2, rid, 2)) != "System.Text.Json") return false;
    if (expected == "JsonTokenType" || expected == "JsonCommentHandling")
        return linked_enum_tag(module, token) == 5;
    const auto& type = module.classes.at(token);
    return !type.generic && !type.enclosing && type.base >> 24 == 1 &&
           type.attributes == (expected == "BitStack" ? 0x100108u : 0x100109u) &&
           runtime_type(module, type.base & 0xffffffu, "ValueType");
}

uint32_t json_result_definition(const Module& module, const Method& method) {
    Shape sig(module, {method.signature_offset, method.signature_size});
    uint32_t token = 0;
    const auto expected = json_result_name(method);
    if (expected.empty() || !sig.take({0x20, 0, 0x11}) || !sig.type_def(token) || !sig.end()) return 0;
    return json_named_value(module, token, expected) ? token : 0;
}

bool json_state_ctor(const Module& module, const Method& method, LinkedSignature& slots) {
    if (method.name != ".ctor" || method.type != "System.Text.Json.JsonReaderState") return false;
    Shape sig(module, {method.signature_offset, method.signature_size});
    uint32_t options = 0;
    if (method.flags == 0x1886u && method.parameter_count == 1) {
        if (!sig.take({0x20, 1, 1, 0x11}) || !sig.type_def(options) || !sig.end() ||
            !json_named_value(module, options, "JsonReaderOptions")) return false;
        slots = {{{}, {{Kind::JsonReadSettings}}, true}, 1, {0x11}};
        return true;
    }
    uint32_t token = 0, previous = 0, stack = 0;
    if (method.flags != 0x1883u || method.parameter_count != json_part_count ||
        !sig.take({0x20, 10, 1, 10, 10, 2, 2, 2, 2, 0x11}) || !sig.type_def(token) ||
        !sig.take({0x11}) || !sig.type_def(previous) || token != previous ||
        !sig.take({0x11}) || !sig.type_def(options) || !sig.take({0x11}) || !sig.type_def(stack) ||
        !sig.end() || !json_named_value(module, token, "JsonTokenType") ||
        !json_named_value(module, options, "JsonReaderOptions") || !json_named_value(module, stack, "BitStack"))
        return false;
    slots = {{{}, {}, true}, 1, {10, 10, 2, 2, 2, 2, 0x11, 0x11, 0x11, 0x11}};
    for (uint32_t i = 0; i < json_part_count; ++i)
        slots.signature.parameters.push_back(json_part_type(static_cast<LinkedField>(
            static_cast<uint32_t>(LinkedField::JsonLine) + i)));
    return true;
}

#include "vm/typed/linked_json_reader.inc"
#include "vm/typed/linked_json_iteration.inc"

bool json_signature(const Module& module, const Method& method, const LinkedModules& bindings,
                    LinkedSignature& slots, Type& receiver) {
    const auto tag = json_member_tag(method.type, method.name);
    if (json_iteration_method(method)) {
        std::vector<Type> locals;
        return json_iteration_signature(module, method, bindings, slots, receiver, locals);
    }
    const bool setter = tag == 1;
    const bool ctor = json_state_ctor(module, method, slots);
    const bool reader = json_reader_ctor(Shape(module, {method.signature_offset, method.signature_size}),
                                         method, false, slots) || json_reader_writer(module, method, slots);
    const uint8_t argument = method.name == "set_MaxDepth" ? 8 : 2;
    if (method.impl_flags || !method.il_size || method.has_sections || method.local_count ||
        method.calling_convention != 0x20 || metadata::token_identity(module.pe, module.tables) != json_identity)
        return false;
    if (!reader && !ctor && (!tag || method.flags != 0x886u || method.parameter_count != (setter ? 1u : 0u) ||
        (tag == 0x11 ? !json_result_definition(module, method) :
         setter ? signature(module.image, method) != Bytes{0x20, 1, 1, argument} :
                       signature(module.image, method) != Bytes{0x20, 0, tag}))) return false;
    const auto& type = module.classes.at(module.owners.at(method.token));
    if (type.generic || type.enclosing || type.attributes != 0x100109u || type.base >> 24 != 1 ||
        !runtime_type(module, type.base & 0xffffffu, "ValueType")) return false;
    uint32_t base = 0;
    const auto* core = bindings.runtime_definition(module, type.base, base);
    if (!core || !linked_core_module(*core) || base >> 24 != 2) return false;
    if (reader) {
        receiver = {Kind::JsonReaderAddress};
    } else if (method.type == "System.Text.Json.JsonReaderState") {
        if (!ctor) slots = {{{Kind::JsonReadSettings}, {}, true}, tag, {}};
        receiver = {Kind::JsonStateAddress};
    } else if (method.type == "System.Text.Json.JsonReaderOptions") {
        if (setter) slots = {{{}, {{Kind::I32}}, true}, 1, {argument}};
        else slots = {{{Kind::I32}, {}, true}, tag, {}};
        receiver = {Kind::JsonReadSettingsAddress};
    } else if (method.name == "get_CurrentState") {
        slots = {{{Kind::JsonState}, {}, true}, tag, {}};
        receiver = {Kind::JsonReaderAddress};
    } else {
        slots = {{{tag == 14 ? Kind::String : tag == 10 ? Kind::I64 : Kind::I32}, {}, true}, tag, {}};
        receiver = {tag == 14 ? Kind::JsonTextAddress : Kind::JsonReaderAddress};
    }
    return true;
}

// String.Empty is VM-owned CoreLib storage. Validate the field in both
// modules, rather than treating any ldsfld returning a string as empty.
bool json_empty_string(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& module = *body.module;
    const auto& t = module.tables;
    const auto rid = ins.operand & 0xffffffu;
    if (body.receiver != Type{Kind::JsonTextAddress} || ins.operand >> 24 != 10 ||
        !rid || rid > t.count(10) || t.string(t.get(10, rid, 1)) != "Empty" ||
        blob(module, 10, rid, 2) != Bytes{6, 14}) return false;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "String")) return false;
    uint32_t owner = 0;
    const auto* core = body.bindings->runtime_definition(module, 0x01000000u | (parent >> 3), owner);
    if (!core || !linked_core_module(*core) || owner >> 24 != 2) return false;
    const auto& type = core->classes.at(owner);
    if (type.generic || type.enclosing || type.attributes != 0x102101u) return false;
    const auto row = owner & 0xffffffu;
    const auto& ct = core->tables;
    const auto end = row == ct.count(2) ? ct.count(4) + 1 : ct.get(2, row + 1, 4);
    bool found = false;
    for (auto field = ct.get(2, row, 4); field < end; ++field) {
        if (ct.string(ct.get(4, field, 1)) != "Empty") continue;
        if (found || ct.get(4, field, 0) != 0x36u || blob(*core, 4, field, 2) != Bytes{6, 14})
            return false;
        found = true;
    }
    if (!found) return false;
    edge.kind = LinkedKind::LoadField;
    edge.field = LinkedField::StringEmpty;
    edge.signature.result = {Kind::String};
    return true;
}

#include "vm/typed/linked_json_state.inc"
#include "vm/typed/linked_json_reader_fields.inc"

bool json_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    if (!valid_linked_internal(body)) return false;
    if (body.reader_iteration()) return json_iteration_field(body, ins, edge);
    if (body.reader_ctor() || body.reader_writer()) return json_reader_field(body, ins, edge);
    if (body.json_ctor() || body.json_capture()) return json_state_field(body, ins, edge);
    const auto& module = *body.module;
    const auto& method = *body.function.method;
    if (ins.il > method.il_size || method.il_size - ins.il < 5 ||
        module.image.bytes.at(method.il_offset + ins.il) != ins.op ||
        metadata::ByteReader(module.image.bytes).read32(method.il_offset + ins.il + 1) != ins.operand)
        return false;
    if (ins.op == 0x7e) return json_empty_string(body, ins, edge);
    const auto found = module.owners.find(ins.operand);
    if (ins.op != (body.json_setter() ? 0x7du : 0x7bu) || ins.operand >> 24 != 4 || found == module.owners.end() ||
        found->second != body.function.owner) return false;
    const auto& t = module.tables;
    const auto rid = ins.operand & 0xffffffu;
    const auto name = t.string(t.get(4, rid, 1));
    if (body.receiver == Type{Kind::JsonStateAddress} ||
        (body.receiver == Type{Kind::JsonReadSettingsAddress} && name == "_commentHandling") ||
        (body.receiver == Type{Kind::JsonReaderAddress} && name == "_tokenType")) {
        const bool options = body.receiver.kind == Kind::JsonStateAddress;
        const bool comments = body.receiver.kind == Kind::JsonReadSettingsAddress;
        Shape sig(module, t.blob(t.get(4, rid, 2)));
        uint32_t token = 0;
        if (body.json_setter() || (options && name != "_readerOptions") ||
            t.get(4, rid, 0) != (options ? 0x23u : 1u) || !sig.take({6, 0x11}) ||
            !sig.type_def(token) || !sig.end() || token != json_result_definition(module, method)) return false;
        edge.kind = LinkedKind::LoadField;
        edge.field = options ? LinkedField::JsonOptions : comments ? LinkedField::JsonComments : LinkedField::JsonToken;
        edge.signature = {{options ? Kind::JsonReadSettings : Kind::I32}, {body.receiver}, false};
        return true;
    }
    if (body.receiver == Type{Kind::JsonReadSettingsAddress}) {
        if (t.get(4, rid, 0) != 1) return false;
        if (name == "<AllowTrailingCommas>k__BackingField") edge.field = LinkedField::JsonTrailing;
        else if (name == "<AllowMultipleValues>k__BackingField") edge.field = LinkedField::JsonMultiple;
        else if (name == "_maxDepth") edge.field = LinkedField::JsonMaxDepth;
        else return false;
        const uint8_t tag = edge.field == LinkedField::JsonMaxDepth ? 8 : 2;
        if (blob(module, 4, rid, 2) != Bytes{6, tag}) return false;
        if (body.json_setter()) {
            if (tag != body.slots.parameters.front()) return false;
            edge.kind = LinkedKind::StoreField;
            edge.signature = {{}, {body.receiver, {Kind::I32}}, false};
        } else {
            if (tag != body.slots.result) return false;
            edge.kind = LinkedKind::LoadField;
            edge.signature = {{Kind::I32}, {body.receiver}, false};
        }
        return true;
    }
    struct Storage {
        std::string_view name;
        uint8_t flags;
        uint8_t tag;
        LinkedField field;
    };
    static constexpr Storage fields[] = {
        {"_isFinalBlock", 0x21, 2, LinkedField::JsonFinal},
        {"<HasValueSequence>k__BackingField", 1, 2, LinkedField::JsonSequence},
        {"<ValueIsEscaped>k__BackingField", 1, 2, LinkedField::JsonEscaped},
        {"<TokenStartIndex>k__BackingField", 1, 10, LinkedField::JsonStart},
        {"_consumed", 1, 8, LinkedField::JsonConsumed},
        {"_totalConsumed", 1, 10, LinkedField::JsonTotal},
        {"_value", 0x23, 14, LinkedField::JsonTextValue},
    };
    for (const auto& item : fields) {
        if (item.name != name) continue;
        if ((body.receiver.kind == Kind::JsonTextAddress) != (item.field == LinkedField::JsonTextValue) ||
            item.flags != t.get(4, rid, 0) || blob(module, 4, rid, 2) != Bytes{6, item.tag}) return false;
        edge.kind = LinkedKind::LoadField;
        edge.field = item.field;
        edge.signature = {{item.tag == 14 ? Kind::String : item.tag == 10 ? Kind::I64 : Kind::I32},
                          {body.receiver}, false};
        return true;
    }
    return false;
}
