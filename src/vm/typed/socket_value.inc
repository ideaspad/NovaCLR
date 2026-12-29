const UriValues::SocketBuffer& UriValues::socket_buffer(uint32_t id) const {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (id > sockets_.size()) throw StorageError{3, "invalid socket address"};
    return sockets_[id - 1];
}

uint32_t UriValues::make_socket(uint32_t family, uint32_t size, Bytes& bytes) {
    if (size < 2 || size > INT32_MAX) throw UriFailure{"System.ArgumentOutOfRangeException", u"size"};
    if (family == 65536 || family == 65537) throw StorageError{6, "System.PlatformNotSupportedException"};
    if (sockets_.size() >= 8192) throw StorageError{7, "socket address storage limit"};
    const auto buffer = bytes.create(static_cast<int32_t>(size));
    bytes.write(buffer, 0, static_cast<uint8_t>(family));
    bytes.write(buffer, 1, static_cast<uint8_t>(family >> 8));
    sockets_.push_back({buffer, size});
    return static_cast<uint32_t>(sockets_.size());
}

uint32_t UriValues::socket_text(uint32_t id, StringPool& strings, const Bytes& bytes) const {
    const auto& value = socket_buffer(id);
    auto text_value = family_name(socket_family(bytes, value.buffer)) + ":" + std::to_string(value.size) + ":{";
    for (uint32_t i = 2; i < value.size; ++i) {
        if (i > 2) text_value += ',';
        text_value += std::to_string(bytes.read(value.buffer, i));
        if (text_value.size() > 65518) throw StorageError{7, "socket address text limit"};
    }
    text_value += '}';
    return domain_metadata_string(strings, text_value);
}

bool UriValues::socket_equal(uint32_t left, uint32_t right, const Bytes& bytes) const {
    if (left == right || !left || !right) return left == right;
    // Equality is over the entire backing buffers, including the inactive tail.
    const auto a = socket_buffer(left).buffer;
    const auto b = socket_buffer(right).buffer;
    const auto capacity = bytes.size(a);
    if (capacity != bytes.size(b)) return false;
    for (uint32_t i = 0; i < capacity; ++i)
        if (bytes.read(a, i) != bytes.read(b, i)) return false;
    return true;
}

uint32_t UriValues::socket_hash(uint32_t id, const Bytes& bytes) const {
    const auto buffer = socket_buffer(id).buffer;
    uint32_t hash = 2166136261u;
    const auto size = bytes.size(buffer);
    for (uint32_t i = 0; i < size; ++i) hash = (hash ^ bytes.read(buffer, i)) * 16777619u;
    return hash;
}

Number UriValues::serialize_endpoint(uint32_t receiver, const StringPool& strings, Bytes& bytes) {
    const auto& ep = endpoint(receiver);
    if (ep.host) {
        if (ep.family != 1) throw StorageError{6, "System.NotImplementedException"};
        const auto path = unix_path(strings.text(ep.host));
        const auto id = make_socket(1, socket_capacity(1), bytes);
        const auto buffer = socket_buffer(id).buffer;
        for (uint32_t i = 0; i < path.size(); ++i) bytes.write(buffer, 2 + i, path[i]);
        return {Kind::SocketAddress, id};
    }
    const auto& ip = address(ep.address);
    const auto family = ip.ipv6 ? 23u : 2u;
    const auto id = make_socket(family, socket_capacity(family), bytes);
    const auto buffer = socket_buffer(id).buffer;
    // Port and address use network order. Scope and family follow the Windows
    // layout, independent of the native representation of this host.
    bytes.write(buffer, 2, static_cast<uint8_t>(ep.port >> 8));
    bytes.write(buffer, 3, static_cast<uint8_t>(ep.port));
    if (ip.ipv6) {
        for (uint32_t i = 0; i < 16; ++i) bytes.write(buffer, 8 + i, ip.octets[i]);
        for (uint32_t i = 0; i < 4; ++i) bytes.write(buffer, 24 + i, static_cast<uint8_t>(ip.scope >> (8 * i)));
    } else {
        for (uint32_t i = 0; i < 4; ++i) bytes.write(buffer, 4 + i, ip.octets[12 + i]);
    }
    return {Kind::SocketAddress, id};
}

