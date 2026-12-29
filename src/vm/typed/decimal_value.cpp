#include "vm/typed/basic_runtime.h"
#include "vm/typed/decimal_value.h"

#include "interp/arithmetic.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/half_bits.h"
#include "vm/typed/nfloat.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <cstring>

namespace novaclr::vm::typed {
namespace {

constexpr double decimal_powers[] = {
    1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13,
    1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22, 1e23, 1e24, 1e25, 1e26, 1e27, 1e28
};
using Bits = DecimalValues::Bits;
constexpr uint32_t sign_bit = 0x80000000u;
constexpr uint32_t scale_unit = 1u << 16;
constexpr Type owner{Kind::Decimal};
constexpr Type integer{Kind::I32};

enum class Op : uint32_t {
    I32, U32, I64, U64, Parts, Array, Text, Hash, BitsArray = 0x09,
    // Keep retired ids 0x08, 0x0a..0x13, 0x15..0x16, 0x2a..0x2d, 0x32..0x33 and 0x3d vacant.
    Plus = 0x14, Zero = 0x17, One, MinusOne, MaxValue, MinValue,
    Add, Subtract, Multiply, Divide, Remainder, Increment, Decrement,
    Round, RoundMode, Truncate, Ceiling, Floor, FromCurrency, Currency,
    IsInteger = 0x2e, IsEven, IsOdd, IsCanonical,
    Parse = 0x34, TryParse, TryFormat, TypeCode, FromFloat, SpanCtor,
    SpanBits, TrySpanBits, ConstrainedEquals, ClampFloat = 0x3e, Convert = 0x100,
    SaturatingInteger = 0x200
};

bool value(Shape& sig) {
    return sig.take({0x11}) && sig.runtime("Decimal");
}

Call method(uint32_t token, Op op, Type result, std::initializer_list<Type> args, bool instance = false) {
    return {{result, args, instance}, instance ? owner : Type{}, token, Builtin::Decimal, static_cast<uint32_t>(op)};
}

bool overrides(uint32_t token, std::string_view name, Shape sig, Call& result) {
    if (name == "ToString" && sig.end({0x20, 0, 0x0e})) {
        result = method(token, Op::Text, {Kind::String}, {}, true);
    } else if (name == "GetHashCode" && sig.end({0x20, 0, 8})) {
        result = method(token, Op::Hash, integer, {}, true);
    } else return false;
    return true;
}

bool zero(const Bits& a) { return (a[0] | a[1] | a[2]) == 0; }
uint32_t scale(const Bits& a) { return (a[3] >> 16) & 255u; }
bool negative(const Bits& a) { return (a[3] & sign_bit) != 0 && !zero(a); }

// Long division on the three coefficient words. The carry is at most nine.
uint32_t divide_ten(Bits& a) {
    uint64_t carry = 0;
    for (int i = 2; i >= 0; --i) {
        const uint64_t n = (carry << 32) | a[i];
        a[i] = static_cast<uint32_t>(n / 10);
        carry = n % 10;
    }
    return static_cast<uint32_t>(carry);
}

std::u16string digits(Bits a) {
    std::u16string text;
    do {
        text.push_back(static_cast<char16_t>(u'0' + divide_ten(a)));
    } while (!zero(a));
    std::reverse(text.begin(), text.end());
    return text;
}

uint32_t hash(Bits a) {
    if (zero(a)) return 0;
    while (scale(a)) {
        auto reduced = a;
        if (divide_ten(reduced)) break;
        reduced[3] -= scale_unit;
        a = reduced;
    }
    return a[0] ^ a[1] ^ a[2] ^ a[3];
}

int compare(const Bits& a, const Bits& b) {
    if (zero(a)) return zero(b) ? 0 : (negative(b) ? 1 : -1);
    if (zero(b)) return negative(a) ? -1 : 1;
    if (negative(a) != negative(b)) return negative(a) ? -1 : 1;
    // Align scales without rounding or overflowing the 96-bit coefficient.
    auto x = digits(a);
    auto y = digits(b);
    const auto common = std::max(scale(a), scale(b));
    x.append(common - scale(a), u'0');
    y.append(common - scale(b), u'0');
    if (x == y) return 0;
    const bool less = x.size() == y.size() ? x < y : x.size() < y.size();
    return less != negative(a) ? -1 : 1;
}

[[noreturn]] void invalid() { throw StorageError{3, "invalid Decimal operation"}; }

[[noreturn]] void overflow() { throw StorageError{6, "System.OverflowException"}; }

// A product needs six words. Alignment needs at most 96 + ceil(log2(10^28))
// bits. One extra word covers carries during division and rounding.
using Wide = std::array<uint32_t, 7>;
Wide coefficient(const Bits& a) { return {a[0], a[1], a[2]}; }

bool fits(const Wide& a) { return !(a[3] | a[4] | a[5] | a[6]); }

int order(const Wide& a, const Wide& b) {
    for (int i = 6; i >= 0; --i) {
        if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    }
    return 0;
}

void add(Wide& a, const Wide& b) {
    uint64_t carry = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        carry += uint64_t{a[i]} + b[i];
        a[i] = static_cast<uint32_t>(carry);
        carry >>= 32;
    }
}

void subtract(Wide& a, const Wide& b) {
    uint64_t borrow = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        const auto word = uint64_t{a[i]} - b[i] - borrow;
        a[i] = static_cast<uint32_t>(word);
        borrow = word >> 63;
    }
}

void shift(Wide& a, uint32_t radix, uint32_t digit = 0) {
    uint64_t carry = digit;
    for (auto& word : a) {
        carry += uint64_t{word} * radix;
        word = static_cast<uint32_t>(carry);
        carry >>= 32;
    }
}

uint32_t drop(Wide& a) {
    uint64_t carry = 0;
    for (int i = 6; i >= 0; --i) {
        const auto current = (carry << 32) | a[i];
        a[i] = static_cast<uint32_t>(current / 10);
        carry = current % 10;
    }
    return static_cast<uint32_t>(carry);
}

// Discard low digits only once. Sticky retains all lower discarded digits
// when reducing a tie, including any unexpanded remainder of a quotient.
Bits reduce(Wide a, uint32_t sign, uint32_t places, uint32_t limit = 28,
            uint32_t mode = 0, bool sticky = false) {
    uint32_t last = 0;
    for (;;) {
        if (places <= limit && fits(a)) {
            const bool tie = last == 5 && (sticky || (a[0] & 1));
            const bool away = mode == 0 ? last > 5 || tie :
                              mode == 1 ? last >= 5 :
                              mode == 3 ? sign && (last || sticky) :
                              mode == 4 && !sign && (last || sticky);
            auto rounded = a;
            if (away) add(rounded, {1});
            if (fits(rounded)) return {rounded[0], rounded[1], rounded[2], sign | places * scale_unit};
        }
        if (!places) overflow();
        sticky = sticky || last != 0;
        last = drop(a);
        --places;
    }
}

Bits trim(Bits a) {
    while (scale(a)) {
        auto next = a;
        if (divide_ten(next)) break;
        next[3] -= scale_unit;
        a = next;
    }
    return a;
}

Bits product(const Bits& a, const Bits& b) {
    Wide v{};
    const auto places = scale(a) + scale(b);
    if (!(a[1] | a[2] | b[1] | b[2])) {
        if (places > 47) return {};
    } else if (zero(a) || zero(b)) return {};
    for (int i = 0; i < 3; ++i) {
        uint64_t carry = 0;
        for (int j = 0; j < 3; ++j) {
            carry += uint64_t{a[i]} * b[j] + v[i + j];
            v[i + j] = static_cast<uint32_t>(carry);
            carry >>= 32;
        }
        v[i + 3] = static_cast<uint32_t>(carry);
    }
    return reduce(v, (a[3] ^ b[3]) & sign_bit, places);
}

Bits quotient(const Bits& a, const Bits& b) {
    const auto divisor = coefficient(b);
    Wide q{}, rem{};
    for (int i = 95; i >= 0; --i) {
        shift(rem, 2, (a[i / 32] >> (i % 32)) & 1u);
        if (order(rem, divisor) >= 0) {
            subtract(rem, divisor);
            q[i / 32] |= 1u << (i % 32);
        }
    }
    const bool inexact = rem != Wide{};
    int places = static_cast<int>(scale(a)) - static_cast<int>(scale(b));
    while (places < 0 || (rem != Wide{} && places <= 28 && fits(q))) {
        if (!fits(q)) overflow();
        shift(rem, 10);
        uint32_t next = 0;
        while (order(rem, divisor) >= 0) {
            subtract(rem, divisor);
            ++next;
        }
        shift(q, 10, next);
        ++places;
    }
    auto result = reduce(q, (a[3] ^ b[3]) & sign_bit, static_cast<uint32_t>(places), 28, 0, rem != Wide{});
    return inexact ? trim(result) : result;
}

