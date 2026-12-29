// Included by managed_calls.cpp for System.Collections.Generic.PriorityQueue<TElement, TPriority>.
namespace {
namespace pq_binding {

using PQ = typed::LinkedPriorityQueue;
using Img = PQ::Img;
using FieldId = PQ::FieldId;
using ServiceId = PQ::ServiceId;

struct PqResolvedSig {
    bool is_instance = false;
    bool has_return = false;
    uint32_t param_count = 0; // explicit params (excluding this)
};

static uint32_t pq_read_compressed_u(const uint8_t* p, const uint8_t* end, const uint8_t*& next) {
    if (p >= end) throw ParseError{3, 0, "truncated PriorityQueue signature"};
    const uint8_t b0 = p[0];
    if ((b0 & 0x80u) == 0) {
        next = p + 1;
        return b0;
    }
    if ((b0 & 0xc0u) == 0x80u) {
        if (p + 2 > end) throw ParseError{3, 0, "truncated PriorityQueue signature"};
        next = p + 2;
        return ((static_cast<uint32_t>(b0 & 0x3fu) << 8) | p[1]);
    }
    if ((b0 & 0xe0u) == 0xc0u) {
        if (p + 4 > end) throw ParseError{3, 0, "truncated PriorityQueue signature"};
        next = p + 4;
        return (static_cast<uint32_t>(b0 & 0x1fu) << 24) |
               (static_cast<uint32_t>(p[1]) << 16) |
               (static_cast<uint32_t>(p[2]) << 8) | p[3];
    }
    throw ParseError{3, 0, "invalid compressed integer in PriorityQueue signature"};
}

static PqResolvedSig pq_parse_method_sig_header(const metadata::Image& img, metadata::FileRange blob) {
    const auto* p = img.bytes.data() + blob.offset;
    const auto* end = p + blob.size;
    if (p >= end) throw ParseError{3, 0, "empty PriorityQueue method signature"};
    const uint8_t cc = *p++;
    if (cc & 0x10u) (void)pq_read_compressed_u(p, end, p); // generic arity
    const uint32_t params = pq_read_compressed_u(p, end, p);
    // Skip any custom modifiers on return type
    while (p < end && (*p == 0x1fu || *p == 0x20u)) {
        ++p;
        (void)pq_read_compressed_u(p, end, p);
    }
    if (p >= end) throw ParseError{3, 0, "missing PriorityQueue return type"};
    const bool has_ret = (*p != 0x01u);
    return PqResolvedSig{(cc & 0x20u) != 0, has_ret, params};
}

static uint32_t pq_find_typedef(const metadata::Tables& t, std::string_view ns, std::string_view name,
                                uint32_t enclosing_td = 0) {
    const uint32_t td_count = t.count(2);
    if (!enclosing_td) {
        for (uint32_t r = 1; r <= td_count; ++r) {
            const uint32_t flags = t.get(2, r, 0);
            if ((flags & 0x7u) >= 2u) continue; // nested
            if (t.string(t.get(2, r, 2)) == ns && t.string(t.get(2, r, 1)) == name)
                return 0x02000000u | r;
        }
        return 0;
    }
    const uint32_t nc_count = t.count(41);
    const uint32_t enc_rid = enclosing_td & 0xffffffu;
    for (uint32_t r = 1; r <= nc_count; ++r) {
        if (t.get(41, r, 1) != enc_rid) continue;
        const uint32_t nested_rid = t.get(41, r, 0);
        if (nested_rid && nested_rid <= td_count &&
            t.string(t.get(2, nested_rid, 1)) == name)
            return 0x02000000u | nested_rid;
    }
    return 0;
}

static std::string pq_typedef_full_name(const metadata::Tables& t, uint32_t td_token) {
    const uint32_t rid = td_token & 0xffffffu;
    if ((td_token >> 24) != 2 || !rid || rid > t.count(2)) return {};
    const uint32_t flags = t.get(2, rid, 0);
    const auto name = t.string(t.get(2, rid, 1));
    const auto ns = t.string(t.get(2, rid, 2));
    if ((flags & 0x7u) >= 2u) {
        const uint32_t nc_count = t.count(41);
        for (uint32_t r = 1; r <= nc_count; ++r) {
            if (t.get(41, r, 0) == rid) {
                const auto enc = pq_typedef_full_name(t, 0x02000000u | t.get(41, r, 1));
                return enc.empty() ? std::string(name) : (enc + "+" + std::string(name));
            }
        }
    }
    return ns.empty() ? std::string(name) : (std::string(ns) + "." + std::string(name));
}

static std::string pq_typeref_full_name(const metadata::Tables& t, uint32_t tr_token) {
    const uint32_t rid = tr_token & 0xffffffu;
    if ((tr_token >> 24) != 1 || !rid || rid > t.count(1)) return {};
    const uint32_t scope = t.get(1, rid, 0);
    const auto name = t.string(t.get(1, rid, 1));
    const auto ns = t.string(t.get(1, rid, 2));
    if ((scope & 3u) == 3u) {
        const auto enc = pq_typeref_full_name(t, 0x01000000u | (scope >> 2));
        return enc.empty() ? std::string(name) : (enc + "+" + std::string(name));
    }
    return ns.empty() ? std::string(name) : (std::string(ns) + "." + std::string(name));
}

static std::string pq_typespec_head_name(const metadata::Image& img, const metadata::Tables& t, uint32_t ts_token) {
    const uint32_t rid = ts_token & 0xffffffu;
    if ((ts_token >> 24) != 27 || !rid || rid > t.count(27)) return {};
    const auto blob = t.blob(t.get(27, rid, 0));
    const auto* p = img.bytes.data() + blob.offset;
    const auto* end = p + blob.size;
    if (p >= end) return {};
    if (*p == 0x15u) {
        ++p;
        if (p >= end || (*p != 0x11u && *p != 0x12u)) return {};
        ++p;
        const uint32_t coded = pq_read_compressed_u(p, end, p);
        const uint32_t tag = coded & 3u;
        const uint32_t row = coded >> 2;
        if (tag == 0) return pq_typedef_full_name(t, 0x02000000u | row);
        if (tag == 1) return pq_typeref_full_name(t, 0x01000000u | row);
        return {};
    }
    if (*p == 0x11u || *p == 0x12u) {
        ++p;
        const uint32_t coded = pq_read_compressed_u(p, end, p);
        const uint32_t tag = coded & 3u;
        const uint32_t row = coded >> 2;
        if (tag == 0) return pq_typedef_full_name(t, 0x02000000u | row);
        if (tag == 1) return pq_typeref_full_name(t, 0x01000000u | row);
    }
    return {};
}

static uint32_t pq_find_method_in_td(const metadata::Image& img, const metadata::Tables& t,
                                     uint32_t td_token, std::string_view name,
                                     bool want_instance, uint32_t want_params,
                                     std::vector<uint8_t> exact_sig = {}) {
    const uint32_t rid = td_token & 0xffffffu;
    const uint32_t td_count = t.count(2);
    const uint32_t md_count = t.count(6);
    if (!rid || rid > td_count) return 0;
    const uint32_t first = t.get(2, rid, 5);
    const uint32_t next = rid < td_count ? t.get(2, rid + 1, 5) : (md_count + 1);
    for (uint32_t m = first; m < next && m <= md_count; ++m) {
        if (t.string(t.get(6, m, 3)) != name) continue;
        const auto blob = t.blob(t.get(6, m, 4));
        if (!exact_sig.empty()) {
            if (blob.size != exact_sig.size()) continue;
            if (!std::equal(exact_sig.begin(), exact_sig.end(), img.bytes.data() + blob.offset)) continue;
            return 0x06000000u | m;
        }
        const auto hdr = pq_parse_method_sig_header(img, blob);
        if (hdr.is_instance == want_instance && hdr.param_count == want_params)
            return 0x06000000u | m;
    }
    return 0;
}

static std::vector<PQ::EhClause> pq_parse_eh(const typed::Module& mod, const metadata::Method& m,
                                             const std::vector<typed::Instruction>& code) {
    std::vector<PQ::EhClause> out;
    if (!m.has_sections) return out;
    const auto& bytes = mod.image.bytes;
    const size_t body_end = m.il_offset + m.il_size;
    size_t pos = (body_end + 3u) & ~size_t{3};
    const auto map_il = [&](uint32_t il_off, bool allow_end) -> uint32_t {
        if (allow_end && il_off == m.il_size) return static_cast<uint32_t>(code.size());
        for (size_t i = 0; i < code.size(); ++i) {
            if (code[i].il == il_off) return static_cast<uint32_t>(i);
        }
        throw ParseError{3, m.il_offset, "invalid PriorityQueue EH boundary"};
    };
    const auto read_u16 = [&](size_t off) -> uint16_t {
        if (off + 2 > bytes.size()) throw ParseError{3, off, "truncated PriorityQueue EH"};
        return static_cast<uint16_t>(bytes[off] | (bytes[off + 1] << 8));
    };
    const auto read_u32 = [&](size_t off) -> uint32_t {
        if (off + 4 > bytes.size()) throw ParseError{3, off, "truncated PriorityQueue EH"};
        return static_cast<uint32_t>(bytes[off]) |
               (static_cast<uint32_t>(bytes[off + 1]) << 8) |
               (static_cast<uint32_t>(bytes[off + 2]) << 16) |
               (static_cast<uint32_t>(bytes[off + 3]) << 24);
    };
    for (int iter = 0; iter < 16; ++iter) {
        if (pos + 4 > bytes.size()) throw ParseError{3, pos, "truncated PriorityQueue EH header"};
        const uint8_t kind = bytes[pos];
        const bool fat = (kind & 0x40u) != 0;
        const bool more = (kind & 0x80u) != 0;
        if ((kind & 0x3fu) != 0x01u) throw ParseError{3, pos, "unsupported PriorityQueue EH section"};
        uint32_t data_size = fat
            ? (static_cast<uint32_t>(bytes[pos + 1]) |
               (static_cast<uint32_t>(bytes[pos + 2]) << 8) |
               (static_cast<uint32_t>(bytes[pos + 3]) << 16))
            : static_cast<uint32_t>(bytes[pos + 1]);
        if (data_size < 4 || pos + data_size > bytes.size())
            throw ParseError{3, pos, "invalid PriorityQueue EH section size"};
        const uint32_t clause_size = fat ? 24u : 12u;
        if ((data_size - 4u) % clause_size != 0)
            throw ParseError{3, pos, "misaligned PriorityQueue EH clauses"};
        const uint32_t count = (data_size - 4u) / clause_size;
        size_t cur = pos + 4u;
        for (uint32_t i = 0; i < count; ++i, cur += clause_size) {
            uint32_t flags, try_off, try_len, h_off, h_len, tok;
            if (fat) {
                flags = read_u32(cur);
                try_off = read_u32(cur + 4);
                try_len = read_u32(cur + 8);
                h_off = read_u32(cur + 12);
                h_len = read_u32(cur + 16);
                tok = read_u32(cur + 20);
            } else {
                flags = read_u16(cur);
                try_off = read_u16(cur + 2);
                try_len = bytes[cur + 4];
                h_off = read_u16(cur + 5);
                h_len = bytes[cur + 7];
                tok = read_u32(cur + 8);
            }
            if (flags != 0 && flags != 2) throw ParseError{3, cur, "unsupported PriorityQueue EH clause kind"};
            PQ::EhClause clause;
            clause.kind = flags;
            clause.try_begin = map_il(try_off, false);
            clause.try_end = map_il(try_off + try_len, true);
            clause.handler_begin = map_il(h_off, false);
            clause.handler_end = map_il(h_off + h_len, true);
            if (clause.try_begin >= clause.try_end || clause.handler_begin >= clause.handler_end)
                throw ParseError{3, cur, "invalid PriorityQueue EH range"};
            if (flags == 0) {
                if ((tok >> 24) == 1) clause.catch_type = pq_typeref_full_name(mod.tables, tok);
                else if ((tok >> 24) == 2) clause.catch_type = pq_typedef_full_name(mod.tables, tok);
                else throw ParseError{3, cur, "invalid PriorityQueue catch token"};
                if (clause.catch_type.empty()) throw ParseError{3, cur, "empty PriorityQueue catch type"};
            }
            out.push_back(std::move(clause));
        }
        if (!more) break;
        pos = (pos + data_size + 3u) & ~size_t{3};
    }
    return out;
}

static bool pq_stack_delta(const PQ::Body& body, uint32_t pc, int32_t& pops, int32_t& pushes,
                           bool& terminates, bool& has_branch, uint32_t& branch_target,
                           bool& fallthrough) {
    const auto& ins = body.code[pc];
    pops = 0; pushes = 0;
    terminates = false; has_branch = false; branch_target = 0; fallthrough = true;
    switch (ins.op) {
    case 0x00: // nop
        return true;
    case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0xfe09: // ldarg*
    case 0x0f: case 0xfe0a: // ldarga*
        if (ins.operand >= body.total_args) return false;
        pushes = 1; return true;
    case 0x10: case 0xfe0b: // starg*
        if (ins.operand >= body.total_args) return false;
        pops = 1; return true;
    case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0xfe0c: // ldloc*
    case 0x12: case 0xfe0d: // ldloca*
        if (ins.operand >= body.local_count) return false;
        pushes = 1; return true;
    case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: case 0xfe0e: // stloc*
        if (ins.operand >= body.local_count) return false;
        pops = 1; return true;
    case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
    case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
    case 0x1f: case 0x20: case 0x21: case 0x22: case 0x23: // ldc*, ldnull
    case 0x72: // ldstr
    case 0xd0: // ldtoken
    case 0x7e: // ldsfld
        pushes = 1; return true;
    case 0x25: // dup
        pops = 1; pushes = 2; return true;
    case 0x26: // pop
    case 0x80: // stsfld
    case 0xfe15: // initobj
        pops = 1; return true;
    case 0x2a: // ret
        pops = body.has_return ? 1 : 0;
        terminates = true; fallthrough = false; return true;
    case 0x7a: // throw
        pops = 1; terminates = true; fallthrough = false; return true;
    case 0xfe1a: // rethrow
    case 0xdc: // endfinally
        terminates = true; fallthrough = false; return true;
    case 0x2b: case 0x38: // br.s, br
        has_branch = true; branch_target = ins.target; fallthrough = false; return true;
    case 0xdd: case 0xde: // leave, leave.s
        has_branch = true; branch_target = ins.target; fallthrough = false; return true;
    case 0x2c: case 0x2d: case 0x39: case 0x3a: // brfalse*, brtrue*
        pops = 1; has_branch = true; branch_target = ins.target; return true;
    case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32:
    case 0x33: case 0x34: case 0x35: case 0x36: case 0x37:
    case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f:
    case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: // binary conditional branches
        pops = 2; has_branch = true; branch_target = ins.target; return true;
    case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e:
    case 0x5f: case 0x60: case 0x61: case 0x62: case 0x63: case 0x64:
    case 0xd6: case 0xd7: // add.ovf, add.ovf.un
    case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: // ceq, cgt*, clt*
    case 0x8f: case 0xa3: // ldelema, ldelem
        pops = 2; pushes = 1; return true;
    case 0x67: case 0x68: case 0x69: case 0x6a: case 0x6b: case 0x6c: case 0x6d: case 0x6e:
    case 0xd1: case 0xd2: case 0xd3: case 0xd4: case 0xe0: // conv.*
    case 0x7b: case 0x7c: // ldfld, ldflda
    case 0x8c: case 0x75: case 0x79: case 0xa5: // box, isinst, unbox, unbox.any
    case 0x8d: case 0x8e: // newarr, ldlen
    case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x4d:
    case 0x4e: case 0x4f: case 0x50: // ldind.*
    case 0x71: // ldobj
        pops = 1; pushes = 1; return true;
    case 0x7d: // stfld
    case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57: // stind.*
    case 0x81: // stobj
        pops = 2; return true;
    case 0xa4: // stelem
        pops = 3; return true;
    case 0x28: case 0x6f: case 0x73: { // call, callvirt, newobj
        const auto it = body.calls.find(pc);
        if (it == body.calls.end()) return false;
        const auto& target = it->second;
        pops = static_cast<int32_t>(target.arg_count);
        pushes = (ins.op == 0x73 || target.has_return) ? 1 : 0;
        return true;
    }
    default:
        return false;
    }
}

static void pq_verify_stack(const PQ::Body& body) {
    const size_t n = body.code.size();
    if (!n) throw ParseError{3, 0, "empty PriorityQueue method body"};
    const int32_t max_stack = static_cast<int32_t>(std::min<uint32_t>(body.method->max_stack, 64u));
    std::vector<int32_t> height(n, -1);
    std::vector<uint32_t> work;
    const auto visit = [&](uint32_t pc, int32_t h) {
        if (pc >= n || h < 0 || h > max_stack)
            throw ParseError{3, body.method->il_offset, "invalid PriorityQueue stack height"};
        if (height[pc] == -1) {
            height[pc] = h;
            work.push_back(pc);
        } else if (height[pc] != h) {
            throw ParseError{3, body.method->il_offset, "inconsistent PriorityQueue stack merge"};
        }
    };
    visit(0, 0);
    for (const auto& eh : body.handlers) {
        visit(eh.handler_begin, eh.kind == 0 ? 1 : 0);
    }
    while (!work.empty()) {
        const uint32_t pc = work.back();
        work.pop_back();
        int32_t pops = 0, pushes = 0;
        bool term = false, has_br = false, fall = false;
        uint32_t target = 0;
        if (!pq_stack_delta(body, pc, pops, pushes, term, has_br, target, fall))
            throw ParseError{3, body.method->il_offset, "unsupported PriorityQueue IL opcode"};
        const int32_t h = height[pc];
        if (h < pops) throw ParseError{3, body.method->il_offset, "PriorityQueue stack underflow"};
        const int32_t next_h = h - pops + pushes;
        if (next_h > max_stack) throw ParseError{3, body.method->il_offset, "PriorityQueue stack overflow"};
        const auto op = body.code[pc].op;
        if (op == 0x2a && next_h != 0) throw ParseError{3, body.method->il_offset, "PriorityQueue non-empty stack at ret"};
        if (has_br) {
            const int32_t br_h = (op == 0xdd || op == 0xde) ? 0 : next_h;
            visit(target, br_h);
        }
        if (fall) {
            if (pc + 1 >= n) throw ParseError{3, body.method->il_offset, "PriorityQueue fallthrough past end"};
            visit(pc + 1, next_h);
        }
    }
}

struct PqBinder {
    const typed::Module& col_mod;
    const typed::Module& core_mod;
    const typed::Module& rt_mod;
    PQ& graph;
    std::vector<std::pair<Img, uint32_t>> queue;

