// Slot 1 is PhysicalAddress.None. Other slots retain their byte[] handles,
// so caller mutations remain visible. GetAddressBytes returns a fresh copy.
Number UriValues::make_physical(uint32_t buffer) {
    if (physical_.size() >= 8192) throw StorageError{7, "physical address storage limit"};
    physical_.push_back({buffer, 0, false});
    return {Kind::PhysicalAddress, physical_.size() + 1};
}

uint32_t UriValues::physical_buffer(uint32_t id) const {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (id == 1) return 0;
    if (id - 2 >= physical_.size()) throw StorageError{3, "invalid physical address"};
    return physical_[id - 2].buffer;
}

uint32_t UriValues::physical_text(uint32_t id, StringPool& strings, const Bytes& bytes) const {
    const auto buffer = physical_buffer(id);
    const auto length = buffer ? bytes.size(buffer) : 0;
    if (length > 32759) throw StorageError{7, "physical address text limit"};
    constexpr Text digits = u"0123456789ABCDEF";
    std::u16string result;
    result.reserve(length * 2);
    for (uint32_t i = 0; i < length; ++i) {
        const auto octet = bytes.read(buffer, i);
        result.push_back(digits[octet >> 4]);
        result.push_back(digits[octet & 15]);
    }
    return strings.create(result);
}

bool UriValues::physical_equal(uint32_t left, uint32_t right, const Bytes& bytes) const {
    if (!left || !right) return left == right;
    const auto a = physical_buffer(left);
    const auto b = physical_buffer(right);
    const auto length = left == 1 ? 0 : bytes.size(a);
    if (length != (right == 1 ? 0 : bytes.size(b))) return false;
    if (physical_hash(left, bytes) != physical_hash(right, bytes)) return false;
    for (uint32_t i = 0; i < length; ++i)
        if (bytes.read(a, i) != bytes.read(b, i)) return false;
    return true;
}

uint32_t UriValues::physical_hash(uint32_t id, const Bytes& bytes) const {
    const auto buffer = physical_buffer(id);
    uint32_t hash = 2166136261u;
    if (id == 1) return hash;
    // The first hash remains cached even when a caller later edits the
    // constructor's array. Equality compares this cache before the contents.
    const auto& value = physical_[id - 2];
    if (value.hashed) return value.hash;
    const auto length = bytes.size(buffer);
    for (uint32_t i = 0; i < length; ++i) hash = (hash ^ bytes.read(buffer, i)) * 16777619u;
    value.hash = hash;
    value.hashed = true;
    return hash;
}

Number UriValues::invoke_physical(const Call& call, uint32_t receiver, Arguments& args,
                                  StringPool& strings, Bytes& bytes) {
    const auto op = static_cast<PhysicalOp>(call.id & ~(ip_operation_flag | physical_operation_flag));
    const auto input = static_cast<uint32_t>(args[0].bits);
    switch (op) {
    case PhysicalOp::New: return make_physical(input);
    case PhysicalOp::Parse: case PhysicalOp::TryParse: {
        Number result{Kind::PhysicalAddress, 1};
        if (input) {
            std::vector<uint8_t> octets;
            if (physical_octets(strings.text(input), octets)) {
                const auto buffer = bytes.create(static_cast<int32_t>(octets.size()));
                for (uint32_t i = 0; i < octets.size(); ++i) bytes.write(buffer, i, octets[i]);
                result = make_physical(buffer);
            } else result.bits = 0;
        }
        if (op == PhysicalOp::TryParse) {
            args[1] = result;
            return {Kind::I32, result.bits ? 1u : 0u};
        }
        if (!result.bits) throw StorageError{6, "System.FormatException"};
        return result;
    }
    case PhysicalOp::Copy: {
        const auto buffer = physical_buffer(receiver);
        const auto length = receiver == 1 ? 0 : bytes.size(buffer);
        const auto output = bytes.create(static_cast<int32_t>(length));
        for (uint32_t i = 0; i < length; ++i) bytes.write(output, i, bytes.read(buffer, i));
        return {Kind::ByteArray, output};
    }
    case PhysicalOp::Display: return {Kind::String, physical_text(receiver, strings, bytes)};
    case PhysicalOp::Hash: return {Kind::I32, physical_hash(receiver, bytes)};
    default: throw StorageError{3, "invalid physical address operation"};
    }
}