Bits arithmetic(Op op, const Bits& a, const Bits& b) {
    if ((op == Op::Divide || op == Op::Remainder) && zero(b)) {
        throw StorageError{6, "System.DivideByZeroException"};
    }
    if (op == Op::Multiply) return product(a, b);
    if (op == Op::Divide) return quotient(a, b);
    auto x = coefficient(a), y = coefficient(b);
    const auto places = std::max(scale(a), scale(b));
    for (auto i = scale(a); i < places; ++i) shift(x, 10);
    for (auto i = scale(b); i < places; ++i) shift(y, 10);
    const auto cmp = order(x, y);
    const auto sx = a[3] & sign_bit;
    const auto sy = (b[3] & sign_bit) ^ (op == Op::Subtract ? sign_bit : 0u);
    if (op == Op::Remainder) {
        if (cmp < 0) return a;
        Wide rem{};
        for (int i = 191; i >= 0; --i) {
            shift(rem, 2, (x[i / 32] >> (i % 32)) & 1u);
            if (order(rem, y) >= 0) subtract(rem, y);
        }
        return reduce(rem, sx, places);
    }
    if (sx == sy) {
        add(x, y);
        return reduce(x, sx, places);
    }
    if (!cmp) {
        const bool right = zero(a) ? scale(a) < scale(b) : scale(a) > scale(b);
        return reduce({}, right ? sy : sx, places);
    }
    if (cmp < 0) {
        subtract(y, x);
        return reduce(y, sy, places);
    }
    subtract(x, y);
    return reduce(x, sx, places);
}

Number integral(Bits a, uint8_t tag, bool saturating = false) {
    const bool currency = tag == 0;
    if (currency) {
        a = reduce(coefficient(a), a[3] & sign_bit, scale(a), 4);
        auto value = coefficient(a);
        for (auto i = scale(a); i < 4; ++i) shift(value, 10);
        a = reduce(value, a[3] & sign_bit, 0);
        tag = 10;
    } else {
        for (auto i = scale(a); i; --i) divide_ten(a);
    }
    const auto magnitude = (uint64_t{a[1]} << 32) | a[0];
    const bool minus = negative(a);
    const bool is_signed = (tag & 1u) == 0;
    const auto width = tag >= 10 ? 64 : tag >= 8 ? 32 : (tag == 3 || tag >= 6) ? 16 : 8;
    const auto mask = UINT64_MAX >> (64 - width);
    const auto limit = is_signed ? (mask >> 1) + (minus ? 1u : 0u) : minus ? 0u : mask;
    const bool outside = a[2] || magnitude > limit;
    if (outside && !saturating) overflow();
    const auto bounded = outside ? limit : magnitude;
    const auto bits = minus ? 0u - bounded : bounded;
    return width == 64 ? Number{Kind::I64, bits} : Number{Kind::I32, static_cast<uint32_t>(bits)};
}

// Keep the original element tags in the call id: char and ushort, for
// example, share an evaluation stack type but have different metadata.
constexpr uint32_t cast_flag = 0x10000;
constexpr uint32_t checked_flag = 0x20000;
constexpr uint8_t dec = 14, half = 15, i128 = 16, u128 = 17;
constexpr uint8_t native_real = 18;
constexpr uint8_t native_signed = 0x18, native_unsigned = 0x19;

uint8_t integer_tag(uint8_t tag) {
    if (tag == native_signed) return sizeof(void*) == 4 ? 8 : 10;
    if (tag == native_unsigned) return sizeof(void*) == 4 ? 9 : 11;
    return tag;
}

Kind cast_kind(uint8_t tag) {
    if (tag < 10) return Kind::I32;
    if (tag < 12) return Kind::I64;
    if (tag == 12) return Kind::F32;
    if (tag == 13) return Kind::F64;
    if (tag == dec) return Kind::Decimal;
    if (tag == half) return Kind::HalfBits;
    if (tag == native_real) return Kind::NFloatBits;
    return tag == i128 ? Kind::Int128Bits : Kind::UInt128Bits;
}

bool cast_type(Shape& s, uint8_t tag) {
    if (tag == native_real) return nfloat_type(s);
    if (tag < dec || tag == native_signed || tag == native_unsigned) return s.take({tag});
    return s.take({0x11}) && s.runtime(tag == dec ? "Decimal" : tag == half ? "Half" :
                                       tag == i128 ? "Int128" : "UInt128");
}

bool bind_cast(const BindingRequest& r, Call& result) {
    if (r.instantiated || (r.name != "op_Implicit" && r.name != "op_Explicit" &&
                           r.name != "op_CheckedExplicit")) return false;
    const bool checked = r.name == "op_CheckedExplicit";
    const bool implicit = r.name == "op_Implicit";
    if (!implicit && (r.parent & 7u) == 1 && nfloat_ref(r.module, r.parent >> 3)) {
        // NFloat has checked overloads only for narrowing to a wide integer.
        for (const uint8_t other : {dec, i128, u128}) {
            for (const bool inbound : {false, true}) {
                if (checked && (inbound || other == dec)) continue;
                const auto src = inbound ? other : native_real;
                const auto dst = inbound ? native_real : other;
                auto sig = r.shape;
                if (!sig.take({0, 1}) || !cast_type(sig, dst) || !cast_type(sig, src) || !sig.end()) continue;
                result = {{{cast_kind(dst)}, {{cast_kind(src)}}, false}, {}, r.token, Builtin::Decimal,
                          cast_flag | (checked ? checked_flag : 0u) | (uint32_t{src} << 8) | dst};
                return true;
            }
        }
        return false;
    }
    const uint8_t type = r.runtime_owner("Half") ? half : r.runtime_owner("Int128") ? i128 :
                         r.runtime_owner("UInt128") ? u128 : 0;
    if (!type) return false;
    for (const bool inbound : {false, true}) {
        for (uint8_t tag = 3; tag <= native_unsigned; ++tag) {
            if (type == half) {
                // Single and Half use linked CoreLib operators in both directions.
                if (checked || implicit || (tag != dec && (inbound || tag != 13))) continue;
            } else if (tag == dec) {
                if (implicit || checked) continue;
            } else if (tag == (type == i128 ? u128 : i128)) {
                if (inbound || implicit) continue;
            } else if (tag == 12 || tag == 13) {
                if (implicit || (!inbound && checked)) continue;
            } else if (tag == half) {
                if (implicit || checked || inbound) continue;
            } else if (tag <= 11 || tag == native_signed || tag == native_unsigned) {
                const bool widening = inbound && (type == i128 || (tag & 1));
                if (implicit != widening) continue;
            } else continue;
            auto sig = r.shape;
            const auto src = inbound ? tag : type;
            const auto dst = inbound ? type : tag;
            if (!sig.take({0, 1}) || !cast_type(sig, dst) || !cast_type(sig, src) || !sig.end()) continue;
            const auto from = integer_tag(src);
            const auto to = integer_tag(dst);
            result = {{{cast_kind(to)}, {{cast_kind(from)}}, false}, {}, r.token, Builtin::Decimal,
                      cast_flag | (checked ? checked_flag : 0u) | (uint32_t{from} << 8) | to};
            return true;
        }
    }
    return false;
}

void negate_pair(uint64_t& low, uint64_t& high) {
    low = 0 - low;
    high = ~high + (low == 0);
}

constexpr uint32_t wide_flag = 0x40000;
constexpr uint32_t signed_flag = 0x80000;

enum class WideOp : uint8_t {
    Zero, One, NegativeOne, MinValue, MaxValue, Add, Sub, Mul, Div, Mod, Inc, Dec,
    Plus, Neg, And, Or, Xor, Not, Shl, Shr, ShrUn, Rol, Ror, Eq, Ne, Lt, Le, Gt, Ge,
    Min, Max, Clamp, Abs, CopySign, MinMagnitude, MaxMagnitude, Sign, Even, Odd,
    Negative, Positive, Pow2, Pop, Leading, Trailing, Log2, Parts, Compare
};

