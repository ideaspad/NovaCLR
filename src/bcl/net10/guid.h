#ifndef NOVACLR_BCL_NET10_GUID_H
#define NOVACLR_BCL_NET10_GUID_H

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

namespace novaclr::bcl::net10 {

enum class GuidStatus { Success, ArgumentNull, Argument, Format, DestinationTooShort };

// Canonical (big-endian) bytes make unsigned field comparisons independent of
// host endianness. This is a value adapter, never an overlay on managed storage.
class Guid {
public:
    using Bytes = std::array<uint8_t, 16>;
    using Text = std::optional<std::u16string_view>;

    static GuidStatus from_bytes(const uint8_t* bytes, size_t size, bool big_endian, Guid& out) noexcept {
        if (bytes == nullptr) {
            return GuidStatus::ArgumentNull;
        }
        if (size != out.bytes_.size()) {
            return GuidStatus::Argument;
        }
        Bytes copy{};
        std::copy_n(bytes, size, copy.data());
        out.bytes_ = reorder(copy, big_endian);
        return GuidStatus::Success;
    }

    Bytes to_byte_array(bool big_endian = false) const noexcept {
        return reorder(bytes_, big_endian);
    }

    bool try_write_bytes(uint8_t* dest, size_t capacity, bool big_endian, size_t& written) const noexcept {
        written = 0;
        if (dest == nullptr || capacity < bytes_.size()) {
            return false;
        }
        const Bytes value = to_byte_array(big_endian);
        std::copy(value.begin(), value.end(), dest);
        written = value.size();
        return true;
    }

    int compare_to(const Guid& other) const noexcept {
        for (size_t i = 0; i < bytes_.size(); ++i) {
            if (bytes_[i] != other.bytes_[i]) {
                return bytes_[i] < other.bytes_[i] ? -1 : 1;
            }
        }
        return 0;
    }

    bool operator==(const Guid& other) const noexcept { return bytes_ == other.bytes_; }
    bool operator!=(const Guid& other) const noexcept { return !(*this == other); }

    static GuidStatus parse(Text input, Guid& out) noexcept {
        return parse_core(input, 0, out);
    }

    // Only the string constructor distinguishes UInt32 overflow in an X
    // component. Parse and TryParse continue to report a format failure.
    static GuidStatus parse_constructor(Text input, Guid& out, bool& overflow) noexcept {
        overflow = false;
        return parse_core(input, 0, out, &overflow);
    }

    static GuidStatus parse_exact(Text input, Text format, Guid& out) noexcept {
        if (!input || !format) {
            return GuidStatus::ArgumentNull;
        }
        if (format->size() != 1 || format->front() == 0) {
            return GuidStatus::Format;
        }
        return parse_core(input, lower(format->front()), out);
    }

    static bool try_parse(Text input, Guid& out) noexcept {
        return commit_try(parse(input, out), out);
    }

    static bool try_parse_exact(Text input, Text format, Guid& out) noexcept {
        return commit_try(parse_exact(input, format, out), out);
    }

    // Length in UTF-16 units excludes a terminator. Validate before writing.
    GuidStatus try_format(std::u16string_view format, char16_t* dest, size_t capacity,
                          size_t& written) const noexcept {
        written = 0;
        const char16_t spec = format.empty() ? u'd' : lower(format.front());
        const size_t size = spec == u'n' ? 32 : spec == u'd' ? 36 :
                            spec == u'b' || spec == u'p' ? 38 : spec == u'x' ? 68 : 0;
        if (format.size() > 1 || size == 0) {
            return GuidStatus::Format;
        }
        if (dest == nullptr || capacity < size) {
            return GuidStatus::DestinationTooShort;
        }
        constexpr char16_t digits[] = u"0123456789abcdef";
        if (spec == u'b' || spec == u'p' || spec == u'x') {
            dest[written++] = spec == u'p' ? u'(' : u'{';
        }
        for (size_t i = 0; i < bytes_.size(); ++i) {
            if (spec == u'x') {
                if (i == 0 || i == 4 || i == 6 || i >= 8) {
                    if (i != 0) {
                        dest[written++] = u',';
                    }
                    if (i == 8) {
                        dest[written++] = u'{';
                    }
                    dest[written++] = u'0';
                    dest[written++] = u'x';
                }
            } else if (spec != u'n' && (i == 4 || i == 6 || i == 8 || i == 10)) {
                dest[written++] = u'-';
            }
            dest[written++] = digits[bytes_[i] >> 4];
            dest[written++] = digits[bytes_[i] & 15];
        }
        if (spec == u'x') {
            dest[written++] = u'}';
        }
        if (spec == u'b' || spec == u'p' || spec == u'x') {
            dest[written++] = spec == u'p' ? u')' : u'}';
        }
        return GuidStatus::Success;
    }

private:
    Bytes bytes_{};

    static Bytes reorder(Bytes value, bool big_endian) noexcept {
        if (!big_endian) {
            std::reverse(value.begin(), value.begin() + 4);
            std::swap(value[4], value[5]);
            std::swap(value[6], value[7]);
        }
        return value;
    }

