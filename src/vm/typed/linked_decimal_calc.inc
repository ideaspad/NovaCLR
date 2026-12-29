// Included by linked_type_test.cpp. Executes original .NET 10.0.14
// System.Private.CoreLib IL for System.Decimal and System.Math decimal
// arithmetic and rounding operations. Every pointer/byref stays inside
// checked frame-local slots, static FieldRVA tables, or PowerOvfl[] storage.

namespace {
namespace decimal_calc {

constexpr uint32_t max_depth = 32;
constexpr uint32_t max_il_size = 4096;
constexpr uint32_t max_stack_depth = 16;
constexpr uint32_t max_locals_count = 32;
constexpr size_t max_trace_events = 65536;

constexpr std::string_view runtime_identity =
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

uint32_t read_compressed(const std::vector<uint8_t>& bytes, size_t& pos, size_t end) {
    require(pos < end, "truncated decimal signature");
    const uint8_t b0 = bytes[pos++];
    if ((b0 & 0x80u) == 0) return b0;
    if ((b0 & 0xc0u) == 0x80u) {
        require(pos < end, "truncated decimal signature");
        return ((uint32_t{b0 & 0x3fu}) << 8) | bytes[pos++];
    }
    require((b0 & 0xe0u) == 0xc0u && end - pos >= 3, "truncated decimal signature");
    const uint32_t b1 = bytes[pos++];
    const uint32_t b2 = bytes[pos++];
    const uint32_t b3 = bytes[pos++];
    return ((uint32_t{b0 & 0x1fu}) << 24) | (b1 << 16) | (b2 << 8) | b3;
}

uint32_t decode_type_def_or_ref(uint32_t coded) {
    const uint32_t tag = coded & 3u;
    const uint32_t rid = coded >> 2;
    require(rid != 0 && (tag == 0 || tag == 1 || tag == 2), "invalid decimal type token");
    return (tag == 0 ? 0x02000000u : tag == 1 ? 0x01000000u : 0x1b000000u) | rid;
}

int32_t to_i32(uint64_t v) noexcept {
    const uint32_t u = static_cast<uint32_t>(v);
    return u <= 0x7fffffffu ? static_cast<int32_t>(u) : -1 - static_cast<int32_t>(~u);
}

int64_t to_i64(uint64_t v) noexcept {
    return v <= 0x7fffffffffffffffu ? static_cast<int64_t>(v) : -1 - static_cast<int64_t>(~v);
}

enum class VKind : uint8_t {
    Void, I32, I64, NativeInt, Buf, Ptr, PowerArray, String, BoxedEnum, FieldTok, Exception
};

struct TypeDesc {
    VKind kind = VKind::Void;
    uint8_t buf_size = 0; // byte width for Buf (8, 12, 16, 24, 28), 4 for I32, 8 for I64
};

enum class ServiceKind : uint8_t {
    None,
    HardwareFalse,
    UnreachableHw,
    UnsafeAs,
    UnsafeSkipInit,
    UnsafeAdd,
    CreateSpanU32,
    CreateSpanU64,
    IsRefOrContainsRefs,
    SrGetResourceString,
    SrFormat2,
    CtorOverflow,
    CtorDivZero,
    CtorArgOutOfRange,
    CtorArg,
    UnreachableGuard
};

enum class FieldKind : uint8_t {
    None,
    InstanceOffset, // byte offset + width (4 or 8) inside Buf or Ptr
    Buf28Inner,     // ldflda Buf28.Buf24 -> offset +0 keeping full 28-byte limit
    DecimalStatic,  // Decimal static field (Zero..NegativeOne)
    DecCalcPowerArr,// DecCalc.PowerOvflValues
    RvaBytes,       // static FieldRVA byte table (Log2DeBruijn)
    SpanRef,        // ReadOnlySpan._reference
    SpanLen,        // ReadOnlySpan._length
    TupleItem1,     // ValueTuple.Item1 (width = elem_stride or fixed 4/8)
    TupleItem2      // ValueTuple.Item2
};

struct FieldOp {
    FieldKind kind = FieldKind::None;
    uint8_t offset = 0;
    uint8_t width = 0; // 4, 8, or 0 for frame elem_stride
    uint32_t token = 0;
};

struct CallOp {
    ServiceKind service = ServiceKind::None;
    uint32_t target_method = 0; // CoreLib MethodDef token
    uint8_t elem_stride = 0;    // 1/4/8 for ReadOnlySpan<T> and ValueTuple<T,T>
    bool is_value_ctor = false;
    uint8_t value_size = 0;     // byte size of constructed value type
};

struct InsOp {
    CallOp call;
    FieldOp field;
    uint32_t string_id = UINT32_MAX;
    uint32_t table_id = UINT32_MAX;
    uint32_t type_token = 0;
    uint8_t type_size = 0;
};

struct Body {
    Function fn;
    std::vector<TypeDesc> args;
    TypeDesc result;
    std::vector<TypeDesc> locals;
    std::vector<InsOp> ops;
    bool is_ctor = false;
    bool is_generic = false;
    uint8_t value_size = 0;
};

struct StaticTable {
    uint32_t field_token = 0;
    uint8_t elem_size = 0; // 1, 4, or 8
    uint32_t elem_count = 0;
    std::vector<uint8_t> bytes;
};

struct ManagedThrow {
    const char* reason = nullptr;
    std::u16string message;
    std::u16string parameter;
    const Method* method = nullptr;
    uint32_t il = 0;
};

constexpr size_t root_count = 27;

struct RootSpec {
    DecimalCalcRequest::Op op;
    bool math_owner;
    const char* name;
    uint16_t flags;
};

constexpr RootSpec root_specs[root_count] = {
    {DecimalCalcRequest::Op::UnaryPlus, false, "op_UnaryPlus", 0x896},
    {DecimalCalcRequest::Op::Add, false, "Add", 0x96},
    {DecimalCalcRequest::Op::Add, false, "op_Addition", 0x896},
    {DecimalCalcRequest::Op::Subtract, false, "Subtract", 0x96},
    {DecimalCalcRequest::Op::Subtract, false, "op_Subtraction", 0x896},
    {DecimalCalcRequest::Op::Multiply, false, "Multiply", 0x96},
    {DecimalCalcRequest::Op::Multiply, false, "op_Multiply", 0x896},
    {DecimalCalcRequest::Op::Divide, false, "Divide", 0x96},
    {DecimalCalcRequest::Op::Divide, false, "op_Division", 0x896},
    {DecimalCalcRequest::Op::Remainder, false, "Remainder", 0x96},
    {DecimalCalcRequest::Op::Remainder, false, "op_Modulus", 0x896},
    {DecimalCalcRequest::Op::Increment, false, "op_Increment", 0x896},
    {DecimalCalcRequest::Op::Decrement, false, "op_Decrement", 0x896},
    {DecimalCalcRequest::Op::Truncate, false, "Truncate", 0x96},
    {DecimalCalcRequest::Op::Floor, false, "Floor", 0x96},
    {DecimalCalcRequest::Op::Ceiling, false, "Ceiling", 0x96},
    {DecimalCalcRequest::Op::Round1, false, "Round", 0x96},
    {DecimalCalcRequest::Op::RoundDigits, false, "Round", 0x96},
    {DecimalCalcRequest::Op::RoundMode, false, "Round", 0x96},
    {DecimalCalcRequest::Op::RoundDigitsMode, false, "Round", 0x96},
    {DecimalCalcRequest::Op::Truncate, true, "Truncate", 0x96},
    {DecimalCalcRequest::Op::Floor, true, "Floor", 0x96},
    {DecimalCalcRequest::Op::Ceiling, true, "Ceiling", 0x96},
    {DecimalCalcRequest::Op::Round1, true, "Round", 0x96},
    {DecimalCalcRequest::Op::RoundDigits, true, "Round", 0x96},
    {DecimalCalcRequest::Op::RoundMode, true, "Round", 0x96},
    {DecimalCalcRequest::Op::RoundDigitsMode, true, "Round", 0x96},
};

}  // namespace decimal_calc
}  // namespace

struct LinkedDecimalCalc::Program {
    const Module& core;
    uint32_t decimal_type = 0;
    uint32_t deccalc_type = 0;
    uint32_t power_ovfl_type = 0;
    uint32_t buf12_type = 0;
    uint32_t buf16_type = 0;
    uint32_t buf24_type = 0;
    uint32_t buf28_type = 0;
    uint32_t midpoint_type = 0;
    uint32_t ros_type = 0;
    uint32_t tuple2_type = 0;
    uint32_t decimal_cctor = 0;
    uint32_t deccalc_cctor = 0;
    uint32_t int32_compare_to = 0;
    uint32_t ros_ctor = 0;
    uint32_t ros_get_item = 0;
    uint32_t tuple2_ctor = 0;
    uint32_t power_ovfl_field = 0;
    std::set<uint32_t> decimal_static_fields;
    std::map<uint32_t, decimal_calc::Body> bodies;
    std::map<uint32_t, const Method*> services;
    std::map<uint32_t, std::pair<DecimalCalcRequest::Op, bool>> roots;
    std::map<uint32_t, size_t> root_bytes;
    std::vector<std::u16string> user_strings;
    std::map<uint32_t, uint32_t> string_index;
    std::vector<decimal_calc::StaticTable> tables;
    std::map<uint32_t, uint32_t> table_index;

    explicit Program(const Module& module) : core(module) {}
};

namespace {
namespace decimal_calc {

struct Binder : CoreIndex {
    LinkedDecimalCalc::Program& prog;
    metadata::UserStringHeap user_strings;
    uint32_t math_type = 0;
    uint32_t number_type = 0;
    uint32_t sr_type = 0;
    uint32_t bitops_type = 0;
    uint32_t int32_type = 0;
    uint32_t icomp_type = 0;
    uint32_t arg_oor_type = 0;
    uint32_t arg_type = 0;
    uint32_t ovf_type = 0;
    uint32_t div0_type = 0;
    uint32_t throw_helper_type = 0;
    uint32_t type_type = 0;
    uint32_t rt_helpers_type = 0;
    uint32_t unsafe_type = 0;
    uint32_t bmi2_x64_type = 0;
    uint32_t x86base_type = 0;
    uint32_t x86base_x64_type = 0;
    uint32_t lzcnt_type = 0;
    uint32_t rtfh_type = 0;
    uint32_t in_attr_type = 0;
    std::map<uint32_t, FieldOp> field_defs;

    explicit Binder(LinkedDecimalCalc::Program& program)
        : CoreIndex{program.core, {}, {}}, prog(program), user_strings(program.core.pe) {}

    uint32_t find_field(uint32_t owner, std::string_view name, uint32_t expected_flags,
                        const Pattern& sig_pattern, int32_t expected_offset = -1) const {
        const auto& t = core.tables;
        const auto row = owner & mask;
        const auto first = t.get(2, row, 4);
        const auto end = row < t.count(2) ? t.get(2, row + 1, 4) : t.count(4) + 1;
        uint32_t found = 0;
        for (uint32_t i = first; i < end; ++i) {
            if (t.string(t.get(4, i, 1)) != name) continue;
            require(!found && t.get(4, i, 0) == expected_flags &&
                    matches_raw(t.blob(t.get(4, i, 2)), sig_pattern),
                    "invalid CoreLib Decimal field signature or flags");
            found = 0x04000000u | i;
        }
        require(found != 0, "missing CoreLib Decimal field");
        if (expected_offset >= 0) {
            bool has_off = false;
            const auto field_row = found & mask;
            for (uint32_t r = 1; r <= t.count(16); ++r) {
                if (t.get(16, r, 1) != field_row) continue;
                require(!has_off && t.get(16, r, 0) == static_cast<uint32_t>(expected_offset),
                        "invalid CoreLib Decimal field offset");
                has_off = true;
            }
            require(has_off, "missing CoreLib Decimal explicit field offset");
        }
        return found;
    }

    // Matches a signature blob where values >= 0x1000000 are exact TypeDef tokens
    // encoded as compressed TypeDefOrRef (token & mask) << 2.
    bool matches_raw(metadata::FileRange blob, const Pattern& pat) const {
        size_t pos = 0;
        const auto next = [&](uint32_t expected) {
            return pos < blob.size && core.image.bytes.at(blob.offset + pos++) == expected;
        };
        for (const auto part : pat) {
            if (part < 0x100u) {
                if (!next(part)) return false;
            } else {
                const uint32_t coded = (part & mask) << 2;
                if (coded < 0x80u) {
                    if (!next(coded)) return false;
                } else if (coded < 0x4000u) {
                    if (!next(0x80u | (coded >> 8)) || !next(coded & 0xffu)) return false;
                } else {
                    if (!next(0xc0u | (coded >> 24)) || !next((coded >> 16) & 0xffu) ||
                        !next((coded >> 8) & 0xffu) || !next(coded & 0xffu)) return false;
                }
            }
        }
        return pos == blob.size;
    }

    void check_no_explicit_layout(uint32_t owner) const {
        const auto& t = core.tables;
        const auto row = owner & mask;
        const auto first = t.get(2, row, 4);
        const auto end = row < t.count(2) ? t.get(2, row + 1, 4) : t.count(4) + 1;
        for (uint32_t i = 1; i <= t.count(15); ++i)
            require(t.get(15, i, 2) != row, "unexpected Decimal ClassLayout");
        for (uint32_t i = 1; i <= t.count(16); ++i) {
            const auto f = t.get(16, i, 1);
            require(f < first || f >= end, "unexpected Decimal FieldLayout");
        }
    }

    void check_valuetype(uint32_t owner, bool explicit_layout, bool generic_allowed = false) const {
        const auto& t = core.tables;
        const auto row = owner & mask;
        const auto flags = t.get(2, row, 0);
        const auto vt = type("System.ValueType");
        require((flags & 0x18u) == (explicit_layout ? 0x10u : 0x08u) &&
                (flags & 0x1a0u) == 0x100u &&
                t.get(2, row, 3) == ((vt & mask) << 2) &&
                core.classes.at(owner).generic == generic_allowed,
                "invalid CoreLib Decimal ValueType layout");
    }

