// Included inside namespace novaclr::vm by managed_calls.cpp.
namespace typed {
namespace sorted_set_bind {

using metadata::ParseError;
using B = LinkedSortedSet::Body;
using F = LinkedSortedSet::FieldSlot;
using T = LinkedSortedSet::TypeSlot;

constexpr uint32_t kRidMask = 0xffffffu;
constexpr std::string_view kCollectionsIdentity =
    "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

inline void require(bool cond, const char* reason = "unsupported linked SortedSet metadata") {
    if (!cond) throw ParseError{5, 0, reason};
}

struct BlobScan {
    const uint8_t* ptr = nullptr;
    const uint8_t* end = nullptr;

    bool eof() const noexcept { return ptr >= end; }

    uint8_t byte() {
        require(ptr < end, "truncated SortedSet signature blob");
        return *ptr++;
    }

    uint32_t comp_u32() {
        const uint8_t b0 = byte();
        if ((b0 & 0x80u) == 0) return b0;
        if ((b0 & 0xc0u) == 0x80u) {
            const uint8_t b1 = byte();
            return (uint32_t{b0 & 0x3fu} << 8) | b1;
        }
        require((b0 & 0xe0u) == 0xc0u, "invalid compressed uint in SortedSet signature");
        const uint8_t b1 = byte();
        const uint8_t b2 = byte();
        const uint8_t b3 = byte();
        return (uint32_t{b0 & 0x1fu} << 24) | (uint32_t{b1} << 16) | (uint32_t{b2} << 8) | b3;
    }

