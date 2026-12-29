#ifndef NOVACLR_VM_TYPED_GLOBAL_TEXT_H
#define NOVACLR_VM_TYPED_GLOBAL_TEXT_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::global_text {

constexpr Type info{Kind::StringInfo};
constexpr Type iterator{Kind::TextElementEnumerator};
constexpr Type mapping{Kind::IdnMapping};

enum class Op : uint32_t {
    Create, Text, Assign, Count, Substring, Enumerate, MoveNext, Reset, Current, Index,
    Ascii, Unicode, Std3, AllowUnassigned, SetStd3, SetAllowUnassigned
};

inline Type identity(const Module& module, uint32_t row) {
    constexpr auto ns = "System.Globalization";
    if (runtime_type(module, row, "StringInfo", ns)) return info;
    if (runtime_type(module, row, "TextElementEnumerator", ns)) return iterator;
    if (runtime_type(module, row, "IdnMapping", ns)) return mapping;
    return {};
}

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || (request.parent & 7u) != 1) return false;
    const auto owner = identity(request.module, request.parent >> 3);
    if (owner == Type{}) return false;
    constexpr Type text{Kind::String}, integer{Kind::I32};
    const auto name = request.name;
    const auto assign = [&](Op op, Type ret, std::vector<Type> params = {}) {
        const bool instance = op != Op::Enumerate;
        result = {{ret, std::move(params), instance}, instance ? owner : Type{},
                  request.token, Builtin::GlobalText, static_cast<uint32_t>(op)};
        return true;
    };
    const auto& shape = request.shape;
    if (name == ".ctor" && owner != iterator && shape.end({32, 0, 1})) return assign(Op::Create, {});
    if (owner == info) {
        if (name == ".ctor" && shape.end({32, 1, 1, 14})) return assign(Op::Create, {}, {text});
        if (name == "get_String" && shape.end({32, 0, 14})) return assign(Op::Text, text);
        if (name == "set_String" && shape.end({32, 1, 1, 14})) return assign(Op::Assign, {}, {text});
        if (name == "get_LengthInTextElements" && shape.end({32, 0, 8})) return assign(Op::Count, integer);
        if (name == "SubstringByTextElements") {
            if (shape.end({32, 1, 14, 8})) return assign(Op::Substring, text, {integer});
            if (shape.end({32, 2, 14, 8, 8})) return assign(Op::Substring, text, {integer, integer});
        }
        if (name != "GetTextElementEnumerator") return false;
        auto sig = shape;
        const bool start = sig.take({0, 2, 18});
        if (!start && !sig.take({0, 1, 18})) return false;
        if (!sig.runtime("TextElementEnumerator", "System.Globalization")) return false;
        return start ? sig.end({14, 8}) && assign(Op::Enumerate, iterator, {text, integer}) :
                       sig.end({14}) && assign(Op::Enumerate, iterator, {text});
    }
    if (owner == iterator) {
        if (name == "MoveNext" && shape.end({32, 0, 2})) return assign(Op::MoveNext, integer);
        if (name == "Reset" && shape.end({32, 0, 1})) return assign(Op::Reset, {});
        if (name == "get_ElementIndex" && shape.end({32, 0, 8})) return assign(Op::Index, integer);
        // Current is declared as Object, but can only return a String.
        if (name == "get_Current" && shape.end({32, 0, 28})) return assign(Op::Current, text);
        if (name == "GetTextElement" && shape.end({32, 0, 14})) return assign(Op::Current, text);
        return false;
    }
    if (name == "get_UseStd3AsciiRules" && shape.end({32, 0, 2})) return assign(Op::Std3, integer);
    if (name == "get_AllowUnassigned" && shape.end({32, 0, 2})) return assign(Op::AllowUnassigned, integer);
    if (name == "set_UseStd3AsciiRules" && shape.end({32, 1, 1, 2})) return assign(Op::SetStd3, {}, {integer});
    if (name == "set_AllowUnassigned" && shape.end({32, 1, 1, 2})) return assign(Op::SetAllowUnassigned, {}, {integer});
    if (name != "GetAscii" && name != "GetUnicode") return false;
    const auto op = name == "GetAscii" ? Op::Ascii : Op::Unicode;
    if (shape.end({32, 1, 14, 14})) return assign(op, text, {text});
    if (shape.end({32, 2, 14, 14, 8})) return assign(op, text, {text, integer});
    if (shape.end({32, 3, 14, 14, 8, 8})) return assign(op, text, {text, integer, integer});
    return false;
}

}  // namespace novaclr::vm::typed::global_text
#endif
