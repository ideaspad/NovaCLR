// Included in the URI binder's anonymous namespace. Every class reference is
// checked against its complete assembly identity, including property types.
namespace http_record {
using namespace network_option;

enum class Op : uint32_t {
    Construct = 0x400, CookieName, SetCookieName, Port, SetPort, Comment, SetComment,
    Add, Merge, Clear, Contains, Remove, Count, ReadOnly, Synchronized, Index, Find,
    Method, SetMethod, RequestUri, SetUri, Policy, SetPolicy, GetRequest, SetRequest,
    Status, SetStatus, Success, Reason, SetReason, Ensure, Dispose, Headers, Trailers,
    TryAdd, Parse, AnyTag, TryParse, Version, SetVersion, Interval, SetInterval, Timeout, SetTimeout,
    Compression, SetCompression, MessageType, EndMessage, CloseDescription,
    Field = 0x440, Write = 0x480
};
constexpr Type record(uint32_t token) { return {Kind::IoRecord, token}; }

struct Property {
    uint32_t owner;
    View name;
    uint32_t slot;
    Type type;
    bool writable;
    Text header = {};
};
constexpr Property properties[] = {
    {ProductInfo, "Product", 0, record(Product), false},
    {ProductInfo, "Comment", 1, text, false},
    {Via, "ProtocolVersion", 0, text, false},
    {Via, "ReceivedBy", 1, text, false},
    {Via, "ProtocolName", 2, text, false},
    {Via, "Comment", 3, text, false},
    {Warning, "Code", 0, integer, false},
    {Warning, "Agent", 1, text, false},
    {Warning, "Text", 2, text, false},
    {EntityTag, "Tag", 0, text, false},
    {EntityTag, "IsWeak", 1, integer, false},
    {Media, "MediaType", 0, text, true},
    {Media, "CharSet", 1, text, true},
    {Coding, "Value", 0, text, false},
    {Disposition, "DispositionType", 0, text, true},
    {Disposition, "Name", 1, text, true},
    {Disposition, "FileName", 2, text, true},
    {Disposition, "FileNameStar", 3, text, true},
    {ContentRange, "Unit", 0, text, true},
    {Quality, "Value", 0, text, false},
    {HeaderRange, "Unit", 0, text, true},
    {HeaderCondition, "EntityTag", 0, record(EntityTag), false},
    {ContentRange, "HasLength", 1, integer, false},
    {ContentRange, "HasRange", 2, integer, false},
    {RequestHeaders, "Authorization", 0, record(Authentication), true, u"Authorization"},
    {RequestHeaders, "ProxyAuthorization", 1, record(Authentication), true, u"Proxy-Authorization"},
    {RequestHeaders, "Referrer", 2, uri, true, u"Referer"},
    {RequestHeaders, "CacheControl", 3, record(Cache), true, u"Cache-Control"},
    {RequestHeaders, "Host", 4, text, true, u"Host"},
    {RequestHeaders, "From", 5, text, true, u"From"},
    {RequestHeaders, "Protocol", 6, text, true},
    {RequestHeaders, "Range", 7, record(HeaderRange), true, u"Range"},
    {RequestHeaders, "IfRange", 8, record(HeaderCondition), true, u"If-Range"},
    {RequestHeaders, "MaxForwards", 9, {Kind::NullableInt}, true, u"Max-Forwards"},
    {ReplyHeaders, "CacheControl", 0, record(Cache), true, u"Cache-Control"},
    {ReplyHeaders, "ETag", 1, record(EntityTag), true, u"ETag"},
    {ReplyHeaders, "Location", 2, uri, true, u"Location"},
    {ReplyHeaders, "RetryAfter", 3, record(HeaderRetry), true, u"Retry-After"},
    {ContentHeaders, "ContentType", 0, record(Media), true, u"Content-Type"},
    {ContentHeaders, "ContentDisposition", 1, record(Disposition), true, u"Content-Disposition"},
    {ContentHeaders, "ContentLocation", 2, uri, true, u"Content-Location"},
    {ContentHeaders, "ContentRange", 3, record(ContentRange), true, u"Content-Range"},
    {ContentHeaders, "ContentMD5", 4, {Kind::ByteArray}, true, u"Content-MD5"},
};
static_assert(std::size(properties) < 64);

bool bind(const BindingRequest& request, uint32_t owner, Call& result) {
    auto shape = request.shape;
    const auto name = request.name;
    constexpr Type cookie = record(CookieValue), method{Kind::HttpMethod};
    const Type self = record(owner);
    const auto bind_call = [&](Op op, Type output, std::initializer_list<Type> inputs) {
        const bool instance = op != Op::Parse && op != Op::AnyTag && op != Op::TryParse;
        result = {{output, inputs, instance}, instance ? self : Type{}, request.token,
                  op == Op::Construct ? Builtin::IPAddressCtor : Builtin::Uri,
                  ip_operation_flag | option_operation_flag | static_cast<uint32_t>(op)};
        return true;
    };
    const auto reference = [&](uint32_t kind) {
        uint32_t token = 0;
        return shape.take({0x12}) && shape.type_ref(token) &&
               network_option::identity(request.module, token & 0xffffffu) == kind;
    };
    const auto http_type = [&](uint8_t tag, View type) {
        uint32_t token = 0;
        return shape.take({tag}) && shape.type_ref(token) &&
               assembly_type_ref(request.module, token & 0xffffffu, type, "System.Net.Http",
                                 exception_catalog::Scope::NetHttp);
    };
    const auto uri_ref = [&] { return shape.take({0x12}) && shape.runtime("Uri"); };
    const bool setter = name.substr(0, 4) == "set_";
    const auto property = [&](Op read, Op write, Type type, auto signature) {
        if (!(setter ? shape.take({0x20, 1, 1}) : shape.take({0x20, 0}))) return false;
        if (!signature() || !shape.end()) return false;
        return setter ? bind_call(write, {}, {type}) : bind_call(read, type, {});
    };
    if (owner == EntityTag && name == "get_Any")
        return shape.take({0, 0}) && reference(EntityTag) && shape.end() && bind_call(Op::AnyTag, self, {});
    if (parsed_header(owner)) {
        if (name == "TryParse")
            return shape.take({0, 2, 2, 14, 0x10}) && reference(owner) && shape.end() &&
                bind_call(Op::TryParse, integer, {text, {Kind::HttpRecordRef, owner}});
        if (name == "Parse")
            return shape.take({0, 1}) && reference(owner) && shape.end({14}) && bind_call(Op::Parse, self, {text});
        if (name == ".ctor") {
            if (owner == HeaderRange) return shape.end({0x20, 0, 1}) && bind_call(Op::Construct, {}, {});
            if (owner == HeaderRetry || owner == HeaderCondition) {
                if (shape.take({0x20, 1, 1, 0x11})) {
                    auto item = shape;
                    if (item.runtime("DateTimeOffset") && item.end())
                        return bind_call(Op::Construct, {}, {{Kind::DateTimeOffset}});
                    return owner == HeaderRetry && shape.runtime("TimeSpan") && shape.end() &&
                        bind_call(Op::Construct, {}, {{Kind::TimeSpan}});
                }
                if (owner == HeaderCondition) {
                    if (shape.end({0x20, 1, 1, 14})) return bind_call(Op::Construct, {}, {text});
                    return shape.take({0x20, 1, 1}) && reference(EntityTag) && shape.end() &&
                        bind_call(Op::Construct, {}, {record(EntityTag)});
                }
                return false;
            }
            if (owner == HeaderPair) {
                if (shape.end({0x20, 1, 1, 14})) return bind_call(Op::Construct, {}, {text});
                return shape.end({0x20, 2, 1, 14, 14}) && bind_call(Op::Construct, {}, {text, text});
            }
            if (owner == Quality || owner == QualityMedia || owner == QualityCoding) {
                if (shape.end({0x20, 1, 1, 14})) return bind_call(Op::Construct, {}, {text});
                return shape.end({0x20, 2, 1, 14, 13}) && bind_call(Op::Construct, {}, {text, {Kind::F64}});
            }
            if (owner == ProductInfo) {
                if (shape.end({0x20, 1, 1, 14})) return bind_call(Op::Construct, {}, {text});
                if (shape.end({0x20, 2, 1, 14, 14})) return bind_call(Op::Construct, {}, {text, text});
                return shape.take({0x20, 1, 1}) && reference(Product) && shape.end() &&
                       bind_call(Op::Construct, {}, {record(Product)});
            }
            if (owner == Via) {
                if (shape.end({0x20, 2, 1, 14, 14})) return bind_call(Op::Construct, {}, {text, text});
                if (shape.end({0x20, 3, 1, 14, 14, 14})) return bind_call(Op::Construct, {}, {text, text, text});
                return shape.end({0x20, 4, 1, 14, 14, 14, 14}) &&
                       bind_call(Op::Construct, {}, {text, text, text, text});
            }
            if (owner == Warning)
                return shape.end({0x20, 3, 1, 8, 14, 14}) && bind_call(Op::Construct, {}, {integer, text, text});
            if (owner == EntityTag || owner == Coding || owner == Media || owner == Disposition) {
                if (shape.end({0x20, 1, 1, 14})) return bind_call(Op::Construct, {}, {text});
                if (owner == EntityTag)
                    return shape.end({0x20, 2, 1, 14, 2}) && bind_call(Op::Construct, {}, {text, integer});
                if (owner == Media)
                    return shape.end({0x20, 2, 1, 14, 14}) && bind_call(Op::Construct, {}, {text, text});
            }
            if (owner == ContentRange) {
                constexpr Type wide{Kind::I64};
                if (shape.end({0x20, 1, 1, 10})) return bind_call(Op::Construct, {}, {wide});
                if (shape.end({0x20, 2, 1, 10, 10})) return bind_call(Op::Construct, {}, {wide, wide});
                return shape.end({0x20, 3, 1, 10, 10, 10}) && bind_call(Op::Construct, {}, {wide, wide, wide});
            }
        }
    }
    if (setter || name.substr(0, 4) == "get_") {
        for (uint32_t i = 0; i < std::size(properties); ++i) {
            const auto& member = properties[i];
            if (member.owner != owner || member.name != name.substr(4)) continue;
            if (setter && !member.writable) return false;
            const auto signature = [&] {
                if (member.type == uri) return uri_ref();
                if (member.type == text) return shape.take({14});
                if (member.type.kind == Kind::NullableInt)
                    return shape.take({0x15, 0x11}) && shape.runtime("Nullable`1") && shape.take({1, 8});
                if (member.type.kind == Kind::ByteArray) return shape.take({29, 5});
                if (member.type == integer) return shape.take({static_cast<uint8_t>(owner == Warning ? 8 : 2)});
                return reference(member.type.token);
            };
            return property(static_cast<Op>(static_cast<uint32_t>(Op::Field) + i),
                            static_cast<Op>(static_cast<uint32_t>(Op::Write) + i), member.type, signature);
        }
    }
    if (owner == CookieValue) {
        if (name == ".ctor") {
            if (shape.end({0x20, 2, 1, 14, 14})) return bind_call(Op::Construct, {}, {text, text});
            if (shape.end({0x20, 3, 1, 14, 14, 14})) return bind_call(Op::Construct, {}, {text, text, text});
            if (shape.end({0x20, 4, 1, 14, 14, 14, 14}))
                return bind_call(Op::Construct, {}, {text, text, text, text});
        }
        const auto str = [&] { return shape.take({14}); };
        if (name == "get_Name" || name == "set_Name")
            return property(Op::CookieName, Op::SetCookieName, text, str);
        if (name == "get_Port" || name == "set_Port")
            return property(Op::Port, Op::SetPort, text, str);
        if (name == "get_CommentUri" || name == "set_CommentUri")
            return property(Op::Comment, Op::SetComment, uri, uri_ref);
        return false;
    }
    if (owner == CookieList) {
        if (name == ".ctor") return shape.end({0x20, 0, 1}) && bind_call(Op::Construct, {}, {});
        if (name == "get_Count") return shape.end({0x20, 0, 8}) && bind_call(Op::Count, integer, {});
        if (name == "get_IsReadOnly" || name == "get_IsSynchronized")
            return shape.end({0x20, 0, 2}) &&
                bind_call(name == "get_IsReadOnly" ? Op::ReadOnly : Op::Synchronized, integer, {});
        if (name == "Add" && shape.take({0x20, 1, 1})) {
            uint32_t token = 0;
            if (!shape.take({0x12}) || !shape.type_ref(token) || !shape.end()) return false;
            const auto argument = network_option::identity(request.module, token & 0xffffffu);
            if (argument == CookieValue) return bind_call(Op::Add, {}, {cookie});
            return argument == CookieList && bind_call(Op::Merge, {}, {self});
        }
        if (name == "Clear") return shape.end({0x20, 0, 1}) && bind_call(Op::Clear, {}, {});
        if (name == "Contains" || name == "Remove")
            return shape.take({0x20, 1, 2}) && reference(CookieValue) && shape.end() &&
                   bind_call(name == "Contains" ? Op::Contains : Op::Remove, integer, {cookie});
        if (name == "get_Item" && shape.take({0x20, 1}) && reference(CookieValue)) {
            if (shape.end({8})) return bind_call(Op::Index, cookie, {integer});
            return shape.end({14}) && bind_call(Op::Find, cookie, {text});
        }
        return false;
    }
    if (owner == receive_result) {
        const auto message_type = [&] {
            uint32_t token = 0;
            return shape.take({0x11}) && shape.type_ref(token) &&
                   assembly_type_ref(request.module, token & 0xffffffu, "WebSocketMessageType",
                                     "System.Net.WebSockets", exception_catalog::Scope::WebSockets);
        };
        if (name == ".ctor") return shape.take({0x20, 3, 1, 8}) && message_type() && shape.end({2}) &&
            bind_call(Op::Construct, {}, {integer, integer, integer});
        if (name == "get_Count") return shape.end({0x20, 0, 8}) && bind_call(Op::Count, integer, {});
        if (name == "get_MessageType") return shape.take({0x20, 0}) && message_type() && shape.end() &&
            bind_call(Op::MessageType, integer, {});
        if (name == "get_EndOfMessage") return shape.end({0x20, 0, 2}) && bind_call(Op::EndMessage, integer, {});
        return name == "get_CloseStatusDescription" && shape.end({0x20, 0, 14}) &&
               bind_call(Op::CloseDescription, text, {});
    }
    if (owner == Creation) {
        if (name.substr(0, 4) == "get_" || setter) {
            const auto member = name.substr(4);
            const auto duration = [&] { return shape.take({0x11}) && shape.runtime("TimeSpan"); };
            if (member == "KeepAliveTimeout")
                return property(Op::Timeout, Op::SetTimeout, {Kind::TimeSpan}, duration);
            if (member == "KeepAliveInterval")
                return property(Op::Interval, Op::SetInterval, {Kind::TimeSpan}, duration);
            if (member == "DangerousDeflateOptions")
                return property(Op::Compression, Op::SetCompression, record(Deflate), [&] { return reference(Deflate); });
        }
    }
    if (owner == Request || owner == Reply) {
        if (name == "get_Version" || name == "set_Version") {
            uint32_t token = 0;
            if (!(setter ? shape.take({0x20, 1, 1, 0x12}) : shape.take({0x20, 0, 0x12})) ||
                !shape.runtime("Version", "System", &token) || !shape.end()) return false;
            const Type version{Kind::AppDomain, token};
            return setter ? bind_call(Op::SetVersion, {}, {version}) : bind_call(Op::Version, version, {});
        }
        if (name == "Dispose") return shape.end({0x20, 0, 1}) && bind_call(Op::Dispose, {}, {});
        if (name == "get_Headers" || (owner == Reply && name == "get_TrailingHeaders")) {
            const auto type = owner == Request ? RequestHeaders : ReplyHeaders;
            return shape.take({0x20, 0}) && reference(type) && shape.end() &&
                   bind_call(name == "get_Headers" ? Op::Headers : Op::Trailers, record(type), {});
        }
        const auto status = [&] {
            uint32_t token = 0;
            return shape.take({0x11}) && shape.type_ref(token) &&
                   assembly_type_ref(request.module, token & 0xffffffu, "HttpStatusCode", "System.Net",
                                     exception_catalog::Scope::NetPrimitives);
        };
        if (name == ".ctor") {
            if (shape.end({0x20, 0, 1})) return bind_call(Op::Construct, {}, {});
            if (owner == Reply)
                return shape.take({0x20, 1, 1}) && status() && shape.end() && bind_call(Op::Construct, {}, {integer});
            if (!shape.take({0x20, 2, 1}) || !http_type(0x12, "HttpMethod")) return false;
            if (shape.end({14})) return bind_call(Op::Construct, {}, {method, text});
            return uri_ref() && shape.end() && bind_call(Op::Construct, {}, {method, uri});
        }
        if (owner == Request) {
            if (name == "get_Method" || name == "set_Method")
                return property(Op::Method, Op::SetMethod, method, [&] { return http_type(0x12, "HttpMethod"); });
            if (name == "get_RequestUri" || name == "set_RequestUri")
                return property(Op::RequestUri, Op::SetUri, uri, uri_ref);
            if (name == "get_VersionPolicy" || name == "set_VersionPolicy")
                return property(Op::Policy, Op::SetPolicy, integer, [&] { return http_type(0x11, "HttpVersionPolicy"); });
        } else {
            if (name == "get_StatusCode" || name == "set_StatusCode")
                return property(Op::Status, Op::SetStatus, integer, status);
            if (name == "get_RequestMessage" || name == "set_RequestMessage")
                return property(Op::GetRequest, Op::SetRequest, record(Request), [&] { return reference(Request); });
            if (name == "get_IsSuccessStatusCode")
                return shape.end({0x20, 0, 2}) && bind_call(Op::Success, integer, {});
            if (name == "get_ReasonPhrase" || name == "set_ReasonPhrase")
                return property(Op::Reason, Op::SetReason, text, [&] { return shape.take({14}); });
            if (name == "EnsureSuccessStatusCode")
                return shape.take({0x20, 0}) && reference(Reply) && shape.end() && bind_call(Op::Ensure, self, {});
        }
        return false;
    }
    if (owner == BaseHeaders) {
        if (name == "Add") return shape.end({0x20, 2, 1, 14, 14}) && bind_call(Op::Add, {}, {text, text});
        if (name == "TryAddWithoutValidation")
            return shape.end({0x20, 2, 2, 14, 14}) && bind_call(Op::TryAdd, integer, {text, text});
        if (name == "Clear") return shape.end({0x20, 0, 1}) && bind_call(Op::Clear, {}, {});
        if (name == "Remove" || name == "Contains")
            return shape.end({0x20, 1, 2, 14}) && bind_call(name == "Remove" ? Op::Remove : Op::Contains, integer, {text});
    }
    return false;
}
}  // namespace http_record
