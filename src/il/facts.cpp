#include "facts.h"

#include "base/floating.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>

namespace novaclr::il {
namespace {

using ir::Fact;
using ir::FactKind;
using ir::Op;
using std::uint32_t;
using std::uint64_t;

constexpr uint32_t sign_bit = 0x80000000u;

Fact i32(uint32_t bits) noexcept {
    return {FactKind::I32, bits};
}

Fact f32_fact(uint32_t bits) noexcept {
    return {FactKind::F32, bits};
}

Fact f64_fact(uint64_t bits) noexcept {
    Fact result{FactKind::F64, static_cast<uint32_t>(bits)};
    result.high_bits = static_cast<uint32_t>(bits >> 32);
    return result;
}

uint64_t f64_bits(Fact value) noexcept {
    return static_cast<uint64_t>(value.bits) | (static_cast<uint64_t>(value.high_bits) << 32);
}

bool valid_f32(Fact value) noexcept {
    return value.kind == FactKind::F32 && value.high_bits == 0;
}

template<class Float>
std::optional<bool> floating_predicate(Op family, Float a, Float b) noexcept {
    // Match src/interp/float_ops.cpp exactly: .un predicates include
    // unordered (either operand NaN) by negating the opposite ordered test.
    switch (family) {
    case Op::Ceq: case Op::Beq: return a == b;
    case Op::BneUn: return a != b;
    case Op::Cgt: case Op::Bgt: return a > b;
    case Op::CgtUn: case Op::BgtUn: return !(a <= b);
    case Op::Clt: case Op::Blt: return a < b;
    case Op::CltUn: case Op::BltUn: return !(a >= b);
    case Op::Bge: return a >= b;
    case Op::BgeUn: return !(a < b);
    case Op::Ble: return a <= b;
    case Op::BleUn: return !(a > b);
    default: return std::nullopt;
    }
}

std::optional<bool> floating_compare(Op op, Fact left, Fact right) noexcept {
    if (!ir::floating_binary(op)) {
        return std::nullopt;
    }
    const uint32_t index = ir::floating_index(op);
    const Op family = ir::floating_families[index / 4];
    const bool left_f64 = (index & 2u) != 0;
    const bool right_f64 = (index & 1u) != 0;
    if ((left_f64 ? left.kind != FactKind::F64 : !valid_f32(left)) ||
        (right_f64 ? right.kind != FactKind::F64 : !valid_f32(right))) {
        return std::nullopt;
    }
#if defined(_M_X64) || defined(__x86_64__)
    const floating::FloatingEnvironment environment;
#endif
    if (!left_f64 && !right_f64) {
        return floating_predicate(family, floating::unpack<float>(left.bits),
                                  floating::unpack<float>(right.bits));
    }
    const double a = left_f64 ? floating::unpack<double>(f64_bits(left))
                              : static_cast<double>(floating::unpack<float>(left.bits));
    const double b = right_f64 ? floating::unpack<double>(f64_bits(right))
                               : static_cast<double>(floating::unpack<float>(right.bits));
    return floating_predicate(family, a, b);
}

// NativeUInt32 is an exact, nonnegative native word. In particular, a 64-bit
// native result with nonzero upper bits cannot be truncated into this domain.
Fact native(std::uint64_t value) noexcept {
    if (value > UINT32_MAX) {
        return {};
    }
    return {FactKind::NativeUInt32, static_cast<uint32_t>(value)};
}

bool integer(Fact value) noexcept {
    return value.kind == FactKind::I32 || value.kind == FactKind::NativeUInt32;
}

std::optional<uint32_t> unsigned_max(Fact value) noexcept {
    if (value.kind == FactKind::I32) return value.bits;
    if (ir::valid_below_unsigned(value)) return value.bits - 1u;
    return std::nullopt;
}

uint32_t bit_fill(uint32_t value) noexcept {
    value |= value >> 1;
    value |= value >> 2;
    value |= value >> 4;
    value |= value >> 8;
    value |= value >> 16;
    return value;
}

bool same_length(Fact a, Fact b) noexcept {
    const auto scalar = [](Fact f) noexcept {
        return f.kind == FactKind::I32 || f.kind == FactKind::I32AtLeast || ir::valid_below_unsigned(f);
    };
    return a.length_key && a.length_key == b.length_key && scalar(a) && scalar(b);
}

bool native_ranked(Fact value) noexcept {
    return value.kind == FactKind::NativeLength ||
           (value.kind == FactKind::NativeUInt32 && value.bits < sign_bit);
}

bool ranked_scalar(Fact value) noexcept {
    if (!value.order_key) return false;
    switch (value.kind) {
    case FactKind::I32: case FactKind::I32AtLeast: return value.bits < sign_bit;
    case FactKind::BelowUnsigned: return ir::valid_below_unsigned(value) && value.bits <= sign_bit;
    case FactKind::NativeLength: return true;
    case FactKind::NativeUInt32: return value.bits < sign_bit;
    default: return false;
    }
}

// Unsigned 32-bit order on scalar integers (never references or native words).
// When both operands also satisfy ranked_scalar, signed and unsigned order agree.
bool unsigned_ranked_i32(Fact value) noexcept {
    if (!value.order_key) return false;
    switch (value.kind) {
    case FactKind::I32:
    case FactKind::I32AtLeast:
        return true;
    case FactKind::BelowUnsigned:
        return ir::valid_below_unsigned(value);
    default:
        return false;
    }
}

std::optional<bool> truth(Fact value) noexcept {
    switch (value.kind) {
    case FactKind::I32:
    case FactKind::NativeUInt32: return value.bits != 0;
    case FactKind::BelowUnsigned:
        if (ir::valid_below_unsigned(value) && value.bits <= sign_bit && value.high_bits > 0) {
            return true;
        }
        if (ir::valid_below_unsigned(value) && value.bits == 1u) {
            return false;
        }
        break;
    case FactKind::Null: return false;
    case FactKind::Array:
    case FactKind::NonzeroWord:
    case FactKind::StringLiteral:
    case FactKind::NonEmptyString:
    case FactKind::NonNull: return true;
    case FactKind::Type:
        return true;
    default: break;
    }
    return std::nullopt;
}

}  // namespace

Fact fold_length(Fact array) noexcept {
    if (array.kind == FactKind::Array) {
        auto result = native(array.bits);
        if (result.kind == FactKind::NativeUInt32 && array.bits < sign_bit) {
            result.length_key = array.length_key;
            result.order_key = array.order_key;
        }
        return result;
    }
    if (array.kind == FactKind::NonNull && !array.bits && (array.length_key || array.order_key)) {
        Fact result{FactKind::NativeLength};
        result.length_key = array.length_key;
        result.order_key = array.order_key;
        return result;
    }
    return {};
}

Fact fold(Op op, Fact left, Fact right) noexcept {
    if (op == Op::Add && (left.kind == FactKind::BelowUnsigned || right.kind == FactKind::BelowUnsigned)) {
        // Preserve a half-open unsigned interval only if its upper bound
        // fits the fact domain. Crossing the sign bit is permitted, but
        // the resulting range cannot then justify a signed comparison.
        auto maximum = [](Fact value) -> std::uint64_t {
            if (ir::valid_below_unsigned(value)) return value.bits - 1;
            if (value.kind == FactKind::I32) return value.bits;
            return UINT32_MAX;
        };
        const auto limit = maximum(left) + maximum(right) + 1;
        if (limit > UINT32_MAX) return {};
        uint32_t low = 0;
        if (limit <= sign_bit) {
            const auto minimum = [](Fact value) -> uint32_t {
                if (ir::valid_below_unsigned(value) && value.bits <= sign_bit) return value.high_bits;
                if (value.kind == FactKind::I32 && value.bits < sign_bit) return value.bits;
                return 0;
            };
            low = minimum(left) + minimum(right);
            if (low + 1u == limit) return i32(low);
            if (limit == sign_bit) return {FactKind::I32AtLeast, low};
        }
        return {FactKind::BelowUnsigned, static_cast<uint32_t>(limit), 0, 0, 0, 0, low};
    }
    if (op == Op::ShrUn && right.kind == FactKind::I32 &&
        left.kind != FactKind::I32 && left.kind != FactKind::NativeUInt32) {
        // Only prove unsigned right-shift ranges for shifts in ECMA-335's
        // specified [0, 31] range. Shifts >= 32 remain conservatively unknown.
        if (right.bits > 31u) return {};
        if (right.bits == 0) {
            if (ir::valid_below_unsigned(left)) {
                if (left.bits <= sign_bit && left.high_bits + 1u == left.bits) return i32(left.high_bits);
                return Fact{FactKind::BelowUnsigned, left.bits, 0, 0, 0, 0, left.high_bits};
            }
            return {};
        }
        const uint32_t max_in = ir::valid_below_unsigned(left) ? (left.bits - 1u) : UINT32_MAX;
        const uint32_t max_out = max_in >> right.bits;
        return max_out == 0 ? i32(0) : Fact{FactKind::BelowUnsigned, max_out + 1u};
    }
    if (op == Op::And && !(left.kind == FactKind::I32 && right.kind == FactKind::I32) &&
        left.kind != FactKind::NativeUInt32 && right.kind != FactKind::NativeUInt32) {
        if (ir::valid_below_unsigned(left) && ir::valid_below_unsigned(right)) {
            const uint32_t limit = (std::min)(left.bits, right.bits);
            return limit == 1u ? i32(0) : Fact{FactKind::BelowUnsigned, limit};
        }
        if (left.kind == FactKind::I32 || right.kind == FactKind::I32) {
            const uint32_t mask = left.kind == FactKind::I32 ? left.bits : right.bits;
            const Fact other = left.kind == FactKind::I32 ? right : left;
            if (ir::valid_below_unsigned(other)) {
                const uint32_t max_out = (std::min)(other.bits - 1u, mask);
                return max_out == 0 ? i32(0) : Fact{FactKind::BelowUnsigned, max_out + 1u};
            }
            // Mask 0 with Unknown stays Unknown so untyped masks never fabricate
            // I32(0); masks >= 0x80000000 stay outside the nonnegative interval.
            if (mask > 0 && mask < sign_bit) {
                return {FactKind::BelowUnsigned, mask + 1u};
            }
        }
    }
    if ((op == Op::Xor || op == Op::Or) &&
        !(left.kind == FactKind::I32 && right.kind == FactKind::I32) &&
        (left.kind == FactKind::BelowUnsigned || right.kind == FactKind::BelowUnsigned)) {
        const auto a_max = unsigned_max(left);
        const auto b_max = unsigned_max(right);
        if (a_max && b_max) {
            const uint32_t hi = *a_max | *b_max;
            if (hi < sign_bit) {
                const uint32_t cap = bit_fill(hi);
                return cap == 0 ? i32(0) : Fact{FactKind::BelowUnsigned, cap + 1u};
            }
        }
    }
    if (ir::valid_below_unsigned(left)) {
        if (op == Op::ConvU1) {
            const uint32_t limit = (std::min)(left.bits, 0x100u);
            const uint32_t low = left.bits <= 0x100u ? left.high_bits : 0u;
            return low + 1u == limit ? i32(low) : Fact{FactKind::BelowUnsigned, limit, 0, 0, 0, 0, low};
        }
        if (op == Op::ConvU2) {
            const uint32_t limit = (std::min)(left.bits, 0x10000u);
            const uint32_t low = left.bits <= 0x10000u ? left.high_bits : 0u;
            return low + 1u == limit ? i32(low) : Fact{FactKind::BelowUnsigned, limit, 0, 0, 0, 0, low};
        }
        if (op == Op::ConvI1 && left.bits <= 0x80u) {
            return left.high_bits + 1u == left.bits
                ? i32(left.high_bits) : Fact{FactKind::BelowUnsigned, left.bits, 0, 0, 0, 0, left.high_bits};
        }
        if (op == Op::ConvI2 && left.bits <= 0x8000u) {
            return left.high_bits + 1u == left.bits
                ? i32(left.high_bits) : Fact{FactKind::BelowUnsigned, left.bits, 0, 0, 0, 0, left.high_bits};
        }
        if (op == Op::ConvI4) {
            if (left.bits <= sign_bit && left.high_bits + 1u == left.bits) return i32(left.high_bits);
            return Fact{FactKind::BelowUnsigned, left.bits, 0, 0, 0, 0, left.high_bits};
        }
    }
    if ((op == Op::ConvU1 || op == Op::ConvU2) &&
        (left.kind == FactKind::Unknown || left.kind == FactKind::I32AtLeast)) {
        return {FactKind::BelowUnsigned, op == Op::ConvU1 ? 0x100u : 0x10000u};
    }
    if (ranked_scalar(left) && (op == Op::ConvI || op == Op::ConvU)) {
        if (native_ranked(left)) {
            return left;
        }
        Fact result{FactKind::NativeLength};
        result.order_key = left.order_key;
        return result;
    }
    if (op == Op::ConvI4 && left.kind == FactKind::NativeLength && (left.length_key || left.order_key)) {
        Fact result{FactKind::I32AtLeast, 0};
        result.length_key = left.length_key;
        result.order_key = left.order_key;
        return result;
    }
    if (same_length(left, right)) {
        switch (op) {
        case Op::Ceq: return i32(1);
        case Op::Cgt: case Op::CgtUn: case Op::Clt: case Op::CltUn:
        case Op::Sub: return i32(0);
        default: break;
        }
    }
    switch (op) {
    case Op::Ceq: case Op::Cgt: case Op::CgtUn: case Op::Clt: case Op::CltUn: {
        const Op branch = op == Op::Ceq ? Op::Beq
                        : op == Op::Cgt ? Op::Bgt
                        : op == Op::CgtUn ? Op::BgtUn
                        : op == Op::Clt ? Op::Blt : Op::BltUn;
        if (const auto result = branch_taken(branch, left, right)) {
            return i32(*result ? 1u : 0u);
        }
        break;
    }
    default: break;
    }
    if (op >= Op::CeqF32 && op <= Op::CltUnF64) {
        if (const auto result = floating_compare(op, left, right)) {
            return i32(*result ? 1u : 0u);
        }
        return {};
    }
    if (op == Op::NegF32) {
        return valid_f32(left) ? f32_fact(left.bits ^ sign_bit) : Fact{};
    }
    if (op == Op::NegF64) {
        return left.kind == FactKind::F64 ? f64_fact(f64_bits(left) ^ (uint64_t{1} << 63)) : Fact{};
    }
    if (op == Op::F32ToF64) {
        if (!valid_f32(left)) return {};
#if defined(_M_X64) || defined(__x86_64__)
        const floating::FloatingEnvironment environment;
#endif
        const float value = floating::unpack<float>(left.bits);
        if (std::isnan(value)) return {};
        return f64_fact(floating::pack(static_cast<double>(value)));
    }
    if (op == Op::F64ToF32) {
        if (left.kind != FactKind::F64) return {};
#if defined(_M_X64) || defined(__x86_64__)
        const floating::FloatingEnvironment environment;
#endif
        const double value = floating::unpack<double>(f64_bits(left));
        if (std::isnan(value)) return {};
        return f32_fact(static_cast<uint32_t>(floating::pack(static_cast<float>(value))));
    }
    if (op == Op::Move && valid_f32(left)) {
        return left;
    }
    if (op == Op::Move64 && left.kind == FactKind::F64) {
        return left;
    }
    if (!integer(left)) {
        return {};
    }
    const uint32_t a = left.bits, b = right.bits;
    switch (op) {
    case Op::ConvI1: return i32(((a & 0xffu) ^ 0x80u) - 0x80u);
    case Op::ConvU1: return i32(a & 0xffu);
    case Op::ConvI2: return i32(((a & 0xffffu) ^ 0x8000u) - 0x8000u);
    case Op::ConvU2: return i32(a & 0xffffu);
    case Op::ConvI4: {
        auto result = i32(a);
        if (left.kind == FactKind::NativeUInt32 && a < sign_bit) {
            result.length_key = left.length_key;
            result.order_key = left.order_key;
        }
        return result;
    }
    case Op::ConvI: return a <= INT32_MAX ? native(a) : Fact{};
    case Op::ConvU: return native(a);
    default: break;
    }
    if (left.kind == FactKind::I32) {
        switch (op) {
        case Op::Move: return left;
        case Op::Neg: return i32(0u - a);
        case Op::Not: return i32(~a);
        default: break;
        }
    }
    if (left.kind == FactKind::NativeUInt32 && integer(right)) {
        const std::uint64_t wide = a;
        switch (op) {
        case Op::Shl64: return native(wide << (b & 63u));
        // A NativeUInt32 fact proves a zero sign bit at the native width.
        case Op::Shr64: case Op::ShrUn64: return native(wide >> (b & 63u));
        case Op::AddNativeI32:
            if (right.kind != FactKind::I32) return {};
            return native((b & sign_bit) ? wide - (0u - b) : wide + b);
        case Op::SubNativeI32:
            if (right.kind != FactKind::I32) return {};
            return native((b & sign_bit) ? wide + (0u - b) : wide - b);
        default: break;
        }
    }
    if (left.kind != right.kind) {
        return {};
    }
    switch (op) {
    case Op::Ceq: return i32(a == b);
    case Op::CgtUn: return i32(a > b);
    case Op::CltUn: return i32(a < b);
    default: break;
    }
    if (left.kind == FactKind::NativeUInt32) {
        const std::uint64_t wide = a;
        switch (op) {
        case Op::Cgt64: return i32(a > b);
        case Op::Clt64: return i32(a < b);
        case Op::Add64: return native(wide + b);
        case Op::Sub64: return native(wide - b);
        case Op::Mul64: return native(wide * b);
        case Op::RemUn64: return b != 0 ? native(wide % b) : Fact{};
        case Op::And64: return native(a & b);
        case Op::Or64: return native(a | b);
        case Op::Xor64: return native(a ^ b);
        default: return {};
        }
    }
    // Unchecked i4 operations wrap modulo 2^32. Signed comparisons bias
    // the high bit so that the unsigned comparison has the signed ordering.
    switch (op) {
    case Op::Add: return i32(a + b);
    case Op::Sub: return i32(a - b);
    case Op::Mul: return i32(a * b);
    case Op::And: return i32(a & b);
    case Op::Or: return i32(a | b);
    case Op::Xor: return i32(a ^ b);
    case Op::Shl: return i32(a << (b & 31u));
    case Op::ShrUn: return i32(a >> (b & 31u));
    case Op::Shr: return i32((a & sign_bit) ? ~(~a >> (b & 31u)) : a >> (b & 31u));
    case Op::Cgt: return i32((a ^ sign_bit) > (b ^ sign_bit));
    case Op::Clt: return i32((a ^ sign_bit) < (b ^ sign_bit));
    default: return {};
    }
}

std::optional<bool> branch_taken(Op op, Fact left, Fact right) noexcept {
    if (op == Op::Br) {
        return true;
    }
    if (ir::floating_branch(op)) {
        return floating_compare(op, left, right);
    }
    if (op == Op::Brtrue || op == Op::Brfalse) {
        if (const auto test = truth(left)) {
            return *test == (op == Op::Brtrue);
        }
        return std::nullopt;
    }
    // Within a closed activation set, keys compare in exactly the same
    // order as the nonnegative operands on every admitted call. References
    // themselves never participate in this ordering.
    if (ranked_scalar(left) && ranked_scalar(right) &&
        native_ranked(left) == native_ranked(right)) {
        switch (op) {
        case Op::Beq: return left.order_key == right.order_key;
        case Op::BneUn: return left.order_key != right.order_key;
        case Op::Bge: case Op::BgeUn: return left.order_key >= right.order_key;
        case Op::Bgt: case Op::BgtUn: return left.order_key > right.order_key;
        case Op::Ble: case Op::BleUn: return left.order_key <= right.order_key;
        case Op::Blt: case Op::BltUn: return left.order_key < right.order_key;
        default: break;
        }
    }
    // Unsigned-only order when either scalar operand may be negative.
    // Signed comparisons must remain unknown because sign bits can differ.
    if (unsigned_ranked_i32(left) && unsigned_ranked_i32(right)) {
        switch (op) {
        case Op::Beq: return left.order_key == right.order_key;
        case Op::BneUn: return left.order_key != right.order_key;
        case Op::BgeUn: return left.order_key >= right.order_key;
        case Op::BgtUn: return left.order_key > right.order_key;
        case Op::BleUn: return left.order_key <= right.order_key;
        case Op::BltUn: return left.order_key < right.order_key;
        default: break;
        }
    }
    // Same length, type or non-nullness proves nothing about reference identity.
    if (same_length(left, right)) {
        switch (op) {
        case Op::Beq: case Op::Bge: case Op::BgeUn: case Op::Ble: case Op::BleUn:
            return true;
        case Op::BneUn: case Op::Blt: case Op::BltUn: case Op::Bgt: case Op::BgtUn:
            return false;
        default: break;
        }
    }
    // Independent bounds need no identity or ordering of the calls.
    // Signed and unsigned order agree only on the common positive half.
    const bool smaller_left = ir::valid_below_unsigned(left) && right.kind == FactKind::I32AtLeast;
    const bool smaller_right = ir::valid_below_unsigned(right) && left.kind == FactKind::I32AtLeast;
    if (smaller_left || smaller_right) {
        const auto limit = smaller_left ? left.bits : right.bits;
        const auto floor = smaller_left ? right.bits : left.bits;
        if (!limit || limit > sign_bit || floor >= sign_bit || limit - 1 > floor) return {};
        if (op == (smaller_left ? Op::Ble : Op::Bge) || op == (smaller_left ? Op::BleUn : Op::BgeUn)) {
            return true;
        }
        if (op == (smaller_left ? Op::Bgt : Op::Blt) || op == (smaller_left ? Op::BgtUn : Op::BltUn)) {
            return false;
        }
        if (limit <= floor) {
            if (op == Op::Beq) return false;
            if (op == Op::BneUn) return true;
            if (op == Op::Blt || op == Op::BltUn) return smaller_left;
            if (op == Op::Bgt || op == Op::BgtUn) return smaller_right;
            if (op == Op::Ble || op == Op::BleUn || op == Op::Bge || op == Op::BgeUn) return false;
        }
        return {};
    }
    if (ir::valid_below_unsigned(left) && ir::valid_below_unsigned(right) &&
        left.bits <= sign_bit && right.bits <= sign_bit) {
        if (left.bits <= right.high_bits || right.bits <= left.high_bits) {
            const bool less = left.bits <= right.high_bits;
            switch (op) {
            case Op::Beq: return false;
            case Op::BneUn: return true;
            case Op::Blt: case Op::Ble: case Op::BltUn: case Op::BleUn: return less;
            case Op::Bgt: case Op::Bge: case Op::BgtUn: case Op::BgeUn: return !less;
            default: break;
            }
        }
        return {};
    }
    // An unsigned interval [lo,limit) only implies a signed lower bound
    // when either it fits within nonnegative Int32 values or carries an explicit signed lower bound.
    const bool left_range = ir::valid_below_unsigned(left) && right.kind == FactKind::I32;
    const bool right_range = ir::valid_below_unsigned(right) && left.kind == FactKind::I32;
    if (left_range || right_range) {
        const auto& range = left_range ? left : right;
        const auto limit = range.bits;
        const auto fixed = left_range ? right.bits : left.bits;
        const auto low = limit <= sign_bit ? range.high_bits
                       : (range.high_bits ? range.high_bits : sign_bit);
        if (limit <= sign_bit && low + 1u == limit) {
            return left_range ? branch_taken(op, i32(low), right) : branch_taken(op, left, i32(low));
        }
        if (limit <= fixed) {
            if (op == Op::Beq) return false;
            if (op == Op::BneUn) return true;
            if (op == Op::BltUn || op == Op::BleUn) return left_range;
            if (op == Op::BgtUn || op == Op::BgeUn) return right_range;
            if (limit <= sign_bit && fixed < sign_bit) {
                if (op == Op::Blt || op == Op::Ble) return left_range;
                if (op == Op::Bgt || op == Op::Bge) return right_range;
            }
        } else if (limit - 1 == fixed) {
            if (op == (left_range ? Op::BleUn : Op::BgeUn)) return true;
            if (op == (left_range ? Op::BgtUn : Op::BltUn)) return false;
            if (limit <= sign_bit) {
                if (op == (left_range ? Op::Ble : Op::Bge)) return true;
                if (op == (left_range ? Op::Bgt : Op::Blt)) return false;
            }
        }
        if (low != sign_bit) {
            const auto bound = low ^ sign_bit;
            const auto fixed_s = fixed ^ sign_bit;
            if (bound > fixed_s) {
                if (op == Op::Beq) return false;
                if (op == Op::BneUn) return true;
                if (op == Op::Bgt || op == Op::Bge) return left_range;
                if (op == Op::Blt || op == Op::Ble) return right_range;
            } else if (bound == fixed_s) {
                if (op == (left_range ? Op::Bge : Op::Ble)) return true;
                if (op == (left_range ? Op::Blt : Op::Bgt)) return false;
            }
            if (limit <= sign_bit && low > 0) {
                if (fixed < low) {
                    if (op == Op::BgtUn || op == Op::BgeUn) return left_range;
                    if (op == Op::BltUn || op == Op::BleUn) return right_range;
                } else if (fixed == low) {
                    if (op == (left_range ? Op::BgeUn : Op::BleUn)) return true;
                    if (op == (left_range ? Op::BltUn : Op::BgtUn)) return false;
                }
            }
        }
        return {};
    }
    // For a signed lower bound, only facts true for the entire interval
    // [bound, INT32_MAX] survive. Unsigned ordering does not follow.
    const bool lower_left = left.kind == FactKind::I32AtLeast && right.kind == FactKind::I32;
    const bool lower_right = right.kind == FactKind::I32AtLeast && left.kind == FactKind::I32;
    if (lower_left || lower_right) {
        const auto bound = (lower_left ? left.bits : right.bits) ^ sign_bit;
        const auto fixed = (lower_left ? right.bits : left.bits) ^ sign_bit;
        if (bound > fixed) {
            switch (op) {
            case Op::Beq: return false;
            case Op::BneUn: return true;
            case Op::Bgt: case Op::Bge: return lower_left;
            case Op::Blt: case Op::Ble: return lower_right;
            default: break;
            }
        } else if (bound == fixed) {
            if (bound == UINT32_MAX) {
                switch (op) {
                case Op::Beq: case Op::Bge: case Op::Ble: case Op::BgeUn: case Op::BleUn:
                    return true;
                case Op::BneUn: case Op::Bgt: case Op::Blt: case Op::BgtUn: case Op::BltUn:
                    return false;
                default: break;
                }
            }
            if (op == (lower_left ? Op::Bge : Op::Ble)) {
                return true;
            }
            if (op == (lower_left ? Op::Blt : Op::Bgt)) {
                return false;
            }
        }
        return std::nullopt;
    }
    if (!integer(left) || left.kind != right.kind) {
        return std::nullopt;
    }
    const uint32_t a = left.bits, b = right.bits;
    switch (op) {
    case Op::Beq: return a == b;
    case Op::BneUn: return a != b;
    case Op::BgtUn: return a > b;
    case Op::BgeUn: return a >= b;
    case Op::BltUn: return a < b;
    case Op::BleUn: return a <= b;
    default: break;
    }
    if (left.kind == FactKind::NativeUInt32) {
        // Both have proven zero upper halves, so their signed i8 order
        // agrees with their unsigned i4 order (not their signed i4 order).
        switch (op) {
        case Op::Bgt64: return a > b;
        case Op::Bge64: return a >= b;
        case Op::Blt64: return a < b;
        case Op::Ble64: return a <= b;
        default: return std::nullopt;
        }
    }
    switch (op) {
    case Op::Bgt: return (a ^ sign_bit) > (b ^ sign_bit);
    case Op::Bge: return (a ^ sign_bit) >= (b ^ sign_bit);
    case Op::Blt: return (a ^ sign_bit) < (b ^ sign_bit);
    case Op::Ble: return (a ^ sign_bit) <= (b ^ sign_bit);
    default: return std::nullopt;
    }
}

namespace {

// One fact is enough to remember the last conditional read on a straight
// fallthrough path. A receiver key is a stable argument or local slot, not a
// type or address. A new version invalidates every possible alias at once.
struct Read {
    uint32_t version = 0;
    uint32_t receiver = 0;
    uint32_t field = 0;
    uint32_t type = 0;
    Fact value;
    Op predicate = Op::Nop; // If present, value holds the compared constant.
};

// Derive a bound on the edge where the branch was not taken. Endpoints
// are bit patterns. Never wrap INT32_MAX into an apparent lower bound.
Fact fallthrough(Op op, uint32_t constant, bool reversed) {
    if (op == (reversed ? Op::Bgt : Op::Blt)) {
        return {FactKind::I32AtLeast, constant};
    }
    if (op == (reversed ? Op::Bge : Op::Ble) && constant != INT32_MAX) {
        return {FactKind::I32AtLeast, constant + 1};
    }
    if (op == (reversed ? Op::BleUn : Op::BgeUn) && constant) {
        return {FactKind::BelowUnsigned, constant};
    }
    if (op == (reversed ? Op::BltUn : Op::BgtUn) && constant != UINT32_MAX) {
        return {FactKind::BelowUnsigned, constant + 1};
    }
    return {};
}

class FieldReads {
public:
    explicit FieldReads(ir::CheckedMethod& method)
        : method_(method), slots_(method.slot_count) {}