    const typed::Module& mod_of(Img img) const { return img == Img::Collections ? col_mod : core_mod; }

    void enqueue(Img img, uint32_t method_token) {
        if ((method_token >> 24) != 6) throw ParseError{3, 0, "invalid PriorityQueue MethodDef"};
        const auto key = PQ::body_key(img, method_token);
        if (graph.bodies.count(key)) return;
        graph.bodies.emplace(key, PQ::Body{});
        queue.emplace_back(img, method_token);
    }

    static FieldId classify_field(std::string_view owner, std::string_view name) {
        if (owner == "System.Collections.Generic.PriorityQueue`2") {
            if (name == "_nodes") return FieldId::PqNodes;
            if (name == "_comparer") return FieldId::PqComparer;
            if (name == "_size") return FieldId::PqSize;
            if (name == "_version") return FieldId::PqVersion;
            if (name == "<UnorderedItems>k__BackingField") return FieldId::PqUnorderedItems;
        }
        if (owner == "System.Collections.Generic.PriorityQueue`2+UnorderedItemsCollection" && name == "_queue")
            return FieldId::UnorderedQueue;
        if (owner == "System.SR") {
            if (name == "s_usingResourceKeys") return FieldId::SrUsingResourceKeys;
            if (name == "s_resourceManager") return FieldId::SrResourceManager;
        }
        if (owner == "System.ValueTuple`2") {
            if (name == "Item1") return FieldId::TupleItem1;
            if (name == "Item2") return FieldId::TupleItem2;
        }
        if (owner == "System.Array+EmptyArray`1" && name == "Value") return FieldId::CoreEmptyArrayValue;
        if (owner == "System.Collections.Generic.Comparer`1" && name == "<Default>k__BackingField")
            return FieldId::CoreComparerDefault;
        if (owner == "System.Collections.Generic.ComparisonComparer`1" && name == "_comparison")
            return FieldId::CoreComparisonDelegate;
        if (owner == "System.Runtime.CompilerServices.RawArrayData") {
            if (name == "Data") return FieldId::CoreRawArrayData;
            if (name == "Length") return FieldId::CoreRawArrayLength;
        }
        if (owner == "System.Runtime.CompilerServices.MethodTable") {
            if (name == "ComponentSize") return FieldId::CoreMtComponentSize;
            if (name == "BaseSize") return FieldId::CoreMtBaseSize;
            if (name == "Flags") return FieldId::CoreMtFlags;
        }
        if (owner == "System.Runtime.CompilerServices.TypeHandle" && name == "m_asTAddr")
            return FieldId::CoreTypeHandleAddr;
        return FieldId::None;
    }

