#ifndef NOVACLR_VM_TYPED_BIG_INTEGER_BIND_H
#define NOVACLR_VM_TYPED_BIG_INTEGER_BIND_H

#include "vm/typed/bind_extension.h"
#include <iterator>

namespace novaclr::vm::typed::big_integer {

inline constexpr Type value_type{Kind::BigValue};
inline constexpr Type address_type{Kind::BigAddress};
inline bool identity(const Module& module, uint32_t rid) {
    return assembly_type_ref(module, rid, "BigInteger", "System.Numerics",
                             "System.Runtime.Numerics, Version=10.0.0.0, Culture=neutral, "
                             "PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
}

inline bool value_signature(Shape& s) {
    uint32_t token = 0;
    return s.take({0x11}) && s.type_ref(token) && identity(s.module(), token & 0xffffffu);
}

inline constexpr uint32_t pair_tag = 0x105;
inline bool pair_signature(Shape& s) {
    return s.take({0x15, 0x11}) && s.runtime("ValueTuple`2") && s.take({2}) &&
           value_signature(s) && value_signature(s);
}

enum class Op {
    Construct, From, To, Zero, One, MinusOne, Sign, IsOne, IsZero, IsEven, IsOdd, IsNegative, IsPositive, IsPow2,
    Compare, Equal, NotEqual, Greater, Less, GreaterEqual, LessEqual, Hash,
    Plus, Negate, Abs, Inc, Dec, Max, Min, MaxMagnitude, MinMagnitude, Clamp, CopySign, Add, Sub, Mul,
    Div, Rem, DivRem, Pow, Gcd, ModPow, Log, Log10, Log2,
    And, Or, Xor, Not, ShiftLeft, ShiftRight, LogicalRight, RotateLeft, RotateRight,
    Leading, Trailing, PopCount, BitLength, ByteCount, Bytes, Write, Parse, TryParse, Format, TryFormat
};

// One character per original CLI type. Keep signedness and width even
// when the evaluation stack projects multiple types to I32 or I64.
struct Member {
    std::string_view name;
    Op op;
    bool instance;
    char result;
    std::string_view args;
};

inline constexpr Member members[] = {
    {".ctor", Op::Construct, true, 'v', "i"},
    {".ctor", Op::Construct, true, 'v', "u"},
    {".ctor", Op::Construct, true, 'v', "l"},
    {".ctor", Op::Construct, true, 'v', "q"},
    {".ctor", Op::Construct, true, 'v', "f"},
    {".ctor", Op::Construct, true, 'v', "d"},
    {".ctor", Op::Construct, true, 'v', "m"},
    {".ctor", Op::Construct, true, 'v', "a"},
    {".ctor", Op::Construct, true, 'v', "rbb"},
    {"get_One", Op::One, false, 'B', ""},
    {"get_Zero", Op::Zero, false, 'B', ""},
    {"get_MinusOne", Op::MinusOne, false, 'B', ""},
    {"get_IsEven", Op::IsEven, true, 'b', ""},
    {"get_IsOne", Op::IsOne, true, 'b', ""},
    {"get_IsZero", Op::IsZero, true, 'b', ""},
    {"get_IsPowerOfTwo", Op::IsPow2, true, 'b', ""},
    {"get_Sign", Op::Sign, true, 'i', ""},
    {"IsEvenInteger", Op::IsEven, false, 'b', "B"},
    {"IsOddInteger", Op::IsOdd, false, 'b', "B"},
    {"IsNegative", Op::IsNegative, false, 'b', "B"},
    {"IsPositive", Op::IsPositive, false, 'b', "B"},
    {"IsPow2", Op::IsPow2, false, 'b', "B"},
    {"GetHashCode", Op::Hash, true, 'i', ""},
    {"Compare", Op::Compare, false, 'i', "BB"},
    {"CompareTo", Op::Compare, true, 'i', "o"},
    {"Equals", Op::Equal, true, 'b', "o"},
    {"CompareTo", Op::Compare, true, 'i', "B"},
    {"CompareTo", Op::Compare, true, 'i', "l"},
    {"CompareTo", Op::Compare, true, 'i', "q"},
    {"Equals", Op::Equal, true, 'b', "B"},
    {"Equals", Op::Equal, true, 'b', "l"},
    {"Equals", Op::Equal, true, 'b', "q"},
    {"op_UnaryPlus", Op::Plus, false, 'B', "B"},
    {"op_UnaryNegation", Op::Negate, false, 'B', "B"},
    {"Negate", Op::Negate, false, 'B', "B"},
    {"Abs", Op::Abs, false, 'B', "B"},
    {"op_Increment", Op::Inc, false, 'B', "B"},
    {"op_Decrement", Op::Dec, false, 'B', "B"},
    {"Add", Op::Add, false, 'B', "BB"},
    {"op_Addition", Op::Add, false, 'B', "BB"},
    {"Subtract", Op::Sub, false, 'B', "BB"},
    {"op_Subtraction", Op::Sub, false, 'B', "BB"},
    {"Multiply", Op::Mul, false, 'B', "BB"},
    {"op_Multiply", Op::Mul, false, 'B', "BB"},
    {"Divide", Op::Div, false, 'B', "BB"},
    {"op_Division", Op::Div, false, 'B', "BB"},
    {"Remainder", Op::Rem, false, 'B', "BB"},
    {"op_Modulus", Op::Rem, false, 'B', "BB"},
    {"DivRem", Op::DivRem, false, 'P', "BB"},
    {"DivRem", Op::DivRem, false, 'B', "BB&"},
    {"Pow", Op::Pow, false, 'B', "Bi"},
    {"GreatestCommonDivisor", Op::Gcd, false, 'B', "BB"},
    {"ModPow", Op::ModPow, false, 'B', "BBB"},
    {"Max", Op::Max, false, 'B', "BB"},
    {"Min", Op::Min, false, 'B', "BB"},
    {"MaxMagnitude", Op::MaxMagnitude, false, 'B', "BB"},
    {"MinMagnitude", Op::MinMagnitude, false, 'B', "BB"},
    {"Clamp", Op::Clamp, false, 'B', "BBB"},
    {"CopySign", Op::CopySign, false, 'B', "BB"},
    {"op_LeftShift", Op::ShiftLeft, false, 'B', "Bi"},
    {"op_RightShift", Op::ShiftRight, false, 'B', "Bi"},
    {"op_UnsignedRightShift", Op::LogicalRight, false, 'B', "Bi"},
    {"RotateLeft", Op::RotateLeft, false, 'B', "Bi"},
    {"RotateRight", Op::RotateRight, false, 'B', "Bi"},
    {"op_BitwiseAnd", Op::And, false, 'B', "BB"},
    {"op_BitwiseOr", Op::Or, false, 'B', "BB"},
    {"op_ExclusiveOr", Op::Xor, false, 'B', "BB"},
    {"op_OnesComplement", Op::Not, false, 'B', "B"},
    {"Log", Op::Log, false, 'd', "B"},
    {"Log", Op::Log, false, 'd', "Bd"},
    {"Log10", Op::Log10, false, 'd', "B"},
    {"Log2", Op::Log2, false, 'B', "B"},
    {"GetBitLength", Op::BitLength, true, 'l', ""},
    {"LeadingZeroCount", Op::Leading, false, 'B', "B"},
    {"TrailingZeroCount", Op::Trailing, false, 'B', "B"},
    {"PopCount", Op::PopCount, false, 'B', "B"},
    {"GetByteCount", Op::ByteCount, true, 'i', "b"},
    {"ToByteArray", Op::Bytes, true, 'a', ""},
    {"ToByteArray", Op::Bytes, true, 'a', "bb"},
    {"TryWriteBytes", Op::Write, true, 'b', "w!bb"},
    {"ToString", Op::Format, true, 's', ""},
    {"ToString", Op::Format, true, 's', "s"},
    {"ToString", Op::Format, true, 's', "p"},
    {"ToString", Op::Format, true, 's', "sp"},
    {"TryFormat", Op::TryFormat, true, 'b', "W!Rp"},
    {"Parse", Op::Parse, false, 'B', "s"},
    {"Parse", Op::Parse, false, 'B', "sp"},
    {"Parse", Op::Parse, false, 'B', "sN"},
    {"Parse", Op::Parse, false, 'B', "sNp"},
    {"Parse", Op::Parse, false, 'B', "Rp"},
    {"Parse", Op::Parse, false, 'B', "RNp"},
    {"TryParse", Op::TryParse, false, 'b', "s&"},
    {"TryParse", Op::TryParse, false, 'b', "sp&"},
    {"TryParse", Op::TryParse, false, 'b', "sNp&"},
    {"TryParse", Op::TryParse, false, 'b', "R&"},
    {"TryParse", Op::TryParse, false, 'b', "Rp&"},
    {"TryParse", Op::TryParse, false, 'b', "RNp&"},
    {"op_Equality", Op::Equal, false, 'b', "BB"},
    {"op_Equality", Op::Equal, false, 'b', "Bl"},
    {"op_Equality", Op::Equal, false, 'b', "Bq"},
    {"op_Equality", Op::Equal, false, 'b', "lB"},
    {"op_Equality", Op::Equal, false, 'b', "qB"},
    {"op_Inequality", Op::NotEqual, false, 'b', "BB"},
    {"op_Inequality", Op::NotEqual, false, 'b', "Bl"},
    {"op_Inequality", Op::NotEqual, false, 'b', "Bq"},
    {"op_Inequality", Op::NotEqual, false, 'b', "lB"},
    {"op_Inequality", Op::NotEqual, false, 'b', "qB"},
    {"op_GreaterThan", Op::Greater, false, 'b', "BB"},
    {"op_GreaterThan", Op::Greater, false, 'b', "Bl"},
    {"op_GreaterThan", Op::Greater, false, 'b', "Bq"},
    {"op_GreaterThan", Op::Greater, false, 'b', "lB"},
    {"op_GreaterThan", Op::Greater, false, 'b', "qB"},
    {"op_LessThan", Op::Less, false, 'b', "BB"},
    {"op_LessThan", Op::Less, false, 'b', "Bl"},
    {"op_LessThan", Op::Less, false, 'b', "Bq"},
    {"op_LessThan", Op::Less, false, 'b', "lB"},
    {"op_LessThan", Op::Less, false, 'b', "qB"},
    {"op_GreaterThanOrEqual", Op::GreaterEqual, false, 'b', "BB"},
    {"op_GreaterThanOrEqual", Op::GreaterEqual, false, 'b', "Bl"},
    {"op_GreaterThanOrEqual", Op::GreaterEqual, false, 'b', "Bq"},
    {"op_GreaterThanOrEqual", Op::GreaterEqual, false, 'b', "lB"},
    {"op_GreaterThanOrEqual", Op::GreaterEqual, false, 'b', "qB"},
    {"op_LessThanOrEqual", Op::LessEqual, false, 'b', "BB"},
    {"op_LessThanOrEqual", Op::LessEqual, false, 'b', "Bl"},
    {"op_LessThanOrEqual", Op::LessEqual, false, 'b', "Bq"},
    {"op_LessThanOrEqual", Op::LessEqual, false, 'b', "lB"},
    {"op_LessThanOrEqual", Op::LessEqual, false, 'b', "qB"},
    {"op_Implicit", Op::From, false, 'B', "c"},
    {"op_Explicit", Op::To, false, 'c', "B"},
    {"op_Implicit", Op::From, false, 'B', "x"},
    {"op_Explicit", Op::To, false, 'x', "B"},
    {"op_Implicit", Op::From, false, 'B', "y"},
    {"op_Explicit", Op::To, false, 'y', "B"},
    {"op_Implicit", Op::From, false, 'B', "h"},
    {"op_Explicit", Op::To, false, 'h', "B"},
    {"op_Implicit", Op::From, false, 'B', "H"},
    {"op_Explicit", Op::To, false, 'H', "B"},
    {"op_Implicit", Op::From, false, 'B', "i"},
    {"op_Explicit", Op::To, false, 'i', "B"},
    {"op_Implicit", Op::From, false, 'B', "l"},
    {"op_Explicit", Op::To, false, 'l', "B"},
    {"op_Implicit", Op::From, false, 'B', "q"},
    {"op_Explicit", Op::To, false, 'q', "B"},
    {"op_Implicit", Op::From, false, 'B', "u"},
    {"op_Explicit", Op::To, false, 'u', "B"},
    {"op_Implicit", Op::From, false, 'B', "n"},
    {"op_Explicit", Op::To, false, 'n', "B"},
    {"op_Implicit", Op::From, false, 'B', "U"},
    {"op_Explicit", Op::To, false, 'U', "B"},
    {"op_Implicit", Op::From, false, 'B', "t"},
    {"op_Explicit", Op::To, false, 't', "B"},
    {"op_Implicit", Op::From, false, 'B', "T"},
    {"op_Explicit", Op::To, false, 'T', "B"},
    {"op_Explicit", Op::From, false, 'B', "f"},
    {"op_Explicit", Op::To, false, 'f', "B"},
    {"op_Explicit", Op::From, false, 'B', "C"},
    {"op_Explicit", Op::From, false, 'B', "d"},
    {"op_Explicit", Op::To, false, 'd', "B"},
    {"op_Explicit", Op::From, false, 'B', "m"},
    {"op_Explicit", Op::To, false, 'm', "B"},
    {"op_Explicit", Op::From, false, 'B', "e"},
    {"op_Explicit", Op::To, false, 'e', "B"},
};

inline bool constructor(const Call& c) {
    return c.id < std::size(members) && members[c.id].op == Op::Construct;
}

inline constexpr std::string_view primitive_codes = "-vbcxyhHiulqfds";
inline uint8_t primitive_tag(char code) {
    if (code == 'n') return 0x18;
    if (code == 'U') return 0x19;
    const auto at = primitive_codes.find(code);
    return at == std::string_view::npos ? 0 : static_cast<uint8_t>(at);
}

inline Type stack(char code) {
    switch (code) {
    case 'P': return {Kind::NativePair, pair_tag};
    case 'C': return {Kind::ComplexValue};
    case 'v': return {};
    case 'B': return value_type;
    case '&': return address_type;
    case '!': return {Kind::ByRef};
    case 'n': case 'U': return {sizeof(void*) == 4 ? Kind::I32 : Kind::I64};
    case 'l': case 'q': return {Kind::I64};
    case 'f': return {Kind::F32};
    case 'd': return {Kind::F64};
    case 's': return {Kind::String};
    case 'o': return {Kind::Object};
    case 'p': return {Kind::Null};
    case 't': return {Kind::Int128Bits};
    case 'T': return {Kind::UInt128Bits};
    case 'm': return {Kind::Decimal};
    case 'e': return {Kind::HalfBits};
    case 'a': return {Kind::ByteArray};
    case 'r': return {Kind::ReadOnlyByteSpan};
    case 'R': return {Kind::ReadOnlyCharSpan};
    case 'w': return {Kind::ByteSpan};
    case 'W': return {Kind::CharSpan};
    default: return {Kind::I32};
    }
}

inline bool complex_input(Shape& shape);
inline bool match(Shape& s, char code) {
    switch (code) {
    case 'P': return pair_signature(s);
    case 'C': return complex_input(s);
    case 'B': return value_signature(s);
    case '&': return s.take({0x10}) && value_signature(s);
    case '!': return s.take({0x10, 8});
    case 'a': return s.take({0x1d, 5});
    case 'o': return s.take({0x1c});
    case 'p': return s.take({0x12}) && s.runtime("IFormatProvider");
    case 'N': return s.take({0x11}) && s.runtime("NumberStyles", "System.Globalization");
    case 't': return s.take({0x11}) && s.runtime("Int128");
    case 'T': return s.take({0x11}) && s.runtime("UInt128");
    case 'e': return s.take({0x11}) && s.runtime("Half");
    case 'm': return s.take({0x11}) && s.runtime("Decimal");
    case 'r': case 'w': case 'R': case 'W':
        return s.take({0x15, 0x11}) && s.runtime(code == 'r' || code == 'R' ? "ReadOnlySpan`1" : "Span`1") &&
               s.take({1, static_cast<uint8_t>(code == 'r' || code == 'w' ? 5 : 3)});
    default: return primitive_tag(code) && s.take({primitive_tag(code)});
    }
}

inline bool complex_input(Shape& shape) {
    uint32_t token = 0;
    return shape.take({0x11}) && shape.type_ref(token) &&
           assembly_type_ref(shape.module(), token & 0xffffffu, "Complex", "System.Numerics",
                             "System.Runtime.Numerics, Version=10.0.0.0, Culture=neutral, "
                             "PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
}

inline bool bind(const BindingRequest& req, Call& result) {
    if ((req.parent & 7u) != 1 || !identity(req.module, req.parent >> 3)) return false;
    if (req.instantiated) {
        auto s = req.shape;
        if (req.method_arity != 1 || (req.name != "CreateChecked" && req.name != "CreateSaturating" &&
            req.name != "CreateTruncating") || !s.take({0x10, 1, 1}) || !value_signature(s) ||
            !s.end({0x1e, 0})) return false;
    }
    for (uint32_t i = 0; i < std::size(members); ++i) {
        const auto& spec = members[i];
        if (req.instantiated) {
            if (spec.op != Op::From || !primitive_tag(spec.args.front()) ||
                primitive_tag(spec.args.front()) != req.method_argument_tag) continue;
        } else {
            if (spec.name != req.name) continue;
            auto shape = req.shape;
            if (!shape.take({static_cast<uint8_t>(spec.instance ? 0x20 : 0), static_cast<uint8_t>(spec.args.size())}) ||
                !match(shape, spec.result)) continue;
            bool ok = true;
            for (char code : spec.args) if (!match(shape, code)) { ok = false; break; }
            if (!ok || !shape.end()) continue;
        }
        result = {{stack(spec.result), {}, spec.instance}, spec.instance ? value_type : Type{},
                  req.token, Builtin::BigInteger, i};
        for (char code : spec.args) result.signature.parameters.push_back(stack(code));
        return true;
    }
    return false;
}

inline bool constrained(const Module& m, uint32_t token, uint32_t constraint, Call& result) {
    const auto row = token & 0xffffffu;
    const auto& t = m.tables;
    if (token >> 24 != 10 || !row || row > t.count(10) || constraint >> 24 != 1 ||
        !identity(m, constraint & 0xffffffu)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1 || !runtime_type(m, parent >> 3, "Object")) return false;
    const auto name = t.string(t.get(10, row, 1));
    const Shape shape(m, t.blob(t.get(10, row, 2)));
    if (!((name == "ToString" && shape.end({0x20, 0, 14})) ||
          (name == "GetHashCode" && shape.end({0x20, 0, 8})) ||
          (name == "Equals" && shape.end({0x20, 1, 2, 0x1c})))) return false;
    return bind({m, token, 0, ((constraint & 0xffffffu) << 3) | 1, name, shape, false, false}, result);
}

}  // namespace novaclr::vm::typed::big_integer
#endif