    void invalidate() {
        ++version_;
        guard_ = {};
    }

    void step(const ir::Instruction& ins, Code code) {
        switch (ins.op) {
        case Op::Nop: return;
        case Op::ConstI32:
            slots_[ins.x] = {version_, 0, 0, 0, i32(ins.y)};
            return;
        case Op::Move: case Op::Move64:
            copy(ins.x, ins.y, code);
            return;
        case Op::ConvU1: case Op::ConvI1: case Op::ConvU2: case Op::ConvI2:
            // Comparison results are exactly 0 or 1 at every integer width.
            if (read(ins.y).predicate == Op::Nop) break;
            slots_[ins.x] = read(ins.y);
            return;
        case Op::Cgt: case Op::CgtUn: case Op::Clt: case Op::CltUn:
            predicate(ins.op, ins.x, read(ins.y), read(ins.z));
            return;
        case Op::Brfalse: case Op::Brtrue:
            test(ins.op, read(ins.x));
            return;
        case Op::Blt: case Op::Ble: case Op::Bgt: case Op::Bge:
        case Op::BltUn: case Op::BleUn: case Op::BgtUn: case Op::BgeUn:
            compare(ins.op, read(ins.x), read(ins.y));
            return;
        case Op::Managed: {
            auto& site = method_.sites[ins.y];
            if (site.binding.service) break;
            if (site.op == ir::ManagedOp::Copy) {
                copy(site.destination, site.source, code);
                return;
            }
            if (site.op == ir::ManagedOp::LoadField && site.binding.owner.kind == ir::Kind::Ref &&
                site.binding.symbol && site.count == 1) {
                const auto base = read(site.source);
                // A second field load on the same receiver is read-only.
                // Do not follow a path through a different heap object.
                if (!base.receiver || base.field ||
                    (guard_.receiver && guard_.receiver != base.receiver)) break;
                Read loaded{};
                if (site.result.kind == ir::Kind::I32 && site.result.type) {
                    loaded = {version_, base.receiver, site.binding.symbol, site.result.type, {}};
                    if (loaded.receiver == guard_.receiver && loaded.field == guard_.field &&
                        loaded.type == guard_.type) {
                        loaded.value = guard_.value;
                    }
                }
                slots_[site.destination] = loaded;
                return;
            }
            if (site.op == ir::ManagedOp::Call && code == Code::Call) {
                arguments(site);
            }
            break;
        }
        default: break;
        }
        // Calls, address-taking, writes (including indirect writes), unknown
        // operations and all other transfers end the current interval.
        invalidate();
    }

private:
    Read read(uint32_t slot) const {
        return slots_[slot].version == version_ ? slots_[slot] : Read{};
    }

