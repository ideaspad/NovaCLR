#include "bcl/net10/uri/uri.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <utility>
#include <vector>

namespace novaclr::bcl::net10 {
namespace {

using View = std::string_view;
constexpr auto missing = View::npos;

bool alpha(char c) {
    return ('A' <= c && c <= 'Z') || ('a' <= c && c <= 'z');
}

bool digit(char c) {
    return '0' <= c && c <= '9';
}

char lower(char c) {
    return 'A' <= c && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}

int hex(char c) {
    if (digit(c)) {
        return c - '0';
    }
    const auto x = lower(c);
    return 'a' <= x && x <= 'f' ? x - 'a' + 10 : -1;
}

bool unreserved(char c) {
    return alpha(c) || digit(c) || View("-._~").find(c) != missing;
}

// Convert well-formed UTF-16 before escaping. This component intentionally
// leaves malformed surrogate recovery and overlong input to a wider adapter.
UriStatus convert(std::u16string_view input, std::string& bytes) {
    if (input.size() > 65519) {
        return UriStatus::Unsupported;
    }
    const auto start = input.find_first_not_of(u" \t\r\n");
    if (start == input.npos) {
        return UriStatus::Success;
    }
    input = input.substr(start, input.find_last_not_of(u" \t\r\n") - start + 1);
    for (std::size_t i = 0; i < input.size(); ++i) {
        uint32_t cp = input[i];
        if (cp >= 0xd800 && cp <= 0xdfff) {
            if (cp >= 0xdc00 || ++i == input.size() || input[i] < 0xdc00 || input[i] > 0xdfff) {
                return UriStatus::Unsupported;
            }
            cp = 0x10000 + ((cp - 0xd800) << 10) + (input[i] - 0xdc00);
        }
        if (cp < 0x80) {
            bytes.push_back(static_cast<char>(cp));
            continue;
        }
        const unsigned extra = cp < 0x800 ? 1u : cp < 0x10000 ? 2u : 3u;
        const unsigned lead = extra == 1 ? 0xc0 : extra == 2 ? 0xe0 : 0xf0;
        bytes.push_back(static_cast<char>(lead | (cp >> (6 * extra))));
        for (unsigned n = extra; n > 0; --n) {
            bytes.push_back(static_cast<char>(0x80 | ((cp >> (6 * (n - 1))) & 63)));
        }
    }
    return UriStatus::Success;
}

bool number(View part, uint32_t limit, uint32_t& result, int radix = 10) {
    if (part.empty()) {
        return false;
    }
    const auto end = part.data() + part.size();
    const auto parsed = std::from_chars(part.data(), end, result, radix);
    return parsed.ec == std::errc{} && parsed.ptr == end && result <= limit;
}

// System.Uri accepts legacy one- to four-part IPv4 forms. The last number
// occupies the remaining low octets. A failed numeric form can still be DNS.
bool ipv4(View text, std::string& result) {
    uint32_t address = 0;
    unsigned shift = 24;
    for (;;) {
        const auto dot = text.find('.');
        auto word = text.substr(0, dot);
        int radix = 10;
        if (word.size() > 1 && word.front() == '0') {
            radix = lower(word[1]) == 'x' ? 16 : 8;
            if (radix == 16) {
                word.remove_prefix(2);
            }
        }
        uint32_t value = 0;
        if (dot == missing) {
            if (!number(word, UINT32_MAX >> (24 - shift), value, radix)) {
                return false;
            }
            address |= value;
            break;
        }
        if (shift == 0 || !number(word, 255, value, radix)) {
            return false;
        }
        address |= value << shift;
        shift -= 8;
        text.remove_prefix(dot + 1);
    }
    result = std::to_string(address >> 24);
    for (int bits : {16, 8, 0}) {
        result += "." + std::to_string((address >> bits) & 255);
    }
    return true;
}

using Words = std::array<uint32_t, 8>;

bool words(View text, Words& values, std::size_t& count) {
    if (text.empty()) {
        return true;
    }
    for (;;) {
        const auto colon = text.find(':');
        const auto word = text.substr(0, colon);
        if (count == values.size() || word.size() > 4 || !number(word, 65535, values[count], 16)) {
            return false;
        }
        ++count;
        if (colon == missing) {
            return true;
        }
        text.remove_prefix(colon + 1);
    }
}

UriStatus ipv6(View text, std::string& result) {
    if (text.find_first_of(".%/") != missing) {
        return UriStatus::Unsupported;
    }
    const auto gap = text.find("::");
    Words values{}, tail{};
    std::size_t count = 0, right = 0;
    if (!words(text.substr(0, gap), values, count)) {
        return UriStatus::Format;
    }
    if (gap != missing) {
        if (!words(text.substr(gap + 2), tail, right) || count + right >= values.size()) {
            return UriStatus::Format;
        }
        std::copy_n(tail.begin(), right, values.end() - static_cast<std::ptrdiff_t>(right));
    } else if (count != values.size()) {
        return UriStatus::Format;
    }
    // Embedded IPv4 display conventions require a separate formatter.
    if (!values[0] && !values[1] && !values[2] && !values[3] && !values[4] &&
        (values[5] == 0xffff || (!values[5] && values[6]))) {
        return UriStatus::Unsupported;
    }
    std::size_t first = missing, longest = 1;
    for (std::size_t i = 0; i < values.size();) {
        const auto start = i;
        while (i < values.size() && values[i] == 0) {
            ++i;
        }
        if (i - start > longest) {
            first = start;
            longest = i - start;
        }
        ++i;
    }
    result = "[";
    for (std::size_t i = 0; i < values.size();) {
        if (i == first) {
            result += "::";
            i += longest;
            continue;
        }
        if (i && result.back() != ':') {
            result.push_back(':');
        }
        char buffer[4];
        const auto end = std::to_chars(buffer, buffer + sizeof buffer, values[i++], 16).ptr;
        result.append(buffer, end);
    }
    result.push_back(']');
    return UriStatus::Success;
}

UriStatus dns_or_ipv4(View name, std::string& result) {
    if (name.empty()) {
        return UriStatus::Format;
    }
    if (digit(name.front()) && ipv4(name, result)) {
        return UriStatus::Success;
    }
    bool label = false;
    for (char c : name) {
        if (static_cast<unsigned char>(c) >= 128) {
            return UriStatus::Unsupported;
        }
        if (c == '.') {
            if (!label) {
                return UriStatus::Format;
            }
            label = false;
        } else if (alpha(c) || digit(c) || c == '-' || c == '_') {
            label = true;
        } else {
            return UriStatus::Format;
        }
        result.push_back(lower(c));
    }
    return UriStatus::Success;
}

int escaped_byte(View text, std::size_t i) {
    if (text.size() - i >= 3 && text[i] == '%') {
        const int a = hex(text[i + 1]), b = hex(text[i + 2]);
        if (a >= 0 && b >= 0) {
            return a * 16 + b;
        }
    }
    return -1;
}

// Only complete UTF-8 scalars are re-escaped with uppercase digits. A lone
// high byte or an overlong encoding retains the input's original spelling.
std::size_t escaped_scalar(View text, std::size_t i, int lead) {
    if (lead < 0xc2 || lead > 0xf4) {
        return 0;
    }
    const std::size_t n = lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
    if (text.size() - i < n * 3) {
        return 0;
    }
    for (std::size_t j = 1; j < n; ++j) {
        const int next = escaped_byte(text, i + j * 3);
        if (next < 0x80 || next > 0xbf) {
            return 0;
        }
        if (j == 1 && ((lead == 0xe0 && next < 0xa0) || (lead == 0xed && next >= 0xa0) ||
                       (lead == 0xf0 && next < 0x90) || (lead == 0xf4 && next >= 0x90))) {
            return 0;
        }
    }
    return n;
}

void encode(std::string& result, unsigned char byte) {
    constexpr char digits[] = "0123456789ABCDEF";
    result.push_back('%');
    result.push_back(digits[byte >> 4]);
    result.push_back(digits[byte & 15]);
}

std::string escape(View text, View extra) {
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        const int escaped = escaped_byte(text, i);
        if (escaped >= 0) {
            // Decode only unreserved ASCII. Reserved delimiters must remain
            // escaped so they cannot change the structure of the URI.
            const auto n = escaped_scalar(text, i, escaped);
            if (n) {
                for (std::size_t j = 0; j < n; ++j) {
                    encode(result, static_cast<unsigned char>(escaped_byte(text, i + j * 3)));
                }
                i += 3 * (n - 1);
            } else if (escaped < 128 && unreserved(static_cast<char>(escaped))) {
                result.push_back(static_cast<char>(escaped));
            } else {
                result.append(text.substr(i, 3));
            }
            i += 2;
        } else if (unreserved(c) || View("!$&'()*+,;=:").find(c) != missing ||
                   extra.find(c) != missing) {
            result.push_back(c);
        } else {
            encode(result, static_cast<unsigned char>(c));
        }
    }
    return result;
}

std::string path(View text) {
    auto escaped = escape(text, "/\\@[]");
    std::replace(escaped.begin(), escaped.end(), '\\', '/');
    View rest = escaped;
    if (!rest.empty() && rest.front() == '/') {
        rest.remove_prefix(1);
    }
    std::vector<View> segments;
    for (;;) {
        const auto end = rest.find('/');
        const auto segment = rest.substr(0, end);
        if (segment == ".." || segment == ".") {
            if (segment == ".." && !segments.empty()) {
                segments.pop_back();
            }
            if (end == missing) {
                segments.emplace_back();
            }
        } else {
            // Preserve empty segments. A double slash is distinct from '/'.
            segments.push_back(segment);
        }
        if (end == missing) {
            break;
        }
        rest.remove_prefix(end + 1);
    }
    std::string normalized;
    for (auto segment : segments) {
        normalized.push_back('/');
        normalized.append(segment);
    }
    return normalized;
}

bool scheme_name(View text) {
    return !text.empty() && alpha(text.front()) &&
        std::all_of(text.begin() + 1, text.end(), [](char c) {
            return alpha(c) || digit(c) || c == '+' || c == '-' || c == '.';
        });
}

uint16_t default_port(View scheme) {
    return scheme == "https" ? 443 : 80;
}

}  // namespace

