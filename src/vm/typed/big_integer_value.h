#ifndef NOVACLR_VM_TYPED_BIG_INTEGER_VALUE_H
#define NOVACLR_VM_TYPED_BIG_INTEGER_VALUE_H

#include "vm/typed/big_integer_bind.h"
#include "vm/typed/half_bits.h"
#include "vm/typed/numbers.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace novaclr::vm::typed::big_integer {

// Canonical sign-magnitude, least significant word first. Only bitwise
// operations and binary interchange use a two's-complement view.
using Words = std::vector<uint32_t>;
constexpr uint32_t max_words = 512;
constexpr uint32_t max_bits = 32 * max_words;
constexpr uint32_t max_text = 32768;

[[noreturn]] inline void limit() { throw StorageError{7, "BigInteger resource limit"}; }
[[noreturn]] inline void overflow() { throw StorageError{6, "System.OverflowException"}; }
[[noreturn]] inline void range() { throw StorageError{6, "System.ArgumentOutOfRangeException"}; }
[[noreturn]] inline void divide_zero() { throw StorageError{6, "System.DivideByZeroException"}; }
[[noreturn]] inline void invalid() { throw StorageError{6, "System.FormatException"}; }

struct Int {
    Words words;
    bool negative = false;
    uint32_t size() const { return static_cast<uint32_t>(words.size()); }
    uint32_t at(uint32_t i) const { return i < size() ? words[i] : 0; }
    bool zero() const { return words.empty(); }
    bool one() const { return size() == 1 && words[0] == 1; }
    int sign() const { return zero() ? 0 : negative ? -1 : 1; }
    bool bit(uint32_t index) const { return (at(index / 32) >> (index % 32)) & 1u; }
    void trim() {
        while (!zero() && !words.back()) words.pop_back();
        if (zero()) negative = false;
        if (size() > max_words) limit();
    }
};

inline Int small(uint64_t value, bool negative = false) {
    Int a;
    if (value) {
        a.words.push_back(static_cast<uint32_t>(value));
        if (value >> 32) a.words.push_back(static_cast<uint32_t>(value >> 32));
        a.negative = negative;
    }
    return a;
}

inline Int negate(Int a) {
    if (!a.zero()) a.negative = !a.negative;
    return a;
}

inline uint32_t length(const Int& a) {
    if (a.zero()) return 0;
    uint32_t n = (a.size() - 1) * 32;
    for (uint32_t top = a.words.back(); top; top >>= 1) ++n;
    return n;
}

inline bool single_bit(const Int& a) {
    if (a.zero() || (a.words.back() & (a.words.back() - 1))) return false;
    return std::all_of(a.words.begin(), a.words.end() - 1, [](uint32_t w) { return !w; });
}

inline uint32_t signed_length(const Int& a) {
    return length(a) - (a.negative && single_bit(a) ? 1u : 0u);
}

inline int magnitude(const Int& a, const Int& b) {
    if (a.size() != b.size()) return a.size() < b.size() ? -1 : 1;
    for (uint32_t i = a.size(); i; --i) {
        if (a.words[i - 1] != b.words[i - 1]) return a.words[i - 1] < b.words[i - 1] ? -1 : 1;
    }
    return 0;
}

inline int compare(const Int& a, const Int& b) {
    if (a.negative != b.negative) return a.negative ? -1 : 1;
    return a.negative ? magnitude(b, a) : magnitude(a, b);
}

inline void complement(Words& words) {
    uint64_t carry = 1;
    for (auto& word : words) {
        carry += uint64_t{word ^ UINT32_MAX};
        word = static_cast<uint32_t>(carry);
        carry >>= 32;
    }
}

inline Words twos(const Int& n, uint32_t size) {
    Words result = n.words;
    result.resize(size);
    if (n.negative) complement(result);
    return result;
}

inline Int from_twos(Words words, bool negative) {
    if (negative) complement(words);
    Int a{std::move(words), negative};
    a.trim();
    return a;
}

inline void subtract_abs(Int& a, const Int& b) {
    uint64_t borrow = 0;
    for (uint32_t i = 0; i < a.size(); ++i) {
        const auto value = uint64_t{a.words[i]} - b.at(i) - borrow;
        a.words[i] = static_cast<uint32_t>(value);
        borrow = value >> 63;
    }
    a.trim();
}

