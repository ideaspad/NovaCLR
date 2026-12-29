#ifndef NOVACLR_VM_TYPED_SQL_SCALAR_H
#define NOVACLR_VM_TYPED_SQL_SCALAR_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"

namespace novaclr::vm::typed::sql {

// Core operations on non-null SQL scalar payloads. The nullable layer admits
// only these identities and handles SQL three-valued logic before dispatch.
enum Code : uint32_t { Boolean = 2, Byte = 5, Short = 6, Int = 8, Long = 10, Single = 12, Double = 13 };
struct Scalar { Code code; std::string_view name; };
inline constexpr Scalar scalars[] = {
    {Boolean, "SqlBoolean"}, {Byte, "SqlByte"}, {Short, "SqlInt16"},
    {Int, "SqlInt32"}, {Long, "SqlInt64"}, {Single, "SqlSingle"}, {Double, "SqlDouble"}
};
enum class Op : uint32_t {
    From, To, Convert, False, True, Not, Negate, And, Or, Xor,
    Equal, Unequal, Less, Greater, LessEqual, GreaterEqual, Add, Sub, Mul, Div, Rem
};
struct Function {
    std::string_view name;
    Op op;
    bool logic;
    bool integral;
};
inline constexpr Function functions[] = {
    {"op_Equality", Op::Equal, true, true}, {"Equals", Op::Equal, true, true},
    {"op_Inequality", Op::Unequal, true, true}, {"NotEquals", Op::Unequal, true, true},
    {"op_LessThan", Op::Less, true, true}, {"LessThan", Op::Less, true, true},
    {"op_GreaterThan", Op::Greater, true, true}, {"GreaterThan", Op::Greater, true, true},
    {"op_LessThanOrEqual", Op::LessEqual, true, true},
    {"op_GreaterThanOrEqual", Op::GreaterEqual, true, true},
    {"LessThanOrEquals", Op::LessEqual, true, false},
    {"GreaterThanOrEquals", Op::GreaterEqual, true, false},
    {"LessThanOrEqual", Op::LessEqual, false, true},
    {"GreaterThanOrEqual", Op::GreaterEqual, false, true},
    {"op_False", Op::False, true, false}, {"op_True", Op::True, true, false},
    {"op_LogicalNot", Op::Not, true, false}, {"op_OnesComplement", Op::Not, true, true},
    {"OnesComplement", Op::Not, true, true}, {"op_UnaryNegation", Op::Negate, false, true},
    {"op_BitwiseAnd", Op::And, true, true}, {"op_BitwiseOr", Op::Or, true, true},
    {"op_ExclusiveOr", Op::Xor, true, true}, {"Xor", Op::Xor, true, true},
    {"And", Op::And, true, false}, {"Or", Op::Or, true, false},
    {"BitwiseAnd", Op::And, false, true}, {"BitwiseOr", Op::Or, false, true},
    {"op_Addition", Op::Add, false, true}, {"Add", Op::Add, false, true},
    {"op_Subtraction", Op::Sub, false, true}, {"Subtract", Op::Sub, false, true},
    {"op_Multiply", Op::Mul, false, true}, {"Multiply", Op::Mul, false, true},
    {"op_Division", Op::Div, false, true}, {"Divide", Op::Div, false, true},
    {"op_Modulus", Op::Rem, false, true}, {"Mod", Op::Rem, false, true},
    {"Modulus", Op::Rem, false, true}
};

inline bool reference(const Module& module, uint32_t row, Scalar scalar) {
    return assembly_type_ref(module, row, scalar.name, "System.Data.SqlTypes",
        "System.Data.Common, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
}
inline bool match(Shape& shape, Type type) {
    if (type.kind != Kind::SqlScalar) return shape.take({static_cast<uint8_t>(type.token)});
    uint32_t token = 0;
    if (!shape.take({0x11}) || !shape.type_ref(token)) return false;
    for (const auto s : scalars) {
        if (s.code == type.token) return reference(shape.module(), token & 0xffffff, s);
    }
    return false;
}
inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || request.int_comparer ||
        request.forwarding_exception || (request.parent & 7u) != 1) return false;
    for (const auto s : scalars) {
        if (!reference(request.module, request.parent >> 3, s)) continue;
        const Type owner{Kind::SqlScalar, s.code};
        const Type native{s.code == Single ? Kind::F32 : s.code == Double ? Kind::F64 :
                          s.code == Long ? Kind::I64 : Kind::I32, s.code};
        const auto accept = [&](Op op, Type out, Type in, bool binary = false) {
            auto shape = request.shape;
            if (!shape.take({0, static_cast<uint8_t>(binary ? 2 : 1)}) || !match(shape, out) ||
                !match(shape, in) || (binary && !match(shape, in)) || !shape.end()) return false;
            if (out.kind != Kind::SqlScalar) out.token = 0;
            if (in.kind != Kind::SqlScalar) in.token = 0;
            Signature sig{out, {in}, false};
            if (binary) sig.parameters.push_back(in);
            result = {std::move(sig), {}, request.token, Builtin::SqlScalar, static_cast<uint32_t>(op)};
            return true;
        };
        if (request.name == "op_Implicit" && accept(Op::From, owner, native)) return true;
        if (request.name == "op_Explicit" && accept(Op::To, native, owner)) return true;
        for (const auto source : scalars) {
            if (source.code == s.code) continue;
            const bool widen = source.code != Boolean && source.code < s.code;
            if (request.name == (widen ? "op_Implicit" : "op_Explicit") &&
                accept(Op::Convert, owner, {Kind::SqlScalar, source.code})) return true;
        }
        for (const auto& f : functions) {
            if (request.name != f.name || !(s.code == Boolean ? f.logic : f.integral) ||
                (s.code == Byte && f.op == Op::Negate)) continue;
            if (s.code >= Single && f.op != Op::Negate && (f.op < Op::Equal || f.op == Op::Rem)) continue;
            const bool comparison = f.op >= Op::Equal && f.op <= Op::GreaterEqual;
            const Type out = comparison ? Type{Kind::SqlScalar, Boolean} : f.op <= Op::True ? native : owner;
            return accept(f.op, out, owner, f.op >= Op::And);
        }
    }
    return false;
}

