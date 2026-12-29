#ifndef NOVACLR_VM_TYPED_SQL_DIGITS_H
#define NOVACLR_VM_TYPED_SQL_DIGITS_H

#include "vm/typed/storage.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

namespace novaclr::vm::typed::sql::fixed {

[[noreturn]] inline void overflow() { throw StorageError{6, "System.OverflowException"}; }

// Base ten keeps precision, scale and guard digits explicit. For a division
// the scaled numerator can need 38 + 38 + 38 digits before truncation.
struct Magnitude {
    static constexpr size_t limit = 116;
    std::array<uint8_t, limit> digits{}; // low digit first, zero is empty
    size_t used = 0;

    bool zero() const { return used == 0; }
    void normalize() { while (used && !digits[used - 1]) --used; }
    void append(uint32_t digit) {
        if (used == limit) overflow();
        digits[used++] = static_cast<uint8_t>(digit);
    }

    int compare(const Magnitude& other) const {
        if (used != other.used) return used < other.used ? -1 : 1;
        for (size_t i = used; i-- > 0;) {
            if (digits[i] != other.digits[i]) return digits[i] < other.digits[i] ? -1 : 1;
        }
        return 0;
    }

    void accumulate(uint64_t factor, uint64_t carry) {
        for (size_t i = 0; i < used; ++i) {
            const auto part = digits[i] * factor + carry;
            digits[i] = static_cast<uint8_t>(part % 10);
            carry = part / 10;
        }
        while (carry) {
            append(static_cast<uint32_t>(carry % 10));
            carry /= 10;
        }
    }

    void shift(size_t places) {
        if (!places || zero()) return;
        if (places > limit - used) overflow();
        std::move_backward(digits.begin(), digits.begin() + used, digits.begin() + used + places);
        std::fill_n(digits.begin(), places, uint8_t{});
        used += places;
    }

    void discard(size_t places, bool round) {
        if (!places) return;
        const bool up = round && places <= used && digits[places - 1] >= 5;
        const auto count = used > places ? used - places : 0;
        if (count) std::move(digits.begin() + places, digits.begin() + used, digits.begin());
        std::fill(digits.begin() + count, digits.begin() + used, uint8_t{});
        used = count;
        if (up) accumulate(1, 1);
    }

    void add(const Magnitude& other) {
        unsigned carry = 0;
        used = std::max(used, other.used);
        for (size_t i = 0; i < used; ++i) {
            const unsigned value = carry + digits[i] + other.digits[i];
            digits[i] = static_cast<uint8_t>(value % 10);
            carry = value / 10;
        }
        if (carry) append(carry);
    }

    void subtract(const Magnitude& other) {
        int borrow = 0;
        for (size_t i = 0; i < used; ++i) {
            const int value = digits[i] - other.digits[i] - borrow;
            borrow = value < 0;
            digits[i] = static_cast<uint8_t>(value + borrow * 10);
        }
        if (borrow) overflow();
        normalize();
    }

    Magnitude product(const Magnitude& other) const {
        Magnitude result;
        for (size_t i = used; i-- > 0;) {
            result.shift(1);
            if (!digits[i]) continue;
            auto term = other;
            term.accumulate(digits[i], 0);
            result.add(term);
        }
        return result;
    }

    Magnitude divide(const Magnitude& divisor) const {
        if (divisor.zero()) throw StorageError{6, "System.DivideByZeroException"};
        Magnitude quotient, remainder;
        for (size_t i = used; i-- > 0;) {
            remainder.accumulate(10, digits[i]);
            uint32_t digit = 0;
            while (remainder.compare(divisor) >= 0) {
                remainder.subtract(divisor);
                ++digit;
            }
            quotient.accumulate(10, digit);
        }
        return quotient;
    }

    uint64_t to_uint64() const {
        uint64_t result = 0;
        for (size_t i = used; i-- > 0;) {
            if (result > (UINT64_MAX - digits[i]) / 10) overflow();
            result = result * 10 + digits[i];
        }
        return result;
    }

    std::array<uint32_t, 4> words() const {
        std::array<uint32_t, 4> result{};
        for (size_t i = used; i-- > 0;) {
            uint64_t carry = digits[i];
            for (auto& word : result) {
                carry += uint64_t{word} * 10;
                word = static_cast<uint32_t>(carry);
                carry >>= 32;
            }
            if (carry) overflow();
        }
        return result;
    }
};

}  // namespace novaclr::vm::typed::sql::fixed
#endif