Number UriValues::restore_endpoint(uint32_t receiver, uint32_t input, StringPool& strings, const Bytes& bytes) {
    const auto ep = endpoint(receiver);
    if (ep.host) {
        if (ep.family != 1) throw StorageError{6, "System.NotImplementedException"};
        const auto& value = socket_buffer(input);
        const auto count = value.size > 2 ? value.size - 2 : 0u;
        if (count > 65519) throw StorageError{7, "Unix endpoint text limit"};
        std::vector<uint8_t> path(count);
        for (uint32_t i = 0; i < count; ++i) path[i] = bytes.read(value.buffer, 2 + i);
        if (count && path.front()) while (!path.empty() && !path.back()) path.pop_back();
        std::u16string decoded(path.size(), 0);
        bcl::net10::encoding::Decoder converter;
        const auto converted = converter.convert(path.data(), path.size(), decoded.data(), decoded.size(), true);
        if (!converted.completed) throw StorageError{5, "unsupported Unix address conversion"};
        decoded.resize(converted.written);
        return publish_endpoint({0, strings.create(decoded), 0, 1});
    }
    if (!input) throw UriFailure{"System.ArgumentNullException", u"socketAddress"};
    const auto& value = socket_buffer(input);
    const auto family = socket_family(bytes, value.buffer);
    const auto minimum = address(ep.address).ipv6 ? 28u : 16u;
    if (value.size < minimum || (family != 2 && family != 23))
        throw UriFailure{"System.ArgumentException", u"socketAddress"};
    // Size is checked against the receiver. Decoding uses the original backing memory.
    if (family == 23 && bytes.size(value.buffer) < 24)
        throw StorageError{6, "System.ArgumentOutOfRangeException"};
    if (family == 23 && bytes.size(value.buffer) < 28)
        throw UriFailure{"System.ArgumentOutOfRangeException", u"length"};
    const auto octet = [&](uint32_t i) { return bytes.read(value.buffer, i); };
    const auto port = (static_cast<uint32_t>(octet(2)) << 8) | octet(3);
    IpValue ip;
    if (family == 23) {
        ip.ipv6 = true;
        for (uint32_t i = 0; i < 16; ++i) ip.octets[i] = octet(8 + i);
        if (ip.octets[0] == 0xfe && (ip.octets[1] & 0xc0) == 0x80) {
            for (uint32_t i = 0; i < 4; ++i) ip.scope |= static_cast<uint32_t>(octet(24 + i)) << (8 * i);
        }
    } else {
        for (uint32_t i = 0; i < 4; ++i) ip.octets[12 + i] = octet(4 + i);
    }
    return publish_endpoint({static_cast<uint32_t>(publish_address(ip).bits), 0, port, 0});
}

Number UriValues::invoke_socket(const Call& call, uint32_t receiver, Arguments& args,
                                StringPool& strings, Bytes& bytes) {
    const auto op = static_cast<SocketOp>(call.id & ~(ip_operation_flag | socket_operation_flag));
    const auto first = static_cast<uint32_t>(args[0].bits);
    const auto second = static_cast<uint32_t>(args[1].bits);
    const auto number = [](uint32_t n) { return Number{Kind::I32, n}; };
    switch (op) {
    case SocketOp::Maximum: return number(socket_capacity(first));
    case SocketOp::New:
        return {Kind::SocketAddress, make_socket(first, call.signature.parameters.size() == 2 ?
                                                second : socket_capacity(first), bytes)};
    case SocketOp::Path:
        if (!first) throw UriFailure{"System.ArgumentNullException", u"path"};
        unix_path(strings.text(first));
        return publish_endpoint({0, first, 0, 1});
    case SocketOp::Serialize: return serialize_endpoint(receiver, strings, bytes);
    case SocketOp::Create: return restore_endpoint(receiver, first, strings, bytes);
    case SocketOp::Equal: return number(socket_equal(receiver, first, bytes));
    case SocketOp::Display:
        return {Kind::String, call.owner.kind == Kind::UnixEndpoint ? endpoint_string(receiver, strings) :
                                                                    socket_text(receiver, strings, bytes)};
    case SocketOp::Hash:
        return number(call.owner.kind == Kind::UnixEndpoint ? endpoint_hash(receiver, strings) : socket_hash(receiver, bytes));
    default: break;
    }
    if (call.owner.kind == Kind::UnixEndpoint) return number(endpoint(receiver).family);
    const auto& value = socket_buffer(receiver);
    switch (op) {
    case SocketOp::Family: return number(socket_family(bytes, value.buffer));
    case SocketOp::Length: return number(value.size);
    case SocketOp::Buffer:
        args[0] = {Kind::I32, 0};
        args[1] = {Kind::I32, bytes.size(value.buffer)};
        return {Kind::ByteMemory, value.buffer};
    case SocketOp::Resize:
        if (first > bytes.size(value.buffer)) throw UriFailure{"System.ArgumentOutOfRangeException", u"value"};
        sockets_[receiver - 1].size = first;
        return {};
    case SocketOp::Read: case SocketOp::Write:
        if (first >= value.size) throw StorageError{6, "System.IndexOutOfRangeException"};
        if (op == SocketOp::Read) return number(bytes.read(value.buffer, first));
        bytes.write(value.buffer, first, static_cast<uint8_t>(second));
        return {};
    default: throw StorageError{3, "invalid socket address operation"};
    }
}