bool HttpUri::is_default_port() const {
    return port_ == default_port(scheme_);
}

std::string HttpUri::authority() const {
    return is_default_port() ? host_ : host_ + ":" + std::to_string(port_);
}

std::string HttpUri::origin() const {
    return scheme_ + "://" + (has_user_info_ ? user_info_ + "@" : "") + authority();
}

std::string HttpUri::absolute_uri() const {
    return origin() + path_and_query() + fragment_;
}

void HttpUri::set_tail(View text) {
    const auto hash = text.find('#');
    if (hash != missing) {
        fragment_ = escape(text.substr(hash), "/@[]?#");
        text = text.substr(0, hash);
    }
    const auto question = text.find('?');
    if (question != missing) {
        query_ = escape(text.substr(question), "/@[]?");
        text = text.substr(0, question);
    }
    path_ = path(text);
}

UriStatus HttpUri::absolute(View text, HttpUri& result) {
    const auto colon = text.find(':');
    if (colon == missing || !scheme_name(text.substr(0, colon))) {
        return UriStatus::Format;
    }
    HttpUri value;
    value.scheme_ = text.substr(0, colon);
    std::transform(value.scheme_.begin(), value.scheme_.end(), value.scheme_.begin(), lower);
    if (value.scheme_ != "http" && value.scheme_ != "https") {
        return UriStatus::Unsupported;
    }
    text.remove_prefix(colon + 1);
    if (text.substr(0, 2) != "//") {
        return UriStatus::Format;
    }
    text.remove_prefix(2);
    auto authority = text.substr(0, text.find_first_of("/?#"));
    text.remove_prefix(authority.size());
    const auto at = authority.find('@');
    if (at != missing) {
        value.has_user_info_ = true;
        value.user_info_ = escape(authority.substr(0, at), "");
        authority.remove_prefix(at + 1);
    }
    View port;
    if (!authority.empty() && authority.front() == '[') {
        const auto close = authority.find(']');
        if (close == missing) {
            return UriStatus::Format;
        }
        const auto status = ipv6(authority.substr(1, close - 1), value.host_);
        if (status != UriStatus::Success) {
            return status;
        }
        const auto suffix = authority.substr(close + 1);
        if (!suffix.empty() && suffix.front() != ':') {
            // A bracket terminates the literal. System.Uri treats adjacent
            // non-port text as the first path component.
            text = View(suffix.data(), suffix.size() + text.size());
        } else if (!suffix.empty()) {
            port = suffix.substr(1);
        }
    } else {
        const auto separator = authority.find(':');
        const auto status = dns_or_ipv4(authority.substr(0, separator), value.host_);
        if (status != UriStatus::Success) {
            return status;
        }
        if (separator != missing) {
            port = authority.substr(separator + 1);
        }
    }
    uint32_t parsed = default_port(value.scheme_);
    if (!port.empty() && !number(port, 65535, parsed)) {
        return UriStatus::Format;
    }
    value.port_ = static_cast<uint16_t>(parsed);
    value.set_tail(text);
    result = std::move(value);
    return UriStatus::Success;
}