    uint32_t coded_type() {
        const uint32_t v = comp_u32();
        const uint32_t rid = v >> 2;
        require(rid != 0, "zero TypeDefOrRef in SortedSet signature");
        switch (v & 3u) {
        case 0: return 0x02000000u | rid;
        case 1: return 0x01000000u | rid;
        case 2: return 0x1b000000u | rid;
        default: throw ParseError{5, 0, "invalid TypeDefOrRef tag"};
        }
    }
};

inline std::map<uint32_t, uint32_t> build_enclosing_map(const metadata::Tables& tables) {
    std::map<uint32_t, uint32_t> enc;
    for (uint32_t i = 1; i <= tables.count(41); ++i) {
        const uint32_t nested = 0x02000000u | tables.get(41, i, 0);
        const uint32_t parent = 0x02000000u | tables.get(41, i, 1);
        enc[nested] = parent;
    }
    return enc;
}

inline std::string full_type_name(const metadata::Tables& tables, const std::map<uint32_t, uint32_t>& enc,
                                  uint32_t tok, int depth = 0) {
    require(depth < 16, "cyclic type nesting");
    const uint32_t tbl = tok >> 24;
    const uint32_t rid = tok & kRidMask;
    if (tbl == 2) {
        require(rid && rid <= tables.count(2), "bad TypeDef token");
        const auto name = std::string(tables.string(tables.get(2, rid, 1)));
        const auto it = enc.find(tok);
        if (it != enc.end()) {
            return full_type_name(tables, enc, it->second, depth + 1) + "+" + name;
        }
        const auto ns = std::string(tables.string(tables.get(2, rid, 2)));
        return ns.empty() ? name : (ns + "." + name);
    }
    if (tbl == 1) {
        require(rid && rid <= tables.count(1), "bad TypeRef token");
        const uint32_t scope = tables.get(1, rid, 0);
        const auto name = std::string(tables.string(tables.get(1, rid, 1)));
        if ((scope & 3u) == 3u) {
            return full_type_name(tables, enc, 0x01000000u | (scope >> 2), depth + 1) + "+" + name;
        }
        const auto ns = std::string(tables.string(tables.get(1, rid, 2)));
        return ns.empty() ? name : (ns + "." + name);
    }
    throw ParseError{5, 0, "unexpected token in full_type_name"};
}

inline std::string describe_type(const Module& mod, const std::map<uint32_t, uint32_t>& enc,
                                 BlobScan& s, int depth = 0) {
    require(depth < 16, "deep SortedSet type signature");
    const uint8_t et = s.byte();
    switch (et) {
    case 0x01: return "void";
    case 0x02: return "bool";
    case 0x03: return "char";
    case 0x04: return "i1";
    case 0x05: return "u1";
    case 0x06: return "i2";
    case 0x07: return "u2";
    case 0x08: return "i4";
    case 0x09: return "u4";
    case 0x0a: return "i8";
    case 0x0b: return "u8";
    case 0x0c: return "r4";
    case 0x0d: return "r8";
    case 0x0e: return "string";
    case 0x0f: return describe_type(mod, enc, s, depth + 1) + "*";
    case 0x10: return "ref " + describe_type(mod, enc, s, depth + 1);
    case 0x11:
    case 0x12: {
        const uint32_t tok = s.coded_type();
        return full_type_name(mod.tables, enc, tok);
    }
    case 0x13: return "!" + std::to_string(s.comp_u32());
    case 0x15: {
        const uint8_t kind = s.byte();
        require(kind == 0x11 || kind == 0x12, "invalid genericinst kind");
        const uint32_t tok = s.coded_type();
        std::string out = full_type_name(mod.tables, enc, tok) + "<";
        const uint32_t n = s.comp_u32();
        require(n > 0 && n <= 8, "invalid genericinst arity");
        for (uint32_t i = 0; i < n; ++i) {
            if (i) out += ",";
            out += describe_type(mod, enc, s, depth + 1);
        }
        out += ">";
        return out;
    }
    case 0x18: return "intptr";
    case 0x19: return "uintptr";
    case 0x1c: return "object";
    case 0x1d: return describe_type(mod, enc, s, depth + 1) + "[]";
    case 0x1e: return "!!" + std::to_string(s.comp_u32());
    case 0x1f:
    case 0x20: {
        const uint32_t mod_tok = s.coded_type();
        const std::string mn = full_type_name(mod.tables, enc, mod_tok);
        const std::string inner = describe_type(mod, enc, s, depth + 1);
        return (et == 0x1f ? "modreq(" : "modopt(") + mn + ") " + inner;
    }
    default:
        throw ParseError{5, 0, "unsupported element type in SortedSet signature"};
    }
}

inline std::string describe_typespec(const Module& mod, const std::map<uint32_t, uint32_t>& enc, uint32_t tok) {
    const uint32_t tbl = tok >> 24;
    if (tbl == 1 || tbl == 2) return full_type_name(mod.tables, enc, tok);
    require(tbl == 27, "expected TypeDef/TypeRef/TypeSpec");
    const uint32_t rid = tok & kRidMask;
    require(rid && rid <= mod.tables.count(27), "bad TypeSpec token");
    const auto blob = mod.tables.blob(mod.tables.get(27, rid, 0));
    BlobScan s{mod.image.bytes.data() + blob.offset, mod.image.bytes.data() + blob.offset + blob.size};
    const std::string res = describe_type(mod, enc, s);
    require(s.eof(), "trailing bytes in TypeSpec");
    return res;
}

struct MethodSigDesc {
    bool has_this = false;
    uint32_t gen_arity = 0;
    std::string ret;
    std::vector<std::string> params;
    std::string text;
};

inline MethodSigDesc describe_method_sig(const Module& mod, const std::map<uint32_t, uint32_t>& enc,
                                         metadata::FileRange blob) {
    BlobScan s{mod.image.bytes.data() + blob.offset, mod.image.bytes.data() + blob.offset + blob.size};
    MethodSigDesc d;
    const uint8_t cc = s.byte();
    d.has_this = (cc & 0x20u) != 0;
    if (cc & 0x10u) d.gen_arity = s.comp_u32();
    const uint32_t pc = s.comp_u32();
    require(pc <= 16, "too many method parameters");
    d.ret = describe_type(mod, enc, s);
    d.params.reserve(pc);
    for (uint32_t i = 0; i < pc; ++i) d.params.push_back(describe_type(mod, enc, s));
    require(s.eof(), "trailing bytes in method signature");
    std::string out;
    if (d.gen_arity) out += "gen" + std::to_string(d.gen_arity) + " ";
    out += d.has_this ? "inst(" : "static(";
    for (size_t i = 0; i < d.params.size(); ++i) {
        if (i) out += ",";
        out += d.params[i];
    }
    out += ")->" + d.ret;
    d.text = std::move(out);
    return d;
}

inline std::string describe_field_sig(const Module& mod, const std::map<uint32_t, uint32_t>& enc,
                                      metadata::FileRange blob) {
    BlobScan s{mod.image.bytes.data() + blob.offset, mod.image.bytes.data() + blob.offset + blob.size};
    require(s.byte() == 0x06u, "expected FIELD calling convention");
    const std::string out = describe_type(mod, enc, s);
    require(s.eof(), "trailing bytes in field signature");
    return out;
}

inline std::vector<std::string> describe_methodspec(const Module& mod, const std::map<uint32_t, uint32_t>& enc,
                                                    metadata::FileRange blob) {
    BlobScan s{mod.image.bytes.data() + blob.offset, mod.image.bytes.data() + blob.offset + blob.size};
    require(s.byte() == 0x0au, "expected GENERICINST MethodSpec");
    const uint32_t n = s.comp_u32();
    require(n > 0 && n <= 8, "bad MethodSpec arity");
    std::vector<std::string> args;
    args.reserve(n);
    for (uint32_t i = 0; i < n; ++i) args.push_back(describe_type(mod, enc, s));
    require(s.eof(), "trailing bytes in MethodSpec");
    return args;
}

inline uint32_t find_type(const Module& mod, const std::map<uint32_t, uint32_t>& enc,
                          std::string_view full) {
    uint32_t found = 0;
    for (uint32_t rid = 1; rid <= mod.tables.count(2); ++rid) {
        const uint32_t tok = 0x02000000u | rid;
        if (full_type_name(mod.tables, enc, tok) == full) {
            require(!found, "duplicate TypeDef in framework image");
            found = tok;
        }
    }
    require(found != 0, "missing expected framework TypeDef for SortedSet");
    return found;
}

inline uint32_t find_nested_prefix(const Module& mod, const std::map<uint32_t, uint32_t>& enc,
                                   uint32_t enclosing, std::string_view prefix) {
    uint32_t found = 0;
    for (const auto& [nested, parent] : enc) {
        if (parent != enclosing) continue;
        const auto name = mod.tables.string(mod.tables.get(2, nested & kRidMask, 1));
        if (name.size() >= prefix.size() && name.compare(0, prefix.size(), prefix) == 0) {
            require(!found, "ambiguous nested helper TypeDef");
            found = nested;
        }
    }
    require(found != 0, "missing nested helper TypeDef");
    return found;
}

inline uint32_t find_nested_with_method(const Module& mod, const std::map<uint32_t, uint32_t>& enc,
                                        uint32_t enclosing, std::string_view method_name) {
    uint32_t found = 0;
    const auto& t = mod.tables;
    for (const auto& [nested, parent] : enc) {
        if (parent != enclosing) continue;
        const uint32_t rid = nested & kRidMask;
        const uint32_t first = t.get(2, rid, 5);
        const uint32_t end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
        for (uint32_t r = first; r < end; ++r) {
            if (t.string(t.get(6, r, 3)) == method_name) {
                require(!found, "ambiguous nested display class");
                found = nested;
                break;
            }
        }
    }
    require(found != 0, "missing nested display class");
    return found;
}

inline const Method& find_method_exact(const Module& mod, const std::map<uint32_t, uint32_t>& enc,
                                       uint32_t td, std::string_view name, std::string_view sig_text,
                                       bool need_il = true) {
    const auto& t = mod.tables;
    const uint32_t rid = td & kRidMask;
    const uint32_t first = t.get(2, rid, 5);
    const uint32_t end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    const Method* found = nullptr;
    for (uint32_t r = first; r < end; ++r) {
        const auto& m = mod.image.methods.at(r - 1);
        if (m.name != name) continue;
        const auto blob = t.blob(t.get(6, r, 4));
        const auto desc = describe_method_sig(mod, enc, blob);
        if (desc.text != sig_text) continue;
        require(!found, "ambiguous framework MethodDef");
        found = &m;
    }
    require(found != nullptr, "missing framework MethodDef for SortedSet");
    if (need_il) {
        require(found->rva != 0 && found->il_size > 0 && !(found->impl_flags & ~0x0348u),
                "expected managed IL body for SortedSet method");
    }
    return *found;
}

inline const Method& find_method_prefix(const Module& mod, const std::map<uint32_t, uint32_t>& enc,
                                        uint32_t td, std::string_view prefix, std::string_view sig_text) {
    const auto& t = mod.tables;
    const uint32_t rid = td & kRidMask;
    const uint32_t first = t.get(2, rid, 5);
    const uint32_t end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    const Method* found = nullptr;
    for (uint32_t r = first; r < end; ++r) {
        const auto& m = mod.image.methods.at(r - 1);
        if (m.name.size() < prefix.size() || m.name.compare(0, prefix.size(), prefix) != 0) continue;
        const auto blob = t.blob(t.get(6, r, 4));
        if (describe_method_sig(mod, enc, blob).text != sig_text) continue;
        require(!found, "ambiguous compiler-generated MethodDef");
        found = &m;
    }
    require(found != nullptr && found->il_size > 0, "missing compiler-generated MethodDef");
    return *found;
}

inline uint32_t find_field_exact(const Module& mod, uint32_t td, std::string_view name) {
    const auto& t = mod.tables;
    const uint32_t rid = td & kRidMask;
    const uint32_t first = t.get(2, rid, 4);
    const uint32_t end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    uint32_t found = 0;
    for (uint32_t r = first; r < end; ++r) {
        if (t.string(t.get(4, r, 1)) == name) {
            require(!found, "duplicate framework FieldDef");
            found = 0x04000000u | r;
        }
    }
    require(found != 0, "missing framework FieldDef");
    return found;
}

inline uint32_t il_index_of(const Function& fn, uint32_t offset) {
    for (size_t i = 0; i < fn.code.size(); ++i) {
        if (fn.code[i].il == offset) return static_cast<uint32_t>(i);
    }
    if (offset == fn.method->il_size) return static_cast<uint32_t>(fn.code.size());
    throw ParseError{5, offset, "EH offset not on instruction boundary"};
}

inline void decode_eh_clauses(const Module& mod, const std::map<uint32_t, uint32_t>& enc, Function& fn) {
    fn.handlers.clear();
    const auto& m = *fn.method;
    if (!m.has_sections) return;
    const auto& bytes = mod.image.bytes;
    require(m.body_offset <= bytes.size() && m.body_size <= bytes.size() - m.body_offset, "bad EH body range");
    const size_t body_end = m.body_offset + m.body_size;
    const size_t code_end = m.il_offset + m.il_size;
    const size_t pad = (4u - (code_end & 3u)) & 3u;
    require(code_end <= body_end && body_end - code_end >= pad + 4u, "truncated EH section");
    size_t pos = code_end + pad;
    const auto rd8 = [&](size_t at) -> uint8_t {
        require(at < body_end, "EH OOB");
        return bytes[at];
    };
    const auto rd16 = [&](size_t at) -> uint16_t {
        return static_cast<uint16_t>(rd8(at) | (uint16_t{rd8(at + 1)} << 8));
    };
    const auto rd32 = [&](size_t at) -> uint32_t {
        return uint32_t{rd8(at)} | (uint32_t{rd8(at + 1)} << 8) |
               (uint32_t{rd8(at + 2)} << 16) | (uint32_t{rd8(at + 3)} << 24);
    };
    const uint8_t kind = rd8(pos);
    require((kind & 0x3fu) == 1u && (kind & 0x80u) == 0u, "unsupported multi-section EH table");
    const bool fat = (kind & 0x40u) != 0;
    const uint32_t data_size = fat ? (rd32(pos) >> 8) : rd8(pos + 1);
    const uint32_t stride = fat ? 24u : 12u;
    require(data_size > 4u && data_size <= body_end - pos && (data_size - 4u) % stride == 0, "bad EH size");
    const uint32_t count = (data_size - 4u) / stride;
    require(count <= 8u, "too many EH clauses");
    size_t cur = pos + 4u;
    for (uint32_t i = 0; i < count; ++i, cur += stride) {
        const uint32_t flags = fat ? rd32(cur) : rd16(cur);
        const uint32_t try_off = fat ? rd32(cur + 4) : rd16(cur + 2);
        const uint32_t try_len = fat ? rd32(cur + 8) : rd8(cur + 4);
        const uint32_t h_off = fat ? rd32(cur + 12) : rd16(cur + 5);
        const uint32_t h_len = fat ? rd32(cur + 16) : rd8(cur + 7);
        const uint32_t tok = fat ? rd32(cur + 20) : rd32(cur + 8);
        require(try_len > 0 && h_len > 0 && try_off + try_len <= m.il_size && h_off + h_len <= m.il_size,
                "EH clause out of bounds");
        Handler h{};
        h.begin = il_index_of(fn, try_off);
        h.end = il_index_of(fn, try_off + try_len);
        h.handler = il_index_of(fn, h_off);
        h.handler_end = il_index_of(fn, h_off + h_len);
        h.filter = UINT32_MAX;
        h.fault = false;
        if (flags == 2u) {
            h.catch_type = 0u;
        } else if (flags == 0u) {
            const std::string cname = describe_typespec(mod, enc, tok);
            require(cname == "System.Resources.MissingManifestResourceException",
                    "unsupported catch type in SortedSet BCL body");
            h.catch_type = tok;
        } else {
            throw ParseError{5, 0, "unsupported EH clause kind in SortedSet BCL body"};
        }
        fn.handlers.push_back(h);
    }
}

inline uint16_t read_max_stack(const Module& mod, const Method& m) {
    require(m.body_offset < mod.image.bytes.size(), "bad method body offset");
    const uint8_t b0 = mod.image.bytes[m.body_offset];
    if ((b0 & 3u) == 2u) return 8u;
    require((b0 & 3u) == 3u && m.body_offset + 12u <= mod.image.bytes.size(), "bad fat method header");
    return static_cast<uint16_t>(mod.image.bytes[m.body_offset + 2] |
                                 (uint16_t{mod.image.bytes[m.body_offset + 3]} << 8));
}

inline bool opcode_allowed(uint32_t op) noexcept {
    switch (op) {
    case 0x00: // nop
    case 0x02: case 0x03: case 0x04: case 0x05: // ldarg.0..3
    case 0x06: case 0x07: case 0x08: case 0x09: // ldloc.0..3
    case 0x0a: case 0x0b: case 0x0c: case 0x0d: // stloc.0..3
    case 0x0e: case 0x0f: case 0x10: // ldarg.s, ldarga.s, starg.s
    case 0x11: case 0x12: case 0x13: // ldloc.s, ldloca.s, stloc.s
    case 0x14: // ldnull
    case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
    case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20: // ldc.i4*
    case 0x25: case 0x26: // dup, pop
    case 0x28: case 0x2a: // call, ret
    case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f: case 0x30: case 0x31:
    case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: // br*.s
    case 0x38: case 0x39: case 0x3a: case 0x3b: case 0x3c: case 0x3d: case 0x3e:
    case 0x3f: case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: // br*
    case 0x45: // switch
    case 0x47: case 0x4a: case 0x50: // ldind.u1, ldind.i4, ldind.ref
    case 0x51: case 0x54: // stind.ref, stind.i4
    case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e:
    case 0x5f: case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: // arith/bitwise
    case 0x69: case 0x6a: case 0x6d: case 0x6e: case 0xe0: // conv.i4/i8/u4/u8/u
    case 0x6f: // callvirt
    case 0x72: case 0x73: case 0x74: case 0x75: // ldstr, newobj, castclass, isinst
    case 0x7a: // throw
    case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f: // ldfld, ldflda, stfld, ldsfld, ldsflda
    case 0x81: // stobj
    case 0x8c: case 0x8d: case 0x8e: // box, newarr, ldlen
    case 0xa3: case 0xa4: // ldelem, stelem
    case 0xdc: case 0xdd: case 0xde: // endfinally, leave, leave.s
    case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: // ceq, cgt, cgt.un, clt, clt.un
    case 0xfe06: // ldftn
    case 0xfe0f: // localloc
    case 0xfe15: // initobj
        return true;
    default:
        return false;
    }
}

inline int32_t body_arg_count(const LinkedSortedSet::Graph& g, uint16_t bid) {
    const auto& b = g.bodies[bid];
    return static_cast<int32_t>(b.arg_count);
}

inline bool body_has_return(const LinkedSortedSet::Graph& g, uint16_t bid) {
    return g.bodies[bid].has_return;
}

inline void verify_stack_balance(const LinkedSortedSet::Graph& g, uint16_t bid) {
    const auto& body = g.bodies[bid];
    const auto& code = body.fn.code;
    require(!code.empty(), "empty SortedSet IL body");
    const uint32_t n = static_cast<uint32_t>(code.size());
    std::vector<int32_t> depth(n, -1);
    std::vector<uint32_t> work;
    const auto push_edge = [&](uint32_t pc, int32_t d) {
        require(pc < n && d >= 0 && d <= static_cast<int32_t>(body.max_stack) + 4,
                "invalid SortedSet IL stack height");
        if (depth[pc] == -1) {
            depth[pc] = d;
            work.push_back(pc);
        } else {
            require(depth[pc] == d, "mismatched SortedSet IL stack height at join");
        }
    };
    push_edge(0, 0);
    for (const auto& h : body.fn.handlers) {
        push_edge(h.handler, h.catch_type ? 1 : 0);
    }
    while (!work.empty()) {
        const uint32_t pc = work.back();
        work.pop_back();
        int32_t d = depth[pc];
        const auto& ins = code[pc];
        const uint32_t op = ins.op;
        auto pop = [&](int32_t k) {
            require(d >= k, "SortedSet IL stack underflow");
            d -= k;
        };
        auto push = [&](int32_t k) {
            d += k;
            require(d <= static_cast<int32_t>(body.max_stack) + 4, "SortedSet IL stack overflow");
        };
        bool fallthrough = true;
        if (op == 0x00) {
        } else if ((op >= 0x02 && op <= 0x09) || op == 0x0e || op == 0x0f || op == 0x11 || op == 0x12 ||
                   (op >= 0x14 && op <= 0x20) || op == 0x72 || op == 0x7e || op == 0x7f || op == 0xfe06) {
            push(1);
        } else if ((op >= 0x0a && op <= 0x0d) || op == 0x10 || op == 0x13 || op == 0x26 || op == 0xfe15) {
            pop(1);
        } else if (op == 0x25) {
            pop(1); push(2);
        } else if (op == 0x2a) {
            if (body.has_return) pop(1);
            require(d == 0, "non-empty stack at SortedSet ret");
            fallthrough = false;
        } else if (op == 0x2b || op == 0x38) {
            push_edge(ins.target, d);
            fallthrough = false;
        } else if (op == 0x2c || op == 0x2d || op == 0x39 || op == 0x3a) {
            pop(1);
            push_edge(ins.target, d);
        } else if ((op >= 0x2e && op <= 0x37) || (op >= 0x3b && op <= 0x44)) {
            pop(2);
            push_edge(ins.target, d);
        } else if (op == 0x45) {
            pop(1);
            for (const uint32_t tgt : ins.targets) push_edge(tgt, d);
        } else if (op == 0x47 || op == 0x4a || op == 0x50 || op == 0x69 || op == 0x6a || op == 0x6d ||
                   op == 0x6e || op == 0xe0 || op == 0x74 || op == 0x75 || op == 0x7b || op == 0x7c ||
                   op == 0x8c || op == 0x8d || op == 0x8e || op == 0xfe0f) {
            pop(1); push(1);
        } else if (op == 0x51 || op == 0x54 || op == 0x7d || op == 0x81) {
            pop(2);
        } else if ((op >= 0x58 && op <= 0x64) || (op >= 0xfe01 && op <= 0xfe05) || op == 0xa3) {
            pop(2); push(1);
        } else if (op == 0xa4) {
            pop(3);
        } else if (op == 0x7a) {
            pop(1);
            fallthrough = false;
        } else if (op == 0xdc) {
            require(d == 0, "non-empty stack at endfinally");
            fallthrough = false;
        } else if (op == 0xdd || op == 0xde) {
            d = 0;
            push_edge(ins.target, 0);
            fallthrough = false;
        } else if (op == 0x28 || op == 0x6f || op == 0x73) {
            const uint16_t callee = body.calls[pc];
            require(callee < B::Size, "unresolved SortedSet call");
            int32_t args = body_arg_count(g, callee);
            if (op == 0x73) {
                require(args >= 1, "newobj expects instance ctor");
                pop(args - 1);
                push(1);
            } else {
                pop(args);
                if (body_has_return(g, callee)) push(1);
            }
        } else {
            throw ParseError{5, ins.il, "unhandled opcode in SortedSet verifier"};
        }
        if (fallthrough) {
            require(pc + 1 < n, "SortedSet IL falls off end of body");
            push_edge(pc + 1, d);
        }
    }
}

inline std::shared_ptr<const LinkedSortedSet::Graph> build_graph(const Module& coll, const Module& core,
                                                                 uint8_t element) {
    require(element == 8u || element == 14u, "SortedSet supports Int32 and String only");
    auto g = std::make_shared<LinkedSortedSet::Graph>();
    g->element = element;
    g->collections_image = &coll.image;
    g->corelib_image = &core.image;
    g->collections_module = &coll;
    g->corelib_module = &core;

    const auto c_enc = build_enclosing_map(coll.tables);
    const auto k_enc = build_enclosing_map(core.tables);

    // Discover System.Collections.dll types.
    const uint32_t td_set = find_type(coll, c_enc, "System.Collections.Generic.SortedSet`1");
    const uint32_t td_node = find_type(coll, c_enc, "System.Collections.Generic.SortedSet`1+Node");
    const uint32_t td_enum = find_type(coll, c_enc, "System.Collections.Generic.SortedSet`1+Enumerator");
    const uint32_t td_sub = find_type(coll, c_enc, "System.Collections.Generic.SortedSet`1+TreeSubSet");
    const uint32_t td_disp_clear = find_nested_with_method(coll, c_enc, td_sub, "<Clear>b__0");
    const uint32_t td_disp_copy = find_nested_with_method(coll, c_enc, td_set, "<CopyTo>b__0");
    const uint32_t td_rev = find_nested_prefix(coll, c_enc, td_set, "<Reverse>d__");
    const uint32_t td_pred = find_type(coll, c_enc, "System.Collections.Generic.TreeWalkPredicate`1");
    const uint32_t td_bh = find_type(coll, c_enc, "System.Collections.Generic.BitHelper");
    const uint32_t td_eh = find_type(coll, c_enc, "System.Collections.Generic.EnumerableHelpers");
    const uint32_t td_stack = find_type(coll, c_enc, "System.Collections.Generic.Stack`1");
    const uint32_t td_sr = find_type(coll, c_enc, "System.SR");
    g->collections_fx_sr_type = find_type(coll, c_enc, "FxResources.System.Collections.SR");

    const std::string disp_clear_name = full_type_name(coll.tables, c_enc, td_disp_clear);
    const std::string disp_copy_name = full_type_name(coll.tables, c_enc, td_disp_copy);
    const std::string rev_name = full_type_name(coll.tables, c_enc, td_rev);

    // Discover System.Private.CoreLib.dll types.
    const uint32_t k_obj = find_type(core, k_enc, "System.Object");
    const uint32_t k_type = find_type(core, k_enc, "System.Type");
    const uint32_t k_str = find_type(core, k_enc, "System.String");
    const uint32_t k_i32 = find_type(core, k_enc, "System.Int32");
    const uint32_t k_arr = find_type(core, k_enc, "System.Array");
    const uint32_t k_env = find_type(core, k_enc, "System.Environment");
    const uint32_t k_sr = find_type(core, k_enc, "System.SR");
    const uint32_t k_rm = find_type(core, k_enc, "System.Resources.ResourceManager");
    const uint32_t k_argnull = find_type(core, k_enc, "System.ArgumentNullException");
    const uint32_t k_argoor = find_type(core, k_enc, "System.ArgumentOutOfRangeException");
    const uint32_t k_argex = find_type(core, k_enc, "System.ArgumentException");
    const uint32_t k_invop = find_type(core, k_enc, "System.InvalidOperationException");
    const uint32_t k_bitops = find_type(core, k_enc, "System.Numerics.BitOperations");
    const uint32_t k_lzcnt = find_type(core, k_enc, "System.Runtime.Intrinsics.X86.Lzcnt");
    const uint32_t k_x86 = find_type(core, k_enc, "System.Runtime.Intrinsics.X86.X86Base");
    const uint32_t k_rth = find_type(core, k_enc, "System.Runtime.CompilerServices.RuntimeHelpers");
    const uint32_t k_cmp = find_type(core, k_enc, "System.Collections.Generic.Comparer`1");
    const uint32_t k_gcmp = find_type(core, k_enc, "System.Collections.Generic.GenericComparer`1");
    const uint32_t k_span = find_type(core, k_enc, "System.Span`1");
    const uint32_t k_rospan = find_type(core, k_enc, "System.ReadOnlySpan`1");
    const uint32_t k_vt2 = find_type(core, k_enc, "System.ValueTuple`2");
    const uint32_t k_list = find_type(core, k_enc, "System.Collections.Generic.List`1");
    const uint32_t k_listenum = find_type(core, k_enc, "System.Collections.Generic.List`1+Enumerator");
    const uint32_t k_queue = find_type(core, k_enc, "System.Collections.Generic.Queue`1");
    const uint32_t k_ienum = find_type(core, k_enc, "System.Collections.Generic.IEnumerable`1");
    const uint32_t k_ienumerator = find_type(core, k_enc, "System.Collections.Generic.IEnumerator`1");
    const uint32_t k_ng_enum = find_type(core, k_enc, "System.Collections.IEnumerator");
    const uint32_t k_disp = find_type(core, k_enc, "System.IDisposable");
    const uint32_t k_icoll = find_type(core, k_enc, "System.Collections.Generic.ICollection`1");
    const uint32_t k_ng_coll = find_type(core, k_enc, "System.Collections.ICollection");
    const uint32_t k_pid = find_type(core, k_enc, "<PrivateImplementationDetails>");

    // Verify expected fields exist in authentic definitions.
    const uint32_t f_sr_keys = find_field_exact(coll, td_sr, "s_usingResourceKeys");
    const uint32_t f_ksr_keys = find_field_exact(core, k_sr, "s_usingResourceKeys");
    const uint32_t f_bh_span = find_field_exact(coll, td_bh, "_span");

    // Common signature type strings.
    const std::string S_SET = "System.Collections.Generic.SortedSet`1<!0>";
    const std::string S_NODE = "System.Collections.Generic.SortedSet`1+Node<!0>";
    const std::string S_ENUM = "System.Collections.Generic.SortedSet`1+Enumerator<!0>";
    const std::string S_ECOUNT = "System.Collections.Generic.SortedSet`1+ElementCount<!0>";
    const std::string S_SUB = "System.Collections.Generic.SortedSet`1+TreeSubSet<!0>";
    const std::string S_PRED = "System.Collections.Generic.TreeWalkPredicate`1<!0>";
    const std::string S_ICMP = "System.Collections.Generic.IComparer`1<!0>";
    const std::string S_IENUM = "System.Collections.Generic.IEnumerable`1<!0>";
    const std::string S_IENUMERATOR = "System.Collections.Generic.IEnumerator`1<!0>";
    const std::string S_COLOR = "System.Collections.Generic.NodeColor";
    const std::string S_ROT = "System.Collections.Generic.TreeRotation";

    auto set_il = [&](B slot, const Module& mod, const std::map<uint32_t, uint32_t>& enc,
                      const Method& m) {
        auto& b = g->bodies[slot];
        b.image = &mod.image;
        b.fn.method = &m;
        b.fn.owner = mod.owners.at(m.token);
        b.fn.origin = &mod.image;
        const auto blob = mod.tables.blob(mod.tables.get(6, m.token & kRidMask, 4));
        const auto desc = describe_method_sig(mod, enc, blob);
        b.arg_count = static_cast<uint16_t>(desc.params.size() + (desc.has_this ? 1u : 0u));
        b.local_count = static_cast<uint16_t>(m.local_count);
        b.max_stack = read_max_stack(mod, m);
        b.has_return = (desc.ret != "void");
        decode(mod.image, mod.tables, b.fn);
        decode_eh_clauses(mod, enc, b.fn);
    };

    auto set_svc = [&](B slot, const Module& mod, const std::map<uint32_t, uint32_t>& enc,
                       const Method& m) {
        auto& b = g->bodies[slot];
        b.image = &mod.image;
        b.service_method = &m;
        const auto blob = mod.tables.blob(mod.tables.get(6, m.token & kRidMask, 4));
        const auto desc = describe_method_sig(mod, enc, blob);
        b.arg_count = static_cast<uint16_t>(desc.params.size() + (desc.has_this ? 1u : 0u));
        b.has_return = (desc.ret != "void");
    };

    // --- Bind System.Collections.dll IL bodies ---
    auto c_m = [&](uint32_t td, std::string_view name, std::string_view sig, bool il = true) -> const Method& {
        return find_method_exact(coll, c_enc, td, name, sig, il);
    };
    auto k_m = [&](uint32_t td, std::string_view name, std::string_view sig, bool il = true) -> const Method& {
        return find_method_exact(core, k_enc, td, name, sig, il);
    };

    set_il(B::SetCtorDefault, coll, c_enc, c_m(td_set, ".ctor", "inst()->void"));
    set_il(B::SetCtorComparer, coll, c_enc, c_m(td_set, ".ctor", "inst(" + S_ICMP + ")->void"));
    set_il(B::SetCtorEnumerable, coll, c_enc, c_m(td_set, ".ctor", "inst(" + S_IENUM + ")->void"));
    set_il(B::SetCtorEnumerableComparer, coll, c_enc, c_m(td_set, ".ctor", "inst(" + S_IENUM + "," + S_ICMP + ")->void"));
    set_il(B::SetAddAllElements, coll, c_enc, c_m(td_set, "AddAllElements", "inst(" + S_IENUM + ")->void"));
    set_il(B::SetRemoveAllElements, coll, c_enc, c_m(td_set, "RemoveAllElements", "inst(" + S_IENUM + ")->void"));
    set_il(B::SetContainsAllElements, coll, c_enc, c_m(td_set, "ContainsAllElements", "inst(" + S_IENUM + ")->bool"));
    set_il(B::SetInOrderTreeWalk, coll, c_enc, c_m(td_set, "InOrderTreeWalk", "inst(" + S_PRED + ")->bool"));
    set_il(B::SetBreadthFirstTreeWalk, coll, c_enc, c_m(td_set, "BreadthFirstTreeWalk", "inst(" + S_PRED + ")->bool"));
    set_il(B::SetGetCount, coll, c_enc, c_m(td_set, "get_Count", "inst()->i4"));
    set_il(B::SetGetComparer, coll, c_enc, c_m(td_set, "get_Comparer", "inst()->" + S_ICMP));
    set_il(B::SetVersionCheck, coll, c_enc, c_m(td_set, "VersionCheck", "inst(bool)->void"));
    set_il(B::SetTotalCount, coll, c_enc, c_m(td_set, "TotalCount", "inst()->i4"));
    set_il(B::SetIsWithinRange, coll, c_enc, c_m(td_set, "IsWithinRange", "inst(!0)->bool"));
    set_il(B::SetAdd, coll, c_enc, c_m(td_set, "Add", "inst(!0)->bool"));
    set_il(B::SetAddIfNotPresent, coll, c_enc, c_m(td_set, "AddIfNotPresent", "inst(!0)->bool"));
    set_il(B::SetRemove, coll, c_enc, c_m(td_set, "Remove", "inst(!0)->bool"));
    set_il(B::SetDoRemove, coll, c_enc, c_m(td_set, "DoRemove", "inst(!0)->bool"));
    set_il(B::SetClear, coll, c_enc, c_m(td_set, "Clear", "inst()->void"));
    set_il(B::SetContains, coll, c_enc, c_m(td_set, "Contains", "inst(!0)->bool"));
    set_il(B::SetCopyTo1, coll, c_enc, c_m(td_set, "CopyTo", "inst(!0[])->void"));
    set_il(B::SetCopyTo2, coll, c_enc, c_m(td_set, "CopyTo", "inst(!0[],i4)->void"));
    set_il(B::SetCopyTo3, coll, c_enc, c_m(td_set, "CopyTo", "inst(!0[],i4,i4)->void"));
    set_il(B::SetGetEnumerator, coll, c_enc, c_m(td_set, "GetEnumerator", "inst()->" + S_ENUM));
    set_il(B::SetInterfaceGetEnumerator, coll, c_enc,
           c_m(td_set, "System.Collections.Generic.IEnumerable<T>.GetEnumerator", "inst()->" + S_IENUMERATOR));
    set_il(B::SetInsertionBalance, coll, c_enc,
           c_m(td_set, "InsertionBalance", "inst(" + S_NODE + ",ref " + S_NODE + "," + S_NODE + "," + S_NODE + ")->void"));
    set_il(B::SetReplaceChildOrRoot, coll, c_enc,
           c_m(td_set, "ReplaceChildOrRoot", "inst(" + S_NODE + "," + S_NODE + "," + S_NODE + ")->void"));
    set_il(B::SetReplaceNode, coll, c_enc,
           c_m(td_set, "ReplaceNode", "inst(" + S_NODE + "," + S_NODE + "," + S_NODE + "," + S_NODE + ")->void"));
    set_il(B::SetFindNode, coll, c_enc, c_m(td_set, "FindNode", "inst(!0)->" + S_NODE));
    set_il(B::SetInternalIndexOf, coll, c_enc, c_m(td_set, "InternalIndexOf", "inst(!0)->i4"));
    set_il(B::SetFindRange, coll, c_enc, c_m(td_set, "FindRange", "inst(!0,!0,bool,bool)->" + S_NODE));
    set_il(B::SetHasEqualComparer, coll, c_enc, c_m(td_set, "HasEqualComparer", "inst(" + S_SET + ")->bool"));
    set_il(B::SetUnionWith, coll, c_enc, c_m(td_set, "UnionWith", "inst(" + S_IENUM + ")->void"));
    set_il(B::SetConstructRootFromSortedArray, coll, c_enc,
           c_m(td_set, "ConstructRootFromSortedArray", "static(!0[],i4,i4," + S_NODE + ")->" + S_NODE));
    set_il(B::SetIntersectWith, coll, c_enc, c_m(td_set, "IntersectWith", "inst(" + S_IENUM + ")->void"));
    set_il(B::SetIntersectWithEnumerable, coll, c_enc,
           c_m(td_set, "IntersectWithEnumerable", "inst(" + S_IENUM + ")->void"));
    set_il(B::SetExceptWith, coll, c_enc, c_m(td_set, "ExceptWith", "inst(" + S_IENUM + ")->void"));
    set_il(B::SetSymmetricExceptWith, coll, c_enc, c_m(td_set, "SymmetricExceptWith", "inst(" + S_IENUM + ")->void"));
    set_il(B::SetSymmetricExceptWithSameSet, coll, c_enc,
           c_m(td_set, "SymmetricExceptWithSameComparer", "inst(" + S_SET + ")->void"));
    set_il(B::SetSymmetricExceptWithSameArr, coll, c_enc,
           c_m(td_set, "SymmetricExceptWithSameComparer", "inst(!0[],i4)->void"));
    set_il(B::SetIsSubsetOf, coll, c_enc, c_m(td_set, "IsSubsetOf", "inst(" + S_IENUM + ")->bool"));
    set_il(B::SetIsSubsetOfSame, coll, c_enc,
           c_m(td_set, "IsSubsetOfSortedSetWithSameComparer", "inst(" + S_SET + ")->bool"));
    set_il(B::SetIsProperSubsetOf, coll, c_enc, c_m(td_set, "IsProperSubsetOf", "inst(" + S_IENUM + ")->bool"));
    set_il(B::SetIsSupersetOf, coll, c_enc, c_m(td_set, "IsSupersetOf", "inst(" + S_IENUM + ")->bool"));
    set_il(B::SetIsProperSupersetOf, coll, c_enc, c_m(td_set, "IsProperSupersetOf", "inst(" + S_IENUM + ")->bool"));
    set_il(B::SetSetEquals, coll, c_enc, c_m(td_set, "SetEquals", "inst(" + S_IENUM + ")->bool"));
    set_il(B::SetOverlaps, coll, c_enc, c_m(td_set, "Overlaps", "inst(" + S_IENUM + ")->bool"));
    set_il(B::SetCheckUniqueAndUnfound, coll, c_enc,
           c_m(td_set, "CheckUniqueAndUnfoundElements", "inst(" + S_IENUM + ",bool)->" + S_ECOUNT));
    set_il(B::SetGetMin, coll, c_enc, c_m(td_set, "get_Min", "inst()->!0"));
    set_il(B::SetGetMinInternal, coll, c_enc, c_m(td_set, "get_MinInternal", "inst()->!0"));
    set_il(B::SetGetMax, coll, c_enc, c_m(td_set, "get_Max", "inst()->!0"));
    set_il(B::SetGetMaxInternal, coll, c_enc, c_m(td_set, "get_MaxInternal", "inst()->!0"));
    set_il(B::SetReverse, coll, c_enc, c_m(td_set, "Reverse", "inst()->" + S_IENUM));
    set_il(B::SetGetViewBetween, coll, c_enc, c_m(td_set, "GetViewBetween", "inst(!0,!0)->" + S_SET));
    set_il(B::SetTryGetValue, coll, c_enc, c_m(td_set, "TryGetValue", "inst(!0,ref !0)->bool"));
    set_il(B::SetLog2, coll, c_enc, c_m(td_set, "Log2", "static(i4)->i4"));

    // Node
    set_il(B::NodeCtor, coll, c_enc, c_m(td_node, ".ctor", "inst(!0," + S_COLOR + ")->void"));
    set_il(B::NodeIsNonNullRed, coll, c_enc, c_m(td_node, "IsNonNullRed", "static(" + S_NODE + ")->bool"));
    set_il(B::NodeIsNullOrBlack, coll, c_enc, c_m(td_node, "IsNullOrBlack", "static(" + S_NODE + ")->bool"));
    set_il(B::NodeGetItem, coll, c_enc, c_m(td_node, "get_Item", "inst()->!0"));
    set_il(B::NodeSetItem, coll, c_enc, c_m(td_node, "set_Item", "inst(!0)->void"));
    set_il(B::NodeGetLeft, coll, c_enc, c_m(td_node, "get_Left", "inst()->" + S_NODE));
    set_il(B::NodeSetLeft, coll, c_enc, c_m(td_node, "set_Left", "inst(" + S_NODE + ")->void"));
    set_il(B::NodeGetRight, coll, c_enc, c_m(td_node, "get_Right", "inst()->" + S_NODE));
    set_il(B::NodeSetRight, coll, c_enc, c_m(td_node, "set_Right", "inst(" + S_NODE + ")->void"));
    set_il(B::NodeGetColor, coll, c_enc, c_m(td_node, "get_Color", "inst()->" + S_COLOR));
    set_il(B::NodeSetColor, coll, c_enc, c_m(td_node, "set_Color", "inst(" + S_COLOR + ")->void"));
    set_il(B::NodeGetIsBlack, coll, c_enc, c_m(td_node, "get_IsBlack", "inst()->bool"));
    set_il(B::NodeGetIsRed, coll, c_enc, c_m(td_node, "get_IsRed", "inst()->bool"));
    set_il(B::NodeGetIs2Node, coll, c_enc, c_m(td_node, "get_Is2Node", "inst()->bool"));
    set_il(B::NodeGetIs4Node, coll, c_enc, c_m(td_node, "get_Is4Node", "inst()->bool"));
    set_il(B::NodeColorBlack, coll, c_enc, c_m(td_node, "ColorBlack", "inst()->void"));
    set_il(B::NodeColorRed, coll, c_enc, c_m(td_node, "ColorRed", "inst()->void"));
    set_il(B::NodeDeepClone, coll, c_enc, c_m(td_node, "DeepClone", "inst(i4)->" + S_NODE));
    set_il(B::NodeGetRotation, coll, c_enc, c_m(td_node, "GetRotation", "inst(" + S_NODE + "," + S_NODE + ")->" + S_ROT));
    set_il(B::NodeGetSibling, coll, c_enc, c_m(td_node, "GetSibling", "inst(" + S_NODE + ")->" + S_NODE));
    set_il(B::NodeShallowClone, coll, c_enc, c_m(td_node, "ShallowClone", "inst()->" + S_NODE));
    set_il(B::NodeSplit4Node, coll, c_enc, c_m(td_node, "Split4Node", "inst()->void"));
    set_il(B::NodeRotate, coll, c_enc, c_m(td_node, "Rotate", "inst(" + S_ROT + ")->" + S_NODE));
    set_il(B::NodeRotateLeft, coll, c_enc, c_m(td_node, "RotateLeft", "inst()->" + S_NODE));
    set_il(B::NodeRotateLeftRight, coll, c_enc, c_m(td_node, "RotateLeftRight", "inst()->" + S_NODE));
    set_il(B::NodeRotateRight, coll, c_enc, c_m(td_node, "RotateRight", "inst()->" + S_NODE));
    set_il(B::NodeRotateRightLeft, coll, c_enc, c_m(td_node, "RotateRightLeft", "inst()->" + S_NODE));
    set_il(B::NodeMerge2Nodes, coll, c_enc, c_m(td_node, "Merge2Nodes", "inst()->void"));
    set_il(B::NodeReplaceChild, coll, c_enc, c_m(td_node, "ReplaceChild", "inst(" + S_NODE + "," + S_NODE + ")->void"));

    // Enumerator
    set_il(B::EnumCtor1, coll, c_enc, c_m(td_enum, ".ctor", "inst(" + S_SET + ")->void"));
    set_il(B::EnumCtor2, coll, c_enc, c_m(td_enum, ".ctor", "inst(" + S_SET + ",bool)->void"));
    set_il(B::EnumInitialize, coll, c_enc, c_m(td_enum, "Initialize", "inst()->void"));
    set_il(B::EnumMoveNext, coll, c_enc, c_m(td_enum, "MoveNext", "inst()->bool"));
    set_il(B::EnumDispose, coll, c_enc, c_m(td_enum, "Dispose", "inst()->void"));
    set_il(B::EnumGetCurrent, coll, c_enc, c_m(td_enum, "get_Current", "inst()->!0"));
    set_il(B::EnumReset, coll, c_enc, c_m(td_enum, "Reset", "inst()->void"));

    // TreeSubSet
    set_il(B::SubCtor, coll, c_enc, c_m(td_sub, ".ctor", "inst(" + S_SET + ",!0,!0,bool,bool)->void"));
    set_il(B::SubAddIfNotPresent, coll, c_enc, c_m(td_sub, "AddIfNotPresent", "inst(!0)->bool"));
    set_il(B::SubContains, coll, c_enc, c_m(td_sub, "Contains", "inst(!0)->bool"));
    set_il(B::SubDoRemove, coll, c_enc, c_m(td_sub, "DoRemove", "inst(!0)->bool"));
    set_il(B::SubClear, coll, c_enc, c_m(td_sub, "Clear", "inst()->void"));
    set_il(B::SubIsWithinRange, coll, c_enc, c_m(td_sub, "IsWithinRange", "inst(!0)->bool"));
    set_il(B::SubGetMinInternal, coll, c_enc, c_m(td_sub, "get_MinInternal", "inst()->!0"));
    set_il(B::SubGetMaxInternal, coll, c_enc, c_m(td_sub, "get_MaxInternal", "inst()->!0"));
    set_il(B::SubInOrderTreeWalk, coll, c_enc, c_m(td_sub, "InOrderTreeWalk", "inst(" + S_PRED + ")->bool"));
    set_il(B::SubBreadthFirstTreeWalk, coll, c_enc, c_m(td_sub, "BreadthFirstTreeWalk", "inst(" + S_PRED + ")->bool"));
    set_il(B::SubFindNode, coll, c_enc, c_m(td_sub, "FindNode", "inst(!0)->" + S_NODE));
    set_il(B::SubInternalIndexOf, coll, c_enc, c_m(td_sub, "InternalIndexOf", "inst(!0)->i4"));
    set_il(B::SubVersionCheck, coll, c_enc, c_m(td_sub, "VersionCheck", "inst(bool)->void"));
    set_il(B::SubVersionCheckImpl, coll, c_enc, c_m(td_sub, "VersionCheckImpl", "inst(bool)->void"));
    set_il(B::SubTotalCount, coll, c_enc, c_m(td_sub, "TotalCount", "inst()->i4"));
    set_il(B::SubGetViewBetween, coll, c_enc, c_m(td_sub, "GetViewBetween", "inst(!0,!0)->" + S_SET));
    set_il(B::SubVersionCheckPredicate, coll, c_enc,
           find_method_prefix(coll, c_enc, td_sub, "<VersionCheckImpl>b__", "inst(" + S_NODE + ")->bool"));

    // Display classes & <Reverse>d__84
    set_il(B::DispClearCtor, coll, c_enc, c_m(td_disp_clear, ".ctor", "inst()->void"));
    set_il(B::DispClearInvoke, coll, c_enc, c_m(td_disp_clear, "<Clear>b__0", "inst(" + S_NODE + ")->bool"));
    set_il(B::DispCopyToCtor, coll, c_enc, c_m(td_disp_copy, ".ctor", "inst()->void"));
    set_il(B::DispCopyToInvoke, coll, c_enc, c_m(td_disp_copy, "<CopyTo>b__0", "inst(" + S_NODE + ")->bool"));
    set_il(B::RevCtor, coll, c_enc, c_m(td_rev, ".ctor", "inst(i4)->void"));
    set_il(B::RevDispose, coll, c_enc, c_m(td_rev, "System.IDisposable.Dispose", "inst()->void"));
    set_il(B::RevMoveNext, coll, c_enc, c_m(td_rev, "MoveNext", "inst()->bool"));
    set_il(B::RevGetCurrent, coll, c_enc,
           c_m(td_rev, "System.Collections.Generic.IEnumerator<T>.get_Current", "inst()->!0"));
    set_il(B::RevGetEnumerator, coll, c_enc,
           c_m(td_rev, "System.Collections.Generic.IEnumerable<T>.GetEnumerator", "inst()->" + S_IENUMERATOR));

    // BitHelper, EnumerableHelpers, Stack<T>, SR
    set_il(B::BitHelperCtor, coll, c_enc, c_m(td_bh, ".ctor", "inst(System.Span`1<i4>,bool)->void"));
    set_il(B::BitHelperMarkBit, coll, c_enc, c_m(td_bh, "MarkBit", "inst(i4)->void"));
    set_il(B::BitHelperIsMarked, coll, c_enc, c_m(td_bh, "IsMarked", "inst(i4)->bool"));
    set_il(B::BitHelperToIntArrayLength, coll, c_enc, c_m(td_bh, "ToIntArrayLength", "static(i4)->i4"));
    set_il(B::EnumHelpersToArray, coll, c_enc,
           c_m(td_eh, "ToArray", "gen1 static(System.Collections.Generic.IEnumerable`1<!!0>,ref i4)->!!0[]"));
    set_il(B::StackCtorCap, coll, c_enc, c_m(td_stack, ".ctor", "inst(i4)->void"));
    set_il(B::StackGetCount, coll, c_enc, c_m(td_stack, "get_Count", "inst()->i4"));
    set_il(B::StackClear, coll, c_enc, c_m(td_stack, "Clear", "inst()->void"));
    set_il(B::StackPop, coll, c_enc, c_m(td_stack, "Pop", "inst()->!0"));
    set_il(B::StackTryPop, coll, c_enc, c_m(td_stack, "TryPop", "inst(ref !0)->bool"));
    set_il(B::StackPush, coll, c_enc, c_m(td_stack, "Push", "inst(!0)->void"));
    set_il(B::StackPushWithResize, coll, c_enc, c_m(td_stack, "PushWithResize", "inst(!0)->void"));
    set_il(B::StackGrow, coll, c_enc, c_m(td_stack, "Grow", "inst(i4)->void"));
    set_il(B::StackThrowForEmpty, coll, c_enc, c_m(td_stack, "ThrowForEmptyStack", "inst()->void"));
    set_il(B::SrUsingResourceKeys, coll, c_enc, c_m(td_sr, "UsingResourceKeys", "static()->bool"));
    set_il(B::SrGetResourceString, coll, c_enc, c_m(td_sr, "GetResourceString", "static(string)->string"));
    set_il(B::SrArrayPlusOffTooSmall, coll, c_enc, c_m(td_sr, "get_Arg_ArrayPlusOffTooSmall", "static()->string"));
    set_il(B::SrEnumOpCantHappen, coll, c_enc, c_m(td_sr, "get_InvalidOperation_EnumOpCantHappen", "static()->string"));
    set_il(B::SrEnumFailedVersion, coll, c_enc, c_m(td_sr, "get_InvalidOperation_EnumFailedVersion", "static()->string"));
    set_il(B::SrLowerGreaterThanUpper, coll, c_enc,
           c_m(td_sr, "get_SortedSet_LowerValueGreaterThanUpperValue", "static()->string"));
    set_il(B::SrEmptyStack, coll, c_enc, c_m(td_sr, "get_InvalidOperation_EmptyStack", "static()->string"));

    // --- Bind System.Private.CoreLib.dll IL bodies ---
    set_il(B::CoreArgNullThrowIfNull, core, k_enc, k_m(k_argnull, "ThrowIfNull", "static(object,string)->void"));
    set_il(B::CoreArgNullThrow, core, k_enc, k_m(k_argnull, "Throw", "static(string)->void"));
    set_il(B::CoreArgOutOfRangeThrowIfNegative, core, k_enc,
           k_m(k_argoor, "ThrowIfNegative", "gen1 static(!!0,string)->void"));
    set_il(B::CoreArgOutOfRangeThrowNegative, core, k_enc,
           k_m(k_argoor, "ThrowNegative", "gen1 static(!!0,string)->void"));
    set_il(B::CoreIntIsNegative, core, k_enc, k_m(k_i32, "IsNegative", "static(i4)->bool"));
    set_il(B::CoreSrUsingResourceKeys, core, k_enc, k_m(k_sr, "UsingResourceKeys", "static()->bool"));
    set_il(B::CoreSrFormat3, core, k_enc, k_m(k_sr, "Format", "static(string,object,object)->string"));
    set_il(B::CoreSrMustBeNonNegative, core, k_enc,
           k_m(k_sr, "get_ArgumentOutOfRange_Generic_MustBeNonNegative", "static()->string"));
    set_il(B::CoreBitOpsLog2, core, k_enc, k_m(k_bitops, "Log2", "static(u4)->i4"));
    set_il(B::CoreBitOpsLog2Fallback, core, k_enc, k_m(k_bitops, "Log2SoftwareFallback", "static(u4)->i4"));
    set_il(B::CoreBitOpsGetLog2DeBruijn, core, k_enc,
           k_m(k_bitops, "get_Log2DeBruijn", "static()->System.ReadOnlySpan`1<u1>"));
    set_il(B::CoreGenericComparerCompare, core, k_enc, k_m(k_gcmp, "Compare", "inst(!0,!0)->i4"));
    set_il(B::CoreGenericComparerEquals, core, k_enc, k_m(k_gcmp, "Equals", "inst(object)->bool"));
    if (element == 8u) {
        set_il(B::CoreItemCompareTo, core, k_enc, k_m(k_i32, "CompareTo", "inst(i4)->i4"));
    } else {
        set_il(B::CoreItemCompareTo, core, k_enc, k_m(k_str, "CompareTo", "inst(string)->i4"));
    }

    // --- Bind verified terminal service leaves ---
    set_svc(B::SvcObjectCtor, core, k_enc, k_m(k_obj, ".ctor", "inst()->void", false));
    set_svc(B::SvcObjectGetType, core, k_enc, k_m(k_obj, "GetType", "inst()->System.Type", false));
    set_svc(B::SvcTypeOpEquality, core, k_enc, k_m(k_type, "op_Equality", "static(System.Type,System.Type)->bool", false));
    set_svc(B::SvcComparerDefault, core, k_enc,
            k_m(k_cmp, "get_Default", "static()->System.Collections.Generic.Comparer`1<!0>", false));
    set_svc(B::SvcStringCompare, core, k_enc,
            k_m(k_str, "Compare", "static(string,string,System.StringComparison)->i4", false));
    set_svc(B::SvcStringFormat3, core, k_enc, k_m(k_str, "Format", "static(string,object,object)->string", false));
    set_svc(B::SvcStringJoin, core, k_enc,
            k_m(k_str, "Join", "static(string,System.ReadOnlySpan`1<object>)->string", false));
    set_svc(B::SvcInlineArrayElemRef, core, k_enc,
            k_m(k_pid, "InlineArrayElementRef", "gen2 static(ref !!0,i4)->ref !!1", false));
    set_svc(B::SvcInlineArrayAsRoSpan, core, k_enc,
            k_m(k_pid, "InlineArrayAsReadOnlySpan", "gen2 static(ref !!0,i4)->System.ReadOnlySpan`1<!!1>", false));
    set_svc(B::SvcCoreSrGetResourceString, core, k_enc, k_m(k_sr, "GetResourceString", "static(string)->string", false));
    set_svc(B::SvcResourceManagerGet, coll, c_enc,
            c_m(td_sr, "get_ResourceManager", "static()->System.Resources.ResourceManager", false));
    set_svc(B::SvcResourceManagerGetString, core, k_enc, k_m(k_rm, "GetString", "inst(string)->string", false));
    set_svc(B::SvcArgNullCtor, core, k_enc, k_m(k_argnull, ".ctor", "inst(string)->void", false));
    set_svc(B::SvcArgOutOfRangeCtorParam, core, k_enc, k_m(k_argoor, ".ctor", "inst(string)->void", false));
    set_svc(B::SvcArgOutOfRangeCtorActual, core, k_enc,
            k_m(k_argoor, ".ctor", "inst(string,object,string)->void", false));
    set_svc(B::SvcArgExceptionCtorMsg, core, k_enc, k_m(k_argex, ".ctor", "inst(string)->void", false));
    set_svc(B::SvcArgExceptionCtorMsgParam, core, k_enc, k_m(k_argex, ".ctor", "inst(string,string)->void", false));
    set_svc(B::SvcInvalidOpCtorMsg, core, k_enc, k_m(k_invop, ".ctor", "inst(string)->void", false));
    set_svc(B::SvcRuntimeHelpersIsRef, core, k_enc,
            k_m(k_rth, "IsReferenceOrContainsReferences", "gen1 static()->bool", false));
    set_svc(B::SvcArrayEmpty, core, k_enc, k_m(k_arr, "Empty", "gen1 static()->!!0[]", false));
    set_svc(B::SvcArrayResize, core, k_enc, k_m(k_arr, "Resize", "gen1 static(ref !!0[],i4)->void", false));
    set_svc(B::SvcArrayClear, core, k_enc, k_m(k_arr, "Clear", "static(System.Array,i4,i4)->void", false));
    set_svc(B::SvcArrayGetMaxLength, core, k_enc, k_m(k_arr, "get_MaxLength", "static()->i4", false));
    set_svc(B::SvcArraySort, core, k_enc,
            k_m(k_arr, "Sort", "gen1 static(!!0[],i4,i4,System.Collections.Generic.IComparer`1<!!0>)->void", false));
    set_svc(B::SvcLzcntIsSupported, core, k_enc, k_m(k_lzcnt, "get_IsSupported", "static()->bool", false));
    set_svc(B::SvcLzcntLeadingZeroCount, core, k_enc, k_m(k_lzcnt, "LeadingZeroCount", "static(u4)->u4", false));
    set_svc(B::SvcX86BaseIsSupported, core, k_enc, k_m(k_x86, "get_IsSupported", "static()->bool", false));
    set_svc(B::SvcX86BaseBitScanReverse, core, k_enc, k_m(k_x86, "BitScanReverse", "static(u4)->u4", false));
    set_svc(B::SvcRoSpanByteCtor, core, k_enc, k_m(k_rospan, ".ctor", "inst(void*,i4)->void", false));
    set_svc(B::SvcRoSpanByteGetItem, core, k_enc,
            k_m(k_rospan, "get_Item", "inst(i4)->modreq(System.Runtime.InteropServices.InAttribute) ref !0", false));
    set_svc(B::SvcSpanIntCtor, core, k_enc, k_m(k_span, ".ctor", "inst(void*,i4)->void", false));
    set_svc(B::SvcSpanIntFromArray, core, k_enc,
            k_m(k_span, "op_Implicit", "static(!0[])->System.Span`1<!0>", false));
    set_svc(B::SvcSpanIntSlice, core, k_enc, k_m(k_span, "Slice", "inst(i4,i4)->System.Span`1<!0>", false));
    set_svc(B::SvcSpanIntClear, core, k_enc, k_m(k_span, "Clear", "inst()->void", false));
    set_svc(B::SvcSpanIntGetLength, core, k_enc, k_m(k_span, "get_Length", "inst()->i4", false));
    set_svc(B::SvcSpanIntGetItem, core, k_enc, k_m(k_span, "get_Item", "inst(i4)->ref !0", false));
    set_svc(B::SvcSpanIntToRoSpan, core, k_enc,
            k_m(k_span, "op_Implicit", "static(System.Span`1<!0>)->System.ReadOnlySpan`1<!0>", false));
    set_svc(B::SvcRoSpanIntGetLength, core, k_enc, k_m(k_rospan, "get_Length", "inst()->i4", false));
    set_svc(B::SvcRoSpanIntGetItem, core, k_enc,
            k_m(k_rospan, "get_Item", "inst(i4)->modreq(System.Runtime.InteropServices.InAttribute) ref !0", false));
    set_svc(B::SvcEnvCurrentThreadId, core, k_enc, k_m(k_env, "get_CurrentManagedThreadId", "static()->i4", false));
    set_svc(B::SvcValueTupleCtor, core, k_enc, k_m(k_vt2, ".ctor", "inst(!0,!1)->void", false));
    set_svc(B::SvcDelegateCtor, coll, c_enc, c_m(td_pred, ".ctor", "inst(object,intptr)->void", false));
    set_svc(B::SvcDelegateInvoke, coll, c_enc, c_m(td_pred, "Invoke", "inst(" + S_NODE + ")->bool", false));
    set_svc(B::SvcListCtor0, core, k_enc, k_m(k_list, ".ctor", "inst()->void", false));
    set_svc(B::SvcListCtorCap, core, k_enc, k_m(k_list, ".ctor", "inst(i4)->void", false));
    set_svc(B::SvcListAdd, core, k_enc, k_m(k_list, "Add", "inst(!0)->void", false));
    set_svc(B::SvcListGetCount, core, k_enc, k_m(k_list, "get_Count", "inst()->i4", false));
    set_svc(B::SvcListGetItem, core, k_enc, k_m(k_list, "get_Item", "inst(i4)->!0", false));
    set_svc(B::SvcListRemoveAt, core, k_enc, k_m(k_list, "RemoveAt", "inst(i4)->void", false));
    set_svc(B::SvcListGetEnum, core, k_enc,
            k_m(k_list, "GetEnumerator", "inst()->System.Collections.Generic.List`1+Enumerator<!0>", false));
    set_svc(B::SvcListEnumMoveNext, core, k_enc, k_m(k_listenum, "MoveNext", "inst()->bool", false));
    set_svc(B::SvcListEnumCurrent, core, k_enc, k_m(k_listenum, "get_Current", "inst()->!0", false));
    set_svc(B::SvcListEnumDispose, core, k_enc, k_m(k_listenum, "Dispose", "inst()->void", false));
    set_svc(B::SvcQueueCtor0, core, k_enc, k_m(k_queue, ".ctor", "inst()->void", false));
    set_svc(B::SvcQueueEnqueue, core, k_enc, k_m(k_queue, "Enqueue", "inst(!0)->void", false));
    set_svc(B::SvcQueueDequeue, core, k_enc, k_m(k_queue, "Dequeue", "inst()->!0", false));
    set_svc(B::SvcQueueGetCount, core, k_enc, k_m(k_queue, "get_Count", "inst()->i4", false));
    set_svc(B::SvcEnumerableGetEnum, core, k_enc,
            k_m(k_ienum, "GetEnumerator", "inst()->System.Collections.Generic.IEnumerator`1<!0>", false));
    set_svc(B::SvcEnumeratorMoveNext, core, k_enc, k_m(k_ng_enum, "MoveNext", "inst()->bool", false));
    set_svc(B::SvcEnumeratorCurrent, core, k_enc, k_m(k_ienumerator, "get_Current", "inst()->!0", false));
    set_svc(B::SvcDisposableDispose, core, k_enc, k_m(k_disp, "Dispose", "inst()->void", false));
    set_svc(B::SvcCollectionGetCount, core, k_enc, k_m(k_icoll, "get_Count", "inst()->i4", false));
    set_svc(B::SvcCollectionCopyTo, core, k_enc, k_m(k_icoll, "CopyTo", "inst(!0[],i4)->void", false));
    set_svc(B::SvcNonGenCollectionGetCount, core, k_enc, k_m(k_ng_coll, "get_Count", "inst()->i4", false));

    // Build reverse lookup tables from (image, MethodDef token) -> Body.
    std::map<std::pair<const metadata::Image*, uint32_t>, uint16_t> method_to_body;
    for (uint16_t i = 0; i < B::Size; ++i) {
        const auto& b = g->bodies[i];
        const Method* m = i < B::FirstService ? b.fn.method : b.service_method;
        if (b.image && m) {
            method_to_body.emplace(std::make_pair(b.image, m->token), i);
        }
    }

    // Build canonical (owner_type_name, member_name, sig_text) -> Body table for MemberRef resolution.
    std::map<std::tuple<std::string, std::string, std::string>, uint16_t> ref_to_body;
    const auto add_ref = [&](std::string owner, std::string name, std::string sig, B bid) {
        ref_to_body.emplace(std::make_tuple(std::move(owner), std::move(name), std::move(sig)),
                            static_cast<uint16_t>(bid));
    };

    // Map all SortedSet<T> / Node / Enumerator / TreeSubSet / Display / Reverse / Stack<T> MemberRefs.
    const std::string S_STACK_NODE = "System.Collections.Generic.Stack`1<" + S_NODE + ">";
    const std::string S_PAIR = "System.ValueTuple`2<" + S_NODE + "," + S_NODE + ">";
    const std::string S_STACK_PAIR = "System.Collections.Generic.Stack`1<" + S_PAIR + ">";
    const std::string S_DISP_CLEAR = disp_clear_name + "<!0>";
    const std::string S_DISP_COPY = disp_copy_name + "<!0>";
    const std::string S_REV = rev_name + "<!0>";
    const std::string S_LIST = "System.Collections.Generic.List`1<!0>";
    const std::string S_LIST_ENUM = "System.Collections.Generic.List`1+Enumerator<!0>";
    const std::string S_QUEUE = "System.Collections.Generic.Queue`1<" + S_NODE + ">";

    auto register_type_methods = [&](const Module& mod, const std::map<uint32_t, uint32_t>& enc,
                                     const std::string& owner_spec, uint16_t from_b, uint16_t to_b) {
        for (uint16_t b = from_b; b <= to_b; ++b) {
            const Method* m = g->bodies[b].fn.method;
            const auto blob = mod.tables.blob(mod.tables.get(6, m->token & kRidMask, 4));
            const auto desc = describe_method_sig(mod, enc, blob);
            add_ref(owner_spec, m->name, desc.text, static_cast<B>(b));
        }
    };
    register_type_methods(coll, c_enc, S_SET, B::SetCtorDefault, B::SetLog2);
    register_type_methods(coll, c_enc, S_NODE, B::NodeCtor, B::NodeReplaceChild);
    register_type_methods(coll, c_enc, S_ENUM, B::EnumCtor1, B::EnumReset);
    register_type_methods(coll, c_enc, S_SUB, B::SubCtor, B::SubVersionCheckPredicate);
    register_type_methods(coll, c_enc, S_DISP_CLEAR, B::DispClearCtor, B::DispClearInvoke);
    register_type_methods(coll, c_enc, S_DISP_COPY, B::DispCopyToCtor, B::DispCopyToInvoke);
    register_type_methods(coll, c_enc, S_REV, B::RevCtor, B::RevGetEnumerator);
    register_type_methods(coll, c_enc, S_STACK_NODE, B::StackCtorCap, B::StackThrowForEmpty);
    register_type_methods(coll, c_enc, S_STACK_PAIR, B::StackCtorCap, B::StackThrowForEmpty);

    // Cross-image & generic CoreLib MemberRefs referenced by System.Collections.dll & CoreLib IL.
    add_ref("System.Object", ".ctor", "inst()->void", B::SvcObjectCtor);
    add_ref("System.Object", "Equals", "inst(object)->bool", B::CoreGenericComparerEquals);
    add_ref("System.Object", "GetType", "inst()->System.Type", B::SvcObjectGetType);
    add_ref("System.Type", "op_Equality", "static(System.Type,System.Type)->bool", B::SvcTypeOpEquality);
    add_ref("System.Collections.Generic.Comparer`1<!0>", "get_Default",
            "static()->System.Collections.Generic.Comparer`1<!0>", B::SvcComparerDefault);
    add_ref("System.Collections.Generic.IComparer`1<!0>", "Compare", "inst(!0,!0)->i4", B::CoreGenericComparerCompare);
    add_ref("System.IComparable`1<!0>", "CompareTo", "inst(!0)->i4", B::CoreItemCompareTo);
    add_ref("System.Numerics.INumberBase`1<!!0>", "IsNegative", "static(!0)->bool", B::CoreIntIsNegative);
    add_ref("System.ArgumentNullException", "ThrowIfNull", "static(object,string)->void", B::CoreArgNullThrowIfNull);
    add_ref("System.ArgumentOutOfRangeException", "ThrowIfNegative", "gen1 static(!!0,string)->void",
            B::CoreArgOutOfRangeThrowIfNegative);
    add_ref("System.ArgumentOutOfRangeException", ".ctor", "inst(string)->void", B::SvcArgOutOfRangeCtorParam);
    add_ref("System.ArgumentOutOfRangeException", ".ctor", "inst(string,object,string)->void",
            B::SvcArgOutOfRangeCtorActual);
    add_ref("System.ArgumentException", ".ctor", "inst(string)->void", B::SvcArgExceptionCtorMsg);
    add_ref("System.ArgumentException", ".ctor", "inst(string,string)->void", B::SvcArgExceptionCtorMsgParam);
    add_ref("System.InvalidOperationException", ".ctor", "inst(string)->void", B::SvcInvalidOpCtorMsg);
    add_ref("System.Resources.ResourceManager", "GetString", "inst(string)->string", B::SvcResourceManagerGetString);
    add_ref("System.Numerics.BitOperations", "Log2", "static(u4)->i4", B::CoreBitOpsLog2);
    add_ref("System.Runtime.CompilerServices.RuntimeHelpers", "IsReferenceOrContainsReferences",
            "gen1 static()->bool", B::SvcRuntimeHelpersIsRef);
    add_ref("System.Array", "Empty", "gen1 static()->!!0[]", B::SvcArrayEmpty);
    add_ref("System.Array", "Resize", "gen1 static(ref !!0[],i4)->void", B::SvcArrayResize);
    add_ref("System.Array", "Clear", "static(System.Array,i4,i4)->void", B::SvcArrayClear);
    add_ref("System.Array", "get_MaxLength", "static()->i4", B::SvcArrayGetMaxLength);
    add_ref("System.Array", "Sort", "gen1 static(!!0[],i4,i4,System.Collections.Generic.IComparer`1<!!0>)->void",
            B::SvcArraySort);
    add_ref("System.ReadOnlySpan`1<u1>", ".ctor", "inst(void*,i4)->void", B::SvcRoSpanByteCtor);
    add_ref("System.ReadOnlySpan`1<u1>", "get_Item",
            "inst(i4)->modreq(System.Runtime.InteropServices.InAttribute) ref !0", B::SvcRoSpanByteGetItem);
    add_ref("System.Span`1<i4>", ".ctor", "inst(void*,i4)->void", B::SvcSpanIntCtor);
    add_ref("System.Span`1<i4>", "op_Implicit", "static(!0[])->System.Span`1<!0>", B::SvcSpanIntFromArray);
    add_ref("System.Span`1<i4>", "Slice", "inst(i4,i4)->System.Span`1<!0>", B::SvcSpanIntSlice);
    add_ref("System.Span`1<i4>", "Clear", "inst()->void", B::SvcSpanIntClear);
    add_ref("System.Span`1<i4>", "get_Length", "inst()->i4", B::SvcSpanIntGetLength);
    add_ref("System.Span`1<i4>", "get_Item", "inst(i4)->ref !0", B::SvcSpanIntGetItem);
    add_ref("System.Span`1<i4>", "op_Implicit", "static(System.Span`1<!0>)->System.ReadOnlySpan`1<!0>",
            B::SvcSpanIntToRoSpan);
    add_ref("System.ReadOnlySpan`1<i4>", "get_Length", "inst()->i4", B::SvcRoSpanIntGetLength);
    add_ref("System.ReadOnlySpan`1<i4>", "get_Item",
            "inst(i4)->modreq(System.Runtime.InteropServices.InAttribute) ref !0", B::SvcRoSpanIntGetItem);
    add_ref("System.Environment", "get_CurrentManagedThreadId", "static()->i4", B::SvcEnvCurrentThreadId);
    add_ref(S_PAIR, ".ctor", "inst(!0,!1)->void", B::SvcValueTupleCtor);
    add_ref(S_PRED, ".ctor", "inst(object,intptr)->void", B::SvcDelegateCtor);
    add_ref(S_PRED, "Invoke", "inst(" + S_NODE + ")->bool", B::SvcDelegateInvoke);
    add_ref(S_LIST, ".ctor", "inst()->void", B::SvcListCtor0);
    add_ref(S_LIST, ".ctor", "inst(i4)->void", B::SvcListCtorCap);
    add_ref(S_LIST, "Add", "inst(!0)->void", B::SvcListAdd);
    add_ref(S_LIST, "get_Count", "inst()->i4", B::SvcListGetCount);
    add_ref(S_LIST, "get_Item", "inst(i4)->!0", B::SvcListGetItem);
    add_ref(S_LIST, "RemoveAt", "inst(i4)->void", B::SvcListRemoveAt);
    add_ref(S_LIST, "GetEnumerator", "inst()->System.Collections.Generic.List`1+Enumerator<!0>", B::SvcListGetEnum);
    add_ref(S_LIST_ENUM, "MoveNext", "inst()->bool", B::SvcListEnumMoveNext);
    add_ref(S_LIST_ENUM, "get_Current", "inst()->!0", B::SvcListEnumCurrent);
    add_ref(S_QUEUE, ".ctor", "inst()->void", B::SvcQueueCtor0);
    add_ref(S_QUEUE, "Enqueue", "inst(!0)->void", B::SvcQueueEnqueue);
    add_ref(S_QUEUE, "Dequeue", "inst()->!0", B::SvcQueueDequeue);
    add_ref(S_QUEUE, "get_Count", "inst()->i4", B::SvcQueueGetCount);
    add_ref(S_IENUM, "GetEnumerator", "inst()->System.Collections.Generic.IEnumerator`1<!0>", B::SvcEnumerableGetEnum);
    add_ref("System.Collections.Generic.IEnumerable`1<!!0>", "GetEnumerator",
            "inst()->System.Collections.Generic.IEnumerator`1<!0>", B::SvcEnumerableGetEnum);
    add_ref("System.Collections.IEnumerator", "MoveNext", "inst()->bool", B::SvcEnumeratorMoveNext);
    add_ref(S_IENUMERATOR, "get_Current", "inst()->!0", B::SvcEnumeratorCurrent);
    add_ref("System.Collections.Generic.IEnumerator`1<!!0>", "get_Current", "inst()->!0", B::SvcEnumeratorCurrent);
    add_ref("System.IDisposable", "Dispose", "inst()->void", B::SvcDisposableDispose);
    add_ref("System.Collections.Generic.ICollection`1<!0>", "get_Count", "inst()->i4", B::SvcCollectionGetCount);
    add_ref("System.Collections.Generic.ICollection`1<!!0>", "get_Count", "inst()->i4", B::SvcCollectionGetCount);
    add_ref("System.Collections.Generic.ICollection`1<!!0>", "CopyTo", "inst(!0[],i4)->void", B::SvcCollectionCopyTo);
    add_ref("System.Collections.ICollection", "get_Count", "inst()->i4", B::SvcNonGenCollectionGetCount);

    // Map canonical (owner_type_name, field_name) -> FieldSlot.
    std::map<std::pair<std::string, std::string>, F> field_map = {
        {{S_SET, "root"}, F::SetRoot},
        {{S_SET, "comparer"}, F::SetComparer},
        {{S_SET, "count"}, F::SetCount},
        {{S_SET, "version"}, F::SetVersion},
        {{S_SUB, "_underlying"}, F::SubUnderlying},
        {{S_SUB, "_min"}, F::SubMin},
        {{S_SUB, "_max"}, F::SubMax},
        {{S_SUB, "_countVersion"}, F::SubCountVersion},
        {{S_SUB, "_lBoundActive"}, F::SubLBoundActive},
        {{S_SUB, "_uBoundActive"}, F::SubUBoundActive},
        {{S_NODE, "<Item>k__BackingField"}, F::NodeItem},
        {{S_NODE, "<Left>k__BackingField"}, F::NodeLeft},
        {{S_NODE, "<Right>k__BackingField"}, F::NodeRight},
        {{S_NODE, "<Color>k__BackingField"}, F::NodeColor},
        {{S_ENUM, "_tree"}, F::EnumTree},
        {{S_ENUM, "_version"}, F::EnumVersion},
        {{S_ENUM, "_stack"}, F::EnumStack},
        {{S_ENUM, "_current"}, F::EnumCurrent},
        {{S_ENUM, "_reverse"}, F::EnumReverse},
        {{S_ECOUNT, "UniqueCount"}, F::ElemUniqueCount},
        {{S_ECOUNT, "UnfoundCount"}, F::ElemUnfoundCount},
        {{S_DISP_CLEAR, "toRemove"}, F::DispClearToRemove},
        {{S_DISP_COPY, "index"}, F::DispCopyIndex},
        {{S_DISP_COPY, "count"}, F::DispCopyCount},
        {{S_DISP_COPY, "array"}, F::DispCopyArray},
        {{S_REV, "<>1__state"}, F::RevState},
        {{S_REV, "<>2__current"}, F::RevCurrent},
        {{S_REV, "<>l__initialThreadId"}, F::RevThreadId},
        {{S_REV, "<>4__this"}, F::RevThis},
        {{S_REV, "<e>5__2"}, F::RevEnum},
        {{S_STACK_NODE, "_array"}, F::StackArray},
        {{S_STACK_NODE, "_size"}, F::StackSize},
        {{S_STACK_NODE, "_version"}, F::StackVersion},
        {{S_STACK_PAIR, "_array"}, F::StackArray},
        {{S_STACK_PAIR, "_size"}, F::StackSize},
        {{S_STACK_PAIR, "_version"}, F::StackVersion},
        {{S_PAIR, "Item1"}, F::TupleItem1},
        {{S_PAIR, "Item2"}, F::TupleItem2},
    };
    // Stack<T> self-fields use Stack`1<!0>.
    const std::string S_STACK_SELF = "System.Collections.Generic.Stack`1<!0>";
    field_map[{S_STACK_SELF, "_array"}] = F::StackArray;
    field_map[{S_STACK_SELF, "_size"}] = F::StackSize;
    field_map[{S_STACK_SELF, "_version"}] = F::StackVersion;
    register_type_methods(coll, c_enc, S_STACK_SELF, B::StackCtorCap, B::StackThrowForEmpty);

    const metadata::UserStringHeap coll_us(coll.pe);
    const metadata::UserStringHeap core_us(core.pe);
    bool got_debruijn = false;

    const auto resolve_type_slot = [&](const Module& mod, const std::map<uint32_t, uint32_t>& enc,
                                       uint32_t tok) -> T {
        const std::string name = describe_typespec(mod, enc, tok);
        if (name == "!0" || name == "!!0") return T::TypeItem;
        if (name == "System.Int32") return T::TypeInt32;
        if (name == S_SET) return T::TypeSortedSet;
        if (name == S_SUB) return T::TypeTreeSubSet;
        if (name == S_ENUM) return T::TypeEnumerator;
        if (name == S_LIST_ENUM) return T::TypeListEnumerator;
        if (name == "System.Collections.Generic.ICollection`1<!0>" ||
            name == "System.Collections.Generic.ICollection`1<!!0>") return T::TypeICollectionGeneric;
        if (name == "System.Collections.ICollection") return T::TypeICollectionNonGen;
        if (name == "System.IComparable`1<!0>") return T::TypeIComparableGeneric;
        if (name == "System.Numerics.INumberBase`1<!!0>") return T::TypeINumberBaseGeneric;
        if (name.find("InlineArray") != std::string::npos) return T::TypeInlineArray3;
        throw ParseError{5, 0, "unexpected type operand in SortedSet BCL body"};
    };

    const auto resolve_call_token = [&](const Module& mod, const std::map<uint32_t, uint32_t>& enc,
                                        uint32_t tok, uint32_t constraint, T& extra_type) -> uint16_t {
        uint32_t base_tok = tok;
        if ((tok >> 24) == 43) {
            const uint32_t rid = tok & kRidMask;
            require(rid && rid <= mod.tables.count(43), "bad MethodSpec token");
            const uint32_t coded = mod.tables.get(43, rid, 0);
            base_tok = ((coded & 1u) ? 0x0a000000u : 0x06000000u) | (coded >> 1);
            const auto ms_args = describe_methodspec(mod, enc, mod.tables.blob(mod.tables.get(43, rid, 1)));
            // Validate instantiation args.
            for (const auto& a : ms_args) {
                require(a == "!0" || a == "!!0" || a == "i4" || a == "object" ||
                        a.find("InlineArray") != std::string::npos,
                        "unsupported MethodSpec instantiation in SortedSet");
            }
        }
        if ((base_tok >> 24) == 6) {
            const auto it = method_to_body.find({&mod.image, base_tok});
            require(it != method_to_body.end(), "unexpected local MethodDef call in SortedSet BCL body");
            return it->second;
        }
        require((base_tok >> 24) == 10, "expected MemberRef call in SortedSet BCL body");
        const uint32_t rid = base_tok & kRidMask;
        require(rid && rid <= mod.tables.count(10), "bad MemberRef token");
        const uint32_t parent_coded = mod.tables.get(10, rid, 0);
        const uint32_t ptag = parent_coded & 7u;
        const uint32_t prid = parent_coded >> 3;
        require(ptag == 0 || ptag == 1 || ptag == 4, "unsupported MemberRef parent in SortedSet");
        const uint32_t ptok = (ptag == 0 ? 0x02000000u : ptag == 1 ? 0x01000000u : 0x1b000000u) | prid;
        const std::string owner = describe_typespec(mod, enc, ptok);
        const std::string name(mod.tables.string(mod.tables.get(10, rid, 1)));
        const auto sig = describe_method_sig(mod, enc, mod.tables.blob(mod.tables.get(10, rid, 2)));
        if (owner == S_STACK_PAIR && name == ".ctor") extra_type = T::TypeNodePair;
        // Constrained IDisposable.Dispose on Enumerator or List<T>.Enumerator.
        if (constraint && owner == "System.IDisposable" && name == "Dispose" && sig.text == "inst()->void") {
            const T ct = resolve_type_slot(mod, enc, constraint);
            if (ct == T::TypeEnumerator) return B::EnumDispose;
            if (ct == T::TypeListEnumerator) return B::SvcListEnumDispose;
            throw ParseError{5, 0, "unexpected constrained Dispose target in SortedSet"};
        }
        const auto it = ref_to_body.find({owner, name, sig.text});
        require(it != ref_to_body.end(), "unresolved MemberRef call in SortedSet BCL body");
        return it->second;
    };

    const auto resolve_field_token = [&](const Module& mod, const std::map<uint32_t, uint32_t>& enc,
                                         uint32_t tok, uint16_t bid) -> F {
        const uint32_t tbl = tok >> 24;
        if (tbl == 4) {
            if (&mod.image == &coll.image && tok == f_sr_keys) return F::SrUsingKeys;
            if (&mod.image == &core.image && tok == f_ksr_keys) return F::CoreSrUsingKeys;
            if (&mod.image == &coll.image && tok == f_bh_span) return F::BitHelperSpan;
            if (&mod.image == &core.image && bid == B::CoreBitOpsGetLog2DeBruijn) {
                const auto data = metadata::read_core_byte_data(core.pe, core.tables, tok, 32u);
                require(data.size() == 32u, "bad Log2DeBruijn table size");
                std::copy(data.begin(), data.end(), g->log2_debruijn.begin());
                got_debruijn = true;
                return F::Log2DeBruijnRva;
            }
            throw ParseError{5, 0, "unexpected FieldDef in SortedSet BCL body"};
        }
        require(tbl == 10, "expected FieldDef or MemberRef field in SortedSet");
        const uint32_t rid = tok & kRidMask;
        require(rid && rid <= mod.tables.count(10), "bad field MemberRef");
        const uint32_t pc = mod.tables.get(10, rid, 0);
        const uint32_t pt = pc & 7u;
        const uint32_t pr = pc >> 3;
        require(pt == 0 || pt == 1 || pt == 4, "bad field MemberRef parent");
        const uint32_t ptok = (pt == 0 ? 0x02000000u : pt == 1 ? 0x01000000u : 0x1b000000u) | pr;
        const std::string owner = describe_typespec(mod, enc, ptok);
        const std::string name(mod.tables.string(mod.tables.get(10, rid, 1)));
        (void)describe_field_sig(mod, enc, mod.tables.blob(mod.tables.get(10, rid, 2)));
        const auto it = field_map.find({owner, name});
        require(it != field_map.end(), "unresolved field MemberRef in SortedSet BCL body");
        return it->second;
    };

    // Resolve and verify every instruction in all IL bodies upfront.
    for (uint16_t bid = 0; bid < B::FirstService; ++bid) {
        auto& body = g->bodies[bid];
        const Module& mod = (body.image == &coll.image) ? coll : core;
        const auto& enc = (body.image == &coll.image) ? c_enc : k_enc;
        const auto& us = (body.image == &coll.image) ? coll_us : core_us;
        const size_t n = body.fn.code.size();
        body.calls.assign(n, static_cast<uint16_t>(B::Size));
        body.fields.assign(n, F::NoField);
        body.types.assign(n, T::NoType);
        for (size_t i = 0; i < n; ++i) {
            const auto& ins = body.fn.code[i];
            require(opcode_allowed(ins.op) && !ins.tail && !ins.alignment && !ins.is_volatile,
                    "disallowed opcode or prefix in SortedSet BCL body");
            if (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73 || ins.op == 0xfe06) {
                T extra = T::NoType;
                body.calls[i] = resolve_call_token(mod, enc, ins.operand, ins.constraint, extra);
                if (extra != T::NoType) body.types[i] = extra;
            } else if (ins.op >= 0x7b && ins.op <= 0x7f) {
                body.fields[i] = resolve_field_token(mod, enc, ins.operand, bid);
            } else if (ins.op == 0x74 || ins.op == 0x75 || ins.op == 0x81 || ins.op == 0x8c ||
                       ins.op == 0x8d || ins.op == 0xa3 || ins.op == 0xa4 || ins.op == 0xfe15) {
                body.types[i] = resolve_type_slot(mod, enc, ins.operand);
            } else if (ins.op == 0x72) {
                body.strings.emplace(static_cast<uint32_t>(i),
                                     us.read_with_control_flags(ins.operand, 0, 65536u));
            }
        }
        verify_stack_balance(*g, bid);
    }
    require(got_debruijn, "missing BitOperations.Log2DeBruijn RVA data");
    return g;
}

// Match caller's MemberRef (and optional constrained TypeSpec) for SortedSet<int> or SortedSet<string>.
inline bool parse_sorted_set_owner(const Module& source, uint32_t typespec_tok, uint8_t& elem, bool& is_enum) {
    if ((typespec_tok >> 24) != 27) return false;
    const uint32_t rid = typespec_tok & kRidMask;
    if (!rid || rid > source.tables.count(27)) return false;
    const auto blob = source.tables.blob(source.tables.get(27, rid, 0));
    Shape s(source, blob);
    if (!s.take({0x15})) return false;
    uint8_t kind = 0;
    if (s.take({0x12})) {
        kind = 0x12;
        is_enum = false;
    } else if (s.take({0x11})) {
        kind = 0x11;
        is_enum = true;
    } else {
        return false;
    }
    uint32_t tref = 0;
    if (!s.type_ref(tref) || (tref >> 24) != 1) return false;
    uint32_t row = tref & kRidMask;
    if (!row || row > source.tables.count(1)) return false;
    if (is_enum) {
        const uint32_t scope = source.tables.get(1, row, 0);
        if ((scope & 3u) != 3u || source.tables.string(source.tables.get(1, row, 1)) != "Enumerator" ||
            !source.tables.string(source.tables.get(1, row, 2)).empty()) return false;
        row = scope >> 2;
    }
    if (!assembly_type_ref(source, row, "SortedSet`1", "System.Collections.Generic", kCollectionsIdentity))
        return false;
    if (s.end({1, 8})) { elem = 8u; return true; }
    if (s.end({1, 14})) { elem = 14u; return true; }
    (void)kind;
    return false;
}

inline bool match_caller_request(const Module& source, uint32_t token, uint32_t constraint,
                                 LinkedSortedSetSite& site, bool& legacy_fallback_allowed) {
    legacy_fallback_allowed = false;
    if ((token >> 24) != 10) return false;
    const uint32_t rid = token & kRidMask;
    if (!rid || rid > source.tables.count(10)) return false;
    const uint32_t parent = source.tables.get(10, rid, 0);
    const auto name = source.tables.string(source.tables.get(10, rid, 1));
    const auto sig_blob = source.tables.blob(source.tables.get(10, rid, 2));

    // Case 1: constrained. SortedSet<T>.Enumerator callvirt IDisposable::Dispose
    if (constraint) {
        if ((parent & 7u) != 1u || !runtime_type(source, parent >> 3, "IDisposable", "System") || name != "Dispose")
            return false;
        uint8_t elem = 0;
        bool is_enum = false;
        if (!parse_sorted_set_owner(source, constraint, elem, is_enum) || !is_enum) return false;
        const auto desc = describe_method_sig(source, build_enclosing_map(source.tables), sig_blob);
        if (desc.text != "inst()->void") return false;
        site = {};
        site.element = elem;
        site.entry = B::EnumDispose;
        site.constrained_dispose = true;
        site.call_token = token;
        const Type recv = elem == 8u ? Type{Kind::IntListEnumeratorAddress, 4u}
                                     : Type{Kind::SortedSetEnumeratorAddress, 14u};
        site.call = {{{}, {}, true}, recv, token, Builtin::LinkedSortedSet, elem};
        legacy_fallback_allowed = (elem == 8u);
        return true;
    }

    if ((parent & 7u) != 4u) return false;
    const uint32_t ts_tok = 0x1b000000u | (parent >> 3);

    // Case 2: IEnumerable<string>::GetEnumerator / IEnumerator<string>::get_Current (for SortedSet<string>.Reverse)
    {
        const uint32_t ts_rid = ts_tok & kRidMask;
        if (ts_rid && ts_rid <= source.tables.count(27)) {
            Shape s(source, source.tables.blob(source.tables.get(27, ts_rid, 0)));
            uint32_t tref = 0;
            if (s.take({0x15, 0x12}) && s.type_ref(tref) && (tref >> 24) == 1 && s.end({1, 14})) {
                const uint32_t trow = tref & kRidMask;
                if (runtime_type(source, trow, "IEnumerable`1", "System.Collections.Generic") &&
                    name == "GetEnumerator") {
                    const auto desc = describe_method_sig(source, build_enclosing_map(source.tables), sig_blob);
                    if (desc.text == "inst()->System.Collections.Generic.IEnumerator`1<!0>") {
                        site = {};
                        site.element = 14u;
                        site.entry = B::RevGetEnumerator;
                        site.rev_interface = true;
                        site.call_token = token;
                        site.call = {{{Kind::SortedSetStringEnum}, {}, true},
                                     {Kind::IoRecord, network_option::header_values}, token,
                                     Builtin::LinkedSortedSet, 14u};
                        return true;
                    }
                }
                if (runtime_type(source, trow, "IEnumerator`1", "System.Collections.Generic") &&
                    name == "get_Current") {
                    const auto desc = describe_method_sig(source, build_enclosing_map(source.tables), sig_blob);
                    if (desc.text == "inst()->!0") {
                        site = {};
                        site.element = 14u;
                        site.entry = B::RevGetCurrent;
                        site.rev_interface = true;
                        site.call_token = token;
                        site.call = {{{Kind::String}, {}, true}, {Kind::SortedSetStringEnum}, token,
                                     Builtin::LinkedSortedSet, 14u};
                        return true;
                    }
                }
            }
        }
    }

    // Case 3: SortedSet<T> or SortedSet<T>.Enumerator direct call/newobj.
    uint8_t elem = 0;
    bool is_enum = false;
    if (!parse_sorted_set_owner(source, ts_tok, elem, is_enum)) return false;

    const auto desc = describe_method_sig(source, build_enclosing_map(source.tables), sig_blob);
    const Type t_set = elem == 8u ? Type{Kind::IntSortedSet} : Type{Kind::SortedSet, 14u};
    const Type t_item = elem == 8u ? Type{Kind::I32} : Type{Kind::String};
    const Type t_item_ref = elem == 8u ? Type{Kind::ByRef} : Type{Kind::ReferenceAddress};
    const Type t_arr = elem == 8u ? Type{Kind::Array} : Type{Kind::StringArray};
    const Type t_ienum = elem == 8u ? Type{Kind::IntEnumerable} : Type{Kind::IoRecord, network_option::header_values};
    const Type t_cmp = elem == 8u ? Type{Kind::IntComparer} : Type{Kind::SortedSet, 0x100u | 14u};
    const Type t_enum_val = elem == 8u ? Type{Kind::IntListEnumerator, 4u} : Type{Kind::SortedSetEnumerator, 14u};
    const Type t_enum_addr = elem == 8u ? Type{Kind::IntListEnumeratorAddress, 4u}
                                        : Type{Kind::SortedSetEnumeratorAddress, 14u};

    auto make = [&](B entry, Type ret, std::initializer_list<Type> params, Type owner,
                    bool is_ctor = false, bool legacy_ok = false) -> bool {
        site = {};
        site.element = elem;
        site.entry = entry;
        site.construct = is_ctor;
        site.call_token = token;
        site.call = {{ret, params, true}, owner, token, Builtin::LinkedSortedSet, elem};
        legacy_fallback_allowed = (elem == 8u) && legacy_ok;
        return true;
    };

    if (is_enum) {
        if (name == "MoveNext" && desc.text == "inst()->bool")
            return make(B::EnumMoveNext, {Kind::I32}, {}, t_enum_addr, false, true);
        if (name == "get_Current" && desc.text == "inst()->!0")
            return make(B::EnumGetCurrent, t_item, {}, t_enum_addr, false, true);
        if (name == "Dispose" && desc.text == "inst()->void")
            return make(B::EnumDispose, {}, {}, t_enum_addr, false, true);
        return false;
    }

    const std::string S_IENUM = "System.Collections.Generic.IEnumerable`1<!0>";
    const std::string S_ICMP = "System.Collections.Generic.IComparer`1<!0>";
    const std::string S_SET = "System.Collections.Generic.SortedSet`1<!0>";
    const std::string S_ENUM = "System.Collections.Generic.SortedSet`1+Enumerator<!0>";

    if (name == ".ctor") {
        if (desc.text == "inst()->void") return make(B::SetCtorDefault, {}, {}, t_set, true, true);
        if (desc.text == "inst(" + S_ICMP + ")->void")
            return make(B::SetCtorComparer, {}, {t_cmp}, t_set, true, true);
        if (desc.text == "inst(" + S_IENUM + ")->void")
            return make(B::SetCtorEnumerable, {}, {t_ienum}, t_set, true, true);
        if (desc.text == "inst(" + S_IENUM + "," + S_ICMP + ")->void")
            return make(B::SetCtorEnumerableComparer, {}, {t_ienum, t_cmp}, t_set, true, true);
        return false;
    }
    if (name == "get_Count" && desc.text == "inst()->i4") return make(B::SetGetCount, {Kind::I32}, {}, t_set, false, true);
    if (name == "get_Comparer" && desc.text == "inst()->" + S_ICMP)
        return make(B::SetGetComparer, t_cmp, {}, t_set, false, true);
    if (name == "get_Min" && desc.text == "inst()->!0") return make(B::SetGetMin, t_item, {}, t_set, false, true);
    if (name == "get_Max" && desc.text == "inst()->!0") return make(B::SetGetMax, t_item, {}, t_set, false, true);
    if (name == "Add" && desc.text == "inst(!0)->bool") return make(B::SetAdd, {Kind::I32}, {t_item}, t_set, false, true);
    if (name == "Remove" && desc.text == "inst(!0)->bool")
        return make(B::SetRemove, {Kind::I32}, {t_item}, t_set, false, true);
    if (name == "Contains" && desc.text == "inst(!0)->bool")
        return make(B::SetContains, {Kind::I32}, {t_item}, t_set, false, true);
    if (name == "TryGetValue" && desc.text == "inst(!0,ref !0)->bool")
        return make(B::SetTryGetValue, {Kind::I32}, {t_item, t_item_ref}, t_set, false, true);
    if (name == "Clear" && desc.text == "inst()->void") return make(B::SetClear, {}, {}, t_set, false, true);
    if (name == "CopyTo") {
        if (desc.text == "inst(!0[])->void") return make(B::SetCopyTo1, {}, {t_arr}, t_set, false, true);
        if (desc.text == "inst(!0[],i4)->void") return make(B::SetCopyTo2, {}, {t_arr, {Kind::I32}}, t_set, false, true);
        if (desc.text == "inst(!0[],i4,i4)->void")
            return make(B::SetCopyTo3, {}, {t_arr, {Kind::I32}, {Kind::I32}}, t_set, false, true);
        return false;
    }
    if (name == "GetEnumerator" && desc.text == "inst()->" + S_ENUM)
        return make(B::SetGetEnumerator, t_enum_val, {}, t_set, false, true);
    if (name == "GetViewBetween" && desc.text == "inst(!0,!0)->" + S_SET)
        return make(B::SetGetViewBetween, t_set, {t_item, t_item}, t_set, false, false);
    if (name == "Reverse" && desc.text == "inst()->" + S_IENUM) {
        // Use the existing IEnumerable<int>.GetEnumerator projection in int_map.h.
        const auto sequence = elem == 8u ? Type{Kind::IntMap, map_generic_sequence} : t_ienum;
        return make(B::SetReverse, sequence, {}, t_set, false, false);
    }
    if (name == "UnionWith" && desc.text == "inst(" + S_IENUM + ")->void")
        return make(B::SetUnionWith, {}, {t_ienum}, t_set, false, true);
    if (name == "IntersectWith" && desc.text == "inst(" + S_IENUM + ")->void")
        return make(B::SetIntersectWith, {}, {t_ienum}, t_set, false, true);
    if (name == "ExceptWith" && desc.text == "inst(" + S_IENUM + ")->void")
        return make(B::SetExceptWith, {}, {t_ienum}, t_set, false, true);
    if (name == "SymmetricExceptWith" && desc.text == "inst(" + S_IENUM + ")->void")
        return make(B::SetSymmetricExceptWith, {}, {t_ienum}, t_set, false, true);
    if (name == "IsSubsetOf" && desc.text == "inst(" + S_IENUM + ")->bool")
        return make(B::SetIsSubsetOf, {Kind::I32}, {t_ienum}, t_set, false, true);
    if (name == "IsSupersetOf" && desc.text == "inst(" + S_IENUM + ")->bool")
        return make(B::SetIsSupersetOf, {Kind::I32}, {t_ienum}, t_set, false, true);
    if (name == "IsProperSubsetOf" && desc.text == "inst(" + S_IENUM + ")->bool")
        return make(B::SetIsProperSubsetOf, {Kind::I32}, {t_ienum}, t_set, false, true);
    if (name == "IsProperSupersetOf" && desc.text == "inst(" + S_IENUM + ")->bool")
        return make(B::SetIsProperSupersetOf, {Kind::I32}, {t_ienum}, t_set, false, true);
    if (name == "Overlaps" && desc.text == "inst(" + S_IENUM + ")->bool")
        return make(B::SetOverlaps, {Kind::I32}, {t_ienum}, t_set, false, true);
    if (name == "SetEquals" && desc.text == "inst(" + S_IENUM + ")->bool")
        return make(B::SetSetEquals, {Kind::I32}, {t_ienum}, t_set, false, true);
    return false;
}

}  // namespace sorted_set_bind
}  // namespace typed