bool bind_wide_operation(const BindingRequest& r, Call& result) {
    if (r.instantiated) return false;
    const bool is_signed = r.runtime_owner("Int128");
    if (!is_signed && !r.runtime_owner("UInt128")) return false;
    const uint8_t tag = is_signed ? i128 : u128;
    const Type type{cast_kind(tag)};
    using W = WideOp;
    const auto flags = wide_flag | (is_signed ? signed_flag : 0u);
    if (r.name == ".ctor") {
        auto sig = r.shape;
        if (!sig.end({0x20, 2, 1, 11, 11})) return false;
        result = {{{}, {{Kind::I64}, {Kind::I64}}, true}, type, r.token, Builtin::Decimal,
                  flags | static_cast<uint32_t>(W::Parts)};
        return true;
    }
    if (r.name == "Equals" || r.name == "CompareTo") {
        const bool equals = r.name == "Equals";
        const uint8_t ret = equals ? 2 : 8;
        auto sig = r.shape;
        if (!sig.take({0x20, 1, ret}) || !cast_type(sig, tag) || !sig.end()) return false;
        result = {{integer, {type}, true}, type, r.token, Builtin::Decimal,
                  flags | static_cast<uint32_t>(equals ? W::Eq : W::Compare)};
        return true;
    }
    struct Entry {
        std::string_view name;
        W op;
        uint8_t count;
        uint8_t ret = 0;
        bool only_signed = false;
    };
    static constexpr Entry entries[] = {
        {"get_Zero", W::Zero, 0}, {"get_One", W::One, 0}, {"get_NegativeOne", W::NegativeOne, 0, 0, true},
        {"get_MinValue", W::MinValue, 0}, {"get_MaxValue", W::MaxValue, 0},
        {"op_Addition", W::Add, 2}, {"op_Subtraction", W::Sub, 2}, {"op_Multiply", W::Mul, 2},
        {"op_Division", W::Div, 2}, {"op_Modulus", W::Mod, 2}, {"op_Increment", W::Inc, 1},
        {"op_Decrement", W::Dec, 1}, {"op_UnaryNegation", W::Neg, 1}, {"op_UnaryPlus", W::Plus, 1},
        {"op_CheckedAddition", W::Add, 2}, {"op_CheckedSubtraction", W::Sub, 2},
        {"op_CheckedMultiply", W::Mul, 2}, {"op_CheckedDivision", W::Div, 2},
        {"op_CheckedIncrement", W::Inc, 1}, {"op_CheckedDecrement", W::Dec, 1},
        {"op_CheckedUnaryNegation", W::Neg, 1},
        {"op_BitwiseAnd", W::And, 2}, {"op_BitwiseOr", W::Or, 2}, {"op_ExclusiveOr", W::Xor, 2},
        {"op_OnesComplement", W::Not, 1}, {"op_LeftShift", W::Shl, 2}, {"op_RightShift", W::Shr, 2},
        {"op_UnsignedRightShift", W::ShrUn, 2}, {"RotateLeft", W::Rol, 2}, {"RotateRight", W::Ror, 2},
        {"op_Equality", W::Eq, 2, 2}, {"op_Inequality", W::Ne, 2, 2}, {"op_LessThan", W::Lt, 2, 2},
        {"op_LessThanOrEqual", W::Le, 2, 2}, {"op_GreaterThan", W::Gt, 2, 2},
        {"op_GreaterThanOrEqual", W::Ge, 2, 2}, {"Min", W::Min, 2}, {"Max", W::Max, 2},
        {"Clamp", W::Clamp, 3}, {"Abs", W::Abs, 1, 0, true}, {"CopySign", W::CopySign, 2, 0, true},
        {"MinMagnitude", W::MinMagnitude, 2, 0, true}, {"MaxMagnitude", W::MaxMagnitude, 2, 0, true},
        {"Sign", W::Sign, 1, 8}, {"IsEvenInteger", W::Even, 1, 2}, {"IsOddInteger", W::Odd, 1, 2},
        {"IsNegative", W::Negative, 1, 2, true}, {"IsPositive", W::Positive, 1, 2, true},
        {"IsPow2", W::Pow2, 1, 2}, {"PopCount", W::Pop, 1}, {"LeadingZeroCount", W::Leading, 1},
        {"TrailingZeroCount", W::Trailing, 1}, {"Log2", W::Log2, 1}
    };
    for (const auto& e : entries) {
        if (r.name != e.name || (!is_signed && e.only_signed)) continue;
        auto s = r.shape;
        const bool shift = e.op >= W::Shl && e.op <= W::Ror;
        if (!s.take({0, e.count}) || !(e.ret ? s.take({e.ret}) : cast_type(s, tag))) return false;
        for (uint8_t i = 0; i < e.count; ++i) {
            if (!(shift && i == 1 ? s.take({8}) : cast_type(s, tag))) return false;
        }
        if (!s.end()) return false;
        const auto checks = r.name.substr(0, 10) == "op_Checked" ? checked_flag : 0u;
        result = {{e.ret ? integer : type, {}, false}, {}, r.token, Builtin::Decimal,
                  flags | checks | static_cast<uint32_t>(e.op)};
        result.signature.parameters.resize(e.count, type);
        if (shift) result.signature.parameters.back() = integer;
        return true;
    }
    return false;
}

constexpr WideInteger sign_limit{0, uint64_t{1} << 63};
constexpr WideInteger signed_max{UINT64_MAX, UINT64_MAX >> 1};
constexpr WideInteger all_bits{UINT64_MAX, UINT64_MAX};

bool any(WideInteger a) { return a.low || a.high; }
bool top(WideInteger a) { return (a.high >> 63) != 0; }

WideInteger negated(WideInteger a) {
    negate_pair(a.low, a.high);
    return a;
}

int order(WideInteger a, WideInteger b, bool is_signed = false) {
    if (is_signed && top(a) != top(b)) return top(a) ? -1 : 1;
    if (a.high != b.high) return a.high < b.high ? -1 : 1;
    return (a.low > b.low) - (a.low < b.low);
}

WideInteger add(WideInteger a, WideInteger b) {
    const auto lo = a.low + b.low;
    return {lo, a.high + b.high + (lo < a.low)};
}

// Mask as in the BCL, then handle the word boundary separately. No C++
// shift below has a count of 64 or shifts a signed value.
WideInteger left(WideInteger a, unsigned n) {
    n &= 127;
    if (!n) return a;
    if (n >= 64) return {0, a.low << (n - 64)};
    return {a.low << n, (a.high << n) | (a.low >> (64 - n))};
}

WideInteger right(WideInteger a, unsigned n, bool arithmetic = false) {
    n &= 127;
    if (!n) return a;
    const uint64_t fill = arithmetic && top(a) ? UINT64_MAX : 0;
    if (n == 64) return {a.high, fill};
    if (n > 64) return {(a.high >> (n - 64)) | (fill << (128 - n)), fill};
    return {(a.low >> n) | (a.high << (64 - n)), (a.high >> n) | (fill << (64 - n))};
}

// Multiply magnitudes in base 2^32. A limb product, accumulator, and carry
// fit together in 64 bits. Keep the upper four limbs for checked overflow.
WideInteger wide_product(WideInteger a, WideInteger b, bool checked, bool is_signed) {
    const bool minus = is_signed && top(a) != top(b);
    if (is_signed && top(a)) a = negated(a);
    if (is_signed && top(b)) b = negated(b);
    const auto limbs = [](WideInteger v) {
        return std::array<uint32_t, 4>{static_cast<uint32_t>(v.low), static_cast<uint32_t>(v.low >> 32),
                                       static_cast<uint32_t>(v.high), static_cast<uint32_t>(v.high >> 32)};
    };
    const auto x = limbs(a), y = limbs(b);
    uint32_t p[8]{};
    for (int i = 0; i < 4; ++i) {
        uint64_t carry = 0;
        for (int j = 0; j < 4; ++j) {
            const auto acc = uint64_t{x[i]} * y[j] + carry + p[i + j];
            p[i + j] = static_cast<uint32_t>(acc);
            carry = acc >> 32;
        }
        p[i + 4] = static_cast<uint32_t>(carry);
    }
    WideInteger value{(uint64_t{p[1]} << 32) | p[0], (uint64_t{p[3]} << 32) | p[2]};
    if (checked && ((p[4] | p[5] | p[6] | p[7]) ||
                    (is_signed && order(value, minus ? sign_limit : signed_max) > 0))) overflow();
    return minus ? negated(value) : value;
}

WideInteger wide_divide(WideInteger a, WideInteger b, bool remainder, bool is_signed) {
    if (!any(b)) throw StorageError{6, "System.DivideByZeroException"};
    if (is_signed && order(a, sign_limit) == 0 && order(b, all_bits) == 0) overflow();
    const bool x = is_signed && top(a), y = is_signed && top(b);
    if (x) a = negated(a);
    if (y) b = negated(b);
    WideInteger q{}, r{};
    const auto subtract = negated(b);
    // Each prefix of the dividend fits in 128 bits, including the final bit.
    for (int i = 0; i < 128; ++i) {
        r = left(r, 1);
        r.low |= a.high >> 63;
        a = left(a, 1);
        q = left(q, 1);
        if (order(r, b) >= 0) {
            r = add(r, subtract);
            ++q.low;
        }
    }
    if (remainder) return x ? negated(r) : r;
    return x != y ? negated(q) : q;
}

