// The managed SocketAddress layout is a byte buffer, independent of any socket.
constexpr uint32_t socket_operation_flag = 0x200000u;
enum class SocketOp : uint32_t {
    New, Path, Maximum, Family, Length, Resize, Read, Write, Buffer, Equal,
    Serialize, Create, Display, Hash
};

bool bind_socket(const BindingRequest& request, Call& result) {
    using exception_catalog::Scope::NetPrimitives;
    if ((request.parent & 7u) != 1) return false;
    const auto row = request.parent >> 3;
    auto owner = socket_projection::identity(request.module, row);
    const auto name = request.name;
    constexpr Type address{Kind::SocketAddress}, endpoint{Kind::EndPoint};
    if (owner.kind == Kind::Void && (name == "Create" || name == "Serialize")) {
        if (assembly_type_ref(request.module, row, "EndPoint", "System.Net", NetPrimitives)) owner = endpoint;
        else if (assembly_type_ref(request.module, row, "IPEndPoint", "System.Net", NetPrimitives))
            owner = {Kind::IPEndPoint};
    }
    if (!endpoint_kind(owner.kind) && owner != address) return false;
    auto s = request.shape;
    const auto ref = [&](View type, View ns = "System.Net") {
        uint32_t token = 0;
        return s.type_ref(token) && assembly_type_ref(request.module, token & 0xffffffu, type, ns, NetPrimitives);
    };
    const auto emit = [&](SocketOp op, Type output, std::initializer_list<Type> inputs = {}) {
        const bool instance = op != SocketOp::Maximum;
        result = {{output, inputs, instance}, instance ? owner : Type{}, request.token,
                  name == ".ctor" ? Builtin::IPAddressCtor : Builtin::Uri,
                  ip_operation_flag | socket_operation_flag | static_cast<uint32_t>(op)};
        return true;
    };
    if (endpoint_kind(owner.kind)) {
        if (name == "Serialize")
            return s.take({0x20, 0, 0x12}) && ref("SocketAddress") && s.end() && emit(SocketOp::Serialize, address);
        if (name == "Create")
            return s.take({0x20, 1, 0x12}) && ref("EndPoint") && s.take({0x12}) && ref("SocketAddress") &&
                   s.end() && emit(SocketOp::Create, endpoint, {address});
        if (owner.kind != Kind::UnixEndpoint) return false;
        if (name == ".ctor" && s.end({0x20, 1, 1, 14})) return emit(SocketOp::Path, {}, {text});
    } else {
        if (name == ".ctor") {
            const bool sized = s.take({0x20, 2, 1, 0x11});
            if ((!sized && !s.take({0x20, 1, 1, 0x11})) || !ref("AddressFamily", "System.Net.Sockets"))
                return false;
            if (sized) return s.end({8}) && emit(SocketOp::New, {}, {integer, integer});
            return s.end() && emit(SocketOp::New, {}, {integer});
        }
        if (name == "GetMaximumAddressSize")
            return s.take({0, 1, 8, 0x11}) && ref("AddressFamily", "System.Net.Sockets") &&
                   s.end() && emit(SocketOp::Maximum, integer, {integer});
        if (name == "get_Size" && s.end({0x20, 0, 8})) return emit(SocketOp::Length, integer);
        if (name == "set_Size" && s.end({0x20, 1, 1, 8})) return emit(SocketOp::Resize, {}, {integer});
        if (name == "get_Item" && s.end({0x20, 1, 5, 8})) return emit(SocketOp::Read, integer, {integer});
        if (name == "set_Item" && s.end({0x20, 2, 1, 8, 5}))
            return emit(SocketOp::Write, {}, {integer, integer});
        if (name == "get_Buffer" && s.take({0x20, 0, 0x15, 0x11}) && s.runtime("Memory`1") && s.end({1, 5}))
            return emit(SocketOp::Buffer, {Kind::ByteMemory});
        if (name == "Equals" && s.take({0x20, 1, 2, 0x12}) && ref("SocketAddress") && s.end())
            return emit(SocketOp::Equal, integer, {address});
    }
    if (name == "ToString" && s.end({0x20, 0, 14})) return emit(SocketOp::Display, text);
    if (name == "GetHashCode" && s.end({0x20, 0, 8})) return emit(SocketOp::Hash, integer);
    return (owner == address ? name == "get_Family" : name == "get_AddressFamily") &&
           s.take({0x20, 0, 0x11}) && ref("AddressFamily", "System.Net.Sockets") &&
           s.end() && emit(SocketOp::Family, integer);
}

uint32_t socket_capacity(uint32_t family) {
    switch (family) {
    case 1: return 110;
    case 2: return 16;
    case 23: return 28;
    default: return 128;
    }
}

uint32_t socket_family(const Bytes& bytes, uint32_t id) {
    const auto family = bytes.read(id, 0) | (static_cast<uint32_t>(bytes.read(id, 1)) << 8);
    return family < 0x8000u ? family : family | 0xffff0000u;
}

std::string family_name(uint32_t family) {
    constexpr auto values = std::array<View, 30>{
        "Unspecified", "Unix", "InterNetwork", "ImpLink", "Pup", "Chaos", "Ipx", "Osi",
        "Ecma", "DataKit", "Ccitt", "Sna", "DecNet", "DataLink", "Lat", "HyperChannel",
        "AppleTalk", "NetBios", "VoiceView", "FireFox", "", "Banyan", "Atm", "InterNetworkV6",
        "Cluster", "Ieee12844", "Irda", "", "NetworkDesigners", "Max"
    };
    if (family == UINT32_MAX) return "Unknown";
    if (family < values.size() && !values[family].empty()) return std::string(values[family]);
    return std::to_string(static_cast<int32_t>(family));
}

std::array<uint8_t, 108> unix_path(Text path) {
    if (path.empty()) throw UriFailure{"System.ArgumentOutOfRangeException", u"path"};
    std::array<uint8_t, 108> encoded{};
    const auto capacity = encoded.size() - (path.front() == 0 ? 0u : 1u);
    bcl::net10::encoding::Encoder converter;
    if (path.size() > capacity ||
        !converter.convert(path.data(), path.size(), encoded.data(), capacity, true).completed)
        throw UriFailure{"System.ArgumentOutOfRangeException", u"path"};
    return encoded;
}
