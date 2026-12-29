constexpr uint32_t network_operation_flag = 0x400000u;
enum class NetworkOp : uint32_t {
    Create, Address, Prefix, Contains, Equals, Equal, NotEqual, Parse, TryParse, Format, Text, Hash
};
constexpr Type ip_network{Kind::IPNetwork};

bool network_member(uint32_t token, View name, Shape s, bool constrained, Call& result) {
    using exception_catalog::Scope::NetPrimitives;
    const auto emit = [&](NetworkOp op, Type output, std::initializer_list<Type> inputs = {}, bool instance = true) {
        result = {{output, inputs, instance}, instance ? ip_network : Type{}, token, Builtin::Uri,
                  ip_operation_flag | network_operation_flag | static_cast<uint32_t>(op)};
        return true;
    };
    if (name == "ToString" && s.end({0x20, 0, 14})) return emit(NetworkOp::Text, text);
    if (name == "GetHashCode" && s.end({0x20, 0, 8})) return emit(NetworkOp::Hash, integer);
    if (constrained) return false;
    constexpr Type ip{Kind::IPAddress};
    const auto type = [&](bool address) {
        uint32_t ref = 0;
        return s.take({static_cast<uint8_t>(address ? 0x12 : 0x11)}) && s.type_ref(ref) &&
               assembly_type_ref(s.module(), ref & 0xffffffu, address ? "IPAddress" : "IPNetwork",
                                 "System.Net", NetPrimitives);
    };
    const auto span = [&](bool readonly, Type& value) {
        if (!s.take({0x15, 0x11}) || !s.runtime(readonly ? "ReadOnlySpan`1" : "Span`1") || !s.take({1}))
            return false;
        if (s.take({3})) value = {readonly ? Kind::ReadOnlyCharSpan : Kind::CharSpan};
        else if (s.take({5})) value = {readonly ? Kind::ReadOnlyByteSpan : Kind::ByteSpan};
        else return false;
        return true;
    };
    if (name == ".ctor")
        return s.take({0x20, 2, 1}) && type(true) && s.end({8}) && emit(NetworkOp::Create, {}, {ip, integer});
    if (name == "get_BaseAddress")
        return s.take({0x20, 0}) && type(true) && s.end() && emit(NetworkOp::Address, ip);
    if (name == "get_PrefixLength") return s.end({0x20, 0, 8}) && emit(NetworkOp::Prefix, integer);
    if (name == "Contains")
        return s.take({0x20, 1, 2}) && type(true) && s.end() && emit(NetworkOp::Contains, integer, {ip});
    if (name == "Equals")
        return s.take({0x20, 1, 2}) && type(false) && s.end() && emit(NetworkOp::Equals, integer, {ip_network});
    if (name == "op_Equality" || name == "op_Inequality")
        return s.take({0, 2, 2}) && type(false) && type(false) && s.end() &&
               emit(name == "op_Equality" ? NetworkOp::Equal : NetworkOp::NotEqual,
                    integer, {ip_network, ip_network}, false);
    Type argument;
    if (name == "TryFormat")
        return s.take({0x20, 2, 2}) && span(false, argument) && s.end({0x10, 8}) &&
               emit(NetworkOp::Format, integer, {argument, {Kind::ByRef}});
    if (name != "TryParse" && name != "Parse") return false;
    const bool attempt = name == "TryParse";
    if (attempt ? !s.take({0, 2, 2}) : !(s.take({0, 1}) && type(false))) return false;
    if (s.take({14})) argument = text;
    else if (!span(true, argument)) return false;
    if (!attempt) return s.end() && emit(NetworkOp::Parse, ip_network, {argument}, false);
    return s.take({0x10}) && type(false) && s.end() &&
           emit(NetworkOp::TryParse, integer, {argument, {Kind::IPNetworkAddress}}, false);
}

bool bind_ip_network(const BindingRequest& request, Call& result) {
    return (request.parent & 7u) == 1 &&
           socket_projection::identity(request.module, request.parent >> 3) == ip_network &&
           network_member(request.token, request.name, request.shape, false, result);
}

bool mask_network(IpValue& ip, uint32_t prefix) {
    const auto start = ip.ipv6 ? 0u : 12u;
    bool changed = false;
    for (uint32_t i = start; i < 16; ++i) {
        const auto width = std::min(prefix, 8u);
        const auto mask = static_cast<uint8_t>(0xffu << (8u - width));
        const auto masked = static_cast<uint8_t>(ip.octets[i] & mask);
        changed |= masked != ip.octets[i];
        ip.octets[i] = masked;
        prefix -= width;
    }
    if (changed) ip.scope = 0;
    return changed;
}
