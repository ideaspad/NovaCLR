#ifndef NOVACLR_INTERP_WIDE_H
#define NOVACLR_INTERP_WIDE_H

#include "interp/arithmetic.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>

namespace novaclr::interp {

// All arithmetic is done on unsigned bit patterns. The target executing
// the operation chooses the modulus. Native values on Wasm32 have no high
// word, even if the previous instruction had produced a full I8.
constexpr bool native32(ir::Extension kind) noexcept {
    return sizeof(void*) == 4 && ir::native_width(kind);
}

constexpr uint64_t integer_mask(ir::Extension kind) noexcept {
    return native32(kind) ? UINT32_MAX : UINT64_MAX;
}

inline uint64_t wide_bits(const int32_t* regs, uint32_t capacity, uint32_t index,
                          ir::Extension kind) noexcept {
    const auto low = static_cast<uint32_t>(regs[index]);
    if (native32(kind)) return low;
    if (ir::paired(kind)) {
        return low | (static_cast<uint64_t>(static_cast<uint32_t>(regs[index + capacity])) << 32);
    }
    return ir::sign_extended(kind, sizeof(void*) == 8) ? static_cast<uint64_t>(regs[index]) : low;
}

// A local outlives the current evaluation stack. Store both words even
// when the source high bits were implicit in an integer conversion.
inline int32_t local_high_word(const int32_t* regs, uint32_t capacity, uint32_t index,
                               ir::Extension kind) noexcept {
    return signed_bits(static_cast<uint32_t>(wide_bits(regs, capacity, index, kind) >> 32));
}

constexpr int64_t wide_signed(uint64_t value, ir::Extension kind) noexcept {
    if (native32(kind)) return signed_bits(static_cast<uint32_t>(value));
    return value > INT64_MAX ? -1 - static_cast<int64_t>(~value) : static_cast<int64_t>(value);
}

constexpr void store_wide(int32_t* regs, uint32_t capacity, uint32_t dst, uint64_t bits) noexcept {
    regs[dst] = signed_bits(static_cast<uint32_t>(bits));
    regs[dst + capacity] = signed_bits(static_cast<uint32_t>(bits >> 32));
}

static_assert(sizeof(float) == 4 && sizeof(double) == 8 &&
              std::numeric_limits<float>::is_iec559 && std::numeric_limits<double>::is_iec559,
              "FloatGraph requires IEEE-754 binary32 and binary64");

inline float read_f32(const int32_t* regs, uint32_t index) noexcept {
    const uint32_t bits = static_cast<uint32_t>(regs[index]);
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

inline double read_f64(const int32_t* regs, uint32_t capacity, uint32_t index) noexcept {
    const uint64_t bits = static_cast<uint32_t>(regs[index]) |
        (static_cast<uint64_t>(static_cast<uint32_t>(regs[index + capacity])) << 32);
    double value = 0.0;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

inline double read_float_as_f64(const int32_t* regs, uint32_t capacity, uint32_t index,
                                ir::Extension kind) noexcept {
    return kind == ir::Extension::Float32 ? static_cast<double>(read_f32(regs, index))
                                          : read_f64(regs, capacity, index);
}

inline void store_f32(int32_t* regs, uint32_t dst, float value) noexcept {
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    regs[dst] = signed_bits(bits);
}

inline void store_f64(int32_t* regs, uint32_t capacity, uint32_t dst, double value) noexcept {
    uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    store_wide(regs, capacity, dst, bits);
}

template<class T>
inline bool compare_float(ir::Op op, T x, T y) noexcept {
    using ir::Op;
    switch (op) {
    case Op::Beq: case Op::Ceq: return x == y;
    case Op::Bge: return x >= y;
    case Op::Bgt: case Op::Cgt: return x > y;
    case Op::Ble: return x <= y;
    case Op::Blt: case Op::Clt: return x < y;
    case Op::BneUn: return x != y;
    case Op::BgeUn: return !(x < y);
    case Op::BgtUn: case Op::CgtUn: return !(x <= y);
    case Op::BleUn: return !(x > y);
    case Op::BltUn: case Op::CltUn: return !(x >= y);
    default: return false;
    }
}

template<class T>
inline T float_binary_op(ir::Op op, T x, T y) noexcept {
    using ir::Op;
    switch (op) {
    case Op::Add: return x + y;
    case Op::Sub: return x - y;
    case Op::Mul: return x * y;
    case Op::Div:
        if (y == 0) {
            if (std::isnan(x)) return x + x;
            if (x == 0) return std::copysign(std::numeric_limits<T>::quiet_NaN(), T{-1});
            const auto inf = std::numeric_limits<T>::infinity();
            return std::signbit(x) == std::signbit(y) ? inf : -inf;
        }
        return x / y;
    case Op::Rem:
        if constexpr (std::is_same_v<T, float>) {
            if (std::isnan(x)) return x + x;
            if (y == 0 || std::isinf(x))
                return std::copysign(std::numeric_limits<T>::quiet_NaN(), T{-1});
            if (std::isnan(y)) return y + y;
        } else if (y == 0 || std::isinf(x)) {
            return std::numeric_limits<T>::quiet_NaN();
        }
        return std::fmod(x, y);
    default: return std::numeric_limits<T>::quiet_NaN();
    }
}

inline float narrow_f64_to_f32(double value) noexcept {
    const auto magnitude = std::fabs(value);
    if (magnitude > std::numeric_limits<float>::max()) {
        // Explicit midpoint tie-to-even handling above FLT_MAX (0x1.ffffffp127 -> Inf).
        const auto result = magnitude >= 0x1.ffffffp127
            ? std::numeric_limits<float>::infinity() : std::numeric_limits<float>::max();
        return std::signbit(value) ? -result : result;
    }
    return static_cast<float>(value);
}

template<class I>
inline int32_t float_to_integer(Frame& frame, double value, bool checked, uint64_t& bits) noexcept {
    const double upper = std::ldexp(1.0, std::numeric_limits<I>::digits);
    const double lower = std::is_signed_v<I> ? -upper : 0.0;
    const double rounded = std::trunc(value);
    I result;
    if (rounded >= lower && rounded < upper) {
        result = static_cast<I>(rounded);
    } else if (checked) {
        return frame.fail(6, "System.OverflowException");
    } else if (std::isnan(value)) {
        result = 0;
    } else {
        result = value < 0 ? std::numeric_limits<I>::min() : std::numeric_limits<I>::max();
    }
    if constexpr (sizeof(I) == 8) {
        bits = static_cast<uint64_t>(result);
    } else if constexpr (std::is_signed_v<I>) {
        bits = static_cast<uint32_t>(static_cast<int32_t>(result));
    } else {
        bits = static_cast<uint32_t>(result);
    }
    return 0;
}

inline int32_t float_convert(Frame& frame, uint32_t capacity, uint32_t opcode,
                             ir::Extension left, ir::Extension right, uint32_t a, uint32_t dst) noexcept {
    auto* const regs = frame.regs;
    if (!ir::floating(left)) {
        const uint64_t uval = left == ir::Extension::None
            ? static_cast<uint32_t>(regs[a]) : wide_bits(regs, capacity, a, left);
        const int64_t sval = left == ir::Extension::None
            ? static_cast<int64_t>(regs[a]) : wide_signed(uval, left);
        if (opcode == 0x6b) {
            store_f32(regs, dst, static_cast<float>(sval));
            return 0;
        }
        if (opcode == 0x6c) {
            store_f64(regs, capacity, dst, static_cast<double>(sval));
            return 0;
        }
        if (opcode == 0x76) {
            if (right == ir::Extension::Float32) {
                float single;
                if (uval <= static_cast<uint64_t>(INT64_MAX)) {
                    single = static_cast<float>(static_cast<int64_t>(uval));
                } else {
                    const float half = static_cast<float>(static_cast<int64_t>((uval >> 1) | (uval & 1u)));
                    single = half + half;
                }
                store_f64(regs, capacity, dst, static_cast<double>(single));
                return 0;
            }
            store_f64(regs, capacity, dst, static_cast<double>(uval));
            return 0;
        }
        return frame.fail(6, "invalid floating conversion opcode");
    }
    const double val = read_float_as_f64(regs, capacity, a, left);
    if (opcode == 0x6b) {
        store_f32(regs, dst, narrow_f64_to_f32(val));
        return 0;
    }
    if (opcode == 0x6c) {
        store_f64(regs, capacity, dst, val);
        return 0;
    }
    const bool native_op = opcode == 0xd3 || opcode == 0xe0 || opcode == 0xd4 || opcode == 0xd5;
    uint32_t effective = opcode;
    if (native_op) {
        constexpr bool wide_native = sizeof(void*) == 8;
        switch (opcode) {
        case 0xd3: effective = wide_native ? 0x6a : 0x69; break;
        case 0xe0: effective = wide_native ? 0x6e : 0x6d; break;
        case 0xd4: effective = wide_native ? 0xb9 : 0xb7; break;
        case 0xd5: effective = wide_native ? 0xba : 0xb8; break;
        default: break;
        }
    }
    uint64_t bits = 0;
    int32_t status = 0;
    bool to_pair = native_op;
    switch (effective) {
    case 0x67: case 0x68: case 0xd1: case 0xd2: {
        status = float_to_integer<int32_t>(frame, val, false, bits);
        if (!status) {
            const uint32_t mask = effective == 0x67 || effective == 0xd2 ? 0xffu : 0xffffu;
            const uint32_t sign = effective == 0x67 || effective == 0x68 ? (mask + 1u) / 2u : 0u;
            bits = (((static_cast<uint32_t>(bits) & mask) ^ sign) - sign);
        }
        break;
    }
    case 0x69: case 0xb7: status = float_to_integer<int32_t>(frame, val, effective == 0xb7, bits); break;
    case 0x6d: case 0xb8: status = float_to_integer<uint32_t>(frame, val, effective == 0xb8, bits); break;
    case 0x6a: case 0xb9:
        to_pair = true;
        status = float_to_integer<int64_t>(frame, val, effective == 0xb9, bits);
        break;
    case 0x6e: case 0xba:
        to_pair = true;
        status = float_to_integer<uint64_t>(frame, val, effective == 0xba, bits);
        break;
    case 0xb3: status = float_to_integer<int8_t>(frame, val, true, bits); break;
    case 0xb4: status = float_to_integer<uint8_t>(frame, val, true, bits); break;
    case 0xb5: status = float_to_integer<int16_t>(frame, val, true, bits); break;
    case 0xb6: status = float_to_integer<uint16_t>(frame, val, true, bits); break;
    default: return frame.fail(6, "invalid floating conversion opcode");
    }
    if (status) return status;
    if (to_pair) {
        store_wide(regs, capacity, dst, bits);
    } else {
        regs[dst] = signed_bits(static_cast<uint32_t>(bits));
    }
    return 0;
}

constexpr bool compare_wide(ir::Op op, uint64_t a, uint64_t b, uint64_t sign) noexcept {
    using ir::Op;
    // Flipping the sign bit maps signed order onto unsigned order.
    switch (op) {
    case Op::BrTrue: return a != 0;
    case Op::BrFalse: return a == 0;
    case Op::Beq: case Op::Ceq: return a == b;
    case Op::BneUn: return a != b;
    case Op::Bge: return (a ^ sign) >= (b ^ sign);
    case Op::Bgt: case Op::Cgt: return (a ^ sign) > (b ^ sign);
    case Op::Ble: return (a ^ sign) <= (b ^ sign);
    case Op::Blt: case Op::Clt: return (a ^ sign) < (b ^ sign);
    case Op::BgeUn: return a >= b;
    case Op::BgtUn: case Op::CgtUn: return a > b;
    case Op::BleUn: return a <= b;
    case Op::BltUn: case Op::CltUn: return a < b;
    default: return false;
    }
}

inline bool wide_test(const int32_t* regs, uint32_t capacity, ir::Op op,
                      uint32_t operation, uint32_t a, uint32_t b) noexcept {
    const auto left = static_cast<ir::Extension>((operation >> 16) & 0xffu);
    const auto right = static_cast<ir::Extension>(operation >> 24);
    if (ir::floating(left)) {
        if (left == ir::Extension::Float32 && right == ir::Extension::Float32) {
            return compare_float(op, read_f32(regs, a), read_f32(regs, b));
        }
        return compare_float(op, read_float_as_f64(regs, capacity, a, left),
                             read_float_as_f64(regs, capacity, b, right));
    }
    const auto x = wide_bits(regs, capacity, a, left);
    const auto y = right == ir::Extension::None ? 0 : wide_bits(regs, capacity, b, right);
    return compare_wide(op, x, y, (integer_mask(left) >> 1) + 1);
}

// With no wider host type available, compare magnitudes before multiplying.
// The magnitude of the most negative signed value equals the sign bit.
constexpr bool wide_overflow(uint32_t opcode, uint64_t a, uint64_t b,
                             uint64_t mask, uint64_t& result) noexcept {
    const uint64_t sign = (mask >> 1) + 1;
    switch (opcode) {
    case 0xd6: case 0xd7:
        result = (a + b) & mask;
        return opcode == 0xd7 ? result < a : ((a ^ result) & (b ^ result) & sign) != 0;
    case 0xda: case 0xdb:
        result = (a - b) & mask;
        return opcode == 0xdb ? a < b : ((a ^ b) & (a ^ result) & sign) != 0;
    case 0xd8: case 0xd9: {
        const bool signed_mul = opcode == 0xd8;
        const auto x = signed_mul && (a & sign) ? (0 - a) & mask : a;
        const auto y = signed_mul && (b & sign) ? (0 - b) & mask : b;
        const auto limit = signed_mul ? (((a ^ b) & sign) ? sign : sign - 1) : mask;
        if (x && y > limit / x) return true;
        result = (a * b) & mask;
        return false;
    }
    default: return true;
    }
}

// The interpreter and generated C++ pass the same verified operands. Read
// all inputs before a potentially aliasing write to the lower stack slot.
inline int32_t wide_integer(Frame& frame, uint32_t capacity, ir::Op op,
                            uint32_t operation, uint32_t a, uint32_t b, uint32_t dst) noexcept {
    using ir::Op;
    const auto opcode = operation & 0xffu;
    const auto left = static_cast<ir::Extension>((operation >> 16) & 0xffu);
    const auto right = static_cast<ir::Extension>(operation >> 24);
    auto* const regs = frame.regs;
    if (ir::floating(left) || ir::floating(right)) {
        if (op == Op::Convert) {
            return float_convert(frame, capacity, opcode, left, right, a, dst);
        }
        if (op == Op::Move && left == ir::Extension::Float64) {
            store_wide(regs, capacity, dst, wide_bits(regs, capacity, a, left));
            return 0;
        }
        if (op == Op::Neg) {
            if (left == ir::Extension::Float32) {
                regs[dst] = signed_bits(static_cast<uint32_t>(regs[a]) ^ (uint32_t{1} << 31));
            } else {
                store_wide(regs, capacity, dst, wide_bits(regs, capacity, a, left) ^ (uint64_t{1} << 63));
            }
            return 0;
        }
        const bool single = left == ir::Extension::Float32 && right == ir::Extension::Float32;
        if (op >= Op::Ceq && op <= Op::CltUn) {
            regs[dst] = single ? compare_float(op, read_f32(regs, a), read_f32(regs, b))
                               : compare_float(op, read_float_as_f64(regs, capacity, a, left),
                                               read_float_as_f64(regs, capacity, b, right));
            return 0;
        }
        if (op == Op::Add || op == Op::Sub || op == Op::Mul || op == Op::Div || op == Op::Rem) {
            if (single) {
                store_f32(regs, dst, float_binary_op(op, read_f32(regs, a), read_f32(regs, b)));
            } else {
                store_f64(regs, capacity, dst,
                          float_binary_op(op, read_float_as_f64(regs, capacity, a, left),
                                          read_float_as_f64(regs, capacity, b, right)));
            }
            return 0;
        }
        return frame.fail(6, "invalid floating operation");
    }
    const auto x = wide_bits(regs, capacity, a, left);
    const auto mask = integer_mask(left);
    if (op == Op::Convert) {
        const auto signed_x = wide_signed(x, left);
        int32_t low = 0;
        if (const auto status = convert_integer(frame, opcode, signed_x, x, low)) return status;
        const auto to = ir::extension(opcode);
        if (to == ir::Extension::None) {
            regs[dst] = low;
        } else {
            const bool extend = native32(left) && ir::sign_extended(to, false);
            const auto bits = extend ? static_cast<uint64_t>(signed_x) : x;
            store_wide(regs, capacity, dst, bits & integer_mask(to));
        }
        return 0;
    }
    const auto y = right == ir::Extension::None ? 0 : wide_bits(regs, capacity, b, right);
    uint64_t result = 0;
    switch (op) {
    case Op::Move: result = x; break;
    // IL neg wraps even for Int64.MinValue. Checked negation uses sub.ovf.
    case Op::Neg: result = uint64_t{0} - x; break;
    case Op::Not: result = ~x; break;
    case Op::Add: result = x + y; break;
    case Op::Sub: result = x - y; break;
    case Op::Mul: result = x * y; break;
    case Op::Div: case Op::Rem: case Op::DivUn: case Op::RemUn:
        if (y == 0) return frame.fail(6, "System.DivideByZeroException");
        if (op == Op::DivUn || op == Op::RemUn) {
            result = op == Op::DivUn ? x / y : x % y;
        } else {
            // Both signed operations trap on the unrepresentable quotient.
            if (x == (mask >> 1) + 1 && y == mask) {
                return frame.fail(6, "System.OverflowException");
            }
            const auto sx = wide_signed(x, left);
            const auto sy = wide_signed(y, right);
            result = static_cast<uint64_t>(op == Op::Div ? sx / sy : sx % sy);
        }
        break;
    case Op::And: result = x & y; break;
    case Op::Or: result = x | y; break;
    case Op::Xor: result = x ^ y; break;
    case Op::Shl: case Op::Shr: case Op::ShrUn: {
        const auto count = static_cast<uint32_t>(regs[b]) & (native32(left) ? 31u : 63u);
        const uint64_t fill = op == Op::Shr && x > (mask >> 1) ? mask : 0;
        result = op == Op::Shl ? x << count : (((x ^ fill) >> count) ^ fill);
        break;
    }
    case Op::Checked:
        if (wide_overflow(opcode, x, y, mask, result)) return frame.fail(6, "System.OverflowException");
        break;
    case Op::Ceq: case Op::Cgt: case Op::CgtUn: case Op::Clt: case Op::CltUn:
        regs[dst] = compare_wide(op, x, y, (mask >> 1) + 1);
        return 0;
    default: return frame.fail(6, "invalid wide operation");
    }
    store_wide(regs, capacity, dst, result & mask);
    return 0;
}

}  // namespace novaclr::interp

#endif
