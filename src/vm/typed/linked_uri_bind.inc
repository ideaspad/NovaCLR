namespace novaclr::vm::typed {
namespace uri_bind_detail {

using metadata::ParseError;

inline bool read_comp(const uint8_t* data, size_t len, size_t& pos, uint32_t& out) {
    if (pos >= len) return false;
    const uint8_t b0 = data[pos];
    if ((b0 & 0x80u) == 0) {
        out = b0;
        pos += 1;
        return true;
    }
    if ((b0 & 0xc0u) == 0x80u) {
        if (pos + 2 > len) return false;
        out = ((uint32_t{b0 & 0x3fu}) << 8) | data[pos + 1];
        pos += 2;
        return true;
    }
    if ((b0 & 0xe0u) == 0xc0u) {
        if (pos + 4 > len) return false;
        out = ((uint32_t{b0 & 0x1fu}) << 24) | (uint32_t{data[pos + 1]} << 16) |
              (uint32_t{data[pos + 2]} << 8) | data[pos + 3];
        pos += 4;
        return true;
    }
    return false;
}

inline uint32_t decode_type_def_or_ref(uint32_t coded) {
    const uint32_t tag = coded & 3u;
    const uint32_t rid = coded >> 2;
    if (!rid) return 0;
    if (tag == 0) return 0x02000000u | rid;
    if (tag == 1) return 0x01000000u | rid;
    if (tag == 2) return 0x1b000000u | rid;
    return 0;
}

inline bool skip_sig_type(const uint8_t* data, size_t len, size_t& pos, uint32_t depth = 0) {
    if (depth > 32 || pos >= len) return false;
    while (pos < len && (data[pos] == 0x1fu || data[pos] == 0x20u || data[pos] == 0x45u)) {
        const uint8_t mod = data[pos++];
        if (mod != 0x45u) {
            uint32_t tok = 0;
            if (!read_comp(data, len, pos, tok)) return false;
        }
    }
    if (pos >= len) return false;
    const uint8_t tag = data[pos++];
    switch (tag) {
    case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07:
    case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x0e:
    case 0x16: case 0x18: case 0x19: case 0x1c:
        return true;
    case 0x0f: case 0x10: case 0x1d:
        return skip_sig_type(data, len, pos, depth + 1);
    case 0x11: case 0x12: {
        uint32_t coded = 0;
        return read_comp(data, len, pos, coded);
    }
    case 0x13: case 0x1e: {
        uint32_t idx = 0;
        return read_comp(data, len, pos, idx);
    }
    case 0x15: {
        if (!skip_sig_type(data, len, pos, depth + 1)) return false;
        uint32_t count = 0;
        if (!read_comp(data, len, pos, count) || count > 16) return false;
        for (uint32_t i = 0; i < count; ++i) {
            if (!skip_sig_type(data, len, pos, depth + 1)) return false;
        }
        return true;
    }
    case 0x14: {
        if (!skip_sig_type(data, len, pos, depth + 1)) return false;
        uint32_t rank = 0, nsizes = 0, nlo = 0;
        if (!read_comp(data, len, pos, rank) || !read_comp(data, len, pos, nsizes)) return false;
        for (uint32_t i = 0; i < nsizes; ++i) { uint32_t v = 0; if (!read_comp(data, len, pos, v)) return false; }
        if (!read_comp(data, len, pos, nlo)) return false;
        for (uint32_t i = 0; i < nlo; ++i) { uint32_t v = 0; if (!read_comp(data, len, pos, v)) return false; }
        return true;
    }
    default:
        return false;
    }
}

inline bool is_primitive_i64_tag(uint8_t tag) noexcept {
    return tag == 0x0a || tag == 0x0b;
}

inline uint8_t first_non_mod_tag(const uint8_t* data, size_t len, size_t pos, size_t& after_mod) {
    while (pos < len && (data[pos] == 0x1fu || data[pos] == 0x20u || data[pos] == 0x45u)) {
        const uint8_t mod = data[pos++];
        if (mod != 0x45u) {
            uint32_t tok = 0;
            if (!read_comp(data, len, pos, tok)) return 0;
        }
    }
    after_mod = pos;
    return pos < len ? data[pos] : 0;
}

inline bool supported_uri_opcode(uint32_t op) noexcept {
    if (op <= 0x21) return op != 0x01;
    if (op == 0x25 || op == 0x26 || op == 0x28 || (op >= 0x2a && op <= 0x45)) return true;
    if (op >= 0x46 && op <= 0x6e) return true;
    if (op == 0x6f || op == 0x71 || op == 0x72 || op == 0x73 || op == 0x74 || op == 0x75) return true;
    if (op >= 0x7a && op <= 0x81) return true;
    if (op == 0x8c || op == 0x8d || op == 0x8e || op == 0x8f) return true;
    if (op >= 0x90 && op <= 0xa5) return true;
    if (op == 0xd0 || op == 0xd1 || op == 0xd2 || op == 0xd3 || op == 0xd6 || op == 0xdc || op == 0xdd || op == 0xde || op == 0xe0)
        return true;
    if (op >= 0xfe01 && op <= 0xfe06) return true;
    if (op >= 0xfe09 && op <= 0xfe0f) return true;
    if (op == 0xfe15 || op == 0xfe1a || op == 0xfe1c) return true;
    return false;
}

inline bool read_method_sig_header(const uint8_t* data, size_t len, bool& has_this,
                                   uint16_t& param_count, size_t& ret_pos) {
    if (len < 3) return false;
    size_t pos = 0;
    const uint8_t cc = data[pos++];
    has_this = (cc & 0x20u) != 0;
    if (cc & 0x10u) {
        uint32_t gen = 0;
        if (!read_comp(data, len, pos, gen)) return false;
    }
    uint32_t pc = 0;
    if (!read_comp(data, len, pos, pc) || pc > 64) return false;
    param_count = static_cast<uint16_t>(pc);
    ret_pos = pos;
    return true;
}

inline std::string type_def_full_name(const Module& mod, uint32_t rid) {
    const auto& t = mod.tables;
    if (!rid || rid > t.count(2)) return {};
    const uint32_t tok = 0x02000000u | rid;
    const auto it = mod.classes.find(tok);
    const auto name = std::string(t.string(t.get(2, rid, 1)));
    if (it != mod.classes.end() && it->second.enclosing) {
        return type_def_full_name(mod, it->second.enclosing & 0xffffffu) + "+" + name;
    }
    const auto ns = std::string(t.string(t.get(2, rid, 2)));
    return ns.empty() ? name : (ns + "." + name);
}

inline std::string type_ref_full_name(const Module& mod, uint32_t rid) {
    const auto& t = mod.tables;
    if (!rid || rid > t.count(1)) return {};
    const uint32_t scope = t.get(1, rid, 0);
    const auto name = std::string(t.string(t.get(1, rid, 1)));
    if ((scope & 3u) == 3u && (scope >> 2)) {
        return type_ref_full_name(mod, scope >> 2) + "+" + name;
    }
    const auto ns = std::string(t.string(t.get(1, rid, 2)));
    return ns.empty() ? name : (ns + "." + name);
}

inline bool span_element_info(const Module& mod, const uint8_t* sig, size_t len,
                              std::string& generic_base, uint8_t& elem_size, bool& read_only) {
    if (len < 4 || sig[0] != 0x15u) return false;
    size_t pos = 1;
    const uint8_t kind = sig[pos++];
    if (kind != 0x11u && kind != 0x12u) return false;
    uint32_t coded = 0;
    if (!read_comp(sig, len, pos, coded)) return false;
    const uint32_t base_tok = decode_type_def_or_ref(coded);
    if ((base_tok >> 24) == 1) generic_base = type_ref_full_name(mod, base_tok & 0xffffffu);
    else if ((base_tok >> 24) == 2) generic_base = type_def_full_name(mod, base_tok & 0xffffffu);
    else return false;
    uint32_t argc = 0;
    if (!read_comp(sig, len, pos, argc) || !argc || pos >= len) return false;
    read_only = (generic_base == "System.ReadOnlySpan`1");
    const uint8_t elem = sig[pos];
    if (elem == 0x05u || elem == 0x04u) elem_size = 1;
    else if (elem == 0x03u || elem == 0x07u || elem == 0x06u) elem_size = 2;
    else if (elem == 0x08u || elem == 0x09u) elem_size = 4;
    else elem_size = 8;
    return true;
}

inline bool match_sig_shape(const std::vector<uint8_t>& uri_sig, const uint8_t* core_sig, size_t core_len,
                            const Module& uri_mod, const Module& core_mod) {
    bool uh = false, ch = false;
    uint16_t up = 0, cp = 0;
    size_t ur = 0, cr = 0;
    if (!read_method_sig_header(uri_sig.data(), uri_sig.size(), uh, up, ur)) return false;
    if (!read_method_sig_header(core_sig, core_len, ch, cp, cr)) return false;
    if (uh != ch || up != cp) return false;
    const bool ug = (uri_sig[0] & 0x10u) != 0;
    const bool cg = (core_sig[0] & 0x10u) != 0;
    if (ug != cg) return false;
    if (ug) {
        size_t ugp = 1, cgp = 1;
        uint32_t uga = 0, cga = 0;
        if (!read_comp(uri_sig.data(), uri_sig.size(), ugp, uga) ||
            !read_comp(core_sig, core_len, cgp, cga) || uga != cga) return false;
    }
    auto norm_tag = [&](const Module& mod, const uint8_t* d, size_t l, size_t& p, std::string& tname) -> uint8_t {
        size_t ap = p;
        uint8_t tag = first_non_mod_tag(d, l, p, ap);
        tname.clear();
        if (tag == 0x10u) { // BYREF
            p = ap + 1;
            size_t inner = p;
            uint8_t it = first_non_mod_tag(d, l, p, inner);
            tname = "&";
            if (!skip_sig_type(d, l, p)) return 0xff;
            return static_cast<uint8_t>(0x80u | (it & 0x7fu));
        }
        if (tag == 0x11u || tag == 0x12u) {
            size_t q = ap + 1;
            uint32_t coded = 0;
            if (read_comp(d, l, q, coded)) {
                const uint32_t tok = decode_type_def_or_ref(coded);
                if ((tok >> 24) == 1) tname = type_ref_full_name(mod, tok & 0xffffffu);
                else if ((tok >> 24) == 2) tname = type_def_full_name(mod, tok & 0xffffffu);
            }
        } else if (tag == 0x15u) {
            size_t q = ap + 1;
            if (q < l && (d[q] == 0x11u || d[q] == 0x12u)) {
                ++q;
                uint32_t coded = 0;
                if (read_comp(d, l, q, coded)) {
                    const uint32_t tok = decode_type_def_or_ref(coded);
                    if ((tok >> 24) == 1) tname = type_ref_full_name(mod, tok & 0xffffffu);
                    else if ((tok >> 24) == 2) tname = type_def_full_name(mod, tok & 0xffffffu);
                }
            }
        }
        p = ap;
        if (!skip_sig_type(d, l, p)) return 0xff;
        return tag;
    };
    for (uint32_t i = 0; i <= up; ++i) {
        std::string un, cn;
        const uint8_t ut = norm_tag(uri_mod, uri_sig.data(), uri_sig.size(), ur, un);
        const uint8_t ct = norm_tag(core_mod, core_sig, core_len, cr, cn);
        if (ut == 0xff || ct == 0xff) return false;
        if (ut != ct) return false;
        if (!un.empty() && !cn.empty() && un != "&" && cn != "&" && un != cn) return false;
    }
    return true;
}

}  // namespace uri_bind_detail

bool LinkedUri::is_supported_uri_member(const metadata::MemberIdentity& ref) {
    if (ref.type != "System.Uri") return false;
    if (ref.assembly != uri_runtime_identity && ref.assembly != uri_private_identity) return false;
    if (ref.signature.size() < 3) return false;
    const auto& n = ref.name;
    const uint8_t cc = ref.signature[0];
    const uint8_t argc = ref.signature[1];
    if (n == ".ctor") {
        if (cc != 0x20u) return false;
        return argc == 1 || argc == 2; // (string), (string, UriKind), (Uri, string), (Uri, Uri)
    }
    if (n == "TryCreate") return cc == 0x00u && argc == 3;
    if (n == "op_Equality" || n == "op_Inequality") return cc == 0x00u && argc == 2;
    if (n == "Equals") return cc == 0x20u && argc == 1;
    if (n == "ToString" || n == "GetHashCode") return cc == 0x20u && argc == 0;
    if (n == "CheckSchemeName" || n == "IsHexDigit" || n == "FromHex" || n == "HexEscape")
        return cc == 0x00u && argc == 1;
    if (n == "IsHexEncoding") return cc == 0x00u && argc == 2;
    if (n == "GetLeftPart") return cc == 0x20u && argc == 1;
    if (n == "GetComponents") return cc == 0x20u && argc == 2;
    if (n == "Compare") return cc == 0x00u && argc == 5;
    if (cc == 0x20u && argc == 0 && n.size() > 4 && n.compare(0, 4, "get_") == 0) {
        const std::string_view prop(n.data() + 4, n.size() - 4);
        return prop == "Scheme" || prop == "Host" || prop == "Port" || prop == "AbsolutePath" ||
               prop == "Query" || prop == "Fragment" || prop == "IsAbsoluteUri" || prop == "IsDefaultPort" ||
               prop == "OriginalString" || prop == "AbsoluteUri" || prop == "IsFile" || prop == "IsUnc" ||
               prop == "Authority" || prop == "PathAndQuery" || prop == "UserInfo" || prop == "LocalPath" ||
               prop == "DnsSafeHost" || prop == "IdnHost" || prop == "HostNameType" || prop == "IsLoopback" ||
               prop == "UserEscaped";
    }
    return false;
}

bool LinkedUri::direct_uri_member_call(const Module& module, uint32_t token, Call& result) {
    if (token >> 24 != 10) return false;
    metadata::MemberIdentity ref;
    if (metadata::read_member_identity(module.pe, module.tables, token, ref)) return false;
    if (ref.assembly != uri_private_identity || !is_supported_uri_member(ref)) return false;
    const Type uri{Kind::Uri}, text{Kind::String}, integer{Kind::I32}, object{Kind::Object}, uri_out{Kind::UriAddress};
    const auto& n = ref.name;
    const auto& s = ref.signature;
    const auto make = [&](Type ret, std::initializer_list<Type> params, bool inst, Builtin b) {
        result = {{ret, params, inst}, inst ? uri : Type{}, token, b, 0};
        return true;
    };
    if (n == ".ctor" && s.size() == 4 && s[0] == 0x20 && s[1] == 1 && s[2] == 1 && s[3] == 0x0e)
        return make({}, {text}, true, Builtin::UriCtor);
    if (n == ".ctor" && s.size() >= 5 && s[0] == 0x20 && s[1] == 2 && s[2] == 1 && s[3] == 0x0e && s[4] == 0x11)
        return make({}, {text, integer}, true, Builtin::UriCtor);
    if (n == "TryCreate" && s.size() >= 7 && s[0] == 0 && s[1] == 3 && s[2] == 2 && s[3] == 0x0e && s[4] == 0x11)
        return make(integer, {text, integer, uri_out}, false, Builtin::Uri);
    if ((n == "op_Equality" || n == "op_Inequality") && s.size() >= 5 && s[0] == 0 && s[1] == 2 && s[2] == 2)
        return make(integer, {uri, uri}, false, Builtin::Uri);
    if (n == "Equals" && s.size() == 4 && s[0] == 0x20 && s[1] == 1 && s[2] == 2 && s[3] == 0x1c)
        return make(integer, {object}, true, Builtin::Uri);
    if (n == "Equals" && s.size() >= 5 && s[0] == 0x20 && s[1] == 1 && s[2] == 2 && s[3] == 0x12)
        return make(integer, {uri}, true, Builtin::Uri);
    if (n == "ToString" && s == std::vector<uint8_t>{0x20, 0, 0x0e})
        return make(text, {}, true, Builtin::Uri);
    if (n == "GetHashCode" && s == std::vector<uint8_t>{0x20, 0, 0x08})
        return make(integer, {}, true, Builtin::Uri);
    if (n.size() > 4 && n.compare(0, 4, "get_") == 0 && s.size() == 3 && s[0] == 0x20 && s[1] == 0) {
        if (s[2] == 0x0e) return make(text, {}, true, Builtin::Uri);
        if (s[2] == 0x02 || s[2] == 0x08) return make(integer, {}, true, Builtin::Uri);
    }
    return false;
}

LinkedUri::LinkedUri(const Module& uri_module, const Module& core_module)
    : uri_module_(uri_module), core_module_(core_module) {
    if (metadata::token_identity(uri_module_.pe, uri_module_.tables) != uri_private_identity)
        throw metadata::ParseError{4, 0, "invalid System.Private.Uri identity"};
    if (metadata::token_identity(core_module_.pe, core_module_.tables) != uri_core_identity)
        throw metadata::ParseError{4, 0, "invalid System.Private.CoreLib identity"};
    index_metadata();
}

std::string LinkedUri::resolve_type_name(uint32_t token) const {
    const uint32_t tbl = token >> 24;
    const uint32_t rid = token & 0xffffffu;
    if (tbl == 2) return uri_bind_detail::type_def_full_name(uri_module_, rid);
    if (tbl == 1) return uri_bind_detail::type_ref_full_name(uri_module_, rid);
    if (tbl == 0x1b && rid && rid <= uri_module_.tables.count(0x1b)) {
        const auto blob = uri_module_.tables.blob(uri_module_.tables.get(0x1b, rid, 0));
        const uint8_t* d = uri_module_.image.bytes.data() + blob.offset;
        std::string gbase;
        uint8_t es = 0;
        bool ro = false;
        if (uri_bind_detail::span_element_info(uri_module_, d, blob.size, gbase, es, ro)) return gbase;
    }
    return {};
}

uint32_t LinkedUri::type_from_sig(const uint8_t* data, size_t len, size_t& pos) const {
    size_t ap = pos;
    const uint8_t tag = uri_bind_detail::first_non_mod_tag(data, len, pos, ap);
    if (tag == 0x11u) { // VALUETYPE
        size_t q = ap + 1;
        uint32_t coded = 0;
        if (uri_bind_detail::read_comp(data, len, q, coded)) {
            const uint32_t tok = uri_bind_detail::decode_type_def_or_ref(coded);
            if ((tok >> 24) == 2) {
                const auto it = types_.find(tok);
                if (it != types_.end() && it->second.is_value_type && !it->second.is_enum) return tok;
            }
        }
    } else if (tag == 0x15u) { // GENERICINST
        size_t q = ap + 1;
        if (q < len && data[q] == 0x11u) {
            ++q;
            uint32_t coded = 0;
            if (uri_bind_detail::read_comp(data, len, q, coded)) {
                const uint32_t tok = uri_bind_detail::decode_type_def_or_ref(coded);
                if ((tok >> 24) == 2) {
                    const auto it = types_.find(tok);
                    if (it != types_.end() && it->second.is_value_type && !it->second.is_enum) return tok;
                } else if ((tok >> 24) == 1) {
                    const auto tn = uri_bind_detail::type_ref_full_name(uri_module_, tok & 0xffffffu);
                    if (tn == "System.ValueTuple`2") return 0x1b00000cu; // synthetic struct key for ValueTuple<int,int>
                }
            }
        }
    }
    return 0;
}

void LinkedUri::index_metadata() {
    const auto& t = uri_module_.tables;
    const uint32_t nt = t.count(2);
    const uint32_t nf = t.count(4);
    const uint32_t nm = t.count(6);

    // Map ClassLayout (table 15): Parent TypeDef RID -> ClassSize
    std::map<uint32_t, uint32_t> class_sizes;
    for (uint32_t rid = 1; rid <= t.count(15); ++rid) {
        const uint32_t size = t.get(15, rid, 1);
        const uint32_t parent = t.get(15, rid, 2);
        if (parent) class_sizes[0x02000000u | parent] = size;
    }

    // Pass 1: Create TypeInfo entries and owner maps
    for (uint32_t rid = 1; rid <= nt; ++rid) {
        const uint32_t tok = 0x02000000u | rid;
        TypeInfo info;
        info.token = tok;
        info.full_name = uri_bind_detail::type_def_full_name(uri_module_, rid);
        const uint32_t ext = t.get(2, rid, 3);
        const uint32_t ext_tok = uri_bind_detail::decode_type_def_or_ref(ext);
        if ((ext_tok >> 24) == 2) {
            info.base_type_def = ext_tok;
        } else if ((ext_tok >> 24) == 1) {
            const auto base_name = uri_bind_detail::type_ref_full_name(uri_module_, ext_tok & 0xffffffu);
            if (base_name == "System.ValueType") info.is_value_type = true;
            else if (base_name == "System.Enum") { info.is_value_type = true; info.is_enum = true; }
        }
        if (info.full_name == "<>y__InlineArray2`1") info.inline_array_len = 2;
        else if (info.full_name == "<>y__InlineArray3`1") info.inline_array_len = 3;
        else if (info.full_name == "<>y__InlineArray4`1") info.inline_array_len = 4;
        if (info.full_name == "System.Uri") uri_type_def_ = tok;
        if (info.full_name == "System.UriFormatException") uri_format_exception_def_ = tok;

        const uint32_t m0 = t.get(2, rid, 5);
        const uint32_t m1 = rid < nt ? t.get(2, rid + 1, 5) : (nm + 1);
        for (uint32_t mrid = m0; mrid < m1 && mrid <= nm; ++mrid) {
            const uint32_t mtok = 0x06000000u | mrid;
            method_owner_[mtok] = tok;
            if (t.string(t.get(6, mrid, 3)) == ".cctor") info.cctor_token = mtok;
        }
        types_.emplace(tok, std::move(info));
    }

    if (!uri_type_def_ || !uri_format_exception_def_)
        throw metadata::ParseError{4, 0, "missing System.Uri definitions in System.Private.Uri"};

    // Record key TypeRefs
    for (uint32_t rid = 1; rid <= t.count(1); ++rid) {
        const auto nm_str = uri_bind_detail::type_ref_full_name(uri_module_, rid);
        const uint32_t tok = 0x01000000u | rid;
        if (nm_str == "System.String") string_type_ref_ = tok;
        else if (nm_str == "System.ArgumentException") arg_exception_ref_ = tok;
        else if (nm_str == "System.Resources.MissingManifestResourceException") missing_manifest_ref_ = tok;
    }

    // Pass 2: Build flattened instance fields (base first) & static fields
    std::function<void(uint32_t, std::vector<uint32_t>&)> collect_instance_fields =
        [&](uint32_t ttok, std::vector<uint32_t>& out) {
            const auto& ti = types_.at(ttok);
            if (ti.base_type_def && types_.count(ti.base_type_def)) {
                collect_instance_fields(ti.base_type_def, out);
            }
            const uint32_t rid = ttok & 0xffffffu;
            const uint32_t f0 = t.get(2, rid, 4);
            const uint32_t f1 = rid < nt ? t.get(2, rid + 1, 4) : (nf + 1);
            for (uint32_t frid = f0; frid < f1 && frid <= nf; ++frid) {
                const uint32_t fflags = t.get(4, frid, 0);
                if (fflags & 0x40u) continue; // literal
                if (!(fflags & 0x10u)) out.push_back(0x04000000u | frid);
            }
        };

    for (uint32_t rid = 1; rid <= nt; ++rid) {
        const uint32_t tok = 0x02000000u | rid;
        auto& ti = types_.at(tok);
        std::vector<uint32_t> inst;
        collect_instance_fields(tok, inst);
        ti.instance_field_count = ti.inline_array_len ? ti.inline_array_len
                                                      : static_cast<uint32_t>(inst.size());
        ti.instance_field_struct_types.assign(ti.instance_field_count, 0);
        for (uint32_t slot = 0; slot < inst.size(); ++slot) {
            const uint32_t ftok = inst[slot];
            ti.field_slot[ftok] = slot;
            const auto sig = t.blob(t.get(4, ftok & 0xffffffu, 2));
            const uint8_t* sd = uri_module_.image.bytes.data() + sig.offset;
            size_t p = 1;
            const uint32_t st = sig.size > 1 ? type_from_sig(sd, sig.size, p) : 0;
            if (slot < ti.instance_field_struct_types.size()) ti.instance_field_struct_types[slot] = st;
            if (ti.is_enum && sig.size >= 2 && sd[0] == 0x06u) ti.enum_elem_tag = sd[1];
        }

        // Register direct fields (both instance and static) in fields_
        const uint32_t f0 = t.get(2, rid, 4);
        const uint32_t f1 = rid < nt ? t.get(2, rid + 1, 4) : (nf + 1);
        for (uint32_t frid = f0; frid < f1 && frid <= nf; ++frid) {
            const uint32_t fflags = t.get(4, frid, 0);
            if (fflags & 0x40u) continue;
            const uint32_t ftok = 0x04000000u | frid;
            FieldInfo fi;
            fi.token = ftok;
            fi.owner_type_def = tok;
            fi.is_static = (fflags & 0x10u) != 0;
            if (!fi.is_static) fi.slot = ti.field_slot.at(ftok);
            const auto sig = t.blob(t.get(4, frid, 2));
            const uint8_t* sd = uri_module_.image.bytes.data() + sig.offset;
            if (sig.size >= 2 && sd[0] == 0x06u) {
                size_t p = 1;
                fi.struct_type = type_from_sig(sd, sig.size, p);
                size_t ap = 1;
                const uint8_t tag = uri_bind_detail::first_non_mod_tag(sd, sig.size, 1, ap);
                if (uri_bind_detail::is_primitive_i64_tag(tag)) {
                    fi.is_i64 = true;
                } else if (tag == 0x11u) {
                    size_t q = ap + 1;
                    uint32_t coded = 0;
                    if (uri_bind_detail::read_comp(sd, sig.size, q, coded)) {
                        const uint32_t vtok = uri_bind_detail::decode_type_def_or_ref(coded);
                        const auto vit = types_.find(vtok);
                        if (vit != types_.end() && vit->second.is_enum) {
                            const uint32_t vrid = vtok & 0xffffffu;
                            const uint32_t vf0 = t.get(2, vrid, 4);
                            if (vf0 && vf0 <= nf) {
                                const auto vsig = t.blob(t.get(4, vf0, 2));
                                const uint8_t* vsd = uri_module_.image.bytes.data() + vsig.offset;
                                if (vsig.size >= 2 && uri_bind_detail::is_primitive_i64_tag(vsd[1])) fi.is_i64 = true;
                            }
                        }
                    }
                }
            }
            fields_.emplace(ftok, fi);
        }
    }

    // Pass 3: FieldRVA (table 29)
    for (uint32_t rid = 1; rid <= t.count(29); ++rid) {
        const uint32_t rva = t.get(29, rid, 0);
        const uint32_t frid = t.get(29, rid, 1);
        const uint32_t ftok = 0x04000000u | frid;
        auto it = fields_.find(ftok);
        if (it == fields_.end()) throw metadata::ParseError{3, 0, "invalid FieldRVA target"};
        const auto sig = t.blob(t.get(4, frid, 2));
        const uint8_t* sd = uri_module_.image.bytes.data() + sig.offset;
        uint32_t rva_size = 0;
        if (sig.size >= 2 && sd[0] == 0x06u) {
            if (sd[1] == 0x0au || sd[1] == 0x0bu) rva_size = 8;
            else if (sd[1] == 0x08u || sd[1] == 0x09u) rva_size = 4;
            else if (sd[1] == 0x06u || sd[1] == 0x07u || sd[1] == 0x03u) rva_size = 2;
            else if (sd[1] == 0x04u || sd[1] == 0x05u) rva_size = 1;
            else if (sd[1] == 0x11u) {
                size_t q = 2;
                uint32_t coded = 0;
                if (uri_bind_detail::read_comp(sd, sig.size, q, coded)) {
                    const uint32_t vtok = uri_bind_detail::decode_type_def_or_ref(coded);
                    const auto cs = class_sizes.find(vtok);
                    if (cs != class_sizes.end()) rva_size = cs->second;
                }
            }
        }
        if (!rva_size || rva_size > 65536u) throw metadata::ParseError{3, 0, "invalid FieldRVA size"};
        const auto range = uri_module_.pe.map_payload_rva(rva, 0, "System.Private.Uri FieldRVA");
        if (range.size < rva_size) throw metadata::ParseError{3, 0, "truncated FieldRVA payload"};
        it->second.is_rva = true;
        it->second.rva_file_offset = static_cast<uint32_t>(range.offset);
        it->second.rva_size = rva_size;
    }
}

const Method& LinkedUri::method_at(uint32_t token) const {
    const uint32_t rid = token & 0xffffffu;
    if ((token >> 24) != 6 || !rid || rid > uri_module_.image.methods.size())
        throw metadata::ParseError{3, 0, "invalid System.Private.Uri MethodDef"};
    return uri_module_.image.methods[rid - 1];
}

uint32_t LinkedUri::find_uri_override(UriOverrideKind kind) const {
    const auto& t = uri_module_.tables;
    const uint32_t rid = uri_type_def_ & 0xffffffu;
    const uint32_t nt = t.count(2);
    const uint32_t m0 = t.get(2, rid, 5);
    const uint32_t m1 = rid < nt ? t.get(2, rid + 1, 5) : (t.count(6) + 1);
    const char* want_name = kind == UriOverrideKind::ToString ? "ToString"
                          : kind == UriOverrideKind::EqualsObject ? "Equals"
                          : "GetHashCode";
    const std::vector<uint8_t> want_sig = kind == UriOverrideKind::ToString ? std::vector<uint8_t>{0x20, 0, 0x0e}
                                        : kind == UriOverrideKind::EqualsObject ? std::vector<uint8_t>{0x20, 1, 0x02, 0x1c}
                                        : std::vector<uint8_t>{0x20, 0, 0x08};
    for (uint32_t mrid = m0; mrid < m1 && mrid <= uri_module_.image.methods.size(); ++mrid) {
        const auto& m = uri_module_.image.methods[mrid - 1];
        if (m.name != want_name || m.signature_size != want_sig.size()) continue;
        if (std::equal(want_sig.begin(), want_sig.end(), uri_module_.image.bytes.data() + m.signature_offset))
            return m.token;
    }
    throw metadata::ParseError{4, 0, "missing System.Uri override method"};
}

std::u16string LinkedUri::read_user_string(uint32_t token) const {
    const auto it = user_strings_.find(token);
    if (it != user_strings_.end()) return it->second;
    if ((token >> 24) != 0x70u) throw metadata::ParseError{3, 0, "invalid UserString token"};
    const uint32_t off = token & 0xffffffu;
    const auto us = uri_module_.pe.stream("#US");
    if (off >= us.size) throw metadata::ParseError{3, 0, "UserString offset out of range"};
    const uint8_t* base = uri_module_.image.bytes.data() + us.offset;
    size_t pos = off;
    uint32_t byte_len = 0;
    if (!uri_bind_detail::read_comp(base, us.size, pos, byte_len) || pos + byte_len > us.size)
        throw metadata::ParseError{3, 0, "truncated UserString"};
    if (!byte_len) return {};
    const uint32_t char_count = (byte_len - 1u) / 2u;
    std::u16string result;
    result.reserve(char_count);
    for (uint32_t i = 0; i < char_count; ++i) {
        const uint16_t ch = static_cast<uint16_t>(base[pos + 2u * i]) |
                            (static_cast<uint16_t>(base[pos + 2u * i + 1u]) << 8);
        result.push_back(static_cast<char16_t>(ch));
    }
    return result;
}

uint32_t LinkedUri::resolve_core_method(std::string_view type_name, std::string_view method_name,
                                        const std::vector<uint8_t>& uri_sig, uint32_t generic_arity,
                                        bool is_ctor_or_instance) const {
    const auto& ct = core_module_.tables;
    const uint32_t nt = ct.count(2);
    const uint32_t nm = ct.count(6);
    uint32_t found_type = 0;
    for (uint32_t rid = 1; rid <= nt; ++rid) {
        if (uri_bind_detail::type_def_full_name(core_module_, rid) == type_name) {
            found_type = rid;
            break;
        }
    }
    if (!found_type) return 0;
    const uint32_t m0 = ct.get(2, found_type, 5);
    const uint32_t m1 = found_type < nt ? ct.get(2, found_type + 1, 5) : (nm + 1);
    uint32_t best = 0;
    for (uint32_t mrid = m0; mrid < m1 && mrid <= core_module_.image.methods.size(); ++mrid) {
        const auto& m = core_module_.image.methods[mrid - 1];
        if (m.name != method_name) continue;
        const uint8_t* csig = core_module_.image.bytes.data() + m.signature_offset;
        if (uri_bind_detail::match_sig_shape(uri_sig, csig, m.signature_size, uri_module_, core_module_)) {
            return m.token;
        }
        // Fallback: match arity + generic flag if TypeRef/TypeDef normalization differed
        bool uh = false, ch = false;
        uint16_t up = 0, cp = 0;
        size_t ur = 0, cr = 0;
        if (uri_bind_detail::read_method_sig_header(uri_sig.data(), uri_sig.size(), uh, up, ur) &&
            uri_bind_detail::read_method_sig_header(csig, m.signature_size, ch, cp, cr) &&
            uh == ch && up == cp && uh == is_ctor_or_instance &&
            (((csig[0] & 0x10u) != 0) == (generic_arity > 0))) {
            if (!best) best = m.token;
        }
    }
    return best;
}

LinkedUri::ExternalTarget LinkedUri::resolve_external(uint32_t token) {
    const auto cached = externals_.find(token);
    if (cached != externals_.end()) return cached->second;

    const auto& t = uri_module_.tables;
    const uint32_t tbl = token >> 24;
    const uint32_t rid = token & 0xffffffu;
    ExternalTarget ext;

    uint32_t mr_rid = 0;
    uint32_t generic_arity = 0;
    std::vector<uint8_t> inst_blob;

    if (tbl == 0x2b) {
        if (!rid || rid > t.count(0x2b)) throw metadata::ParseError{3, 0, "invalid MethodSpec"};
        const uint32_t meth = t.get(0x2b, rid, 0);
        const auto ib = t.blob(t.get(0x2b, rid, 1));
        inst_blob.assign(uri_module_.image.bytes.data() + ib.offset,
                         uri_module_.image.bytes.data() + ib.offset + ib.size);
        if (inst_blob.size() >= 2 && inst_blob[0] == 0x0au) generic_arity = inst_blob[1];
        if ((meth & 1u) == 0) {
            // Local generic MethodDef inside System.Private.Uri.dll!
            const uint32_t mtok = 0x06000000u | (meth >> 1);
            const auto& m = method_at(mtok);
            const uint8_t* msig = uri_module_.image.bytes.data() + m.signature_offset;
            size_t ret_pos = 0;
            if (!uri_bind_detail::read_method_sig_header(msig, m.signature_size, ext.has_this, ext.param_count, ret_pos))
                throw metadata::ParseError{3, 0, "invalid local MethodSpec signature"};
            size_t ap = ret_pos;
            ext.returns_void = (uri_bind_detail::first_non_mod_tag(msig, m.signature_size, ret_pos, ap) == 0x01u);
            ext.kind = ExternalTarget::Kind::LocalMethodSpec;
            ext.target_token = mtok;
            ext.owner_type = m.type;
            ext.member_name = m.name;
            externals_.emplace(token, ext);
            return ext;
        }
        mr_rid = meth >> 1;
    } else if (tbl == 0x0a) {
        mr_rid = rid;
    } else {
        throw metadata::ParseError{3, 0, "invalid external token"};
    }

    if (!mr_rid || mr_rid > t.count(10)) throw metadata::ParseError{3, 0, "invalid MemberRef"};
    const uint32_t parent = t.get(10, mr_rid, 0);
    const std::string name(t.string(t.get(10, mr_rid, 1)));
    const auto sb = t.blob(t.get(10, mr_rid, 2));
    const std::vector<uint8_t> sig(uri_module_.image.bytes.data() + sb.offset,
                                   uri_module_.image.bytes.data() + sb.offset + sb.size);
    if (sig.empty()) throw metadata::ParseError{3, 0, "empty MemberRef signature"};

    std::string owner;
    uint32_t local_td = 0;
    const uint32_t ptag = parent & 7u;
    const uint32_t prid = parent >> 3;
    if (ptag == 1) {
        owner = uri_bind_detail::type_ref_full_name(uri_module_, prid);
    } else if (ptag == 0) {
        owner = uri_bind_detail::type_def_full_name(uri_module_, prid);
        local_td = 0x02000000u | prid;
    } else if (ptag == 4 && prid && prid <= t.count(0x1b)) {
        const auto tsb = t.blob(t.get(0x1b, prid, 0));
        const uint8_t* td = uri_module_.image.bytes.data() + tsb.offset;
        if (uri_bind_detail::span_element_info(uri_module_, td, tsb.size, owner, ext.span_elem_size, ext.span_read_only)) {
            size_t q = 2;
            uint32_t coded = 0;
            if (uri_bind_detail::read_comp(td, tsb.size, q, coded)) {
                const uint32_t btok = uri_bind_detail::decode_type_def_or_ref(coded);
                if ((btok >> 24) == 2) local_td = btok;
            }
        }
    }

    ext.owner_type = owner;
    ext.member_name = name;

    // Field MemberRef (sig[0] == 0x06)
    if (sig[0] == 0x06u) {
        if (local_td && types_.count(local_td)) {
            // Local generic struct field (e.g. ValueListBuilder<T>._span / _arrayFromPool / _pos)
            const uint32_t lr = local_td & 0xffffffu;
            const uint32_t f0 = t.get(2, lr, 4);
            const uint32_t f1 = lr < t.count(2) ? t.get(2, lr + 1, 4) : (t.count(4) + 1);
            for (uint32_t frid = f0; frid < f1 && frid <= t.count(4); ++frid) {
                if (t.string(t.get(4, frid, 1)) == name) {
                    ext.kind = ExternalTarget::Kind::LocalFieldSpec;
                    ext.target_token = 0x04000000u | frid;
                    ext.local_type_def = local_td;
                    externals_.emplace(token, ext);
                    return ext;
                }
            }
        }
        if (owner == "System.ValueTuple`2" && (name == "Item1" || name == "Item2")) {
            ext.kind = ExternalTarget::Kind::LocalFieldSpec;
            ext.target_token = name == "Item1" ? 0u : 1u;
            ext.local_type_def = 0x1b00000cu;
            externals_.emplace(token, ext);
            return ext;
        }
        if (owner == "System.String" && name == "Empty") {
            ext.kind = ExternalTarget::Kind::CoreStaticField;
            ext.service = UriCoreService::StringEmptyField;
            externals_.emplace(token, ext);
            return ext;
        }
        if (owner == "System.BitConverter" && name == "IsLittleEndian") {
            ext.kind = ExternalTarget::Kind::CoreStaticField;
            ext.service = UriCoreService::BitConverterIsLittleEndian;
            externals_.emplace(token, ext);
            return ext;
        }
        throw metadata::ParseError{5, 0, "unsupported external field in System.Private.Uri"};
    }

    // Method MemberRef on a local generic TypeDef (e.g. ValueListBuilder<T>::Append / Dispose / Grow)
    if (local_td && types_.count(local_td)) {
        const uint32_t lr = local_td & 0xffffffu;
        const uint32_t m0 = t.get(2, lr, 5);
        const uint32_t m1 = lr < t.count(2) ? t.get(2, lr + 1, 5) : (t.count(6) + 1);
        for (uint32_t mrid = m0; mrid < m1 && mrid <= uri_module_.image.methods.size(); ++mrid) {
            const auto& m = uri_module_.image.methods[mrid - 1];
            if (m.name != name) continue;
            const uint8_t* msig = uri_module_.image.bytes.data() + m.signature_offset;
            size_t rpos = 0;
            bool mh = false; uint16_t mp = 0;
            bool rh = false; uint16_t rp = 0; size_t rr = 0;
            if (uri_bind_detail::read_method_sig_header(msig, m.signature_size, mh, mp, rpos) &&
                uri_bind_detail::read_method_sig_header(sig.data(), sig.size(), rh, rp, rr) &&
                mh == rh && mp == rp) {
                ext.kind = ExternalTarget::Kind::LocalMethodSpec;
                ext.target_token = m.token;
                ext.has_this = mh;
                ext.param_count = mp;
                size_t ap = rpos;
                ext.returns_void = (uri_bind_detail::first_non_mod_tag(msig, m.signature_size, rpos, ap) == 0x01u);
                ext.local_type_def = local_td;
                externals_.emplace(token, ext);
                return ext;
            }
        }
        throw metadata::ParseError{3, 0, "unresolved local generic method in System.Private.Uri"};
    }

    size_t ret_pos = 0;
    if (!uri_bind_detail::read_method_sig_header(sig.data(), sig.size(), ext.has_this, ext.param_count, ret_pos))
        throw metadata::ParseError{3, 0, "invalid MemberRef method signature"};
    size_t ap = ret_pos;
    ext.returns_void = (uri_bind_detail::first_non_mod_tag(sig.data(), sig.size(), ret_pos, ap) == 0x01u);

    const uint32_t core_tok = resolve_core_method(owner, name, sig, generic_arity, ext.has_this);
    if (!core_tok) throw metadata::ParseError{5, 0, "unresolved CoreLib dependency in System.Private.Uri"};
    ext.target_token = core_tok;
    ext.kind = ExternalTarget::Kind::CoreService;

    // Classify exact CoreLib service
    const uint16_t pc = ext.param_count;
    if (owner == "System.Object") {
        if (name == ".ctor" && pc == 0) ext.service = UriCoreService::ObjectCtor;
        else if (name == "GetType" && pc == 0) ext.service = UriCoreService::ObjectGetType;
        else if (name == "ToString" && pc == 0) ext.service = UriCoreService::ObjectToString;
        else if (name == "GetHashCode" && pc == 0) ext.service = UriCoreService::ObjectGetHashCode;
        else if (name == "Equals" && pc == 1) ext.service = UriCoreService::ObjectEquals;
    } else if (owner == "System.ArgumentNullException" && name == "ThrowIfNull" && pc == 2) {
        ext.service = UriCoreService::ArgumentNullThrowIfNull;
        ext.kind = ExternalTarget::Kind::CoreThrowIfNull;
        const auto& tm = core_module_.image.methods.at((core_tok & 0xffffffu) - 1);
        Function f_check; f_check.method = &tm;
        decode(core_module_, f_check);
        for (const auto& ins : f_check.code) {
            if (ins.op == 0x28 && (ins.operand >> 24) == 6) {
                ext.helper_token = ins.operand;
                ext.helper_il = ins.il;
                const auto& thm = core_module_.image.methods.at((ins.operand & 0xffffffu) - 1);
                Function f_throw; f_throw.method = &thm;
                decode(core_module_, f_throw);
                for (const auto& tins : f_throw.code) {
                    if (tins.op == 0x73 && (tins.operand >> 24) == 6) ext.helper_ctor_token = tins.operand;
                    if (tins.op == 0x7a) ext.helper_throw_il = tins.il;
                }
                break;
            }
        }
        if (!ext.helper_token || !ext.helper_ctor_token)
            throw metadata::ParseError{4, 0, "unexpected ArgumentNullException.ThrowIfNull body"};
    } else if (owner == "System.ArgumentException" && name == ".ctor") {
        if (pc == 1) ext.service = UriCoreService::ArgumentExceptionCtor1;
        else if (pc == 2) ext.service = UriCoreService::ArgumentExceptionCtor2;
    } else if (owner == "System.ArgumentOutOfRangeException") {
        if (name == ".ctor" && pc == 1) ext.service = UriCoreService::ArgumentOutOfRangeCtor1;
        else if (name == ".ctor" && pc == 3) ext.service = UriCoreService::ArgumentOutOfRangeCtor3;
        else if (name.compare(0, 7, "ThrowIf") == 0) ext.service = UriCoreService::ArgumentOutOfRangeThrowIf;
    } else if (owner == "System.InvalidOperationException" && name == ".ctor" && pc == 1) {
        ext.service = UriCoreService::InvalidOperationCtor1;
    } else if (owner == "System.FormatException" && name == ".ctor") {
        if (pc == 0) ext.service = UriCoreService::FormatExceptionCtor0;
        else if (pc == 1) ext.service = UriCoreService::FormatExceptionCtor1;
    } else if (owner == "System.Type") {
        if (name == "GetTypeFromHandle" && pc == 1) ext.service = UriCoreService::TypeGetTypeFromHandle;
        else if (name == "op_Equality" && pc == 2) ext.service = UriCoreService::TypeOpEquality;
        else if (name == "get_IsPrimitive" && pc == 0) ext.service = UriCoreService::TypeGetIsPrimitive;
    } else if (owner == "System.Array") {
        if (name == "Clear" && pc == 3) ext.service = UriCoreService::ArrayClear;
        else if (name == "Empty" && pc == 0) ext.service = UriCoreService::ArrayEmpty;
    } else if (owner == "System.OperatingSystem" && name == "IsWindows" && pc == 0) {
        ext.service = UriCoreService::OperatingSystemIsWindows;
    } else if (owner == "System.AppContext" && name == "TryGetSwitch" && pc == 2) {
        ext.service = UriCoreService::AppContextTryGetSwitch;
    } else if (owner == "System.Globalization.CultureInfo" && name == "get_InvariantCulture" && pc == 0) {
        ext.service = UriCoreService::CultureInfoInvariant;
    } else if (owner == "System.StringComparer") {
        if (name == "get_OrdinalIgnoreCase" && pc == 0) ext.service = UriCoreService::StringComparerOrdinalIgnoreCase;
        else if (name == "GetHashCode" && pc == 1) ext.service = UriCoreService::StringComparerGetHashCode;
    } else if (owner == "System.Runtime.CompilerServices.RuntimeHelpers" && name == "InitializeArray" && pc == 2) {
        ext.service = UriCoreService::RuntimeHelpersInitializeArray;
    } else if (owner == "System.Resources.ResourceManager") {
        if (name == ".ctor" && pc == 1) ext.service = UriCoreService::ResourceManagerCtor;
        else if (name == "GetString" && pc == 1) ext.service = UriCoreService::ResourceManagerGetString;
    } else if (owner == "System.Threading.Interlocked") {
        if (name == "Or" && pc == 2) ext.service = UriCoreService::InterlockedOrU64;
        else if (name == "CompareExchange" && pc == 3) ext.service = UriCoreService::InterlockedCompareExchange;
    } else if (owner == "System.Threading.Monitor") {
        if (name == "Enter" && pc == 2) ext.service = UriCoreService::MonitorEnter;
        else if (name == "Exit" && pc == 1) ext.service = UriCoreService::MonitorExit;
    } else if (owner == "System.Runtime.CompilerServices.Unsafe") {
        if (name == "As" && pc == 1) ext.service = UriCoreService::UnsafeAs;
        else if (name == "AsRef" && pc == 1) ext.service = UriCoreService::UnsafeAsRef;
        else if (name == "Add" && pc == 2) ext.service = UriCoreService::UnsafeAdd;
        else if (name == "AreSame" && pc == 2) ext.service = UriCoreService::UnsafeAreSame;
    } else if (owner == "System.Runtime.InteropServices.MemoryMarshal") {
        if (name == "GetReference" && pc == 1) ext.service = UriCoreService::MemoryMarshalGetReference;
        else if (name == "CreateSpan" && pc == 2) ext.service = UriCoreService::MemoryMarshalCreateSpan;
        else if (name == "CreateReadOnlySpan" && pc == 2) ext.service = UriCoreService::MemoryMarshalCreateReadOnlySpan;
    } else if (owner == "System.Buffers.SearchValues" && name == "Create" && pc == 1) {
        ext.service = UriCoreService::SearchValuesCreate;
    } else if (owner == "System.Buffers.SearchValues`1" && name == "Contains" && pc == 1) {
        ext.service = UriCoreService::SearchValuesContains;
    } else if (owner == "System.Globalization.IdnMapping") {
        if (name == ".ctor" && pc == 0) ext.service = UriCoreService::IdnMappingCtor;
        else if (name == "GetAscii" && pc == 1) ext.service = UriCoreService::IdnMappingGetAscii1;
        else if (name == "GetAscii" && pc == 3) ext.service = UriCoreService::IdnMappingGetAscii;
        else if (name == "GetUnicode" && pc == 1) ext.service = UriCoreService::IdnMappingGetUnicode1;
        else if (name == "GetUnicode" && pc == 3) ext.service = UriCoreService::IdnMappingGetUnicode3;
    } else if (owner == "System.Collections.Hashtable") {
        if (name == ".ctor" && pc == 1) ext.service = UriCoreService::HashtableCtor;
        else if (name == "get_Count" && pc == 0) ext.service = UriCoreService::HashtableGetCount;
        else if (name == "get_Item" && pc == 1) ext.service = UriCoreService::HashtableGetItem;
        else if (name == "set_Item" && pc == 2) ext.service = UriCoreService::HashtableSetItem;
        else if (name == "Add" && pc == 2) ext.service = UriCoreService::HashtableAdd;
        else if (name == "Remove" && pc == 1) ext.service = UriCoreService::HashtableRemove;
    } else if (owner == "System.Buffers.ArrayPool`1") {
        if (name == "get_Shared" && pc == 0) ext.service = UriCoreService::ArrayPoolShared;
        else if (name == "Rent" && pc == 1) ext.service = UriCoreService::ArrayPoolRent;
        else if (name == "Return" && pc == 2) ext.service = UriCoreService::ArrayPoolReturn;
    } else if (owner == "System.Buffers.SpanAction`2" && name == ".ctor" && pc == 2) {
        ext.service = UriCoreService::SpanActionCtor;
    } else if (owner == "System.Char") {
        if (name == "IsAscii") ext.service = UriCoreService::CharIsAscii;
        else if (name == "IsAsciiDigit") ext.service = UriCoreService::CharIsAsciiDigit;
        else if (name == "IsAsciiHexDigit") ext.service = UriCoreService::CharIsAsciiHexDigit;
        else if (name == "IsAsciiLetter") ext.service = UriCoreService::CharIsAsciiLetter;
        else if (name == "IsAsciiLetterOrDigit") ext.service = UriCoreService::CharIsAsciiLetterOrDigit;
        else if (name == "IsBetween") ext.service = UriCoreService::CharIsBetween;
        else if (name == "IsHighSurrogate") ext.service = UriCoreService::CharIsHighSurrogate;
        else if (name == "IsLetter") ext.service = UriCoreService::CharIsLetter;
        else if (name == "ToLowerInvariant") ext.service = UriCoreService::CharToLowerInvariant;
    } else if (owner == "System.Text.Ascii" && name == "IsValid" && pc == 1) {
        ext.service = UriCoreService::AsciiIsValid;
    } else if (owner == "System.Buffers.Binary.BinaryPrimitives" && name == "ReadInt32BigEndian" && pc == 1) {
        ext.service = UriCoreService::BinaryReadInt32BigEndian;
    } else if (owner == "System.Numerics.INumberBase`1" && name == "CreateTruncating" && pc == 1) {
        ext.service = UriCoreService::NumberCreateTruncating;
    } else if (owner == "System.Numerics.IEqualityOperators`3") {
        if (name == "op_Equality" && pc == 2) ext.service = UriCoreService::GenericEqualityOpEq;
        else if (name == "op_Inequality" && pc == 2) ext.service = UriCoreService::GenericEqualityOpNeq;
    } else if (owner == "System.Math") {
        if (name == "Max" && pc == 2) {
            ext.service = (sig.size() >= 3 && sig[2] == 0x08u) ? UriCoreService::MathMaxI32 : UriCoreService::MathMaxU32;
        } else if (name == "Min" && pc == 2) {
            ext.service = UriCoreService::MathMinU32;
        }
    } else if (owner == "System.String") {
        if (name == ".ctor" && pc == 1) ext.service = UriCoreService::StringCtorSpan;
        else if (name == ".ctor" && pc == 3) ext.service = UriCoreService::StringCtorCharArray3;
        else if (name == "get_Chars" && pc == 1) ext.service = UriCoreService::StringGetChars;
        else if (name == "get_Length" && pc == 0) ext.service = UriCoreService::StringGetLength;
        else if (name == "GetPinnableReference" && pc == 0) ext.service = UriCoreService::StringGetPinnableReference;
        else if (name == "IsNullOrEmpty" && pc == 1) ext.service = UriCoreService::StringIsNullOrEmpty;
        else if (name == "Equals" && ext.has_this && pc == 1) ext.service = UriCoreService::StringEquals1;
        else if (name == "Equals" && ext.has_this && pc == 2) ext.service = UriCoreService::StringEquals2Inst;
        else if (name == "Equals" && !ext.has_this && pc == 3) ext.service = UriCoreService::StringEquals3;
        else if (name == "Compare" && pc == 3) ext.service = UriCoreService::StringCompare3;
        else if (name == "op_Equality" && pc == 2) ext.service = UriCoreService::StringOpEquality;
        else if (name == "op_Inequality" && pc == 2) ext.service = UriCoreService::StringOpInequality;
        else if (name == "Concat" && pc == 1) ext.service = UriCoreService::StringConcatArray;
        else if (name == "Concat" && pc == 2) {
            ext.service = (sig.size() == 5 && sig[3] == 0x0e && sig[4] == 0x0e)
                ? UriCoreService::StringConcat2 : UriCoreService::StringConcatSpans2;
        } else if (name == "Concat" && pc == 3) {
            ext.service = (sig.size() == 6 && sig[3] == 0x0e && sig[4] == 0x0e && sig[5] == 0x0e)
                ? UriCoreService::StringConcat3 : UriCoreService::StringConcatSpans3;
        } else if (name == "Concat" && pc == 4) ext.service = UriCoreService::StringConcatSpans4;
        else if (name == "Contains" && pc == 1) ext.service = UriCoreService::StringContainsChar;
        else if (name == "CopyTo" && pc == 1) ext.service = UriCoreService::StringCopyTo;
        else if (name == "IndexOf" && pc == 1) ext.service = UriCoreService::StringIndexOfChar;
        else if (name == "IndexOf" && pc == 2) ext.service = UriCoreService::StringIndexOfCharFrom;
        else if (name == "StartsWith" && pc == 1) ext.service = UriCoreService::StringStartsWithChar;
        else if (name == "StartsWith" && pc == 2) ext.service = UriCoreService::StringStartsWith;
        else if (name == "EndsWith" && pc == 1) ext.service = UriCoreService::StringEndsWithChar;
        else if (name == "Substring" && pc == 1) ext.service = UriCoreService::StringSubstring1;
        else if (name == "Substring" && pc == 2) ext.service = UriCoreService::StringSubstring2;
        else if (name == "ToLowerInvariant" && pc == 0) ext.service = UriCoreService::StringToLowerInvariant;
        else if (name == "Remove" && pc == 2) ext.service = UriCoreService::StringRemove2;
        else if (name == "Insert" && pc == 2) ext.service = UriCoreService::StringInsert2;
        else if (name == "Replace" && pc == 2) ext.service = UriCoreService::StringReplaceChar;
        else if (name == "Replace" && pc == 3) ext.service = UriCoreService::StringReplaceStrComp;
        else if (name == "Trim" && pc == 1) ext.service = UriCoreService::StringTrimChars;
        else if (name == "Format" && pc == 2) ext.service = UriCoreService::StringFormat2;
        else if (name == "Format" && pc == 3) ext.service = UriCoreService::StringFormat3;
        else if (name == "Join" && pc == 2) ext.service = UriCoreService::StringJoinSpan;
        else if (name == "Create" && pc == 3) {
            ext.service = UriCoreService::StringCreate;
            ext.kind = ExternalTarget::Kind::CoreStringCreate;
            const auto& cm = core_module_.image.methods.at((core_tok & 0xffffffu) - 1);
            Function f_create; f_create.method = &cm;
            decode(core_module_, f_create);
            for (const auto& ins : f_create.code) {
                if (ins.op == 0x6f && (ins.operand >> 24) == 0x0a) {
                    ext.helper_token = ins.operand;
                    ext.helper_il = ins.il;
                }
            }
            if (!ext.helper_token)
                throw metadata::ParseError{4, 0, "unexpected String.Create body"};
        }
    } else if (owner == "System.StringNormalizationExtensions" && name == "TryNormalize" && pc == 4) {
        ext.service = UriCoreService::StringNormalizationTryNormalize;
    } else if (owner == "System.MemoryExtensions") {
        if (name == "AsSpan" && pc == 1) ext.service = UriCoreService::MemExtAsSpan1;
        else if (name == "AsSpan" && pc == 2) {
            ext.service = generic_arity ? UriCoreService::MemExtAsSpanArray2 : UriCoreService::MemExtAsSpan2;
        } else if (name == "AsSpan" && pc == 3) {
            ext.service = generic_arity ? UriCoreService::MemExtAsSpanArray3 : UriCoreService::MemExtAsSpan3;
        } else if (name == "Equals" && pc == 3) ext.service = UriCoreService::MemExtEquals;
        else if (name == "StartsWith" && pc == 3) ext.service = UriCoreService::MemExtStartsWith;
        else if (name == "ToLowerInvariant" && pc == 2) ext.service = UriCoreService::MemExtToLowerInvariant;
        else if (name == "ContainsAny" && pc == 2) ext.service = UriCoreService::MemExtContainsAnySearch;
        else if (name == "ContainsAnyExcept" && pc == 2) ext.service = UriCoreService::MemExtContainsAnyExcept;
        else if (name == "ContainsAnyInRange" && pc == 3) ext.service = UriCoreService::MemExtContainsAnyInRange;
        else if (name == "IndexOf" && pc == 2) ext.service = UriCoreService::MemExtIndexOf;
        else if (name == "IndexOfAny" && pc == 3) ext.service = UriCoreService::MemExtIndexOfAny2;
        else if (name == "IndexOfAny" && pc == 2) {
            size_t p = ret_pos;
            uri_bind_detail::skip_sig_type(sig.data(), sig.size(), p);
            uri_bind_detail::skip_sig_type(sig.data(), sig.size(), p);
            std::string arg1_base; uint8_t es = 0; bool ro = false;
            if (p < sig.size() && uri_bind_detail::span_element_info(uri_module_, sig.data() + p, sig.size() - p, arg1_base, es, ro) &&
                arg1_base == "System.Buffers.SearchValues`1") {
                ext.service = UriCoreService::MemExtIndexOfAnySearch;
            } else {
                ext.service = UriCoreService::MemExtIndexOfAnySpan;
            }
        } else if (name == "IndexOfAnyExcept" && pc == 2) ext.service = UriCoreService::MemExtIndexOfAnyExceptSearch;
        else if (name == "IndexOfAnyInRange" && pc == 3) ext.service = UriCoreService::MemExtIndexOfAnyInRange;
        else if (name == "LastIndexOfAny" && pc == 2) ext.service = UriCoreService::MemExtLastIndexOfAnySearch;
        else if (name == "Replace" && pc == 3) ext.service = UriCoreService::MemExtReplace;
        else if (name == "SequenceEqual" && pc == 2) ext.service = UriCoreService::MemExtSequenceEqual;
        else if (name == "Overlaps" && pc == 2) ext.service = UriCoreService::MemExtOverlaps;
    } else if (owner == "System.Span`1" || owner == "System.ReadOnlySpan`1") {
        if (name == ".ctor" && pc == 2) ext.service = UriCoreService::SpanCtorPtrLen;
        else if (name == "CopyTo" && pc == 1) ext.service = UriCoreService::SpanCopyTo;
        else if (name == "TryCopyTo" && pc == 1) ext.service = UriCoreService::SpanTryCopyTo;
        else if (name == "Slice" && pc == 1) ext.service = UriCoreService::SpanSlice1;
        else if (name == "Slice" && pc == 2) ext.service = UriCoreService::SpanSlice2;
        else if (name == "Clear" && pc == 0) ext.service = UriCoreService::SpanClear;
        else if (name == "ToArray" && pc == 0) ext.service = UriCoreService::SpanToArray;
        else if (name == "get_IsEmpty" && pc == 0) ext.service = UriCoreService::SpanGetIsEmpty;
        else if (name == "get_Empty" && pc == 0) ext.service = UriCoreService::SpanGetEmpty;
        else if (name == "get_Item" && pc == 1) ext.service = UriCoreService::SpanGetItem;
        else if (name == "get_Length" && pc == 0) ext.service = UriCoreService::SpanGetLength;
        else if (name == "op_Implicit" && pc == 1) {
            size_t p = ret_pos;
            uri_bind_detail::skip_sig_type(sig.data(), sig.size(), p);
            ext.service = (p < sig.size() && sig[p] == 0x1du)
                ? UriCoreService::SpanOpImplicitFromArray
                : UriCoreService::SpanOpImplicitToReadOnly;
        }
    } else if (owner == "System.UInt16") {
        if (name == "ToString" && pc == 1) ext.service = UriCoreService::UInt16ToStringProvider;
        else if (name == "TryFormat" && pc == 4) ext.service = UriCoreService::UInt16TryFormat;
    } else if (owner == "System.Int32" && name == "TryFormat" && pc == 4) {
        ext.service = UriCoreService::Int32TryFormat;
    } else if (owner == "System.Byte" && name == "TryFormat" && pc == 4) {
        ext.service = UriCoreService::ByteTryFormat;
    } else if (owner == "System.Text.Rune") {
        if (name == ".ctor" && pc == 2) ext.service = UriCoreService::RuneCtor2;
        else if (name == "DecodeFromUtf16" && pc == 3) ext.service = UriCoreService::RuneDecodeFromUtf16;
        else if (name == "DecodeFromUtf8" && pc == 3) ext.service = UriCoreService::RuneDecodeFromUtf8;
        else if (name == "EncodeToUtf8" && pc == 1) ext.service = UriCoreService::RuneEncodeToUtf8;
        else if (name == "TryCreate" && pc == 2) ext.service = UriCoreService::RuneTryCreate1;
        else if (name == "TryCreate" && pc == 3) ext.service = UriCoreService::RuneTryCreate2;
        else if (name == "TryEncodeToUtf8" && pc == 2) ext.service = UriCoreService::RuneTryEncodeToUtf8;
        else if (name == "get_ReplacementChar" && pc == 0) ext.service = UriCoreService::RuneGetReplacementChar;
        else if (name == "get_Value" && pc == 0) ext.service = UriCoreService::RuneGetValue;
    } else if (owner == "System.ValueTuple`2" && name == ".ctor" && pc == 2) {
        ext.service = UriCoreService::ValueTupleCtor2;
    } else if (owner == "System.Collections.Generic.EqualityComparer`1" && name == "get_Default") {
        ext.service = UriCoreService::GenericEqualityDefault;
    }

    if (ext.service == UriCoreService::None)
        throw metadata::ParseError{5, 0, "unsupported CoreLib service in System.Private.Uri"};

    externals_.emplace(token, ext);
    return ext;
}

void LinkedUri::verify_method(uint32_t token, std::vector<uint32_t>& worklist) {
    if (methods_.count(token)) return;
    const auto& m = method_at(token);
    if (!m.il_size || (m.impl_flags & 0x1027u))
        throw metadata::ParseError{5, m.signature_offset, "non-IL method in System.Private.Uri"};
    if (verified_bytes_ + m.il_size > 256u * 1024u)
        throw metadata::ParseError{7, m.il_offset, "System.Private.Uri IL verification limit"};

    Function fn;
    fn.method = &m;
    try {
        decode(uri_module_, fn);
    } catch (const ir::Error& e) {
        throw metadata::ParseError{e.status, m.il_offset, e.reason};
    }

    // Parse ECMA-335 EH sections directly so local TypeDef catches (System.UriFormatException)
    // and CoreLib TypeRef catches (ArgumentException, MissingManifestResourceException) validate cleanly.
    if (m.has_sections) {
        std::map<uint32_t, uint32_t> il_to_pc;
        for (uint32_t idx = 0; idx < fn.code.size(); ++idx) il_to_pc[fn.code[idx].il] = idx;
        il_to_pc[static_cast<uint32_t>(m.il_size)] = static_cast<uint32_t>(fn.code.size());
        const auto& bytes = uri_module_.image.bytes;
        size_t sect = (m.il_offset + m.il_size + 3u) & ~size_t{3u};
        const size_t body_end = m.body_offset + m.body_size;
        while (sect + 4u <= body_end && sect + 4u <= bytes.size()) {
            const uint8_t kind = bytes[sect];
            if ((kind & 0x3fu) != 1u) throw metadata::ParseError{5, sect, "unsupported IL method section"};
            const bool fat = (kind & 0x40u) != 0;
            const bool more = (kind & 0x80u) != 0;
            const uint32_t sz = fat
                ? (uint32_t{bytes[sect + 1]} | (uint32_t{bytes[sect + 2]} << 8) | (uint32_t{bytes[sect + 3]} << 16))
                : uint32_t{bytes[sect + 1]};
            if (sz < 4u || sect + sz > body_end || sect + sz > bytes.size())
                throw metadata::ParseError{3, sect, "truncated EH section"};
            const uint32_t stride = fat ? 24u : 12u;
            if ((sz - 4u) % stride != 0) throw metadata::ParseError{3, sect, "misaligned EH section"};
            auto rd16 = [&](size_t p) { return uint32_t{bytes[p]} | (uint32_t{bytes[p + 1]} << 8); };
            auto rd32 = [&](size_t p) {
                return uint32_t{bytes[p]} | (uint32_t{bytes[p + 1]} << 8) |
                       (uint32_t{bytes[p + 2]} << 16) | (uint32_t{bytes[p + 3]} << 24);
            };
            for (size_t p = sect + 4u; p < sect + sz; p += stride) {
                const uint32_t flags = fat ? rd32(p) : rd16(p);
                const uint32_t try_off = fat ? rd32(p + 4u) : rd16(p + 2u);
                const uint32_t try_len = fat ? rd32(p + 8u) : uint32_t{bytes[p + 4u]};
                const uint32_t h_off = fat ? rd32(p + 12u) : rd16(p + 5u);
                const uint32_t h_len = fat ? rd32(p + 16u) : uint32_t{bytes[p + 7u]};
                const uint32_t ctok = fat ? rd32(p + 20u) : rd32(p + 8u);
                if (flags != 0u && flags != 2u)
                    throw metadata::ParseError{5, p, "unsupported EH clause kind in System.Private.Uri"};
                const auto b = il_to_pc.find(try_off);
                const auto e = il_to_pc.find(try_off + try_len);
                const auto hb = il_to_pc.find(h_off);
                const auto he = il_to_pc.find(h_off + h_len);
                if (b == il_to_pc.end() || e == il_to_pc.end() || hb == il_to_pc.end() || he == il_to_pc.end() ||
                    b->second >= e->second || hb->second >= he->second)
                    throw metadata::ParseError{3, p, "invalid EH range in System.Private.Uri"};
                if (flags == 0u) {
                    const uint32_t ct = ctok >> 24;
                    const uint32_t cr = ctok & 0xffffffu;
                    if (!cr || (ct != 1u && ct != 2u) || cr > uri_module_.tables.count(ct))
                        throw metadata::ParseError{3, p, "invalid EH catch token in System.Private.Uri"};
                }
                Handler h;
                h.begin = b->second;
                h.end = e->second;
                h.handler = hb->second;
                h.handler_end = he->second;
                h.catch_type = (flags == 0u) ? ctok : 0u;
                fn.handlers.push_back(h);
            }
            if (!more) break;
            sect = (sect + sz + 3u) & ~size_t{3u};
        }
    }

    VerifiedMethod vm;
    vm.method = &m;
    vm.owner_type_def = method_owner_.at(token);
    const uint8_t* msig = uri_module_.image.bytes.data() + m.signature_offset;
    size_t ret_pos = 0;
    if (!uri_bind_detail::read_method_sig_header(msig, m.signature_size, vm.has_this, vm.param_count, ret_pos))
        throw metadata::ParseError{3, m.signature_offset, "invalid System.Private.Uri method signature"};
    size_t ap = ret_pos;
    const uint8_t rtag = uri_bind_detail::first_non_mod_tag(msig, m.signature_size, ret_pos, ap);
    vm.returns_void = (rtag == 0x01u);
    vm.returns_i64 = uri_bind_detail::is_primitive_i64_tag(rtag);
    if (rtag == 0x11u) {
        size_t q = ap + 1; uint32_t coded = 0;
        if (uri_bind_detail::read_comp(msig, m.signature_size, q, coded)) {
            const auto vit = types_.find(uri_bind_detail::decode_type_def_or_ref(coded));
            if (vit != types_.end() && vit->second.is_enum && uri_bind_detail::is_primitive_i64_tag(vit->second.enum_elem_tag))
                vm.returns_i64 = true;
        }
    }
    vm.local_count = static_cast<uint16_t>(m.local_count);
    vm.local_struct_types.assign(vm.local_count, 0);
    if (m.local_signature && (m.local_signature >> 24) == 0x11u) {
        const uint32_t lrid = m.local_signature & 0xffffffu;
        if (lrid && lrid <= uri_module_.tables.count(0x11)) {
            const auto lblob = uri_module_.tables.blob(uri_module_.tables.get(0x11, lrid, 0));
            const uint8_t* ld = uri_module_.image.bytes.data() + lblob.offset;
            size_t lp = 0;
            uint32_t lcnt = 0;
            if (lblob.size >= 2 && ld[0] == 0x07u) {
                lp = 1;
                if (uri_bind_detail::read_comp(ld, lblob.size, lp, lcnt)) {
                    for (uint32_t li = 0; li < lcnt && li < vm.local_count; ++li) {
                        vm.local_struct_types[li] = type_from_sig(ld, lblob.size, lp);
                        if (!uri_bind_detail::skip_sig_type(ld, lblob.size, lp)) break;
                    }
                }
            }
        }
    }

    // Validate EH clauses (only catch & finally allowed; no filter/fault)
    for (const auto& h : fn.handlers) {
        if (h.filter != UINT32_MAX || h.fault)
            throw metadata::ParseError{5, m.il_offset, "unsupported EH clause in System.Private.Uri"};
    }

    // Validate instructions and collect transitive targets
    for (const auto& ins : fn.code) {
        if (!uri_bind_detail::supported_uri_opcode(ins.op))
            throw metadata::ParseError{3, m.il_offset + ins.il, "unsupported IL opcode in System.Private.Uri"};
        if (ins.op == 0x72) {
            if (!user_strings_.count(ins.operand)) {
                user_strings_.emplace(ins.operand, read_user_string(ins.operand));
            }
        } else if (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73 || ins.op == 0xfe06) {
            const uint32_t tbl = ins.operand >> 24;
            if (tbl == 6) {
                (void)method_at(ins.operand);
                if (!methods_.count(ins.operand)) worklist.push_back(ins.operand);
            } else if (tbl == 10 || tbl == 0x2b) {
                const auto ext = resolve_external(ins.operand);
                if (ext.kind == ExternalTarget::Kind::LocalMethodSpec && !methods_.count(ext.target_token)) {
                    worklist.push_back(ext.target_token);
                }
            } else {
                throw metadata::ParseError{3, m.il_offset + ins.il, "invalid call token in System.Private.Uri"};
            }
        } else if (ins.op >= 0x7b && ins.op <= 0x80) {
            const uint32_t tbl = ins.operand >> 24;
            const bool is_static_op = (ins.op >= 0x7e);
            if (tbl == 4) {
                const auto fit = fields_.find(ins.operand);
                if (fit == fields_.end() || fit->second.is_static != is_static_op)
                    throw metadata::ParseError{3, m.il_offset + ins.il, "invalid field access in System.Private.Uri"};
                if (is_static_op) {
                    const auto& oti = types_.at(fit->second.owner_type_def);
                    if (oti.cctor_token && !methods_.count(oti.cctor_token)) worklist.push_back(oti.cctor_token);
                }
            } else if (tbl == 10) {
                const auto ext = resolve_external(ins.operand);
                if (is_static_op && ext.kind != ExternalTarget::Kind::CoreStaticField)
                    throw metadata::ParseError{3, m.il_offset + ins.il, "invalid static external field"};
                if (!is_static_op && ext.kind != ExternalTarget::Kind::LocalFieldSpec)
                    throw metadata::ParseError{3, m.il_offset + ins.il, "invalid instance external field"};
            } else {
                throw metadata::ParseError{3, m.il_offset + ins.il, "invalid field token in System.Private.Uri"};
            }
        }
    }

    vm.code = std::move(fn.code);
    vm.handlers = std::move(fn.handlers);
    verified_bytes_ += m.il_size;
    methods_.emplace(token, std::move(vm));
}

size_t LinkedUri::verify_reachable(uint32_t entry_method_token) {
    const size_t before = verified_bytes_;
    std::vector<uint32_t> added_methods;
    std::vector<uint32_t> worklist{entry_method_token};
    // Always verify System.Uri::.cctor and System.UriParser::.cctor when System.Uri is entered
    if (const auto it = types_.find(uri_type_def_); it != types_.end() && it->second.cctor_token) {
        worklist.push_back(it->second.cctor_token);
    }
    try {
        while (!worklist.empty()) {
            const uint32_t tok = worklist.back();
            worklist.pop_back();
            if (methods_.count(tok)) continue;
            verify_method(tok, worklist);
            added_methods.push_back(tok);
        }

        // Forward stack-height & arity verification across newly verified methods:
        // rejects swapped-arity, stack-underflow, or malformed-return IL tampering at bind time (status=3).
        for (const uint32_t tok : added_methods) {
            const auto& vm = methods_.at(tok);
        const uint32_t n = static_cast<uint32_t>(vm.code.size());
        if (!n) throw metadata::ParseError{3, vm.method->il_offset, "empty System.Private.Uri method"};
        std::vector<int32_t> depth(n, -1);
        std::vector<uint32_t> q;
        auto mark = [&](uint32_t idx, int32_t d, uint32_t from_il) {
            if (idx >= n || d < 0 || d > 256)
                throw metadata::ParseError{3, vm.method->il_offset + from_il, "invalid stack height in System.Private.Uri"};
            if (depth[idx] < 0) {
                depth[idx] = d;
                q.push_back(idx);
            } else if (depth[idx] != d) {
                throw metadata::ParseError{3, vm.method->il_offset + from_il, "inconsistent stack height in System.Private.Uri"};
            }
        };
        mark(0, 0, 0);
        for (const auto& h : vm.handlers) mark(h.handler, h.catch_type ? 1 : 0, vm.code[h.handler].il);
        while (!q.empty()) {
            const uint32_t pc = q.back();
            q.pop_back();
            const auto& ins = vm.code[pc];
            const int32_t cur = depth[pc];
            int32_t pop = 0, push = 0;
            bool fall = true, term = false;
            const uint32_t op = ins.op;
            if (op == 0x00) {
            } else if ((op >= 0x02 && op <= 0x09) || op == 0x0e || op == 0x0f || op == 0x11 || op == 0x12 ||
                       (op >= 0x14 && op <= 0x21) || op == 0x72 || op == 0x7e || op == 0x7f || op == 0xd0 ||
                       op == 0xfe06 || op == 0xfe09 || op == 0xfe0a || op == 0xfe0c || op == 0xfe0d || op == 0xfe1c) {
                push = 1;
            } else if ((op >= 0x0a && op <= 0x0d) || op == 0x10 || op == 0x13 || op == 0x26 || op == 0x80 ||
                       op == 0xfe0b || op == 0xfe0e || op == 0xfe15) {
                pop = 1;
            } else if (op == 0x25) {
                pop = 1; push = 2;
            } else if (op == 0x2a) {
                pop = vm.returns_void ? 0 : 1;
                if (cur != pop)
                    throw metadata::ParseError{3, vm.method->il_offset + ins.il, "invalid return stack height"};
                fall = false; term = true;
            } else if (op == 0x2b || op == 0x38) {
                mark(ins.target, cur, ins.il);
                fall = false;
            } else if (op == 0x2c || op == 0x2d || op == 0x39 || op == 0x3a) {
                pop = 1;
                if (cur < pop) throw metadata::ParseError{3, vm.method->il_offset + ins.il, "stack underflow"};
                mark(ins.target, cur - pop, ins.il);
            } else if ((op >= 0x2e && op <= 0x37) || (op >= 0x3b && op <= 0x44)) {
                pop = 2;
                if (cur < pop) throw metadata::ParseError{3, vm.method->il_offset + ins.il, "stack underflow"};
                mark(ins.target, cur - pop, ins.il);
            } else if (op == 0x45) {
                pop = 1;
                if (cur < pop) throw metadata::ParseError{3, vm.method->il_offset + ins.il, "stack underflow"};
                for (uint32_t tgt : ins.targets) mark(tgt, cur - pop, ins.il);
            } else if (op == 0xdd || op == 0xde) {
                mark(ins.target, 0, ins.il);
                fall = false;
            } else if (op == 0x7a) {
                pop = 1; fall = false; term = true;
            } else if (op == 0xfe1a || op == 0xdc) {
                fall = false; term = true;
            } else if ((op >= 0x46 && op <= 0x50) || op == 0x65 || op == 0x66 ||
                       (op >= 0x67 && op <= 0x6e) || op == 0x71 || op == 0x74 || op == 0x75 ||
                       op == 0x7b || op == 0x7c || op == 0x8c || op == 0x8d || op == 0x8e ||
                       (op >= 0xd1 && op <= 0xd3) || op == 0xe0 || op == 0xfe0f) {
                pop = 1; push = 1;
            } else if ((op >= 0x51 && op <= 0x57) || op == 0x7d || op == 0x81) {
                pop = 2;
            } else if ((op >= 0x58 && op <= 0x64) || op == 0xd6 || (op >= 0x8f && op <= 0x9a) || op == 0xa3 ||
                       (op >= 0xfe01 && op <= 0xfe05)) {
                pop = 2; push = 1;
            } else if ((op >= 0x9b && op <= 0xa2) || op == 0xa4) {
                pop = 3;
            } else if (op == 0x28 || op == 0x6f || op == 0x73) {
                const bool is_new = (op == 0x73);
                const uint32_t tbl = ins.operand >> 24;
                if (tbl == 6) {
                    const auto it = methods_.find(ins.operand);
                    if (it == methods_.end())
                        throw metadata::ParseError{3, vm.method->il_offset + ins.il, "missing verified local callee"};
                    pop = static_cast<int32_t>(it->second.param_count) + (!is_new && it->second.has_this ? 1 : 0);
                    push = is_new ? 1 : (it->second.returns_void ? 0 : 1);
                } else {
                    const auto it = externals_.find(ins.operand);
                    if (it == externals_.end())
                        throw metadata::ParseError{3, vm.method->il_offset + ins.il, "missing verified external callee"};
                    pop = static_cast<int32_t>(it->second.param_count) + (!is_new && it->second.has_this ? 1 : 0);
                    push = is_new ? 1 : (it->second.returns_void ? 0 : 1);
                }
            }
            if (cur < pop)
                throw metadata::ParseError{3, vm.method->il_offset + ins.il, "IL stack underflow in System.Private.Uri"};
            if (fall && !term) {
                if (pc + 1 >= n)
                    throw metadata::ParseError{3, vm.method->il_offset + ins.il, "IL falls off end in System.Private.Uri"};
                mark(pc + 1, cur - pop + push, ins.il);
            }
        }
        }
    } catch (...) {
        for (const uint32_t tok : added_methods) methods_.erase(tok);
        verified_bytes_ = before;
        throw;
    }
    return verified_bytes_ - before;
}

}  // namespace novaclr::vm::typed
