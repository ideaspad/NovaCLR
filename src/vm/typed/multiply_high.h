#ifndef NOVACLR_VM_TYPED_MULTIPLY_HIGH_H
#define NOVACLR_VM_TYPED_MULTIPLY_HIGH_H

#include <cstdint>

namespace novaclr::vm::typed {

// Four half-word products fit on targets without a 128-bit integer type.
// Signed operands contribute one negative word each above their sign bit.
template <uint32_t word>
constexpr uint64_t multiply_high(uint64_t x, uint64_t y, bool unsigned_owner) noexcept {
    static_assert(word == 32 || word == 64);
    constexpr auto half = word / 2;
    constexpr auto half_mask = (uint64_t{1} << half) - 1;
    constexpr auto sign = uint64_t{1} << (word - 1);
    const auto low = (x & half_mask) * (y & half_mask);
    const auto a = (x >> half) * (y & half_mask);
    const auto b = (y >> half) * (x & half_mask);
    const auto middle = (low >> half) + (a & half_mask) + (b & half_mask);
    auto high = (x >> half) * (y >> half) + (a >> half) + (b >> half) + (middle >> half);
    if (!unsigned_owner) {
        if (x & sign) high -= y;
        if (y & sign) high -= x;
    }
    return high & (sign | (sign - 1));
}

}  // namespace novaclr::vm::typed

#endif
