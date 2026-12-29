#ifndef NOVACLR_VM_TYPED_UTF8_VALUE_H
#define NOVACLR_VM_TYPED_UTF8_VALUE_H

#include "vm/typed/utf8_text.h"
#include "vm/typed/math_scalar.h"
#include "vm/typed/storage.h"
#include "vm/typed/time_value.h"
#include "vm/typed/date_value.h"
#include "vm/typed/decimal_value.h"
#include "vm/typed/guid_value.h"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>

namespace novaclr::vm::typed::utf8_text {

[[noreturn]] inline void invalid() { throw StorageError{6, "System.FormatException"}; }

template<class Error>
uint32_t pack(uint32_t symbol, uint32_t precision, Error range_error) {
    if (precision > 99 && precision != 255) range_error(u"precision");
    if (symbol > 255) range_error(u"symbol");
    return symbol | (precision << 8);
}

template<class Error>
bool specification(std::u16string_view input, uint32_t& value, Error range_error) {
    value = 0;
    if (input.empty()) return true;
    uint32_t precision = input.size() == 1 ? 255 : 0;
    for (size_t i = 1; i < input.size(); ++i) {
        const auto digit = input[i];
        if (digit < u'0' || digit > u'9') return false;
        precision = precision * 10 + (digit - u'0');
        if (precision > 99) return false;
    }
    value = pack(input.front(), precision, range_error);
    return true;
}

inline std::u16string pattern(uint32_t bits) {
    const auto symbol = static_cast<char16_t>(bits & 255);
    const auto precision = bits >> 8;
    if (!symbol) return {};
    std::u16string result(1, symbol);
    if (precision != 255) {
        if (precision >= 10) result.push_back(static_cast<char16_t>(u'0' + precision / 10));
        result.push_back(static_cast<char16_t>(u'0' + precision % 10));
    }
    return result;
}

inline uint32_t upper(uint32_t ch) { return ch >= 'a' && ch <= 'z' ? ch - 32 : ch; }
inline uint32_t width(uint32_t tag) { return 8u << ((tag - 4) / 2); }
inline uint64_t mask(uint32_t tag) { return UINT64_MAX >> (64 - width(tag)); }

inline std::string encode(std::u16string_view text) {
    const auto bytes = interval_utf8(text);
    return std::string(bytes.begin(), bytes.end());
}

inline std::string render(uint32_t tag, Number value, uint32_t bits, DecimalValues& decimals,
                          GuidValues& guids, OffsetValues& offsets) {
    const auto symbol = bits & 255;
    const auto precision = bits >> 8;
    const auto code = bits ? upper(symbol) : 'G';
    if (tag == 2) {
        if (!bits || symbol == 'G') return value.bits ? "True" : "False";
        if (symbol == 'l') return value.bits ? "true" : "false";
        invalid();
    }
    if (tag == 14) {
        const auto spec = code == 'R' ? std::u16string{} : pattern(bits);
        return encode(decimals.format(static_cast<uint32_t>(value.bits), spec));
    }
    if (tag == 15) {
        const auto c = static_cast<char16_t>(bits ? symbol : 'D');
        if (c != u'D' && c != u'N' && c != u'B' && c != u'P') invalid();
        char16_t text[38];
        size_t written = 0;
        const auto& guid = guids.get(static_cast<uint32_t>(value.bits));
        if (guid.try_format({&c, 1}, text, 38, written) != bcl::net10::GuidStatus::Success) invalid();
        return encode({text, written});
    }
    if (tag == 16) {
        const auto c = static_cast<char16_t>(!bits || symbol == 'T' || symbol == 't' ? 'c' : symbol);
        if (c != u'c' && c != u'g' && c != u'G') invalid();
        return encode(interval_output(value, {&c, 1}));
    }
    if (tag >= 17) {
        const auto c = static_cast<char16_t>(symbol == 'l' ? 'R' : symbol);
        if (bits && c != u'G' && c != u'O' && c != u'R') invalid();
        auto text = date_output(value, {&c, bits ? 1u : 0u}, offsets);
        if (symbol == 'l') for (auto& ch : text)
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char16_t>(ch + 32);
        return encode(text);
    }
    if (tag >= 12) return encode(scalar_text(static_cast<uint8_t>(tag), value, pattern(bits)));
    if (code != 'G' && code != 'R' && code != 'X' && code != 'N' && code != 'D') invalid();
    if (code == 'G' && bits && precision != 255) throw StorageError{6, "System.NotSupportedException"};
    const auto raw = value.bits & mask(tag);
    const bool negative = code != 'X' && !(tag & 1) && (raw >> (width(tag) - 1));
    const auto magnitude = negative ? (uint64_t{0} - raw) & mask(tag) : raw;
    char buffer[32];
    const auto end = std::to_chars(buffer, buffer + sizeof(buffer), magnitude, code == 'X' ? 16 : 10);
    std::string text(buffer, end.ptr);
    if (symbol == 'X') {
        for (auto& ch : text) ch = static_cast<char>(upper(ch));
    }
    if (code == 'N') {
        for (size_t n = text.size(); n > 3; n -= 3) text.insert(n - 3, 1, ',');
        const auto places = precision == 255 ? 2u : precision;
        if (places) text += "." + std::string(places, '0');
    } else if ((code == 'D' || code == 'X') && precision < 255 && text.size() < precision) {
        text.insert(0, precision - text.size(), '0');
    }
    if (negative) text.insert(0, 1, '-');
    return text;
}

inline bool starts(std::string_view input, std::string_view name) {
    if (input.size() < name.size()) return false;
    for (size_t i = 0; i < name.size(); ++i)
        if (upper(static_cast<uint8_t>(input[i])) != static_cast<uint8_t>(name[i])) return false;
    return true;
}

inline bool digit(char c) { return c >= '0' && c <= '9'; }

// from_chars reports the same range error for overflow and underflow.
// Classify only that case by the position of the first nonzero digit.
inline bool underflow(std::string_view magnitude) {
    int64_t integral = 0, leading = 0, exponent = 0;
    bool point = false, significant = false;
    size_t i = 0;
    for (; i < magnitude.size() && magnitude[i] != 'E' && magnitude[i] != 'e'; ++i) {
        const auto ch = magnitude[i];
        if (ch == '.') {
            point = true;
            continue;
        }
        if (!point) ++integral;
        if (ch != '0') significant = true;
        if (!significant) ++leading;
    }
    if (i < magnitude.size() && ++i < magnitude.size()) {
        const bool minus = magnitude[i] == '-';
        if (minus || magnitude[i] == '+') ++i;
        for (; i < magnitude.size() && exponent < 0x1000000; ++i)
            exponent = exponent * 10 + magnitude[i] - '0';
        if (minus) exponent = -exponent;
    }
    return !significant || integral - leading + exponent <= 0;
}
inline uint32_t hex(char c) {
    if (digit(c)) return c - '0';
    const auto u = upper(static_cast<uint8_t>(c));
    return u >= 'A' && u <= 'F' ? u - 'A' + 10 : 16;
}

inline bool parse_integer(std::string_view text, uint32_t tag, uint32_t code, uint64_t& raw, size_t& count) {
    if (code != 'D' && code != 'G' && code != 'R' && code != 'N' && code != 'X') invalid();
    size_t i = 0;
    const bool signed_type = !(tag & 1);
    const bool hex_mode = code == 'X';
    const bool group = code == 'N';
    const bool negative = !text.empty() && text.front() == '-';
    if (!hex_mode && !text.empty() && (negative || text.front() == '+')) {
        if (!signed_type && (negative || !group)) return false;
        ++i;
    }
    const auto all = mask(tag);
    const auto limit = hex_mode || !signed_type ? all : (all >> 1) + negative;
    const uint32_t base = hex_mode ? 16 : 10;
    uint64_t magnitude = 0;
    bool any = false;
    for (; i < text.size(); ++i) {
        if (group && text[i] == ',' && any) continue;
        const auto part = hex(text[i]);
        if (part >= base) break;
        if (magnitude > (limit - part) / base) return false;
        magnitude = magnitude * base + part;
        any = true;
    }
    if (group && i < text.size() && text[i] == '.') {
        for (++i; i < text.size() && digit(text[i]); ++i) {
            if (text[i] != '0') return false;
            any = true;
        }
    }
    if (!any) return false;
    raw = negative ? uint64_t{0} - magnitude : magnitude;
    if (hex_mode && signed_type && (magnitude >> (width(tag) - 1))) raw |= ~all;
    count = i;
    return true;
}

// Validate the prefix independently of conversion. A malformed exponent
// invalidates the whole candidate; any other trailing byte remains unread.
template<class Real>
bool parse_real(std::string_view text, uint32_t code, uint64_t& raw, size_t& count) {
    if (code != 'E' && code != 'F' && code != 'G') invalid();
    const bool negative = !text.empty() && text.front() == '-';
    const size_t sign = negative || (!text.empty() && text.front() == '+') ? 1 : 0;
    auto i = sign;
    Real value = 0;
    if (starts(text.substr(sign), "INFINITY")) {
        value = std::numeric_limits<Real>::infinity();
        i += 8;
    } else if (starts(text.substr(sign), "NAN")) {
        value = std::numeric_limits<Real>::quiet_NaN();
        i += 3;
    } else {
        while (i < text.size() && digit(text[i])) ++i;
        const auto integral = i - sign;
        if (i < text.size() && text[i] == '.') ++i;
        const auto fraction = i;
        while (i < text.size() && digit(text[i])) ++i;
        if (!integral && i == fraction) return false;
        const bool exponent = i < text.size() && (text[i] == 'e' || text[i] == 'E');
        if (exponent) {
            if (code == 'F') return false;
            ++i;
            if (i < text.size() && (text[i] == '-' || text[i] == '+')) ++i;
            if (i == text.size() || !digit(text[i])) return false;
            while (i < text.size() && digit(text[i])) ++i;
        } else if (code == 'E') return false;
#if defined(__EMSCRIPTEN__)
        // Emscripten 3.1.56 lacks floating from_chars. Limit the musl
        // scanner to the validated prefix, preserving rounded subnormals.
        const std::string token(text.substr(sign, i - sign));
        char* tail = nullptr;
        const int saved_errno = errno;
        if constexpr (sizeof(Real) == sizeof(float)) value = std::strtof(token.c_str(), &tail);
        else value = std::strtod(token.c_str(), &tail);
        errno = saved_errno;
        if (tail != token.c_str() + token.size()) return false;
#else
        const auto end = text.data() + i;
        const auto parsed = std::from_chars(text.data() + sign, end, value, std::chars_format::general);
        if (parsed.ptr != end) return false;
        if (parsed.ec == std::errc::result_out_of_range)
            value = underflow(text.substr(sign, i - sign)) ? Real{0} : std::numeric_limits<Real>::infinity();
        else if (parsed.ec != std::errc{}) return false;
#endif
    }
    if (std::isnan(value)) value = std::copysign(value, Real{-1});
    else if (negative) value = -value;
    raw = 0;
    std::memcpy(&raw, &value, sizeof(value));
    count = i;
    return true;
}

inline bool parse_value(std::string_view text, uint32_t tag, uint32_t symbol, uint64_t& bits,
                        size_t& count, DecimalValues& decimals, GuidValues& guids, OffsetValues& offsets) {
    const auto code = static_cast<char16_t>(symbol);
    size_t size = 0;
    if (tag == 14) {
        const auto mode = upper(symbol);
        if (mode && mode != 'E' && mode != 'G' && mode != 'F') invalid();
        if (!text.empty() && (text[0] == '-' || text[0] == '+')) ++size;
        const auto first = size;
        while (size < text.size() && digit(text[size])) ++size;
        const bool whole = size != first;
        if (size < text.size() && text[size] == '.') ++size;
        const auto fraction = size;
        while (size < text.size() && digit(text[size])) ++size;
        if (!whole && size == fraction) return false;
        if (size < text.size() && (text[size] == 'e' || text[size] == 'E')) {
            if (mode == 'F') return false;
            ++size;
            if (size < text.size() && (text[size] == '-' || text[size] == '+')) ++size;
            if (size == text.size() || !digit(text[size])) return false;
            while (size < text.size() && digit(text[size])) ++size;
        } else if (mode == 'E') return false;
    } else if (tag == 15) {
        if (code && code != 'D' && code != 'N' && code != 'B' && code != 'P') invalid();
        size = code == 'N' ? 32 : code == 'B' || code == 'P' ? 38 : 36;
        if (size < 38 && text.size() > size && hex(text[size]) < 16) return false;
    } else if (tag == 16) {
        if (code && code != 'c' && code != 'T' && code != 't' && code != 'g' && code != 'G') invalid();
        while (size < text.size() && (text[size] == ' ' || text[size] == '\t')) ++size;
        if (size < text.size() && text[size] == '-') ++size;
        while (size < text.size() && (digit(text[size]) || text[size] == ':' || text[size] == '.')) ++size;
    } else {
        if (code && code != 'G' && code != 'O' && code != 'R' && code != 'l') invalid();
        if (code == 'O') {
            size = 27;
            if (text.size() > size && text[size] == 'Z') ++size;
            else if (text.size() > size && (text[size] == '-' || text[size] == '+')) size += 6;
        } else size = code == 'R' || code == 'l' ? 29 : !code && tag == 18 ? 26 : 19;
    }
    if (!size || size > text.size()) return false;
    std::u16string input;
    input.reserve(size);
    for (const auto ch : text.substr(0, size)) {
        if (static_cast<uint8_t>(ch) >= 128) return false;
        input.push_back(static_cast<char16_t>(ch));
    }
    Number value{};
    if (tag == 14) {
        try {
            value = decimals.parse(input, 4u | 32u | 128u);
        } catch (const StorageError& e) {
            const std::string_view reason = e.reason;
            if (e.status != 6 || (reason != "System.FormatException" && reason != "System.OverflowException")) throw;
            return false;
        }
    } else if (tag == 15) {
        GuidValues::Guid guid;
        const auto c = code ? code : u'D';
        if (!GuidValues::Guid::try_parse_exact(input, std::u16string_view{&c, 1}, guid)) return false;
        value.bits = guids.add(guid);
    } else if (tag == 16) {
        const auto c = code == 'G' || code == 'g' ? code : u'c';
        if (!interval_utf8_input(input, {&c, 1}, value)) return false;
    } else {
        if (code == 'O' && size == 33 && (input[30] != ':' || input[31] >= '6')) return false;
        if (code == 'R' || code == 'l') {
            for (const auto start : {0u, 8u}) {
                if ((input[start] >= u'A' && input[start] <= u'Z') != (code == 'R')) return false;
                if (input[start + 1] < u'a' || input[start + 1] > u'z' ||
                    input[start + 2] < u'a' || input[start + 2] > u'z') return false;
            }
        }
        if (code == 'l') {
            if (input.substr(26) != u"gmt") return false;
            input.replace(26, 3, u"GMT");
        }
        if (!date_utf8_input(input, code, scalar(tag, false).kind, value, offsets)) return false;
    }
    bits = value.bits;
    count = size;
    return true;
}

inline bool parse(std::string_view text, uint32_t tag, uint32_t symbol, uint64_t& bits, size_t& count,
                  DecimalValues& decimals, GuidValues& guids, OffsetValues& offsets) {
    bits = count = 0;
    if (tag >= 14) return parse_value(text, tag, symbol, bits, count, decimals, guids, offsets);
    if (tag == 2) {
        if (symbol != 0 && symbol != 'G' && symbol != 'l') invalid();
        if (starts(text, "TRUE")) { bits = 1; count = 4; return true; }
        if (starts(text, "FALSE")) { count = 5; return true; }
        return false;
    }
    const auto code = symbol ? upper(symbol) : 'G';
    if (tag == 12) return parse_real<float>(text, code, bits, count);
    if (tag == 13) return parse_real<double>(text, code, bits, count);
    return parse_integer(text, tag, code, bits, count);
}

}  // namespace novaclr::vm::typed::utf8_text
#endif
