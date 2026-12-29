// CookieContainer stores only caller-supplied records in the current invocation.
namespace cookie_data {
using namespace network_option;

enum class Op : uint32_t {
    Add = 0x900, AddList, AtUri, ListAtUri, All, Header, Select, Parse,
    Expired, SetExpired, Expires, SetExpires, Created, Container, SetContainer
};

bool bind(const BindingRequest& request, uint32_t owner, Call& result) {
    if (owner != CookieValue && owner != Jar && owner != HttpClientConfig && owner != SocketsConfig) return false;
    auto input = request.shape;
    const auto name = request.name;
    const Type cookie{Kind::IoRecord, CookieValue}, list{Kind::IoRecord, CookieList};
    const Type jar{Kind::IoRecord, Jar}, timestamp{Kind::DateTime};
    const auto emit = [&](Op code, Type result_type, std::initializer_list<Type> parameters) {
        result = {{result_type, parameters, true}, {Kind::IoRecord, owner}, request.token, Builtin::Uri,
                  ip_operation_flag | option_operation_flag | static_cast<uint32_t>(code)};
        return true;
    };
    const auto reference = [&]() {
        uint32_t token = 0;
        if (!input.take({0x12}) || !input.type_ref(token)) return 0u;
        return network_option::identity(request.module, token & 0xffffffu);
    };
    const auto location = [&]() { return input.take({0x12}) && input.runtime("Uri"); };
    if (owner == CookieValue) {
        if (name == "get_Expired") return input.end({0x20, 0, 2}) && emit(Op::Expired, integer, {});
        if (name == "set_Expired") return input.end({0x20, 1, 1, 2}) && emit(Op::SetExpired, {}, {integer});
        if (name == "get_Expires" || name == "get_TimeStamp")
            return input.take({0x20, 0, 0x11}) && input.runtime("DateTime") && input.end() &&
                emit(name == "get_Expires" ? Op::Expires : Op::Created, timestamp, {});
        return name == "set_Expires" && input.take({0x20, 1, 1, 0x11}) && input.runtime("DateTime") &&
            input.end() && emit(Op::SetExpires, {}, {timestamp});
    }
    if (owner != Jar) {
        if (name == "get_CookieContainer")
            return input.take({0x20, 0}) && reference() == Jar && input.end() && emit(Op::Container, jar, {});
        return name == "set_CookieContainer" && input.take({0x20, 1, 1}) && reference() == Jar &&
            input.end() && emit(Op::SetContainer, {}, {jar});
    }
    if (name == "Add") {
        const bool at = input.take({0x20, 2, 1});
        if (at ? !location() : !input.take({0x20, 1, 1})) return false;
        const auto kind = reference();
        if (!input.end()) return false;
        if (kind == CookieValue) return at ? emit(Op::AtUri, {}, {uri, cookie}) : emit(Op::Add, {}, {cookie});
        return kind == CookieList && (at ? emit(Op::ListAtUri, {}, {uri, list}) : emit(Op::AddList, {}, {list}));
    }
    if (name == "SetCookies")
        return input.take({0x20, 2, 1}) && location() && input.end({14}) && emit(Op::Parse, {}, {uri, text});
    if (name == "GetCookieHeader")
        return input.take({0x20, 1, 14}) && location() && input.end() && emit(Op::Header, text, {uri});
    if (name == "GetAllCookies")
        return input.take({0x20, 0}) && reference() == CookieList && input.end() && emit(Op::All, list, {});
    return name == "GetCookies" && input.take({0x20, 1}) && reference() == CookieList && location() &&
        input.end() && emit(Op::Select, list, {uri});
}
}  // namespace cookie_data
