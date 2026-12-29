// HTTP objects are data only. No client, transport, persistent cookie jar or
// ambient credentials participate in these operations.
namespace {
#include "vm/typed/http_header_value.inc"
#include "vm/typed/http_quality.inc"
#include "vm/typed/http_range.inc"
namespace http_record {

bool cookie_name(Text name) {
    return !name.empty() && name.front() != u'$' &&
           name.find_first_of(u" \t\r\n=;,") == Text::npos;
}

bool cookie_port(Text port) {
    if (port.empty()) return true;
    if (port.size() < 2 || port.front() != u'"' || port.back() != u'"') return false;
    port = port.substr(1, port.size() - 2);
    size_t i = 0;
    while (i < port.size()) {
        if (port[i] == u',' || port[i] == u' ') { ++i; continue; }
        if (!digit(port[i])) return false;
        uint32_t n = 0;
        do {
            n = n * 10 + (port[i++] - u'0');
            if (n > 65535) return false;
        } while (i < port.size() && digit(port[i]));
        if (i < port.size() && port[i] != u',' && port[i] != u' ') return false;
    }
    return true;
}

const char16_t* reason_phrase(uint32_t status) {
    switch (status) {
    case 100: return u"Continue";
    case 101: return u"Switching Protocols";
    case 102: return u"Processing";
    case 103: return u"Early Hints";
    case 200: return u"OK";
    case 201: return u"Created";
    case 202: return u"Accepted";
    case 203: return u"Non-Authoritative Information";
    case 204: return u"No Content";
    case 205: return u"Reset Content";
    case 206: return u"Partial Content";
    case 207: return u"Multi-Status";
    case 208: return u"Already Reported";
    case 226: return u"IM Used";
    case 300: return u"Multiple Choices";
    case 301: return u"Moved Permanently";
    case 302: return u"Found";
    case 303: return u"See Other";
    case 304: return u"Not Modified";
    case 305: return u"Use Proxy";
    case 307: return u"Temporary Redirect";
    case 308: return u"Permanent Redirect";
    case 400: return u"Bad Request";
    case 401: return u"Unauthorized";
    case 402: return u"Payment Required";
    case 403: return u"Forbidden";
    case 404: return u"Not Found";
    case 405: return u"Method Not Allowed";
    case 406: return u"Not Acceptable";
    case 407: return u"Proxy Authentication Required";
    case 408: return u"Request Timeout";
    case 409: return u"Conflict";
    case 410: return u"Gone";
    case 411: return u"Length Required";
    case 412: return u"Precondition Failed";
    case 413: return u"Request Entity Too Large";
    case 414: return u"Request-Uri Too Long";
    case 415: return u"Unsupported Media Type";
    case 416: return u"Requested Range Not Satisfiable";
    case 417: return u"Expectation Failed";
    case 421: return u"Misdirected Request";
    case 422: return u"Unprocessable Entity";
    case 423: return u"Locked";
    case 424: return u"Failed Dependency";
    case 426: return u"Upgrade Required";
    case 428: return u"Precondition Required";
    case 429: return u"Too Many Requests";
    case 431: return u"Request Header Fields Too Large";
    case 451: return u"Unavailable For Legal Reasons";
    case 500: return u"Internal Server Error";
    case 501: return u"Not Implemented";
    case 502: return u"Bad Gateway";
    case 503: return u"Service Unavailable";
    case 504: return u"Gateway Timeout";
    case 505: return u"Http Version Not Supported";
    case 506: return u"Variant Also Negotiates";
    case 507: return u"Insufficient Storage";
    case 508: return u"Loop Detected";
    case 510: return u"Not Extended";
    case 511: return u"Network Authentication Required";
    default: return nullptr;
    }
}

}  // namespace http_record
}  // namespace

