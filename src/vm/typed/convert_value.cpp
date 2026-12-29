#include "vm/typed/convert_value.h"
#include "vm/typed/component_convert.h"
#include "vm/typed/design_services.h"
#include "vm/typed/masked_text.h"
#include "vm/typed/char_bind.h"
#include "interp/arithmetic.h"
#include "vm/typed/time_value.h"
#include "vm/typed/date_value.h"
#include "vm/typed/guid_value.h"
#include "vm/typed/xml_value.h"
#include "vm/typed/builder.h"
#include "vm/typed/decimal_value.h"
#include "vm/typed/nfloat.h"
#include "vm/typed/half_bits.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <limits>
#if defined(__EMSCRIPTEN__)
#include <cerrno>
#include <cstdlib>
#endif

namespace novaclr::vm::typed {
namespace {

// Primitive table indices match the CLI element tags. Keep signedness and
// declared width even when several overloads share one evaluation stack type.
constexpr std::string_view names[] = {
    "", "", "ToBoolean", "ToChar", "ToSByte", "ToByte", "ToInt16", "ToUInt16",
    "ToInt32", "ToUInt32", "ToInt64", "ToUInt64", "ToSingle", "ToDouble", "ToString", "ToDecimal"
};
constexpr uint8_t boolean = 2, character = 3, integer = 8, text = 14, object = 28;
constexpr uint8_t decimal = 15, type_code = 16, system_type = 17;
constexpr Kind boxes[] = {Kind::Boolean, Kind::Character, Kind::I8, Kind::U8,
                          Kind::I16, Kind::U16, Kind::I32, Kind::U32};
constexpr uint8_t array = 32, char_array = 33, byte_view = 34, char_view = 35;
constexpr uint8_t byte_dest = 36, char_dest = 37, output = 38, options = 39, status = 40;
constexpr uint32_t radix = 0x10000;
enum Op : uint32_t { Base64 = 0x20000, Unbase64, Hex, HexLower, Unhex, TypeCode, IsDBNull, Change, ChangeType };

Type projected(uint8_t tag) {
    switch (tag) {
    case 10: case 11: return {Kind::I64};
    case 12: return {Kind::F32};
    case 13: return {Kind::F64};
    case text: return {Kind::String};
    case decimal: return {Kind::Decimal};
    case system_type: return {Kind::RuntimeType};
    case object: return {Kind::Object};
    case array: return {Kind::ByteArray};
    case char_array: return {Kind::CharArray};
    case byte_view: return {Kind::ReadOnlyByteSpan};
    case char_view: return {Kind::ReadOnlyCharSpan};
    case byte_dest: return {Kind::ByteSpan};
    case char_dest: return {Kind::CharSpan};
    case output: return {Kind::ByRef};
    default: return {Kind::I32};
    }
}

bool match(Shape& shape, uint8_t tag) {
    if (tag == decimal) return shape.take({0x11}) && shape.runtime("Decimal");
    if (tag == type_code) return shape.take({0x11}) && shape.runtime("TypeCode");
    if (tag == system_type) return shape.take({0x12}) && shape.runtime("Type");
    if (tag == array) return shape.take({0x1d, 5});
    if (tag == char_array) return shape.take({0x1d, 3});
    if (tag == output) return shape.take({0x10, 8});
    if (tag == options) return shape.take({0x11}) && shape.runtime("Base64FormattingOptions");
    if (tag == status) return shape.take({0x11}) && shape.runtime("OperationStatus", "System.Buffers");
    if (tag >= byte_view && tag <= char_dest) {
        const uint8_t element = tag == byte_view || tag == byte_dest ? 5 : 3;
        return shape.take({0x15, 0x11}) && shape.runtime(tag < byte_dest ? "ReadOnlySpan`1" : "Span`1") &&
               shape.take({1, element});
    }
    return shape.take({tag});
}

struct Codec {
    std::string_view name;
    Op op;
    uint8_t result;
    std::initializer_list<uint8_t> args;
};
const Codec codecs[] = {
    {"ToBase64String", Base64, text, {array}},
    {"ToBase64String", Base64, text, {array, options}},
    {"ToBase64String", Base64, text, {array, integer, integer}},
    {"ToBase64String", Base64, text, {array, integer, integer, options}},
    {"ToBase64String", Base64, text, {byte_view, options}},
    {"ToBase64CharArray", Base64, integer, {array, integer, integer, char_array, integer}},
    {"ToBase64CharArray", Base64, integer, {array, integer, integer, char_array, integer, options}},
    {"TryToBase64Chars", Base64, boolean, {byte_view, char_dest, output, options}},
    {"FromBase64String", Unbase64, array, {text}},
    {"FromBase64CharArray", Unbase64, array, {char_array, integer, integer}},
    {"TryFromBase64String", Unbase64, boolean, {text, byte_dest, output}},
    {"TryFromBase64Chars", Unbase64, boolean, {char_view, byte_dest, output}},
    {"ToHexString", Hex, text, {array}},
    {"ToHexString", Hex, text, {array, integer, integer}},
    {"ToHexString", Hex, text, {byte_view}},
    {"ToHexStringLower", HexLower, text, {array}},
    {"ToHexStringLower", HexLower, text, {array, integer, integer}},
    {"ToHexStringLower", HexLower, text, {byte_view}},
    {"TryToHexString", Hex, boolean, {byte_view, byte_dest, output}},
    {"TryToHexString", Hex, boolean, {byte_view, char_dest, output}},
    {"TryToHexStringLower", HexLower, boolean, {byte_view, byte_dest, output}},
    {"TryToHexStringLower", HexLower, boolean, {byte_view, char_dest, output}},
    {"FromHexString", Unhex, array, {text}},
    {"FromHexString", Unhex, array, {char_view}},
    {"FromHexString", Unhex, array, {byte_view}},
    {"FromHexString", Unhex, status, {text, byte_dest, output, output}},
    {"FromHexString", Unhex, status, {char_view, byte_dest, output, output}},
    {"FromHexString", Unhex, status, {byte_view, byte_dest, output, output}}
};

[[noreturn]] void overflow() { throw StorageError{6, "System.OverflowException"}; }
[[noreturn]] void invalid() { throw StorageError{6, "System.FormatException"}; }
[[noreturn]] void cast_error() { throw StorageError{6, "System.InvalidCastException"}; }
[[noreturn]] void missing() { throw StorageError{6, "System.ArgumentNullException"}; }
[[noreturn]] void range() { throw StorageError{6, "System.ArgumentOutOfRangeException"}; }
[[noreturn]] void argument() { throw StorageError{6, "System.ArgumentException"}; }

unsigned width(uint8_t tag) { return tag == character ? 16u : 8u << ((tag - 4) / 2); }
bool is_signed(uint8_t tag) { return tag >= 4 && tag <= 10 && !(tag & 1u); }
uint64_t mask(uint8_t tag) { return UINT64_MAX >> (64 - width(tag)); }

struct Magnitude {
    uint64_t value;
    bool negative;
};

Magnitude magnitude(uint8_t tag, uint64_t bits) {
    if (tag == boolean) return {bits != 0, false};
    const auto limit = mask(tag);
    const auto word = bits & limit;
    if (is_signed(tag) && word > limit / 2) return {limit - word + 1, true};
    return {word, false};
}

uint64_t checked(uint8_t tag, Magnitude input) {
    if (tag == boolean) return input.value != 0;
    const auto limit = mask(tag);
    if (!input.negative || !input.value) {
        if (input.value > (is_signed(tag) ? limit / 2 : limit)) overflow();
        return input.value;
    }
    if (!is_signed(tag) || input.value > limit / 2 + 1) overflow();
    return 0u - input.value;
}

uint32_t digit(char16_t c) {
    if (c >= u'0' && c <= u'9') return c - u'0';
    if (c >= u'A' && c <= u'F') return c - u'A' + 10;
    if (c >= u'a' && c <= u'f') return c - u'a' + 10;
    return 255;
}

bool space(char16_t c) { return c == u' ' || (c >= 9 && c <= 13); }
bool bool_space(char16_t c) {
    return !c || space(c) || c == 0x85 || c == 0xa0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200a) ||
           c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f || c == 0x3000;
}

uint64_t parse(std::u16string_view s, uint8_t tag, uint32_t base, bool explicit_base) {
    if (tag == character) {
        if (s.size() != 1) invalid();
        return s[0];
    }
    if (tag == boolean) {
        while (!s.empty() && bool_space(s.front())) s.remove_prefix(1);
        while (!s.empty() && bool_space(s.back())) s.remove_suffix(1);
        if (s.size() != 4 && s.size() != 5) invalid();
        const auto expected = s.size() == 4 ? u"true" : u"false";
        for (size_t i = 0; i < s.size(); ++i) if ((s[i] | 32) != expected[i]) invalid();
        return s.size() == 4;
    }
    if (explicit_base && s.empty()) range();
    if (!explicit_base) {
        while (!s.empty() && space(s.front())) s.remove_prefix(1);
        while (!s.empty() && !s.back()) s.remove_suffix(1);
        while (!s.empty() && space(s.back())) s.remove_suffix(1);
    }
    const bool minus = !s.empty() && s.front() == u'-';
    if (minus && base != 10) argument();
    if (minus && explicit_base && !is_signed(tag)) overflow();
    if (minus || (!s.empty() && s.front() == u'+')) s.remove_prefix(1);
    if (base == 16 && s.size() >= 2 && s[0] == u'0' && (s[1] == u'x' || s[1] == u'X')) s.remove_prefix(2);
    if (s.empty()) invalid();
    uint64_t value = 0;
    bool too_big = false;
    const uint64_t limit = explicit_base && tag < 10 ? UINT32_MAX : UINT64_MAX;
    for (const auto unit : s) {
        const auto d = digit(unit);
        if (d >= base) invalid();
        if (value > (limit - d) / base) too_big = true;
        if (too_big && explicit_base) overflow();
        value = value * base + d;
    }
    if (too_big) overflow();
    if (base == 10) return checked(tag, {value, minus});
    if (value > mask(tag)) overflow();
    return checked(tag, magnitude(tag, value));
}

}  // namespace


