// Included by linked_json_fields.inc. Only spans of bytes can refer to
// the reader's managed buffer. A sequence has distinct storage and identity.
bool json_bytes(Shape& shape) {
    return shape.take({0x15, 0x11}) && shape.runtime("ReadOnlySpan`1") && shape.take({1, 5});
}

Kind json_copy_kind(Shape sig) {
    if (!sig.take({0x20, 1, 8, 0x15, 0x11}) || !sig.runtime("Span`1") || !sig.take({1}))
        return Kind::Void;
    if (sig.end({5})) return Kind::ByteSpan;
    return sig.end({3}) ? Kind::CharSpan : Kind::Void;
}

bool json_sequence(Shape& shape, uint32_t& token, bool open = false) {
    return shape.take({0x15, 0x11}) && shape.type_ref(token) &&
           byte_sequence::owner(shape.module(), token) == byte_sequence::sequence &&
           (open ? shape.end({1, 0x13, 0}) : shape.end({1, 5}));
}

#include "vm/typed/linked_json_integer.inc"

bool json_reader_ctor(Shape sig, const Method& method, bool imported, LinkedSignature& slots) {
    if (method.type != "System.Text.Json.Utf8JsonReader" || method.name != ".ctor" ||
        method.flags != 0x1886u || (method.parameter_count != 2 && method.parameter_count != 3)) return false;
    const bool state = method.parameter_count == 3;
    uint32_t token = 0;
    const auto name = state ? "JsonReaderState" : "JsonReaderOptions";
    if (!sig.take({0x20, static_cast<uint8_t>(method.parameter_count), 1}) || !json_bytes(sig) ||
        (state && !sig.take({2})) || !sig.take({0x11})) return false;
    if (imported) {
        if (!sig.type_ref(token) || !assembly_type_ref(sig.module(), token & 0xffffffu, name,
                                                      "System.Text.Json", json_identity)) return false;
    } else if (!sig.type_def(token) || !json_named_value(sig.module(), token, name)) return false;
    if (!sig.end()) return false;
    if (state)
        slots = {{{}, {{Kind::ReadOnlyByteSpan}, {Kind::I32}, {Kind::JsonState}}, true}, 1, {0x15, 2, 0x11}};
    else
        slots = {{{}, {{Kind::ReadOnlyByteSpan}, {Kind::JsonReadSettings}}, true}, 1, {0x15, 0x11}};
    return true;
}

bool json_reader_writer(const Module& module, const Method& method, LinkedSignature& slots) {
    if (method.type != "System.Text.Json.Utf8JsonReader" || method.flags != 0x881u ||
        method.parameter_count != 1) return false;
    Shape sig(module, {method.signature_offset, method.signature_size});
    if (!sig.take({0x20, 1, 1})) return false;
    Type value;
    uint8_t tag = 0;
    uint32_t token = 0;
    if (method.name == "set_ValueSpan" && json_bytes(sig) && sig.end()) {
        value = {Kind::ReadOnlyByteSpan};
        tag = 0x15;
    } else if (method.name == "set_ValueSequence" && json_sequence(sig, token)) {
        value = byte_sequence::sequence;
        tag = 0x15;
    } else if (method.name == "set_TokenStartIndex" && sig.end({10})) {
        value = {Kind::I64};
        tag = 10;
    } else if ((method.name == "set_ValueIsEscaped" || method.name == "set_HasValueSequence") && sig.end({2})) {
        value = {Kind::I32};
        tag = 2;
    } else return false;
    slots = {{{}, {value}, true}, 1, {tag}};
    return true;
}

// Only the verified synchronous diagnostic chain may borrow a reader and
// an initialized byte span. The enum and exception are definitions in JSON.
bool json_read_error_shape(const Module& module, const Method& method, LinkedSignature& slots, bool factory) {
    const auto& t = module.tables;
    const auto owner = module.owners.at(method.token);
    if (method.type != "System.Text.Json.ThrowHelper" || method.flags != 0x96 ||
        method.name != (factory ? "GetJsonReaderException" : "ThrowJsonReaderException") ||
        method.parameter_count != 4 || method.calling_convention || !method.il_size || method.has_sections ||
        method.impl_flags != (factory ? 8u : 0u) || (!factory && method.local_count) ||
        module.classes.at(owner).attributes != 0x100180 || metadata::token_identity(module.pe, t) != json_identity)
        return false;
    Shape sig(module, {method.signature_offset, method.signature_size});
    uint32_t reader = 0, resource = 0, result = 0;
    if (!sig.take({0, 4})) return false;
    if (factory) {
        if (!sig.take({0x12}) || !sig.type_def(result) ||
            t.string(t.get(2, result & 0xffffffu, 1)) != "JsonException" ||
            t.string(t.get(2, result & 0xffffffu, 2)) != "System.Text.Json" ||
            module.classes.at(result).generic || module.classes.at(result).enclosing) return false;
        const auto base = module.classes.at(result).base;
        if (base >> 24 != 1 || !runtime_type(module, base & 0xffffffu, "Exception")) return false;
    } else if (!sig.take({1})) return false;
    if (!sig.take({0x10, 0x11}) || !sig.type_def(reader) || !json_named_value(module, reader, "Utf8JsonReader") ||
        !sig.take({0x11}) || !sig.type_def(resource) || enum_tag(module, resource, true) != 8 ||
        t.string(t.get(2, resource & 0xffffffu, 1)) != "ExceptionResource" ||
        t.string(t.get(2, resource & 0xffffffu, 2)) != "System.Text.Json" ||
        !sig.take({5}) || !json_bytes(sig) || !sig.end()) return false;
    slots.signature = {factory ? Type{Kind::Exception, result} : Type{},
                       {{Kind::JsonReaderAddress}, {Kind::I32}, {Kind::I32}, {Kind::ReadOnlyByteSpan}}, false};
    slots.result = factory ? 0x12 : 1;
    slots.parameters = {0x10, 0x11, 5, 0x15};
    return true;
}

