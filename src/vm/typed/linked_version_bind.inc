// Included by linked_version.inc (compiled via linked_resource.cpp).
// Binds and verifies all .NET 10.0.14 CoreLib IL methods reachable from System.Version.

namespace version_il {

constexpr uint32_t mask = 0x00ffffffu;
constexpr uint8_t tag_dont_negate = 0x80u;
constexpr uint8_t tag_negate = 0x81u;

inline void require(bool condition, const char* reason) {
    if (!condition) throw metadata::ParseError{5, 0, reason};
}

inline void check_core_image(const Module& core) {
    constexpr std::string_view hash = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
    constexpr auto hex = "0123456789abcdef";
    require(linked_core_module(core), "invalid version implementation");
    size_t i = 0;
    for (const auto b : core.image.sha256) {
        require(hash[i++] == hex[b >> 4] && hash[i++] == hex[b & 15], "unverified version layout");
    }
}

using BytesVec = std::vector<uint8_t>;

inline BytesVec read_blob(const Module& core, uint32_t table, uint32_t row, uint32_t col) {
    const auto r = core.tables.blob(core.tables.get(table, row, col));
    const auto* p = core.image.bytes.data() + r.offset;
    return BytesVec(p, p + r.size);
}

inline uint32_t find_type(const Module& core, std::string_view ns, std::string_view name, uint32_t enclosing = 0) {
    const auto& t = core.tables;
    uint32_t found = 0;
    for (uint32_t row = 1; row <= t.count(2); ++row) {
        const auto token = 0x02000000u | row;
        const auto cls = core.classes.find(token);
        if (cls == core.classes.end() || cls->second.enclosing != enclosing) continue;
        if (t.string(t.get(2, row, 1)) == name && t.string(t.get(2, row, 2)) == ns) {
            require(!found, "ambiguous version core type");
            found = token;
        }
    }
    require(found != 0, "missing version core type");
    return found;
}

inline void encode_compressed_uint(BytesVec& out, uint32_t value) {
    if (value < 0x80u) {
        out.push_back(static_cast<uint8_t>(value));
    } else if (value < 0x4000u) {
        out.push_back(static_cast<uint8_t>(0x80u | (value >> 8)));
        out.push_back(static_cast<uint8_t>(value & 0xffu));
    } else {
        out.push_back(static_cast<uint8_t>(0xc0u | (value >> 24)));
        out.push_back(static_cast<uint8_t>((value >> 16) & 0xffu));
        out.push_back(static_cast<uint8_t>((value >> 8) & 0xffu));
        out.push_back(static_cast<uint8_t>(value & 0xffu));
    }
}

inline void append_typedef_coded(BytesVec& out, uint32_t type_def) {
    encode_compressed_uint(out, (type_def & mask) << 2);
}

enum class Service : uint8_t {
    None,
    StringFromSpan,
    UnsafeAs,
    UnsafeAdd,
    UnsafeBitCast,
    UnsafeCopyBlockUnaligned,
    RuntimeHelpersBitwiseEquatable,
    RuntimeHelpersIsRefOrContainsRef,
    RuntimeHelpersCreateSpan,
    ReturnFalse,
    TypeGetTypeFromHandle,
    TypeOpEquality,
    SrGetResourceString,
    SrFormat1,
    SrFormat2,
    ArgOutOfRangeCtor3,
    ArgNullCtor1,
    ArgCtor2,
    FormatCtor1,
    OverflowCtor1,
    Utf8IsValid,
    EncodingGetUtf8,
    EncodingGetString,
};

enum class FieldKind : uint8_t {
    None,
    VersionMajor,
    VersionMinor,
    VersionBuild,
    VersionRevision,
    SpanRef,
    SpanLen,
    TupleItem1,
    TupleItem2,
    NumberFormatInvariantInfo,
    NumberFormatHasInvariantSigns,
    CultureInvariant,
    StringFirstChar,
    StringLength,
    RvaCountDigits,
    RvaLog2DeBruijn,
    RvaTwoDigitsBytes,
};

struct MethodNode {
    Function fn;
    Service service = Service::None;
    uint32_t arg_count = 0; // including `this` if instance
    bool has_return = false;
    bool instance = false;
    bool is_ctor = false;
    bool is_version_ctor = false;
    bool is_span_ctor = false;
    bool is_tuple_ctor = false;
};

inline uint8_t elem_size_bytes(uint8_t tag) {
    switch (tag) {
    case 2: case 4: case 5: return 1;
    case 3: case 6: case 7: return 2;
    case 8: case 9: case 12: return 4;
    case 10: case 11: case 13: return 8;
    default: return 0;
    }
}

struct InstSpec {
    uint32_t method_token = 0;
    uint8_t arg0 = 0; // 0 = none, 0xfe = inherit caller t0, 0xff = inherit caller t1, else concrete tag
    uint8_t arg1 = 0;
};

}  // namespace version_il

struct LinkedVersion::Program {
    const Module* core = nullptr;
    uint32_t version_type = 0;
    uint32_t first_version_field = 0;
    uint32_t span_type = 0;
    uint32_t ros_type = 0;
    uint32_t tuple2_type = 0;
    uint32_t dont_negate_type = 0;
    uint32_t negate_type = 0;
    uint32_t char_type = 0;
    uint32_t byte_type = 0;
    uint32_t int16_type = 0;
    uint32_t int32_type = 0;
    uint32_t uint32_type = 0;
    uint32_t int64_type = 0;
    uint32_t bool_type = 0;

