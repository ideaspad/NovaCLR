// Closed ReadOnlySpan<byte> consumers in the trusted CoreLib tables.
// Type parameters on MemoryMarshal.GetReference are method variables, while
// ReadOnlySpan's own field uses the declaring type variable.
bool linked_byte_reference_signature(const Module& module, const Method& method, LinkedSignature& slots) {
    if (method.name != "GetReference" || method.flags != 0x96u || method.impl_flags ||
        method.parameter_count != 1 || method.calling_convention != 0x10 ||
        method.local_count || method.has_sections || !linked_core_module(module) ||
        !top_level(module, owner(module, method), "System.Runtime.InteropServices",
                   "MemoryMarshal", 0x100181u, "Object")) return false;
    Slots sig(module, {method.signature_offset, method.signature_size});
    if (!sig.take({0x10, 1, 1, 0x10, 0x1e, 0, 0x15, 0x11}) ||
        !span_type(module, sig.definition()) || !sig.take({1, 0x1e, 0}) || !sig.end()) return false;
    slots = {{linked_byte_reference, {linked_byte_span}, false}, 0x10, {0x15}};
    return true;
}

bool linked_byte_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    if (!body.module || !body.function.method || !valid_linked_internal(body)) return false;
    const auto& module = *body.module;
    const auto& method = *body.function.method;
    if (ins.op == 0x7b && body.function.signature.result == linked_byte_reference) {
        LinkedSignature expected;
        bool length = false;
        if (!linked_byte_reference_signature(module, method, expected) ||
            !span_field(module, 0, ins, length, true) || length) return false;
        edge.kind = LinkedKind::LoadField;
        edge.field = LinkedField::SpanReference;
        edge.signature = {linked_byte_reference, {linked_byte_span_address}, false};
        return true;
    }
    if (ins.op != 0x7e || ins.operand >> 24 != 4 ||
        (method.name != "GetCategoryCasingTableOffsetNoBoundsChecks" &&
         method.name != "GetNumericGraphemeTableOffsetNoBoundsChecks" &&
         method.name != "GetNumericValueNoBoundsCheck" &&
         !(method.type == "System.Globalization.CharUnicodeInfo" &&
           (method.name == "ToUpper" || method.name == "ToLower")))) return false;
    const auto& t = module.tables;
    const auto row = ins.operand & rid_mask;
    const auto found = module.owners.find(ins.operand);
    if (!row || row > t.count(4) || found == module.owners.end() ||
        !top_level(module, found->second, "System", "BitConverter", 0x100181u, "Object") ||
        t.get(4, row, 0) != 0x36u || t.string(t.get(4, row, 1)) != "IsLittleEndian") return false;
    Slots field(module, t.blob(t.get(4, row, 2)));
    if (!field.take({6, 2}) || !field.end()) return false;
    edge.kind = LinkedKind::LittleEndian;
    edge.signature.result = {Kind::I32};
    return true;
}