bool json_string_test_signature(const Module& module, const Method& method, LinkedSignature& slots) {
    if (method.type != "System.Text.Json.Utf8JsonReader" || method.name != "IsTokenTypeString" ||
        method.flags != 0x91 || method.impl_flags || method.calling_convention || method.parameter_count != 1 ||
        method.has_sections || method.local_count || method.local_signature || !method.il_size ||
        metadata::token_identity(module.pe, module.tables) != json_identity ||
        !json_named_value(module, module.owners.at(method.token), "Utf8JsonReader")) return false;
    uint32_t token = 0;
    Shape sig(module, {method.signature_offset, method.signature_size});
    if (!sig.take({0, 1, 2, 0x11}) || !sig.type_def(token) || !json_named_value(module, token, "JsonTokenType") ||
        !sig.end()) return false;
    slots = {{{Kind::I32}, {{Kind::I32}}, false}, 2, {0x11}};
    return true;
}

bool json_token_factory(const Module& module, const Method& method, uint32_t& exception, uint32_t& token) {
    Shape sig(module, {method.signature_offset, method.signature_size});
    const auto count = method.parameter_count;
    return method.type == "System.Text.Json.ThrowHelper" && method.name == "GetInvalidOperationException" &&
           method.flags == 0x91 && (count == 1 || count == 2) &&
           sig.take({0, static_cast<uint8_t>(count), 0x12}) &&
           sig.runtime("InvalidOperationException", "System", &exception) &&
           (count == 1 || sig.take({14})) && sig.take({0x11}) && sig.type_def(token) &&
           json_named_value(module, token, "JsonTokenType") && sig.end();
}

bool json_error_shape(const Module& module, const Method& method, LinkedSignature& slots) {
    if (method.name == "ThrowJsonReaderException") return json_read_error_shape(module, method, slots, false);
    if (method.name == "ThrowFormatException") return json_format_signature(module, method, slots);
    if (method.impl_flags || method.has_sections || method.local_count || !method.il_size ||
        method.calling_convention || metadata::token_identity(module.pe, module.tables) != json_identity)
        return false;
    Shape sig(module, {method.signature_offset, method.signature_size});
    if (method.type == "System.SR" &&
        (method.name == "get_MaxDepthMustBePositive" || method.name == "get_CannotSkip" ||
         method.name == "get_InvalidCast" || method.name == "get_InvalidComparison" ||
         LinkedFunction::numeric_resource(method.name)) &&
        method.flags == 0x893 && sig.end({0, 0, 14})) {
        slots = {{{Kind::String}, {}, false}, 14, {}};
        return true;
    }
    if (method.type != "System.Text.Json.ThrowHelper") return false;
    if (method.name == "ThrowInvalidOperationException_CannotSkipOnPartial" &&
        method.flags == 0x96 && sig.end({0, 0, 1})) {
        slots = {{{}, {}, false}, 1, {}};
        return true;
    }
    if (method.name == "ThrowArgumentOutOfRangeException_MaxDepthMustBePositive" &&
        method.flags == 0x96 && sig.end({0, 1, 1, 14})) {
        slots = {{{}, {{Kind::String}}, false}, 1, {14}};
        return true;
    }
    uint32_t token = 0;
    if ((method.name == "ThrowInvalidOperationException_ExpectedBoolean" ||
         method.name == "ThrowInvalidOperationException_ExpectedNumber" ||
         method.name == "ThrowInvalidOperationException_ExpectedString" ||
         method.name == "ThrowInvalidOperationException_ExpectedComment" ||
         method.name == "ThrowInvalidOperationException_ExpectedStringComparison") && method.flags == 0x96 &&
        sig.take({0, 1, 1, 0x11}) && sig.type_def(token) && json_named_value(module, token, "JsonTokenType") && sig.end()) {
        slots = {{{}, {{Kind::I32}}, false}, 1, {0x11}};
        return true;
    }
    uint32_t argument = 0;
    if (json_token_factory(module, method, token, argument)) {
        if (method.parameter_count == 1)
            slots = {{{Kind::Exception, token}, {{Kind::I32}}, false}, 0x12, {0x11}};
        else
            slots = {{{Kind::Exception, token}, {{Kind::String}, {Kind::I32}}, false}, 0x12, {14, 0x11}};
        return true;
    }
    if (method.name == "GetInvalidOperationException" && method.flags == 0x91 &&
        sig.take({0, 1, 0x12}) && sig.runtime("InvalidOperationException", "System", &token) &&
        sig.end({14})) {
        slots = {{{Kind::Exception, token}, {{Kind::String}}, false}, 0x12, {14}};
        return true;
    }
    if (method.name == "GetArgumentOutOfRangeException" && method.flags == 0x91 &&
        sig.take({0, 2, 0x12}) && sig.runtime("ArgumentOutOfRangeException", "System", &token) &&
        sig.end({14, 14})) {
        slots = {{{Kind::Exception, token}, {{Kind::String}, {Kind::String}}, false}, 0x12, {14, 14}};
        return true;
    }
    return false;
}