WideInteger evaluate_integer(WideOp op, WideInteger a, WideInteger b, WideInteger c, bool is_signed, bool checked) {
    using W = WideOp;
    const bool minus = is_signed && top(a);
    const auto cmp = order(a, b, is_signed);
    const auto n = static_cast<unsigned>(b.low) & 127u;
    switch (op) {
    case W::Parts: return {b.low, a.low};
    case W::Compare: return {static_cast<uint32_t>(cmp), 0};
    case W::Zero: return {};
    case W::One: return {1, 0};
    case W::NegativeOne: return all_bits;
    case W::MinValue: return is_signed ? sign_limit : WideInteger{};
    case W::MaxValue: return is_signed ? signed_max : all_bits;
    case W::Plus: return a;
    case W::Neg:
        if (checked && (is_signed ? order(a, sign_limit) == 0 : any(a))) overflow();
        return negated(a);
    case W::Add: case W::Sub: case W::Inc: case W::Dec: {
        if (op == W::Inc || op == W::Dec) b = {1, 0};
        const bool sub = op == W::Sub || op == W::Dec;
        const auto out = add(a, sub ? negated(b) : b);
        const bool fault = is_signed ? (top(a) == (top(b) != sub) && top(out) != top(a))
                                     : (sub ? order(a, b) < 0 : order(out, a) < 0);
        if (checked && fault) overflow();
        return out;
    }
    case W::Mul: return wide_product(a, b, checked, is_signed);
    case W::Div: case W::Mod: return wide_divide(a, b, op == W::Mod, is_signed);
    case W::And: return {a.low & b.low, a.high & b.high};
    case W::Or: return {a.low | b.low, a.high | b.high};
    case W::Xor: return {a.low ^ b.low, a.high ^ b.high};
    case W::Not: return {~a.low, ~a.high};
    case W::Shl: return left(a, n);
    case W::Shr: case W::ShrUn: return right(a, n, is_signed && op == W::Shr);
    case W::Rol: case W::Ror: {
        const unsigned k = op == W::Rol ? n : 128 - n;
        const auto x = left(a, k), y = right(a, 128 - k);
        return {x.low | y.low, x.high | y.high};
    }
    case W::Eq: return {cmp == 0, 0};
    case W::Ne: return {cmp != 0, 0};
    case W::Gt: return {cmp > 0, 0};
    case W::Ge: return {cmp >= 0, 0};
    case W::Lt: return {cmp < 0, 0};
    case W::Le: return {cmp <= 0, 0};
    case W::Min: return cmp < 0 ? a : b;
    case W::Max: return cmp > 0 ? a : b;
    case W::Clamp:
        if (order(b, c, is_signed) > 0) throw StorageError{6, "System.ArgumentException"};
        return cmp < 0 ? b : order(a, c, is_signed) > 0 ? c : a;
    case W::Abs: case W::CopySign:
        if (minus == (op == W::CopySign && top(b))) return a;
        if (order(a, sign_limit) == 0) overflow();
        return negated(a);
    case W::MinMagnitude: case W::MaxMagnitude: {
        const auto mag = order(minus ? negated(a) : a, top(b) ? negated(b) : b);
        return ((mag ? mag : cmp) < 0) == (op == W::MinMagnitude) ? a : b;
    }
    case W::Sign: return {minus ? UINT32_MAX : static_cast<uint32_t>(any(a)), 0};
    case W::Even: return {!(a.low & 1), 0};
    case W::Odd: return {a.low & 1, 0};
    case W::Negative: return {minus, 0};
    case W::Positive: return {!minus, 0};
    case W::Pow2: case W::Pop: {
        uint64_t count = 0;
        for (auto word : {a.low, a.high}) {
            while (word) { word &= word - 1; ++count; }
        }
        return {op == W::Pow2 ? !minus && count == 1 : count, 0};
    }
    case W::Leading: case W::Trailing: case W::Log2: {
        if (op == W::Log2 && minus) throw StorageError{6, "System.ArgumentOutOfRangeException"};
        uint64_t count = 0;
        if (op == W::Trailing) {
            while (count < 128 && !(a.low & 1)) { a = right(a, 1); ++count; }
        } else {
            while (count < 128 && !top(a)) { a = left(a, 1); ++count; }
        }
        return {op == W::Log2 ? (count == 128 ? 0 : 127 - count) : count, 0};
    }
    }
    throw StorageError{3, "invalid 128-bit operation"};
}

// Decode the significand before shifting. A direct float-to-integer cast
// outside the native range has undefined behaviour in C++.
WideInteger from_binary64(double input, bool is_signed, bool checked) {
    uint64_t raw;
    std::memcpy(&raw, &input, sizeof(raw));
    const auto exponent = static_cast<unsigned>((raw >> 52) & 2047);
    const uint64_t fraction = raw & ((uint64_t{1} << 52) - 1);
    const bool minus = (raw >> 63) != 0;
    if (exponent == 2047 && fraction) {
        if (checked) overflow();
        return {};
    }
    if (!is_signed && minus && (exponent || fraction)) {
        if (checked) overflow();
        return {};
    }
    if (exponent < 1023) return {};
    const auto power = exponent - 1023;
    if (power >= (is_signed ? 127u : 128u)) {
        if (checked && !(is_signed && minus && power == 127 && fraction == 0)) overflow();
        if (!is_signed) return all_bits;
        return minus ? sign_limit : signed_max;
    }
    const WideInteger significand{fraction | (uint64_t{1} << 52), 0};
    auto value = power < 52 ? right(significand, 52 - power) : left(significand, power - 52);
    return minus ? negated(value) : value;
}

// Round once to the nearest 53-bit significand. The first omitted bit
// distinguishes a half-way case, the remaining bits break the tie.
double to_binary64(WideInteger input, bool is_signed) {
    if (!any(input)) return 0;
    const bool minus = is_signed && top(input);
    if (minus) input = negated(input);
    unsigned power = 127;
    while (!top(input)) {
        input = left(input, 1);
        --power;
    }
    uint64_t fraction = (input.high >> 11) & ((uint64_t{1} << 52) - 1);
    if ((input.high & 1024u) && ((input.high & 1023u) || input.low || (fraction & 1))) ++fraction;
    // Adding the rounded fraction carries into the exponent at a power of two.
    const uint64_t raw = (uint64_t{minus} << 63) + (uint64_t{power + 1023u} << 52) + fraction;
    double value;
    std::memcpy(&value, &raw, sizeof(value));
    return value;
}

Number wide_floating(WideInteger input, bool is_signed, uint8_t dst) {
    const double value = to_binary64(input, is_signed);
    if (dst == 13) {
        uint64_t raw;
        std::memcpy(&raw, &value, sizeof(raw));
        return {Kind::F64, raw};
    }
    uint32_t raw;
    // UInt128 can exceed the largest binary32 value. Select the encoding
    // at the round-to-infinity midpoint before any narrowing conversion.
    if (value > 0x1.fffffep127) {
        raw = value >= 0x1.ffffffp127 ? 0x7f800000u : 0x7f7fffffu;
    } else {
        const float single = static_cast<float>(value);
        std::memcpy(&raw, &single, sizeof(raw));
    }
    if (dst == half) return {Kind::HalfBits, narrow_half(raw)};
    return {Kind::F32, raw};
}

uint64_t extend_integer(uint64_t bits, uint8_t tag) {
    const auto width = tag >= 10 ? 64 : tag >= 8 ? 32 : (tag == 3 || tag >= 6) ? 16 : 8;
    const auto mask = UINT64_MAX >> (64 - width);
    bits &= mask;
    return !(tag & 1) && (bits & (mask ^ (mask >> 1))) ? bits | ~mask : bits;
}

bool provider(Shape& sig) {
    return sig.take({0x12}) && sig.runtime("IFormatProvider");
}

bool decimal_span(Shape& s, bool writable, uint8_t tag) {
    return s.take({0x15, 0x11}) && s.runtime(writable ? "Span`1" : "ReadOnlySpan`1") &&
           s.take({1, tag});
}

bool text_method(const BindingRequest& request, Call& result) {
    const auto name = request.name;
    const auto token = request.token;
    const auto sig = request.shape;
    if (name == "ToString") {
        auto s = sig;
        if (s.end({0x20, 1, 0x0e, 0x0e})) {
            result = method(token, Op::Text, {Kind::String}, {{Kind::String}}, true);
            return true;
        }
        const bool spec = s.take({0x20, 2, 0x0e, 0x0e});
        auto p = sig;
        if (!spec && !p.take({0x20, 1, 0x0e})) return false;
        auto trailing = spec ? s : p;
        if (!provider(trailing) || !trailing.end()) return false;
        result = method(token, Op::Text, {Kind::String}, {}, true);
        if (spec) result.signature.parameters.push_back({Kind::String});
        result.signature.parameters.push_back({Kind::Null});
        return true;
    }
    if (name == "GetTypeCode") {
        auto s = sig;
        if (!s.take({0x20, 0, 0x11}) || !s.runtime("TypeCode") || !s.end()) return false;
        result = method(token, Op::TypeCode, integer, {}, true);
        return true;
    }
    if (name == "TryFormat") {
        for (const bool bytes : {false, true}) {
            auto s = sig;
            if (!s.take({0x20, 4, 2}) || !decimal_span(s, true, bytes ? 5 : 3) || !s.take({0x10, 8}) ||
                !decimal_span(s, false, 3) || !provider(s) || !s.end()) continue;
            result = method(token, Op::TryFormat, integer,
                            {{bytes ? Kind::ByteSpan : Kind::CharSpan}, {Kind::ByRef},
                             {Kind::ReadOnlyCharSpan}, {Kind::Null}}, true);
            return true;
        }
        return false;
    }
    const bool attempt = name == "TryParse";
    if (!attempt && name != "Parse") return false;
    for (uint8_t options = 0; options < 4; ++options) {
        const bool style = (options & 1) != 0, with_provider = (options & 2) != 0;
        const auto count = static_cast<uint8_t>(1 + style + with_provider + attempt);
        auto s = sig;
        if (!s.take({0, count}) || !(attempt ? s.take({2}) : value(s))) continue;
        for (auto kind : {Kind::String, Kind::ReadOnlyCharSpan, Kind::ReadOnlyByteSpan}) {
            if (style && !with_provider && (attempt || kind != Kind::String)) continue;
            if (!attempt && kind != Kind::String && !with_provider) continue;
            auto input = s;
            if (kind == Kind::String ? !input.take({0x0e}) :
                !decimal_span(input, false, kind == Kind::ReadOnlyCharSpan ? 3 : 5)) continue;
            if (style && (!input.take({0x11}) || !input.runtime("NumberStyles", "System.Globalization"))) continue;
            if (with_provider && !provider(input)) continue;
            if (attempt && (!input.take({0x10}) || !value(input))) continue;
            if (!input.end()) continue;
            result = method(token, attempt ? Op::TryParse : Op::Parse, attempt ? integer : owner, {{kind}});
            if (style) result.signature.parameters.push_back(integer);
            if (with_provider) result.signature.parameters.push_back({Kind::Null});
            if (attempt) result.signature.parameters.push_back({Kind::DecimalAddress});
            return true;
        }
    }
    return false;
}