inline Int add(Int a, const Int& b) {
    if (a.negative != b.negative) {
        if (magnitude(a, b) < 0) {
            Int result = b;
            subtract_abs(result, a);
            return result;
        }
        subtract_abs(a, b);
        return a;
    }
    a.words.resize(std::max(a.size(), b.size()));
    uint64_t carry = 0;
    for (uint32_t i = 0; i < a.size(); ++i) {
        carry += uint64_t{a.words[i]} + b.at(i);
        a.words[i] = static_cast<uint32_t>(carry);
        carry >>= 32;
    }
    if (carry) a.words.push_back(1);
    a.trim();
    return a;
}

inline void scale_add(Int& a, uint32_t factor, uint32_t term) {
    uint64_t carry = term;
    for (auto& word : a.words) {
        carry += uint64_t{word} * factor;
        word = static_cast<uint32_t>(carry);
        carry >>= 32;
    }
    if (carry) a.words.push_back(static_cast<uint32_t>(carry));
    if (a.size() > max_words) limit();
}

inline uint32_t divide_small(Int& a, uint32_t denominator) {
    uint64_t remainder = 0;
    for (uint32_t i = a.size(); i; --i) {
        const auto word = (remainder << 32) | a.words[i - 1];
        a.words[i - 1] = static_cast<uint32_t>(word / denominator);
        remainder = word % denominator;
    }
    a.trim();
    return static_cast<uint32_t>(remainder);
}

inline Int left(const Int& a, uint32_t amount) {
    if (a.zero()) return {};
    if (amount > max_bits - length(a)) limit();
    Int result{Words(amount / 32), a.negative};
    uint64_t carry = 0;
    for (auto w : a.words) {
        carry |= uint64_t{w} << (amount % 32);
        result.words.push_back(static_cast<uint32_t>(carry));
        carry >>= 32;
    }
    if (carry) result.words.push_back(static_cast<uint32_t>(carry));
    return result;
}

inline Int right(const Int& a, uint32_t amount) {
    if (amount >= length(a)) return a.negative ? small(1, true) : Int{};
    const auto skip = amount / 32, shift = amount % 32;
    bool discarded = false;
    if (a.negative) {
        for (uint32_t i = 0; i < skip; ++i) discarded |= a.words[i] != 0;
        discarded |= (a.words[skip] & ((1u << shift) - 1)) != 0;
    }
    Int result{Words(a.size() - skip), a.negative};
    for (uint32_t i = skip; i < a.size(); ++i) {
        const auto bits = a.at(i) | (uint64_t{a.at(i + 1)} << 32);
        result.words[i - skip] = static_cast<uint32_t>(bits >> shift);
    }
    result.trim();
    if (discarded) scale_add(result, 1, 1);
    return result;
}

inline Int shift(const Int& a, int32_t count, Op op) {
    if (!count || a.zero()) return a;
    const auto amount = count < 0 ? 0u - static_cast<uint32_t>(count) : static_cast<uint32_t>(count);
    if (op == Op::ShiftLeft) return count < 0 ? right(a, amount) : left(a, amount);
    if (op == Op::ShiftRight) return count < 0 ? left(a, amount) : right(a, amount);
    const auto size = (a.negative ? signed_length(a) / 32 + 1 : a.size());
    const auto width = size * 32;
    const auto bits = twos(a, size);
    if (op == Op::LogicalRight) {
        if (count < 0) return left(a, amount);
        if (amount >= width) return a.negative ? small(1, true) : Int{};
        return right({bits, false}, amount);
    }
    const auto rotate = amount % width;
    const auto n = ((op == Op::RotateLeft) == (count > 0)) ? rotate : width - rotate;
    Words output(size);
    for (uint32_t i = 0; i < size; ++i) {
        const auto dest = (i + n / 32) % size;
        const uint64_t part = uint64_t{bits[i]} << (n % 32);
        output[dest] |= static_cast<uint32_t>(part);
        output[(dest + 1) % size] |= static_cast<uint32_t>(part >> 32);
    }
    const bool negative = a.negative && (output.back() >> 31);
    return from_twos(std::move(output), negative);
}

