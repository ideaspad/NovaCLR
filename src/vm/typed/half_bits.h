#ifndef NOVACLR_VM_TYPED_HALF_BITS_H
#define NOVACLR_VM_TYPED_HALF_BITS_H

#include <cstdint>

namespace novaclr::vm::typed {

// Binary16 conversions preserve signed zero and round ties to even, including
// the carry from the largest subnormal into the smallest normal.
inline uint32_t widen_half(uint32_t bits) {
    const auto sign = (bits & 0x8000u) << 16;
    auto fraction = bits & 1023u;
    auto exponent = (bits >> 10) & 31u;
    if (exponent == 31) return sign | 0x7f800000u | (fraction ? 0x400000u | (fraction << 13) : 0);
    if (!exponent) {
        if (!fraction) return sign;
        exponent = 113;
        while (fraction < 1024) {
            fraction <<= 1;
            --exponent;
        }
        fraction -= 1024;
    } else exponent += 112;
    return sign | (exponent << 23) | (fraction << 13);
}

// Round binary64 directly. Rounding to binary32 first can incorrectly produce
// an exact midpoint when the original value was just above or below it.
template<class UInt>
inline uint32_t narrow_half(UInt bits) {
    static_assert(sizeof(UInt) == 4 || sizeof(UInt) == 8);
    constexpr unsigned fraction_bits = sizeof(UInt) == 4 ? 23 : 52;
    constexpr unsigned bias = sizeof(UInt) == 4 ? 127 : 1023;
    constexpr UInt leading = UInt{1} << fraction_bits;
    const auto sign = static_cast<uint32_t>(bits >> (sizeof(UInt) * 8 - 16)) & 0x8000u;
    const auto exponent = static_cast<unsigned>(bits >> fraction_bits) & (2 * bias + 1);
    const auto fraction = bits & (leading - 1);
    if (exponent == 2 * bias + 1 && fraction)
        return sign | 0x7e00u | static_cast<uint32_t>(fraction >> (fraction_bits - 10));
    if (exponent > bias + 15) return sign | 0x7c00u;
    if (exponent < bias - 25) return sign;
    const auto normal = exponent >= bias - 14;
    const auto shift = fraction_bits - 10 + (normal ? 0 : bias - 14 - exponent);
    const auto significand = fraction | leading;
    const auto rounded = (significand + ((UInt{1} << (shift - 1)) - 1) +
                          ((significand >> shift) & 1u)) >> shift;
    return sign | (((normal ? exponent - (bias - 14) : 0u) << 10) + static_cast<uint32_t>(rounded));
}

}  // namespace novaclr::vm::typed

#endif
