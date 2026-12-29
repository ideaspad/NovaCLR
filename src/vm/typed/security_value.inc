// Included from binary.cpp inside novaclr::vm::typed. These operations use
// byte-array handles only. No host pointer escapes a managed invocation.
namespace {

bool bind_security_span(const BindingRequest& request, Call& result) {
    constexpr std::string_view assembly =
        "System.Security.Cryptography, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if ((request.name != "FixedTimeEquals" && request.name != "ZeroMemory") ||
        (request.parent & 7u) != 1 ||
        !assembly_type_ref(request.module, request.parent >> 3, "CryptographicOperations",
                           "System.Security.Cryptography", assembly)) return false;

    auto shape = request.shape;
    if (request.name == "FixedTimeEquals") {
        if (!shape.take({0, 2, 2}) || !byte_span(shape, true) ||
            !byte_span(shape, true) || !shape.end()) return false;
        result = {{integer, {read_only, read_only}, false}, {}, request.token,
                  Builtin::Binary, encode(Op::FixedTimeEquals)};
    } else {
        if (!shape.take({0, 1, 1}) || !byte_span(shape, false) || !shape.end()) return false;
        result = {{{}, {span}, false}, {}, request.token, Builtin::Binary, encode(Op::ClearSensitive)};
    }
    return true;
}

void validate_security_view(const Bytes& bytes, BinaryView view) {
    const auto length = view.array ? bytes.size(view.array) : 0;
    if (view.index > length || view.count > length - view.index)
        throw StorageError{3, "invalid security byte span"};
}

}  // namespace

void Bytes::zero_memory(BinaryView view) {
    validate_security_view(*this, view);
    if (!view.count) return;
    // Keep every store observable even when this is the final use of the array.
    volatile uint8_t* data = arrays_[view.array - 1].data() + view.index;
    for (uint32_t i = 0; i < view.count; ++i) data[i] = 0;
}

bool Bytes::fixed_time_equals(BinaryView left, BinaryView right) const {
    validate_security_view(*this, left);
    validate_security_view(*this, right);
    if (left.count != right.count) return false;
    if (!left.count) return true;
    const volatile uint8_t* a = arrays_[left.array - 1].data() + left.index;
    const volatile uint8_t* b = arrays_[right.array - 1].data() + right.index;
    // The length determines the work. Never exit at the first differing byte.
    volatile uint32_t difference = 0;
    for (uint32_t i = 0; i < left.count; ++i)
        difference = difference | static_cast<uint32_t>(a[i] ^ b[i]);
    return difference == 0;
}