    void copy(uint32_t dest, uint32_t source, Code code) {
        if ((code == Code::Stloc || code == Code::Ldloc) && read(source).predicate != Op::Nop) {
            // This scalar local cannot be the reference slot. Address-taking,
            // calls and every other store still retire its version.
            slots_[dest] = read(source);
        } else if (code == Code::Ldarg || code == Code::Ldloc) {
            slots_[dest] = {version_, source + 1, 0, 0, {}};
        } else if (code == Code::Dup) {
            slots_[dest] = read(source);
        } else {
            // Even a store of the same static type can replace the receiver.
            invalidate();
        }
    }

    void predicate(Op op, uint32_t dest, Read left, Read right) {
        const bool reversed = left.value.kind == FactKind::I32;
        const auto constant = reversed ? left.value : right.value;
        auto field = reversed ? right : left;
        if (!field.field || constant.kind != FactKind::I32 ||
            left.predicate != Op::Nop || right.predicate != Op::Nop) {
            invalidate();
            return;
        }
        const bool greater = (op == Op::Cgt || op == Op::CgtUn) != reversed;
        const bool is_signed = op == Op::Cgt || op == Op::Clt;
        field.predicate = is_signed ? (greater ? Op::Bgt : Op::Blt)
                                    : (greater ? Op::BgtUn : Op::BltUn);
        field.value = constant;
        slots_[dest] = field;
    }

    void test(Op branch, Read condition) {
        Op op = condition.predicate;
        if (op == Op::Nop) {
            invalidate();
            return;
        }
        if (branch == Op::Brfalse) {
            switch (op) {
            case Op::Bgt: op = Op::Ble; break;
            case Op::Blt: op = Op::Bge; break;
            case Op::BgtUn: op = Op::BleUn; break;
            case Op::BltUn: op = Op::BgeUn; break;
            default: invalidate(); return;
            }
        }
        guard_ = condition;
        guard_.predicate = Op::Nop;
        guard_.value = fallthrough(op, condition.value.bits, false);
    }

    void compare(Op op, Read left, Read right) {
        const bool reversed = left.value.kind == FactKind::I32;
        const auto constant = reversed ? left.value : right.value;
        guard_ = reversed ? right : left;
        if (!guard_.field || constant.kind != FactKind::I32 ||
            left.predicate != Op::Nop || right.predicate != Op::Nop) {
            invalidate();
            return;
        }
        guard_.value = fallthrough(op, constant.bits, reversed);
    }

    void arguments(ir::ManagedSite& site) const {
        const auto& params = site.binding.parameters;
        if (site.input_facts.size() != site.count || site.count < params.size()) {
            return;
        }
        const auto first = site.count - params.size();
        for (uint32_t i = 0; i < params.size(); ++i) {
            const auto loaded = read(static_cast<uint32_t>(site.source + first + i));
            auto& value = site.input_facts[first + i];
            if (loaded.field && loaded.predicate == Op::Nop && loaded.type == params[i].type &&
                params[i].kind == ir::Kind::I32 && value.kind == FactKind::Unknown) {
                value = loaded.value;
            }
        }
    }