inline Int logical(const Int& a, const Int& b, Op op) {
    const uint32_t size = std::max(a.size(), b.size()) + 1;
    auto x = twos(a, size);
    const auto y = twos(b, size);
    for (uint32_t i = 0; i < size; ++i)
        x[i] = op == Op::And ? x[i] & y[i] : op == Op::Or ? x[i] | y[i] : x[i] ^ y[i];
    const bool negative = (x.back() >> 31) != 0;
    return from_twos(std::move(x), negative);
}

inline uint32_t count_bits(const Int& a, Op op) {
    const auto size = std::max(1u, a.size());
    if (op == Op::Leading) return a.negative ? 0 : size * 32 - length(a);
    if (op == Op::Log2) {
        if (a.negative) range();
        return a.zero() ? 0 : length(a) - 1;
    }
    if (op == Op::Trailing) {
        if (a.zero()) return 32;
        uint32_t bit = 0;
        while (!a.bit(bit)) ++bit;
        return bit;
    }
    uint32_t result = 0;
    for (auto word : twos(a, size))
        for (; word; word &= word - 1) ++result;
    return result;
}

class Arena {
public:
    // Compute on copies. Zero is an implicit immutable snapshot and all
    // nonzero handles expire with the current execution.
    Int get(uint32_t id) {
        if (!id) return {};
        if (id > values_.size()) throw StorageError{3, "invalid BigInteger handle"};
        const auto& a = values_[id - 1];
        spend(a.size());
        return a;
    }
    uint32_t store(Int n) {
        n.trim();
        if (n.zero()) return 0;
        if (n.words.capacity() > remaining_ || values_.size() >= 65536) limit();
        remaining_ -= n.words.capacity();
        values_.push_back(std::move(n));
        return static_cast<uint32_t>(values_.size());
    }
    void spend(uint64_t cost) {
        if (cost > work_) limit();
        work_ -= cost;
    }
    Int multiply(const Int& a, const Int& b) {
        if (a.zero() || b.zero()) return {};
        if (a.size() + b.size() > max_words + 1) limit();
        spend(uint64_t{a.size()} * b.size());
        Int result{Words(a.size() + b.size()), a.negative != b.negative};
        for (uint32_t i = 0; i < a.size(); ++i) {
            uint64_t carry = 0;
            for (uint32_t j = 0; j < b.size(); ++j) {
                carry += uint64_t{a.words[i]} * b.words[j] + result.words[i + j];
                result.words[i + j] = static_cast<uint32_t>(carry);
                carry >>= 32;
            }
            result.words[i + b.size()] = static_cast<uint32_t>(carry);
        }
        result.trim();
        return result;
    }
    std::pair<Int, Int> divide(Int a, Int b) {
        if (b.zero()) divide_zero();
        if (magnitude(a, b) < 0) return {{}, a};
        const bool negative = a.negative != b.negative;
        const bool remainder_sign = a.negative;
        if (b.size() == 1) {
            const auto remainder = divide_small(a, b.at(0));
            a.negative = negative;
            return {std::move(a), small(remainder, remainder_sign)};
        }
        a.negative = b.negative = false;
        const auto offset = length(a) - length(b);
        spend(uint64_t{offset + 1} * a.size() * 3);
        b = left(b, offset);
        Int quotient{Words(offset / 32 + 1), negative};
        for (uint32_t bit = offset;; --bit) {
            if (magnitude(a, b) >= 0) {
                subtract_abs(a, b);
                quotient.words[bit / 32] |= 1u << (bit % 32);
            }
            if (!bit) break;
            b = right(b, 1);
        }
        quotient.trim();
        a.negative = !a.zero() && remainder_sign;
        return {std::move(quotient), std::move(a)};
    }
    Int gcd(Int a, Int b) {
        a.negative = b.negative = false;
        while (!b.zero()) {
            auto next = divide(a, b).second;
            a = std::move(b);
            b = std::move(next);
        }
        return a;
    }
    Int power(Int base, const Int& exponent, const Int* divisor = nullptr) {
        if (exponent.negative) range();
        const auto reduce = [&](Int n) { return divisor ? divide(std::move(n), *divisor).second : n; };
        auto result = reduce(small(1));
        base = reduce(std::move(base));
        const auto digits = length(exponent);
        spend(digits);
        for (uint32_t i = 0; i < digits; ++i) {
            if (exponent.bit(i)) result = reduce(multiply(result, base));
            if (i + 1 < digits) base = reduce(multiply(base, base));
        }
        return result;
    }
private:
    uint64_t work_ = 16 * 1024 * 1024;
    size_t remaining_ = 1024 * 1024;
    std::vector<Int> values_;
};


