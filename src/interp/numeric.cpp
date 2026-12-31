#include "slot_machine.h"

#include "base/floating.h"

#include <cmath>
#include <limits>

namespace novaclr::interp {
namespace {

using ir::Kind;
using ir::Numeric;
using std::uint32_t;
using std::uint64_t;

constexpr NumericResult overflow{0, NumericFault::Overflow};

constexpr NumericResult success(uint64_t bits) noexcept {
    return {bits, NumericFault::None};
}

template<class Word>
NumericResult binary(Numeric op, Word left, Word right) {
    constexpr Word maximum = std::numeric_limits<Word>::max();
    constexpr Word sign = maximum / 2 + 1;
    switch (op) {
    case Numeric::AddOvfUn:
        return left > maximum - right ? overflow : success(left + right);
    case Numeric::SubOvfUn:
        return left < right ? overflow : success(left - right);
    case Numeric::MulOvfUn:
        return left && right > maximum / left ? overflow : success(left * right);
    case Numeric::Div: case Numeric::DivUn:
    case Numeric::Rem: case Numeric::RemUn:
        break;
    default:
        throw Failure{Error::InternalError, "invalid binary numeric operation"};
    }
    if (!right) return {0, NumericFault::DivideByZero};
    if (op == Numeric::DivUn) return success(left / right);
    if (op == Numeric::RemUn) return success(left % right);
    // CoreCLR win-x64 raises OverflowException for both div and rem here.
    // Magnitudes keep all C++ arithmetic unsigned even at the signed minimum.
    if (left == sign && right == maximum) return overflow;
    const Word a = (left & sign) ? Word{0} - left : left;
    const Word b = (right & sign) ? Word{0} - right : right;
    const Word magnitude = op == Numeric::Div ? a / b : a % b;
    const Word sign_source = op == Numeric::Div ? left ^ right : left;
    return success((sign_source & sign) ? Word{0} - magnitude : magnitude);
}

struct Target {
    unsigned width;
    bool is_signed;
};

Target destination(Numeric op) {
    constexpr auto native_width = std::numeric_limits<std::uintptr_t>::digits;
    switch (op) {
    case Numeric::ConvOvfI1: case Numeric::ConvOvfI1Un: return {8, true};
    case Numeric::ConvOvfU1: case Numeric::ConvOvfU1Un: return {8, false};
    case Numeric::ConvOvfI2: case Numeric::ConvOvfI2Un: return {16, true};
    case Numeric::ConvOvfU2: case Numeric::ConvOvfU2Un: return {16, false};
    case Numeric::ConvOvfI4: case Numeric::ConvOvfI4Un: return {32, true};
    case Numeric::ConvOvfU4: case Numeric::ConvOvfU4Un: return {32, false};
    case Numeric::ConvOvfI8: case Numeric::ConvOvfI8Un: return {64, true};
    case Numeric::ConvOvfU8: case Numeric::ConvOvfU8Un: return {64, false};
    case Numeric::ConvOvfI: case Numeric::ConvOvfIUn: return {native_width, true};
    case Numeric::ConvOvfU: case Numeric::ConvOvfUUn: return {native_width, false};
    default: throw Failure{Error::InternalError, "invalid checked numeric conversion"};
    }
}

NumericResult narrow(Target target, uint64_t magnitude, bool negative) noexcept {
    const auto sign = uint64_t{1} << (target.width - 1);
    if (negative) {
        if (!target.is_signed || magnitude > sign) return overflow;
    } else if (magnitude > (target.is_signed ? sign - 1 : sign + (sign - 1))) {
        return overflow;
    }
    const auto bits = negative ? uint64_t{0} - magnitude : magnitude;
    // Small signed CLI results are sign-extended to i4. The upper half
    // of that canonical i4 slot stays clear even for a negative result.
    return success(target.width <= 32 ? static_cast<uint32_t>(bits) : bits);
}

template<class Word>
NumericResult convert_integer(Numeric op, Word value) {
    constexpr Word sign = Word{1} << (std::numeric_limits<Word>::digits - 1);
    const bool negative = op < Numeric::ConvOvfI1Un && (value & sign);
    return narrow(destination(op), negative ? Word{0} - value : value, negative);
}

template<class Float>
NumericResult convert_real(Numeric op, uint64_t bits) {
#if defined(_M_X64) || defined(__x86_64__)
    const floating::FloatingEnvironment environment;
#endif
    const auto value = floating::unpack<Float>(bits);
    if (!std::isfinite(value)) return overflow;
    if (op == Numeric::Ckfinite) return success(floating::pack(value));

    // CLI checks the integer after truncation. In particular, -0.9 fits u1.
    // 2^64 is exactly representable in either format. Guard the cast before
    // narrowing, even when the unsigned maximum rounds up at this precision.
    const auto integer = std::trunc(value);
    const auto magnitude = integer < 0 ? -integer : integer;
    if (magnitude >= 0x1p64) return overflow;
    return narrow(destination(op), static_cast<uint64_t>(magnitude), integer < 0);
}

}  // namespace

NumericResult numeric(ir::Numeric op, ir::Kind source, uint64_t left, uint64_t right) {
    if (ir::numeric_result(op, source) == Kind::Void) {
        throw Failure{Error::InternalError, "invalid numeric site signature"};
    }
    const bool two = ir::numeric_inputs(op) == 2;
    switch (source) {
    case Kind::I32:
        return two ? binary(op, static_cast<uint32_t>(left), static_cast<uint32_t>(right))
                   : convert_integer(op, static_cast<uint32_t>(left));
    case Kind::NativeInt:
        if (op == Numeric::MulOvfUnNativeI32) {
            return binary(Numeric::MulOvfUn, static_cast<std::uintptr_t>(left),
                          static_cast<std::uintptr_t>(static_cast<uint32_t>(right)));
        }
        return two ? binary(op, static_cast<std::uintptr_t>(left), static_cast<std::uintptr_t>(right))
                   : convert_integer(op, static_cast<std::uintptr_t>(left));
    case Kind::I64:
        return two ? binary(op, left, right) : convert_integer(op, left);
    case Kind::F32:
        return convert_real<float>(op, left);
    case Kind::F64:
        return convert_real<double>(op, left);
    default:
        throw Failure{Error::InternalError, "invalid numeric operand kind"};
    }
}

}  // namespace novaclr::interp
