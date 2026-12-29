#ifndef NOVACLR_VM_TYPED_DISTINGUISHED_NAME_H
#define NOVACLR_VM_TYPED_DISTINGUISHED_NAME_H

#include "vm/typed/certificate_bind.h"
#include "vm/typed/certificate_der.h"
#include "vm/typed/time_value.h"

namespace novaclr::vm::typed::cert_data {

struct Attribute {
    View label;
    View oid;
    Op operation;
    const char16_t* parameter;
};

// Local, culture-independent X.500 attributes. No machine OID registration,
// certificate store or native handle is consulted.
inline constexpr Attribute attributes[] = {
    {u"CN", u"2.5.4.3", Op::Common, u"commonName"},
    {u"C", u"2.5.4.6", Op::Country, u"twoLetterCode"},
    {u"DC", u"0.9.2342.19200300.100.1.25", Op::Domain, u"domainComponent"},
    {u"E", u"1.2.840.113549.1.9.1", Op::Email, u"emailAddress"},
    {u"L", u"2.5.4.7", Op::Locality, u"localityName"},
    {u"O", u"2.5.4.10", Op::Organization, u"organizationName"},
    {u"OU", u"2.5.4.11", Op::Unit, u"organizationalUnitName"},
    {u"S", u"2.5.4.8", Op::State, u"stateOrProvinceName"},
    {u"SN", u"2.5.4.4", Op::Create, nullptr},
    {u"STREET", u"2.5.4.9", Op::Create, nullptr},
    {u"T", u"2.5.4.12", Op::Create, nullptr},
    {u"G", u"2.5.4.42", Op::Create, nullptr},
    {u"SERIALNUMBER", u"2.5.4.5", Op::Create, nullptr}
};

inline char16_t upper(char16_t c) {
    return c >= u'a' && c <= u'z' ? static_cast<char16_t>(c - 32) : c;
}

inline bool same_label(View text, View label) {
    if (text.size() != label.size()) return false;
    for (size_t i = 0; i < text.size(); ++i) if (upper(text[i]) != label[i]) return false;
    return true;
}

inline View number_for(View label) {
    if (same_label(label, u"ST")) return u"2.5.4.8";
    if (same_label(label, u"EMAIL")) return u"1.2.840.113549.1.9.1";
    for (const auto& item : attributes) if (same_label(label, item.label)) return item.oid;
    return {};
}

inline View label_for(View oid) {
    for (const auto& item : attributes) if (item.oid == oid) return item.label;
    return {};
}

inline bool printable(char16_t c) {
    return (c >= u'0' && c <= u'9') || (upper(c) >= u'A' && upper(c) <= u'Z') ||
           View(u" '()+,-./:=?").find(c) != View::npos;
}

inline Buffer field(View oid, View text, uint32_t flags) {
    const auto literal = label_for(oid);
    const bool ascii = literal == u"E" || literal == u"DC";
    const bool narrow = literal == u"C" || literal == u"SERIALNUMBER";
    const bool basic = std::all_of(text.begin(), text.end(), printable);
    uint8_t tag = 19;
    if (ascii) tag = 22;
    else if (!narrow && ((flags & 16384) || (!basic && (flags & 4096)))) tag = 12;
    else if (!basic) {
        if (narrow) invalid_data();
        if (flags & 8192) throw StorageError{5, "T61 name encoding unsupported"};
        tag = 30;
    }
    Buffer encoded;
    if (tag == 12) encoded = interval_utf8(text);
    else {
        for (auto c : text) {
            if (tag == 30) encoded.push_back(static_cast<uint8_t>(c >> 8));
            else if (c > 127) invalid_data();
            encoded.push_back(static_cast<uint8_t>(c));
        }
    }
    auto value = encode_id(oid);
    append(value, encode(tag, encoded));
    return encode(48, value);
}

inline Buffer builder_field(Op op, uint32_t input, View text) {
    for (const auto& item : attributes) {
        if (item.operation != op) continue;
        require(input, item.parameter);
        if (text.empty()) invalid_argument(item.parameter);
        Text country;
        if (op == Op::Country) {
            if (text.size() != 2) invalid_argument(item.parameter);
            for (auto c : text) {
                if (upper(c) < u'A' || upper(c) > u'Z') invalid_argument(item.parameter);
                country += upper(c);
            }
            text = country;
        }
        if (op == Op::Email || op == Op::Domain)
            for (auto c : text) if (c > 127) invalid_argument(item.parameter);
        return encode(49, field(item.oid, text, 16384));
    }
    throw StorageError{3, "unknown name attribute"};
}

inline Buffer name_data(const std::vector<Buffer>& sets, bool reversed) {
    Buffer data;
    for (size_t i = 0; i < sets.size(); ++i) append(data, sets[reversed ? sets.size() - i - 1 : i]);
    return encode(48, data);
}

inline void check_flags(uint32_t flags) {
    if (flags & ~0x71f1u) invalid_argument();
}

inline bool whitespace(char16_t c) { return c == u' ' || c == u'\t' || c == u'\r' || c == u'\n'; }

inline bool separator(char16_t c, uint32_t flags) {
    if (c == u'+') return !(flags & 32);
    if (flags & 16) return c == u';';
    if (flags & 128) return c == u',';
    if (flags & 256) return c == u'\r' || c == u'\n';
    return c == u',' || c == u';' || c == u'\r' || c == u'\n';
}

inline Buffer parse_name(View text, uint32_t flags) {
    check_flags(flags);
    std::vector<Buffer> sets;
    std::vector<Buffer> fields;
    auto skip = [&] {
        while (!text.empty() && whitespace(text.front())) text.remove_prefix(1);
    };
    skip();
    while (!text.empty()) {
        const auto marker = text.find(u'=');
        if (marker == View::npos) invalid_data();
        auto key = text.substr(0, marker);
        while (!key.empty() && whitespace(key.back())) key.remove_suffix(1);
        auto oid = number_for(key);
        if (oid.empty()) {
            if (same_label(key.substr(0, 4), u"OID.")) key.remove_prefix(4);
            oid = key;
        }
        text.remove_prefix(marker + 1);
        skip();
        Text value;
        if (!text.empty() && text.front() == u'"' && !(flags & 64)) {
            text.remove_prefix(1);
            for (;;) {
                if (text.empty()) invalid_data();
                const auto c = text.front();
                text.remove_prefix(1);
                if (c == u'"') {
                    if (text.empty() || text.front() != u'"') break;
                    text.remove_prefix(1);
                }
                value += c;
            }
            while (!text.empty() && !separator(text.front(), flags) && whitespace(text.front())) text.remove_prefix(1);
            if (!text.empty() && !separator(text.front(), flags)) invalid_data();
        } else {
            while (!text.empty() && !separator(text.front(), flags)) {
                value += text.front();
                text.remove_prefix(1);
            }
            while (!value.empty() && whitespace(value.back())) value.pop_back();
        }
        if (fields.size() >= 4096 || sets.size() >= 4096) throw StorageError{7, "directory name field limit"};
        fields.push_back(field(oid, value, flags));
        if (text.empty() || text.front() != u'+') {
            std::sort(fields.begin(), fields.end());
            Buffer content;
            for (const auto& part : fields) append(content, part);
            sets.push_back(encode(49, content));
            fields.clear();
        }
        if (!text.empty()) text.remove_prefix(1);
        skip();
    }
    if (!fields.empty()) invalid_data();
    return name_data(sets, (flags & 1) != 0);
}

inline Text decode_text(uint8_t tag, Reader input) {
    Text result;
    while (input.size()) {
        uint32_t c = input.get();
        if (tag == 30) c = c * 256 + input.get();
        else if (tag == 12 && c >= 128) {
            if (c < 194 || c > 244) invalid_data();
            const unsigned count = c < 224 ? 1 : c < 240 ? 2 : 3;
            c &= 63 >> count;
            for (unsigned i = 0; i < count; ++i) {
                const auto next = input.get();
                if ((next & 192) != 128) invalid_data();
                c = (c << 6) | (next & 63);
            }
            if ((count == 2 && c < 2048) || (count == 3 && c < 65536) ||
                c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff)) invalid_data();
        } else if (tag != 12 && tag != 19 && tag != 22 && tag != 18) {
            throw StorageError{5, "unsupported directory string encoding"};
        }
        if (c >= 65536) {
            c -= 65536;
            result += static_cast<char16_t>(0xd800 + (c >> 10));
            c = 0xdc00 + (c & 1023);
        }
        result += static_cast<char16_t>(c);
    }
    return result;
}