    static bool commit_try(GuidStatus status, Guid& out) noexcept {
        if (status != GuidStatus::Success) {
            out = {};
            return false;
        }
        return true;
    }

    static char16_t lower(char16_t c) noexcept {
        return c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c + 32) : c;
    }

    static bool whitespace(char16_t c) noexcept {
        return (c >= 9 && c <= 13) || c == 32 || c == 0x85 || c == 0xa0 || c == 0x1680 ||
               (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f ||
               c == 0x205f || c == 0x3000;
    }

    static void skip_space(std::u16string_view& text) noexcept {
        while (!text.empty() && whitespace(text.front())) {
            text.remove_prefix(1);
        }
    }

    static bool take(std::u16string_view& text, char16_t c) noexcept {
        if (text.empty() || lower(text.front()) != c) {
            return false;
        }
        text.remove_prefix(1);
        return true;
    }

    // The historical D parser accepts '+' and 0x on the first five numeric
    // fields. The final eight digits and all N digits must be plain hex.
    static bool number(std::u16string_view text, bool legacy, bool spaces, uint32_t& value,
                       bool* overflow = nullptr) noexcept {
        value = 0;
        if (spaces) {
            skip_space(text);
        }
        if (text.empty()) {
            return false;
        }
        if (legacy) {
            take(text, u'+');
            if (spaces) {
                skip_space(text);
            }
            if (take(text, u'0')) {
                if (spaces) {
                    skip_space(text);
                }
                take(text, u'x');
            }
        }
        for (const char16_t unit : text) {
            const char16_t c = lower(unit);
            uint32_t digit;
            if (c >= u'0' && c <= u'9') {
                digit = c - u'0';
            } else if (c >= u'a' && c <= u'f') {
                digit = c - u'a' + 10;
            } else if (spaces && whitespace(c)) {
                continue;
            } else {
                return false;
            }
            if (value > UINT32_MAX / 16) {
                if (overflow) *overflow = true;
                return false;
            }
            value = value * 16 + digit;
        }
        return true;
    }

    void store(size_t offset, size_t count, uint32_t value) noexcept {
        while (count > 0) {
            bytes_[offset + --count] = static_cast<uint8_t>(value);
            value >>= 8;
        }
    }

    bool read_fixed(std::u16string_view text, bool compact) noexcept {
        if (text.size() != (compact ? 32u : 36u)) {
            return false;
        }
        constexpr size_t widths[] = {4, 2, 2, 2, 2, 4};
        size_t offset = 0;
        for (size_t width : widths) {
            if (!compact && offset != 0 && offset != 12 && !take(text, u'-')) {
                return false;
            }
            uint32_t value;
            if (!number(text.substr(0, width * 2), !compact && offset != 12, false, value)) {
                return false;
            }
            store(offset, width, value);
            text.remove_prefix(width * 2);
            offset += width;
        }
        return true;
    }

    // X removes whitespace throughout. Scan once without allocating a copy.
    // Its second and third integers narrow to 16 bits after a 32-bit parse.
    bool read_x(std::u16string_view text, bool* overflow) noexcept {
        const auto consume = [&](char16_t c) {
            skip_space(text);
            return take(text, c);
        };
        if (!consume(u'{')) {
            return false;
        }
        for (size_t offset = 0; offset < 16;) {
            if ((offset == 8 && !consume(u'{')) || !consume(u'0') || !consume(u'x')) {
                return false;
            }
            const size_t end = text.find(offset == 15 ? u'}' : u',');
            uint32_t value;
            if (end == text.npos || !number(text.substr(0, end), true, true, value, overflow) ||
                (offset >= 8 && value > 255)) {
                return false;
            }
            const size_t width = offset == 0 ? 4 : offset < 8 ? 2 : 1;
            store(offset, width, value);
            offset += width;
            text.remove_prefix(end + 1);
        }
        return consume(u'}') && text.empty();
    }

    static GuidStatus parse_core(Text input, char16_t spec, Guid& out, bool* overflow = nullptr) noexcept {
        if (!input) {
            return GuidStatus::ArgumentNull;
        }
        auto text = *input;
        skip_space(text);
        while (!text.empty() && whitespace(text.back())) {
            text.remove_suffix(1);
        }
        if (text.size() < 32) {
            return GuidStatus::Format;
        }
        if (spec == 0) {
            spec = text.front() == u'{' ? (text.size() == 38 ? u'b' : u'x') :
                   text.front() == u'(' ? u'p' : text.size() == 32 ? u'n' : u'd';
        }
        if (spec == u'b' || spec == u'p') {
            if (text.size() != 38 || text.front() != (spec == u'b' ? u'{' : u'(') ||
                text.back() != (spec == u'b' ? u'}' : u')')) {
                return GuidStatus::Format;
            }
            text.remove_prefix(1);
            text.remove_suffix(1);
            spec = u'd';
        }
        Guid candidate;
        const bool valid = spec == u'x' ? candidate.read_x(text, overflow) :
                           (spec == u'n' || spec == u'd') && candidate.read_fixed(text, spec == u'n');
        if (!valid) {
            return GuidStatus::Format;
        }
        out = candidate;
        return GuidStatus::Success;
    }
};

}  // namespace novaclr::bcl::net10

#endif