    void check_midpoint_enum() const {
        const auto& t = core.tables;
        const auto row = prog.midpoint_type & mask;
        const auto en = type("System.Enum");
        require((t.get(2, row, 0) & 0x11bfu) == 0x101u &&
                t.get(2, row, 3) == ((en & mask) << 2) &&
                !core.classes.at(prog.midpoint_type).generic,
                "invalid CoreLib MidpointRounding enum");
        find_field(prog.midpoint_type, "value__", 0x606, {6, 8});
        static constexpr std::pair<const char*, int32_t> members[] = {
            {"ToEven", 0}, {"AwayFromZero", 1}, {"ToZero", 2},
            {"ToNegativeInfinity", 3}, {"ToPositiveInfinity", 4},
        };
        for (const auto& [name, expected] : members) {
            const auto f = find_field(prog.midpoint_type, name, 0x8056, {6, 0x11, prog.midpoint_type});
            const auto coded = ((f & mask) << 2) | 0u;
            bool ok = false;
            for (uint32_t r = 1; r <= t.count(11); ++r) {
                if (t.get(11, r, 1) != coded) continue;
                const auto blob = t.blob(t.get(11, r, 2));
                require(!ok && t.get(11, r, 0) == 8 && blob.size == 4, "invalid MidpointRounding constant");
                const uint32_t raw = metadata::ByteReader(core.image.bytes).read32(blob.offset);
                require(raw == static_cast<uint32_t>(expected), "tampered MidpointRounding value");
                ok = true;
            }
            require(ok, "missing MidpointRounding constant");
        }
    }

    const Method& dec_definition(uint32_t token) const {
        const auto rid = token & mask;
        require(token >> 24 == 6 && rid && rid <= core.image.methods.size(), "decimal requires MethodDef");
        const auto& method = core.image.methods.at(rid - 1);
        const auto& t = core.tables;
        const auto sig = t.blob(t.get(6, rid, 4));
        const auto it = types.find(method.type);
        require(method.token == token && method.rva == t.get(6, rid, 0) && method.impl_flags == t.get(6, rid, 1) &&
                method.flags == t.get(6, rid, 2) && method.name == t.string(t.get(6, rid, 3)) &&
                sig.offset == method.signature_offset && sig.size == method.signature_size &&
                it != types.end() && it->second != 0 && it->second == core.owners.at(token),
                "invalid CoreLib Decimal MethodDef");
        return method;
    }

    const Method& find_method(uint32_t owner, std::string_view name, const Pattern& sig,
                              uint16_t flags = 0, bool check_flags = false) const {
        const auto& t = core.tables;
        const auto row = owner & mask;
        const auto first = t.get(2, row, 5);
        const auto end = row < t.count(2) ? t.get(2, row + 1, 5) : t.count(6) + 1;
        const Method* found = nullptr;
        for (uint32_t rid = first; rid < end; ++rid) {
            if (t.string(t.get(6, rid, 3)) != name) continue;
            if (!matches_raw(t.blob(t.get(6, rid, 4)), sig)) continue;
            const auto& m = dec_definition(0x06000000u | rid);
            require(!found, "ambiguous CoreLib Decimal method");
            if (check_flags) require(m.flags == flags, "invalid CoreLib Decimal method flags");
            found = &m;
        }
        require(found != nullptr, "missing CoreLib Decimal method");
        return *found;
    }

    TypeDesc parse_type(const std::vector<uint8_t>& bytes, size_t& pos, size_t end,
                        uint8_t var0_stride = 0) const {
        require(pos < end, "truncated decimal type");
        while (pos < end && (bytes[pos] == 0x1fu || bytes[pos] == 0x20u)) {
            ++pos;
            (void)read_compressed(bytes, pos, end);
        }
        require(pos < end, "truncated decimal type after mod");
        const uint8_t tag = bytes[pos++];
        switch (tag) {
        case 0x01: return {VKind::Void, 0};
        case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07: case 0x08: case 0x09:
            return {VKind::I32, 4};
        case 0x0a: case 0x0b:
            return {VKind::I64, 8};
        case 0x18: case 0x19:
            return {VKind::NativeInt, 8};
        case 0x0e: return {VKind::String, 8};
        case 0x1c: return {VKind::String, 8}; // object slot (String or BoxedEnum)
        case 0x0f: case 0x10:
            (void)parse_type(bytes, pos, end, var0_stride);
            return {VKind::Ptr, 8};
        case 0x11: {
            const uint32_t tok = decode_type_def_or_ref(read_compressed(bytes, pos, end));
            if (tok == prog.decimal_type || tok == prog.deccalc_type ||
                tok == prog.power_ovfl_type || tok == prog.buf16_type) return {VKind::Buf, 16};
            if (tok == prog.buf12_type) return {VKind::Buf, 12};
            if (tok == prog.buf24_type) return {VKind::Buf, 24};
            if (tok == prog.buf28_type) return {VKind::Buf, 28};
            if (tok == prog.midpoint_type) return {VKind::I32, 4};
            if (tok == rtfh_type) return {VKind::FieldTok, 8};
            throw metadata::ParseError{5, 0, "unsupported Decimal ValueType in signature"};
        }
        case 0x12: {
            const uint32_t tok = decode_type_def_or_ref(read_compressed(bytes, pos, end));
            if (tok == type_type) return {VKind::I64, 8};
            if (tok == arg_oor_type || tok == arg_type || tok == ovf_type || tok == div0_type)
                return {VKind::Exception, 8};
            throw metadata::ParseError{5, 0, "unsupported Decimal class in signature"};
        }
        case 0x15: {
            require(pos < end && bytes[pos] == 0x11u, "expected ValueType GenericInst");
            ++pos;
            const uint32_t tok = decode_type_def_or_ref(read_compressed(bytes, pos, end));
            const uint32_t arity = read_compressed(bytes, pos, end);
            if (tok == prog.ros_type && arity == 1) {
                const auto elem = parse_type(bytes, pos, end, var0_stride);
                require(elem.kind == VKind::I32 || elem.kind == VKind::I64 || elem.kind == VKind::Void,
                        "unsupported ReadOnlySpan element");
                return {VKind::Buf, 16};
            }
            if (tok == prog.tuple2_type && arity == 2) {
                const auto t0 = parse_type(bytes, pos, end, var0_stride);
                const auto t1 = parse_type(bytes, pos, end, var0_stride);
                require(t0.kind == t1.kind && (t0.kind == VKind::I32 || t0.kind == VKind::I64),
                        "unsupported ValueTuple element");
                return {VKind::Buf, static_cast<uint8_t>(t0.kind == VKind::I64 ? 16 : 8)};
            }
            throw metadata::ParseError{5, 0, "unsupported GenericInst in Decimal graph"};
        }
        case 0x1d: {
            const auto elem = parse_type(bytes, pos, end, var0_stride);
            require(elem.kind == VKind::Buf && elem.buf_size == 16, "unsupported array in Decimal graph");
            return {VKind::PowerArray, 8};
        }
        case 0x13: case 0x1e: {
            (void)read_compressed(bytes, pos, end);
            if (var0_stride == 8) return {VKind::I64, 8};
            return {VKind::I32, 4};
        }
        default:
            throw metadata::ParseError{5, 0, "unsupported type tag in Decimal graph"};
        }
    }

    uint32_t add_string(uint32_t token) {
        const auto it = prog.string_index.find(token);
        if (it != prog.string_index.end()) return it->second;
        auto text = user_strings.read_with_control_flags(token, 0, 1024);
        const uint32_t id = static_cast<uint32_t>(prog.user_strings.size());
        prog.user_strings.push_back(std::move(text));
        prog.string_index.emplace(token, id);
        return id;
    }

    uint32_t add_table(uint32_t field_token, uint8_t elem_size) {
        const auto it = prog.table_index.find(field_token);
        if (it != prog.table_index.end()) {
            require(prog.tables[it->second].elem_size == elem_size, "conflicting FieldRVA table element size");
            return it->second;
        }
        StaticTable table;
        table.field_token = field_token;
        table.elem_size = elem_size;
        if (elem_size == 1) {
            table.bytes = metadata::read_core_byte_data(core.pe, core.tables, field_token, 32);
            table.elem_count = 32;
        } else if (elem_size == 4) {
            const auto words = metadata::read_core_u32_data(core.pe, core.tables, field_token);
            require(words.size() == 10, "unexpected UInt32Powers10 length");
            table.elem_count = static_cast<uint32_t>(words.size());
            table.bytes.resize(words.size() * 4);
            for (size_t i = 0; i < words.size(); ++i) {
                table.bytes[i * 4 + 0] = static_cast<uint8_t>(words[i] & 0xffu);
                table.bytes[i * 4 + 1] = static_cast<uint8_t>((words[i] >> 8) & 0xffu);
                table.bytes[i * 4 + 2] = static_cast<uint8_t>((words[i] >> 16) & 0xffu);
                table.bytes[i * 4 + 3] = static_cast<uint8_t>((words[i] >> 24) & 0xffu);
            }
        } else {
            table.bytes = metadata::read_core_u64_bytes(core.pe, core.tables, field_token, 19);
            table.elem_count = 19;
        }
        const uint32_t id = static_cast<uint32_t>(prog.tables.size());
        prog.tables.push_back(std::move(table));
        prog.table_index.emplace(field_token, id);
        return id;
    }

    uint8_t valuetype_size(uint32_t tok) const {
        if (tok == prog.decimal_type || tok == prog.deccalc_type ||
            tok == prog.power_ovfl_type || tok == prog.buf16_type) return 16;
        if (tok == prog.buf12_type) return 12;
        if (tok == prog.buf24_type) return 24;
        if (tok == prog.buf28_type) return 28;
        throw metadata::ParseError{5, 0, "unsupported ValueType token in Decimal IL"};
    }

    FieldOp resolve_field(uint32_t token) {
        const auto table = token >> 24;
        const auto rid = token & mask;
        if (table == 4) {
            const auto it = field_defs.find(token);
            if (it != field_defs.end()) return it->second;
            // Static RVA byte field (Log2DeBruijn)
            const auto& t = core.tables;
            require(rid != 0 && rid <= t.count(4) && (t.get(4, rid, 0) & 0x130u) == 0x130u,
                    "unsupported CoreLib Decimal field");
            const uint32_t tid = add_table(token, 1);
            return {FieldKind::RvaBytes, 0, 1, tid};
        }
        require(table == 10 && rid != 0 && rid <= core.tables.count(10), "invalid Decimal field MemberRef");
        const auto& t = core.tables;
        const uint32_t parent = t.get(10, rid, 0);
        require((parent & 7u) == 4, "expected TypeSpec parent for Decimal field MemberRef");
        const auto spec = t.blob(t.get(27, parent >> 3, 0));
        size_t pos = spec.offset;
        const size_t end = spec.offset + spec.size;
        require(pos + 2 <= end && core.image.bytes[pos] == 0x15u && core.image.bytes[pos + 1] == 0x11u,
                "invalid Decimal GenericInst field owner");
        pos += 2;
        const uint32_t owner = decode_type_def_or_ref(read_compressed(core.image.bytes, pos, end));
        const uint32_t arity = read_compressed(core.image.bytes, pos, end);
        const auto name = t.string(t.get(10, rid, 1));
        if (owner == prog.ros_type && arity == 1) {
            if (name == "_reference") return {FieldKind::SpanRef, 0, 0, token};
            if (name == "_length") return {FieldKind::SpanLen, 8, 4, token};
            throw metadata::ParseError{5, 0, "unsupported ReadOnlySpan field"};
        }
        if (owner == prog.tuple2_type && arity == 2) {
            require(pos < end, "truncated ValueTuple TypeSpec");
            const uint8_t t0 = core.image.bytes[pos];
            uint8_t width = 0;
            if (t0 == 9) width = 4;
            else if (t0 == 11) width = 8;
            else if (t0 == 0x13) width = 0; // open !0 inside ValueTuple`2::.ctor
            else throw metadata::ParseError{5, 0, "unsupported ValueTuple element type"};
            if (name == "Item1") return {FieldKind::TupleItem1, 0, width, token};
            if (name == "Item2") return {FieldKind::TupleItem2, width, width, token};
            throw metadata::ParseError{5, 0, "unsupported ValueTuple field"};
        }
        throw metadata::ParseError{5, 0, "unsupported field MemberRef in Decimal graph"};
    }

