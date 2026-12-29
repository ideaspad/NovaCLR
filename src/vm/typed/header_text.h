#ifndef NOVACLR_VM_TYPED_HEADER_TEXT_H
#define NOVACLR_VM_TYPED_HEADER_TEXT_H

#include "vm/typed/header_record.h"
#include "vm/typed/io_reader.h"

#include <iterator>

namespace novaclr::vm::typed::header_record {

using io_record::BadArgument;
using Text = std::u16string_view;

struct FieldName {
    Text name;
    bool list = false;
};

// The first twenty enum values coincide. The remainder use distinct tables.
inline constexpr FieldName common[] = {
    {u"Cache-Control", true}, {u"Connection", true}, {u"Date"}, {u"Keep-Alive"},
    {u"Pragma", true}, {u"Trailer", true}, {u"Transfer-Encoding", true}, {u"Upgrade", true},
    {u"Via", true}, {u"Warning", true}, {u"Allow", true}, {u"Content-Length"}, {u"Content-Type"},
    {u"Content-Encoding", true}, {u"Content-Language", true}, {u"Content-Location"},
    {u"Content-MD5"}, {u"Content-Range"}, {u"Expires"}, {u"Last-Modified"}
};
inline constexpr FieldName request_fields[] = {
    {u"Accept", true}, {u"Accept-Charset", true}, {u"Accept-Encoding", true},
    {u"Accept-Language", true}, {u"Authorization", true}, {u"Cookie", true}, {u"Expect", true},
    {u"From"}, {u"Host"}, {u"If-Match", true}, {u"If-Modified-Since"}, {u"If-None-Match", true},
    {u"If-Range"}, {u"If-Unmodified-Since"}, {u"Max-Forwards"}, {u"Proxy-Authorization", true},
    {u"Referer"}, {u"Range", true}, {u"Te", true}, {u"Translate"}, {u"User-Agent"}
};
inline constexpr FieldName response_fields[] = {
    {u"Accept-Ranges", true}, {u"Age"}, {u"ETag"}, {u"Location"}, {u"Proxy-Authenticate", true},
    {u"Retry-After"}, {u"Server"}, {u"Set-Cookie"}, {u"Vary", true}, {u"WWW-Authenticate"}
};

inline Text field_name(bool request, uint32_t index) {
    if (index < std::size(common)) return common[index].name;
    index -= static_cast<uint32_t>(std::size(common));
    if (request && index < std::size(request_fields)) return request_fields[index].name;
    if (!request && index < std::size(response_fields)) return response_fields[index].name;
    throw StorageError{6, "System.IndexOutOfRangeException"};
}

inline bool list_field(Text name) {
    const auto found = [name](const auto& fields) {
        for (const auto& field : fields)
            if (field.list && !compare_char_text(name, field.name, true)) return true;
        return false;
    };
    return found(common) || found(request_fields) || found(response_fields) ||
           !compare_char_text(name, u"Proxy-Connection", true);
}

inline void validate_name(Text name) {
    for (const auto ch : name) {
        constexpr Text punctuation = u"!#$%&*+-.^_\x0060|~";
        if ((ch >= u'a' && ch <= u'z') || (ch >= u'A' && ch <= u'Z') ||
            (ch >= u'0' && ch <= u'9') || punctuation.find(ch) != Text::npos) continue;
        throw BadArgument{"System.ArgumentException", u"name"};
    }
}

inline Text trim(Text value) {
    constexpr Text whitespace = u" \t\r\n\v\f";
    const auto start = value.find_first_not_of(whitespace);
    if (start == Text::npos) return {};
    return value.substr(start, value.find_last_not_of(whitespace) - start + 1);
}

inline Text checked_value(Text input) {
    const auto value = trim(input);
    for (size_t i = 0; i < value.size(); ++i) {
        // WebHeaderCollection classifies the low byte of each UTF-16 unit.
        const auto ch = static_cast<uint8_t>(value[i]);
        if (ch == u'\t' || (ch >= 32 && ch != 127)) continue;
        if (i + 1 < value.size()) {
            const auto next = static_cast<uint8_t>(value[i + 1]);
            if ((ch == u'\r' && next == u'\n') ||
                (ch == u'\n' && (next == u' ' || next == u'\t'))) continue;
        }
        throw BadArgument{"System.ArgumentException", u"value"};
    }
    return value;
}

// GetValues(index) uses the original stored lines. Only GetValues(name)
// splits known list-valued fields and excludes a terminal empty segment.
inline void split_values(std::vector<uint32_t>& parts, Text value, StringPool& strings) {
    bool quoted = false;
    size_t start = 0;
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] == u'"') quoted = !quoted;
        if (value[i] != u',' || quoted) continue;
        if (parts.size() >= 65536) throw StorageError{7, "header value budget exhausted"};
        parts.push_back(strings.create(trim(value.substr(start, i - start))));
        start = i + 1;
    }
    if (start != value.size()) {
        if (parts.size() >= 65536) throw StorageError{7, "header value budget exhausted"};
        parts.push_back(strings.create(trim(value.substr(start))));
    }
}

} // namespace novaclr::vm::typed::header_record
#endif
