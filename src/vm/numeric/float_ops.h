#ifndef NOVACLR_VM_NUMERIC_FLOAT_OPS_H
#define NOVACLR_VM_NUMERIC_FLOAT_OPS_H

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>

namespace novaclr::vm::numeric {

// Internal operations for a caller that has already chosen the evaluation
// precision. Integers carry bit patterns, with signedness supplied by the IL.
enum class FloatKind : uint8_t { Invalid, I32, I64, F32, F64 };

struct FloatValue {
    FloatKind kind = FloatKind::Invalid;
    uint64_t bits = 0;  // Upper 32 bits must be zero for I32 and F32.
};

struct FloatResult {
    int32_t status;
    FloatValue value;
    const char* reason;
};

namespace float_detail {

static_assert(sizeof(float) == 4 && sizeof(double) == 8 &&
              std::numeric_limits<float>::is_iec559 && std::numeric_limits<double>::is_iec559,
              "Floating operations require IEEE binary32 and binary64");

inline FloatResult error(int32_t status, const char* reason) noexcept {
    return {status, {}, reason};
}

inline FloatResult success(FloatValue value) noexcept {
    return {0, value, nullptr};
}

inline bool valid(FloatValue value) noexcept {
    switch (value.kind) {
    case FloatKind::F32: case FloatKind::I32: return value.bits <= UINT32_MAX;
    case FloatKind::F64: case FloatKind::I64: return true;
    default: return false;
    }
}

template<class T>
using Bits = std::conditional_t<sizeof(T) == 4, uint32_t, uint64_t>;

template<class T>
inline T unpack(FloatValue value) noexcept {
    const auto bits = static_cast<Bits<T>>(value.bits);
    T result;
    std::memcpy(&result, &bits, sizeof(T));
    return result;
}

template<class T>
inline FloatResult floating(T value) noexcept {
    Bits<T> bits;
    std::memcpy(&bits, &value, sizeof(T));
    return success({sizeof(T) == 4 ? FloatKind::F32 : FloatKind::F64, bits});
}

inline FloatResult i32(uint32_t bits) noexcept {
    return success({FloatKind::I32, bits});
}

template<class T>
inline FloatResult binary(uint32_t op, T x, T y) noexcept {
    switch (op) {
    case 0x58: return floating(x + y);
    case 0x59: return floating(x - y);
    case 0x5a: return floating(x * y);
    case 0x5b:
        if (y == 0) {
            // Invalid division produces the negative indefinite NaN. A
            // NaN operand instead keeps its payload and becomes quiet.
            if (std::isnan(x)) return floating(x + x);
            if (x == 0) return floating(std::copysign(std::numeric_limits<T>::quiet_NaN(), T{-1}));
            const auto inf = std::numeric_limits<T>::infinity();
            return floating(std::signbit(x) == std::signbit(y) ? inf : -inf);
        }
        return floating(x / y);
    case 0x5d:
        // IL rem uses a quotient truncated towards zero, not nearest-even.
        // Single rem preserves a NaN dividend even when the divisor
        // is zero. Invalid finite/zero or infinite remainders carry the
        // negative indefinite sign, observable in the next bit conversion.
        if constexpr (std::is_same_v<T, float>) {
            if (std::isnan(x)) return floating(x + x);
            if (y == 0 || std::isinf(x))
                return floating(std::copysign(std::numeric_limits<T>::quiet_NaN(), T{-1}));
            if (std::isnan(y)) return floating(y + y);
        } else if (y == 0 || std::isinf(x)) {
            return floating(std::numeric_limits<T>::quiet_NaN());
        }
        return floating(std::fmod(x, y));
    // For floating operands .un accepts unordered (either value is NaN).
    case 0x2e: case 0x3b: case 0xfe01: return i32(x == y);
    case 0x2f: case 0x3c: return i32(x >= y);
    case 0x30: case 0x3d: case 0xfe02: return i32(x > y);
    case 0x31: case 0x3e: return i32(x <= y);
    case 0x32: case 0x3f: case 0xfe04: return i32(x < y);
    case 0x33: case 0x40: return i32(x != y);
    case 0x34: case 0x41: return i32(!(x < y));
    case 0x35: case 0x42: case 0xfe03: return i32(!(x <= y));
    case 0x36: case 0x43: return i32(!(x > y));
    case 0x37: case 0x44: case 0xfe05: return i32(!(x >= y));
    default: return error(5, "unsupported floating binary opcode");
    }
}

template<class I>
inline FloatResult integer(double value, bool checked) noexcept {
    // The positive exclusive limit is representable even when MAX is not.
    // Truncate before testing the lower limit, e.g. -0.5 converts to u32 0.
    const double upper = std::ldexp(1.0, std::numeric_limits<I>::digits);
    const double lower = std::is_signed_v<I> ? -upper : 0.0;
    const double rounded = std::trunc(value);
    I result;
    if (rounded >= lower && rounded < upper) {
        result = static_cast<I>(rounded);
    } else if (checked) {
        return error(6, "System.OverflowException");
    } else if (std::isnan(value)) {
        result = 0;
    } else {
        result = value < 0 ? std::numeric_limits<I>::min() : std::numeric_limits<I>::max();
    }
    if constexpr (sizeof(I) == 8) {
        return success({FloatKind::I64, static_cast<uint64_t>(result)});
    } else {
        return i32(static_cast<uint32_t>(result));
    }
}

inline FloatResult narrow(double value) noexcept {
    const auto magnitude = std::fabs(value);
    if (magnitude > std::numeric_limits<float>::max()) {
        // Handle the finite interval above FLT_MAX explicitly. At its upper
        // midpoint round-to-nearest-even chooses overflow to infinity.
        const auto result = magnitude >= 0x1.ffffffp127
            ? std::numeric_limits<float>::infinity() : std::numeric_limits<float>::max();
        return floating(std::signbit(value) ? -result : result);
    }
    return floating(static_cast<float>(value));
}

inline FloatResult convert(uint32_t op, double value) noexcept {
    switch (op) {
    case 0x6b: return narrow(value);
    case 0x6c: return floating(value);
    case 0x67: case 0x68: case 0xd1: case 0xd2: {
        // Unchecked narrow conversions first saturate to i32, then keep
        // the low byte or word and extend it according to the destination.
        const auto bits = static_cast<uint32_t>(integer<int32_t>(value, false).value.bits);
        const uint32_t mask = op == 0x67 || op == 0xd2 ? 0xffu : 0xffffu;
        const uint32_t sign = op == 0x67 || op == 0x68 ? (mask + 1u) / 2u : 0u;
        return i32(((bits & mask) ^ sign) - sign);
    }
    case 0x69: case 0xb7: return integer<int32_t>(value, op == 0xb7);
    case 0x6a: case 0xb9: return integer<int64_t>(value, op == 0xb9);
    case 0x6d: case 0xb8: return integer<uint32_t>(value, op == 0xb8);
    case 0x6e: case 0xba: return integer<uint64_t>(value, op == 0xba);
    case 0xb3: return integer<int8_t>(value, true);
    case 0xb4: return integer<uint8_t>(value, true);
    case 0xb5: return integer<int16_t>(value, true);
    case 0xb6: return integer<uint16_t>(value, true);
    default: return error(5, "unsupported floating unary opcode");
    }
}

}  // namespace float_detail

[[nodiscard]] inline FloatResult float_binary(uint32_t op, FloatValue left, FloatValue right) noexcept {
    using namespace float_detail;
    if (!valid(left) || !valid(right) || left.kind != right.kind) {
        return error(3, "invalid floating operands");
    }
    if (left.kind == FloatKind::F32) {
        return binary(op, unpack<float>(left), unpack<float>(right));
    }
    if (left.kind == FloatKind::F64) {
        return binary(op, unpack<double>(left), unpack<double>(right));
    }
    return error(3, "expected floating operands");
}

[[nodiscard]] inline FloatResult float_unary(uint32_t op, FloatValue input) noexcept {
    using namespace float_detail;
    if (!valid(input)) {
        return error(3, "invalid numeric operand");
    }
    if (input.kind == FloatKind::I32 || input.kind == FloatKind::I64) {
        if (op == 0x76) {
            return floating(static_cast<double>(input.bits));  // conv.r.un
        }
        // Decode two's complement without an out-of-range signed cast.
        const auto bits = input.kind == FloatKind::I32 && input.bits > INT32_MAX
            ? input.bits | UINT64_C(0xffffffff00000000) : input.bits;
        const auto value = bits <= INT64_MAX ? static_cast<int64_t>(bits)
                                             : -1 - static_cast<int64_t>(~bits);
        if (op == 0x6b) {
            return floating(static_cast<float>(value));
        }
        if (op == 0x6c) {
            return floating(static_cast<double>(value));
        }
        return error(3, "expected floating operand");
    }
    const bool single = input.kind == FloatKind::F32;
    if (op == 0x65) {
        input.bits ^= single ? UINT64_C(1) << 31 : UINT64_C(1) << 63;
        return success(input);
    }
    const double value = single ? static_cast<double>(unpack<float>(input)) : unpack<double>(input);
    if (op == 0xc3) {
        // .NET 10 reports the specific OverflowException subtype for ckfinite.
        return std::isfinite(value) ? success(input) : error(6, "System.OverflowException");
    }
    if (op == 0x76) {
        return error(3, "expected unsigned integer");
    }
    return convert(op, value);
}

}  // namespace novaclr::vm::numeric

#endif
