#include "vm/typed/uri_value.h"

#include "bcl/net10/encoding/utf8.h"
#include "metadata/utf8.h"
#include "vm/typed/appdomain.h"
#include "vm/typed/binary.h"
#include "vm/typed/guid_value.h"
#include "vm/typed/date_value.h"
#include "vm/typed/attribute_bind.h"
#include "vm/typed/io_record.h"
#include "vm/typed/rune.h"
#include "vm/typed/exception_catalog.h"
#include "vm/typed/network_option.h"
#include "vm/typed/service_option.h"
#include "vm/typed/strings.h"
#include "vm/typed/socket_projection.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <iterator>
#include <utility>

namespace novaclr::vm::typed {
namespace {

using bcl::net10::HttpUri;
using bcl::net10::UriStatus;
using Text = std::u16string_view;
using View = std::string_view;
enum class Op : uint32_t {
    Create, CreateKind, Combine, CombineUri, Scheme, Host, Authority, Port, Absolute, Path,
    Query, Fragment, PathQuery, Dns, Idn, User, Default, Loopback, IsFile, IsUnc, IsAbsolute,
    HostType, Original, UserEscaped, Segments, LocalPath, Left, Equal, NotEqual, Equals, Hash,
    Display, CheckScheme, IsHex, FromHex, HexEscape, HexEncoding, EscapeData, UnescapeData, IsBase, MakeRelative,
    CheckHost, Components, Compare, BuilderNew, BuilderString, BuilderSource, BuilderParts, BuilderUri,
    Password, SetScheme, SetHost, SetPort, SetPath, SetQuery, SetFragment, SetUser, SetPassword,
    TryKind, TryString, TryUri, WellFormed, WellFormedOriginal, HexUnescape, EscapeUri, RelativeString,
    CreateEscaped, CombineEscaped
};

constexpr Type uri{Kind::Uri}, text{Kind::String}, integer{Kind::I32};
struct Property {
    View name;
    Op op;
    uint8_t sig;
};
constexpr Property properties[] = {
    {"Scheme", Op::Scheme, 14}, {"Host", Op::Host, 14}, {"Authority", Op::Authority, 14},
    {"AbsoluteUri", Op::Absolute, 14}, {"AbsolutePath", Op::Path, 14},
    {"PathAndQuery", Op::PathQuery, 14}, {"Query", Op::Query, 14}, {"Fragment", Op::Fragment, 14},
    {"Port", Op::Port, 8}, {"UserInfo", Op::User, 14}, {"OriginalString", Op::Original, 14},
    {"IsDefaultPort", Op::Default, 2}, {"IsAbsoluteUri", Op::IsAbsolute, 2}, {"IsFile", Op::IsFile, 2},
    {"IsUnc", Op::IsUnc, 2}, {"UserEscaped", Op::UserEscaped, 2}, {"IsLoopback", Op::Loopback, 2},
    {"DnsSafeHost", Op::Dns, 14}, {"IdnHost", Op::Idn, 14}, {"LocalPath", Op::LocalPath, 14}
};

bool alpha(uint32_t c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

bool digit(uint32_t c) {
    return c >= '0' && c <= '9';
}

int hex(uint32_t c) {
    if (digit(c)) return static_cast<int>(c - '0');
    c |= 32u;
    return c >= 'a' && c <= 'f' ? static_cast<int>(c - 'a' + 10) : -1;
}

void encode(std::string& out, uint32_t byte, bool lowercase = false) {
    const auto* digits = lowercase ? "0123456789abcdef" : "0123456789ABCDEF";
    out.push_back('%');
    out.push_back(digits[byte >> 4]);
    out.push_back(digits[byte & 15]);
}

enum class EscapeMode { Data, Path, Uri, Serialization };

std::string escape_data(Text value, EscapeMode mode = EscapeMode::Data) {
    if (value.size() > 65519) throw StorageError{5, "URI escape input limit"};
    const bool path = mode == EscapeMode::Path;
    const bool full = mode == EscapeMode::Uri || mode == EscapeMode::Serialization;
    std::string output;
    for (size_t i = 0; i < value.size(); ++i) {
        uint32_t cp = value[i];
        if (cp >= 0xd800 && cp <= 0xdfff) {
            if (cp >= 0xdc00 || ++i == value.size() || value[i] < 0xdc00 || value[i] > 0xdfff)
                throw StorageError{5, "unsupported URI surrogate"};
            cp = 0x10000 + (cp - 0xd800) * 1024 + value[i] - 0xdc00;
        }
        if (path && cp == '\\') cp = '/';
        if ((path || mode == EscapeMode::Serialization) && cp == '%' && i + 2 < value.size() &&
            hex(value[i + 1]) >= 0 && hex(value[i + 2]) >= 0) {
            output.push_back('%');
        } else if (alpha(cp) || digit(cp) || cp == '-' || cp == '.' || cp == '_' || cp == '~' ||
                   (path && cp < 128 && View("!$&'()*+,;=:@/[]").find(static_cast<char>(cp)) != View::npos) ||
                   (full && cp < 128 && View("!$&'()*+,;=:@/[]?#").find(static_cast<char>(cp)) != View::npos)) {
            output.push_back(static_cast<char>(cp));
        } else if (cp < 128) {
            encode(output, cp);
        } else {
            const auto extra = cp < 2048 ? 1u : cp < 65536 ? 2u : 3u;
            encode(output, (extra == 1 ? 0xc0 : extra == 2 ? 0xe0 : 0xf0) | (cp >> (6 * extra)));
            for (auto n = extra; n; --n) encode(output, 0x80 | ((cp >> (6 * (n - 1))) & 63));
        }
    }
    return output;
}


// The HTTP value model stores escaped ASCII. With dontEscape enabled, .NET
// preserves literal spaces, malformed escapes and Unicode in AbsoluteUri.
// Reject these inputs rather than exposing the parser's re-escaped spelling.
bool preescaped_ascii(Text input) {
    for (size_t i = 0; i < input.size(); ++i) {
        const auto c = input[i];
        if (c == '%') {
            if (i + 2 >= input.size() || hex(input[i + 1]) < 0 || hex(input[i + 1]) > 7 ||
                hex(input[i + 2]) < 0) return false;
            i += 2;
        } else if (!alpha(c) && !digit(c) && Text(u"-._~!$&'()*+,;=:@/[]?#").find(c) == Text::npos) {
            return false;
        }
    }
    return true;
}

std::string unescape(View value, bool display, bool user_escaped = false) {
    std::string output;
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%' && i + 2 < value.size()) {
            const auto a = hex(value[i + 1]), b = hex(value[i + 2]);
            if (a >= 0 && b >= 0) {
                const auto v = static_cast<char>(16 * a + b);
                if (!display || (user_escaped && View("?#%").find(v) == View::npos) ||
                    (static_cast<unsigned char>(v) >= 32 && v != 127 &&
                                 View(":/?#[]@!$&'()*+,;=%\\").find(v) == View::npos)) {
                    output.push_back(v);
                    i += 2;
                    continue;
                }
            }
        }
        output.push_back(value[i]);
    }
    if (!metadata::valid_utf8(output)) throw StorageError{5, "unsupported URI UTF-8 escapes"};
    return output;
}

// A single component omits its own delimiter. Combinations and
// KeepDelimiter retain it, including the slash before the path.
std::string components(const HttpUri& value, uint32_t flags, uint32_t format) {
    constexpr uint32_t serialization = 0x80000000, keep = 0x40000000;
    if ((flags & serialization) && flags != serialization)
        throw UriFailure{"System.ArgumentOutOfRangeException", u"components"};
    if (format > 3) throw UriFailure{"System.ArgumentOutOfRangeException", u"format"};
    if (flags == serialization) flags = 127;
    if (flags & ~(keep | 511u)) throw StorageError{5, "unsupported URI components"};
    const bool delimiters = flags && (flags & (flags - 1));
    std::string result;
    if (flags & 1) {
        result += value.scheme();
        if (delimiters) result += "://";
    }
    if ((flags & 2) && !value.user_info().empty()) {
        result += value.user_info();
        if (delimiters) result.push_back('@');
    }
    if (flags & (4 | 256)) result += value.host();
    if ((flags & 128) || ((flags & 8) && !value.is_default_port())) {
        if (delimiters) result.push_back(':');
        result += std::to_string(value.port());
    }
    const auto append = [&](View part) {
        if (!part.empty()) result.append(part.substr(delimiters ? 0 : 1));
    };
    if (flags & 16) append(value.absolute_path());
    if (flags & 32) append(value.query());
    if (flags & 64) append(value.fragment());
    return format == 2 || format == 3 ? unescape(result, format == 3) : result;
}

std::string identity(const HttpUri& uri_value) {
    return uri_value.scheme() + "://" + uri_value.authority() + unescape(uri_value.path_and_query(), true);
}

uint32_t host_type(View host) {
    if (host.front() == '[') return 4;
    if (host.find_first_not_of("0123456789.") != View::npos || std::count(host.begin(), host.end(), '.') != 3)
        return 2;
    for (;;) {
        const auto dot = host.find('.');
        const auto word = host.substr(0, dot);
        if (word.empty() || word.size() > 3 || (word.size() == 3 && word > "255")) return 2;
        if (dot == View::npos) return 3;
        host.remove_prefix(dot + 1);
    }
}

bool valid_scheme(Text s) {
    return !s.empty() && alpha(s.front()) && std::all_of(s.begin(), s.end(), [](char16_t c) {
        return alpha(c) || digit(c) || c == '+' || c == '-' || c == '.';
    });
}

bool parse_ip(View input, IpValue& result);

uint32_t check_host(Text name) {
    if (name.empty() || name.size() > 32767 || name.find_first_of(u" /\\#?@\t\r\n") != Text::npos) return 0;
    const bool v6 = name.find(':') != Text::npos;
    if (v6 || digit(name.front())) {
        if (v6 && name.front() == '[' && name.back() != ']') return 0;
        std::string literal;
        for (const auto c : name) literal.push_back(c < 128 ? static_cast<char>(c) : '?');
        IpValue value;
        if (parse_ip(literal, value)) return value.ipv6 ? 4 : 3;
    }
    if (v6) {
        return 0;
    }
    size_t label = 0;
    for (const auto c : name) {
        if (c == '.') {
            if (!label) return 0;
            label = 0;
            continue;
        }
        if (c >= 128) throw StorageError{5, "internationalized DNS label unavailable"};
        if (!alpha(c) && !digit(c) && (!label || (c != '-' && c != '_'))) return 0;
        if (++label > 63) return 0;
    }
    return 2;
}

HttpUri parse_builder(Text input) {
    HttpUri value;
    const auto status = HttpUri::parse(input, value);
    if (status == UriStatus::Format) throw StorageError{6, "System.UriFormatException"};
    if (status != UriStatus::Success) throw StorageError{5, "unsupported URI builder syntax"};
    return value;
}

uint32_t scheme_id(Text input, StringPool& strings) {
    if (input.empty()) return strings.create({});
    std::u16string name(input.substr(0, input.find(':')));
    if (!valid_scheme(name)) throw UriFailure{"System.ArgumentException", u"value"};
    for (auto& c : name) if (c >= 'A' && c <= 'Z') c = static_cast<char16_t>(c + 32);
    return strings.create(name);
}

uint32_t host_id(Text input, StringPool& strings) {
    if (input.find(':') != Text::npos && input.front() != '[')
        return strings.create(u"[" + std::u16string(input) + u"]");
    return strings.create(input);
}

uint32_t checked_port(uint32_t port) {
    if (port > 65535 && port != UINT32_MAX) throw UriFailure{"System.ArgumentOutOfRangeException", u"value"};
    return port;
}

uint32_t path_id(Text input, StringPool& strings) {
    if (input.empty()) return strings.create(u"/");
    return domain_metadata_string(strings, escape_data(input, EscapeMode::Path));
}

uint32_t prefixed(Text input, char16_t prefix, StringPool& strings) {
    if (input.empty() || input.front() == prefix) return strings.create(input);
    return strings.create(prefix + std::u16string(input));
}

bool same_origin(const HttpUri& left, const HttpUri& right) {
    return left.scheme() == right.scheme() && left.host() == right.host() && left.port() == right.port();
}

// Only the portion through the last slash of the base is a directory.
// An identical file path needs no leading "./".
std::string relative_path(View from, View to, bool protect_scheme = true) {
    if (from == to) return {};
    const auto directory = from.substr(0, from.rfind('/') + 1);
    size_t start = 0;
    for (size_t i = 0; i < directory.size() && i < to.size() && directory[i] == to[i]; ++i) {
        if (directory[i] == '/') start = i + 1;
    }
    std::string result;
    for (size_t i = start; i < directory.size(); ++i) {
        if (directory[i] == '/') result += "../";
    }
    result.append(to.substr(start));
    const auto colon = result.find(':');
    if (result.empty() || (protect_scheme && colon != View::npos && colon < result.find('/'))) result.insert(0, "./");
    return result;
}

bool relative_input(Text raw) {
    const auto first = raw.find_first_not_of(u" \t\r\n");
    if (first == Text::npos) return true;
    raw.remove_prefix(first);
    if (raw.substr(0, 2) == u"\\\\") throw StorageError{5, "file URI unavailable"};
    const auto colon = raw.find_first_of(u"/\\:?#");
    if (colon == Text::npos || raw[colon] != ':' || !colon || !alpha(raw.front())) return true;
    const auto scheme = raw.substr(0, colon);
    for (auto c : scheme) {
        if (!alpha(c) && !digit(c) && c != '.' && c != '-' && c != '+') return true;
    }
    if (scheme.size() == 1) {
        if (raw.size() > 2 && (raw[2] == '/' || raw[2] == '\\'))
            throw StorageError{5, "file URI unavailable"};
        throw StorageError{6, "System.UriFormatException"};
    }
    return (compare_char_text(scheme, u"http", true) == 0 || compare_char_text(scheme, u"https", true) == 0) &&
           raw.substr(colon + 1, 2) != u"//";
}

int escaped_byte(Text raw, size_t i) {
    if (i + 2 >= raw.size() || raw[i] != '%') return -1;
    const int hi = hex(raw[i + 1]), lo = hex(raw[i + 2]);
    return hi < 0 || lo < 0 ? -1 : hi * 16 + lo;
}

// IRI display normalization is activated by non-ASCII input or an
// escaped unreserved character. Preserve the spelling for other inputs.
std::u16string relative_display(Text raw, bool data = false, bool serialization = false) {
    bool normalize = data || serialization;
    for (size_t i = 0; i < raw.size(); ++i) {
        const int v = escaped_byte(raw, i);
        if (raw[i] >= 128 || v >= 128 || digit(v) || alpha(v) ||
            v == '-' || v == '.' || v == '_' || v == '~') {
            normalize = true;
            break;
        }
    }
    if (!normalize) return std::u16string(raw);
    std::u16string result;
    for (size_t i = 0; i < raw.size();) {
        const int v = escaped_byte(raw, i);
        if (serialization && !data && raw[i] == '%' && v < 0) {
            result += u"%25";
            ++i;
            continue;
        }
        if ((data && v >= 0 && v < 128) || (v >= 32 && v < 127 &&
            View(":/?#[]@!$&'()*+,;=%\\").find(static_cast<char>(v)) == View::npos)) {
            result.push_back(static_cast<char16_t>(v));
            i += 3;
            continue;
        }
        if (v >= 0xc2 && v <= 0xf4) {
            const size_t width = v < 0xe0 ? 2 : v < 0xf0 ? 3 : 4;
            uint32_t cp = static_cast<uint32_t>(v) & (0x7fu >> width);
            size_t j = 1;
            for (; j < width; ++j) {
                const auto next = escaped_byte(raw, i + j * 3);
                if (next < 0x80 || next > 0xbf) break;
                cp = (cp << 6) | static_cast<uint32_t>(next & 63);
            }
            if (j == width && cp >= (width == 2 ? (data ? 0x80u : 0xa0u) : width == 3 ? 0x800u : 0x10000u) &&
                cp <= 0x10ffff && (cp < 0xd800 || cp >= 0xe000)) {
                if (cp < 0x10000) {
                    result.push_back(static_cast<char16_t>(cp));
                } else {
                    cp -= 0x10000;
                    result.push_back(static_cast<char16_t>(0xd800u | (cp >> 10)));
                    result.push_back(static_cast<char16_t>(0xdc00u | (cp & 1023u)));
                }
                i += width * 3;
                continue;
            }
        }
        result.push_back(raw[i++]);
    }
    return result;
}

Text trimmed(Text input) {
    const auto first = input.find_first_not_of(u" \t\r\n");
    if (first == Text::npos) return {};
    return input.substr(first, input.find_last_not_of(u" \t\r\n") - first + 1);
}

uint32_t merged_original(const HttpUri& base, Text raw, StringPool& strings) {
    raw = trimmed(raw);
    if (raw.empty()) return domain_metadata_string(strings, unescape(base.absolute_uri(), true));
    const auto colon = raw.find(':');
    if (colon != Text::npos && valid_scheme(raw.substr(0, colon))) return strings.create(raw);
    if (raw.substr(0, 2) == u"//") {
        const auto& scheme = base.scheme();
        return strings.create(std::u16string(scheme.begin(), scheme.end()) + u":" + std::u16string(raw));
    }
    const auto prefix = components(base, 15, 1);
    std::u16string result(prefix.begin(), prefix.end());
    if (raw.front() == '#' || raw.front() == '?') {
        const auto path = raw.front() == '#' ? base.path_and_query() : base.absolute_path();
        result.append(path.begin(), path.end());
    } else if (raw.front() != '/' && raw.front() != '\\') {
        // The base directory uses its display spelling. Relative segments are
        // compressed before the unescaped query and fragment are appended.
        const auto& path = base.absolute_path();
        const auto directory = unescape(View(path).substr(0, path.rfind('/') + 1), true);
        std::u16string merged = strings.text(domain_metadata_string(strings, directory));
        const auto suffix = raw.find_first_of(u"?#");
        merged.append(raw.substr(0, suffix));
        std::replace(merged.begin(), merged.end(), u'\\', u'/');
        std::vector<Text> segments;
        Text tail(merged);
        while (!tail.empty()) {
            tail.remove_prefix(1);
            const auto next = tail.find('/');
            const auto segment = tail.substr(0, next);
            if (segment == u".." && !segments.empty()) segments.pop_back();
            if (segment != u"." && segment != u"..") segments.push_back(segment);
            else if (next == Text::npos) segments.emplace_back();
            if (next == Text::npos) break;
            tail.remove_prefix(next);
        }
        for (const auto segment : segments) {
            result.push_back('/');
            result += segment;
        }
        raw = suffix == Text::npos ? Text{} : raw.substr(suffix);
    }
    result += raw;
    if (result.size() > 65519) throw StorageError{5, "URI merge output limit"};
    return strings.create(result);
}

bool well_formed(Text raw, bool absolute) {
    if (absolute) raw = trimmed(raw);
    const auto end_host = absolute ? raw.find_first_of(u"/?#", raw.find(':') + 3) : 0;
    if (!absolute && raw.find(':') < raw.find_first_of(u"/?")) return false;
    bool fragment = false;
    for (size_t i = 0; i < raw.size(); ++i) {
        const auto c = raw[i];
        if (c == '%') {
            if (escaped_byte(raw, i) < 0) return false;
            i += 2;
        } else if (c == '#') {
            if (!absolute || fragment) return false;
            fragment = true;
        } else if (c == '[' || c == ']') {
            if (i >= end_host) return false;
        } else if (c <= 32 || c == 127 || (c >= 128 && !absolute) ||
                   Text(u"\\\"<>^`{|}").find(c) != Text::npos) {
            return false;
        }
    }
    return true;
}

// Relative inputs retain their spelling. A failed parse is distinct from
// syntax outside the set of protocols supported by this adapter.
UriStatus parse_kind(Text raw, uint32_t kind, HttpUri& result, bool& relative) {
    if (kind > 2) throw StorageError{6, "System.ArgumentException"};
    relative = false;
    if (kind != 1) {
        try {
            relative = relative_input(raw);
        } catch (const StorageError& error) {
            if (error.status == 6 && View(error.reason) == "System.UriFormatException") return UriStatus::Format;
            throw;
        }
        if (relative) return UriStatus::Success;
        if (kind == 2) return UriStatus::Format;
    } else if (raw.substr(0, 2) == u"//" || raw.substr(0, 2) == u"\\\\" ||
               (raw.size() > 2 && raw[1] == ':' && (raw[2] == '/' || raw[2] == '\\'))) {
        return UriStatus::Unsupported;
    } else if (raw.size() > 1 && raw[1] == ':') {
        return UriStatus::Format;
    }
    return HttpUri::parse(raw, result);
}

bool parse_digits(View input, uint32_t& value, int base = 10) {
    if (input.empty()) return false;
    const auto end = input.data() + input.size();
    const auto result = std::from_chars(input.data(), end, value, base);
    return result.ec == std::errc{} && result.ptr == end;
}

// A legacy IPv4 tail occupies every remaining octet. An IPv6 literal
// containing a dotted tail instead requires four decimal octets.
bool parse_ip4(View input, IpValue& result, bool embedded) {
    uint32_t packed = 0;
    for (unsigned i = 0; i < 4; ++i) {
        const auto dot = input.find('.');
        auto part = input.substr(0, dot);
        int radix = 10;
        if (part.size() > 1 && part.front() == '0') {
            if (embedded) return false;
            radix = part[1] == 'x' || part[1] == 'X' ? 16 : 8;
            if (radix == 16) part.remove_prefix(2);
        }
        uint32_t n;
        if (!parse_digits(part, n, radix)) return false;
        if (dot == View::npos) {
            if ((embedded && i != 3) || n > (UINT32_MAX >> (8 * i))) return false;
            packed |= n;
            for (unsigned j = 0; j < 4; ++j) result.octets[15 - j] = static_cast<uint8_t>(packed >> (8 * j));
            return true;
        }
        if (n > 255) return false;
        packed |= n << (24 - 8 * i);
        input.remove_prefix(dot + 1);
    }
    return false;
}

using IpWords = std::array<uint16_t, 8>;

bool parse_words(View input, IpWords& words, size_t& count, bool dotted) {
    if (input.empty()) return true;
    for (;;) {
        if (count >= 8) return false;
        const auto colon = input.find(':');
        const auto part = input.substr(0, colon);
        if (dotted && colon == View::npos && part.find('.') != View::npos) {
            IpValue v4;
            if (count > 6 || !parse_ip4(part, v4, true)) return false;
            const auto& bytes = v4.octets;
            words[count++] = static_cast<uint16_t>((bytes[12] << 8) | bytes[13]);
            words[count++] = static_cast<uint16_t>((bytes[14] << 8) | bytes[15]);
            return true;
        }
        uint32_t word;
        if (part.size() > 4 || !parse_digits(part, word, 16)) return false;
        words[count++] = static_cast<uint16_t>(word);
        if (colon == View::npos) return true;
        input.remove_prefix(colon + 1);
    }
}

bool parse_ip(View input, IpValue& result) {
    if (input.empty()) return false;
    if (input.find(':') == View::npos) return parse_ip4(input, result, false);
    if (input.front() == '[') {
        const auto bracket = input.find(']');
        if (bracket == View::npos) return false;
        const auto suffix = input.substr(bracket + 1);
        if (!suffix.empty() && suffix != ":") {
            uint32_t port;
            if (suffix.front() != ':' || !parse_digits(suffix.substr(1), port)) return false;
        }
        input = input.substr(1, bracket - 1);
    }
    const auto scope = input.find('%');
    if (scope != View::npos) {
        // An interface name would require consulting the host. Only numeric
        // interface indexes are part of this isolated projection.
        if (!parse_digits(input.substr(scope + 1), result.scope))
            throw StorageError{5, "only numeric IPv6 scopes are supported"};
        input = input.substr(0, scope);
    }
    IpWords words{}, tail{};
    size_t left = 0, right = 0;
    const auto gap = input.find("::");
    if (!parse_words(input.substr(0, gap), words, left, gap == View::npos)) return false;
    if (gap == View::npos) {
        if (left != 8) return false;
    } else {
        if (!parse_words(input.substr(gap + 2), tail, right, true) || left + right >= 8) return false;
        for (size_t i = 0; i < right; ++i) words[8 - right + i] = tail[i];
    }
    result.ipv6 = true;
    for (size_t i = 0; i < 8; ++i) {
        result.octets[2 * i] = static_cast<uint8_t>(words[i] >> 8);
        result.octets[2 * i + 1] = static_cast<uint8_t>(words[i]);
    }
    return true;
}

bool zeros(const IpValue& value, size_t length) {
    for (size_t i = 0; i < length; ++i) if (value.octets[i]) return false;
    return true;
}

bool mapped(const IpValue& value) {
    return value.ipv6 && zeros(value, 10) && value.octets[10] == 255 && value.octets[11] == 255;
}

std::string ip_text(const IpValue& value) {
    const auto& bytes = value.octets;
    std::string output;
    const auto append_v4 = [&] {
        output += std::to_string(bytes[12]);
        for (size_t i = 13; i < 16; ++i) output += "." + std::to_string(bytes[i]);
    };
    if (!value.ipv6) {
        append_v4();
        return output;
    }
    IpWords words{};
    for (size_t i = 0; i < 8; ++i)
        words[i] = static_cast<uint16_t>((bytes[2 * i] << 8) | bytes[2 * i + 1]);
    const bool dotted = words[6] != 0 && ((zeros(value, 10) && (!words[5] || words[5] == 0xffff)) ||
        (zeros(value, 8) && words[4] == 0xffff && !words[5]) ||
        ((words[4] == 0 || words[4] == 0x200) && words[5] == 0x5efe));
    const size_t limit = dotted ? 6 : 8;
    // Compress the leftmost longest run of at least two zero words.
    size_t start = limit, best = 1;
    for (size_t i = 0; i < limit;) {
        if (words[i]) { ++i; continue; }
        const auto begin = i;
        while (i < limit && !words[i]) ++i;
        if (i - begin > best) {
            start = begin;
            best = i - begin;
        }
    }
    for (size_t i = 0; i < limit;) {
        if (i == start) {
            output += "::";
            i += best;
        } else {
            if (i && output.back() != ':') output.push_back(':');
            char buffer[4];
            const auto converted = std::to_chars(buffer, buffer + sizeof buffer, words[i++], 16);
            output.append(buffer, converted.ptr);
        }
    }
    if (dotted) {
        if (output.back() != ':') output.push_back(':');
        append_v4();
    }
    if (value.scope) output += "%" + std::to_string(value.scope);
    return output;
}

// WebUtility uses form encoding. Its safe set and '+' conversion differ
// from URI component escaping. Byte overloads never transcode their input.
std::string form_bytes(View input, bool decode, bool lowercase = false) {
    std::string result;
    for (size_t i = 0; i < input.size(); ++i) {
        const auto ch = static_cast<uint8_t>(input[i]);
        if (!decode) {
            if (alpha(ch) || digit(ch) || View("!()*-._").find(input[i]) != View::npos)
                result.push_back(input[i]);
            else if (ch == ' ') result.push_back('+');
            else encode(result, ch, lowercase);
            continue;
        }
        if (ch == '%' && i + 2 < input.size()) {
            const int hi = hex(static_cast<uint8_t>(input[i + 1]));
            const int lo = hex(static_cast<uint8_t>(input[i + 2]));
            if (hi >= 0 && lo >= 0) {
                result.push_back(static_cast<char>(hi * 16 + lo));
                i += 2;
                continue;
            }
        }
        result.push_back(ch == '+' ? ' ' : input[i]);
    }
    return result;
}

Number form_url(uint32_t source, bool decode, StringPool& strings) {
    if (!source) return {Kind::String, 0};
    const Text input = strings.text(source);
    if (input.size() > 65519) throw StorageError{5, "URL input limit"};
    if (input.empty()) return {Kind::String, source};
    namespace codec = bcl::net10::encoding;
    std::u16string result;
    if (!decode) {
        std::vector<uint8_t> utf8(input.size() * 3);
        const auto encoded = codec::Encoder{}.convert(input.data(), input.size(), utf8.data(), utf8.size(), true);
        if (!encoded.completed) throw StorageError{3, "URL encoder incomplete"};
        const auto ascii = form_bytes({reinterpret_cast<const char*>(utf8.data()), encoded.written}, false);
        result.assign(ascii.begin(), ascii.end());
    } else {
        // Only escaped bytes and literal ASCII participate in UTF-8 decoding.
        // The remaining UTF-16 units, including unpaired surrogates, pass through.
        for (size_t i = 0; i < input.size();) {
            if (input[i] > 127) {
                result.push_back(input[i++]);
                continue;
            }
            std::string run;
            while (i < input.size() && input[i] <= 127) run.push_back(static_cast<char>(input[i++]));
            const auto bytes = form_bytes(run, true);
            const auto start = result.size();
            result.resize(start + bytes.size());
            const auto decoded = codec::Decoder{}.convert(reinterpret_cast<const uint8_t*>(bytes.data()),
                bytes.size(), result.data() + start, bytes.size(), true);
            if (!decoded.completed) throw StorageError{3, "URL decoder incomplete"};
            result.resize(start + decoded.written);
        }
    }
    return {Kind::String, result == input ? source : strings.create(result)};
}

// HTML 4 named character references plus apos, sorted by ordinal name.
// The table contains only the case-sensitive names recognized by WebUtility.
struct Entity {
    Text name;
    char16_t value;
};
constexpr Entity entities[] = {
    {u"AElig", 198}, {u"Aacute", 193}, {u"Acirc", 194}, {u"Agrave", 192}, {u"Alpha", 913},
    {u"Aring", 197}, {u"Atilde", 195}, {u"Auml", 196}, {u"Beta", 914}, {u"Ccedil", 199},
    {u"Chi", 935}, {u"Dagger", 8225}, {u"Delta", 916}, {u"ETH", 208}, {u"Eacute", 201},
    {u"Ecirc", 202}, {u"Egrave", 200}, {u"Epsilon", 917}, {u"Eta", 919}, {u"Euml", 203},
    {u"Gamma", 915}, {u"Iacute", 205}, {u"Icirc", 206}, {u"Igrave", 204}, {u"Iota", 921},
    {u"Iuml", 207}, {u"Kappa", 922}, {u"Lambda", 923}, {u"Mu", 924}, {u"Ntilde", 209},
    {u"Nu", 925}, {u"OElig", 338}, {u"Oacute", 211}, {u"Ocirc", 212}, {u"Ograve", 210},
    {u"Omega", 937}, {u"Omicron", 927}, {u"Oslash", 216}, {u"Otilde", 213}, {u"Ouml", 214},
    {u"Phi", 934}, {u"Pi", 928}, {u"Prime", 8243}, {u"Psi", 936}, {u"Rho", 929},
    {u"Scaron", 352}, {u"Sigma", 931}, {u"THORN", 222}, {u"Tau", 932}, {u"Theta", 920},
    {u"Uacute", 218}, {u"Ucirc", 219}, {u"Ugrave", 217}, {u"Upsilon", 933}, {u"Uuml", 220},
    {u"Xi", 926}, {u"Yacute", 221}, {u"Yuml", 376}, {u"Zeta", 918}, {u"aacute", 225},
    {u"acirc", 226}, {u"acute", 180}, {u"aelig", 230}, {u"agrave", 224}, {u"alefsym", 8501},
    {u"alpha", 945}, {u"amp", 38}, {u"and", 8743}, {u"ang", 8736}, {u"apos", 39},
    {u"aring", 229}, {u"asymp", 8776}, {u"atilde", 227}, {u"auml", 228}, {u"bdquo", 8222},
    {u"beta", 946}, {u"brvbar", 166}, {u"bull", 8226}, {u"cap", 8745}, {u"ccedil", 231},
    {u"cedil", 184}, {u"cent", 162}, {u"chi", 967}, {u"circ", 710}, {u"clubs", 9827},
    {u"cong", 8773}, {u"copy", 169}, {u"crarr", 8629}, {u"cup", 8746}, {u"curren", 164},
    {u"dArr", 8659}, {u"dagger", 8224}, {u"darr", 8595}, {u"deg", 176}, {u"delta", 948},
    {u"diams", 9830}, {u"divide", 247}, {u"eacute", 233}, {u"ecirc", 234}, {u"egrave", 232},
    {u"empty", 8709}, {u"emsp", 8195}, {u"ensp", 8194}, {u"epsilon", 949}, {u"equiv", 8801},
    {u"eta", 951}, {u"eth", 240}, {u"euml", 235}, {u"euro", 8364}, {u"exist", 8707},
    {u"fnof", 402}, {u"forall", 8704}, {u"frac12", 189}, {u"frac14", 188}, {u"frac34", 190},
    {u"frasl", 8260}, {u"gamma", 947}, {u"ge", 8805}, {u"gt", 62}, {u"hArr", 8660},
    {u"harr", 8596}, {u"hearts", 9829}, {u"hellip", 8230}, {u"iacute", 237}, {u"icirc", 238},
    {u"iexcl", 161}, {u"igrave", 236}, {u"image", 8465}, {u"infin", 8734}, {u"int", 8747},
    {u"iota", 953}, {u"iquest", 191}, {u"isin", 8712}, {u"iuml", 239}, {u"kappa", 954},
    {u"lArr", 8656}, {u"lambda", 955}, {u"lang", 9001}, {u"laquo", 171}, {u"larr", 8592},
    {u"lceil", 8968}, {u"ldquo", 8220}, {u"le", 8804}, {u"lfloor", 8970}, {u"lowast", 8727},
    {u"loz", 9674}, {u"lrm", 8206}, {u"lsaquo", 8249}, {u"lsquo", 8216}, {u"lt", 60},
    {u"macr", 175}, {u"mdash", 8212}, {u"micro", 181}, {u"middot", 183}, {u"minus", 8722},
    {u"mu", 956}, {u"nabla", 8711}, {u"nbsp", 160}, {u"ndash", 8211}, {u"ne", 8800},
    {u"ni", 8715}, {u"not", 172}, {u"notin", 8713}, {u"nsub", 8836}, {u"ntilde", 241},
    {u"nu", 957}, {u"oacute", 243}, {u"ocirc", 244}, {u"oelig", 339}, {u"ograve", 242},
    {u"oline", 8254}, {u"omega", 969}, {u"omicron", 959}, {u"oplus", 8853}, {u"or", 8744},
    {u"ordf", 170}, {u"ordm", 186}, {u"oslash", 248}, {u"otilde", 245}, {u"otimes", 8855},
    {u"ouml", 246}, {u"para", 182}, {u"part", 8706}, {u"permil", 8240}, {u"perp", 8869},
    {u"phi", 966}, {u"pi", 960}, {u"piv", 982}, {u"plusmn", 177}, {u"pound", 163},
    {u"prime", 8242}, {u"prod", 8719}, {u"prop", 8733}, {u"psi", 968}, {u"quot", 34},
    {u"rArr", 8658}, {u"radic", 8730}, {u"rang", 9002}, {u"raquo", 187}, {u"rarr", 8594},
    {u"rceil", 8969}, {u"rdquo", 8221}, {u"real", 8476}, {u"reg", 174}, {u"rfloor", 8971},
    {u"rho", 961}, {u"rlm", 8207}, {u"rsaquo", 8250}, {u"rsquo", 8217}, {u"sbquo", 8218},
    {u"scaron", 353}, {u"sdot", 8901}, {u"sect", 167}, {u"shy", 173}, {u"sigma", 963},
    {u"sigmaf", 962}, {u"sim", 8764}, {u"spades", 9824}, {u"sub", 8834}, {u"sube", 8838},
    {u"sum", 8721}, {u"sup", 8835}, {u"sup1", 185}, {u"sup2", 178}, {u"sup3", 179},
    {u"supe", 8839}, {u"szlig", 223}, {u"tau", 964}, {u"there4", 8756}, {u"theta", 952},
    {u"thetasym", 977}, {u"thinsp", 8201}, {u"thorn", 254}, {u"tilde", 732}, {u"times", 215},
    {u"trade", 8482}, {u"uArr", 8657}, {u"uacute", 250}, {u"uarr", 8593}, {u"ucirc", 251},
    {u"ugrave", 249}, {u"uml", 168}, {u"upsih", 978}, {u"upsilon", 965}, {u"uuml", 252},
    {u"weierp", 8472}, {u"xi", 958}, {u"yacute", 253}, {u"yen", 165}, {u"yuml", 255},
    {u"zeta", 950}, {u"zwj", 8205}, {u"zwnj", 8204},
};

constexpr uint32_t invalid_entity = 0x110000;

bool html_space(char16_t c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}

uint32_t html_entity(Text name) {
    if (name.empty()) return invalid_entity;
    if (name.front() != '#') {
        if (name.size() > 8) return invalid_entity;
        const auto match = std::lower_bound(std::begin(entities), std::end(entities), name,
            [](const Entity& e, Text key) { return e.name < key; });
        return match != std::end(entities) && match->name == name ? match->value : invalid_entity;
    }
    name.remove_prefix(1);
    const bool hexadecimal = !name.empty() && (name.front() == 'x' || name.front() == 'X');
    bool negative = false;
    // Decimal uses integer parsing with whitespace and sign. Hex accepts digits only.
    while (!name.empty() && !name.back()) name.remove_suffix(1);
    if (hexadecimal) {
        name.remove_prefix(1);
    } else {
        while (!name.empty() && html_space(name.front())) name.remove_prefix(1);
        while (!name.empty() && html_space(name.back())) name.remove_suffix(1);
        if (!name.empty() && (name.front() == '+' || name.front() == '-')) {
            negative = name.front() == '-';
            name.remove_prefix(1);
        }
    }
    if (name.empty()) return invalid_entity;
    const uint32_t radix = hexadecimal ? 16 : 10;
    uint32_t scalar = 0;
    for (const auto c : name) {
        const auto d = static_cast<uint32_t>(hex(c));
        if (d >= radix) return invalid_entity;
        scalar = scalar * radix + d;
        if (scalar >= invalid_entity) return invalid_entity;
    }
    if ((negative && scalar) || (scalar >= 0xd800 && scalar <= 0xdfff)) return invalid_entity;
    return scalar;
}

std::u16string html_decode(Text input) {
    std::u16string result;
    for (size_t i = 0; i < input.size();) {
        const auto c = input[i++];
        if (c != '&') {
            result.push_back(c);
            continue;
        }
        // A second ampersand restarts the scan even if the first reference was malformed.
        const auto end = input.find_first_of(u"&;", i);
        if (end == Text::npos) {
            result.append(input.substr(i - 1));
            break;
        }
        const bool terminated = input[end] == ';';
        const auto scalar = terminated ? html_entity(input.substr(i, end - i)) : invalid_entity;
        if (scalar == invalid_entity) {
            result.append(input.substr(i - 1, end - i + 1 + terminated));
        } else if (scalar < 0x10000) {
            result.push_back(static_cast<char16_t>(scalar));
        } else {
            result.push_back(static_cast<char16_t>(0xd800 + ((scalar - 0x10000) >> 10)));
            result.push_back(static_cast<char16_t>(0xdc00 + (scalar & 1023)));
        }
        i = end + terminated;
    }
    return result;
}

std::u16string html_encode(Text input) {
    std::u16string result;
    for (size_t i = 0; i < input.size(); ++i) {
        uint32_t c = input[i];
        switch (c) {
        case '<': result += u"&lt;"; continue;
        case '>': result += u"&gt;"; continue;
        case '&': result += u"&amp;"; continue;
        case '"': result += u"&quot;"; continue;
        case '\'': result += u"&#39;"; continue;
        }
        if (c >= 0xd800 && c <= 0xdfff) {
            if (c > 0xdbff || i + 1 == input.size() || input[i + 1] < 0xdc00 || input[i + 1] > 0xdfff) {
                result.push_back(u'\ufffd');
                continue;
            }
            c = 0x10000 + ((c - 0xd800) << 10) + input[++i] - 0xdc00;
        } else if (c < 160 || c > 255) {
            result.push_back(static_cast<char16_t>(c));
            continue;
        }
        char buffer[10];
        const auto end = std::to_chars(buffer, buffer + sizeof(buffer), c).ptr;
        result += u"&#";
        result.append(buffer, end);
        result.push_back(';');
    }
    return result;
}

Number html_text(uint32_t source, bool decode, StringPool& strings) {
    if (!source) return {Kind::String, 0};
    const Text input = strings.text(source);
    if (input.size() > 65519) throw StorageError{5, "HTML input limit"};
    if (decode && input.find('&') == Text::npos) return {Kind::String, source};
    const auto result = decode ? html_decode(input) : html_encode(input);
    return {Kind::String, !decode && result == input ? source : strings.create(result)};
}

#include "vm/typed/http_utility.inc"

// Only inert configuration is exposed. No handler opens a connection or
// performs authentication. Property signatures are exact CLI element types.
namespace config {
using namespace network_option;

struct Member {
    uint32_t owner;
    View name;
    uint8_t slot, signature;
    uint32_t initial;
    const char16_t* literal = nullptr;
    bool read_only = false;
};

constexpr Member members[] = {
    {Cache, "NoCache", 0, 2, 0},
    {Cache, "NoStore", 1, 2, 0},
    {Cache, "MaxStale", 2, 2, 0},
    {Cache, "NoTransform", 3, 2, 0},
    {Cache, "OnlyIfCached", 4, 2, 0},
    {Cache, "Public", 5, 2, 0},
    {Cache, "Private", 6, 2, 0},
    {Cache, "MustRevalidate", 7, 2, 0},
    {Cache, "ProxyRevalidate", 8, 2, 0},
    {ClientSsl, "AllowRenegotiation", 0, 2, 1},
    {ClientSsl, "AllowTlsResume", 1, 2, 1},
    {ClientSsl, "AllowRsaPssPadding", 2, 2, 1},
    {ClientSsl, "AllowRsaPkcs1Padding", 3, 2, 1},
    {ClientSsl, "TargetHost", 4, 14, 0},
    {ServerSsl, "AllowRenegotiation", 0, 2, 0},
    {ServerSsl, "AllowTlsResume", 1, 2, 1},
    {ServerSsl, "AllowRsaPssPadding", 2, 2, 1},
    {ServerSsl, "AllowRsaPkcs1Padding", 3, 2, 1},
    {ServerSsl, "ClientCertificateRequired", 4, 2, 0},
    {ClientAuth, "Package", 0, 14, 0, u"Negotiate"},
    {ClientAuth, "TargetName", 1, 14, 0},
    {ClientAuth, "RequireMutualAuthentication", 2, 2, 0},
    {ServerAuth, "Package", 0, 14, 0, u"Negotiate"},
    {Deflate, "ClientMaxWindowBits", 0, 8, 15},
    {Deflate, "ServerMaxWindowBits", 1, 8, 15},
    {Deflate, "ClientContextTakeover", 2, 2, 1},
    {Deflate, "ServerContextTakeover", 3, 2, 1},
    {Creation, "IsServer", 0, 2, 0},
    {Creation, "SubProtocol", 1, 14, 0},
    {HostEntry, "HostName", 0, 14, 0},
    {Jar, "Capacity", 0, 8, 300},
    {Jar, "PerDomainCapacity", 1, 8, 20},
    {Jar, "MaxCookieSize", 2, 8, 4096},
    {Jar, "Count", 3, 8, 0, nullptr, true},
    {CookieValue, "Comment", 0, 14, 0, u""},
    {CookieValue, "Domain", 1, 14, 0, u""},
    {CookieValue, "Path", 2, 14, 0, u""},
    {CookieValue, "Value", 3, 14, 0, u""},
    {CookieValue, "Discard", 4, 2, 0},
    {CookieValue, "HttpOnly", 5, 2, 0},
    {CookieValue, "Secure", 6, 2, 0},
    {CookieValue, "Version", 7, 8, 0},
    {Reply, "ReasonPhrase", 0, 14, 0, u"OK"},
    {Reply, "IsSuccessStatusCode", 1, 2, 1, nullptr, true},
    {HttpClientConfig, "UseCookies", 0, 2, 1},
    {HttpClientConfig, "UseProxy", 1, 2, 1},
    {HttpClientConfig, "PreAuthenticate", 2, 2, 0},
    {HttpClientConfig, "AllowAutoRedirect", 3, 2, 1},
    {HttpClientConfig, "MaxAutomaticRedirections", 4, 8, 50},
    {HttpClientConfig, "MaxConnectionsPerServer", 5, 8, 2147483647},
    {HttpClientConfig, "MaxResponseHeadersLength", 6, 8, 64},
    {HttpClientConfig, "SupportsAutomaticDecompression", 7, 2, 1, nullptr, true},
    {HttpClientConfig, "SupportsProxy", 8, 2, 1, nullptr, true},
    {HttpClientConfig, "SupportsRedirectConfiguration", 9, 2, 1, nullptr, true},
    {SocketsConfig, "UseCookies", 0, 2, 1},
    {SocketsConfig, "UseProxy", 1, 2, 1},
    {SocketsConfig, "PreAuthenticate", 2, 2, 0},
    {SocketsConfig, "AllowAutoRedirect", 3, 2, 1},
    {SocketsConfig, "MaxAutomaticRedirections", 4, 8, 50},
    {SocketsConfig, "MaxConnectionsPerServer", 5, 8, 2147483647},
    {SocketsConfig, "MaxResponseHeadersLength", 6, 8, 64},
    {SocketsConfig, "MaxResponseDrainSize", 7, 8, 1048576},
    {SocketsConfig, "InitialHttp2StreamWindowSize", 8, 8, 65535},
    {SocketsConfig, "EnableMultipleHttp2Connections", 9, 2, 0},
    {SocketsConfig, "EnableMultipleHttp3Connections", 10, 2, 0},
    {SocketEvent, "BytesTransferred", 0, 8, 0, nullptr, true},
    {SocketEvent, "Count", 1, 8, 0, nullptr, true},
    {SocketEvent, "Offset", 2, 8, 0, nullptr, true},
    {SocketEvent, "DisconnectReuseSocket", 3, 2, 0},
    {SocketEvent, "SendPacketsSendSize", 4, 8, 0},
    {MimeContent, "Boundary", 0, 14, 0},
    {MimeContent, "CharSet", 1, 14, 0},
    {MimeDisposition, "DispositionType", 0, 14, 0, u"attachment"},
    {MimeDisposition, "Inline", 1, 2, 0},
    {MimeDisposition, "FileName", 2, 14, 0},
    {MimeDisposition, "Size", 3, 10, UINT32_MAX},
    {MailDraft, "Body", 0, 14, 0, u""},
    {MailDraft, "IsBodyHtml", 1, 2, 0},
};

constexpr uint32_t read_base = 0x100, write_base = 0x200;
static_assert(std::size(members) <= write_base - read_base);

}  // namespace config

#include "vm/typed/service_bind.inc"

constexpr uint32_t option_operation_flag = 0x100000u;
enum class OptionOp : uint32_t { New, First, Second, Local, SetFirst, SetSecond, SetLocal };

#include "vm/typed/network_data.inc"

#include "vm/typed/mail_bind.inc"

#include "vm/typed/http_record_bind.inc"
#include "vm/typed/http_content_bind.inc"
#include "vm/typed/http_list_bind.inc"
#include "vm/typed/http_values_bind.inc"
#include "vm/typed/cookie_bind.inc"

bool bind_option(const BindingRequest& request, Call& result) {
    using namespace network_option;
    if ((request.parent & 7u) != 1) return false;
    const auto kind = network_option::identity(request.module, request.parent >> 3);
    if (!kind) return false;
    if (network_data::bind(request, result, kind)) return true;
    if (kind >= PacketElement && kind <= CacheSettings) return false;
    if (http_body::bind(request, kind, result)) return true;
    if (cookie_data::bind(request, kind, result)) return true;
    if (http_record::bind(request, kind, result)) return true;
    if (http_owner(kind)) return false;
    constexpr Type ip{Kind::IPAddress}, wide{Kind::I64};
    auto shape = request.shape;
    const auto name = request.name;
    const auto bind = [&](OptionOp op, Type output, std::initializer_list<Type> inputs) {
        result = {{output, inputs, true}, {Kind::IoRecord, kind}, request.token,
                  op == OptionOp::New ? Builtin::IPAddressCtor : Builtin::Uri,
                  ip_operation_flag | option_operation_flag | static_cast<uint32_t>(op)};
        return true;
    };
    const auto address = [&]() {
        uint32_t token = 0;
        return shape.take({0x12}) && shape.type_ref(token) &&
            assembly_type_ref(request.module, token & 0xffffffu, "IPAddress", "System.Net",
                              exception_catalog::Scope::NetPrimitives);
    };
    if (kind >= network_option::Cache) {
        if (name == ".ctor") {
            if (shape.end({0x20, 0, 1})) return bind(OptionOp::New, {}, {});
            if (kind == SocketEvent)
                return shape.end({0x20, 1, 1, 2}) && bind(OptionOp::New, {}, {integer});
            if (kind != Jar) return false;
            if (shape.end({0x20, 1, 1, 8})) return bind(OptionOp::New, {}, {integer});
            return shape.end({0x20, 3, 1, 8, 8, 8}) && bind(OptionOp::New, {}, {integer, integer, integer});
        }
        const bool write = name.substr(0, 4) == "set_";
        if (write ? !shape.take({0x20, 1, 1}) : name.substr(0, 4) != "get_" || !shape.take({0x20, 0}))
            return false;
        for (uint32_t i = 0; i < std::size(config::members); ++i) {
            const auto& member = config::members[i];
            if (member.owner != kind || member.name != name.substr(4)) continue;
            if ((write && member.read_only) || !shape.end({member.signature})) return false;
            const auto type = member.signature == 14 ? text : member.signature == 10 ? wide : integer;
            if (write) return bind(static_cast<OptionOp>(config::write_base + i), {}, {type});
            return bind(static_cast<OptionOp>(config::read_base + i), type, {});
        }
        return false;
    }
    if (name == ".ctor") {
        if (kind == Linger)
            return shape.end({0x20, 2, 1, 2, 8}) && bind(OptionOp::New, {}, {integer, integer});
        if (kind == Ping) {
            if (shape.end({0x20, 0, 1})) return bind(OptionOp::New, {}, {});
            return shape.end({0x20, 2, 1, 8, 2}) && bind(OptionOp::New, {}, {integer, integer});
        }
        if (kind == Product || kind == Authentication || kind == NameValue) {
            if (shape.end({0x20, 1, 1, 14})) return bind(OptionOp::New, {}, {text});
            return shape.end({0x20, 2, 1, 14, 14}) && bind(OptionOp::New, {}, {text, text});
        }
        if (shape.take({0x20, 1, 1})) return address() && shape.end() && bind(OptionOp::New, {}, {ip});
        if (!shape.take({0x20, 2, 1}) || !address()) return false;
        if (kind == Multicast6) return shape.end({10}) && bind(OptionOp::New, {}, {ip, wide});
        if (shape.end({8})) return bind(OptionOp::New, {}, {ip, integer});
        return address() && shape.end() && bind(OptionOp::New, {}, {ip, ip});
    }

    const bool setter = name.substr(0, 4) == "set_";
    if (setter ? !shape.take({0x20, 1, 1}) : name.substr(0, 4) != "get_" || !shape.take({0x20, 0}))
        return false;
    const auto property = name.substr(4);
    const auto field = [&](OptionOp get, OptionOp set, Type type) {
        return setter ? bind(set, {}, {type}) : bind(get, type, {});
    };
    if (kind == Linger || kind == Ping) {
        if (property == (kind == Linger ? "Enabled" : "Ttl"))
            return shape.end({static_cast<uint8_t>(kind == Linger ? 2 : 8)}) &&
                field(OptionOp::First, OptionOp::SetFirst, integer);
        return property == (kind == Linger ? "LingerTime" : "DontFragment") &&
            shape.end({static_cast<uint8_t>(kind == Linger ? 8 : 2)}) &&
            field(OptionOp::Second, OptionOp::SetSecond, integer);
    }
    if (kind == Multicast || kind == Multicast6) {
        if (property == "Group") return address() && shape.end() && field(OptionOp::First, OptionOp::SetFirst, ip);
        if (property == "LocalAddress") return kind == Multicast && address() && shape.end() &&
            field(OptionOp::Local, OptionOp::SetLocal, ip);
        return property == "InterfaceIndex" && shape.end({static_cast<uint8_t>(kind == Multicast ? 8 : 10)}) &&
            field(OptionOp::Second, OptionOp::SetSecond, kind == Multicast ? integer : wide);
    }
    if (!shape.end({14})) return false;
    if (property == (kind == Authentication ? "Scheme" : "Name"))
        return !setter && bind(OptionOp::First, text, {});
    const auto second = kind == Authentication ? "Parameter" : kind == Product ? "Version" : "Value";
    return property == second && (!setter || kind == NameValue) &&
        field(OptionOp::Second, OptionOp::SetSecond, text);
}

void check_header_value(Text value, bool name_value) {
    if (value.find_first_of(u"\r\n") != Text::npos || (name_value && !value.empty() &&
        (html_space(value.front()) || html_space(value.back())))) throw UriFailure{"System.FormatException", {}};
}

bool http_token(Text value) {
    for (auto c : value)
        if (!alpha(c) && !digit(c) && Text(u"!#$%&'*+-.^_`|~").find(c) == Text::npos) return false;
    return !value.empty();
}

constexpr uint32_t method_operation_flag = 0x80000u;
constexpr struct { View getter; Text spelling; } http_methods[] = {
    {"get_Get", u"GET"}, {"get_Put", u"PUT"}, {"get_Post", u"POST"}, {"get_Delete", u"DELETE"},
    {"get_Head", u"HEAD"}, {"get_Options", u"OPTIONS"}, {"get_Trace", u"TRACE"},
    {"get_Patch", u"PATCH"}, {"get_Connect", u"CONNECT"}, {"get_Query", u"QUERY"}
};
enum class MethodOp : uint32_t { New, Parse, Value, Hash, Equals, Equal, NotEqual, Standard };

bool bind_http_method(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 1) return false;
    const auto method_ref = [&](uint32_t row) {
        return assembly_type_ref(request.module, row, "HttpMethod", "System.Net.Http",
            "System.Net.Http, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
    };
    if (!method_ref(request.parent >> 3)) return false;
    auto shape = request.shape;
    const auto method = [&] {
        uint32_t token = 0;
        return shape.take({0x12}) && shape.type_ref(token) && method_ref(token & 0xffffff);
    };
    constexpr Type type{Kind::HttpMethod};
    const auto bind = [&](MethodOp op, Type output, std::initializer_list<Type> input, bool instance) {
        result = {{output, input, instance}, instance ? type : Type{}, request.token,
                  op == MethodOp::New ? Builtin::IPAddressCtor : Builtin::Uri,
                  ip_operation_flag | method_operation_flag | static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = request.name;
    if (name == ".ctor") return shape.end({0x20, 1, 1, 14}) && bind(MethodOp::New, {}, {text}, true);
    if (name == "get_Method" || name == "ToString")
        return shape.end({0x20, 0, 14}) && bind(MethodOp::Value, text, {}, true);
    if (name == "GetHashCode") return shape.end({0x20, 0, 8}) && bind(MethodOp::Hash, integer, {}, true);
    if (name == "Equals") return shape.take({0x20, 1, 2}) && method() && shape.end() &&
        bind(MethodOp::Equals, integer, {type}, true);
    if (name == "op_Equality" || name == "op_Inequality") return shape.take({0, 2, 2}) &&
        method() && method() && shape.end() &&
        bind(name == "op_Equality" ? MethodOp::Equal : MethodOp::NotEqual, integer, {type, type}, false);
    if (name == "Parse") return shape.take({0, 1}) && method() && shape.take({0x15, 0x11}) &&
        shape.runtime("ReadOnlySpan`1") && shape.end({1, 3}) &&
        bind(MethodOp::Parse, type, {{Kind::ReadOnlyCharSpan}}, false);
    if (!shape.take({0, 0}) || !method() || !shape.end()) return false;
    for (uint32_t i = 0; i < std::size(http_methods); ++i) {
        if (name == http_methods[i].getter)
            return bind(static_cast<MethodOp>(static_cast<uint32_t>(MethodOp::Standard) + i), type, {}, false);
    }
    return false;
}

bool method_space(char16_t c) {
    return html_space(c) || c == 0x85 || c == 0xa0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200a) ||
           c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f || c == 0x3000;
}

// An unbracketed IPv6 literal has no port. A second colon therefore
// belongs to the address, even if its final group looks like a decimal port.
bool parse_endpoint(View input, IpValue& value, uint32_t& port) {
    if (input.empty()) return false;
    auto colon = input.find(':');
    if (input.front() == '[') {
        const auto close = input.find(']');
        if (close == View::npos) return false;
        colon = close + 1;
        if (colon == input.size()) return parse_ip(input, value) && value.ipv6;
        if (input[colon] != ':') return false;
    } else if (colon == View::npos || input.find(':', colon + 1) != View::npos) {
        return parse_ip(input, value);
    }
    auto digits = input.substr(colon + 1);
    while (!digits.empty() && !digits.back()) digits.remove_suffix(1);
    return parse_digits(digits, port) && port <= 65535 &&
           parse_ip(input.substr(0, colon), value) && (value.ipv6 == (input.front() == '['));
}

constexpr uint32_t endpoint_operation_flag = 0x20000u;

#include "vm/typed/socket_bind.inc"
#include "vm/typed/ip_network_bind.inc"
#include "vm/typed/physical_bind.inc"

enum class EndpointOp : uint32_t {
    Numeric, FromAddress, Dns, Parse, TryParse, Port, SetPort, Family, Address, SetAddress, Host, Display, Hash
};

bool bind_endpoint(const BindingRequest& request, Call& result) {
    using exception_catalog::Scope::NetPrimitives;
    if ((request.parent & 7u) != 1) return false;
    const auto owner_is = [&](View name) {
        return assembly_type_ref(request.module, request.parent >> 3, name, "System.Net", NetPrimitives);
    };
    const Type owner{owner_is("IPEndPoint") ? Kind::IPEndPoint : owner_is("DnsEndPoint") ? Kind::DnsEndPoint :
                     owner_is("EndPoint") ? Kind::EndPoint : Kind::Void};
    if (owner.kind == Kind::Void) return false;
    auto shape = request.shape;
    const auto name = request.name;
    const auto bind = [&](EndpointOp op, Type output, std::initializer_list<Type> inputs = {}, bool instance = true) {
        result = {{output, inputs, instance}, instance ? owner : Type{}, request.token,
                  name == ".ctor" ? Builtin::IPAddressCtor : Builtin::Uri,
                  ip_operation_flag | endpoint_operation_flag | static_cast<uint32_t>(op)};
        return true;
    };
    const auto net_type = [&](View type, View ns = "System.Net") {
        uint32_t token = 0;
        return shape.type_ref(token) &&
            assembly_type_ref(request.module, token & 0xffffff, type, ns, NetPrimitives);
    };
    if (name == "get_AddressFamily") return shape.take({0x20, 0, 0x11}) &&
        net_type("AddressFamily", "System.Net.Sockets") && shape.end() && bind(EndpointOp::Family, integer);
    if (owner.kind == Kind::EndPoint) return false;
    if (name == "get_Port") return shape.end({0x20, 0, 8}) && bind(EndpointOp::Port, integer);
    if (name == "ToString") return shape.end({0x20, 0, 14}) && bind(EndpointOp::Display, text);
    if (name == "GetHashCode") return shape.end({0x20, 0, 8}) && bind(EndpointOp::Hash, integer);
    if (owner.kind == Kind::DnsEndPoint) {
        if (name == "get_Host") return shape.end({0x20, 0, 14}) && bind(EndpointOp::Host, text);
        if (name != ".ctor") return false;
        if (shape.end({0x20, 2, 1, 14, 8})) return bind(EndpointOp::Dns, {}, {text, integer});
        return shape.take({0x20, 3, 1, 14, 8, 0x11}) && net_type("AddressFamily", "System.Net.Sockets") &&
            shape.end() && bind(EndpointOp::Dns, {}, {text, integer, integer});
    }
    constexpr Type ip{Kind::IPAddress};
    if (name == ".ctor") {
        if (shape.end({0x20, 2, 1, 10, 8})) return bind(EndpointOp::Numeric, {}, {{Kind::I64}, integer});
        return shape.take({0x20, 2, 1, 0x12}) && net_type("IPAddress") && shape.end({8}) &&
            bind(EndpointOp::FromAddress, {}, {ip, integer});
    }
    if (name == "get_Address") return shape.take({0x20, 0, 0x12}) && net_type("IPAddress") &&
        shape.end() && bind(EndpointOp::Address, ip);
    if (name == "set_Address") return shape.take({0x20, 1, 1, 0x12}) && net_type("IPAddress") &&
        shape.end() && bind(EndpointOp::SetAddress, {}, {ip});
    if (name == "set_Port") return shape.end({0x20, 1, 1, 8}) && bind(EndpointOp::SetPort, {}, {integer});
    if (name == "Parse" || name == "TryParse") {
        const bool attempt = name == "TryParse";
        if (attempt ? !shape.take({0, 2, 2}) : !(shape.take({0, 1, 0x12}) && net_type("IPEndPoint")))
            return false;
        Type input = text;
        if (!shape.take({14})) {
            if (!shape.take({0x15, 0x11}) || !shape.runtime("ReadOnlySpan`1") ||
                !shape.take({1, 3})) return false;
            input = {Kind::ReadOnlyCharSpan};
        }
        if (!attempt) return shape.end() && bind(EndpointOp::Parse, owner, {input}, false);
        return shape.take({0x10, 0x12}) && net_type("IPEndPoint") && shape.end() &&
            bind(EndpointOp::TryParse, integer, {input, {Kind::IPEndPointAddress}}, false);
    }
    return false;
}

enum class IpOp : uint32_t {
    Number, Bytes, BytesScope, Parse, TryParse, Valid, Format, Write, GetBytes, Family,
    Scope, SetScope, Display, Hash, Map4, Map6, Loopback, Multicast, LinkLocal, SiteLocal,
    Teredo, UniqueLocal, Mapped, Swap16, Swap32, Swap64, Address, SetAddress,
    UrlEncode, UrlDecode, UrlEncodeBytes, UrlDecodeBytes, HtmlEncode, HtmlDecode
};

bool bind_ip_address(const BindingRequest& request, Call& result) {
    using exception_catalog::Scope::NetPrimitives;
    constexpr Type ip{Kind::IPAddress}, wide{Kind::I64}, array{Kind::ByteArray};
    const auto address_type = [&](uint32_t rid) {
        return assembly_type_ref(request.module, rid, "IPAddress", "System.Net", NetPrimitives);
    };
    if ((request.parent & 7u) != 1 || !address_type(request.parent >> 3)) return false;
    auto shape = request.shape;
    const auto name = request.name;
    const auto bind = [&](IpOp op, Type output, std::initializer_list<Type> inputs = {}, bool instance = true) {
        result = {{output, inputs, instance}, instance ? ip : Type{}, request.token,
                  name == ".ctor" ? Builtin::IPAddressCtor : Builtin::Uri, ip_operation_flag | static_cast<uint32_t>(op)};
        return true;
    };
    const auto address_ref = [&] {
        uint32_t token = 0;
        return shape.take({0x12}) && shape.type_ref(token) && address_type(token & 0xffffff);
    };
    const auto span = [&](bool readonly, Type& type) {
        if (!shape.take({0x15, 0x11}) || !shape.runtime(readonly ? "ReadOnlySpan`1" : "Span`1") ||
            !shape.take({1})) return false;
        if (shape.take({3})) type = {readonly ? Kind::ReadOnlyCharSpan : Kind::CharSpan};
        else if (shape.take({5})) type = {readonly ? Kind::ReadOnlyByteSpan : Kind::ByteSpan};
        else return false;
        return true;
    };
    if (name == ".ctor") {
        if (shape.end({0x20, 1, 1, 10})) return bind(IpOp::Number, {}, {wide});
        if (!shape.take({0x20})) return false;
        const bool scoped = shape.take({2});
        if ((!scoped && !shape.take({1})) || !shape.take({1})) return false;
        Type input;
        if (shape.take({0x1d})) {
            if (!shape.take({5})) return false;
            input = array;
        } else if (!span(true, input) || input.kind != Kind::ReadOnlyByteSpan) return false;
        if (scoped) return shape.end({10}) && bind(IpOp::BytesScope, {}, {input, wide});
        return shape.end() && bind(IpOp::Bytes, {}, {input});
    }
    if (name == "Parse" || name == "TryParse") {
        const bool attempt = name == "TryParse";
        if (attempt ? !shape.take({0, 2, 2}) : !(shape.take({0, 1}) && address_ref())) return false;
        Type input;
        if (shape.take({14})) input = text;
        else if (!span(true, input)) return false;
        if (!attempt) return shape.end() && bind(IpOp::Parse, ip, {input}, false);
        return shape.take({0x10}) && address_ref() && shape.end() &&
               bind(IpOp::TryParse, integer, {input, {Kind::IPAddressAddress}}, false);
    }
    if (name == "IsValid" || name == "IsValidUtf8") {
        Type input;
        return shape.take({0, 1, 2}) && span(true, input) && shape.end() &&
               input.kind == (name == "IsValid" ? Kind::ReadOnlyCharSpan : Kind::ReadOnlyByteSpan) &&
               bind(IpOp::Valid, integer, {input}, false);
    }
    if (name == "TryWriteBytes" || name == "TryFormat") {
        Type output;
        return shape.take({0x20, 2, 2}) && span(false, output) && shape.end({0x10, 8}) &&
               (name == "TryFormat" || output.kind == Kind::ByteSpan) &&
               bind(name == "TryFormat" ? IpOp::Format : IpOp::Write, integer, {output, {Kind::ByRef}});
    }
    if (name == "get_AddressFamily") {
        uint32_t token = 0;
        return shape.take({0x20, 0, 0x11}) && shape.type_ref(token) && shape.end() &&
               assembly_type_ref(request.module, token & 0xffffff, "AddressFamily", "System.Net.Sockets", NetPrimitives) &&
               bind(IpOp::Family, integer);
    }
    if (name == "get_Address" && shape.end({0x20, 0, 10})) return bind(IpOp::Address, wide);
    if (name == "set_Address" && shape.end({0x20, 1, 1, 10})) return bind(IpOp::SetAddress, {}, {wide});
    if (name == "get_ScopeId" && shape.end({0x20, 0, 10})) return bind(IpOp::Scope, wide);
    if (name == "set_ScopeId" && shape.end({0x20, 1, 1, 10})) return bind(IpOp::SetScope, {}, {wide});
    if (name == "GetAddressBytes" && shape.end({0x20, 0, 0x1d, 5})) return bind(IpOp::GetBytes, array);
    if (name == "ToString" && shape.end({0x20, 0, 14})) return bind(IpOp::Display, text);
    if (name == "GetHashCode" && shape.end({0x20, 0, 8})) return bind(IpOp::Hash, integer);
    if (name == "MapToIPv4" || name == "MapToIPv6") return shape.take({0x20, 0}) && address_ref() &&
        shape.end() && bind(name == "MapToIPv4" ? IpOp::Map4 : IpOp::Map6, ip);
    if (name == "IsLoopback") return shape.take({0, 1, 2}) && address_ref() && shape.end() &&
        bind(IpOp::Loopback, integer, {ip}, false);
    if (name == "HostToNetworkOrder" || name == "NetworkToHostOrder") {
        if (shape.end({0, 1, 6, 6})) return bind(IpOp::Swap16, integer, {integer}, false);
        if (shape.end({0, 1, 8, 8})) return bind(IpOp::Swap32, integer, {integer}, false);
        if (shape.end({0, 1, 10, 10})) return bind(IpOp::Swap64, wide, {wide}, false);
    }
    if (shape.end({0x20, 0, 2})) {
        constexpr struct { View name; IpOp op; } flags[] = {
            {"get_IsIPv6Multicast", IpOp::Multicast}, {"get_IsIPv6LinkLocal", IpOp::LinkLocal},
            {"get_IsIPv6SiteLocal", IpOp::SiteLocal}, {"get_IsIPv6Teredo", IpOp::Teredo},
            {"get_IsIPv6UniqueLocal", IpOp::UniqueLocal}, {"get_IsIPv4MappedToIPv6", IpOp::Mapped}
        };
        for (const auto& flag : flags) if (name == flag.name) return bind(flag.op, integer);
    }
    return false;
}

constexpr struct { View name; Text value; } schemes[] = {
    {"UriSchemeFile", u"file"}, {"UriSchemeFtp", u"ftp"}, {"UriSchemeFtps", u"ftps"},
    {"UriSchemeSftp", u"sftp"}, {"UriSchemeGopher", u"gopher"}, {"UriSchemeSsh", u"ssh"},
    {"UriSchemeHttp", u"http"}, {"UriSchemeHttps", u"https"}, {"SchemeDelimiter", u"://"},
    {"UriSchemeWs", u"ws"}, {"UriSchemeWss", u"wss"}, {"UriSchemeTelnet", u"telnet"},
    {"UriSchemeMailto", u"mailto"}, {"UriSchemeNews", u"news"}, {"UriSchemeNntp", u"nntp"},
    {"UriSchemeNetTcp", u"net.tcp"}, {"UriSchemeNetPipe", u"net.pipe"}
};

// Alias pairs share the same object even when read through different MemberRefs.
enum class StaticIP : uint32_t { Any, Loopback, Broadcast, Any6, Loopback6 };
constexpr struct { View name; StaticIP value; } ip_fields[] = {
    {"Any", StaticIP::Any}, {"Loopback", StaticIP::Loopback},
    {"Broadcast", StaticIP::Broadcast}, {"None", StaticIP::Broadcast},
    {"IPv6Any", StaticIP::Any6}, {"IPv6None", StaticIP::Any6}, {"IPv6Loopback", StaticIP::Loopback6}
};

}  // namespace

bool bind_uri_field(const Module& module, uint32_t token, Call& result) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1) return false;
    Shape shape(module, t.blob(t.get(10, row, 2)));
    const auto name = t.string(t.get(10, row, 1));
    if (name == "None" && socket_projection::identity(module, parent >> 3) == physical_address) {
        uint32_t ref = 0;
        if (!shape.take({6, 0x12}) || !shape.type_ref(ref) || !shape.end() ||
            socket_projection::identity(module, ref & 0xffffffu) != physical_address) return false;
        result = {{physical_address, {}, false}, {}, token, Builtin::UriField, 1};
        return true;
    }
    if (assembly_type_ref(module, parent >> 3, "HttpVersion", "System.Net", exception_catalog::Scope::NetPrimitives)) {
        uint32_t ref = 0;
        if (!shape.take({6, 0x12}) || !shape.runtime("Version", "System", &ref) || !shape.end()) return false;
        constexpr View names[] = {"Unknown", "Version10", "Version11", "Version20", "Version30"};
        for (uint32_t i = 0; i < std::size(names); ++i) {
            if (name != names[i]) continue;
            result = {{{Kind::AppDomain, ref}, {}, false}, {}, token, Builtin::UriField, i};
            return true;
        }
        return false;
    }
    if (runtime_type(module, parent >> 3, "Uri")) {
        if (!shape.end({6, 14})) return false;
        for (uint32_t i = 0; i < std::size(schemes); ++i) {
            if (name != schemes[i].name) continue;
            result = {{text, {}, false}, {}, token, Builtin::UriField, i};
            return true;
        }
        return false;
    }
    const auto ip = [&](uint32_t rid) {
        return assembly_type_ref(module, rid, "IPAddress", "System.Net", exception_catalog::Scope::NetPrimitives);
    };
    uint32_t declared = 0;
    if (!ip(parent >> 3) || !shape.take({6, 0x12}) || !shape.type_ref(declared) ||
        !shape.end() || !ip(declared & 0xffffffu)) return false;
    for (const auto& field : ip_fields) {
        if (field.name != name) continue;
        result = {{{Kind::IPAddress}, {}, false}, {}, token, Builtin::UriField, static_cast<uint32_t>(field.value)};
        return true;
    }
    return false;
}

