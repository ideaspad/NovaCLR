// Included by linked_string_format.inc. Decodes and verifies the closed .NET 10.0.14
// CoreLib IL graph for System.String.Format and System.Text.CompositeFormat.
namespace strfmt_il {

constexpr uint32_t mask = 0x00ffffffu;
using BytesVec = std::vector<uint8_t>;

inline void require(bool ok, const char* msg) {
    if (!ok) throw metadata::ParseError{5, 0, msg};
}

inline bool known_corelib_sha(const Image& image) {
    constexpr std::string_view expected = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
    constexpr auto hex = "0123456789abcdef";
    size_t pos = 0;
    for (uint8_t b : image.sha256) {
        if (expected[pos++] != hex[b >> 4] || expected[pos++] != hex[b & 15]) return false;
    }
    return pos == expected.size();
}

inline BytesVec read_blob(const Module& source, size_t table, uint32_t rid, size_t col) {
    const auto r = source.tables.blob(source.tables.get(table, rid, col));
    const auto* p = source.pe.bytes().data() + r.offset;
    return BytesVec(p, p + r.size);
}

inline BytesVec compress_uint(uint32_t v) {
    if (v <= 0x7fu) return {static_cast<uint8_t>(v)};
    if (v <= 0x3fffu) return {static_cast<uint8_t>(0x80u | (v >> 8)), static_cast<uint8_t>(v & 0xffu)};
    return {static_cast<uint8_t>(0xc0u | (v >> 24)), static_cast<uint8_t>((v >> 16) & 0xffu),
            static_cast<uint8_t>((v >> 8) & 0xffu), static_cast<uint8_t>(v & 0xffu)};
}

inline BytesVec encode_td_coded(uint32_t td) {
    return compress_uint((td & mask) << 2);
}

inline BytesVec concat(std::initializer_list<BytesVec> parts) {
    BytesVec out;
    for (const auto& p : parts) out.insert(out.end(), p.begin(), p.end());
    return out;
}

inline BytesVec make_generic(uint8_t kind, uint32_t td, std::initializer_list<BytesVec> args) {
    BytesVec out{0x15, kind};
    const auto coded = encode_td_coded(td);
    out.insert(out.end(), coded.begin(), coded.end());
    out.push_back(static_cast<uint8_t>(args.size()));
    for (const auto& a : args) out.insert(out.end(), a.begin(), a.end());
    return out;
}

enum class Service : uint8_t {
    None = 0,
    ReturnFalse,
    RuntimeHelpersBitwiseEquatable,
    RuntimeHelpersIsRefOrContainsRef,
    UnsafeAs,
    UnsafeAsRef,
    UnsafeAdd,
    UnsafeBitCast,
    MemoryMarshalGetArrayDataRef,
    BufferMemmove,
    ArrayCopy,
    StringFastAllocate,
    StringFromSpan,
    TypeGetTypeFromHandle,
    TypeOpEquality,
    TypeOpInequality,
    TypeGetIsValueType,
    TypeGetIsEnum,
    ObjectGetType,
    ArrayPoolGetShared,
    ArrayPoolRent,
    ArrayPoolReturn,
    SrInternalGetResourceString,
    ArgNullCtor1,
    FormatCtor1,
    ThrowIndexOutOfRange,
    ThrowArgOutOfRange,
    ThrowDestTooShort,
};

enum class FieldKind : uint8_t {
    None = 0,
    CfSegments,
    CfLiteralLength,
    CfFormattedCount,
    CfArgsRequired,
    CfFormat,
    VsbArray,
    VsbChars,
    VsbPos,
    DishProvider,
    DishArray,
    DishChars,
    DishPos,
    DishHasCustom,
    SpanRef,
    SpanLen,
    TupleItem1,
    TupleItem2,
    TupleItem3,
    TupleItem4,
    ListItems,
    ListSize,
    ListVersion,
    ListEmptyArray,
    StringFirstChar,
    StringLength,
    StringEmpty,
};

struct MethodNode {
    Function fn;
    Service service = Service::None;
    uint32_t arg_count = 0;
    bool has_return = false;
    bool instance = false;
    bool is_ctor = false;
    bool is_span_ctor = false;
    bool is_tuple4_ctor = false;
    bool is_list_ctor = false;
    bool is_cf_ctor = false;
};

struct InstSpec {
    uint32_t method_token = 0;
    std::array<uint8_t, 3> args{}; // 0=none, 0xfd=t0, 0xfe=t1, 0xff=t2, 0xfc=t0-type-arg, else concrete tag
    uint8_t count = 0;
};

}  // namespace strfmt_il

struct LinkedStringFormat::Program {
    const Module* core = nullptr;
    InterpHelpers interp;

    uint32_t obj_type = 0;
    uint32_t string_type = 0;
    uint32_t cf_type = 0;
    uint32_t vsb_type = 0;
    uint32_t dish_type = 0;
    uint32_t span_type = 0;
    uint32_t ros_type = 0;
    uint32_t list_type = 0;
    uint32_t tuple4_type = 0;
    uint32_t two_objs_type = 0;
    uint32_t three_objs_type = 0;
    uint32_t ifmt_type = 0;
    uint32_t icust_type = 0;
    uint32_t iformattable_type = 0;
    uint32_t ispan_fmt_type = 0;
    uint32_t culture_type = 0;
    uint32_t nfi_type = 0;
    uint32_t dtfi_type = 0;
    uint32_t pool_type = 0;
    uint32_t dont_negate_type = 0;
    uint32_t char_type = 0;
    uint32_t bool_type = 0;
    uint32_t sbyte_type = 0;
    uint32_t byte_type = 0;
    uint32_t int16_type = 0;
    uint32_t uint16_type = 0;
    uint32_t int32_type = 0;
    uint32_t uint32_type = 0;
    uint32_t int64_type = 0;
    uint32_t uint64_type = 0;

    // Virtual / constrained targets
    uint32_t obj_to_string = 0;
    uint32_t str_to_string = 0;
    uint32_t bool_to_string = 0;
    uint32_t char_to_string = 0;
    uint32_t char_iformattable_to_string = 0;
    uint32_t vsb_to_string = 0;
    uint32_t span_to_string = 0;
    uint32_t ros_to_string = 0;
    uint32_t char_try_format = 0;
    uint32_t int32_try_format = 0;
    uint32_t uint32_try_format = 0;
    uint32_t int64_try_format = 0;
    uint32_t uint64_try_format = 0;
    uint32_t ispan_try_format = 0;
    uint32_t iformattable_to_string = 0;
    uint32_t ifmt_get_format = 0;
    uint32_t culture_get_format = 0;
    uint32_t nfi_get_format = 0;
    uint32_t int16_op_eq = 0;
    uint32_t dont_negate_fn = 0;
    uint32_t format_invalid_str_fn = 0;
    uint32_t format_index_oor_fn = 0;