// Conversion and text deliberately do not delegate to machine-width
// integers. Explicit narrowing checks the destination sign bit before
// projecting into the normalized stack type.
inline Int from_word(uint64_t word, bool signed_input, uint32_t bits) {
    const auto mask = UINT64_MAX >> (64 - bits);
    word &= mask;
    const bool neg = signed_input && (word >> (bits - 1));
    return small(neg ? (0 - word) & mask : word, neg);
}

inline bool signed_code(char code) {
    return code == 'x' || code == 'h' || code == 'i' || code == 'l' || code == 'n' || code == 't';
}

inline uint32_t width(char code) {
    switch (code) {
    case 'x': case 'y': return 8;
    case 'c': case 'h': case 'H': return 16;
    case 'i': case 'u': return 32;
    case 'l': case 'q': return 64;
    case 'n': case 'U': return sizeof(void*) == 4 ? 32 : 64;
    case 't': case 'T': return 128;
    default: throw StorageError{3, "invalid integer width"};
    }
}

inline Int from_binary64(uint64_t bits) {
    const int exponent = static_cast<int>((bits >> 52) & 2047) - 1023;
    if (exponent == 1024) overflow();
    if (exponent < 0) return {};
    const auto mantissa = (bits & ((uint64_t{1} << 52) - 1)) | (uint64_t{1} << 52);
    auto result = small(mantissa);
    result = exponent < 52 ? right(result, static_cast<uint32_t>(52 - exponent)) :
                             left(result, static_cast<uint32_t>(exponent - 52));
    result.negative = (bits >> 63) != 0;
    return result;
}

inline uint64_t low64(const Int& n) {
    return n.at(0) | (uint64_t{n.at(1)} << 32);
}

inline double as_double(Int value) {
    const auto bits = length(value);
    const bool negative = value.negative;
    value.negative = false;
    const auto extra = bits > 53 ? bits - 53 : 0;
    const auto leading = low64(extra ? right(value, extra) : value);
    const auto result = std::ldexp(static_cast<double>(leading), static_cast<int>(extra));
    return negative ? -result : result;
}

inline Number binary64(double d) {
    uint64_t bits;
    std::memcpy(&bits, &d, sizeof bits);
    return {Kind::F64, bits};
}

inline double logarithm(const Int& n, double base) {
    if (n.negative || base == 1 || base < 0 || std::isnan(base) ||
        ((std::isinf(base) || base == 0) && !n.one()))
        return -std::numeric_limits<double>::quiet_NaN();
    if (n.zero()) return -std::numeric_limits<double>::infinity() / std::log(base);
    const auto bits = length(n);
    const auto extra = bits > 53 ? bits - 53 : 0;
    const double head = static_cast<double>(low64(extra ? right(n, extra) : n));
    return (std::log(head) + static_cast<double>(extra) * std::log(2.0)) / std::log(base);
}

inline void validate_width(const Int& value, char code) {
    const auto bits = width(code);
    if (signed_code(code) ? signed_length(value) >= bits : value.negative || length(value) > bits)
        overflow();
}

inline uint32_t byte_count(const Int& value, bool as_unsigned) {
    if (as_unsigned && value.negative) overflow();
    return as_unsigned ? std::max(1u, (length(value) + 7) / 8) : signed_length(value) / 8 + 1;
}

inline std::vector<uint8_t> bytes(const Int& value, bool as_unsigned, bool big_endian) {
    const uint32_t count = byte_count(value, as_unsigned);
    const auto data = twos(value, (count + 3) / 4);
    std::vector<uint8_t> result(count);
    for (uint32_t i = 0; i < count; ++i)
        result[big_endian ? count - i - 1 : i] = static_cast<uint8_t>(data[i / 4] >> ((i % 4) * 8));
    return result;
}

template<typename Read>
Int from_bytes(uint32_t count, bool as_unsigned, bool big_endian, Read read) {
    if (!count) return {};
    if (count > max_words * 4 + 1) limit();
    const bool negative = !as_unsigned && (read(big_endian ? 0 : count - 1) & 128);
    Words data((count + 3) / 4);
    for (uint32_t i = 0; i < count; ++i)
        data[i / 4] |= uint32_t{read(big_endian ? count - i - 1 : i)} << (8 * (i % 4));
    if (negative && (count % 4)) data.back() |= UINT32_MAX << ((count % 4) * 8);
    return from_twos(std::move(data), negative);
}