    CallOp classify_call(uint32_t operand, uint32_t constraint, uint32_t op, uint32_t depth) {
        const auto& t = core.tables;
        const uint32_t table = operand >> 24;
        const uint32_t rid = operand & mask;
        require(rid != 0, "null Decimal call token");

        // constrained. !!0 / callvirt IComparable<!!0>::CompareTo inside ThrowIfGreaterThan<int>
        if (op == 0x6f) {
            require(constraint != 0 && table == 10 && rid <= t.count(10),
                    "unexpected callvirt in Decimal graph");
            const auto name = t.string(t.get(10, rid, 1));
            require(name == "CompareTo", "unsupported constrained callvirt in Decimal graph");
            bind_body(prog.int32_compare_to, depth + 1);
            return {ServiceKind::None, prog.int32_compare_to, 0, false, 0};
        }
        require(constraint == 0, "unexpected constrained prefix in Decimal graph");

        // MemberRef on constructed ReadOnlySpan<T> or ValueTuple<T,T>
        if (table == 10) {
            require(rid <= t.count(10), "invalid Decimal call MemberRef");
            const uint32_t parent = t.get(10, rid, 0);
            require((parent & 7u) == 4, "expected TypeSpec MemberRef in Decimal graph");
            const auto spec = t.blob(t.get(27, parent >> 3, 0));
            size_t pos = spec.offset;
            const size_t end = spec.offset + spec.size;
            require(pos + 2 <= end && core.image.bytes[pos] == 0x15u && core.image.bytes[pos + 1] == 0x11u,
                    "invalid GenericInst call owner");
            pos += 2;
            const uint32_t owner = decode_type_def_or_ref(read_compressed(core.image.bytes, pos, end));
            const uint32_t arity = read_compressed(core.image.bytes, pos, end);
            const auto name = t.string(t.get(10, rid, 1));
            if (owner == prog.ros_type && arity == 1) {
                require(pos < end, "truncated ReadOnlySpan TypeSpec");
                const uint8_t elem = core.image.bytes[pos++];
                require(pos == end && (elem == 5 || elem == 9 || elem == 11),
                        "unsupported ReadOnlySpan<T> instantiation");
                const uint8_t stride = elem == 5 ? 1u : elem == 9 ? 4u : 8u;
                if (name == ".ctor") {
                    require(op == 0x73 && stride == 1, "invalid ReadOnlySpan.ctor call");
                    bind_body(prog.ros_ctor, depth + 1, true);
                    return {ServiceKind::None, prog.ros_ctor, stride, true, 16};
                }
                if (name == "get_Item") {
                    require(op == 0x28, "invalid ReadOnlySpan.get_Item call");
                    bind_body(prog.ros_get_item, depth + 1, true);
                    return {ServiceKind::None, prog.ros_get_item, stride, false, 0};
                }
                throw metadata::ParseError{5, 0, "unsupported ReadOnlySpan member"};
            }
            if (owner == prog.tuple2_type && arity == 2 && name == ".ctor" && op == 0x73) {
                require(pos + 2 == end, "invalid ValueTuple TypeSpec");
                const uint8_t t0 = core.image.bytes[pos];
                const uint8_t t1 = core.image.bytes[pos + 1];
                require(t0 == t1 && (t0 == 9 || t0 == 11), "unsupported ValueTuple<T,T> instantiation");
                const uint8_t stride = t0 == 9 ? 4u : 8u;
                bind_body(prog.tuple2_ctor, depth + 1, true);
                return {ServiceKind::None, prog.tuple2_ctor, stride, true, static_cast<uint8_t>(stride * 2)};
            }
            throw metadata::ParseError{5, 0, "unsupported MemberRef call in Decimal graph"};
        }

        // MethodSpec
        if (table == 43) {
            require(rid <= t.count(43) && op == 0x28, "invalid Decimal MethodSpec");
            const uint32_t coded = t.get(43, rid, 0);
            require((coded & 1u) == 0, "external MethodSpec in Decimal graph");
            const uint32_t target = 0x06000000u | (coded >> 1);
            const auto& m = dec_definition(target);
            const auto inst = t.blob(t.get(43, rid, 1));
            const uint32_t owner = core.owners.at(target);
            if (owner == unsafe_type && m.name == "As") {
                require(intrinsics.count(target) != 0 &&
                        (matches_raw(inst, {0x0a, 2, 0x11, prog.decimal_type, 0x11, prog.deccalc_type}) ||
                         matches_raw(inst, {0x0a, 2, 0x11, prog.deccalc_type, 0x11, prog.decimal_type})),
                        "invalid Unsafe.As in Decimal graph");
                prog.services.emplace(target, &m);
                return {ServiceKind::UnsafeAs, target, 0, false, 0};
            }
            if (owner == unsafe_type && m.name == "SkipInit") {
                require(intrinsics.count(target) != 0 &&
                        (matches_raw(inst, {0x0a, 1, 0x11, prog.buf12_type}) ||
                         matches_raw(inst, {0x0a, 1, 0x11, prog.buf16_type}) ||
                         matches_raw(inst, {0x0a, 1, 0x11, prog.buf24_type}) ||
                         matches_raw(inst, {0x0a, 1, 0x11, prog.buf28_type})),
                        "invalid Unsafe.SkipInit in Decimal graph");
                prog.services.emplace(target, &m);
                return {ServiceKind::UnsafeSkipInit, target, 0, false, 0};
            }
            if (owner == unsafe_type && m.name == "Add") {
                require(intrinsics.count(target) != 0 && matches_raw(inst, {0x0a, 1, 0x13, 0}),
                        "invalid Unsafe.Add in Decimal graph");
                prog.services.emplace(target, &m);
                return {ServiceKind::UnsafeAdd, target, 0, false, 0};
            }
            if (owner == rt_helpers_type && m.name == "CreateSpan") {
                require(intrinsics.count(target) != 0, "missing CreateSpan intrinsic");
                prog.services.emplace(target, &m);
                if (matches_raw(inst, {0x0a, 1, 9})) return {ServiceKind::CreateSpanU32, target, 4, false, 0};
                if (matches_raw(inst, {0x0a, 1, 11})) return {ServiceKind::CreateSpanU64, target, 8, false, 0};
                throw metadata::ParseError{5, 0, "unsupported CreateSpan instantiation"};
            }
            if (owner == rt_helpers_type && m.name == "IsReferenceOrContainsReferences") {
                require(intrinsics.count(target) != 0 && matches_raw(inst, {0x0a, 1, 0x13, 0}),
                        "invalid IsReferenceOrContainsReferences in Decimal graph");
                prog.services.emplace(target, &m);
                return {ServiceKind::IsRefOrContainsRefs, target, 0, false, 0};
            }
            if (owner == arg_oor_type && m.name == "ThrowIfGreaterThan") {
                require(matches_raw(inst, {0x0a, 1, 8}), "unsupported ThrowIfGreaterThan instantiation");
                bind_body(target, depth + 1, true);
                return {ServiceKind::None, target, 0, false, 0};
            }
            if (owner == arg_oor_type && m.name == "ThrowGreater") {
                prog.services.emplace(target, &m);
                return {ServiceKind::UnreachableGuard, target, 0, false, 0};
            }
            throw metadata::ParseError{5, 0, "unsupported MethodSpec in Decimal graph"};
        }

        // Direct MethodDef
        require(table == 6, "unexpected call table in Decimal graph");
        const auto& m = dec_definition(operand);
        const uint32_t owner = core.owners.at(operand);
        // Hardware capability probes & unreachable hardware intrinsics
        if (owner == bmi2_x64_type || owner == x86base_type || owner == x86base_x64_type || owner == lzcnt_type) {
            prog.services.emplace(operand, &m);
            if (m.name == "get_IsSupported") {
                require(matches_raw(t.blob(t.get(6, rid, 4)), {0, 0, 2}), "invalid get_IsSupported signature");
                return {ServiceKind::HardwareFalse, operand, 0, false, 0};
            }
            return {ServiceKind::UnreachableHw, operand, 0, false, 0};
        }
        // SR resource services
        if (owner == sr_type && m.name == "GetResourceString") {
            require(matches_raw(t.blob(t.get(6, rid, 4)), {0, 1, 0x0e, 0x0e}), "invalid SR.GetResourceString");
            prog.services.emplace(operand, &m);
            return {ServiceKind::SrGetResourceString, operand, 0, false, 0};
        }
        if (owner == sr_type && m.name == "Format") {
            require(matches_raw(t.blob(t.get(6, rid, 4)), {0, 3, 0x0e, 0x0e, 0x1c, 0x1c}), "invalid SR.Format");
            prog.services.emplace(operand, &m);
            return {ServiceKind::SrFormat2, operand, 0, false, 0};
        }
        // Exception constructors
        if (op == 0x73 && m.name == ".ctor") {
            if (owner == ovf_type && matches_raw(t.blob(t.get(6, rid, 4)), {0x20, 1, 1, 0x0e})) {
                prog.services.emplace(operand, &m);
                return {ServiceKind::CtorOverflow, operand, 0, false, 0};
            }
            if (owner == div0_type && matches_raw(t.blob(t.get(6, rid, 4)), {0x20, 0, 1})) {
                prog.services.emplace(operand, &m);
                return {ServiceKind::CtorDivZero, operand, 0, false, 0};
            }
            if (owner == arg_oor_type && matches_raw(t.blob(t.get(6, rid, 4)), {0x20, 2, 1, 0x0e, 0x0e})) {
                prog.services.emplace(operand, &m);
                return {ServiceKind::CtorArgOutOfRange, operand, 0, false, 0};
            }
            if (owner == arg_type && matches_raw(t.blob(t.get(6, rid, 4)), {0x20, 2, 1, 0x0e, 0x0e})) {
                prog.services.emplace(operand, &m);
                return {ServiceKind::CtorArg, operand, 0, false, 0};
            }
            if (owner == prog.decimal_type || owner == prog.power_ovfl_type) {
                bind_body(operand, depth + 1);
                return {ServiceKind::None, operand, 0, true, 16};
            }
            throw metadata::ParseError{5, 0, "unsupported newobj in Decimal graph"};
        }
        // Unreachable ThrowHelper / Type.GetTypeFromHandle inside ReadOnlySpan`1
        if (owner == throw_helper_type || (owner == type_type && m.name == "GetTypeFromHandle")) {
            prog.services.emplace(operand, &m);
            return {ServiceKind::UnreachableGuard, operand, 0, false, 0};
        }
        // Ordinary managed CoreLib method in Decimal / DecCalc / Buf* / Math / BitOperations / SR / Number
        require(owner == prog.decimal_type || owner == prog.deccalc_type || owner == prog.power_ovfl_type ||
                owner == prog.buf12_type || owner == prog.buf16_type || owner == prog.buf24_type ||
                owner == prog.buf28_type || owner == math_type || owner == bitops_type ||
                owner == sr_type || owner == number_type,
                "unexpected external CoreLib method owner in Decimal graph");
        bind_body(operand, depth + 1);
        return {ServiceKind::None, operand, 0, false, 0};
    }

    void bind_body(uint32_t token, uint32_t depth, bool generic_body = false) {
        if (prog.bodies.count(token)) return;
        require(depth <= max_depth, "Decimal CoreLib graph too deep");
        const auto& t = core.tables;
        const auto& m = dec_definition(token);
        const auto rid = token & mask;
        constexpr uint32_t allowed_impl = 0x0348u;
        require(m.rva != 0 && m.il_size != 0 && m.il_size <= max_il_size &&
                !(m.impl_flags & ~allowed_impl) && !m.has_sections,
                "invalid CoreLib Decimal method body");
        const auto header = core.pe.method_body(m.rva, t.offset(6, rid, 0),
                                                {t.count(1), t.count(2), t.count(27)});
        require(!header.has_sections && header.il.offset == m.il_offset && header.il.size == m.il_size &&
                header.max_stack == m.max_stack && m.max_stack <= max_stack_depth &&
                header.local_signature == m.local_signature && m.local_count <= max_locals_count,
                "unsupported CoreLib Decimal method header");

        auto& body = prog.bodies.emplace(token, Body{}).first->second;
        body.fn.method = &m;
        body.fn.origin = &core.image;
        body.fn.owner = core.owners.at(token);
        body.is_ctor = m.name == ".ctor";
        body.is_generic = generic_body;

        // Parse method signature
        const auto sig = t.blob(t.get(6, rid, 4));
        size_t pos = sig.offset;
        const size_t end = sig.offset + sig.size;
        require(pos < end, "empty Decimal method signature");
        const uint8_t cc = core.image.bytes[pos++];
        const bool has_this = (cc & 0x20u) != 0;
        const bool is_gen = (cc & 0x10u) != 0;
        require(has_this == !(m.flags & 0x10u), "inconsistent Decimal static flag");
        if (is_gen) (void)read_compressed(core.image.bytes, pos, end);
        const uint32_t param_count = read_compressed(core.image.bytes, pos, end);
        require(param_count == m.parameter_count, "mismatched Decimal parameter count");
        body.result = parse_type(core.image.bytes, pos, end);
        if (has_this) body.args.push_back({VKind::Ptr, 8});
        for (uint32_t i = 0; i < param_count; ++i) body.args.push_back(parse_type(core.image.bytes, pos, end));
        require(pos == end, "trailing bytes in Decimal method signature");
        if (body.is_ctor) {
            if (body.fn.owner == prog.decimal_type || body.fn.owner == prog.power_ovfl_type ||
                body.fn.owner == prog.ros_type) body.value_size = 16;
            else if (body.fn.owner == prog.tuple2_type) body.value_size = 16;
        }

        // Parse local signature
        if (m.local_signature) {
            require(m.local_signature >> 24 == 17 && header.init_locals == m.init_locals,
                    "invalid Decimal local signature token");
            const auto loc = t.blob(t.get(17, m.local_signature & mask, 0));
            size_t lp = loc.offset;
            const size_t le = loc.offset + loc.size;
            require(lp < le && core.image.bytes[lp++] == 0x07u, "invalid Decimal StandAloneSig");
            const uint32_t lcount = read_compressed(core.image.bytes, lp, le);
            require(lcount == m.local_count, "mismatched Decimal local count");
            body.locals.reserve(lcount);
            for (uint32_t i = 0; i < lcount; ++i) body.locals.push_back(parse_type(core.image.bytes, lp, le));
            require(lp == le, "trailing bytes in Decimal local signature");
        } else {
            require(m.local_count == 0, "missing Decimal local signature");
        }

        decode(core, body.fn);
        body.ops.resize(body.fn.code.size());
        for (size_t i = 0; i < body.fn.code.size(); ++i) {
            const auto& ins = body.fn.code[i];
            require(!ins.tail && !ins.read_only && !ins.alignment && !ins.is_volatile,
                    "unsupported prefix in Decimal IL");
            auto& op = body.ops[i];
            switch (ins.op) {
            case 0x00: // nop
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0x0f: case 0x10:
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d:
            case 0x11: case 0x12: case 0x13:
            case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
            case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20: case 0x21:
            case 0x25: case 0x26: case 0x2a:
            case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f: case 0x30: case 0x31:
            case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37:
            case 0x38: case 0x39: case 0x3a: case 0x3b: case 0x3c: case 0x3d: case 0x3e:
            case 0x3f: case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45:
            case 0x47: case 0x4a: case 0x4b: case 0x4c: case 0x54: case 0x55:
            case 0x58: case 0x59: case 0x5a: case 0x5c: case 0x5e:
            case 0x5f: case 0x60: case 0x61: case 0x62: case 0x63: case 0x64:
            case 0x65: case 0x66:
            case 0x67: case 0x69: case 0x6a: case 0x6d: case 0x6e: case 0xd2: case 0xd3: case 0xe0:
            case 0x7a:
            case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05:
                break;
            case 0x28: case 0x6f: case 0x73:
                op.call = classify_call(ins.operand, ins.constraint, ins.op, depth);
                break;
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f: case 0x80:
                op.field = resolve_field(ins.operand);
                break;
            case 0x72:
                op.string_id = add_string(ins.operand);
                break;
            case 0xd0:
                if (ins.operand >> 24 == 4) {
                    // Look ahead to CreateSpan<uint> vs CreateSpan<ulong>
                    require(i + 1 < body.fn.code.size() && body.fn.code[i + 1].op == 0x28 &&
                            body.fn.code[i + 1].operand >> 24 == 43,
                            "unexpected FieldDef ldtoken in Decimal graph");
                    const auto next_op = classify_call(body.fn.code[i + 1].operand, 0, 0x28, depth);
                    require(next_op.service == ServiceKind::CreateSpanU32 ||
                            next_op.service == ServiceKind::CreateSpanU64,
                            "expected CreateSpan after FieldDef ldtoken");
                    op.table_id = add_table(ins.operand, next_op.elem_stride);
                } else {
                    // ldtoken !0 inside unreachable branch of ReadOnlySpan`1::.ctor
                    require(generic_body && ins.operand >> 24 == 27, "unexpected ldtoken in Decimal graph");
                    op.type_token = ins.operand;
                }
                break;
            case 0x71: case 0x81: case 0xfe15:
                op.type_token = ins.operand;
                op.type_size = valuetype_size(ins.operand);
                break;
            case 0x8c:
                require(ins.operand == prog.midpoint_type, "unsupported box type in Decimal graph");
                op.type_token = ins.operand;
                break;
            case 0x8d: case 0x8f: case 0xa4:
                require(ins.operand == prog.power_ovfl_type, "unsupported array type in Decimal graph");
                op.type_token = ins.operand;
                break;
            default:
                throw metadata::ParseError{5, 0, "unsupported IL opcode in CoreLib Decimal graph"};
            }
        }
    }

