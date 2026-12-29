// Included by managed_calls.cpp. Validates and executes
// original .NET 10.0.14 System.Private.CoreLib IL for System.Enum parsing
// and inspection APIs across all eight integer underlying widths.

namespace novaclr::vm::typed {
namespace enum_parse_detail {

constexpr uint32_t kMask = 0x00ffffffu;
constexpr uint32_t kAllocSentinel = 0x5a32b001u;
constexpr uint32_t kMaxDecodedMethods = 1024u;
constexpr uint32_t kMaxHeapObjects = 65536u;
constexpr uint32_t kMaxArrays = 65536u;
constexpr uint32_t kMaxArrayBytes = 16u * 1024u * 1024u;
constexpr uint32_t kMaxStackBlocks = 4096u;
constexpr uint32_t kMaxBoxes = 65536u;

[[noreturn]] inline void reject(const char* reason) {
    throw metadata::ParseError{5, 0, reason};
}

inline void require(bool ok, const char* reason = "unsupported System.Enum CoreLib body") {
    if (!ok) reject(reason);
}

inline uint8_t tag_width(uint8_t tag) {
    switch (tag) {
    case 0x02: case 0x04: case 0x05: return 1;
    case 0x03: case 0x06: case 0x07: return 2;
    case 0x08: case 0x09: case 0x0c: return 4;
    case 0x0a: case 0x0b: case 0x0d: case 0x18: case 0x19: return 8;
    default: return 0;
    }
}

inline bool tag_signed(uint8_t tag) {
    return tag == 0x04 || tag == 0x06 || tag == 0x08 || tag == 0x0a || tag == 0x18;
}

inline uint64_t mask_width(uint64_t v, uint8_t width) {
    switch (width) {
    case 1: return v & 0xffull;
    case 2: return v & 0xffffull;
    case 4: return v & 0xffffffffull;
    default: return v;
    }
}

inline uint64_t sign_extend_tag(uint64_t v, uint8_t tag) {
    switch (tag) {
    case 0x04: return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(v)));
    case 0x05: return v & 0xffull;
    case 0x06: return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(v)));
    case 0x07: return v & 0xffffull;
    case 0x08: return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v)));
    case 0x09: return v & 0xffffffffull;
    case 0x0a: case 0x0b: case 0x18: case 0x19: return v;
    case 0x02: return (v & 0xffull) ? 1ull : 0ull;
    case 0x03: return v & 0xffffull;
    default: return v;
    }
}

inline uint32_t narrow_to_i32_stack(uint64_t v, uint8_t tag) {
    switch (tag) {
    case 0x04: return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(v)));
    case 0x05: return static_cast<uint32_t>(static_cast<uint8_t>(v));
    case 0x06: return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v)));
    case 0x07: return static_cast<uint32_t>(static_cast<uint16_t>(v));
    case 0x08: case 0x09: return static_cast<uint32_t>(v);
    default: return static_cast<uint32_t>(v);
    }
}

inline uint32_t read_u16_le(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8);
}

inline uint32_t read_u32_le(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

inline uint64_t read_u64_le(const uint8_t* p) {
    return static_cast<uint64_t>(read_u32_le(p)) | (static_cast<uint64_t>(read_u32_le(p + 4)) << 32);
}

inline void write_u16_le(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}

inline void write_u32_le(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
    p[2] = static_cast<uint8_t>(v >> 16);
    p[3] = static_cast<uint8_t>(v >> 24);
}

inline void write_u64_le(uint8_t* p, uint64_t v) {
    write_u32_le(p, static_cast<uint32_t>(v));
    write_u32_le(p + 4, static_cast<uint32_t>(v >> 32));
}

inline uint32_t read_compressed_u32(const uint8_t* data, size_t size, size_t& pos) {
    require(pos < size, "truncated CoreLib signature blob");
    const uint8_t b0 = data[pos++];
    if ((b0 & 0x80u) == 0) return b0;
    if ((b0 & 0xc0u) == 0x80u) {
        require(pos < size, "truncated 2-byte compressed int");
        return ((static_cast<uint32_t>(b0 & 0x3fu)) << 8) | data[pos++];
    }
    require((b0 & 0xe0u) == 0xc0u && pos + 2 < size, "invalid 4-byte compressed int");
    const uint32_t v = ((static_cast<uint32_t>(b0 & 0x1fu)) << 24) |
                       (static_cast<uint32_t>(data[pos]) << 16) |
                       (static_cast<uint32_t>(data[pos + 1]) << 8) |
                       static_cast<uint32_t>(data[pos + 2]);
    pos += 3;
    return v;
}

inline uint32_t decode_typedef_or_ref(uint32_t coded) {
    const uint32_t rid = coded >> 2;
    switch (coded & 3u) {
    case 0: return 0x02000000u | rid;
    case 1: return 0x01000000u | rid;
    case 2: return 0x1b000000u | rid;
    default: return 0;
    }
}

inline bool named_type(Shape& s, std::string_view name) {
    return s.take({0x12}) && s.runtime(name);
}

inline bool char_ro_span(Shape& s) {
    return s.take({0x15, 0x11}) && s.runtime("ReadOnlySpan`1") && s.take({1, 3});
}

// Decoded CoreLib method representation (instructions + exception clauses).
struct EhClause {
    uint32_t flags = 0; // 0=catch, 2=finally
    uint32_t try_start = 0;
    uint32_t try_end = 0;
    uint32_t handler_start = 0;
    uint32_t handler_end = 0;
    uint32_t catch_token = 0;
};

struct DecodedIns {
    uint32_t il = 0;         // offset of opcode (or constrained. prefix for constrained calls)
    uint32_t call_il = 0;    // offset of call/callvirt opcode itself
    uint32_t op = 0;         // single-byte or 0xfeXX
    uint32_t operand = 0;    // token, local/arg index, i32 immediate
    uint64_t wide = 0;       // i64/r8 immediate
    uint32_t target = 0;     // instruction index for branch
    uint32_t constraint = 0; // constrained. type token
    bool read_only = false;
    bool is_volatile = false;
    bool tail = false;
    std::vector<uint32_t> targets; // switch targets (instruction indices)
};

struct DecodedMethod {
    const Method* method = nullptr;
    uint32_t owner_type = 0;
    uint32_t param_count = 0;   // total argument slots including 'this' if instance
    uint32_t local_count = 0;
    bool has_this = false;
    bool returns_void = false;
    uint8_t return_elem = 0;    // raw signature element byte for scalar narrowing
    std::vector<DecodedIns> code;
    std::vector<EhClause> handlers;
};

// Concrete type argument used for generic instantiation inside CoreLib IL.
struct TypeArg {
    uint8_t elem = 0;         // ECMA-335 element type (0x02..0x0e, 0x11, 0x12, 0x18, 0x19, 0x1c, 0x1d)
    uint32_t type_token = 0;  // CoreLib TypeDef or caller enum TypeDef (when is_caller_enum)
    uint32_t enum_token = 0;  // caller local enum TypeDef (0 if primitive/CoreLib type)
    uint8_t width = 0;        // 1, 2, 4, 8 for value/enum types; 0 for reference types
    bool is_array = false;
    uint8_t array_elem = 0;
    uint32_t array_type_token = 0;
    uint32_t array_enum_token = 0;
    std::vector<TypeArg> nested_args;

    bool is_reference() const {
        return is_array || elem == 0x0e || elem == 0x1c || elem == 0x12;
    }
    bool equals(const TypeArg& o) const {
        if (elem != o.elem || type_token != o.type_token || enum_token != o.enum_token ||
            is_array != o.is_array || array_elem != o.array_elem ||
            array_type_token != o.array_type_token || array_enum_token != o.array_enum_token ||
            nested_args.size() != o.nested_args.size())
            return false;
        for (size_t i = 0; i < nested_args.size(); ++i)
            if (!nested_args[i].equals(o.nested_args[i])) return false;
        return true;
    }
};

struct TypeContext {
    std::vector<TypeArg> type_args;
    std::vector<TypeArg> method_args;
};

inline bool parse_signature_return_void(const Module& core, const Method& m, uint8_t& ret_elem) {
    const uint8_t* sig = core.image.bytes.data() + m.signature_offset;
    const size_t size = m.signature_size;
    size_t pos = 0;
    require(pos < size, "empty CoreLib method signature");
    const uint8_t cc = sig[pos++];
    if (cc & 0x10u) (void)read_compressed_u32(sig, size, pos); // generic arity
    (void)read_compressed_u32(sig, size, pos); // param count
    while (pos < size && (sig[pos] == 0x1fu || sig[pos] == 0x20u)) {
        ++pos;
        (void)read_compressed_u32(sig, size, pos);
    }
    require(pos < size, "missing CoreLib return type");
    ret_elem = sig[pos];
    return ret_elem == 0x01u;
}

inline DecodedMethod decode_core_method(const Module& core, const Method& m) {
    require(m.rva != 0 && m.il_size > 0 && !(m.impl_flags & 0x1003u), "non-IL CoreLib method");
    DecodedMethod out;
    out.method = &m;
    const auto owner_it = core.owners.find(m.token);
    require(owner_it != core.owners.end(), "missing CoreLib method owner");
    out.owner_type = owner_it->second;
    out.has_this = (m.calling_convention & 0x20u) != 0;
    out.param_count = m.parameter_count + (out.has_this ? 1u : 0u);
    out.local_count = m.local_count;
    out.returns_void = parse_signature_return_void(core, m, out.return_elem);

    const uint8_t* bytes = core.image.bytes.data();
    const size_t base = m.il_offset;
    const size_t end = base + m.il_size;
    require(end <= core.image.bytes.size(), "CoreLib IL outside image");

    std::map<uint32_t, uint32_t> il_to_index;
    struct PendingBranch {
        uint32_t ins_index;
        uint32_t target_il;
    };
    struct PendingSwitch {
        uint32_t ins_index;
        std::vector<uint32_t> targets_il;
    };
    std::vector<PendingBranch> branches;
    std::vector<PendingSwitch> switches;

    size_t pos = base;
    uint32_t prefix_constraint = 0;
    uint32_t prefix_il = 0;
    bool prefix_readonly = false;
    bool prefix_volatile = false;
    bool prefix_tail = false;
    bool has_prefix = false;

    while (pos < end) {
        const uint32_t il = static_cast<uint32_t>(pos - base);
        if (!has_prefix) {
            il_to_index[il] = static_cast<uint32_t>(out.code.size());
        } else {
            // Branch targets never jump past prefixes, but keep offset mapped too.
            if (!il_to_index.count(il)) il_to_index[il] = static_cast<uint32_t>(out.code.size());
        }
        uint32_t op = bytes[pos++];
        if (op == 0xfe) {
            require(pos < end, "truncated 0xFE opcode");
            op = 0xfe00u | bytes[pos++];
        }
        if (op == 0xfe16u) { // constrained.
            require(pos + 4 <= end, "truncated constrained.");
            if (!has_prefix) {
                prefix_il = il;
                has_prefix = true;
            }
            prefix_constraint = read_u32_le(bytes + pos);
            pos += 4;
            continue;
        }
        if (op == 0xfe1eu) { // readonly.
            if (!has_prefix) { prefix_il = il; has_prefix = true; }
            prefix_readonly = true;
            continue;
        }
        if (op == 0xfe13u) { // volatile.
            if (!has_prefix) { prefix_il = il; has_prefix = true; }
            prefix_volatile = true;
            continue;
        }
        if (op == 0xfe14u) { // tail.
            if (!has_prefix) { prefix_il = il; has_prefix = true; }
            prefix_tail = true;
            continue;
        }
        if (op == 0xfe12u) { // unaligned.
            require(pos < end, "truncated unaligned.");
            if (!has_prefix) { prefix_il = il; has_prefix = true; }
            ++pos;
            continue;
        }

        DecodedIns ins{};
        ins.il = has_prefix ? prefix_il : il;
        ins.call_il = il;
        ins.op = op;
        ins.constraint = prefix_constraint;
        ins.read_only = prefix_readonly;
        ins.is_volatile = prefix_volatile;
        ins.tail = prefix_tail;
        prefix_constraint = 0;
        prefix_readonly = false;
        prefix_volatile = false;
        prefix_tail = false;
        has_prefix = false;

        const uint32_t idx = static_cast<uint32_t>(out.code.size());
        switch (op) {
        case 0x00: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07: case 0x08: case 0x09:
        case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x14: case 0x15: case 0x16: case 0x17: case 0x18:
        case 0x19: case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x25: case 0x26: case 0x2a:
        case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x4d: case 0x4e:
        case 0x4f: case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
        case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e: case 0x5f: case 0x60:
        case 0x61: case 0x62: case 0x63: case 0x64: case 0x65: case 0x66: case 0x67: case 0x68: case 0x69:
        case 0x6a: case 0x6b: case 0x6c: case 0x6d: case 0x6e: case 0x76: case 0x7a: case 0x82: case 0x83:
        case 0x84: case 0x85: case 0x86: case 0x87: case 0x88: case 0x89: case 0x8a: case 0x8b: case 0x8e:
        case 0x90: case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97: case 0x98:
        case 0x99: case 0x9a: case 0x9b: case 0x9c: case 0x9d: case 0x9e: case 0x9f: case 0xa0: case 0xa1:
        case 0xa2: case 0xb3: case 0xb4: case 0xb5: case 0xb6: case 0xb7: case 0xb8: case 0xb9: case 0xba:
        case 0xd1: case 0xd2: case 0xd3: case 0xd4: case 0xd5: case 0xd6: case 0xd7: case 0xd8: case 0xd9:
        case 0xda: case 0xdb: case 0xdc: case 0xdf: case 0xe0:
        case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: case 0xfe0f: case 0xfe17:
        case 0xfe11: case 0xfe18: case 0xfe1a:
            break;
        case 0x0e: case 0x0f: case 0x10: case 0x11: case 0x12: case 0x13:
            require(pos < end, "truncated short var operand");
            ins.operand = bytes[pos++];
            break;
        case 0x1f:
            require(pos < end, "truncated ldc.i4.s");
            ins.operand = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(bytes[pos++])));
            break;
        case 0x20: case 0x22:
            require(pos + 4 <= end, "truncated 32-bit immediate");
            ins.operand = read_u32_le(bytes + pos);
            pos += 4;
            break;
        case 0x21: case 0x23:
            require(pos + 8 <= end, "truncated 64-bit immediate");
            ins.wide = read_u64_le(bytes + pos);
            pos += 8;
            break;
        case 0x28: case 0x29: case 0x6f: case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75:
        case 0x79: case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f: case 0x80: case 0x81: case 0x8c:
        case 0x8d: case 0x8f: case 0xa3: case 0xa4: case 0xa5: case 0xd0:
        case 0xfe06: case 0xfe07: case 0xfe15: case 0xfe1c:
            require(pos + 4 <= end, "truncated token operand");
            ins.operand = read_u32_le(bytes + pos);
            pos += 4;
            break;
        case 0xfe09: case 0xfe0a: case 0xfe0b: case 0xfe0c: case 0xfe0d: case 0xfe0e:
            require(pos + 2 <= end, "truncated 16-bit var operand");
            ins.operand = read_u16_le(bytes + pos);
            pos += 2;
            break;
        case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32:
        case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: case 0xde: {
            require(pos < end, "truncated short branch");
            const int8_t delta = static_cast<int8_t>(bytes[pos++]);
            const int64_t next_il = static_cast<int64_t>(pos - base) + delta;
            require(next_il >= 0 && static_cast<size_t>(next_il) < m.il_size, "branch out of bounds");
            branches.push_back({idx, static_cast<uint32_t>(next_il)});
            break;
        }
        case 0x38: case 0x39: case 0x3a: case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f:
        case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0xdd: {
            require(pos + 4 <= end, "truncated long branch");
            const int32_t delta = static_cast<int32_t>(read_u32_le(bytes + pos));
            pos += 4;
            const int64_t next_il = static_cast<int64_t>(pos - base) + delta;
            require(next_il >= 0 && static_cast<size_t>(next_il) < m.il_size, "branch out of bounds");
            branches.push_back({idx, static_cast<uint32_t>(next_il)});
            break;
        }
        case 0x45: { // switch
            require(pos + 4 <= end, "truncated switch");
            const uint32_t n = read_u32_le(bytes + pos);
            pos += 4;
            require(n <= 4096 && pos + static_cast<size_t>(n) * 4 <= end, "invalid switch table");
            const size_t after = pos + static_cast<size_t>(n) * 4;
            PendingSwitch sw;
            sw.ins_index = idx;
            sw.targets_il.reserve(n);
            for (uint32_t i = 0; i < n; ++i) {
                const int32_t delta = static_cast<int32_t>(read_u32_le(bytes + pos + i * 4));
                const int64_t next_il = static_cast<int64_t>(after - base) + delta;
                require(next_il >= 0 && static_cast<size_t>(next_il) < m.il_size, "switch target out of bounds");
                sw.targets_il.push_back(static_cast<uint32_t>(next_il));
            }
            pos = after;
            switches.push_back(std::move(sw));
            break;
        }
        default:
            reject("unsupported CoreLib IL opcode in System.Enum closure");
        }
        out.code.push_back(std::move(ins));
    }
    require(!has_prefix, "dangling CoreLib IL prefix");

    for (const auto& b : branches) {
        const auto it = il_to_index.find(b.target_il);
        require(it != il_to_index.end(), "invalid CoreLib branch target");
        out.code[b.ins_index].target = it->second;
    }
    for (const auto& sw : switches) {
        auto& dst = out.code[sw.ins_index].targets;
        dst.reserve(sw.targets_il.size());
        for (uint32_t t_il : sw.targets_il) {
            const auto it = il_to_index.find(t_il);
            require(it != il_to_index.end(), "invalid CoreLib switch target");
            dst.push_back(it->second);
        }
    }

    // Decode fat/tiny EH sections if present.
    if (m.has_sections) {
        size_t sec = (end + 3u) & ~size_t{3u};
        for (;;) {
            require(sec + 4 <= core.image.bytes.size(), "truncated CoreLib EH section");
            const uint8_t kind = bytes[sec];
            const bool fat = (kind & 0x40u) != 0;
            const bool more = (kind & 0x80u) != 0;
            uint32_t sec_size = 0;
            if (fat) {
                sec_size = static_cast<uint32_t>(bytes[sec + 1]) |
                           (static_cast<uint32_t>(bytes[sec + 2]) << 8) |
                           (static_cast<uint32_t>(bytes[sec + 3]) << 16);
            } else {
                sec_size = bytes[sec + 1];
            }
            require(sec_size >= 4 && sec + sec_size <= core.image.bytes.size(), "invalid CoreLib EH section size");
            if ((kind & 0x3fu) == 1u) {
                const uint32_t stride = fat ? 24u : 12u;
                const uint32_t count = (sec_size - 4u) / stride;
                for (uint32_t i = 0; i < count; ++i) {
                    const uint8_t* c = bytes + sec + 4 + i * stride;
                    EhClause cl{};
                    uint32_t try_off = 0, try_len = 0, h_off = 0, h_len = 0;
                    if (fat) {
                        cl.flags = read_u32_le(c);
                        try_off = read_u32_le(c + 4);
                        try_len = read_u32_le(c + 8);
                        h_off = read_u32_le(c + 12);
                        h_len = read_u32_le(c + 16);
                        cl.catch_token = read_u32_le(c + 20);
                    } else {
                        cl.flags = read_u16_le(c);
                        try_off = read_u16_le(c + 2);
                        try_len = c[4];
                        h_off = read_u16_le(c + 5);
                        h_len = c[7];
                        cl.catch_token = read_u32_le(c + 8);
                    }
                    auto resolve_bound = [&](uint32_t off) -> uint32_t {
                        if (off == m.il_size) return static_cast<uint32_t>(out.code.size());
                        const auto it = il_to_index.find(off);
                        require(it != il_to_index.end(), "invalid CoreLib EH boundary");
                        return it->second;
                    };
                    cl.try_start = resolve_bound(try_off);
                    cl.try_end = resolve_bound(try_off + try_len);
                    cl.handler_start = resolve_bound(h_off);
                    cl.handler_end = resolve_bound(h_off + h_len);
                    out.handlers.push_back(cl);
                }
            }
            if (!more) break;
            sec += sec_size;
            sec = (sec + 3u) & ~size_t{3u};
        }
    }
    return out;
}

}  // namespace enum_parse_detail

bool LinkedEnumParse::parse(const Module& source, uint32_t token, Request& request) {
    request = {};
    const auto& t = source.tables;
    const uint32_t table = token >> 24;
    const uint32_t rid = token & enum_parse_detail::kMask;
    bool instantiated = false;
    uint32_t member_rid = 0;
    uint32_t enum_tok = 0;
    uint8_t etag = 0;

    if (table == 43u) { // MethodSpec
        if (!rid || rid > t.count(43)) return false;
        const uint32_t coded = t.get(43, rid, 0);
        if ((coded & 1u) == 0) return false;
        member_rid = coded >> 1;
        if (!member_rid || member_rid > t.count(10)) return false;
        Shape inst(source, t.blob(t.get(43, rid, 1)));
        if (!inst.take({0x0a, 1, 0x11})) return false;
        uint32_t def = 0;
        if (!inst.type_def(def) || !inst.end()) return false;
        etag = enum_storage_tag(source, def);
        if (!etag) return false;
        enum_tok = def;
        instantiated = true;
    } else if (table == 10u) { // MemberRef
        if (!rid || rid > t.count(10)) return false;
        member_rid = rid;
    } else {
        return false;
    }

    const uint32_t parent = t.get(10, member_rid, 0);
    if ((parent & 7u) != 1u || !runtime_type(source, parent >> 3, "Enum")) return false;
    const auto name = t.string(t.get(10, member_rid, 1));
    const auto blob = t.blob(t.get(10, member_rid, 2));
    Shape s(source, blob);

    constexpr Type i32{Kind::I32}, str{Kind::String}, obj{Kind::Object}, rtype{Kind::RuntimeType};
    constexpr Type sys_array{Kind::SystemArray}, str_array{Kind::StringArray}, ro_chars{Kind::ReadOnlyCharSpan};

    auto finish = [&](Entry e, Signature sig, Type owner = {}) {
        request.entry = e;
        request.enum_token = enum_tok;
        request.storage_tag = etag;
        request.signature = std::move(sig);
        request.owner = owner;
        return true;
    };

    if (instantiated) {
        const Type enum_val{etag >= 10u ? Kind::I64 : Kind::I32};
        const Type enum_out{etag >= 10u ? Kind::NativeAddress : Kind::ByRef, enum_tok};
        const auto* arr_shape = enum_array_storage(source, enum_tok);
        if (!arr_shape) return false;
        const Type enum_arr{arr_shape->kind, enum_tok};

        if (name == "Parse") {
            if (auto a = s; a.end({0x10, 1, 1, 0x1e, 0, 0x0e}))
                return finish(Entry::ParseGenericString, {enum_val, {str}});
            if (auto a = s; a.take({0x10, 1, 1, 0x1e, 0}) && enum_parse_detail::char_ro_span(a) && a.end())
                return finish(Entry::ParseGenericSpan, {enum_val, {ro_chars}});
            if (auto a = s; a.end({0x10, 1, 2, 0x1e, 0, 0x0e, 0x02}))
                return finish(Entry::ParseGenericStringIgnore, {enum_val, {str, i32}});
            if (auto a = s; a.take({0x10, 1, 2, 0x1e, 0}) && enum_parse_detail::char_ro_span(a) && a.end({0x02}))
                return finish(Entry::ParseGenericSpanIgnore, {enum_val, {ro_chars, i32}});
            return false;
        }
        if (name == "TryParse") {
            if (auto a = s; a.end({0x10, 1, 2, 0x02, 0x0e, 0x10, 0x1e, 0}))
                return finish(Entry::TryParseGenericString, {i32, {str, enum_out}});
            if (auto a = s; a.take({0x10, 1, 2, 0x02}) && enum_parse_detail::char_ro_span(a) && a.end({0x10, 0x1e, 0}))
                return finish(Entry::TryParseGenericSpan, {i32, {ro_chars, enum_out}});
            if (auto a = s; a.end({0x10, 1, 3, 0x02, 0x0e, 0x02, 0x10, 0x1e, 0}))
                return finish(Entry::TryParseGenericStringIgnore, {i32, {str, i32, enum_out}});
            if (auto a = s; a.take({0x10, 1, 3, 0x02}) && enum_parse_detail::char_ro_span(a) && a.end({0x02, 0x10, 0x1e, 0}))
                return finish(Entry::TryParseGenericSpanIgnore, {i32, {ro_chars, i32, enum_out}});
            return false;
        }
        if (name == "IsDefined" && s.end({0x10, 1, 1, 0x02, 0x1e, 0}))
            return finish(Entry::IsDefinedGeneric, {i32, {enum_val}});
        if (name == "GetName" && s.end({0x10, 1, 1, 0x0e, 0x1e, 0}))
            return finish(Entry::GetNameGeneric, {str, {enum_val}});
        if (name == "GetNames" && s.end({0x10, 1, 0, 0x1d, 0x0e}))
            return finish(Entry::GetNamesGeneric, {str_array, {}});
        if (name == "GetValues" && s.end({0x10, 1, 0, 0x1d, 0x1e, 0}))
            return finish(Entry::GetValuesGeneric, {enum_arr, {}});
        if (name == "GetValuesAsUnderlyingType" && s.take({0x10, 1, 0}) &&
            enum_parse_detail::named_type(s, "Array") && s.end())
            return finish(Entry::GetValuesUnderlyingGeneric, {sys_array, {}});
        return false;
    }

    // Non-generic System.Enum methods.
    constexpr Type obj_out{Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Object)};
    if (name == "Parse") {
        if (auto a = s; a.take({0, 2, 0x1c}) && enum_parse_detail::named_type(a, "Type") && a.end({0x0e}))
            return finish(Entry::ParseTypeString, {obj, {rtype, str}});
        if (auto a = s; a.take({0, 2, 0x1c}) && enum_parse_detail::named_type(a, "Type") &&
            enum_parse_detail::char_ro_span(a) && a.end())
            return finish(Entry::ParseTypeSpan, {obj, {rtype, ro_chars}});
        if (auto a = s; a.take({0, 3, 0x1c}) && enum_parse_detail::named_type(a, "Type") && a.end({0x0e, 0x02}))
            return finish(Entry::ParseTypeStringIgnore, {obj, {rtype, str, i32}});
        if (auto a = s; a.take({0, 3, 0x1c}) && enum_parse_detail::named_type(a, "Type") &&
            enum_parse_detail::char_ro_span(a) && a.end({0x02}))
            return finish(Entry::ParseTypeSpanIgnore, {obj, {rtype, ro_chars, i32}});
        return false;
    }
    if (name == "TryParse") {
        if (auto a = s; a.take({0, 3, 0x02}) && enum_parse_detail::named_type(a, "Type") && a.end({0x0e, 0x10, 0x1c}))
            return finish(Entry::TryParseTypeString, {i32, {rtype, str, obj_out}});
        if (auto a = s; a.take({0, 3, 0x02}) && enum_parse_detail::named_type(a, "Type") &&
            enum_parse_detail::char_ro_span(a) && a.end({0x10, 0x1c}))
            return finish(Entry::TryParseTypeSpan, {i32, {rtype, ro_chars, obj_out}});
        if (auto a = s; a.take({0, 4, 0x02}) && enum_parse_detail::named_type(a, "Type") && a.end({0x0e, 0x02, 0x10, 0x1c}))
            return finish(Entry::TryParseTypeStringIgnore, {i32, {rtype, str, i32, obj_out}});
        if (auto a = s; a.take({0, 4, 0x02}) && enum_parse_detail::named_type(a, "Type") &&
            enum_parse_detail::char_ro_span(a) && a.end({0x02, 0x10, 0x1c}))
            return finish(Entry::TryParseTypeSpanIgnore, {i32, {rtype, ro_chars, i32, obj_out}});
        return false;
    }
    if (name == "IsDefined" && s.take({0, 2, 0x02}) && enum_parse_detail::named_type(s, "Type") && s.end({0x1c}))
        return finish(Entry::IsDefinedType, {i32, {rtype, obj}});
    if (name == "GetName" && s.take({0, 2, 0x0e}) && enum_parse_detail::named_type(s, "Type") && s.end({0x1c}))
        return finish(Entry::GetNameType, {str, {rtype, obj}});
    if (name == "GetNames" && s.take({0, 1, 0x1d, 0x0e}) && enum_parse_detail::named_type(s, "Type") && s.end())
        return finish(Entry::GetNamesType, {str_array, {rtype}});
    if (name == "GetValues" && s.take({0, 1}) && enum_parse_detail::named_type(s, "Array") &&
        enum_parse_detail::named_type(s, "Type") && s.end())
        return finish(Entry::GetValuesType, {sys_array, {rtype}});
    if (name == "GetValuesAsUnderlyingType" && s.take({0, 1}) && enum_parse_detail::named_type(s, "Array") &&
        enum_parse_detail::named_type(s, "Type") && s.end())
        return finish(Entry::GetValuesUnderlyingType, {sys_array, {rtype}});
    if (name == "GetUnderlyingType" && s.take({0, 1}) && enum_parse_detail::named_type(s, "Type") &&
        enum_parse_detail::named_type(s, "Type") && s.end())
        return finish(Entry::GetUnderlyingType, {rtype, {rtype}});
    if (name == "HasFlag" && s.take({0x20, 1, 0x02}) && enum_parse_detail::named_type(s, "Enum") && s.end())
        return finish(Entry::HasFlag, {i32, {obj}, true}, obj);
    return false;
}

