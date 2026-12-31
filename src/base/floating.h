#ifndef NOVACLR_BASE_FLOATING_H
#define NOVACLR_BASE_FLOATING_H

#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>

#if defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#endif

namespace novaclr::floating {

using std::uint32_t;
using std::uint64_t;

static_assert(std::numeric_limits<float>::is_iec559 && sizeof(float) == 4);
static_assert(std::numeric_limits<double>::is_iec559 && sizeof(double) == 8);

// Embedders may use flush-to-zero, rounding other than nearest, or unmasked
// exceptions. Limit changes to a charged op, outside host polls and traces.
#if defined(_M_X64) || defined(__x86_64__)
class FloatingEnvironment {
    unsigned saved_ = _mm_getcsr();
public:
    FloatingEnvironment() noexcept {
        if (saved_ != 0x1f80u) _mm_setcsr(0x1f80u);
    }
    ~FloatingEnvironment() noexcept { _mm_setcsr(saved_); }
};
#endif

template<class T>
using Bits = std::conditional_t<sizeof(T) == 4, uint32_t, uint64_t>;

template<class T>
T unpack(uint64_t word) noexcept {
    const auto bits = static_cast<Bits<T>>(word);
    T value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

template<class T>
uint64_t pack(T value) noexcept {
    Bits<T> bits;
    std::memcpy(&bits, &value, sizeof(value));
    return bits;
}

}  // namespace novaclr::floating

#endif
