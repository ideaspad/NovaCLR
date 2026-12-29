// Included at file scope inside the typed VM alongside component_convert.inc.
namespace masked_text {
namespace {

struct Spec {
    std::string_view name;
    Op op;
    char result;
    std::string_view args;
    bool is_static = false;
};

constexpr Spec signatures[] = {
    {".ctor", Op::Create, 'V', "S"}, {".ctor", Op::Create, 'V', "SB"},
    {".ctor", Op::Create, 'V', "SC"}, {".ctor", Op::Create, 'V', "SHB"},
    {".ctor", Op::Create, 'V', "SCB"}, {".ctor", Op::Create, 'V', "SCHB"},
    {".ctor", Op::Create, 'V', "SCBHHB"},
    {"Add", Op::Add, 'B', "H"}, {"Add", Op::Add, 'B', "S"},
    {"Add", Op::Add, 'B', "HPR"}, {"Add", Op::Add, 'B', "SPR"},
    {"Clear", Op::Clear, 'V', ""}, {"Clear", Op::Clear, 'V', "R"},
    {"Clone", Op::Clone, 'O', ""},
    {"FindAssignedEditPositionFrom", Op::AssignedFrom, 'I', "IB"},
    {"FindAssignedEditPositionInRange", Op::AssignedRange, 'I', "IIB"},
    {"FindEditPositionFrom", Op::EditFrom, 'I', "IB"},
    {"FindEditPositionInRange", Op::EditRange, 'I', "IIB"},
    {"FindNonEditPositionFrom", Op::LiteralFrom, 'I', "IB"},
    {"FindNonEditPositionInRange", Op::LiteralRange, 'I', "IIB"},
    {"FindUnassignedEditPositionFrom", Op::FreeFrom, 'I', "IB"},
    {"FindUnassignedEditPositionInRange", Op::FreeRange, 'I', "IIB"},
    {"GetOperationResultFromHint", Op::Result, 'B', "E", true},
    {"InsertAt", Op::Insert, 'B', "HI"}, {"InsertAt", Op::Insert, 'B', "SI"},
    {"InsertAt", Op::Insert, 'B', "HIPR"}, {"InsertAt", Op::Insert, 'B', "SIPR"},
    {"IsAvailablePosition", Op::Available, 'B', "I"}, {"IsEditPosition", Op::Edit, 'B', "I"},
    {"IsValidInputChar", Op::Valid, 'B', "H", true}, {"IsValidMaskChar", Op::Valid, 'B', "H", true},
    {"IsValidPasswordChar", Op::PasswordValid, 'B', "H", true},
    {"Remove", Op::Remove, 'B', ""}, {"Remove", Op::Remove, 'B', "PR"},
    {"RemoveAt", Op::Delete, 'B', "I"}, {"RemoveAt", Op::Delete, 'B', "II"},
    {"RemoveAt", Op::Delete, 'B', "IIPR"},
    {"Replace", Op::Replace, 'B', "HI"}, {"Replace", Op::Replace, 'B', "SI"},
    {"Replace", Op::Replace, 'B', "HIPR"}, {"Replace", Op::Replace, 'B', "SIPR"},
    {"Replace", Op::Replace, 'B', "HIIPR"}, {"Replace", Op::Replace, 'B', "SIIPR"},
    {"Set", Op::Set, 'B', "S"}, {"Set", Op::Set, 'B', "SPR"},
    {"ToDisplayString", Op::Display, 'S', ""}, {"ToString", Op::Text, 'S', ""},
    {"ToString", Op::Text, 'S', "B"}, {"ToString", Op::Text, 'S', "BB"},
    {"ToString", Op::Text, 'S', "II"}, {"ToString", Op::Text, 'S', "BII"},
    {"ToString", Op::Text, 'S', "BBII"}, {"ToString", Op::Text, 'S', "BBBII"},
    {"VerifyChar", Op::VerifyChar, 'B', "HIR"}, {"VerifyEscapeChar", Op::Escape, 'B', "HI"},
    {"VerifyString", Op::Verify, 'B', "S"}, {"VerifyString", Op::Verify, 'B', "SPR"},
    {"get_AllowPromptAsInput", Op::AllowPrompt, 'B', ""}, {"get_AsciiOnly", Op::AsciiOnly, 'B', ""},
    {"get_AssignedEditPositionCount", Op::AssignedCount, 'I', ""},
    {"get_AvailableEditPositionCount", Op::FreeCount, 'I', ""},
    {"get_Culture", Op::Culture, 'C', ""}, {"get_DefaultPasswordChar", Op::DefaultPassword, 'H', "", true},
    {"get_EditPositionCount", Op::EditCount, 'I', ""}, {"get_EditPositions", Op::Positions, 'N', ""},
    {"get_IncludeLiterals", Op::Literals, 'B', ""}, {"set_IncludeLiterals", Op::Literals, 'V', "B"},
    {"get_IncludePrompt", Op::Prompts, 'B', ""}, {"set_IncludePrompt", Op::Prompts, 'V', "B"},
    {"get_InvalidIndex", Op::InvalidIndex, 'I', "", true},
    {"get_IsPassword", Op::IsPassword, 'B', ""}, {"set_IsPassword", Op::IsPassword, 'V', "B"},
    {"get_Item", Op::Item, 'H', "I"}, {"get_LastAssignedPosition", Op::Last, 'I', ""},
    {"get_Length", Op::Length, 'I', ""}, {"get_Mask", Op::Mask, 'S', ""},
    {"get_MaskCompleted", Op::Completed, 'B', ""}, {"get_MaskFull", Op::Full, 'B', ""},
    {"get_PasswordChar", Op::PasswordChar, 'H', ""}, {"set_PasswordChar", Op::PasswordChar, 'V', "H"},
    {"get_PromptChar", Op::PromptChar, 'H', ""}, {"set_PromptChar", Op::PromptChar, 'V', "H"},
    {"get_ResetOnPrompt", Op::ResetPrompt, 'B', ""}, {"set_ResetOnPrompt", Op::ResetPrompt, 'V', "B"},
    {"get_ResetOnSpace", Op::ResetSpace, 'B', ""}, {"set_ResetOnSpace", Op::ResetSpace, 'V', "B"},
    {"get_SkipLiterals", Op::SkipLiterals, 'B', ""}, {"set_SkipLiterals", Op::SkipLiterals, 'V', "B"}
};

bool match(const Module& module, Shape& s, Type& type, char tag) {
    if (tag == 'H') { type = {Kind::I32}; return s.take({3}); }
    if (tag == 'P') { type = {Kind::ByRef}; return s.take({0x10, 8}); }
    if (tag == 'N') {
        type = {Kind::ArrayEnumerator};
        return s.take({0x12}) && s.runtime("IEnumerator", "System.Collections");
    }
    if (tag == 'R' || tag == 'E') {
        uint32_t token;
        type = {tag == 'R' ? Kind::ByRef : Kind::I32};
        return (tag != 'R' || s.take({0x10})) && s.take({0x11}) && s.type_ref(token) &&
            component_convert::named(module, token & 0xffffffu, "MaskedTextResultHint");
    }
    return component_convert::match(module, s, type, tag);
}

}  // namespace

Type reference(const Module& module, uint32_t row) {
    if (component_convert::named(module, row, "MaskedTextProvider")) return {Kind::MaskedText};
    if (component_convert::named(module, row, "MaskedTextResultHint")) return {Kind::I32};
    return {};
}

bool bind(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 1 || request.instantiated || request.method_arity ||
        request.forwarding_exception || request.int_comparer ||
        !component_convert::named(request.module, request.parent >> 3, "MaskedTextProvider")) return false;
    for (const auto& spec : signatures) {
        if (spec.name != request.name) continue;
        auto shape = request.shape;
        Signature sig{{}, {}, !spec.is_static};
        if (!shape.take({static_cast<uint8_t>(spec.is_static ? 0 : 0x20), static_cast<uint8_t>(spec.args.size())}) ||
            !match(request.module, shape, sig.result, spec.result)) continue;
        for (const auto tag : spec.args) {
            Type type;
            if (!match(request.module, shape, type, tag)) break;
            sig.parameters.push_back(type);
        }
        if (!shape.end() || sig.parameters.size() != spec.args.size()) continue;
        result = {std::move(sig), {Kind::MaskedText}, request.token, Builtin::MaskedText,
                  spec.op == Op::Create ? 0u : static_cast<uint32_t>(&spec - signatures)};
        return true;
    }
    return false;
}

#include "masked_values.inc"

}  // namespace masked_text