    FieldId resolve_field(Img img, uint32_t token) const {
        const auto& mod = mod_of(img);
        const auto& t = mod.tables;
        const uint32_t tbl = token >> 24;
        const uint32_t rid = token & 0xffffffu;
        std::string owner;
        std::string_view fname;
        if (tbl == 4) {
            if (!rid || rid > t.count(4)) throw ParseError{3, 0, "invalid PriorityQueue FieldDef"};
            const auto own_it = mod.owners.find(token);
            if (own_it == mod.owners.end()) throw ParseError{3, 0, "orphan PriorityQueue FieldDef"};
            owner = pq_typedef_full_name(t, own_it->second);
            fname = t.string(t.get(4, rid, 1));
        } else if (tbl == 10) {
            if (!rid || rid > t.count(10)) throw ParseError{3, 0, "invalid PriorityQueue MemberRef field"};
            const uint32_t parent = t.get(10, rid, 0);
            const uint32_t ptag = parent & 7u;
            const uint32_t prow = parent >> 3;
            if (ptag == 4) owner = pq_typespec_head_name(mod.image, t, 0x1b000000u | prow);
            else if (ptag == 1) owner = pq_typeref_full_name(t, 0x01000000u | prow);
            else if (ptag == 0) owner = pq_typedef_full_name(t, 0x02000000u | prow);
            fname = t.string(t.get(10, rid, 1));
        } else {
            throw ParseError{3, 0, "invalid PriorityQueue field token"};
        }
        auto fid = classify_field(owner, fname);
        if (fid == FieldId::SrUsingResourceKeys && img == Img::Core) fid = FieldId::CoreSrUsingResourceKeys;
        if (fid == FieldId::None) throw ParseError{3, 0, "unsupported PriorityQueue field"};
        return fid;
    }

    uint8_t resolve_token_tag(Img img, uint32_t token) const {
        const auto& mod = mod_of(img);
        const auto& t = mod.tables;
        const uint32_t tbl = token >> 24;
        const uint32_t rid = token & 0xffffffu;
        if (tbl == 2) {
            const auto name = pq_typedef_full_name(t, token);
            if (name == "FxResources.System.Collections.SR") return 4;
            if (name == "System.ValueType") return 6;
            if (name == "System.Int32") return 7;
            return 0;
        }
        if (tbl == 1) {
            const auto name = pq_typeref_full_name(t, token);
            if (name == "System.Int32") return 7;
            return 0;
        }
        if (tbl == 27 && rid && rid <= t.count(27)) {
            const auto blob = t.blob(t.get(27, rid, 0));
            const auto* p = mod.image.bytes.data() + blob.offset;
            if (blob.size == 2 && p[0] == 0x13u && p[1] == 0) return 1; // !0 (TElement)
            if (blob.size == 2 && p[0] == 0x13u && p[1] == 1) return 2; // !1 (TPriority)
            if (blob.size == 2 && p[0] == 0x1eu && p[1] == 0) return 8; // !!0 (method var)
            const auto head = pq_typespec_head_name(mod.image, t, token);
            if (head == "System.ValueTuple`2") return 3;
            return 9; // inline array / other checked typespec
        }
        return 0;
    }

