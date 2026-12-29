constexpr uint32_t physical_operation_flag = 0x800000u;
enum class PhysicalOp : uint32_t { New, Parse, TryParse, Copy, Display, Hash };
constexpr Type physical_address{Kind::PhysicalAddress};

bool bind_physical(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 1 ||
        socket_projection::identity(request.module, request.parent >> 3) != physical_address) return false;
    auto s = request.shape;
    const auto name = request.name;
    const auto emit = [&](PhysicalOp op, Type output, std::initializer_list<Type> inputs = {}) {
        const bool instance = op != PhysicalOp::Parse && op != PhysicalOp::TryParse;
        result = {{output, inputs, instance}, instance ? physical_address : Type{}, request.token,
                  op == PhysicalOp::New ? Builtin::IPAddressCtor : Builtin::Uri,
                  ip_operation_flag | physical_operation_flag | static_cast<uint32_t>(op)};
        return true;
    };
    if (name == ".ctor") return s.end({0x20, 1, 1, 0x1d, 5}) && emit(PhysicalOp::New, {}, {{Kind::ByteArray}});
    if (name == "GetAddressBytes") return s.end({0x20, 0, 0x1d, 5}) && emit(PhysicalOp::Copy, {Kind::ByteArray});
    if (name == "ToString") return s.end({0x20, 0, 14}) && emit(PhysicalOp::Display, text);
    if (name == "GetHashCode") return s.end({0x20, 0, 8}) && emit(PhysicalOp::Hash, integer);
    if (name != "Parse" && name != "TryParse") return false;
    const bool attempt = name == "TryParse";
    const auto address = [&] {
        uint32_t ref = 0;
        return s.take({0x12}) && s.type_ref(ref) &&
               socket_projection::identity(request.module, ref & 0xffffffu) == physical_address;
    };
    if (attempt ? !s.take({0, 2, 2}) : !(s.take({0, 1}) && address())) return false;
    Type input = text;
    if (!s.take({14})) {
        if (!s.take({0x15, 0x11}) || !s.runtime("ReadOnlySpan`1") || !s.take({1, 3})) return false;
        input = {Kind::ReadOnlyCharSpan};
    }
    if (!attempt) return s.end() && emit(PhysicalOp::Parse, physical_address, {input});
    return s.take({0x10}) && address() && s.end() &&
           emit(PhysicalOp::TryParse, integer, {input, {Kind::PhysicalAddressRef}});
}

// This parser only consumes caller-supplied text. It never queries an adapter.
// Hex and hyphen forms admit variable length. Colon and dotted forms require
// six octets, split into six pairs or three groups of four digits.
bool physical_octets(Text input, std::vector<uint8_t>& result) {
    if (input.size() > 65519) throw StorageError{7, "physical address literal limit"};
    const auto first = input.find_first_of(u"-:.");
    const auto separator = first == Text::npos ? char16_t{} : input[first];
    if (separator == u'-' && (first != 2 || (input.size() + 1) % 3 != 0)) return false;
    if (separator == u':' && !((first == 2 && input.size() == 17) || (first == 4 && input.size() == 14)))
        return false;
    if (separator == u'.' && (first != 4 || input.size() != 14)) return false;
    size_t i = 0;
    while (i < input.size()) {
        if (separator && i % (first + 1) == first) {
            if (input[i++] != separator) return false;
            continue;
        }
        if (i + 1 >= input.size()) return false;
        const auto high = hex(input[i]);
        const auto low = hex(input[i + 1]);
        if (high < 0 || low < 0) return false;
        result.push_back(static_cast<uint8_t>((high << 4) | low));
        i += 2;
    }
    return true;
}