Number UriValues::field(const Call& call, StringPool& strings) {
    if (call.signature.result == physical_address) return {Kind::PhysicalAddress, 1};
    static_assert(std::size(schemes) == std::tuple_size_v<decltype(static_schemes_)>);
    if (call.signature.result.kind == Kind::String) {
        auto& slot = static_schemes_.at(call.id);
        if (!slot) slot = strings.invoke(Builtin::StringIntern, 0, {strings.create(schemes[call.id].value)});
        return {Kind::String, slot};
    }
    auto& slot = static_addresses_.at(call.id);
    if (!slot) {
        IpValue value;
        switch (static_cast<StaticIP>(call.id)) {
        case StaticIP::Any: break;
        case StaticIP::Loopback: value.octets[12] = 127; value.octets[15] = 1; break;
        case StaticIP::Broadcast: std::fill_n(value.octets.begin() + 12, 4, uint8_t{255}); break;
        case StaticIP::Any6: value.ipv6 = true; break;
        case StaticIP::Loopback6: value.ipv6 = true; value.octets[15] = 1; break;
        }
        slot = static_cast<uint32_t>(publish_address(value).bits);
    }
    return {Kind::IPAddress, slot};
}

bool bind_uri_value(const BindingRequest& request, Call& result) {
    if (mail::bind(request, result)) return true;
    if (request.instantiated && request.method_arity == 1 && request.method_argument_tag == 14 &&
        (request.name == "Join" || request.name == "Concat")) return http_values::bind(request, result);
    if (request.instantiated || request.method_arity) return false;
    if (bind_socket(request, result)) return true;
    if (bind_ip_network(request, result)) return true;
    if (bind_physical(request, result)) return true;
    if (service::bind(request, result)) return true;
    if (http_lists::bind(request, result)) return true;
    if (http_values::bind(request, result)) return true;
    if (bind_http_utility(request, result) || bind_http_method(request, result) || bind_option(request, result))
        return true;
    if (request.runtime_owner("WebUtility", "System.Net")) {
        auto web_shape = request.shape;
        IpOp op;
        Signature signature;
        if ((request.name == "HtmlEncode" || request.name == "HtmlDecode") && web_shape.end({0, 1, 14, 14})) {
            signature = {text, {text}, false};
            op = request.name == "HtmlEncode" ? IpOp::HtmlEncode : IpOp::HtmlDecode;
        } else if ((request.name == "UrlEncode" || request.name == "UrlDecode") && web_shape.end({0, 1, 14, 14})) {
            signature = {text, {text}, false};
            op = request.name == "UrlEncode" ? IpOp::UrlEncode : IpOp::UrlDecode;
        } else if ((request.name == "UrlEncodeToBytes" || request.name == "UrlDecodeToBytes") &&
                   web_shape.end({0, 3, 0x1d, 5, 0x1d, 5, 8, 8})) {
            const Type array{Kind::ByteArray};
            signature = {array, {array, integer, integer}, false};
            op = request.name == "UrlEncodeToBytes" ? IpOp::UrlEncodeBytes : IpOp::UrlDecodeBytes;
        } else return false;
        result = {std::move(signature), {}, request.token, Builtin::Uri, ip_operation_flag | static_cast<uint32_t>(op)};
        return true;
    }
    const bool builder = request.runtime_owner("UriBuilder");
    if (!builder && !request.runtime_owner("Uri")) return bind_ip_address(request, result) || bind_endpoint(request, result);
    const auto name = request.name;
    auto shape = request.shape;
    const auto bind = [&](Op op, Type output, std::initializer_list<Type> inputs = {}, bool instance = true) {
        const auto ctor = builder ? Builtin::UriBuilderCtor : Builtin::UriCtor;
        const auto owner = builder ? Type{Kind::UriBuilder} : uri;
        result = {{output, inputs, instance}, instance ? owner : Type{}, request.token,
                  name == ".ctor" ? ctor : Builtin::Uri, static_cast<uint32_t>(op)};
        return true;
    };
    if (builder) {
        if (name == ".ctor") {
            if (shape.end({0x20, 0, 1})) return bind(Op::BuilderNew, {});
            if (shape.end({0x20, 1, 1, 14})) return bind(Op::BuilderString, {}, {text});
            if (shape.end({0x20, 2, 1, 14, 14})) return bind(Op::BuilderParts, {}, {text, text});
            if (shape.end({0x20, 3, 1, 14, 14, 8})) return bind(Op::BuilderParts, {}, {text, text, integer});
            if (shape.end({0x20, 4, 1, 14, 14, 8, 14}))
                return bind(Op::BuilderParts, {}, {text, text, integer, text});
            if (shape.end({0x20, 5, 1, 14, 14, 8, 14, 14}))
                return bind(Op::BuilderParts, {}, {text, text, integer, text, text});
            return shape.take({0x20, 1, 1, 0x12}) && shape.runtime("Uri") && shape.end() &&
                   bind(Op::BuilderSource, {}, {uri});
        }
        if (name == "get_Uri") return shape.take({0x20, 0, 0x12}) && shape.runtime("Uri") &&
                                     shape.end() && bind(Op::BuilderUri, uri);
        if (name == "ToString" && shape.end({0x20, 0, 14})) return bind(Op::Display, text);
        if (name == "GetHashCode" && shape.end({0x20, 0, 8})) return bind(Op::Hash, integer);
        constexpr struct { View name; Op get; Op set; } fields[] = {
            {"Scheme", Op::Scheme, Op::SetScheme}, {"Host", Op::Host, Op::SetHost},
            {"Port", Op::Port, Op::SetPort}, {"Path", Op::Path, Op::SetPath},
            {"Query", Op::Query, Op::SetQuery}, {"Fragment", Op::Fragment, Op::SetFragment},
            {"UserName", Op::User, Op::SetUser}, {"Password", Op::Password, Op::SetPassword}
        };
        for (const auto& field : fields) {
            if (name.size() <= 4 || name.substr(4) != field.name) continue;
            const uint8_t sig = field.get == Op::Port ? 8 : 14;
            const auto type = sig == 8 ? integer : text;
            if (name.substr(0, 4) == "get_" && shape.end({0x20, 0, sig})) return bind(field.get, type);
            if (name.substr(0, 4) == "set_" && shape.end({0x20, 1, 1, sig})) return bind(field.set, {}, {type});
        }
        return false;
    }
    if (name.substr(0, 4) == "get_") {
        for (auto property : properties) {
            if (name.substr(4) == property.name && shape.end({0x20, 0, property.sig}))
                return bind(property.op, property.sig == 14 ? text : integer);
        }
        if (name == "get_HostNameType" && shape.take({0x20, 0, 0x11}) &&
            shape.runtime("UriHostNameType") && shape.end()) return bind(Op::HostType, integer);
        if (name == "get_Segments" && shape.end({0x20, 0, 0x1d, 0x0e}))
            return bind(Op::Segments, {Kind::StringArray});
        return false;
    }
    if (name == ".ctor") {
        if (shape.end({0x20, 1, 1, 0x0e})) return bind(Op::Create, {}, {text});
        if (shape.end({0x20, 2, 1, 14, 2})) return bind(Op::CreateEscaped, {}, {text, integer});
        // A failed take consumes the matched prefix. Preserve the two-argument cursor.
        auto escaped = shape;
        if (escaped.take({0x20, 3, 1, 0x12})) return escaped.runtime("Uri") && escaped.end({14, 2}) &&
            bind(Op::CombineEscaped, {}, {uri, text, integer});
        if (!shape.take({0x20, 2, 1})) return false;
        if (shape.take({0x0e})) return shape.take({0x11}) && shape.runtime("UriKind") && shape.end() &&
            bind(Op::CreateKind, {}, {text, integer});
        if (!shape.take({0x12}) || !shape.runtime("Uri")) return false;
        if (shape.end({0x0e})) return bind(Op::Combine, {}, {uri, text});
        return shape.take({0x12}) && shape.runtime("Uri") && shape.end() && bind(Op::CombineUri, {}, {uri, uri});
    }
    if (name == "op_Equality" || name == "op_Inequality") {
        return shape.take({0, 2, 2, 0x12}) && shape.runtime("Uri") &&
               shape.take({0x12}) && shape.runtime("Uri") && shape.end() &&
               bind(name == "op_Equality" ? Op::Equal : Op::NotEqual, integer, {uri, uri}, false);
    }
    if (name == "Equals") {
        return shape.take({0x20, 1, 2, 0x12}) && shape.runtime("Uri") && shape.end() &&
               bind(Op::Equals, integer, {uri});
    }
    if (name == "IsBaseOf") return shape.take({0x20, 1, 2, 0x12}) && shape.runtime("Uri") &&
        shape.end() && bind(Op::IsBase, integer, {uri});
    if (name == "MakeRelativeUri") return shape.take({0x20, 1, 0x12}) && shape.runtime("Uri") &&
        shape.take({0x12}) && shape.runtime("Uri") && shape.end() && bind(Op::MakeRelative, uri, {uri});
    if (name == "MakeRelative") return shape.take({0x20, 1, 14, 0x12}) && shape.runtime("Uri") &&
        shape.end() && bind(Op::RelativeString, text, {uri});
    if (name == "GetLeftPart") return shape.take({0x20, 1, 0x0e, 0x11}) && shape.runtime("UriPartial") &&
        shape.end() && bind(Op::Left, text, {integer});
    if (name == "GetHashCode" && shape.end({0x20, 0, 8})) return bind(Op::Hash, integer);
    if (name == "ToString" && shape.end({0x20, 0, 14})) return bind(Op::Display, text);
    if (name == "CheckSchemeName" && shape.end({0, 1, 2, 14})) return bind(Op::CheckScheme, integer, {text}, false);
    if (name == "TryCreate") {
        constexpr Type destination{Kind::UriAddress};
        const auto out_uri = [&] {
            return shape.take({0x10, 0x12}) && shape.runtime("Uri") && shape.end();
        };
        if (!shape.take({0, 3, 2})) return false;
        if (shape.take({14})) return shape.take({0x11}) && shape.runtime("UriKind") && out_uri() &&
            bind(Op::TryKind, integer, {text, integer, destination}, false);
        if (!shape.take({0x12}) || !shape.runtime("Uri")) return false;
        if (shape.take({14})) return out_uri() && bind(Op::TryString, integer, {uri, text, destination}, false);
        return shape.take({0x12}) && shape.runtime("Uri") && out_uri() &&
               bind(Op::TryUri, integer, {uri, uri, destination}, false);
    }
    if (name == "IsWellFormedUriString") return shape.take({0, 2, 2, 14, 0x11}) && shape.runtime("UriKind") &&
        shape.end() && bind(Op::WellFormed, integer, {text, integer}, false);
    if (name == "IsWellFormedOriginalString" && shape.end({0x20, 0, 2}))
        return bind(Op::WellFormedOriginal, integer);
    if (name == "HexUnescape" && shape.end({0, 2, 3, 14, 0x10, 8}))
        return bind(Op::HexUnescape, integer, {text, {Kind::ByRef}}, false);
    if (name == "EscapeUriString" && shape.end({0, 1, 14, 14}))
        return bind(Op::EscapeUri, text, {text}, false);
    const auto char_span = [&](bool input) {
        return shape.take({0x15, 0x11}) && shape.runtime(input ? "ReadOnlySpan`1" : "Span`1") &&
               shape.take({1, 3});
    };
    if (name == "TryFormat") return shape.take({0x20, 2, 2}) && char_span(false) && shape.end({0x10, 8}) &&
        bind(Op::Display, integer, {{Kind::CharSpan}, {Kind::ByRef}});
    if (name == "TryEscapeDataString" || name == "TryUnescapeDataString")
        return shape.take({0, 3, 2}) && char_span(true) && char_span(false) && shape.end({0x10, 8}) &&
               bind(name == "TryEscapeDataString" ? Op::EscapeData : Op::UnescapeData, integer,
                    {{Kind::ReadOnlyCharSpan}, {Kind::CharSpan}, {Kind::ByRef}}, false);
    if (name == "EscapeDataString" || name == "UnescapeDataString") {
        const auto operation = name == "EscapeDataString" ? Op::EscapeData : Op::UnescapeData;
        if (!shape.take({0, 1, 14})) return false;
        if (shape.end({14})) return bind(operation, text, {text}, false);
        return char_span(true) && shape.end() && bind(operation, text, {{Kind::ReadOnlyCharSpan}}, false);
    }
    if (name == "CheckHostName") return shape.take({0, 1, 0x11}) && shape.runtime("UriHostNameType") &&
        shape.end({14}) && bind(Op::CheckHost, integer, {text}, false);
    if (name == "GetComponents") return shape.take({0x20, 2, 14, 0x11}) && shape.runtime("UriComponents") &&
        shape.take({0x11}) && shape.runtime("UriFormat") && shape.end() && bind(Op::Components, text, {integer, integer});
    if (name == "Compare") return shape.take({0, 5, 8, 0x12}) && shape.runtime("Uri") && shape.take({0x12}) &&
        shape.runtime("Uri") && shape.take({0x11}) && shape.runtime("UriComponents") &&
        shape.take({0x11}) && shape.runtime("UriFormat") && shape.take({0x11}) &&
        shape.runtime("StringComparison") && shape.end() &&
        bind(Op::Compare, integer, {uri, uri, integer, integer, integer}, false);
    if (name == "IsHexDigit" && shape.end({0, 1, 2, 3})) return bind(Op::IsHex, integer, {integer}, false);
    if (name == "FromHex" && shape.end({0, 1, 8, 3})) return bind(Op::FromHex, integer, {integer}, false);
    if (name == "HexEscape" && shape.end({0, 1, 14, 3})) return bind(Op::HexEscape, text, {integer}, false);
    if (name == "IsHexEncoding" && shape.end({0, 2, 2, 14, 8}))
        return bind(Op::HexEncoding, integer, {text, integer}, false);
    return false;
}