    uint32_t find_core_method(std::string_view ns, std::string_view type_name, std::string_view mname,
                              bool is_instance, uint32_t params,
                              std::vector<uint8_t> exact_sig = {}) const {
        const uint32_t td = pq_find_typedef(core_mod.tables, ns, type_name);
        if (!td) throw ParseError{5, 0, "missing CoreLib type for PriorityQueue"};
        const uint32_t md = pq_find_method_in_td(core_mod.image, core_mod.tables, td, mname,
                                                 is_instance, params, std::move(exact_sig));
        if (!md) throw ParseError{5, 0, "missing CoreLib method for PriorityQueue"};
        return md;
    }

    PQ::CallTarget resolve_call(Img img, const typed::Instruction& ins) {
        const auto& mod = mod_of(img);
        const auto& t = mod.tables;
        uint32_t tok = ins.operand;
        if ((tok >> 24) == 43) { // MethodSpec -> unwrap underlying MethodDef or MemberRef
            const uint32_t rid = tok & 0xffffffu;
            if (!rid || rid > t.count(43)) throw ParseError{3, 0, "invalid PriorityQueue MethodSpec"};
            const uint32_t coded = t.get(43, rid, 0);
            tok = ((coded & 1u) ? 0x0a000000u : 0x06000000u) | (coded >> 1);
        }
        const uint32_t tbl = tok >> 24;
        const uint32_t rid = tok & 0xffffffu;
        std::string owner;
        std::string_view mname;
        metadata::FileRange sig_blob{};
        uint32_t local_md = 0;
        if (tbl == 6) {
            if (!rid || rid > t.count(6)) throw ParseError{3, 0, "invalid PriorityQueue MethodDef call"};
            local_md = tok;
            owner = pq_typedef_full_name(t, mod.owners.at(tok));
            mname = t.string(t.get(6, rid, 3));
            sig_blob = t.blob(t.get(6, rid, 4));
        } else if (tbl == 10) {
            if (!rid || rid > t.count(10)) throw ParseError{3, 0, "invalid PriorityQueue MemberRef call"};
            const uint32_t parent = t.get(10, rid, 0);
            const uint32_t ptag = parent & 7u;
            const uint32_t prow = parent >> 3;
            if (ptag == 4) owner = pq_typespec_head_name(mod.image, t, 0x1b000000u | prow);
            else if (ptag == 1) owner = pq_typeref_full_name(t, 0x01000000u | prow);
            else if (ptag == 0) owner = pq_typedef_full_name(t, 0x02000000u | prow);
            mname = t.string(t.get(10, rid, 1));
            sig_blob = t.blob(t.get(10, rid, 2));
        } else {
            throw ParseError{3, 0, "invalid PriorityQueue call operand"};
        }

        const auto hdr = pq_parse_method_sig_header(mod.image, sig_blob);
        PQ::CallTarget ct;
        ct.is_instance = hdr.is_instance;
        ct.has_return = hdr.has_return;
        ct.arg_count = static_cast<uint8_t>(hdr.param_count + ((hdr.is_instance && ins.op != 0x73) ? 1u : 0u));

        // 1. Internal System.Collections.dll calls
        if (img == Img::Collections) {
            if (owner == "System.Collections.Generic.PriorityQueue`2" ||
                owner == "System.Collections.Generic.PriorityQueue`2+UnorderedItemsCollection" ||
                owner == "System.SR") {
                uint32_t md = local_md;
                if (!md) {
                    const uint32_t td = owner == "System.Collections.Generic.PriorityQueue`2"
                        ? graph.pq_typedef
                        : owner == "System.Collections.Generic.PriorityQueue`2+UnorderedItemsCollection"
                              ? graph.unordered_typedef
                              : pq_find_typedef(col_mod.tables, "System", "SR");
                    std::vector<uint8_t> exact_sig(col_mod.image.bytes.data() + sig_blob.offset,
                                                   col_mod.image.bytes.data() + sig_blob.offset + sig_blob.size);
                    md = pq_find_method_in_td(col_mod.image, col_mod.tables, td, mname, hdr.is_instance, hdr.param_count, exact_sig);
                    if (!md)
                        md = pq_find_method_in_td(col_mod.image, col_mod.tables, td, mname, hdr.is_instance, hdr.param_count);
                }
                if (!md) throw ParseError{3, 0, "unresolved System.Collections PriorityQueue method"};
                ct.target_img = Img::Collections;
                ct.target_token = md;
                enqueue(Img::Collections, md);
                return ct;
            }
        }

        // 2. Virtual/constrained dispatch sites
        if (owner == "System.Collections.Generic.Comparer`1" && mname == "Compare" && hdr.param_count == 2) {
            ct.target_img = Img::Core;
            ct.target_token = graph.core_generic_comparer_compare;
            ct.is_default_comparer = true;
            return ct;
        }
        if (owner == "System.Collections.Generic.IComparer`1" && mname == "Compare" && hdr.param_count == 2) {
            ct.target_img = Img::Core;
            ct.target_token = graph.core_icomparer_compare;
            ct.is_virtual_comparer = true;
            return ct;
        }
        if (owner == "System.IComparable`1" && mname == "CompareTo" && hdr.param_count == 1 && ins.constraint) {
            ct.target_img = Img::Core;
            ct.is_constrained_compare_to = true;
            return ct;
        }
        if (owner == "System.Numerics.INumberBase`1" && mname == "IsNegative" && hdr.param_count == 1 && ins.constraint) {
            ct.target_img = Img::Core;
            ct.target_token = graph.core_int32_is_negative;
            ct.is_constrained_is_negative = true;
            return ct;
        }
        if (owner == "System.Type" && mname == "IsValueTypeImpl" && hdr.param_count == 0) {
            ct.target_img = Img::Core;
            ct.target_token = graph.core_runtime_type_is_value_type_impl;
            ct.is_type_is_value_type_impl = true;
            return ct;
        }

        // 3. CoreLib IL methods executed as real CoreLib frames
        auto bind_core_il = [&](std::string_view ns, std::string_view tn, std::string_view mn,
                                std::vector<uint8_t> exact_sig = {}) -> PQ::CallTarget {
            const uint32_t md = (img == Img::Core && local_md)
                ? local_md
                : find_core_method(ns, tn, mn, hdr.is_instance, hdr.param_count, std::move(exact_sig));
            ct.target_img = Img::Core;
            ct.target_token = md;
            enqueue(Img::Core, md);
            return ct;
        };

        if (owner == "System.Object" && mname == ".ctor" && hdr.param_count == 0)
            return bind_core_il("System", "Object", ".ctor");
        if (owner == "System.Array" && mname == "Empty" && hdr.param_count == 0)
            return bind_core_il("System", "Array", "Empty");
        if (owner == "System.Array" && mname == "get_MaxLength" && hdr.param_count == 0)
            return bind_core_il("System", "Array", "get_MaxLength");
        if (owner == "System.Array" && mname == "Resize" && hdr.param_count == 2)
            return bind_core_il("System", "Array", "Resize");
        if (owner == "System.Array" && mname == "Clear" && hdr.param_count == 3)
            return bind_core_il("System", "Array", "Clear");
        if (owner == "System.Array" && mname == "get_NativeLength" && hdr.param_count == 0)
            return bind_core_il("System", "Array", "get_NativeLength");
        if (owner == "System.Math" && mname == "Max" && hdr.param_count == 2)
            return bind_core_il("System", "Math", "Max", {0x00, 0x02, 0x08, 0x08, 0x08});
        if (owner == "System.Math" && mname == "Min" && hdr.param_count == 2)
            return bind_core_il("System", "Math", "Min", {0x00, 0x02, 0x08, 0x08, 0x08});
        if (owner == "System.ValueTuple`2" && mname == ".ctor" && hdr.param_count == 2)
            return bind_core_il("System", "ValueTuple`2", ".ctor");
        if (owner == "System.ArgumentOutOfRangeException" && mname == "ThrowIfNegative" && hdr.param_count == 2)
            return bind_core_il("System", "ArgumentOutOfRangeException", "ThrowIfNegative");
        if (owner == "System.ArgumentOutOfRangeException" && mname == "ThrowNegative" && hdr.param_count == 2)
            return bind_core_il("System", "ArgumentOutOfRangeException", "ThrowNegative");
        if (owner == "System.Type" && mname == "get_IsValueType" && hdr.param_count == 0)
            return bind_core_il("System", "Type", "get_IsValueType");
        if (owner == "System.Collections.Generic.Comparer`1" && mname == "get_Default" && hdr.param_count == 0)
            return bind_core_il("System.Collections.Generic", "Comparer`1", "get_Default");
        if (owner == "System.Double" && mname == "IsNaN" && hdr.param_count == 1)
            return bind_core_il("System", "Double", "IsNaN");
        if (owner == "System.Single" && mname == "IsNaN" && hdr.param_count == 1)
            return bind_core_il("System", "Single", "IsNaN");
        if (owner == "System.Runtime.CompilerServices.MethodTable" &&
            (mname == "get_IsSzArray" || mname == "get_ContainsGCPointers" || mname == "get_IsValueType") &&
            hdr.param_count == 0)
            return bind_core_il("System.Runtime.CompilerServices", "MethodTable", mname);
        if (owner == "System.Runtime.CompilerServices.TypeHandle" &&
            (mname == "get_IsTypeDesc" || mname == "AsMethodTable") && hdr.param_count == 0)
            return bind_core_il("System.Runtime.CompilerServices", "TypeHandle", mname);
        if (img == Img::Core && owner == "System.SR" &&
            (mname == "get_ArgumentOutOfRange_Generic_MustBeNonNegative" ||
             mname == "UsingResourceKeys" ||
             (mname == "Format" && hdr.param_count == 3)))
            return bind_core_il("System", "SR", mname);

        // 4. Controlled VM/CoreLib services
        auto bind_service = [&](ServiceId sid, std::string_view ns, std::string_view tn, std::string_view mn,
                                std::vector<uint8_t> exact_sig = {}) -> PQ::CallTarget {
            ct.target_img = Img::Core;
            ct.target_token = (img == Img::Core && local_md)
                ? local_md
                : find_core_method(ns, tn, mn, hdr.is_instance, hdr.param_count, std::move(exact_sig));
            ct.service = sid;
            return ct;
        };

        if (owner == "System.AppContext" && mname == "TryGetSwitch" && hdr.param_count == 2)
            return bind_service(ServiceId::AppContextTryGetSwitch, "System", "AppContext", "TryGetSwitch");
        if (owner == "System.Resources.ResourceManager" && mname == ".ctor" && hdr.param_count == 1)
            return bind_service(ServiceId::ResourceManagerCtor, "System.Resources", "ResourceManager", ".ctor");
        if (owner == "System.Resources.ResourceManager" && mname == "GetString" && hdr.param_count == 1)
            return bind_service(ServiceId::ResourceManagerGetString, "System.Resources", "ResourceManager", "GetString");
        if (img == Img::Core && owner == "System.SR" && mname == "GetResourceString" && hdr.param_count == 1)
            return bind_service(ServiceId::CoreSrGetResourceString, "System", "SR", "GetResourceString");
        if (owner == "System.Type" && mname == "GetTypeFromHandle" && hdr.param_count == 1)
            return bind_service(ServiceId::TypeGetTypeFromHandle, "System", "Type", "GetTypeFromHandle");
        if (owner == "System.Type" && mname == "IsSubclassOf" && hdr.param_count == 1)
            return bind_service(ServiceId::TypeIsSubclassOf, "System", "Type", "IsSubclassOf");
        if (owner == "System.RuntimeType" && mname == "GetNativeTypeHandle" && hdr.param_count == 0)
            return bind_service(ServiceId::RuntimeTypeGetNativeTypeHandle, "System", "RuntimeType", "GetNativeTypeHandle");
        if (owner == "System.GC" && mname == "KeepAlive" && hdr.param_count == 1)
            return bind_service(ServiceId::GcKeepAlive, "System", "GC", "KeepAlive");
        if (owner == "System.Runtime.CompilerServices.RuntimeHelpers" &&
            mname == "IsReferenceOrContainsReferences" && hdr.param_count == 0)
            return bind_service(ServiceId::RuntimeHelpersIsRefOrContainsRefs,
                                "System.Runtime.CompilerServices", "RuntimeHelpers", "IsReferenceOrContainsReferences");
        if (owner == "System.Runtime.CompilerServices.RuntimeHelpers" &&
            mname == "GetMethodTable" && hdr.param_count == 1)
            return bind_service(ServiceId::RuntimeHelpersGetMethodTable,
                                "System.Runtime.CompilerServices", "RuntimeHelpers", "GetMethodTable");
        if (owner == "System.Runtime.InteropServices.MemoryMarshal" &&
            mname == "GetArrayDataReference" && hdr.param_count == 1)
            return bind_service(ServiceId::MemoryMarshalGetArrayDataRef,
                                "System.Runtime.InteropServices", "MemoryMarshal", "GetArrayDataReference");
        if (owner == "System.Buffer" && mname == "Memmove" && hdr.param_count == 3)
            return bind_service(ServiceId::BufferMemmove, "System", "Buffer", "Memmove");
        if (owner == "System.Runtime.CompilerServices.Unsafe" && mname == "As" && hdr.param_count == 1)
            return bind_service(ServiceId::UnsafeAs, "System.Runtime.CompilerServices", "Unsafe", "As");
        if (owner == "System.Runtime.CompilerServices.Unsafe" && mname == "Add" && hdr.param_count == 2)
            return bind_service(ServiceId::UnsafeAdd, "System.Runtime.CompilerServices", "Unsafe", "Add");
        if (owner == "System.Runtime.CompilerServices.Unsafe" && mname == "AddByteOffset" && hdr.param_count == 2)
            return bind_service(ServiceId::UnsafeAddByteOffset, "System.Runtime.CompilerServices", "Unsafe", "AddByteOffset");
        if (owner == "System.SpanHelpers" && mname == "ClearWithReferences" && hdr.param_count == 2)
            return bind_service(ServiceId::SpanHelpersClearWithRefs, "System", "SpanHelpers", "ClearWithReferences");
        if (owner == "System.SpanHelpers" && mname == "ClearWithoutReferences" && hdr.param_count == 2)
            return bind_service(ServiceId::SpanHelpersClearWithoutRefs, "System", "SpanHelpers", "ClearWithoutReferences");
        if (owner == "System.Runtime.CompilerServices.MethodTable" && mname == "get_MultiDimensionalArrayRank" && hdr.param_count == 0)
            return bind_service(ServiceId::MethodTableMultiDimRank,
                                "System.Runtime.CompilerServices", "MethodTable", "get_MultiDimensionalArrayRank");
        if (owner == "System.String" && mname == "Format" && hdr.param_count == 3)
            return bind_service(ServiceId::StringFormat2, "System", "String", "Format",
                                {0x00, 0x03, 0x0e, 0x0e, 0x1c, 0x1c});
        if (owner == "System.String" && mname == "Compare" && hdr.param_count == 3)
            return bind_service(ServiceId::StringCompare3, "System", "String", "Compare");
        if (owner == "System.String" && mname == "Join" && hdr.param_count == 2)
            return bind_service(ServiceId::StringJoinSpan, "System", "String", "Join");
        if (owner == "<PrivateImplementationDetails>" && mname == "InlineArrayElementRef")
            return bind_service(ServiceId::InlineArrayElementRef, "", "<PrivateImplementationDetails>", "InlineArrayElementRef");
        if (owner == "<PrivateImplementationDetails>" && mname == "InlineArrayAsReadOnlySpan")
            return bind_service(ServiceId::InlineArrayAsReadOnlySpan, "", "<PrivateImplementationDetails>", "InlineArrayAsReadOnlySpan");
        if (owner == "System.InvalidOperationException" && mname == ".ctor" && hdr.param_count == 1)
            return bind_service(ServiceId::InvalidOpCtorMsg, "System", "InvalidOperationException", ".ctor",
                                {0x20, 0x01, 0x01, 0x0e});
        if (owner == "System.ArgumentOutOfRangeException" && mname == ".ctor" && hdr.param_count == 3)
            return bind_service(ServiceId::ArgOutOfRangeCtorParamValMsg, "System", "ArgumentOutOfRangeException", ".ctor",
                                {0x20, 0x03, 0x01, 0x0e, 0x1c, 0x0e});
        if (owner == "System.ArgumentNullException" && mname == ".ctor" && hdr.param_count == 1)
            return bind_service(ServiceId::ArgNullCtorParam, "System", "ArgumentNullException", ".ctor",
                                {0x20, 0x01, 0x01, 0x0e});
        if (owner == "System.ArgumentException" && mname == ".ctor" && hdr.param_count == 1)
            return bind_service(ServiceId::ArgExceptionCtorMsg, "System", "ArgumentException", ".ctor",
                                {0x20, 0x01, 0x01, 0x0e});
        if (owner == "System.Comparison`1" && mname == "Invoke" && hdr.param_count == 2) {
            ct.target_img = Img::Core;
            ct.target_token = graph.core_comparison_invoke;
            ct.service = ServiceId::ComparisonInvoke;
            return ct;
        }
        if (owner == "System.ThrowHelper" && mname == "ThrowArgumentNullException" && hdr.param_count == 1)
            return bind_service(ServiceId::ThrowHelperArgNull, "System", "ThrowHelper", "ThrowArgumentNullException");
        if (owner == "System.ThrowHelper" && mname == "ThrowArgumentOutOfRangeException" && hdr.param_count == 2)
            return bind_service(ServiceId::ThrowHelperArgOutOfRange, "System", "ThrowHelper", "ThrowArgumentOutOfRangeException");
        if (owner == "System.ThrowHelper" && mname == "ThrowIndexOutOfRangeException" && hdr.param_count == 0)
            return bind_service(ServiceId::ThrowHelperIndexOutOfRange, "System", "ThrowHelper", "ThrowIndexOutOfRangeException");

        throw ParseError{3, 0, "unsupported call in PriorityQueue IL"};
    }