bool bind_convert_value(const BindingRequest& request, Call& result) {
    if (bind_xml_value(request, result)) return true;
    if (request.instantiated || request.method_arity || !request.runtime_owner("Convert")) return false;
    if (request.name == "GetTypeCode" || request.name == "IsDBNull") {
        const bool code = request.name == "GetTypeCode";
        auto shape = request.shape;
        if (!shape.take({0, 1}) || !match(shape, code ? type_code : boolean) || !shape.end({object})) return false;
        result = {{{Kind::I32}, {{Kind::Object}}, false}, {}, request.token, Builtin::ConvertValue,
                  code ? TypeCode : IsDBNull};
        return true;
    }
    if (request.name == "ChangeType") {
        for (uint8_t count : {uint8_t{2}, uint8_t{3}}) {
            for (auto tag : {type_code, system_type}) {
                auto shape = request.shape;
                if (!shape.take({0, count, object, object}) || !match(shape, tag)) continue;
                Signature sig{{Kind::Object}, {{Kind::Object}, projected(tag)}, false};
                if (count == 3) {
                    if (!shape.take({0x12}) || !shape.runtime("IFormatProvider")) continue;
                    sig.parameters.push_back({Kind::InvariantCulture});
                }
                if (!shape.end()) continue;
                result = {std::move(sig), {}, request.token, Builtin::ConvertValue,
                          tag == type_code ? Change : ChangeType};
                return true;
            }
        }
        return false;
    }
    for (const auto& codec : codecs) {
        if (request.name != codec.name) continue;
        auto shape = request.shape;
        if (!shape.take({0, static_cast<uint8_t>(codec.args.size())}) || !match(shape, codec.result)) continue;
        Signature sig{projected(codec.result), {}, false};
        for (const auto tag : codec.args) {
            if (!match(shape, tag)) break;
            sig.parameters.push_back(projected(tag));
        }
        if (sig.parameters.size() != codec.args.size() || !shape.end()) continue;
        result = {std::move(sig), {}, request.token, Builtin::ConvertValue, codec.op};
        return true;
    }
    for (uint8_t to = 2; to <= decimal; ++to) {
        if (request.name != names[to]) continue;
        for (uint8_t from = 2; from <= decimal + 1; ++from) {
            const uint8_t src = from > decimal ? object : from;
            auto shape = request.shape;
            const uint32_t id = (uint32_t{to} << 8) | src;
            // Boolean through Double (including Char) use the resolved CoreLib
            // methods, including the checked and IConvertible exception paths.
            if (src <= 13 && to <= 13) continue;
            if (shape.take({0, 1}) && match(shape, to) && match(shape, src) && shape.end()) {
                result = {{projected(to), {projected(src)}, false}, {}, request.token, Builtin::ConvertValue, id};
                return true;
            }
            auto two = request.shape;
            if (!two.take({0, 2}) || !match(two, to) || !match(two, src)) continue;
            if (((src == text && to >= 4 && to <= 11) ||
                 (to == text && (src == 5 || src == 6 || src == 8 || src == 10))) && two.end({8})) {
                result = {{projected(to), {projected(src), {Kind::I32}}, false}, {}, request.token,
                          Builtin::ConvertValue, id | radix};
                return true;
            }
            if ((src == text || src == object || to == text) &&
                two.take({0x12}) && two.runtime("IFormatProvider") && two.end()) {
                result = {{projected(to), {projected(src), {Kind::InvariantCulture}}, false}, {}, request.token,
                          Builtin::ConvertValue, id};
                return true;
            }
        }
    }
    return false;
}