    size_t reachable_bytes(uint32_t root_token) const {
        std::set<uint32_t> seen;
        std::vector<uint32_t> stack{root_token};
        size_t total = 0;
        while (!stack.empty()) {
            const uint32_t tok = stack.back();
            stack.pop_back();
            if (!seen.insert(tok).second) continue;
            const auto it = prog.bodies.find(tok);
            if (it == prog.bodies.end()) continue;
            total += it->second.fn.method->il_size;
            for (const auto& op : it->second.ops) {
                if (op.call.service == ServiceKind::None && op.call.target_method)
                    stack.push_back(op.call.target_method);
                if (op.field.kind == FieldKind::DecimalStatic) stack.push_back(prog.decimal_cctor);
                if (op.field.kind == FieldKind::DecCalcPowerArr) stack.push_back(prog.deccalc_cctor);
            }
        }
        return total;
    }

    void bind_all() {
        index();
        prog.decimal_type = type("System.Decimal");
        prog.deccalc_type = type("System.Decimal+DecCalc");
        prog.power_ovfl_type = type("System.Decimal+DecCalc+PowerOvfl");
        prog.buf12_type = type("System.Decimal+DecCalc+Buf12");
        prog.buf16_type = type("System.Decimal+DecCalc+Buf16");
        prog.buf24_type = type("System.Decimal+DecCalc+Buf24");
        prog.buf28_type = type("System.Decimal+DecCalc+Buf28");
        prog.midpoint_type = type("System.MidpointRounding");
        prog.ros_type = type("System.ReadOnlySpan`1");
        auto find_generic = [&](std::string_view name) {
            const auto it = types.find(name);
            require(it != types.end() && it->second != 0 && core.classes.at(it->second).generic,
                    "missing generic CoreLib type in Decimal graph");
            return it->second;
        };
        prog.tuple2_type = find_generic("System.ValueTuple`2");

        math_type = type("System.Math");
        number_type = type("System.Number");
        sr_type = type("System.SR");
        bitops_type = type("System.Numerics.BitOperations");
        int32_type = type("System.Int32");
        icomp_type = find_generic("System.IComparable`1");
        arg_oor_type = type("System.ArgumentOutOfRangeException");
        arg_type = type("System.ArgumentException");
        ovf_type = type("System.OverflowException");
        div0_type = type("System.DivideByZeroException");
        throw_helper_type = type("System.ThrowHelper");
        type_type = type("System.Type");
        rt_helpers_type = type("System.Runtime.CompilerServices.RuntimeHelpers");
        unsafe_type = type("System.Runtime.CompilerServices.Unsafe");
        bmi2_x64_type = type("System.Runtime.Intrinsics.X86.Bmi2+X64");
        x86base_type = type("System.Runtime.Intrinsics.X86.X86Base");
        x86base_x64_type = type("System.Runtime.Intrinsics.X86.X86Base+X64");
        lzcnt_type = type("System.Runtime.Intrinsics.X86.Lzcnt");
        rtfh_type = type("System.RuntimeFieldHandle");
        in_attr_type = type("System.Runtime.InteropServices.InAttribute");

        // Verify all CoreLib value-type layouts & field offsets
        const auto& t = core.tables;
        const auto dec_flags = t.get(2, prog.decimal_type & mask, 0);
        require((dec_flags & 0x11bfu) == 0x109u, "invalid CoreLib Decimal type flags");
        check_valuetype(prog.decimal_type, false);
        check_no_explicit_layout(prog.decimal_type);
        check_valuetype(prog.deccalc_type, true);
        check_valuetype(prog.power_ovfl_type, false);
        check_no_explicit_layout(prog.power_ovfl_type);
        check_valuetype(prog.buf12_type, true);
        check_valuetype(prog.buf16_type, true);
        check_valuetype(prog.buf24_type, true);
        check_valuetype(prog.buf28_type, false);
        check_no_explicit_layout(prog.buf28_type);
        check_midpoint_enum();

        // Decimal instance & static fields
        const uint32_t f_flags = find_field(prog.decimal_type, "_flags", 0x21, {6, 8});
        const uint32_t f_hi = find_field(prog.decimal_type, "_hi32", 0x21, {6, 9});
        const uint32_t f_lo64 = find_field(prog.decimal_type, "_lo64", 0x21, {6, 11});
        require(f_flags + 1 == f_hi && f_hi + 1 == f_lo64, "invalid CoreLib Decimal field order");
        field_defs[f_flags] = {FieldKind::InstanceOffset, 0, 4, f_flags};
        field_defs[f_hi] = {FieldKind::InstanceOffset, 4, 4, f_hi};
        field_defs[f_lo64] = {FieldKind::InstanceOffset, 8, 8, f_lo64};
        for (const auto& [name, flg] : std::initializer_list<std::pair<const char*, uint32_t>>{
                 {"Zero", 0x36}, {"One", 0x36}, {"MinusOne", 0x36}, {"MaxValue", 0x36}, {"MinValue", 0x36},
                 {"AdditiveIdentity", 0x31}, {"MultiplicativeIdentity", 0x31}, {"NegativeOne", 0x31}}) {
            const uint32_t sf = find_field(prog.decimal_type, name, flg, {6, 0x11, prog.decimal_type});
            prog.decimal_static_fields.insert(sf);
            field_defs[sf] = {FieldKind::DecimalStatic, 0, 16, sf};
        }

        // DecCalc fields (exact explicit offsets)
        auto reg_off = [&](uint32_t owner, const char* name, uint32_t flg, uint8_t tag, uint8_t off) {
            const uint32_t f = find_field(owner, name, flg, {6, tag}, off);
            field_defs[f] = {FieldKind::InstanceOffset, off, static_cast<uint8_t>(tag == 11 ? 8 : 4), f};
        };
        reg_off(prog.deccalc_type, "uflags", 1, 9, 0);
        reg_off(prog.deccalc_type, "uhi", 1, 9, 4);
        reg_off(prog.deccalc_type, "ulo", 1, 9, 8);
        reg_off(prog.deccalc_type, "umid", 1, 9, 12);
        reg_off(prog.deccalc_type, "ulomid", 1, 11, 8);
        prog.power_ovfl_field = find_field(prog.deccalc_type, "PowerOvflValues", 0x31,
                                           {6, 0x1d, 0x11, prog.power_ovfl_type});
        field_defs[prog.power_ovfl_field] = {FieldKind::DecCalcPowerArr, 0, 8, prog.power_ovfl_field};

        // PowerOvfl fields (sequential: Hi at 0, MidLo at 8)
        const uint32_t po_hi = find_field(prog.power_ovfl_type, "Hi", 0x26, {6, 9});
        const uint32_t po_ml = find_field(prog.power_ovfl_type, "MidLo", 0x26, {6, 11});
        require(po_hi + 1 == po_ml, "invalid PowerOvfl field order");
        field_defs[po_hi] = {FieldKind::InstanceOffset, 0, 4, po_hi};
        field_defs[po_ml] = {FieldKind::InstanceOffset, 8, 8, po_ml};

        // Buf12 / Buf16 / Buf24 / Buf28 fields
        reg_off(prog.buf12_type, "U0", 6, 9, 0);
        reg_off(prog.buf12_type, "U1", 6, 9, 4);
        reg_off(prog.buf12_type, "U2", 6, 9, 8);
        reg_off(prog.buf12_type, "ulo64LE", 1, 11, 0);
        reg_off(prog.buf12_type, "uhigh64LE", 1, 11, 4);

        reg_off(prog.buf16_type, "U0", 6, 9, 0);
        reg_off(prog.buf16_type, "U1", 6, 9, 4);
        reg_off(prog.buf16_type, "U2", 6, 9, 8);
        reg_off(prog.buf16_type, "U3", 6, 9, 12);
        reg_off(prog.buf16_type, "ulo64LE", 1, 11, 0);
        reg_off(prog.buf16_type, "uhigh64LE", 1, 11, 8);

        reg_off(prog.buf24_type, "U0", 6, 9, 0);
        reg_off(prog.buf24_type, "U1", 6, 9, 4);
        reg_off(prog.buf24_type, "U2", 6, 9, 8);
        reg_off(prog.buf24_type, "U3", 6, 9, 12);
        reg_off(prog.buf24_type, "U4", 6, 9, 16);
        reg_off(prog.buf24_type, "U5", 6, 9, 20);
        reg_off(prog.buf24_type, "ulo64LE", 1, 11, 0);
        reg_off(prog.buf24_type, "umid64LE", 1, 11, 8);
        reg_off(prog.buf24_type, "uhigh64LE", 1, 11, 16);

        const uint32_t b28_inner = find_field(prog.buf28_type, "Buf24", 6, {6, 0x11, prog.buf24_type});
        const uint32_t b28_u6 = find_field(prog.buf28_type, "U6", 6, {6, 9});
        require(b28_inner + 1 == b28_u6, "invalid Buf28 field order");
        field_defs[b28_inner] = {FieldKind::Buf28Inner, 0, 24, b28_inner};
        field_defs[b28_u6] = {FieldKind::InstanceOffset, 24, 4, b28_u6};

        // Resolve generic helpers and static initializers
        prog.int32_compare_to = find_method(int32_type, "CompareTo", {0x20, 1, 8, 8}).token;
        prog.ros_ctor = find_method(prog.ros_type, ".ctor", {0x20, 2, 1, 0x0f, 1, 8}).token;
        prog.ros_get_item = find_method(prog.ros_type, "get_Item",
                                        {0x20, 1, 0x1f, in_attr_type, 0x10, 0x13, 0, 8}).token;
        prog.tuple2_ctor = find_method(prog.tuple2_type, ".ctor", {0x20, 2, 1, 0x13, 0, 0x13, 1}).token;
        prog.decimal_cctor = find_method(prog.decimal_type, ".cctor", {0, 0, 1}, 0x1891, true).token;
        prog.deccalc_cctor = find_method(prog.deccalc_type, ".cctor", {0, 0, 1}, 0x1891, true).token;

        bind_body(prog.decimal_cctor, 1);
        bind_body(prog.deccalc_cctor, 1);

        // Resolve and bind all 27 public Decimal / Math root methods
        const uint32_t d = prog.decimal_type;
        const uint32_t mr = prog.midpoint_type;
        for (const auto& spec : root_specs) {
            Pattern sig;
            switch (spec.op) {
            case DecimalCalcRequest::Op::UnaryPlus:
            case DecimalCalcRequest::Op::Increment:
            case DecimalCalcRequest::Op::Decrement:
            case DecimalCalcRequest::Op::Truncate:
            case DecimalCalcRequest::Op::Floor:
            case DecimalCalcRequest::Op::Ceiling:
            case DecimalCalcRequest::Op::Round1:
                sig = {0, 1, 0x11, d, 0x11, d};
                break;
            case DecimalCalcRequest::Op::Add:
            case DecimalCalcRequest::Op::Subtract:
            case DecimalCalcRequest::Op::Multiply:
            case DecimalCalcRequest::Op::Divide:
            case DecimalCalcRequest::Op::Remainder:
                sig = {0, 2, 0x11, d, 0x11, d, 0x11, d};
                break;
            case DecimalCalcRequest::Op::RoundDigits:
                sig = {0, 2, 0x11, d, 0x11, d, 8};
                break;
            case DecimalCalcRequest::Op::RoundMode:
                sig = {0, 2, 0x11, d, 0x11, d, 0x11, mr};
                break;
            case DecimalCalcRequest::Op::RoundDigitsMode:
                sig = {0, 3, 0x11, d, 0x11, d, 8, 0x11, mr};
                break;
            }
            const auto& m = find_method(spec.math_owner ? math_type : d, spec.name, sig, spec.flags, true);
            bind_body(m.token, 1);
            require(prog.roots.emplace(m.token, std::make_pair(spec.op, spec.math_owner)).second,
                    "duplicate CoreLib Decimal root");
        }
        for (const auto& [tok, _] : prog.roots) prog.root_bytes[tok] = reachable_bytes(tok);
    }
};

struct Slot {
    VKind kind = VKind::Void;
    uint8_t buf_size = 0;
    uint8_t ptr_space = 0; // 0 = Frame, 1 = StaticTable, 2 = PowerArray
    bool ptr_local = false;
    uint32_t ptr_frame = 0; // frame index, table id, or array handle
    uint32_t ptr_slot = 0;  // arg/local index or array element index
    uint32_t ptr_off = 0;   // byte offset
    uint32_t ptr_limit = 0; // byte limit
    uint64_t u64 = 0;
    std::array<uint32_t, 7> words{};