[[noreturn]] void bad_format() { throw StorageError{6, "System.FormatException"}; }

bool generic_math(const BindingRequest& request, Call& result) {
    const auto tag = request.method_argument_tag;
    if (request.method_arity != 1 || tag < 3 || tag > 13) return false;
    const auto name = request.name;
    const Type number{tag < 10 ? Kind::I32 : tag < 12 ? Kind::I64 : tag == 12 ? Kind::F32 : Kind::F64};
    auto sig = request.shape;
    if (!sig.take({0x10, 1, 1})) return false;
    if (name == "ConvertToInteger" || name == "ConvertToIntegerNative") {
        if (tag >= 12 || !sig.take({0x1e, 0}) || !value(sig) || !sig.end()) return false;
        result = method(request.token, Op::SaturatingInteger, number, {owner});
        result.id += tag;
        return true;
    }
    if (name != "CreateChecked" && name != "CreateSaturating" && name != "CreateTruncating") return false;
    // Integral Create* requires the verified CoreLib conversion closure.
    if (tag < 12 || !value(sig) || !sig.end({0x1e, 0})) return false;
    const auto op = name == "CreateChecked" ? Op::FromFloat : Op::ClampFloat;
    result = method(request.token, op, owner, {number});
    return true;
}

}  // namespace

bool bind_decimal(const BindingRequest& request, Call& result) {
    if (bind_wide_operation(request, result)) return true;
    if (bind_cast(request, result)) return true;
    const bool math = request.runtime_owner("Math");
    if (!math && !request.runtime_owner("Decimal")) return false;
    if (math) {
        // Math exposes a strict subset of Decimal's static operations.
        const auto name = request.name;
        if (request.instantiated || (name != "Round" && name != "Ceiling" &&
            name != "Floor" && name != "Truncate")) return false;
    }
    if (request.instantiated) return generic_math(request, result);
    const auto token = request.token;
    const auto name = request.name;
    auto sig = request.shape;
    if (overrides(token, name, sig, result) || text_method(request, result)) return true;
    const bool ctor = name == ".ctor";
    if (ctor) {
        auto s = sig;
        if (s.take({0x20, 1, 1}) && decimal_span(s, false, 8) && s.end()) {
            result = method(token, Op::SpanCtor, {}, {{Kind::ReadOnlySpan}}, true);
            return true;
        }
    }
    if (name == "GetBits" || name == "TryGetBits") {
        const bool attempt = name == "TryGetBits";
        auto s = sig;
        if ((attempt ? s.take({0, 3, 2}) : s.take({0, 2, 8})) && value(s) && decimal_span(s, true, 8) &&
            (attempt ? s.end({0x10, 8}) : s.end())) {
            result = method(token, attempt ? Op::TrySpanBits : Op::SpanBits, integer, {owner, {Kind::Span}});
            if (attempt) result.signature.parameters.push_back({Kind::ByRef});
            return true;
        }
    }
    if (ctor || name == "op_Explicit") {
        auto s = sig;
        if ((ctor ? s.take({0x20, 1, 1}) : (s.take({0, 1}) && value(s))) && (s.end({12}) || s.end({13}))) {
            result = method(token, Op::FromFloat, ctor ? Type{} : owner, {{s.end({12}) ? Kind::F32 : Kind::F64}}, ctor);
            return true;
        }
    }
    if (ctor) {
        if (sig.end({0x20, 5, 1, 8, 8, 8, 2, 5})) {
            result = method(token, Op::Parts, {}, {integer, integer, integer, integer, integer}, true);
            return true;
        }
        if (sig.end({0x20, 1, 1, 0x1d, 8})) {
            result = method(token, Op::Array, {}, {{Kind::Array}}, true);
            return true;
        }
        if (!sig.take({0x20, 1, 1})) return false;
        Op op;
        if (sig.end({8})) op = Op::I32;
        else if (sig.end({9})) op = Op::U32;
        else if (sig.end({10})) op = Op::I64;
        else if (sig.end({11})) op = Op::U64;
        else return false;
        const Type input = (op == Op::I64 || op == Op::U64) ? Type{Kind::I64} : integer;
        result = method(token, op, {}, {input}, true);
        return true;
    }
    if (name == "GetBits" && sig.take({0, 1, 0x1d, 8}) && value(sig) && sig.end()) {
        result = method(token, Op::BitsArray, {Kind::Array}, {owner});
        return true;
    }
    if (name == "Round" && sig.take({0})) {
        for (uint8_t count = 1; count <= 3; ++count) {
            auto s = sig;
            if (!s.take({count}) || !value(s) || !value(s)) continue;
            const bool digits_arg = count > 1 && s.end({8});
            const bool mode_arg = count == 3 || (count == 2 && !digits_arg);
            if ((count == 3 || digits_arg) && !s.take({8})) return false;
            if (mode_arg && (!s.take({0x11}) || !s.runtime("MidpointRounding"))) return false;
            if (!s.end()) return false;
            result = method(token, mode_arg ? Op::RoundMode : Op::Round, owner, {owner});
            result.signature.parameters.resize(count, integer);
            return true;
        }
        return false;
    }
    if (name == "FromOACurrency" && sig.take({0, 1}) && value(sig) && sig.end({10})) {
        result = method(token, Op::FromCurrency, owner, {{Kind::I64}});
        return true;
    }
    if (name == "ToOACurrency" && sig.take({0, 1, 10}) && value(sig) && sig.end()) {
        result = method(token, Op::Currency, {Kind::I64}, {owner});
        return true;
    }
    if (name == "op_Explicit" || name.substr(0, 2) == "To") {
        static constexpr std::string_view names[] = {
            "", "ToSByte", "ToByte", "ToInt16", "ToUInt16", "ToInt32", "ToUInt32",
            "ToInt64", "ToUInt64", "ToSingle", "ToDouble"
        };
        for (uint8_t tag = 3; tag <= 13; ++tag) {
            if (name != "op_Explicit" && name != names[tag - 3]) continue;
            auto s = sig;
            if (!s.take({0, 1, tag}) || !value(s) || !s.end()) continue;
            const Type ret{tag < 10 ? Kind::I32 : tag < 12 ? Kind::I64 : tag == 12 ? Kind::F32 : Kind::F64};
            result = method(token, Op::Convert, ret, {owner});
            result.id += tag;
            return true;
        }
        return false;
    }
    struct Entry { std::string_view name; Op op; uint8_t count; uint8_t tag; };
    static constexpr Entry ops[] = {
        {"Add", Op::Add, 2, 0}, {"Subtract", Op::Subtract, 2, 0}, {"Multiply", Op::Multiply, 2, 0},
        {"Divide", Op::Divide, 2, 0}, {"Remainder", Op::Remainder, 2, 0},
        {"op_Addition", Op::Add, 2, 0}, {"op_Subtraction", Op::Subtract, 2, 0},
        {"op_Multiply", Op::Multiply, 2, 0}, {"op_Division", Op::Divide, 2, 0},
        {"op_Modulus", Op::Remainder, 2, 0}, {"op_Increment", Op::Increment, 1, 0},
        {"op_Decrement", Op::Decrement, 1, 0}, {"Ceiling", Op::Ceiling, 1, 0},
        {"Floor", Op::Floor, 1, 0}, {"Truncate", Op::Truncate, 1, 0},
        {"IsInteger", Op::IsInteger, 1, 2},
        {"IsOddInteger", Op::IsOdd, 1, 2}, {"IsEvenInteger", Op::IsEven, 1, 2},
        {"IsCanonical", Op::IsCanonical, 1, 2},
        {"op_UnaryPlus", Op::Plus, 1, 0}
    };
    for (const auto& entry : ops) {
        if (name != entry.name) continue;
        if (!sig.take({0, entry.count}) || !(entry.tag ? sig.take({entry.tag}) : value(sig)) ||
            !value(sig) || (entry.count == 2 && !value(sig)) || !sig.end()) return false;
        result = method(token, entry.op, entry.tag ? integer : owner, {owner});
        if (entry.count == 2) result.signature.parameters.push_back(owner);
        return true;
    }
    return false;
}