namespace {

template<class T>
uint64_t raw(T x) {
    uint64_t bits = 0;
    std::memcpy(&bits, &x, sizeof x);
    return bits;
}

bool symbol(std::u16string_view s, std::u16string_view expected) {
    if (s.size() != expected.size()) return false;
    for (size_t i = 0; i < s.size(); ++i) if ((s[i] | 32) != expected[i]) return false;
    return true;
}

bool number_affixes(std::u16string_view& input, uint32_t style) {
    if (style & 1) while (!input.empty() && space(input.front())) input.remove_prefix(1);
    while (!input.empty() && !input.back()) input.remove_suffix(1);
    if (style & 2) while (!input.empty() && space(input.back())) input.remove_suffix(1);
    bool currency = false, signed_value = false, negative = false, parentheses = false;
    while (!input.empty()) {
        const auto c = input.front();
        if ((style & 1) && space(c) && (!signed_value || currency)) {
            // Invariant numbers may separate the currency symbol from the
            // digits, but a leading sign alone must touch its operand.
        } else if ((style & 4) && !signed_value && (c == u'-' || c == u'+')) {
            signed_value = true;
            negative = c == u'-';
        } else if ((style & 16) && !signed_value && c == u'(') {
            signed_value = negative = parentheses = true;
        } else if ((style & 256) && !currency && c == 0xa4) {
            currency = true;
        } else break;
        input.remove_prefix(1);
    }
    while (!input.empty()) {
        const auto c = input.back();
        if ((style & 2) && space(c)) {
            // Allow space between a number and its suffix.
        } else if ((style & 8) && !signed_value && (c == u'-' || c == u'+')) {
            negative = c == u'-';
            signed_value = true;
        } else if (parentheses && c == u')') {
            parentheses = false;
        } else if ((style & 256) && !currency && c == 0xa4) {
            currency = true;
        } else break;
        input.remove_suffix(1);
    }
    if (parentheses) invalid();
    return negative;
}

// All binary16 values and their rounding midpoints are multiples of 2^-25.
// Keep that grid and a sticky bit from the decimal expansion. Parsing through
// double first can turn a decimal just off a midpoint into an exact tie.
double half_decimal(std::string_view ascii, int digits, int first, int scale) {
    if (scale - first > 5) return std::numeric_limits<double>::infinity();
    if (scale - first < -7) return 0;
    const auto end = ascii.find('e');
    const auto mantissa = ascii.substr(0, end);
    const auto point = mantissa.find('.');
    const auto digit = [&](int index) -> unsigned {
        if (index < 0 || index >= digits) return 0;
        const auto i = static_cast<size_t>(index);
        return mantissa[i + (i >= point)] - '0';
    };
    unsigned whole = 0;
    for (int i = first; i < scale; ++i) whole = whole * 10 + digit(i);
    constexpr unsigned grid = 1u << 25;
    unsigned fraction = 0;
    bool sticky = false;
    for (int i = digits - 1; i >= scale; --i) {
        const auto numerator = digit(i) * grid + fraction;
        sticky |= numerator % 10 != 0;
        fraction = numerator / 10;
    }
    return whole + (fraction + (sticky ? 0.5 : 0.0)) / grid;
}

// NumberStyles.Float | AllowThousands in invariant culture. Validate the
// grammar separately so the native parser cannot accept alternate spellings
// such as inf, nan(payload), or hexadecimal floating point numbers.
template<class T, bool half_input = false>
uint64_t floating(std::u16string_view input, uint32_t style = 231u) {
    auto token = input;
    while (!token.empty() && token.front() && bool_space(token.front())) token.remove_prefix(1);
    while (!token.empty() && token.back() && bool_space(token.back())) token.remove_suffix(1);
    const bool neg_symbol = !token.empty() && token.front() == u'-';
    if (neg_symbol || (!token.empty() && token.front() == u'+')) token.remove_prefix(1);
    constexpr T infinity = std::numeric_limits<T>::infinity();
    if (symbol(token, u"infinity")) return raw(neg_symbol ? -infinity : infinity);
    if (symbol(token, u"nan")) return sizeof(T) == 4 ? 0xffc00000ull : 0xfff8000000000000ull;

    const bool negative = number_affixes(input, style);
    std::string ascii;
    ascii.reserve(input.size());
    bool point = false;
    int digits = 0, whole = 0, first = -1;
    size_t pos = 0;
    for (; pos < input.size(); ++pos) {
        const auto c = input[pos];
        if ((style & 64) && c == u',' && !point && digits) continue;
        if ((style & 32) && c == u'.' && !point) {
            point = true;
        } else if (c >= u'0' && c <= u'9') {
            if (first < 0 && c != u'0') first = digits;
            if (!point) ++whole;
            ++digits;
        } else break;
        ascii.push_back(static_cast<char>(c));
    }
    if (!digits) invalid();
    int exponent = 0;
    if (pos < input.size()) {
        if (!(style & 128) || (input[pos] != u'e' && input[pos] != u'E')) invalid();
        ++pos;
        ascii += 'e';
        const bool minus = pos < input.size() && input[pos] == u'-';
        if (minus || (pos < input.size() && input[pos] == u'+')) ++pos;
        if (minus) ascii += '-';
        if (pos == input.size()) invalid();
        for (; pos < input.size(); ++pos) {
            const auto c = input[pos];
            if (c < u'0' || c > u'9') invalid();
            if (exponent < 10000000) exponent = exponent * 10 + (c - u'0');
            ascii.push_back(static_cast<char>(c));
        }
        if (minus) exponent = -exponent;
    }
    T value = 0;
    if (first >= 0) {
        if constexpr (half_input) {
            const auto rounded = half_decimal(ascii, digits, first, whole + exponent);
            return raw(negative ? -rounded : rounded);
        } else {
            const auto end = ascii.data() + ascii.size();
#if defined(__EMSCRIPTEN__)
            // Emscripten 3.1.56 lacks floating from_chars. Its musl scanner
            // uses a fixed '.' radix. Feed it only the validated ASCII above.
            char* tail = nullptr;
            const auto saved_errno = errno;
            errno = 0;
            if constexpr (sizeof(T) == sizeof(float)) value = std::strtof(ascii.c_str(), &tail);
            else value = std::strtod(ascii.c_str(), &tail);
            const bool out_of_range = errno == ERANGE;
            errno = saved_errno;
            if (tail != end) invalid();
            // ERANGE may also accompany a correctly rounded nonzero subnormal.
            if (out_of_range && whole - first + exponent > 0) value = infinity;
#else
            const auto parsed = std::from_chars(ascii.data(), end, value, std::chars_format::general);
            if (parsed.ptr != end) invalid();
            if (parsed.ec == std::errc::result_out_of_range) {
                // Both underflow and overflow have this native error code.
                value = whole - first + exponent > 0 ? infinity : T{0};
            } else if (parsed.ec != std::errc{}) invalid();
#endif
        }
    }
    return raw(negative ? -value : value);
}

uint8_t source_tag(const ConvertArgument& item, const Storage& storage) {
    if (!item.id()) return 0;
    if (item.value.kind == Kind::String) return text;
    if (item.value.kind == Kind::Object) {
        for (uint8_t tag = 2; tag <= 9; ++tag) {
            if (storage.boxed(item.id(), boxes[tag - 2])) return tag;
        }
        if (storage.type(item.id()) == 0) return object;
    }
    if (item.value.kind == Kind::Array) return object;
    throw StorageError{5, "unsupported convertible object"};
}

uint64_t scalar(uint32_t id, const ConvertArgument* args, StringPool& strings, const Storage& storage,
                DecimalValues& decimals) {
    auto src = static_cast<uint8_t>(id);
    const auto dst = static_cast<uint8_t>(id >> 8);
    const auto base = id & radix ? args[1].id() : 10u;
    if (base != 2 && base != 8 && base != 10 && base != 16) argument();
    auto bits = args[0].value.bits;
    if (src == object) {
        if (!bits) return dst == text ? strings.create(u"") : 0u;
        if (args[0].value.kind == Kind::Object && storage.is_db_null(args[0].id())) {
            if (dst == text) return strings.create(u"");
            cast_error();
        }
        src = source_tag(args[0], storage);
        if (src == object) {
            if (dst != text) cast_error();
            return strings.create(args[0].value.kind == Kind::Array ? u"System.Int32[]" : u"System.Object");
        }
        if (src != text) bits = static_cast<uint32_t>(storage.unbox(args[0].id(), boxes[src - 2]));
    }
    if (src == text) {
        if (dst == text) return bits;
        if (!bits) {
            if (dst == character) missing();
            return 0;
        }
        const auto& input = strings.text(args[0].id());
        if (dst == 12) return floating<float>(input);
        if (dst == 13) return floating<double>(input);
        if (dst == decimal) return decimals.parse(input).bits;
        return parse(input, dst, base, (id & radix) != 0);
    }
    if (src == decimal) {
        const auto handle = args[0].id();
        if (dst == decimal) return handle;
        if (dst == character) cast_error();
        if (dst == 12 || dst == 13) return decimals.to_floating(handle, dst == 12).bits;
        if (dst == text) return strings.create(decimals.format(handle));
        if (dst == boolean) {
            const auto digits = decimals.format(handle);
            return digits.find_first_of(u"123456789") != std::u16string::npos;
        }
        return decimals.to_integer(handle, dst).bits;
    }
    if (dst == decimal) {
        if (src == character) cast_error();
        if (src == 12 || src == 13) return decimals.from_floating(args[0].value).bits;
        const auto value = magnitude(src, bits);
        return decimals.from_parts(static_cast<uint32_t>(value.value), static_cast<uint32_t>(value.value >> 32),
                                   0, value.negative, 0).bits;
    }
    if (dst == text) {
        if (base == 10) return strings.create(builder_scalar(src, bits));
        char buf[64];
        const auto converted = std::to_chars(buf, buf + sizeof buf, bits & mask(src), static_cast<int>(base));
        return strings.create(std::u16string(buf, converted.ptr));
    }
    if ((src == character && (dst == boolean || dst >= 12)) ||
        (dst == character && (src == boolean || src >= 12))) cast_error();
    if (src == dst && src >= 12) return bits;
    if (src >= 12) {
        double n;
        if (src == 12) {
            float f;
            std::memcpy(&f, &bits, sizeof f);
            n = f;
        } else {
            std::memcpy(&n, &bits, sizeof n);
        }
        if (dst == boolean) return n != 0;
        if (dst == 12) return raw(static_cast<float>(n));
        if (dst == 13) return raw(n);
        const auto absolute = std::abs(n);
        if (!(absolute < 0x1p64)) overflow();
        auto rounded = static_cast<uint64_t>(absolute);
        const auto fraction = absolute - static_cast<double>(rounded);
        if (fraction > 0.5 || (fraction == 0.5 && (rounded & 1u))) ++rounded;
        return checked(dst, {rounded, n < 0});
    }
    const auto value = magnitude(src, bits);
    if (dst == 12) return raw((value.negative ? -1.0f : 1.0f) * static_cast<float>(value.value));
    if (dst == 13) return raw((value.negative ? -1.0 : 1.0) * static_cast<double>(value.value));
    return checked(dst, value);
}

void check(uint32_t size, uint32_t offset, uint32_t count) {
    if (offset > size || count > size - offset) range();
}

ConvertResult encode(const Call& call, const ConvertArgument* a, StringPool& strings, Bytes& bytes, Chars& chars) {
    const auto& params = call.signature.parameters;
    const bool is_array = params[0].kind == Kind::ByteArray;
    const bool as_text = call.signature.result.kind == Kind::String;
    const bool as_array = !as_text && is_array;
    const bool b64 = call.id == Base64;
    const auto id = a[0].id();
    if ((is_array && !id) || (as_array && !a[3].id())) missing();
    const bool sliced = is_array && params.size() >= 3;
    const auto start = sliced ? a[1].id() : a[0].index;
    const auto count = sliced ? a[2].id() : is_array ? bytes.size(id) : a[0].count;
    if (is_array) check(bytes.size(id), start, count);
    const auto option = b64 && !(params.size() & 1u) ? a[params.size() - 1].id() : 0u;
    if (option > 1) argument();
    auto size = b64 ? (count + 2) / 3 * 4 : count * 2;
    if (size && option) size += 2 * ((size - 1) / 76);
    if (as_array) check(chars.size(a[3].id()), a[4].id(), size);
    if (!as_array && !as_text && size > a[1].count) return {0};
    if (size > 0x800000u) throw StorageError{7, "conversion output limit"};
    std::u16string result;
    result.reserve(size);
    const auto digits = call.id == HexLower ? u"0123456789abcdef" : u"0123456789ABCDEF";
    constexpr auto alphabet = u"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (uint32_t i = 0; i < count;) {
        const auto n = count - i;
        uint32_t v = bytes.read(id, start + i++);
        if (!b64) {
            result += digits[v >> 4];
            result += digits[v & 15];
            continue;
        }
        if (option && i > 1 && (i - 1) % 57 == 0) result += u"\r\n";
        v <<= 16;
        if (n >= 2) v |= uint32_t{bytes.read(id, start + i++)} << 8;
        if (n >= 3) v |= bytes.read(id, start + i++);
        result += alphabet[v >> 18];
        result += alphabet[(v >> 12) & 63];
        result += n >= 2 ? alphabet[(v >> 6) & 63] : u'=';
        result += n >= 3 ? alphabet[v & 63] : u'=';
    }
    if (as_text) return {strings.create(result)};
    if (as_array) {
        if (size) chars.copy(a[3].id(), a[4].id(), result);
        return {size};
    }
    if (params[1].kind == Kind::ByteSpan) {
        for (uint32_t i = 0; i < size; ++i) bytes.write(a[1].id(), a[1].index + i, static_cast<uint8_t>(result[i]));
    } else if (size) {
        chars.copy(a[1].id(), a[1].index, result);
    }
    return {1, size};
}