// Signed SQL payloads are sign-extended through all 64 bits. Unsigned
// arithmetic avoids undefined signed overflow, including -MinValue.
inline uint64_t normalize(uint32_t code, uint64_t x) {
    if (code == Boolean) return x != 0;
    if (code == Byte) return x & 255u;
    if (code == Long) return x;
    const uint64_t sign = code == Short ? 0x8000u : 0x80000000u;
    return ((x & (2 * sign - 1)) ^ sign) - sign;
}
inline uint64_t checked(uint32_t code, uint64_t x) {
    const auto value = normalize(code, x);
    if (code != Boolean && value != x) throw StorageError{6, "System.OverflowException"};
    return value;
}
inline Number finite_result(Number value) {
    const auto exponent = value.kind == Kind::F32 ? 0x7f800000ULL : 0x7ff0000000000000ULL;
    if ((value.bits & exponent) == exponent) throw StorageError{6, "System.OverflowException"};
    return {Kind::SqlScalar, value.bits};
}

// SQL rejects NaNs and infinities on entry. Fold the two zero encodings
// together for comparison only, preserving their sign in arithmetic.
inline uint64_t order(Number value) {
    const uint64_t sign = value.kind == Kind::F32 ? 0x80000000ULL : 0x8000000000000000ULL;
    return value.bits & sign ? sign - (value.bits ^ sign) : sign + value.bits;
}

inline Number to_integer(uint32_t code, Number input) {
    const uint64_t key = order(input);
    if (code == Boolean) return {Kind::SqlScalar, key != order({input.kind, 0})};
    // SqlTypes checks the range in the floating input's precision *before*
    // truncating, so, for example, 255.5 cannot convert to SqlByte.
    const int64_t low = code == Byte ? 0 : code == Short ? INT16_MIN : code == Int ? INT32_MIN : INT64_MIN;
    const int64_t high = code == Byte ? 255 : code == Short ? INT16_MAX : code == Int ? INT32_MAX : INT64_MAX;
    const auto bound = [&](int64_t limit) {
        return order(numeric_unary(input.kind == Kind::F32 ? 0x6b : 0x6c,
                                   {Kind::I64, static_cast<uint64_t>(limit)}));
    };
    if (key < bound(low) || key > bound(high)) throw StorageError{6, "System.OverflowException"};
    return {Kind::SqlScalar, normalize(code, numeric_unary(code == Long ? 0x6a : 0x69, input).bits)};
}