    // Specific resolved MethodDef tokens for constrained dispatch
    uint32_t char_cast_from_char = 0;
    uint32_t char_cast_from_uint = 0;
    uint32_t char_cast_to_u32 = 0;
    uint32_t byte_cast_from_char = 0;
    uint32_t byte_cast_from_uint = 0;
    uint32_t byte_cast_to_u32 = 0;
    uint32_t byte_op_eq = 0;
    uint32_t int16_op_eq = 0;
    uint32_t int32_is_neg = 0;
    uint32_t int32_is_signed = 0;
    uint32_t int32_max_digits = 0;
    uint32_t int32_max_div10 = 0;
    uint32_t int32_overflow_msg = 0;
    uint32_t int32_gt_unsigned = 0;
    uint32_t int32_mul10 = 0;
    uint32_t int32_zero = 0;
    uint32_t int32_one = 0;
    uint32_t int32_max_val = 0;
    uint32_t int32_op_add = 0;
    uint32_t int32_op_gt = 0;
    uint32_t int32_op_eq = 0;
    uint32_t int32_op_neg = 0;
    uint32_t int32_create_trunc = 0;
    uint32_t uint32_try_conv_to_trunc = 0;
    uint32_t dont_negate_fn = 0;
    uint32_t negate_fn = 0;
    uint32_t span_to_string = 0;
    uint32_t ros_to_string = 0;
    uint32_t ver_equals_obj_tok = 0;
    uint32_t ver_get_hash_tok = 0;
    uint32_t ver_tostring_0_tok = 0;

    // All bound methods (MethodDef token -> MethodNode)
    std::map<uint32_t, version_il::MethodNode> methods;
    // MemberRef -> MethodDef + concrete span element tag (0xfe = inherit caller t0)
    struct MemberRefTarget {
        uint32_t method_token = 0;
        uint8_t elem_tag = 0;
    };
    std::map<uint32_t, MemberRefTarget> member_ref_methods;
    // MemberRef -> constrained dispatch tag name/signature info
    struct ConstrainedRef {
        std::string name;
        uint8_t param0_tag = 0;
    };
    std::map<uint32_t, ConstrainedRef> constrained_refs;
    // MethodSpec -> InstSpec
    std::map<uint32_t, version_il::InstSpec> method_specs;
    // FieldDef / MemberRef -> FieldKind
    std::map<uint32_t, version_il::FieldKind> fields;
    // UserString token -> decoded u16string
    std::map<uint32_t, std::u16string> user_strings;
    // TypeSpec token -> element / generic-var descriptor (0xfe = !!0/!0, 0xff = !!1, else concrete TypeDef token or elem tag)
    struct TypeTokenInfo {
        uint8_t var_kind = 0; // 0 = concrete typedef/spec, 1 = !0 / !!0, 2 = !!1, 3 = DontNegate<short>, 4 = Span<char>, 5 = ROS<char>, 6 = Span<byte>, 7 = ROS<byte>, 8 = Span<!!0>, 9 = ROS<!!0>
        uint32_t concrete_token = 0;
        uint8_t elem_tag = 0;
    };
    std::map<uint32_t, TypeTokenInfo> type_specs;

    // RVA static data blobs
    std::vector<uint8_t> rva_count_digits;
    std::vector<uint8_t> rva_log2_debruijn;
    std::vector<uint8_t> rva_two_digits_bytes;
    uint32_t count_digits_field = 0;
    uint32_t log2_debruijn_field = 0;
    uint32_t two_digits_bytes_field = 0;

    // Allowed public entry MethodDef tokens on System.Version
    std::set<uint32_t> public_entries;
    size_t total_il_bytes = 0;

    const version_il::MethodNode& node(uint32_t token) const {
        const auto it = methods.find(token);
        version_il::require(it != methods.end(), "unbound version core method");
        return it->second;
    }

    uint32_t primitive_typedef(uint8_t tag) const {
        switch (tag) {
        case 2: return bool_type;
        case 3: return char_type;
        case 5: return byte_type;
        case 6: return int16_type;
        case 8: return int32_type;
        case 9: return uint32_type;
        case 10: return int64_type;
        default: return 0;
        }
    }