bool decimal_wide_operation(const Call& call) noexcept {
    return call.builtin == Builtin::Decimal && (call.id & wide_flag) != 0;
}

WideInteger wide_operation(const Call& call, const std::array<WideInteger, 3>& args) {
    return evaluate_integer(static_cast<WideOp>(call.id & 255u), args[0], args[1], args[2],
                            (call.id & signed_flag) != 0, (call.id & checked_flag) != 0);
}

bool decimal_wide_cast(const Call& call) noexcept {
    return call.builtin == Builtin::Decimal && (call.id & cast_flag) != 0;
}

Number DecimalValues::wide_cast(const Call& call, Number arg, uint64_t& high) {
    auto src = static_cast<uint8_t>(call.id >> 8);
    const auto dst = static_cast<uint8_t>(call.id);
    const bool checked = (call.id & checked_flag) != 0;
    auto low = arg.bits;
    if (dst == native_real) {
        const auto number = src == dec ? to_floating(static_cast<uint32_t>(low), sizeof(void*) == 4) :
            wide_floating({low, high}, src == i128, sizeof(void*) == 4 ? 12 : 13);
        return {Kind::NFloatBits, number.bits};
    }
    if (src == native_real) {
        if (dst == dec) return from_floating({sizeof(void*) == 4 ? Kind::F32 : Kind::F64, low});
        src = sizeof(void*) == 4 ? 12 : 13;
    }
    if ((src == i128 || src == u128) && (dst == 12 || dst == 13 || dst == half)) {
        return wide_floating({low, high}, src == i128, dst);
    }
    if ((dst == i128 || dst == u128) && (src == 12 || src == 13)) {
        double input;
        if (src == 12) {
            float single;
            const auto raw = static_cast<uint32_t>(low);
            std::memcpy(&single, &raw, sizeof(single));
            input = single;
        } else {
            std::memcpy(&input, &low, sizeof(input));
        }
        const auto value = from_binary64(input, dst == i128, checked);
        high = value.high;
        return {cast_kind(dst), value.low};
    }
    if (dst == half) {
        const auto raw = src == dec ? to_floating(static_cast<uint32_t>(low), true) : arg;
        return {Kind::HalfBits, narrow_half(static_cast<uint32_t>(raw.bits))};
    }
    if (src == half) {
        const auto raw = widen_half(static_cast<uint32_t>(low));
        if (dst == dec) return from_floating({Kind::F32, raw});
        if (dst == 12) return {Kind::F32, raw};
        float small;
        std::memcpy(&small, &raw, sizeof(small));
        const double number = small;
        uint64_t result;
        std::memcpy(&result, &number, sizeof(result));
        return {Kind::F64, result};
    }
    if (src == dec) {
        auto a = get(low);
        for (auto i = scale(a); i; --i) divide_ten(a);
        low = (uint64_t{a[1]} << 32) | a[0];
        high = a[2];
        if (negative(a)) {
            if (dst == u128) overflow();
            negate_pair(low, high);
        }
    } else if (dst == dec) {
        const bool minus = src == i128 && (high >> 63);
        if (minus) negate_pair(low, high);
        if (high > UINT32_MAX) overflow();
        return create({static_cast<uint32_t>(low), static_cast<uint32_t>(low >> 32),
                       static_cast<uint32_t>(high), minus ? sign_bit : 0u});
    } else if (src <= 11) {
        low = extend_integer(low, src);
        high = !(src & 1) && (low >> 63) ? UINT64_MAX : 0;
        if (checked && high) overflow();
    } else if (dst <= 11) {
        const auto extended = extend_integer(low, dst);
        const auto upper = !(dst & 1) && (extended >> 63) ? UINT64_MAX : 0;
        if (checked && (low != extended || high != upper || (src == u128 && upper))) overflow();
        low = dst < 10 ? static_cast<uint32_t>(extended) : extended;
    } else if (checked && (high >> 63)) overflow();
    return {cast_kind(dst), low};
}

bool decimal_parse(const Call& call) noexcept {
    const auto op = static_cast<Op>(call.id);
    return call.builtin == Builtin::Decimal && (op == Op::Parse || op == Op::TryParse);
}

bool decimal_try_format(const Call& call) noexcept {
    return call.builtin == Builtin::Decimal && static_cast<Op>(call.id) == Op::TryFormat;
}

bool decimal_span_constructor(const Call& call) noexcept {
    return call.builtin == Builtin::Decimal && static_cast<Op>(call.id) == Op::SpanCtor;
}

bool decimal_bits_output(const Call& call) noexcept {
    const auto op = static_cast<Op>(call.id);
    return call.builtin == Builtin::Decimal && (op == Op::SpanBits || op == Op::TrySpanBits);
}

bool decimal_constructor(const Call& call) noexcept {
    return call.builtin == Builtin::Decimal && call.signature.instance && call.signature.result.kind == Kind::Void;
}

bool bind_constrained_decimal(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& t = module.tables;
    const auto rid = token & 0xffffffu;
    if ((token >> 24) != 10 || !rid || rid > t.count(10) || (constraint >> 24) != 1 ||
        !runtime_type(module, constraint & 0xffffffu, "Decimal")) return false;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    const auto name = t.string(t.get(10, rid, 1));
    Shape sig(module, t.blob(t.get(10, rid, 2)));
    // constrained. Decimal / callvirt Object.Equals is a distinct dispatch
    // contract. A direct Decimal MemberRef must use its original method body.
    if (name == "Equals" && sig.end({0x20, 1, 2, 0x1c})) {
        result = method(token, Op::ConstrainedEquals, integer, {{Kind::Object}}, true);
        return true;
    }
    return overrides(token, name, sig, result);
}

bool bind_decimal_field(const Module& module, uint32_t token, Call& result) {
    const auto& t = module.tables;
    const auto rid = token & 0xffffffu;
    if ((token >> 24) != 10 || !rid || rid > t.count(10)) return false;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "Decimal")) return false;
    Shape sig(module, t.blob(t.get(10, rid, 2)));
    if (!sig.take({6}) || !value(sig) || !sig.end()) return false;
    const auto name = t.string(t.get(10, rid, 1));
    Op op;
    if (name == "Zero") op = Op::Zero;
    else if (name == "One") op = Op::One;
    else if (name == "MinusOne") op = Op::MinusOne;
    else if (name == "MaxValue") op = Op::MaxValue;
    else if (name == "MinValue") op = Op::MinValue;
    else return false;
    result = {{owner, {}, false}, {}, token, Builtin::DecimalField, static_cast<uint32_t>(op)};
    return true;
}

DecimalValues::Bits DecimalValues::get(uint64_t id) const {
    if (!id) return {};
    if (id > entries_.size()) invalid();
    return entries_[static_cast<size_t>(id - 1)];
}

Number DecimalValues::create(Bits bits) {
    if (bits == Bits{}) return {Kind::Decimal, 0};
    if (entries_.size() >= 65536) throw StorageError{7, "Decimal value limit"};
    entries_.push_back(bits);
    return {Kind::Decimal, entries_.size()};
}

Number DecimalValues::sum_pair(uint32_t left, uint32_t right) {
    return create(arithmetic(Op::Add, get(left), get(right)));
}

int DecimalValues::compare_pair(uint32_t left, uint32_t right) const {
    return compare(get(left), get(right));
}

Number DecimalValues::mean(uint32_t total, uint32_t count) {
    return create(arithmetic(Op::Divide, get(total), {count, 0, 0, 0}));
}

Number DecimalValues::from_bits(Bits bits) {
    if ((bits[3] & 0x7f00ffffu) || scale(bits) > 28) throw StorageError{6, "System.ArgumentException"};
    return create(bits);
}

std::u16string DecimalValues::format(uint32_t id) const {
    const auto bits = get(id);
    auto text = digits(bits);
    const auto places = scale(bits);
    if (places) {
        if (text.size() <= places) text.insert(0, places + 1 - text.size(), u'0');
        text.insert(text.size() - places, 1, u'.');
    }
    if (negative(bits)) text.insert(0, 1, u'-');
    return text;
}

