#ifndef NOVACLR_VM_TYPED_COMPLEX_VALUE_H
#define NOVACLR_VM_TYPED_COMPLEX_VALUE_H

#include "vm/typed/complex_bind.h"
#include "vm/typed/half_bits.h"
#include "vm/typed/math_scalar.h"
#include "vm/typed/nfloat.h"

#include <cmath>
#include <complex>
#include <cstring>
#include <limits>

namespace novaclr::vm::typed::complex_number {

using Pair = std::complex<double>;

inline double unpack(uint64_t bits) {
    double value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}
inline uint64_t pack(double value) {
    uint64_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

inline Pair constant(uint32_t id) {
    constexpr double infinity = std::numeric_limits<double>::infinity();
    const double nan = -std::numeric_limits<double>::quiet_NaN();
    switch (static_cast<Field>(id)) {
    case Field::Zero: return {};
    case Field::One: return {1, 0};
    case Field::ImaginaryOne: return {0, 1};
    case Field::Infinity: return {infinity, infinity};
    case Field::NaN: return {nan, nan};
    default: throw StorageError{3, "invalid complex field"};
    }
}

inline bool query(Op op, Pair z) {
    const auto x = z.real(), y = z.imag();
    const bool integer = y == 0 && std::isfinite(x) && x == std::trunc(x);
    switch (op) {
    case Op::ComplexNumber: return x != 0 && y != 0;
    case Op::ImaginaryNumber: return x == 0 && !std::isnan(y);
    case Op::RealNumber: return y == 0 && !std::isnan(x);
    case Op::Finite: return std::isfinite(x) && std::isfinite(y);
    case Op::Infinity: return std::isinf(x) || std::isinf(y);
    case Op::NaN: return (std::isnan(x) || std::isnan(y)) && !std::isinf(x) && !std::isinf(y);
    case Op::Normal: return std::isnormal(x) && (y == 0 || std::isnormal(y));
    case Op::Subnormal: return std::fpclassify(x) == FP_SUBNORMAL || std::fpclassify(y) == FP_SUBNORMAL;
    case Op::Positive: return y == 0 && !std::signbit(x);
    case Op::Negative: return y == 0 && std::signbit(x);
    case Op::PositiveInfinity: return y == 0 && std::isinf(x) && x > 0;
    case Op::NegativeInfinity: return y == 0 && std::isinf(x) && x < 0;
    case Op::Integer: return integer;
    case Op::Even: return integer && std::fmod(x, 2) == 0;
    case Op::Odd: return integer && std::fmod(x, 2) != 0;
    default: throw StorageError{3, "invalid complex query"};
    }
}

// Use the ratio of the smaller to the larger denominator component. Do
// not square the denominator: even 1e200 / (1e200 + i) is representable.
inline Pair divide(Pair a, Pair b, bool real_numerator = false) {
    const auto x = a.real(), y = a.imag(), u = b.real(), v = b.imag();
    if (std::abs(v) < std::abs(u)) {
        const auto ratio = v / u, denominator = u + v * ratio;
        if (real_numerator) return {x / denominator, -x * ratio / denominator};
        return {(x + y * ratio) / denominator, (y - x * ratio) / denominator};
    }
    const auto ratio = u / v, denominator = v + u * ratio;
    if (real_numerator) return {x * ratio / denominator, -x / denominator};
    return {(y + x * ratio) / denominator, (-x + y * ratio) / denominator};
}

inline Pair scale(Pair a, double k, bool quotient) {
    const auto x = a.real(), y = a.imag();
    const double nan = -std::numeric_limits<double>::quiet_NaN();
    if (quotient && k == 0) return {nan, nan};
    const auto apply = [=](double n) { return quotient ? n / k : n * k; };
    return {std::isfinite(y) ? apply(x) : nan, std::isfinite(x) ? apply(y) : nan};
}

inline Pair root(Pair z) {
    const auto x = z.real(), y = z.imag();
    if (y == 0 && !std::isnan(x)) return x < 0 ? Pair{0, std::sqrt(-x)} : Pair{std::sqrt(x), 0};
    if (std::isinf(y)) return {std::abs(y), y};
    const bool large = std::abs(x) > std::numeric_limits<double>::max() / 3 ||
                       std::abs(y) > std::numeric_limits<double>::max() / 3;
    const auto a = large ? x * 0.25 : x;
    const auto b = large ? y * 0.25 : y;
    const auto t = std::sqrt((std::hypot(a, b) + std::abs(a)) * 0.5);
    const auto other = b / (2 * t);
    const Pair result = a >= 0 ? Pair{t, other} : Pair{std::abs(other), b < 0 ? -t : t};
    return large ? result * 2.0 : result;
}

inline Pair polar(double radius, double phase) {
    return {radius * std::cos(phase), radius * std::sin(phase)};
}

inline Pair calculate(Op op, Pair a, Pair b, bool first_real, bool second_real) {
    const auto x = a.real(), y = a.imag(), u = b.real(), v = b.imag();
    switch (op) {
    case Op::Construct: return {x, u};
    case Op::Polar: return polar(x, u);
    case Op::Plus: return a;
    case Op::Minus: return {-x, -y};
    case Op::Increment: return {x + 1, y};
    case Op::Decrement: return {x - 1, y};
    case Op::Conjugate: return {x, -y};
    case Op::Add: return {x + u, first_real ? v : second_real ? y : y + v};
    case Op::Subtract: return {x - u, first_real ? -v : second_real ? y : y - v};
    case Op::Multiply:
        if (first_real) return scale(b, x, false);
        if (second_real) return scale(a, u, false);
        return {x * u - y * v, y * u + x * v};
    case Op::Divide: return second_real ? scale(a, u, true) : divide(a, b, first_real);
    case Op::Reciprocal: return x == 0 && y == 0 ? Pair{} : divide({1, 0}, a);
    case Op::MinMagnitude: case Op::MaxMagnitude: {
        const auto left = std::abs(a), right = std::abs(b);
        const bool maximum = op == Op::MaxMagnitude;
        if (std::isnan(left) || (maximum ? left > right : left < right)) return a;
        if (left != right) return b;
        if (std::signbit(x) != std::signbit(u)) return std::signbit(x) == maximum ? b : a;
        return std::signbit(v) == maximum ? a : b;
    }
    case Op::Sqrt: return root(a);
    case Op::Exp: return polar(std::exp(x), y);
    case Op::Log: return {std::log(std::abs(a)), std::arg(a)};
    case Op::LogBase: return divide({std::log(std::abs(a)), std::arg(a)}, {std::log(std::abs(u)), std::atan2(0., u)});
    case Op::Log10: return {std::log10(std::abs(a)), std::arg(a) / std::log(10.)};
    case Op::Power: {
        if (u == 0 && v == 0) return {1, 0};
        if (x == 0 && y == 0) return {};
        const auto radius = std::abs(a), phase = std::arg(a);
        return polar(std::pow(radius, u) * std::exp(-v * phase), u * phase + v * std::log(radius));
    }
    case Op::Sin: return std::sin(a);
    case Op::Cos: return std::cos(a);
    case Op::Tan: return std::tan(a);
    case Op::Sinh: return std::sinh(a);
    case Op::Cosh: return std::cosh(a);
    case Op::Tanh: return std::tanh(a);
    case Op::Asin: case Op::Acos: {
        // The real-axis branch uses a positive imaginary component for
        // both inverse functions even when the input has negative zero.
        const auto value = op == Op::Asin ? std::asin(a) : std::acos(a);
        if (y != 0) return value;
        return {value.real() == 0 ? 0.0 : value.real(), std::abs(value.imag())};
    }
    case Op::Atan:
        if (!std::isfinite(x) || !std::isfinite(y)) return constant(static_cast<uint32_t>(Field::NaN));
        if (y == 0) return {x == 0 ? 0.0 : std::atan(x), 0};
        return std::atan(a);
    default: throw StorageError{3, "invalid complex arithmetic"};
    }
}

inline bool equivalent(Pair a, Pair b) {
    const auto same = [](double x, double y) { return x == y || (std::isnan(x) && std::isnan(y)); };
    return same(a.real(), b.real()) && same(a.imag(), b.imag());
}

// The public contract ties hashes of equal values, not process-local seeds.
inline uint32_t hash(Pair z) {
    const auto component = [](double n) {
        const auto bits = n == 0 ? 0ull : std::isnan(n) ? 0x7ff0000000000000ull : pack(n);
        return static_cast<uint32_t>(bits ^ (bits >> 32));
    };
    return component(z.real()) * 16777619u ^ component(z.imag());
}

// Round an Int128 magnitude directly to binary64. Converting the halves
// independently would discard a sticky low bit at a tie.
inline double wide(uint64_t low, uint64_t high, bool sign) {
    const bool negative = sign && (high >> 63);
    if (negative) {
        low = 0 - low;
        high = ~high + (low == 0);
    }
    if (!high) return negative ? -static_cast<double>(low) : static_cast<double>(low);
    int shift = 0;
    bool sticky = false;
    while (high || low > ((1ull << 54) - 1)) {
        sticky = sticky || (low & 1u);
        low = (low >> 1) | (high << 63);
        high >>= 1;
        ++shift;
    }
    const bool up = (low & 1u) && (sticky || (low & 2u));
    const auto magnitude = std::ldexp(static_cast<double>((low >> 1) + up), shift + 1);
    return negative ? -magnitude : magnitude;
}

inline std::u16string format(Pair z, std::u16string_view spec) {
    const auto part = [spec](double n) {
        return scalar_text(13, {Kind::F64, pack(n)}, spec);
    };
    return u"<" + part(z.real()) + u"; " + part(z.imag()) + u">";
}

inline bool space(char16_t c) {
    return c == u' ' || (c >= 9 && c <= 13) || c == 0x85 || c == 0xa0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f ||
           c == 0x205f || c == 0x3000;
}

inline bool parse(std::u16string_view text, uint32_t style, Pair& z) {
    if (style & 1u) while (!text.empty() && space(text.front())) text.remove_prefix(1);
    if (text.size() < 5 || text.front() != u'<' || text.back() != u'>') return false;
    text.remove_prefix(1);
    text.remove_suffix(1);
    const auto separator = text.find(u';');
    if (separator == std::u16string_view::npos) return false;
    const auto left = text.substr(0, separator);
    auto right = text.substr(separator + 1);
    if (!right.empty() && space(right.front())) right.remove_prefix(1);
    try {
        const double x = unpack(scalar_parse(left, style, 13).bits);
        const double y = unpack(scalar_parse(right, style, 13).bits);
        z = {x, y};
        return true;
    } catch (const StorageError& e) {
        if (e.status != 6) throw;
        return false;
    }
}

}  // namespace novaclr::vm::typed::complex_number
#endif