    static Slot make_i32(uint32_t v) noexcept {
        Slot s;
        s.kind = VKind::I32;
        s.buf_size = 4;
        s.u64 = v;
        return s;
    }
    static Slot make_i64(uint64_t v) noexcept {
        Slot s;
        s.kind = VKind::I64;
        s.buf_size = 8;
        s.u64 = v;
        return s;
    }
    static Slot make_native(uint64_t v) noexcept {
        Slot s;
        s.kind = VKind::NativeInt;
        s.buf_size = 8;
        s.u64 = v;
        return s;
    }
    static Slot make_buf(uint8_t size) noexcept {
        Slot s;
        s.kind = VKind::Buf;
        s.buf_size = size;
        return s;
    }
    static Slot make_frame_ptr(uint32_t frame, bool is_local, uint32_t idx, uint32_t off, uint32_t limit) noexcept {
        Slot s;
        s.kind = VKind::Ptr;
        s.ptr_space = 0;
        s.ptr_local = is_local;
        s.ptr_frame = frame;
        s.ptr_slot = idx;
        s.ptr_off = off;
        s.ptr_limit = limit;
        return s;
    }
    static Slot make_table_ptr(uint32_t table_id, uint32_t off, uint32_t limit) noexcept {
        Slot s;
        s.kind = VKind::Ptr;
        s.ptr_space = 1;
        s.ptr_frame = table_id;
        s.ptr_off = off;
        s.ptr_limit = limit;
        return s;
    }
    static Slot make_power_ptr(uint32_t arr_id, uint32_t elem_idx, uint32_t off) noexcept {
        Slot s;
        s.kind = VKind::Ptr;
        s.ptr_space = 2;
        s.ptr_frame = arr_id;
        s.ptr_slot = elem_idx;
        s.ptr_off = off;
        s.ptr_limit = 16;
        return s;
    }
};

struct ExecFrame {
    const Body* body = nullptr;
    uint8_t elem_stride = 0;
    std::vector<Slot> args;
    std::vector<Slot> locals;
    std::array<Slot, max_stack_depth> stack{};
    uint32_t sp = 0;
};

struct ExcObject {
    const char* reason = nullptr;
    std::u16string message;
    std::u16string parameter;
};

struct Runner {
    const LinkedDecimalCalc::Program& prog;
    ArrayStatics& statics;
    const interp::Options& options;
    LinkedDecimalCalc::Trace* trace = nullptr;
    LinkedDecimalCalc::Result result{};
    std::deque<ExecFrame> frames;
    std::vector<std::u16string> strings;
    std::vector<ExcObject> exceptions;
    std::vector<std::vector<std::array<uint32_t, 4>>> power_arrays;
    bool in_decimal_cctor = false;
    bool in_deccalc_cctor = false;
    std::map<uint32_t, DecimalValues::Bits> pending_decimal_statics;
    std::vector<std::array<uint32_t, 4>> pending_power_ovfl;

    static Slot from_decimal_bits(const DecimalValues::Bits& b) noexcept {
        Slot s = Slot::make_buf(16);
        s.words[0] = b[3]; // flags
        s.words[1] = b[2]; // hi
        s.words[2] = b[0]; // lo
        s.words[3] = b[1]; // mid
        return s;
    }

    static DecimalValues::Bits to_decimal_bits(const Slot& s) {
        require(s.kind == VKind::Buf && s.buf_size == 16, "expected Decimal value");
        return {s.words[2], s.words[3], s.words[1], s.words[0]};
    }

    uint32_t intern_string(std::u16string text) {
        const uint32_t id = static_cast<uint32_t>(strings.size());
        strings.push_back(std::move(text));
        return id;
    }

    void emit(const Method* caller, const Instruction* site, const Method* callee, const char* kind) {
        if (!trace) return;
        if (trace->size() >= max_trace_events) throw metadata::ParseError{7, 0, "decimal audit trace limit"};
        trace->push_back({caller, site, callee, kind});
    }

    Slot& deref_slot(const Slot& ptr) {
        require(ptr.kind == VKind::Ptr && ptr.ptr_space == 0 && ptr.ptr_frame < frames.size(),
                "invalid frame pointer");
        auto& f = frames[ptr.ptr_frame];
        auto& vec = ptr.ptr_local ? f.locals : f.args;
        require(ptr.ptr_slot < vec.size(), "frame pointer slot out of range");
        return vec[ptr.ptr_slot];
    }

    static uint64_t read_buf_le(const std::array<uint32_t, 7>& words, uint32_t off, uint32_t width) {
        uint64_t out = 0;
        for (uint32_t i = 0; i < width; ++i) {
            const uint32_t byte_pos = off + i;
            const uint32_t b = (words[byte_pos >> 2] >> ((byte_pos & 3u) * 8u)) & 0xffu;
            out |= uint64_t{b} << (i * 8u);
        }
        return out;
    }

    static void write_buf_le(std::array<uint32_t, 7>& words, uint32_t off, uint32_t width, uint64_t val) {
        for (uint32_t i = 0; i < width; ++i) {
            const uint32_t byte_pos = off + i;
            const uint32_t shift = (byte_pos & 3u) * 8u;
            words[byte_pos >> 2] = (words[byte_pos >> 2] & ~(0xffu << shift)) |
                                   (static_cast<uint32_t>((val >> (i * 8u)) & 0xffu) << shift);
        }
    }

    uint64_t read_mem(const Slot& ptr, uint32_t extra_off, uint32_t width) {
        require(ptr.kind == VKind::Ptr && width != 0 && width <= 8, "invalid memory read");
        require(extra_off <= ptr.ptr_limit && width <= ptr.ptr_limit - extra_off &&
                ptr.ptr_off <= ptr.ptr_limit - extra_off - width,
                "checked pointer read out of range");
        const uint32_t off = ptr.ptr_off + extra_off;
        if (ptr.ptr_space == 1) {
            const auto& tab = prog.tables.at(ptr.ptr_frame);
            require(off <= tab.bytes.size() && width <= tab.bytes.size() - off, "FieldRVA read out of range");
            uint64_t v = 0;
            for (uint32_t i = 0; i < width; ++i) v |= uint64_t{tab.bytes[off + i]} << (i * 8u);
            return v;
        }
        if (ptr.ptr_space == 2) {
            require(ptr.ptr_frame < power_arrays.size() && ptr.ptr_slot < power_arrays[ptr.ptr_frame].size(),
                    "PowerOvfl array read out of range");
            const auto& el = power_arrays[ptr.ptr_frame][ptr.ptr_slot];
            if (off == 0 && width == 4) return el[2]; // Hi
            if (off == 8 && width == 8) return uint64_t{el[0]} | (uint64_t{el[1]} << 32); // MidLo
            throw metadata::ParseError{3, 0, "invalid PowerOvfl field read"};
        }
        const auto& target = deref_slot(ptr);
        if (target.kind == VKind::I32) {
            require(off == 0 && width == 4, "invalid I32 indirect read");
            return static_cast<uint32_t>(target.u64);
        }
        if (target.kind == VKind::I64 || target.kind == VKind::NativeInt) {
            require(off + width <= 8, "invalid I64 indirect read");
            if (off == 0 && width == 8) return target.u64;
            if (off == 0 && width == 4) return static_cast<uint32_t>(target.u64);
            if (off == 4 && width == 4) return static_cast<uint32_t>(target.u64 >> 32);
            throw metadata::ParseError{3, 0, "misaligned I64 read"};
        }
        require(target.kind == VKind::Buf && off + width <= target.buf_size, "buffer read out of range");
        return read_buf_le(target.words, off, width);
    }

    void write_mem(const Slot& ptr, uint32_t extra_off, uint32_t width, uint64_t val) {
        require(ptr.kind == VKind::Ptr && ptr.ptr_space == 0 && width != 0 && width <= 8,
                "invalid writable pointer");
        require(extra_off <= ptr.ptr_limit && width <= ptr.ptr_limit - extra_off &&
                ptr.ptr_off <= ptr.ptr_limit - extra_off - width,
                "checked pointer write out of range");
        const uint32_t off = ptr.ptr_off + extra_off;
        auto& target = deref_slot(ptr);
        if (target.kind == VKind::I32) {
            require(off == 0 && width == 4, "invalid I32 indirect write");
            target.u64 = static_cast<uint32_t>(val);
            return;
        }
        if (target.kind == VKind::I64 || target.kind == VKind::NativeInt) {
            require(off + width <= 8, "invalid I64 indirect write");
            if (off == 0 && width == 8) { target.u64 = val; return; }
            if (off == 0 && width == 4) {
                target.u64 = (target.u64 & 0xffffffff00000000ull) | static_cast<uint32_t>(val);
                return;
            }
            if (off == 4 && width == 4) {
                target.u64 = (target.u64 & 0x00000000ffffffffull) | (uint64_t{static_cast<uint32_t>(val)} << 32);
                return;
            }
            throw metadata::ParseError{3, 0, "misaligned I64 write"};
        }
        require(target.kind == VKind::Buf && off + width <= target.buf_size, "buffer write out of range");
        write_buf_le(target.words, off, width, val);
    }

    std::u16string object_to_string(const Slot& s) const {
        if (s.kind == VKind::String) {
            require(s.u64 < strings.size(), "invalid string handle");
            return strings[static_cast<size_t>(s.u64)];
        }
        if (s.kind == VKind::BoxedEnum) {
            const int32_t v = to_i32(s.u64);
            switch (v) {
            case 0: return u"ToEven";
            case 1: return u"AwayFromZero";
            case 2: return u"ToZero";
            case 3: return u"ToNegativeInfinity";
            case 4: return u"ToPositiveInfinity";
            default: {
                const auto text = std::to_string(v);
                return {text.begin(), text.end()};
            }
            }
        }
        throw metadata::ParseError{5, 0, "unsupported SR.Format argument in Decimal"};
    }