std::u16string DecimalValues::format(uint32_t id, std::u16string_view spec) const {
    spec = spec.substr(0, spec.find(char16_t{}));
    if (spec.empty() || spec == u"G" || spec == u"g") return format(id);
    // One numeric section with required/optional digits, grouping and
    // an optional trailing percent. Delegate rounding to the same fixed
    // precision formatter used for the standard formats below.
    if (spec.front() == u'#' || spec.front() == u'0') {
        const bool percent = spec.back() == u'%';
        if (percent) spec.remove_suffix(1);
        const auto point = spec.find(u'.');
        const auto whole = spec.substr(0, point);
        const auto fraction = point == spec.npos ? std::u16string_view{} : spec.substr(point + 1);
        if (whole.find_first_not_of(u"0#,") != spec.npos || whole.back() == u',' ||
            fraction.find_first_not_of(u"0#") != spec.npos || fraction.size() > 65536) {
            throw StorageError{5, "unsupported Decimal custom format"};
        }
        const auto first_zero = whole.find(u'0');
        const auto width = first_zero == spec.npos ? size_t{} :
            static_cast<size_t>(std::count_if(whole.begin() + first_zero, whole.end(),
                                              [](char16_t c) { return c != u','; }));
        const auto required = fraction.find_last_of(u'0') + 1;
        const auto places = std::to_string(fraction.size());
        std::u16string standard(1, percent ? u'P' : u'F');
        standard.append(places.begin(), places.end());
        auto fixed = format(id, standard);
        if (percent) fixed.resize(fixed.size() - 2);
        const bool minus = fixed.front() == u'-';
        const auto first = static_cast<size_t>(minus);
        const auto dot = fixed.find(u'.');
        auto units = fixed.substr(first, dot - first);
        units.erase(std::remove(units.begin(), units.end(), u','), units.end());
        if (units == u"0" && !width) units.clear();
        if (units.size() < width) units.insert(0, width - units.size(), u'0');
        auto decimals = dot == fixed.npos ? std::u16string{} : fixed.substr(dot + 1);
        while (decimals.size() > required && decimals.back() == u'0') decimals.pop_back();
        std::u16string output;
        if (minus) output += u'-';
        const bool grouped = whole.find(u',') != spec.npos;
        for (size_t i = 0; i < units.size(); ++i) {
            if (grouped && i && (units.size() - i) % 3 == 0) output += u',';
            output += units[i];
        }
        if (!decimals.empty()) {
            output += u'.';
            output += decimals;
        }
        if (percent) output += u'%';
        return output;
    }
    const auto symbol = spec.front();
    const bool lower = symbol >= u'a' && symbol <= u'z';
    const auto kind = lower ? symbol - 32 : symbol;
    const bool general = kind == u'G', scientific = kind == u'E';
    if (!general && !scientific && kind != u'F' && kind != u'N' && kind != u'C' && kind != u'P') bad_format();
    int precision = 0;
    for (const auto ch : spec.substr(1)) {
        if (ch < u'0' || ch > u'9' || precision > 99999999) bad_format();
        precision = precision * 10 + (ch - u'0');
    }
    if (spec.size() == 1) precision = scientific ? 6 : 2;
    if (general && !precision) precision = 29;
    if (!general && precision > 65536) throw StorageError{7, "Decimal format precision limit"};
    const auto a = get(id);
    auto text = digits(a);
    int point = static_cast<int>(text.size()) - static_cast<int>(scale(a)) + (kind == u'P' ? 2 : 0);
    const auto keep = general ? precision : scientific ? precision + 1 : point + precision;
    // Decimal formatting rounds discarded midpoints away from zero.
    if (keep < static_cast<int>(text.size())) {
        const bool up = keep >= 0 && text[keep] >= u'5';
        text.resize(static_cast<size_t>(std::max(0, keep)));
        if (up) {
            while (!text.empty() && text.back() == u'9') text.pop_back();
            if (text.empty()) {
                text = u"1";
                ++point;
            } else ++text.back();
        }
    }
    while (!text.empty() && text.back() == u'0') text.pop_back();
    const bool minus = negative(a) && !text.empty();
    if (text.empty()) point = 1;
    const bool exponent = scientific || (general && (point > precision || point < -3));
    const auto exp = point - 1;
    if (exponent) point = 1;
    const int decimals = general ? std::max(0, static_cast<int>(text.size()) - point) : precision;
    const auto at = [&](int i) {
        return i >= 0 && static_cast<size_t>(i) < text.size() ? text[i] : u'0';
    };
    std::u16string result;
    if (minus) result += kind == u'C' ? u'(' : u'-';
    if (kind == u'C') result += static_cast<char16_t>(0xa4);
    const bool group = kind == u'P' || kind == u'N' || kind == u'C';
    if (point <= 0) result += u'0';
    for (int i = 0; i < point; ++i) {
        if (group && i && (point - i) % 3 == 0) result += u',';
        result += at(i);
    }
    if (decimals) result += u'.';
    for (int i = 0; i < decimals; ++i) result += at(point + i);
    if (exponent) {
        result += lower ? u'e' : u'E';
        result += exp < 0 ? u'-' : u'+';
        if (scientific) result += u'0';
        const auto magnitude = exp < 0 ? -exp : exp;
        result += static_cast<char16_t>(u'0' + magnitude / 10);
        result += static_cast<char16_t>(u'0' + magnitude % 10);
    }
    if (kind == u'C' && minus) result += u')';
    if (kind == u'P') result += u" %";
    return result;
}

Number DecimalValues::parse(std::u16string_view text, uint32_t style) {
    // The invariant number and currency separators are identical. Hex and
    // binary styles are not legal for Decimal, including in TryParse.
    if (style & ~511u) throw StorageError{6, "System.ArgumentException"};
    while (!text.empty() && text.back() == 0) text.remove_suffix(1);
    size_t pos = 0;
    const auto ch = [&]() { return pos < text.size() ? text[pos] : char16_t{}; };
    const auto space = [&]() { return ch() == u' ' || (ch() >= 9 && ch() <= 13); };
    const auto digit = [&]() { return ch() >= u'0' && ch() <= u'9'; };
    const auto sign = [&]() { return ch() == u'+' || ch() == u'-'; };
    bool signed_value = false, parens = false, currency = false;
    uint32_t minus = 0;
    for (;;) {
        if ((style & 1) && (!signed_value || currency) && space()) ++pos;
        else if ((style & 4) && !signed_value && sign()) {
            signed_value = true;
            if (text[pos++] == u'-') minus = sign_bit;
        } else if ((style & 16) && !signed_value && ch() == u'(') {
            signed_value = parens = true;
            minus = sign_bit;
            ++pos;
        } else if ((style & 256) && !currency && ch() == 0xa4) {
            currency = true;
            ++pos;
        } else break;
    }
    // Keep 29 significant digits plus a guard digit. Further nonzero
    // digits set sticky, so midpoint rounding needs no unbounded buffer.
    Wide a{};
    bool seen = false, point = false, sticky = false;
    int64_t places = 0;
    uint32_t kept = 0;
    for (;;) {
        if (digit()) {
            seen = true;
            const auto d = static_cast<uint32_t>(ch() - u'0');
            if (point) ++places;
            if (d || kept) {
                if (kept < 30) {
                    shift(a, 10, d);
                    ++kept;
                } else {
                    --places;
                    sticky = sticky || d != 0;
                }
            }
        } else if ((style & 32) && !point && ch() == u'.') point = true;
        else if (!((style & 64) && seen && !point && ch() == u',')) break;
        ++pos;
    }
    if (!seen) bad_format();
    if ((style & 128) && (ch() == u'E' || ch() == u'e')) {
        ++pos;
        const bool neg = ch() == u'-';
        if (sign()) ++pos;
        if (!digit()) bad_format();
        int64_t exponent = 0;
        while (digit()) {
            if (exponent < 1000000000) exponent = exponent * 10 + (ch() - u'0');
            ++pos;
        }
        places += neg ? exponent : -exponent;
    }
    for (;;) {
        if ((style & 2) && space()) ++pos;
        else if ((style & 8) && !signed_value && sign()) {
            signed_value = true;
            if (text[pos++] == u'-') minus = sign_bit;
        } else if (parens && ch() == u')') {
            parens = false;
            ++pos;
        } else if ((style & 256) && !currency && ch() == 0xa4) {
            currency = true;
            ++pos;
        } else break;
    }
    if (parens || pos != text.size()) bad_format();
    if (!kept || places > 58) {
        const auto retained = static_cast<uint32_t>(std::clamp<int64_t>(places, 0, 28));
        return create({0, 0, 0, minus | retained * scale_unit});
    }
    if (places < -28) overflow();
    while (places < 0) {
        shift(a, 10);
        ++places;
    }
    return create(reduce(a, minus, static_cast<uint32_t>(places), 28, 0, sticky));
}

Number DecimalValues::from_parts(uint32_t lo, uint32_t mid, uint32_t hi, bool minus, uint8_t places) {
    if (places > 28) throw StorageError{6, "System.ArgumentOutOfRangeException"};
    return create({lo, mid, hi, (minus ? sign_bit : 0u) | (static_cast<uint32_t>(places) << 16)});
}

