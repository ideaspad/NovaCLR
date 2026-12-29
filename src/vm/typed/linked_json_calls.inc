#include "vm/typed/linked_json_text.inc"

// A closed ReadOnlySpan<byte>.Empty is a real CoreLib method. Its
// generic signature, local and initobj all refer to the same declaring type.
bool json_span_signature(const Module& module, const Method& method) {
    if (method.type != "System.ReadOnlySpan`1" || method.name != "get_Empty" ||
        method.flags != 0x896u || method.impl_flags || method.parameter_count || !method.il_size ||
        method.has_sections || method.local_count != 1 || method.local_signature >> 24 != 17 ||
        !linked_core_module(module)) return false;
    const auto owner = module.owners.at(method.token);
    const auto row = method.local_signature & 0xffffffu;
    if (!row || row > module.tables.count(17)) return false;
    Shape sig(module, {method.signature_offset, method.signature_size});
    Shape local(module, module.tables.blob(module.tables.get(17, row, 0)));
    uint32_t def = 0;
    return sig.take({0, 0, 0x15, 0x11}) && sig.type_def(def) && def == owner && sig.end({1, 0x13, 0}) &&
           local.take({7, 1, 0x15, 0x11}) && local.type_def(def) && def == owner && local.end({1, 0x13, 0});
}

bool json_span_init(const LinkedFunction& body, const Instruction& ins) {
    const auto& module = *body.module;
    const auto row = ins.operand & 0xffffffu;
    if (ins.op != 0xfe15 || ins.operand >> 24 != 27 || !row || row > module.tables.count(27)) return false;
    Shape sig(module, module.tables.blob(module.tables.get(27, row, 0)));
    uint32_t def = 0;
    return sig.take({0x15, 0x11}) && sig.type_def(def) && def == body.function.owner && sig.end({1, 0x13, 0});
}

const LinkedSpanBorrow* json_buffer_borrow(const LinkedFunction& body, const Instruction& ins,
                                            uint8_t* arity = nullptr) {
    uint32_t assembly = 0;
    uint8_t count = 0;
    const auto* view = linked_span_request(*body.module, ins.operand, assembly, count);
    if (arity) *arity = count;
    return view && view->view == Type{Kind::ReadOnlyByteSpan} ? view : nullptr;
}

const Method* json_buffer_method(const LinkedFunction& body, const Instruction& ins, const Module*& target) {
    const auto& module = *body.module;
    const auto& t = module.tables;
    const auto row = ins.operand & 0xffffffu;
    uint8_t arity = 0;
    if (ins.op != 0x28 || !json_buffer_borrow(body, ins, &arity)) return nullptr;
    const auto name = t.string(t.get(10, row, 1));
    const auto& caller = body.function.method->name;
    const bool item = name == "get_Item";
    if (body.reader_escape()) {
        if (name != "get_Length" && name != "Slice") return nullptr;
    } else if ((!item && name != "get_Length") ||
        (caller != "SkipWhiteSpace" && caller != (item ? "ReadSingleSegment" : "HasMoreData") &&
         (item || !body.json_parse_integer())))
        return nullptr;
    const auto parent = t.get(10, row, 0);
    Shape type(module, t.blob(t.get(27, parent >> 3, 0)));
    uint32_t ref = 0, owner = 0, modifier = 0;
    if (!type.take({0x15, 0x11}) || !type.runtime("ReadOnlySpan`1", "System", &ref) || !type.end({1, 5}))
        return nullptr;
    target = body.bindings->runtime_definition(module, ref, owner);
    if (!target || !linked_core_module(*target)) return nullptr;
    if (item) {
        Shape sig(module, t.blob(t.get(10, row, 2)));
        if (!sig.take({0x20, 1, 0x1f}) || !sig.runtime("InAttribute", "System.Runtime.InteropServices", &ref) ||
            body.bindings->runtime_definition(module, ref, modifier) != target || !modifier) return nullptr;
    }
    return linked_span_definition(*target, owner, name, modifier, arity);
}