uint32_t sextet(char16_t c) {
    if (c >= u'A' && c <= u'Z') return c - u'A';
    if (c >= u'a' && c <= u'z') return c - u'a' + 26;
    if (c >= u'0' && c <= u'9') return c - u'0' + 52;
    if (c == u'+') return 62;
    if (c == u'/') return 63;
    return c == u'=' ? 64 : 255;
}

ConvertResult decode(const Call& call, const ConvertArgument* a, StringPool& strings, Bytes& bytes, Chars& chars) {
    const auto src = call.signature.parameters.front().kind;
    const auto id = a[0].id();
    const bool allocate = call.signature.result.kind == Kind::ByteArray;
    const auto capacity = allocate ? UINT32_MAX : a[1].count;
    std::u16string_view input;
    if (src == Kind::String) {
        if (!id) missing();
        input = strings.text(id);
    } else if (src == Kind::CharArray) {
        if (!id) missing();
        check(chars.size(id), a[1].id(), a[2].id());
        input = chars.array(id).substr(a[1].id(), a[2].id());
    } else if (src == Kind::ReadOnlyCharSpan) {
        input = chars.view(id, a[0].index, a[0].count, strings);
    }
    std::vector<uint8_t> result;
    const auto publish = [&](uint32_t code) -> ConvertResult {
        const auto length = static_cast<uint32_t>(result.size());
        if (allocate && code) invalid();
        const auto dest = allocate ? bytes.create(static_cast<int32_t>(length)) : a[1].id();
        const auto start = allocate ? 0u : a[1].index;
        for (uint32_t i = 0; i < length; ++i) bytes.write(dest, start + i, result[i]);
        if (allocate) return {dest};
        if (call.id == Unbase64) return {code == 0, code == 0 ? length : 0u};
        return {code, length, length * 2};
    };
    if (call.id == Unhex) {
        const bool utf8 = src == Kind::ReadOnlyByteSpan;
        const auto length = utf8 ? a[0].count : static_cast<uint32_t>(input.size());
        const auto read = [&](uint32_t i) { return digit(utf8 ? bytes.read(id, a[0].index + i) : input[i]); };
        for (uint32_t i = 0; i + 1 < length; i += 2) {
            if (result.size() == capacity) return publish(1);
            const auto high = read(i), low = read(i + 1);
            if (high > 15 || low > 15) {
                auto result_code = publish(3);
                // The decoder reports the low nibble's position when it
                // is invalid, even if the high nibble also failed.
                if (low > 15) ++result_code.consumed;
                return result_code;
            }
            result.push_back(static_cast<uint8_t>(high * 16 + low));
        }
        return publish(length & 1 ? 2 : 0);
    }
    uint32_t quartet[4]{};
    uint32_t used = 0;
    bool ended = false;
    for (const auto unit : input) {
        if (unit == 32 || unit == 9 || unit == 10 || unit == 13) continue;
        if (ended) return publish(3);
        const auto d = sextet(unit);
        if (d > 64 || (d == 64 && used < 2)) return publish(3);
        quartet[used++] = d;
        if (used < 4) continue;
        used = 0;
        if (quartet[2] == 64 && d != 64) return publish(3);
        const uint32_t count = quartet[2] == 64 ? 1u : d == 64 ? 2u : 3u;
        if (count > capacity - result.size()) return publish(1);
        ended = count != 3;
        result.push_back(static_cast<uint8_t>((quartet[0] << 2) | (quartet[1] >> 4)));
        if (count >= 2) result.push_back(static_cast<uint8_t>((quartet[1] << 4) | (quartet[2] >> 2)));
        if (count >= 3) result.push_back(static_cast<uint8_t>((quartet[2] << 6) | d));
    }
    return publish(used ? 3 : 0);
}

}  // namespace