struct LinkedEnumParse::Graph final {
    const Module& core;
    uint32_t declaration = 0;
    Request request{};
    size_t decoded_bytes = 0;

    // CoreLib TypeDef tokens resolved by full name at bind time.
    std::map<std::string, uint32_t> type_by_name;
    std::map<uint32_t, std::string> name_by_type;
    std::map<uint32_t, uint32_t> type_cctor;      // TypeDef -> .cctor MethodDef
    std::map<uint32_t, uint32_t> field_owner;     // FieldDef -> TypeDef
    std::map<uint32_t, std::string> field_name;   // FieldDef -> name
    std::map<uint32_t, uint32_t> field_rva_off;   // FieldDef -> file offset in CoreLib PE
    // (owner TypeDef, decl MethodDef) -> impl MethodDef from CoreLib MethodImpl table.
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> method_impls;
    // Key primitive TypeDefs in CoreLib indexed by ECMA element tag 0x02..0x0e, 0x18, 0x19, 0x1c.
    std::map<uint8_t, uint32_t> prim_type_def;
    std::map<uint32_t, uint8_t> prim_elem_by_def;

    // Key CoreLib TypeDefs cached for fast runtime checks.
    uint32_t t_enum = 0;
    uint32_t t_enum_info = 0;
    uint32_t t_runtime_type = 0;
    uint32_t t_type = 0;
    uint32_t t_object = 0;
    uint32_t t_string = 0;
    uint32_t t_array = 0;
    uint32_t t_value_type = 0;
    uint32_t t_flags_attr = 0;
    uint32_t t_box_cache = 0;
    uint32_t t_composite_cache = 0;
    uint32_t t_rt_cache = 0;
    uint32_t t_ro_span = 0;
    uint32_t t_span = 0;
    uint32_t t_runtime_type_handle = 0;
    uint32_t t_type_handle = 0;
    uint32_t t_qcall_type_handle = 0;
    uint32_t t_obj_handle_on_stack = 0;
    uint32_t t_iconvertible = 0;
    uint32_t t_attribute = 0;
    uint32_t t_serializable = 0;
    uint32_t t_com_import = 0;
    uint32_t t_runtime_module = 0;
    uint32_t t_arg_null_ex = 0;
    uint32_t t_arg_ex = 0;
    uint32_t t_overflow_ex = 0;
    uint32_t t_invalid_op_ex = 0;
    uint32_t t_invalid_cast_ex = 0;
    uint32_t t_index_oor_ex = 0;
    uint32_t t_arg_oor_ex = 0;
    uint32_t t_rank_ex = 0;
    uint32_t t_array_mismatch_ex = 0;
    uint32_t t_format_ex = 0;
    uint32_t t_exception = 0;
    uint32_t t_eq_comparer = 0;
    uint32_t t_gen_eq_comparer = 0;
    uint32_t t_obj_eq_comparer = 0;
    uint32_t t_str_eq_comparer = 0;
    uint32_t t_array_sort_helper2 = 0;
    uint32_t t_gen_sort_helper2 = 0;
    uint32_t t_array_sort_helper1 = 0;
    uint32_t t_gen_sort_helper1 = 0;

    mutable std::map<uint32_t, enum_parse_detail::DecodedMethod> decoded;

    const Method& method_def(uint32_t tok) const {
        const uint32_t rid = tok & enum_parse_detail::kMask;
        enum_parse_detail::require((tok >> 24) == 6u && rid && rid <= core.image.methods.size(),
                                   "invalid CoreLib MethodDef");
        const auto& m = core.image.methods[rid - 1];
        enum_parse_detail::require(m.token == tok, "corrupted CoreLib MethodDef");
        return m;
    }

    const enum_parse_detail::DecodedMethod& get_decoded(uint32_t tok) const {
        const auto it = decoded.find(tok);
        if (it != decoded.end()) return it->second;
        enum_parse_detail::require(decoded.size() < enum_parse_detail::kMaxDecodedMethods,
                                   "CoreLib decoded method limit");
        const auto& m = method_def(tok);
        auto dm = enum_parse_detail::decode_core_method(core, m);
        return decoded.emplace(tok, std::move(dm)).first->second;
    }

    uint32_t require_type(const char* full_name) const {
        const auto it = type_by_name.find(full_name);
        enum_parse_detail::require(it != type_by_name.end(), "missing required CoreLib type");
        return it->second;
    }

    std::string build_full_type_name(uint32_t rid) const {
        const auto& t = core.tables;
        const auto ns = t.string(t.get(2, rid, 2));
        const auto nm = t.string(t.get(2, rid, 1));
        std::string full;
        if (!ns.empty()) {
            full.assign(ns);
            full.push_back('.');
        }
        full.append(nm);
        return full;
    }

    // Resolve TypeDef full name including nested enclosing types (Outer+Inner).
    void index_metadata() {
        const auto& t = core.tables;
        const uint32_t td_count = t.count(2);
        std::map<uint32_t, uint32_t> enclosing;
        for (uint32_t i = 1; i <= t.count(41); ++i) {
            const uint32_t nested = t.get(41, i, 0);
            const uint32_t enc = t.get(41, i, 1);
            enclosing[nested] = enc;
        }
        for (uint32_t rid = 1; rid <= td_count; ++rid) {
            std::vector<uint32_t> chain;
            uint32_t cur = rid;
            for (int guard = 0; guard < 16; ++guard) {
                chain.push_back(cur);
                const auto it = enclosing.find(cur);
                if (it == enclosing.end()) break;
                cur = it->second;
            }
            std::string full = build_full_type_name(chain.back());
            for (size_t k = chain.size() - 1; k > 0; --k) {
                full.push_back('+');
                full.append(t.string(t.get(2, chain[k - 1], 1)));
            }
            const uint32_t tok = 0x02000000u | rid;
            type_by_name[full] = tok;
            name_by_type[tok] = full;

            // Index fields and .cctor belonging to this TypeDef.
            const uint32_t f_start = t.get(2, rid, 4);
            const uint32_t f_end = rid == td_count ? t.count(4) + 1 : t.get(2, rid + 1, 4);
            for (uint32_t f = f_start; f < f_end; ++f) {
                const uint32_t ftok = 0x04000000u | f;
                field_owner[ftok] = tok;
                field_name[ftok] = std::string(t.string(t.get(4, f, 1)));
            }
            const uint32_t m_start = t.get(2, rid, 5);
            const uint32_t m_end = rid == td_count ? t.count(6) + 1 : t.get(2, rid + 1, 5);
            for (uint32_t mr = m_start; mr < m_end; ++mr) {
                const auto& m = core.image.methods[mr - 1];
                if (m.name == ".cctor") type_cctor[tok] = m.token;
            }
        }

        // Index FieldRVA table (table 29) -> PE file offset.
        for (uint32_t i = 1; i <= t.count(29); ++i) {
            const uint32_t rva = t.get(29, i, 0);
            const uint32_t frid = t.get(29, i, 1);
            if (!rva || !frid) continue;
            const auto range = core.pe.map_payload_rva(rva, t.offset(29, i, 0), "invalid enum RVA");
            field_rva_off[0x04000000u | frid] = static_cast<uint32_t>(range.offset);
        }

        // Index MethodImpl table (table 25): (Class TypeDef, Decl MethodDef/MemberRef->MethodDef) -> Body MethodDef.
        for (uint32_t i = 1; i <= t.count(25); ++i) {
            const uint32_t cls_rid = t.get(25, i, 0);
            const uint32_t body_coded = t.get(25, i, 1);
            const uint32_t decl_coded = t.get(25, i, 2);
            if ((body_coded & 1u) != 0) continue; // body must be MethodDef
            const uint32_t body_tok = 0x06000000u | (body_coded >> 1);
            uint32_t decl_tok = 0;
            if ((decl_coded & 1u) == 0) {
                decl_tok = 0x06000000u | (decl_coded >> 1);
            } else {
                const uint32_t mr_rid = decl_coded >> 1;
                decl_tok = resolve_member_ref_to_method_def(0x0a000000u | mr_rid);
            }
            if (decl_tok) {
                method_impls[{0x02000000u | cls_rid, decl_tok}] = body_tok;
            }
        }

        // Primitive element tags <-> CoreLib TypeDefs.
        const std::pair<uint8_t, const char*> prims[] = {
            {uint8_t{0x02}, "System.Boolean"}, {uint8_t{0x03}, "System.Char"},   {uint8_t{0x04}, "System.SByte"},
            {uint8_t{0x05}, "System.Byte"},    {uint8_t{0x06}, "System.Int16"},  {uint8_t{0x07}, "System.UInt16"},
            {uint8_t{0x08}, "System.Int32"},   {uint8_t{0x09}, "System.UInt32"}, {uint8_t{0x0a}, "System.Int64"},
            {uint8_t{0x0b}, "System.UInt64"},  {uint8_t{0x0c}, "System.Single"}, {uint8_t{0x0d}, "System.Double"},
            {uint8_t{0x0e}, "System.String"},  {uint8_t{0x18}, "System.IntPtr"}, {uint8_t{0x19}, "System.UIntPtr"},
            {uint8_t{0x1c}, "System.Object"},
        };
        for (const auto& [tag, nm] : prims) {
            const uint32_t def = require_type(nm);
            prim_type_def[tag] = def;
            prim_elem_by_def[def] = tag;
        }

        t_enum = require_type("System.Enum");
        t_enum_info = require_type("System.Enum+EnumInfo`1");
        t_runtime_type = require_type("System.RuntimeType");
        t_type = require_type("System.Type");
        t_object = prim_type_def[0x1c];
        t_string = prim_type_def[0x0e];
        t_array = require_type("System.Array");
        t_value_type = require_type("System.ValueType");
        t_flags_attr = require_type("System.FlagsAttribute");
        t_box_cache = require_type("System.RuntimeType+BoxCache");
        t_composite_cache = require_type("System.RuntimeType+CompositeCacheEntry");
        t_rt_cache = require_type("System.RuntimeType+RuntimeTypeCache");
        t_ro_span = require_type("System.ReadOnlySpan`1");
        t_span = require_type("System.Span`1");
        t_runtime_type_handle = require_type("System.RuntimeTypeHandle");
        t_type_handle = require_type("System.Runtime.CompilerServices.TypeHandle");
        t_qcall_type_handle = require_type("System.Runtime.CompilerServices.QCallTypeHandle");
        t_obj_handle_on_stack = require_type("System.Runtime.CompilerServices.ObjectHandleOnStack");
        t_iconvertible = require_type("System.IConvertible");
        t_attribute = require_type("System.Attribute");
        t_serializable = require_type("System.SerializableAttribute");
        t_com_import = require_type("System.Runtime.InteropServices.ComImportAttribute");
        t_runtime_module = require_type("System.Reflection.RuntimeModule");
        t_arg_null_ex = require_type("System.ArgumentNullException");
        t_arg_ex = require_type("System.ArgumentException");
        t_overflow_ex = require_type("System.OverflowException");
        t_invalid_op_ex = require_type("System.InvalidOperationException");
        t_invalid_cast_ex = require_type("System.InvalidCastException");
        t_index_oor_ex = require_type("System.IndexOutOfRangeException");
        t_arg_oor_ex = require_type("System.ArgumentOutOfRangeException");
        t_rank_ex = require_type("System.RankException");
        t_array_mismatch_ex = require_type("System.ArrayTypeMismatchException");
        t_format_ex = require_type("System.FormatException");
        t_exception = require_type("System.Exception");
        t_eq_comparer = require_type("System.Collections.Generic.EqualityComparer`1");
        t_gen_eq_comparer = require_type("System.Collections.Generic.GenericEqualityComparer`1");
        t_obj_eq_comparer = require_type("System.Collections.Generic.ObjectEqualityComparer`1");
        t_str_eq_comparer = require_type("System.Collections.Generic.StringEqualityComparer");
        t_array_sort_helper2 = require_type("System.Collections.Generic.ArraySortHelper`2");
        t_gen_sort_helper2 = require_type("System.Collections.Generic.GenericArraySortHelper`2");
        t_array_sort_helper1 = require_type("System.Collections.Generic.ArraySortHelper`1");
        t_gen_sort_helper1 = require_type("System.Collections.Generic.GenericArraySortHelper`1");
    }

    uint32_t find_method_on_type(uint32_t owner_def, std::string_view name,
                                 const uint8_t* sig_data, size_t sig_size) const {
        const auto& t = core.tables;
        const uint32_t rid = owner_def & enum_parse_detail::kMask;
        if ((owner_def >> 24) != 2u || !rid || rid > t.count(2)) return 0;
        const uint32_t first = t.get(2, rid, 5);
        const uint32_t end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
        for (uint32_t i = first; i < end; ++i) {
            const auto& m = core.image.methods[i - 1];
            if (m.name != name) continue;
            if (sig_data != nullptr) {
                if (m.signature_size != sig_size ||
                    !std::equal(sig_data, sig_data + sig_size, core.image.bytes.data() + m.signature_offset))
                    continue;
            }
            return m.token;
        }
        return 0;
    }

    uint32_t resolve_member_ref_to_method_def(uint32_t mr_tok) const {
        const auto& t = core.tables;
        const uint32_t rid = mr_tok & enum_parse_detail::kMask;
        if ((mr_tok >> 24) != 10u || !rid || rid > t.count(10)) return 0;
        const uint32_t parent = t.get(10, rid, 0);
        const auto name = t.string(t.get(10, rid, 1));
        const auto sig = t.blob(t.get(10, rid, 2));
        uint32_t owner_def = 0;
        if ((parent & 7u) == 0u) {
            owner_def = 0x02000000u | (parent >> 3);
        } else if ((parent & 7u) == 4u) {
            const uint32_t spec_rid = parent >> 3;
            if (!spec_rid || spec_rid > t.count(27)) return 0;
            const auto sb = t.blob(t.get(27, spec_rid, 0));
            size_t pos = 0;
            const uint8_t* ptr = core.image.bytes.data() + sb.offset;
            if (pos < sb.size && ptr[pos] == 0x15u) {
                ++pos;
                if (pos < sb.size && (ptr[pos] == 0x11u || ptr[pos] == 0x12u)) {
                    ++pos;
                    owner_def = enum_parse_detail::decode_typedef_or_ref(
                        enum_parse_detail::read_compressed_u32(ptr, sb.size, pos));
                }
            }
        }
        if ((owner_def >> 24) != 2u) return 0;
        return find_method_on_type(owner_def, name, core.image.bytes.data() + sig.offset, sig.size);
    }

    uint32_t resolve_member_ref_to_field_def(uint32_t mr_tok) const {
        const auto& t = core.tables;
        const uint32_t rid = mr_tok & enum_parse_detail::kMask;
        if ((mr_tok >> 24) != 10u || !rid || rid > t.count(10)) return 0;
        const uint32_t parent = t.get(10, rid, 0);
        const auto name = t.string(t.get(10, rid, 1));
        uint32_t owner_def = 0;
        if ((parent & 7u) == 0u) {
            owner_def = 0x02000000u | (parent >> 3);
        } else if ((parent & 7u) == 4u) {
            const uint32_t spec_rid = parent >> 3;
            if (!spec_rid || spec_rid > t.count(27)) return 0;
            const auto sb = t.blob(t.get(27, spec_rid, 0));
            size_t pos = 0;
            const uint8_t* ptr = core.image.bytes.data() + sb.offset;
            if (pos < sb.size && ptr[pos] == 0x15u) {
                ++pos;
                if (pos < sb.size && (ptr[pos] == 0x11u || ptr[pos] == 0x12u)) {
                    ++pos;
                    owner_def = enum_parse_detail::decode_typedef_or_ref(
                        enum_parse_detail::read_compressed_u32(ptr, sb.size, pos));
                }
            }
        }
        if ((owner_def >> 24) != 2u) return 0;
        const uint32_t orid = owner_def & enum_parse_detail::kMask;
        const uint32_t first = t.get(2, orid, 4);
        const uint32_t end = orid == t.count(2) ? t.count(4) + 1 : t.get(2, orid + 1, 4);
        for (uint32_t f = first; f < end; ++f) {
            if (t.string(t.get(4, f, 1)) == name) return 0x04000000u | f;
        }
        return 0;
    }

    enum_parse_detail::TypeArg parse_type_blob(const uint8_t* data, size_t size, size_t& pos,
                                               const enum_parse_detail::TypeContext& ctx) const {
        using namespace enum_parse_detail;
        while (pos < size && (data[pos] == 0x1fu || data[pos] == 0x20u)) {
            ++pos;
            (void)read_compressed_u32(data, size, pos);
        }
        require(pos < size, "truncated CoreLib type signature");
        const uint8_t b = data[pos++];
        TypeArg out{};
        if (b >= 0x02u && b <= 0x0eu) {
            out.elem = b;
            out.type_token = prim_type_def.at(b);
            out.width = tag_width(b);
            return out;
        }
        if (b == 0x18u || b == 0x19u || b == 0x1cu) {
            out.elem = b;
            out.type_token = prim_type_def.at(b);
            out.width = tag_width(b);
            return out;
        }
        if (b == 0x13u) { // VAR (!n)
            const uint32_t idx = read_compressed_u32(data, size, pos);
            require(idx < ctx.type_args.size(), "CoreLib VAR index out of range");
            return ctx.type_args[idx];
        }
        if (b == 0x1eu) { // MVAR (!!n)
            const uint32_t idx = read_compressed_u32(data, size, pos);
            require(idx < ctx.method_args.size(), "CoreLib MVAR index out of range");
            return ctx.method_args[idx];
        }
        if (b == 0x11u || b == 0x12u) {
            const uint32_t tok = decode_typedef_or_ref(read_compressed_u32(data, size, pos));
            out.elem = b;
            out.type_token = tok;
            const auto pit = prim_elem_by_def.find(tok);
            if (pit != prim_elem_by_def.end()) {
                out.elem = pit->second;
                out.width = tag_width(pit->second);
            }
            return out;
        }
        if (b == 0x1du) { // SZARRAY
            auto elem_t = parse_type_blob(data, size, pos, ctx);
            out.elem = 0x1du;
            out.is_array = true;
            out.array_elem = elem_t.elem;
            out.array_type_token = elem_t.type_token;
            out.array_enum_token = elem_t.enum_token;
            out.type_token = t_array;
            out.width = 0;
            return out;
        }
        if (b == 0x15u) { // GENERICINST
            require(pos < size, "truncated GenericInst");
            const uint8_t kind = data[pos++];
            const uint32_t def = decode_typedef_or_ref(read_compressed_u32(data, size, pos));
            const uint32_t arity = read_compressed_u32(data, size, pos);
            out.elem = kind;
            out.type_token = def;
            out.nested_args.reserve(arity);
            for (uint32_t i = 0; i < arity; ++i) {
                out.nested_args.push_back(parse_type_blob(data, size, pos, ctx));
            }
            return out;
        }
        if (b == 0x0fu || b == 0x10u) { // PTR / BYREF
            (void)parse_type_blob(data, size, pos, ctx);
            out.elem = 0x18u;
            out.width = 8;
            return out;
        }
        if (b == 0x1bu) { // FNPTR
            const uint8_t cc = data[pos++];
            (void)cc;
            const uint32_t pcount = read_compressed_u32(data, size, pos);
            (void)parse_type_blob(data, size, pos, ctx);
            for (uint32_t i = 0; i < pcount; ++i) (void)parse_type_blob(data, size, pos, ctx);
            out.elem = 0x18u;
            out.width = 8;
            return out;
        }
        out.elem = b;
        return out;
    }

    enum_parse_detail::TypeArg resolve_type_token(uint32_t tok,
                                                  const enum_parse_detail::TypeContext& ctx) const {
        using namespace enum_parse_detail;
        const uint32_t tbl = tok >> 24;
        const uint32_t rid = tok & kMask;
        if (tbl == 2u) {
            TypeArg out{};
            out.type_token = tok;
            const auto pit = prim_elem_by_def.find(tok);
            if (pit != prim_elem_by_def.end()) {
                out.elem = pit->second;
                out.width = tag_width(pit->second);
            } else {
                const uint32_t parent = core.tables.get(2, rid, 3);
                const auto base = 0x02000000u | (parent >> 2);
                out.elem = ((parent & 3u) == 0 && (base == t_value_type || base == t_enum)) ? 0x11u : 0x12u;
            }
            return out;
        }
        if (tbl == 27u) {
            require(rid && rid <= core.tables.count(27), "invalid CoreLib TypeSpec");
            const auto blob = core.tables.blob(core.tables.get(27, rid, 0));
            size_t pos = 0;
            return parse_type_blob(core.image.bytes.data() + blob.offset, blob.size, pos, ctx);
        }
        reject("unsupported CoreLib type token");
    }

    // Resolve call/newobj/callvirt operand (06 MethodDef, 0A MemberRef, 2B MethodSpec)
    // into (target MethodDef token, callee TypeContext).
    std::pair<uint32_t, enum_parse_detail::TypeContext> resolve_call_operand(
        uint32_t tok, const enum_parse_detail::TypeContext& caller_ctx) const {
        using namespace enum_parse_detail;
        const auto& t = core.tables;
        TypeContext callee_ctx{};
        uint32_t tbl = tok >> 24;
        uint32_t rid = tok & kMask;
        if (tbl == 43u) { // MethodSpec
            require(rid && rid <= t.count(43), "invalid CoreLib MethodSpec");
            const auto inst = t.blob(t.get(43, rid, 1));
            size_t pos = 0;
            const uint8_t* p = core.image.bytes.data() + inst.offset;
            require(pos < inst.size && p[pos++] == 0x0au, "invalid CoreLib MethodSpec blob");
            const uint32_t arity = read_compressed_u32(p, inst.size, pos);
            callee_ctx.method_args.reserve(arity);
            for (uint32_t i = 0; i < arity; ++i) {
                callee_ctx.method_args.push_back(parse_type_blob(p, inst.size, pos, caller_ctx));
            }
            const uint32_t coded = t.get(43, rid, 0);
            tok = ((coded & 1u) ? 0x0a000000u : 0x06000000u) | (coded >> 1);
            tbl = tok >> 24;
            rid = tok & kMask;
        }
        if (tbl == 10u) { // MemberRef
            require(rid && rid <= t.count(10), "invalid CoreLib MemberRef");
            const uint32_t parent = t.get(10, rid, 0);
            if ((parent & 7u) == 4u) {
                const uint32_t spec_tok = 0x1b000000u | (parent >> 3);
                const auto owner_ta = resolve_type_token(spec_tok, caller_ctx);
                callee_ctx.type_args = owner_ta.nested_args;
            }
            const uint32_t md = resolve_member_ref_to_method_def(tok);
            require(md != 0, "unresolved CoreLib MemberRef");
            return {md, std::move(callee_ctx)};
        }
        require(tbl == 6u, "invalid CoreLib call token");
        return {tok, std::move(callee_ctx)};
    }

