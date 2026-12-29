#include "vm/typed/interpolated.h"
#include "vm/typed/generic_number.h"
#include "vm/typed/math_scalar.h"

#include "bcl/net10/integer.h"
#include "interp/arithmetic.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/builder.h"
#include "vm/typed/half_bits.h"
#include "vm/typed/multiply_high.h"
#include "vm/typed/nfloat.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <type_traits>

#if defined(_M_X64) || defined(__SSE__) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
#include <xmmintrin.h>
#endif

namespace novaclr::vm::typed {
namespace {

enum class Op : uint32_t {
    // Keep the retired 32-bit BigMul audit ID (5) vacant.
    Abs, Sign, Min, Max, Clamp, Round = 6, RoundMode, ScaleB, ILogB,
    Acos, Acosh, Asin, Asinh, Atan, Atan2, Atanh, BitDecrement, BitIncrement,
    Cbrt, Ceiling, CopySign, Cos, Cosh, Exp, Floor, FusedMultiplyAdd, IEEERemainder,
    Log, Log10, Log2, MaxMagnitude, MinMagnitude, Pow, Sin, Sinh, Sqrt, Tan, Tanh, Truncate,
    DivRem, BigMulOut, BigMulWide, SinCos, ReciprocalEstimate, ReciprocalSqrtEstimate,
    Crc32C, IsPow2, RetiredPopCount, IntegerLog2, LeadingZeroCount, TrailingZeroCount,
    RotateLeft, RotateRight, RoundUpToPowerOf2,
    IsFinite, IsInfinity, IsNaN, IsInteger, IsEvenInteger, IsOddInteger, IsNegative,
    IsPositive, IsPositiveInfinity, IsNegativeInfinity, IsNormal, IsSubnormal, IsRealNumber,
    MaxNumber, MinNumber, MaxMagnitudeNumber, MinMagnitudeNumber, Hypot, MultiplyAddEstimate,
    SinPi, CosPi, TanPi, SinCosPi, AcosPi, AsinPi, AtanPi, Atan2Pi, DegreesToRadians,
    RadiansToDegrees, ExpM1, Exp2, Exp2M1, Exp10, Exp10M1, LogP1, Log2P1, Log10P1,
    MinNative, MaxNative, ClampNative, RootN, Lerp,
    Constant, Positive, Negate, Increment, Decrement, Add, Subtract, Multiply, Divide, Modulus,
    Equal, NotEqual, Less, Greater, LessEqual, GreaterEqual,
    RetiredToHalf, RetiredToHalfUnsigned, RetiredFromHalf, FromHalfWide, FromHalfWideChecked,
    NativeSize, NativeConstant, ToNative, ToNativeUnsigned, FromNative, FromNativeHalf, NarrowNative,
    GenericChecked, GenericSaturating, GenericTruncating, ConvertInteger, ConvertIntegerNative
};

// Internal dispatch tags only. Metadata must carry the exact value TypeRef.
constexpr uint8_t native_tag = nfloat_tag;
using NativeFloat = std::conditional_t<sizeof(void*) == 4, float, double>;
constexpr Kind native_float_kind = sizeof(void*) == 4 ? Kind::F32 : Kind::F64;
constexpr struct { std::string_view name; NativeFloat value; } native_constants[] = {
    {"get_E", NativeFloat(2.71828182845904523536)},
    {"get_Epsilon", std::numeric_limits<NativeFloat>::denorm_min()},
    {"get_MaxValue", std::numeric_limits<NativeFloat>::max()},
    {"get_MinValue", std::numeric_limits<NativeFloat>::lowest()},
    {"get_NaN", -std::numeric_limits<NativeFloat>::quiet_NaN()},
    {"get_NegativeInfinity", -std::numeric_limits<NativeFloat>::infinity()},
    {"get_NegativeZero", NativeFloat(-0.0)},
    {"get_Pi", NativeFloat(3.14159265358979323846)},
    {"get_PositiveInfinity", std::numeric_limits<NativeFloat>::infinity()},
    {"get_Tau", NativeFloat(6.28318530717958647693)}
};

constexpr uint8_t half_tag = 0x81;

Type stack_type(uint8_t tag) {
    if (tag == native_tag) return {Kind::NFloatBits};
    if (tag == half_tag) return {Kind::HalfBits};
    if (tag == 12) return {Kind::F32};
    if (tag == 13) return {Kind::F64};
    if (tag == 10 || tag == 11 || (tag >= 0x18 && sizeof(void*) == 8)) return {Kind::I64};
    return {Kind::I32};
}

[[noreturn]] void argument() { throw StorageError{6, "System.ArgumentException"}; }

Number integral(Op op, uint8_t tag, Kind result_kind, const std::vector<Number>& args, Number& second) {
    const unsigned width = tag >= 0x18 ? sizeof(void*) * 8u : (8u << ((tag - 4) / 2));
    const uint64_t mask = UINT64_MAX >> (64 - width);
    const uint64_t sign = tag % 2 ? 0 : (uint64_t{1} << (width - 1));
    const auto key = [&](size_t i) { return (args[i].bits & mask) ^ sign; };
    const auto x = args[0];
    const auto bits_x = x.bits & mask;
    const auto extend = [&](uint64_t bits) {
        const auto value = ((bits & mask) ^ sign) - sign;
        return Number{x.kind, x.kind == Kind::I32 ? static_cast<uint32_t>(value) : value};
    };
    switch (op) {
    case Op::CopySign: {
        if (!((bits_x ^ args[1].bits) & sign)) return x;
        if (bits_x == sign) throw StorageError{6, "System.OverflowException"};
        return extend(0 - bits_x);
    }
    case Op::Crc32C: {
        // Reflected Castagnoli polynomial. Consume the least significant
        // byte first and preserve the caller's initial/final XOR convention.
        uint32_t crc = static_cast<uint32_t>(x.bits);
        uint64_t data = args[1].bits;
        for (unsigned i = 0; i < width; ++i) {
            const uint32_t bit = (crc ^ static_cast<uint32_t>(data)) & 1u;
            crc = (crc >> 1) ^ (bit ? 0x82f63b78u : 0u);
            data >>= 1;
        }
        return {Kind::I32, crc};
    }
    case Op::IntegerLog2: case Op::LeadingZeroCount: case Op::TrailingZeroCount: {
        using bcl::integer_detail::leading_zeros;
        if (op == Op::IntegerLog2 && (bits_x & sign))
            throw StorageError{6, "System.ArgumentOutOfRangeException"};
        const uint64_t bits = op == Op::TrailingZeroCount ? bits_x & (0 - bits_x) : bits_x;
        const uint32_t high = static_cast<uint32_t>(bits >> 32);
        const auto zeros = high ? static_cast<uint32_t>(leading_zeros(high)) :
            width - (32 - static_cast<uint32_t>(leading_zeros(static_cast<uint32_t>(bits))));
        if (op == Op::LeadingZeroCount) return {result_kind, zeros};
        const auto zero_result = op == Op::TrailingZeroCount ? width : 0;
        return {result_kind, bits ? width - 1 - zeros : zero_result};
    }
    case Op::RotateLeft: case Op::RotateRight: {
        const auto offset = args[1].bits;
        const auto left = (op == Op::RotateLeft ? offset : 0 - offset) & (width - 1);
        const auto right = (0 - left) & (width - 1);
        return extend((bits_x << left) | (bits_x >> right));
    }
    case Op::RoundUpToPowerOf2: {
        auto bits = x.bits - 1;
        for (unsigned shift = 1; shift < width; shift *= 2) bits |= bits >> shift;
        return {x.kind, (bits + 1) & mask};
    }
    // The constrained INumber<int> adapter still invokes these operations.
    case Op::Sign: return {Kind::I32, key(0) < sign ? UINT32_MAX : uint32_t(key(0) > sign)};
    case Op::Min: return key(0) < key(1) ? x : args[1];
    case Op::Max: return key(0) > key(1) ? x : args[1];
    case Op::Abs:
        if (key(0) == 0) throw StorageError{6, "System.OverflowException"};
        return key(0) < sign ? Number{x.kind, (0 - x.bits) & mask} : x;
    case Op::Clamp:
        if (key(1) > key(2)) argument();
        return key(0) < key(1) ? args[1] : key(0) > key(2) ? args[2] : x;
    case Op::DivRem: {
        const auto y = args[1];
        auto quotient = numeric_binary(sign ? 0x5b : 0x5c, x, y);
        const auto remainder = x.bits - quotient.bits * y.bits;
        second = {x.kind, x.kind == Kind::I32 ? static_cast<uint32_t>(remainder) : remainder};
        // Narrow operands divide as Int32. MinValue / -1 therefore wraps on
        // conversion to SByte or Int16, while Int32 and Int64 throw.
        if (width < 32) {
            const auto low = quotient.bits & mask;
            quotient.bits = static_cast<uint32_t>((low ^ sign) - sign);
        }
        return quotient;
    }
    case Op::BigMulWide: case Op::BigMulOut: {
        const auto y = args[1].bits;
        const uint64_t low = x.bits * y;
        const auto high = multiply_high<64>(x.bits, y, tag == 11);
        if (op == Op::BigMulOut) {
            second = {Kind::I64, low};
            return {Kind::I64, high};
        }
        second = {Kind::I64, high};
        return {tag == 10 ? Kind::Int128Bits : Kind::UInt128Bits, low};
    }
    default: throw StorageError{3, "unknown integral Math operation"};
    }
}

bool bind_integer(const BindingRequest& request, Call& result) {
    constexpr std::string_view owners[] = {"SByte", "Byte", "Int16", "UInt16",
                                           "Int32", "UInt32", "Int64", "UInt64"};
    uint8_t tag = 4;
    while (tag <= 11 && !request.runtime_owner(owners[tag - 4])) ++tag;
    if (tag > 11) return false;
    const bool is_signed = !(tag & 1);
    const auto type = stack_type(tag);
    const auto bind = [&](Op op, Type ret, std::initializer_list<Type> params) {
        result = {{ret, params, false}, {}, request.token, Builtin::MathScalar,
                  (static_cast<uint32_t>(op) << 8) | tag};
        return true;
    };
    const auto name = request.name;
    const auto sig = request.shape;
    constexpr Type i32{Kind::I32};
    if (sig.end({0, 1, tag, tag})) {
        if (name == "Log2") return bind(Op::IntegerLog2, type, {type});
        if (name == "LeadingZeroCount") return bind(Op::LeadingZeroCount, type, {type});
        if (name == "TrailingZeroCount") return bind(Op::TrailingZeroCount, type, {type});
    }
    // Keep the Int32 intrinsic path. Other fixed-width rotations require
    // the linked definitions.
    if (tag == 8 && sig.end({0, 2, tag, tag, 8})) {
        if (name == "RotateLeft") return bind(Op::RotateLeft, type, {type, i32});
        if (name == "RotateRight") return bind(Op::RotateRight, type, {type, i32});
    }
    auto shape = sig;
    if (name == "DivRem" && shape.take({0, 2, 0x15, 0x11}) && shape.runtime("ValueTuple`2") &&
        shape.end({2, tag, tag, tag, tag})) {
        const Type pair = tag == 8 ? Type{Kind::ValueTuple, 2} : Type{Kind::NativePair, tag};
        return bind(Op::DivRem, pair, {type, type});
    }
    if (name == "BigMul" && tag >= 10 && shape.take({0, 2, 0x11}) &&
        shape.runtime(is_signed ? "Int128" : "UInt128") && shape.end({tag, tag}))
        return bind(Op::BigMulWide, {is_signed ? Kind::Int128Bits : Kind::UInt128Bits}, {type, type});
    return false;
}

bool bind_bits(const BindingRequest& request, Call& result) {
    const auto sig = request.shape;
    const auto name = request.name;
    const auto bind = [&](Op op, uint8_t tag, Type ret, std::initializer_list<Type> params) {
        result = {{ret, params, false}, {}, request.token, Builtin::MathScalar,
                  (static_cast<uint32_t>(op) << 8) | tag};
        return true;
    };
    constexpr Type i32{Kind::I32};
    if (name == "Crc32C") {
        constexpr uint8_t sizes[] = {5, 7, 9, 11};
        for (auto tag : sizes) {
            if (sig.end({0, 2, 9, 9, tag})) return bind(Op::Crc32C, tag, i32, {i32, stack_type(tag)});
        }
        return false;
    }
    // The original UInt32 overloads are resolved by the intrinsic catalog.
    constexpr uint8_t tags[] = {8, 10, 11, 0x18, 0x19};
    for (auto tag : tags) {
        const auto type = stack_type(tag);
        if (name == "TrailingZeroCount" && sig.end({0, 1, 8, tag}))
            return bind(Op::TrailingZeroCount, tag, i32, {type});
        if (!(tag & 1)) continue;
        if (sig.end({0, 1, 8, tag})) {
            if (name == "Log2") return bind(Op::IntegerLog2, tag, i32, {type});
            if (name == "LeadingZeroCount") return bind(Op::LeadingZeroCount, tag, i32, {type});
        }
        if (name == "RoundUpToPowerOf2" && sig.end({0, 1, tag, tag}))
            return bind(Op::RoundUpToPowerOf2, tag, type, {type});
    }
    return false;
}

bool bind_scalar_instance(const BindingRequest& req, Call& result, uint8_t tag) {
    using F = ScalarMember;
    const Type text{Kind::String}, integer{Kind::I32}, none{Kind::Null};
    const auto set = [&](F op, Type ret, std::initializer_list<Type> args) {
        result = {{ret, args, true}, stack_type(tag), req.token, Builtin::MathScalar,
                  (uint32_t{tag} << 16) | (static_cast<uint32_t>(op) << 8) | 0x87u};
        return true;
    };
    auto shape = req.shape;
    if (req.name == "GetHashCode" && shape.end({0x20, 0, 8})) return set(F::Hash, integer, {});
    if (req.name == "GetTypeCode" && tag != half_tag && shape.take({0x20, 0, 0x11}) &&
        shape.runtime("TypeCode") && shape.end()) return set(F::Code, integer, {});
    if (req.name == "CompareTo" || req.name == "Equals") {
        const bool compare = req.name == "CompareTo";
        if (!shape.take({0x20, 1, static_cast<uint8_t>(compare ? 8 : 2)})) return false;
        if (shape.end({0x1c})) return set(compare ? F::CompareObject : F::EqualsObject, integer, {{Kind::Object}});
        const bool match = tag == half_tag ? shape.take({0x11}) && shape.runtime("Half") && shape.end()
                                           : shape.end({tag});
        return match && set(compare ? F::Compare : F::Equals, integer, {stack_type(tag)});
    }
    const auto provider = [](Shape& s) { return s.take({0x12}) && s.runtime("IFormatProvider"); };
    if (req.name == "ToString") {
        if (shape.end({0x20, 0, 14})) return set(F::Text, text, {});
        if (tag != 2 && shape.end({0x20, 1, 14, 14})) return set(F::Text, text, {text});
        if (shape.take({0x20, 1, 14}) && provider(shape) && shape.end()) return set(F::Text, text, {none});
        return tag != 2 && shape.take({0x20, 2, 14, 14}) && provider(shape) && shape.end() &&
               set(F::Text, text, {text, none});
    }
    if (req.name == "TryFormat") {
        if (!shape.take({0x20, static_cast<uint8_t>(tag == 2 ? 2 : 4), 2, 0x15, 0x11}) ||
            !shape.runtime("Span`1") || !shape.take({1})) return false;
        if (tag == 2) return shape.end({3, 0x10, 8}) && set(F::Format, integer, {{Kind::CharSpan}, {Kind::ByRef}});
        const bool bytes = shape.take({5});
        return (bytes || shape.take({3})) && shape.take({0x10, 8, 0x15, 0x11}) &&
               shape.runtime("ReadOnlySpan`1") && shape.take({1, 3}) && provider(shape) && shape.end() &&
               set(F::Format, integer, {{bytes ? Kind::ByteSpan : Kind::CharSpan}, {Kind::ByRef},
                                        {Kind::ReadOnlyCharSpan}, none});
    }
    return false;
}

bool native_binding(const BindingRequest& req, Call& result) {
    using F = NFloatOp;
    const Type number{Kind::NFloatBits}, text{Kind::String}, integer{Kind::I32}, none{Kind::Null};
    const auto set = [&](F op, Type ret, std::initializer_list<Type> args, bool instance = true) {
        result = {{ret, args, instance}, instance ? number : Type{}, req.token, Builtin::MathScalar,
                  0xf0000000u | (static_cast<uint32_t>(op) << 8) | nfloat_tag};
        return true;
    };
    auto shape = req.shape;
    if (req.name == ".ctor") {
        if (shape.end({0x20, 1, 1, 12})) return set(F::Construct, {}, {{Kind::F32}});
        if (shape.end({0x20, 1, 1, 13})) return set(F::Construct, {}, {{Kind::F64}});
    }
    if (req.name == "get_Value" && shape.end({0x20, 0, 13})) return set(F::Value, {Kind::F64}, {});
    if (req.name == "GetHashCode" && shape.end({0x20, 0, 8})) return set(F::Hash, integer, {});
    if (req.name == "CompareTo" || req.name == "Equals") {
        const bool compare = req.name == "CompareTo";
        if (!shape.take({0x20, 1, static_cast<uint8_t>(compare ? 8 : 2)})) return false;
        if (shape.end({0x1c})) return set(compare ? F::CompareObject : F::EqualsObject, integer,
                                         {{Kind::Object}});
        return nfloat_type(shape) && shape.end() && set(compare ? F::Compare : F::Equals, integer, {number});
    }
    const auto provider = [](Shape& s) { return s.take({0x12}) && s.runtime("IFormatProvider"); };
    const auto span = [](Shape& s, bool output, uint8_t tag) {
        return s.take({0x15, 0x11}) && s.runtime(output ? "Span`1" : "ReadOnlySpan`1") && s.take({1, tag});
    };
    if (req.name == "ToString") {
        if (shape.end({0x20, 0, 14})) return set(F::Text, text, {});
        if (shape.end({0x20, 1, 14, 14})) return set(F::Text, text, {text});
        if (shape.take({0x20, 1, 14}) && provider(shape) && shape.end()) return set(F::Text, text, {none});
        return shape.take({0x20, 2, 14, 14}) && provider(shape) && shape.end() &&
               set(F::Text, text, {text, none});
    }
    if (req.name == "TryFormat") {
        for (const bool bytes : {false, true}) {
            auto s = req.shape;
            if (s.take({0x20, 4, 2}) && span(s, true, bytes ? 5 : 3) && s.take({0x10, 8}) &&
                span(s, false, 3) && provider(s) && s.end()) {
                return set(F::TryFormat, integer, {{bytes ? Kind::ByteSpan : Kind::CharSpan},
                           {Kind::ByRef}, {Kind::ReadOnlyCharSpan}, none});
            }
        }
    }
    return false;
}

bool bind_scalar_input(const BindingRequest& req, Call& result, uint8_t tag) {
    const Type invariant{Kind::InvariantCulture}, integer{Kind::I32};
    const auto read_value = [tag](Shape& s) {
        if (tag == nfloat_tag) return nfloat_type(s);
        if (tag == half_tag) return s.take({0x11}) && s.runtime("Half");
        return s.take({tag});
    };
    const auto provider = [](Shape& s) { return s.take({0x12}) && s.runtime("IFormatProvider"); };
    const auto span = [](Shape& s, bool output, uint8_t element) {
        return s.take({0x15, 0x11}) && s.runtime(output ? "Span`1" : "ReadOnlySpan`1") && s.take({1, element});
    };
    const Type address = tag == nfloat_tag ? nfloat_address :
        tag == half_tag ? Type{Kind::NativeAddress, 0x101} :
        tag >= 10 ? Type{Kind::NativeAddress, tag >= 12 ? uint32_t{tag} : 0u} :
        Type{Kind::ByRef, tag == 8 ? 0u : uint32_t{tag}};
    const bool attempt = req.name == "TryParse";
    if (!attempt && req.name != "Parse") return false;
    for (unsigned flags = 0; flags < 4; ++flags) {
        const bool style = flags & 1, provided = flags & 2;
        const auto count = static_cast<uint8_t>(1 + style + provided + attempt);
        auto sig = req.shape;
        if (!sig.take({0, count}) || !(attempt ? sig.take({2}) : read_value(sig))) continue;
        for (const auto input : {Kind::String, Kind::ReadOnlyCharSpan, Kind::ReadOnlyByteSpan}) {
            if (!provided && (style ? (attempt || input != Kind::String) : (!attempt && input != Kind::String)))
                continue;
            auto s = sig;
            if (!(input == Kind::String ? s.take({14}) : span(s, false, input == Kind::ReadOnlyByteSpan ? 5 : 3)))
                continue;
            if (style && (!s.take({0x11}) || !s.runtime("NumberStyles", "System.Globalization"))) continue;
            if (provided && !provider(s)) continue;
            if (attempt && (!s.take({0x10}) || !read_value(s))) continue;
            if (!s.end()) continue;
            const auto op = attempt ? NFloatOp::TryParse : NFloatOp::Parse;
            const auto id = tag == nfloat_tag ? 0xf0000000u | (static_cast<uint32_t>(op) << 8) | tag :
                                               (uint32_t{tag} << 8) | scalar_input_tag;
            result = {{attempt ? integer : stack_type(tag), {{input}}, false}, {}, req.token, Builtin::MathScalar, id};
            if (style) result.signature.parameters.push_back(integer);
            if (provided) result.signature.parameters.push_back(invariant);
            if (attempt) result.signature.parameters.push_back(address);
            return true;
        }
    }
    return false;
}

// Keep the original integer width and signedness in the call identifier.
// Stack types alone cannot distinguish the four small integer projections.
constexpr uint8_t generic_number_tag = 0x85;

bool bind_number_generic(const BindingRequest& req, Call& result) {
    const bool convert = req.name == "ConvertToInteger" || req.name == "ConvertToIntegerNative";
    if (!convert && req.name != "CreateChecked" && req.name != "CreateSaturating" &&
        req.name != "CreateTruncating") return false;
    const auto arg = req.method_argument_tag;
    if (req.method_arity != 1 || arg < 3 || arg > 13 || (convert && arg > 11)) return false;
    static constexpr struct { const char* name; uint8_t tag; } owners[] = {
        {"SByte", 4}, {"Byte", 5}, {"Int16", 6}, {"UInt16", 7}, {"Int32", 8}, {"UInt32", 9},
        {"Int64", 10}, {"UInt64", 11}, {"Single", 12}, {"Double", 13}
    };
    for (const auto& owner : owners) {
        const auto tag = owner.tag;
        if (!req.runtime_owner(owner.name)) continue;
        if (convert && tag != 12 && tag != 13) return false;
        auto shape = req.shape;
        if (!shape.take({0x10, 1, 1}) || (convert && !shape.take({0x1e, 0}))) return false;
        if (!shape.take({tag})) return false;
        if (!(convert ? shape.end() : shape.end({0x1e, 0}))) return false;
        const auto source = convert ? tag : arg;
        const auto target = convert ? arg : tag;
        const auto op = req.name == "ConvertToIntegerNative" ? Op::ConvertIntegerNative :
                        req.name == "ConvertToInteger" ? Op::ConvertInteger :
                        req.name == "CreateChecked" ? Op::GenericChecked :
                        req.name == "CreateTruncating" ? Op::GenericTruncating : Op::GenericSaturating;
        const auto type = stack_type(target);
        result = {{type, {stack_type(source)}, false}, {}, req.token, Builtin::MathScalar,
                  (uint32_t{target} << 24) | (uint32_t{source} << 16) |
                  (static_cast<uint32_t>(op) << 8) | generic_number_tag};
        return true;
    }
    return false;
}

Number generic_conversion(Op op, uint8_t src, uint8_t dst, Number input) {
    const bool checked = op == Op::GenericChecked;
    if (dst == 12 || dst == 13 || dst == half_tag) {
        if (src < 12 && (src & 1u)) input = numeric_unary(0x76, input);
        if (dst == half_tag) {
            if (input.kind == Kind::F32) return {Kind::HalfBits, narrow_half(static_cast<uint32_t>(input.bits))};
            const auto value = input.kind == Kind::F64 ? input : numeric_unary(0x6c, input);
            return {Kind::HalfBits, narrow_half(value.bits)};
        }
        if (input.kind == stack_type(dst).kind) return input;
        return numeric_unary(dst == 12 ? 0x6b : 0x6c, input);
    }
    if (src == half_tag) input = {Kind::F32, widen_half(static_cast<uint32_t>(input.bits))};
    if (src >= 12) {
        // Single/Double.ConvertToInteger first convert to the evaluation
        // width, then narrow. Half and CreateSaturating clamp to the
        // destination width instead.
        if (src != half_tag && (op == Op::ConvertInteger || op == Op::ConvertIntegerNative)) {
            constexpr uint8_t convert_ops[] = {0xd1, 0x67, 0xd2, 0x68, 0xd1, 0x69, 0x6d, 0x6a, 0x6e};
            if (op == Op::ConvertIntegerNative && (dst <= 8 || dst == 10)) {
                // The x86 signed native conversion yields the indefinite
                // minimum on invalid input. Avoid undefined C++ casts.
                const auto bits = src == 12 ? numeric_unary(0x6c, input).bits : input.bits;
                double value;
                std::memcpy(&value, &bits, sizeof(value));
                // The 32-bit reference instead uses its saturating helper for Int64.
                if constexpr (sizeof(void*) == 8) {
                    if (dst == 10 && !(value >= -0x1p63 && value < 0x1p63))
                        return {Kind::I64, uint64_t{1} << 63};
                }
                if (dst <= 8 && !(value >= -0x1p31 && value < 0x1p31))
                    return {Kind::I32, dst == 8 ? 0x80000000u : 0u};
            }
            return numeric_unary(convert_ops[dst - 3], input);
        }
        constexpr uint8_t checked_ops[] = {0xb6, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba};
        constexpr uint8_t regular_ops[] = {0x69, 0x6d, 0x6a, 0x6e};
        if (checked) return numeric_unary(checked_ops[dst - 3], input);
        if (dst >= 8) return numeric_unary(regular_ops[dst - 8], input);
        const auto number = numeric_unary(0x69, input);
        const auto value = interp::signed_bits(static_cast<uint32_t>(number.bits));
        const int32_t lower = dst == 4 ? -128 : dst == 6 ? -32768 : 0;
        const int32_t upper = dst == 4 ? 127 : dst == 5 ? 255 : dst == 6 ? 32767 : 65535;
        return {Kind::I32, static_cast<uint32_t>(std::clamp(value, lower, upper))};
    }

    const auto width = [](uint8_t tag) { return tag == 3 ? 16u : 8u << ((tag - 4) / 2); };
    const auto src_mask = UINT64_MAX >> (64 - width(src));
    const auto sign = (src & 1) ? 0 : (src_mask ^ (src_mask >> 1));
    uint64_t bits = ((input.bits & src_mask) ^ sign) - sign;
    const bool negative = (bits & sign) != 0;
    const auto mask = UINT64_MAX >> (64 - width(dst));
    const auto top = (dst & 1) ? 0 : mask ^ (mask >> 1);
    const auto max = mask ^ top;
    if (op != Op::GenericTruncating && (negative ? (0 - bits) > top : bits > max)) {
        if (checked) throw StorageError{6, "System.OverflowException"};
        bits = negative ? top : max;
    }
    bits = ((bits & mask) ^ top) - top;
    return {stack_type(dst).kind, dst >= 10 ? bits : static_cast<uint32_t>(bits)};
}

bool native_generic(const BindingRequest& req, Call& result) {
    auto shape = req.shape;
    const auto tag = req.method_argument_tag;
    if (req.method_arity != 1 || tag < 3 || tag > 13 || !shape.take({0x10, 1, 1})) return false;
    const Type native{Kind::NFloatBits};
    if (req.name == "ConvertToInteger" || req.name == "ConvertToIntegerNative") {
        if (tag >= 12 || !shape.take({0x1e, 0}) || !nfloat_type(shape) || !shape.end()) return false;
        // Generic floating-point conversions saturate at the destination
        // width. The explicit CLI conversions to byte and short wrap instead.
        if (tag < 8) {
            result = {{stack_type(tag), {native}, false}, {}, req.token, Builtin::MathScalar,
                      (uint32_t{tag} << 16) | (static_cast<uint32_t>(Op::NarrowNative) << 8) | nfloat_tag};
            return true;
        }
        constexpr uint8_t conversion[] = {0x69, 0x6d, 0x6a, 0x6e};
        result = {{stack_type(tag), {native}, false}, {}, req.token, Builtin::MathScalar,
                  (uint32_t{conversion[tag - 8]} << 16) | (static_cast<uint32_t>(Op::FromNative) << 8) | nfloat_tag};
        return true;
    }
    if (req.name != "CreateChecked" && req.name != "CreateSaturating" && req.name != "CreateTruncating")
        return false;
    if (!nfloat_type(shape) || !shape.end({0x1e, 0})) return false;
    const auto op = tag < 12 && (tag & 1) ? Op::ToNativeUnsigned : Op::ToNative;
    result = {{native, {stack_type(tag)}, false}, {}, req.token, Builtin::MathScalar,
              (static_cast<uint32_t>(op) << 8) | nfloat_tag};
    return true;
}

}  // namespace

bool bind_constrained_nfloat(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& tables = module.tables;
    const auto rid = token & 0xffffffu;
    if ((token >> 24) != 10 || !rid || rid > tables.count(10) || (constraint >> 24) != 1 ||
        (!nfloat_ref(module, constraint & 0xffffffu) &&
         !runtime_type(module, constraint & 0xffffffu, "Half"))) return false;
    const auto parent = tables.get(10, rid, 0);
    const auto name = tables.string(tables.get(10, rid, 1));
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    const Shape sig(module, tables.blob(tables.get(10, rid, 2)));
    if (!((name == "GetHashCode" && sig.end({0x20, 0, 8})) ||
          (name == "ToString" && sig.end({0x20, 0, 14})) ||
          (name == "Equals" && sig.end({0x20, 1, 2, 0x1c})))) return false;
    if (runtime_type(module, constraint & 0xffffffu, "Half"))
        return bind_scalar_instance({module, token, 0, parent, name, sig, false, false}, result, half_tag);
    return native_binding({module, token, 0, parent, name, sig, false, false}, result);
}

bool bind_math_scalar(const BindingRequest& request, Call& result) {
    if (!request.instantiated && request.runtime_owner("BitOperations", "System.Numerics"))
        return bind_bits(request, result);
    const bool math = request.runtime_owner("Math");
    const bool primitive_single = request.runtime_owner("Single");
    const bool half = request.runtime_owner("Half");
    const bool native = (request.parent & 7u) == 1 && nfloat_ref(request.module, request.parent >> 3);
    const bool wrapped = half || native;
    const bool primitive = wrapped || primitive_single || request.runtime_owner("Double");
    const bool single = primitive_single || request.runtime_owner("MathF");
    if (request.instantiated)
        return native ? native_generic(request, result) : bind_number_generic(request, result);
    if (request.runtime_owner("Boolean") && (request.name == "Parse" || request.name == "TryParse")) {
        const bool attempt = request.name == "TryParse";
        auto shape = request.shape;
        if (!shape.take({0, static_cast<uint8_t>(attempt ? 2 : 1), 2})) return false;
        const bool text = shape.take({14});
        if (!text && !(shape.take({0x15, 0x11}) && shape.runtime("ReadOnlySpan`1") && shape.take({1, 3})))
            return false;
        if (attempt && !shape.take({0x10, 2})) return false;
        if (!shape.end()) return false;
        result = {{{Kind::I32}, {{text ? Kind::String : Kind::ReadOnlyCharSpan}}, false},
                  {}, request.token, Builtin::MathScalar, (2u << 8) | scalar_input_tag};
        if (attempt) result.signature.parameters.push_back({Kind::ByRef, 2});
        return true;
    }
    if (request.name == "CompareTo" || request.name == "Equals" || request.name == "GetHashCode" ||
        request.name == "GetTypeCode" || request.name == "ToString" || request.name == "TryFormat") {
        if (half) return bind_scalar_instance(request, result, half_tag);
        constexpr const char* names[] = {"Boolean", "Char", "SByte", "Byte", "Int16", "UInt16",
                                         "Int32", "UInt32", "Int64", "UInt64", "Single", "Double"};
        for (uint8_t tag = 2; tag <= 13; ++tag)
            if (tag != 3 && request.runtime_owner(names[tag - 2])) return bind_scalar_instance(request, result, tag);
    }
    if (request.name == "Parse" || request.name == "TryParse") {
        if (native) return bind_scalar_input(request, result, nfloat_tag);
        if (half) return bind_scalar_input(request, result, half_tag);
        constexpr const char* owners[] = {"SByte", "Byte", "Int16", "UInt16", "Int32",
                                          "UInt32", "Int64", "UInt64", "Single", "Double"};
        for (uint8_t tag = 4; tag <= 13; ++tag) {
            if (request.runtime_owner(owners[tag - 4])) return bind_scalar_input(request, result, tag);
        }
        return false;
    }
    if (native && native_binding(request, result)) return true;
    if (!math && !primitive && !single) return bind_integer(request, result);
    const auto bind = [&](Op op, uint8_t tag, uint8_t ret, uint8_t count, bool mixed = false) {
        std::vector<Type> params(count, stack_type(tag));
        if (mixed) for (size_t i = 1; i < count; ++i) params[i] = {Kind::I32};
        result = {{stack_type(ret), params, false}, {}, request.token, Builtin::MathScalar,
                  (static_cast<uint32_t>(op) << 8) | tag};
        return true;
    };
    const auto name = request.name;
    const auto sig = request.shape;
    if (half && (name == "SinCos" || name == "SinCosPi")) {
        auto shape = sig;
        if (!shape.take({0, 1, 0x15, 0x11}) || !shape.runtime("ValueTuple`2") || !shape.take({2})) return false;
        for (unsigned i = 0; i < 3; ++i)
            if (!shape.take({0x11}) || !shape.runtime("Half")) return false;
        if (!shape.end()) return false;
        bind(name == "SinCos" ? Op::SinCos : Op::SinCosPi, half_tag, half_tag, 1);
        result.signature.result = {Kind::NativePair, 0x101};
        return true;
    }
    if (native && (name == "SinCos" || name == "SinCosPi")) {
        auto shape = sig;
        if (!shape.take({0, 1, 0x15, 0x11}) || !shape.runtime("ValueTuple`2") || !shape.take({2}) ||
            !nfloat_type(shape) || !nfloat_type(shape) || !nfloat_type(shape) || !shape.end()) return false;
        bind(name == "SinCos" ? Op::SinCos : Op::SinCosPi, native_tag, native_tag, 1);
        result.signature.result = {Kind::NativePair, native_tag};
        return true;
    }
    if ((math && name == "DivRem") || (!wrapped && (name == "SinCos" || (primitive && name == "SinCosPi")))) {
        const bool trig = name != "DivRem";
        if (!trig && (sig.end({0, 3, 8, 8, 8, 0x10, 8}) || sig.end({0, 3, 10, 10, 10, 0x10, 10}))) {
            const bool wide = sig.end({0, 3, 10, 10, 10, 0x10, 10});
            const uint8_t tag = wide ? 10 : 8;
            bind(Op::DivRem, tag, tag, 3);
            result.signature.parameters.back() = {wide ? Kind::NativeAddress : Kind::ByRef};
            return true;
        }
        auto shape = sig;
        const uint8_t count = trig ? 1 : 2;
        if (!shape.take({0, count, 0x15, 0x11}) || !shape.runtime("ValueTuple`2") || !shape.take({2}))
            return false;
        constexpr uint8_t tags[] = {4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0x18, 0x19};
        for (auto tag : tags) {
            if (trig ? tag != (single ? 12 : 13) : tag == 12 || tag == 13) continue;
            if (trig ? !shape.end({tag, tag, tag}) : !shape.end({tag, tag, tag, tag})) continue;
            bind(!trig ? Op::DivRem : name == "SinCosPi" ? Op::SinCosPi : Op::SinCos, tag, tag, count);
            result.signature.result = tag == 8 ? Type{Kind::ValueTuple, 2} : Type{Kind::NativePair, tag};
            return true;
        }
        return false;
    }
    if (math && name == "BigMul") {
        // Both 32-bit overloads require their linked CoreLib bodies.
        for (uint8_t tag = 10; tag <= 11; ++tag) {
            // The UInt64 out overload is linked to its CoreLib body.
            if (tag == 10 && sig.end({0, 3, tag, tag, tag, 0x10, tag})) {
                bind(Op::BigMulOut, tag, tag, 3);
                result.signature.parameters.back() = {Kind::NativeAddress};
                return true;
            }
            auto shape = sig;
            if (shape.take({0, 2, 0x11}) && shape.runtime(tag == 10 ? "Int128" : "UInt128") &&
                shape.end({tag, tag})) {
                bind(Op::BigMulWide, tag, tag, 2);
                result.signature.result = {tag == 10 ? Kind::Int128Bits : Kind::UInt128Bits};
                return true;
            }
        }
        return false;
    }
    const uint8_t t = native ? native_tag : half ? half_tag : single ? 12 : 13;
    const auto value_type = [&](Shape& shape, uint8_t tag) {
        if (!shape.take({0x11})) return false;
        if (tag == half_tag) return shape.runtime("Half");
        uint32_t token = 0;
        return shape.type_ref(token) && nfloat_ref(request.module, token & 0xffffffu);
    };
    const auto matches = [&](std::initializer_list<uint8_t> tags) {
        if (!wrapped) return sig.end(tags);
        auto shape = sig;
        for (auto tag : tags) {
            if (tag == half_tag || tag == native_tag) {
                if (!value_type(shape, tag)) return false;
            } else if (!shape.take({tag})) return false;
        }
        return shape.end();
    };
    if (wrapped) {
        if (native && name == "get_Size" && matches({0, 0, 8})) return bind(Op::NativeSize, t, 8, 0);
        if (name == "op_Explicit" || name == "op_Implicit" || name == "op_CheckedExplicit") {
            if (native && name == "op_Explicit" && matches({0, 1, t, 13})) {
                bind(Op::ToNative, t, t, 1);
                result.signature.parameters[0] = {Kind::F64};
                return true;
            }
            const bool checked = name == "op_CheckedExplicit";
            const bool implicit = name == "op_Implicit";
            if (native && !checked) {
                if (implicit && (matches({0, 1, t, 12}) || matches({0, 1, t, half_tag}))) {
                    bind(Op::ToNative, t, t, 1);
                    result.signature.parameters[0] = stack_type(matches({0, 1, t, 12}) ? 12 : half_tag);
                    return true;
                }
                if (!implicit && matches({0, 1, half_tag, t})) return bind(Op::FromNativeHalf, t, half_tag, 1);
                if (matches({0, 1, static_cast<uint8_t>(implicit ? 13 : 12), t})) {
                    bind(Op::FromNative, t, implicit ? 13 : 12, 1);
                    result.id |= (implicit ? 0x6cu : 0x6bu) << 16;
                    return true;
                }
            }
            // Each conversion uses the CLI opcode for its exact destination.
            // Native-width opcodes are resolved on the execution target.
            static constexpr struct { uint8_t tag, normal, checked; } conversions[] = {
                {3, 0xd1, 0xb6}, {4, 0x67, 0xb3}, {5, 0xd2, 0xb4}, {6, 0x68, 0xb5},
                {7, 0xd1, 0xb6}, {8, 0x69, 0xb7}, {9, 0x6d, 0xb8}, {10, 0x6a, 0xb9},
                {11, 0x6e, 0xba}, {0x18, 0xd3, 0xd4}, {0x19, 0xe0, 0xd5}
            };
            for (const auto& entry : conversions) {
                const auto tag = entry.tag;
                if (native && implicit && matches({0, 1, t, tag})) {
                    bind((tag & 1) ? Op::ToNativeUnsigned : Op::ToNative, t, t, 1);
                    result.signature.parameters[0] = stack_type(tag);
                    return true;
                }
                if (native && !implicit && matches({0, 1, tag, t})) {
                    bind(Op::FromNative, t, tag, 1);
                    result.id |= static_cast<uint32_t>(checked ? entry.checked : entry.normal) << 16;
                    return true;
                }
            }
            if (implicit || native) return false;
            for (bool sign : {true, false}) {
                auto shape = sig;
                if (!shape.take({0, 1, 0x11}) || !shape.runtime(sign ? "Int128" : "UInt128") ||
                    !shape.take({0x11}) || !shape.runtime("Half") || !shape.end()) continue;
                bind(checked ? Op::FromHalfWideChecked : Op::FromHalfWide, t, t, 1);
                result.signature.result = {sign ? Kind::Int128Bits : Kind::UInt128Bits};
                return true;
            }
            return false;
        }
        if (matches({0, 0, t})) {
            if (native) {
                for (uint32_t i = 0; i < sizeof(native_constants) / sizeof(native_constants[0]); ++i) {
                    if (native_constants[i].name != name) continue;
                    bind(Op::NativeConstant, t, t, 0);
                    result.id |= i << 16;
                    return true;
                }
                return false;
            }
            static constexpr struct { std::string_view name; uint16_t bits; } constants[] = {
                {"get_E", 0x4170}, {"get_Epsilon", 1}, {"get_MaxValue", 0x7bff},
                {"get_MinValue", 0xfbff}, {"get_MultiplicativeIdentity", 0x3c00},
                {"get_NaN", 0xfe00}, {"get_NegativeInfinity", 0xfc00}, {"get_NegativeOne", 0xbc00},
                {"get_NegativeZero", 0x8000}, {"get_One", 0x3c00}, {"get_Pi", 0x4248},
                {"get_PositiveInfinity", 0x7c00}, {"get_Tau", 0x4648}, {"get_Zero", 0}
            };
            for (const auto& entry : constants) {
                if (entry.name != name) continue;
                bind(Op::Constant, t, t, 0);
                result.id |= uint32_t{entry.bits} << 16;
                return true;
            }
            return false;
        }
        if (native && matches({0, 1, t, t})) {
            if (name == "op_UnaryPlus") return bind(Op::Positive, t, t, 1);
            if (name == "op_UnaryNegation") return bind(Op::Negate, t, t, 1);
            if (name == "op_Increment") return bind(Op::Increment, t, t, 1);
            if (name == "op_Decrement") return bind(Op::Decrement, t, t, 1);
        }
        if (native && matches({0, 2, t, t, t})) {
            if (name == "op_Addition") return bind(Op::Add, t, t, 2);
            if (name == "op_Subtraction") return bind(Op::Subtract, t, t, 2);
            if (name == "op_Multiply") return bind(Op::Multiply, t, t, 2);
            if (name == "op_Division") return bind(Op::Divide, t, t, 2);
            if (name == "op_Modulus") return bind(Op::Modulus, t, t, 2);
        }
    }
    if (primitive && !half) {
        if (matches({0, 2, 2, t, t})) {
            if (name == "op_Equality") return bind(Op::Equal, t, 2, 2);
            if (name == "op_Inequality") return bind(Op::NotEqual, t, 2, 2);
            if (name == "op_LessThan") return bind(Op::Less, t, 2, 2);
            if (name == "op_GreaterThan") return bind(Op::Greater, t, 2, 2);
            if (name == "op_LessThanOrEqual") return bind(Op::LessEqual, t, 2, 2);
            if (name == "op_GreaterThanOrEqual") return bind(Op::GreaterEqual, t, 2, 2);
        }
    }
    if (name == "Max" || name == "Min" || name == "Abs" || name == "Sign" || name == "Clamp") {
        // Only NFloat keeps these fallback bindings.
        if (!native) return false;
        if (name == "Clamp" && matches({0, 3, t, t, t, t})) return bind(Op::Clamp, t, t, 3);
        if ((name == "Max" || name == "Min") && matches({0, 2, t, t, t}))
            return bind(name == "Max" ? Op::Max : Op::Min, t, t, 2);
        if (name == "Abs" && matches({0, 1, t, t})) return bind(Op::Abs, t, t, 1);
        if (name == "Sign" && matches({0, 1, 8, t})) return bind(Op::Sign, t, 8, 1);
        return false;
    }
    if (primitive && matches({0, 1, 2, t})) {
        if (native && name == "IsFinite") return bind(Op::IsFinite, t, 2, 1);
        if (native && name == "IsInfinity") return bind(Op::IsInfinity, t, 2, 1);
        if (native && name == "IsNaN") return bind(Op::IsNaN, t, 2, 1);
        if (name == "IsInteger") return bind(Op::IsInteger, t, 2, 1);
        if (!primitive_single && !half && name == "IsEvenInteger") return bind(Op::IsEvenInteger, t, 2, 1);
        if (name == "IsOddInteger") return bind(Op::IsOddInteger, t, 2, 1);
        if (native && name == "IsNegative") return bind(Op::IsNegative, t, 2, 1);
        if (native && name == "IsPositive") return bind(Op::IsPositive, t, 2, 1);
        if (native && name == "IsPositiveInfinity") return bind(Op::IsPositiveInfinity, t, 2, 1);
        if (native && name == "IsNegativeInfinity") return bind(Op::IsNegativeInfinity, t, 2, 1);
        if (native && name == "IsNormal") return bind(Op::IsNormal, t, 2, 1);
        if (native && name == "IsSubnormal") return bind(Op::IsSubnormal, t, 2, 1);
        if (native && name == "IsRealNumber") return bind(Op::IsRealNumber, t, 2, 1);
        if (native && name == "IsPow2") return bind(Op::IsPow2, t, 2, 1);
        return false;
    }
    if (primitive) {
        if (name == "RootN" && matches({0, 2, t, t, 8})) return bind(Op::RootN, t, t, 2, true);
        if (matches({0, 1, t, t})) {
            if (name == "SinPi") return bind(Op::SinPi, t, t, 1);
            if (name == "CosPi") return bind(Op::CosPi, t, t, 1);
            if (name == "TanPi") return bind(Op::TanPi, t, t, 1);
            if (name == "AcosPi") return bind(Op::AcosPi, t, t, 1);
            if (name == "AsinPi") return bind(Op::AsinPi, t, t, 1);
            if (name == "AtanPi") return bind(Op::AtanPi, t, t, 1);
            if (native && name == "DegreesToRadians") return bind(Op::DegreesToRadians, t, t, 1);
            if (native && name == "RadiansToDegrees") return bind(Op::RadiansToDegrees, t, t, 1);
            if (name == "ExpM1") return bind(Op::ExpM1, t, t, 1);
            if (name == "Exp2") return bind(Op::Exp2, t, t, 1);
            if (name == "Exp2M1") return bind(Op::Exp2M1, t, t, 1);
            if (name == "Exp10") return bind(Op::Exp10, t, t, 1);
            if (name == "Exp10M1") return bind(Op::Exp10M1, t, t, 1);
            if (name == "LogP1") return bind(Op::LogP1, t, t, 1);
            if (name == "Log2P1") return bind(Op::Log2P1, t, t, 1);
            if (name == "Log10P1") return bind(Op::Log10P1, t, t, 1);
        }
        if (matches({0, 2, t, t, t})) {
            if (name == "Atan2Pi") return bind(Op::Atan2Pi, t, t, 2);
            if (native && name == "MinNative") return bind(Op::MinNative, t, t, 2);
            if (native && name == "MaxNative") return bind(Op::MaxNative, t, t, 2);
        }
        if (matches({0, 3, t, t, t, t})) {
            if (name == "Lerp") return bind(Op::Lerp, t, t, 3);
            if (wrapped && name == "ClampNative") return bind(Op::ClampNative, t, t, 3);
        }
    }
    if (primitive && name == "MultiplyAddEstimate" && matches({0, 3, t, t, t, t}))
        return bind(Op::MultiplyAddEstimate, t, t, 3);
    if (name == "Round" && !half) {
        if (matches({0, 1, t, t})) return bind(Op::Round, t, t, 1);
        if (matches({0, 2, t, t, 8})) return bind(Op::Round, t, t, 2, true);
        auto s = sig;
        if (wrapped) {
            for (uint8_t count = 2; count <= 3; ++count) {
                auto mode = sig;
                if (mode.take({0, count}) && value_type(mode, t) && value_type(mode, t) &&
                    (count == 2 || mode.take({8})) &&
                    mode.take({0x11}) && mode.runtime("MidpointRounding") && mode.end())
                    return bind(Op::RoundMode, t, t, count, true);
            }
            return false;
        }
        const bool digits = s.take({0, 3, t, t, 8, 0x11});
        if (!digits) {
            auto other = sig;
            if (other.take({0, 2, t, t, 0x11}) && other.runtime("MidpointRounding") && other.end())
                return bind(Op::RoundMode, t, t, 2, true);
            return false;
        }
        return s.runtime("MidpointRounding") && s.end() && bind(Op::RoundMode, t, t, 3, true);
    }
    // ScaleB and ILogB for Half, Single, Double, MathF and Math require their CoreLib bodies.
    if (native && name == "ScaleB" && matches({0, 2, t, t, 8})) return bind(Op::ScaleB, t, t, 2, true);
    if (native && name == "ILogB" && matches({0, 1, 8, t})) return bind(Op::ILogB, t, 8, 1);
    if (name == "FusedMultiplyAdd" && matches({0, 3, t, t, t, t}))
        return bind(Op::FusedMultiplyAdd, t, t, 3);
    if (matches({0, 1, t, t})) {
        if (name == "ReciprocalEstimate") return bind(Op::ReciprocalEstimate, t, t, 1);
        if (name == "ReciprocalSqrtEstimate") return bind(Op::ReciprocalSqrtEstimate, t, t, 1);
        if (name == "Acos") return bind(Op::Acos, t, t, 1);
        if (name == "Acosh") return bind(Op::Acosh, t, t, 1);
        if (name == "Asin") return bind(Op::Asin, t, t, 1);
        if (name == "Asinh") return bind(Op::Asinh, t, t, 1);
        if (name == "Atan") return bind(Op::Atan, t, t, 1);
        if (name == "Atanh") return bind(Op::Atanh, t, t, 1);
        if (native && name == "BitDecrement") return bind(Op::BitDecrement, t, t, 1);
        if (native && name == "BitIncrement") return bind(Op::BitIncrement, t, t, 1);
        if (name == "Cbrt") return bind(Op::Cbrt, t, t, 1);
        if (name == "Ceiling") return bind(Op::Ceiling, t, t, 1);
        if (name == "Cos") return bind(Op::Cos, t, t, 1);
        if (name == "Cosh") return bind(Op::Cosh, t, t, 1);
        if (name == "Exp") return bind(Op::Exp, t, t, 1);
        if (name == "Floor") return bind(Op::Floor, t, t, 1);
        if (name == "Log") return bind(Op::Log, t, t, 1);
        if (name == "Log10") return bind(Op::Log10, t, t, 1);
        if (name == "Log2") return bind(Op::Log2, t, t, 1);
        if (name == "Sin") return bind(Op::Sin, t, t, 1);
        if (name == "Sinh") return bind(Op::Sinh, t, t, 1);
        if (name == "Sqrt") return bind(Op::Sqrt, t, t, 1);
        if (name == "Tan") return bind(Op::Tan, t, t, 1);
        if (name == "Tanh") return bind(Op::Tanh, t, t, 1);
        if (!half && name == "Truncate") return bind(Op::Truncate, t, t, 1);
    }
    if (matches({0, 2, t, t, t})) {
        if (name == "Atan2") return bind(Op::Atan2, t, t, 2);
        if (native && name == "CopySign") return bind(Op::CopySign, t, t, 2);
        if (!half && name == (primitive ? "Ieee754Remainder" : "IEEERemainder"))
            return bind(Op::IEEERemainder, t, t, 2);
        if (native && name == "MaxNumber") return bind(Op::MaxNumber, t, t, 2);
        if (native && name == "MinNumber") return bind(Op::MinNumber, t, t, 2);
        if (native && name == "MaxMagnitudeNumber") return bind(Op::MaxMagnitudeNumber, t, t, 2);
        if (native && name == "MinMagnitudeNumber") return bind(Op::MinMagnitudeNumber, t, t, 2);
        if (primitive && name == "Hypot") return bind(Op::Hypot, t, t, 2);
        if (name == "Log") return bind(Op::Log, t, t, 2);
        if (native && name == "MaxMagnitude") return bind(Op::MaxMagnitude, t, t, 2);
        if (native && name == "MinMagnitude") return bind(Op::MinMagnitude, t, t, 2);
        if (name == "Pow") return bind(Op::Pow, t, t, 2);
    }
    return false;
}

namespace {
template<class T>
T rounded(T x, uint64_t digits, uint64_t mode) {
    if (digits > (sizeof(T) == 4 ? 6u : 15u))
        throw StorageError{6, "System.ArgumentOutOfRangeException"};
    // The digits overload of Round skips mode dispatch for values that
    // cannot have fractional digits, including infinities and NaNs.
    if (!(std::fabs(x) < (sizeof(T) == 4 ? 1e8 : 1e16))) return x;
    if (mode > 4) argument();
    T scale = 1;
    for (uint64_t i = 0; i < digits; ++i) scale *= 10;
    T v = x * scale;
    switch (mode) {
    case 0: {
        T whole = std::floor(std::fabs(v));
        const auto diff = std::fabs(v) - whole;
        if (diff > T(0.5) || (diff == T(0.5) && std::fmod(whole, T(2)) != 0)) ++whole;
        v = std::copysign(whole, v);
        break;
    }
    case 1: v = std::round(v); break;
    case 2: v = std::trunc(v); break;
    case 3: v = std::floor(v); break;
    case 4: v = std::ceil(v); break;
    }
    return v / scale;
}

template<class T, bool half = false>
Number floating(Op op, const std::vector<Number>& args, Number& second) {
    const auto get = [&](size_t i) {
        T value;
        if constexpr (half) {
            const auto wide = widen_half(static_cast<uint32_t>(args[i].bits));
            std::memcpy(&value, &wide, sizeof(wide));
        } else std::memcpy(&value, &args[i].bits, sizeof(T));
        return value;
    };
    const auto pack = [](T value) {
        Number result{sizeof(T) == 4 ? Kind::F32 : Kind::F64, 0};
        std::memcpy(&result.bits, &value, sizeof(T));
        if constexpr (half) return Number{Kind::HalfBits, narrow_half(static_cast<uint32_t>(result.bits))};
        else return result;
    };
    if constexpr (half) {
        // Adjacent values and exponent classes are specific to the binary16 encoding.
        const auto bits = args[0].bits;
        const auto magnitude = bits & 0x7fffu;
        switch (op) {
        case Op::Abs: return {Kind::HalfBits, magnitude};
        case Op::CopySign: return {Kind::HalfBits, magnitude | (args[1].bits & 0x8000u)};
        case Op::Positive: return args[0];
        case Op::Negate: return {Kind::HalfBits, bits ^ 0x8000u};
        case Op::IsNormal: return {Kind::I32, magnitude >= 0x400 && magnitude < 0x7c00};
        case Op::IsSubnormal: return {Kind::I32, magnitude && magnitude < 0x400};
        case Op::BitIncrement: case Op::BitDecrement: {
            const bool up = op == Op::BitIncrement;
            if (magnitude > 0x7c00 || bits == (up ? 0x7c00u : 0xfc00u)) return args[0];
            if (!magnitude) return {Kind::HalfBits, up ? 1u : 0x8001u};
            return {Kind::HalfBits, up == (bits < 0x8000) ? bits + 1 : bits - 1};
        }
        default: break;
        }
    }
    const T x = get(0);
    const T y = args.size() > 1 && args[1].kind != Kind::I32 ? get(1) : T(0);
    constexpr auto pi = static_cast<T>(3.1415926535897932384626433832795);
    constexpr auto inf = std::numeric_limits<T>::infinity();
    switch (op) {
    case Op::Positive: return args[0];
    case Op::Negate: return pack(-x);
    case Op::Increment: return pack(x + T(1));
    case Op::Decrement: return pack(x - T(1));
    case Op::Add: return pack(x + y);
    case Op::Subtract: return pack(x - y);
    case Op::Multiply: return pack(x * y);
    case Op::Divide: return pack(x / y);
    case Op::Modulus: return pack(std::fmod(x, y));
    case Op::Equal: return {Kind::I32, x == y};
    case Op::NotEqual: return {Kind::I32, x != y};
    case Op::Less: return {Kind::I32, x < y};
    case Op::Greater: return {Kind::I32, x > y};
    case Op::LessEqual: return {Kind::I32, x <= y};
    case Op::GreaterEqual: return {Kind::I32, x >= y};
    case Op::IsFinite: return {Kind::I32, std::isfinite(x)};
    case Op::IsInfinity: return {Kind::I32, std::isinf(x)};
    case Op::IsNaN: return {Kind::I32, std::isnan(x)};
    case Op::IsRealNumber: return {Kind::I32, !std::isnan(x)};
    case Op::IsInteger: return {Kind::I32, std::isfinite(x) && std::trunc(x) == x};
    case Op::IsEvenInteger: return {Kind::I32, std::isfinite(x) && std::fmod(x, T(2)) == 0};
    case Op::IsOddInteger: return {Kind::I32, std::isfinite(x) && std::fmod(std::fabs(x), T(2)) == 1};
    case Op::IsNegative: return {Kind::I32, std::signbit(x)};
    case Op::IsPositive: return {Kind::I32, !std::signbit(x)};
    case Op::IsPositiveInfinity: return {Kind::I32, x == inf};
    case Op::IsNegativeInfinity: return {Kind::I32, x == -inf};
    case Op::IsNormal: return {Kind::I32, std::isnormal(x)};
    case Op::IsSubnormal: return {Kind::I32, std::fpclassify(x) == FP_SUBNORMAL};
    case Op::IsPow2: {
        int exponent;
        return {Kind::I32, std::isfinite(x) && std::frexp(x, &exponent) == T(0.5)};
    }
    case Op::DegreesToRadians: return pack((x * pi) / T(180));
    case Op::RadiansToDegrees: return pack((x * T(180)) / pi);
    case Op::ExpM1: return pack(std::exp(x) - T(1));
    case Op::Exp2: return pack(std::exp2(x));
    case Op::Exp2M1: return pack(std::exp2(x) - T(1));
    case Op::Exp10: return pack(std::pow(T(10), x));
    case Op::Exp10M1: return pack(std::pow(T(10), x) - T(1));
    case Op::LogP1: return pack(std::log(T(1) + x));
    case Op::Log2P1: return pack(std::log2(T(1) + x));
    case Op::Log10P1: return pack(std::log10(T(1) + x));
    case Op::Lerp: return pack(x * (T(1) - get(2)) + y * get(2));
    case Op::MinNative: return x < y ? args[0] : args[1];
    case Op::MaxNative: return x > y ? args[0] : args[1];
    case Op::ClampNative: {
        if (y > get(2)) argument();
        const auto lower = x > y ? x : y;
        return pack(lower < get(2) ? lower : get(2));
    }
    case Op::RootN: {
        const auto n = interp::signed_bits(static_cast<uint32_t>(args[1].bits));
        if (!n || (x < 0 && !(n & 1))) return pack(std::numeric_limits<T>::quiet_NaN());
        T root = std::fabs(x);
        if (n == 2 || n == -2) root = std::sqrt(root);
        else if (n == 3 || n == -3) root = std::cbrt(root);
        else root = std::pow(root, T(1) / std::fabs(static_cast<T>(n)));
        if (n < 0) root = T(1) / root;
        return pack((n & 1) ? std::copysign(root, x) : root);
    }
    case Op::AsinPi: return pack(std::asin(x) / pi);
    case Op::AcosPi: return pack(std::acos(x) / pi);
    case Op::AtanPi: return pack(std::atan(x) / pi);
    case Op::Atan2Pi: return pack(std::atan2(x, y) / pi);
    case Op::SinPi: case Op::CosPi: case Op::TanPi: case Op::SinCosPi: {
        // Reduce in half turns before multiplying by pi. Integers and
        // half-integers then have exact zeros, including the pole signs.
        const T phase = std::fmod(std::fabs(x), T(2));
        const T fraction = phase >= 1 ? phase - T(1) : phase;
        const T folded = fraction > T(0.5) ? T(1) - fraction : fraction;
        const T angle = folded * pi;
        T sine = fraction == T(0.5) ? T(1) : std::sin(angle);
        T cosine = fraction == T(0.5) ? T(0) : std::cos(angle);
        if (phase >= 1 && fraction != 0) sine = -sine;
        if (std::signbit(x)) sine = -sine;
        if (phase > T(0.5) && phase < T(1.5)) cosine = -cosine;
        if (op == Op::CosPi) return pack(cosine);
        if (op == Op::TanPi) {
            if (fraction == T(0.5)) return pack(std::copysign(inf, sine));
            if (fraction == T(0.25) || fraction == T(0.75))
                return pack(std::copysign(T(1), sine / cosine));
            return pack(sine / cosine);
        }
        if (op == Op::SinCosPi) second = pack(cosine);
        return pack(sine);
    }
    case Op::Hypot: return pack(std::hypot(x, y));
    case Op::Abs: return pack(std::fabs(x));
    case Op::SinCos:
        second = pack(std::cos(x));
        return pack(std::sin(x));
    // Use the portable division fallback. Hardware reciprocal estimates
    // differ between processors and do not promise identical low bits.
    case Op::ReciprocalEstimate: case Op::ReciprocalSqrtEstimate:
#if defined(_M_X64) || defined(__SSE__) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
        // Single follows the architecture's reciprocal estimates. Double
        // and targets without SSE retain the portable division path.
        if constexpr (std::is_same_v<T, float> && !half) {
            const auto value = _mm_set_ss(x);
            return pack(_mm_cvtss_f32(op == Op::ReciprocalEstimate ? _mm_rcp_ss(value) : _mm_rsqrt_ss(value)));
        } else
#endif
        {
            return pack(op == Op::ReciprocalEstimate ? T(1) / x : T(1) / std::sqrt(x));
        }
    case Op::Sign:
        if (std::isnan(x)) throw StorageError{6, "System.ArithmeticException"};
        return {Kind::I32, x < 0 ? UINT32_MAX : uint32_t(x > 0)};
    case Op::Clamp:
        if (y > get(2)) argument();
        return x < y ? args[1] : x > get(2) ? args[2] : args[0];
    case Op::Max: case Op::Min: case Op::MaxMagnitude: case Op::MinMagnitude:
    case Op::MaxNumber: case Op::MinNumber: case Op::MaxMagnitudeNumber: case Op::MinMagnitudeNumber: {
        const bool number = op == Op::MaxNumber || op == Op::MinNumber ||
                            op == Op::MaxMagnitudeNumber || op == Op::MinMagnitudeNumber;
        if (std::isnan(x)) return number && !std::isnan(y) ? args[1] : args[0];
        if (std::isnan(y)) return number ? args[0] : args[1];
        const bool maximum = op == Op::Max || op == Op::MaxMagnitude ||
                             op == Op::MaxNumber || op == Op::MaxMagnitudeNumber;
        const bool magnitude = op == Op::MaxMagnitude || op == Op::MinMagnitude ||
                               op == Op::MaxMagnitudeNumber || op == Op::MinMagnitudeNumber;
        const T a = magnitude ? std::fabs(x) : x, b = magnitude ? std::fabs(y) : y;
        const bool first = a == b ? !std::signbit(x) : a > b;
        return first == maximum ? args[0] : args[1];
    }
    case Op::Round: return pack(rounded(x, args.size() == 2 ? args[1].bits : 0, 0));
    case Op::RoundMode:
        if (args.size() == 2 && args.back().bits > 4) argument();
        return pack(rounded(x, args.size() == 3 ? args[1].bits : 0, args.back().bits));
    case Op::ScaleB: return pack(std::ldexp(x, interp::signed_bits(static_cast<uint32_t>(args[1].bits))));
    case Op::ILogB:
        return {Kind::I32, static_cast<uint32_t>(x == 0 ? INT32_MIN :
                !std::isfinite(x) ? INT32_MAX : std::ilogb(x))};
    case Op::BitIncrement: case Op::BitDecrement:
        return std::isnan(x) ? args[0] : pack(std::nextafter(x, op == Op::BitIncrement ? inf : -inf));
    case Op::Log:
        if (args.size() == 1) return pack(std::log(x));
        if (std::isnan(x)) return args[0];
        if (std::isnan(y)) return args[1];
        if (y == 1 || (x != 1 && (y == 0 || y == inf))) return pack(std::numeric_limits<T>::quiet_NaN());
        return pack(std::log(x) / std::log(y));
    case Op::FusedMultiplyAdd: case Op::MultiplyAddEstimate: return pack(std::fma(x, y, get(2)));
    case Op::Atan2: return pack(std::atan2(x, y));
    case Op::CopySign: return pack(std::copysign(x, y));
    case Op::IEEERemainder: return pack(std::remainder(x, y));
    case Op::Acos: return pack(std::acos(x));
    case Op::Acosh: return pack(std::acosh(x));
    case Op::Asin: return pack(std::asin(x));
    case Op::Asinh: return pack(std::asinh(x));
    case Op::Atan: return pack(std::atan(x));
    case Op::Atanh: return pack(std::atanh(x));
    case Op::Cbrt: return pack(std::cbrt(x));
    case Op::Ceiling: return pack(std::ceil(x));
    case Op::Cos: return pack(std::cos(x));
    case Op::Cosh: return pack(std::cosh(x));
    case Op::Exp: return pack(std::exp(x));
    case Op::Floor: return pack(std::floor(x));
    case Op::Log10: return pack(std::log10(x));
    case Op::Log2: return pack(std::log2(x));
    case Op::Sin: return pack(std::sin(x));
    case Op::Sinh: return pack(std::sinh(x));
    case Op::Sqrt: return pack(std::sqrt(x));
    case Op::Tan: return pack(std::tan(x));
    case Op::Tanh: return pack(std::tanh(x));
    case Op::Truncate: return pack(std::trunc(x));
    case Op::Pow: return pack(std::pow(x, y));
    default: throw StorageError{3, "unknown floating Math operation"};
    }
}
}  // namespace

Number nfloat_instance(NFloatOp op, Number receiver, Number argument_value) {
    if (op == NFloatOp::Construct) {
        const auto value = argument_value.kind == native_float_kind ? argument_value :
            numeric_unary(sizeof(NativeFloat) == 4 ? 0x6b : 0x6c, argument_value);
        return {Kind::NFloatBits, value.bits};
    }
    if (op == NFloatOp::Value) {
        if constexpr (sizeof(NativeFloat) == 4) return numeric_unary(0x6c, {Kind::F32, receiver.bits});
        return {Kind::F64, receiver.bits};
    }
    if (op == NFloatOp::Hash) {
        // Normalize both signed zeros and every NaN payload before folding.
        constexpr uint64_t infinity = sizeof(NativeFloat) == 4 ? 0x7f800000u : 0x7ff0000000000000ull;
        const auto abs = receiver.bits & (sizeof(NativeFloat) == 4 ? 0x7fffffffu : 0x7fffffffffffffffull);
        const uint64_t bits = abs == 0 ? 0 : abs > infinity ? infinity : receiver.bits;
        return {Kind::I32, static_cast<uint32_t>(bits ^ (bits >> 32))};
    }
    if (op == NFloatOp::EqualsObject) return {Kind::I32, 0};
    if (op == NFloatOp::CompareObject) {
        if (argument_value.bits) argument();
        return {Kind::I32, 1};
    }
    NativeFloat a, b;
    std::memcpy(&a, &receiver.bits, sizeof(a));
    std::memcpy(&b, &argument_value.bits, sizeof(b));
    const int order = std::isnan(a) ? (std::isnan(b) ? 0 : -1) :
                      std::isnan(b) ? 1 : (a > b) - (a < b);
    if (op == NFloatOp::Compare) return {Kind::I32, static_cast<uint32_t>(order)};
    if (op == NFloatOp::Equals) return {Kind::I32, order == 0};
    throw StorageError{3, "invalid native float operation"};
}

Type scalar_address(uint8_t tag) {
    if (tag == half_tag) return {Kind::NativeAddress, 0x101};
    if (tag >= 10) return {Kind::NativeAddress, tag >= 12 ? uint32_t{tag} : 0u};
    return {Kind::ByRef, tag == 8 ? 0u : uint32_t{tag}};
}

uint32_t scalar_instance(const Call& call, Number self, Number other, const Storage& storage) {
    const auto tag = scalar_member_tag(call);
    using F = ScalarMember;
    const auto op = scalar_member(call);
    if (op == F::Code) return tag + 1u;
    if (op == F::CompareObject || op == F::EqualsObject) {
        if (!other.bits) return op == F::CompareObject;
        constexpr Kind boxes[] = {Kind::Boolean, Kind::Character, Kind::I8, Kind::U8, Kind::I16, Kind::U16,
                                  Kind::I32, Kind::U32, Kind::I64, Kind::U64, Kind::F32, Kind::F64};
        const auto id = static_cast<uint32_t>(other.bits);
        const auto kind = tag == half_tag ? Kind::HalfBits : boxes[tag - 2];
        if (other.kind != Kind::Object || !storage.boxed(id, kind)) {
            if (op == F::CompareObject) argument();
            return 0;
        }
        other.bits = tag >= 10 && tag != half_tag ? storage.unbox_i64(id, kind) :
                                  static_cast<uint32_t>(storage.unbox(id, kind));
    }
    int order;
    if (tag >= 12) {
        const auto value = [tag](uint64_t raw) {
            if (tag == half_tag) raw = widen_half(static_cast<uint32_t>(raw));
            if (tag != 13) raw = numeric_unary(0x6c, {Kind::F32, raw}).bits;
            double d;
            std::memcpy(&d, &raw, sizeof d);
            return d;
        };
        const auto x = value(self.bits), y = value(other.bits);
        if (op == F::Hash) {
            const uint64_t infinity = tag == half_tag ? 0x7c00u : tag == 12 ? 0x7f800000u : 0x7ff0000000000000ull;
            const auto bits = x == 0 ? 0 : std::isnan(x) ? infinity : self.bits;
            return static_cast<uint32_t>(bits ^ (bits >> 32));
        }
        order = std::isnan(x) ? (std::isnan(y) ? 0 : -1) : std::isnan(y) ? 1 : (x > y) - (x < y);
    } else {
        if (op == F::Hash) return static_cast<uint32_t>(self.bits ^ (self.bits >> 32));
        // Narrow signed values are sign-extended on the CLI evaluation stack.
        if (tag >= 4 && tag <= 7 && op != F::Equals && op != F::EqualsObject)
            return static_cast<uint32_t>(self.bits - other.bits);
        const uint64_t sign = tag == 8 ? 1ull << 31 : tag == 10 ? 1ull << 63 : 0;
        const auto x = self.bits ^ sign, y = other.bits ^ sign;
        order = (x > y) - (x < y);
    }
    return op == F::Compare || op == F::CompareObject ? static_cast<uint32_t>(order) : order == 0;
}

namespace {

// Try both enclosing decimals, nearest first. At exact powers of two the
// binary16 rounding interval can be wider on one side. All finite binary16
// magnitudes are multiples of 2^-24, so the scaled ratios fit in uint64_t.
uint64_t half_decimal(double value, uint64_t bits) {
    const uint64_t units = static_cast<uint64_t>(std::abs(value) * 16777216.0);
    uint64_t scale = 10000;
    uint64_t divisor = 1;
    while (units * divisor < (scale << 24)) {
        if (scale > 1) scale /= 10;
        else divisor *= 10;
    }
    for (int precision = 1; precision <= 5; ++precision) {
        const uint64_t numerator = units * divisor, denominator = scale << 24;
        const auto lower = numerator / denominator;
        const auto twice = (numerator % denominator) * 2;
        const bool up = twice > denominator || (twice == denominator && (lower & 1));
        for (const bool increment : {up, !up}) {
            const auto magnitude = static_cast<double>((lower + increment) * scale) / static_cast<double>(divisor);
            const auto rounded = std::copysign(magnitude, value);
            uint64_t candidate;
            std::memcpy(&candidate, &rounded, sizeof candidate);
            if (narrow_half(candidate) == bits) return candidate;
        }
        if (scale > 1) scale /= 10;
        else divisor *= 10;
    }
    throw StorageError{3, "binary16 decimal conversion failed"};
}

}  // namespace

std::u16string scalar_text(uint8_t tag, Number number, std::u16string_view format) {
    if (tag < 12)
        return interpolation_scalar(static_cast<uint32_t>(Interpolation::Scalar) + tag, number, format);
    auto raw = tag == half_tag ? uint64_t{widen_half(static_cast<uint32_t>(number.bits))} : number.bits;
    if (tag != 13) raw = numeric_unary(0x6c, {Kind::F32, raw}).bits;
    double value;
    std::memcpy(&value, &raw, sizeof value);
    const auto code = format.empty() ? u'G' : format.front();
    const bool lower = code >= u'a' && code <= u'z';
    const auto upper = lower ? code - 32 : code;
    if (!std::isfinite(value)) return builder_scalar(13, raw);
    const bool general = upper == u'G', scientific = upper == u'E';
    int precision = format.size() > 1 || general ? 0 : scientific ? 6 : 2;
    for (size_t i = 1; i < format.size(); ++i) {
        if (format[i] < u'0' || format[i] > u'9' || precision > 99)
            throw StorageError{5, "unsupported floating precision"};
        precision = precision * 10 + (format[i] - u'0');
    }
    if ((general && !precision) || upper == u'R') {
        if (tag == half_tag && value != 0) raw = half_decimal(value, number.bits);
        auto text = tag == half_tag ? builder_scalar(13, raw) : builder_scalar(tag, number.bits);
        if (lower) std::replace(text.begin(), text.end(), u'E', u'e');
        return text;
    }
    if (!general && !scientific && upper != u'F' && upper != u'N') {
        if (upper >= u'A' && upper <= u'Z' && upper != u'C' && upper != u'P')
            throw StorageError{6, "System.FormatException"};
        throw StorageError{5, "unsupported floating format"};
    }
    char buffer[1320]; // sign, 309 integral digits, point and at most 999 fractional digits
    const auto style = scientific ? std::chars_format::scientific :
                       general ? std::chars_format::general : std::chars_format::fixed;
    const auto end = std::to_chars(buffer, buffer + sizeof(buffer), value, style, precision);
    if (end.ec != std::errc{}) throw StorageError{5, "floating formatting failed"};
    std::u16string text(buffer, end.ptr);
    const auto exponent = text.find(u'e');
    if (exponent != std::u16string::npos) {
        if (!lower) text[exponent] = u'E';
        // The E format pads the exponent to three digits, G uses two.
        const auto width = scientific ? 3u : 2u;
        const auto length = text.size() - exponent - 2;
        if (length < width) text.insert(exponent + 2, width - length, u'0');
    }
    if (upper == u'N') {
        const auto point = text.find(u'.');
        const size_t sign = text.front() == u'-' ? 1 : 0;
        for (size_t i = point == std::u16string::npos ? text.size() : point; i > sign + 3; i -= 3)
            text.insert(i - 3, 1, u',');
    }
    return text;
}

std::u16string nfloat_format(uint64_t bits, std::u16string_view spec) {
    return scalar_text(sizeof(NativeFloat) == 4 ? 12 : 13, {native_float_kind, bits}, spec);
}

Number trig_internal_call(std::string_view name, Number input, Number& second) {
    if ((name != "Sin" && name != "Cos" && name != "SinCos") ||
        (input.kind != Kind::F32 && input.kind != Kind::F64))
        throw StorageError{3, "invalid trigonometric InternalCall"};
    const auto op = name == "Sin" ? Op::Sin : name == "Cos" ? Op::Cos : Op::SinCos;
    return input.kind == Kind::F32 ? floating<float>(op, {input}, second) :
                                     floating<double>(op, {input}, second);
}

Number math_scalar(const Call& call, const std::vector<Number>& args, Number& second) {
    const auto tag = static_cast<uint8_t>(call.id);
    const auto op = static_cast<Op>((call.id >> 8) & 255);
    if (tag == generic_number_tag) {
        return generic_conversion(op, static_cast<uint8_t>(call.id >> 16), static_cast<uint8_t>(call.id >> 24),
                                  args.at(0));
    }
    if (tag == native_tag) {
        if (op == Op::NativeSize) return {Kind::I32, sizeof(NativeFloat)};
        if (op == Op::NativeConstant) {
            Number result{Kind::NFloatBits, 0};
            const auto value = native_constants[call.id >> 16].value;
            std::memcpy(&result.bits, &value, sizeof(value));
            return result;
        }
        if (op == Op::ToNative || op == Op::ToNativeUnsigned) {
            auto input = args[0];
            if (input.kind == Kind::HalfBits)
                input = {Kind::F32, widen_half(static_cast<uint32_t>(input.bits))};
            if (op == Op::ToNativeUnsigned) input = numeric_unary(0x76, input);
            if (input.kind != native_float_kind)
                input = numeric_unary(sizeof(NativeFloat) == 4 ? 0x6b : 0x6c, input);
            return {Kind::NFloatBits, input.bits};
        }
        if (op == Op::FromNative) return numeric_unary(call.id >> 16, {native_float_kind, args[0].bits});
        if (op == Op::NarrowNative) {
            return generic_conversion(Op::GenericSaturating, sizeof(NativeFloat) == 4 ? 12 : 13,
                                      static_cast<uint8_t>(call.id >> 16), {native_float_kind, args[0].bits});
        }
        if (op == Op::FromNativeHalf)
            return {Kind::HalfBits, sizeof(NativeFloat) == 4 ? narrow_half(static_cast<uint32_t>(args[0].bits))
                                                            : narrow_half(args[0].bits)};
        auto result = floating<NativeFloat>(op, args, second);
        if (op == Op::SinCos || op == Op::SinCosPi) second.kind = Kind::NFloatBits;
        if (result.kind == native_float_kind) result.kind = Kind::NFloatBits;
        return result;
    }
    if (tag == half_tag) {
        if (op == Op::Constant) return {Kind::HalfBits, call.id >> 16};
        if (op == Op::FromHalfWide || op == Op::FromHalfWideChecked) {
            const auto bits = static_cast<uint32_t>(args[0].bits);
            const Number wide{Kind::F32, widen_half(bits)};
            const auto kind = call.signature.result.kind;
            const bool sign = kind == Kind::Int128Bits;
            // All finite Half magnitudes fit in 64 bits. Only infinity needs
            // a saturation endpoint specific to the full 128-bit width.
            if (op == Op::FromHalfWide && (bits & 0x7fff) == 0x7c00) {
                const bool positive = bits == 0x7c00;
                const auto limit = sign ? uint64_t{1} << 63 : 0;
                second = {Kind::I64, positive ? limit - 1 : limit};
                return {kind, positive ? UINT64_MAX : 0};
            }
            const auto convert = op == Op::FromHalfWide ? (sign ? 0x6a : 0x6e) : (sign ? 0xb9 : 0xba);
            const auto low = numeric_unary(convert, wide).bits;
            second = {Kind::I64, sign && low > INT64_MAX ? UINT64_MAX : 0};
            return {kind, low};
        }
        return floating<float, true>(op, args, second);
    }
    if (tag == 12) return floating<float>(op, args, second);
    if (tag == 13) return floating<double>(op, args, second);
    return integral(op, tag, call.signature.result.kind, args, second);
}

#include "vm/typed/named_floating.inc"

// Constrained INumber<int> calls still use the generic numeric adapter.
// They do not bind ordinary Int32 or Math MemberRefs.
Number generic_number::integer_order(Op op, Number first, Number second, Number third) {
    using Operation = novaclr::vm::typed::Op;
    Operation operation;
    switch (op) {
    case Op::Abs: operation = Operation::Abs; break;
    case Op::CopySign: operation = Operation::CopySign; break;
    case Op::Clamp: case Op::ClampNative: operation = Operation::Clamp; break;
    case Op::Min: case Op::MinNative: case Op::MinNumber: operation = Operation::Min; break;
    case Op::Max: case Op::MaxNative: case Op::MaxNumber: operation = Operation::Max; break;
    case Op::Sign: operation = Operation::Sign; break;
    default: throw StorageError{3, "invalid generic integer operation"};
    }
    Number extra{};
    return integral(operation, 8, Kind::I32, {first, second, third}, extra);
}

Number generic_number::convert_hook(bool checked, bool saturating, uint8_t src, uint8_t dst, Number input) {
    using Conversion = novaclr::vm::typed::Op;
    const auto op = checked ? Conversion::GenericChecked :
                    saturating ? Conversion::GenericSaturating : Conversion::GenericTruncating;
    return generic_conversion(op, src, dst, input);
}

}  // namespace novaclr::vm::typed