Number scalar_parse(std::u16string_view input, uint32_t style, uint8_t tag) {
    if (tag == boolean) return {Kind::I32, parse(input, boolean, 10, false)};
    if (tag == 12) return {Kind::F32, floating<float>(input, style)};
    if (tag == 13) return {Kind::F64, floating<double>(input, style)};
    if (tag == 0x81) return {Kind::HalfBits, narrow_half(floating<double, true>(input, style))};
    if (tag < 4 || tag > 11) throw StorageError{3, "invalid numeric input type"};

    const unsigned width = 8u << ((tag - 4) / 2);
    const auto mask = UINT64_MAX >> (64 - width);
    const auto sign = (tag & 1) ? 0 : (mask ^ (mask >> 1));
    const auto base = style & 512u ? 16u : style & 1024u ? 2u : 10u;
    const bool negative = number_affixes(input, style);
    const auto limit = base != 10 ? mask : negative ? sign : mask ^ sign;
    bool any_digit = false, point = false, outside = false;
    uint64_t value = 0;
    const auto add_digit = [&](unsigned digit) {
        if (digit > limit || value > (limit - digit) / base) outside = true;
        else value = value * base + digit;
    };
    // Pending zeroes may be cancelled by a negative exponent. Never convert
    // through a floating value, even for long mantissas at the UInt64 bound.
    int64_t zeros = 0, fraction = 0;
    while (!input.empty()) {
        const auto c = input.front();
        if (base == 10 && c == u',' && !point && any_digit && (style & 64u)) {
            input.remove_prefix(1);
            continue;
        }
        if (base == 10 && c == u'.' && !point && (style & 32u)) {
            point = true;
            input.remove_prefix(1);
            continue;
        }
        const unsigned d = c >= u'0' && c <= u'9' ? c - u'0' :
                           c >= u'A' && c <= u'F' ? c - u'A' + 10 :
                           c >= u'a' && c <= u'f' ? c - u'a' + 10 : 16;
        if (d >= base) break;
        any_digit = true;
        if (point) ++fraction;
        if (d == 0 && base == 10) ++zeros;
        else {
            if (value) while (zeros > 0 && !outside) { add_digit(0); --zeros; }
            zeros = 0;
            add_digit(d);
        }
        input.remove_prefix(1);
    }
    if (!any_digit) invalid();
    int64_t exponent = 0;
    if (base == 10 && (style & 128u) && !input.empty() && (input.front() | 32) == u'e') {
        input.remove_prefix(1);
        const bool minus = !input.empty() && input.front() == u'-';
        if (minus || (!input.empty() && input.front() == u'+')) input.remove_prefix(1);
        if (input.empty()) invalid();
        for (const auto c : input) {
            if (c < u'0' || c > u'9') invalid();
            if (exponent <= UINT32_MAX) exponent = exponent * 10 + c - u'0';
        }
        if (minus) exponent = -exponent;
    } else if (!input.empty()) invalid();
    if (value) {
        auto scale = zeros - fraction + exponent;
        if (scale < 0) outside = true;
        while (scale > 0 && !outside) { add_digit(0); --scale; }
    }
    if (outside || (!sign && negative && point)) throw StorageError{6, "System.OverflowException"};
    if (negative) value = 0 - value;
    value = ((value & mask) ^ sign) - sign;
    if (width == 64) return {Kind::I64, value};
    return {Kind::I32, static_cast<uint32_t>(value)};
}