    void process_body(Img img, uint32_t method_token) {
        const auto& mod = mod_of(img);
        const uint32_t rid = method_token & 0xffffffu;
        if (!rid || rid > mod.image.methods.size()) throw ParseError{3, 0, "invalid PriorityQueue MethodDef RID"};
        const auto& m = mod.image.methods[rid - 1];
        if ((m.impl_flags & 0x1027u) != 0 || !m.il_size || m.il_size > 16384u)
            throw ParseError{3, m.il_offset, "non-IL or oversized PriorityQueue method"};
        typed::Function fn;
        fn.method = &m;
        fn.owner = mod.owners.at(method_token);
        fn.origin = &mod.image;
        typed::decode(mod, fn);

        const auto hdr = pq_parse_method_sig_header(mod.image, mod.tables.blob(mod.tables.get(6, rid, 4)));
        auto& body = graph.bodies.at(PQ::body_key(img, method_token));
        body.img = img;
        body.method = &m;
        body.owner_type = fn.owner;
        body.local_count = m.local_count;
        body.is_instance = hdr.is_instance;
        body.has_return = hdr.has_return;
        body.total_args = hdr.param_count + (hdr.is_instance ? 1u : 0u);
        body.code = std::move(fn.code);
        body.handlers = pq_parse_eh(mod, m, body.code);
        graph.total_il_bytes += m.il_size;
        if (graph.total_il_bytes > 256u * 1024u) throw ParseError{7, m.il_offset, "PriorityQueue IL budget"};

        for (uint32_t i = 0; i < body.code.size(); ++i) {
            const auto& ins = body.code[i];
            if (ins.tail || ins.is_volatile || ins.alignment)
                throw ParseError{3, m.il_offset + ins.il, "unsupported prefix in PriorityQueue IL"};
            switch (ins.op) {
            case 0x72: { // ldstr
                auto s = metadata::UserStringHeap(mod.pe).read(ins.operand, m.il_offset + ins.il + 1, 1024);
                body.strings.emplace(i, std::move(s));
                break;
            }
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x80: // field ops
                body.fields.emplace(i, resolve_field(img, ins.operand));
                break;
            case 0x28: case 0x6f: case 0x73: // call, callvirt, newobj
                body.calls.emplace(i, resolve_call(img, ins));
                break;
            case 0xd0: case 0x8c: case 0x8d: case 0x8f: case 0xa3: case 0xa4:
            case 0x71: case 0x81: case 0xfe15: case 0x75: case 0xa5:
                body.token_tags.emplace(i, resolve_token_tag(img, ins.operand));
                break;
            default:
                break;
            }
        }
        pq_verify_stack(body);
    }