inline std::u16string digits(Int value, Arena& arena) {
    if (value.zero()) return u"0";
    std::u16string result;
    while (!value.zero()) {
        arena.spend(value.size());
        auto group = divide_small(value, 1000000000u);
        for (int j = 0; j < 9; ++j) {
            result += static_cast<char16_t>(u'0' + group % 10);
            group /= 10;
            if (!group && value.zero()) break;
        }
    }
    std::reverse(result.begin(), result.end());
    return result;
}

inline std::u16string format(const Int& value, std::u16string_view spec, Arena& arena) {
    const auto code = spec.empty() ? u'G' : spec[0];
    const auto upper = code >= u'a' && code <= u'z' ? code - 32 : code;
    if (spec.size() > max_text) limit();
    uint32_t precision = 0;
    for (size_t i = 1; i < spec.size(); ++i) {
        if (spec[i] < u'0' || spec[i] > u'9') throw StorageError{5, "unsupported BigInteger custom format"};
        precision = precision * 10 + static_cast<uint32_t>(spec[i] - u'0');
        if (precision > max_text) limit();
    }
    arena.spend(precision);
    if (upper == u'X' || upper == u'B') {
        const uint32_t bits = upper == u'X' ? 4 : 1;
        const auto count = std::max(precision, signed_length(value) / bits + 1);
        const auto data = twos(value, (count * bits + 31) / 32);
        const auto alphabet = code == u'x' ? u"0123456789abcdef" : u"0123456789ABCDEF";
        std::u16string result(count, u'0');
        for (uint32_t i = 0; i < count; ++i) {
            const auto bit = i * bits;
            const auto digit = (data[bit / 32] >> (bit % 32)) & ((1u << bits) - 1);
            result[count - i - 1] = alphabet[digit];
        }
        return result;
    }
    auto text = digits(value, arena);
    if (upper == u'D' || upper == u'G' || upper == u'R') {
        if (text.size() < precision) text.insert(0, precision - text.size(), u'0');
    } else if (upper == u'N' || upper == u'F') {
        if (upper == u'N') for (auto i = text.size(); i > 3; i -= 3) text.insert(i - 3, 1, u',');
        if (spec.size() == 1) precision = 2;
        if (precision) {
            text += u'.';
            text.append(precision, u'0');
        }
    } else if (upper == u'C' || upper == u'P' || upper == u'E' || upper < u'A' || upper > u'Z') {
        throw StorageError{5, "unsupported BigInteger format"};
    } else invalid();
    if (value.negative) text.insert(0, 1, u'-');
    return text;
}

inline void validate_style(uint32_t style) {
    if ((style & ~2047u) || ((style & 512u) && (style & ~515u)) ||
        ((style & 1024u) && (style & ~1027u))) throw StorageError{6, "System.ArgumentException"};
}

