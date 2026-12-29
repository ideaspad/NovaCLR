// Included by linked_signature.cpp. The caller sees a TypeRef, while the
// implementation, private constructor and field all use the local TypeDef.
namespace {

bool rune_comparison(std::string_view name) {
    return name == "op_Equality" || name == "op_Inequality" || name == "op_LessThan" ||
           name == "op_LessThanOrEqual" || name == "op_GreaterThan" || name == "op_GreaterThanOrEqual";
}

bool rune_predicate(std::string_view name) {
    return name == "IsControl" || name == "IsDigit" || name == "IsLetter" || name == "IsLetterOrDigit" ||
           name == "IsLower" || name == "IsNumber" || name == "IsPunctuation" || name == "IsSeparator" ||
           name == "IsSymbol" || name == "IsUpper" || name == "IsWhiteSpace";
}

bool rune_category_test(std::string_view name) {
    return name == "IsCategoryLetter" || name == "IsCategoryLetterOrDecimalDigit" ||
           name == "IsCategoryNumber" || name == "IsCategoryPunctuation" ||
           name == "IsCategorySeparator" || name == "IsCategorySymbol";
}

bool rune_category_type(const Module& module, uint32_t token) {
    return local_type(module, token, "UnicodeCategory", 0x101u, "Enum", "System.Globalization") &&
           linked_enum_tag(module, token) == 8;
}

bool rune_definition(const Module& module, uint32_t type) {
    if (!linked_core_module(module) || !local_type(module, type, "Rune", 0x100109u, "ValueType", "System.Text"))
        return false;
    const auto row = type & 0xffffffu;
    const auto& t = module.tables;
    const auto first = t.get(2, row, 4);
    const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
    if (!first || first > t.count(4) || end != first + 1 || t.get(4, first, 0) != 0x21u ||
        t.string(t.get(4, first, 1)) != "_value") return false;
    const auto sig = t.blob(t.get(4, first, 2));
    const auto* data = module.image.bytes.data() + sig.offset;
    return sig.size == 2 && data[0] == 6 && data[1] == 9;
}

bool rune_encoder_name(std::string_view name) {
    return name == "TryEncodeToUtf16" || name == "TryEncodeToUtf8" ||
           name == "EncodeToUtf16" || name == "EncodeToUtf8";
}

bool rune_encoder_shape(std::string_view name, const std::vector<uint8_t>& bytes, bool helper,
                        LinkedRuneTypes& names, LinkedSignature& slots) {
    const bool attempt = name == "TryEncodeToUtf16" || name == "TryEncodeToUtf8";
    const bool chars = name == "TryEncodeToUtf16" || name == "EncodeToUtf16";
    metadata::TypeNode sig;
    if ((helper && !attempt) || !decode_slots(bytes, helper ? 0 : 0x20, {}, sig)) return false;
    const auto& nodes = sig.children;
    const size_t span = helper ? 2 : 1;
    if (nodes.size() != span + (attempt ? 2 : 1) ||
        nodes.front().kind != (attempt ? Element::Boolean : Element::I4) ||
        nodes[span].kind != Element::GenericInst || nodes[span].children.size() != 2 ||
        nodes[span].children.front().kind != Element::ValueType ||
        nodes[span].children.back().kind != (chars ? Element::Char : Element::U1)) return false;
    if (attempt && (nodes.back().kind != Element::ByRef || nodes.back().children.size() != 1 ||
                    nodes.back().children.front().kind != Element::I4)) return false;
    names = {};
    names.span = nodes[span].children.front().type_token;
    if (!names.span) return false;
    slots = {{{Kind::I32}, {}, !helper}, static_cast<uint8_t>(nodes.front().kind), {}};
    if (helper) {
        if (nodes[1].kind != Element::ValueType || !nodes[1].type_token) return false;
        names.rune = nodes[1].type_token;
        slots.signature.parameters.push_back({Kind::Rune});
        slots.parameters.push_back(0x11);
    }
    slots.signature.parameters.push_back({chars ? Kind::CharSpan : Kind::ByteSpan});
    slots.parameters.push_back(0x15);
    if (attempt) {
        slots.signature.parameters.push_back({Kind::ByRef});
        slots.parameters.push_back(0x10);
    }
    return true;
}

bool rune_params(const metadata::Tables& t, const Method& method, LinkedSignature& slots) {
    const auto n = slots.parameters.size();
    if (n == 0) return parameter_flags(t, method, {});
    if (n == 4 && slots.signature.instance && slots.parameters[1] == 0x10) {
        slots.out_parameters = 1u << 1;
        return parameter_flags(t, method, {0, 2, 0, 0});
    }
    if (n == 3 && slots.parameters.front() == 0x15) {
        // The two out arguments are distinct slots with different element types.
        slots.out_parameters = (1u << 1) | (1u << 2);
        return parameter_flags(t, method, {0, 2, 2});
    }
    const bool out = slots.parameters.back() == 0x10;
    if (out) slots.out_parameters = uint32_t{1} << (n - 1);
    if (n == 1) return !out && parameter_flags(t, method, {0});
    if (n == 2) return parameter_flags(t, method, {0, static_cast<uint16_t>(out ? 2 : 0)});
    return n == 3 && out && parameter_flags(t, method, {0, 0, 2});
}

}  // namespace