UriStatus HttpUri::parse(Text text, HttpUri& result) {
    if (!text) {
        return UriStatus::ArgumentNull;
    }
    std::string bytes;
    const auto status = convert(*text, bytes);
    return status == UriStatus::Success ? absolute(bytes, result) : status;
}

UriStatus HttpUri::resolve(const HttpUri& base, Text relative, HttpUri& result) {
    if (base.scheme_.empty()) {
        return UriStatus::Unsupported;
    }
    std::string bytes;
    const auto status = convert(relative.value_or(u""), bytes);
    if (status != UriStatus::Success) {
        return status;
    }
    if (bytes.empty()) {
        HttpUri copy = base;
        result = std::move(copy);
        return UriStatus::Success;
    }
    const auto colon = bytes.find(':');
    if (colon != missing && scheme_name(View(bytes).substr(0, colon))) {
        return absolute(bytes, result);
    }
    if (bytes.compare(0, 2, "//") == 0) {
        return absolute(base.scheme_ + ":" + bytes, result);
    }
    auto merged = base.origin();
    if (bytes.front() == '#') {
        merged += base.path_and_query();
    } else if (bytes.front() == '?') {
        merged += base.path_;
    } else if (bytes.front() != '/' && bytes.front() != '\\') {
        merged.append(base.path_, 0, base.path_.rfind('/') + 1);
    }
    merged += bytes;
    return absolute(merged, result);
}

std::optional<HttpUri> HttpUri::try_create(Text text) {
    HttpUri value;
    if (parse(text, value) != UriStatus::Success) {
        return std::nullopt;
    }
    return value;
}

std::optional<HttpUri> HttpUri::try_create(const HttpUri& base, Text relative) {
    // Unlike the constructor, TryCreate(base, null, out _) returns false.
    HttpUri value;
    if (!relative || resolve(base, relative, value) != UriStatus::Success) {
        return std::nullopt;
    }
    return value;
}

}  // namespace novaclr::bcl::net10
