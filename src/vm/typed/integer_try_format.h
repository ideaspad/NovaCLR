#ifndef NOVACLR_VM_TYPED_INTEGER_TRY_FORMAT_H
#define NOVACLR_VM_TYPED_INTEGER_TRY_FORMAT_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/composite.h"
#include "vm/typed/interpolation_scope.h"
#include "vm/typed/math_scalar.h"
#include "metadata/type_spec.h"

#include <cstdint>
#include <utility>

namespace novaclr::vm::typed::integer_try_format {

// A linked string call needs an explicit marker even for ToString(),
// which has no provider slot. The low bytes keep the existing scalar ID.
inline constexpr uint32_t linked_text = 1u << 24;

inline bool text(const Call& call) { return scalar_member(call) == ScalarMember::Text; }

inline bool candidate(const Call& call) {
    const auto tag = scalar_member_tag(call);
    if ((!text(call) && scalar_member(call) != ScalarMember::Format) || tag < 8 || tag > 11 ||
        call.owner != Type{tag < 10 ? Kind::I32 : Kind::I64} || !call.signature.instance) return false;
    const auto& p = call.signature.parameters;
    const bool provider = !p.empty() && (p.back() == Type{Kind::Null} || p.back() == number_provider);
    if (text(call)) {
        if (call.signature.result != Type{Kind::String}) return false;
        return p.empty() || (p.size() == 1 && (p[0] == Type{Kind::String} || provider)) ||
               (p.size() == 2 && p[0] == Type{Kind::String} && provider);
    }
    return call.signature.result == Type{Kind::I32} && p.size() == 4 && p[0] == Type{Kind::CharSpan} &&
           p[1] == Type{Kind::ByRef} && p[2] == Type{Kind::ReadOnlyCharSpan} && provider;
}

inline uint32_t specialization(const Call& call) {
    return text(call) ? call.id | linked_text : call.id;
}

inline void close(Call& call) {
    call.id = specialization(call);
    auto& p = call.signature.parameters;
    if (!p.empty() && p.back() == Type{Kind::Null}) p.back() = number_provider;
}

inline bool linked(const Call& call) {
    return candidate(call) && (text(call) ? (call.id & linked_text) != 0 :
                                            call.signature.parameters.back() == number_provider);
}

inline bool constrained(const Module& source, uint32_t token, uint32_t constraint,
                        const Function& caller, Call& result, bool allow_text = true) {
    using E = metadata::ElementType;
    if (token >> 24 != 10 || constraint >> 24 != 27 || !caller.method || caller.origin) return false;
    const auto& tables = source.tables;
    const auto row = token & 0xffffffu;
    if (!row || row > tables.count(10)) return false;
    const auto name = tables.string(tables.get(10, row, 1));
    const bool to_string = allow_text && name == "ToString";
    if (!to_string && name != "TryFormat") return false;
    const auto owner = caller.method->token;
    const BindingRequest request{source, token, owner, tables.get(10, row, 0), name,
                                 Shape(source, tables.blob(tables.get(10, row, 2))), false, false};
    Call checked;
    if (to_string && request.runtime_owner("Object")) {
        auto shape = request.shape;
        if (!shape.end({0x20, 0, 14})) return false;
        checked = {{{Kind::String}, {}, true}, {}, token};
    } else {
        const auto op = to_string ? CompositeOp::FormatScalar : CompositeOp::TryFormatChars;
        if (!request.runtime_owner(to_string ? "IFormattable" : "ISpanFormattable") ||
            !bind_composite(request, checked) || checked.id != static_cast<uint32_t>(op)) return false;
        checked.signature.parameters.back() = number_provider;
    }
    const auto scope = interpolation_scope(source, caller);
    const auto variable = metadata::read_type_spec(source.pe, tables, constraint, scope).type;
    if (variable.kind != E::Var && variable.kind != E::MethodVar) return false;
    const auto argument = interpolation_argument(source, caller, variable);
    if (argument.kind < E::I4 || argument.kind > E::U8 || argument.type_token || !argument.children.empty())
        return false;
    const auto tag = static_cast<uint32_t>(argument.kind);
    checked.owner = {tag < 10 ? Kind::I32 : Kind::I64};
    checked.builtin = Builtin::MathScalar;
    const auto member = to_string ? ScalarMember::Text : ScalarMember::Format;
    checked.id = (tag << 16) | (static_cast<uint32_t>(member) << 8) | 0x87u;
    close(checked);
    result = std::move(checked);
    return true;
}

}  // namespace novaclr::vm::typed::integer_try_format

#endif