const IpValue& UriValues::address(uint32_t id) const {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (id > addresses_.size()) throw StorageError{3, "invalid IP address handle"};
    return addresses_[id - 1];
}

Number UriValues::publish_address(IpValue value) {
    if (addresses_.size() >= 8192) throw StorageError{7, "IP address storage limit"};
    addresses_.push_back(value);
    return {Kind::IPAddress, addresses_.size()};
}

uint32_t UriValues::address_string(uint32_t receiver, StringPool& strings) const {
    return domain_metadata_string(strings, ip_text(address(receiver)));
}

uint32_t UriValues::address_hash(uint32_t receiver) const {
    const auto& value = address(receiver);
    uint32_t hash = (2166136261u ^ value.scope) * 16777619u;
    for (auto byte : value.octets) hash = (hash ^ byte) * 16777619u;
    return hash ^ static_cast<uint32_t>(value.ipv6);
}

bool UriValues::address_equal(uint32_t left, uint32_t right) const {
    if (left == right || !left || !right) return left == right;
    const auto& a = address(left);
    const auto& b = address(right);
    return a.ipv6 == b.ipv6 && a.scope == b.scope && a.octets == b.octets;
}

const UriValues::Endpoint& UriValues::endpoint(uint32_t id) const {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (id > endpoints_.size()) throw StorageError{3, "invalid endpoint handle"};
    return endpoints_[id - 1];
}