inline Text render_name(const Buffer& data, uint32_t flags, bool multiline) {
    check_flags(flags);
    std::vector<Text> parts;
    try {
        auto sequence = Reader(data).single(48);
        while (sequence.size()) {
            auto set = sequence.read(49);
            Text part;
            while (set.size()) {
                auto pair = set.read(48);
                const auto number = decode_id(pair.read(6));
                const auto label = label_for(number);
                if (!part.empty()) part += (flags & 32) ? u" " : u" + ";
                if (label.empty()) part += u"OID." + number;
                else part += label;
                part += u'=';
                const auto tag = pair.peek();
                const auto value = decode_text(tag, pair.single(tag));
                const bool quote = !(flags & 64) &&
                    (value.empty() || whitespace(value.front()) || whitespace(value.back()) ||
                     value.find_first_of(u",+=\"\n<>#;\r") != Text::npos);
                if (quote) part += u'"';
                for (const auto c : value) {
                    part += c;
                    if (quote && c == u'"') part += u'"';
                }
                if (quote) part += u'"';
                bounded(part.size());
            }
            if (parts.size() >= 4096) throw StorageError{7, "directory name field limit"};
            parts.push_back(std::move(part));
        }
    } catch (const Error&) {
        return {};
    }
    if (flags & 1) std::reverse(parts.begin(), parts.end());
    const auto* delimiter = (flags & 16) ? u"; " : (multiline || (flags & 256)) ? u"\r\n" : u", ";
    Text result;
    for (const auto& part : parts) {
        if (!result.empty()) result += delimiter;
        result += part;
        bounded(result.size());
    }
    if (multiline && !result.empty()) result += delimiter;
    return result;
}

}  // namespace novaclr::vm::typed::cert_data
#endif