const Method* json_foreign_method(const LinkedFunction& body, const Instruction& ins, const Module*& target) {
    const auto& module = *body.module;
    const auto& t = module.tables;
    const auto row = ins.operand & 0xffffffu;
    if (ins.operand >> 24 != 10 || !row || row > t.count(10)) return nullptr;
    const auto parent = t.get(10, row, 0);
    const auto name = t.string(t.get(10, row, 1));
    Shape sig(module, t.blob(t.get(10, row, 2)));
    const bool invalid = body.function.method->name == "GetInvalidOperationException" && !body.json_token_error();
    const bool format = body.json_format_error();
    uint32_t token = 0, owner = 0;
    if (body.reader_ctor()) {
        if (ins.op != 0x28 || name != "get_Empty" || (parent & 7u) != 4 || !(parent >> 3) ||
            parent >> 3 > t.count(27)) return nullptr;
        Shape type(module, t.blob(t.get(27, parent >> 3, 0)));
        uint32_t open = 0;
        if (!type.take({0x15, 0x11}) || !type.runtime("ReadOnlySpan`1", "System", &token) ||
            !type.end({1, 5}) || !sig.take({0, 0, 0x15, 0x11}) || !sig.type_ref(open) ||
            token != open || !sig.end({1, 0x13, 0})) return nullptr;
    } else {
        if (!body.json_error_helper() || (!invalid && !format && body.function.method->name != "GetArgumentOutOfRangeException") ||
            ins.op != 0x73 || name != ".ctor" || (parent & 7u) != 1 ||
            !runtime_type(module, parent >> 3, format ? "FormatException" :
                          invalid ? "InvalidOperationException" : "ArgumentOutOfRangeException") ||
            !((invalid || format) ? sig.end({0x20, 1, 1, 14}) : sig.end({0x20, 2, 1, 14, 14}))) return nullptr;
        token = 0x01000000u | (parent >> 3);
    }
    target = body.bindings->runtime_definition(module, token, owner);
    if (!target || !linked_core_module(*target)) return nullptr;
    const auto& ct = target->tables;
    const auto id = owner & 0xffffffu;
    const auto end = id == ct.count(2) ? ct.count(6) + 1 : ct.get(2, id + 1, 5);
    const Method* result = nullptr;
    for (auto i = ct.get(2, id, 5); i < end; ++i) {
        const auto& m = definition(target->image, 0x06000000u | i);
        if (m.name != name || (body.reader_ctor() ? !json_span_signature(*target, m) :
                               signature(target->image, m) != ((invalid || format) ? Bytes{0x20, 1, 1, 14} :
                                                                          Bytes{0x20, 2, 1, 14, 14}))) continue;
        if (result) return nullptr;
        result = &m;
    }
    return result;
}

// The storage pool only contains single spans. A sequence helper can
// appear only under the verified _isMultiSegment guard, with no other
// incoming edge. Keep both actual IL branches in the execution plan.
bool json_segment_call(const LinkedFunction& body, const Instruction& ins, bool multi) {
    const auto& code = body.function.code;
    for (size_t i = 2; i + 5 < code.size(); ++i) {
        const auto& branch = code[i];
        if ((branch.op != 0x2d && branch.op != 0x3a) || branch.target != i + 4 ||
            code[i - 2].op != 2 || code[i - 1].op != 0x7b ||
            code[i + 1].op != 2 || code[i + 2].op != 0x28 ||
            (code[i + 3].op != 0x2b && code[i + 3].op != 0x38) || code[i + 3].target != i + 6 ||
            code[i + 4].op != 2 || code[i + 5].op != 0x28) continue;
        const auto& site = code[i + (multi ? 5 : 2)];
        if (site.il != ins.il || site.operand != ins.operand) continue;
        LinkedEdge test;
        if (!json_iteration_field(body, code[i - 1], test) || test.field != LinkedField::JsonMultiSegment)
            return false;
        const auto enters = [i](uint32_t target) { return target >= i - 1 && target <= i + 5; };
        for (size_t other = 0; other < code.size(); ++other) {
            if (other >= i - 2 && other <= i + 5) continue;
            const auto& op = code[other];
            if (enters(op.target) || std::any_of(op.targets.begin(), op.targets.end(), enters)) return false;
        }
        return true;
    }
    return false;
}