namespace {

bool unicode_category(const Module& module, uint32_t category) {
    return top_level(module, category, "System.Globalization", "UnicodeCategory", 0x101u, "Enum") &&
           linked_enum_tag(module, category) == 8;
}

// Check every named parameter, including the two literal bounds passed to
// IsBetween. CLI stack width alone cannot distinguish a Char from this enum.
bool category_predicate(const Module& module, const Method& method, LinkedSignature& slots) {
    const auto& name = method.name;
    const bool range = name == "IsBetween";
    const uint8_t count = range ? 3 : 1;
    if ((!range && name != "CheckLetter" && name != "CheckLetterOrDigit" && name != "CheckNumber" &&
         name != "CheckPunctuation" && name != "CheckSeparator" && name != "CheckSymbol") ||
        method.flags != (range ? 0x91u : 0x93u) || method.impl_flags || method.has_sections ||
        method.calling_convention || method.parameter_count != count || method.local_count ||
        method.local_signature || !linked_core_module(module) ||
        !top_level(module, owner(module, method), "System", "Char", 0x102109u, "ValueType")) return false;
    Slots sig(module, {method.signature_offset, method.signature_size});
    if (!sig.take({0, count, 2, 0x11})) return false;
    const auto category = sig.definition();
    if (!unicode_category(module, category)) return false;
    for (uint8_t i = 1; i < count; ++i) {
        if (!sig.take({0x11}) || sig.definition() != category) return false;
    }
    if (!sig.end()) return false;
    slots = {{{Kind::I32}, std::vector<Type>(count, Type{Kind::I32}), false}, 2,
             std::vector<uint8_t>(count, 0x11)};
    return true;
}

// The MethodDef must name CoreLib's UnicodeCategory with its Int32 value__.
// Keep the enum return tag even when the value is on the I4 evaluation stack.
bool category_result(const Module& module, const Method& method, LinkedSignature& slots,
                     std::vector<Type>* locals) {
    const bool leaf = method.name == "GetUnicodeCategoryNoBoundsChecks";
    const bool info = method.type == "System.Globalization.CharUnicodeInfo";
    const bool indexed = method.parameter_count == 2;
    if ((!leaf && method.name != "GetUnicodeCategory") || (leaf && (!info || indexed)) ||
        method.flags != (leaf ? 0x91u : 0x96u) || method.impl_flags || method.has_sections || !method.il_size ||
        method.calling_convention || (!indexed && method.parameter_count != 1) ||
        method.local_count != (leaf ? 1u : 0u) || (!leaf && method.local_signature) ||
        !linked_core_module(module)) return false;
    const auto type = owner(module, method);
    if (info ? !top_level(module, type, "System.Globalization", "CharUnicodeInfo", 0x100181u, "Object")
             : !top_level(module, type, "System", "Char", 0x102109u, "ValueType")) return false;
    Slots sig(module, {method.signature_offset, method.signature_size});
    if (!sig.take({0, static_cast<uint8_t>(method.parameter_count), 0x11}) ||
        !unicode_category(module, sig.definition())) return false;
    if (indexed) {
        if (!sig.take({0x0e, 8}) || !sig.end()) return false;
        slots = {{{Kind::I32}, {{Kind::String}, {Kind::I32}}, false}, 0x11, {0x0e, 8}};
        return true;
    }
    uint8_t tag = leaf ? 9 : 3;
    if (!leaf && info && sig.take({8})) tag = 8;
    else if (!sig.take({tag})) return false;
    if (!sig.end()) return false;
    if (leaf) {
        const auto& t = module.tables;
        const auto row = method.local_signature & rid_mask;
        if (method.local_signature >> 24 != 17 || !row || row > t.count(17)) return false;
        Slots local(module, t.blob(t.get(17, row, 0)));
        if (!local.take({7, 1, 0x19}) || !local.end()) return false;
        if (locals) *locals = {{sizeof(void*) == 4 ? Kind::I32 : Kind::I64}};
    }
    slots = {{{Kind::I32}, {{Kind::I32}}, false}, 0x11, {tag}};
    return true;
}

// These two internal overloads pass a VM string handle through the original
// surrogate decoder. Its result is an Int32 code point, not a UnicodeCategory.
bool indexed_category_reader(const Module& module, const Method& method, LinkedSignature& slots,
                             std::vector<Type>* locals) {
    const bool decode = method.name == "GetCodePointFromString";
    if ((!decode && method.name != "GetUnicodeCategoryInternal") || method.parameter_count != 2 ||
        method.calling_convention || method.has_sections || !method.il_size || method.impl_flags ||
        method.flags != (decode ? 0x91u : 0x93u) || !linked_core_module(module) ||
        !top_level(module, owner(module, method), "System.Globalization", "CharUnicodeInfo",
                   0x100181u, "Object")) return false;
    Slots sig(module, {method.signature_offset, method.signature_size});
    if (decode) {
        if (!sig.take({0, 2, 8, 0x0e, 8}) || !sig.end() || method.local_count != 3 ||
            method.local_signature >> 24 != 17) return false;
        const auto& t = module.tables;
        const auto row = method.local_signature & rid_mask;
        if (!row || row > t.count(17)) return false;
        Slots local(module, t.blob(t.get(17, row, 0)));
        if (!local.take({7, 3, 8, 8, 8}) || !local.end()) return false;
        if (locals) *locals = {{Kind::I32}, {Kind::I32}, {Kind::I32}};
    } else {
        if (method.local_count || !sig.take({0, 2, 0x11}) || !unicode_category(module, sig.definition()) ||
            !sig.take({0x0e, 8}) || !sig.end()) return false;
    }
    slots = {{{Kind::I32}, {{Kind::String}, {Kind::I32}}, false},
             static_cast<uint8_t>(decode ? 8 : 0x11), {0x0e, 8}};
    return true;
}

// Public wrappers have no locals. The internal numeric reader forwards a
// string and an index to the same surrogate decoder as the category readers.
bool numeric_reader(const Module& module, const Method& method, LinkedSignature& slots) {
    // Rune passes a validated scalar to CoreLib's assembly-visible Int32
    // overload. Keep it separate from the public Char overload.
    if (method.name == "GetNumericValue" && method.flags == 0x93u && method.parameter_count == 1) {
        if (method.impl_flags || method.calling_convention || method.has_sections || !method.il_size ||
            method.local_count || method.local_signature || !linked_core_module(module) ||
            !top_level(module, owner(module, method), "System.Globalization",
                       "CharUnicodeInfo", 0x100181u, "Object")) return false;
        Slots sig(module, {method.signature_offset, method.signature_size});
        if (!sig.take({0, 1, 0x0d, 8}) || !sig.end()) return false;
        slots = {{{Kind::F64}, {{Kind::I32}}, false}, 0x0d, {8}};
        return true;
    }
    const bool internal = method.name == "GetNumericValueInternal";
    const uint8_t tag = internal ? 0x0d : linked_char_numeric_tag(method.type, method.name);
    const bool indexed = method.parameter_count == 2;
    if (!tag || (internal && !indexed) || (!indexed && method.parameter_count != 1) ||
        method.flags != (internal ? 0x93u : 0x96u) || method.impl_flags != (internal ? 0x100u : 0u) ||
        method.calling_convention || method.has_sections || method.local_count || method.local_signature ||
        !method.il_size || !linked_core_module(module)) return false;
    const auto type = owner(module, method);
    if (internal || method.type == "System.Globalization.CharUnicodeInfo") {
        if (!top_level(module, type, "System.Globalization", "CharUnicodeInfo", 0x100181u, "Object")) return false;
    } else if (!top_level(module, type, "System", "Char", 0x102109u, "ValueType")) return false;
    Slots sig(module, {method.signature_offset, method.signature_size});
    const Type result{tag == 0x0d ? Kind::F64 : Kind::I32};
    if (indexed) {
        if (!sig.take({0, 2, tag, 0x0e, 8}) || !sig.end()) return false;
        slots = {{result, {{Kind::String}, {Kind::I32}}, false}, tag, {0x0e, 8}};
    } else {
        if (!sig.take({0, 1, tag, 3}) || !sig.end()) return false;
        slots = {{result, {{Kind::I32}}, false}, tag, {3}};
    }
    return true;
}

// The indexed Latin-1 fast paths store the code unit before the borrowed table.
// Keep its CLI Char tag and require an actual ReadOnlySpan<byte> for local 1.
bool indexed_char_table(const Module& module, const Method& method, LinkedSignature& slots,
                        std::vector<Type>* locals) {
    if ((method.name != "IsLetter" && method.name != "IsLower" && method.name != "IsUpper") ||
        method.flags != 0x96u || method.impl_flags || method.calling_convention || method.has_sections ||
        !method.il_size || method.parameter_count != 2 || method.local_count != 2 ||
        method.local_signature >> 24 != 17 || !linked_core_module(module) ||
        !top_level(module, owner(module, method), "System", "Char", 0x102109u, "ValueType")) return false;
    const auto& t = module.tables;
    const auto row = method.local_signature & rid_mask;
    if (!row || row > t.count(17)) return false;
    Slots sig(module, {method.signature_offset, method.signature_size});
    Slots local(module, t.blob(t.get(17, row, 0)));
    if (!sig.take({0, 2, 2, 0x0e, 8}) || !sig.end() || !local.take({7, 2, 3, 0x15, 0x11}) ||
        !span_type(module, local.definition()) || !local.take({1, 5}) || !local.end()) return false;
    if (locals) *locals = {{Kind::I32, 3}, linked_byte_span};
    slots = {{{Kind::I32}, {{Kind::String}, {Kind::I32}}, false}, 2, {0x0e, 8}};
    return true;
}

bool byte_consumer(const Module& module, const Method& method, LinkedSignature& slots,
                   std::vector<Type>* locals = nullptr) {
    if (category_result(module, method, slots, locals) || numeric_reader(module, method, slots)) return true;
    if (method.parameter_count == 2)
        return indexed_category_reader(module, method, slots, locals) || indexed_char_table(module, method, slots, locals);
    if (category_predicate(module, method, slots)) return true;
    if (method.parameter_count != 1 || method.calling_convention || !method.local_count ||
        method.local_signature >> 24 != 17 || method.has_sections || !linked_core_module(module)) return false;
    const auto& t = module.tables;
    const auto row = method.local_signature & rid_mask;
    if (!row || row > t.count(17)) return false;
    Slots sig(module, {method.signature_offset, method.signature_size});
    Slots local(module, t.blob(t.get(17, row, 0)));
    const auto type = owner(module, method);
    // This helper computes its index in CoreLib IL. Only the closed,
    // read-only byte span is projected here, never the table contents.
    if (method.type == "System.Numerics.BitOperations") {
        if (method.name != "Log2SoftwareFallback" || method.flags != 0x91u || method.impl_flags ||
            !top_level(module, type, "System.Numerics", "BitOperations", 0x100181u, "Object") ||
            method.local_count != 1 || !sig.take({0, 1, 8, 9}) || !sig.end() ||
            !local.take({7, 1, 0x15, 0x11}) || !span_type(module, local.definition()) ||
            !local.take({1, 5}) || !local.end()) return false;
        if (locals) *locals = {linked_byte_span};
        slots = {{{Kind::I32}, {{Kind::I32}}, false}, 8, {9}};
        return true;
    }
    // On 32-bit CoreLib the hex check calls FromChar, which indexes the
    // same closed, immutable byte-span representation as the character tables.
    if (top_level(module, type, "System", "HexConverter", 0x100180u, "Object")) {
        if (method.name != "FromChar" || method.flags != 0x96u || method.impl_flags != 0x100u ||
            method.local_count != 1 || !sig.take({0, 1, 8, 8}) || !sig.end() ||
            !local.take({7, 1, 0x15, 0x11}) || !span_type(module, local.definition()) ||
            !local.take({1, 5}) || !local.end()) return false;
        if (locals) *locals = {linked_byte_span};
        slots = {{{Kind::I32}, {{Kind::I32}}, false}, 8, {8}};
        return true;
    }
    if (top_level(module, type, "System", "Char", 0x102109u, "ValueType")) {
        const bool public_method = method.name == "IsUpper" || method.name == "IsLower" ||
                                   method.name == "IsLetter";
        const bool category = method.name == "GetLatin1UnicodeCategory";
        if ((!public_method && !category && method.name != "IsLatin1" && method.name != "IsWhiteSpaceLatin1") ||
            method.flags != (public_method ? 0x96u : 0x91u) || method.impl_flags || method.local_count != 1 ||
            !local.take({7, 1, 0x15, 0x11}) ||
            !span_type(module, local.definition()) || !local.take({1, 5}) || !local.end()) return false;
        if (category) {
            if (!sig.take({0, 1, 0x11}) || !unicode_category(module, sig.definition()) ||
                !sig.take({3}) || !sig.end()) return false;
        } else if (!sig.take({0, 1, 2, 3}) || !sig.end()) return false;
        if (locals) *locals = {linked_byte_span};
        slots = {{{Kind::I32}, {{Kind::I32}}, false}, static_cast<uint8_t>(category ? 0x11 : 2), {3}};
        return true;
    } else if (top_level(module, type, "System.Globalization", "CharUnicodeInfo", 0x100181u, "Object")) {
        constexpr Type native_value{sizeof(void*) == 4 ? Kind::I32 : Kind::I64};
        if (method.name == "ToUpper" || method.name == "ToLower") {
            // The Char helper uses a signed Int16 delta. The scalar helper
            // uses UInt16 and keeps the original plane in its own IL.
            if (method.flags != 0x93u || method.impl_flags != 0x100u || !method.il_size) return false;
            const bool unit = sig.take({0, 1, 3, 3});
            if ((!unit && !sig.take({0, 1, 9, 9})) || !sig.end() ||
                method.local_count != (unit ? 2u : 3u)) return false;
            if (unit) {
                if (!local.take({7, 2, 0x19, 0x10, 6}) || !local.end()) return false;
                if (locals) *locals = {native_value, linked_i2_reference};
            } else {
                if (!local.take({7, 3, 0x19, 0x10, 7, 8}) || !local.end()) return false;
                if (locals) *locals = {native_value, linked_u2_reference, {Kind::I32}};
            }
            const uint8_t tag = unit ? 3 : 9;
            slots = {{{Kind::I32}, {{Kind::I32}}, false}, tag, {tag}};
            return true;
        }
        const bool numeric_table = method.name == "GetNumericGraphemeTableOffsetNoBoundsChecks";
        if (numeric_table || method.name == "GetCategoryCasingTableOffsetNoBoundsChecks") {
            if (method.flags != 0x91u || method.impl_flags != (numeric_table ? 0u : 0x100u) ||
                method.local_count != 2 ||
                !sig.take({0, 1, 0x19, 9}) || !sig.end() || !local.take({7, 2, 9, 0x10, 5}) ||
                !local.end()) return false;
            if (locals) *locals = {{Kind::I32, 9}, linked_byte_reference};
            slots = {{native_value, {{Kind::I32}}, false}, 0x19, {9}};
            return true;
        }
        if (method.name == "GetNumericValueNoBoundsCheck") {
            if (method.flags != 0x91u || method.impl_flags || method.local_count != 2 ||
                !sig.take({0, 1, 0x0d, 9}) || !sig.end() || !local.take({7, 2, 0x19, 0x10, 5}) ||
                !local.end()) return false;
            if (locals) *locals = {native_value, linked_byte_reference};
            slots = {{{Kind::F64}, {{Kind::I32}}, false}, 0x0d, {9}};
            return true;
        }
        if (method.name == "GetDigitValueInternalNoBoundsCheck" ||
            method.name == "GetDecimalDigitValueInternalNoBoundsCheck") {
            if (method.flags != 0x91u || method.impl_flags || method.local_count != 1 ||
                !sig.take({0, 1, 8, 9}) || !sig.end() || !local.take({7, 1, 0x19}) || !local.end()) return false;
            if (locals) *locals = {native_value};
            slots = {{{Kind::I32}, {{Kind::I32}}, false}, 8, {9}};
            return true;
        }
        if (method.name != "GetIsWhiteSpace" || method.flags != 0x93u || method.impl_flags ||
            method.local_count != 1 || !sig.take({0, 1, 2, 3}) || !sig.end() ||
            !local.take({7, 1, 0x19}) || !local.end()) return false;
        if (locals) *locals = {native_value};
    } else return false;
    slots = {{{Kind::I32}, {{Kind::I32}}, false}, 2, {3}};
    return true;
}

}  // namespace
