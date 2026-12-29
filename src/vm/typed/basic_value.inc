// Exact static VisualBasic.Core signatures. Primitive tags are kept until
// invocation: several integer widths share a single evaluation stack kind.
enum class Vb { Hex, Oct, Fix, Int, Format, Length, Val, AscW, ChrW, GetChar, ToChar,
                Left, Right, Mid, LSet, RSet, Trim, LTrim, RTrim, Repeat, Space, FromCount, RGB };

struct BasicMethod {
    std::string_view owner;
    std::string_view name;
    Vb op;
    uint8_t result;
    uint8_t first;
    uint8_t second = 0;
    uint8_t third = 0;
};

constexpr BasicMethod basic_methods[] = {
    {"Conversion", "Hex", Vb::Hex, 14, 4},
    {"Conversion", "Oct", Vb::Oct, 14, 4},
    {"Conversion", "Hex", Vb::Hex, 14, 5},
    {"Conversion", "Oct", Vb::Oct, 14, 5},
    {"Conversion", "Hex", Vb::Hex, 14, 6},
    {"Conversion", "Oct", Vb::Oct, 14, 6},
    {"Conversion", "Hex", Vb::Hex, 14, 7},
    {"Conversion", "Oct", Vb::Oct, 14, 7},
    {"Conversion", "Hex", Vb::Hex, 14, 8},
    {"Conversion", "Oct", Vb::Oct, 14, 8},
    {"Conversion", "Hex", Vb::Hex, 14, 9},
    {"Conversion", "Oct", Vb::Oct, 14, 9},
    {"Conversion", "Hex", Vb::Hex, 14, 10},
    {"Conversion", "Oct", Vb::Oct, 14, 10},
    {"Conversion", "Hex", Vb::Hex, 14, 11},
    {"Conversion", "Oct", Vb::Oct, 14, 11},
    {"Conversion", "Int", Vb::Int, 6, 6},
    {"Conversion", "Fix", Vb::Fix, 6, 6},
    {"Conversion", "Int", Vb::Int, 10, 10},
    {"Conversion", "Fix", Vb::Fix, 10, 10},
    {"Conversion", "Int", Vb::Int, 12, 12},
    {"Conversion", "Fix", Vb::Fix, 12, 12},
    {"Conversion", "Int", Vb::Int, 13, 13},
    {"Conversion", "Fix", Vb::Fix, 13, 13},
    {"Conversion", "Val", Vb::Val, 8, 3},
    {"Conversions", "ToString", Vb::Format, 14, 2},
    {"Conversions", "ToString", Vb::Format, 14, 3},
    {"Conversions", "ToString", Vb::Format, 14, 5},
    {"Conversions", "ToString", Vb::Format, 14, 6},
    {"Conversions", "ToString", Vb::Format, 14, 8},
    {"Conversions", "ToString", Vb::Format, 14, 9},
    {"Conversions", "ToString", Vb::Format, 14, 10},
    {"Conversions", "ToString", Vb::Format, 14, 11},
    {"StringType", "FromBoolean", Vb::Format, 14, 2},
    {"StringType", "FromChar", Vb::Format, 14, 3},
    {"StringType", "FromByte", Vb::Format, 14, 5},
    {"StringType", "FromShort", Vb::Format, 14, 6},
    {"StringType", "FromInteger", Vb::Format, 14, 8},
    {"StringType", "FromLong", Vb::Format, 14, 10},
    {"Conversions", "ToChar", Vb::ToChar, 3, 14},
    {"CharType", "FromString", Vb::ToChar, 3, 14},
    {"Conversions", "FromCharAndCount", Vb::FromCount, 14, 3, 8},
    {"Strings", "Len", Vb::Length, 8, 2},
    {"Strings", "Len", Vb::Length, 8, 3},
    {"Strings", "Len", Vb::Length, 8, 4},
    {"Strings", "Len", Vb::Length, 8, 5},
    {"Strings", "Len", Vb::Length, 8, 6},
    {"Strings", "Len", Vb::Length, 8, 7},
    {"Strings", "Len", Vb::Length, 8, 9},
    {"Strings", "Len", Vb::Length, 8, 10},
    {"Strings", "Len", Vb::Length, 8, 11},
    {"Strings", "Len", Vb::Length, 8, 12},
    {"Strings", "Len", Vb::Length, 8, 13},
    {"Strings", "Len", Vb::Length, 8, 14},
    {"Strings", "AscW", Vb::AscW, 8, 3},
    {"Strings", "StrDup", Vb::Repeat, 14, 8, 3},
    {"Strings", "AscW", Vb::AscW, 8, 14},
    {"Strings", "StrDup", Vb::Repeat, 14, 8, 14},
    {"Strings", "ChrW", Vb::ChrW, 3, 8},
    {"Strings", "GetChar", Vb::GetChar, 3, 14, 8},
    {"Strings", "Left", Vb::Left, 14, 14, 8},
    {"Strings", "Right", Vb::Right, 14, 14, 8},
    {"Strings", "Mid", Vb::Mid, 14, 14, 8},
    {"Strings", "LSet", Vb::LSet, 14, 14, 8},
    {"Strings", "RSet", Vb::RSet, 14, 14, 8},
    {"Strings", "Mid", Vb::Mid, 14, 14, 8, 8},
    {"Strings", "Trim", Vb::Trim, 14, 14},
    {"Strings", "LTrim", Vb::LTrim, 14, 14},
    {"Strings", "RTrim", Vb::RTrim, 14, 14},
    {"Strings", "Space", Vb::Space, 14, 8},
    {"Information", "RGB", Vb::RGB, 8, 8, 8, 8},
};