Number DecimalValues::from_floating(Number value) {
    const bool single = value.kind == Kind::F32;
    if (!single && value.kind != Kind::F64) invalid();
    double x;
    int exponent;
    if (single) {
        const auto raw = static_cast<uint32_t>(value.bits);
        float small;
        std::memcpy(&small, &raw, sizeof(raw));
        x = small;
        exponent = static_cast<int>((raw >> 23) & 255u) - 126;
    } else {
        std::memcpy(&x, &value.bits, sizeof(x));
        exponent = static_cast<int>((value.bits >> 52) & 2047u) - 1022;
    }
    if (exponent < -94) return create({});
    if (exponent > 96) overflow();
    const auto sign = x < 0 ? sign_bit : 0u;
    if (sign) x = -x;

    // Decimal conversion uses seven significant digits for Single and
    // fifteen for Double. Estimate floor(log10(2^exponent)) using 19728/65536,
    // then adjust for the leading digit before rounding to nearest even.
    const auto precision = single ? 6 : 14;
    auto places = precision - ((exponent * 19728) >> 16);
    if (places >= 0) {
        places = std::min(places, 28);
        x *= decimal_powers[places];
    } else if (places == -1 && x < decimal_powers[precision + 1]) {
        places = 0;
    } else {
        x /= decimal_powers[-places];
    }
    if (x < decimal_powers[precision] && places < 28) {
        x *= 10;
        ++places;
    }
    auto mantissa = static_cast<uint64_t>(x);
    const auto fraction = x - static_cast<double>(mantissa);
    if (fraction > 0.5 || (fraction == 0.5 && (mantissa & 1))) ++mantissa;
    if (!mantissa) return create({});
    for (int i = 0; i < precision && places > 0 && mantissa % 10 == 0; ++i) {
        mantissa /= 10;
        --places;
    }
    Wide a{static_cast<uint32_t>(mantissa), static_cast<uint32_t>(mantissa >> 32)};
    while (places < 0) {
        shift(a, 10);
        ++places;
    }
    return create(reduce(a, sign, static_cast<uint32_t>(places)));
}

Number DecimalValues::to_floating(uint32_t id, bool as_single) const {
    const auto a = get(id);
    const auto low = (uint64_t{a[1]} << 32) | a[0];
    auto number = (static_cast<double>(low) + static_cast<double>(a[2]) * 18446744073709551616.0) /
                  decimal_powers[scale(a)];
    if (a[3] & sign_bit) number = -number;
    if (as_single) {
        const auto single = static_cast<float>(number);
        uint32_t raw = 0;
        std::memcpy(&raw, &single, sizeof(raw));
        return {Kind::F32, raw};
    }
    uint64_t raw = 0;
    std::memcpy(&raw, &number, sizeof(raw));
    return {Kind::F64, raw};
}

Number DecimalValues::to_integer(uint32_t id, uint8_t tag) const {
    if (tag < 4 || tag > 11) invalid();
    const auto a = get(id);
    return integral(reduce(coefficient(a), a[3] & sign_bit, scale(a), 0), tag);
}

Number DecimalValues::constant(const Call& field) {
    switch (static_cast<Op>(field.id)) {
    case Op::Zero: return create({});
    case Op::One: return create({1, 0, 0, 0});
    case Op::MinusOne: return create({1, 0, 0, sign_bit});
    case Op::MaxValue: return create({UINT32_MAX, UINT32_MAX, UINT32_MAX, 0});
    case Op::MinValue: return create({UINT32_MAX, UINT32_MAX, UINT32_MAX, sign_bit});
    default: invalid();
    }
}

Number DecimalValues::invoke(const Call& call, uint32_t receiver, const std::vector<Number>& args,
                             Storage& storage, StringPool& strings) {
    const auto op = static_cast<Op>(call.id);
    const auto word = [&](size_t i) { return static_cast<uint32_t>(args.at(i).bits); };
    switch (op) {
    case Op::I32: case Op::U32: {
        const auto raw = word(0);
        const auto sign = op == Op::I32 ? raw & sign_bit : 0u;
        return create({sign ? 0u - raw : raw, 0, 0, sign});
    }
    case Op::I64: case Op::U64: {
        const auto raw = args.at(0).bits;
        const auto sign = op == Op::I64 ? static_cast<uint32_t>(raw >> 32) & sign_bit : 0u;
        const auto magnitude = sign ? 0u - raw : raw;
        return create({static_cast<uint32_t>(magnitude), static_cast<uint32_t>(magnitude >> 32), 0, sign});
    }
    case Op::Parts:
        return from_parts(word(0), word(1), word(2), word(3) != 0, static_cast<uint8_t>(word(4)));
    case Op::Array: {
        const auto array = word(0);
        if (!array) throw StorageError{6, "System.ArgumentNullException"};
        if (storage.length(array) != 4) throw StorageError{6, "System.ArgumentException"};
        Bits a{};
        for (int i = 0; i != 4; ++i) a[i] = static_cast<uint32_t>(storage.element(array, i));
        return from_bits(a);
    }
    case Op::TypeCode: return {Kind::I32, 15};
    case Op::Text: {
        const auto spec = !args.empty() && args[0].bits && args[0].kind == Kind::String
            ? std::u16string_view(strings.text(word(0))) : std::u16string_view{};
        return {Kind::String, strings.create(format(receiver, spec))};
    }
    case Op::Hash: return {Kind::I32, hash(get(receiver))};
    case Op::BitsArray: {
        const auto a = get(word(0));
        const auto array = storage.array(4);
        for (int i = 0; i != 4; ++i) storage.set_element(array, i, interp::signed_bits(a[i]));
        return {Kind::Array, array};
    }
    case Op::Plus:
        get(word(0));
        return args[0];
    default: break;
    }
    if (call.id >= static_cast<uint32_t>(Op::SaturatingInteger)) {
        return integral(get(word(0)), static_cast<uint8_t>(call.id), true);
    }
    if (call.id >= static_cast<uint32_t>(Op::Convert)) {
        const auto tag = static_cast<uint8_t>(call.id);
        if (tag < 12) return integral(get(word(0)), tag);
        return to_floating(word(0), tag == 12);
    }
    switch (op) {
    case Op::FromFloat: return from_floating(args.at(0));
    case Op::ClampFloat: {
        const auto input = args.at(0);
        const auto raw = input.bits;
        const bool single = input.kind == Kind::F32;
        const auto fraction = single ? 23u : 52u;
        const auto exp = (raw >> fraction) & (single ? 255u : 2047u);
        if (exp == (single ? 255u : 2047u) && (raw & ((uint64_t{1} << fraction) - 1))) {
            return create({0, 0, 0, scale_unit});
        }
        if (exp >= (single ? 223u : 1119u)) {
            const auto sign = static_cast<uint32_t>(raw >> (single ? 0 : 32)) & sign_bit;
            return create({UINT32_MAX, UINT32_MAX, UINT32_MAX, sign});
        }
        return from_floating(input);
    }
    case Op::ConstrainedEquals: {
        const auto obj = args.at(0);
        return {Kind::I32, obj.kind == Kind::BoxedDecimal && obj.bits &&
                          compare(get(receiver), get(obj.bits - 1)) == 0};
    }
    case Op::FromCurrency: {
        const auto raw = args[0].bits;
        const auto sign = static_cast<uint32_t>(raw >> 32) & sign_bit;
        const auto magnitude = sign ? 0u - raw : raw;
        const Bits a{static_cast<uint32_t>(magnitude), static_cast<uint32_t>(magnitude >> 32), 0,
                     sign | (4u * scale_unit)};
        return create(magnitude ? trim(a) : a);
    }
    case Op::Currency: return integral(get(word(0)), 0);
    case Op::Round: case Op::RoundMode: case Op::Ceiling: case Op::Floor: case Op::Truncate: {
        const auto a = get(word(0));
        const auto places = args.size() == 3 || (args.size() == 2 && op == Op::Round) ? word(1) : 0u;
        const auto mode = op == Op::RoundMode ? word(args.size() - 1) : op == Op::Truncate ? 2u :
                          op == Op::Floor ? 3u : op == Op::Ceiling ? 4u : 0u;
        if (places > 28) throw StorageError{6, "System.ArgumentOutOfRangeException"};
        if (mode > 4) throw StorageError{6, "System.ArgumentException"};
        return create(reduce(coefficient(a), a[3] & sign_bit, scale(a), places, mode));
    }
    case Op::Increment: case Op::Decrement:
        return create(arithmetic(op == Op::Increment ? Op::Add : Op::Subtract, get(word(0)), {1, 0, 0, 0}));
    case Op::Add: case Op::Subtract: case Op::Divide: case Op::Multiply: case Op::Remainder:
        return create(arithmetic(op, get(word(0)), get(word(1))));
    case Op::IsInteger:
    case Op::IsEven: case Op::IsOdd: case Op::IsCanonical: {
        auto a = get(word(0));
        if (op == Op::IsCanonical) return {Kind::I32, scale(a) == 0 || divide_ten(a) != 0};
        for (auto i = scale(a); i; --i) {
            if (divide_ten(a)) return {Kind::I32, 0};
        }
        return {Kind::I32, op == Op::IsInteger || ((a[0] & 1u) != 0) == (op == Op::IsOdd)};
    }
    default: invalid();
    }
}

Number basic_runtime::decimal_operation(basic_runtime::Op op, DecimalValues& decimals,
                                        const std::vector<Number>& args) {
    const auto first = decimals.get(args.at(0).bits);
    if (op == basic_runtime::Op::NextDecimal) {
        const auto cmp = compare(first, decimals.get(args.at(1).bits));
        const auto sign = compare(decimals.get(args.at(2).bits), {});
        return {Kind::I32, sign >= 0 ? cmp <= 0 : cmp >= 0};
    }
    const auto mode = op == basic_runtime::Op::Fix ? 2u : 3u;
    return decimals.from_bits(reduce(coefficient(first), first[3] & sign_bit, scale(first), 0, mode));
}

}  // namespace novaclr::vm::typed