const Method* json_call_method(const LinkedFunction& body, const Instruction& ins, const Module*& target) {
    if (!valid_linked_internal(body)) return nullptr;
    if (body.json_parse_integer()) {
        if (ins.op != 0x28) return nullptr;
        if (const auto* span = json_buffer_method(body, ins, target)) return span;
        const auto parser = linked_utf8_parser(*body.module, ins.operand, *body.bindings, body.json_parse_integer());
        if (!parser.method) return nullptr;
        target = &body.bindings->checked(*parser.image, *parser.method);
        return parser.method;
    }
    if (ins.operand >> 24 == 10)
        return body.reader_scan() || body.reader_escape() ? json_buffer_method(body, ins, target) :
                                                            json_foreign_method(body, ins, target);
    target = body.module;
    const auto row = ins.operand & 0xffffffu;
    if (ins.operand >> 24 != 6 || !row || row > target->image.methods.size()) return nullptr;
    const auto& callee = definition(target->image, ins.operand);
    if (!linked_module_access(callee, target->owners.at(ins.operand) == body.function.owner)) return nullptr;
    if (body.reader_iteration()) {
        if (ins.op != 0x28 || body.receiver != Type{Kind::JsonReaderAddress}) return nullptr;
        const auto& caller = body.function.method->name;
        const auto& name = callee.name;
        if (body.reader_text() || body.reader_string()) return json_text_child(body, ins, callee);
        if (body.reader_copy()) {
            if (callee.type == "System.Text.Json.ThrowHelper")
                return name == "ThrowInvalidOperationException_ExpectedString" ? &callee : nullptr;
            return target->owners.at(ins.operand) == body.function.owner && name == "CopyValue" ? &callee : nullptr;
        }
        if (body.reader_integer()) {
            if (callee.type == "System.Text.Json.ThrowHelper") {
                LinkedSignature slots;
                return json_format_signature(*target, callee, slots) ? &callee : nullptr;
            }
            const auto attempt = linked_integer_text::reader_tag(name, &linked_integer_text::Overload::attempt);
            return target->owners.at(ins.operand) == body.function.owner && attempt == body.reader_integer() ?
                &callee : nullptr;
        }
        if (body.reader_try_integer()) {
            if (callee.type == "System.Text.Json.ThrowHelper")
                return name == "ThrowInvalidOperationException_ExpectedNumber" ? &callee : nullptr;
            const auto core = linked_integer_text::reader_tag(name, &linked_integer_text::Overload::core);
            return target->owners.at(ins.operand) == body.function.owner &&
                   (name == "get_TokenType" || name == "get_HasValueSequence" ||
                    name == "get_ValueSpan" || core == body.reader_try_integer()) ? &callee : nullptr;
        }
        if (body.reader_boolean()) {
            if (callee.type == "System.Text.Json.ThrowHelper")
                return name == "ThrowInvalidOperationException_ExpectedBoolean" ? &callee : nullptr;
            return target->owners.at(ins.operand) == body.function.owner && name == "get_TokenType" ? &callee : nullptr;
        }
        if (body.reader_scan()) {
            if (callee.type == "System.Text.Json.ThrowHelper")
                return body.reader_diagnostic() && name == "ThrowJsonReaderException" ? &callee : nullptr;
            if (callee.type == "System.Text.Json.BitStack")
                return caller == "HasMoreData" && name == "get_CurrentDepth" ? &callee : nullptr;
            if (callee.type == "System.Text.Json.JsonReaderOptions")
                return caller == "HasMoreData" && name == "get_CommentHandling" ? &callee : nullptr;
            if (target->owners.at(ins.operand) != body.function.owner) return nullptr;
            if (caller == "HasMoreData") return name == "get_IsLastSpan" ? &callee : nullptr;
            if (caller == "ConsumeNextTokenOrRollback") return name == "ConsumeNextToken" ? &callee : nullptr;
            if (caller != "ReadSingleSegment") return nullptr;
            return name == "set_ValueSpan" || name == "set_ValueIsEscaped" || name == "set_TokenStartIndex" ||
                   name == "SkipWhiteSpace" || name == "HasMoreData" || name == "ConsumeNextTokenOrRollback" ||
                   name == "ReadFirstToken" || name == "ConsumeValue" || name == "ConsumePropertyName" ||
                   name == "EndObject" || name == "EndArray" ? &callee : nullptr;
        }
        if (body.reader_read()) {
            if (callee.type == "System.Text.Json.JsonReaderOptions")
                return name == "get_AllowMultipleValues" ? &callee : nullptr;
            if (callee.type == "System.Text.Json.ThrowHelper")
                return name == "ThrowJsonReaderException" ? &callee : nullptr;
            if (target->owners.at(ins.operand) != body.function.owner) return nullptr;
            if (name == "get_TokenType") return &callee;
            if (name != "ReadSingleSegment" && name != "ReadMultiSegment") return nullptr;
            return json_segment_call(body, ins, name == "ReadMultiSegment") ? &callee : nullptr;
        }
        if (callee.type == "System.Text.Json.BitStack")
            return caller == "get_CurrentDepth" && name == "get_CurrentDepth" ? &callee : nullptr;
        if (callee.type == "System.Text.Json.ThrowHelper")
            return caller == "Skip" && name == "ThrowInvalidOperationException_CannotSkipOnPartial" ? &callee : nullptr;
        if (target->owners.at(ins.operand) != body.function.owner) return nullptr;
        if (caller == "get_CurrentDepth") return name == "get_TokenType" ? &callee : nullptr;
        if (caller == "Skip" || caller == "TrySkip") {
            if (name == "SkipHelper") return &callee;
            return caller == "TrySkip" && (name == "TrySkipPartial" || name == "get_CurrentDepth") ? &callee : nullptr;
        }
        return (caller == "TrySkipPartial" || caller == "SkipHelper") &&
               (name == "get_CurrentDepth" || name == "get_TokenType" || name == "Read") ? &callee : nullptr;
    }
    if (body.reader_thrower()) {
        LinkedSignature slots;
        return ins.op == 0x28 && target->owners.at(ins.operand) == body.function.owner &&
               json_read_error_shape(*target, callee, slots, true) ? &callee : nullptr;
    }
    if (body.reader_ctor()) {
        if (body.slots.parameters.size() == 2) {
            if (callee.name != ".ctor") return nullptr;
            if (ins.op == 0x73 && callee.type == "System.Text.Json.JsonReaderState" && callee.parameter_count == 1)
                return &callee;
            if (ins.op == 0x28 && callee.type == body.function.method->type && callee.parameter_count == 3)
                return &callee;
        } else if (ins.op == 0x28) {
            if (callee.type == "System.Text.Json.JsonReaderOptions" &&
                (callee.name == "get_MaxDepth" || callee.name == "set_MaxDepth")) return &callee;
            LinkedSignature slots;
            if (json_reader_writer(*target, callee, slots)) return &callee;
        }
    } else if (ins.op == 0x28 && (body.json_depth_setter() || body.json_error_helper())) {
        const auto& caller = *body.function.method;
        const bool factory = callee.type == "System.Text.Json.ThrowHelper" &&
                             callee.name == "GetInvalidOperationException";
        const bool resource = callee.type == "System.SR" &&
            (callee.name == "get_InvalidCast" || callee.name == "get_InvalidComparison");
        LinkedSignature expected;
        if (body.json_format_error())
            return LinkedFunction::numeric_resource(callee.name) &&
                   json_error_shape(*target, callee, expected) ? &callee : nullptr;
        if (body.json_boolean_thrower() || body.json_number_thrower() ||
            body.json_comparison_thrower() || body.json_string_thrower()) {
            uint32_t error = 0, token = 0;
            return factory && callee.parameter_count == (body.json_comparison_thrower() ? 1u : 2u) &&
                   json_token_factory(*target, callee, error, token) &&
                   json_error_shape(*target, callee, expected) ? &callee : nullptr;
        }
        if (body.json_token_error()) {
            const bool comparison = caller.parameter_count == 1;
            const auto format = comparison ? Bytes{0, 2, 14, 14, 28} : Bytes{0, 3, 14, 14, 28, 28};
            if (callee.type == "System.SR" && callee.name == "Format" &&
                signature(target->image, callee) == format) return &callee;
            const bool key = resource && callee.name == (comparison ? "get_InvalidComparison" : "get_InvalidCast");
            return (key || (factory && callee.parameter_count == 1)) &&
                   json_error_shape(*target, callee, expected) &&
                   (key || expected.parameters == Bytes{14}) ? &callee : nullptr;
        }
        if (resource || (factory && callee.parameter_count != 1) ||
            callee.name == "ThrowInvalidOperationException_ExpectedBoolean" ||
            callee.name == "ThrowInvalidOperationException_ExpectedNumber" ||
            callee.name == "ThrowInvalidOperationException_ExpectedString" ||
            callee.name == "ThrowInvalidOperationException_ExpectedComment" ||
            callee.name == "ThrowInvalidOperationException_ExpectedStringComparison" ||
            callee.name == "ThrowFormatException" || LinkedFunction::numeric_resource(callee.name)) return nullptr;
        if (callee.type == "System.SR" && callee.name == "GetResourceString" &&
            signature(target->image, callee) == Bytes{0, 1, 14, 14}) return &callee;
        if (caller.name != "get_InvalidCast" && caller.name != "get_InvalidComparison" &&
            !LinkedFunction::numeric_resource(caller.name) &&
            json_error_shape(*target, callee, expected) &&
            (!factory || expected.parameters == Bytes{14})) return &callee;
    }
    return nullptr;
}