    Slot run_service(const CallOp& call, const std::vector<Slot>& args, uint8_t frame_stride) {
        switch (call.service) {
        case ServiceKind::HardwareFalse:
        case ServiceKind::IsRefOrContainsRefs:
            return Slot::make_i32(0);
        case ServiceKind::UnsafeAs:
            require(args.size() == 1 && args[0].kind == VKind::Ptr, "invalid Unsafe.As operand");
            return args[0];
        case ServiceKind::UnsafeSkipInit:
            require(args.size() == 1 && args[0].kind == VKind::Ptr, "invalid Unsafe.SkipInit operand");
            return {};
        case ServiceKind::UnsafeAdd: {
            require(args.size() == 2 && args[0].kind == VKind::Ptr && frame_stride != 0 &&
                    (args[1].kind == VKind::I32 || args[1].kind == VKind::I64 || args[1].kind == VKind::NativeInt),
                    "invalid Unsafe.Add operand");
            Slot out = args[0];
            const uint64_t count = args[1].kind == VKind::I32 ? static_cast<uint32_t>(args[1].u64) : args[1].u64;
            require(count <= (out.ptr_limit - out.ptr_off) / frame_stride, "Unsafe.Add out of range");
            out.ptr_off += static_cast<uint32_t>(count * frame_stride);
            return out;
        }
        case ServiceKind::CreateSpanU32:
        case ServiceKind::CreateSpanU64: {
            require(args.size() == 1 && args[0].kind == VKind::FieldTok, "invalid CreateSpan operand");
            const uint32_t tid = static_cast<uint32_t>(args[0].u64);
            const auto& tab = prog.tables.at(tid);
            require(tab.elem_size == call.elem_stride, "mismatched CreateSpan element width");
            Slot span = Slot::make_buf(16);
            span.words[0] = tid;
            span.words[1] = 0;
            span.words[2] = tab.elem_count;
            span.words[3] = static_cast<uint32_t>(tab.bytes.size());
            return span;
        }
        case ServiceKind::SrGetResourceString: {
            require(args.size() == 1 && args[0].kind == VKind::String && args[0].u64 < strings.size(),
                    "invalid SR.GetResourceString key");
            try {
                auto text = linked_resource(prog.core, strings[static_cast<size_t>(args[0].u64)]);
                Slot s;
                s.kind = VKind::String;
                s.u64 = intern_string(std::move(text));
                return s;
            } catch (const StorageError& err) {
                throw metadata::ParseError{err.status, 0, err.reason};
            }
        }
        case ServiceKind::SrFormat2: {
            require(args.size() == 3 && args[0].kind == VKind::String && args[0].u64 < strings.size(),
                    "invalid SR.Format operands");
            try {
                auto formatted = linked_format(strings[static_cast<size_t>(args[0].u64)],
                                               object_to_string(args[1]), object_to_string(args[2]));
                Slot s;
                s.kind = VKind::String;
                s.u64 = intern_string(std::move(formatted));
                return s;
            } catch (const StorageError& err) {
                throw metadata::ParseError{err.status, 0, err.reason};
            }
        }
        case ServiceKind::CtorOverflow: {
            require(args.size() == 1 && args[0].kind == VKind::String && args[0].u64 < strings.size(),
                    "invalid OverflowException ctor");
            const uint32_t id = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.OverflowException", strings[static_cast<size_t>(args[0].u64)], {}});
            Slot s;
            s.kind = VKind::Exception;
            s.u64 = id;
            return s;
        }
        case ServiceKind::CtorDivZero: {
            require(args.empty(), "invalid DivideByZeroException ctor");
            const uint32_t id = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.DivideByZeroException", {}, {}});
            Slot s;
            s.kind = VKind::Exception;
            s.u64 = id;
            return s;
        }
        case ServiceKind::CtorArgOutOfRange: {
            require(args.size() == 2 && args[0].kind == VKind::String && args[1].kind == VKind::String &&
                    args[0].u64 < strings.size() && args[1].u64 < strings.size(),
                    "invalid ArgumentOutOfRangeException ctor");
            const uint32_t id = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentOutOfRangeException",
                                  strings[static_cast<size_t>(args[1].u64)],
                                  strings[static_cast<size_t>(args[0].u64)]});
            Slot s;
            s.kind = VKind::Exception;
            s.u64 = id;
            return s;
        }
        case ServiceKind::CtorArg: {
            require(args.size() == 2 && args[0].kind == VKind::String && args[1].kind == VKind::String &&
                    args[0].u64 < strings.size() && args[1].u64 < strings.size(),
                    "invalid ArgumentException ctor");
            const uint32_t id = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentException",
                                  strings[static_cast<size_t>(args[0].u64)],
                                  strings[static_cast<size_t>(args[1].u64)]});
            Slot s;
            s.kind = VKind::Exception;
            s.u64 = id;
            return s;
        }
        default:
            throw metadata::ParseError{5, 0, "unexpected service call in CoreLib Decimal"};
        }
    }

    void ensure_decimal_cctor(const Method* caller, const Instruction* site) {
        auto& wf = statics.wide_fields(prog.core.image, prog.decimal_type);
        if (!wf.values.empty()) return;
        require(!in_decimal_cctor, "re-entrant Decimal..cctor");
        in_decimal_cctor = true;
        pending_decimal_statics.clear();
        const auto& body = prog.bodies.at(prog.decimal_cctor);
        emit(caller, site, body.fn.method, "enter");
        try {
            (void)exec_frame(body, {}, 0);
        } catch (...) {
            in_decimal_cctor = false;
            pending_decimal_statics.clear();
            emit(caller, site, body.fn.method, "unwind");
            throw;
        }
        in_decimal_cctor = false;
        emit(caller, site, body.fn.method, "return");
        require(pending_decimal_statics.size() == prog.decimal_static_fields.size(),
                "incomplete Decimal..cctor initialization");
        wf.values = std::move(pending_decimal_statics);
    }

    uint32_t ensure_power_ovfl(const Method* caller, const Instruction* site) {
        auto& wf = statics.wide_fields(prog.core.image, prog.deccalc_type);
        if (wf.values.empty()) {
            require(!in_deccalc_cctor, "re-entrant DecCalc..cctor");
            in_deccalc_cctor = true;
            pending_power_ovfl.clear();
            const auto& body = prog.bodies.at(prog.deccalc_cctor);
            emit(caller, site, body.fn.method, "enter");
            try {
                (void)exec_frame(body, {}, 0);
            } catch (...) {
                in_deccalc_cctor = false;
                pending_power_ovfl.clear();
                emit(caller, site, body.fn.method, "unwind");
                throw;
            }
            in_deccalc_cctor = false;
            emit(caller, site, body.fn.method, "return");
            require(pending_power_ovfl.size() == 8, "incomplete DecCalc..cctor initialization");
            for (uint32_t i = 0; i < 8; ++i) wf.values[i] = pending_power_ovfl[i];
        }
        std::vector<std::array<uint32_t, 4>> copy(8);
        for (uint32_t i = 0; i < 8; ++i) copy[i] = wf.values.at(i);
        const uint32_t id = static_cast<uint32_t>(power_arrays.size());
        power_arrays.push_back(std::move(copy));
        return id;
    }

    Slot exec_frame(const Body& body, std::vector<Slot> args, uint8_t elem_stride) {
        const uint32_t depth = static_cast<uint32_t>(frames.size()) + 1;
        if (depth > options.max_depth || depth > max_depth)
            throw metadata::ParseError{7, 0, "decimal calculation call depth"};
        const uint32_t frame_idx = static_cast<uint32_t>(frames.size());
        frames.emplace_back();
        struct PopFrame {
            std::deque<ExecFrame>& stack;
            ~PopFrame() { stack.pop_back(); }
        } pop_guard{frames};

        auto& frame = frames.back();
        frame.body = &body;
        frame.elem_stride = elem_stride;
        require(args.size() == body.args.size(), "decimal argument count mismatch");
        frame.args = std::move(args);
        frame.locals.resize(body.locals.size());
        for (size_t i = 0; i < body.locals.size(); ++i) {
            frame.locals[i].kind = body.locals[i].kind;
            frame.locals[i].buf_size = body.locals[i].buf_size;
        }

        const auto& code = body.fn.code;
        const auto& ops = body.ops;
        const Method* method = body.fn.method;
        const auto push = [&](const Slot& v) {
            require(frame.sp < method->max_stack && frame.sp < max_stack_depth, "decimal stack overflow");
            frame.stack[frame.sp++] = v;
        };
        const auto pop = [&]() -> Slot {
            require(frame.sp != 0, "decimal stack underflow");
            return frame.stack[--frame.sp];
        };
        const auto address_of = [&](bool is_local, uint32_t idx) -> Slot {
            const auto& vec = is_local ? frame.locals : frame.args;
            require(idx < vec.size(), "decimal variable address out of range");
            const auto& v = vec[idx];
            const uint32_t limit = v.kind == VKind::Buf ? v.buf_size :
                                   v.kind == VKind::I32 ? 4u :
                                   (v.kind == VKind::I64 || v.kind == VKind::NativeInt) ? 8u : 0u;
            require(limit != 0, "cannot take address of non-storage slot");
            return Slot::make_frame_ptr(frame_idx, is_local, idx, 0, limit);
        };

        uint32_t pc = 0;
        for (;;) {
            require(pc < code.size(), "decimal IL fell off method");
            const auto& ins = code[pc];
            const auto& op = ops[pc];
            result.execution.method = method;
            result.execution.il_offset = ins.il;
            if (result.execution.steps >= options.budget)
                throw metadata::ParseError{7, 0, "decimal calculation step limit"};
            ++result.execution.steps;

            bool jumped = false;
            uint32_t next_pc = pc + 1;
            switch (ins.op) {
            case 0x00: break;
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                push(frame.args.at(ins.operand));
                break;
            case 0x0f:
                push(address_of(false, ins.operand));
                break;
            case 0x10:
                frame.args.at(ins.operand) = pop();
                break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                push(frame.locals.at(ins.operand));
                break;
            case 0x12:
                push(address_of(true, ins.operand));
                break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                frame.locals.at(ins.operand) = pop();
                break;
            case 0x14: {
                Slot null_val;
                null_val.kind = VKind::String;
                null_val.u64 = UINT32_MAX;
                push(null_val);
                break;
            }
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
            case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                push(Slot::make_i32(ins.operand));
                break;
            case 0x21:
                push(Slot::make_i64(ins.wide));
                break;
            case 0x25: {
                require(frame.sp != 0, "decimal dup underflow");
                const Slot top = frame.stack[frame.sp - 1];
                push(top);
                break;
            }
            case 0x26:
                (void)pop();
                break;
            case 0x2a: {
                Slot ret{};
                if (body.result.kind != VKind::Void) ret = pop();
                require(frame.sp == 0, "unbalanced decimal return stack");
                return ret;
            }
            case 0x2b: case 0x38:
                next_pc = ins.target;
                jumped = true;
                break;
            case 0x2c: case 0x39: case 0x2d: case 0x3a: {
                const Slot cond = pop();
                const bool nz = cond.kind == VKind::I32 ? (static_cast<uint32_t>(cond.u64) != 0)
                                                        : (cond.u64 != 0);
                if (nz == (ins.op == 0x2d || ins.op == 0x3a)) {
                    next_pc = ins.target;
                    jumped = true;
                }
                break;
            }
            case 0x2e: case 0x3b: case 0x2f: case 0x3c: case 0x30: case 0x3d:
            case 0x31: case 0x3e: case 0x32: case 0x3f: case 0x33: case 0x40:
            case 0x34: case 0x41: case 0x35: case 0x42: case 0x36: case 0x43:
            case 0x37: case 0x44: {
                const Slot b = pop();
                const Slot a = pop();
                const bool both_i32 = a.kind == VKind::I32 && b.kind == VKind::I32;
                const bool both_i64 = a.kind == VKind::I64 && b.kind == VKind::I64;
                const bool native_mix = (a.kind == VKind::NativeInt || a.kind == VKind::I32) &&
                                        (b.kind == VKind::NativeInt || b.kind == VKind::I32) &&
                                        (a.kind == VKind::NativeInt || b.kind == VKind::NativeInt);
                require(both_i32 || both_i64 || native_mix, "decimal branch operand mismatch");
                const uint64_t ua = a.kind == VKind::I32 ? static_cast<uint32_t>(a.u64) : a.u64;
                const uint64_t ub = b.kind == VKind::I32 ? static_cast<uint32_t>(b.u64) : b.u64;
                const int64_t sa = a.kind == VKind::I32 ? int64_t{to_i32(a.u64)} : to_i64(a.u64);
                const int64_t sb = b.kind == VKind::I32 ? int64_t{to_i32(b.u64)} : to_i64(b.u64);
                bool take = false;
                switch (ins.op) {
                case 0x2e: case 0x3b: take = native_mix ? (sa == sb) : (ua == ub); break;
                case 0x2f: case 0x3c: take = sa >= sb; break;
                case 0x30: case 0x3d: take = sa > sb; break;
                case 0x31: case 0x3e: take = sa <= sb; break;
                case 0x32: case 0x3f: take = sa < sb; break;
                case 0x33: case 0x40: take = native_mix ? (sa != sb) : (ua != ub); break;
                case 0x34: case 0x41: take = ua >= ub; break;
                case 0x35: case 0x42: take = ua > ub; break;
                case 0x36: case 0x43: take = ua <= ub; break;
                case 0x37: case 0x44: take = ua < ub; break;
                default: break;
                }
                if (take) { next_pc = ins.target; jumped = true; }
                break;
            }
            case 0x45: {
                const Slot idx = pop();
                require(idx.kind == VKind::I32, "invalid switch index");
                const uint32_t u = static_cast<uint32_t>(idx.u64);
                if (u < ins.targets.size()) {
                    next_pc = ins.targets[u];
                    jumped = true;
                }
                break;
            }
            case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: {
                const Slot b = pop();
                const Slot a = pop();
                const bool both_i32 = a.kind == VKind::I32 && b.kind == VKind::I32;
                const bool both_i64 = a.kind == VKind::I64 && b.kind == VKind::I64;
                const bool native_mix = (a.kind == VKind::NativeInt || a.kind == VKind::I32) &&
                                        (b.kind == VKind::NativeInt || b.kind == VKind::I32) &&
                                        (a.kind == VKind::NativeInt || b.kind == VKind::NativeInt);
                require(both_i32 || both_i64 || native_mix, "decimal compare operand mismatch");
                const uint64_t ua = a.kind == VKind::I32 ? static_cast<uint32_t>(a.u64) : a.u64;
                const uint64_t ub = b.kind == VKind::I32 ? static_cast<uint32_t>(b.u64) : b.u64;
                const int64_t sa = a.kind == VKind::I32 ? int64_t{to_i32(a.u64)} : to_i64(a.u64);
                const int64_t sb = b.kind == VKind::I32 ? int64_t{to_i32(b.u64)} : to_i64(b.u64);
                bool res = false;
                if (ins.op == 0xfe01) res = native_mix ? (sa == sb) : (ua == ub);
                else if (ins.op == 0xfe02) res = sa > sb;
                else if (ins.op == 0xfe03) res = ua > ub;
                else if (ins.op == 0xfe04) res = sa < sb;
                else res = ua < ub;
                push(Slot::make_i32(res ? 1u : 0u));
                break;
            }
            case 0x47:
                push(Slot::make_i32(static_cast<uint32_t>(read_mem(pop(), 0, 1))));
                break;
            case 0x4a: case 0x4b:
                push(Slot::make_i32(static_cast<uint32_t>(read_mem(pop(), 0, 4))));
                break;
            case 0x4c:
                push(Slot::make_i64(read_mem(pop(), 0, 8)));
                break;
            case 0x54: {
                const Slot val = pop();
                const Slot ptr = pop();
                require(val.kind == VKind::I32, "invalid stind.i4 value");
                write_mem(ptr, 0, 4, static_cast<uint32_t>(val.u64));
                break;
            }
            case 0x55: {
                const Slot val = pop();
                const Slot ptr = pop();
                require(val.kind == VKind::I64, "invalid stind.i8 value");
                write_mem(ptr, 0, 8, val.u64);
                break;
            }
            case 0x58: {
                const Slot b = pop();
                const Slot a = pop();
                auto is_offset = [](VKind k) { return k == VKind::I32 || k == VKind::NativeInt; };
                if (a.kind == VKind::Ptr && is_offset(b.kind)) {
                    Slot out = a;
                    const int64_t delta = b.kind == VKind::NativeInt ? to_i64(b.u64) : int64_t{to_i32(b.u64)};
                    const int64_t next = static_cast<int64_t>(out.ptr_off) + delta;
                    require(next >= 0 && static_cast<uint64_t>(next) <= out.ptr_limit,
                            "pointer arithmetic out of range");
                    out.ptr_off = static_cast<uint32_t>(next);
                    push(out);
                } else if (is_offset(a.kind) && b.kind == VKind::Ptr) {
                    Slot out = b;
                    const int64_t delta = a.kind == VKind::NativeInt ? to_i64(a.u64) : int64_t{to_i32(a.u64)};
                    const int64_t next = static_cast<int64_t>(out.ptr_off) + delta;
                    require(next >= 0 && static_cast<uint64_t>(next) <= out.ptr_limit,
                            "pointer arithmetic out of range");
                    out.ptr_off = static_cast<uint32_t>(next);
                    push(out);
                } else if (a.kind == VKind::I32 && b.kind == VKind::I32) {
                    push(Slot::make_i32(static_cast<uint32_t>(a.u64) + static_cast<uint32_t>(b.u64)));
                } else if (a.kind == VKind::I64 && b.kind == VKind::I64) {
                    push(Slot::make_i64(a.u64 + b.u64));
                } else if (is_offset(a.kind) && is_offset(b.kind)) {
                    const uint64_t x = a.kind == VKind::NativeInt ? a.u64 : static_cast<uint64_t>(int64_t{to_i32(a.u64)});
                    const uint64_t y = b.kind == VKind::NativeInt ? b.u64 : static_cast<uint64_t>(int64_t{to_i32(b.u64)});
                    push(Slot::make_native(x + y));
                } else {
                    throw metadata::ParseError{3, 0, "invalid add operands in Decimal"};
                }
                break;
            }
            case 0x59: case 0x5a: case 0x5c: case 0x5e: case 0x5f: case 0x60: case 0x61: {
                const Slot b = pop();
                const Slot a = pop();
                const bool both_i32 = a.kind == VKind::I32 && b.kind == VKind::I32;
                const bool both_i64 = a.kind == VKind::I64 && b.kind == VKind::I64;
                const bool native_mix = (a.kind == VKind::NativeInt || a.kind == VKind::I32) &&
                                        (b.kind == VKind::NativeInt || b.kind == VKind::I32) &&
                                        (a.kind == VKind::NativeInt || b.kind == VKind::NativeInt);
                require(both_i32 || both_i64 || native_mix, "invalid binary integer operands in Decimal");
                if (both_i32) {
                    const uint32_t x = static_cast<uint32_t>(a.u64);
                    const uint32_t y = static_cast<uint32_t>(b.u64);
                    uint32_t r = 0;
                    switch (ins.op) {
                    case 0x59: r = x - y; break;
                    case 0x5a: r = x * y; break;
                    case 0x5c: require(y != 0, "integer divide by zero"); r = x / y; break;
                    case 0x5e: require(y != 0, "integer rem by zero"); r = x % y; break;
                    case 0x5f: r = x & y; break;
                    case 0x60: r = x | y; break;
                    default: r = x ^ y; break;
                    }
                    push(Slot::make_i32(r));
                } else {
                    const bool unsigned_widen = ins.op == 0x5c || ins.op == 0x5e;
                    const uint64_t x = a.kind == VKind::I32
                        ? (unsigned_widen ? uint64_t{static_cast<uint32_t>(a.u64)} : static_cast<uint64_t>(int64_t{to_i32(a.u64)}))
                        : a.u64;
                    const uint64_t y = b.kind == VKind::I32
                        ? (unsigned_widen ? uint64_t{static_cast<uint32_t>(b.u64)} : static_cast<uint64_t>(int64_t{to_i32(b.u64)}))
                        : b.u64;
                    uint64_t r = 0;
                    switch (ins.op) {
                    case 0x59: r = x - y; break;
                    case 0x5a: r = x * y; break;
                    case 0x5c: require(y != 0, "wide divide by zero"); r = x / y; break;
                    case 0x5e: require(y != 0, "wide rem by zero"); r = x % y; break;
                    case 0x5f: r = x & y; break;
                    case 0x60: r = x | y; break;
                    default: r = x ^ y; break;
                    }
                    push(native_mix ? Slot::make_native(r) : Slot::make_i64(r));
                }
                break;
            }
            case 0x62: case 0x63: case 0x64: {
                const Slot shift_slot = pop();
                const Slot a = pop();
                require(shift_slot.kind == VKind::I32 || shift_slot.kind == VKind::I64 ||
                        shift_slot.kind == VKind::NativeInt, "invalid shift amount");
                if (a.kind == VKind::I32) {
                    const uint32_t u = static_cast<uint32_t>(a.u64);
                    const uint32_t s = static_cast<uint32_t>(shift_slot.u64) & 31u;
                    uint32_t r = 0;
                    if (ins.op == 0x62) r = u << s;
                    else if (ins.op == 0x64) r = u >> s;
                    else r = (u >> s) | ((u & 0x80000000u) && s ? (~0u << (32u - s)) : 0u);
                    push(Slot::make_i32(r));
                } else if (a.kind == VKind::I64 || a.kind == VKind::NativeInt) {
                    const uint64_t u = a.u64;
                    const uint32_t s = static_cast<uint32_t>(shift_slot.u64) & 63u;
                    uint64_t r = 0;
                    if (ins.op == 0x62) r = u << s;
                    else if (ins.op == 0x64) r = u >> s;
                    else r = (u >> s) | ((u & (uint64_t{1} << 63)) && s ? (~uint64_t{0} << (64u - s)) : 0ull);
                    push(a.kind == VKind::NativeInt ? Slot::make_native(r) : Slot::make_i64(r));
                } else {
                    throw metadata::ParseError{3, 0, "invalid shift value in Decimal"};
                }
                break;
            }
            case 0x65: {
                const Slot a = pop();
                if (a.kind == VKind::I32) push(Slot::make_i32(0u - static_cast<uint32_t>(a.u64)));
                else if (a.kind == VKind::I64) push(Slot::make_i64(0ull - a.u64));
                else if (a.kind == VKind::NativeInt) push(Slot::make_native(0ull - a.u64));
                else throw metadata::ParseError{3, 0, "invalid neg operand"};
                break;
            }
            case 0x66: {
                const Slot a = pop();
                if (a.kind == VKind::I32) push(Slot::make_i32(~static_cast<uint32_t>(a.u64)));
                else if (a.kind == VKind::I64) push(Slot::make_i64(~a.u64));
                else if (a.kind == VKind::NativeInt) push(Slot::make_native(~a.u64));
                else throw metadata::ParseError{3, 0, "invalid not operand"};
                break;
            }
            case 0x67: { // conv.i1
                const Slot a = pop();
                require(a.kind == VKind::I32 || a.kind == VKind::I64 || a.kind == VKind::NativeInt, "invalid conv.i1");
                const uint8_t b = static_cast<uint8_t>(a.u64 & 0xffu);
                const uint32_t se = b < 128u ? b : (0xffffff00u | b);
                push(Slot::make_i32(se));
                break;
            }
            case 0xd2: { // conv.u1
                const Slot a = pop();
                require(a.kind == VKind::I32 || a.kind == VKind::I64 || a.kind == VKind::NativeInt, "invalid conv.u1");
                push(Slot::make_i32(static_cast<uint32_t>(a.u64 & 0xffu)));
                break;
            }
            case 0x69: case 0x6d: { // conv.i4 / conv.u4
                const Slot a = pop();
                require(a.kind == VKind::I32 || a.kind == VKind::I64 || a.kind == VKind::NativeInt, "invalid conv.u4");
                push(Slot::make_i32(static_cast<uint32_t>(a.u64)));
                break;
            }
            case 0x6a: { // conv.i8
                const Slot a = pop();
                if (a.kind == VKind::I32) push(Slot::make_i64(static_cast<uint64_t>(int64_t{to_i32(a.u64)})));
                else if (a.kind == VKind::I64 || a.kind == VKind::NativeInt) push(Slot::make_i64(a.u64));
                else throw metadata::ParseError{3, 0, "invalid conv.i8"};
                break;
            }
            case 0x6e: { // conv.u8
                const Slot a = pop();
                if (a.kind == VKind::I32) push(Slot::make_i64(static_cast<uint32_t>(a.u64)));
                else if (a.kind == VKind::I64 || a.kind == VKind::NativeInt) push(Slot::make_i64(a.u64));
                else throw metadata::ParseError{3, 0, "invalid conv.u8"};
                break;
            }
            case 0xd3: { // conv.i (64-bit native int)
                const Slot a = pop();
                if (a.kind == VKind::Ptr) push(a);
                else if (a.kind == VKind::I32) push(Slot::make_native(static_cast<uint64_t>(int64_t{to_i32(a.u64)})));
                else if (a.kind == VKind::I64 || a.kind == VKind::NativeInt) push(Slot::make_native(a.u64));
                else throw metadata::ParseError{3, 0, "invalid conv.i"};
                break;
            }
            case 0xe0: { // conv.u (64-bit native uint or unmanaged pointer)
                const Slot a = pop();
                if (a.kind == VKind::Ptr) push(a);
                else if (a.kind == VKind::I32) push(Slot::make_native(static_cast<uint32_t>(a.u64)));
                else if (a.kind == VKind::I64 || a.kind == VKind::NativeInt) push(Slot::make_native(a.u64));
                else throw metadata::ParseError{3, 0, "invalid conv.u"};
                break;
            }
            case 0x72: { // ldstr
                Slot s;
                s.kind = VKind::String;
                s.u64 = intern_string(prog.user_strings.at(op.string_id));
                push(s);
                break;
            }
            case 0xd0: { // ldtoken
                require(op.table_id != UINT32_MAX, "unexpected non-table ldtoken at runtime");
                Slot s;
                s.kind = VKind::FieldTok;
                s.u64 = op.table_id;
                push(s);
                break;
            }
            case 0x8c: { // box MidpointRounding
                const Slot v = pop();
                require(v.kind == VKind::I32, "invalid box operand");
                Slot b;
                b.kind = VKind::BoxedEnum;
                b.u64 = static_cast<uint32_t>(v.u64);
                push(b);
                break;
            }
            case 0x71: { // ldobj
                const Slot ptr = pop();
                Slot out = Slot::make_buf(op.type_size);
                for (uint32_t w = 0; w < op.type_size / 4u; ++w)
                    out.words[w] = static_cast<uint32_t>(read_mem(ptr, w * 4u, 4));
                push(out);
                break;
            }
            case 0x81: { // stobj
                const Slot val = pop();
                const Slot ptr = pop();
                require(val.kind == VKind::Buf && val.buf_size == op.type_size, "invalid stobj value");
                for (uint32_t w = 0; w < op.type_size / 4u; ++w)
                    write_mem(ptr, w * 4u, 4, val.words[w]);
                break;
            }
            case 0xfe15: { // initobj
                const Slot ptr = pop();
                for (uint32_t w = 0; w < op.type_size / 4u; ++w)
                    write_mem(ptr, w * 4u, 4, 0);
                break;
            }
            case 0x7b: { // ldfld
                const Slot obj = pop();
                const auto& f = op.field;
                if (f.kind == FieldKind::SpanRef) {
                    const uint32_t tid = static_cast<uint32_t>(read_mem(obj, 0, 4));
                    const uint32_t off = static_cast<uint32_t>(read_mem(obj, 4, 4));
                    const uint32_t lim = static_cast<uint32_t>(read_mem(obj, 12, 4));
                    push(Slot::make_table_ptr(tid, off, lim));
                    break;
                }
                if (f.kind == FieldKind::SpanLen) {
                    push(Slot::make_i32(static_cast<uint32_t>(read_mem(obj, 8, 4))));
                    break;
                }
                if (f.kind == FieldKind::Buf28Inner) {
                    Slot out = Slot::make_buf(24);
                    if (obj.kind == VKind::Ptr) {
                        for (uint32_t w = 0; w < 6; ++w)
                            out.words[w] = static_cast<uint32_t>(read_mem(obj, w * 4u, 4));
                    } else {
                        require(obj.kind == VKind::Buf && obj.buf_size >= 24, "invalid Buf28 ldfld");
                        for (uint32_t w = 0; w < 6; ++w) out.words[w] = obj.words[w];
                    }
                    push(out);
                    break;
                }
                uint32_t off = f.offset;
                uint32_t width = f.width;
                if (f.kind == FieldKind::TupleItem1 || f.kind == FieldKind::TupleItem2) {
                    if (width == 0) width = frame.elem_stride;
                    off = f.kind == FieldKind::TupleItem1 ? 0u : width;
                } else {
                    require(f.kind == FieldKind::InstanceOffset, "invalid ldfld kind");
                }
                uint64_t val = 0;
                if (obj.kind == VKind::Ptr) {
                    val = read_mem(obj, off, width);
                } else {
                    require(obj.kind == VKind::Buf && off + width <= obj.buf_size, "invalid value ldfld");
                    val = read_buf_le(obj.words, off, width);
                }
                push(width == 8 ? Slot::make_i64(val) : Slot::make_i32(static_cast<uint32_t>(val)));
                break;
            }
            case 0x7c: { // ldflda
                const Slot obj = pop();
                require(obj.kind == VKind::Ptr, "invalid ldflda receiver");
                Slot out = obj;
                if (op.field.kind == FieldKind::Buf28Inner) {
                    // Keep full containing 28-byte limit so Buf28.Buf24.U4..U6 stays in bounds.
                    push(out);
                } else {
                    require(op.field.kind == FieldKind::InstanceOffset &&
                            op.field.offset <= out.ptr_limit - out.ptr_off,
                            "ldflda offset out of range");
                    out.ptr_off += op.field.offset;
                    push(out);
                }
                break;
            }
            case 0x7d: { // stfld
                const Slot val = pop();
                const Slot obj = pop();
                const auto& f = op.field;
                if (f.kind == FieldKind::SpanRef) {
                    require(val.kind == VKind::Ptr && val.ptr_space == 1, "invalid Span._reference store");
                    write_mem(obj, 0, 4, val.ptr_frame);
                    write_mem(obj, 4, 4, val.ptr_off);
                    write_mem(obj, 12, 4, val.ptr_limit);
                    break;
                }
                if (f.kind == FieldKind::SpanLen) {
                    require(val.kind == VKind::I32, "invalid Span._length store");
                    write_mem(obj, 8, 4, static_cast<uint32_t>(val.u64));
                    break;
                }
                uint32_t off = f.offset;
                uint32_t width = f.width;
                if (f.kind == FieldKind::TupleItem1 || f.kind == FieldKind::TupleItem2) {
                    if (width == 0) width = frame.elem_stride;
                    off = f.kind == FieldKind::TupleItem1 ? 0u : width;
                } else {
                    require(f.kind == FieldKind::InstanceOffset, "invalid stfld kind");
                }
                const uint64_t raw = width == 8 ? val.u64 : static_cast<uint32_t>(val.u64);
                write_mem(obj, off, width, raw);
                break;
            }
            case 0x7e: { // ldsfld
                if (op.field.kind == FieldKind::DecimalStatic) {
                    ensure_decimal_cctor(method, &ins);
                    const auto& wf = statics.wide_fields(prog.core.image, prog.decimal_type);
                    push(from_decimal_bits(wf.values.at(op.field.token)));
                } else if (op.field.kind == FieldKind::DecCalcPowerArr) {
                    Slot arr;
                    arr.kind = VKind::PowerArray;
                    arr.u64 = ensure_power_ovfl(method, &ins);
                    push(arr);
                } else {
                    throw metadata::ParseError{5, 0, "unsupported ldsfld in Decimal"};
                }
                break;
            }
            case 0x7f: { // ldsflda
                require(op.field.kind == FieldKind::RvaBytes, "unsupported ldsflda in Decimal");
                const auto& tab = prog.tables.at(op.field.token);
                push(Slot::make_table_ptr(op.field.token, 0, static_cast<uint32_t>(tab.bytes.size())));
                break;
            }
            case 0x80: { // stsfld
                const Slot val = pop();
                if (op.field.kind == FieldKind::DecimalStatic) {
                    require(in_decimal_cctor, "unexpected static Decimal write");
                    require(pending_decimal_statics.emplace(op.field.token, to_decimal_bits(val)).second,
                            "duplicate Decimal..cctor write");
                } else if (op.field.kind == FieldKind::DecCalcPowerArr) {
                    require(in_deccalc_cctor && val.kind == VKind::PowerArray &&
                            val.u64 < power_arrays.size(), "unexpected PowerOvflValues write");
                    pending_power_ovfl = power_arrays[static_cast<size_t>(val.u64)];
                } else {
                    throw metadata::ParseError{5, 0, "unsupported stsfld in Decimal"};
                }
                break;
            }
            case 0x8d: { // newarr PowerOvfl
                const Slot len = pop();
                require(len.kind == VKind::I32 && static_cast<uint32_t>(len.u64) == 8,
                        "unexpected PowerOvfl array length");
                const uint32_t id = static_cast<uint32_t>(power_arrays.size());
                power_arrays.emplace_back(8, std::array<uint32_t, 4>{});
                Slot arr;
                arr.kind = VKind::PowerArray;
                arr.u64 = id;
                push(arr);
                break;
            }
            case 0x8f: { // ldelema PowerOvfl
                const Slot idx = pop();
                const Slot arr = pop();
                require(arr.kind == VKind::PowerArray && arr.u64 < power_arrays.size() && idx.kind == VKind::I32,
                        "invalid PowerOvfl ldelema");
                const uint32_t u = static_cast<uint32_t>(idx.u64);
                require(u < power_arrays[static_cast<size_t>(arr.u64)].size(), "PowerOvfl index out of range");
                push(Slot::make_power_ptr(static_cast<uint32_t>(arr.u64), u, 0));
                break;
            }
            case 0xa4: { // stelem PowerOvfl
                const Slot val = pop();
                const Slot idx = pop();
                const Slot arr = pop();
                require(arr.kind == VKind::PowerArray && arr.u64 < power_arrays.size() &&
                        idx.kind == VKind::I32 && val.kind == VKind::Buf && val.buf_size == 16,
                        "invalid PowerOvfl stelem");
                const uint32_t u = static_cast<uint32_t>(idx.u64);
                require(u < power_arrays[static_cast<size_t>(arr.u64)].size(), "PowerOvfl stelem out of range");
                // Store MidLo at [0..1] and Hi at [2].
                power_arrays[static_cast<size_t>(arr.u64)][u] = {val.words[2], val.words[3], val.words[0], 0};
                break;
            }
            case 0x7a: { // throw
                const Slot ex = pop();
                require(ex.kind == VKind::Exception && ex.u64 < exceptions.size(), "invalid throw operand");
                emit(method, &ins, method, "throw");
                const auto& record = exceptions[static_cast<size_t>(ex.u64)];
                throw ManagedThrow{record.reason, record.message, record.parameter, method, ins.il};
            }
            case 0x28: case 0x6f: case 0x73: {
                const auto& c = op.call;
                if (c.service != ServiceKind::None) {
                    const Method* svc = prog.services.at(c.target_method);
                    uint32_t arity = svc->parameter_count;
                    if (ins.op != 0x73 && !(svc->flags & 0x10u)) ++arity;
                    std::vector<Slot> cargs(arity);
                    for (uint32_t i = arity; i > 0; --i) cargs[i - 1] = pop();
                    emit(method, &ins, svc, "service");
                    const Slot out = run_service(c, cargs, frame.elem_stride);
                    if (out.kind != VKind::Void) push(out);
                    break;
                }
                const auto& callee = prog.bodies.at(c.target_method);
                if (c.is_value_ctor) {
                    const uint32_t explicit_n = static_cast<uint32_t>(callee.args.size()) - 1u;
                    std::vector<Slot> cargs(callee.args.size());
                    for (uint32_t i = explicit_n; i > 0; --i) cargs[i] = pop();
                    // Allocate temporary value slot in current frame's scratch via a temporary child slot:
                    // push a zeroed Buf onto our evaluation stack, pass a checked Ptr to it!
                    const uint32_t scratch_pos = static_cast<uint32_t>(frame.locals.size());
                    frame.locals.push_back(Slot::make_buf(c.value_size));
                    struct TrimScratch {
                        std::vector<Slot>& vec;
                        uint32_t size;
                        ~TrimScratch() { vec.resize(size); }
                    } trim{frame.locals, scratch_pos};
                    cargs[0] = Slot::make_frame_ptr(frame_idx, true, scratch_pos, 0, c.value_size);
                    emit(method, &ins, callee.fn.method, "enter");
                    try {
                        (void)exec_frame(callee, std::move(cargs), c.elem_stride);
                    } catch (...) {
                        emit(method, &ins, callee.fn.method, "unwind");
                        throw;
                    }
                    emit(method, &ins, callee.fn.method, "return");
                    push(frame.locals[scratch_pos]);
                    break;
                }
                const uint32_t arity = static_cast<uint32_t>(callee.args.size());
                std::vector<Slot> cargs(arity);
                for (uint32_t i = arity; i > 0; --i) cargs[i - 1] = pop();
                emit(method, &ins, callee.fn.method, "enter");
                Slot out;
                try {
                    out = exec_frame(callee, std::move(cargs), c.elem_stride);
                } catch (...) {
                    emit(method, &ins, callee.fn.method, "unwind");
                    throw;
                }
                emit(method, &ins, callee.fn.method, "return");
                if (callee.result.kind != VKind::Void) push(out);
                break;
            }
            default:
                throw metadata::ParseError{5, 0, "unexpected opcode in Decimal execution"};
            }
            pc = jumped ? next_pc : pc + 1;
        }
    }
};

}  // namespace decimal_calc
}  // namespace