inline bool parse(std::u16string_view s, uint32_t style, Int& out, Arena& arena,
                  bool* fixed_overflow = nullptr) {
    if (fixed_overflow) *fixed_overflow = false;
    if (s.size() > max_text) limit();
    arena.spend(s.size());
    const auto space = [](char16_t ch) { return ch == u' ' || (ch >= 9 && ch <= 13); };
    if (style & 1) while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && !s.back()) s.remove_suffix(1);
    if (style & 2) while (!s.empty() && space(s.back())) s.remove_suffix(1);
    if (s.empty()) return false;
    if (style & (512u | 1024u)) {
        const uint32_t width_bits = style & 512u ? 4 : 1;
        const uint32_t total = width_bits * static_cast<uint32_t>(s.size());
        if (fixed_overflow && total > 128 + width_bits) {
            for (const auto ch : s) {
                if (ch == u'0' || ch == u'1') continue;
                if (width_bits == 4 && ((ch >= u'2' && ch <= u'9') ||
                    (ch >= u'A' && ch <= u'F') || (ch >= u'a' && ch <= u'f'))) continue;
                return false;
            }
            *fixed_overflow = true;
            return false;
        }
        if (total > max_bits + 4) limit();
        Words data((total + 31) / 32);
        uint32_t bit = 0;
        for (auto i = s.size(); i; --i) {
            const auto ch = s[i - 1];
            const auto digit = ch >= u'0' && ch <= u'9' ? ch - u'0' :
                               ch >= u'A' && ch <= u'F' ? ch - u'A' + 10 :
                               ch >= u'a' && ch <= u'f' ? ch - u'a' + 10 : 16;
            if (static_cast<uint32_t>(digit) >= (1u << width_bits)) return false;
            data[bit / 32] |= static_cast<uint32_t>(digit) << (bit % 32);
            bit += width_bits;
        }
        const bool negative = ((data.back() >> ((total - 1) % 32)) & 1u) != 0;
        if (negative && (total % 32)) data.back() |= UINT32_MAX << (total % 32);
        out = from_twos(std::move(data), negative);
        return true;
    }
    bool negative = false;
    // The invariant currency symbol can appear before or after the sign.
    bool currency = false;
    const auto strip_currency = [&]() {
        if (!(style & 256u) || currency || s.empty()) return;
        if (s.front() == 0x00a4) {
            s.remove_prefix(1);
            if (style & 1u) while (!s.empty() && space(s.front())) s.remove_prefix(1);
        } else if (s.back() == 0x00a4) {
            s.remove_suffix(1);
            if (style & 2u) while (!s.empty() && space(s.back())) s.remove_suffix(1);
        } else return;
        currency = true;
    };
    strip_currency();
    if (s.empty()) return false;
    if ((style & 16u) && s.size() >= 2 && s.front() == u'(' && s.back() == u')') {
        negative = true;
        s.remove_prefix(1);
        s.remove_suffix(1);
    } else if ((style & 4u) && (s.front() == u'-' || s.front() == u'+')) {
        negative = s.front() == u'-';
        s.remove_prefix(1);
    } else if ((style & 8u) && (s.back() == u'-' || s.back() == u'+')) {
        negative = s.back() == u'-';
        s.remove_suffix(1);
    }
    strip_currency();
    std::string buffer;
    bool point = false;
    int decimal_scale = 0;
    while (!s.empty()) {
        const auto ch = s.front();
        if (ch >= u'0' && ch <= u'9') {
            buffer.push_back(static_cast<char>(ch));
            if (point) ++decimal_scale;
        } else if (ch == u'.' && (style & 32u) && !point) point = true;
        else if (!(ch == u',' && (style & 64u) && !point && !buffer.empty())) break;
        s.remove_prefix(1);
    }
    if (buffer.empty()) return false;
    if (!s.empty() && (style & 128u) && (s.front() == u'e' || s.front() == u'E')) {
        s.remove_prefix(1);
        const bool minus = !s.empty() && s.front() == u'-';
        if (minus || (!s.empty() && s.front() == u'+')) s.remove_prefix(1);
        if (s.empty()) return false;
        int exponent = 0;
        for (const auto ch : s) {
            if (ch < u'0' || ch > u'9') return false;
            if (exponent < 100000) exponent = exponent * 10 + (ch - u'0');
        }
        decimal_scale += minus ? exponent : -exponent;
    } else if (!s.empty()) return false;
    const auto first = buffer.find_first_not_of('0');
    if (first == std::string::npos) { out = {}; return true; }
    if (decimal_scale > 0) {
        if (static_cast<size_t>(decimal_scale) > buffer.size() - first ||
            buffer.find_last_not_of('0') >= buffer.size() - decimal_scale) {
            if (fixed_overflow) *fixed_overflow = true;
            return false;
        }
        buffer.resize(buffer.size() - decimal_scale);
    }
    // Reject an out-of-range fixed-width input after syntax validation,
    // before expanding enormous exponents into the BigInteger arena.
    if (fixed_overflow && static_cast<int>(buffer.size() - first) - std::min(decimal_scale, 0) > 39) {
        *fixed_overflow = true;
        return false;
    }
    if (decimal_scale < -static_cast<int>(max_text)) limit();
    Int result;
    const auto extra = decimal_scale < 0 ? static_cast<size_t>(-decimal_scale) : 0;
    for (size_t i = first; i < buffer.size() + extra; ++i) {
        arena.spend(result.size());
        scale_add(result, 10, i < buffer.size() ? static_cast<uint32_t>(buffer[i] - '0') : 0u);
    }
    result.negative = negative;
    out = std::move(result);
    return true;
}

}  // namespace novaclr::vm::typed::big_integer
#endif