bool json_service(LinkedEdge& edge, const Module& module, const Method& method, uint32_t op,
                  const Method& caller) {
    if (caller.type == "System.Text.Json.ThrowHelper" && caller.name == "ThrowJsonReaderException" && op == 0x28) {
        LinkedSignature slots;
        if (!json_read_error_shape(module, method, slots, true)) return false;
        edge.kind = LinkedKind::JsonReadFailure;
        edge.signature = slots.signature;
        edge.service = &method;
        edge.exception = "System.Text.Json.JsonException";
        return true;
    }
    if (caller.type == "System.Text.Json.Utf8JsonReader" &&
        (caller.name == "GetString" || caller.name == "GetComment") &&
        method.type == "System.Text.Json.JsonReaderHelper" && method.flags == 0x96 &&
        !method.impl_flags && method.il_size && op == 0x28 && !method.calling_convention &&
        method.parameter_count == 1 && metadata::token_identity(module.pe, module.tables) == json_identity) {
        const bool escaped = method.name == "GetUnescapedString";
        Shape sig(module, {method.signature_offset, method.signature_size});
        if ((!escaped && method.name != "TranscodeHelper") || method.has_sections == escaped ||
            method.local_count != (escaped ? 5u : 1u) || !sig.take({0, 1, 14}) || !json_bytes(sig) || !sig.end())
            return false;
        edge.kind = LinkedKind::JsonStringValue;
        edge.signature = {{Kind::String}, {{Kind::ReadOnlyByteSpan}}, false};
        edge.service = &method;
        return true;
    }
    if (caller.type == "System.Text.Json.Utf8JsonReader" && caller.name == "CopyString" &&
        method.type == caller.type && method.name == "CopyValue" && method.flags == 0x83 &&
        !method.impl_flags && method.il_size && !method.has_sections && op == 0x28 &&
        method.calling_convention == 0x20 && method.parameter_count == 1 &&
        metadata::token_identity(module.pe, module.tables) == json_identity) {
        const auto kind = json_copy_kind(Shape(module, {method.signature_offset, method.signature_size}));
        if (kind == Kind::Void || method.local_count != (kind == Kind::ByteSpan ? 4u : 8u) ||
            kind != json_copy_kind(Shape(module, {caller.signature_offset, caller.signature_size}))) return false;
        edge.kind = LinkedKind::JsonCopyValue;
        edge.signature = {{Kind::I32}, {{kind}}, true};
        edge.service = &method;
        return true;
    }
    if (caller.type == "System.Text.Json.Utf8JsonReader" && caller.name == "TextEqualsHelper" &&
        method.type == caller.type && method.name == "CompareToSequence" &&
        method.flags == 0x81 && !method.impl_flags && method.il_size && !method.has_sections &&
        method.calling_convention == 0x20 && method.parameter_count == 1 && op == 0x28 &&
        metadata::token_identity(module.pe, module.tables) == json_identity) {
        Shape sig(module, {method.signature_offset, method.signature_size});
        if (!sig.take({0x20, 1, 2}) || !json_bytes(sig) || !sig.end() || method.local_count != 5) return false;
        edge.kind = LinkedKind::UnsupportedBranch;
        edge.signature = {{Kind::I32}, {{Kind::ReadOnlyByteSpan}}, true};
        edge.service = &method;
        return true;
    }
    if (caller.type == "System.Text.Json.Utf8JsonReader" && caller.name == "UnescapeAndCompare" &&
        method.type == "System.Text.Json.JsonReaderHelper" && method.name == caller.name && op == 0x28 &&
        method.flags == 0x96 && !method.impl_flags && method.il_size && !method.has_sections &&
        !method.calling_convention && method.parameter_count == 2 && method.local_count == 4 &&
        metadata::token_identity(module.pe, module.tables) == json_identity) {
        Shape sig(module, {method.signature_offset, method.signature_size});
        if (!sig.take({0, 2, 2}) || !json_bytes(sig) || !json_bytes(sig) || !sig.end()) return false;
        edge.kind = LinkedKind::JsonEscapedText;
        edge.signature = {{Kind::I32}, {{Kind::ReadOnlyByteSpan}, {Kind::ReadOnlyByteSpan}}, false};
        edge.service = &method;
        return true;
    }
    // Only the remaining token producers draw from the existing indexed
    // scanner. ReadSingleSegment, whitespace and rollback run their own IL.
    if (method.type == "System.Text.Json.Utf8JsonReader" && op == 0x28 && caller.type == method.type &&
        method.flags == 0x81 && !method.impl_flags && method.il_size && !method.has_sections &&
        metadata::token_identity(module.pe, module.tables) == json_identity) {
        const auto& name = method.name;
        const bool close = name == "EndObject" || name == "EndArray";
        const bool marker = name == "ReadFirstToken" || name == "ConsumeValue";
        Shape sig(module, {method.signature_offset, method.signature_size});
        if (caller.name == "Read" && name == "ReadMultiSegment" && sig.end({0x20, 0, 2})) {
            edge.signature = {{Kind::I32}, {}, true};
        } else if (caller.name == "ReadSingleSegment" && (close || marker || name == "ConsumePropertyName")) {
            if (close ? !sig.end({0x20, 0, 1}) : marker ? !sig.end({0x20, 1, 2, 5}) : !sig.end({0x20, 0, 2}))
                return false;
            edge.signature.instance = true;
            if (!close) edge.signature.result = {Kind::I32};
            if (marker) edge.signature.parameters.push_back({Kind::I32});
        } else if (caller.name == "ConsumeNextTokenOrRollback" && name == "ConsumeNextToken") {
            uint32_t token = 0;
            if (!sig.take({0x20, 1, 0x11}) || !sig.type_def(token) || !json_consume_result(module, token) ||
                !sig.end({5})) return false;
            edge.signature = {{Kind::I32}, {{Kind::I32}}, true};
        } else return false;
        edge.kind = LinkedKind::JsonAdvance;
        edge.service = &method;
        return true;
    }
    if (method.type == "System.SR" && method.name == "Format" && op == 0x28 &&
        caller.type == "System.Text.Json.ThrowHelper" && caller.name == "GetInvalidOperationException" &&
        metadata::token_identity(module.pe, module.tables) == json_identity &&
        ((caller.parameter_count == 2 && signature(module.image, method) == Bytes{0, 3, 14, 14, 28, 28}) ||
         (caller.parameter_count == 1 && signature(module.image, method) == Bytes{0, 2, 14, 14, 28})))
        return service(edge, method, op, signature(module.image, method), {}, caller);
    if (method.type == "System.SR" && method.name == "GetResourceString" && op == 0x28 &&
        method.flags == 0x91 && !method.impl_flags && method.il_size &&
        caller.type == method.type && (caller.name == "get_MaxDepthMustBePositive" || caller.name == "get_CannotSkip" ||
                                      caller.name == "get_InvalidCast" || caller.name == "get_InvalidComparison" ||
                                      LinkedFunction::numeric_resource(caller.name)) &&
        metadata::token_identity(module.pe, module.tables) == json_identity &&
        signature(module.image, method) == Bytes{0, 1, 14, 14}) {
        edge.kind = LinkedKind::Resource;
        edge.signature = {{Kind::String}, {{Kind::String}}, false};
        edge.service = &method;
        return true;
    }
    if (method.type == "System.ReadOnlySpan`1") return false;
    return linked_core_module(module) &&
           service(edge, method, op, signature(module.image, method), {}, caller);
}

