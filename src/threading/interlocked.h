#ifndef NOVACLR_THREADING_INTERLOCKED_H
#define NOVACLR_THREADING_INTERLOCKED_H

#include <atomic>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace novaclr::threading {

// One constructed cell per integer location. The VM must validate and root
// the byref owner, and route every alias to this same cell. Ordinary payload
// bytes are not atomic objects, even at an aligned address.
template<class T>
class InterlockedCell final {
    static_assert(std::is_same_v<T, std::int32_t> || std::is_same_v<T, std::int64_t>);
    using Bits = std::make_unsigned_t<T>;

    // Convert modulo 2^N without out-of-range signed casts in C++17.
    static constexpr T signed_bits(Bits value) noexcept {
        constexpr Bits maximum = static_cast<Bits>((std::numeric_limits<T>::max)());
        return value <= maximum ? static_cast<T>(value)
                                : static_cast<T>(-1 - static_cast<T>(static_cast<Bits>(~value)));
    }

public:
    constexpr explicit InterlockedCell(T initial = 0) noexcept : bits_(static_cast<Bits>(initial)) {}

    T volatile_read() const noexcept {
        return signed_bits(bits_.load(std::memory_order_acquire));
    }

    void volatile_write(T value) noexcept {
        bits_.store(static_cast<Bits>(value), std::memory_order_release);
    }

    T read() const noexcept {
        return signed_bits(bits_.load(std::memory_order_seq_cst));
    }

    // Derive the new result from this operation's old value. A second load
    // could observe another writer and return the wrong increment.
    T add(T value) noexcept {
        const Bits delta = static_cast<Bits>(value);
        const Bits old = bits_.fetch_add(delta, std::memory_order_seq_cst);
        return signed_bits(static_cast<Bits>(old + delta));
    }

    T increment() noexcept { return add(1); }
    T decrement() noexcept { return add(-1); }

    T exchange(T value) noexcept {
        return signed_bits(bits_.exchange(static_cast<Bits>(value), std::memory_order_seq_cst));
    }

    // .NET takes replacement before comparand and returns the observed old
    // value on both paths. Strong CAS excludes spurious failures.
    T compare_exchange(T value, T comparand) noexcept {
        Bits observed = static_cast<Bits>(comparand);
        bits_.compare_exchange_strong(observed, static_cast<Bits>(value), std::memory_order_seq_cst);
        return signed_bits(observed);
    }

    T bit_and(T value) noexcept {
        return signed_bits(bits_.fetch_and(static_cast<Bits>(value), std::memory_order_seq_cst));
    }

    T bit_or(T value) noexcept {
        return signed_bits(bits_.fetch_or(static_cast<Bits>(value), std::memory_order_seq_cst));
    }

private:
    std::atomic<Bits> bits_;
};

}  // namespace novaclr::threading

#endif