    void build() {
        // Verify System.Collections AssemblyRef -> System.Private.CoreLib identity
        bool found_core_ref = false;
        for (uint32_t r = 1; r <= col_mod.tables.count(35); ++r) {
            const auto id = metadata::read_assembly_ref(col_mod.pe, col_mod.tables, r);
            if (id == typed::pq_core_identity) found_core_ref = true;
        }
        if (!found_core_ref) throw ParseError{5, 0, "System.Collections missing CoreLib AssemblyRef"};

        graph.collections = &col_mod;
        graph.core = &core_mod;
        graph.runtime = &rt_mod;
        graph.pq_typedef = pq_find_typedef(col_mod.tables, "System.Collections.Generic", "PriorityQueue`2");
        if (!graph.pq_typedef) throw ParseError{5, 0, "missing PriorityQueue`2 TypeDef"};
        graph.unordered_typedef = pq_find_typedef(col_mod.tables, "", "UnorderedItemsCollection", graph.pq_typedef);
        if (!graph.unordered_typedef) throw ParseError{5, 0, "missing PriorityQueue UnorderedItemsCollection"};
        graph.collections_sr_resource_td = pq_find_typedef(col_mod.tables, "FxResources.System.Collections", "SR");
        if (!graph.collections_sr_resource_td) throw ParseError{5, 0, "missing FxResources.System.Collections.SR"};
        const uint32_t col_sr_td = pq_find_typedef(col_mod.tables, "System", "SR");
        if (!col_sr_td) throw ParseError{5, 0, "missing System.Collections SR"};
        graph.collections_sr_cctor = pq_find_method_in_td(col_mod.image, col_mod.tables, col_sr_td, ".cctor", false, 0);
        if (!graph.collections_sr_cctor) throw ParseError{5, 0, "missing System.Collections SR..cctor"};
        graph.core_sr_resource_td = pq_find_typedef(core_mod.tables, "FxResources.System.Private.CoreLib", "SR");

        // Resolve CoreLib generic/virtual dispatch targets first so resolve_call can reference them
        graph.core_generic_comparer_compare = find_core_method("System.Collections.Generic", "GenericComparer`1", "Compare", true, 2);
        graph.core_comparison_comparer_compare = find_core_method("System.Collections.Generic", "ComparisonComparer`1", "Compare", true, 2);
        graph.core_icomparer_compare = find_core_method("System.Collections.Generic", "IComparer`1", "Compare", true, 2);
        graph.core_comparison_invoke = find_core_method("System", "Comparison`1", "Invoke", true, 2);
        graph.core_runtime_type_is_value_type_impl = find_core_method("System", "RuntimeType", "IsValueTypeImpl", true, 0);
        graph.core_int32_is_negative = find_core_method("System", "Int32", "IsNegative", false, 1, {0x00, 0x01, 0x02, 0x08});

        using E = typed::PqElemTag;
        graph.core_compare_to[static_cast<size_t>(E::I32)] = find_core_method("System", "Int32", "CompareTo", true, 1, {0x20, 0x01, 0x08, 0x08});
        graph.core_compare_to[static_cast<size_t>(E::U32)] = find_core_method("System", "UInt32", "CompareTo", true, 1, {0x20, 0x01, 0x08, 0x09});
        graph.core_compare_to[static_cast<size_t>(E::I64)] = find_core_method("System", "Int64", "CompareTo", true, 1, {0x20, 0x01, 0x08, 0x0a});
        graph.core_compare_to[static_cast<size_t>(E::U64)] = find_core_method("System", "UInt64", "CompareTo", true, 1, {0x20, 0x01, 0x08, 0x0b});
        graph.core_compare_to[static_cast<size_t>(E::F32)] = find_core_method("System", "Single", "CompareTo", true, 1, {0x20, 0x01, 0x08, 0x0c});
        graph.core_compare_to[static_cast<size_t>(E::F64)] = find_core_method("System", "Double", "CompareTo", true, 1, {0x20, 0x01, 0x08, 0x0d});
        graph.core_compare_to[static_cast<size_t>(E::String)] = find_core_method("System", "String", "CompareTo", true, 1, {0x20, 0x01, 0x08, 0x0e});

        // Resolve all 19 PriorityQueue entry methods by exact signature in System.Collections.dll
        const auto resolve_pq_entry = [&](typed::PqOp op, uint32_t td, std::string_view name,
                                          uint32_t params, std::vector<uint8_t> exact_sig = {}) {
            const uint32_t md = pq_find_method_in_td(col_mod.image, col_mod.tables, td, name, true, params, std::move(exact_sig));
            if (!md) throw ParseError{5, 0, "missing PriorityQueue entry method"};
            graph.entry_methods[static_cast<size_t>(op)] = md;
            enqueue(Img::Collections, md);
        };
        // Distinguish .ctor(int) vs .ctor(IComparer<!1>) and .ctor(int, IComparer<!1>) vs .ctor(IEnumerable<...>, IComparer<!1>)
        const auto resolve_pq_ctor_cmp = [&](typed::PqOp op, uint32_t params, bool first_int) {
            const uint32_t rid = graph.pq_typedef & 0xffffffu;
            const uint32_t first = col_mod.tables.get(2, rid, 5);
            const uint32_t next = rid < col_mod.tables.count(2) ? col_mod.tables.get(2, rid + 1, 5) : (col_mod.tables.count(6) + 1);
            uint32_t found = 0;
            for (uint32_t m = first; m < next; ++m) {
                if (col_mod.tables.string(col_mod.tables.get(6, m, 3)) != ".ctor") continue;
                const auto blob = col_mod.tables.blob(col_mod.tables.get(6, m, 4));
                const auto* p = col_mod.image.bytes.data() + blob.offset;
                if (blob.size < 4 || p[0] != 0x20u || p[1] != params || p[2] != 0x01u) continue;
                if (first_int) {
                    if (p[3] != 0x08u) continue;
                    typed::Shape s(col_mod, {blob.offset + 4, blob.size - 4});
                    if (s.take({0x15, 0x12})) {
                        uint32_t tr = 0;
                        if (s.type_ref(tr) && pq_typeref_full_name(col_mod.tables, tr) == "System.Collections.Generic.IComparer`1" &&
                            s.end({1, 0x13, 1})) {
                            found = 0x06000000u | m;
                            break;
                        }
                    }
                } else {
                    typed::Shape s(col_mod, {blob.offset + 3, blob.size - 3});
                    if (s.take({0x15, 0x12})) {
                        uint32_t tr = 0;
                        if (s.type_ref(tr) && pq_typeref_full_name(col_mod.tables, tr) == "System.Collections.Generic.IComparer`1" &&
                            s.end({1, 0x13, 1})) {
                            found = 0x06000000u | m;
                            break;
                        }
                    }
                }
            }
            if (!found) throw ParseError{5, 0, "missing PriorityQueue comparer ctor"};
            graph.entry_methods[static_cast<size_t>(op)] = found;
            enqueue(Img::Collections, found);
        };

        using Op = typed::PqOp;
        resolve_pq_entry(Op::Ctor0, graph.pq_typedef, ".ctor", 0, {0x20, 0x00, 0x01});
        resolve_pq_entry(Op::CtorCap, graph.pq_typedef, ".ctor", 1, {0x20, 0x01, 0x01, 0x08});
        resolve_pq_ctor_cmp(Op::CtorCmp, 1, false);
        resolve_pq_ctor_cmp(Op::CtorCapCmp, 2, true);
        resolve_pq_entry(Op::GetCount, graph.pq_typedef, "get_Count", 0, {0x20, 0x00, 0x08});
        resolve_pq_entry(Op::GetCapacity, graph.pq_typedef, "get_Capacity", 0, {0x20, 0x00, 0x08});
        resolve_pq_entry(Op::GetComparer, graph.pq_typedef, "get_Comparer", 0);
        resolve_pq_entry(Op::GetUnorderedItems, graph.pq_typedef, "get_UnorderedItems", 0);
        resolve_pq_entry(Op::Enqueue, graph.pq_typedef, "Enqueue", 2, {0x20, 0x02, 0x01, 0x13, 0x00, 0x13, 0x01});
        resolve_pq_entry(Op::Peek, graph.pq_typedef, "Peek", 0, {0x20, 0x00, 0x13, 0x00});
        resolve_pq_entry(Op::Dequeue, graph.pq_typedef, "Dequeue", 0, {0x20, 0x00, 0x13, 0x00});
        resolve_pq_entry(Op::DequeueEnqueue, graph.pq_typedef, "DequeueEnqueue", 2, {0x20, 0x02, 0x13, 0x00, 0x13, 0x00, 0x13, 0x01});
        resolve_pq_entry(Op::TryDequeue, graph.pq_typedef, "TryDequeue", 2, {0x20, 0x02, 0x02, 0x10, 0x13, 0x00, 0x10, 0x13, 0x01});
        resolve_pq_entry(Op::TryPeek, graph.pq_typedef, "TryPeek", 2, {0x20, 0x02, 0x02, 0x10, 0x13, 0x00, 0x10, 0x13, 0x01});
        resolve_pq_entry(Op::EnqueueDequeue, graph.pq_typedef, "EnqueueDequeue", 2, {0x20, 0x02, 0x13, 0x00, 0x13, 0x00, 0x13, 0x01});
        resolve_pq_entry(Op::Clear, graph.pq_typedef, "Clear", 0, {0x20, 0x00, 0x01});
        resolve_pq_entry(Op::EnsureCapacity, graph.pq_typedef, "EnsureCapacity", 1, {0x20, 0x01, 0x08, 0x08});
        resolve_pq_entry(Op::TrimExcess, graph.pq_typedef, "TrimExcess", 0, {0x20, 0x00, 0x01});
        resolve_pq_entry(Op::UnorderedGetCount, graph.unordered_typedef, "get_Count", 0, {0x20, 0x00, 0x08});

        enqueue(Img::Collections, graph.collections_sr_cctor);
        enqueue(Img::Core, graph.core_generic_comparer_compare);
        enqueue(Img::Core, graph.core_comparison_comparer_compare);
        enqueue(Img::Core, graph.core_runtime_type_is_value_type_impl);
        enqueue(Img::Core, graph.core_int32_is_negative);
        for (size_t k = 1; k <= 7; ++k) enqueue(Img::Core, graph.core_compare_to[k]);

        size_t head = 0;
        while (head < queue.size()) {
            const auto [img, tok] = queue[head++];
            process_body(img, tok);
        }
    }
};

}  // namespace pq_binding
}  // namespace

