// Included by uri_value.cpp inside its private namespace. All operations are
// local transformations. No host name lookup, transport or scheme registration.
constexpr uint32_t http_operation_flag = 0x40000u;
enum class HttpOp : uint32_t {
    Scheme, Restricted, HtmlEncode, HtmlDecode, Attribute, Script,
    Encode, Decode, EncodeBytes, DecodeBytes, Unicode, UnicodeBytes, Path
};

bool bind_http_utility(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 1) return false;
    const auto bind = [&](HttpOp op, Type output, std::initializer_list<Type> inputs) {
        result = {{output, inputs, false}, {}, request.token, Builtin::Uri,
                  http_operation_flag | ip_operation_flag | static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = request.name;
    const auto& shape = request.shape;
    if (name == "IsKnownScheme")
        return request.runtime_owner("UriParser") && shape.end({0, 1, 2, 14}) &&
               bind(HttpOp::Scheme, integer, {text});
    if (name == "IsRestricted") {
        constexpr View assembly = "System.Net.WebHeaderCollection, Version=10.0.0.0, Culture=neutral, "
                                  "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
        if (!assembly_type_ref(request.module, request.parent >> 3, "WebHeaderCollection", "System.Net", assembly))
            return false;
        if (shape.end({0, 1, 2, 14})) return bind(HttpOp::Restricted, integer, {text});
        return shape.end({0, 2, 2, 14, 2}) && bind(HttpOp::Restricted, integer, {text, integer});
    }

    constexpr View assembly = "System.Web.HttpUtility, Version=10.0.0.0, Culture=neutral, "
                              "PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
    if (!assembly_type_ref(request.module, request.parent >> 3, "HttpUtility", "System.Web", assembly))
        return false;
    constexpr Type array{Kind::ByteArray};
    if (shape.end({0, 1, 14, 14})) {
        constexpr struct { View name; HttpOp op; } methods[] = {
            {"HtmlEncode", HttpOp::HtmlEncode}, {"HtmlDecode", HttpOp::HtmlDecode},
            {"HtmlAttributeEncode", HttpOp::Attribute}, {"JavaScriptStringEncode", HttpOp::Script},
            {"UrlEncode", HttpOp::Encode}, {"UrlDecode", HttpOp::Decode},
            {"UrlPathEncode", HttpOp::Path}, {"UrlEncodeUnicode", HttpOp::Unicode}
        };
        for (const auto& method : methods)
            if (method.name == name) return bind(method.op, text, {text});
    }
    if (name == "JavaScriptStringEncode" && shape.end({0, 2, 14, 14, 2}))
        return bind(HttpOp::Script, text, {text, integer});
    if (name == "UrlEncode") {
        if (shape.end({0, 1, 14, 0x1d, 5})) return bind(HttpOp::Encode, text, {array});
        return shape.end({0, 3, 14, 0x1d, 5, 8, 8}) && bind(HttpOp::Encode, text, {array, integer, integer});
    }
    if (name == "UrlEncodeUnicodeToBytes")
        return shape.end({0, 1, 0x1d, 5, 14}) && bind(HttpOp::UnicodeBytes, array, {text});
    if (name != "UrlEncodeToBytes" && name != "UrlDecodeToBytes") return false;
    const auto op = name == "UrlEncodeToBytes" ? HttpOp::EncodeBytes : HttpOp::DecodeBytes;
    if (shape.end({0, 1, 0x1d, 5, 14})) return bind(op, array, {text});
    if (shape.end({0, 1, 0x1d, 5, 0x1d, 5})) return bind(op, array, {array});
    return shape.end({0, 3, 0x1d, 5, 0x1d, 5, 8, 8}) && bind(op, array, {array, integer, integer});
}

bool web_name(Text name, Text lower) {
    return name.size() == lower.size() && std::equal(lower.begin(), lower.end(), name.begin(),
        [](char16_t a, char16_t b) { return a == (alpha(b) ? (b | 32) : b); });
}

bool web_known_scheme(Text name) {
    if (!valid_scheme(name)) throw UriFailure{"System.ArgumentOutOfRangeException", u"schemeName"};
    // Built-in parsers are distinct from the set of named Uri scheme fields.
    constexpr Text known[] = {u"http", u"https", u"ws", u"wss", u"ftp", u"file", u"gopher", u"news",
                              u"nntp", u"telnet", u"ldap", u"mailto", u"net.tcp", u"net.pipe", u"uuid", u"vsmacros"};
    for (auto candidate : known) if (web_name(name, candidate)) return true;
    return false;
}

bool restricted_header(Text name, bool response) {
    constexpr Text common[] = {u"content-length", u"transfer-encoding"};
    constexpr Text requests[] = {u"accept", u"connection", u"content-type", u"date", u"expect", u"host",
                                 u"if-modified-since", u"proxy-connection", u"range", u"referer", u"user-agent"};
    constexpr Text responses[] = {u"keep-alive", u"www-authenticate"};
    std::u16string key;
    for (auto c : name) {
        if (!alpha(c) && !digit(c) && Text(u"!#$%&*+-.^_`|~").find(c) == Text::npos)
            throw UriFailure{"System.ArgumentException", u"name"};
        key.push_back(static_cast<char16_t>(alpha(c) ? c | 32 : c));
    }
    const auto matches = [&](const auto& list) {
        return std::find(std::begin(list), std::end(list), Text(key)) != std::end(list);
    };
    return matches(common) || (response ? matches(responses) : matches(requests));
}

template<typename String>
void append_hex_unit(String& result, char16_t c) {
    constexpr char digits[] = "0123456789abcdef";
    for (int shift = 12; shift >= 0; shift -= 4) result.push_back(digits[(c >> shift) & 15]);
}

std::u16string web_escape(Text input, bool script, bool quotes) {
    std::u16string result;
    if (quotes) result += u'"';
    for (const auto c : input) {
        if (!script) {
            switch (c) {
            case '<': result += u"&lt;"; break;
            case '"': result += u"&quot;"; break;
            case '\'': result += u"&#39;"; break;
            case '&': result += u"&amp;"; break;
            default: result += c;
            }
            continue;
        }
        switch (c) {
        case '\r': result += u"\\r"; break;
        case '\n': result += u"\\n"; break;
        case '\t': result += u"\\t"; break;
        case '\b': result += u"\\b"; break;
        case '\f': result += u"\\f"; break;
        case '\\': result += u"\\\\"; break;
        case '"': result += u"\\\""; break;
        default:
            if (c < 32 || c == '<' || c == '>' || c == '&' || c == '\'' ||
                c == 0x85 || c == 0x2028 || c == 0x2029) {
                result += u"\\u";
                append_hex_unit(result, c);
            } else result += c;
        }
    }
    if (quotes) result += u'"';
    return result;
}

std::string web_utf8(Text input) {
    if (input.empty()) return {};
    std::string data(input.size() * 3, '\0');
    const auto encoded = bcl::net10::encoding::Encoder{}.convert(input.data(), input.size(),
        reinterpret_cast<uint8_t*>(data.data()), data.size(), true);
    if (!encoded.completed) throw StorageError{3, "incomplete URL encoding"};
    data.resize(encoded.written);
    return data;
}

std::string web_unicode_form(Text input) {
    std::string result;
    for (const auto c : input) {
        if (c >= 128) {
            result += "%u";
            append_hex_unit(result, c);
        } else if (c == ' ') result += '+';
        else if (alpha(c) || digit(c) || Text(u"!()*-._").find(c) != Text::npos) result += static_cast<char>(c);
        else encode(result, c, true);
    }
    return result;
}

bool web_authority(Text authority) {
    const auto at = authority.find('@');
    const auto host = at == Text::npos ? authority : authority.substr(at + 1);
    if (host.empty() || host.find_first_of(u"@ \r\n\t") != Text::npos) return false;
    const auto colon = host.rfind(':');
    if (colon == Text::npos || (host.front() == '[' && host.back() == ']')) return true;
    if (colon == 0) return false;
    uint32_t port = 0;
    for (auto c : host.substr(colon + 1)) {
        if (!digit(c)) return false;
        port = port * 10 + c - '0';
        if (port > 65535) return false;
    }
    return true;
}

std::u16string web_path(Text input) {
    // A URI with an authority preserves both the authority and the suffix.
    // Relative paths keep the query untouched, but '#' is part of the path.
    size_t start = 0;
    auto end = input.find('?');
    if (end == Text::npos) end = input.size();
    const auto slash = input.find(u"//");
    // The mailto parser reads user info and host immediately after ':'.
    size_t authority = Text::npos;
    if (web_name(input.substr(0, 7), u"mailto:")) authority = 7;
    else if (slash != Text::npos && (slash == 0 ||
             (input[slash - 1] == ':' && valid_scheme(input.substr(0, slash - 1))))) authority = slash + 2;
    if (authority != Text::npos) {
        const auto path = input.find_first_of(u"/?#", authority);
        const auto host = input.substr(authority, path == Text::npos ? Text::npos : path - authority);
        if (web_authority(host)) {
            if (path == Text::npos) return std::u16string(input);
            start = path;
            end = std::min(end, input.find('#', start));
        }
    }
    std::u16string result(input.substr(0, start));
    std::string escaped;
    for (auto byte : web_utf8(input.substr(start, end - start))) {
        const auto b = static_cast<uint8_t>(byte);
        if (b <= 32 || b >= 128) encode(escaped, b, true);
        else escaped += byte;
    }
    result.append(escaped.begin(), escaped.end());
    result.append(input.substr(end));
    return result;
}

// %u encodes one UTF-16 unit. It ends the current UTF-8 run and is never
// reinterpreted as another percent escape or a plus sign.
std::u16string web_decode(Text input) {
    std::string run;
    std::u16string result;
    const auto flush = [&]() {
        if (run.empty()) return;
        const auto start = result.size();
        result.resize(start + run.size());
        const auto decoded = bcl::net10::encoding::Decoder{}.convert(reinterpret_cast<const uint8_t*>(run.data()),
            run.size(), result.data() + start, run.size(), true);
        if (!decoded.completed) throw StorageError{3, "incomplete URL decoding"};
        result.resize(start + decoded.written);
        run.clear();
    };
    for (size_t i = 0; i < input.size(); ++i) {
        const auto c = input[i];
        if (c == '%' && i + 2 < input.size()) {
            if (input[i + 1] == 'u' && i + 5 < input.size()) {
                int unit = 0;
                for (size_t j = i + 2; j < i + 6; ++j) {
                    const auto nibble = hex(input[j]);
                    if (nibble < 0) { unit = -1; break; }
                    unit = unit * 16 + nibble;
                }
                if (unit >= 0) {
                    flush();
                    result += static_cast<char16_t>(unit);
                    i += 5;
                    continue;
                }
            }
            const int hi = hex(input[i + 1]), lo = hex(input[i + 2]);
            if (hi >= 0 && lo >= 0) {
                run += static_cast<char>(hi * 16 + lo);
                i += 2;
                continue;
            }
        }
        if (c < 128) run += c == '+' ? ' ' : static_cast<char>(c);
        else {
            flush();
            result += c;
        }
    }
    flush();
    for (size_t i = 0; i < result.size(); ++i) {
        if (result[i] < 0xd800 || result[i] > 0xdfff) continue;
        if (result[i] < 0xdc00 && i + 1 < result.size() && result[i + 1] >= 0xdc00 && result[i + 1] <= 0xdfff)
            ++i;
        else result[i] = u'\ufffd';
    }
    return result;
}

Number invoke_http_utility(const Call& call, const UriValues::Arguments& args, StringPool& strings, Bytes& bytes) {
    const auto op = static_cast<HttpOp>(call.id & ~(ip_operation_flag | http_operation_flag));
    const auto a = static_cast<uint32_t>(args[0].bits);
    const auto output = call.signature.result.kind;
    if (op == HttpOp::HtmlEncode || op == HttpOp::HtmlDecode) return html_text(a, op == HttpOp::HtmlDecode, strings);
    if (op == HttpOp::Scheme) {
        if (!a) throw UriFailure{"System.ArgumentNullException", u"schemeName"};
        return {Kind::I32, web_known_scheme(strings.text(a)) ? 1u : 0u};
    }
    if (op == HttpOp::Restricted) {
        if (!a) throw UriFailure{"System.NullReferenceException", {}};
        return {Kind::I32, restricted_header(strings.text(a), args[1].bits != 0) ? 1u : 0u};
    }
    std::string data;
    if (call.signature.parameters.front().kind == Kind::ByteArray) {
        const bool slice = call.signature.parameters.size() == 3;
        const auto offset = slice ? static_cast<uint32_t>(args[1].bits) : 0u;
        const auto length = a ? static_cast<uint32_t>(bytes.size(a)) : 0u;
        const auto count = slice ? static_cast<uint32_t>(args[2].bits) : length;
        if (!a && (op == HttpOp::Encode || !count)) return {output, 0};
        if (!a) throw UriFailure{"System.ArgumentNullException", u"bytes"};
        if (offset > length) throw UriFailure{"System.ArgumentOutOfRangeException", u"offset"};
        if (count > length - offset) throw UriFailure{"System.ArgumentOutOfRangeException", u"count"};
        if (count > 65519) throw StorageError{5, "URL byte input limit"};
        for (uint32_t i = 0; i < count; ++i) data += static_cast<char>(bytes.read(a, offset + i));
        data = form_bytes(data, op == HttpOp::DecodeBytes, true);
    } else {
        if (!a && op != HttpOp::Script) return {output, 0};
        const Text input = a ? Text(strings.text(a)) : Text{};
        if (input.size() > 65519) throw StorageError{5, "HTTP text input limit"};
        switch (op) {
        case HttpOp::Script: case HttpOp::Attribute: {
            const auto escaped = web_escape(input, op == HttpOp::Script, args[1].bits != 0);
            return {output, a && input == escaped ? a : strings.create(escaped)};
        }
        case HttpOp::Path: return {output, strings.create(web_path(input))};
        case HttpOp::Decode: return {output, strings.create(web_decode(input))};
        case HttpOp::Unicode: case HttpOp::UnicodeBytes: data = web_unicode_form(input); break;
        case HttpOp::Encode: case HttpOp::EncodeBytes: case HttpOp::DecodeBytes:
            data = form_bytes(web_utf8(input), op == HttpOp::DecodeBytes, true);
            break;
        default: throw StorageError{3, "invalid HTTP utility operation"};
        }
    }
    if (output == Kind::String) return {output, strings.create(std::u16string(data.begin(), data.end()))};
    const auto id = bytes.create(static_cast<int32_t>(data.size()));
    for (uint32_t i = 0; i < data.size(); ++i) bytes.write(id, i, static_cast<uint8_t>(data[i]));
    return {Kind::ByteArray, id};
}
