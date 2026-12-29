namespace http_lists {
using namespace network_option;
struct Header {
    uint32_t type;
    View member;
    Text key;
    uint32_t element;
};
constexpr Header headers[] = {
    {ContentHeaders, "Allow", u"Allow", 0},
    {ContentHeaders, "ContentEncoding", u"Content-Encoding", 0},
    {ContentHeaders, "ContentLanguage", u"Content-Language", 0},
    {RequestHeaders, "Accept", u"Accept", QualityMedia},
    {RequestHeaders, "AcceptCharset", u"Accept-Charset", Quality},
    {RequestHeaders, "AcceptEncoding", u"Accept-Encoding", Quality},
    {RequestHeaders, "AcceptLanguage", u"Accept-Language", Quality},
    {RequestHeaders, "Expect", u"Expect", HeaderPair},
    {RequestHeaders, "TE", u"TE", QualityCoding},
    {RequestHeaders, "Connection", u"Connection", 0},
    {RequestHeaders, "Trailer", u"Trailer", 0},
    {RequestHeaders, "IfMatch", u"If-Match", EntityTag},
    {RequestHeaders, "IfNoneMatch", u"If-None-Match", EntityTag},
    {RequestHeaders, "Pragma", u"Pragma", NameValue},
    {RequestHeaders, "TransferEncoding", u"Transfer-Encoding", Coding},
    {RequestHeaders, "Upgrade", u"Upgrade", Product},
    {RequestHeaders, "UserAgent", u"User-Agent", ProductInfo},
    {RequestHeaders, "Via", u"Via", Via},
    {RequestHeaders, "Warning", u"Warning", Warning},
    {ReplyHeaders, "AcceptRanges", u"Accept-Ranges", 0},
    {ReplyHeaders, "Connection", u"Connection", 0},
    {ReplyHeaders, "Pragma", u"Pragma", NameValue},
    {ReplyHeaders, "ProxyAuthenticate", u"Proxy-Authenticate", Authentication},
    {ReplyHeaders, "Server", u"Server", ProductInfo},
    {ReplyHeaders, "Trailer", u"Trailer", 0},
    {ReplyHeaders, "TransferEncoding", u"Transfer-Encoding", Coding},
    {ReplyHeaders, "Upgrade", u"Upgrade", Product},
    {ReplyHeaders, "Vary", u"Vary", 0},
    {ReplyHeaders, "Via", u"Via", Via},
    {ReplyHeaders, "Warning", u"Warning", Warning},
    {ReplyHeaders, "WwwAuthenticate", u"WWW-Authenticate", Authentication},
};
enum class Op : uint32_t {
    Add = 0x600, Contains, Remove, ParseAdd, TryParseAdd, Clear, Count, ReadOnly, Copy,
    Flag = 0x610, SetFlag = 0x620, ViewOf = 0x640
};
struct Flag { View property, list; Text marker; };
constexpr Flag flags[] = {
    {"ConnectionClose", "Connection", u"close"},
    {"TransferEncodingChunked", "TransferEncoding", u"chunked"},
    {"ExpectContinue", "Expect", u"100-continue"}
};
static_assert(std::size(headers) < 0xc0);

bool bind(const BindingRequest& request, Call& result) {
    auto shape = request.shape;
    const auto name = request.name;
    const auto row = request.parent >> 3;
    uint32_t owner = 0;
    const auto emit = [&](Op op, Type type, std::initializer_list<Type> args) {
        result = {{type, args, true}, http_record::record(owner), request.token, Builtin::Uri,
                  ip_operation_flag | option_operation_flag | static_cast<uint32_t>(op)};
        return true;
    };
    if ((request.parent & 7u) == 1) {
        owner = network_option::identity(request.module, row);
        if (owner == RequestHeaders || owner == ReplyHeaders) {
            const bool setter = name.substr(0, 4) == "set_";
            if (setter || name.substr(0, 4) == "get_") {
                for (uint32_t i = 0; i < std::size(flags); ++i) {
                    if (name.substr(4) != flags[i].property || (i == 2 && owner != RequestHeaders)) continue;
                    auto sig = request.shape;
                    if (!(setter ? sig.take({0x20, 1, 1}) : sig.take({0x20, 0})) ||
                        !sig.take({0x15, 0x11}) || !sig.runtime("Nullable`1") || !sig.end({1, 2})) return false;
                    constexpr Type flag{Kind::NullableBool};
                    if (setter) return emit(static_cast<Op>(static_cast<uint32_t>(Op::SetFlag) + i), {}, {flag});
                    return emit(static_cast<Op>(static_cast<uint32_t>(Op::Flag) + i), flag, {});
                }
            }
        }
        if (owner == ContentHeaders && name.substr(0, 4) == "get_") {
            auto sig = request.shape;
            if (sig.take({0x20, 0, 0x15, 0x12}) && sig.runtime("ICollection`1", "System.Collections.Generic") &&
                sig.end({1, 14})) {
                for (uint32_t i = 0; i < std::size(headers); ++i) {
                    if (headers[i].type == owner && headers[i].member == name.substr(4))
                        return emit(static_cast<Op>(static_cast<uint32_t>(Op::ViewOf) + i), {Kind::StringList}, {});
                }
            }
        }
        if (name.substr(0, 4) != "get_" || !shape.take({0x20, 0, 0x15})) return false;
        auto whole = request.shape;
        if (!whole.take({0x20, 0})) return false;
        const auto kind = header_collection(whole);
        if (!kind || !whole.end()) return false;
        owner = network_option::identity(request.module, row);
        for (uint32_t i = 0; i < std::size(headers); ++i) {
            const auto& header = headers[i];
            if (header.type == owner && header.member == name.substr(4) &&
                header.element == header_element[kind - header_group])
                return emit(static_cast<Op>(static_cast<uint32_t>(Op::ViewOf) + i),
                            http_record::record(kind), {});
        }
        return false;
    }
    const auto& tables = request.module.tables;
    if ((request.parent & 7u) != 4 || !row || row > tables.count(27)) return false;
    Shape parent(request.module, tables.blob(tables.get(27, row, 0)));
    owner = header_collection(parent);
    if (!owner || !parent.end()) return false;
    const auto inner = header_element[owner - header_group];
    const auto parameter = inner ? http_record::record(inner) : text;
    if (name == "get_Count") return shape.end({0x20, 0, 8}) && emit(Op::Count, integer, {});
    if (name == "get_IsReadOnly") return shape.end({0x20, 0, 2}) && emit(Op::ReadOnly, integer, {});
    if (name == "Clear") return shape.end({0x20, 0, 1}) && emit(Op::Clear, {}, {});
    if (name == "Add") return shape.end({0x20, 1, 1, 0x13, 0}) && emit(Op::Add, {}, {parameter});
    if (name == "Contains" || name == "Remove")
        return shape.end({0x20, 1, 2, 0x13, 0}) &&
               emit(name == "Remove" ? Op::Remove : Op::Contains, integer, {parameter});
    if (name == "ParseAdd") return shape.end({0x20, 1, 1, 14}) && emit(Op::ParseAdd, {}, {text});
    if (name == "TryParseAdd") return shape.end({0x20, 1, 2, 14}) && emit(Op::TryParseAdd, integer, {text});
    if (name == "CopyTo" && !inner)
        return shape.end({0x20, 2, 1, 0x1d, 0x13, 0, 8}) && emit(Op::Copy, {}, {{Kind::StringArray}, integer});
    return false;
}
}  // namespace http_lists