bool linked_rune_shape(std::string_view name, const std::vector<uint8_t>& bytes,
                       LinkedRuneTypes& names, LinkedSignature& slots) {
    if (rune_encoder_name(name)) return rune_encoder_shape(name, bytes, false, names, slots);
    const bool ctor = name == ".ctor";
    const bool predicate = name == "get_IsAscii" || name == "get_IsBmp";
    const bool getter = predicate || name == "get_Value" || name == "get_Plane" ||
                        name == "get_Utf16SequenceLength" || name == "get_Utf8SequenceLength";
    const bool instance_compare = name == "CompareTo" || name == "Equals" || name == "GetHashCode";
    metadata::TypeNode sig;
    if (!decode_slots(bytes, ctor || getter || instance_compare ? 0x20 : 0, {}, sig)) return false;
    const auto& nodes = sig.children;
    const auto size = nodes.size();
    const auto token = [](const metadata::TypeNode& node) {
        return node.kind == Element::ValueType && node.children.empty() ? node.type_token : 0u;
    };
    names = {};
    auto& named = names.rune;
    if (getter) {
        const auto tag = predicate ? Element::Boolean : Element::I4;
        if (size != 1 || nodes[0].kind != tag) return false;
        slots = {{{Kind::I32}, {}, true}, static_cast<uint8_t>(tag), {}};
        return true;
    }
    if (instance_compare) {
        if (name == "GetHashCode") {
            if (size != 1 || nodes[0].kind != Element::I4) return false;
            slots = {{{Kind::I32}, {}, true}, 8, {}};
            return true;
        }
        if (size != 2) return false;
        const bool compare = name == "CompareTo";
        if (nodes[0].kind != (compare ? Element::I4 : Element::Boolean)) return false;
        if (!compare && nodes[1].kind == Element::Object) {
            slots = {{{Kind::I32}, {{Kind::Object}}, true}, 2, {0x1c}};
            return true;
        }
        named = token(nodes[1]);
        if (!named) return false;
        slots = {{{Kind::I32}, {{Kind::Rune}}, true}, static_cast<uint8_t>(nodes[0].kind), {0x11}};
        return true;
    }
    if (ctor || name == "op_Explicit") {
        if (ctor) {
            if (nodes[0].kind != Element::Void) return false;
        } else {
            named = token(nodes[0]);
            if (!named) return false;
        }
        if (ctor && size == 3 && nodes[1].kind == Element::Char && nodes[2].kind == Element::Char) {
            slots = {{{}, {{Kind::I32}, {Kind::I32}}, true}, 1, {3, 3}};
            return true;
        }
        if (size != 2 || (nodes[1].kind != Element::Char && nodes[1].kind != Element::I4 &&
                          nodes[1].kind != Element::U4)) return false;
        slots = {{{ctor ? Kind::Void : Kind::Rune}, {{Kind::I32}}, ctor},
                 static_cast<uint8_t>(nodes[0].kind), {static_cast<uint8_t>(nodes[1].kind)}};
        return true;
    }
    const bool utf8 = name == "DecodeFromUtf8" || name == "DecodeLastFromUtf8";
    if (utf8 || name == "DecodeFromUtf16" || name == "DecodeLastFromUtf16") {
        if (size != 4 || nodes[1].kind != Element::GenericInst || nodes[1].children.size() != 2 ||
            nodes[1].children[1].kind != (utf8 ? Element::U1 : Element::Char) ||
            nodes[2].kind != Element::ByRef || nodes[2].children.size() != 1 ||
            nodes[3].kind != Element::ByRef || nodes[3].children.size() != 1 ||
            nodes[3].children.front().kind != Element::I4) return false;
        names.enum_result = token(nodes[0]);
        names.span = token(nodes[1].children.front());
        named = token(nodes[2].children.front());
        if (!names.enum_result || !names.span || !named) return false;
        const Type source{utf8 ? Kind::ReadOnlyByteSpan : Kind::ReadOnlyCharSpan};
        slots = {{{Kind::I32}, {source, {Kind::RuneAddress}, {Kind::ByRef}}, false},
                 0x11, {0x15, 0x10, 0x10}};
        return true;
    }
    if (name == "IsValid") {
        if (size != 2 || nodes[0].kind != Element::Boolean ||
            (nodes[1].kind != Element::I4 && nodes[1].kind != Element::U4)) return false;
        slots = {{{Kind::I32}, {{Kind::I32}}, false}, 2, {static_cast<uint8_t>(nodes[1].kind)}};
        return true;
    }
    if (name == "GetRuneAt" || name == "get_ReplacementChar") {
        named = token(nodes[0]);
        if (!named) return false;
        if (name == "GetRuneAt") {
            if (size != 3 || nodes[1].kind != Element::String || nodes[2].kind != Element::I4) return false;
            slots = {{{Kind::Rune}, {{Kind::String}, {Kind::I32}}, false}, 0x11, {0x0e, 8}};
        } else {
            if (size != 1) return false;
            slots = {{{Kind::Rune}, {}, false}, 0x11, {}};
        }
        return true;
    }
    if (name == "ToLowerInvariant" || name == "ToUpperInvariant") {
        if (size != 2 || !(named = token(nodes[0])) || token(nodes[1]) != named) return false;
        slots = {{{Kind::Rune}, {{Kind::Rune}}, false}, 0x11, {0x11}};
        return true;
    }
    if (name == "GetUnicodeCategory" || name == "GetNumericValue") {
        if (size != 2 || !(named = token(nodes[1]))) return false;
        const bool category = name == "GetUnicodeCategory";
        if (category) {
            names.enum_result = token(nodes[0]);
            if (!names.enum_result) return false;
        } else if (nodes.front().kind != Element::R8) return false;
        slots = {{{category ? Kind::I32 : Kind::F64}, {{Kind::Rune}}, false},
                 static_cast<uint8_t>(nodes.front().kind), {0x11}};
        return true;
    }
    if (nodes[0].kind != Element::Boolean) return false;
    if (rune_predicate(name) || rune_comparison(name)) {
        if (size != (rune_comparison(name) ? 3u : 2u)) return false;
        named = token(nodes[1]);
        if (!named || (size == 3 && token(nodes[2]) != named)) return false;
        slots = {{{Kind::I32}, std::vector<Type>(size - 1, Type{Kind::Rune}), false},
                 2, std::vector<uint8_t>(size - 1, 0x11)};
        return true;
    }
    if ((name != "TryCreate" && name != "TryGetRuneAt") || (size != 3 && size != 4) ||
        nodes.back().kind != Element::ByRef || nodes.back().children.size() != 1) return false;
    named = token(nodes.back().children.front());
    if (!named) return false;
    if (name == "TryGetRuneAt") {
        if (size != 4 || nodes[1].kind != Element::String || nodes[2].kind != Element::I4) return false;
        slots = {{{Kind::I32}, {{Kind::String}, {Kind::I32}, {Kind::RuneAddress}}, false}, 2, {0x0e, 8, 0x10}};
    } else if (size == 4) {
        if (nodes[1].kind != Element::Char || nodes[2].kind != Element::Char) return false;
        slots = {{{Kind::I32}, {{Kind::I32}, {Kind::I32}, {Kind::RuneAddress}}, false}, 2, {3, 3, 0x10}};
    } else {
        if (nodes[1].kind != Element::Char && nodes[1].kind != Element::I4 && nodes[1].kind != Element::U4)
            return false;
        slots = {{{Kind::I32}, {{Kind::I32}, {Kind::RuneAddress}}, false},
                 2, {static_cast<uint8_t>(nodes[1].kind), 0x10}};
    }
    return true;
}