    // Eagerly decode & validate entry + core System.Enum / RuntimeType / Number / MemoryExtensions methods
    // so any tampered CoreLib fails pre-execution with status 5.
    void validate_closure() {
        const auto& entry_m = method_def(declaration);
        enum_parse_detail::require(entry_m.rva != 0 && entry_m.il_size > 0 && !(entry_m.impl_flags & 0x1003u),
                                   "invalid System.Enum entry method");
        // Verify mandatory genuine VM P/Invoke/QCall boundary declarations.
        const auto check_qcall = [&](uint32_t owner_def, std::string_view name) {
            const auto& t = core.tables;
            const uint32_t orid = owner_def & enum_parse_detail::kMask;
            const uint32_t first = t.get(2, orid, 5);
            const uint32_t end = orid == t.count(2) ? t.count(6) + 1 : t.get(2, orid + 1, 5);
            bool found = false;
            for (uint32_t i = first; i < end; ++i) {
                const auto& m = core.image.methods[i - 1];
                if (m.name == name && m.rva == 0 && (m.flags & 0x2000u) != 0) {
                    found = true;
                    break;
                }
            }
            enum_parse_detail::require(found, "missing CoreLib Enum QCall boundary");
        };
        check_qcall(t_enum, "GetEnumValuesAndNames");
        check_qcall(t_box_cache, "GetBoxInfo");
        check_qcall(t_runtime_type_handle, "IsEquivalentTo");

        // Pre-decode target entry + reachable direct/static CoreLib methods up to budget.
        std::vector<uint32_t> queue;
        std::set<uint32_t> seen;
        auto enqueue = [&](uint32_t md) {
            if (!md || (md >> 24) != 6u || !seen.insert(md).second) return;
            const auto& m = method_def(md);
            if (!m.rva || !m.il_size || (m.impl_flags & 0x1003u)) return;
            queue.push_back(md);
        };
        enqueue(declaration);
        // Also eagerly validate core RuntimeType enum overrides and shared helpers.
        const std::pair<uint32_t, const char*> key_methods[] = {
            {t_enum, "GetEnumInfo"}, {t_enum, "ValidateRuntimeType"},
            {t_enum, "TryParseByValueOrName"}, {t_enum, "TryParseByName"},
            {t_enum, "InternalBoxEnum"}, {t_enum, "GetNameInlined"},
            {t_enum, "IsDefinedPrimitive"}, {t_enum, "FindDefinedIndex"},
            {t_enum, "GetNamesNoCopy"}, {t_enum, "GetValuesAsUnderlyingTypeNoCopy"},
            {t_enum_info, "Create"}, {t_enum_info, ".ctor"}, {t_enum_info, "CloneValues"},
            {t_runtime_type, "GetEnumName"}, {t_runtime_type, "GetEnumNames"},
            {t_runtime_type, "GetEnumValues"}, {t_runtime_type, "GetEnumValuesAsUnderlyingType"},
            {t_runtime_type, "IsEnumDefined"}, {t_runtime_type, "GetEnumUnderlyingType"},
            {t_runtime_type, "get_IsActualEnum"}, {t_runtime_type, "get_IsEnum"},
            {t_runtime_type, "Box"}, {t_box_cache, ".ctor"}, {t_box_cache, "Box"},
        };
        const auto& t = core.tables;
        for (const auto& [owner_def, mname] : key_methods) {
            const uint32_t orid = owner_def & enum_parse_detail::kMask;
            const uint32_t first = t.get(2, orid, 5);
            const uint32_t end = orid == t.count(2) ? t.count(6) + 1 : t.get(2, orid + 1, 5);
            bool found = false;
            for (uint32_t i = first; i < end; ++i) {
                if (core.image.methods[i - 1].name == mname) {
                    enqueue(0x06000000u | i);
                    found = true;
                }
            }
            enum_parse_detail::require(found, "missing required CoreLib Enum helper");
        }

        for (size_t qi = 0; qi < queue.size() && decoded.size() < 256u; ++qi) {
            const auto& dm = get_decoded(queue[qi]);
            decoded_bytes += dm.method->il_size;
            for (const auto& ins : dm.code) {
                if (ins.op != 0x28u && ins.op != 0x6fu && ins.op != 0x73u) continue;
                uint32_t callee = ins.operand;
                if ((callee >> 24) == 43u) {
                    const uint32_t mrid = callee & enum_parse_detail::kMask;
                    enum_parse_detail::require(mrid && mrid <= t.count(43), "bad MethodSpec in CoreLib");
                    const uint32_t coded = t.get(43, mrid, 0);
                    callee = ((coded & 1u) ? 0x0a000000u : 0x06000000u) | (coded >> 1);
                }
                if ((callee >> 24) == 10u) {
                    callee = resolve_member_ref_to_method_def(callee);
                }
                if ((callee >> 24) == 6u) {
                    const auto& cm = method_def(callee);
                    if (cm.type == "System.Enum" || cm.type == "System.Enum+EnumInfo`1" ||
                        cm.type == "System.Number" || cm.type == "System.MemoryExtensions" ||
                        cm.type == "System.Globalization.Ordinal" || cm.type == "System.SpanHelpers" ||
                        cm.type == "System.RuntimeType" || cm.type == "System.RuntimeType+BoxCache") {
                        enqueue(callee);
                    }
                }
            }
        }
    }

    Graph(const Module& c, uint32_t decl, const Request& req)
        : core(c), declaration(decl), request(req) {
        index_metadata();
        validate_closure();
    }
};

namespace enum_parse_detail {

constexpr uint32_t kCallerTypeBit = 0x80000000u;

inline bool is_caller_type(uint32_t tok) {
    return (tok & kCallerTypeBit) != 0;
}

inline uint32_t pack_caller_type(uint32_t caller_tok) {
    return kCallerTypeBit | (caller_tok & 0x7fffffffu);
}

inline uint32_t unpack_caller_type(uint32_t tok) {
    return tok & ~kCallerTypeBit;
}

enum class VTag : uint8_t {
    Null,
    I32,
    I64,
    String,
    RuntimeType,
    Obj,
    Box,
    Array,
    Span,
    Ptr,
    FnPtr,
};

enum class MemKind : uint8_t {
    Null,
    LocalSlot,
    BoxBytes,
    ArrayBytes,
    ArrayRefs,
    StringChars,
    HostCharSpan,
    RvaData,
    StackBytes,
    ObjField,
    StaticField,
    GenericStaticField,
    InlineSlot,
    RuntimeTypeCacheSlot, // m_cache field of RuntimeType (GCHandle nint)
    MethodTableExposedType, // MethodTableAuxiliaryData.ExposedClassObjectRaw
    OutSlot,              // root TryParse out parameter storage
};

struct PtrTarget {
    MemKind kind = MemKind::Null;
    uint32_t id = 0;         // obj/box/arr/str/stack/host-span id, frame index, or packed type_tok
    int64_t byte_off = 0;    // byte offset (or element index for ArrayRefs/InlineSlot)
    uint32_t extra = 0;      // slot index (LocalSlot) or FieldDef token
    uint32_t span_len = 0;   // byte count for Block16/64 or char count
    uint8_t elem_width = 1;
    std::string gkey;        // generic static field key when kind == GenericStaticField
};

struct Val {
    VTag tag = VTag::Null;
    uint64_t bits = 0;
    uint32_t extra = 0;      // length for Span
    uint32_t extra2 = 0;     // elem_tag | (width << 8) for Span
    PtrTarget ptr{};

    static Val null_val() { return {}; }
    static Val i32(uint32_t v) {
        Val r;
        r.tag = VTag::I32;
        r.bits = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v)));
        return r;
    }
    static Val i64(uint64_t v) { Val r; r.tag = VTag::I64; r.bits = v; return r; }
    static Val str(uint32_t id) { if (!id) return null_val(); Val r; r.tag = VTag::String; r.bits = id; return r; }
    static Val rtype(uint32_t tok) { if (!tok) return null_val(); Val r; r.tag = VTag::RuntimeType; r.bits = tok; return r; }
    static Val obj(uint32_t id) { if (!id) return null_val(); Val r; r.tag = VTag::Obj; r.bits = id; return r; }
    static Val box(uint32_t id) { if (!id) return null_val(); Val r; r.tag = VTag::Box; r.bits = id; return r; }
    static Val arr(uint32_t id) { if (!id) return null_val(); Val r; r.tag = VTag::Array; r.bits = id; return r; }
    static Val make_ptr(PtrTarget p) {
        Val r;
        r.tag = VTag::Ptr;
        r.bits = (p.kind == MemKind::Null ? 0ull : 1ull);
        r.ptr = std::move(p);
        return r;
    }
    static Val make_span(PtrTarget p, uint32_t len, uint8_t elem_tag, uint8_t width) {
        Val r;
        r.tag = VTag::Span;
        r.bits = 1ull;
        r.extra = len;
        r.extra2 = static_cast<uint32_t>(elem_tag) | (static_cast<uint32_t>(width) << 8);
        r.ptr = std::move(p);
        r.ptr.elem_width = width ? width : 1u;
        return r;
    }

    bool is_null() const {
        if (tag == VTag::Null) return true;
        if (tag == VTag::Ptr) return ptr.kind == MemKind::Null;
        if (tag == VTag::String || tag == VTag::RuntimeType || tag == VTag::Obj ||
            tag == VTag::Box || tag == VTag::Array) return bits == 0;
        return false;
    }
    bool truthy() const {
        if (tag == VTag::Null) return false;
        if (tag == VTag::I32) return static_cast<uint32_t>(bits) != 0;
        if (tag == VTag::I64 || tag == VTag::FnPtr) return bits != 0;
        if (tag == VTag::Ptr) return ptr.kind != MemKind::Null;
        if (tag == VTag::Span) return true;
        return bits != 0;
    }
    int32_t as_i32() const { return static_cast<int32_t>(static_cast<uint32_t>(bits)); }
    uint32_t as_u32() const { return static_cast<uint32_t>(bits); }
    int64_t as_i64() const {
        if (tag == VTag::I32) return static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(bits)));
        return static_cast<int64_t>(bits);
    }
    uint64_t as_u64() const {
        if (tag == VTag::I32) return static_cast<uint64_t>(static_cast<uint32_t>(bits));
        return bits;
    }
};

struct MethodTableDesc {
    uint32_t type_tok = 0;       // packed caller token or CoreLib TypeDef (or t_array if is_array)
    bool is_array = false;
    uint32_t array_elem_tok = 0; // element type_tok when is_array
    uint8_t elem_tag = 0;        // 2..11 for primitive/enum or array element
    uint8_t elem_width = 0;      // 1, 2, 4, 8
    bool is_value_type = false;
    bool is_primitive = false;   // true for primitives AND enums (CoreCLR contract)
    bool contains_gc = false;
    uint64_t parent_mt = 0;      // 8-byte aligned MT address of parent
    uint64_t elem_mt = 0;        // 8-byte aligned MT address of element (when is_array)
};

struct HeapObj {
    uint32_t type_def = 0;
    bool is_struct = false;
    std::vector<TypeArg> type_args;
    std::map<uint32_t, Val> fields;
    std::vector<Val> inline_elems;
    uint32_t owner_type_tok = 0;
    std::set<uint32_t> type_set;
};

struct HeapBox {
    uint32_t type_tok = 0;
    uint8_t elem_tag = 0;
    uint64_t raw_bits = 0;
};

struct HeapArray {
    uint32_t elem_type_tok = 0;
    uint32_t enum_token = 0;
    uint8_t elem_tag = 0;
    uint8_t elem_width = 0;
    uint32_t length = 0;
    bool is_ref = false;
    std::vector<uint8_t> bytes;
    std::vector<Val> refs;
};

struct GcHandleEntry {
    Val target{};
    bool weak = false;
};

}  // namespace enum_parse_detail

struct LinkedEnumParse::Cache::State final {
    std::map<uint32_t, enum_parse_detail::Val> statics;
    std::set<uint32_t> cctor_started;
    std::map<std::pair<uint32_t, std::string>, enum_parse_detail::Val> generic_statics;
    std::set<std::pair<uint32_t, std::string>> generic_cctor_started;
    // RuntimeType.m_cache field (stores GCHandle IntPtr) per packed RuntimeType token.
    std::map<uint32_t, enum_parse_detail::Val> rt_cache_handle;
    // GCHandle table (1-based handle id * 8 -> GcHandleEntry).
    std::vector<enum_parse_detail::GcHandleEntry> gc_handles;
    // Canonical MethodTable descriptors (1-based id * 8 = 64-bit aligned native address, bit 1 == 0).
    std::vector<enum_parse_detail::MethodTableDesc> method_tables;
    std::map<std::tuple<uint32_t, bool, uint32_t, uint8_t>, uint64_t> mt_index;

    std::vector<enum_parse_detail::HeapObj> objs;
    std::vector<enum_parse_detail::HeapBox> boxes;
    std::vector<enum_parse_detail::HeapArray> arrays;
    std::map<uint32_t, uint32_t> core_strings;
    std::map<uint32_t, LinkedEnumParse::EnumMeta> enum_meta_cache;
    uint32_t caller_module_obj = 0;
    uint32_t core_module_obj = 0;
};

void LinkedEnumParse::Cache::clear_weak() {
    if (!state) return;
    // Mirror CoreCLR weak GCHandle collection: retain the GCHandle slot, clear weak targets.
    for (auto& h : state->gc_handles) {
        if (h.weak) h.target = enum_parse_detail::Val::null_val();
    }
    state->enum_meta_cache.clear();
}

namespace enum_parse_detail {

struct ManagedThrow {
    uint32_t ex_obj_id = 0;
    const Method* throw_method = nullptr;
    uint32_t throw_il = 0;
};

struct Frame {
    const DecodedMethod* dm = nullptr;
    TypeContext ctx{};
    std::vector<Val> args;
    std::vector<Val> locals;
    std::vector<Val> stack;
    uint32_t pc = 0;
};

class Runner final {
public:
    const LinkedEnumParse::Graph& g;
    StringPool& strings;
    Chars& chars;
    LinkedEnumParse::Cache::State& st;
    uint64_t& budget;
    uint32_t max_depth;
    const LinkedEnumParse::Trace& trace;
    const LinkedEnumParse::Resource& resource;
    const LinkedEnumParse::EnumResolver& enum_resolver;
    const LinkedEnumParse::TypeNameResolver& type_name_resolver;
    const LinkedEnumParse::HasFlagsResolver& has_flags_resolver;

    std::vector<Frame> frames;
    std::vector<std::vector<uint8_t>> stack_blocks;
    std::vector<std::u16string_view> host_spans;
    std::map<uint32_t, LinkedEnumParse::EnumMeta> local_meta;
    std::map<uint32_t, uint8_t> caller_enum_tag;
    std::vector<ManagedThrow> active_exceptions;
    std::vector<Val> out_slots;

    Runner(const LinkedEnumParse::Graph& graph, StringPool& s, Chars& c,
           LinkedEnumParse::Cache::State& cache_state, uint64_t& fuel, uint32_t depth,
           const LinkedEnumParse::Trace& tr, const LinkedEnumParse::Resource& res,
           const LinkedEnumParse::EnumResolver& er, const LinkedEnumParse::TypeNameResolver& tnr,
           const LinkedEnumParse::HasFlagsResolver& hfr)
        : g(graph), strings(s), chars(c), st(cache_state), budget(fuel), max_depth(depth),
          trace(tr), resource(res), enum_resolver(er), type_name_resolver(tnr),
          has_flags_resolver(hfr) {}

    [[noreturn]] void fail_vm(int32_t status, const char* reason) const {
        const Method* m = frames.empty() ? &g.method_def(g.declaration) : frames.back().dm->method;
        const uint32_t il = frames.empty() ? 0u :
            (frames.back().pc < frames.back().dm->code.size() ? frames.back().dm->code[frames.back().pc].il : 0u);
        throw ir::Error{status, m->token, il, reason, &g.core.image};
    }

    void check_vm(bool ok, const char* reason = "invalid System.Enum CoreLib execution state") const {
        if (!ok) fail_vm(3, reason);
    }

    void charge(uint64_t cost = 1) {
        if (budget < cost) fail_vm(7, "System.Enum CoreLib fuel limit");
        budget -= cost;
    }

    void emit_event(const Method& caller, const DecodedIns& ins, const Method& callee, const char* ev) const {
        if (!trace) return;
        Instruction edge{};
        edge.il = ins.il;
        edge.op = ins.op;
        edge.operand = ins.operand;
        edge.constraint = 0;
        trace(caller, edge, callee, ev);
    }

    void emit_throw(const Method& caller, const DecodedIns& ins) const {
        if (!trace) return;
        Instruction edge{};
        edge.il = ins.il;
        edge.op = 0x7au;
        edge.operand = 0;
        trace(caller, edge, caller, "throw");
    }

    uint32_t alloc_obj(uint32_t type_def, bool is_struct = false, std::vector<TypeArg> targs = {}) {
        if (st.objs.size() >= kMaxHeapObjects) fail_vm(7, "CoreLib object limit");
        HeapObj o{};
        o.type_def = type_def;
        o.is_struct = is_struct;
        o.type_args = std::move(targs);
        st.objs.push_back(std::move(o));
        return static_cast<uint32_t>(st.objs.size());
    }

    uint32_t clone_struct_obj(uint32_t id) {
        check_vm(id && id <= st.objs.size(), "invalid struct object id");
        if (st.objs.size() >= kMaxHeapObjects) fail_vm(7, "CoreLib struct clone limit");
        HeapObj copy = st.objs[id - 1];
        st.objs.push_back(std::move(copy));
        return static_cast<uint32_t>(st.objs.size());
    }

    Val copy_if_struct(const Val& v) {
        if (v.tag == VTag::Obj && v.bits && v.bits <= st.objs.size() && st.objs[v.bits - 1].is_struct) {
            return Val::obj(clone_struct_obj(static_cast<uint32_t>(v.bits)));
        }
        return v;
    }

    uint32_t alloc_box(uint32_t type_tok, uint8_t elem_tag, uint64_t raw_bits) {
        if (st.boxes.size() >= kMaxBoxes) fail_vm(7, "CoreLib box limit");
        st.boxes.push_back({type_tok, elem_tag, raw_bits});
        return static_cast<uint32_t>(st.boxes.size());
    }

    uint32_t alloc_array(uint32_t elem_type_tok, uint32_t enum_token, uint8_t elem_tag,
                         uint32_t len, bool is_ref) {
        if (st.arrays.size() >= kMaxArrays) fail_vm(7, "CoreLib array limit");
        HeapArray a{};
        a.elem_type_tok = elem_type_tok;
        a.enum_token = enum_token;
        a.elem_tag = elem_tag;
        a.length = len;
        a.is_ref = is_ref;
        if (is_ref) {
            if (len > 1048576u) fail_vm(7, "CoreLib ref array length limit");
            a.elem_width = 8;
            a.refs.assign(len, Val::null_val());
        } else {
            a.elem_width = tag_width(elem_tag);
            check_vm(a.elem_width > 0, "invalid CoreLib value array element width");
            const uint64_t total = static_cast<uint64_t>(len) * a.elem_width;
            if (total > kMaxArrayBytes) fail_vm(7, "CoreLib value array byte limit");
            a.bytes.assign(static_cast<size_t>(total), 0u);
        }
        st.arrays.push_back(std::move(a));
        return static_cast<uint32_t>(st.arrays.size());
    }

    uint32_t alloc_stack_block(uint32_t byte_len) {
        if (stack_blocks.size() >= kMaxStackBlocks || byte_len > 65536u)
            fail_vm(7, "CoreLib localloc limit");
        stack_blocks.emplace_back(byte_len, uint8_t{});
        return static_cast<uint32_t>(stack_blocks.size());
    }

    uint32_t core_us_string(uint32_t us_token) {
        const auto it = st.core_strings.find(us_token);
        if (it != st.core_strings.end()) return it->second;
        const auto text = metadata::UserStringHeap(g.core.pe).read_with_control_flags(us_token, 0, 65536);
        const uint32_t id = strings.create(text);
        st.core_strings[us_token] = id;
        return id;
    }

    uint8_t get_caller_enum_tag(uint32_t packed_tok) {
        if (!is_caller_type(packed_tok)) return 0;
        const uint32_t raw = unpack_caller_type(packed_tok);
        const auto it = caller_enum_tag.find(raw);
        if (it != caller_enum_tag.end()) return it->second;
        LinkedEnumParse::EnumMeta meta{};
        if (enum_resolver(raw, false, meta) && meta.tag >= 4u && meta.tag <= 11u) {
            caller_enum_tag[raw] = meta.tag;
            if (!local_meta.count(raw)) local_meta[raw] = std::move(meta);
            return caller_enum_tag[raw];
        }
        caller_enum_tag[raw] = 0;
        return 0;
    }

    const LinkedEnumParse::EnumMeta& get_caller_enum_meta(uint32_t packed_tok, bool need_names) {
        check_vm(is_caller_type(packed_tok), "expected caller enum type");
        const uint32_t raw = unpack_caller_type(packed_tok);
        auto it = local_meta.find(raw);
        if (it != local_meta.end() && (!need_names || !it->second.name_ids.empty() || it->second.values.empty()))
            return it->second;
        auto cit = st.enum_meta_cache.find(raw);
        if (cit != st.enum_meta_cache.end() &&
            (!need_names || !cit->second.name_ids.empty() || cit->second.values.empty())) {
            local_meta[raw] = cit->second;
            return local_meta[raw];
        }
        LinkedEnumParse::EnumMeta meta{};
        const bool ok = enum_resolver(raw, need_names, meta);
        check_vm(ok && meta.tag >= 4u && meta.tag <= 11u, "failed to read caller enum metadata");
        caller_enum_tag[raw] = meta.tag;
        st.enum_meta_cache[raw] = meta;
        local_meta[raw] = std::move(meta);
        return local_meta[raw];
    }

    uint8_t type_primitive_cor_elem(uint32_t packed_tok) {
        if (is_caller_type(packed_tok)) return get_caller_enum_tag(packed_tok);
        const auto it = g.prim_elem_by_def.find(packed_tok);
        return it == g.prim_elem_by_def.end() ? 0u : it->second;
    }

    // Obtain canonical 8-byte-aligned MethodTable address (id * 8) for a type or SZARRAY.
    uint64_t get_mt_addr(uint32_t type_tok, bool is_array = false,
                         uint32_t array_elem_tok = 0, uint8_t array_elem_tag = 0) {
        const auto key = std::make_tuple(type_tok, is_array, array_elem_tok, array_elem_tag);
        const auto it = st.mt_index.find(key);
        if (it != st.mt_index.end()) return it->second;

        MethodTableDesc d{};
        d.type_tok = type_tok;
        d.is_array = is_array;
        d.array_elem_tok = array_elem_tok;
        if (is_array) {
            d.elem_tag = array_elem_tag;
            d.elem_width = (array_elem_tag == 0x0eu || array_elem_tag == 0x1cu || array_elem_tag == 0)
                               ? 8u : tag_width(array_elem_tag);
            d.contains_gc = (array_elem_tag == 0x0eu || array_elem_tag == 0x1cu || array_elem_tag == 0);
            d.is_value_type = false;
            d.is_primitive = false;
        } else {
            const uint8_t et = type_primitive_cor_elem(type_tok);
            d.elem_tag = et;
            d.elem_width = tag_width(et);
            const bool is_enum = is_caller_type(type_tok) && et >= 4u && et <= 11u;
            const bool is_prim = !is_caller_type(type_tok) &&
                                 ((et >= 0x02u && et <= 0x0du) || et == 0x18u || et == 0x19u);
            d.is_value_type = is_enum || is_prim;
            d.is_primitive = is_enum || is_prim;
            d.contains_gc = false;
        }
        st.method_tables.push_back(d);
        const uint64_t addr = static_cast<uint64_t>(st.method_tables.size()) * 8ull;
        st.mt_index[key] = addr;

        // Populate parent_mt and elem_mt lazily after inserting into mt_index to avoid cycles.
        uint64_t parent = 0;
        uint64_t elem_mt = 0;
        if (is_array) {
            parent = get_mt_addr(g.t_array);
            elem_mt = get_mt_addr(array_elem_tok ? array_elem_tok : g.t_object);
        } else if (is_caller_type(type_tok)) {
            parent = get_caller_enum_tag(type_tok) ? get_mt_addr(g.t_enum) : get_mt_addr(g.t_object);
        } else if (type_tok == g.t_enum) {
            parent = get_mt_addr(g.t_value_type);
        } else if (type_tok == g.t_value_type || type_tok == g.t_array) {
            parent = get_mt_addr(g.t_object);
        } else if (type_tok != g.t_object) {
            parent = d.is_value_type ? get_mt_addr(g.t_value_type) : get_mt_addr(g.t_object);
        }
        auto& saved = st.method_tables[static_cast<size_t>(addr / 8ull) - 1];
        saved.parent_mt = parent;
        saved.elem_mt = elem_mt;
        return addr;
    }

    const MethodTableDesc& mt_from_addr(uint64_t addr) const {
        check_vm(addr != 0 && (addr % 8ull) == 0 && (addr / 8ull) <= st.method_tables.size(),
                 "invalid CoreLib MethodTable address");
        return st.method_tables[static_cast<size_t>(addr / 8ull) - 1];
    }

    uint64_t mt_addr_for_val(const Val& v) {
        if (v.tag == VTag::Array) {
            check_vm(v.bits && v.bits <= st.arrays.size(), "invalid array for GetMethodTable");
            const auto& a = st.arrays[static_cast<size_t>(v.bits) - 1];
            return get_mt_addr(g.t_array, true, a.elem_type_tok, a.elem_tag);
        }
        if (v.tag == VTag::Box) {
            check_vm(v.bits && v.bits <= st.boxes.size(), "invalid box for GetMethodTable");
            return get_mt_addr(st.boxes[static_cast<size_t>(v.bits) - 1].type_tok);
        }
        if (v.tag == VTag::String) return get_mt_addr(g.t_string);
        if (v.tag == VTag::RuntimeType) return get_mt_addr(g.t_runtime_type);
        if (v.tag == VTag::Obj) {
            check_vm(v.bits && v.bits <= st.objs.size(), "invalid obj for GetMethodTable");
            return get_mt_addr(st.objs[static_cast<size_t>(v.bits) - 1].type_def);
        }
        return get_mt_addr(g.t_object);
    }

    std::string encode_type_args(const std::vector<TypeArg>& args) const {
        std::string key;
        for (const auto& a : args) {
            key.push_back(static_cast<char>(a.elem));
            key.push_back(a.is_array ? 'A' : 'S');
            uint32_t tok = a.enum_token ? pack_caller_type(a.enum_token) : a.type_token;
            key.append(reinterpret_cast<const char*>(&tok), sizeof(tok));
            if (!a.nested_args.empty()) {
                key.push_back('<');
                key.append(encode_type_args(a.nested_args));
                key.push_back('>');
            }
        }
        return key;
    }