const typed::LinkedPriorityQueueSite* ManagedCalls::bind_priority_queue(
    const typed::Module& source, uint32_t token, const typed::Function&) {
    if (!typed::pq_is_member_call(source, token)) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto key = std::make_pair(&source.image, token);
    if (const auto it = index_->priority_queue_sites.find(key); it != index_->priority_queue_sites.end())
        return &it->second;

    // Validate exact unique System.Collections, System.Private.CoreLib, and System.Runtime identities.
    using LoadedEntry = std::remove_reference_t<decltype(*index_->modules.front())>;
    const LoadedEntry* col_loaded = nullptr;
    const LoadedEntry* core_loaded = nullptr;
    const LoadedEntry* rt_loaded = nullptr;
    size_t col_count = 0, core_count = 0, rt_count = 0;
    for (const auto& mod : index_->modules) {
        if (mod->image.assembly_name == "System.Collections") {
            ++col_count;
            if (mod->identity != typed::pq_collections_identity)
                throw ParseError{5, 0, "invalid System.Collections identity"};
            col_loaded = mod.get();
        } else if (mod->image.assembly_name == "System.Private.CoreLib") {
            ++core_count;
            if (mod->identity != typed::pq_core_identity)
                throw ParseError{5, 0, "invalid System.Private.CoreLib identity"};
            core_loaded = mod.get();
        } else if (mod->image.assembly_name == "System.Runtime") {
            ++rt_count;
            if (mod->identity != typed::pq_runtime_identity)
                throw ParseError{5, 0, "invalid System.Runtime identity"};
            rt_loaded = mod.get();
        }
    }
    if (col_count != 1 || core_count != 1 || rt_count != 1 || !col_loaded || !core_loaded || !rt_loaded)
        throw ParseError{5, 0, "missing or duplicate PriorityQueue framework dependency"};

    // Build and verify the IL graph transactionally once per ManagedCalls generation.
    if (!index_->priority_queue) {
        auto built = std::make_unique<typed::LinkedPriorityQueue>();
        pq_binding::PqBinder binder{col_loaded->view(), core_loaded->view(), rt_loaded->view(), *built, {}};
        binder.build();
        index_->priority_queue = std::move(built);
    }

    // Parse caller's MemberRef -> TypeSpec -> (TElement, TPriority, subkind) and method signature.
    const auto& t = source.tables;
    const uint32_t row = token & 0xffffffu;
    const uint32_t parent = t.get(10, row, 0);
    const auto owner = typed::pq_parse_type_spec(source, parent >> 3);
    if (!typed::pq_valid_type(owner))
        throw ParseError{5, 0, "unsupported PriorityQueue type arguments"};

    const auto elem = typed::pq_token_elem(owner.token);
    const auto prio = typed::pq_token_prio(owner.token);
    const auto sub = typed::pq_token_subkind(owner.token);
    const auto name = t.string(t.get(10, row, 1));
    const auto blob = t.blob(t.get(10, row, 2));
    typed::Shape sig(source, blob);

    const auto elem_ty = typed::pq_stack_type(elem);
    const auto prio_ty = typed::pq_stack_type(prio);
    const auto elem_ref = typed::pq_byref_type(elem);
    const auto prio_ref = typed::pq_byref_type(prio);
    const auto cmp_ty = typed::pq_comparer_interface(prio);

    auto match_icomparer_t1 = [&](typed::Shape& s) -> bool {
        return s.take({0x15, 0x12}) && s.runtime("IComparer`1", "System.Collections.Generic") &&
               s.take({1, 0x13, 1});
    };

    typed::LinkedPriorityQueueSite site;
    site.graph = index_->priority_queue.get();
    site.elem = elem;
    site.prio = prio;
    site.owner = owner;

    using Op = typed::PqOp;
    if (sub == 1) {
        if (name == "get_Count" && sig.end({0x20, 0x00, 0x08})) {
            site.op = Op::UnorderedGetCount;
            site.signature = {{typed::Kind::I32}, {}, true};
        } else {
            throw ParseError{5, 0, "unsupported PriorityQueue.UnorderedItemsCollection member"};
        }
    } else if (name == ".ctor") {
        site.is_ctor = true;
        if (sig.end({0x20, 0x00, 0x01})) {
            site.op = Op::Ctor0;
            site.signature = {owner, {}, false};
        } else if (sig.end({0x20, 0x01, 0x01, 0x08})) {
            site.op = Op::CtorCap;
            site.signature = {owner, {{typed::Kind::I32}}, false};
        } else {
            auto s1 = sig;
            auto s2 = sig;
            if (s1.take({0x20, 0x01, 0x01}) && match_icomparer_t1(s1) && s1.end()) {
                site.op = Op::CtorCmp;
                site.signature = {owner, {cmp_ty}, false};
            } else if (s2.take({0x20, 0x02, 0x01, 0x08}) && match_icomparer_t1(s2) && s2.end()) {
                site.op = Op::CtorCapCmp;
                site.signature = {owner, {{typed::Kind::I32}, cmp_ty}, false};
            } else {
                throw ParseError{5, 0, "unsupported PriorityQueue constructor"};
            }
        }
    } else if (name == "get_Count" && sig.end({0x20, 0x00, 0x08})) {
        site.op = Op::GetCount;
        site.signature = {{typed::Kind::I32}, {}, true};
    } else if (name == "get_Capacity" && sig.end({0x20, 0x00, 0x08})) {
        site.op = Op::GetCapacity;
        site.signature = {{typed::Kind::I32}, {}, true};
    } else if (name == "get_Comparer" && sig.take({0x20, 0x00}) && match_icomparer_t1(sig) && sig.end()) {
        site.op = Op::GetComparer;
        site.signature = {cmp_ty, {}, true};
    } else if (name == "get_UnorderedItems" && sig.take({0x20, 0x00, 0x15, 0x12})) {
        uint32_t tr = 0;
        uint8_t ret_sub = 0;
        if (!sig.type_ref(tr) || !typed::pq_type_ref(source, tr, ret_sub) || ret_sub != 1 ||
            !sig.end({2, 0x13, 0, 0x13, 1}))
            throw ParseError{5, 0, "invalid PriorityQueue.UnorderedItems signature"};
        site.op = Op::GetUnorderedItems;
        site.signature = {{typed::Kind::LinkedPriorityQueue, typed::pq_type_token(elem, prio, 1)}, {}, true};
    } else if (name == "Enqueue" && sig.end({0x20, 0x02, 0x01, 0x13, 0x00, 0x13, 0x01})) {
        site.op = Op::Enqueue;
        site.signature = {{}, {elem_ty, prio_ty}, true};
    } else if (name == "Peek" && sig.end({0x20, 0x00, 0x13, 0x00})) {
        site.op = Op::Peek;
        site.signature = {elem_ty, {}, true};
    } else if (name == "Dequeue" && sig.end({0x20, 0x00, 0x13, 0x00})) {
        site.op = Op::Dequeue;
        site.signature = {elem_ty, {}, true};
    } else if (name == "DequeueEnqueue" && sig.end({0x20, 0x02, 0x13, 0x00, 0x13, 0x00, 0x13, 0x01})) {
        site.op = Op::DequeueEnqueue;
        site.signature = {elem_ty, {elem_ty, prio_ty}, true};
    } else if (name == "TryDequeue" && sig.end({0x20, 0x02, 0x02, 0x10, 0x13, 0x00, 0x10, 0x13, 0x01})) {
        site.op = Op::TryDequeue;
        site.has_out_params = true;
        site.signature = {{typed::Kind::I32}, {elem_ref, prio_ref}, true};
    } else if (name == "TryPeek" && sig.end({0x20, 0x02, 0x02, 0x10, 0x13, 0x00, 0x10, 0x13, 0x01})) {
        site.op = Op::TryPeek;
        site.has_out_params = true;
        site.signature = {{typed::Kind::I32}, {elem_ref, prio_ref}, true};
    } else if (name == "EnqueueDequeue" && sig.end({0x20, 0x02, 0x13, 0x00, 0x13, 0x00, 0x13, 0x01})) {
        site.op = Op::EnqueueDequeue;
        site.signature = {elem_ty, {elem_ty, prio_ty}, true};
    } else if (name == "Clear" && sig.end({0x20, 0x00, 0x01})) {
        site.op = Op::Clear;
        site.signature = {{}, {}, true};
    } else if (name == "EnsureCapacity" && sig.end({0x20, 0x01, 0x08, 0x08})) {
        site.op = Op::EnsureCapacity;
        site.signature = {{typed::Kind::I32}, {{typed::Kind::I32}}, true};
    } else if (name == "TrimExcess" && sig.end({0x20, 0x00, 0x01})) {
        site.op = Op::TrimExcess;
        site.signature = {{}, {}, true};
    } else {
        throw ParseError{5, 0, "unsupported PriorityQueue member"};
    }

    site.id = static_cast<uint32_t>(site.op);
    site.entry_method = index_->priority_queue->entry_methods[static_cast<size_t>(site.op)];
    const auto [it, _] = index_->priority_queue_sites.emplace(key, std::move(site));
    return &it->second;
}

const typed::LinkedPriorityQueueSite* ManagedCalls::priority_queue_site(
    const metadata::Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto it = index_->priority_queue_sites.find({&source, token});
    return it == index_->priority_queue_sites.end() ? nullptr : &it->second;
}

const typed::LinkedPriorityQueue* ManagedCalls::priority_queue_graph() const {
    return index_ ? index_->priority_queue.get() : nullptr;
}