Number UriValues::publish_endpoint(Endpoint value) {
    if (endpoints_.size() >= 8192) throw StorageError{7, "endpoint storage limit"};
    endpoints_.push_back(value);
    if (value.family == 1) return {Kind::UnixEndpoint, endpoints_.size()};
    return {value.host ? Kind::DnsEndPoint : Kind::IPEndPoint, endpoints_.size()};
}

bool UriValues::endpoint_equal(uint32_t left, uint32_t right, const StringPool& strings) const {
    if (left == right || !left || !right) return left == right;
    const auto& a = endpoint(left);
    const auto& b = endpoint(right);
    if (a.port != b.port || a.family != b.family || (a.host == 0) != (b.host == 0)) return false;
    if (!a.host) return address_equal(a.address, b.address);
    if (a.family == 1) return strings.equal(a.host, b.host);
    return compare_char_text(strings.text(a.host), strings.text(b.host), true) == 0;
}

uint32_t UriValues::endpoint_hash(uint32_t receiver, const StringPool& strings) const {
    const auto& value = endpoint(receiver);
    if (value.family == 1) return ordinal_string_hash(strings.text(value.host), false);
    const auto host = value.host ? ordinal_string_hash(strings.text(value.host), true) : address_hash(value.address);
    return (host * 397u + value.family) * 397u + value.port;
}

