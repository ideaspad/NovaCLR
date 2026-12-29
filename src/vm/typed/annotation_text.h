#ifndef NOVACLR_VM_TYPED_ANNOTATION_TEXT_H
#define NOVACLR_VM_TYPED_ANNOTATION_TEXT_H

#include "vm/typed/annotation_bind.h"
#include "vm/typed/char_bind.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

namespace novaclr::vm::typed::annotations {

struct Error {
    const char* reason;
    const char16_t* parameter = nullptr;
    uint32_t message = 0;
};

struct Settings {
    uint32_t data_type = 0, custom = 0, format = 0, values = 0;
    uint32_t message = 0;
    uint32_t resource = 0;
    uint32_t resource_type = 0;
    uint32_t extensions = 0;
    bool parse = false, convert = false, exclude_min = false, exclude_max = false;
    bool text_limits = false, converted = false;
    int32_t minimum = 0, maximum = 0;
};

inline std::u16string number(int32_t value) {
    const auto s = std::to_string(value);
    return {s.begin(), s.end()};
}

inline bool parse_integer(std::u16string_view text, int32_t& value) {
    while (!text.empty() && char_value(CharOp::IsWhiteSpace, text.front())) text.remove_prefix(1);
    while (!text.empty() && char_value(CharOp::IsWhiteSpace, text.back())) text.remove_suffix(1);
    const bool minus = !text.empty() && text.front() == u'-';
    if (minus || (!text.empty() && text.front() == u'+')) text.remove_prefix(1);
    if (text.empty()) return false;
    int64_t magnitude = 0;
    for (const auto c : text) {
        if (c < u'0' || c > u'9') return false;
        magnitude = magnitude * 10 + (c - u'0');
        if (magnitude > static_cast<int64_t>(INT32_MAX) + (minus ? 1 : 0)) return false;
    }
    value = static_cast<int32_t>(minus ? -magnitude : magnitude);
    return true;
}

inline bool valid_base64(std::u16string_view text) {
    size_t count = 0, padding = 0;
    for (const auto c : text) {
        if (c == ' ' || c == '\n' || c == '\t' || c == '\r') continue;
        ++count;
        if (c == '=') {
            if (++padding > 2) return false;
        } else if (padding || !(char_value(CharOp::IsAsciiLetterOrDigit, c) || c == '+' || c == '/'))
            return false;
    }
    return count % 4 == 0;
}

inline bool valid_email(std::u16string_view text) {
    const auto at = text.find(u'@');
    return at != text.npos && at > 0 && at + 1 < text.size() && text.rfind(u'@') == at &&
           text.find_first_of(u"\r\n") == text.npos;
}

inline bool valid_url(std::u16string_view text) {
    for (const auto prefix : {std::u16string_view(u"http://"), std::u16string_view(u"https://"),
                              std::u16string_view(u"ftp://")}) {
        if (!compare_char_text(text.substr(0, prefix.size()), prefix, true)) return true;
    }
    return false;
}

inline std::u16string_view extensions(const Settings& settings, StringPool& strings) {
    if (settings.extensions) {
        const auto& text = strings.text(settings.extensions);
        for (const auto c : text) if (!char_value(CharOp::IsWhiteSpace, c)) return text;
    }
    return u"png,jpg,jpeg,gif";
}

inline std::u16string extension_list(const Settings& settings, StringPool& strings) {
    std::u16string list(1, u'.');
    for (const auto c : extensions(settings, strings)) {
        if (c == u',' ) list += u", .";
        else if (c != u'.' && c != u' ') list += static_cast<char16_t>(char_case(c, false));
    }
    return list;
}

inline bool valid_extension(std::u16string_view text, const Settings& settings, StringPool& strings) {
    const auto dot = text.rfind(u'.');
    if (dot == text.npos || dot + 1 == text.size()) return false;
    const auto suffix = text.substr(dot);
    const auto list = extension_list(settings, strings);
    std::u16string_view remaining(list);
    while (!remaining.empty()) {
        const auto comma = remaining.find(u',');
        if (!compare_char_text(remaining.substr(0, comma), suffix, true)) return true;
        if (comma == remaining.npos) break;
        remaining.remove_prefix(comma + 2);
    }
    return false;
}

inline std::u16string_view preset(Rule kind) {
    switch (kind) {
    case Rule::Allowed: return u"The {0} field does not equal any of the values specified in AllowedValuesAttribute.";
    case Rule::Denied: return u"The {0} field equals one of the values specified in DeniedValuesAttribute.";
    case Rule::DataType: return u"The field {0} is invalid.";
    case Rule::Base64: return u"The {0} field is not a valid Base64 encoding.";
    case Rule::Email: return u"The {0} field is not a valid e-mail address.";
    case Rule::Url: return u"The {0} field is not a valid fully-qualified http, https, or ftp URL.";
    case Rule::Extensions: return u"The {0} field only accepts files with the following extensions: {1}";
    default: return {};
    }
}

// Restrict formatting to the numbered placeholders provided by these
// validation attributes. Never silently drop a user-supplied format clause.
inline uint32_t substitute(std::u16string_view format, const std::array<std::u16string, 3>& values,
                           size_t count, StringPool& strings) {
    std::u16string output;
    for (size_t i = 0; i < format.size(); ++i) {
        if (output.size() >= (1u << 20)) throw StorageError{7, "validation message limit"};
        const auto c = format[i];
        if (c != '{' && c != '}') { output += c; continue; }
        if (i + 1 < format.size() && format[i + 1] == c) { output += c; ++i; continue; }
        if (c != '{' || i + 2 >= format.size() || format[i + 1] < '0' || format[i + 1] > '9')
            throw Error{"System.FormatException"};
        const auto index = static_cast<size_t>(format[i + 1] - '0');
        if (index >= count) throw Error{"System.FormatException"};
        if (format[i + 2] != '}') throw StorageError{5, "unsupported validation message format"};
        if (values[index].size() > (1u << 20) - output.size()) throw StorageError{7, "validation message limit"};
        output += values[index];
        i += 2;
    }
    return strings.create(output);
}

}  // namespace novaclr::vm::typed::annotations
#endif
