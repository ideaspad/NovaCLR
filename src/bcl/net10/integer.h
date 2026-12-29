#ifndef NOVACLR_BCL_NET10_INTEGER_H
#define NOVACLR_BCL_NET10_INTEGER_H

#include <cstdint>

namespace novaclr::bcl {

enum class IntegerOp : uint32_t {
    // IDs 1 through 6 retired. Keep the remaining trace IDs stable.
    LeadingZeroCount = 7, TrailingZeroCount,
    PopCount, RotateLeft, RotateRight, Log2, IsPow2, UnsignedLog2, UnsignedIsPow2,
    RoundUpToPowerOf2, ReverseEndianness
};

namespace integer_detail {

// C++17 does not define an out-of-range conversion from uint32_t to int32_t.
constexpr int32_t stack_value(uint32_t bits) noexcept {
    return bits <= INT32_MAX ? static_cast<int32_t>(bits) : -1 - static_cast<int32_t>(~bits);
}

constexpr int32_t leading_zeros(uint32_t bits) noexcept {
    int32_t count = 0;
    for (uint32_t mask = 0x80000000u; mask && !(bits & mask); mask >>= 1) {
        ++count;
    }
    return count;
}

}  // namespace integer_detail

// The binder checks the signature and provides that many stack slots. Both
// signed and unsigned overloads use i32 bits. Boolean results use exactly 0 or 1.
// Arguments can alias output. On failure the caller receives only the exception.
[[nodiscard]] inline const char* integer_call(IntegerOp op, const int32_t* args,
                                              int32_t& output) noexcept {
    if (!args) {
        return "System.ArgumentNullException";
    }
    const int32_t x = args[0];
    const uint32_t bits = static_cast<uint32_t>(x);
    int32_t result = 0;
    switch (op) {
    case IntegerOp::LeadingZeroCount:
        result = integer_detail::leading_zeros(bits);
        break;
    case IntegerOp::TrailingZeroCount:
        for (uint32_t mask = 1; mask && !(bits & mask); mask <<= 1) {
            ++result;
        }
        break;
    case IntegerOp::PopCount:
        for (uint32_t rest = bits; rest; rest &= rest - 1) {
            ++result;
        }
        break;
    case IntegerOp::RotateLeft:
    case IntegerOp::RotateRight: {
        // Mask both shift counts. Negative offsets reverse direction and
        // multiples of 32 must not introduce a full-width C++ shift.
        const uint32_t count = static_cast<uint32_t>(args[1]);
        const uint32_t left = (op == IntegerOp::RotateLeft ? count : 0u - count) & 31u;
        result = integer_detail::stack_value((bits << left) | (bits >> ((0u - left) & 31u)));
        break;
    }
    case IntegerOp::Log2:
        if (x < 0) {
            return "System.ArgumentOutOfRangeException";
        }
        [[fallthrough]];
    case IntegerOp::UnsignedLog2:
        result = bits ? 31 - integer_detail::leading_zeros(bits) : 0;
        break;
    case IntegerOp::IsPow2:
    case IntegerOp::UnsignedIsPow2:
        result = (op == IntegerOp::IsPow2 ? x > 0 : bits != 0) && !(bits & (bits - 1)) ? 1 : 0;
        break;
    case IntegerOp::RoundUpToPowerOf2: {
        // Unsigned wrap is intentional for zero and values above 2^31.
        uint32_t filled = bits - 1;
        for (unsigned shift = 1; shift < 32; shift *= 2) {
            filled |= filled >> shift;
        }
        result = integer_detail::stack_value(filled + 1);
        break;
    }
    case IntegerOp::ReverseEndianness:
        result = integer_detail::stack_value((bits << 24) | ((bits & 0xff00u) << 8) |
                                             ((bits >> 8) & 0xff00u) | (bits >> 24));
        break;
    default:
        return "System.NotSupportedException";
    }
    output = result;
    return nullptr;
}

}  // namespace novaclr::bcl

#endif