    explicit Program(const Module& source) : core(&source) {
        using namespace version_il;
        check_core_image(source);
        const auto& t = source.tables;

        // 1. Verify System.Version layout
        version_type = find_type(source, "System", "Version");
        const auto vrow = version_type & mask;
        const auto& vcls = source.classes.at(version_type);
        const auto obj_type = find_type(source, "System", "Object");
        require(vcls.sealed && !vcls.value_type && !vcls.generic && !vcls.initializer &&
                (t.get(2, vrow, 0) & 0x1fu) == 1 && vcls.base == obj_type &&
                t.get(2, vrow, 3) == ((obj_type & mask) << 2) &&
                !source.classes.at(obj_type).initializer, "invalid version type");
        constexpr std::array<std::string_view, 4> vfields{"_Major", "_Minor", "_Build", "_Revision"};
        const auto vfirst = t.get(2, vrow, 4);
        const auto vend = vrow == t.count(2) ? t.count(4) + 1 : t.get(2, vrow + 1, 4);
        require(vfirst && vend >= vfirst && vend - vfirst == vfields.size(), "invalid version field count");
        for (uint32_t rid = vfirst; rid < vend; ++rid) {
            const auto sig = read_blob(source, 4, rid, 2);
            require(source.owners.at(0x04000000u | rid) == version_type && t.get(4, rid, 0) == 0x21 &&
                    t.string(t.get(4, rid, 1)) == vfields[rid - vfirst] && sig == BytesVec{6, 8},
                    "invalid version field");
        }
        first_version_field = 0x04000000u | vfirst;
        fields[first_version_field + 0] = FieldKind::VersionMajor;
        fields[first_version_field + 1] = FieldKind::VersionMinor;
        fields[first_version_field + 2] = FieldKind::VersionBuild;
        fields[first_version_field + 3] = FieldKind::VersionRevision;

        // 2. Locate key CoreLib types
        span_type = find_type(source, "System", "Span`1");
        ros_type = find_type(source, "System", "ReadOnlySpan`1");
        tuple2_type = find_type(source, "System", "ValueTuple`2");
        const auto span_helpers_type = find_type(source, "System", "SpanHelpers");
        dont_negate_type = find_type(source, "", "DontNegate`1", span_helpers_type);
        negate_type = find_type(source, "", "Negate`1", span_helpers_type);
        char_type = find_type(source, "System", "Char");
        byte_type = find_type(source, "System", "Byte");
        int16_type = find_type(source, "System", "Int16");
        int32_type = find_type(source, "System", "Int32");
        uint32_type = find_type(source, "System", "UInt32");
        int64_type = find_type(source, "System", "Int64");
        bool_type = find_type(source, "System", "Boolean");
        const auto string_type = find_type(source, "System", "String");
        const auto math_type = find_type(source, "System", "Math");
        const auto memext_type = find_type(source, "System", "MemoryExtensions");
        const auto packed_type = find_type(source, "System", "PackedSpanHelpers");
        const auto number_type = find_type(source, "System", "Number");
        const auto fmt_helpers_type = find_type(source, "System.Buffers.Text", "FormattingHelpers");
        const auto bitops_type = find_type(source, "System.Numerics", "BitOperations");
        const auto culture_type = find_type(source, "System.Globalization", "CultureInfo");
        const auto nfi_type = find_type(source, "System.Globalization", "NumberFormatInfo");
        const auto aor_type = find_type(source, "System", "ArgumentOutOfRangeException");
        const auto ane_type = find_type(source, "System", "ArgumentNullException");
        const auto ae_type = find_type(source, "System", "ArgumentException");
        const auto fe_type = find_type(source, "System", "FormatException");
        const auto oe_type = find_type(source, "System", "OverflowException");
        const auto sr_type = find_type(source, "System", "SR");
        const auto type_type = find_type(source, "System", "Type");
        const auto utf8_type = find_type(source, "System.Text.Unicode", "Utf8");
        const auto enc_type = find_type(source, "System.Text", "Encoding");
        const auto rh_type = find_type(source, "System.Runtime.CompilerServices", "RuntimeHelpers");
        const auto unsafe_type = find_type(source, "System.Runtime.CompilerServices", "Unsafe");
        const auto mm_type = find_type(source, "System.Runtime.InteropServices", "MemoryMarshal");
        const auto vec128_type = find_type(source, "System.Runtime.Intrinsics", "Vector128");
        const auto lzcnt_type = find_type(source, "System.Runtime.Intrinsics.X86", "Lzcnt");
        const auto x86base_type = find_type(source, "System.Runtime.Intrinsics.X86", "X86Base");
        const auto ifmt_type = find_type(source, "System", "IFormatProvider");
        const auto nstyles_type = find_type(source, "System.Globalization", "NumberStyles");
        const auto pstatus_type = find_type(source, "", "ParsingStatus", number_type);
        const auto in_attr_type = find_type(source, "System.Runtime.InteropServices", "InAttribute");
        const auto rth_type = find_type(source, "System", "RuntimeTypeHandle");
        const auto rfh_type = find_type(source, "System", "RuntimeFieldHandle");

        // Helper to build exact ECMA-335 signature bytes with TypeDef coded tokens
        const auto make_class = [](uint32_t td) {
            BytesVec b{0x12};
            append_typedef_coded(b, td);
            return b;
        };
        const auto make_valuetype = [](uint32_t td) {
            BytesVec b{0x11};
            append_typedef_coded(b, td);
            return b;
        };
        const auto make_generic_vt = [](uint32_t td, std::initializer_list<BytesVec> args) {
            BytesVec b{0x15, 0x11};
            append_typedef_coded(b, td);
            b.push_back(static_cast<uint8_t>(args.size()));
            for (const auto& a : args) b.insert(b.end(), a.begin(), a.end());
            return b;
        };
        const auto concat = [](std::initializer_list<BytesVec> parts) {
            BytesVec out;
            for (const auto& p : parts) out.insert(out.end(), p.begin(), p.end());
            return out;
        };

        const auto sig_ver = make_class(version_type);
        const auto sig_nfi = make_class(nfi_type);
        const auto sig_cult = make_class(culture_type);
        const auto sig_ifmt = make_class(ifmt_type);
        const auto sig_type = make_class(type_type);
        const auto sig_enc = make_class(enc_type);
        const auto sig_nstyles = make_valuetype(nstyles_type);
        const auto sig_pstatus = make_valuetype(pstatus_type);
        const auto sig_rth = make_valuetype(rth_type);
        const auto sig_rfh = make_valuetype(rfh_type);
        const auto sig_span_c = make_generic_vt(span_type, {{3}});
        const auto sig_span_b = make_generic_vt(span_type, {{5}});
        const auto sig_span_m0 = make_generic_vt(span_type, {{0x1e, 0}});
        const auto sig_span_t0 = make_generic_vt(span_type, {{0x13, 0}});
        const auto sig_ros_c = make_generic_vt(ros_type, {{3}});
        const auto sig_ros_b = make_generic_vt(ros_type, {{5}});
        const auto sig_ros_m0 = make_generic_vt(ros_type, {{0x1e, 0}});
        const auto sig_ros_t0 = make_generic_vt(ros_type, {{0x13, 0}});
        const auto sig_tuple_uu = make_generic_vt(tuple2_type, {{9}, {9}});
        BytesVec sig_modreq_in{0x1f};
        append_typedef_coded(sig_modreq_in, in_attr_type);

        // Locate & bind a MethodDef by owner, name, exact signature
        const auto find_method = [&](uint32_t owner_td, std::string_view name, const BytesVec& sig) -> uint32_t {
            const auto row = owner_td & mask;
            const auto first = t.get(2, row, 5);
            const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
            uint32_t found = 0;
            for (uint32_t rid = first; rid < end; ++rid) {
                if (t.string(t.get(6, rid, 3)) != name) continue;
                if (read_blob(source, 6, rid, 4) != sig) continue;
                require(!found, "ambiguous version core method");
                found = 0x06000000u | rid;
            }
            require(found != 0, "missing version core method");
            return found;
        };

        const auto bind_method = [&](uint32_t owner_td, std::string_view name, const BytesVec& sig,
                                     Service svc = Service::None, bool is_pub_entry = false) -> uint32_t {
            const auto tok = find_method(owner_td, name, sig);
            if (methods.count(tok)) {
                if (is_pub_entry) public_entries.insert(tok);
                return tok;
            }
            const auto rid = tok & mask;
            const auto& m = source.image.methods.at(rid - 1);
            require(m.token == tok && source.owners.at(tok) == owner_td, "invalid core method owner");
            MethodNode node{};
            node.service = svc;
            node.instance = (m.calling_convention & 0x20u) != 0;
            node.arg_count = m.parameter_count + (node.instance ? 1u : 0u);
            node.is_ctor = (m.name == ".ctor");
            node.is_version_ctor = node.is_ctor && owner_td == version_type;
            node.is_span_ctor = node.is_ctor && (owner_td == span_type || owner_td == ros_type);
            node.is_tuple_ctor = node.is_ctor && owner_td == tuple2_type;
            // Parse return type void vs non-void from signature header
            size_t pos = 1;
            if (m.calling_convention & 0x10u) ++pos; // gen_param_count (always < 128 here)
            ++pos; // param_count (always < 128 here)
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
            if (is_pub_entry) public_entries.insert(tok);
            return tok;
        };

        // 3. Bind all 27 public System.Version entry points
        bind_method(version_type, ".ctor", {0x20, 2, 1, 8, 8}, Service::None, true);
        bind_method(version_type, ".ctor", {0x20, 3, 1, 8, 8, 8}, Service::None, true);
        bind_method(version_type, ".ctor", {0x20, 4, 1, 8, 8, 8, 8}, Service::None, true);
        bind_method(version_type, ".ctor", {0x20, 1, 1, 0x0e}, Service::None, true);
        bind_method(version_type, "CompareTo", {0x20, 1, 8, 0x1c}, Service::None, true);
        bind_method(version_type, "CompareTo", concat({{0x20, 1, 8}, sig_ver}), Service::None, true);
        ver_equals_obj_tok = bind_method(version_type, "Equals", {0x20, 1, 2, 0x1c}, Service::None, true);
        bind_method(version_type, "Equals", concat({{0x20, 1, 2}, sig_ver}), Service::None, true);
        ver_get_hash_tok = bind_method(version_type, "GetHashCode", {0x20, 0, 8}, Service::None, true);
        bind_method(version_type, "op_Equality", concat({{0, 2, 2}, sig_ver, sig_ver}), Service::None, true);
        bind_method(version_type, "op_Inequality", concat({{0, 2, 2}, sig_ver, sig_ver}), Service::None, true);
        bind_method(version_type, "op_LessThan", concat({{0, 2, 2}, sig_ver, sig_ver}), Service::None, true);
        bind_method(version_type, "op_LessThanOrEqual", concat({{0, 2, 2}, sig_ver, sig_ver}), Service::None, true);
        bind_method(version_type, "op_GreaterThan", concat({{0, 2, 2}, sig_ver, sig_ver}), Service::None, true);
        bind_method(version_type, "op_GreaterThanOrEqual", concat({{0, 2, 2}, sig_ver, sig_ver}), Service::None, true);
        ver_tostring_0_tok = bind_method(version_type, "ToString", {0x20, 0, 0x0e}, Service::None, true);
        bind_method(version_type, "ToString", {0x20, 1, 0x0e, 8}, Service::None, true);
        bind_method(version_type, "TryFormat", concat({{0x20, 2, 2}, sig_span_c, {0x10, 8}}), Service::None, true);
        bind_method(version_type, "TryFormat", concat({{0x20, 3, 2}, sig_span_c, {8, 0x10, 8}}), Service::None, true);
        bind_method(version_type, "TryFormat", concat({{0x20, 2, 2}, sig_span_b, {0x10, 8}}), Service::None, true);
        bind_method(version_type, "TryFormat", concat({{0x20, 3, 2}, sig_span_b, {8, 0x10, 8}}), Service::None, true);
        bind_method(version_type, "Parse", concat({{0, 1}, sig_ver, {0x0e}}), Service::None, true);
        bind_method(version_type, "Parse", concat({{0, 1}, sig_ver, sig_ros_c}), Service::None, true);
        bind_method(version_type, "Parse", concat({{0, 1}, sig_ver, sig_ros_b}), Service::None, true);
        bind_method(version_type, "TryParse", concat({{0, 2, 2, 0x0e, 0x10}, sig_ver}), Service::None, true);
        bind_method(version_type, "TryParse", concat({{0, 2, 2}, sig_ros_c, {0x10}, sig_ver}), Service::None, true);
        bind_method(version_type, "TryParse", concat({{0, 2, 2}, sig_ros_b, {0x10}, sig_ver}), Service::None, true);

        // 4. Internal System.Version helpers & Object::.ctor
        bind_method(obj_type, ".ctor", {0x20, 0, 1});
        bind_method(version_type, "get_Major", {0x20, 0, 8});
        bind_method(version_type, "get_Minor", {0x20, 0, 8});
        bind_method(version_type, "get_Build", {0x20, 0, 8});
        bind_method(version_type, "get_Revision", {0x20, 0, 8});
        bind_method(version_type, "get_DefaultFormatFieldCount", {0x20, 0, 8});
        bind_method(version_type, "TryFormatCore", concat({{0x30, 1, 3, 2}, sig_span_m0, {8, 0x10, 8}}));
        bind_method(version_type, "<TryFormatCore>g__ThrowArgumentException|35_0", {0x10, 1, 1, 1, 0x0e});
        bind_method(version_type, "ParseVersion", concat({{0x10, 1, 2}, sig_ver, sig_ros_m0, {2}}));
        bind_method(version_type, "TryParseComponent", concat({{0x10, 1, 4, 2}, sig_ros_m0, {0x0e, 2, 0x10, 8}}));

        // 5. String, Span<T>, ReadOnlySpan<T>, ValueTuple<T1,T2>, Math
        bind_method(string_type, "GetRawStringData", {0x20, 0, 0x10, 3});
        bind_method(string_type, "get_Length", {0x20, 0, 8});
        bind_method(string_type, ".ctor", concat({{0x20, 1, 1}, sig_ros_c}), Service::StringFromSpan);
        bind_method(span_type, ".ctor", {0x20, 2, 1, 0x0f, 1, 8});
        bind_method(span_type, ".ctor", {0x20, 2, 1, 0x10, 0x13, 0, 8});
        bind_method(span_type, "get_Length", {0x20, 0, 8});
        bind_method(span_type, "get_IsEmpty", {0x20, 0, 2});
        bind_method(span_type, "get_Item", {0x20, 1, 0x10, 0x13, 0, 8});
        bind_method(span_type, "Slice", concat({{0x20, 1}, sig_span_t0, {8}}));
        bind_method(span_type, "Slice", concat({{0x20, 2}, sig_span_t0, {8, 8}}));
        span_to_string = bind_method(span_type, "ToString", {0x20, 0, 0x0e});
        bind_method(ros_type, ".ctor", {0x20, 2, 1, 0x0f, 1, 8});
        bind_method(ros_type, ".ctor", {0x20, 2, 1, 0x10, 0x13, 0, 8});
        bind_method(ros_type, "get_Length", {0x20, 0, 8});
        bind_method(ros_type, "get_IsEmpty", {0x20, 0, 2});
        bind_method(ros_type, "get_Item", concat({{0x20, 1}, sig_modreq_in, {0x10, 0x13, 0, 8}}));
        bind_method(ros_type, "Slice", concat({{0x20, 1}, sig_ros_t0, {8}}));
        bind_method(ros_type, "Slice", concat({{0x20, 2}, sig_ros_t0, {8, 8}}));
        ros_to_string = bind_method(ros_type, "ToString", {0x20, 0, 0x0e});
        bind_method(tuple2_type, ".ctor", {0x20, 2, 1, 0x13, 0, 0x13, 1});
        bind_method(math_type, "DivRem", concat({{0, 2}, sig_tuple_uu, {9, 9}}));

        // 6. MemoryExtensions & SpanHelpers & Intrinsics/RuntimeHelpers/Unsafe/MemoryMarshal
        bind_method(memext_type, "AsSpan", concat({{0, 1}, sig_ros_c, {0x0e}}));
        bind_method(memext_type, "IndexOf", concat({{0x10, 1, 2, 8}, sig_ros_m0, {0x1e, 0}}));
        bind_method(memext_type, "Contains", concat({{0x10, 1, 2, 2}, sig_ros_m0, {0x1e, 0}}));
        bind_method(memext_type, "ContainsAnyExcept", concat({{0x10, 1, 2, 2}, sig_ros_m0, {0x1e, 0}}));
        bind_method(memext_type, "IndexOfAnyExcept", concat({{0x10, 1, 2, 8}, sig_ros_m0, {0x1e, 0}}));
        bind_method(span_helpers_type, "IndexOfValueType", {0x10, 1, 3, 8, 0x10, 0x1e, 0, 0x1e, 0, 8});
        bind_method(span_helpers_type, "IndexOfAnyExceptValueType", {0x10, 1, 3, 8, 0x10, 0x1e, 0, 0x1e, 0, 8});
        bind_method(span_helpers_type, "IndexOfValueType", {0x10, 2, 3, 8, 0x10, 0x1e, 0, 0x1e, 0, 8});
        bind_method(span_helpers_type, "NonPackedIndexOfValueType", {0x10, 2, 3, 8, 0x10, 0x1e, 0, 0x1e, 0, 8});
        bind_method(span_helpers_type, "ContainsValueType", {0x10, 1, 3, 2, 0x10, 0x1e, 0, 0x1e, 0, 8});
        bind_method(span_helpers_type, "NonPackedContainsValueType", {0x10, 1, 3, 2, 0x10, 0x1e, 0, 0x1e, 0, 8});
        dont_negate_fn = bind_method(dont_negate_type, "NegateIfNeeded", {0, 1, 2, 2});
        negate_fn = bind_method(negate_type, "NegateIfNeeded", {0, 1, 2, 2});
        bind_method(packed_type, "get_PackedIndexOfIsSupported", {0, 0, 2}, Service::ReturnFalse);
        bind_method(vec128_type, "get_IsHardwareAccelerated", {0, 0, 2}, Service::ReturnFalse);
        bind_method(lzcnt_type, "get_IsSupported", {0, 0, 2}, Service::ReturnFalse);
        bind_method(x86base_type, "get_IsSupported", {0, 0, 2}, Service::ReturnFalse);
        bind_method(rh_type, "IsBitwiseEquatable", {0x10, 1, 0, 2}, Service::RuntimeHelpersBitwiseEquatable);
        bind_method(rh_type, "IsReferenceOrContainsReferences", {0x10, 1, 0, 2}, Service::RuntimeHelpersIsRefOrContainsRef);
        bind_method(rh_type, "CreateSpan", concat({{0x10, 1, 1}, sig_ros_m0, sig_rfh}), Service::RuntimeHelpersCreateSpan);
        bind_method(mm_type, "GetReference", concat({{0x10, 1, 1, 0x10, 0x1e, 0}, sig_span_m0}));
        bind_method(mm_type, "GetReference", concat({{0x10, 1, 1, 0x10, 0x1e, 0}, sig_ros_m0}));
        bind_method(mm_type, "AsBytes", concat({{0x10, 1, 1}, sig_ros_b, sig_ros_m0}));
        bind_method(unsafe_type, "As", {0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0}, Service::UnsafeAs);
        bind_method(unsafe_type, "Add", {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8}, Service::UnsafeAdd);
        bind_method(unsafe_type, "Add", {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18}, Service::UnsafeAdd);
        bind_method(unsafe_type, "Add", {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}, Service::UnsafeAdd);
        bind_method(unsafe_type, "BitCast", {0x10, 2, 1, 0x1e, 1, 0x1e, 0}, Service::UnsafeBitCast);
        bind_method(unsafe_type, "CopyBlockUnaligned", {0, 3, 1, 0x10, 5, 0x10, 5, 9}, Service::UnsafeCopyBlockUnaligned);
        bind_method(type_type, "GetTypeFromHandle", concat({{0, 1}, sig_type, sig_rth}), Service::TypeGetTypeFromHandle);
        bind_method(type_type, "op_Equality", concat({{0, 2, 2}, sig_type, sig_type}), Service::TypeOpEquality);

        // 7. Number formatting & parsing, BitOperations, FormattingHelpers, CultureInfo/NumberFormatInfo
        bind_method(uint32_type, "TryFormat", concat({{0x20, 4, 2}, sig_span_c, {0x10, 8}, sig_ros_c, sig_ifmt}));
        bind_method(uint32_type, "TryFormat", concat({{0x20, 4, 2}, sig_span_b, {0x10, 8}, sig_ros_c, sig_ifmt}));
        bind_method(uint32_type, "Log2", {0, 1, 9, 9});
        uint32_try_conv_to_trunc = bind_method(uint32_type, "System.Numerics.INumberBase<System.UInt32>.TryConvertToTruncating",
                                               {0x10, 1, 2, 2, 9, 0x10, 0x1e, 0});
        bind_method(bitops_type, "Log2", {0, 1, 8, 9});
        bind_method(bitops_type, "Log2SoftwareFallback", {0, 1, 8, 9});
        const auto log2_debruijn_getter = bind_method(bitops_type, "get_Log2DeBruijn", concat({{0, 0}, sig_ros_b}));
        const auto count_digits_fn = bind_method(fmt_helpers_type, "CountDigits", {0, 1, 8, 9});
        bind_method(number_type, "TryFormatUInt32", concat({{0x10, 1, 5, 2, 9}, sig_ros_c, sig_ifmt, sig_span_m0, {0x10, 8}}));
        bind_method(number_type, "TryUInt32ToDecStr", concat({{0x10, 1, 3, 2, 9}, sig_span_m0, {0x10, 8}}));
        bind_method(number_type, "UInt32ToDecChars", {0x10, 1, 2, 0x0f, 0x1e, 0, 0x0f, 0x1e, 0, 9});
        bind_method(number_type, "WriteTwoDigits", {0x10, 1, 2, 1, 9, 0x0f, 0x1e, 0});
        bind_method(number_type, "GetTwoDigitsBytesRef", {0, 1, 0x10, 5, 2});
        const auto two_digits_bytes_getter = bind_method(number_type, "get_TwoDigitsBytes", concat({{0, 0}, sig_ros_b}));
        bind_method(number_type, "get_TwoDigitsCharsAsBytes", concat({{0, 0}, sig_ros_b}));
        bind_method(number_type, "ParseBinaryInteger", concat({{0x10, 2, 3, 0x1e, 1}, sig_ros_m0, sig_nstyles, sig_nfi}));
        bind_method(number_type, "TryParseBinaryInteger", concat({{0x10, 2, 4}, sig_pstatus, sig_ros_m0, sig_nstyles, sig_nfi, {0x10, 0x1e, 1}}));
        bind_method(number_type, "TryParseBinaryIntegerStyle", concat({{0x10, 2, 4}, sig_pstatus, sig_ros_m0, sig_nstyles, sig_nfi, {0x10, 0x1e, 1}}));
        bind_method(number_type, "ThrowOverflowOrFormatException", concat({{0x10, 2, 2, 1}, sig_pstatus, sig_ros_m0}));
        bind_method(number_type, "ThrowFormatException", concat({{0x10, 1, 1, 1}, sig_ros_m0}));
        bind_method(number_type, "ThrowOverflowException", {0x10, 1, 0, 1});
        bind_method(number_type, "TrailingZeros", concat({{0x10, 1, 2, 2}, sig_ros_m0, {8}}));
        bind_method(number_type, "IsWhite", {0, 1, 2, 9});
        bind_method(number_type, "IsDigit", {0, 1, 2, 9});
        bind_method(culture_type, "get_InvariantCulture", concat({{0, 0}, sig_cult}));
        bind_method(nfi_type, "get_InvariantInfo", concat({{0, 0}, sig_nfi}));
        bind_method(nfi_type, "get_HasInvariantNumberSigns", {0x20, 0, 2});

        // 8. Primitive explicit interface implementations (Char, Byte, Int16, Int32)
        char_cast_from_char = bind_method(char_type, "System.IUtfChar<System.Char>.CastFrom", {0, 1, 3, 3});
        char_cast_from_uint = bind_method(char_type, "System.IUtfChar<System.Char>.CastFrom", {0, 1, 3, 9});
        char_cast_to_u32 = bind_method(char_type, "System.IUtfChar<System.Char>.CastToUInt32", {0, 1, 9, 3});
        byte_cast_from_char = bind_method(byte_type, "System.IUtfChar<System.Byte>.CastFrom", {0, 1, 5, 3});
        byte_cast_from_uint = bind_method(byte_type, "System.IUtfChar<System.Byte>.CastFrom", {0, 1, 5, 9});
        byte_cast_to_u32 = bind_method(byte_type, "System.IUtfChar<System.Byte>.CastToUInt32", {0, 1, 9, 5});
        byte_op_eq = bind_method(byte_type, "System.Numerics.IEqualityOperators<System.Byte,System.Byte,System.Boolean>.op_Equality", {0, 2, 2, 5, 5});
        int16_op_eq = bind_method(int16_type, "System.Numerics.IEqualityOperators<System.Int16,System.Int16,System.Boolean>.op_Equality", {0, 2, 2, 6, 6});
        int32_is_neg = bind_method(int32_type, "IsNegative", {0, 1, 2, 8});
        int32_is_signed = bind_method(int32_type, "System.IBinaryIntegerParseAndFormatInfo<System.Int32>.get_IsSigned", {0, 0, 2});
        int32_max_digits = bind_method(int32_type, "System.IBinaryIntegerParseAndFormatInfo<System.Int32>.get_MaxDigitCount", {0, 0, 8});
        int32_max_div10 = bind_method(int32_type, "System.IBinaryIntegerParseAndFormatInfo<System.Int32>.get_MaxValueDiv10", {0, 0, 8});
        int32_overflow_msg = bind_method(int32_type, "System.IBinaryIntegerParseAndFormatInfo<System.Int32>.get_OverflowMessage", {0, 0, 0x0e});
        int32_gt_unsigned = bind_method(int32_type, "System.IBinaryIntegerParseAndFormatInfo<System.Int32>.IsGreaterThanAsUnsigned", {0, 2, 2, 8, 8});
        int32_mul10 = bind_method(int32_type, "System.IBinaryIntegerParseAndFormatInfo<System.Int32>.MultiplyBy10", {0, 1, 8, 8});
        int32_zero = bind_method(int32_type, "System.Numerics.INumberBase<System.Int32>.get_Zero", {0, 0, 8});
        int32_one = bind_method(int32_type, "System.Numerics.INumberBase<System.Int32>.get_One", {0, 0, 8});
        int32_max_val = bind_method(int32_type, "System.Numerics.IMinMaxValue<System.Int32>.get_MaxValue", {0, 0, 8});
        int32_op_add = bind_method(int32_type, "System.Numerics.IAdditionOperators<System.Int32,System.Int32,System.Int32>.op_Addition", {0, 2, 8, 8, 8});
        int32_op_gt = bind_method(int32_type, "System.Numerics.IComparisonOperators<System.Int32,System.Int32,System.Boolean>.op_GreaterThan", {0, 2, 2, 8, 8});
        int32_op_eq = bind_method(int32_type, "System.Numerics.IEqualityOperators<System.Int32,System.Int32,System.Boolean>.op_Equality", {0, 2, 2, 8, 8});
        int32_op_neg = bind_method(int32_type, "System.Numerics.IUnaryNegationOperators<System.Int32,System.Int32>.op_UnaryNegation", {0, 1, 8, 8});
        int32_create_trunc = bind_method(int32_type, "CreateTruncating", {0x10, 1, 1, 8, 0x1e, 0});
        bind_method(int32_type, "TryConvertFromTruncating", {0x10, 1, 2, 2, 0x1e, 0, 0x10, 8});

        // 9. Exceptions, SR, UTF-8 decoding
        bind_method(aor_type, "ThrowIfNegative", {0x10, 1, 2, 1, 0x1e, 0, 0x0e});
        bind_method(aor_type, "ThrowNegative", {0x10, 1, 2, 1, 0x1e, 0, 0x0e});
        bind_method(aor_type, ".ctor", {0x20, 3, 1, 0x0e, 0x1c, 0x0e}, Service::ArgOutOfRangeCtor3);
        bind_method(ane_type, "ThrowIfNull", {0, 2, 1, 0x1c, 0x0e});
        bind_method(ane_type, "Throw", {0, 1, 1, 0x0e});
        bind_method(ane_type, ".ctor", {0x20, 1, 1, 0x0e}, Service::ArgNullCtor1);
        bind_method(ae_type, ".ctor", {0x20, 2, 1, 0x0e, 0x0e}, Service::ArgCtor2);
        bind_method(fe_type, ".ctor", {0x20, 1, 1, 0x0e}, Service::FormatCtor1);
        bind_method(oe_type, ".ctor", {0x20, 1, 1, 0x0e}, Service::OverflowCtor1);
        bind_method(sr_type, "get_Arg_MustBeVersion", {0, 0, 0x0e});
        bind_method(sr_type, "get_Arg_VersionString", {0, 0, 0x0e});
        bind_method(sr_type, "get_ArgumentOutOfRange_Bounds_Lower_Upper", {0, 0, 0x0e});
        bind_method(sr_type, "get_ArgumentOutOfRange_Generic_MustBeNonNegative", {0, 0, 0x0e});
        bind_method(sr_type, "get_Format_InvalidString", {0, 0, 0x0e});
        bind_method(sr_type, "get_Format_InvalidStringWithValue", {0, 0, 0x0e});
        bind_method(sr_type, "get_Overflow_Int32", {0, 0, 0x0e});
        bind_method(sr_type, "GetResourceString", {0, 1, 0x0e, 0x0e}, Service::SrGetResourceString);
        bind_method(sr_type, "Format", {0, 2, 0x0e, 0x0e, 0x1c}, Service::SrFormat1);
        bind_method(sr_type, "Format", {0, 3, 0x0e, 0x0e, 0x1c, 0x1c}, Service::SrFormat2);
        bind_method(utf8_type, "IsValid", concat({{0, 1, 2}, sig_ros_b}), Service::Utf8IsValid);
        bind_method(enc_type, "get_UTF8", concat({{0, 0}, sig_enc}), Service::EncodingGetUtf8);
        bind_method(enc_type, "GetString", concat({{0x20, 1, 0x0e}, sig_ros_b}), Service::EncodingGetString);

        // 10. Extract RVA static data blobs directly from the verified decoded CoreLib methods
        for (const auto& ins : methods.at(count_digits_fn).fn.code) {
            if (ins.op == 0xd0 && (ins.operand >> 24) == 4) {
                require(!count_digits_field, "duplicate CountDigits data field");
                count_digits_field = ins.operand;
                rva_count_digits = metadata::read_core_u64_bytes(source.pe, t, count_digits_field, 32);
                fields[count_digits_field] = FieldKind::RvaCountDigits;
            }
        }
        require(count_digits_field && rva_count_digits.size() == 256, "missing CountDigits table");

        for (const auto& ins : methods.at(log2_debruijn_getter).fn.code) {
            if (ins.op == 0x7f && (ins.operand >> 24) == 4) {
                require(!log2_debruijn_field, "duplicate Log2DeBruijn data field");
                log2_debruijn_field = ins.operand;
                rva_log2_debruijn = metadata::read_core_byte_data(source.pe, t, log2_debruijn_field, 32);
                fields[log2_debruijn_field] = FieldKind::RvaLog2DeBruijn;
            }
        }
        require(log2_debruijn_field && rva_log2_debruijn.size() == 32, "missing Log2DeBruijn table");

        for (const auto& ins : methods.at(two_digits_bytes_getter).fn.code) {
            if (ins.op == 0x7f && (ins.operand >> 24) == 4) {
                require(!two_digits_bytes_field, "duplicate TwoDigitsBytes data field");
                two_digits_bytes_field = ins.operand;
                rva_two_digits_bytes = metadata::read_core_byte_data(source.pe, t, two_digits_bytes_field, 201);
                fields[two_digits_bytes_field] = FieldKind::RvaTwoDigitsBytes;
            }
        }
        require(two_digits_bytes_field && rva_two_digits_bytes.size() == 201, "missing TwoDigitsBytes table");

        // 11. Bind known CoreLib FieldDefs (String, NumberFormatInfo, CultureInfo)
        const auto bind_field_def = [&](uint32_t owner_td, std::string_view name, FieldKind kind) {
            const auto row = owner_td & mask;
            const auto first = t.get(2, row, 4);
            const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
            uint32_t found = 0;
            for (uint32_t rid = first; rid < end; ++rid) {
                if (t.string(t.get(4, rid, 1)) != name) continue;
                require(!found, "ambiguous core field");
                found = 0x04000000u | rid;
            }
            require(found != 0, "missing core field");
            fields[found] = kind;
        };
        bind_field_def(string_type, "_firstChar", FieldKind::StringFirstChar);
        bind_field_def(string_type, "_stringLength", FieldKind::StringLength);
        bind_field_def(nfi_type, "<InvariantInfo>k__BackingField", FieldKind::NumberFormatInvariantInfo);
        bind_field_def(nfi_type, "_hasInvariantNumberSigns", FieldKind::NumberFormatHasInvariantSigns);
        bind_field_def(culture_type, "s_InvariantCultureInfo", FieldKind::CultureInvariant);

        // 12. Scan all decoded CoreLib IL bodies to pre-resolve UserStrings, TypeSpecs, MemberRefs, MethodSpecs
        const metadata::UserStringHeap us_heap(source.pe);

        const auto parse_type_spec = [&](uint32_t ts_tok) {
            if ((ts_tok >> 24) != 27 || type_specs.count(ts_tok)) return;
            const auto blob = read_blob(source, 27, ts_tok & mask, 0);
            TypeTokenInfo info{};
            if ((blob == BytesVec{0x1e, 0}) || (blob == BytesVec{0x13, 0})) {
                info.var_kind = 1;
            } else if (blob == BytesVec{0x1e, 1}) {
                info.var_kind = 2;
            } else if (blob == sig_span_c) {
                info.var_kind = 4; info.elem_tag = 3;
            } else if (blob == sig_ros_c) {
                info.var_kind = 5; info.elem_tag = 3;
            } else if (blob == sig_span_b) {
                info.var_kind = 6; info.elem_tag = 5;
            } else if (blob == sig_ros_b) {
                info.var_kind = 7; info.elem_tag = 5;
            } else if (blob == sig_span_m0 || blob == sig_span_t0) {
                info.var_kind = 8;
            } else if (blob == sig_ros_m0 || blob == sig_ros_t0) {
                info.var_kind = 9;
            } else {
                const auto dn_short = make_generic_vt(dont_negate_type, {{6}});
                if (blob == dn_short) info.var_kind = 3;
                else info.concrete_token = ts_tok;
            }
            type_specs.emplace(ts_tok, info);
        };

        const auto parse_generic_arg = [&](const BytesVec& b, size_t& pos) -> uint8_t {
            if (pos >= b.size()) return 0;
            const uint8_t tag = b[pos++];
            if (tag == 0x1e || tag == 0x13) {
                if (pos >= b.size()) return 0;
                const uint8_t idx = b[pos++];
                return idx == 0 ? 0xfeu : idx == 1 ? 0xffu : 0u;
            }
            if (tag == 0x15) {
                // GenericInst: check Span<T>, ReadOnlySpan<T>, DontNegate<T>, Negate<T>
                if (pos >= b.size()) return 0;
                const uint8_t kind_byte = b[pos++]; // 0x11 or 0x12
                (void)kind_byte;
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
                uint8_t inner = 0;
                for (uint8_t k = 0; k < argc; ++k) {
                    const uint8_t a = b[pos++];
                    if (a == 0x1e || a == 0x13) { if (pos < b.size()) ++pos; inner = 0xfeu; }
                    else inner = a;
                }
                if (td == dont_negate_type) return tag_dont_negate;
                if (td == negate_type) return tag_negate;
                if (td == span_type || td == ros_type) return inner;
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
                // Field MemberRef
                if (fields.count(mr_tok)) return;
                if (name == "_reference") fields[mr_tok] = FieldKind::SpanRef;
                else if (name == "_length") fields[mr_tok] = FieldKind::SpanLen;
                else if (name == "Item1") fields[mr_tok] = FieldKind::TupleItem1;
                else if (name == "Item2") fields[mr_tok] = FieldKind::TupleItem2;
                return;
            }
            if (constrained) {
                if (!constrained_refs.count(mr_tok)) {
                    ConstrainedRef cr{std::string(name), 0};
                    // Extract first param tag for CastFrom(char vs uint)
                    if (name == "CastFrom" && sig.size() >= 4) cr.param0_tag = sig.back();
                    constrained_refs.emplace(mr_tok, std::move(cr));
                }
                return;
            }
            if (member_ref_methods.count(mr_tok)) return;
            if ((parent & 7u) != 4u) return; // TypeSpec parent
            const auto ts_rid = parent >> 3;
            const auto ts_blob = read_blob(source, 27, ts_rid, 0);
            if (ts_blob.size() < 4 || ts_blob[0] != 0x15 || ts_blob[1] != 0x11) return;
            size_t pos = 2;
            uint32_t coded = 0;
            const uint8_t first = ts_blob[pos++];
            if (first < 0x80u) coded = first;
            else if (first < 0xc0u && pos < ts_blob.size()) coded = ((first & 0x3fu) << 8) | ts_blob[pos++];
            const uint32_t owner_td = (coded & 3u) == 0 ? (0x02000000u | (coded >> 2)) : 0u;
            if (owner_td != span_type && owner_td != ros_type && owner_td != tuple2_type) return;
            uint8_t mr_elem = 0;
            if ((owner_td == span_type || owner_td == ros_type) && pos + 1 < ts_blob.size()) {
                const uint8_t argc = ts_blob[pos++];
                if (argc == 1) {
                    const uint8_t a = ts_blob[pos++];
                    if (a == 0x1e || a == 0x13) mr_elem = 0xfeu;
                    else mr_elem = a;
                }
            }
            // Match MethodDef on owner_td with matching name and exact signature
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
            const uint8_t argc = spec_blob[1];
            size_t pos = 2;
            uint8_t a0 = argc >= 1 ? parse_generic_arg(spec_blob, pos) : 0;
            uint8_t a1 = argc >= 2 ? parse_generic_arg(spec_blob, pos) : 0;
            if ((coded & 1u) == 0) {
                const uint32_t md = 0x06000000u | (coded >> 1);
                if (methods.count(md)) {
                    method_specs.emplace(ms_tok, InstSpec{md, a0, a1});
                }
            } else if (constrained) {
                const uint32_t mr = 0x0a000000u | (coded >> 1);
                resolve_member_ref(mr, true);
                method_specs.emplace(ms_tok, InstSpec{mr, a0, a1});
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
                } else if (ins.op == 0xd0 || ins.op == 0x71 || ins.op == 0x81 ||
                           ins.op == 0x8c || ins.op == 0xa5 || ins.op == 0xfe15 || ins.op == 0xfe1c) {
                    parse_type_spec(ins.operand);
                } else if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d) {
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