    std::map<uint32_t, strfmt_il::MethodNode> methods;
    struct MemberRefTarget {
        uint32_t method_token = 0;
        uint8_t elem_tag = 0; // 0xfe = inherit, else 3=char, 0x1c=object, 0xf0=tuple4
    };
    std::map<uint32_t, MemberRefTarget> member_ref_methods;
    std::map<uint32_t, std::string> constrained_refs;
    std::map<uint32_t, strfmt_il::InstSpec> method_specs;
    std::map<uint32_t, strfmt_il::FieldKind> fields;
    std::map<uint32_t, std::u16string> user_strings;
    struct TypeInfo {
        uint8_t var_kind = 0; // 1=!!0/!0, 2=!!1, 3=!!2, 4=ROS<char>, 5=Span<char>, 6=ROS<object>, 7=Tuple4, 8=DontNegate<short>
        uint32_t token = 0;
    };
    std::map<uint32_t, TypeInfo> type_specs;
    std::set<uint32_t> public_entries;
    size_t total_il_bytes = 0;

    const strfmt_il::MethodNode& node(uint32_t tok) const {
        const auto it = methods.find(tok);
        strfmt_il::require(it != methods.end(), "unbound string format CoreLib method");
        return it->second;
    }

    explicit Program(const Module& source, InterpHelpers helpers)
        : core(&source), interp(std::move(helpers)) {
        using namespace strfmt_il;
        require(known_corelib_sha(source.image), "unverified CoreLib for String.Format");
        require(interp.pool != nullptr, "missing ArrayPool CoreLib graph");
        for (uint8_t t : {uint8_t{8}, uint8_t{9}, uint8_t{10}, uint8_t{11}}) {
            require(interp.formatters[t] != nullptr, "missing numeric formatter CoreLib graph");
            require(interp.text_formatters[t] != nullptr, "missing numeric text formatter CoreLib graph");
        }
        const auto& t = source.tables;

        const auto find_type = [&](std::string_view ns, std::string_view name) -> uint32_t {
            uint32_t found = 0;
            for (uint32_t rid = 1; rid <= t.count(2); ++rid) {
                if (t.string(t.get(2, rid, 2)) == ns && t.string(t.get(2, rid, 1)) == name) {
                    require(!found, "ambiguous core type");
                    found = 0x02000000u | rid;
                }
            }
            require(found != 0, "missing core type");
            return found;
        };

        const auto find_nested = [&](uint32_t enclosing_td, std::string_view name) -> uint32_t {
            const uint32_t erow = enclosing_td & mask;
            uint32_t found = 0;
            for (uint32_t rid = 1; rid <= t.count(41); ++rid) {
                if (t.get(41, rid, 1) != erow) continue;
                const uint32_t nrow = t.get(41, rid, 0);
                if (t.string(t.get(2, nrow, 1)) == name) {
                    require(!found, "ambiguous core nested type");
                    found = 0x02000000u | nrow;
                }
            }
            require(found != 0, "missing core nested type");
            return found;
        };

        const auto find_method = [&](uint32_t owner_td, std::string_view name, const BytesVec& sig) -> uint32_t {
            const uint32_t row = owner_td & mask;
            const uint32_t first = t.get(2, row, 5);
            const uint32_t end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
            uint32_t found = 0;
            for (uint32_t mrid = first; mrid < end; ++mrid) {
                if (t.string(t.get(6, mrid, 3)) != name) continue;
                if (read_blob(source, 6, mrid, 4) != sig) continue;
                require(!found, "ambiguous core method");
                found = 0x06000000u | mrid;
            }
            require(found != 0, "missing core method");
            return found;
        };

        const auto bind_field = [&](uint32_t owner_td, std::string_view name, FieldKind kind, uint32_t req_flags = 0) {
            const uint32_t row = owner_td & mask;
            const uint32_t first = t.get(2, row, 4);
            const uint32_t end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
            uint32_t found = 0;
            for (uint32_t frid = first; frid < end; ++frid) {
                if (t.string(t.get(4, frid, 1)) != name) continue;
                if (req_flags) require((t.get(4, frid, 0) & req_flags) == req_flags, "unexpected core field flags");
                require(!found, "ambiguous core field");
                found = 0x04000000u | frid;
            }
            require(found != 0, "missing core field");
            fields[found] = kind;
        };

        // 1. Resolve CoreLib TypeDefs
        obj_type = find_type("System", "Object");
        string_type = find_type("System", "String");
        cf_type = find_type("System.Text", "CompositeFormat");
        vsb_type = find_type("System.Text", "ValueStringBuilder");
        dish_type = find_type("System.Runtime.CompilerServices", "DefaultInterpolatedStringHandler");
        span_type = find_type("System", "Span`1");
        ros_type = find_type("System", "ReadOnlySpan`1");
        list_type = find_type("System.Collections.Generic", "List`1");
        tuple4_type = find_type("System", "ValueTuple`4");
        two_objs_type = find_type("System", "TwoObjects");
        three_objs_type = find_type("System", "ThreeObjects");
        ifmt_type = find_type("System", "IFormatProvider");
        icust_type = find_type("System", "ICustomFormatter");
        iformattable_type = find_type("System", "IFormattable");
        ispan_fmt_type = find_type("System", "ISpanFormattable");
        culture_type = find_type("System.Globalization", "CultureInfo");
        nfi_type = find_type("System.Globalization", "NumberFormatInfo");
        dtfi_type = find_type("System.Globalization", "DateTimeFormatInfo");
        pool_type = find_type("System.Buffers", "ArrayPool`1");
        char_type = find_type("System", "Char");
        bool_type = find_type("System", "Boolean");
        sbyte_type = find_type("System", "SByte");
        byte_type = find_type("System", "Byte");
        int16_type = find_type("System", "Int16");
        uint16_type = find_type("System", "UInt16");
        int32_type = find_type("System", "Int32");
        uint32_type = find_type("System", "UInt32");
        int64_type = find_type("System", "Int64");
        uint64_type = find_type("System", "UInt64");

        const auto pid_type = find_type("", "<PrivateImplementationDetails>");
        const auto memext_type = find_type("System", "MemoryExtensions");
        const auto span_helpers_type = find_type("System", "SpanHelpers");
        dont_negate_type = find_nested(span_helpers_type, "DontNegate`1");
        const auto packed_type = find_type("System", "PackedSpanHelpers");
        const auto vec128_type = find_type("System.Runtime.Intrinsics", "Vector128");
        const auto vec_type = find_type("System.Numerics", "Vector");
        const auto rh_type = find_type("System.Runtime.CompilerServices", "RuntimeHelpers");
        const auto unsafe_type = find_type("System.Runtime.CompilerServices", "Unsafe");
        const auto mm_type = find_type("System.Runtime.InteropServices", "MemoryMarshal");
        const auto buffer_type = find_type("System", "Buffer");
        const auto array_type = find_type("System", "Array");
        const auto type_type = find_type("System", "Type");
        const auto rth_type = find_type("System", "RuntimeTypeHandle");
        const auto math_type = find_type("System", "Math");
        const auto throw_helper_type = find_type("System", "ThrowHelper");
        const auto ex_arg_type = find_type("System", "ExceptionArgument");
        const auto ex_res_type = find_type("System", "ExceptionResource");
        const auto sr_type = find_type("System", "SR");
        const auto ane_type = find_type("System", "ArgumentNullException");
        const auto fe_type = find_type("System", "FormatException");
        const auto in_attr_type = find_type("System.Runtime.InteropServices", "InAttribute");

        // 2. Verify CompositeFormat, ValueStringBuilder, DefaultInterpolatedStringHandler, String fields
        bind_field(cf_type, "_segments", FieldKind::CfSegments, 0x20u);
        bind_field(cf_type, "_literalLength", FieldKind::CfLiteralLength, 0x20u);
        bind_field(cf_type, "_formattedCount", FieldKind::CfFormattedCount, 0x20u);
        bind_field(cf_type, "_argsRequired", FieldKind::CfArgsRequired, 0x20u);
        bind_field(cf_type, "<Format>k__BackingField", FieldKind::CfFormat, 0x20u);
        bind_field(vsb_type, "_arrayToReturnToPool", FieldKind::VsbArray);
        bind_field(vsb_type, "_chars", FieldKind::VsbChars);
        bind_field(vsb_type, "_pos", FieldKind::VsbPos);
        bind_field(dish_type, "_provider", FieldKind::DishProvider);
        bind_field(dish_type, "_arrayToReturnToPool", FieldKind::DishArray);
        bind_field(dish_type, "_chars", FieldKind::DishChars);
        bind_field(dish_type, "_pos", FieldKind::DishPos);
        bind_field(dish_type, "_hasCustomFormatter", FieldKind::DishHasCustom);
        bind_field(string_type, "_firstChar", FieldKind::StringFirstChar);
        bind_field(string_type, "_stringLength", FieldKind::StringLength);
        bind_field(string_type, "Empty", FieldKind::StringEmpty);

        // 3. Build common signature fragments
        const auto sig_cf = concat({{0x12}, encode_td_coded(cf_type)});
        const auto sig_ifmt = concat({{0x12}, encode_td_coded(ifmt_type)});
        const auto sig_type = concat({{0x12}, encode_td_coded(type_type)});
        const auto sig_rth = concat({{0x11}, encode_td_coded(rth_type)});
        const auto sig_ex_arg = concat({{0x11}, encode_td_coded(ex_arg_type)});
        const auto sig_ex_res = concat({{0x11}, encode_td_coded(ex_res_type)});
        const auto sig_array = concat({{0x12}, encode_td_coded(array_type)});
        const auto sig_modreq_in = concat({{0x1f}, encode_td_coded(in_attr_type)});

        const auto sig_span_c = make_generic(0x11, span_type, {{3}});
        const auto sig_ros_c = make_generic(0x11, ros_type, {{3}});
        const auto sig_ros_o = make_generic(0x11, ros_type, {{0x1c}});
        const auto sig_span_t0 = make_generic(0x11, span_type, {{0x13, 0}});
        const auto sig_ros_t0 = make_generic(0x11, ros_type, {{0x13, 0}});
        const auto sig_span_m0 = make_generic(0x11, span_type, {{0x1e, 0}});
        const auto sig_ros_m0 = make_generic(0x11, ros_type, {{0x1e, 0}});
        const auto sig_ros_m1 = make_generic(0x11, ros_type, {{0x1e, 1}});
        const auto sig_tuple4 = make_generic(0x11, tuple4_type, {{0x0e}, {8}, {8}, {0x0e}});
        const auto sig_list_seg = make_generic(0x12, list_type, {sig_tuple4});
        const auto sig_pool_t0 = make_generic(0x12, pool_type, {{0x13, 0}});

        const auto bind_method = [&](uint32_t owner_td, std::string_view name, const BytesVec& sig,
                                     Service svc = Service::None, bool pub = false) -> uint32_t {
            const uint32_t tok = find_method(owner_td, name, sig);
            if (methods.count(tok)) {
                if (pub) public_entries.insert(tok);
                return tok;
            }
            const auto& m = source.image.methods.at((tok & mask) - 1);
            require(m.token == tok && source.owners.at(tok) == owner_td, "invalid core method owner");
            MethodNode node{};
            node.service = svc;
            node.instance = (m.calling_convention & 0x20u) != 0;
            node.arg_count = m.parameter_count + (node.instance ? 1u : 0u);
            node.is_ctor = (m.name == ".ctor");
            node.is_span_ctor = node.is_ctor && (owner_td == span_type || owner_td == ros_type);
            node.is_tuple4_ctor = node.is_ctor && owner_td == tuple4_type;
            node.is_list_ctor = node.is_ctor && owner_td == list_type;
            node.is_cf_ctor = node.is_ctor && owner_td == cf_type;
            size_t pos = 1;
            if (m.calling_convention & 0x10u) ++pos;
            ++pos;
            require(pos < sig.size(), "truncated core method signature");
            node.has_return = (sig[pos] != 1u);
            node.fn.method = &m;
            node.fn.owner = owner_td;
            node.fn.origin = &source.image;
            if (svc == Service::None) {
                require(m.rva && m.il_size && !m.has_sections, "expected ordinary core IL body");
                decode(source, node.fn);
                total_il_bytes += m.il_size;
            }
            methods.emplace(tok, std::move(node));
            if (pub) public_entries.insert(tok);
            return tok;
        };

        // 4. Bind all 18 public entry points (15 String.Format + 3 CompositeFormat)
        bind_method(string_type, "Format", {0, 2, 0x0e, 0x0e, 0x1c}, Service::None, true);
        bind_method(string_type, "Format", {0, 3, 0x0e, 0x0e, 0x1c, 0x1c}, Service::None, true);
        bind_method(string_type, "Format", {0, 4, 0x0e, 0x0e, 0x1c, 0x1c, 0x1c}, Service::None, true);
        bind_method(string_type, "Format", {0, 2, 0x0e, 0x0e, 0x1d, 0x1c}, Service::None, true);
        bind_method(string_type, "Format", concat({{0, 2, 0x0e, 0x0e}, sig_ros_o}), Service::None, true);
        bind_method(string_type, "Format", concat({{0, 3, 0x0e}, sig_ifmt, {0x0e, 0x1c}}), Service::None, true);
        bind_method(string_type, "Format", concat({{0, 4, 0x0e}, sig_ifmt, {0x0e, 0x1c, 0x1c}}), Service::None, true);
        bind_method(string_type, "Format", concat({{0, 5, 0x0e}, sig_ifmt, {0x0e, 0x1c, 0x1c, 0x1c}}), Service::None, true);
        bind_method(string_type, "Format", concat({{0, 3, 0x0e}, sig_ifmt, {0x0e, 0x1d, 0x1c}}), Service::None, true);
        bind_method(string_type, "Format", concat({{0, 3, 0x0e}, sig_ifmt, {0x0e}, sig_ros_o}), Service::None, true);

        bind_method(cf_type, "Parse", concat({{0, 1}, sig_cf, {0x0e}}), Service::None, true);
        bind_method(cf_type, "get_Format", {0x20, 0, 0x0e}, Service::None, true);
        bind_method(cf_type, "get_MinimumArgumentCount", {0x20, 0, 8}, Service::None, true);

        bind_method(string_type, "Format", concat({{0x10, 1, 3, 0x0e}, sig_ifmt, sig_cf, {0x1e, 0}}), Service::None, true);
        bind_method(string_type, "Format", concat({{0x10, 2, 4, 0x0e}, sig_ifmt, sig_cf, {0x1e, 0, 0x1e, 1}}), Service::None, true);
        bind_method(string_type, "Format", concat({{0x10, 3, 5, 0x0e}, sig_ifmt, sig_cf, {0x1e, 0, 0x1e, 1, 0x1e, 2}}), Service::None, true);
        bind_method(string_type, "Format", concat({{0, 3, 0x0e}, sig_ifmt, sig_cf, {0x1d, 0x1c}}), Service::None, true);
        bind_method(string_type, "Format", concat({{0, 3, 0x0e}, sig_ifmt, sig_cf, sig_ros_o}), Service::None, true);

        // 5. Internal String / CompositeFormat / TwoObjects / ThreeObjects / InlineArray helpers
        bind_method(obj_type, ".ctor", {0x20, 0, 1});
        obj_to_string = find_method(obj_type, "ToString", {0x20, 0, 0x0e});
        bind_method(string_type, "FormatHelper", concat({{0, 3, 0x0e}, sig_ifmt, {0x0e}, sig_ros_o}));
        bind_method(string_type, "Format", concat({{0x10, 3, 6, 0x0e}, sig_ifmt, sig_cf, {0x1e, 0, 0x1e, 1, 0x1e, 2}, sig_ros_o}));
        bind_method(cf_type, ".ctor", concat({{0x20, 2, 1, 0x0e, 0x1d}, sig_tuple4}));
        bind_method(cf_type, "ValidateNumberOfArgs", {0x20, 1, 1, 8});
        bind_method(cf_type, "TryParseLiterals", concat({{0, 4, 2}, sig_ros_c, sig_list_seg, {0x10, 8, 0x10}, sig_ex_res}));
        bind_method(cf_type, "<TryParseLiterals>g__TryMoveNext|12_0", concat({{0, 3, 2}, sig_ros_c, {0x10, 8, 0x10, 3}}));
        bind_method(two_objs_type, ".ctor", {0x20, 2, 1, 0x1c, 0x1c});
        bind_method(three_objs_type, ".ctor", {0x20, 3, 1, 0x1c, 0x1c, 0x1c});
        bind_method(pid_type, "InlineArrayAsReadOnlySpan", concat({{0x10, 2, 2}, sig_ros_m1, {0x10, 0x1e, 0, 8}}));
        bind_method(pid_type, "InlineArrayFirstElementRef", {0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0});
        bind_method(pid_type, "InlineArrayElementRef", {0x10, 2, 2, 0x10, 0x1e, 1, 0x10, 0x1e, 0, 8});

        // 6. ValueStringBuilder & DefaultInterpolatedStringHandler
        bind_method(vsb_type, ".ctor", concat({{0x20, 1, 1}, sig_span_c}));
        bind_method(vsb_type, "set_Length", {0x20, 1, 1, 8});
        bind_method(vsb_type, "EnsureCapacity", {0x20, 1, 1, 8});
        vsb_to_string = bind_method(vsb_type, "ToString", {0x20, 0, 0x0e});
        bind_method(vsb_type, "Append", {0x20, 1, 1, 3});
        bind_method(vsb_type, "Append", {0x20, 1, 1, 0x0e});
        bind_method(vsb_type, "AppendSlow", {0x20, 1, 1, 0x0e});
        bind_method(vsb_type, "Append", {0x20, 2, 1, 3, 8});
        bind_method(vsb_type, "Append", concat({{0x20, 1, 1}, sig_ros_c}));
        bind_method(vsb_type, "GrowAndAppend", {0x20, 1, 1, 3});
        bind_method(vsb_type, "Grow", {0x20, 1, 1, 8});
        bind_method(vsb_type, "Dispose", {0x20, 0, 1});
        bind_method(vsb_type, "AppendFormatHelper", concat({{0x20, 3, 1}, sig_ifmt, {0x0e}, sig_ros_o}));
        bind_method(vsb_type, "<AppendFormatHelper>g__MoveNext|0_0", {0, 2, 3, 0x0e, 0x10, 8});

        bind_method(dish_type, ".ctor", concat({{0x20, 4, 1, 8, 8}, sig_ifmt, sig_span_c}));
        bind_method(dish_type, "ToStringAndClear", {0x20, 0, 0x0e});
        bind_method(dish_type, "Clear", {0x20, 0, 1});
        bind_method(dish_type, "get_Text", concat({{0x20, 0}, sig_ros_c}));
        bind_method(dish_type, "AppendLiteral", {0x20, 1, 1, 0x0e});
        bind_method(dish_type, "AppendFormatted", {0x30, 1, 1, 1, 0x1e, 0});
        bind_method(dish_type, "AppendFormatted", {0x30, 1, 2, 1, 0x1e, 0, 0x0e});
        bind_method(dish_type, "AppendFormatted", {0x30, 1, 2, 1, 0x1e, 0, 8});
        bind_method(dish_type, "AppendFormatted", {0x30, 1, 3, 1, 0x1e, 0, 8, 0x0e});
        bind_method(dish_type, "AppendFormatted", concat({{0x20, 1, 1}, sig_ros_c}));
        bind_method(dish_type, "AppendFormatted", concat({{0x20, 3, 1}, sig_ros_c, {8, 0x0e}}));
        bind_method(dish_type, "AppendFormatted", {0x20, 1, 1, 0x0e});
        bind_method(dish_type, "AppendFormattedSlow", {0x20, 1, 1, 0x0e});
        bind_method(dish_type, "AppendFormatted", {0x20, 3, 1, 0x0e, 8, 0x0e});
        bind_method(dish_type, "AppendFormatted", {0x20, 3, 1, 0x1c, 8, 0x0e});
        bind_method(dish_type, "HasCustomFormatter", concat({{0, 1, 2}, sig_ifmt}));
        bind_method(dish_type, "AppendOrInsertAlignmentIfNeeded", {0x20, 2, 1, 8, 8});
        bind_method(dish_type, "EnsureCapacityForAdditionalChars", {0x20, 1, 1, 8});
        bind_method(dish_type, "GrowThenCopyString", {0x20, 1, 1, 0x0e});
        bind_method(dish_type, "GrowThenCopySpan", concat({{0x20, 1, 1}, sig_ros_c}));
        bind_method(dish_type, "Grow", {0x20, 1, 1, 8});
        bind_method(dish_type, "Grow", {0x20, 0, 1});
        bind_method(dish_type, "GrowCore", {0x20, 1, 1, 9});

        // 7. List<T>, ValueTuple<4>, Span<T>, ReadOnlySpan<T>, ArrayPool<T>
        bind_method(list_type, ".ctor", {0x20, 0, 1});
        bind_method(list_type, "set_Capacity", {0x20, 1, 1, 8});
        bind_method(list_type, "Add", {0x20, 1, 1, 0x13, 0});
        bind_method(list_type, "AddWithResize", {0x20, 1, 1, 0x13, 0});
        bind_method(list_type, "Grow", {0x20, 1, 1, 8});
        bind_method(list_type, "GetNewCapacity", {0x20, 1, 8, 8});
        bind_method(list_type, "ToArray", {0x20, 0, 0x1d, 0x13, 0});
        bind_method(tuple4_type, ".ctor", {0x20, 4, 1, 0x13, 0, 0x13, 1, 0x13, 2, 0x13, 3});

        bind_method(span_type, ".ctor", {0x20, 1, 1, 0x1d, 0x13, 0});
        bind_method(span_type, ".ctor", {0x20, 2, 1, 0x0f, 1, 8});
        bind_method(span_type, ".ctor", {0x20, 2, 1, 0x10, 0x13, 0, 8});
        bind_method(span_type, "get_Item", {0x20, 1, 0x10, 0x13, 0, 8});
        bind_method(span_type, "get_Length", {0x20, 0, 8});
        bind_method(span_type, "get_IsEmpty", {0x20, 0, 2});
        bind_method(span_type, "Fill", {0x20, 1, 1, 0x13, 0});
        bind_method(span_type, "CopyTo", concat({{0x20, 1, 1}, sig_span_t0}));
        bind_method(span_type, "TryCopyTo", concat({{0x20, 1, 2}, sig_span_t0}));
        bind_method(span_type, "op_Implicit", concat({{0, 1}, sig_span_t0, {0x1d, 0x13, 0}}));
        bind_method(span_type, "op_Implicit", concat({{0, 1}, sig_ros_t0, sig_span_t0}));
        span_to_string = bind_method(span_type, "ToString", {0x20, 0, 0x0e});
        bind_method(span_type, "Slice", concat({{0x20, 1}, sig_span_t0, {8}}));
        bind_method(span_type, "Slice", concat({{0x20, 2}, sig_span_t0, {8, 8}}));

        bind_method(ros_type, ".ctor", {0x20, 1, 1, 0x1d, 0x13, 0});
        bind_method(ros_type, ".ctor", {0x20, 2, 1, 0x0f, 1, 8});
        bind_method(ros_type, ".ctor", {0x20, 1, 1, 0x10, 0x13, 0});
        bind_method(ros_type, ".ctor", {0x20, 2, 1, 0x10, 0x13, 0, 8});
        bind_method(ros_type, "get_Item", concat({{0x20, 1}, sig_modreq_in, {0x10, 0x13, 0, 8}}));
        bind_method(ros_type, "get_Length", {0x20, 0, 8});
        bind_method(ros_type, "get_IsEmpty", {0x20, 0, 2});
        bind_method(ros_type, "op_Implicit", concat({{0, 1}, sig_ros_t0, {0x1d, 0x13, 0}}));
        bind_method(ros_type, "CopyTo", concat({{0x20, 1, 1}, sig_span_t0}));
        bind_method(ros_type, "TryCopyTo", concat({{0x20, 1, 2}, sig_span_t0}));
        ros_to_string = bind_method(ros_type, "ToString", {0x20, 0, 0x0e});
        bind_method(ros_type, "Slice", concat({{0x20, 1}, sig_ros_t0, {8}}));
        bind_method(ros_type, "Slice", concat({{0x20, 2}, sig_ros_t0, {8, 8}}));

        bind_method(pool_type, "get_Shared", concat({{0, 0}, sig_pool_t0}), Service::ArrayPoolGetShared);
        bind_method(pool_type, "Rent", {0x20, 1, 0x1d, 0x13, 0, 8}, Service::ArrayPoolRent);
        bind_method(pool_type, "Return", {0x20, 2, 1, 0x1d, 0x13, 0, 2}, Service::ArrayPoolReturn);

        // 8. String, Char, Boolean, CultureInfo/NumberFormatInfo, Math, MemoryExtensions, SpanHelpers
        bind_method(string_type, "GetRawStringData", {0x20, 0, 0x10, 3});
        bind_method(string_type, "get_Length", {0x20, 0, 8});
        bind_method(string_type, "get_Chars", {0x20, 1, 3, 8});
        bind_method(string_type, "TryCopyTo", concat({{0x20, 1, 2}, sig_span_c}));
        bind_method(string_type, "CopyTo", concat({{0x20, 1, 1}, sig_span_c}));
        str_to_string = bind_method(string_type, "ToString", {0x20, 0, 0x0e});
        bind_method(string_type, "CreateFromChar", {0, 1, 0x0e, 3});
        bind_method(string_type, "FastAllocateString", {0, 1, 0x0e, 0x18}, Service::StringFastAllocate);
        bind_method(string_type, ".ctor", concat({{0x20, 1, 1}, sig_ros_c}), Service::StringFromSpan);

        bind_method(char_type, "IsAsciiDigit", {0, 1, 2, 3});
        bind_method(char_type, "IsBetween", {0, 3, 2, 3, 3, 3});
        char_to_string = bind_method(char_type, "ToString", {0x20, 0, 0x0e});
        bind_method(char_type, "ToString", {0, 1, 0x0e, 3});
        bind_method(char_type, "ToString", concat({{0x20, 1, 0x0e}, sig_ifmt}));
        char_iformattable_to_string = bind_method(char_type, "System.IFormattable.ToString",
                                                  concat({{0x20, 2, 0x0e, 0x0e}, sig_ifmt}));
        char_try_format = bind_method(char_type, "System.ISpanFormattable.TryFormat",
                                      concat({{0x20, 4, 2}, sig_span_c, {0x10, 8}, sig_ros_c, sig_ifmt}));
        bool_to_string = bind_method(bool_type, "ToString", {0x20, 0, 0x0e});
        int16_op_eq = bind_method(int16_type,
            "System.Numerics.IEqualityOperators<System.Int16,System.Int16,System.Boolean>.op_Equality", {0, 2, 2, 6, 6});
        int32_try_format = find_method(int32_type, "TryFormat", concat({{0x20, 4, 2}, sig_span_c, {0x10, 8}, sig_ros_c, sig_ifmt}));
        uint32_try_format = find_method(uint32_type, "TryFormat", concat({{0x20, 4, 2}, sig_span_c, {0x10, 8}, sig_ros_c, sig_ifmt}));
        int64_try_format = find_method(int64_type, "TryFormat", concat({{0x20, 4, 2}, sig_span_c, {0x10, 8}, sig_ros_c, sig_ifmt}));
        uint64_try_format = find_method(uint64_type, "TryFormat", concat({{0x20, 4, 2}, sig_span_c, {0x10, 8}, sig_ros_c, sig_ifmt}));
        ispan_try_format = find_method(ispan_fmt_type, "TryFormat", concat({{0x20, 4, 2}, sig_span_c, {0x10, 8}, sig_ros_c, sig_ifmt}));
        iformattable_to_string = find_method(iformattable_type, "ToString", concat({{0x20, 2, 0x0e, 0x0e}, sig_ifmt}));
        ifmt_get_format = find_method(ifmt_type, "GetFormat", concat({{0x20, 1, 0x1c}, sig_type}));
        culture_get_format = bind_method(culture_type, "GetFormat", concat({{0x20, 1, 0x1c}, sig_type}));
        nfi_get_format = bind_method(nfi_type, "GetFormat", concat({{0x20, 1, 0x1c}, sig_type}));

        bind_method(math_type, "Max", {0, 2, 8, 8, 8});
        bind_method(math_type, "Max", {0, 2, 9, 9, 9});
        bind_method(math_type, "Min", {0, 2, 9, 9, 9});
        bind_method(math_type, "Clamp", {0, 3, 9, 9, 9, 9});

        bind_method(memext_type, "AsSpan", concat({{0, 1}, sig_ros_c, {0x0e}}));
        bind_method(memext_type, "AsSpan", concat({{0, 2}, sig_ros_c, {0x0e, 8}}));
        bind_method(memext_type, "AsSpan", concat({{0, 3}, sig_ros_c, {0x0e, 8, 8}}));
        bind_method(memext_type, "IndexOfAny", concat({{0x10, 1, 3, 8}, sig_ros_m0, {0x1e, 0, 0x1e, 0}}));
        bind_method(span_helpers_type, "IndexOfAnyValueType", {0x10, 1, 4, 8, 0x10, 0x1e, 0, 0x1e, 0, 0x1e, 0, 8});
        bind_method(span_helpers_type, "IndexOfAnyValueType", {0x10, 2, 4, 8, 0x10, 0x1e, 0, 0x1e, 0, 0x1e, 0, 8});
        bind_method(span_helpers_type, "NonPackedIndexOfAnyValueType", {0x10, 2, 4, 8, 0x10, 0x1e, 0, 0x1e, 0, 0x1e, 0, 8});
        bind_method(span_helpers_type, "Fill", {0x10, 1, 3, 1, 0x10, 0x1e, 0, 0x19, 0x1e, 0});
        dont_negate_fn = bind_method(dont_negate_type, "NegateIfNeeded", {0, 1, 2, 2});

        // 9. Audited intrinsic services & ThrowHelper / SR / Exceptions
        bind_method(packed_type, "get_PackedIndexOfIsSupported", {0, 0, 2}, Service::ReturnFalse);
        bind_method(vec128_type, "get_IsHardwareAccelerated", {0, 0, 2}, Service::ReturnFalse);
        bind_method(vec_type, "get_IsHardwareAccelerated", {0, 0, 2}, Service::ReturnFalse);
        bind_method(rh_type, "IsBitwiseEquatable", {0x10, 1, 0, 2}, Service::RuntimeHelpersBitwiseEquatable);
        bind_method(rh_type, "IsReferenceOrContainsReferences", {0x10, 1, 0, 2}, Service::RuntimeHelpersIsRefOrContainsRef);
        bind_method(mm_type, "GetReference", concat({{0x10, 1, 1, 0x10, 0x1e, 0}, sig_span_m0}));
        bind_method(mm_type, "GetReference", concat({{0x10, 1, 1, 0x10, 0x1e, 0}, sig_ros_m0}));
        bind_method(mm_type, "CreateReadOnlySpan", concat({{0x10, 1, 2}, sig_ros_m0, {0x10, 0x1e, 0, 8}}));
        bind_method(mm_type, "GetArrayDataReference", {0x10, 1, 1, 0x10, 0x1e, 0, 0x1d, 0x1e, 0}, Service::MemoryMarshalGetArrayDataRef);
        bind_method(unsafe_type, "As", {0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0}, Service::UnsafeAs);
        bind_method(unsafe_type, "AsRef", {0x10, 1, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 0}, Service::UnsafeAsRef);
        bind_method(unsafe_type, "Add", {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8}, Service::UnsafeAdd);
        bind_method(unsafe_type, "Add", {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18}, Service::UnsafeAdd);
        bind_method(unsafe_type, "Add", {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}, Service::UnsafeAdd);
        bind_method(unsafe_type, "BitCast", {0x10, 2, 1, 0x1e, 1, 0x1e, 0}, Service::UnsafeBitCast);
        bind_method(buffer_type, "Memmove", {0x10, 1, 3, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}, Service::BufferMemmove);
        bind_method(array_type, "Copy", concat({{0, 3, 1}, sig_array, sig_array, {8}}), Service::ArrayCopy);
        bind_method(type_type, "GetTypeFromHandle", concat({{0, 1}, sig_type, sig_rth}), Service::TypeGetTypeFromHandle);
        bind_method(type_type, "op_Equality", concat({{0, 2, 2}, sig_type, sig_type}), Service::TypeOpEquality);
        bind_method(type_type, "op_Inequality", concat({{0, 2, 2}, sig_type, sig_type}), Service::TypeOpInequality);
        bind_method(type_type, "get_IsValueType", {0x20, 0, 2}, Service::TypeGetIsValueType);
        bind_method(type_type, "get_IsEnum", {0x20, 0, 2}, Service::TypeGetIsEnum);
        bind_method(obj_type, "GetType", concat({{0x20, 0}, sig_type}), Service::ObjectGetType);

        format_invalid_str_fn = bind_method(throw_helper_type, "ThrowFormatInvalidString", concat({{0, 2, 1, 8}, sig_ex_res}));
        format_index_oor_fn = bind_method(throw_helper_type, "ThrowFormatIndexOutOfRange", {0, 0, 1});
        bind_method(throw_helper_type, "GetResourceString", concat({{0, 1, 0x0e}, sig_ex_res}));
        bind_method(throw_helper_type, "ThrowIndexOutOfRangeException", {0, 0, 1}, Service::ThrowIndexOutOfRange);
        bind_method(throw_helper_type, "ThrowArgumentOutOfRangeException", {0, 0, 1}, Service::ThrowArgOutOfRange);
        bind_method(throw_helper_type, "ThrowArgumentOutOfRangeException", concat({{0, 1, 1}, sig_ex_arg}), Service::ThrowArgOutOfRange);
        bind_method(throw_helper_type, "ThrowArgumentOutOfRangeException", concat({{0, 2, 1}, sig_ex_arg, sig_ex_res}), Service::ThrowArgOutOfRange);
        bind_method(throw_helper_type, "ThrowArgumentException_DestinationTooShort", {0, 0, 1}, Service::ThrowDestTooShort);
        bind_method(ane_type, "ThrowIfNull", {0, 2, 1, 0x1c, 0x0e});
        bind_method(ane_type, "Throw", {0, 1, 1, 0x0e});
        bind_method(ane_type, ".ctor", {0x20, 1, 1, 0x0e}, Service::ArgNullCtor1);
        bind_method(fe_type, ".ctor", {0x20, 1, 1, 0x0e}, Service::FormatCtor1);

        bind_method(sr_type, "get_Format_InvalidStringWithOffsetAndReason", {0, 0, 0x0e});
        bind_method(sr_type, "get_Format_IndexOutOfRange", {0, 0, 0x0e});
        bind_method(sr_type, "get_Format_UnexpectedClosingBrace", {0, 0, 0x0e});
        bind_method(sr_type, "get_Format_UnclosedFormatItem", {0, 0, 0x0e});
        bind_method(sr_type, "get_Format_ExpectedAsciiDigit", {0, 0, 0x0e});
        bind_method(sr_type, "UsingResourceKeys", {0, 0, 2}, Service::ReturnFalse);
        bind_method(sr_type, "GetResourceString", {0, 1, 0x0e, 0x0e}, Service::SrInternalGetResourceString);
        bind_method(sr_type, "Format", {0, 2, 0x0e, 0x0e, 0x1c});
        bind_method(sr_type, "Format", {0, 3, 0x0e, 0x0e, 0x1c, 0x1c});

        // 10. Pre-resolve UserStrings, TypeSpecs, MemberRefs, MethodSpecs across all decoded bodies
        const metadata::UserStringHeap us_heap(source.pe);
        const auto dn_short = make_generic(0x11, dont_negate_type, {{6}});

        const auto parse_type_spec = [&](uint32_t ts_tok) {
            if ((ts_tok >> 24) != 27 || type_specs.count(ts_tok)) return;
            const auto blob = read_blob(source, 27, ts_tok & mask, 0);
            TypeInfo info{};
            if ((blob == BytesVec{0x1e, 0}) || (blob == BytesVec{0x13, 0})) info.var_kind = 1;
            else if (blob == BytesVec{0x1e, 1}) info.var_kind = 2;
            else if (blob == BytesVec{0x1e, 2}) info.var_kind = 3;
            else if (blob == sig_ros_c || blob == sig_ros_t0) info.var_kind = 4;
            else if (blob == sig_span_c || blob == sig_span_t0) info.var_kind = 5;
            else if (blob == sig_ros_o) info.var_kind = 6;
            else if (blob == sig_tuple4) info.var_kind = 7;
            else if (blob == dn_short) info.var_kind = 8;
            else info.token = ts_tok;
            type_specs.emplace(ts_tok, info);
        };

        const auto parse_generic_arg = [&](const BytesVec& b, size_t& pos) -> uint8_t {
            if (pos >= b.size()) return 0;
            const uint8_t tag = b[pos++];
            if (tag == 0x1e) {
                const uint8_t idx = pos < b.size() ? b[pos++] : 0;
                return idx == 0 ? 0xfdu : idx == 1 ? 0xfeu : idx == 2 ? 0xffu : 0u;
            }
            if (tag == 0x13) {
                if (pos < b.size()) ++pos;
                return 0xfcu;
            }
            if (tag == 0x11 || tag == 0x12) {
                uint32_t coded = 0;
                const uint8_t first = b[pos++];
                if (first < 0x80u) coded = first;
                else if (first < 0xc0u && pos < b.size()) coded = ((first & 0x3fu) << 8) | b[pos++];
                else if (pos + 2 < b.size()) {
                    coded = ((first & 0x1fu) << 24) | (b[pos] << 16) | (b[pos + 1] << 8) | b[pos + 2];
                    pos += 3;
                }
                const uint32_t td = (coded & 3u) == 0 ? (0x02000000u | (coded >> 2)) : 0u;
                if (td == two_objs_type) return 0xf2u;
                if (td == three_objs_type) return 0xf3u;
                return 0x1cu;
            }
            if (tag == 0x15) {
                if (pos >= b.size()) return 0;
                ++pos; // 0x11 or 0x12
                uint32_t coded = 0;
                const uint8_t first = b[pos++];
                if (first < 0x80u) coded = first;
                else if (first < 0xc0u && pos < b.size()) coded = ((first & 0x3fu) << 8) | b[pos++];
                else if (pos + 2 < b.size()) {
                    coded = ((first & 0x1fu) << 24) | (b[pos] << 16) | (b[pos + 1] << 8) | b[pos + 2];
                    pos += 3;
                }
                const uint32_t td = (coded & 3u) == 0 ? (0x02000000u | (coded >> 2)) : 0u;
                const uint8_t argc = pos < b.size() ? b[pos++] : 0;
                for (uint8_t k = 0; k < argc && pos < b.size(); ++k) {
                    const uint8_t a = b[pos++];
                    if (a == 0x1e || a == 0x13) { if (pos < b.size()) ++pos; }
                }
                if (td == dont_negate_type) return 0xf4u;
                return 0;
            }
            return tag;
        };

        const auto resolve_member_ref = [&](uint32_t mr_tok, bool constrained) {
            if ((mr_tok >> 24) != 10) return;
            const auto rid = mr_tok & mask;
            const auto parent = t.get(10, rid, 0);
            const auto name = t.string(t.get(10, rid, 1));
            const auto sig = read_blob(source, 10, rid, 2);
            if (!sig.empty() && sig[0] == 0x06) {
                if (fields.count(mr_tok)) return;
                if (name == "_reference") fields[mr_tok] = FieldKind::SpanRef;
                else if (name == "_length") fields[mr_tok] = FieldKind::SpanLen;
                else if (name == "Item1") fields[mr_tok] = FieldKind::TupleItem1;
                else if (name == "Item2") fields[mr_tok] = FieldKind::TupleItem2;
                else if (name == "Item3") fields[mr_tok] = FieldKind::TupleItem3;
                else if (name == "Item4") fields[mr_tok] = FieldKind::TupleItem4;
                else if (name == "_items") fields[mr_tok] = FieldKind::ListItems;
                else if (name == "_size") fields[mr_tok] = FieldKind::ListSize;
                else if (name == "_version") fields[mr_tok] = FieldKind::ListVersion;
                else if (name == "s_emptyArray") fields[mr_tok] = FieldKind::ListEmptyArray;
                return;
            }
            if (constrained) {
                constrained_refs.emplace(mr_tok, std::string(name));
                return;
            }
            if (member_ref_methods.count(mr_tok)) return;
            if ((parent & 7u) != 4u) return;
            const auto ts_blob = read_blob(source, 27, parent >> 3, 0);
            if (ts_blob.size() < 4 || ts_blob[0] != 0x15) return;
            size_t pos = 2;
            uint32_t coded = 0;
            const uint8_t first = ts_blob[pos++];
            if (first < 0x80u) coded = first;
            else if (first < 0xc0u && pos < ts_blob.size()) coded = ((first & 0x3fu) << 8) | ts_blob[pos++];
            const uint32_t owner_td = (coded & 3u) == 0 ? (0x02000000u | (coded >> 2)) : 0u;
            if (owner_td != span_type && owner_td != ros_type && owner_td != tuple4_type &&
                owner_td != list_type && owner_td != pool_type) return;
            uint8_t mr_elem = 0;
            if ((owner_td == span_type || owner_td == ros_type) && pos + 1 < ts_blob.size()) {
                const uint8_t argc = ts_blob[pos++];
                if (argc == 1) {
                    const uint8_t a = ts_blob[pos++];
                    mr_elem = (a == 0x1e || a == 0x13) ? 0xfcu : a;
                }
            }
            const auto orow = owner_td & mask;
            const auto mfirst = t.get(2, orow, 5);
            const auto mend = orow == t.count(2) ? t.count(6) + 1 : t.get(2, orow + 1, 5);
            for (uint32_t mrid = mfirst; mrid < mend; ++mrid) {
                if (t.string(t.get(6, mrid, 3)) == name && read_blob(source, 6, mrid, 4) == sig) {
                    const auto md = 0x06000000u | mrid;
                    if (methods.count(md)) member_ref_methods.emplace(mr_tok, MemberRefTarget{md, mr_elem});
                    return;
                }
            }
        };

        const auto resolve_method_spec = [&](uint32_t ms_tok, bool constrained) {
            if ((ms_tok >> 24) != 43 || method_specs.count(ms_tok)) return;
            const auto rid = ms_tok & mask;
            const auto coded = t.get(43, rid, 0);
            const auto spec_blob = read_blob(source, 43, rid, 1);
            require(spec_blob.size() >= 3 && spec_blob[0] == 0x0au, "invalid core MethodSpec");
            InstSpec spec{};
            spec.count = spec_blob[1];
            size_t pos = 2;
            for (uint8_t k = 0; k < spec.count && k < 3; ++k) spec.args[k] = parse_generic_arg(spec_blob, pos);
            if ((coded & 1u) == 0) {
                const uint32_t md = 0x06000000u | (coded >> 1);
                if (methods.count(md)) {
                    spec.method_token = md;
                    method_specs.emplace(ms_tok, spec);
                }
            } else if (constrained) {
                const uint32_t mr = 0x0a000000u | (coded >> 1);
                resolve_member_ref(mr, true);
                spec.method_token = mr;
                method_specs.emplace(ms_tok, spec);
            }
        };

        for (const auto& [mtok, mnode] : methods) {
            (void)mtok;
            for (const auto& ins : mnode.fn.code) {
                if (ins.constraint) parse_type_spec(ins.constraint);
                if (ins.op == 0x72) {
                    if (!user_strings.count(ins.operand)) {
                        user_strings.emplace(ins.operand,
                            us_heap.read_with_control_flags(ins.operand, mnode.fn.method->il_offset + ins.il, 4096));
                    }
                } else if (ins.op == 0xd0 || ins.op == 0x71 || ins.op == 0x81 || ins.op == 0x8c ||
                           ins.op == 0x8d || ins.op == 0xa3 || ins.op == 0xa4 || ins.op == 0xa5 ||
                           ins.op == 0xfe15 || ins.op == 0xfe1c) {
                    parse_type_spec(ins.operand);
                } else if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d || ins.op == 0x7e) {
                    resolve_member_ref(ins.operand, false);
                } else if (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) {
                    const bool is_constrained = (ins.constraint != 0);
                    if ((ins.operand >> 24) == 10) resolve_member_ref(ins.operand, is_constrained);
                    else if ((ins.operand >> 24) == 43) resolve_method_spec(ins.operand, is_constrained);
                }
            }
        }
    }
};