bool DecimalCalcRequest::parse(const Module& module, uint32_t token, DecimalCalcRequest& out) {
    out = {};
    if ((token >> 24) != 10) return false;
    const auto& t = module.tables;
    const uint32_t rid = token & mask;
    if (!rid || rid > t.count(10)) return false;
    const uint32_t parent = t.get(10, rid, 0);
    if ((parent & 7u) != 1) return false;
    const uint32_t type_rid = parent >> 3;
    if (!type_rid || type_rid > t.count(1)) return false;
    const uint32_t scope = t.get(1, type_rid, 0);
    if ((scope & 3u) != 2) return false;
    const uint32_t asm_rid = scope >> 2;
    if (!asm_rid || asm_rid > t.count(35)) return false;
    const auto ns = t.string(t.get(1, type_rid, 2));
    const auto type_name = t.string(t.get(1, type_rid, 1));
    if (ns != "System" || (type_name != "Decimal" && type_name != "Math")) return false;
    const auto assembly = metadata::read_assembly_ref(module.pe, t, asm_rid);
    if (assembly != decimal_calc::runtime_identity && assembly != linked_core_identity) return false;
    const bool is_math = type_name == "Math";
    const auto name = t.string(t.get(10, rid, 1));
    if (is_math) {
        if (name != "Truncate" && name != "Floor" && name != "Ceiling" && name != "Round") return false;
    } else {
        if (name != "Add" && name != "Subtract" && name != "Multiply" && name != "Divide" &&
            name != "Remainder" && name != "op_Addition" && name != "op_Subtraction" &&
            name != "op_Multiply" && name != "op_Division" && name != "op_Modulus" &&
            name != "op_Increment" && name != "op_Decrement" && name != "op_UnaryPlus" &&
            name != "Truncate" && name != "Floor" && name != "Ceiling" && name != "Round")
            return false;
    }
    const auto sig = t.blob(t.get(10, rid, 2));
    const auto& bytes = module.image.bytes;
    size_t pos = sig.offset;
    const size_t end = sig.offset + sig.size;
    // Math overloads include double; ignore non-Decimal overloads cleanly.
    if (is_math && (sig.size < 3 || bytes[pos] != 0 || bytes[pos + 2] == 0x0du)) return false;
    out.math_owner = is_math;
    out.owner_assembly = asm_rid;
    auto read_vt = [&](uint32_t& tok) -> bool {
        if (pos >= end || bytes[pos] != 0x11u) return false;
        ++pos;
        if (pos >= end) return false;
        uint32_t coded = 0;
        const uint8_t b0 = bytes[pos++];
        if ((b0 & 0x80u) == 0) coded = b0;
        else if ((b0 & 0xc0u) == 0x80u) {
            if (pos >= end) return false;
            coded = ((uint32_t{b0 & 0x3fu}) << 8) | bytes[pos++];
        } else if ((b0 & 0xe0u) == 0xc0u && end - pos >= 3) {
            coded = ((uint32_t{b0 & 0x1fu}) << 24) | (uint32_t{bytes[pos]} << 16) |
                    (uint32_t{bytes[pos + 1]} << 8) | bytes[pos + 2];
            pos += 3;
        } else return false;
        const uint32_t tag = coded & 3u;
        const uint32_t trid = coded >> 2;
        if (!trid || (tag != 0 && tag != 1)) return false;
        tok = (tag == 0 ? 0x02000000u : 0x01000000u) | trid;
        return true;
    };
    if (sig.size < 3 || bytes[pos++] != 0) {
        out.invalid_signature = true;
        return true;
    }
    const uint8_t arity = bytes[pos++];
    uint32_t ret_tok = 0;
    if (!read_vt(ret_tok)) {
        out.invalid_signature = true;
        return true;
    }
    out.decimal_refs.push_back(ret_tok);

    auto read_dec_param = [&]() -> bool {
        uint32_t tok = 0;
        if (!read_vt(tok)) return false;
        out.decimal_refs.push_back(tok);
        return true;
    };
    if (name == "Round") {
        if (arity < 1 || arity > 3 || !read_dec_param()) {
            out.invalid_signature = true;
            return true;
        }
        if (arity == 1) {
            out.op = Op::Round1;
        } else if (arity == 2) {
            if (pos < end && bytes[pos] == 8u) {
                ++pos;
                out.op = Op::RoundDigits;
            } else if (read_vt(out.mode_ref)) {
                out.op = Op::RoundMode;
            } else {
                out.invalid_signature = true;
                return true;
            }
        } else {
            if (pos >= end || bytes[pos++] != 8u || !read_vt(out.mode_ref)) {
                out.invalid_signature = true;
                return true;
            }
            out.op = Op::RoundDigitsMode;
        }
        if (pos != end) out.invalid_signature = true;
        return true;
    }
    const bool binary = name == "Add" || name == "op_Addition" || name == "Subtract" ||
                        name == "op_Subtraction" || name == "Multiply" || name == "op_Multiply" ||
                        name == "Divide" || name == "op_Division" || name == "Remainder" ||
                        name == "op_Modulus";
    if (arity != (binary ? 2u : 1u) || !read_dec_param() || (binary && !read_dec_param()) || pos != end) {
        out.invalid_signature = true;
        return true;
    }
    if (name == "op_UnaryPlus") out.op = Op::UnaryPlus;
    else if (name == "Add" || name == "op_Addition") out.op = Op::Add;
    else if (name == "Subtract" || name == "op_Subtraction") out.op = Op::Subtract;
    else if (name == "Multiply" || name == "op_Multiply") out.op = Op::Multiply;
    else if (name == "Divide" || name == "op_Division") out.op = Op::Divide;
    else if (name == "Remainder" || name == "op_Modulus") out.op = Op::Remainder;
    else if (name == "op_Increment") out.op = Op::Increment;
    else if (name == "op_Decrement") out.op = Op::Decrement;
    else if (name == "Truncate") out.op = Op::Truncate;
    else if (name == "Floor") out.op = Op::Floor;
    else out.op = Op::Ceiling;
    return true;
}