bool json_linked_call(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    if ((body.reader_text() || body.reader_string() || body.reader_copy()) &&
        (edge.element || edge.field != LinkedField::None || !edge.data.empty() || !edge.text.empty())) return false;
    if (edge.kind == LinkedKind::JsonSpanCall) return json_span_edge(body, ins, edge);
    const Module* module = nullptr;
    const auto* method = json_call_method(body, ins, module);
    if (!method) return false;
    if (edge.service) {
        LinkedEdge expected;
        return edge.service == method && !edge.target &&
               json_service(expected, *module, *method, ins.op, *body.function.method) &&
               edge.kind == expected.kind && edge.exception == expected.exception &&
               indirect::equal(edge.signature, expected.signature);
    }
    const auto* child = edge.target;
    if (!child || child->module != module || child->function.method != method || edge.exception ||
        child->bindings != body.bindings || !valid_linked_internal(*child)) return false;
    if ((body.reader_scan() || body.reader_escape() || body.json_parse_integer()) && module != body.module &&
        method->type == "System.ReadOnlySpan`1") {
        if (!child->borrowed_span_receiver() || child->borrow != json_buffer_borrow(body, ins)) return false;
    }
    if (ins.op == 0x73)
        return child->json_ctor() && edge.kind == LinkedKind::ValueCtor && !edge.signature.instance &&
               edge.signature.result == Type{Kind::JsonState} &&
               edge.signature.parameters == child->function.signature.parameters;
    return ins.op == 0x28 && edge.kind == LinkedKind::Call &&
           indirect::equal(edge.signature, child->function.signature);
}