bool linked_rune_format_shape(const std::vector<uint8_t>& bytes, bool utf8, LinkedRuneFormat& types) {
    metadata::TypeNode sig;
    if (!decode_slots(bytes, 0x20, {}, sig)) return false;
    const auto& nodes = sig.children;
    const auto span = [](const metadata::TypeNode& node, Element element) {
        return node.kind == Element::GenericInst && node.children.size() == 2 &&
               node.children[0].kind == Element::ValueType && node.children[0].type_token &&
               node.children[1].kind == element;
    };
    if (nodes.size() != 5 || nodes[0].kind != Element::Boolean ||
        !span(nodes[1], utf8 ? Element::U1 : Element::Char) ||
        nodes[2].kind != Element::ByRef || nodes[2].children.size() != 1 ||
        nodes[2].children[0].kind != Element::I4 || !span(nodes[3], Element::Char) ||
        nodes[4].kind != Element::Class || !nodes[4].type_token) return false;
    types = {nodes[1].children[0].type_token, nodes[3].children[0].type_token, nodes[4].type_token};
    return true;
}

bool linked_rune_format_slot(const Module& module, const Method& slot, bool utf8, const LinkedRuneFormat& types) {
    const auto& t = module.tables;
    const auto row = slot.token & 0xffffffu;
    if (slot.name != "TryFormat" || slot.type != (utf8 ? "System.IUtf8SpanFormattable" : "System.ISpanFormattable") ||
        slot.flags != 0x5c6u || slot.impl_flags || slot.il_size || slot.calling_convention != 0x20 ||
        t.get(6, row, 0) || t.get(6, row, 1) || t.get(6, row, 2) != slot.flags ||
        !parameter_flags(t, slot, {0, 2, 0, 0})) return false;
    const auto blob = t.blob(t.get(6, row, 4));
    const auto* data = module.image.bytes.data() + blob.offset;
    LinkedRuneFormat actual;
    return blob.offset == slot.signature_offset && blob.size == slot.signature_size &&
           linked_rune_format_shape({data, data + blob.size}, utf8, actual) &&
           actual.destination == types.destination && actual.format == types.format &&
           actual.provider == types.provider;
}