uint32_t UriValues::endpoint_string(uint32_t receiver, StringPool& strings) const {
    const auto& value = endpoint(receiver);
    if (value.family == 1) {
        auto path = strings.text(value.host);
        if (path.empty() || path.front() != 0) return value.host;
        path.front() = u'@';
        return strings.create(path);
    }
    const auto port = ":" + std::to_string(value.port);
    if (value.host) {
        std::u16string result = value.family == 2 ? u"InterNetwork/" :
            value.family == 23 ? u"InterNetworkV6/" : u"Unspecified/";
        result += strings.text(value.host);
        result.append(port.begin(), port.end());
        return strings.create(result);
    }
    const auto& ip = address(value.address);
    const auto literal = ip_text(ip);
    return domain_metadata_string(strings, (ip.ipv6 ? "[" + literal + "]" : literal) + port);
}

Number UriValues::invoke_endpoint(const Call& call, uint32_t receiver, Arguments& args, StringPool& strings) {
    const auto op = static_cast<EndpointOp>(call.id & ~(ip_operation_flag | endpoint_operation_flag));
    const auto a = static_cast<uint32_t>(args[0].bits);
    const auto port = static_cast<uint32_t>(args[1].bits);
    const auto number = [](uint32_t n) { return Number{Kind::I32, n}; };
    switch (op) {
    case EndpointOp::Dns: {
        if (!a) throw UriFailure{"System.ArgumentNullException", u"host"};
        if (strings.text(a).empty()) throw UriFailure{"System.ArgumentException", u"host"};
        if (port > 65535) throw UriFailure{"System.ArgumentOutOfRangeException", u"port"};
        const auto family = call.signature.parameters.size() == 3 ? static_cast<uint32_t>(args[2].bits) : 0u;
        if (family && family != 2 && family != 23)
            throw UriFailure{"System.ArgumentException", u"addressFamily"};
        return publish_endpoint({0, a, port, family});
    }
    case EndpointOp::FromAddress: case EndpointOp::Numeric: {
        if (op == EndpointOp::FromAddress && !a) throw UriFailure{"System.ArgumentNullException", u"address"};
        if (port > 65535) throw UriFailure{"System.ArgumentOutOfRangeException", u"port"};
        if (op == EndpointOp::FromAddress) {
            address(a);
            return publish_endpoint({a, 0, port, 0});
        }
        return publish_endpoint({static_cast<uint32_t>(numeric_address(args[0].bits).bits), 0, port, 0});
    }
    case EndpointOp::TryParse: case EndpointOp::Parse: {
        if (!a) {
            if (op == EndpointOp::Parse) throw UriFailure{"System.ArgumentNullException", u"s"};
            args[1] = {Kind::IPEndPoint, 0};
            return number(0);
        }
        const auto& input = strings.text(a);
        if (input.size() > 65519) throw StorageError{5, "endpoint literal input limit"};
        std::string raw;
        for (const auto c : input) raw.push_back(c < 128 ? static_cast<char>(c) : '?');
        IpValue value;
        uint32_t parsed_port = 0;
        const bool ok = parse_endpoint(raw, value, parsed_port);
        Number result{Kind::IPEndPoint, 0};
        if (ok) result = publish_endpoint({static_cast<uint32_t>(publish_address(value).bits), 0, parsed_port, 0});
        if (op == EndpointOp::TryParse) {
            args[1] = result;
            return number(ok);
        }
        if (!ok) throw StorageError{6, "System.FormatException"};
        return result;
    }
    default: break;
    }
    const auto& value = endpoint(receiver);
    if ((call.owner.kind == Kind::IPEndPoint && value.host) ||
        (call.owner.kind == Kind::DnsEndPoint && !value.host))
        throw StorageError{3, "invalid endpoint receiver"};
    switch (op) {
    case EndpointOp::Port: return number(value.port);
    case EndpointOp::Host: return {Kind::String, value.host};
    case EndpointOp::Family: return number(value.host ? value.family : address(value.address).ipv6 ? 23u : 2u);
    case EndpointOp::Address: return {Kind::IPAddress, value.address};
    case EndpointOp::SetPort:
        if (a > 65535) throw UriFailure{"System.ArgumentOutOfRangeException", u"value"};
        endpoints_[receiver - 1].port = a;
        return {};
    case EndpointOp::SetAddress:
        if (!a) throw UriFailure{"System.ArgumentNullException", u"value"};
        address(a);
        endpoints_[receiver - 1].address = a;
        return {};
    case EndpointOp::Display: return {Kind::String, endpoint_string(receiver, strings)};
    case EndpointOp::Hash: return number(endpoint_hash(receiver, strings));
    default: throw StorageError{3, "invalid endpoint operation"};
    }
}