Signature DecimalCalcRequest::signature() const {
    const Type dec{Kind::Decimal};
    const Type i32{Kind::I32};
    switch (op) {
    case Op::Add: case Op::Subtract: case Op::Multiply: case Op::Divide: case Op::Remainder:
        return {dec, {dec, dec}, false};
    case Op::RoundDigits: case Op::RoundMode:
        return {dec, {dec, i32}, false};
    case Op::RoundDigitsMode:
        return {dec, {dec, i32, i32}, false};
    default:
        return {dec, {dec}, false};
    }
}

std::shared_ptr<const LinkedDecimalCalc::Program> LinkedDecimalCalc::bind_program(const Module& core) {
    auto prog = std::make_shared<Program>(core);
    decimal_calc::Binder binder(*prog);
    binder.bind_all();
    return prog;
}

LinkedDecimalCalc::LinkedDecimalCalc(std::shared_ptr<const Program> program, uint32_t entry_token,
                                     DecimalCalcRequest::Op op, bool math_owner)
    : program_(std::move(program)), entry_(entry_token), op_(op), math_owner_(math_owner) {
    const auto it = program_->roots.find(entry_);
    require(it != program_->roots.end() && it->second.first == op_ && it->second.second == math_owner_,
            "mismatched CoreLib Decimal root method");
}

const Image& LinkedDecimalCalc::image() const { return program_->core.image; }
const Method& LinkedDecimalCalc::target() const { return *program_->bodies.at(entry_).fn.method; }
size_t LinkedDecimalCalc::bytes() const { return program_->root_bytes.at(entry_); }

Signature LinkedDecimalCalc::signature() const {
    DecimalCalcRequest req;
    req.op = op_;
    req.math_owner = math_owner_;
    return req.signature();
}

bool LinkedDecimalCalc::matches(const Call& call, uint32_t token) const {
    const auto expected = signature();
    return call.builtin == Builtin::LinkedDecimalCalc && call.method == token &&
           call.owner == Type{} && !call.id && !call.specialization &&
           call.signature.instance == expected.instance &&
           call.signature.result == expected.result &&
           call.signature.parameters == expected.parameters;
}

LinkedDecimalCalc::Result LinkedDecimalCalc::execute(
        ArrayStatics& statics, const DecimalValues::Bits* decimals, uint32_t decimal_count,
        const int32_t* scalars, uint32_t scalar_count, const interp::Options& options, Trace* trace) const {
    decimal_calc::Runner runner{*program_, statics, options, trace};
    if (trace) trace->clear();
    const auto& root = program_->bodies.at(entry_);
    runner.result.execution.method = root.fn.method;
    try {
        std::vector<decimal_calc::Slot> args;
        args.reserve(decimal_count + scalar_count);
        for (uint32_t i = 0; i < decimal_count; ++i)
            args.push_back(decimal_calc::Runner::from_decimal_bits(decimals[i]));
        for (uint32_t i = 0; i < scalar_count; ++i)
            args.push_back(decimal_calc::Slot::make_i32(static_cast<uint32_t>(scalars[i])));
        const auto out = runner.exec_frame(root, std::move(args), 0);
        runner.result.bits = decimal_calc::Runner::to_decimal_bits(out);
        runner.result.execution.method = nullptr;
        runner.result.execution.il_offset = 0;
    } catch (const decimal_calc::ManagedThrow& thrown) {
        runner.result.execution.image = &program_->core.image;
        runner.result.execution.method = thrown.method;
        runner.result.execution.il_offset = thrown.il;
        runner.result.execution.status = 6;
        runner.result.execution.reason = thrown.reason;
        runner.result.message = thrown.message;
        runner.result.parameter = thrown.parameter;
    } catch (const metadata::ParseError& error) {
        runner.result.execution.image = &program_->core.image;
        runner.result.execution.status = error.status;
        runner.result.execution.reason = error.reason;
    }
    return runner.result;
}