constexpr uint32_t basic_base = 0x1000;

Type basic_type(uint8_t tag) {
    switch (tag) {
    case 10: case 11: return {Kind::I64};
    case 12: return {Kind::F32};
    case 13: return {Kind::F64};
    case 14: return {Kind::String};
    default: return {Kind::I32};
    }
}

bool bind_basic(const BindingRequest& request, Call& result) {
    const auto row = request.parent >> 3;
    uint32_t id = basic_base;
    for (const auto& spec : basic_methods) {
        const auto index = id++;
        if (request.name != spec.name) continue;
        auto shape = request.shape;
        const uint8_t count = spec.third ? 3 : spec.second ? 2 : 1;
        if (!shape.take({0, count, spec.result, spec.first}) ||
            (spec.second && !shape.take({spec.second})) ||
            (spec.third && !shape.take({spec.third})) || !shape.end()) continue;
        const auto space = spec.owner == "Conversions" || spec.owner == "CharType" ||
                           spec.owner == "StringType" ? ns : "Microsoft.VisualBasic";
        if (!assembly_type_ref(request.module, row, spec.owner, space, assembly)) continue;
        Signature signature{basic_type(spec.result), {basic_type(spec.first)}, false};
        if (spec.second) signature.parameters.push_back(basic_type(spec.second));
        if (spec.third) signature.parameters.push_back(basic_type(spec.third));
        result = {std::move(signature), {}, request.token, Builtin::LateBinding, index};
        return true;
    }
    return false;
}

template<class Float, class Bits>
Number basic_round(Number value, bool truncate) {
    Bits bits = static_cast<Bits>(value.bits);
    Float n;
    static_assert(sizeof(n) == sizeof(bits));
    std::memcpy(&n, &bits, sizeof(n));
    n = truncate ? std::trunc(n) : std::floor(n);
    std::memcpy(&bits, &n, sizeof(n));
    return {value.kind, bits};
}