#include "vm/typed/socket_value.inc"
#include "vm/typed/ip_network_value.inc"
#include "vm/typed/physical_value.inc"

Number UriValues::numeric_address(uint64_t bits) {
    if (bits > UINT32_MAX) throw UriFailure{"System.ArgumentOutOfRangeException", u"newAddress"};
    IpValue value;
    for (unsigned i = 0; i < 4; ++i) value.octets[12 + i] = static_cast<uint8_t>(bits >> (8 * i));
    return publish_address(value);
}

uint32_t UriValues::method_string(uint32_t id) const {
    if (!id || id > methods_.size()) throw StorageError{3, "invalid HTTP method"};
    return methods_[id - 1];
}

bool UriValues::method_equal(uint32_t left, uint32_t right, const StringPool& strings) const {
    if (!left || !right) return left == right;
    return !compare_char_text(strings.text(method_string(left)), strings.text(method_string(right)), true);
}

uint32_t UriValues::method_hash(uint32_t id, const StringPool& strings) const {
    return ordinal_string_hash(strings.text(method_string(id)), true);
}

Number UriValues::invoke_method(const Call& call, uint32_t receiver, const Arguments& args, StringPool& strings) {
    const auto code = call.id & ~(ip_operation_flag | method_operation_flag);
    const auto op = static_cast<MethodOp>(code);
    const auto a = static_cast<uint32_t>(args[0].bits);
    const auto b = static_cast<uint32_t>(args[1].bits);
    const auto publish = [&](uint32_t spelling) {
        if (methods_.size() >= 8192) throw StorageError{7, "HTTP method storage limit"};
        methods_.push_back(spelling);
        return static_cast<uint32_t>(methods_.size());
    };
    const auto standard = [&](size_t i) {
        if (i >= std::size(http_methods)) throw StorageError{3, "invalid HTTP method index"};
        auto& id = standard_methods_[i];
        if (!id) id = publish(strings.create(http_methods[i].spelling));
        return Number{Kind::HttpMethod, id};
    };
    if (op >= MethodOp::Standard) return standard(code - static_cast<uint32_t>(MethodOp::Standard));
    if (op == MethodOp::Value) return {Kind::String, method_string(receiver)};
    if (op == MethodOp::Hash) return {Kind::I32, method_hash(receiver, strings)};
    if (op == MethodOp::Equals) return {Kind::I32, method_equal(receiver, a, strings) ? 1u : 0u};
    if (op == MethodOp::Equal || op == MethodOp::NotEqual)
        return {Kind::I32, method_equal(a, b, strings) == (op == MethodOp::Equal) ? 1u : 0u};
    if (!a) throw UriFailure{"System.ArgumentNullException", u"method"};
    const Text value = strings.text(a);
    if (std::all_of(value.begin(), value.end(), method_space))
        throw UriFailure{"System.ArgumentException", u"method"};
    if (!http_token(value)) throw UriFailure{"System.FormatException", {}};
    // Parse canonicalizes known tokens. The constructor preserves spelling and
    // creates a distinct reference even for an exact match to a standard verb.
    if (op == MethodOp::Parse) {
        for (size_t i = 0; i < std::size(http_methods); ++i)
            if (!compare_char_text(value, http_methods[i].spelling, true)) return standard(i);
    }
    return {Kind::HttpMethod, publish(a)};
}

#include "vm/typed/mail_value.inc"

#include "vm/typed/service_value.inc"

#include "vm/typed/http_records.inc"
#include "vm/typed/http_content.inc"
#include "vm/typed/http_multipart.inc"
#include "vm/typed/http_list.inc"
#include "vm/typed/http_optional.inc"
#include "vm/typed/http_values.inc"
#include "vm/typed/cookie_value.inc"
#include "vm/typed/http_display.inc"
#include "vm/typed/http_equality.inc"

Number UriValues::invoke_option(const Call& call, uint32_t receiver, const Arguments& args, StringPool& strings) {
    using namespace network_option;
    const auto op = static_cast<OptionOp>(call.id & ~(ip_operation_flag | option_operation_flag));
    if ((static_cast<uint32_t>(op) & ~0xffu) == 0x900)
        return invoke_cookie(call, receiver, args, strings);
    if (static_cast<uint32_t>(op) >= 0x400 && static_cast<uint32_t>(op) < 0x500)
        return invoke_http_record(call, receiver, args, strings);
    if (static_cast<uint32_t>(op) >= 0x600 && static_cast<uint32_t>(op) < 0x700)
        return invoke_header_list(call, receiver, args, strings);
    const auto owner = call.owner.token;
    const auto a = static_cast<uint32_t>(args[0].bits);
    const auto b = static_cast<uint32_t>(args[1].bits);
    const auto index = [&](uint64_t value, bool constructor) {
        if (value > (owner == Multicast ? 0xffffffu : UINT32_MAX))
            throw UriFailure{"System.ArgumentOutOfRangeException",
                             constructor ? owner == Multicast ? u"interfaceIndex" : u"ifindex" : u"value"};
        return static_cast<uint32_t>(value);
    };
    if (op == OptionOp::New) {
        NetworkOption option{owner, a, b, 0};
        if (owner == MailDraft) option.values[4] = UINT32_MAX; // TransferEncoding.Unknown
        const auto& params = call.signature.parameters;
        if (owner >= network_option::Cache) {
            for (const auto& member : config::members) {
                if (member.owner != owner) continue;
                option.values.at(member.slot) = member.literal ? strings.create(member.literal) : member.initial;
                // The only Int64 setting is the MIME size, initially -1.
                if (member.signature == 10) option.values.at(member.slot + 1) = UINT32_MAX;
            }
            if (owner == CookieValue) option.created = date_utc_clock();
            if (owner == Creation) {
                option.created = 0;
                option.expires = uint64_t{0} - 10000u;
            }
            if (owner == Jar && !params.empty()) {
                if (!a || a > INT32_MAX)
                    throw UriFailure{"System.ArgumentOutOfRangeException", u"capacity"};
                option.values[0] = a;
                if (params.size() == 3) {
                    if (!b || (b > a && b != INT32_MAX))
                        throw UriFailure{"System.ArgumentOutOfRangeException", u"perDomainCapacity"};
                    const auto size = static_cast<uint32_t>(args[2].bits);
                    if (!size || size > INT32_MAX)
                        throw UriFailure{"System.ArgumentOutOfRangeException", u"maxCookieSize"};
                    option.values[1] = b;
                    option.values[2] = size;
                }
            }
        } else if (owner == Ping) {
            if (params.empty()) option.first = 128;
            else if (!a || a > INT32_MAX) throw UriFailure{"System.ArgumentOutOfRangeException", u"ttl"};
        } else if (owner == Multicast || owner == Multicast6) {
            if (!a) throw UriFailure{"System.ArgumentNullException", u"group"};
            if (params.size() == 1) {
                if (owner == Multicast) {
                    auto& any = static_addresses_.at(static_cast<uint32_t>(StaticIP::Any));
                    if (!any) any = static_cast<uint32_t>(publish_address({}).bits);
                    option.local = any;
                }
            } else if (params[1].kind == Kind::IPAddress) {
                if (!b) throw UriFailure{"System.ArgumentNullException", u"mcint"};
                option.second = 0;
                option.local = b;
            } else option.second = index(args[1].bits, true);
        } else if (owner == Product || owner == Authentication || owner == NameValue) {
            const auto parameter = owner == Authentication ? u"scheme" : u"name";
            if (!a) throw UriFailure{"System.ArgumentNullException", parameter};
            if (strings.text(a).empty()) throw UriFailure{"System.ArgumentException", parameter};
            if (!http_token(strings.text(a))) throw UriFailure{"System.FormatException", {}};
            if (b && owner == Product) {
                if (strings.text(b).empty()) option.second = 0;
                else if (!http_token(strings.text(b))) throw UriFailure{"System.FormatException", {}};
            } else if (b) check_header_value(strings.text(b), owner == NameValue);
        }
        if (options_.size() >= 8192) throw StorageError{7, "network option storage limit"};
        options_.push_back(option);
        return {Kind::IoRecord, options_.size()};
    }
    if (!receiver || receiver > options_.size() || (options_[receiver - 1].owner != owner &&
        !network_option::header_base(owner, options_[receiver - 1].owner)))
        throw StorageError{3, "invalid network option"};
    auto& option = options_[receiver - 1];
    if (owner >= network_option::Cache) {
        const auto code = static_cast<uint32_t>(op);
        const bool write = code >= config::write_base;
        const auto row = code - (write ? config::write_base : config::read_base);
        if (row >= std::size(config::members) || config::members[row].owner != owner)
            throw StorageError{3, "invalid network property"};
        const auto& member = config::members[row];
        auto& value = option.values.at(member.slot);
        if (member.signature == 10) {
            auto& high = option.values.at(member.slot + 1);
            if (!write) return {Kind::I64, (uint64_t{high} << 32) | value};
            value = a;
            high = static_cast<uint32_t>(args[0].bits >> 32);
            return {};
        }
        if (owner == MimeDisposition && member.name == "Inline") {
            auto& disposition = option.values[0];
            if (!write) return {Kind::I32, strings.text(disposition) == u"inline"};
            disposition = strings.create(a ? u"inline" : u"attachment");
            return {};
        }
        if (!write) return {call.signature.result.kind, value};
        if (member.read_only) throw StorageError{3, "read-only network property"};
        if (service_option::handler(owner) && services_[receiver].disposed)
            throw StorageError{6, "System.ObjectDisposedException"};
        const auto property = member.name;
        if (owner == MimeDisposition && property == "DispositionType") {
            if (!a) throw UriFailure{"System.ArgumentNullException", u"value"};
            if (strings.text(a).empty()) throw UriFailure{"System.ArgumentException", u"value"};
        } else if (owner == MimeDisposition || owner == MimeContent) {
            value = a && !strings.text(a).empty() ? a : 0;
            return {};
        }
        if (member.signature == 8 && owner != SocketEvent) {
            if (owner == Deflate) {
                if (a < 9 || a > 15)
                    throw UriFailure{"System.ArgumentOutOfRangeException",
                        member.slot ? u"ServerMaxWindowBits" : u"ClientMaxWindowBits"};
            } else if (property == "InitialHttp2StreamWindowSize") {
                if (a < 65535 || a > 16777216)
                    throw UriFailure{"System.ArgumentOutOfRangeException", u"InitialHttp2StreamWindowSize"};
            } else {
                const bool allow_zero = property == "Version" || property == "MaxResponseDrainSize";
                if (a > INT32_MAX || (!allow_zero && !a) ||
                    (owner == Jar && property == "Capacity" &&
                     option.values[1] != INT32_MAX && a < option.values[1]) ||
                    (owner == Jar && property == "PerDomainCapacity" && a != INT32_MAX && a > option.values[0]))
                    throw UriFailure{"System.ArgumentOutOfRangeException", u"value"};
            }
        }
        if (owner == Creation && property == "SubProtocol" && a && !http_token(strings.text(a)))
            throw UriFailure{"System.ArgumentException", u"subProtocol"};
        if (owner == Reply && a) check_header_value(strings.text(a), false);
        const bool shrink = owner == Jar && option.values[3] && a < value &&
            (property == "Capacity" || property == "PerDomainCapacity");
        value = (!a && member.literal && (owner == CookieValue || owner == Reply || owner == MailDraft))
            ? strings.create(member.literal) : a;
        if (owner == CookieValue && property == "Path") option.values[8] = 1;
        if (owner == CookieValue && property == "Domain") option.values[9] = 1;
        if (shrink) trim_cookies(receiver, strings, true);
        return {};
    }
    switch (op) {
    case OptionOp::First: return {call.signature.result.kind, option.first};
    case OptionOp::Second: return {call.signature.result.kind, option.second};
    case OptionOp::Local: return {Kind::IPAddress, option.local};
    case OptionOp::SetFirst:
        if (owner == Ping && (!a || a > INT32_MAX))
            throw UriFailure{"System.ArgumentOutOfRangeException", u"value"};
        if ((owner == Multicast || owner == Multicast6) && !a)
            throw UriFailure{"System.ArgumentNullException", u"value"};
        option.first = a;
        break;
    case OptionOp::SetSecond:
        if (owner == Multicast || owner == Multicast6) {
            option.second = index(args[0].bits, false);
            option.local = 0;
        } else {
            if (owner == NameValue && a) check_header_value(strings.text(a), true);
            option.second = a;
        }
        break;
    case OptionOp::SetLocal:
        option.local = a;
        option.second = 0;
        break;
    default: throw StorageError{3, "invalid network option operation"};
    }
    return {};
}