    Val& ref_slot(const PtrTarget& p) {
        if (p.kind == MemKind::LocalSlot) {
            check_vm(p.id < frames.size(), "stale local slot pointer");
            auto& f = frames[p.id];
            if (p.extra < f.args.size()) return f.args[p.extra];
            const uint32_t loc = p.extra - static_cast<uint32_t>(f.args.size());
            check_vm(loc < f.locals.size(), "local slot out of range");
            return f.locals[loc];
        }
        if (p.kind == MemKind::ObjField) {
            check_vm(p.id && p.id <= st.objs.size(), "invalid object field pointer");
            return st.objs[p.id - 1].fields[p.extra];
        }
        if (p.kind == MemKind::StaticField) {
            return st.statics[p.extra];
        }
        if (p.kind == MemKind::GenericStaticField) {
            return st.generic_statics[{p.extra, p.gkey}];
        }
        if (p.kind == MemKind::RuntimeTypeCacheSlot) {
            return st.rt_cache_handle.try_emplace(p.id, Val::i64(0)).first->second;
        }
        if (p.kind == MemKind::OutSlot) {
            check_vm(p.id < out_slots.size(), "out slot index out of range");
            return out_slots[p.id];
        }
        if (p.kind == MemKind::InlineSlot) {
            check_vm(p.id && p.id <= st.objs.size(), "invalid inline slot pointer");
            auto& elems = st.objs[p.id - 1].inline_elems;
            const size_t idx = static_cast<size_t>(p.byte_off);
            check_vm(p.byte_off >= 0 && idx < elems.size(), "inline slot out of range");
            return elems[idx];
        }
        fail_vm(3, "pointer does not reference a managed slot");
    }

    void read_bytes(const PtrTarget& p, uint8_t* dst, size_t len) {
        if (len == 0) return;
        check_vm(p.kind != MemKind::Null, "null pointer read");
        switch (p.kind) {
        case MemKind::ArrayBytes: {
            check_vm(p.id && p.id <= st.arrays.size(), "invalid array bytes id");
            const auto& a = st.arrays[p.id - 1];
            check_vm(!a.is_ref && p.byte_off >= 0 &&
                     static_cast<size_t>(p.byte_off) + len <= a.bytes.size(),
                     "array byte read out of bounds");
            std::memcpy(dst, a.bytes.data() + p.byte_off, len);
            return;
        }
        case MemKind::BoxBytes: {
            check_vm(p.id && p.id <= st.boxes.size(), "invalid box bytes id");
            uint8_t buf[8];
            write_u64_le(buf, st.boxes[p.id - 1].raw_bits);
            check_vm(p.byte_off >= 0 && static_cast<size_t>(p.byte_off) + len <= 8u,
                     "box byte read out of bounds");
            std::memcpy(dst, buf + p.byte_off, len);
            return;
        }
        case MemKind::LocalSlot:
        case MemKind::ObjField:
        case MemKind::StaticField:
        case MemKind::GenericStaticField:
        case MemKind::RuntimeTypeCacheSlot:
        case MemKind::OutSlot: {
            const Val& slot = ref_slot(p);
            uint8_t buf[8];
            write_u64_le(buf, slot.bits);
            check_vm(p.byte_off >= 0 && static_cast<size_t>(p.byte_off) + len <= 8u,
                     "slot byte read out of bounds");
            std::memcpy(dst, buf + p.byte_off, len);
            return;
        }
        case MemKind::StringChars: {
            const auto& text = strings.text(p.id);
            const size_t total = text.size() * 2u;
            check_vm(p.byte_off >= 0 && static_cast<size_t>(p.byte_off) + len <= total,
                     "string byte read out of bounds");
            const auto* raw = reinterpret_cast<const uint8_t*>(text.data());
            std::memcpy(dst, raw + p.byte_off, len);
            return;
        }
        case MemKind::HostCharSpan: {
            check_vm(p.id && p.id <= host_spans.size(), "invalid host char span id");
            const auto view = host_spans[p.id - 1];
            const size_t total = view.size() * 2u;
            check_vm(p.byte_off >= 0 && static_cast<size_t>(p.byte_off) + len <= total,
                     "host span byte read out of bounds");
            const auto* raw = reinterpret_cast<const uint8_t*>(view.data());
            std::memcpy(dst, raw + p.byte_off, len);
            return;
        }
        case MemKind::RvaData: {
            const size_t base = p.id;
            check_vm(p.byte_off >= 0 && base + static_cast<size_t>(p.byte_off) + len <= g.core.image.bytes.size(),
                     "RVA byte read out of bounds");
            std::memcpy(dst, g.core.image.bytes.data() + base + p.byte_off, len);
            return;
        }
        case MemKind::StackBytes: {
            check_vm(p.id && p.id <= stack_blocks.size(), "invalid stack block id");
            const auto& blk = stack_blocks[p.id - 1];
            check_vm(p.byte_off >= 0 && static_cast<size_t>(p.byte_off) + len <= blk.size(),
                     "stack byte read out of bounds");
            std::memcpy(dst, blk.data() + p.byte_off, len);
            return;
        }
        default:
            fail_vm(3, "unsupported pointer byte read");
        }
    }

    void write_bytes(const PtrTarget& p, const uint8_t* src, size_t len) {
        if (len == 0) return;
        check_vm(p.kind != MemKind::Null, "null pointer write");
        switch (p.kind) {
        case MemKind::ArrayBytes: {
            check_vm(p.id && p.id <= st.arrays.size(), "invalid array bytes id");
            auto& a = st.arrays[p.id - 1];
            check_vm(!a.is_ref && p.byte_off >= 0 &&
                     static_cast<size_t>(p.byte_off) + len <= a.bytes.size(),
                     "array byte write out of bounds");
            std::memcpy(a.bytes.data() + p.byte_off, src, len);
            return;
        }
        case MemKind::BoxBytes: {
            check_vm(p.id && p.id <= st.boxes.size(), "invalid box bytes id");
            uint8_t buf[8];
            write_u64_le(buf, st.boxes[p.id - 1].raw_bits);
            check_vm(p.byte_off >= 0 && static_cast<size_t>(p.byte_off) + len <= 8u,
                     "box byte write out of bounds");
            std::memcpy(buf + p.byte_off, src, len);
            st.boxes[p.id - 1].raw_bits = read_u64_le(buf);
            return;
        }
        case MemKind::LocalSlot:
        case MemKind::ObjField:
        case MemKind::StaticField:
        case MemKind::GenericStaticField:
        case MemKind::RuntimeTypeCacheSlot:
        case MemKind::OutSlot: {
            Val& slot = ref_slot(p);
            uint8_t buf[8];
            write_u64_le(buf, slot.bits);
            check_vm(p.byte_off >= 0 && static_cast<size_t>(p.byte_off) + len <= 8u,
                     "slot byte write out of bounds");
            std::memcpy(buf + p.byte_off, src, len);
            slot.bits = read_u64_le(buf);
            if (slot.tag == VTag::Null) slot.tag = len == 8 ? VTag::I64 : VTag::I32;
            return;
        }
        case MemKind::StackBytes: {
            check_vm(p.id && p.id <= stack_blocks.size(), "invalid stack block id");
            auto& blk = stack_blocks[p.id - 1];
            check_vm(p.byte_off >= 0 && static_cast<size_t>(p.byte_off) + len <= blk.size(),
                     "stack byte write out of bounds");
            std::memcpy(blk.data() + p.byte_off, src, len);
            return;
        }
        case MemKind::StringChars: {
            // FastAllocateString writable char buffer during String construction!
            auto& text = const_cast<std::u16string&>(strings.text(p.id));
            const size_t total = text.size() * 2u;
            check_vm(p.byte_off >= 0 && static_cast<size_t>(p.byte_off) + len <= total,
                     "string buffer byte write out of bounds");
            std::memcpy(reinterpret_cast<uint8_t*>(text.data()) + p.byte_off, src, len);
            return;
        }
        default:
            fail_vm(3, "unsupported pointer byte write");
        }
    }

    uint64_t read_u_width(const PtrTarget& p, uint8_t width) {
        uint8_t buf[8] = {};
        read_bytes(p, buf, width);
        switch (width) {
        case 1: return buf[0];
        case 2: return read_u16_le(buf);
        case 4: return read_u32_le(buf);
        case 8: return read_u64_le(buf);
        default: fail_vm(3, "invalid scalar read width");
        }
    }

    void write_u_width(const PtrTarget& p, uint8_t width, uint64_t v) {
        uint8_t buf[8] = {};
        write_u64_le(buf, v);
        write_bytes(p, buf, width);
    }

    Val read_indirect_ref(const PtrTarget& p) {
        if (p.kind == MemKind::MethodTableExposedType) {
            check_vm(p.id && p.id <= st.method_tables.size(), "invalid MethodTable exposed type id");
            return Val::rtype(st.method_tables[p.id - 1].type_tok);
        }
        if (p.kind == MemKind::ArrayRefs) {
            check_vm(p.id && p.id <= st.arrays.size(), "invalid ref array id");
            const auto& a = st.arrays[p.id - 1];
            check_vm(a.is_ref && p.byte_off >= 0 && static_cast<size_t>(p.byte_off) < a.refs.size(),
                     "ref array read out of bounds");
            return a.refs[static_cast<size_t>(p.byte_off)];
        }
        return copy_if_struct(ref_slot(p));
    }

    void write_indirect_ref(const PtrTarget& p, const Val& v) {
        if (p.kind == MemKind::ArrayRefs) {
            check_vm(p.id && p.id <= st.arrays.size(), "invalid ref array id");
            auto& a = st.arrays[p.id - 1];
            check_vm(a.is_ref && p.byte_off >= 0 && static_cast<size_t>(p.byte_off) < a.refs.size(),
                     "ref array write out of bounds");
            a.refs[static_cast<size_t>(p.byte_off)] = v;
            return;
        }
        ref_slot(p) = copy_if_struct(v);
    }

    void memmove_ptrs(const PtrTarget& dst, const PtrTarget& src, size_t byte_len) {
        if (byte_len == 0) return;
        if (dst.kind == MemKind::ArrayRefs && src.kind == MemKind::ArrayRefs) {
            check_vm(byte_len % 8u == 0, "unaligned ref array bulk move");
            const size_t count = byte_len / 8u;
            auto& da = st.arrays.at(dst.id - 1);
            const auto& sa = st.arrays.at(src.id - 1);
            check_vm(da.is_ref && sa.is_ref && dst.byte_off >= 0 && src.byte_off >= 0 &&
                     static_cast<size_t>(dst.byte_off) + count <= da.refs.size() &&
                     static_cast<size_t>(src.byte_off) + count <= sa.refs.size(),
                     "ref array bulk move out of bounds");
            std::vector<Val> tmp(sa.refs.begin() + src.byte_off, sa.refs.begin() + src.byte_off + count);
            for (size_t i = 0; i < count; ++i) da.refs[static_cast<size_t>(dst.byte_off) + i] = tmp[i];
            return;
        }
        if (byte_len > kMaxArrayBytes) fail_vm(7, "memmove byte limit");
        std::vector<uint8_t> tmp(byte_len);
        read_bytes(src, tmp.data(), byte_len);
        write_bytes(dst, tmp.data(), byte_len);
    }

    bool is_type_assignable(uint32_t target_def, const Val& v, const TypeArg* target_ta = nullptr) {
        if (v.is_null()) return false;
        if (target_def == g.t_object) return true;
        if (target_def == g.t_string) return v.tag == VTag::String;
        if (target_def == g.t_runtime_type || target_def == g.t_type) return v.tag == VTag::RuntimeType;
        if (target_def == g.t_array) return v.tag == VTag::Array;
        if (target_def == g.t_iconvertible) return v.tag == VTag::Box || v.tag == VTag::String;
        if (target_def == g.t_enum) {
            return v.tag == VTag::Box && is_caller_type(st.boxes[static_cast<size_t>(v.bits) - 1].type_tok);
        }
        if (v.tag == VTag::Obj) {
            const auto& o = st.objs[static_cast<size_t>(v.bits) - 1];
            if (o.type_def == target_def) {
                if (target_ta && !target_ta->nested_args.empty()) {
                    if (o.type_args.size() != target_ta->nested_args.size()) return false;
                    for (size_t i = 0; i < o.type_args.size(); ++i)
                        if (!o.type_args[i].equals(target_ta->nested_args[i])) return false;
                }
                return true;
            }
            if (target_def == g.t_exception) {
                return o.type_def == g.t_arg_null_ex || o.type_def == g.t_arg_ex ||
                       o.type_def == g.t_overflow_ex || o.type_def == g.t_invalid_op_ex ||
                       o.type_def == g.t_invalid_cast_ex || o.type_def == g.t_index_oor_ex ||
                       o.type_def == g.t_arg_oor_ex || o.type_def == g.t_rank_ex ||
                       o.type_def == g.t_array_mismatch_ex || o.type_def == g.t_format_ex;
            }
            if (target_def == g.t_arg_ex && (o.type_def == g.t_arg_null_ex || o.type_def == g.t_arg_oor_ex))
                return true;
            if (target_def == g.t_eq_comparer &&
                (o.type_def == g.t_gen_eq_comparer || o.type_def == g.t_obj_eq_comparer ||
                 o.type_def == g.t_str_eq_comparer))
                return true;
            const auto nm_it = g.name_by_type.find(target_def);
            if (nm_it != g.name_by_type.end()) {
                if (nm_it->second == "System.Collections.Generic.IArraySortHelper`2" &&
                    (o.type_def == g.t_gen_sort_helper2 || o.type_def == g.t_array_sort_helper2)) return true;
                if (nm_it->second == "System.Collections.Generic.IArraySortHelper`1" &&
                    (o.type_def == g.t_gen_sort_helper1 || o.type_def == g.t_array_sort_helper1)) return true;
                if (nm_it->second == "System.RuntimeType+IGenericCacheEntry" &&
                    (o.type_def == g.t_enum_info || o.type_def == g.t_box_cache || o.type_def == g.t_composite_cache))
                    return true;
            }
            return false;
        }
        return false;
    }

    uint32_t resolve_virtual_target(uint32_t decl_md, const Val& receiver, const TypeArg* constrained_ta,
                                    TypeContext& callee_ctx) {
        const auto& dm_decl = g.method_def(decl_md);
        if (constrained_ta) {
            uint32_t concrete_def = constrained_ta->type_token;
            if (constrained_ta->elem >= 0x02u && constrained_ta->elem <= 0x0eu) {
                concrete_def = g.prim_type_def.at(constrained_ta->elem);
            } else if (constrained_ta->elem == 0x18u || constrained_ta->elem == 0x19u || constrained_ta->elem == 0x1cu) {
                concrete_def = g.prim_type_def.at(constrained_ta->elem);
            }
            if (concrete_def && (concrete_def >> 24) == 2u) {
                if (!constrained_ta->nested_args.empty()) callee_ctx.type_args = constrained_ta->nested_args;
                // Close IComparable<T>.CompareTo(!0) before considering the object overload.
                if (dm_decl.type == "System.IComparable`1" && dm_decl.name == "CompareTo" &&
                    g.prim_elem_by_def.count(concrete_def)) {
                    const uint8_t sig[] = {0x20, 1, 8, g.prim_elem_by_def.at(concrete_def)};
                    const uint32_t method = g.find_method_on_type(concrete_def, dm_decl.name, sig, sizeof(sig));
                    check_vm(method != 0, "missing closed CompareTo implementation");
                    return method;
                }
                const auto mi = g.method_impls.find({concrete_def, decl_md});
                if (mi != g.method_impls.end()) return mi->second;
                const uint32_t exact = g.find_method_on_type(concrete_def, dm_decl.name,
                    g.core.image.bytes.data() + dm_decl.signature_offset, dm_decl.signature_size);
                if (exact) return exact;
                const auto& t = g.core.tables;
                const uint32_t rid = concrete_def & kMask;
                const uint32_t first = t.get(2, rid, 5);
                const uint32_t end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
                for (uint32_t i = first; i < end; ++i) {
                    const auto& cm = g.core.image.methods[i - 1];
                    if (cm.name == dm_decl.name && cm.parameter_count == dm_decl.parameter_count &&
                        ((cm.calling_convention & 0x20u) == (dm_decl.calling_convention & 0x20u)) &&
                        cm.rva != 0) {
                        return cm.token;
                    }
                }
            }
            return decl_md;
        }

        uint32_t dyn_def = 0;
        if (receiver.tag == VTag::RuntimeType) dyn_def = g.t_runtime_type;
        else if (receiver.tag == VTag::String) dyn_def = g.t_string;
        else if (receiver.tag == VTag::Array) dyn_def = g.t_array;
        else if (receiver.tag == VTag::Box) {
            const auto& b = st.boxes[static_cast<size_t>(receiver.bits) - 1];
            dyn_def = is_caller_type(b.type_tok) ? g.t_enum : b.type_tok;
        } else if (receiver.tag == VTag::Obj) {
            const auto& o = st.objs[static_cast<size_t>(receiver.bits) - 1];
            dyn_def = o.type_def;
            if (!o.type_args.empty()) callee_ctx.type_args = o.type_args;
        }
        if (dyn_def && dyn_def != g.core.owners.at(decl_md)) {
            const auto mi = g.method_impls.find({dyn_def, decl_md});
            if (mi != g.method_impls.end()) return mi->second;
            const uint32_t exact = g.find_method_on_type(dyn_def, dm_decl.name,
                g.core.image.bytes.data() + dm_decl.signature_offset, dm_decl.signature_size);
            if (exact) return exact;
            const auto& t = g.core.tables;
            const uint32_t rid = dyn_def & kMask;
            const uint32_t first = t.get(2, rid, 5);
            const uint32_t end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
            for (uint32_t i = first; i < end; ++i) {
                const auto& cm = g.core.image.methods[i - 1];
                if (cm.name == dm_decl.name && cm.parameter_count == dm_decl.parameter_count && cm.rva != 0)
                    return cm.token;
            }
        }
        return decl_md;
    }

    void ensure_cctor(uint32_t owner_type, const std::vector<TypeArg>& targs,
                      const Method& caller, const DecodedIns& ins) {
        const auto it = g.type_cctor.find(owner_type);
        if (it == g.type_cctor.end()) return;
        if (targs.empty()) {
            if (!st.cctor_started.insert(owner_type).second) return;
        } else {
            const auto key = std::make_pair(owner_type, encode_type_args(targs));
            if (!st.generic_cctor_started.insert(key).second) return;
        }
        const auto& cctor_dm = g.get_decoded(it->second);
        TypeContext cctx{};
        cctx.type_args = targs;
        emit_event(caller, ins, *cctor_dm.method, "enter");
        try {
            (void)run_frame(cctor_dm, {}, std::move(cctx));
        } catch (...) {
            emit_event(caller, ins, *cctor_dm.method, "unwind");
            throw;
        }
        emit_event(caller, ins, *cctor_dm.method, "return");
    }