Number basic_call(StringPool& strings, uint32_t id, const std::vector<Number>& args) {
    if (id >= sizeof(basic_methods) / sizeof(basic_methods[0])) unsupported();
    const auto& spec = basic_methods[id];
    const auto tag = spec.first;
    const auto op = spec.op;
    const auto bits = args.at(0).bits;
    const auto integer = [&](size_t i) { return interp::signed_bits(static_cast<uint32_t>(args.at(i).bits)); };
    const auto number = [](uint32_t n) { return Number{Kind::I32, n}; };
    const auto text = [&](std::u16string_view s) { return Number{Kind::String, strings.create(s)}; };
    const auto bad = []() { throw StorageError{6, "System.ArgumentException"}; };
    const auto check_size = [](int32_t n) {
        if (n < 0) throw StorageError{6, "System.ArgumentOutOfRangeException"};
        if (n > 8 * 1024 * 1024) throw StorageError{7, "typed string budget exhausted"};
    };
    // VB Boolean is two bytes for Len. Integer radix conversion uses the
    // operand's declared width, not the sign-extended CLI stack bits.
    constexpr uint8_t widths[] = {0, 0, 2, 2, 1, 1, 2, 2, 4, 4, 8, 8, 4, 8};
    if (op == Vb::Fix || op == Vb::Int) {
        if (tag == 12) return basic_round<float, uint32_t>(args[0], op == Vb::Fix);
        if (tag == 13) return basic_round<double, uint64_t>(args[0], op == Vb::Fix);
        return args[0];
    }
    if (op == Vb::Hex || op == Vb::Oct || op == Vb::Format) {
        if (tag == 2) return text(bits ? u"True" : u"False");
        if (tag == 3) return text(std::u16string(1, static_cast<char16_t>(bits)));
        const auto shift = 64 - widths[tag] * 8;
        const auto mask = UINT64_MAX >> shift;
        uint64_t value = bits & mask;
        const bool negative = op == Vb::Format && !(tag & 1) && value > mask / 2;
        if (negative) value = (0 - value) & mask;
        const unsigned base = op == Vb::Hex ? 16 : op == Vb::Oct ? 8 : 10;
        char16_t digits[24];
        auto p = digits + 24;
        do {
            *--p = u"0123456789ABCDEF"[value % base];
            value /= base;
        } while (value);
        if (negative) *--p = u'-';
        return text({p, static_cast<size_t>(digits + 24 - p)});
    }
    if (op == Vb::RGB) {
        uint32_t color = 0;
        for (unsigned i = 0; i < 3; ++i) {
            if (integer(i) < 0) bad();
            color |= static_cast<uint32_t>(std::min(255, integer(i))) << (i * 8);
        }
        return number(color);
    }
    if (op == Vb::Val) return number(bits >= '0' && bits <= '9' ? static_cast<uint32_t>(bits - '0') : 0);
    if (op == Vb::ChrW) {
        if (integer(0) < -32768 || integer(0) > 65535) bad();
        return number(static_cast<uint16_t>(bits));
    }
    if (op == Vb::AscW && tag == 3) return number(static_cast<uint16_t>(bits));
    if (op == Vb::Length && tag != 14) return number(widths[tag]);
    if (op == Vb::Space || op == Vb::Repeat || op == Vb::FromCount) {
        const auto count = integer(op == Vb::FromCount ? 1 : 0);
        if (count < 0 && op != Vb::FromCount) bad();
        char16_t unit = u' ';
        if (op == Vb::FromCount) unit = static_cast<char16_t>(bits);
        if (op == Vb::Repeat && spec.second == 3) unit = static_cast<char16_t>(args.at(1).bits);
        if (op == Vb::Repeat && spec.second == 14) {
            const auto source = static_cast<uint32_t>(args.at(1).bits);
            if (!source || strings.text(source).empty()) bad();
            unit = strings.text(source).front();
        }
        check_size(count);
        return text(std::u16string(static_cast<size_t>(count), unit));
    }
    const auto source = static_cast<uint32_t>(bits);
    const auto s = source ? std::u16string_view(strings.text(source)) : std::u16string_view{};
    const auto size = static_cast<int32_t>(s.size());
    const auto slice = [&](int32_t start, int32_t n) {
        if (!n) return text(u"");
        return Number{Kind::String, strings.substring(source, start, n)};
    };
    if (op == Vb::Length) return number(static_cast<uint32_t>(size));
    if (op == Vb::ToChar) return number(size ? s.front() : 0);
    if (op == Vb::AscW || op == Vb::GetChar) {
        const int32_t index = op == Vb::AscW ? 1 : integer(1);
        if (index <= 0 || index > size) bad();
        return number(s[static_cast<size_t>(index - 1)]);
    }
    if (op == Vb::Trim || op == Vb::LTrim || op == Vb::RTrim) {
        const auto start = op == Vb::RTrim ? 0 : s.find_first_not_of(u" \u3000");
        if (start == s.npos || !size) return text(u"");
        const auto end = op == Vb::LTrim ? s.size() : s.find_last_not_of(u" \u3000") + 1;
        return slice(static_cast<int32_t>(start), static_cast<int32_t>(end - start));
    }
    const auto n = integer(1);
    if (op == Vb::Mid) {
        if (!source && !spec.third) return {Kind::String, 0};
        const auto length = spec.third ? integer(2) : size;
        if (n < 1 || length < 0) bad();
        if (n > size) return text(u"");
        if (length > INT32_MAX - n) throw StorageError{6, "System.OverflowException"};
        return slice(n - 1, std::min(size - n + 1, length));
    }
    if (op == Vb::LSet || op == Vb::RSet) {
        check_size(n);
        if (n <= size) return slice(0, n);
        std::u16string padded(static_cast<size_t>(n), u' ');
        if (size) padded.replace(op == Vb::LSet ? 0 : n - size, s.size(), s);
        return text(padded);
    }
    if (n < 0) bad();
    const auto count = std::min(n, size);
    return slice(op == Vb::Left ? 0 : size - count, count);
}