Number UriValues::invoke_address(const Call& call, uint32_t receiver, Arguments& args, StringPool& strings,
                                 Bytes& bytes, uint32_t offset, uint32_t count) {
    if (call.id & socket_operation_flag) return invoke_socket(call, receiver, args, strings, bytes);
    if (call.id & network_operation_flag) return invoke_network(call, receiver, args, strings, bytes, offset, count);
    if (call.id & physical_operation_flag) return invoke_physical(call, receiver, args, strings, bytes);
    if (network_data::handles(call.id))
        return network_data::invoke(call, receiver, args, bytes, offset, count, options_);
    if (call.id & service_operation_flag) return invoke_service(call, receiver, args, strings);
    if ((call.id & ~0xffu) == http_values::base) return invoke_header_values(call, receiver, args, strings);
    if (call.id == (ip_operation_flag | option_operation_flag | static_cast<uint32_t>(http_record::Op::TryParse))) {
        const auto type = call.signature.parameters.at(1);
        if (type.kind != Kind::HttpRecordRef || !network_option::parsed_header(type.token))
            throw StorageError{3, "invalid HTTP header result type"};
        Call parse = call;
        parse.id = ip_operation_flag | option_operation_flag | static_cast<uint32_t>(http_record::Op::Parse);
        parse.signature.result = {Kind::IoRecord, type.token};
        parse.signature.parameters.resize(1);
        try {
            args[1] = invoke_http_record(parse, 0, args, strings);
            return {Kind::I32, 1};
        } catch (const UriFailure& error) {
            if (View(error.type) != "System.FormatException" && View(error.type) != "System.ArgumentException") throw;
            args[1] = {Kind::IoRecord, 0};
            return {Kind::I32, 0};
        }
    }
    if (call.id & option_operation_flag) return invoke_option(call, receiver, args, strings);
    if (call.id & method_operation_flag) return invoke_method(call, receiver, args, strings);
    if (call.id & http_operation_flag) return invoke_http_utility(call, args, strings, bytes);
    if (call.id & endpoint_operation_flag) return invoke_endpoint(call, receiver, args, strings);
    const auto op = static_cast<IpOp>(call.id & ~ip_operation_flag);
    const auto number = [](uint32_t n) { return Number{Kind::I32, n}; };
    const auto a = static_cast<uint32_t>(args[0].bits);
    const auto input = call.signature.parameters.empty() ? Kind::Void : call.signature.parameters[0].kind;
    switch (op) {
    case IpOp::HtmlEncode: case IpOp::HtmlDecode:
        return html_text(a, op == IpOp::HtmlDecode, strings);
    case IpOp::UrlEncode: case IpOp::UrlDecode:
        return form_url(a, op == IpOp::UrlDecode, strings);
    case IpOp::UrlEncodeBytes: case IpOp::UrlDecodeBytes: {
        const auto start = static_cast<uint32_t>(args[1].bits);
        const auto size = static_cast<uint32_t>(args[2].bits);
        if (!a && !size) return {Kind::ByteArray, 0};
        if (!a) throw UriFailure{"System.ArgumentNullException", u"bytes"};
        const auto length = static_cast<uint32_t>(bytes.size(a));
        if (start > length) throw UriFailure{"System.ArgumentOutOfRangeException", u"offset"};
        if (size > length - start) throw UriFailure{"System.ArgumentOutOfRangeException", u"count"};
        if (size > 65519) throw StorageError{5, "URL byte input limit"};
        std::string raw;
        for (uint32_t i = 0; i < size; ++i) raw.push_back(static_cast<char>(bytes.read(a, start + i)));
        const auto output = form_bytes(raw, op == IpOp::UrlDecodeBytes);
        const auto id = bytes.create(static_cast<int32_t>(output.size()));
        for (uint32_t i = 0; i < output.size(); ++i) bytes.write(id, i, static_cast<uint8_t>(output[i]));
        return {Kind::ByteArray, id};
    }
    case IpOp::Number: return numeric_address(args[0].bits);
    case IpOp::Bytes: case IpOp::BytesScope: {
        if (input == Kind::ByteArray) {
            if (!a) throw UriFailure{"System.ArgumentNullException", u"address"};
            count = bytes.size(a);
            offset = 0;
        }
        if (count != 16 && (count != 4 || op == IpOp::BytesScope))
            throw UriFailure{"System.ArgumentException", u"address"};
        IpValue value;
        if (op == IpOp::BytesScope) {
            if (args[1].bits > UINT32_MAX) throw UriFailure{"System.ArgumentOutOfRangeException", u"scopeid"};
            value.scope = static_cast<uint32_t>(args[1].bits);
        }
        value.ipv6 = count == 16;
        for (uint32_t i = 0; i < count; ++i) value.octets[16 - count + i] = bytes.read(a, offset + i);
        return publish_address(value);
    }
    case IpOp::Parse: case IpOp::TryParse: case IpOp::Valid: {
        std::string raw;
        if (input == Kind::ReadOnlyByteSpan) {
            if (count > 65519) throw StorageError{5, "IP literal input limit"};
            for (uint32_t i = 0; i < count; ++i) raw.push_back(static_cast<char>(bytes.read(a, offset + i)));
        } else if (a) {
            const auto& s = strings.text(a);
            if (s.size() > 65519) throw StorageError{5, "IP literal input limit"};
            for (const auto c : s) raw.push_back(c < 128 ? static_cast<char>(c) : '?');
        } else if (op == IpOp::Parse) {
            throw UriFailure{"System.ArgumentNullException", u"ipString"};
        }
        IpValue value;
        const bool ok = parse_ip(raw, value);
        if (op == IpOp::Valid) return number(ok);
        if (op == IpOp::TryParse) {
            args[1] = ok ? publish_address(value) : Number{Kind::IPAddress, 0};
            return number(ok);
        }
        if (!ok) throw StorageError{6, "System.FormatException"};
        return publish_address(value);
    }
    case IpOp::Loopback: {
        if (!a) throw UriFailure{"System.ArgumentNullException", u"address"};
        const auto& value = address(a);
        if (!value.ipv6 || mapped(value)) return number(value.octets[12] == 127);
        return number(!value.scope && zeros(value, 15) && value.octets[15] == 1);
    }
    case IpOp::Swap16: case IpOp::Swap32: case IpOp::Swap64: {
        const unsigned width = op == IpOp::Swap16 ? 2 : op == IpOp::Swap32 ? 4 : 8;
        uint64_t result = 0;
        const uint16_t endian = 1;
        if (*reinterpret_cast<const unsigned char*>(&endian)) {
            for (unsigned i = 0; i < width; ++i) result = (result << 8) | ((args[0].bits >> (8 * i)) & 255);
        } else result = args[0].bits;
        if (width == 8) return {Kind::I64, result};
        if (width == 2 && (result & 0x8000)) result |= 0xffff0000u;
        return number(static_cast<uint32_t>(result));
    }
    default: break;
    }
    const auto& value = address(receiver);
    const auto& data = value.octets;
    const uint32_t length = value.ipv6 ? 16u : 4u;
    switch (op) {
    case IpOp::Address: case IpOp::SetAddress: {
        if (value.ipv6) throw StorageError{6, "System.Net.Sockets.SocketException"};
        uint32_t raw = 0;
        for (unsigned i = 0; i < 4; ++i) raw |= static_cast<uint32_t>(data[12 + i]) << (i * 8);
        if (op == IpOp::Address) return {Kind::I64, raw};
        // The legacy IPv4 setter returns before its read-only check on equal values.
        if (args[0].bits == raw) return {};
        if (std::find(static_addresses_.begin(), static_addresses_.end(), receiver) != static_addresses_.end())
            throw StorageError{6, "System.Net.Sockets.SocketException"};
        for (unsigned i = 0; i < 4; ++i) addresses_[receiver - 1].octets[12 + i] = static_cast<uint8_t>(a >> (i * 8));
        return {};
    }
    case IpOp::Family: return number(value.ipv6 ? 23 : 2);
    case IpOp::Scope: case IpOp::SetScope:
        if (!value.ipv6) throw StorageError{6, "System.Net.Sockets.SocketException"};
        if (op == IpOp::Scope) return {Kind::I64, value.scope};
        if (std::find(static_addresses_.begin(), static_addresses_.end(), receiver) != static_addresses_.end())
            throw StorageError{6, "System.Net.Sockets.SocketException"};
        if (args[0].bits > UINT32_MAX) throw UriFailure{"System.ArgumentOutOfRangeException", u"value"};
        addresses_[receiver - 1].scope = a;
        return {};
    case IpOp::Hash: return number(address_hash(receiver));
    case IpOp::Display: return {Kind::String, address_string(receiver, strings)};
    case IpOp::GetBytes: {
        const auto array = bytes.create(static_cast<int32_t>(length));
        for (uint32_t i = 0; i < length; ++i) bytes.write(array, i, data[16 - length + i]);
        return {Kind::ByteArray, array};
    }
    case IpOp::Format: case IpOp::Write: {
        if (input == Kind::CharSpan) return {Kind::String, address_string(receiver, strings)};
        const auto spelling = op == IpOp::Format ? ip_text(value) : std::string{};
        const auto required = op == IpOp::Format ? static_cast<uint32_t>(spelling.size()) : length;
        const bool fits = required <= count;
        if (fits) {
            for (uint32_t i = 0; i < required; ++i)
                bytes.write(a, offset + i, op == IpOp::Format ? static_cast<uint8_t>(spelling[i]) : data[16 - length + i]);
        }
        args[1] = number(fits ? required : 0);
        return number(fits);
    }
    case IpOp::Map4: case IpOp::Map6: {
        const bool ipv6 = op == IpOp::Map6;
        if (value.ipv6 == ipv6) return {Kind::IPAddress, receiver};
        IpValue target;
        target.ipv6 = ipv6;
        if (ipv6) target.octets[10] = target.octets[11] = 255;
        for (size_t i = 12; i < 16; ++i) target.octets[i] = data[i];
        return publish_address(target);
    }
    case IpOp::Multicast: return number(value.ipv6 && data[0] == 255);
    case IpOp::LinkLocal: return number(value.ipv6 && data[0] == 0xfe && (data[1] & 0xc0) == 0x80);
    case IpOp::SiteLocal: return number(value.ipv6 && data[0] == 0xfe && (data[1] & 0xc0) == 0xc0);
    case IpOp::Teredo: return number(value.ipv6 && data[0] == 0x20 && data[1] == 1 && !data[2] && !data[3]);
    case IpOp::UniqueLocal: return number(value.ipv6 && (data[0] & 0xfe) == 0xfc);
    case IpOp::Mapped: return number(mapped(value));
    default: throw StorageError{3, "invalid IP address operation"};
    }
}

const UriValues::Entry& UriValues::get(uint32_t id) const {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (id > entries_.size()) throw StorageError{3, "invalid URI handle"};
    return entries_[id - 1];
}

Number UriValues::publish(HttpUri value, uint32_t original, bool user_escaped) {
    const auto size = value.absolute_uri().size();
    if (entries_.size() >= 8192 || size > 4194304u - bytes_) throw StorageError{7, "URI storage limit"};
    entries_.push_back({std::move(value), original, user_escaped, {}});
    bytes_ += size;
    return {Kind::Uri, entries_.size()};
}

Number UriValues::publish_relative(uint32_t original, const StringPool& strings) {
    const auto& input = strings.text(original);
    const auto size = input.size() * sizeof(char16_t);
    if (input.size() > 65519) throw StorageError{5, "relative URI too long"};
    if (entries_.size() >= 8192 || size > 4194304u - bytes_) throw StorageError{7, "URI storage limit"};
    entries_.push_back({{}, original, false, input});
    bytes_ += size;
    return {Kind::Uri, entries_.size()};
}

uint32_t UriValues::describe(uint32_t receiver, StringPool& strings) const {
    const auto& entry = get(receiver);
    if (!entry.absolute()) return strings.create(relative_display(entry.relative));
    return domain_metadata_string(strings, unescape(entry.value.absolute_uri(), true, entry.user_escaped));
}

bool UriValues::equal(uint32_t left, uint32_t right) const {
    if (!left || !right || left == right) return left == right;
    const auto& a = get(left);
    const auto& b = get(right);
    if (a.absolute() != b.absolute()) return false;
    return a.absolute() ? identity(a.value) == identity(b.value) : a.relative == b.relative;
}

uint32_t UriValues::hash(uint32_t receiver) const {
    // Only the equality/hash contract is stable between processes.
    uint32_t result = 2166136261u;
    const auto& entry = get(receiver);
    if (entry.absolute()) {
        for (const unsigned char c : identity(entry.value)) result = (result ^ c) * 16777619u;
    } else {
        for (const char16_t c : entry.relative) result = (result ^ c) * 16777619u;
    }
    return result;
}

UriValues::Builder UriValues::builder_parts(const HttpUri& value, StringPool& strings) const {
    const auto save = [&](View part) { return domain_metadata_string(strings, part); };
    const View credentials = value.user_info();
    const auto colon = credentials.find(':');
    const auto password = colon == View::npos ? View{} : credentials.substr(colon + 1);
    return {save(value.scheme()), save(value.host()), value.port(), save(value.absolute_path()),
            save(value.query()), save(value.fragment()), save(credentials.substr(0, colon)), save(password), 0};
}