Number nfloat_parse(std::u16string_view input, uint32_t style) {
    if (style & ~511u) argument();
    return {Kind::NFloatBits, sizeof(void*) == 4 ? floating<float>(input, style) : floating<double>(input, style)};
}

ConvertResult convert_value(const Call& call, const ConvertArgument* args, StringPool& strings,
                            Bytes& bytes, Chars& chars, Storage& storage, DecimalValues& decimals) {
    if (call.id >= xml_value_base) {
        ConvertResult result{};
        const auto primitive = xml_value(call, args, strings, decimals, result);
        if (primitive) result.bits = scalar(primitive, args, strings, storage, decimals);
        return result;
    }
    if (call.id < Base64) return {scalar(call.id, args, strings, storage, decimals)};
    if (call.id >= TypeCode) {
        const bool db_null = args[0].value.kind == Kind::Object && storage.is_db_null(args[0].id());
        if (call.id == IsDBNull) return {db_null};
        if (db_null) {
            if (call.id == TypeCode) return {2};
            if (call.id == Change) {
                if (args[1].id() == 1) return {args[0].id(), 0, 0, Kind::Object};
                if (args[1].id() == 18) return {strings.create(u""), 0, 0, Kind::String};
                if (args[1].id() == 17 || args[1].id() > 18) argument();
            } else if (!args[1].id()) missing();
            cast_error();
        }
        const auto src = source_tag(args[0], storage);
        if (call.id == TypeCode) {
            const uint32_t code = src == object ? 1u : src == text ? 18u : !src ? 0u : src + 1u;
            return {code};
        }
        auto code = args[1].id();
        if (call.id == ChangeType) {
            if (!code) missing();
            if (code != static_cast<uint32_t>(Kind::I32)) throw StorageError{5, "unsupported target type"};
            code = 9; // System.TypeCode.Int32
        }
        if (!src && (code == 0 || code == 1 || code == 18)) return {0};
        if (!src || src == object || code == 0 || code == 2) cast_error();
        if (code == 1) return {args[0].id(), 0, 0, args[0].value.kind};
        if (code == 17 || code > 18) argument();
        if (code == 16 && src != text) cast_error();
        if (code > 10 && code != 18) throw StorageError{5, "unsupported conversion box"};
        const uint32_t tag = code == 18 ? text : code - 1;
        const auto value = scalar((tag << 8) | object, args, strings, storage, decimals);
        if (tag == text) return {value, 0, 0, Kind::String};
        return {storage.box(static_cast<int32_t>(value), boxes[tag - 2])};
    }
    if (call.id == Unhex || call.id == Unbase64) return decode(call, args, strings, bytes, chars);
    return encode(call, args, strings, bytes, chars);
}

#include "component_convert.inc"
#include "masked_text.inc"

}  // namespace novaclr::vm::typed