    // Genuine VM boundary service dispatcher (ONLY QCalls, InternalCalls, JIT intrinsics, OS/resource leaves).
    bool try_vm_service(uint32_t target_md, const DecodedIns& ins, const Method& caller,
                        const TypeContext& callee_ctx, const std::vector<Val>& call_args, Val& out) {
        const auto& m = g.method_def(target_md);
        const std::string_view owner = m.type;
        const std::string_view name = m.name;
        auto svc = [&]() { emit_event(caller, ins, m, "service"); };

        // 1. QCall: System.Enum::GetEnumValuesAndNames
        if (owner == "System.Enum" && name == "GetEnumValuesAndNames" && m.rva == 0) {
            svc();
            check_vm(call_args.size() == 4u, "invalid GetEnumValuesAndNames arity");
            // call_args[0] is QCallTypeHandle struct Obj with _handle = MT addr or _ptr -> RuntimeType
            uint32_t type_tok = 0;
            if (call_args[0].tag == VTag::Obj) {
                const auto& q = st.objs[static_cast<size_t>(call_args[0].bits) - 1];
                for (const auto& [fk, fv] : q.fields) {
                    const auto fn = g.field_name.find(fk);
                    if (fn != g.field_name.end() && fn->second == "_ptr" && fv.tag == VTag::Ptr) {
                        type_tok = static_cast<uint32_t>(read_indirect_ref(fv.ptr).bits);
                        break;
                    }
                    if (fn != g.field_name.end() && fn->second == "_handle" && fv.bits) {
                        type_tok = mt_from_addr(fv.bits).type_tok;
                    }
                }
            }
            const bool get_names = call_args[3].truthy();
            const auto& meta = get_caller_enum_meta(type_tok, get_names);
            const uint8_t storage_elem = meta.tag <= 5u ? 0x05u : meta.tag <= 7u ? 0x07u :
                                         meta.tag <= 9u ? 0x09u : 0x0bu;
            const uint32_t count = static_cast<uint32_t>(meta.values.size());
            const uint32_t val_arr = alloc_array(g.prim_type_def.at(storage_elem), 0, storage_elem, count, false);
            auto& va = st.arrays[val_arr - 1];
            for (uint32_t i = 0; i < count; ++i) {
                uint8_t buf[8] = {};
                write_u64_le(buf, meta.values[i]);
                std::memcpy(va.bytes.data() + static_cast<size_t>(i) * va.elem_width, buf, va.elem_width);
            }
            auto write_ohos = [&](const Val& ohos, const Val& val) {
                check_vm(ohos.tag == VTag::Obj && ohos.bits, "invalid ObjectHandleOnStack");
                const auto& o = st.objs[static_cast<size_t>(ohos.bits) - 1];
                for (const auto& [fk, fv] : o.fields) {
                    if (fv.tag == VTag::Ptr) {
                        write_indirect_ref(fv.ptr, val);
                        return;
                    }
                }
                fail_vm(3, "missing ObjectHandleOnStack _ptr");
            };
            write_ohos(call_args[1], Val::arr(val_arr));
            if (get_names) {
                const uint32_t name_arr = alloc_array(g.t_string, 0, 0x0eu, count, true);
                auto& na = st.arrays[name_arr - 1];
                for (uint32_t i = 0; i < count; ++i) na.refs[i] = Val::str(meta.name_ids[i]);
                write_ohos(call_args[2], Val::arr(name_arr));
            }
            out = Val::null_val();
            return true;
        }

        // Helper to extract RuntimeType token from QCallTypeHandle struct Obj
        auto qcall_type_tok = [&](const Val& qval) -> uint32_t {
            check_vm(qval.tag == VTag::Obj && qval.bits, "invalid QCallTypeHandle");
            const auto& q = st.objs[static_cast<size_t>(qval.bits) - 1];
            for (const auto& [fk, fv] : q.fields) {
                const auto fn = g.field_name.find(fk);
                if (fn != g.field_name.end() && fn->second == "_ptr" && fv.tag == VTag::Ptr) {
                    const Val rt = read_indirect_ref(fv.ptr);
                    if (rt.bits) return static_cast<uint32_t>(rt.bits);
                }
            }
            for (const auto& [fk, fv] : q.fields) {
                const auto fn = g.field_name.find(fk);
                if (fn != g.field_name.end() && fn->second == "_handle" && fv.bits) {
                    return mt_from_addr(fv.bits).type_tok;
                }
            }
            fail_vm(3, "empty QCallTypeHandle");
        };

        auto write_ohos = [&](const Val& ohos, const Val& val) {
            check_vm(ohos.tag == VTag::Obj && ohos.bits, "invalid ObjectHandleOnStack");
            const auto& o = st.objs[static_cast<size_t>(ohos.bits) - 1];
            for (const auto& [fk, fv] : o.fields) {
                if (fv.tag == VTag::Ptr) {
                    write_indirect_ref(fv.ptr, val);
                    return;
                }
            }
            fail_vm(3, "missing ObjectHandleOnStack _ptr");
        };

        // 2. QCall: System.RuntimeType+BoxCache::GetBoxInfo
        if (owner == "System.RuntimeType+BoxCache" && name == "GetBoxInfo" && m.rva == 0) {
            svc();
            const uint32_t type_tok = qcall_type_tok(call_args[0]);
            const uint8_t et = type_primitive_cor_elem(type_tok);
            const uint8_t w = tag_width(et);
            check_vm(w > 0, "unsupported BoxCache type width");
            Val fn{};
            fn.tag = VTag::FnPtr;
            fn.bits = kAllocSentinel;
            write_indirect_ref(call_args[1].ptr, fn);
            write_indirect_ref(call_args[2].ptr, Val::i64(type_tok));
            write_u_width(call_args[3].ptr, 4, 0);
            write_u_width(call_args[4].ptr, 4, w);
            out = Val::null_val();
            return true;
        }

        // 3. QCall: System.Array::<InternalCreate>g____PInvoke|0_0
        if (owner == "System.Array" && name == "<InternalCreate>g____PInvoke|0_0" && m.rva == 0) {
            svc();
            const uint32_t elem_tok = qcall_type_tok(call_args[0]);
            const int32_t rank = call_args[1].as_i32();
            check_vm(rank == 1, "only SZARRAY supported in Enum.GetValues");
            const uint32_t length = static_cast<uint32_t>(read_u_width(call_args[2].ptr, 4));
            const uint8_t et = type_primitive_cor_elem(elem_tok);
            const uint32_t caller_enum = is_caller_type(elem_tok) ? unpack_caller_type(elem_tok) : 0u;
            const bool is_ref = (et == 0 || et == 0x0eu || et == 0x1cu);
            const uint32_t arr_id = alloc_array(elem_tok, caller_enum, is_ref ? 0x1cu : et, length, is_ref);
            write_ohos(call_args[5], Val::arr(arr_id));
            out = Val::null_val();
            return true;
        }

        // 4. QCall: System.RuntimeTypeHandle::IsEquivalentTo
        if (owner == "System.RuntimeTypeHandle" && name == "IsEquivalentTo" && m.rva == 0) {
            svc();
            out = Val::i32(qcall_type_tok(call_args[0]) == qcall_type_tok(call_args[1]) ? 1u : 0u);
            return true;
        }

        // 5. QCall: System.RuntimeTypeHandle::CreateInstanceForAnotherGenericParameter
        if (owner == "System.RuntimeTypeHandle" && name == "CreateInstanceForAnotherGenericParameter" && m.rva == 0) {
            svc();
            check_vm(call_args.size() == 4u && call_args[1].tag == VTag::Ptr &&
                     call_args[2].as_u32() >= 1 && call_args[2].as_u32() <= 2,
                     "invalid activation QCall arity");
            const uint32_t template_tok = qcall_type_tok(call_args[0]);
            auto make_ta_from_tok = [&](uint32_t tok) -> TypeArg {
                TypeArg ta{};
                if (is_caller_type(tok)) {
                    ta.elem = get_caller_enum_tag(tok);
                    ta.enum_token = unpack_caller_type(tok);
                    ta.type_token = tok;
                    ta.width = tag_width(ta.elem);
                } else {
                    ta.type_token = tok;
                    const auto pit = g.prim_elem_by_def.find(tok);
                    if (pit != g.prim_elem_by_def.end()) {
                        ta.elem = pit->second;
                        ta.width = tag_width(ta.elem);
                    } else {
                        ta.elem = 0x12u;
                    }
                }
                return ta;
            };
            std::vector<TypeArg> targs;
            auto arg_ptr = call_args[1].ptr;
            for (uint32_t i = 0; i < call_args[2].as_u32(); ++i) {
                const auto mt = read_u_width(arg_ptr, static_cast<uint8_t>(sizeof(void*)));
                targs.push_back(make_ta_from_tok(mt_from_addr(mt).type_tok));
                arg_ptr.byte_off += sizeof(void*);
            }
            const uint32_t obj_id = alloc_obj(template_tok, false, targs);
            constexpr uint8_t ctor_signature[] = {0x20, 0, 1};
            const uint32_t ctor_md = g.find_method_on_type(template_tok, ".ctor", ctor_signature, sizeof(ctor_signature));
            check_vm(ctor_md != 0, "missing default generic constructor");
            if (ctor_md) {
                const auto& ctor_dm = g.get_decoded(ctor_md);
                TypeContext cctx{};
                cctx.type_args = targs;
                emit_event(caller, ins, *ctor_dm.method, "enter");
                try {
                    (void)run_frame(ctor_dm, {Val::obj(obj_id)}, std::move(cctx));
                } catch (...) {
                    emit_event(caller, ins, *ctor_dm.method, "unwind");
                    throw;
                }
                emit_event(caller, ins, *ctor_dm.method, "return");
            }
            write_ohos(call_args.back(), Val::obj(obj_id));
            out = Val::null_val();
            return true;
        }

        // 6. InternalCall / QCall: RuntimeTypeHandle, MethodTable, GCHandle, RuntimeHelpers, String
        if (owner == "System.Runtime.CompilerServices.MethodTable" && name == "GetPrimitiveCorElementType" && m.rva == 0) {
            svc();
            out = Val::i32(mt_from_addr(call_args[0].bits).elem_tag);
            return true;
        }
        if (owner == "System.Runtime.CompilerServices.RuntimeHelpers") {
            if (name == "GetMethodTable") {
                svc();
                out = Val::i64(mt_addr_for_val(call_args[0]));
                return true;
            }
            if (name == "GetRawData") {
                svc();
                const Val& o = call_args[0];
                if (o.tag == VTag::Array && o.bits) {
                    const auto& arr = st.arrays.at(static_cast<size_t>(o.bits) - 1);
                    PtrTarget raw{};
                    raw.kind = arr.is_ref ? MemKind::ArrayRefs : MemKind::ArrayBytes;
                    raw.id = static_cast<uint32_t>(o.bits);
                    raw.elem_width = 1;
                    raw.byte_off = -static_cast<int64_t>(sizeof(void*));
                    out = Val::make_ptr(raw);
                    return true;
                }
                check_vm(o.tag == VTag::Box && o.bits, "GetRawData expects boxed value");
                PtrTarget p{};
                p.kind = MemKind::BoxBytes;
                p.id = static_cast<uint32_t>(o.bits);
                p.elem_width = 1;
                out = Val::make_ptr(p);
                return true;
            }
            if (name == "IsBitwiseEquatable") {
                svc();
                check_vm(callee_ctx.method_args.size() == 1u, "IsBitwiseEquatable arity");
                const auto& ta = callee_ctx.method_args[0];
                out = Val::i32((!ta.is_reference() && ta.elem >= 0x02u && ta.elem <= 0x0bu) ? 1u : 0u);
                return true;
            }
            if (name == "IsReferenceOrContainsReferences") {
                svc();
                check_vm(callee_ctx.method_args.size() == 1u, "IsReferenceOrContainsReferences arity");
                out = Val::i32(callee_ctx.method_args[0].is_reference() ? 1u : 0u);
                return true;
            }
            if (name == "GetMultiDimensionalArrayRank") { svc(); out = Val::i32(0); return true; }
            if (name == "IsKnownConstant") { svc(); out = Val::i32(0); return true; }
            if (name == "CanPrimitiveWiden" && m.rva == 0) { svc(); out = Val::i32(0); return true; }
            if (name == "InitializeArray") { svc(); out = Val::null_val(); return true; }
        }
        if (owner == "System.Runtime.InteropServices.GCHandle") {
            if (name == "InternalAlloc") {
                svc();
                const int32_t htype = call_args[1].as_i32();
                const bool weak = (htype == 0 || htype == 1); // Weak or WeakTrackResurrection
                st.gc_handles.push_back({call_args[0], weak});
                out = Val::i64(static_cast<uint64_t>(st.gc_handles.size()) * 8ull);
                return true;
            }
            if (name == "InternalSet") {
                svc();
                const uint64_t h = call_args[0].bits;
                check_vm(h && (h % 8ull) == 0 && (h / 8ull) <= st.gc_handles.size(), "invalid GCHandle");
                st.gc_handles[static_cast<size_t>(h / 8ull) - 1].target = call_args[1];
                out = Val::null_val();
                return true;
            }
            if (name == "InternalCompareExchange") {
                svc();
                const uint64_t h = call_args[0].bits;
                check_vm(h && (h % 8ull) == 0 && (h / 8ull) <= st.gc_handles.size(), "invalid GCHandle");
                auto& cur = st.gc_handles[static_cast<size_t>(h / 8ull) - 1].target;
                const Val prev = cur;
                const bool eq = (cur.is_null() && call_args[2].is_null()) ||
                                (cur.tag == call_args[2].tag && cur.bits == call_args[2].bits);
                if (eq) cur = call_args[1];
                out = prev;
                return true;
            }
            if (name == "InternalFree") {
                svc();
                out = Val::null_val();
                return true;
            }
        }
        if (owner == "System.Runtime.CompilerServices.TypeHandle" && m.rva == 0 &&
            name == "CanCastTo_NoCacheLookup") {
            svc();
            const auto from = mt_from_addr(call_args[0].bits).type_tok;
            const auto to = mt_from_addr(call_args[1].bits).type_tok;
            const bool comparable = g.prim_elem_by_def.count(from) && g.name_by_type.count(to) &&
                                    g.name_by_type.at(to) == "System.IComparable`1";
            out = Val::i32((comparable || to == from || to == g.t_object) ? 1u : 0u);
            return true;
        }
        if (owner == "System.RuntimeTypeHandle" && m.rva == 0) {
            if (name == "GetModuleIfExists" || name == "GetModule") {
                svc();
                const bool is_caller = is_caller_type(static_cast<uint32_t>(call_args[0].bits));
                uint32_t& mod_id = is_caller ? st.caller_module_obj : st.core_module_obj;
                if (!mod_id) {
                    mod_id = alloc_obj(g.t_runtime_module);
                    st.objs[mod_id - 1].owner_type_tok = is_caller ? 1u : 0u;
                }
                out = Val::obj(mod_id);
                return true;
            }
            if (name == "GetToken") {
                svc();
                const uint32_t tok = static_cast<uint32_t>(call_args[0].bits);
                out = Val::i32(is_caller_type(tok) ? unpack_caller_type(tok) : tok);
                return true;
            }
            if (name == "GetElementTypeHandle") {
                svc();
                check_vm(call_args.size() == 1u, "invalid GetElementTypeHandle arity");
                out = Val::i64(mt_from_addr(call_args[0].bits).elem_mt);
                return true;
            }
            if (name == "GetElementType") { svc(); out = Val::null_val(); return true; }
            if (name == "GetAttributes") { svc(); out = Val::i32(0); return true; }
            if (name == "CanCastTo") {
                svc();
                const uint32_t from_tok = static_cast<uint32_t>(call_args[0].bits);
                const uint32_t to_tok = static_cast<uint32_t>(call_args[1].bits);
                const bool ok = (from_tok == to_tok) || (to_tok == g.t_object) ||
                    (!is_caller_type(from_tok) && g.prim_elem_by_def.count(from_tok) != 0 &&
                     g.name_by_type.count(to_tok) && g.name_by_type.at(to_tok).find("IComparable") != std::string::npos);
                out = Val::i32(ok ? 1u : 0u);
                return true;
            }
            if (name == "GetCorElementType") {
                svc();
                const uint8_t et = type_primitive_cor_elem(static_cast<uint32_t>(call_args[0].bits));
                out = Val::i32(et ? et : 0x12u);
                return true;
            }
            if (name == "GetBaseType") {
                svc();
                const uint32_t tok = static_cast<uint32_t>(call_args[0].bits);
                if (is_caller_type(tok) && get_caller_enum_tag(tok)) out = Val::rtype(g.t_enum);
                else if (tok == g.t_enum) out = Val::rtype(g.t_value_type);
                else if (tok == g.t_value_type) out = Val::rtype(g.t_object);
                else out = Val::null_val();
                return true;
            }
            if (name == "HasElementType" || name == "IsGenericTypeDefinition" || name == "IsGenericVariable") {
                svc();
                out = Val::i32(0);
                return true;
            }
            if (name == "GetRuntimeTypeFromHandleSlow") {
                svc();
                out = Val::rtype(mt_from_addr(call_args[0].bits).type_tok);
                return true;
            }
            if (name == "ConstructName" || name == "GetName") {
                svc();
                const uint32_t tok = qcall_type_tok(call_args[0]);
                const uint32_t fmt_flags = call_args.size() >= 2u ? call_args[1].as_u32() : 0u;
                std::u16string nm;
                if (is_caller_type(tok)) nm = type_name_resolver(unpack_caller_type(tok));
                else if (g.name_by_type.count(tok)) {
                    const auto& s = g.name_by_type.at(tok);
                    nm.assign(s.begin(), s.end());
                }
                // TypeNameFormatFlags.FormatBasic == 0 -> short Name; FormatNamespace (1) -> FullName/ToString.
                if (fmt_flags == 0u) {
                    const auto plus = nm.rfind(u'+');
                    const auto dot = nm.rfind(u'.');
                    const auto cut = (plus != std::u16string::npos && (dot == std::u16string::npos || plus > dot))
                                         ? plus : dot;
                    if (cut != std::u16string::npos) nm = nm.substr(cut + 1);
                }
                const uint32_t sid = strings.create(nm);
                if (call_args.size() >= 3u) write_ohos(call_args[2], Val::str(sid));
                out = Val::str(sid);
                return true;
            }
            if (name == "GetGCHandle") {
                svc();
                const int32_t htype = call_args[1].as_i32();
                const bool weak = (htype == 0 || htype == 1);
                st.gc_handles.push_back({Val::null_val(), weak});
                out = Val::i64(static_cast<uint64_t>(st.gc_handles.size()) * 8ull);
                return true;
            }
            if (name == "FreeGCHandle") {
                svc();
                out = Val::i64(0);
                return true;
            }
        }
        if (owner == "System.ModuleHandle" && name == "GetModuleType" && m.rva == 0) {
            svc();
            write_ohos(call_args[1], Val::rtype(g.t_object));
            out = Val::null_val();
            return true;
        }
        if (owner == "System.Threading.Interlocked" && name == "CompareExchange") {
            svc();
            const Val cur = read_indirect_ref(call_args[0].ptr);
            const Val& val = call_args[1];
            const Val& cmp = call_args[2];
            const bool eq = (cur.is_null() && cmp.is_null()) || (cur.tag == cmp.tag && cur.bits == cmp.bits);
            if (eq) write_indirect_ref(call_args[0].ptr, val);
            out = cur;
            return true;
        }
        if (owner == "System.Threading.Thread" && name == "FastPollGC") { svc(); out = Val::null_val(); return true; }

        // 7. JIT Intrinsics: System.Runtime.CompilerServices.Unsafe::*
        if (owner == "System.Runtime.CompilerServices.Unsafe") {
            if (name == "SkipInit") { svc(); out = Val::null_val(); return true; }
            if (name == "As") {
                svc();
                Val v = call_args[0];
                if (v.tag == VTag::Ptr && callee_ctx.method_args.size() == 2u) {
                    const uint8_t w = callee_ctx.method_args[1].width;
                    v.ptr.elem_width = w ? w : 1u;
                }
                out = v;
                return true;
            }
            if (name == "AsPointer") { svc(); out = call_args[0]; return true; }
            if (name == "AsRef") { svc(); out = call_args[0]; return true; }
            if (name == "IsNullRef") { svc(); out = Val::i32(call_args[0].ptr.kind == MemKind::Null ? 1u : 0u); return true; }
            if (name == "NullRef") { svc(); out = Val::make_ptr(PtrTarget{}); return true; }
            if (name == "OpportunisticMisalignment") { svc(); out = Val::i64(0); return true; }
            if (name == "BitCast") {
                svc();
                Val v = call_args[0];
                if (callee_ctx.method_args.size() == 2u) {
                    const auto& dst_t = callee_ctx.method_args[1];
                    const uint64_t raw = mask_width(v.bits, dst_t.width ? dst_t.width : 8u);
                    out = dst_t.width == 8u ? Val::i64(raw)
                                            : Val::i32(static_cast<uint32_t>(sign_extend_tag(raw, dst_t.elem)));
                } else {
                    out = v;
                }
                return true;
            }
            if (name == "Add") {
                svc();
                Val r = call_args[0];
                const int64_t count = call_args[1].as_i64();
                const uint8_t w = !callee_ctx.method_args.empty() && callee_ctx.method_args[0].width
                                      ? callee_ctx.method_args[0].width : r.ptr.elem_width;
                if (!callee_ctx.method_args.empty() && callee_ctx.method_args[0].type_token &&
                    g.name_by_type.count(callee_ctx.method_args[0].type_token) &&
                    g.name_by_type.at(callee_ctx.method_args[0].type_token) ==
                        "System.Runtime.CompilerServices.CastCache+CastCacheEntry")
                    r.ptr.byte_off += count * static_cast<int64_t>(3 * sizeof(void*));
                else if (r.ptr.kind == MemKind::ArrayRefs || r.ptr.kind == MemKind::InlineSlot) r.ptr.byte_off += count;
                else r.ptr.byte_off += count * static_cast<int64_t>(w ? w : 1u);
                out = r;
                return true;
            }
            if (name == "AddByteOffset") {
                svc();
                Val r = call_args[0];
                r.ptr.byte_off += call_args[1].as_i64();
                out = r;
                return true;
            }
            if (name == "ByteOffset") {
                svc();
                const auto& a = call_args[0].ptr;
                const auto& b = call_args[1].ptr;
                if (a.kind == b.kind && a.id == b.id && a.extra == b.extra)
                    out = Val::i64(static_cast<uint64_t>(b.byte_off - a.byte_off));
                else
                    out = Val::i64(0x7fffffffffffffffuLL);
                return true;
            }
            if (name == "AreSame") {
                svc();
                const auto& a = call_args[0].ptr;
                const auto& b = call_args[1].ptr;
                out = Val::i32((a.kind == b.kind && a.id == b.id && a.extra == b.extra && a.byte_off == b.byte_off) ? 1u : 0u);
                return true;
            }
            if (name == "ReadUnaligned") {
                svc();
                check_vm(callee_ctx.method_args.size() == 1u, "ReadUnaligned arity");
                const auto& ta = callee_ctx.method_args[0];
                if (ta.width == 1 || ta.width == 2 || ta.width == 4 || ta.width == 8) {
                    const uint64_t raw = read_u_width(call_args[0].ptr, ta.width);
                    out = ta.width == 8 ? Val::i64(raw)
                                        : Val::i32(static_cast<uint32_t>(sign_extend_tag(raw, ta.elem)));
                } else {
                    const auto nm_it = g.name_by_type.find(ta.type_token);
                    const uint32_t sz = (nm_it != g.name_by_type.end() && nm_it->second.find("Block64") != std::string::npos)
                                            ? 64u : 16u;
                    const uint32_t blk = alloc_stack_block(sz);
                    read_bytes(call_args[0].ptr, stack_blocks[blk - 1].data(), sz);
                    PtrTarget p{};
                    p.kind = MemKind::StackBytes;
                    p.id = blk;
                    p.span_len = sz;
                    out = Val::make_ptr(p);
                }
                return true;
            }
            if (name == "WriteUnaligned") {
                svc();
                check_vm(callee_ctx.method_args.size() == 1u, "WriteUnaligned arity");
                const auto& ta = callee_ctx.method_args[0];
                if (ta.width == 1 || ta.width == 2 || ta.width == 4 || ta.width == 8) {
                    write_u_width(call_args[0].ptr, ta.width, call_args[1].bits);
                } else {
                    const uint32_t sz = call_args[1].ptr.span_len;
                    check_vm(call_args[1].ptr.kind == MemKind::StackBytes && sz > 0, "invalid Block WriteUnaligned");
                    write_bytes(call_args[0].ptr, stack_blocks[call_args[1].ptr.id - 1].data(), sz);
                }
                out = Val::null_val();
                return true;
            }
        }

        // 8. JIT Intrinsics: System.Runtime.InteropServices.MemoryMarshal::*
        if (owner == "System.Runtime.InteropServices.MemoryMarshal") {
            if (name == "GetReference") {
                svc();
                check_vm(call_args[0].tag == VTag::Span, "MemoryMarshal.GetReference expects Span");
                out = Val::make_ptr(call_args[0].ptr);
                return true;
            }
            if (name == "GetArrayDataReference") {
                svc();
                check_vm(call_args[0].tag == VTag::Array && call_args[0].bits, "GetArrayDataReference expects Array");
                const auto& a = st.arrays[static_cast<size_t>(call_args[0].bits) - 1];
                PtrTarget p{};
                p.kind = a.is_ref ? MemKind::ArrayRefs : MemKind::ArrayBytes;
                p.id = static_cast<uint32_t>(call_args[0].bits);
                p.elem_width = a.elem_width ? a.elem_width : 1u;
                out = Val::make_ptr(p);
                return true;
            }
            if (name == "AsBytes" && callee_ctx.method_args.size() == 1u) {
                svc();
                const Val& sp = call_args[0];
                check_vm(sp.tag == VTag::Span, "MemoryMarshal.AsBytes expects Span");
                const uint8_t w = callee_ctx.method_args[0].width ? callee_ctx.method_args[0].width : 1u;
                PtrTarget p = sp.ptr;
                p.elem_width = 1;
                out = Val::make_span(p, sp.extra * w, 0x05u, 1u);
                return true;
            }
            if (name == "CreateReadOnlySpan" || name == "CreateSpan") {
                svc();
                const uint8_t et = !callee_ctx.method_args.empty() ? callee_ctx.method_args[0].elem : 0x05u;
                const uint8_t w = !callee_ctx.method_args.empty() ? callee_ctx.method_args[0].width : 1u;
                out = Val::make_span(call_args[0].ptr, call_args[1].as_u32(), et, w ? w : 1u);
                return true;
            }
        }

        // 9. Buffer::MemmoveInternal / BulkMoveWithWriteBarrierInternal (rva==0 VM native memory intrinsics)
        if (owner == "System.Buffer" && m.rva == 0 &&
            (name == "MemmoveInternal" || name == "BulkMoveWithWriteBarrierInternal")) {
            svc();
            memmove_ptrs(call_args[0].ptr, call_args[1].ptr, static_cast<size_t>(call_args[2].as_u64()));
            out = Val::null_val();
            return true;
        }

        // Hardware probes are self-recursive intrinsic stubs, not callable IL.
        if (owner.substr(0, 26) == "System.Runtime.Intrinsics." && name == "get_IsSupported" &&
            m.il_size == 6 && m.parameter_count == 0 && g.core.image.bytes[m.il_offset] == 0x28 &&
            read_u32_le(g.core.image.bytes.data() + m.il_offset + 1) == m.token &&
            g.core.image.bytes[m.il_offset + 5] == 0x2a) {
            svc();
            out = Val::i32(0);
            return true;
        }
        // 10. SIMD / PackedSpan hardware feature probes -> scalar IL path.
        if ((owner == "System.Runtime.Intrinsics.Vector128" ||
             owner == "System.Runtime.Intrinsics.Vector256" ||
             owner == "System.Runtime.Intrinsics.Vector512" ||
             owner == "System.PackedSpanHelpers") &&
            (name == "get_IsHardwareAccelerated" || name == "get_PackedIndexOfIsSupported")) {
            svc();
            out = Val::i32(0);
            return true;
        }

        // 11. System.String InternalCalls (FastAllocateString rva==0, .ctor(ReadOnlySpan<char>) rva==0)
        if (owner == "System.String" && m.rva == 0) {
            if (name == "FastAllocateString") {
                svc();
                const uint32_t len = call_args[0].as_u32();
                out = Val::str(strings.create(std::u16string(len, u'\0')));
                return true;
            }
            if (name == ".ctor" && call_args.size() == 2u && call_args[1].tag == VTag::Span) {
                svc();
                const Val& sp = call_args[1];
                std::u16string text(sp.extra, u'\0');
                if (sp.extra) read_bytes(sp.ptr, reinterpret_cast<uint8_t*>(text.data()), sp.extra * 2u);
                out = Val::str(strings.create(text));
                return true;
            }
        }

        // 12. Resource / OS Environment / CustomAttribute metadata boundaries
        if (owner == "System.SR" && name == "InternalGetResourceString") {
            svc();
            const uint32_t key_id = static_cast<uint32_t>(call_args[0].bits);
            const uint32_t res_id = key_id ? resource(g.core, key_id) : 0u;
            out = Val::str(res_id ? res_id : key_id);
            return true;
        }
        if (owner == "System.Environment" && name == "GetEnvironmentVariable") {
            svc();
            const uint32_t key_id = static_cast<uint32_t>(call_args[0].bits);
            if (key_id && strings.text(key_id) == u"DOTNET_SYSTEM_GLOBALIZATION_INVARIANT") {
                out = Val::str(strings.create(u"1"));
            } else {
                out = Val::null_val();
            }
            return true;
        }
        if (owner == "System.AppContext" && name == "TryGetSwitch") {
            svc();
            write_u_width(call_args[1].ptr, 1, 0);
            out = Val::i32(0);
            return true;
        }
        if (owner == "System.Reflection.CustomAttribute" && name == "IsCustomAttributeDefined") {
            svc();
            const uint32_t target_token = call_args[1].as_u32();
            const uint32_t attr_tok = static_cast<uint32_t>(call_args[2].bits);
            const bool has = (attr_tok == g.t_flags_attr && (target_token >> 24) == 2u)
                                 ? has_flags_resolver(target_token) : false;
            out = Val::i32(has ? 1u : 0u);
            return true;
        }
        if (owner == "System.Reflection.PseudoCustomAttribute" && name == "CreatePseudoCustomAttributeHashSet") {
            svc();
            const uint32_t hs = alloc_obj(g.t_object);
            st.objs[hs - 1].type_set.insert(g.t_serializable);
            st.objs[hs - 1].type_set.insert(g.t_com_import);
            out = Val::obj(hs);
            return true;
        }
        if (owner == "System.Collections.Generic.HashSet`1" && name == "Contains") {
            svc();
            const auto& o = st.objs.at(static_cast<size_t>(call_args[0].bits) - 1);
            out = Val::i32(o.type_set.count(static_cast<uint32_t>(call_args[1].bits)) ? 1u : 0u);
            return true;
        }
        if (owner == "<PrivateImplementationDetails>") {
            if (name == "InlineArrayElementRef") {
                svc();
                Val holder = read_indirect_ref(call_args[0].ptr);
                if (holder.tag != VTag::Obj || !holder.bits) {
                    holder = Val::obj(alloc_obj(g.t_object, true));
                    st.objs[holder.bits - 1].inline_elems.assign(4, Val::null_val());
                    write_indirect_ref(call_args[0].ptr, holder);
                }
                PtrTarget p{};
                p.kind = MemKind::InlineSlot;
                p.id = static_cast<uint32_t>(holder.bits);
                p.byte_off = call_args[1].as_i64();
                out = Val::make_ptr(p);
                return true;
            }
            if (name == "InlineArrayAsReadOnlySpan") {
                svc();
                Val holder = read_indirect_ref(call_args[0].ptr);
                if (holder.tag != VTag::Obj || !holder.bits) {
                    holder = Val::obj(alloc_obj(g.t_object, true));
                    st.objs[holder.bits - 1].inline_elems.assign(call_args[1].as_u32(), Val::null_val());
                    write_indirect_ref(call_args[0].ptr, holder);
                }
                PtrTarget p{};
                p.kind = MemKind::InlineSlot;
                p.id = static_cast<uint32_t>(holder.bits);
                p.elem_width = 8;
                out = Val::make_span(p, call_args[1].as_u32(), 0x1cu, 8);
                return true;
            }
        }
        if (owner == "System.Buffers.ArrayPool`1") {
            if (name == "get_Shared") { svc(); out = Val::obj(alloc_obj(g.t_object)); return true; }
            if (name == "Rent") {
                svc();
                out = Val::arr(alloc_array(g.prim_type_def.at(0x03u), 0, 0x03u, call_args[1].as_u32(), false));
                return true;
            }
            if (name == "Return") { svc(); out = Val::null_val(); return true; }
        }
        // System.Text.ValueStringBuilder::AppendFormatHelper fallback if formatting exception strings
        if (owner == "System.String" && name == "FormatHelper") {
            // Execute real CoreLib IL unless it needs something outside our scope; fall through to IL!
            return false;
        }
        return false;
    }

    Val run_frame(const DecodedMethod& dm, std::vector<Val> args, TypeContext ctx);
};

}  // namespace enum_parse_detail