    ir::CheckedMethod& method_;
    std::vector<Read> slots_;
    uint32_t version_ = 1;
    Read guard_;
};

Op invert_branch(Op op) noexcept {
    switch (op) {
    case Op::Beq: return Op::BneUn;
    case Op::BneUn: return Op::Beq;
    case Op::Blt: return Op::Bge;
    case Op::Bge: return Op::Blt;
    case Op::Bgt: return Op::Ble;
    case Op::Ble: return Op::Bgt;
    case Op::BltUn: return Op::BgeUn;
    case Op::BgeUn: return Op::BltUn;
    case Op::BgtUn: return Op::BleUn;
    case Op::BleUn: return Op::BgtUn;
    default: return Op::Nop;
    }
}

Op flip_branch(Op op) noexcept {
    switch (op) {
    case Op::Beq: case Op::BneUn: return op;
    case Op::Blt: return Op::Bgt;
    case Op::Bgt: return Op::Blt;
    case Op::Ble: return Op::Bge;
    case Op::Bge: return Op::Ble;
    case Op::BltUn: return Op::BgtUn;
    case Op::BgtUn: return Op::BltUn;
    case Op::BleUn: return Op::BgeUn;
    case Op::BgeUn: return Op::BleUn;
    default: return Op::Nop;
    }
}

// Identifies either an unexposed frame slot (ref_field == 0) or a depth-1
// reference field loaded directly from that frame slot (ref_field != 0).
struct ReceiverKey {
    uint32_t slot = 0;
    uint32_t ref_field = 0;

    bool operator==(const ReceiverKey& other) const noexcept {
        return slot == other.slot && ref_field == other.ref_field;
    }
};

struct BelowFact {
    uint32_t index_slot = 0;
    ReceiverKey receiver{};
    uint32_t field = 0; // 0 = array length, >0 = FieldId
    uint32_t max_value = INT32_MAX;
    bool immutable = false;
    bool nonnegative = false;

    bool same_key(const BelowFact& other) const noexcept {
        return index_slot == other.index_slot && receiver == other.receiver &&
               field == other.field;
    }

    bool operator==(const BelowFact& other) const noexcept {
        return same_key(other) && max_value == other.max_value &&
               immutable == other.immutable && nonnegative == other.nonnegative;
    }
};

struct MinLengthFact {
    ReceiverKey receiver{};
    uint32_t field = 0; // 0 = array length, >0 = FieldId
    uint32_t min_len = 0; // Proven (uint32_t)length >= min_len (>= 1).
    uint32_t max_value = INT32_MAX;
    bool immutable = false;
    bool nonnegative = false;

    bool same_key(const MinLengthFact& other) const noexcept {
        return receiver == other.receiver && field == other.field;
    }

    bool operator==(const MinLengthFact& other) const noexcept {
        return same_key(other) && min_len == other.min_len && max_value == other.max_value &&
               immutable == other.immutable && nonnegative == other.nonnegative;
    }
};

enum class ValKind : std::uint8_t {
    None, ConstI32, Var, Length, CompareLength, CompareZero, CompareMinLen, CompareVar,
    SubLenConst, SubVarConst, AddVarConst
};

struct SlotVal {
    ValKind kind = ValKind::None;
    uint32_t slot = 0;          // Var / Compare / SubVarConst / AddVarConst frame slot
    uint32_t ref_field = 0;     // Var depth-1 ref field id (0 = frame slot itself)
    ReceiverKey receiver{};     // Length / CompareLength / CompareMinLen / SubLenConst receiver
    uint32_t field = 0;         // Length / CompareLength / CompareMinLen / SubLenConst field id
    uint32_t bits = 0;          // ConstI32 / CompareZero / CompareMinLen / SubLenConst / CompareVar rhs
    uint32_t max_value = INT32_MAX;
    Op cmp_op = Op::Nop;        // Compare* branch op when value != 0
    bool immutable = false;
    bool nonnegative = false;
    bool native_width = false;

    bool references_slot(uint32_t frame_slot) const noexcept {
        switch (kind) {
        case ValKind::Var:
        case ValKind::CompareZero:
        case ValKind::SubVarConst:
        case ValKind::AddVarConst:
            return slot == frame_slot;
        case ValKind::CompareVar:
            return slot == frame_slot || bits == frame_slot;
        case ValKind::Length:
        case ValKind::CompareMinLen:
        case ValKind::SubLenConst:
            return receiver.slot == frame_slot;
        case ValKind::CompareLength:
            return slot == frame_slot || receiver.slot == frame_slot;
        default:
            return false;
        }
    }

    bool uses_ref_field() const noexcept {
        switch (kind) {
        case ValKind::Var:
            return ref_field != 0;
        case ValKind::Length:
        case ValKind::CompareLength:
        case ValKind::CompareMinLen:
        case ValKind::SubLenConst:
            return receiver.ref_field != 0;
        default:
            return false;
        }
    }

    uint32_t active_ref_field() const noexcept {
        return kind == ValKind::Var ? ref_field : receiver.ref_field;
    }

    bool operator==(const SlotVal& other) const noexcept {
        return kind == other.kind && slot == other.slot && ref_field == other.ref_field &&
               receiver == other.receiver && field == other.field && bits == other.bits &&
               max_value == other.max_value && cmp_op == other.cmp_op &&
               immutable == other.immutable && nonnegative == other.nonnegative &&
               native_width == other.native_width;
    }
};

SlotVal make_const_val(uint32_t bits) noexcept {
    SlotVal v{};
    v.kind = ValKind::ConstI32;
    v.bits = bits;
    return v;
}

SlotVal make_var_val(uint32_t slot, uint32_t ref_field = 0, bool native_width = false) noexcept {
    SlotVal v{};
    v.kind = ValKind::Var;
    v.slot = slot;
    v.ref_field = ref_field;
    v.native_width = native_width;
    return v;
}

SlotVal make_len_val(ReceiverKey receiver, uint32_t field, uint32_t max_value,
                     bool immutable, bool nonnegative, bool native_width) noexcept {
    SlotVal v{};
    v.kind = ValKind::Length;
    v.receiver = receiver;
    v.field = field;
    v.max_value = max_value;
    v.immutable = immutable;
    v.nonnegative = nonnegative;
    v.native_width = native_width;
    return v;
}

bool same_compare(const SlotVal& a, const SlotVal& b) noexcept {
    return a.kind == b.kind && a.slot == b.slot && a.ref_field == b.ref_field &&
           a.receiver == b.receiver && a.field == b.field && a.bits == b.bits &&
           a.cmp_op == b.cmp_op && a.native_width == b.native_width;
}

bool min_len_condition_holds(Op op, uint32_t c) noexcept {
    switch (op) {
    case Op::Beq:
    case Op::Bge:
    case Op::BgeUn:
        return c >= 1u && c <= INT32_MAX;
    case Op::BneUn:
        return c == 0u;
    case Op::Bgt:
    case Op::BgtUn:
        return c < INT32_MAX;
    default:
        return false;
    }
}

bool asserts_only_on_nonzero(const SlotVal& v) noexcept {
    if (v.kind == ValKind::CompareLength) {
        return v.cmp_op == Op::BltUn;
    }
    if (v.kind == ValKind::CompareZero) {
        return (v.cmp_op == Op::Bge && v.bits < sign_bit) ||
               (v.cmp_op == Op::Bgt && (v.bits < sign_bit || v.bits == UINT32_MAX));
    }
    if (v.kind == ValKind::CompareMinLen) {
        return min_len_condition_holds(v.cmp_op, v.bits) &&
               !min_len_condition_holds(invert_branch(v.cmp_op), v.bits);
    }
    return false;
}

bool asserts_only_on_zero(const SlotVal& v) noexcept {
    if (v.kind == ValKind::CompareLength) {
        return v.cmp_op == Op::BgeUn;
    }
    if (v.kind == ValKind::CompareZero) {
        return (v.cmp_op == Op::Blt && v.bits < sign_bit) ||
               (v.cmp_op == Op::Ble && (v.bits < sign_bit || v.bits == UINT32_MAX));
    }
    if (v.kind == ValKind::CompareMinLen) {
        return min_len_condition_holds(invert_branch(v.cmp_op), v.bits) &&
               !min_len_condition_holds(v.cmp_op, v.bits);
    }
    return false;
}

SlotVal merge_edge_val(const SlotVal& a, const SlotVal& b) noexcept {
    if (a.kind == ValKind::None || b.kind == ValKind::None) return {};
    if (a.kind == ValKind::ConstI32 && b.kind == ValKind::ConstI32) {
        return a.bits == b.bits ? a : SlotVal{};
    }
    if ((a.kind == ValKind::CompareLength || a.kind == ValKind::CompareZero ||
         a.kind == ValKind::CompareMinLen || a.kind == ValKind::CompareVar) && same_compare(a, b)) {
        SlotVal merged = a;
        merged.max_value = (std::max)(a.max_value, b.max_value);
        merged.immutable = a.immutable && b.immutable;
        merged.nonnegative = a.nonnegative && b.nonnegative;
        return merged;
    }
    if (a.kind == ValKind::ConstI32) {
        if (a.bits == 0 && asserts_only_on_nonzero(b)) return b;
        if (a.bits == 1 && asserts_only_on_zero(b)) return b;
        return {};
    }
    if (b.kind == ValKind::ConstI32) {
        if (b.bits == 0 && asserts_only_on_nonzero(a)) return a;
        if (b.bits == 1 && asserts_only_on_zero(a)) return a;
        return {};
    }
    return {};
}

struct EdgeVal {
    uint32_t slot = 0;
    SlotVal val{};
};

struct BlockFacts {
    std::vector<BelowFact> below;
    std::vector<BelowFact> signed_below;
    std::vector<MinLengthFact> min_lengths;
    std::vector<uint32_t> nonneg;
    std::vector<EdgeVal> stack_vals;

    bool has_nonneg(uint32_t slot) const noexcept {
        return std::binary_search(nonneg.begin(), nonneg.end(), slot);
    }

    void add_below(BelowFact item) {
        for (auto& existing : below) {
            if (existing.same_key(item)) {
                existing.max_value = (std::min)(existing.max_value, item.max_value);
                existing.immutable = existing.immutable || item.immutable;
                existing.nonnegative = existing.nonnegative || item.nonnegative;
                return;
            }
        }
        if (below.size() < 16) below.push_back(item);
    }

    void add_signed_below(BelowFact item) {
        if (!item.nonnegative) return;
        for (auto& existing : signed_below) {
            if (existing.same_key(item)) {
                existing.max_value = (std::min)(existing.max_value, item.max_value);
                existing.immutable = existing.immutable || item.immutable;
                if (has_nonneg(item.index_slot)) add_below(existing);
                return;
            }
        }
        if (signed_below.size() < 16) {
            signed_below.push_back(item);
            if (has_nonneg(item.index_slot)) add_below(item);
        }
    }

    void add_nonneg(uint32_t slot) {
        if (nonneg.size() < 16) {
            const auto pos = std::lower_bound(nonneg.begin(), nonneg.end(), slot);
            if (pos == nonneg.end() || *pos != slot) nonneg.insert(pos, slot);
        }
        for (const auto& sb : signed_below) {
            if (sb.index_slot == slot && sb.nonnegative) {
                add_below(sb);
            }
        }
    }

    void add_min_length(MinLengthFact item) {
        if (item.min_len == 0) return;
        for (auto& existing : min_lengths) {
            if (existing.same_key(item)) {
                existing.min_len = (std::max)(existing.min_len, item.min_len);
                existing.max_value = (std::min)(existing.max_value, item.max_value);
                existing.immutable = existing.immutable || item.immutable;
                existing.nonnegative = existing.nonnegative || item.nonnegative;
                return;
            }
        }
        if (min_lengths.size() < 16) min_lengths.push_back(item);
    }