Number UriValues::invoke_http_record(const Call& call, uint32_t receiver, const Arguments& args,
                                     StringPool& strings) {
    using namespace network_option;
    using H = http_record::Op;
    const auto op = static_cast<H>(call.id & ~(ip_operation_flag | option_operation_flag));
    const auto owner = (op == H::Parse || op == H::AnyTag) ? call.signature.result.token : call.owner.token;
    const auto a = static_cast<uint32_t>(args[0].bits);
    const auto b = static_cast<uint32_t>(args[1].bits);
    const auto c = static_cast<uint32_t>(args[2].bits);
    const auto fourth = static_cast<uint32_t>(args[3].bits);
    const auto str = [&](uint32_t id) -> Text { return id ? strings.text(id) : Text{}; };
    const auto empty = [&](uint32_t id) { return id ? id : strings.create(u""); };
    const auto output = [&](uint32_t id) { return Number{call.signature.result.kind, id}; };
    const auto publish_record = [&](const NetworkOption& value) {
        if (options_.size() >= 8192) throw StorageError{7, "HTTP record limit"};
        options_.push_back(value);
        return static_cast<uint32_t>(options_.size());
    };
    const auto get = [&](uint32_t id, uint32_t expected) -> NetworkOption& {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (id > options_.size()) throw StorageError{3, "invalid HTTP record"};
        auto& record = options_[id - 1];
        if (record.owner != expected && !header_base(expected, record.owner) &&
            !(expected == BaseHeaders && (record.owner == RequestHeaders || record.owner == ReplyHeaders ||
                                           record.owner == ContentHeaders)))
            throw StorageError{3, "HTTP record type mismatch"};
        return record;
    };
    if (op == H::AnyTag || op == H::Parse ||
        (op == H::Construct && owner >= ProductInfo && owner <= QualityCoding)) {
        namespace hdr = http_record;
        const bool parse = op == H::Parse;
        auto value = NetworkOption{owner, 0, 0, 0};
        auto& fields = value.values;
        const auto& params = call.signature.parameters;
        const auto create = [&](Text v) { return v.empty() ? 0u : strings.create(v); };
        auto input = parse ? hdr::trim(str(a)) : Text{};
        if (parse) {
            if (owner == Cache && input.empty()) return {Kind::IoRecord, 0};
            if (input.empty()) hdr::bad_header();
            check_header_value(input, false);
        }
        if (owner == HeaderRange) {
            if (!parse) fields[0] = create(u"bytes");
            else {
                const auto unit = hdr::next(input, u"=");
                hdr::token(unit);
                fields[0] = create(unit);
                fields[1] = create(hdr::range_set(input));
            }
        } else if (owner == HeaderRetry || owner == HeaderCondition) {
            uint64_t date = 0;
            if ((!parse && params[0].kind == Kind::DateTimeOffset) || (parse && date_http_utc(input, date))) {
                fields[1] = parse ? create(input) : a;
            } else if (owner == HeaderRetry) {
                if (parse) {
                    auto number = hdr::decimal_value(input);
                    if (number > INT32_MAX) hdr::bad_header();
                    fields[1] = create(hdr::header_decimal(number));
                } else {
                    const auto bits = args[0].bits;
                    const bool negative = (bits >> 63) != 0;
                    const uint64_t magnitude = negative ? ~bits + 1 : bits;
                    if (!negative && magnitude > uint64_t{INT32_MAX} * 10000000)
                        throw UriFailure{"System.ArgumentOutOfRangeException", u"delta.TotalSeconds"};
                    const auto seconds = magnitude / 10000000;
                    auto result = hdr::header_decimal(seconds);
                    if (negative && seconds) result.insert(result.begin(), u'-');
                    fields[1] = create(result);
                }
            } else if (!parse && params[0].kind == Kind::IoRecord) {
                if (!a) throw UriFailure{"System.ArgumentNullException", u"entityTag"};
                get(a, EntityTag);
                fields[0] = a;
            } else {
                if (!parse) hdr::required(a, str(a), u"tag");
                const bool weak = parse && (input.substr(0, 2) == u"W/" || input.substr(0, 2) == u"w/");
                const auto tag = parse ? (weak ? hdr::trim(input.substr(2)) : input) : str(a);
                hdr::quoted(tag);
                NetworkOption entity{EntityTag, 0, 0, 0};
                entity.values[0] = create(tag);
                entity.values[1] = weak;
                fields[0] = publish_record(entity);
            }
        } else if (owner == HeaderPair || owner == QualityMedia || owner == QualityCoding) {
            auto main = parse ? hdr::parameter(input) : str(a);
            if (owner == HeaderPair) {
                if (!parse) {
                    hdr::required(a, main, u"name");
                    hdr::token(main);
                    if (b) check_header_value(str(b), true);
                    value.first = a;
                    value.second = b;
                } else {
                    value.first = create(hdr::named_value(main));
                    value.second = create(main);
                }
            } else {
                const bool media = owner == QualityMedia;
                if (!parse) hdr::required(a, main, media ? u"mediaType" : u"value");
                if (media) hdr::media_type(main);
                else hdr::token(main);
                fields[0] = parse ? create(main) : a;
                if (!parse && params.size() == 2)
                    fields[10] = create(u"q=" + hdr::quality_text(hdr::quality_argument(args[1].bits)));
            }
            if (parse) fields[10] = create(hdr::parameters(input, owner == QualityMedia ? &fields[1] : nullptr, strings));
        } else if (owner == Quality) {
            if (parse) hdr::parse_quality(input, fields, strings);
            else {
                hdr::required(a, str(a), u"value");
                hdr::token(str(a));
                fields[0] = a;
                if (params.size() == 2) {
                    fields[1] = hdr::quality_argument(args[1].bits);
                    fields[2] = 1;
                    std::memcpy(&fields[3], &args[1].bits, sizeof(args[1].bits));
                }
            }
        } else if (owner == Cache) {
            hdr::parse_cache(input, value, strings);
        } else if (owner == Product || owner == ProductInfo) {
            if (parse && owner == ProductInfo && input.front() == u'(') {
                hdr::quoted(input, true);
                fields[1] = create(input);
            } else if (!parse && params.size() == 1) {
                if (params[0].kind == Kind::String) {
                    hdr::required(a, str(a), u"comment");
                    check_header_value(str(a), false);
                    hdr::quoted(str(a), true);
                    fields[1] = a;
                } else {
                    if (!a) throw UriFailure{"System.ArgumentNullException", u"product"};
                    get(a, Product);
                    fields[0] = a;
                }
            } else {
                if (!parse) hdr::required(a, str(a), u"name");
                const auto slash = parse && input.find(u'/') != Text::npos;
                const auto name = parse ? hdr::next(input, u"/") : str(a);
                const auto version = parse ? input : str(b);
                hdr::token(name);
                if (slash || !version.empty()) hdr::token(version);
                NetworkOption product{Product, parse ? create(name) : a, create(version), 0};
                if (owner == Product) value = product;
                else fields[0] = publish_record(product);
            }
        } else if (owner == Authentication || owner == NameValue) {
            const bool pair = owner == NameValue;
            const bool has_equal = input.find(u'=') != Text::npos;
            const auto name = hdr::next(input, pair ? u"=" : u" \t");
            hdr::token(name);
            if (pair && has_equal) {
                if (!input.empty() && input.front() == u'"') hdr::quoted(input);
                else hdr::token(input);
            }
            value.first = create(name);
            value.second = create(input);
        } else if (owner == EntityTag) {
            if (op == H::AnyTag) {
                for (size_t i = 0; i < options_.size(); ++i)
                    if (options_[i].owner == EntityTag && str(options_[i].values[0]) == u"*")
                        return output(static_cast<uint32_t>(i + 1));
                fields[0] = create(u"*");
            } else {
                if (!parse) hdr::required(a, str(a), u"tag");
                const bool weak = parse ? (input.substr(0, 2) == u"W/" || input.substr(0, 2) == u"w/") : b != 0;
                const auto tag = parse ? (weak ? hdr::trim(input.substr(2)) : input) : str(a);
                check_header_value(tag, false);
                hdr::quoted(tag);
                fields[0] = parse ? create(tag) : a;
                fields[1] = weak;
            }
        } else if (owner == Warning || owner == Via) {
            if (!parse) {
                if (owner == Warning && a > 999) throw UriFailure{"System.ArgumentOutOfRangeException", u"code"};
                if (owner == Via) hdr::required(a, str(a), u"protocolVersion");
                hdr::required(b, str(b), owner == Warning ? u"agent" : u"receivedBy");
            }
            auto first = parse ? hdr::next(input, u" \t") : Text{};
            const auto agent = parse ? hdr::next(input, u" \t") : str(b);
            hdr::agent(agent);
            fields[1] = parse ? create(agent) : b;
            if (owner == Via) {
                const bool named = parse && first.find(u'/') != Text::npos;
                const auto protocol = parse ? (named ? hdr::next(first, u"/") : Text{}) : str(c);
                const auto version = parse ? first : str(a);
                const auto comment = parse ? input : str(fourth);
                if (named || !protocol.empty()) hdr::token(protocol);
                hdr::token(version);
                if (!comment.empty()) {
                    check_header_value(comment, false);
                    hdr::quoted(comment, true);
                }
                fields[0] = parse ? create(version) : a;
                fields[2] = create(protocol);
                fields[3] = create(comment);
            } else {
                if (parse && first.size() > 3) hdr::bad_header();
                if (!parse) hdr::required(c, str(c), u"text");
                const auto phrase = parse ? input : str(c);
                check_header_value(phrase, false);
                hdr::quoted(phrase);
                fields[0] = parse ? static_cast<uint32_t>(hdr::decimal_value(first)) : a;
                fields[2] = parse ? create(phrase) : c;
            }
        } else if (owner == ContentRange) {
            if (parse) hdr::parse_range(input, fields, strings);
            else {
                const auto size = params.size();
                hdr::range_fields(fields, u"bytes", size > 1, size != 2,
                                  size > 1 ? args[0].bits : 0, args[1].bits,
                                  size == 1 ? args[0].bits : args[2].bits, strings, false);
            }
        } else if (owner == Media || owner == Coding || owner == Disposition) {
            if (parse) hdr::parse_params(input, owner, fields, strings);
            else {
                hdr::required(a, str(a), owner == Media ? u"mediaType" :
                              owner == Coding ? u"value" : u"dispositionType");
                if (owner == Media) {
                    hdr::media_type(str(a));
                    if (!str(b).empty()) hdr::token(str(b));
                    fields[1] = str(b).empty() ? 0 : b;
                } else hdr::token(str(a));
                fields[0] = a;
            }
        } else throw StorageError{5, "unsupported HTTP header value"};
        return {Kind::IoRecord, publish_record(value)};
    }
    if (op == H::Construct) {
        NetworkOption value{owner, 0, 0, 0};
        const auto& params = call.signature.parameters;
        if (owner == CookieValue) {
            if (!http_record::cookie_name(str(a))) throw UriFailure{"System.Net.CookieException", {}};
            if (params.size() == 4 && !fourth) throw UriFailure{"System.ArgumentNullException", u"domain"};
            value.first = a;
            value.values[0] = strings.create(u"");
            value.values[1] = empty(fourth);
            value.values[2] = empty(c);
            value.values[3] = empty(b);
            value.values[8] = params.size() >= 3;
            value.values[9] = params.size() == 4;
            value.created = date_utc_clock();
        } else if (owner == receive_result) {
            if (a > INT32_MAX) throw UriFailure{"System.ArgumentOutOfRangeException", u"count"};
            value.first = a;
            value.second = b;
            value.local = c;
        } else if (owner == Request) {
            value.first = a;
            if (params.empty()) {
                auto& verb = standard_methods_[0];
                if (!verb) {
                    if (methods_.size() >= 8192) throw StorageError{7, "HTTP method storage limit"};
                    methods_.push_back(strings.create(http_methods[0].spelling));
                    verb = static_cast<uint32_t>(methods_.size());
                }
                value.first = verb;
            } else {
                if (!a) throw UriFailure{"System.ArgumentNullException", u"method"};
                if (params[1].kind == Kind::Uri) value.second = b;
                else if (!str(b).empty()) {
                    HttpUri parsed;
                    bool relative = false;
                    const auto status = parse_kind(str(b), 0, parsed, relative);
                    if (status == UriStatus::Format) throw StorageError{6, "System.UriFormatException"};
                    if (status != UriStatus::Success) throw StorageError{5, "unsupported HTTP request URI"};
                    const auto id = relative ? publish_relative(b, strings) : publish(std::move(parsed), b);
                    value.second = static_cast<uint32_t>(id.bits);
                }
            }
        } else if (owner == Reply) {
            if (a > 999) throw UriFailure{"System.ArgumentOutOfRangeException", u"statusCode"};
            value.first = params.empty() ? 200u : a;
        } else if (owner != CookieList) throw StorageError{3, "invalid HTTP constructor"};
        return {Kind::IoRecord, publish_record(value)};
    }

    auto& object = get(receiver, owner);
    if (op >= H::Field) {
        const bool write = op >= H::Write;
        const auto i = static_cast<uint32_t>(op) - static_cast<uint32_t>(write ? H::Write : H::Field);
        if (i >= std::size(http_record::properties)) throw StorageError{3, "invalid HTTP property"};
        const auto& member = http_record::properties[i];
        if (owner != member.owner || (write && !member.writable))
            throw StorageError{3, "invalid HTTP property owner"};
        auto& slot = object.values.at(member.slot);
        if (!write) {
            if (!member.header.empty()) {
                for (const auto& item : http_items_)
                    if (item.owner == receiver && !compare_char_text(str(item.name), member.header, true))
                        throw StorageError{5, "raw to typed HTTP header conversion"};
            }
            if (member.type.kind == Kind::NullableInt)
                return {Kind::NullableInt, slot ? (uint64_t{1} << 32) | object.local : 0};
            return output(slot);
        }
        if (!member.header.empty()) {
            if (a && member.type.kind == Kind::IoRecord) get(a, member.type.token);
            if (member.type == text) {
                check_header_value(str(a), false);
                if (member.name == "Host" && !str(a).empty()) http_record::agent(str(a));
            }
            const auto remove = [&](const HttpItem& item) {
                return item.owner == receiver && !compare_char_text(str(item.name), member.header, true);
            };
            http_items_.erase(std::remove_if(http_items_.begin(), http_items_.end(), remove), http_items_.end());
            if (member.type.kind == Kind::NullableInt) {
                // The typed MaxForwards setter accepts every signed Int32,
                // including -1. Keep its presence separate from the payload.
                object.local = a;
                slot = (args[0].bits >> 32) ? 1u : 0u;
            } else slot = member.type == text && str(a).empty() ? 0 : a;
            return {};
        }
        if (owner == RequestHeaders && member.name == "Protocol") {
            check_header_value(str(a), false);
            slot = a;
            return {};
        }
        if (member.slot == 0) {
            http_record::required(a, str(a), u"value");
            if (owner == Media) http_record::media_type(str(a));
            else http_record::token(str(a));
        } else if (a) {
            check_header_value(str(a), false);
            if (owner == Media && !str(a).empty()) http_record::token(str(a));
        }
        if (owner == Disposition && member.slot != 0) {
            constexpr Text keys[] = {u"", u"name", u"filename", u"filename*"};
            std::u16string raw(str(a));
            auto stored = raw.empty() ? 0u : a;
            if (!raw.empty()) {
                if (member.slot == 3) {
                    if (!http_token(raw) || raw.find_first_of(u"'*%") != Text::npos)
                        throw StorageError{5, "encoded HTTP filename"};
                    raw = u"utf-8''" + raw;
                } else if (raw.size() > 1 && raw.front() == u'"' && raw.back() == u'"') {
                    stored = strings.create(Text(raw).substr(1, raw.size() - 2));
                } else if (!http_token(raw)) raw = u"\"" + raw + u"\"";
            }
            const auto updated = http_record::parameters(str(object.values[10]), nullptr, strings, true,
                                                         raw, keys[member.slot]);
            object.values[10] = updated.empty() ? 0 : strings.create(updated);
            slot = stored;
            return {};
        }
        if ((object.owner == QualityMedia || object.owner == Media) && member.slot == 1) {
            const auto updated = http_record::parameters(str(object.values[10]), nullptr, strings, true, str(a));
            object.values[10] = updated.empty() ? 0 : strings.create(updated);
        }
        slot = str(a).empty() ? 0 : a;
        return {};
    }

    if (owner == CookieValue) {
        switch (op) {
        case H::CookieName: return output(empty(object.first));
        case H::SetCookieName:
            if (!http_record::cookie_name(str(a))) {
                object.first = 0;
                throw UriFailure{"System.Net.CookieException", {}};
            }
            object.first = a;
            return {};
        case H::Port: return output(empty(object.second));
        case H::SetPort:
            if (!http_record::cookie_port(str(a))) throw UriFailure{"System.Net.CookieException", {}};
            object.second = a;
            if (!str(a).empty()) object.values[7] = 1;
            return {};
        case H::Comment: return output(object.local);
        case H::SetComment: object.local = a; return {};
        default: throw StorageError{3, "invalid cookie property"};
        }
    }

    if (owner == receive_result) {
        switch (op) {
        case H::Count: return output(object.first);
        case H::MessageType: return output(object.second);
        case H::EndMessage: return output(object.local);
        case H::CloseDescription: return output(object.values[0]);
        default: throw StorageError{3, "invalid WebSocket receive result access"};
        }
    }
    // Duration fields are stored as TimeSpan ticks. Only configuration is
    // materialized here, so no transport, timer or external state is needed.
    if (owner == Creation) {
        constexpr auto infinite = uint64_t{0} - 10000u;
        const auto ticks = args[0].bits;
        switch (op) {
        case H::Timeout: return {Kind::TimeSpan, object.expires};
        case H::Interval: return {Kind::TimeSpan, object.created};
        case H::SetTimeout: case H::SetInterval:
            if (ticks > INT64_MAX && ticks != infinite) {
                throw UriFailure{"System.ArgumentOutOfRangeException",
                                 op == H::SetInterval ? u"keepAliveInterval" : u"keepAliveTimeout"};
            }
            (op == H::SetInterval ? object.created : object.expires) = ticks;
            return {};
        case H::SetCompression:
            if (a) get(a, Deflate);
            object.values[2] = a;
            return {};
        case H::Compression: return output(object.values[2]);
        default: break;
        }
    }
    if (owner == Request || owner == Reply) {
        const auto success = object.first >= 200 && object.first <= 299;
        const auto writable = [&] {
            if (object.values[0]) throw UriFailure{"System.ObjectDisposedException", {}};
        };
        switch (op) {
        case H::Dispose: object.values[0] = 1; return {};
        case H::Method: case H::Status: return output(object.first);
        case H::SetMethod:
            if (!a) throw UriFailure{"System.ArgumentNullException", u"value"};
            writable();
            object.first = a;
            return {};
        case H::SetStatus:
            if (a > 999) throw UriFailure{"System.ArgumentOutOfRangeException", u"value"};
            writable();
            object.first = a;
            return {};
        case H::RequestUri: case H::GetRequest: return output(object.second);
        case H::SetUri: case H::SetRequest: writable(); object.second = a; return {};
        case H::Version: return output(object.values[4] ? object.values[4] : a);
        case H::SetVersion:
            if (!a) throw UriFailure{"System.ArgumentNullException", u"value"};
            writable();
            object.values[4] = a;
            return {};
        case H::Policy: return output(object.local);
        case H::SetPolicy: writable(); object.local = a; return {};
        case H::Reason: {
            if (object.local) return output(object.local);
            const auto reason = http_record::reason_phrase(object.first);
            return output(reason ? strings.create(reason) : 0);
        }
        case H::SetReason:
            if (str(a).find_first_of(u"\r\n") != Text::npos)
                throw UriFailure{"System.FormatException", {}};
            writable();
            object.local = a;
            return {};
        case H::Success: return output(success);
        case H::Ensure:
            if (!success) throw UriFailure{"System.Net.Http.HttpRequestException", {}};
            return output(receiver);
        case H::Headers: case H::Trailers: {
            const auto slot = op == H::Headers ? 1u : 2u;
            auto id = object.values[slot];
            if (!id) {
                id = publish_record({call.signature.result.token, 0, 0, 0});
                get(receiver, owner).values[slot] = id;
            }
            return output(id);
        }
        default: throw StorageError{3, "invalid HTTP message operation"};
        }
    }
    const auto belongs = [&](const HttpItem& item) {
        if (item.owner == receiver) return true;
        if (owner != BaseHeaders || !item.owner || item.owner > options_.size()) return false;
        const auto& view = options_[item.owner - 1];
        return header_list(view.owner) && view.first == receiver;
    };
    if (op == H::Clear) {
        if (owner == BaseHeaders) {
            // Clearing header values removes the special tokens, while retaining
            // the record of explicit nullable-boolean assignments.
            const auto flags = object.owner == RequestHeaders || object.owner == ReplyHeaders
                ? object.values[10] : 0u;
            object.values.fill(0);
            object.values[10] = flags;
        }
        http_items_.erase(std::remove_if(http_items_.begin(), http_items_.end(), belongs), http_items_.end());
        return {};
    }
    const auto append = [&](uint32_t key, uint32_t value) {
        if (http_items_.size() >= 1024) throw StorageError{7, "HTTP collection item limit"};
        http_items_.push_back({receiver, key, value});
    };
    if (owner == CookieList) {
        const auto matches = [&](uint32_t left, uint32_t right) {
            const auto& lhs = get(left, CookieValue);
            const auto& rhs = get(right, CookieValue);
            return !compare_char_text(str(lhs.first), str(rhs.first), true) &&
                   !compare_char_text(str(lhs.values[1]), str(rhs.values[1]), true) &&
                   str(lhs.values[2]) == str(rhs.values[2]);
        };
        const auto find = [&](uint32_t id) {
            return std::find_if(http_items_.begin(), http_items_.end(),
                [&](const HttpItem& item) { return belongs(item) && matches(item.value, id); });
        };
        const auto add = [&](uint32_t id) {
            auto it = find(id);
            if (it != http_items_.end()) it->value = id;
            else append(0, id);
        };
        switch (op) {
        case H::ReadOnly: case H::Synchronized: return output(0);
        case H::Count:
            return output(static_cast<uint32_t>(std::count_if(http_items_.begin(), http_items_.end(), belongs)));
        case H::Add:
            if (!a) throw UriFailure{"System.ArgumentNullException", u"cookie"};
            get(a, CookieValue);
            add(a);
            return {};
        case H::Merge: {
            if (!a) throw UriFailure{"System.ArgumentNullException", u"cookies"};
            get(a, CookieList);
            const auto size = http_items_.size();
            for (size_t i = 0; i < size; ++i)
                if (http_items_[i].owner == a) add(http_items_[i].value);
            return {};
        }
        case H::Remove: case H::Contains: {
            if (!a) throw UriFailure{"System.ArgumentNullException", u"cookie"};
            auto it = find(a);
            if (it == http_items_.end()) return output(0);
            if (op == H::Remove) http_items_.erase(it);
            return output(1);
        }
        case H::Find: case H::Index: {
            uint32_t i = 0;
            for (const auto& item : http_items_) {
                if (!belongs(item)) continue;
                if (op == H::Index ? i++ == a :
                    a && !compare_char_text(str(get(item.value, CookieValue).first), str(a), true))
                    return output(item.value);
            }
            if (op == H::Find) return output(0);
            throw UriFailure{"System.ArgumentOutOfRangeException", u"index"};
        }
        default: throw StorageError{3, "invalid cookie collection operation"};
        }
    }
    if (owner == BaseHeaders) {
        if (!http_token(str(a))) {
            if (op == H::TryAdd) return output(0);
            if (!a) throw UriFailure{"System.ArgumentNullException", u"name"};
            if (str(a).empty()) throw UriFailure{"System.ArgumentException", u"name"};
            throw UriFailure{"System.FormatException", {}};
        }
        bool typed = false;
        for (const auto& member : http_record::properties) {
            if (member.owner != object.owner || member.header.empty() ||
                compare_char_text(member.header, str(a), true)) continue;
            auto& field = object.values.at(member.slot);
            typed = field != 0;
            if (op == H::Remove) field = 0;
            if (op == H::Add && typed) throw UriFailure{"System.FormatException", {}};
        }
        const auto matches = [&](const HttpItem& item) {
            if (!belongs(item)) return false;
            if (item.owner == receiver) return !compare_char_text(str(item.name), str(a), true);
            const auto index = options_[item.owner - 1].second;
            if (index >= std::size(http_lists::headers)) throw StorageError{3, "invalid HTTP list index"};
            return !compare_char_text(http_lists::headers[index].key, str(a), true);
        };
        if (op == H::Contains) return output(typed || std::any_of(http_items_.begin(), http_items_.end(), matches));
        if (op == H::Remove) {
            const auto end = std::remove_if(http_items_.begin(), http_items_.end(), matches);
            const auto found = end != http_items_.end();
            http_items_.erase(end, http_items_.end());
            return output(typed || found);
        }
        if (op == H::Add || op == H::TryAdd) {
            if (op == H::Add) check_header_value(str(b), false);
            append(a, empty(b));
            return op == H::TryAdd ? output(1) : Number{};
        }
    }
    throw StorageError{3, "invalid HTTP data operation"};
}