namespace enum_parse_detail {

inline bool is_value_struct_def(const LinkedEnumParse::Graph& g, uint32_t td) {
    if ((td >> 24) != 2u) return false;
    const uint32_t rid = td & kMask;
    if (!rid || rid > g.core.tables.count(2)) return false;
    const uint32_t ext = g.core.tables.get(2, rid, 3);
    if ((ext & 3u) != 0u) return false;
    const uint32_t base_def = 0x02000000u | (ext >> 2);
    return base_def == g.t_value_type || base_def == g.t_enum;
}

inline uint8_t kind_to_cor_elem(Kind k) {
    switch (k) {
    case Kind::Boolean: return 0x02u;
    case Kind::Character: return 0x03u;
    case Kind::I8: return 0x04u;
    case Kind::U8: return 0x05u;
    case Kind::I16: return 0x06u;
    case Kind::U16: return 0x07u;
    case Kind::I32: return 0x08u;
    case Kind::U32: return 0x09u;
    case Kind::I64: return 0x0au;
    case Kind::U64: return 0x0bu;
    case Kind::F32: return 0x0cu;
    case Kind::F64: return 0x0du;
    case Kind::String: return 0x0eu;
    case Kind::Object: return 0x1cu;
    default: return 0u;
    }
}

inline uint32_t cor_elem_to_kind_id(uint8_t et) {
    switch (et) {
    case 0x02u: return static_cast<uint32_t>(Kind::Boolean);
    case 0x03u: return static_cast<uint32_t>(Kind::Character);
    case 0x04u: return static_cast<uint32_t>(Kind::I8);
    case 0x05u: return static_cast<uint32_t>(Kind::U8);
    case 0x06u: return static_cast<uint32_t>(Kind::I16);
    case 0x07u: return static_cast<uint32_t>(Kind::U16);
    case 0x08u: return static_cast<uint32_t>(Kind::I32);
    case 0x09u: return static_cast<uint32_t>(Kind::U32);
    case 0x0au: return static_cast<uint32_t>(Kind::I64);
    case 0x0bu: return static_cast<uint32_t>(Kind::U64);
    case 0x0cu: return static_cast<uint32_t>(Kind::F32);
    case 0x0du: return static_cast<uint32_t>(Kind::F64);
    case 0x0eu: return static_cast<uint32_t>(Kind::String);
    case 0x1cu: return static_cast<uint32_t>(Kind::Object);
    default: return 0u;
    }
}

Val Runner::run_frame(const DecodedMethod& dm, std::vector<Val> args, TypeContext ctx) {
    if (frames.size() >= max_depth) fail_vm(7, "CoreLib call depth limit");
    const size_t fi = frames.size();
    frames.push_back(Frame{&dm, std::move(ctx), std::move(args),
                           std::vector<Val>(dm.local_count, Val::null_val()), {}, 0u});
    struct FrameGuard {
        std::vector<Frame>& fs;
        ~FrameGuard() { fs.pop_back(); }
    } guard{frames};

    const auto& code = dm.code;
    const auto& method = *dm.method;

    struct PendingFinally {
        bool is_throw = false;
        ManagedThrow mt{};
        uint32_t leave_pc = 0;
        uint32_t handler_end = 0;
    };
    std::vector<PendingFinally> finally_stack;

    auto pop = [&]() -> Val {
        auto& st_vec = frames[fi].stack;
        check_vm(!st_vec.empty(), "CoreLib eval stack underflow");
        Val v = std::move(st_vec.back());
        st_vec.pop_back();
        return v;
    };
    auto push = [&](Val v) {
        frames[fi].stack.push_back(std::move(v));
    };

    auto vals_equal = [](const Val& a, const Val& b) -> bool {
        if (a.is_null() && b.is_null()) return true;
        if (a.tag == VTag::Ptr && b.tag == VTag::Ptr) {
            return a.ptr.kind == b.ptr.kind && a.ptr.id == b.ptr.id &&
                   a.ptr.extra == b.ptr.extra && a.ptr.byte_off == b.ptr.byte_off;
        }
        if (a.tag == VTag::Ptr && (b.tag == VTag::I32 || b.tag == VTag::I64 || b.tag == VTag::Null)) {
            return a.ptr.kind == MemKind::Null && b.bits == 0;
        }
        if (b.tag == VTag::Ptr && (a.tag == VTag::I32 || a.tag == VTag::I64 || a.tag == VTag::Null)) {
            return b.ptr.kind == MemKind::Null && a.bits == 0;
        }
        if ((a.tag == VTag::I32 || a.tag == VTag::I64 || a.tag == VTag::FnPtr || a.tag == VTag::Null) &&
            (b.tag == VTag::I32 || b.tag == VTag::I64 || b.tag == VTag::FnPtr || b.tag == VTag::Null)) {
            if (a.tag == VTag::I32 && b.tag == VTag::I32) return a.as_u32() == b.as_u32();
            return a.as_u64() == b.as_u64();
        }
        return a.tag == b.tag && a.bits == b.bits;
    };

    auto cmp_signed = [&](const Val& a, const Val& b) -> int {
        if (a.tag == VTag::I32 && b.tag == VTag::I32) {
            const int32_t x = a.as_i32(), y = b.as_i32();
            return (x > y) - (x < y);
        }
        const int64_t x = a.as_i64(), y = b.as_i64();
        return (x > y) - (x < y);
    };

    auto cmp_unsigned = [&](const Val& a, const Val& b) -> int {
        if (a.tag == VTag::Ptr && b.tag == VTag::Ptr) {
            if (a.ptr.kind == b.ptr.kind && a.ptr.id == b.ptr.id && a.ptr.extra == b.ptr.extra) {
                return (a.ptr.byte_off > b.ptr.byte_off) - (a.ptr.byte_off < b.ptr.byte_off);
            }
            return (a.ptr.id > b.ptr.id) - (a.ptr.id < b.ptr.id);
        }
        if (a.tag == VTag::I32 && b.tag == VTag::I32) {
            const uint32_t x = a.as_u32(), y = b.as_u32();
            return (x > y) - (x < y);
        }
        const uint64_t x = a.bits, y = b.bits;
        return (x > y) - (x < y);
    };

    auto resolve_field = [&](uint32_t tok, uint32_t& field_def, uint32_t& owner_def,
                             std::vector<TypeArg>& owner_targs) {
        owner_targs.clear();
        const uint32_t tbl = tok >> 24;
        if (tbl == 4u) {
            field_def = tok;
            const auto oit = g.field_owner.find(tok);
            check_vm(oit != g.field_owner.end(), "unknown CoreLib FieldDef");
            owner_def = oit->second;
            if (owner_def == dm.owner_type && !frames[fi].ctx.type_args.empty()) {
                owner_targs = frames[fi].ctx.type_args;
            }
            return;
        }
        check_vm(tbl == 10u, "unsupported field operand token");
        const uint32_t rid = tok & kMask;
        check_vm(rid && rid <= g.core.tables.count(10), "invalid field MemberRef");
        const uint32_t parent = g.core.tables.get(10, rid, 0);
        if ((parent & 7u) == 4u) {
            const auto ta = g.resolve_type_token(0x1b000000u | (parent >> 3), frames[fi].ctx);
            owner_def = ta.type_token;
            owner_targs = ta.nested_args;
        } else if ((parent & 7u) == 0u) {
            owner_def = 0x02000000u | (parent >> 3);
        } else {
            fail_vm(3, "unsupported field MemberRef parent");
        }
        field_def = g.resolve_member_ref_to_field_def(tok);
        check_vm(field_def != 0, "unresolved CoreLib field MemberRef");
    };

    auto throw_core_ex = [&](uint32_t ex_def, const DecodedIns& ins) -> ManagedThrow {
        const uint32_t ex_id = alloc_obj(ex_def);
        return ManagedThrow{ex_id, &method, ins.il};
    };

    auto field_name_of = [&](uint32_t fdef) -> std::string_view {
        const auto it = g.field_name.find(fdef);
        return it == g.field_name.end() ? std::string_view{} : std::string_view(it->second);
    };

    auto read_instance_field = [&](const Val& obj, uint32_t fdef, uint32_t owner_def,
                                   const std::vector<TypeArg>& owner_targs) -> Val {
        const auto fname = field_name_of(fdef);
        if (obj.tag == VTag::Ptr) {
            if (obj.ptr.kind == MemKind::ArrayBytes && fname == "Value") {
                const auto& owner = g.name_by_type.at(owner_def);
                if (owner == "System.Threading.Volatile+VolatileUInt32")
                    return Val::i32(static_cast<uint32_t>(read_u_width(obj.ptr, 4)));
                if (owner == "System.Threading.Volatile+VolatileUIntPtr")
                    return Val::i64(read_u_width(obj.ptr, static_cast<uint8_t>(sizeof(void*))));
            }
            if (owner_def == g.t_ro_span || owner_def == g.t_span) {
                const Val target = read_indirect_ref(obj.ptr);
                if (fname == "_reference") return Val::make_ptr(target.ptr);
                if (fname == "_length") return Val::i32(target.extra);
            }
            if (owner_def == g.prim_type_def.at(0x18u) || owner_def == g.prim_type_def.at(0x19u)) {
                return Val::i64(read_u_width(obj.ptr, 8));
            }
            if (obj.ptr.kind == MemKind::LocalSlot || obj.ptr.kind == MemKind::ObjField ||
                obj.ptr.kind == MemKind::StaticField || obj.ptr.kind == MemKind::GenericStaticField ||
                obj.ptr.kind == MemKind::ArrayRefs || obj.ptr.kind == MemKind::InlineSlot ||
                obj.ptr.kind == MemKind::OutSlot) {
                Val target = read_indirect_ref(obj.ptr);
                if (target.tag == VTag::Span) {
                    if (fname == "_reference") return Val::make_ptr(target.ptr);
                    if (fname == "_length") return Val::i32(target.extra);
                }
                if (target.tag == VTag::Obj && target.bits) {
                    const auto& o = st.objs[static_cast<size_t>(target.bits) - 1];
                    const auto it = o.fields.find(fdef);
                    return it == o.fields.end() ? Val::null_val() : copy_if_struct(it->second);
                }
                if (target.is_null() && is_value_struct_def(g, owner_def)) {
                    (void)owner_targs;
                    return Val::null_val();
                }
            }
            fail_vm(3, "unsupported ldfld via managed pointer");
        }
        if (obj.tag == VTag::I64) {
            // Native MethodTable* or MethodTableAuxiliaryData*
            const auto& mt = mt_from_addr(obj.bits);
            if (fname == "Flags") {
                uint32_t fl = 0;
                if (mt.is_value_type) fl |= 0x40000u;
                if (mt.is_primitive) fl |= 0x20000u;
                if (mt.contains_gc) fl |= 0x1000000u;
                return Val::i32(fl);
            }
            if (fname == "BaseSize") return Val::i32(mt.is_array ? 24u : 32u);
            if (fname == "ComponentSize") return Val::i32(mt.is_array ? mt.elem_width : 0u);
            if (fname == "ParentMethodTable") return Val::i64(mt.parent_mt);
            if (fname == "ElementType") return Val::i64(mt.elem_mt);
            if (fname == "AuxiliaryData") return Val::i64(obj.bits);
            if (fname == "InterfaceCount") return Val::i32(0);
            if (fname == "_value") return Val::i64(obj.bits);
            fail_vm(3, "unsupported MethodTable ldfld");
        }
        if (obj.tag == VTag::RuntimeType) {
            const uint32_t tok = static_cast<uint32_t>(obj.bits);
            if (fname == "m_handle") return Val::i64(get_mt_addr(tok));
            if (fname == "m_cache") {
                const auto it = st.rt_cache_handle.find(tok);
                return it == st.rt_cache_handle.end() ? Val::i64(0) : it->second;
            }
            if (fname == "m_keepalive") return Val::null_val();
            fail_vm(3, "unsupported RuntimeType ldfld");
        }
        if (obj.tag == VTag::String) {
            const auto& text = strings.text(static_cast<uint32_t>(obj.bits));
            if (fname == "_stringLength") return Val::i32(static_cast<uint32_t>(text.size()));
            if (fname == "_firstChar") return Val::i32(text.empty() ? 0u : static_cast<uint32_t>(text[0]));
            fail_vm(3, "unsupported String ldfld");
        }
        if (obj.tag == VTag::Array) {
            check_vm(obj.bits && obj.bits <= st.arrays.size(), "invalid Array ldfld");
            const auto& a = st.arrays[static_cast<size_t>(obj.bits) - 1];
            if (fname == "Length") return Val::i32(a.length);
            if (fname == "Padding") return Val::i32(0);
            fail_vm(3, "unsupported RawArrayData ldfld");
        }
        if (obj.tag == VTag::Span) {
            if (fname == "_reference") return Val::make_ptr(obj.ptr);
            if (fname == "_length") return Val::i32(obj.extra);
            fail_vm(3, "unsupported Span ldfld");
        }
        if (obj.tag == VTag::Obj && obj.bits) {
            check_vm(obj.bits <= st.objs.size(), "invalid Obj ldfld");
            const auto& o = st.objs[static_cast<size_t>(obj.bits) - 1];
            const auto it = o.fields.find(fdef);
            return it == o.fields.end() ? Val::null_val() : copy_if_struct(it->second);
        }
        if (obj.is_null() && is_value_struct_def(g, owner_def)) {
            return Val::null_val();
        }
        fail_vm(3, "null or unsupported ldfld receiver");
    };

    auto write_instance_field = [&](const Val& obj, uint32_t fdef, uint32_t owner_def,
                                    const std::vector<TypeArg>& owner_targs, const Val& val) {
        const auto fname = field_name_of(fdef);
        if (obj.tag == VTag::Ptr) {
            if (owner_def == g.t_ro_span || owner_def == g.t_span) {
                Val target = read_indirect_ref(obj.ptr);
                if (target.tag != VTag::Span) {
                    const uint8_t et = !owner_targs.empty() ? owner_targs[0].elem : 0x05u;
                    const uint8_t w = !owner_targs.empty() ? owner_targs[0].width : 1u;
                    target = Val::make_span(PtrTarget{}, 0, et, w ? w : 1u);
                }
                if (fname == "_reference") {
                    if (val.tag == VTag::Ptr) target.ptr = val.ptr;
                    else target.ptr = PtrTarget{};
                } else if (fname == "_length") {
                    target.extra = val.as_u32();
                } else {
                    fail_vm(3, "unsupported Span stfld");
                }
                write_indirect_ref(obj.ptr, target);
                return;
            }
            if (owner_def == g.prim_type_def.at(0x18u) || owner_def == g.prim_type_def.at(0x19u)) {
                write_u_width(obj.ptr, 8, val.bits);
                return;
            }
            if (obj.ptr.kind == MemKind::LocalSlot || obj.ptr.kind == MemKind::ObjField ||
                obj.ptr.kind == MemKind::StaticField || obj.ptr.kind == MemKind::GenericStaticField ||
                obj.ptr.kind == MemKind::ArrayRefs || obj.ptr.kind == MemKind::InlineSlot ||
                obj.ptr.kind == MemKind::OutSlot) {
                Val target = ref_slot(obj.ptr);
                if (target.tag != VTag::Obj || !target.bits) {
                    target = Val::obj(alloc_obj(owner_def, true, owner_targs));
                    ref_slot(obj.ptr) = target;
                }
                st.objs[static_cast<size_t>(target.bits) - 1].fields[fdef] = copy_if_struct(val);
                return;
            }
            fail_vm(3, "unsupported stfld via managed pointer");
        }
        if (obj.tag == VTag::RuntimeType) {
            const uint32_t tok = static_cast<uint32_t>(obj.bits);
            if (fname == "m_cache") { st.rt_cache_handle[tok] = val; return; }
            fail_vm(3, "unsupported RuntimeType stfld");
        }
        if (obj.tag == VTag::Obj && obj.bits) {
            check_vm(obj.bits <= st.objs.size(), "invalid Obj stfld");
            st.objs[static_cast<size_t>(obj.bits) - 1].fields[fdef] = copy_if_struct(val);
            return;
        }
        fail_vm(3, "null or unsupported stfld receiver");
    };

    auto address_instance_field = [&](const Val& obj, uint32_t fdef, uint32_t owner_def,
                                      const std::vector<TypeArg>& owner_targs) -> PtrTarget {
        const auto fname = field_name_of(fdef);
        if (obj.tag == VTag::I64 && fname == "ExposedClassObjectRaw") {
            (void)mt_from_addr(obj.bits);
            PtrTarget p{};
            p.kind = MemKind::MethodTableExposedType;
            p.id = static_cast<uint32_t>(obj.bits / 8ull);
            return p;
        }
        if (obj.tag == VTag::RuntimeType && fname == "m_cache") {
            PtrTarget p{};
            p.kind = MemKind::RuntimeTypeCacheSlot;
            p.id = static_cast<uint32_t>(obj.bits);
            p.elem_width = 8;
            return p;
        }
        if (obj.tag == VTag::String && fname == "_firstChar") {
            PtrTarget p{};
            p.kind = MemKind::StringChars;
            p.id = static_cast<uint32_t>(obj.bits);
            p.elem_width = 2;
            return p;
        }
        if (obj.tag == VTag::Array && fname == "Data") {
            check_vm(obj.bits && obj.bits <= st.arrays.size(), "invalid Array ldflda");
            const auto& a = st.arrays[static_cast<size_t>(obj.bits) - 1];
            PtrTarget p{};
            p.kind = a.is_ref ? MemKind::ArrayRefs : MemKind::ArrayBytes;
            p.id = static_cast<uint32_t>(obj.bits);
            p.elem_width = a.elem_width ? a.elem_width : 1u;
            return p;
        }
        if (obj.tag == VTag::Ptr) {
            if (obj.ptr.kind == MemKind::ArrayBytes &&
                g.name_by_type.at(owner_def) == "System.Runtime.CompilerServices.CastCache+CastCacheEntry") {
                PtrTarget field = obj.ptr;
                if (fname == "_source") field.byte_off += sizeof(void*);
                else if (fname == "_targetAndResult") field.byte_off += 2 * sizeof(void*);
                else check_vm(fname == "_version", "unknown CastCache entry field");
                return field;
            }
            Val target = ref_slot(obj.ptr);
            if (target.tag != VTag::Obj || !target.bits) {
                target = Val::obj(alloc_obj(owner_def, true, owner_targs));
                ref_slot(obj.ptr) = target;
            }
            PtrTarget p{};
            p.kind = MemKind::ObjField;
            p.id = static_cast<uint32_t>(target.bits);
            p.extra = fdef;
            p.elem_width = 8;
            return p;
        }
        if (obj.tag == VTag::Obj && obj.bits) {
            PtrTarget p{};
            p.kind = MemKind::ObjField;
            p.id = static_cast<uint32_t>(obj.bits);
            p.extra = fdef;
            p.elem_width = 8;
            return p;
        }
        fail_vm(3, "unsupported ldflda receiver");
    };

    for (;;) {
        const uint32_t pc = frames[fi].pc;
        check_vm(pc < code.size(), "CoreLib IL fell off end of method");
        const auto& ins = code[pc];
        frames[fi].pc = pc + 1u;
        charge();

        try {
            switch (ins.op) {
            case 0x00u: break; // nop

            // Arguments
            case 0x02u: case 0x03u: case 0x04u: case 0x05u:
            case 0x0eu: case 0xfe09u: {
                const uint32_t idx = ins.op <= 0x05u ? (ins.op - 0x02u) : ins.operand;
                check_vm(idx < frames[fi].args.size(), "ldarg index out of range");
                push(copy_if_struct(frames[fi].args[idx]));
                break;
            }
            case 0x0fu: case 0xfe0au: {
                check_vm(ins.operand < frames[fi].args.size(), "ldarga index out of range");
                PtrTarget p{};
                p.kind = MemKind::LocalSlot;
                p.id = static_cast<uint32_t>(fi);
                p.extra = ins.operand;
                p.elem_width = 1;
                push(Val::make_ptr(p));
                break;
            }
            case 0x10u: case 0xfe0bu: {
                check_vm(ins.operand < frames[fi].args.size(), "starg index out of range");
                frames[fi].args[ins.operand] = copy_if_struct(pop());
                break;
            }

            // Locals
            case 0x06u: case 0x07u: case 0x08u: case 0x09u:
            case 0x11u: case 0xfe0cu: {
                const uint32_t idx = ins.op <= 0x09u ? (ins.op - 0x06u) : ins.operand;
                check_vm(idx < frames[fi].locals.size(), "ldloc index out of range");
                push(copy_if_struct(frames[fi].locals[idx]));
                break;
            }
            case 0x12u: case 0xfe0du: {
                check_vm(ins.operand < frames[fi].locals.size(), "ldloca index out of range");
                PtrTarget p{};
                p.kind = MemKind::LocalSlot;
                p.id = static_cast<uint32_t>(fi);
                p.extra = static_cast<uint32_t>(frames[fi].args.size()) + ins.operand;
                p.elem_width = 1;
                push(Val::make_ptr(p));
                break;
            }
            case 0x0au: case 0x0bu: case 0x0cu: case 0x0du:
            case 0x13u: case 0xfe0eu: {
                const uint32_t idx = ins.op <= 0x0du ? (ins.op - 0x0au) : ins.operand;
                check_vm(idx < frames[fi].locals.size(), "stloc index out of range");
                frames[fi].locals[idx] = copy_if_struct(pop());
                break;
            }

            // Constants & stack
            case 0x14u: push(Val::null_val()); break;
            case 0x15u: push(Val::i32(0xffffffffu)); break;
            case 0x16u: case 0x17u: case 0x18u: case 0x19u: case 0x1au:
            case 0x1bu: case 0x1cu: case 0x1du: case 0x1eu:
                push(Val::i32(ins.op - 0x16u));
                break;
            case 0x1fu: case 0x20u: push(Val::i32(ins.operand)); break;
            case 0x21u: push(Val::i64(ins.wide)); break;
            case 0x72u: push(Val::str(core_us_string(ins.operand))); break;
            case 0x25u: {
                check_vm(!frames[fi].stack.empty(), "dup on empty stack");
                Val top = copy_if_struct(frames[fi].stack.back());
                push(std::move(top));
                break;
            }
            case 0x26u: (void)pop(); break;

            // Return
            case 0x2au: {
                if (dm.returns_void) return Val::null_val();
                return pop();
            }

            // Unconditional & conditional branches
            case 0x2bu: case 0x38u: frames[fi].pc = ins.target; break;
            case 0x2cu: case 0x39u: if (!pop().truthy()) frames[fi].pc = ins.target; break;
            case 0x2du: case 0x3au: if (pop().truthy()) frames[fi].pc = ins.target; break;
            case 0x2eu: case 0x3bu: { const Val b = pop(), a = pop(); if (vals_equal(a, b)) frames[fi].pc = ins.target; break; }
            case 0x33u: case 0x40u: { const Val b = pop(), a = pop(); if (!vals_equal(a, b)) frames[fi].pc = ins.target; break; }
            case 0x2fu: case 0x3cu: { const Val b = pop(), a = pop(); if (cmp_signed(a, b) >= 0) frames[fi].pc = ins.target; break; }
            case 0x30u: case 0x3du: { const Val b = pop(), a = pop(); if (cmp_signed(a, b) > 0) frames[fi].pc = ins.target; break; }
            case 0x31u: case 0x3eu: { const Val b = pop(), a = pop(); if (cmp_signed(a, b) <= 0) frames[fi].pc = ins.target; break; }
            case 0x32u: case 0x3fu: { const Val b = pop(), a = pop(); if (cmp_signed(a, b) < 0) frames[fi].pc = ins.target; break; }
            case 0x34u: case 0x41u: { const Val b = pop(), a = pop(); if (cmp_unsigned(a, b) >= 0) frames[fi].pc = ins.target; break; }
            case 0x35u: case 0x42u: { const Val b = pop(), a = pop(); if (cmp_unsigned(a, b) > 0) frames[fi].pc = ins.target; break; }
            case 0x36u: case 0x43u: { const Val b = pop(), a = pop(); if (cmp_unsigned(a, b) <= 0) frames[fi].pc = ins.target; break; }
            case 0x37u: case 0x44u: { const Val b = pop(), a = pop(); if (cmp_unsigned(a, b) < 0) frames[fi].pc = ins.target; break; }
            case 0x45u: {
                const uint32_t idx = pop().as_u32();
                if (idx < ins.targets.size()) frames[fi].pc = ins.targets[idx];
                break;
            }

            // Comparisons
            case 0xfe01u: { const Val b = pop(), a = pop(); push(Val::i32(vals_equal(a, b) ? 1u : 0u)); break; }
            case 0xfe02u: { const Val b = pop(), a = pop(); push(Val::i32(cmp_signed(a, b) > 0 ? 1u : 0u)); break; }
            case 0xfe03u: { const Val b = pop(), a = pop(); push(Val::i32(cmp_unsigned(a, b) > 0 ? 1u : 0u)); break; }
            case 0xfe04u: { const Val b = pop(), a = pop(); push(Val::i32(cmp_signed(a, b) < 0 ? 1u : 0u)); break; }
            case 0xfe05u: { const Val b = pop(), a = pop(); push(Val::i32(cmp_unsigned(a, b) < 0 ? 1u : 0u)); break; }

            // Arithmetic & bitwise
            case 0x58u: { // add
                const Val b = pop(), a = pop();
                if (a.tag == VTag::Ptr) {
                    Val r = a;
                    r.ptr.byte_off += b.as_i64();
                    push(std::move(r));
                } else if (b.tag == VTag::Ptr) {
                    Val r = b;
                    r.ptr.byte_off += a.as_i64();
                    push(std::move(r));
                } else if (a.tag == VTag::I64 || b.tag == VTag::I64) {
                    push(Val::i64(a.bits + b.bits));
                } else {
                    push(Val::i32(a.as_u32() + b.as_u32()));
                }
                break;
            }
            case 0x59u: { // sub
                const Val b = pop(), a = pop();
                if (a.tag == VTag::Ptr && b.tag == VTag::Ptr) {
                    push(Val::i64(static_cast<uint64_t>(a.ptr.byte_off - b.ptr.byte_off)));
                } else if (a.tag == VTag::Ptr) {
                    Val r = a;
                    r.ptr.byte_off -= b.as_i64();
                    push(std::move(r));
                } else if (a.tag == VTag::I64 || b.tag == VTag::I64) {
                    push(Val::i64(a.bits - b.bits));
                } else {
                    push(Val::i32(a.as_u32() - b.as_u32()));
                }
                break;
            }
            case 0x5au: { // mul
                const Val b = pop(), a = pop();
                if (a.tag == VTag::I64 || b.tag == VTag::I64) push(Val::i64(a.bits * b.bits));
                else push(Val::i32(a.as_u32() * b.as_u32()));
                break;
            }
            case 0x5bu: { // div
                const Val b = pop(), a = pop();
                if (a.tag == VTag::I64 || b.tag == VTag::I64) {
                    const int64_t x = a.as_i64(), y = b.as_i64();
                    check_vm(y != 0, "CoreLib div by zero");
                    push(Val::i64(static_cast<uint64_t>(x / y)));
                } else {
                    const int32_t x = a.as_i32(), y = b.as_i32();
                    check_vm(y != 0, "CoreLib div by zero");
                    push(Val::i32(static_cast<uint32_t>(x / y)));
                }
                break;
            }
            case 0x5cu: { // div.un
                const Val b = pop(), a = pop();
                if (a.tag == VTag::I64 || b.tag == VTag::I64) {
                    const uint64_t x = a.bits, y = b.bits;
                    check_vm(y != 0, "CoreLib div.un by zero");
                    push(Val::i64(x / y));
                } else {
                    const uint32_t x = a.as_u32(), y = b.as_u32();
                    check_vm(y != 0, "CoreLib div.un by zero");
                    push(Val::i32(x / y));
                }
                break;
            }
            case 0x5du: { // rem
                const Val b = pop(), a = pop();
                if (a.tag == VTag::I64 || b.tag == VTag::I64) {
                    const int64_t x = a.as_i64(), y = b.as_i64();
                    check_vm(y != 0, "CoreLib rem by zero");
                    push(Val::i64(static_cast<uint64_t>(x % y)));
                } else {
                    const int32_t x = a.as_i32(), y = b.as_i32();
                    check_vm(y != 0, "CoreLib rem by zero");
                    push(Val::i32(static_cast<uint32_t>(x % y)));
                }
                break;
            }
            case 0x5eu: { // rem.un
                const Val b = pop(), a = pop();
                if (a.tag == VTag::I64 || b.tag == VTag::I64) {
                    const uint64_t x = a.bits, y = b.bits;
                    check_vm(y != 0, "CoreLib rem.un by zero");
                    push(Val::i64(x % y));
                } else {
                    const uint32_t x = a.as_u32(), y = b.as_u32();
                    check_vm(y != 0, "CoreLib rem.un by zero");
                    push(Val::i32(x % y));
                }
                break;
            }
            case 0x5fu: { // and
                const Val b = pop(), a = pop();
                if (a.tag == VTag::I64 || b.tag == VTag::I64) push(Val::i64(a.bits & b.bits));
                else push(Val::i32(a.as_u32() & b.as_u32()));
                break;
            }
            case 0x60u: { // or
                const Val b = pop(), a = pop();
                if (a.tag == VTag::I64 || b.tag == VTag::I64) push(Val::i64(a.bits | b.bits));
                else push(Val::i32(a.as_u32() | b.as_u32()));
                break;
            }
            case 0x61u: { // xor
                const Val b = pop(), a = pop();
                if (a.tag == VTag::I64 || b.tag == VTag::I64) push(Val::i64(a.bits ^ b.bits));
                else push(Val::i32(a.as_u32() ^ b.as_u32()));
                break;
            }
            case 0x62u: { // shl
                const Val b = pop(), a = pop();
                if (a.tag == VTag::I64) push(Val::i64(a.bits << (b.as_u32() & 63u)));
                else push(Val::i32(a.as_u32() << (b.as_u32() & 31u)));
                break;
            }
            case 0x63u: { // shr
                const Val b = pop(), a = pop();
                if (a.tag == VTag::I64) push(Val::i64(static_cast<uint64_t>(a.as_i64() >> (b.as_u32() & 63u))));
                else push(Val::i32(static_cast<uint32_t>(a.as_i32() >> (b.as_u32() & 31u))));
                break;
            }
            case 0x64u: { // shr.un
                const Val b = pop(), a = pop();
                if (a.tag == VTag::I64) push(Val::i64(a.bits >> (b.as_u32() & 63u)));
                else push(Val::i32(a.as_u32() >> (b.as_u32() & 31u)));
                break;
            }
            case 0x65u: { // neg
                const Val a = pop();
                if (a.tag == VTag::I64) push(Val::i64(0ull - a.bits));
                else push(Val::i32(0u - a.as_u32()));
                break;
            }
            case 0x66u: { // not
                const Val a = pop();
                if (a.tag == VTag::I64) push(Val::i64(~a.bits));
                else push(Val::i32(~a.as_u32()));
                break;
            }

            // Conversions
            case 0x67u: push(Val::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(pop().bits))))); break;
            case 0x68u: push(Val::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(pop().bits))))); break;
            case 0x69u: push(Val::i32(pop().as_u32())); break;
            case 0x6au: { const Val v = pop(); push(Val::i64(static_cast<uint64_t>(v.as_i64()))); break; }
            case 0x6du: push(Val::i32(pop().as_u32())); break;
            case 0x6eu: { const Val v = pop(); push(Val::i64(v.tag == VTag::I32 ? static_cast<uint64_t>(v.as_u32()) : v.bits)); break; }
            case 0xd1u: push(Val::i32(static_cast<uint32_t>(static_cast<uint16_t>(pop().bits)))); break;
            case 0xd2u: push(Val::i32(static_cast<uint32_t>(static_cast<uint8_t>(pop().bits)))); break;
            case 0xd3u: { // conv.i
                const Val v = pop();
                if (v.tag == VTag::Ptr) push(v);
                else push(Val::i64(static_cast<uint64_t>(v.as_i64())));
                break;
            }
            case 0xe0u: { // conv.u
                const Val v = pop();
                if (v.tag == VTag::Ptr) push(v);
                else push(Val::i64(v.tag == VTag::I32 ? static_cast<uint64_t>(v.as_u32()) : v.bits));
                break;
            }
            case 0xb3u: case 0xb4u: case 0xb5u: case 0xb6u:
            case 0xb7u: case 0xb8u: case 0xb9u: case 0xbau:
            case 0x82u: case 0x83u: case 0x84u: case 0x85u:
            case 0x86u: case 0x87u: case 0x88u: case 0x89u:
            case 0x8au: case 0x8bu: case 0xd4u: case 0xd5u: {
                const Val v = pop();
                const bool src_un = (ins.op >= 0x82u && ins.op <= 0x8bu);
                const int64_t sv = v.as_i64();
                const uint64_t uv = v.tag == VTag::I32 ? static_cast<uint64_t>(v.as_u32()) : v.bits;
                bool ok = true;
                Val res{};
                if (ins.op == 0xb3u || ins.op == 0x82u) {
                    ok = src_un ? (uv <= 0x7full) : (sv >= -128 && sv <= 127);
                    res = Val::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(uv))));
                } else if (ins.op == 0xb4u || ins.op == 0x86u) {
                    ok = src_un ? (uv <= 0xffull) : (sv >= 0 && sv <= 255);
                    res = Val::i32(static_cast<uint32_t>(uv & 0xffu));
                } else if (ins.op == 0xb5u || ins.op == 0x83u) {
                    ok = src_un ? (uv <= 0x7fffull) : (sv >= -32768 && sv <= 32767);
                    res = Val::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(uv))));
                } else if (ins.op == 0xb6u || ins.op == 0x87u) {
                    ok = src_un ? (uv <= 0xffffull) : (sv >= 0 && sv <= 65535);
                    res = Val::i32(static_cast<uint32_t>(uv & 0xffffu));
                } else if (ins.op == 0xb7u || ins.op == 0x84u) {
                    ok = src_un ? (uv <= 0x7fffffffull) : (sv >= -2147483648ll && sv <= 2147483647ll);
                    res = Val::i32(static_cast<uint32_t>(uv));
                } else if (ins.op == 0xb8u || ins.op == 0x88u) {
                    ok = src_un ? (uv <= 0xffffffffull) : (sv >= 0 && sv <= 0xffffffffll);
                    res = Val::i32(static_cast<uint32_t>(uv));
                } else if (ins.op == 0xb9u || ins.op == 0x85u || ins.op == 0xd4u || ins.op == 0x8au) {
                    ok = src_un ? (uv <= 0x7fffffffffffffffull) : true;
                    res = Val::i64(uv);
                } else {
                    ok = src_un ? true : (sv >= 0);
                    res = Val::i64(uv);
                }
                if (!ok) throw throw_core_ex(g.t_overflow_ex, ins);
                push(res);
                break;
            }
            case 0xd6u: case 0xd7u: case 0xd8u: case 0xd9u: case 0xdau: case 0xdbu: {
                const Val b = pop(), a = pop();
                const bool wide = (a.tag == VTag::I64 || b.tag == VTag::I64);
                bool ovf = false;
                uint64_t r = 0;
                if (ins.op == 0xd6u) { // add.ovf
                    if (wide) {
                        const int64_t x = a.as_i64(), y = b.as_i64();
                        ovf = (y > 0 && x > INT64_MAX - y) || (y < 0 && x < INT64_MIN - y);
                        r = static_cast<uint64_t>(static_cast<uint64_t>(x) + static_cast<uint64_t>(y));
                    } else {
                        const int64_t sum = static_cast<int64_t>(a.as_i32()) + static_cast<int64_t>(b.as_i32());
                        ovf = sum < INT32_MIN || sum > INT32_MAX;
                        r = static_cast<uint32_t>(sum);
                    }
                } else if (ins.op == 0xd7u) { // add.ovf.un
                    if (wide) { ovf = a.bits > UINT64_MAX - b.bits; r = a.bits + b.bits; }
                    else { ovf = a.as_u32() > UINT32_MAX - b.as_u32(); r = a.as_u32() + b.as_u32(); }
                } else if (ins.op == 0xdau) { // sub.ovf
                    if (wide) {
                        const int64_t x = a.as_i64(), y = b.as_i64();
                        ovf = (y < 0 && x > INT64_MAX + y) || (y > 0 && x < INT64_MIN + y);
                        r = static_cast<uint64_t>(static_cast<uint64_t>(x) - static_cast<uint64_t>(y));
                    } else {
                        const int64_t diff = static_cast<int64_t>(a.as_i32()) - static_cast<int64_t>(b.as_i32());
                        ovf = diff < INT32_MIN || diff > INT32_MAX;
                        r = static_cast<uint32_t>(diff);
                    }
                } else if (ins.op == 0xdbu) { // sub.ovf.un
                    if (wide) { ovf = a.bits < b.bits; r = a.bits - b.bits; }
                    else { ovf = a.as_u32() < b.as_u32(); r = a.as_u32() - b.as_u32(); }
                } else if (ins.op == 0xd8u) { // mul.ovf
                    if (wide) {
                        const int64_t x = a.as_i64(), y = b.as_i64();
                        if (x != 0 && y != 0) {
                            if (x == INT64_MIN && y == -1) ovf = true;
                            else if (y == INT64_MIN && x == -1) ovf = true;
                            else ovf = ((x * y) / x) != y;
                        }
                        r = static_cast<uint64_t>(static_cast<uint64_t>(x) * static_cast<uint64_t>(y));
                    } else {
                        const int64_t prod = static_cast<int64_t>(a.as_i32()) * static_cast<int64_t>(b.as_i32());
                        ovf = prod < INT32_MIN || prod > INT32_MAX;
                        r = static_cast<uint32_t>(prod);
                    }
                } else { // mul.ovf.un
                    if (wide) { ovf = b.bits != 0 && a.bits > UINT64_MAX / b.bits; r = a.bits * b.bits; }
                    else { ovf = b.as_u32() != 0 && a.as_u32() > UINT32_MAX / b.as_u32(); r = a.as_u32() * b.as_u32(); }
                }
                if (ovf) throw throw_core_ex(g.t_overflow_ex, ins);
                push(wide ? Val::i64(r) : Val::i32(static_cast<uint32_t>(r)));
                break;
            }

            // Indirect loads/stores
            case 0x46u: push(Val::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(read_u_width(pop().ptr, 1)))))); break;
            case 0x47u: push(Val::i32(static_cast<uint32_t>(read_u_width(pop().ptr, 1)))); break;
            case 0x48u: push(Val::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(read_u_width(pop().ptr, 2)))))); break;
            case 0x49u: push(Val::i32(static_cast<uint32_t>(read_u_width(pop().ptr, 2)))); break;
            case 0x4au: case 0x4bu: push(Val::i32(static_cast<uint32_t>(read_u_width(pop().ptr, 4)))); break;
            case 0x4cu: push(Val::i64(read_u_width(pop().ptr, 8))); break;
            case 0x4du: { // ldind.i
                const Val addr = pop();
                if ((addr.ptr.kind == MemKind::LocalSlot || addr.ptr.kind == MemKind::ObjField ||
                     addr.ptr.kind == MemKind::StaticField || addr.ptr.kind == MemKind::GenericStaticField ||
                     addr.ptr.kind == MemKind::RuntimeTypeCacheSlot || addr.ptr.kind == MemKind::OutSlot) &&
                    addr.ptr.byte_off == 0) {
                    const Val v = read_indirect_ref(addr.ptr);
                    if (v.tag == VTag::Ptr || v.tag == VTag::FnPtr) { push(v); break; }
                }
                push(Val::i64(read_u_width(addr.ptr, 8)));
                break;
            }
            case 0x50u: {
                const auto addr = pop();
                if (addr.tag == VTag::I64) {
                    check_vm(addr.bits && !(addr.bits % 8u) && addr.bits / 8u <= st.gc_handles.size(),
                             "invalid GCHandle dereference");
                    push(st.gc_handles[static_cast<size_t>(addr.bits / 8u) - 1].target);
                } else {
                    push(read_indirect_ref(addr.ptr));
                }
                break;
            }
            case 0x51u: { const Val v = pop(), addr = pop(); write_indirect_ref(addr.ptr, v); break; }
            case 0x52u: { const Val v = pop(), addr = pop(); write_u_width(addr.ptr, 1, v.bits); break; }
            case 0x53u: { const Val v = pop(), addr = pop(); write_u_width(addr.ptr, 2, v.bits); break; }
            case 0x54u: { const Val v = pop(), addr = pop(); write_u_width(addr.ptr, 4, v.bits); break; }
            case 0x55u: { const Val v = pop(), addr = pop(); write_u_width(addr.ptr, 8, v.bits); break; }
            case 0xdfu: { // stind.i
                const Val v = pop(), addr = pop();
                if ((addr.ptr.kind == MemKind::LocalSlot || addr.ptr.kind == MemKind::ObjField ||
                     addr.ptr.kind == MemKind::StaticField || addr.ptr.kind == MemKind::GenericStaticField ||
                     addr.ptr.kind == MemKind::RuntimeTypeCacheSlot || addr.ptr.kind == MemKind::OutSlot) &&
                    addr.ptr.byte_off == 0 && (v.tag == VTag::Ptr || v.tag == VTag::FnPtr)) {
                    write_indirect_ref(addr.ptr, v);
                } else {
                    write_u_width(addr.ptr, 8, v.bits);
                }
                break;
            }

            // Typed object indirect ops
            case 0x71u: { // ldobj
                const Val addr = pop();
                const auto ta = g.resolve_type_token(ins.operand, frames[fi].ctx);
                if (ta.is_reference()) {
                    push(read_indirect_ref(addr.ptr));
                } else if (ta.type_token == g.t_ro_span || ta.type_token == g.t_span) {
                    Val v = read_indirect_ref(addr.ptr);
                    if (v.tag != VTag::Span) v = Val::make_span(PtrTarget{}, 0, 0x05u, 1u);
                    push(std::move(v));
                } else if (ta.width > 0) {
                    const uint64_t raw = read_u_width(addr.ptr, ta.width);
                    push(ta.width == 8 ? Val::i64(raw)
                                       : Val::i32(static_cast<uint32_t>(sign_extend_tag(raw, ta.elem))));
                } else {
                    Val v = read_indirect_ref(addr.ptr);
                    if (v.is_null() && is_value_struct_def(g, ta.type_token)) {
                        v = Val::obj(alloc_obj(ta.type_token, true, ta.nested_args));
                    }
                    push(std::move(v));
                }
                break;
            }
            case 0x81u: { // stobj
                const Val v = pop(), addr = pop();
                const auto ta = g.resolve_type_token(ins.operand, frames[fi].ctx);
                if (ta.is_reference() || ta.type_token == g.t_ro_span || ta.type_token == g.t_span || ta.width == 0) {
                    write_indirect_ref(addr.ptr, v);
                } else {
                    write_u_width(addr.ptr, ta.width, v.bits);
                }
                break;
            }
            case 0xfe15u: { // initobj
                const Val addr = pop();
                const auto ta = g.resolve_type_token(ins.operand, frames[fi].ctx);
                if (ta.is_reference()) {
                    write_indirect_ref(addr.ptr, Val::null_val());
                } else if (ta.type_token == g.t_ro_span || ta.type_token == g.t_span) {
                    const uint8_t et = !ta.nested_args.empty() ? ta.nested_args[0].elem : 0x05u;
                    const uint8_t w = !ta.nested_args.empty() ? ta.nested_args[0].width : 1u;
                    write_indirect_ref(addr.ptr, Val::make_span(PtrTarget{}, 0, et, w ? w : 1u));
                } else if (ta.width > 0) {
                    write_u_width(addr.ptr, ta.width, 0);
                } else {
                    write_indirect_ref(addr.ptr, Val::obj(alloc_obj(ta.type_token, true, ta.nested_args)));
                }
                break;
            }
            case 0xfe1cu: { // sizeof
                const auto ta = g.resolve_type_token(ins.operand, frames[fi].ctx);
                if (ta.width > 0) push(Val::i32(ta.width));
                else if (ta.type_token == g.t_ro_span || ta.type_token == g.t_span) push(Val::i32(16));
                else push(Val::i32(8));
                break;
            }
            case 0xfe0fu: { // localloc
                const uint32_t bytes = pop().as_u32();
                const uint32_t blk = alloc_stack_block(bytes);
                PtrTarget p{};
                p.kind = MemKind::StackBytes;
                p.id = blk;
                p.span_len = bytes;
                p.elem_width = 1;
                push(Val::make_ptr(p));
                break;
            }

            // Instance fields
            case 0x7bu: { // ldfld
                const Val obj = pop();
                uint32_t fdef = 0, owner_def = 0;
                std::vector<TypeArg> otargs;
                resolve_field(ins.operand, fdef, owner_def, otargs);
                push(read_instance_field(obj, fdef, owner_def, otargs));
                break;
            }
            case 0x7cu: { // ldflda
                const Val obj = pop();
                uint32_t fdef = 0, owner_def = 0;
                std::vector<TypeArg> otargs;
                resolve_field(ins.operand, fdef, owner_def, otargs);
                push(Val::make_ptr(address_instance_field(obj, fdef, owner_def, otargs)));
                break;
            }
            case 0x7du: { // stfld
                const Val val = pop(), obj = pop();
                uint32_t fdef = 0, owner_def = 0;
                std::vector<TypeArg> otargs;
                resolve_field(ins.operand, fdef, owner_def, otargs);
                write_instance_field(obj, fdef, owner_def, otargs, val);
                break;
            }

            // Static fields
            case 0x7eu: { // ldsfld
                uint32_t fdef = 0, owner_def = 0;
                std::vector<TypeArg> otargs;
                resolve_field(ins.operand, fdef, owner_def, otargs);
                const auto fname = field_name_of(fdef);
                // Fast built-in readonly statics that have no .cctor dependency issues:
                if (fname == "s_table" && g.name_by_type.at(owner_def) ==
                    "System.Runtime.CompilerServices.CastHelpers") {
                    // A VM-provided, initially empty two-bucket cache. HashShift and TableMask
                    // occupy the first two words. The managed lookup resolves misses normally.
                    auto& table = st.statics[fdef];
                    if (table.is_null()) {
                        const uint32_t words = static_cast<uint32_t>(3 * sizeof(void*) / 4);
                        table = Val::arr(alloc_array(g.prim_type_def.at(8), 0, 8, 3 * words, false));
                        auto& data = st.arrays.at(static_cast<size_t>(table.bits) - 1).bytes;
                        write_u32_le(data.data(), static_cast<uint32_t>(sizeof(void*) * 8u - 1u));
                        write_u32_le(data.data() + 4, 1);
                    }
                    push(table);
                    break;
                }
                if (owner_def == g.t_string && fname == "Empty") {
                    push(Val::str(strings.create(u"")));
                    break;
                }
                if (fname == "IsLittleEndian") {
                    push(Val::i32(1));
                    break;
                }
                if (owner_def == g.prim_type_def.at(0x18u) && fname == "Zero") {
                    push(Val::i64(0));
                    break;
                }
                if (owner_def == g.t_runtime_type) {
                    if (fname == "ValueType") { push(Val::rtype(g.t_value_type)); break; }
                    if (fname == "ObjectType") { push(Val::rtype(g.t_object)); break; }
                    if (fname == "StringType") { push(Val::rtype(g.t_string)); break; }
                }
                ensure_cctor(owner_def, otargs, method, ins);
                if (otargs.empty()) {
                    const auto it = st.statics.find(fdef);
                    push(it == st.statics.end() ? Val::null_val() : copy_if_struct(it->second));
                } else {
                    const auto it = st.generic_statics.find({fdef, encode_type_args(otargs)});
                    push(it == st.generic_statics.end() ? Val::null_val() : copy_if_struct(it->second));
                }
                break;
            }
            case 0x7fu: { // ldsflda
                uint32_t fdef = 0, owner_def = 0;
                std::vector<TypeArg> otargs;
                resolve_field(ins.operand, fdef, owner_def, otargs);
                const auto rva_it = g.field_rva_off.find(fdef);
                if (rva_it != g.field_rva_off.end()) {
                    PtrTarget p{};
                    p.kind = MemKind::RvaData;
                    p.id = rva_it->second;
                    p.elem_width = 1;
                    push(Val::make_ptr(p));
                    break;
                }
                ensure_cctor(owner_def, otargs, method, ins);
                PtrTarget p{};
                if (otargs.empty()) {
                    p.kind = MemKind::StaticField;
                    p.extra = fdef;
                } else {
                    p.kind = MemKind::GenericStaticField;
                    p.extra = fdef;
                    p.gkey = encode_type_args(otargs);
                }
                p.elem_width = 8;
                push(Val::make_ptr(p));
                break;
            }
            case 0x80u: { // stsfld
                const Val val = pop();
                uint32_t fdef = 0, owner_def = 0;
                std::vector<TypeArg> otargs;
                resolve_field(ins.operand, fdef, owner_def, otargs);
                if (otargs.empty()) {
                    st.statics[fdef] = copy_if_struct(val);
                } else {
                    st.generic_statics[{fdef, encode_type_args(otargs)}] = copy_if_struct(val);
                }
                break;
            }

            // Arrays
            case 0x8du: { // newarr
                const int64_t len = pop().as_i64();
                if (len < 0) throw throw_core_ex(g.t_overflow_ex, ins);
                const auto ta = g.resolve_type_token(ins.operand, frames[fi].ctx);
                const bool is_ref = ta.is_reference();
                const uint32_t etok = ta.enum_token ? pack_caller_type(ta.enum_token) : ta.type_token;
                const uint8_t etag = is_ref ? (ta.elem == 0x0eu ? 0x0eu : 0x1cu) : ta.elem;
                push(Val::arr(alloc_array(etok, ta.enum_token, etag, static_cast<uint32_t>(len), is_ref)));
                break;
            }
            case 0x8eu: { // ldlen
                const Val a = pop();
                check_vm(a.tag == VTag::Array && a.bits && a.bits <= st.arrays.size(), "ldlen on non-array");
                push(Val::i64(st.arrays[static_cast<size_t>(a.bits) - 1].length));
                break;
            }
            case 0x8fu: { // ldelema
                const int64_t idx = pop().as_i64();
                const Val av = pop();
                check_vm(av.tag == VTag::Array && av.bits && av.bits <= st.arrays.size(), "ldelema non-array");
                const auto& a = st.arrays[static_cast<size_t>(av.bits) - 1];
                if (idx < 0 || static_cast<uint64_t>(idx) >= a.length) throw throw_core_ex(g.t_index_oor_ex, ins);
                PtrTarget p{};
                p.id = static_cast<uint32_t>(av.bits);
                if (a.is_ref) {
                    p.kind = MemKind::ArrayRefs;
                    p.byte_off = idx;
                    p.elem_width = 8;
                } else {
                    p.kind = MemKind::ArrayBytes;
                    p.byte_off = idx * static_cast<int64_t>(a.elem_width);
                    p.elem_width = a.elem_width;
                }
                push(Val::make_ptr(p));
                break;
            }
            case 0x90u: case 0x91u: case 0x92u: case 0x93u: case 0x94u:
            case 0x95u: case 0x96u: case 0x97u: case 0x9au: case 0xa3u: {
                const int64_t idx = pop().as_i64();
                const Val av = pop();
                check_vm(av.tag == VTag::Array && av.bits && av.bits <= st.arrays.size(), "ldelem non-array");
                const auto& a = st.arrays[static_cast<size_t>(av.bits) - 1];
                if (idx < 0 || static_cast<uint64_t>(idx) >= a.length) throw throw_core_ex(g.t_index_oor_ex, ins);
                if (ins.op == 0x9au || (ins.op == 0xa3u && a.is_ref)) {
                    push(a.refs[static_cast<size_t>(idx)]);
                } else {
                    uint8_t w = a.elem_width;
                    uint8_t et = a.elem_tag;
                    if (ins.op == 0x90u) { w = 1; et = 0x04u; }
                    else if (ins.op == 0x91u) { w = 1; et = 0x05u; }
                    else if (ins.op == 0x92u) { w = 2; et = 0x06u; }
                    else if (ins.op == 0x93u) { w = 2; et = 0x07u; }
                    else if (ins.op == 0x94u) { w = 4; et = 0x08u; }
                    else if (ins.op == 0x95u) { w = 4; et = 0x09u; }
                    else if (ins.op == 0x96u || ins.op == 0x97u) { w = 8; et = 0x0au; }
                    PtrTarget p{};
                    p.kind = MemKind::ArrayBytes;
                    p.id = static_cast<uint32_t>(av.bits);
                    p.byte_off = idx * static_cast<int64_t>(a.elem_width);
                    const uint64_t raw = read_u_width(p, w);
                    push(w == 8 ? Val::i64(raw)
                                : Val::i32(static_cast<uint32_t>(sign_extend_tag(raw, et))));
                }
                break;
            }
            case 0x9bu: case 0x9cu: case 0x9du: case 0x9eu:
            case 0x9fu: case 0xa2u: case 0xa4u: {
                const Val val = pop();
                const int64_t idx = pop().as_i64();
                const Val av = pop();
                check_vm(av.tag == VTag::Array && av.bits && av.bits <= st.arrays.size(), "stelem non-array");
                auto& a = st.arrays[static_cast<size_t>(av.bits) - 1];
                if (idx < 0 || static_cast<uint64_t>(idx) >= a.length) throw throw_core_ex(g.t_index_oor_ex, ins);
                if (ins.op == 0xa2u || (ins.op == 0xa4u && a.is_ref)) {
                    a.refs[static_cast<size_t>(idx)] = val;
                } else {
                    PtrTarget p{};
                    p.kind = MemKind::ArrayBytes;
                    p.id = static_cast<uint32_t>(av.bits);
                    p.byte_off = idx * static_cast<int64_t>(a.elem_width);
                    write_u_width(p, a.elem_width, val.bits);
                }
                break;
            }

            // Token / boxing / type checks
            case 0xd0u: { // ldtoken
                if ((ins.operand >> 24) == 4u) {
                    push(Val::i64(ins.operand));
                } else {
                    const auto ta = g.resolve_type_token(ins.operand, frames[fi].ctx);
                    const uint32_t tok = ta.enum_token ? pack_caller_type(ta.enum_token) : ta.type_token;
                    const uint32_t rth_id = alloc_obj(g.t_runtime_type_handle, true);
                    // Populate m_type field on RuntimeTypeHandle struct.
                    const uint32_t rid = g.t_runtime_type_handle & kMask;
                    const uint32_t fstart = g.core.tables.get(2, rid, 4);
                    st.objs[rth_id - 1].fields[0x04000000u | fstart] = Val::rtype(tok);
                    push(Val::obj(rth_id));
                }
                break;
            }
            case 0x8cu: { // box
                const Val v = pop();
                const auto ta = g.resolve_type_token(ins.operand, frames[fi].ctx);
                if (ta.is_reference()) {
                    push(v);
                } else {
                    const uint32_t tok = ta.enum_token ? pack_caller_type(ta.enum_token) : ta.type_token;
                    const uint64_t raw = mask_width(v.bits, ta.width ? ta.width : 8u);
                    push(Val::box(alloc_box(tok, ta.elem, raw)));
                }
                break;
            }
            case 0x79u: { // unbox
                const Val v = pop();
                const auto ta = g.resolve_type_token(ins.operand, frames[fi].ctx);
                if (v.is_null() || v.tag != VTag::Box || !v.bits)
                    throw throw_core_ex(g.t_invalid_cast_ex, ins);
                const auto& b = st.boxes[static_cast<size_t>(v.bits) - 1];
                const bool compat = ta.enum_token
                    ? (b.type_tok == pack_caller_type(ta.enum_token) ||
                       (!is_caller_type(b.type_tok) && b.elem_tag == ta.elem))
                    : (b.elem_tag == ta.elem ||
                       (tag_width(b.elem_tag) == ta.width && ((b.elem_tag ^ ta.elem) == 1u) &&
                        b.elem_tag >= 4u && b.elem_tag <= 11u));
                if (!compat) throw throw_core_ex(g.t_invalid_cast_ex, ins);
                PtrTarget p{};
                p.kind = MemKind::BoxBytes;
                p.id = static_cast<uint32_t>(v.bits);
                p.elem_width = ta.width ? ta.width : 1u;
                push(Val::make_ptr(p));
                break;
            }
            case 0xa5u: { // unbox.any
                const Val v = pop();
                const auto ta = g.resolve_type_token(ins.operand, frames[fi].ctx);
                if (ta.is_reference()) {
                    if (!v.is_null() && !is_type_assignable(ta.type_token, v, &ta))
                        throw throw_core_ex(g.t_invalid_cast_ex, ins);
                    push(v);
                } else {
                    if (v.is_null() || v.tag != VTag::Box || !v.bits)
                        throw throw_core_ex(g.t_invalid_cast_ex, ins);
                    const auto& b = st.boxes[static_cast<size_t>(v.bits) - 1];
                    const bool compat = ta.enum_token
                        ? (b.type_tok == pack_caller_type(ta.enum_token) ||
                           (!is_caller_type(b.type_tok) && b.elem_tag == ta.elem))
                        : (b.elem_tag == ta.elem ||
                           (tag_width(b.elem_tag) == ta.width && ((b.elem_tag ^ ta.elem) == 1u) &&
                            b.elem_tag >= 4u && b.elem_tag <= 11u));
                    if (!compat) throw throw_core_ex(g.t_invalid_cast_ex, ins);
                    push(ta.width == 8 ? Val::i64(b.raw_bits)
                                       : Val::i32(static_cast<uint32_t>(sign_extend_tag(b.raw_bits, ta.elem))));
                }
                break;
            }
            case 0x74u: { // castclass
                const Val v = pop();
                if (v.is_null()) { push(Val::null_val()); break; }
                const auto ta = g.resolve_type_token(ins.operand, frames[fi].ctx);
                if (ta.is_array) {
                    if (v.tag != VTag::Array) throw throw_core_ex(g.t_invalid_cast_ex, ins);
                    push(v);
                } else if (!is_type_assignable(ta.type_token, v, &ta)) {
                    throw throw_core_ex(g.t_invalid_cast_ex, ins);
                } else {
                    push(v);
                }
                break;
            }
            case 0x75u: { // isinst
                const Val v = pop();
                if (v.is_null()) { push(Val::null_val()); break; }
                const auto ta = g.resolve_type_token(ins.operand, frames[fi].ctx);
                if (ta.is_array) {
                    push(v.tag == VTag::Array ? v : Val::null_val());
                } else {
                    push(is_type_assignable(ta.type_token, v, &ta) ? v : Val::null_val());
                }
                break;
            }

            // Calls & object construction
            case 0x29u: { // calli (BoxCache allocator)
                const Val ftn = pop();
                check_vm(ftn.tag == VTag::FnPtr && ftn.bits == kAllocSentinel, "unsupported CoreLib calli");
                const Val first_arg = pop();
                const uint32_t ttok = static_cast<uint32_t>(first_arg.bits);
                const uint8_t et = type_primitive_cor_elem(ttok);
                push(Val::box(alloc_box(ttok, et, 0)));
                break;
            }
            case 0x28u: case 0x6fu: case 0x73u: {
                auto [decl_md, callee_ctx] = g.resolve_call_operand(ins.operand, frames[fi].ctx);
                const auto& decl_m = g.method_def(decl_md);
                const bool is_newobj = (ins.op == 0x73u);
                const bool has_this = (decl_m.calling_convention & 0x20u) != 0;
                const uint32_t pop_count = is_newobj ? decl_m.parameter_count
                                                     : (decl_m.parameter_count + (has_this ? 1u : 0u));
                std::vector<Val> call_args(pop_count + (is_newobj ? 1u : 0u));
                for (uint32_t i = pop_count; i > 0; --i) {
                    call_args[i - 1 + (is_newobj ? 1u : 0u)] = pop();
                }

                uint32_t target_md = decl_md;
                uint32_t new_obj_id = 0;
                bool new_is_struct = false;
                uint32_t tmp_local_idx = 0;

                if (is_newobj) {
                    const uint32_t owner_def = g.core.owners.at(decl_md);
                    if (owner_def == g.t_string && decl_m.rva == 0) {
                        Val svc_out{};
                        check_vm(try_vm_service(decl_md, ins, method, callee_ctx, call_args, svc_out),
                                 "unsupported String.ctor");
                        push(std::move(svc_out));
                        break;
                    }
                    if (owner_def == g.t_ro_span || owner_def == g.t_span) {
                        new_is_struct = true;
                        const uint8_t et = !callee_ctx.type_args.empty() ? callee_ctx.type_args[0].elem : 0x05u;
                        const uint8_t w = !callee_ctx.type_args.empty() ? callee_ctx.type_args[0].width : 1u;
                        tmp_local_idx = static_cast<uint32_t>(frames[fi].locals.size());
                        frames[fi].locals.push_back(Val::make_span(PtrTarget{}, 0, et, w ? w : 1u));
                        PtrTarget tp{};
                        tp.kind = MemKind::LocalSlot;
                        tp.id = static_cast<uint32_t>(fi);
                        tp.extra = static_cast<uint32_t>(frames[fi].args.size()) + tmp_local_idx;
                        call_args[0] = Val::make_ptr(tp);
                    } else if (is_value_struct_def(g, owner_def)) {
                        new_is_struct = true;
                        tmp_local_idx = static_cast<uint32_t>(frames[fi].locals.size());
                        frames[fi].locals.push_back(Val::obj(alloc_obj(owner_def, true, callee_ctx.type_args)));
                        PtrTarget tp{};
                        tp.kind = MemKind::LocalSlot;
                        tp.id = static_cast<uint32_t>(fi);
                        tp.extra = static_cast<uint32_t>(frames[fi].args.size()) + tmp_local_idx;
                        call_args[0] = Val::make_ptr(tp);
                    } else {
                        new_obj_id = alloc_obj(owner_def, false, callee_ctx.type_args);
                        call_args[0] = Val::obj(new_obj_id);
                    }
                } else if (ins.op == 0x6fu || (ins.constraint && !has_this)) {
                    if (ins.constraint != 0) {
                        const auto cta = g.resolve_type_token(ins.constraint, frames[fi].ctx);
                        if (has_this && cta.is_reference()) {
                            check_vm(!call_args.empty() && call_args[0].tag == VTag::Ptr,
                                     "constrained ref call expects pointer");
                            call_args[0] = read_indirect_ref(call_args[0].ptr);
                            target_md = resolve_virtual_target(decl_md, call_args[0], nullptr, callee_ctx);
                        } else {
                            target_md = resolve_virtual_target(decl_md,
                                call_args.empty() ? Val::null_val() : call_args[0], &cta, callee_ctx);
                            if (has_this) {
                                const uint32_t resolved_owner = g.core.owners.at(target_md);
                                if (resolved_owner == g.t_object || resolved_owner == g.t_value_type ||
                                    resolved_owner == g.t_enum) {
                                    const uint32_t btok = cta.enum_token ? pack_caller_type(cta.enum_token)
                                                                         : cta.type_token;
                                    const uint64_t raw = read_u_width(call_args[0].ptr, cta.width ? cta.width : 8u);
                                    call_args[0] = Val::box(alloc_box(btok, cta.elem, raw));
                                }
                            }
                        }
                    } else {
                        check_vm(!call_args.empty(), "callvirt missing receiver");
                        if (call_args[0].is_null()) throw throw_core_ex(g.t_exception, ins);
                        target_md = resolve_virtual_target(decl_md, call_args[0], nullptr, callee_ctx);
                    }
                }

                // Check genuine VM boundary service before executing IL body.
                Val svc_out{};
                if (try_vm_service(target_md, ins, method, callee_ctx, call_args, svc_out)) {
                    if (is_newobj) {
                        if (new_is_struct) {
                            Val constructed = frames[fi].locals[tmp_local_idx];
                            frames[fi].locals.pop_back();
                            push(std::move(constructed));
                        } else {
                            push(Val::obj(new_obj_id));
                        }
                    } else {
                        uint8_t re = 0;
                        if (!parse_signature_return_void(g.core, g.method_def(target_md), re))
                            push(std::move(svc_out));
                    }
                    break;
                }

                const auto& callee_dm = g.get_decoded(target_md);
                emit_event(method, ins, *callee_dm.method, "enter");
                Val ret{};
                try {
                    ret = run_frame(callee_dm, std::move(call_args), std::move(callee_ctx));
                } catch (...) {
                    if (new_is_struct) frames[fi].locals.pop_back();
                    emit_event(method, ins, *callee_dm.method, "unwind");
                    throw;
                }
                emit_event(method, ins, *callee_dm.method, "return");

                if (is_newobj) {
                    if (new_is_struct) {
                        Val constructed = frames[fi].locals[tmp_local_idx];
                        frames[fi].locals.pop_back();
                        push(std::move(constructed));
                    } else {
                        push(Val::obj(new_obj_id));
                    }
                } else if (!callee_dm.returns_void) {
                    push(std::move(ret));
                }
                break;
            }

            // Exception handling
            case 0x7au: { // throw
                const Val ex = pop();
                check_vm(ex.tag == VTag::Obj && ex.bits, "throw null or non-object");
                emit_throw(method, ins);
                throw ManagedThrow{static_cast<uint32_t>(ex.bits), &method, ins.il};
            }
            case 0xfe1au: { // rethrow
                check_vm(!active_exceptions.empty(), "rethrow without active exception");
                if (trace) {
                    Instruction edge{};
                    edge.il = ins.il;
                    edge.op = 0xfe1au;
                    edge.operand = 0;
                    trace(method, edge, method, "rethrow");
                }
                throw active_exceptions.back();
            }
            case 0xddu: case 0xdeu: { // leave / leave.s
                frames[fi].stack.clear();
                bool ran_finally = false;
                for (const auto& eh : dm.handlers) {
                    if (eh.flags == 2u && pc >= eh.try_start && pc < eh.try_end &&
                        (ins.target < eh.try_start || ins.target >= eh.try_end)) {
                        finally_stack.push_back(PendingFinally{false, {}, ins.target, eh.handler_end});
                        frames[fi].pc = eh.handler_start;
                        ran_finally = true;
                        break;
                    }
                }
                if (!ran_finally) frames[fi].pc = ins.target;
                break;
            }
            case 0xdcu: { // endfinally
                check_vm(!finally_stack.empty(), "endfinally without pending block");
                const PendingFinally pf = finally_stack.back();
                finally_stack.pop_back();
                if (pf.is_throw) throw pf.mt;
                frames[fi].pc = pf.leave_pc;
                break;
            }
            default:
                fail_vm(5, "unsupported CoreLib IL opcode");
            }
        } catch (const ManagedThrow& mt) {
            bool handled = false;
            for (const auto& eh : dm.handlers) {
                if (pc < eh.try_start || pc >= eh.try_end) continue;
                if (eh.flags == 0u) {
                    const auto ta = g.resolve_type_token(eh.catch_token, frames[fi].ctx);
                    if (is_type_assignable(ta.type_token, Val::obj(mt.ex_obj_id), &ta)) {
                        frames[fi].stack.clear();
                        frames[fi].stack.push_back(Val::obj(mt.ex_obj_id));
                        active_exceptions.push_back(mt);
                        frames[fi].pc = eh.handler_start;
                        handled = true;
                        break;
                    }
                } else if (eh.flags == 2u) {
                    frames[fi].stack.clear();
                    finally_stack.push_back(PendingFinally{true, mt, 0u, eh.handler_end});
                    frames[fi].pc = eh.handler_start;
                    handled = true;
                    break;
                }
            }
            if (!handled) throw;
        }
    }
}

}  // namespace enum_parse_detail