bool linked_rune_comparable_slot(const Module& module, const Method& slot) {
    const auto& t = module.tables;
    const auto row = slot.token & 0xffffffu;
    if (slot.name != "CompareTo" || slot.type != "System.IComparable" ||
        slot.flags != 0x5c6u || slot.impl_flags || slot.il_size || slot.calling_convention != 0x20 ||
        t.get(6, row, 0) || t.get(6, row, 1) || t.get(6, row, 2) != slot.flags ||
        !parameter_flags(t, slot, {0})) return false;
    const auto blob = t.blob(t.get(6, row, 4));
    const auto* data = module.image.bytes.data() + blob.offset;
    return blob.offset == slot.signature_offset && blob.size == slot.signature_size &&
           blob.size == 4 && data[0] == 0x20 && data[1] == 1 && data[2] == 8 && data[3] == 0x1c;
}

bool linked_rune_signature(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.type == "System.Text.UnicodeUtility" &&
        method.name == "GetUtf16SurrogatesFromSupplementaryPlaneScalar") {
        const auto owner = module.owners.find(method.token);
        if (!linked_core_module(module) || owner == module.owners.end() ||
            !local_type(module, owner->second, "UnicodeUtility", 0x100180u, "Object", "System.Text") ||
            method.flags != 0x96u || method.impl_flags != 0x100u || !method.il_size || method.has_sections ||
            method.local_count || method.local_signature || method.parameter_count != 3 || method.calling_convention ||
            !parameter_flags(module.tables, method, {0, 2, 2})) return false;
        const auto* data = module.image.bytes.data() + method.signature_offset;
        if (std::vector<uint8_t>(data, data + method.signature_size) !=
            std::vector<uint8_t>{0, 3, 1, 9, 0x10, 3, 0x10, 3}) return false;
        result = {{{}, {{Kind::I32}, {Kind::CharAddress}, {Kind::CharAddress}}, false}, 1, {9, 0x10, 0x10}};
        result.out_parameters = (1u << 1) | (1u << 2);
        return true;
    }
    if (method.type != "System.Text.Rune" || !method.il_size || method.has_sections ||
        method.parameter_count > 4 || (method.calling_convention && method.calling_convention != 0x20))
        return false;
    const auto owner = module.owners.find(method.token);
    if (owner == module.owners.end() || !rune_definition(module, owner->second)) return false;
    const auto* data = module.image.bytes.data() + method.signature_offset;
    using Bytes = std::vector<uint8_t>;
    const Bytes sig(data, data + method.signature_size);
    const auto& name = method.name;
    LinkedSignature slots;
    Bytes locals;
    uint32_t local_status = 0;
    bool local_rune = false;
    if (name == "System.IUtf8SpanFormattable.TryFormat" || name == "System.ISpanFormattable.TryFormat") {
        const bool utf8 = name == "System.IUtf8SpanFormattable.TryFormat";
        LinkedRuneFormat types;
        if (method.flags != 0x1e1u || method.impl_flags || !linked_rune_format_shape(sig, utf8, types) ||
            !local_type(module, types.destination, "Span`1", 0x100109u, "ValueType", "System", true) ||
            !local_type(module, types.format, "ReadOnlySpan`1", 0x100109u, "ValueType", "System", true))
            return false;
        const auto provider = module.classes.find(types.provider);
        const auto row = types.provider & 0xffffffu;
        const auto& tables = module.tables;
        if ((types.provider >> 24) != 2 || provider == module.classes.end() || provider->second.enclosing ||
            provider->second.generic || tables.get(2, row, 0) != 0x1000a1u || tables.get(2, row, 3) ||
            tables.string(tables.get(2, row, 1)) != "IFormatProvider" ||
            tables.string(tables.get(2, row, 2)) != "System") return false;
        slots = {{{Kind::I32}, {{utf8 ? Kind::ByteSpan : Kind::CharSpan}, {Kind::ByRef},
                                {Kind::ReadOnlyCharSpan}, {Kind::InvariantCulture}}, true},
                 2, {0x15, 0x10, 0x15, 0x12}};
    } else if (name == "System.IComparable.CompareTo") {
        if (method.flags != 0x1e1u || method.impl_flags || sig != Bytes{0x20, 1, 8, 0x1c}) return false;
        slots = {{{Kind::I32}, {{Kind::Object}}, true}, 8, {0x1c}};
        local_rune = true;
    } else if (rune_encoder_name(name)) {
        LinkedRuneTypes names;
        const bool helper = !method.calling_convention;
        if (!rune_encoder_shape(name, sig, helper, names, slots) ||
            (helper && names.rune != owner->second) ||
            !local_type(module, names.span, "Span`1", 0x100109u, "ValueType", "System", true) ||
            method.flags != (helper ? 0x91u : 0x86u) ||
            method.impl_flags != (!helper && slots.result == 2 ? 0x100u : 0)) return false;
        if (slots.result == 8) locals = {7, 1, 8};
    } else if (name == ".ctor" && method.flags == 0x1881u) {
        if (method.impl_flags || sig != Bytes{0x20, 2, 1, 9, 2}) return false;
        slots = {{{}, {{Kind::I32}, {Kind::I32}}, true}, 1, {9, 2}};
    } else if (name == "GetUnicodeCategoryNonAscii" || rune_category_test(name)) {
        metadata::TypeNode fn;
        if (method.flags != 0x91u || method.impl_flags || !decode_slots(sig, 0, {}, fn) ||
            fn.children.size() != 2 || fn.children[1].kind != Element::ValueType) return false;
        const auto& result_type = fn.children[0];
        const auto argument = fn.children[1].type_token;
        if (name == "GetUnicodeCategoryNonAscii") {
            if (result_type.kind != Element::ValueType || !rune_category_type(module, result_type.type_token) ||
                argument != owner->second) return false;
            slots = {{{Kind::I32}, {{Kind::Rune}}, false}, 0x11, {0x11}};
        } else {
            if (result_type.kind != Element::Boolean || !rune_category_type(module, argument)) return false;
            slots = {{{Kind::I32}, {{Kind::I32}}, false}, 2, {0x11}};
        }
    } else if (name == "ReadRuneFromString") {
        if (method.flags != 0x91u || method.impl_flags || sig != Bytes{0, 2, 8, 0x0e, 8}) return false;
        slots = {{{Kind::I32}, {{Kind::String}, {Kind::I32}}, false}, 8, {0x0e, 8}};
        locals = {7, 2, 9, 9};
    } else if (name == "UnsafeCreate") {
        metadata::TypeNode fn;
        if (method.flags != 0x93u || method.impl_flags != 0x100u || !decode_slots(sig, 0, {}, fn) ||
            fn.children.size() != 2 || fn.children[0].kind != Element::ValueType ||
            fn.children[0].type_token != owner->second || fn.children[1].kind != Element::U4) return false;
        slots = {{{Kind::Rune}, {{Kind::I32}}, false}, 0x11, {9}};
    } else {
        LinkedRuneTypes names;
        if (method.impl_flags || !linked_rune_shape(name, sig, names, slots) ||
            (names.rune && names.rune != owner->second)) return false;
        const bool special = name == "get_ReplacementChar" || name == "op_Explicit" || rune_comparison(name);
        const bool object_override = name == "GetHashCode" || (name == "Equals" && slots.parameters == Bytes{0x1c});
        const bool typed_compare = name == "CompareTo" || (name == "Equals" && slots.parameters == Bytes{0x11});
        const auto flags = name == ".ctor" ? 0x1886u : object_override ? 0xc6u : typed_compare ? 0x1e6u :
                           slots.signature.instance ? 0x886u : special ? 0x896u : 0x96u;
        if (method.flags != flags) return false;
        if (name == "Equals" && slots.parameters == Bytes{0x1c}) local_rune = true;
        if (name == ".ctor" && slots.parameters == Bytes{3}) locals = {7, 1, 9};
        if (name == "GetNumericValue") locals = {7, 1, 9};
        if (name == "GetUnicodeCategory") {
            if (!rune_category_type(module, names.enum_result)) return false;
        } else if (names.enum_result) {
            if (!local_type(module, names.enum_result, "OperationStatus", 0x101u, "Enum", "System.Buffers") ||
                linked_enum_tag(module, names.enum_result) != 8 ||
                !local_type(module, names.span, "ReadOnlySpan`1", 0x100109u, "ValueType", "System", true))
                return false;
            if (name == "DecodeLastFromUtf8") local_status = names.enum_result;
            else if (name == "DecodeFromUtf8") locals = {7, 3, 8, 9, 8};
            else locals = name == "DecodeFromUtf16" ? Bytes{7, 2, 3, 3} : Bytes{7, 2, 8, 3};
        }
        if (name == "TryGetRuneAt") locals = {7, 1, 8};
        if (name == "TryCreate" && slots.parameters.front() == 3)
            locals = slots.parameters.size() == 2 ? Bytes{7, 1, 9} : Bytes{7, 2, 9, 9};
    }
    const auto& t = module.tables;
    if (linked_rune_table_local(method)) {
        const auto row = method.local_signature & 0xffffffu;
        if (method.local_count != 1 || method.local_signature >> 24 != 17 ||
            !row || row > t.count(17)) return false;
        const auto range = t.blob(t.get(17, row, 0));
        const auto nodes = metadata::decode_local_signature_tree(
            module.image.bytes.data() + range.offset, range.size, range.offset, {t.count(2), t.count(1), 0, 0});
        if (nodes.size() != 1 || nodes[0].kind != Element::GenericInst || nodes[0].children.size() != 2 ||
            nodes[0].children[0].kind != Element::ValueType || nodes[0].children[1].kind != Element::U1 ||
            !local_type(module, nodes[0].children[0].type_token, "ReadOnlySpan`1",
                        0x100109u, "ValueType", "System", true)) return false;
    } else if (local_status) {
        // The backwards decoder keeps a tentative status and Rune in
        // locals. Resolve both value types in this image before projection.
        const auto row = method.local_signature & 0xffffffu;
        if (method.local_count != 6 || method.local_signature >> 24 != 17 ||
            !row || row > t.count(17)) return false;
        const auto range = t.blob(t.get(17, row, 0));
        const auto nodes = metadata::decode_local_signature_tree(
            module.image.bytes.data() + range.offset, range.size, range.offset, {t.count(2), t.count(1), 0, 0});
        if (nodes.size() != 6 || nodes[0].kind != Element::I4 || nodes[1].kind != Element::U4 ||
            nodes[2].kind != Element::ValueType || nodes[2].type_token != local_status ||
            nodes[3].kind != Element::ValueType || nodes[3].type_token != owner->second ||
            nodes[4].kind != Element::I4 || nodes[5].kind != Element::I4) return false;
    } else if (local_rune) {
        const auto row = method.local_signature & 0xffffffu;
        if (method.local_count != 1 || method.local_signature >> 24 != 17 ||
            !row || row > t.count(17)) return false;
        const auto range = t.blob(t.get(17, row, 0));
        const auto nodes = metadata::decode_local_signature_tree(
            module.image.bytes.data() + range.offset, range.size, range.offset, {t.count(2), t.count(1), 0, 0});
        if (nodes.size() != 1 || nodes[0].kind != Element::ValueType ||
            nodes[0].type_token != owner->second) return false;
    } else if (locals.empty()) {
        if (method.local_count || method.local_signature) return false;
    } else {
        const auto row = method.local_signature & 0xffffffu;
        if (method.local_count != locals[1] || method.local_signature >> 24 != 17 ||
            !row || row > t.count(17)) return false;
        const auto local = t.blob(t.get(17, row, 0));
        if (local.size != locals.size() ||
            !std::equal(locals.begin(), locals.end(), module.image.bytes.data() + local.offset)) return false;
    }
    if (method.calling_convention != (slots.signature.instance ? 0x20 : 0) ||
        !rune_params(t, method, slots)) return false;
    result = std::move(slots);
    return true;
}