inline Number floating(Op op, uint32_t source, uint32_t target, uint64_t a, uint64_t b) {
    const Kind kind = source == Single ? Kind::F32 : source == Double ? Kind::F64 : Kind::I64;
    const Number x{kind, a}, y{kind, b};
    if (op == Op::Convert) {
        if (target < Single) return to_integer(target, x);
        return finite_result(numeric_unary(target == Single ? 0x6b : 0x6c, x));
    }
    switch (op) {
    case Op::Negate: return finite_result(numeric_unary(0x65, x));
    case Op::Equal: return {Kind::SqlScalar, order(x) == order(y)};
    case Op::Unequal: return {Kind::SqlScalar, order(x) != order(y)};
    case Op::Less: return {Kind::SqlScalar, order(x) < order(y)};
    case Op::Greater: return {Kind::SqlScalar, order(x) > order(y)};
    case Op::LessEqual: return {Kind::SqlScalar, order(x) <= order(y)};
    case Op::GreaterEqual: return {Kind::SqlScalar, order(x) >= order(y)};
    case Op::Add: return finite_result(numeric_binary(0x58, x, y));
    case Op::Sub: return finite_result(numeric_binary(0x59, x, y));
    case Op::Mul: return finite_result(numeric_binary(0x5a, x, y));
    case Op::Div:
        if (order(y) == order({kind, 0})) throw StorageError{6, "System.DivideByZeroException"};
        return finite_result(numeric_binary(0x5b, x, y));
    default: throw StorageError{5, "unsupported SQL floating operation"};
    }
}

inline Number run(const Call& call, uint64_t a, uint64_t b) {
    const auto op = static_cast<Op>(call.id);
    const auto output = call.signature.result;
    const auto code = output.token;
    const auto source = call.signature.parameters.at(0).token;
    if (source >= Single || code >= Single) {
        if (op == Op::From) return finite_result({code == Single ? Kind::F32 : Kind::F64, a});
        if (op == Op::To) return {output.kind, a};
        return floating(op, source, code, a, b);
    }
    constexpr uint64_t sign = uint64_t{1} << 63;
    switch (op) {
    case Op::From: return {output.kind, normalize(code, a)};
    case Op::To: return {output.kind, output.kind == Kind::I64 ? a : static_cast<uint32_t>(a)};
    case Op::Convert: return {output.kind, checked(code, a)};
    case Op::True: return {output.kind, a};
    case Op::False: return {output.kind, !a};
    case Op::Negate: return {output.kind, normalize(code, 0 - a)};
    case Op::Not: return {output.kind, code == Boolean ? !a : normalize(code, ~a)};
    case Op::And: return {output.kind, a & b};
    case Op::Or: return {output.kind, a | b};
    case Op::Xor: return {output.kind, a ^ b};
    case Op::Equal: return {output.kind, a == b};
    case Op::Unequal: return {output.kind, a != b};
    case Op::Less: return {output.kind, (a ^ sign) < (b ^ sign)};
    case Op::Greater: return {output.kind, (a ^ sign) > (b ^ sign)};
    case Op::LessEqual: return {output.kind, (a ^ sign) <= (b ^ sign)};
    case Op::GreaterEqual: return {output.kind, (a ^ sign) >= (b ^ sign)};
    default: break;
    }
    if ((op == Op::Div || op == Op::Rem) && b == UINT64_MAX && a == normalize(code, 0 - a) && a)
        throw StorageError{6, "System.OverflowException"};
    if (op == Op::Mul && code == Long) {
        const auto x = a & sign ? 0 - a : a;
        const auto y = b & sign ? 0 - b : b;
        if (y && x > INT64_MAX / y) throw StorageError{6, "System.OverflowException"};
    }
    const uint32_t il = op == Op::Add ? 0xd6 : op == Op::Sub ? 0xda : op == Op::Mul ? 0xd8 :
                        op == Op::Div ? 0x5b : 0x5d;
    const auto value = numeric_binary(il, {Kind::I64, a}, {Kind::I64, b});
    return {output.kind, checked(code, value.bits)};
}
}  // namespace novaclr::vm::typed::sql
#endif
