bool bind_constrained_ip_network(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > tables.count(10) || constraint >> 24 != 1 ||
        socket_projection::identity(module, constraint & 0xffffffu) != ip_network) return false;
    const auto parent = tables.get(10, row, 0);
    return (parent & 7u) == 1 && runtime_type(module, parent >> 3, "Object") &&
           network_member(token, tables.string(tables.get(10, row, 1)),
                          Shape(module, tables.blob(tables.get(10, row, 2))), true, result);
}

Number UriValues::make_network(IpValue ip, uint32_t prefix, uint32_t original) {
    if (networks_.size() >= 8192) throw StorageError{7, "IP network storage limit"};
    // A canonical base keeps the supplied address. Masking host bits creates
    // a new address and clears any IPv6 scope attached to the original host.
    if (mask_network(ip, prefix) || !original) original = static_cast<uint32_t>(publish_address(ip).bits);
    networks_.push_back({original, prefix});
    return {Kind::IPNetwork, networks_.size()};
}

UriValues::Network UriValues::network(uint32_t id) {
    if (!id) {
        auto& any = static_addresses_.at(static_cast<uint32_t>(StaticIP::Any));
        if (!any) any = static_cast<uint32_t>(publish_address({}).bits);
        return {any, 0};
    }
    if (id > networks_.size()) throw StorageError{3, "invalid IP network"};
    return networks_[id - 1];
}

Number UriValues::invoke_network(const Call& call, uint32_t receiver, Arguments& args, StringPool& strings,
                                 Bytes& bytes, uint32_t offset, uint32_t count) {
    const auto op = static_cast<NetworkOp>(call.id & ~(ip_operation_flag | network_operation_flag));
    const auto a = static_cast<uint32_t>(args[0].bits);
    const auto b = static_cast<uint32_t>(args[1].bits);
    const auto number = [](uint32_t n) { return Number{Kind::I32, n}; };
    if (op == NetworkOp::Create) {
        if (!a) throw UriFailure{"System.ArgumentNullException", u"baseAddress"};
        const auto& ip = address(a);
        if (b > (ip.ipv6 ? 128u : 32u))
            throw UriFailure{"System.ArgumentOutOfRangeException", u"prefixLength"};
        return make_network(ip, b, a);
    }
    if (op == NetworkOp::Parse || op == NetworkOp::TryParse) {
        std::string literal;
        if (call.signature.parameters.front().kind == Kind::ReadOnlyByteSpan) {
            if (count > 65519) throw StorageError{5, "IP network literal input limit"};
            literal.reserve(count);
            for (uint32_t i = 0; i < count; ++i) literal.push_back(static_cast<char>(bytes.read(a, offset + i)));
        } else if (a) {
            const auto& source = strings.text(a);
            if (source.size() > 65519) throw StorageError{5, "IP network literal input limit"};
            for (const auto ch : source) literal.push_back(ch < 128 ? static_cast<char>(ch) : '?');
        } else if (op == NetworkOp::Parse) throw UriFailure{"System.ArgumentNullException", u"s"};
        const View input = literal;
        const auto slash = input.rfind('/');
        IpValue ip;
        uint32_t prefix = 0;
        const bool valid = slash != View::npos && parse_ip(input.substr(0, slash), ip) &&
                           parse_digits(input.substr(slash + 1), prefix) && prefix <= (ip.ipv6 ? 128u : 32u);
        if (op == NetworkOp::TryParse) {
            args[1] = valid ? make_network(ip, prefix, 0) : Number{Kind::IPNetwork, 0};
            return number(valid);
        }
        if (!valid) throw StorageError{6, "System.FormatException"};
        return make_network(ip, prefix, 0);
    }
    const auto value = network(call.signature.instance ? receiver : a);
    if (op == NetworkOp::Address) return {Kind::IPAddress, value.base};
    if (op == NetworkOp::Prefix) return number(value.prefix);
    if (op == NetworkOp::Hash) return number(address_hash(value.base) * 397u + value.prefix);
    if (op == NetworkOp::Equal || op == NetworkOp::NotEqual || op == NetworkOp::Equals) {
        const auto other = network(call.signature.instance ? a : b);
        const bool equal = value.prefix == other.prefix && address_equal(value.base, other.base);
        return number(op == NetworkOp::NotEqual ? !equal : equal);
    }
    const auto& base = address(value.base);
    if (op == NetworkOp::Contains) {
        if (!a) throw UriFailure{"System.ArgumentNullException", u"address"};
        auto ip = address(a);
        if (ip.ipv6 != base.ipv6) {
            if (base.ipv6 || !mapped(ip)) return number(0);
            ip.ipv6 = false;
            ip.octets[10] = ip.octets[11] = 0;
        }
        mask_network(ip, value.prefix);
        return number(ip.octets == base.octets);
    }
    if (op != NetworkOp::Text && op != NetworkOp::Format) throw StorageError{3, "invalid network operation"};
    const auto spelling = ip_text(base) + "/" + std::to_string(value.prefix);
    if (op == NetworkOp::Text || call.signature.parameters.front().kind == Kind::CharSpan)
        return {Kind::String, domain_metadata_string(strings, spelling)};
    const auto length = static_cast<uint32_t>(spelling.size());
    const auto fits = length <= count;
    if (fits) {
        for (uint32_t i = 0; i < length; ++i) bytes.write(a, offset + i, static_cast<uint8_t>(spelling[i]));
    }
    args[1] = number(fits ? length : 0);
    return number(fits);
}