    bool intersect_with(const BlockFacts& incoming) {
        bool changed = false;
        const auto merge_below = [&](std::vector<BelowFact>& dst, const std::vector<BelowFact>& src) {
            std::vector<BelowFact> next;
            for (const auto& item : dst) {
                const auto found = std::find_if(src.begin(), src.end(),
                    [&](const BelowFact& other) { return item.same_key(other); });
                if (found != src.end()) {
                    BelowFact merged = item;
                    merged.max_value = (std::max)(item.max_value, found->max_value);
                    merged.immutable = item.immutable && found->immutable;
                    merged.nonnegative = item.nonnegative && found->nonnegative;
                    if (!(merged == item)) changed = true;
                    next.push_back(merged);
                } else {
                    changed = true;
                }
            }
            dst = std::move(next);
        };
        merge_below(below, incoming.below);
        merge_below(signed_below, incoming.signed_below);

        std::vector<MinLengthFact> next_min;
        for (const auto& item : min_lengths) {
            const auto found = std::find_if(incoming.min_lengths.begin(), incoming.min_lengths.end(),
                [&](const MinLengthFact& other) { return item.same_key(other); });
            if (found != incoming.min_lengths.end()) {
                MinLengthFact merged = item;
                merged.min_len = (std::min)(item.min_len, found->min_len);
                merged.max_value = (std::max)(item.max_value, found->max_value);
                merged.immutable = item.immutable && found->immutable;
                merged.nonnegative = item.nonnegative && found->nonnegative;
                if (!(merged == item)) changed = true;
                next_min.push_back(merged);
            } else {
                changed = true;
            }
        }
        min_lengths = std::move(next_min);

        std::vector<uint32_t> next_nonneg;
        for (const auto slot : nonneg) {
            if (incoming.has_nonneg(slot)) {
                next_nonneg.push_back(slot);
            } else {
                changed = true;
            }
        }
        nonneg = std::move(next_nonneg);

        std::vector<EdgeVal> next_stack;
        for (const auto& item : stack_vals) {
            const auto found = std::find_if(incoming.stack_vals.begin(), incoming.stack_vals.end(),
                [&](const EdgeVal& other) { return other.slot == item.slot; });
            if (found != incoming.stack_vals.end()) {
                const auto merged = merge_edge_val(item.val, found->val);
                if (merged.kind != ValKind::None) {
                    if (!(merged == item.val)) changed = true;
                    next_stack.push_back({item.slot, merged});
                } else {
                    changed = true;
                }
            } else {
                changed = true;
            }
        }
        stack_vals = std::move(next_stack);
        return changed;
    }
};

// Monotonic CFG fixpoint over checked.blocks establishing dominated
// (uint)index < (uint)length and index >= 0 relations for unexposed frame slots.
void refine_length_bounds(const std::vector<Decoded>& code, ir::CheckedMethod& checked,
                          void* query_context, LengthQuery length_query,
                          const std::vector<ir::Fact>* entry_facts) {
    const uint32_t frame = checked.argument_count + checked.local_count;
    if (checked.blocks.empty() || checked.instructions.empty() || checked.blocks.size() > 256 ||
        checked.instructions.size() > 4096 || checked.slot_count > 512 || frame > checked.slot_count) {
        return;
    }
    const bool has_calls = std::any_of(checked.sites.begin(), checked.sites.end(), [](const auto& s) {
        return (s.op == ir::ManagedOp::Call || s.op == ir::ManagedOp::CallVirt ||
                s.op == ir::ManagedOp::NewObject) && !s.binding.service && s.count >= 1;
    });
    if (!has_calls) return;

    // Pre-scan the entire original IL stream for any taken slot addresses.
    std::vector<bool> exposed(frame, false);
    for (const auto& ins : code) {
        if (ins.code == Code::Ldarga && ins.operand < checked.argument_count) {
            exposed[ins.operand] = true;
        } else if (ins.code == Code::Ldloca && ins.operand < checked.local_count) {
            exposed[checked.argument_count + ins.operand] = true;
        }
    }

    // Map each checked instruction to its original decoded instruction.
    std::vector<const Decoded*> decoded(checked.instructions.size(), nullptr);
    for (std::size_t i = 0; i < checked.instructions.size(); ++i) {
        const auto offset = checked.instructions[i].il_offset;
        const auto it = std::lower_bound(code.begin(), code.end(), offset,
            [](const Decoded& item, uint32_t target) { return item.il_offset < target; });
        if (it == code.end() || it->il_offset != offset) return;
        decoded[i] = &*it;
    }

    const auto num_blocks = static_cast<uint32_t>(checked.blocks.size());
    std::vector<uint32_t> ins_to_block(checked.instructions.size(), UINT32_MAX);
    for (uint32_t b = 0; b < num_blocks; ++b) {
        const auto& blk = checked.blocks[b];
        if (!blk.count || blk.first >= checked.instructions.size() ||
            blk.count > checked.instructions.size() - blk.first) {
            return;
        }
        ins_to_block[blk.first] = b;
    }
    const auto block_at_il = [&](uint32_t il_offset) -> uint32_t {
        for (uint32_t b = 0; b < num_blocks; ++b) {
            if (checked.instructions[checked.blocks[b].first].il_offset == il_offset) return b;
        }
        return UINT32_MAX;
    };

    // Seed Block 0 from verified caller-provided entry facts when present.
    BlockFacts initial{};
    if (entry_facts && entry_facts->size() == checked.argument_count && checked.argument_count <= 16) {
        for (uint32_t q = 0; q < checked.argument_count; ++q) {
            if (exposed[q]) continue;
            const auto& fq = (*entry_facts)[q];
            if (((fq.kind == FactKind::I32 || fq.kind == FactKind::I32AtLeast) && fq.bits < sign_bit) ||
                (ir::valid_below_unsigned(fq) && fq.bits <= sign_bit)) {
                initial.add_nonneg(q);
            }
        }
        for (uint32_t p = 0; p < checked.argument_count; ++p) {
            if (exposed[p]) continue;
            const auto& fp = (*entry_facts)[p];
            if (!fp.order_key) continue;
            uint32_t field = UINT32_MAX;
            bool immutable = false;
            if (fp.kind == FactKind::NonNull) {
                field = fp.bits;
                immutable = (field == 0);
            } else if (fp.kind == FactKind::Array && fp.bits <= INT32_MAX) {
                field = 0;
                immutable = true;
            }
            if (field == UINT32_MAX) continue;
            for (uint32_t q = 0; q < checked.argument_count; ++q) {
                if (p == q || exposed[q]) continue;
                const auto& fq = (*entry_facts)[q];
                if (!fq.order_key || fq.order_key >= fp.order_key) continue;
                if (!unsigned_ranked_i32(fq)) continue;
                // Only array length (field == 0) is known inherently nonnegative
                // from entry_facts alone; a signed user field (field != 0) can be
                // negative (e.g. -1 >u INT32_MAX), so never infer nonneg from fq.
                const bool nonneg = (field == 0);
                initial.add_below({q, ReceiverKey{p, 0}, field, INT32_MAX, immutable, nonneg});
            }
        }
    }

    const auto apply_condition = [](BlockFacts& out, Op cond, const SlotVal& lhs, const SlotVal& rhs) {
        const auto apply_var_len = [&](Op op, const SlotVal& v, const SlotVal& l) {
            if (v.ref_field != 0 || v.native_width != l.native_width) return;
            if (op == Op::BltUn) {
                out.add_below({v.slot, l.receiver, l.field, l.max_value, l.immutable, l.nonnegative});
                if (l.nonnegative) out.add_nonneg(v.slot);
            } else if (op == Op::Blt && !v.native_width) {
                if (out.has_nonneg(v.slot)) {
                    // 0 <= index < len implies both index and len are nonnegative.
                    out.add_below({v.slot, l.receiver, l.field, l.max_value, l.immutable, true});
                } else if (l.nonnegative) {
                    out.add_signed_below({v.slot, l.receiver, l.field, l.max_value, l.immutable, true});
                }
            }
        };
        const auto apply_var_const = [&](Op op, const SlotVal& v, uint32_t c) {
            if (v.ref_field != 0 || v.native_width) return;
            if ((op == Op::Bge && c < sign_bit) || (op == Op::Bgt && (c < sign_bit || c == UINT32_MAX))) {
                out.add_nonneg(v.slot);
            }
        };
        const auto apply_len_const = [&](Op op, const SlotVal& l, uint32_t c) {
            if (l.native_width) return;
            uint32_t min_len = 0;
            bool force_nonneg = false;
            switch (op) {
            case Op::Beq:
                if (c >= 1u && c <= INT32_MAX) min_len = c;
                break;
            case Op::BneUn:
                if (c == 0u) min_len = 1u;
                break;
            case Op::Bge:
                if (c >= 1u && c <= INT32_MAX) {
                    min_len = c;
                    force_nonneg = true;
                }
                break;
            case Op::BgeUn:
                if (c >= 1u && c <= INT32_MAX) min_len = c;
                break;
            case Op::Bgt:
                if (c < INT32_MAX) {
                    min_len = c + 1u;
                    force_nonneg = true;
                }
                break;
            case Op::BgtUn:
                if (c < INT32_MAX) min_len = c + 1u;
                break;
            default:
                break;
            }
            if (min_len) {
                out.add_min_length({l.receiver, l.field, min_len, l.max_value,
                                    l.immutable, l.nonnegative || force_nonneg});
            }
        };
        const auto apply_var_var = [&](Op op, const SlotVal& a, const SlotVal& b) {
            if (a.ref_field != 0 || b.ref_field != 0 || a.native_width || b.native_width) return;
            if ((op == Op::Bge || op == Op::Bgt) && out.has_nonneg(b.slot)) {
                out.add_nonneg(a.slot);
            } else if ((op == Op::Ble || op == Op::Blt) && out.has_nonneg(a.slot)) {
                out.add_nonneg(b.slot);
            } else if (op == Op::Beq) {
                if (out.has_nonneg(b.slot)) out.add_nonneg(a.slot);
                else if (out.has_nonneg(a.slot)) out.add_nonneg(b.slot);
            }
        };
        if (lhs.kind == ValKind::Var && rhs.kind == ValKind::Length) {
            apply_var_len(cond, lhs, rhs);
        } else if (lhs.kind == ValKind::Length && rhs.kind == ValKind::Var) {
            apply_var_len(flip_branch(cond), rhs, lhs);
        } else if (lhs.kind == ValKind::Var && rhs.kind == ValKind::Var) {
            apply_var_var(cond, lhs, rhs);
        } else if (lhs.kind == ValKind::Var && rhs.kind == ValKind::ConstI32) {
            apply_var_const(cond, lhs, rhs.bits);
        } else if (lhs.kind == ValKind::ConstI32 && rhs.kind == ValKind::Var) {
            apply_var_const(flip_branch(cond), rhs, lhs.bits);
        } else if (lhs.kind == ValKind::Length && rhs.kind == ValKind::ConstI32) {
            apply_len_const(cond, lhs, rhs.bits);
        } else if (lhs.kind == ValKind::ConstI32 && rhs.kind == ValKind::Length) {
            apply_len_const(flip_branch(cond), rhs, lhs.bits);
        }
    };

    const auto annotate_site = [&](ir::ManagedSite& site, const std::vector<SlotVal>& vals,
                                   const BlockFacts& facts) {
        if (site.binding.service || site.input_facts.size() != site.count || !site.count) return;
        const auto param_kind = [&](uint32_t arg_index) -> ir::Kind {
            const uint32_t receiver = (site.op != ir::ManagedOp::NewObject &&
                                       site.binding.owner.kind != ir::Kind::Void) ? 1u : 0u;
            if (arg_index < receiver) return site.binding.owner.kind;
            const uint32_t p = arg_index - receiver;
            return p < site.binding.parameters.size() ? site.binding.parameters[p].kind : ir::Kind::Void;
        };
        // First propagate simple nonnegative bounds on scalar arguments.
        for (uint32_t q = 0; q < site.count; ++q) {
            if (site.source + q >= vals.size()) break;
            const auto& vq = vals[site.source + q];
            if (vq.kind != ValKind::Var || vq.ref_field != 0 || vq.native_width ||
                param_kind(q) != ir::Kind::I32) continue;
            if (!facts.has_nonneg(vq.slot)) continue;
            auto& ifact = site.input_facts[q];
            if (ifact.kind == FactKind::Unknown) {
                ifact = {FactKind::I32AtLeast, 0};
            } else if (ifact.kind == FactKind::I32AtLeast && (ifact.bits & sign_bit)) {
                ifact.bits = 0;
            }
        }
        // Then attach at most one relational (receiver, index) order pair per site.
        if (site.count < 2 || (facts.below.empty() && facts.min_lengths.empty())) return;
        const auto attach_order = [&](uint32_t p, uint32_t q, uint32_t field, bool nonneg,
                                      std::optional<uint32_t> const_idx) -> bool {
            auto& rf = site.input_facts[p];
            auto& ifact = site.input_facts[q];
            if (rf.order_key || ifact.order_key) return false;
            const bool ref_ok =
                rf.kind == FactKind::Unknown || rf.kind == FactKind::MaybeArray ||
                rf.kind == FactKind::MaybeReference || rf.kind == FactKind::NonEmptyString ||
                (rf.kind == FactKind::NonNull && (!rf.bits || rf.bits == field)) ||
                (rf.kind == FactKind::Array && field == 0 && rf.bits <= INT32_MAX) ||
                (rf.kind == FactKind::StringLiteral && field != 0 && rf.bits <= INT32_MAX);
            if (!ref_ok) return false;
            const bool idx_ok =
                ifact.kind == FactKind::Unknown || ifact.kind == FactKind::I32AtLeast ||
                ir::valid_below_unsigned(ifact) ||
                (ifact.kind == FactKind::I32 && (!nonneg || ifact.bits < sign_bit));
            if (!idx_ok) return false;

            if (rf.kind == FactKind::Unknown || rf.kind == FactKind::MaybeArray ||
                rf.kind == FactKind::MaybeReference || rf.kind == FactKind::NonEmptyString ||
                rf.kind == FactKind::NonNull) {
                rf.kind = FactKind::NonNull;
                rf.bits = field;
            }
            rf.order_key = 2;

            if (ifact.kind == FactKind::Unknown) {
                if (const_idx) {
                    ifact = {FactKind::I32, *const_idx};
                } else {
                    ifact = {FactKind::I32AtLeast, nonneg ? 0u : sign_bit};
                }
            } else if (ifact.kind == FactKind::I32AtLeast && nonneg && (ifact.bits & sign_bit)) {
                ifact.bits = 0;
            } else if (ifact.kind == FactKind::BelowUnsigned && nonneg && ifact.bits > sign_bit) {
                ifact.bits = sign_bit;
                ifact.high_bits = 0;
            }
            ifact.order_key = 1;
            return true;
        };
        for (uint32_t p = 0; p < site.count; ++p) {
            if (site.source + p >= vals.size()) break;
            const auto& vp = vals[site.source + p];
            if (vp.kind != ValKind::Var || vp.native_width || param_kind(p) != ir::Kind::Ref) continue;
            const ReceiverKey recv{vp.slot, vp.ref_field};
            for (uint32_t q = 0; q < site.count; ++q) {
                if (p == q || site.source + q >= vals.size()) continue;
                if (param_kind(q) != ir::Kind::I32) continue;
                const auto& vq = vals[site.source + q];
                if (vq.kind == ValKind::Var && vq.ref_field == 0 && !vq.native_width) {
                    for (const auto& rel : facts.below) {
                        if (rel.receiver == recv && rel.index_slot == vq.slot) {
                            if (attach_order(p, q, rel.field, rel.nonnegative, std::nullopt)) return;
                        }
                    }
                }
                for (const auto& ml : facts.min_lengths) {
                    if (!(ml.receiver == recv)) continue;
                    const auto& ifact = site.input_facts[q];
                    std::optional<uint32_t> const_idx;
                    bool in_range = false;
                    if (vq.kind == ValKind::ConstI32 && !vq.native_width && vq.bits < ml.min_len) {
                        const_idx = vq.bits;
                        in_range = true;
                    } else if (ifact.kind == FactKind::I32 && ifact.bits < ml.min_len) {
                        in_range = true;
                    } else if (ir::valid_below_unsigned(ifact) &&
                               ifact.bits <= ml.min_len) {
                        in_range = true;
                    } else if (vq.kind == ValKind::SubLenConst && !vq.native_width &&
                               vq.receiver == recv && vq.field == ml.field &&
                               vq.nonnegative && vq.bits >= 1u && vq.bits <= ml.min_len) {
                        in_range = true;
                    }
                    if (in_range && attach_order(p, q, ml.field, ml.nonnegative || vq.nonnegative, const_idx)) {
                        return;
                    }
                }
            }
        }
    };

    const auto run_block = [&](uint32_t b, BlockFacts facts, bool annotate, auto&& on_edge) {
        const auto& blk = checked.blocks[b];
        std::vector<SlotVal> vals(checked.slot_count);
        for (const auto& ev : facts.stack_vals) {
            if (ev.slot >= frame && ev.slot < vals.size()) vals[ev.slot] = ev.val;
        }
        facts.stack_vals.clear();

        const auto kill_slot = [&](uint32_t frame_slot) {
            const auto matches_slot = [frame_slot](const BelowFact& item) {
                return item.index_slot == frame_slot || item.receiver.slot == frame_slot;
            };
            facts.below.erase(std::remove_if(facts.below.begin(), facts.below.end(), matches_slot),
                              facts.below.end());
            facts.signed_below.erase(std::remove_if(facts.signed_below.begin(), facts.signed_below.end(),
                                                    matches_slot),
                                     facts.signed_below.end());
            facts.min_lengths.erase(std::remove_if(facts.min_lengths.begin(), facts.min_lengths.end(),
                [frame_slot](const MinLengthFact& item) { return item.receiver.slot == frame_slot; }),
                facts.min_lengths.end());
            const auto pos = std::lower_bound(facts.nonneg.begin(), facts.nonneg.end(), frame_slot);
            if (pos != facts.nonneg.end() && *pos == frame_slot) facts.nonneg.erase(pos);
            for (auto& v : vals) {
                if (v.references_slot(frame_slot)) v = {};
            }
        };

        const auto kill_fields = [&](uint32_t specific_field, bool include_immutable) {
            const auto field_killed = [&](uint32_t field, bool imm) {
                if (specific_field) return field == specific_field && (include_immutable || !imm);
                if (include_immutable) return field != 0; // Array length (0) is permanently immutable.
                return !imm;
            };
            const auto ref_killed = [&](uint32_t ref_field) {
                if (!ref_field) return false;
                // Any non-getter call or unknown write invalidates depth-1 reference field aliases.
                return !specific_field || ref_field == specific_field;
            };
            const auto kill_below = [&](const BelowFact& item) {
                return field_killed(item.field, item.immutable) || ref_killed(item.receiver.ref_field);
            };
            facts.below.erase(std::remove_if(facts.below.begin(), facts.below.end(), kill_below),
                              facts.below.end());
            facts.signed_below.erase(std::remove_if(facts.signed_below.begin(), facts.signed_below.end(),
                                                    kill_below),
                                     facts.signed_below.end());
            facts.min_lengths.erase(std::remove_if(facts.min_lengths.begin(), facts.min_lengths.end(),
                [&](const MinLengthFact& item) {
                    return field_killed(item.field, item.immutable) || ref_killed(item.receiver.ref_field);
                }), facts.min_lengths.end());
            for (auto& v : vals) {
                if (v.uses_ref_field() && ref_killed(v.active_ref_field())) {
                    v = {};
                } else if ((v.kind == ValKind::Length || v.kind == ValKind::CompareLength ||
                            v.kind == ValKind::CompareMinLen || v.kind == ValKind::SubLenConst) &&
                           field_killed(v.field, v.immutable)) {
                    v = {};
                }
            }
        };

        const uint32_t end = blk.first + blk.count;
        for (uint32_t idx = blk.first; idx < end; ++idx) {
            const auto& ins = checked.instructions[idx];
            const auto& dec = *decoded[idx];
            if (!dec.prefixes.empty()) {
                kill_fields(0, true);
                vals.assign(checked.slot_count, {});
                continue;
            }
            const auto set_val = [&](uint32_t slot, SlotVal value) {
                if (slot < vals.size()) vals[slot] = value;
            };
            const auto get_val = [&](uint32_t slot) -> SlotVal {
                return slot < vals.size() ? vals[slot] : SlotVal{};
            };
            switch (ins.op) {
            case Op::Nop:
                break;
            case Op::ConstI32:
                set_val(ins.x, make_const_val(ins.y));
                break;
            case Op::Move:
                if (dec.code == Code::Ldarg || dec.code == Code::Ldloc) {
                    if (ins.y < frame && !exposed[ins.y]) {
                        const auto saved = get_val(ins.y);
                        if (saved.kind == ValKind::CompareLength || saved.kind == ValKind::CompareZero ||
                            saved.kind == ValKind::CompareMinLen || saved.kind == ValKind::CompareVar) {
                            set_val(ins.x, saved);
                        } else {
                            set_val(ins.x, make_var_val(ins.y));
                        }
                    } else {
                        set_val(ins.x, {});
                    }
                } else if (dec.code == Code::Starg || dec.code == Code::Stloc) {
                    const auto src = get_val(ins.y);
                    if (ins.y >= frame) set_val(ins.y, {});
                    if (ins.x < frame) {
                        const bool src_was_nonneg = src.kind == ValKind::Var && src.ref_field == 0 &&
                                                    !src.native_width && facts.has_nonneg(src.slot);
                        std::vector<BelowFact> preserved_signed;
                        if (src.kind == ValKind::SubVarConst) {
                            for (const auto& sb : facts.signed_below) {
                                if (sb.index_slot == src.slot && sb.receiver.slot != ins.x) {
                                    preserved_signed.push_back(sb);
                                }
                            }
                        }
                        kill_slot(ins.x);
                        if (!exposed[ins.x]) {
                            if ((src.kind == ValKind::CompareLength || src.kind == ValKind::CompareZero ||
                                 src.kind == ValKind::CompareMinLen || src.kind == ValKind::CompareVar) &&
                                !src.references_slot(ins.x)) {
                                set_val(ins.x, src);
                            } else if ((src.kind == ValKind::ConstI32 && src.bits < sign_bit) ||
                                       src.kind == ValKind::AddVarConst || src_was_nonneg) {
                                facts.add_nonneg(ins.x);
                            } else if (src.kind == ValKind::SubLenConst && src.receiver.slot != ins.x) {
                                facts.add_signed_below({ins.x, src.receiver, src.field, src.max_value,
                                                        src.immutable, true});
                                if (src.nonnegative && src.bits >= 1u) {
                                    for (const auto& ml : facts.min_lengths) {
                                        if (ml.receiver == src.receiver && ml.field == src.field &&
                                            src.bits <= ml.min_len) {
                                            facts.add_nonneg(ins.x);
                                            break;
                                        }
                                    }
                                }
                            } else if (src.kind == ValKind::SubVarConst) {
                                for (auto sb : preserved_signed) {
                                    sb.index_slot = ins.x;
                                    facts.add_signed_below(sb);
                                }
                            }
                        }
                    }
                } else if (dec.code == Code::Dup) {
                    set_val(ins.x, get_val(ins.y));
                } else {
                    if (ins.x < frame) kill_slot(ins.x);
                    set_val(ins.x, {});
                }
                break;
            case Op::Move64:
                if (dec.code == Code::Dup) {
                    set_val(ins.x, get_val(ins.y));
                } else {
                    if (ins.x < frame) kill_slot(ins.x);
                    set_val(ins.x, {});
                }
                break;
            case Op::Add: {
                const auto lhs = get_val(ins.y);
                const auto rhs = get_val(ins.z);
                if (ins.z >= frame && ins.z != ins.x) set_val(ins.z, {});
                SlotVal result{};
                const auto* var = lhs.kind == ValKind::Var ? &lhs
                                : rhs.kind == ValKind::Var ? &rhs : nullptr;
                const auto* k = lhs.kind == ValKind::ConstI32 ? &lhs
                              : rhs.kind == ValKind::ConstI32 ? &rhs : nullptr;
                if (var && k && var->ref_field == 0 && !var->native_width &&
                    k->bits >= 1u && k->bits <= INT32_MAX && facts.has_nonneg(var->slot)) {
                    for (const auto& rel : facts.below) {
                        if (rel.index_slot == var->slot && rel.nonnegative &&
                            rel.max_value >= 1u && rel.max_value <= INT32_MAX &&
                            k->bits <= static_cast<uint32_t>(INT32_MAX) - (rel.max_value - 1u)) {
                            result.kind = ValKind::AddVarConst;
                            result.slot = var->slot;
                            break;
                        }
                    }
                }
                if (ins.x < frame) kill_slot(ins.x);
                set_val(ins.x, result);
                break;
            }
            case Op::Sub: {
                const auto lhs = get_val(ins.y);
                const auto rhs = get_val(ins.z);
                if (ins.z >= frame && ins.z != ins.x) set_val(ins.z, {});
                SlotVal result{};
                if (rhs.kind == ValKind::ConstI32 && rhs.bits >= 1u && rhs.bits <= INT32_MAX) {
                    if (lhs.kind == ValKind::Length && !lhs.native_width && lhs.nonnegative) {
                        result.kind = ValKind::SubLenConst;
                        result.receiver = lhs.receiver;
                        result.field = lhs.field;
                        result.bits = rhs.bits;
                        result.max_value = lhs.max_value;
                        result.immutable = lhs.immutable;
                        result.nonnegative = true;
                    } else if (lhs.kind == ValKind::Var && lhs.ref_field == 0 &&
                               !lhs.native_width && facts.has_nonneg(lhs.slot)) {
                        result.kind = ValKind::SubVarConst;
                        result.slot = lhs.slot;
                    }
                }
                if (ins.x < frame) kill_slot(ins.x);
                set_val(ins.x, result);
                break;
            }
            case Op::ConvI4: {
                const auto src = get_val(ins.y);
                if (src.kind == ValKind::Length && src.field == 0) {
                    auto next = src;
                    next.native_width = false;
                    set_val(ins.x, next);
                } else {
                    set_val(ins.x, {});
                }
                break;
            }
            case Op::ConvU: case Op::ConvI: {
                const auto src = get_val(ins.y);
                if (src.kind == ValKind::Var && src.ref_field == 0 && !src.native_width) {
                    auto next = src;
                    next.native_width = true;
                    set_val(ins.x, next);
                } else {
                    set_val(ins.x, {});
                }
                break;
            }
            case Op::ConvU1: case Op::ConvI1: case Op::ConvU2: case Op::ConvI2: {
                const auto src = get_val(ins.y);
                if (src.kind == ValKind::CompareLength || src.kind == ValKind::CompareZero ||
                    src.kind == ValKind::CompareMinLen || src.kind == ValKind::CompareVar) {
                    set_val(ins.x, src);
                } else {
                    set_val(ins.x, {});
                }
                break;
            }
            case Op::CltUn: case Op::CgtUn: case Op::Clt: case Op::Cgt: {
                const auto lhs = get_val(ins.y);
                const auto rhs = get_val(ins.z);
                if (ins.z >= frame && ins.z != ins.x) set_val(ins.z, {});
                const Op base = ins.op == Op::CltUn ? Op::BltUn
                              : ins.op == Op::CgtUn ? Op::BgtUn
                              : ins.op == Op::Clt ? Op::Blt : Op::Bgt;
                SlotVal result{};
                if (lhs.kind == ValKind::Var && lhs.ref_field == 0 && rhs.kind == ValKind::Length &&
                    lhs.native_width == rhs.native_width) {
                    result.kind = ValKind::CompareLength;
                    result.slot = lhs.slot;
                    result.receiver = rhs.receiver;
                    result.field = rhs.field;
                    result.max_value = rhs.max_value;
                    result.cmp_op = base;
                    result.immutable = rhs.immutable;
                    result.nonnegative = rhs.nonnegative;
                    result.native_width = lhs.native_width;
                } else if (lhs.kind == ValKind::Length && rhs.kind == ValKind::Var &&
                           rhs.ref_field == 0 && lhs.native_width == rhs.native_width) {
                    result.kind = ValKind::CompareLength;
                    result.slot = rhs.slot;
                    result.receiver = lhs.receiver;
                    result.field = lhs.field;
                    result.max_value = lhs.max_value;
                    result.cmp_op = flip_branch(base);
                    result.immutable = lhs.immutable;
                    result.nonnegative = lhs.nonnegative;
                    result.native_width = rhs.native_width;
                } else if (lhs.kind == ValKind::Var && lhs.ref_field == 0 &&
                           rhs.kind == ValKind::ConstI32 && !lhs.native_width) {
                    result.kind = ValKind::CompareZero;
                    result.slot = lhs.slot;
                    result.bits = rhs.bits;
                    result.cmp_op = base;
                } else if (lhs.kind == ValKind::ConstI32 && rhs.kind == ValKind::Var &&
                           rhs.ref_field == 0 && !rhs.native_width) {
                    result.kind = ValKind::CompareZero;
                    result.slot = rhs.slot;
                    result.bits = lhs.bits;
                    result.cmp_op = flip_branch(base);
                } else if (lhs.kind == ValKind::Length && !lhs.native_width &&
                           rhs.kind == ValKind::ConstI32) {
                    result.kind = ValKind::CompareMinLen;
                    result.receiver = lhs.receiver;
                    result.field = lhs.field;
                    result.bits = rhs.bits;
                    result.max_value = lhs.max_value;
                    result.cmp_op = base;
                    result.immutable = lhs.immutable;
                    result.nonnegative = lhs.nonnegative;
                } else if (lhs.kind == ValKind::ConstI32 && rhs.kind == ValKind::Length &&
                           !rhs.native_width) {
                    result.kind = ValKind::CompareMinLen;
                    result.receiver = rhs.receiver;
                    result.field = rhs.field;
                    result.bits = lhs.bits;
                    result.max_value = rhs.max_value;
                    result.cmp_op = flip_branch(base);
                    result.immutable = rhs.immutable;
                    result.nonnegative = rhs.nonnegative;
                } else if ((ins.op == Op::Clt || ins.op == Op::Cgt) &&
                           lhs.kind == ValKind::Var && lhs.ref_field == 0 && !lhs.native_width &&
                           rhs.kind == ValKind::Var && rhs.ref_field == 0 && !rhs.native_width) {
                    result.kind = ValKind::CompareVar;
                    result.slot = lhs.slot;
                    result.bits = rhs.slot;
                    result.cmp_op = base;
                }
                if (result.kind == ValKind::CompareLength && result.cmp_op == Op::Blt &&
                    !result.native_width && facts.has_nonneg(result.slot)) {
                    // When index >= 0 is known, index <s len implies 0 <= index < len.
                    result.cmp_op = Op::BltUn;
                    result.nonnegative = true;
                }
                set_val(ins.x, result);
                break;
            }
            case Op::Ceq: {
                const auto lhs = get_val(ins.y);
                const auto rhs = get_val(ins.z);
                if (ins.z >= frame && ins.z != ins.x) set_val(ins.z, {});
                SlotVal result{};
                const auto is_cmp = [](const SlotVal& v) {
                    return v.kind == ValKind::CompareLength || v.kind == ValKind::CompareZero ||
                           v.kind == ValKind::CompareMinLen || v.kind == ValKind::CompareVar;
                };
                if ((is_cmp(lhs) || is_cmp(rhs)) &&
                    (lhs.kind == ValKind::ConstI32 || rhs.kind == ValKind::ConstI32)) {
                    const auto cmp = is_cmp(lhs) ? lhs : rhs;
                    const auto k = is_cmp(lhs) ? rhs : lhs;
                    if (k.bits == 0 || k.bits == 1) {
                        result = cmp;
                        if (k.bits == 0) result.cmp_op = invert_branch(result.cmp_op);
                    }
                } else if (lhs.kind == ValKind::Length && !lhs.native_width &&
                           rhs.kind == ValKind::ConstI32) {
                    result.kind = ValKind::CompareMinLen;
                    result.receiver = lhs.receiver;
                    result.field = lhs.field;
                    result.bits = rhs.bits;
                    result.max_value = lhs.max_value;
                    result.cmp_op = Op::Beq;
                    result.immutable = lhs.immutable;
                    result.nonnegative = lhs.nonnegative;
                } else if (lhs.kind == ValKind::ConstI32 && rhs.kind == ValKind::Length &&
                           !rhs.native_width) {
                    result.kind = ValKind::CompareMinLen;
                    result.receiver = rhs.receiver;
                    result.field = rhs.field;
                    result.bits = lhs.bits;
                    result.max_value = rhs.max_value;
                    result.cmp_op = Op::Beq;
                    result.immutable = rhs.immutable;
                    result.nonnegative = rhs.nonnegative;
                }
                set_val(ins.x, result);
                break;
            }
            case Op::Managed: {
                if (ins.y >= checked.sites.size()) {
                    kill_fields(0, true);
                    vals.assign(checked.slot_count, {});
                    break;
                }
                auto& site = checked.sites[ins.y];
                switch (site.op) {
                case ir::ManagedOp::Copy:
                    if (dec.code == Code::Ldarg || dec.code == Code::Ldloc) {
                        set_val(site.destination, site.source < frame && !exposed[site.source]
                            ? make_var_val(site.source) : SlotVal{});
                    } else if (dec.code == Code::Starg || dec.code == Code::Stloc) {
                        if (site.destination < frame) kill_slot(site.destination);
                    } else if (dec.code == Code::Dup) {
                        set_val(site.destination, get_val(site.source));
                    } else {
                        if (site.destination < frame) kill_slot(site.destination);
                        set_val(site.destination, {});
                    }
                    break;
                case ir::ManagedOp::ArrayLength: {
                    const auto src = get_val(site.source);
                    if (src.kind == ValKind::Var && !src.native_width) {
                        set_val(site.destination, make_len_val({src.slot, src.ref_field}, 0,
                                                               INT32_MAX, true, true, true));
                    } else {
                        set_val(site.destination, {});
                    }
                    break;
                }
                case ir::ManagedOp::LoadField: {
                    const auto src = get_val(site.source);
                    SlotVal loaded{};
                    if (!site.binding.service && site.binding.owner.kind == ir::Kind::Ref &&
                        site.binding.symbol && site.count == 1 &&
                        src.kind == ValKind::Var && !src.native_width) {
                        if (site.result.kind == ir::Kind::I32) {
                            if (length_query) {
                                if (const auto info = length_query(query_context, site)) {
                                    loaded = make_len_val({src.slot, src.ref_field}, info->field,
                                                          info->max_value, info->immutable,
                                                          info->nonnegative, false);
                                }
                            } else {
                                loaded = make_len_val({src.slot, src.ref_field}, site.binding.symbol,
                                                      INT32_MAX, false, false, false);
                            }
                        } else if (site.result.kind == ir::Kind::Ref && src.ref_field == 0) {
                            // Depth-1 reference field load on an unexposed frame slot.
                            loaded = make_var_val(src.slot, site.binding.symbol);
                        }
                    }
                    if (site.result.kind != ir::Kind::Void) set_val(site.destination, loaded);
                    break;
                }
                case ir::ManagedOp::StoreField:
                case ir::ManagedOp::FieldAddress:
                    if (site.binding.symbol) kill_fields(site.binding.symbol, true);
                    else kill_fields(0, true);
                    if (site.result.kind != ir::Kind::Void) set_val(site.destination, {});
                    break;
                case ir::ManagedOp::NewObject:
                    if (annotate) annotate_site(site, vals, facts);
                    kill_fields(0, false);
                    if (site.result.kind != ir::Kind::Void) set_val(site.destination, {});
                    break;
                case ir::ManagedOp::Call:
                case ir::ManagedOp::CallVirt: {
                    if (annotate) annotate_site(site, vals, facts);
                    std::optional<LengthSource> getter;
                    if (length_query && !site.binding.service && site.count == 1 &&
                        site.result.kind == ir::Kind::I32) {
                        getter = length_query(query_context, site);
                    }
                    if (getter) {
                        const auto src = get_val(site.source);
                        if (src.kind == ValKind::Var && !src.native_width) {
                            set_val(site.destination, make_len_val({src.slot, src.ref_field}, getter->field,
                                                                   getter->max_value, getter->immutable,
                                                                   getter->nonnegative, false));
                        } else {
                            set_val(site.destination, {});
                        }
                    } else {
                        kill_fields(0, false);
                        if (site.result.kind != ir::Kind::Void) set_val(site.destination, {});
                    }
                    break;
                }
                case ir::ManagedOp::Null: case ir::ManagedOp::LoadString: case ir::ManagedOp::NewArray:
                case ir::ManagedOp::LoadElement: case ir::ManagedOp::LoadIndirect:
                case ir::ManagedOp::AddressLoad:
                case ir::ManagedOp::IsInstance: case ir::ManagedOp::CastClass:
                case ir::ManagedOp::Box: case ir::ManagedOp::UnboxAny: case ir::ManagedOp::TypeToken:
                case ir::ManagedOp::SizeOf: case ir::ManagedOp::Numeric:
                case ir::ManagedOp::AddOvf: case ir::ManagedOp::SubOvf: case ir::ManagedOp::MulOvf:
                case ir::ManagedOp::Switch: case ir::ManagedOp::Return:
                case ir::ManagedOp::Throw: case ir::ManagedOp::Rethrow:
                    if (site.result.kind != ir::Kind::Void) set_val(site.destination, {});
                    break;
                default:
                    kill_fields(0, false);
                    if (site.result.kind != ir::Kind::Void) set_val(site.destination, {});
                    break;
                }
                break;
            }
            case Op::Br: case Op::Brtrue: case Op::Brfalse:
            case Op::Beq: case Op::BneUn: case Op::Bge: case Op::BgeUn:
            case Op::Bgt: case Op::BgtUn: case Op::Ble: case Op::BleUn:
            case Op::Blt: case Op::BltUn:
            case Op::Bge64: case Op::Bgt64: case Op::Ble64: case Op::Blt64:
            case Op::Ret: case Op::RetVoid:
                break;
            default:
                if (ir::floating_branch(ins.op)) break;
                if (ins.x < frame) kill_slot(ins.x);
                set_val(ins.x, {});
                break;
            }
        }

        if (annotate) return;
        const auto export_stack = [&](BlockFacts& out) {
            out.stack_vals.clear();
            for (uint32_t s = frame; s < vals.size() && out.stack_vals.size() < 8; ++s) {
                const auto& v = vals[s];
                if ((v.kind == ValKind::ConstI32 && (v.bits == 0 || v.bits == 1)) ||
                    v.kind == ValKind::CompareLength || v.kind == ValKind::CompareZero ||
                    v.kind == ValKind::CompareMinLen || v.kind == ValKind::CompareVar) {
                    out.stack_vals.push_back({s, v});
                }
            }
        };
        const auto& last = checked.instructions[end - 1];
        const auto target_of = [&](uint32_t ins_index) -> uint32_t {
            return ins_index < ins_to_block.size() ? ins_to_block[ins_index] : UINT32_MAX;
        };
        if (last.op == Op::Br) {
            export_stack(facts);
            on_edge(target_of(last.z), facts);
            return;
        }
        if (last.op == Op::Ret || last.op == Op::RetVoid) return;
        if (last.op == Op::Managed && last.y < checked.sites.size()) {
            const auto& site = checked.sites[last.y];
            if (site.op == ir::ManagedOp::Return || site.op == ir::ManagedOp::Throw ||
                site.op == ir::ManagedOp::Rethrow ||
                ((site.op == ir::ManagedOp::Call || site.op == ir::ManagedOp::CallVirt) &&
                 site.binding.transfer != ir::CallTransfer::Normal)) {
                return;
            }
            export_stack(facts);
            if (site.op == ir::ManagedOp::Switch) {
                if (site.switch_selector < site.switch_targets.size()) {
                    on_edge(block_at_il(site.switch_targets[static_cast<std::size_t>(site.switch_selector)]), facts);
                    return;
                }
                for (const auto target_il : site.switch_targets) {
                    on_edge(block_at_il(target_il), facts);
                }
                if (b + 1 < num_blocks) on_edge(b + 1, facts);
                return;
            }
            if (b + 1 < num_blocks) on_edge(b + 1, facts);
            return;
        }
        if (last.op == Op::Brtrue || last.op == Op::Brfalse) {
            BlockFacts taken = facts;
            BlockFacts fall = facts;
            const auto cond = last.x < vals.size() ? vals[last.x] : SlotVal{};
            if (last.x >= frame && last.x < vals.size()) vals[last.x] = {};
            export_stack(taken);
            export_stack(fall);
            if (cond.kind == ValKind::CompareLength) {
                const Op t_op = last.op == Op::Brtrue ? cond.cmp_op : invert_branch(cond.cmp_op);
                const Op f_op = invert_branch(t_op);
                const auto v = make_var_val(cond.slot, 0, cond.native_width);
                const auto l = make_len_val(cond.receiver, cond.field, cond.max_value,
                                            cond.immutable, cond.nonnegative, cond.native_width);
                apply_condition(taken, t_op, v, l);
                apply_condition(fall, f_op, v, l);
            } else if (cond.kind == ValKind::CompareZero) {
                const Op t_op = last.op == Op::Brtrue ? cond.cmp_op : invert_branch(cond.cmp_op);
                const Op f_op = invert_branch(t_op);
                apply_condition(taken, t_op, make_var_val(cond.slot), make_const_val(cond.bits));
                apply_condition(fall, f_op, make_var_val(cond.slot), make_const_val(cond.bits));
            } else if (cond.kind == ValKind::CompareMinLen) {
                const Op t_op = last.op == Op::Brtrue ? cond.cmp_op : invert_branch(cond.cmp_op);
                const Op f_op = invert_branch(t_op);
                const auto l = make_len_val(cond.receiver, cond.field, cond.max_value,
                                            cond.immutable, cond.nonnegative, false);
                apply_condition(taken, t_op, l, make_const_val(cond.bits));
                apply_condition(fall, f_op, l, make_const_val(cond.bits));
            } else if (cond.kind == ValKind::CompareVar) {
                const Op t_op = last.op == Op::Brtrue ? cond.cmp_op : invert_branch(cond.cmp_op);
                const Op f_op = invert_branch(t_op);
                apply_condition(taken, t_op, make_var_val(cond.slot), make_var_val(cond.bits));
                apply_condition(fall, f_op, make_var_val(cond.slot), make_var_val(cond.bits));
            } else if (cond.kind == ValKind::Length && !cond.native_width) {
                const Op t_op = last.op == Op::Brtrue ? Op::BneUn : Op::Beq;
                const Op f_op = invert_branch(t_op);
                apply_condition(taken, t_op, cond, make_const_val(0));
                apply_condition(fall, f_op, cond, make_const_val(0));
            }
            on_edge(target_of(last.z), taken);
            if (b + 1 < num_blocks) on_edge(b + 1, fall);
            return;
        }
        if ((last.op >= Op::Beq && last.op <= Op::BltUn) ||
            (last.op >= Op::Bge64 && last.op <= Op::Blt64) || ir::floating_branch(last.op)) {
            BlockFacts taken = facts;
            BlockFacts fall = facts;
            const auto lhs = last.x < vals.size() ? vals[last.x] : SlotVal{};
            const auto rhs = last.y < vals.size() ? vals[last.y] : SlotVal{};
            if (last.x >= frame && last.x < vals.size()) vals[last.x] = {};
            if (last.y >= frame && last.y < vals.size()) vals[last.y] = {};
            export_stack(taken);
            export_stack(fall);
            if (last.op >= Op::Beq && last.op <= Op::BltUn) {
                apply_condition(taken, last.op, lhs, rhs);
                apply_condition(fall, invert_branch(last.op), lhs, rhs);
            }
            on_edge(target_of(last.z), taken);
            if (b + 1 < num_blocks) on_edge(b + 1, fall);
            return;
        }
        export_stack(facts);
        if (b + 1 < num_blocks) on_edge(b + 1, facts);
    };

    std::vector<BlockFacts> entries(num_blocks);
    std::vector<bool> reached(num_blocks, false);
    std::vector<bool> queued(num_blocks, false);
    std::deque<uint32_t> work;
    entries[0] = std::move(initial);
    reached[0] = true;
    queued[0] = true;
    work.push_back(0);

    uint32_t budget = 1u << 16;
    while (!work.empty()) {
        const uint32_t b = work.front();
        work.pop_front();
        queued[b] = false;
        const uint32_t cost = checked.blocks[b].count + 1;
        if (cost > budget) return; // Conservative abort on work limit.
        budget -= cost;
        run_block(b, entries[b], false, [&](uint32_t succ, const BlockFacts& outgoing) {
            if (succ >= num_blocks) return;
            if (!reached[succ]) {
                reached[succ] = true;
                entries[succ] = outgoing;
                queued[succ] = true;
                work.push_back(succ);
            } else if (entries[succ].intersect_with(outgoing) && !queued[succ]) {
                queued[succ] = true;
                work.push_back(succ);
            }
        });
    }

    for (uint32_t b = 0; b < num_blocks; ++b) {
        if (reached[b]) {
            run_block(b, entries[b], true, [](uint32_t, const BlockFacts&) {});
        }
    }
}

}  // namespace

void refine_field_arguments(const std::vector<Decoded>& code, ir::CheckedMethod& checked,
                            bool exclusive, void* query_context, LengthQuery length_query,
                            const std::vector<ir::Fact>* entry_facts) {
    if (!exclusive || !checked.regions.empty() || code.empty()) {
        return;
    }
    if (checked.sites.size() >= 3 &&
        std::any_of(checked.sites.begin(), checked.sites.end(), [](const auto& site) {
            return site.op == ir::ManagedOp::LoadField && site.result.kind == ir::Kind::I32;
        })) {
        // Original targets also cover edges hidden by a previous branch proof.
        // A loop entry discards the preceding iteration's facts. Analysis is
        // linear in the already bounded code, slots and call argument vectors.
        std::vector<bool> targets(code.back().next_offset);
        for (const auto& ins : code) {
            if (ins.code == Code::Leave || (ins.code >= Code::Br && ins.code <= Code::BltUn)) {
                targets[ins.operand] = true;
            }
            for (const auto target : ins.targets) {
                targets[target] = true;
            }
        }
        FieldReads reads(checked);
        auto pos = code.begin();
        bool ok = true;
        for (const auto& ins : checked.instructions) {
            if (pos != code.end() && pos->il_offset < ins.il_offset) {
                reads.invalidate();
                while (pos != code.end() && pos->il_offset < ins.il_offset) ++pos;
            }
            if (pos == code.end() || pos->il_offset != ins.il_offset) {
                ok = false;
                break;
            }
            if (targets[ins.il_offset]) reads.invalidate();
            if (!pos->prefixes.empty()) {
                reads.invalidate();
            } else {
                reads.step(ins, pos->code);
            }
            ++pos;
        }
        (void)ok;
    }
    refine_length_bounds(code, checked, query_context, length_query, entry_facts);
}

}  // namespace novaclr::il