uint32_t UriValues::describe_builder(uint32_t receiver, StringPool& strings) const {
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    if (receiver > builders_.size()) throw StorageError{3, "invalid URI builder handle"};
    const auto& builder = builders_[receiver - 1];
    const auto& scheme = strings.text(builder.scheme);
    const auto& host = strings.text(builder.host);
    const auto& user = strings.text(builder.user);
    const auto& password = strings.text(builder.password);
    const auto& path = strings.text(builder.path);
    if (user.empty() && !password.empty()) throw StorageError{6, "System.UriFormatException"};
    std::u16string result;
    if (!scheme.empty()) {
        result += scheme;
        if (scheme == u"http" || scheme == u"https") result += u"://";
        else throw StorageError{5, "unsupported URI builder protocol"};
    }
    if (!user.empty()) {
        result += user;
        if (!password.empty()) {
            result.push_back(':');
            result += password;
        }
        result.push_back('@');
    }
    result += host;
    if (!host.empty()) {
        if (builder.port != UINT32_MAX) {
            result.push_back(':');
            const auto port = std::to_string(builder.port);
            result.append(port.begin(), port.end());
        }
        if (!path.empty() && path.front() != '/') result.push_back('/');
    }
    result += path;
    result += strings.text(builder.query);
    result += strings.text(builder.fragment);
    if (result.size() > 65519) throw StorageError{5, "URI builder output limit"};
    return strings.create(result);
}

uint32_t UriValues::builder_uri(uint32_t receiver, StringPool& strings) {
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    if (receiver > builders_.size()) throw StorageError{3, "invalid URI builder handle"};
    auto& builder = builders_[receiver - 1];
    if (!builder.cached) {
        const auto original = describe_builder(receiver, strings);
        auto value = parse_builder(strings.text(original));
        auto normalized = builder_parts(value, strings);
        normalized.cached = static_cast<uint32_t>(publish(std::move(value), original).bits);
        builder = normalized;
    }
    return builder.cached;
}

Number UriValues::invoke_builder(const Call& call, uint32_t receiver, const Arguments& args, StringPool& strings) {
    const auto op = static_cast<Op>(call.id);
    const auto arg = [&](size_t i) { return static_cast<uint32_t>(args[i].bits); };
    const auto input = [&](size_t i) -> Text {
        if (!arg(i)) return {};
        const auto& value = strings.text(arg(i));
        if (value.size() > 65519) throw StorageError{5, "URI builder input limit"};
        return value;
    };
    if (call.builtin == Builtin::UriBuilderCtor) {
        if (builders_.size() >= 8192) throw StorageError{7, "URI builder storage limit"};
        Builder builder{};
        if (op == Op::BuilderSource) {
            if (!arg(0)) throw UriFailure{"System.ArgumentNullException", u"uri"};
            const auto& entry = get(arg(0));
            if (!entry.absolute()) throw StorageError{6, "System.InvalidOperationException"};
            builder = builder_parts(entry.value, strings);
        } else if (op == Op::BuilderString) {
            if (!arg(0)) throw UriFailure{"System.ArgumentNullException", u"uriString"};
            const auto value = input(0);
            const auto parsed = relative_input(value) ? parse_builder(u"http://" + std::u16string(value)) :
                                                        parse_builder(value);
            builder = builder_parts(parsed, strings);
        } else {
            const auto empty = strings.create({});
            const auto count = call.signature.parameters.size();
            builder = {count ? scheme_id(input(0), strings) : strings.create(u"http"),
                       count ? host_id(input(1), strings) : strings.create(u"localhost"),
                       count >= 3 ? checked_port(arg(2)) : UINT32_MAX,
                       count >= 4 ? path_id(input(3), strings) : strings.create(u"/"),
                       empty, empty, empty, empty, 0};
            if (count == 5 && !input(4).empty()) {
                const auto extra = input(4);
                if (extra.front() != '?' && extra.front() != '#')
                    throw UriFailure{"System.ArgumentException", u"extraValue"};
                const auto fragment = extra.find('#');
                builder.query = strings.create(extra.substr(0, fragment));
                if (fragment != Text::npos) builder.fragment = strings.create(extra.substr(fragment));
            }
        }
        builders_.push_back(builder);
        return {Kind::UriBuilder, builders_.size()};
    }
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    if (receiver > builders_.size()) throw StorageError{3, "invalid URI builder handle"};
    auto& builder = builders_[receiver - 1];
    switch (op) {
    case Op::Scheme: return {Kind::String, builder.scheme};
    case Op::Host: return {Kind::String, builder.host};
    case Op::Path: return {Kind::String, builder.path};
    case Op::Query: return {Kind::String, builder.query};
    case Op::Fragment: return {Kind::String, builder.fragment};
    case Op::User: return {Kind::String, builder.user};
    case Op::Password: return {Kind::String, builder.password};
    case Op::Port: return {Kind::I32, builder.port};
    case Op::BuilderUri: return {Kind::Uri, builder_uri(receiver, strings)};
    case Op::Display: return {Kind::String, describe_builder(receiver, strings)};
    case Op::Hash: return {Kind::I32, hash(builder_uri(receiver, strings))};
    case Op::SetScheme: builder.scheme = scheme_id(input(0), strings); break;
    case Op::SetHost: builder.host = host_id(input(0), strings); break;
    case Op::SetPath: builder.path = path_id(input(0), strings); break;
    case Op::SetQuery: builder.query = prefixed(input(0), '?', strings); break;
    case Op::SetFragment: builder.fragment = prefixed(input(0), '#', strings); break;
    case Op::SetUser: builder.user = strings.create(input(0)); break;
    case Op::SetPassword: builder.password = strings.create(input(0)); break;
    case Op::SetPort: builder.port = checked_port(arg(0)); break;
    default: throw StorageError{3, "invalid URI builder operation"};
    }
    builder.cached = 0;
    return {};
}

Number UriValues::invoke(const Call& call, uint32_t receiver, Arguments& args, StringPool& strings) {
    if (call.owner.kind == Kind::UriBuilder) return invoke_builder(call, receiver, args, strings);
    const auto first = args[0], second = args[1];
    const auto op = static_cast<Op>(call.id);
    const auto a = static_cast<uint32_t>(first.bits), b = static_cast<uint32_t>(second.bits);
    const auto number = [](uint32_t n) { return Number{Kind::I32, n}; };
    const auto output = [&](View s) { return Number{Kind::String, domain_metadata_string(strings, s)}; };
    switch (op) {
    case Op::CreateEscaped: case Op::CombineEscaped:
    case Op::Create: case Op::CreateKind: case Op::Combine: case Op::CombineUri:
    case Op::TryKind: case Op::TryString: case Op::TryUri: case Op::WellFormed: {
        HttpUri value;
        UriStatus status = UriStatus::Format;
        uint32_t original = 0;
        bool relative = false;
        const bool attempt = op == Op::TryKind || op == Op::TryString || op == Op::TryUri;
        if (attempt) args[2] = {Kind::Uri, 0};
        const bool create = op == Op::Create || op == Op::CreateEscaped;
        const bool escaped = (op == Op::CreateEscaped && b) || (op == Op::CombineEscaped && args[2].bits);
        if (create || op == Op::CreateKind || op == Op::TryKind || op == Op::WellFormed) {
            if (!a) {
                if (attempt || op == Op::WellFormed) return number(0);
                throw UriFailure{"System.ArgumentNullException", u"uriString"};
            }
            original = a;
            const auto& input = strings.text(a);
            status = parse_kind(input, create ? 1u : b, value, relative);
            if (op == Op::WellFormed && status != UriStatus::Unsupported)
                return number(status == UriStatus::Success && well_formed(input, !relative));
        } else {
            if (attempt && !b) return number(0);
            if (!a && !attempt) throw UriFailure{"System.ArgumentNullException", u"baseUri"};
            const auto* base = a ? &get(a) : nullptr;
            if ((!base || !base->absolute()) && op != Op::TryString) {
                if (attempt) return number(0);
                throw UriFailure{"System.ArgumentOutOfRangeException", u"baseUri"};
            }
            const bool object = op == Op::CombineUri || op == Op::TryUri;
            const auto* other = object && b ? &get(b) : nullptr;
            if (other && other->absolute()) {
                if (!attempt) return publish(other->value, other->original, other->user_escaped);
                args[2] = second;
                return number(1);
            }
            const auto input = other ? Text(other->relative) : b ? Text(strings.text(b)) : Text{};
            if (!base || !base->absolute()) {
                status = parse_kind(input, 0, value, relative);
                if (relative) return number(0);
                original = b;
            } else {
                status = HttpUri::resolve(base->value, input, value);
                if (status == UriStatus::Success) original = merged_original(base->value, input, strings);
            }
        }
        if (status == UriStatus::Format && attempt) return number(0);
        if (status == UriStatus::Format) throw StorageError{6, "System.UriFormatException"};
        if (status != UriStatus::Success) throw StorageError{5, "unsupported URI syntax"};
        if (escaped && (!original || !preescaped_ascii(strings.text(original))))
            throw StorageError{5, "unsupported user-escaped URI spelling"};
        const auto result = relative ? publish_relative(original, strings) : publish(std::move(value), original, escaped);
        if (!attempt) return result;
        args[2] = result;
        return number(1);
    }
    case Op::Equal: return number(equal(a, b));
    case Op::NotEqual: return number(!equal(a, b));
    case Op::CheckScheme: return number(a && valid_scheme(strings.text(a)));
    case Op::CheckHost: return number(a ? check_host(strings.text(a)) : 0);
    case Op::Compare: {
        if (!a || !b) return number(a == b ? 0 : a ? 1 : UINT32_MAX);
        const auto& left = get(a);
        const auto& right = get(b);
        if (left.absolute() != right.absolute()) return number(left.absolute() ? 1 : UINT32_MAX);
        const auto flags = static_cast<uint32_t>(args[2].bits);
        const auto format = static_cast<uint32_t>(args[3].bits);
        const auto mode = static_cast<uint32_t>(args[4].bits);
        if (mode > 5) throw UriFailure{"System.ArgumentException", u"comparisonType"};
        if (mode < 4) throw StorageError{5, "culture-aware URI comparison unavailable"};
        const auto spelling = [&](const Entry& item) -> Text {
            if (!item.absolute()) return item.relative;
            return strings.text(domain_metadata_string(strings, components(item.value, flags, format)));
        };
        const auto lhs = spelling(left);
        const auto rhs = spelling(right);
        return number(static_cast<uint32_t>(compare_char_text(lhs, rhs, mode == 5)));
    }
    case Op::IsHex: return number(hex(a) >= 0);
    case Op::FromHex:
        if (hex(a) < 0) throw UriFailure{"System.ArgumentException", u"digit"};
        return number(static_cast<uint32_t>(hex(a)));
    case Op::HexEscape: {
        if (a > 255) throw UriFailure{"System.ArgumentOutOfRangeException", u"character"};
        std::string encoded;
        encode(encoded, a);
        return output(encoded);
    }
    case Op::HexUnescape: {
        if (b > 0x7fffffff) throw UriFailure{"System.ArgumentOutOfRangeException", u"index"};
        if (!a) throw StorageError{6, "System.NullReferenceException"};
        const auto& source = strings.text(a);
        if (b >= source.size()) throw UriFailure{"System.ArgumentOutOfRangeException", u"index"};
        const auto byte = escaped_byte(source, b);
        args[1] = number(b + (byte < 0 ? 1 : 3));
        return number(byte < 0 ? source[b] : static_cast<uint32_t>(byte));
    }
    case Op::HexEncoding: {
        if (!a) throw StorageError{6, "System.NullReferenceException"};
        const auto& s = strings.text(a);
        // The framework tests the signed, unchecked length-minus-index
        // before indexing. Very negative indexes can wrap to a negative length.
        const auto remaining = static_cast<uint32_t>(s.size()) - b;
        if (remaining < 3 || remaining > 0x7fffffffu) return number(0);
        if (b >= s.size()) throw StorageError{6, "System.IndexOutOfRangeException"};
        return number(s[b] == '%' && hex(s[b + 1]) >= 0 && hex(s[b + 2]) >= 0);
    }
    case Op::EscapeData: case Op::EscapeUri:
        if (!a) throw UriFailure{"System.ArgumentNullException", u"stringToEscape"};
        return output(escape_data(strings.text(a), op == Op::EscapeUri ? EscapeMode::Uri : EscapeMode::Data));
    case Op::UnescapeData: {
        if (!a) throw UriFailure{"System.ArgumentNullException", u"stringToUnescape"};
        const auto& s = strings.text(a);
        if (s.find(u'%') == Text::npos) return {Kind::String, a};
        if (s.size() > 65519) throw StorageError{5, "URI unescape input limit"};
        return {Kind::String, strings.create(relative_display(s, true))};
    }
    default: break;
    }
    const auto& entry = get(receiver);
    const auto& value = entry.value;
    if (op == Op::WellFormedOriginal) return number(well_formed(strings.text(entry.original), entry.absolute()));
    if (op == Op::Components) {
        if (entry.absolute()) return output(components(value, a, b));
        if (a != 0x80000000) throw StorageError{6, "System.InvalidOperationException"};
        if (b > 3) throw UriFailure{"System.ArgumentOutOfRangeException", u"format"};
        const auto normalized = relative_display(entry.relative, b == 2, true);
        if (b == 1) return output(escape_data(normalized, EscapeMode::Serialization));
        return {Kind::String, strings.create(normalized)};
    }
    if (op == Op::RelativeString) {
        if (!a) throw UriFailure{"System.ArgumentNullException", u"toUri"};
        const auto& other = get(a);
        if (!entry.absolute() || !other.absolute()) throw StorageError{6, "System.InvalidOperationException"};
        if (!same_origin(value, other.value)) return {Kind::String, describe(a, strings)};
        return output(relative_path(value.absolute_path(), other.value.absolute_path(), false));
    }
    if (op == Op::MakeRelative || op == Op::IsBase) {
        if (!a) throw UriFailure{"System.ArgumentNullException", u"uri"};
        const auto& other = get(a);
        if (op == Op::MakeRelative) {
            if (!entry.absolute() || !other.absolute()) throw StorageError{6, "System.InvalidOperationException"};
            const auto& target = other.value;
            if (!same_origin(value, target)) return first;
            auto result = relative_path(value.absolute_path(), target.absolute_path());
            result += target.query();
            result += target.fragment();
            return publish_relative(domain_metadata_string(strings, result), strings);
        }
        if (!entry.absolute()) return number(0);
        HttpUri resolved;
        if (!other.absolute()) {
            const auto status = HttpUri::resolve(value, other.relative, resolved);
            if (status == UriStatus::Unsupported) throw StorageError{5, "unsupported URI reference"};
            if (status != UriStatus::Success) return number(0);
        }
        const auto& target = other.absolute() ? other.value : resolved;
        const auto& path = value.absolute_path();
        const auto length = path.rfind('/') + 1;
        return number(same_origin(value, target) && target.absolute_path().compare(0, length, path, 0, length) == 0);
    }
    if (!entry.absolute() && op != Op::Original && op != Op::UserEscaped && op != Op::IsAbsolute &&
        op != Op::Equals && op != Op::Hash && op != Op::Display) {
        throw StorageError{6, "System.InvalidOperationException"};
    }
    const auto& host = value.host();
    switch (op) {
    case Op::Scheme: return output(value.scheme());
    case Op::Port: return number(value.port());
    case Op::Host: return output(host);
    case Op::HostType: return number(host_type(host));
    case Op::Dns: case Op::Idn: return output(host.front() == '[' ? host.substr(1, host.size() - 2) : host);
    case Op::User: return output(value.user_info());
    case Op::Path: return output(value.absolute_path());
    case Op::LocalPath: return output(unescape(value.absolute_path(), false));
    case Op::PathQuery: return output(value.path_and_query());
    case Op::Absolute: return output(value.absolute_uri());
    case Op::Authority: return output(value.authority());
    case Op::Query: return output(value.query());
    case Op::Fragment: return output(value.fragment());
    case Op::Default: return number(value.is_default_port());
    case Op::Loopback:
        return number(host == "localhost" || host == "[::1]" ||
                      (host_type(host) == 3 && host.compare(0, 4, "127.") == 0));
    case Op::IsAbsolute: return number(entry.absolute());
    case Op::UserEscaped: return number(entry.user_escaped);
    case Op::IsFile: case Op::IsUnc: return number(0);
    case Op::Equals: return number(equal(receiver, a));
    case Op::Hash: return number(hash(receiver));
    case Op::Original:
        if (entry.original) return {Kind::String, entry.original};
        throw StorageError{5, "merged URI original spelling unavailable"};
    case Op::Display: return {Kind::String, describe(receiver, strings)};
    case Op::Left: {
        const auto full = value.absolute_uri();
        if (a == 0) return output(value.scheme() + "://");
        if (a > 3) throw UriFailure{"System.ArgumentException", u"part"};
        const auto suffix = value.fragment().size() + (a < 3 ? value.query().size() : 0) +
                            (a < 2 ? value.absolute_path().size() : 0);
        return output(full.substr(0, full.size() - suffix));
    }
    case Op::Segments: {
        const auto& path = value.absolute_path();
        const auto length = std::count(path.begin(), path.end(), '/') + (path.back() == '/' ? 0 : 1);
        const auto array = strings.new_array(static_cast<int32_t>(length));
        int32_t index = 0;
        for (size_t i = 0; i < path.size();) {
            const auto end = path.find('/', i);
            const auto next = end == View::npos ? path.size() : end + 1;
            strings.set_element(array, index++, domain_metadata_string(strings, View(path).substr(i, next - i)));
            i = next;
        }
        return {Kind::StringArray, array};
    }
    default: throw StorageError{3, "invalid URI operation"};
    }
}

}  // namespace novaclr::vm::typed
