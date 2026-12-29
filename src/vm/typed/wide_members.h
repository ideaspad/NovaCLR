#ifndef NOVACLR_VM_TYPED_WIDE_MEMBERS_H
#define NOVACLR_VM_TYPED_WIDE_MEMBERS_H

#include "vm/typed/big_integer_bind.h"

namespace novaclr::vm::typed::wide_members {

inline bool owner(const Module& m, uint32_t row, bool sign) {
    return runtime_type(m, row, sign ? "Int128" : "UInt128");
}

inline bool value_signature(Shape& shape, bool sign) {
    return shape.take({0x11}) && shape.runtime(sign ? "Int128" : "UInt128");
}

inline bool pair_signature(Shape& shape, bool sign) {
    return shape.take({0x15, 0x11}) && shape.runtime("ValueTuple`2") && shape.take({2}) &&
           value_signature(shape, sign) && value_signature(shape, sign);
}

inline Type value(bool sign) { return {sign ? Kind::Int128Bits : Kind::UInt128Bits}; }
inline Type pair(bool sign) { return {Kind::NativePair, sign ? 0x102u : 0x103u}; }
inline Type address(bool sign) { return {Kind::NativeAddress, pair(sign).token}; }

inline bool is_pair(Type type) { return type == pair(true) || type == pair(false); }
inline Type pair_address(Type type) {
    return {Kind::NativeAddress, 0x10000u | type.token};
}

enum class Op { Hash, Compare, Equal, Multiply, Divide, Format, TryFormat, Parse, TryParse };
struct Member {
    std::string_view name;
    Op op;
    bool instance;
    char result;
    std::string_view args;
};

inline constexpr Member members[] = {
    {"GetHashCode", Op::Hash, true, 'i', ""},
    {"CompareTo", Op::Compare, true, 'i', "o"},
    {"Equals", Op::Equal, true, 'b', "o"},
    {"BigMul", Op::Multiply, false, 'Z', "ZZ&"},
    {"DivRem", Op::Divide, false, 'Q', "ZZ"},
    {"ToString", Op::Format, true, 's', ""},
    {"ToString", Op::Format, true, 's', "s"},
    {"ToString", Op::Format, true, 's', "p"},
    {"ToString", Op::Format, true, 's', "sp"},
    {"TryFormat", Op::TryFormat, true, 'b', "W!Rp"},
    {"TryFormat", Op::TryFormat, true, 'b', "w!Rp"},
    {"Parse", Op::Parse, false, 'Z', "s"},
    {"Parse", Op::Parse, false, 'Z', "sp"},
    {"Parse", Op::Parse, false, 'Z', "sN"},
    {"Parse", Op::Parse, false, 'Z', "sNp"},
    {"Parse", Op::Parse, false, 'Z', "Rp"},
    {"Parse", Op::Parse, false, 'Z', "RNp"},
    {"Parse", Op::Parse, false, 'Z', "rp"},
    {"Parse", Op::Parse, false, 'Z', "rNp"},
    {"TryParse", Op::TryParse, false, 'b', "s&"},
    {"TryParse", Op::TryParse, false, 'b', "sp&"},
    {"TryParse", Op::TryParse, false, 'b', "sNp&"},
    {"TryParse", Op::TryParse, false, 'b', "R&"},
    {"TryParse", Op::TryParse, false, 'b', "Rp&"},
    {"TryParse", Op::TryParse, false, 'b', "RNp&"},
    {"TryParse", Op::TryParse, false, 'b', "r&"},
    {"TryParse", Op::TryParse, false, 'b', "rp&"},
    {"TryParse", Op::TryParse, false, 'b', "rNp&"}
};

inline bool match(Shape& shape, char code, bool sign) {
    if (code == 'Z') return value_signature(shape, sign);
    if (code == '&') return shape.take({0x10}) && value_signature(shape, sign);
    if (code == 'Q') return pair_signature(shape, sign);
    return big_integer::match(shape, code);
}

inline Type stack(char code, bool sign) {
    if (code == 'Z') return value(sign);
    if (code == '&') return address(sign);
    if (code == 'Q') return pair(sign);
    return big_integer::stack(code);
}

inline bool bind(const BindingRequest& req, Call& result) {
    if (req.instantiated || (req.parent & 7u) != 1) return false;
    const bool sign = owner(req.module, req.parent >> 3, true);
    if (!sign && !owner(req.module, req.parent >> 3, false)) return false;
    for (uint32_t i = 0; i < std::size(members); ++i) {
        const auto& spec = members[i];
        if (req.name != spec.name) continue;
        auto s = req.shape;
        if (!s.take({static_cast<uint8_t>(spec.instance ? 0x20 : 0), static_cast<uint8_t>(spec.args.size())}) ||
            !match(s, spec.result, sign)) continue;
        bool ok = true;
        for (auto code : spec.args) if (!match(s, code, sign)) { ok = false; break; }
        if (!ok || !s.end()) continue;
        result = {{stack(spec.result, sign), {}, spec.instance}, spec.instance ? value(sign) : Type{},
                  req.token, Builtin::WideMember, (sign ? 0x100u : 0u) | i};
        for (auto code : spec.args) result.signature.parameters.push_back(stack(code, sign));
        return true;
    }
    return false;
}

inline bool constrained(const Module& m, uint32_t token, uint32_t constraint, Call& result) {
    const auto& t = m.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10) || constraint >> 24 != 1 ||
        !(owner(m, constraint & 0xffffffu, true) || owner(m, constraint & 0xffffffu, false))) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1 || !runtime_type(m, parent >> 3, "Object")) return false;
    const auto name = t.string(t.get(10, row, 1));
    const Shape shape(m, t.blob(t.get(10, row, 2)));
    if (!((name == "ToString" && shape.end({0x20, 0, 14})) ||
          (name == "GetHashCode" && shape.end({0x20, 0, 8})) ||
          (name == "Equals" && shape.end({0x20, 1, 2, 0x1c})))) return false;
    return bind({m, token, 0, ((constraint & 0xffffffu) << 3) | 1, name, shape, false, false}, result);
}

}  // namespace novaclr::vm::typed::wide_members
#endif