LinkedEnumParse::LinkedEnumParse(const Module& core, uint32_t declaration, const Request& request)
    : graph_(std::make_shared<Graph>(core, declaration, request)) {}

LinkedEnumParse::Entry LinkedEnumParse::entry() const { return graph_->request.entry; }
uint32_t LinkedEnumParse::enum_token() const { return graph_->request.enum_token; }
uint8_t LinkedEnumParse::storage_tag() const { return graph_->request.storage_tag; }
const Method& LinkedEnumParse::target() const { return graph_->method_def(graph_->declaration); }
const Image& LinkedEnumParse::image() const { return graph_->core.image; }
const Signature& LinkedEnumParse::signature() const { return graph_->request.signature; }
const Type& LinkedEnumParse::owner() const { return graph_->request.owner; }
size_t LinkedEnumParse::bytes() const { return graph_->decoded_bytes; }

LinkedEnumParse::Output LinkedEnumParse::execute(
    const std::vector<Input>& inputs, StringPool& strings, Chars& chars,
    Cache& cache, uint64_t& budget, uint32_t depth,
    const Trace& trace, const Resource& resource,
    const EnumResolver& enum_resolver,
    const TypeNameResolver& type_name_resolver,
    const HasFlagsResolver& has_flags_resolver) const {
    using namespace enum_parse_detail;
    if (!cache.state) cache.state = std::make_shared<Cache::State>();
    const auto& g = *graph_;
    Runner runner(g, strings, chars, *cache.state, budget, depth, trace, resource,
                  enum_resolver, type_name_resolver, has_flags_resolver);

    TypeContext root_ctx{};
    if (g.request.enum_token != 0) {
        TypeArg ta{};
        ta.elem = g.request.storage_tag;
        ta.enum_token = g.request.enum_token;
        ta.type_token = pack_caller_type(g.request.enum_token);
        ta.width = tag_width(g.request.storage_tag);
        root_ctx.method_args.push_back(ta);
    }

    auto pack_runtime_type = [&](uint64_t handle) -> Val {
        if (!handle) return Val::null_val();
        const uint32_t id = static_cast<uint32_t>(handle);
        if ((id >> 24) == 2u) return Val::rtype(pack_caller_type(id));
        const uint8_t et = kind_to_cor_elem(static_cast<Kind>(id));
        if (et && g.prim_type_def.count(et)) return Val::rtype(g.prim_type_def.at(et));
        if (id == static_cast<uint32_t>(Kind::SystemArray)) return Val::rtype(g.t_array);
        return Val::rtype(g.t_object);
    };

    auto pack_box = [&](const BoxData& b) -> Val {
        if (!b.present) return Val::null_val();
        if (b.is_string) return Val::str(b.string_id);
        if (b.is_enum) {
            return Val::box(runner.alloc_box(pack_caller_type(b.type_token), b.elem_tag, b.raw_bits));
        }
        if (b.elem_tag && g.prim_type_def.count(b.elem_tag)) {
            return Val::box(runner.alloc_box(g.prim_type_def.at(b.elem_tag), b.elem_tag, b.raw_bits));
        }
        return Val::obj(runner.alloc_obj(g.t_object));
    };

    std::vector<Val> root_args;
    root_args.reserve(inputs.size());
    bool has_out_slot = false;
    for (const auto& in : inputs) {
        if (in.is_out) {
            const uint32_t sid = static_cast<uint32_t>(runner.out_slots.size());
            runner.out_slots.push_back(Val::null_val());
            PtrTarget p{};
            p.kind = MemKind::OutSlot;
            p.id = sid;
            p.elem_width = g.request.storage_tag ? tag_width(g.request.storage_tag) : 8u;
            root_args.push_back(Val::make_ptr(p));
            has_out_slot = true;
            continue;
        }
        switch (in.kind) {
        case Kind::Null: root_args.push_back(Val::null_val()); break;
        case Kind::I32: root_args.push_back(Val::i32(static_cast<uint32_t>(in.bits))); break;
        case Kind::I64: root_args.push_back(Val::i64(in.bits)); break;
        case Kind::String: root_args.push_back(Val::str(static_cast<uint32_t>(in.bits))); break;
        case Kind::RuntimeType: root_args.push_back(pack_runtime_type(in.bits)); break;
        case Kind::ReadOnlyCharSpan: {
            if (in.span_text.empty()) {
                root_args.push_back(Val::make_span(PtrTarget{}, 0, 0x03u, 2u));
            } else {
                runner.host_spans.push_back(in.span_text);
                PtrTarget p{};
                p.kind = MemKind::HostCharSpan;
                p.id = static_cast<uint32_t>(runner.host_spans.size());
                p.span_len = static_cast<uint32_t>(in.span_text.size());
                p.elem_width = 2;
                root_args.push_back(Val::make_span(p, static_cast<uint32_t>(in.span_text.size()), 0x03u, 2u));
            }
            break;
        }
        case Kind::Object: root_args.push_back(pack_box(in.box)); break;
        default: runner.fail_vm(3, "unsupported LinkedEnumParse input kind");
        }
    }

    const auto& root_dm = g.get_decoded(g.declaration);
    Val result{};
    try {
        result = runner.run_frame(root_dm, std::move(root_args), std::move(root_ctx));
    } catch (const ManagedThrow& mt) {
        const auto& ex = runner.st.objs.at(mt.ex_obj_id - 1);
        const auto nm_it = g.name_by_type.find(ex.type_def);
        const char* ex_name = nm_it == g.name_by_type.end() ? "System.Exception" : nm_it->second.c_str();
        uint32_t msg_id = 0, param_id = 0;
        int32_t hresult = 0;
        for (const auto& [fk, fv] : ex.fields) {
            const auto fn = g.field_name.find(fk);
            if (fn == g.field_name.end()) continue;
            if (fn->second == "_message" && fv.tag == VTag::String) msg_id = static_cast<uint32_t>(fv.bits);
            else if (fn->second == "_paramName" && fv.tag == VTag::String) param_id = static_cast<uint32_t>(fv.bits);
            else if (fn->second == "_HResult") hresult = fv.as_i32();
        }
        throw Failure{{6, g.declaration, mt.throw_il, ex_name, &g.core.image}, param_id, msg_id, hresult};
    }

    auto unpack_box = [&](const Val& v) -> BoxData {
        BoxData b{};
        if (v.is_null()) return b;
        if (v.tag == VTag::Box && v.bits) {
            const auto& hb = runner.st.boxes.at(static_cast<size_t>(v.bits) - 1);
            b.present = true;
            b.is_enum = is_caller_type(hb.type_tok);
            b.type_token = b.is_enum ? unpack_caller_type(hb.type_tok) : hb.type_tok;
            b.elem_tag = hb.elem_tag;
            b.raw_bits = hb.raw_bits;
            return b;
        }
        runner.fail_vm(3, "unexpected non-box CoreLib return value");
    };

    Output out{};
    switch (g.request.entry) {
    case Entry::ParseGenericString:
    case Entry::ParseGenericSpan:
    case Entry::ParseGenericStringIgnore:
    case Entry::ParseGenericSpanIgnore: {
        out.has_scalar = true;
        out.scalar_bits = g.request.storage_tag >= 10u
            ? result.bits
            : static_cast<uint64_t>(narrow_to_i32_stack(result.bits, g.request.storage_tag));
        break;
    }
    case Entry::TryParseGenericString:
    case Entry::TryParseGenericSpan:
    case Entry::TryParseGenericStringIgnore:
    case Entry::TryParseGenericSpanIgnore: {
        out.has_scalar = true;
        out.scalar_bits = result.truthy() ? 1ull : 0ull;
        out.has_out_scalar = has_out_slot;
        if (has_out_slot) {
            const uint64_t raw = runner.out_slots[0].bits;
            out.out_scalar_bits = g.request.storage_tag >= 10u
                ? raw
                : static_cast<uint64_t>(narrow_to_i32_stack(raw, g.request.storage_tag));
        }
        break;
    }
    case Entry::ParseTypeString:
    case Entry::ParseTypeSpan:
    case Entry::ParseTypeStringIgnore:
    case Entry::ParseTypeSpanIgnore: {
        out.has_out_box = true;
        out.out_box = unpack_box(result);
        break;
    }
    case Entry::TryParseTypeString:
    case Entry::TryParseTypeSpan:
    case Entry::TryParseTypeStringIgnore:
    case Entry::TryParseTypeSpanIgnore: {
        out.has_scalar = true;
        out.scalar_bits = result.truthy() ? 1ull : 0ull;
        out.has_out_box = has_out_slot;
        if (has_out_slot) out.out_box = unpack_box(runner.out_slots[0]);
        break;
    }
    case Entry::IsDefinedGeneric:
    case Entry::IsDefinedType:
    case Entry::HasFlag: {
        out.has_scalar = true;
        out.scalar_bits = result.truthy() ? 1ull : 0ull;
        break;
    }
    case Entry::GetNameGeneric:
    case Entry::GetNameType: {
        out.has_string = true;
        out.string_id = result.tag == VTag::String ? static_cast<uint32_t>(result.bits) : 0u;
        break;
    }
    case Entry::GetNamesGeneric:
    case Entry::GetNamesType: {
        runner.check_vm(result.tag == VTag::Array && result.bits, "expected string[] from GetNames");
        const auto& a = runner.st.arrays.at(static_cast<size_t>(result.bits) - 1);
        const uint32_t arr_id = strings.new_array(static_cast<int32_t>(a.length));
        for (uint32_t i = 0; i < a.length; ++i) {
            const uint32_t sid = a.refs[i].tag == VTag::String ? static_cast<uint32_t>(a.refs[i].bits) : 0u;
            strings.set_element(arr_id, static_cast<int32_t>(i), sid);
        }
        out.has_string_array = true;
        out.string_array_id = arr_id;
        break;
    }
    case Entry::GetValuesGeneric:
    case Entry::GetValuesType:
    case Entry::GetValuesUnderlyingGeneric:
    case Entry::GetValuesUnderlyingType: {
        runner.check_vm(result.tag == VTag::Array && result.bits, "expected Array from GetValues");
        const auto& a = runner.st.arrays.at(static_cast<size_t>(result.bits) - 1);
        runner.check_vm(!a.is_ref && a.elem_width > 0, "expected primitive/enum array from GetValues");
        out.has_enum_array = true;
        out.array_enum_token = a.enum_token;
        out.array_elem_tag = a.elem_tag;
        out.array_values.resize(a.length);
        for (uint32_t i = 0; i < a.length; ++i) {
            const uint8_t* ptr = a.bytes.data() + static_cast<size_t>(i) * a.elem_width;
            uint64_t raw = 0;
            if (a.elem_width == 1) raw = ptr[0];
            else if (a.elem_width == 2) raw = read_u16_le(ptr);
            else if (a.elem_width == 4) raw = read_u32_le(ptr);
            else raw = read_u64_le(ptr);
            out.array_values[i] = raw;
        }
        break;
    }
    case Entry::GetUnderlyingType: {
        runner.check_vm(result.tag == VTag::RuntimeType && result.bits, "expected RuntimeType from GetUnderlyingType");
        const uint32_t tok = static_cast<uint32_t>(result.bits);
        const auto pit = g.prim_elem_by_def.find(tok);
        runner.check_vm(pit != g.prim_elem_by_def.end(), "unexpected non-primitive underlying type");
        out.has_runtime_type = true;
        out.runtime_type_id = cor_elem_to_kind_id(pit->second);
        break;
    }
    default:
        runner.fail_vm(3, "invalid LinkedEnumParse entry");
    }
    return out;
}

}  // namespace novaclr::vm::typed
