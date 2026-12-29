#include "vm/typed/linked_bit_array.h"
#include "vm/typed/strings.h"

#include "metadata/generic_constraints.h"
#include "metadata/user_string.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {
namespace bit_array_il {

using E = metadata::ElementType;
constexpr uint32_t ba_mask = 0x00ffffffu;
constexpr uint32_t max_il_size = 2048u;
constexpr uint32_t max_locals = 64u;
constexpr uint32_t max_stack = 32u;

// Synthetic element tags for generic parameters resolved from the active frame.
constexpr uint8_t tag_var0 = 0xfdu;
constexpr uint8_t tag_mvar0 = 0xfeu;
constexpr uint8_t tag_mvar1 = 0xffu;
constexpr uint8_t tag_span = 0xfcu;
constexpr uint8_t tag_and_op = 0xf0u;
constexpr uint8_t tag_or_op = 0xf1u;
constexpr uint8_t tag_xor_op = 0xf2u;
constexpr uint8_t tag_not_op = 0xf3u;

Instruction make_edge(uint32_t il, uint16_t op, uint32_t operand, uint32_t constraint) {
    Instruction e{};
    e.il = il;
    e.op = op;
    e.operand = operand;
    e.constraint = constraint;
    return e;
}

void check_ba(bool ok, const char* reason) {
    if (!ok) throw metadata::ParseError{5, 0, reason};
}

int32_t to_i32(uint32_t bits) noexcept {
    int32_t v = 0;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

int64_t to_i64(uint64_t bits) noexcept {
    int64_t v = 0;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

uint32_t elem_size_of(uint8_t tag) {
    switch (tag) {
    case 2: case 4: case 5: return 1u;
    case 3: case 6: case 7: return 2u;
    case 8: case 9: case 12: return 4u;
    case 10: case 11: case 13: case 0x18: case 0x19: return 8u;
    default: return 0u;
    }
}

enum class BodyId : uint8_t {
    // Public BitArray entrypoints (27)
    CtorInt, CtorIntBool, CtorBytes, CtorBools, CtorInts, CtorBitArray,
    GetItem, SetItem, Get, Set, SetAll,
    And, Or, Xor, Not, RightShift, LeftShift,
    GetLength, SetLength, CopyTo, HasAllSet, HasAnySet,
    GetCount, GetSyncRoot, GetIsSynchronized, GetIsReadOnly, Clone,
    // Private/internal BitArray helpers (9)
    ClearHighExtraBits, Invoke, GetInt32ArrayLength, GetByteArrayLength,
    RoundUpToInt32, GetAlignedByteLen, AllocateByteArray, ReverseIfBE, ThrowIndexRange,
    // Nested IBinaryOp implementations (4)
    AndOpInvoke, OrOpInvoke, XorOpInvoke, NotOpInvoke,
    // CoreLib Tier-2 managed IL callees (41)
    ObjectCtor, DivRemI32, DivRemU32, MathMin, Tuple2Ctor,
    ThrowIfNull, ThrowNull, ThrowIfNegative, ThrowNegative, Int32IsNegative,
    SR_ArrayLengthsDiffer, SR_BitArrayTypeUnsupported, SR_RankMultiDimNotSupported,
    SR_ArrayTooLarge, SR_InvalidOffLen, SR_IndexMustBeLess, SR_MustBeNonNegative,
    ArrayEmpty, ArrayResize, ArrayFill,
    MemExtAsSpan3, MemExtAsSpan2, MemExtContainsAnyExcept, MemExtIndexOfAnyExcept,
    MemMarshalCast, MemMarshalAsBytes, MemMarshalGetRef,
    BufferMemmove, Vec256GetCount,
    SpanCtorArr, SpanCtorArrRange, SpanCtorRef, SpanGetItem, SpanGetLength,
    SpanImplicitArr, SpanClear, SpanFill, SpanCopyTo, SpanImplicitRO, SpanSlice1, SpanSlice2,
    RoSpanCtorArr, RoSpanCtorRef, RoSpanGetItem, RoSpanGetLength, RoSpanImplicitArr, RoSpanCopyTo,
    Count
};

constexpr size_t body_count = static_cast<size_t>(BodyId::Count);
constexpr size_t public_count = static_cast<size_t>(BodyId::Clone) + 1u;

enum class ServiceId : uint8_t {
    None,
    SR_GetResourceString, SR_Format1, SR_Format2,
    ArgNullCtor, ArgRangeCtor, ArgExCtor1, ArgExCtor2,
    ArrayCopy3, ArrayGetRank, ArrayGetLength,
    GetArrayDataRef, UnsafeAsRef, UnsafeAdd, UnsafeBitCast,
    IsRefOrContainsRefs, IsBitwiseEquatable,
    TypeFromHandle, TypeIsValueType,
    SimdFalse, Vec128Create2L, Vec128AsByte, ThrowUnsupportedVec,
    SpanMemmove, SpanClearNoRefs, SpanFill, SpanIndexOfAnyExcept,
    DeadGuard
};

enum class FieldId : uint8_t {
    None,
    BitArray_array, BitArray_bitLength, BitArray_version,
    BitConverter_IsLittleEndian, EmptyArray_Value,
    Span_reference, Span_length,
    Tuple2_Item1, Tuple2_Item2
};

struct DecodedIns {
    uint32_t il = 0;
    uint16_t op = 0;
    uint32_t operand = 0;
    uint64_t imm = 0;
    uint32_t target = 0;       // instruction index for branch targets
    uint32_t constraint = 0;   // constrained. TypeSpec token when combined with call/callvirt
    // Bound resolution for calls / fields / types / strings
    BodyId callee = BodyId::Count;
    ServiceId service = ServiceId::None;
    const Method* service_method = nullptr;
    FieldId field = FieldId::None;
    uint8_t type_arg0 = 0;     // !0 for called method's declaring type
    uint8_t method_arg0 = 0;   // !!0 for called method
    uint8_t method_arg1 = 0;   // !!1 for called method
    uint8_t tag = 0;           // for sizeof/ldtoken/newarr/isinst/box/ldelema/initobj
    uint8_t pop_count = 0;     // static stack pops for call/newobj/service
    uint8_t push_count = 0;    // static stack pushes for call/newobj/service
    bool is_binary_op_dispatch = false;
    bool is_ro_span_ctor = false;
    bool is_span_ctor = false;
    bool is_tuple_ctor = false;
    std::u16string literal;    // decoded #US literal for ldstr
};

struct BoundBody {
    const Method* method = nullptr;
    uint32_t arg_count = 0;    // total args including hidden 'this'
    uint32_t local_count = 0;
    uint32_t max_stack = 0;
    bool instance = false;
    bool returns_void = false;
    bool returns_object = false;
    bool constructs = false;
    std::vector<DecodedIns> code;
};

struct TypeTokens {
    uint32_t bit_array = 0;
    uint32_t and_op = 0, or_op = 0, xor_op = 0, not_op = 0, binary_op_iface = 0;
    uint32_t object_td = 0, array_td = 0, byte_td = 0, bool_td = 0, int32_td = 0, uint32_td = 0;
    uint32_t span_td = 0, ro_span_td = 0, tuple2_td = 0, vec256_td = 0, empty_array_td = 0;
    uint32_t bit_converter_td = 0, math_td = 0, mem_ext_td = 0, mem_marshal_td = 0;
    uint32_t unsafe_td = 0, buffer_td = 0, span_helpers_td = 0, runtime_helpers_td = 0;
    uint32_t sr_td = 0, arg_null_td = 0, arg_range_td = 0, arg_ex_td = 0;
    uint32_t type_td = 0, throw_helper_td = 0, number_base_td = 0;
    uint32_t vec512_td = 0, vec256_s_td = 0, vec128_td = 0;
    uint32_t avx512bw_td = 0, avx2_td = 0, ssse3_td = 0;
    uint32_t f_array = 0, f_bit_length = 0, f_version = 0, f_is_little_endian = 0;
    uint32_t f_span_ref = 0, f_span_len = 0, f_ro_span_ref = 0, f_ro_span_len = 0;
    uint32_t f_tuple_item1 = 0, f_tuple_item2 = 0, f_empty_val = 0;
};

bool blob_matches(const Module& core, metadata::FileRange blob, const std::vector<uint8_t>& expected) {
    if (blob.size != expected.size()) return false;
    return std::memcmp(core.image.bytes.data() + blob.offset, expected.data(), expected.size()) == 0;
}

uint32_t read_u32(const uint8_t* p) {
    uint32_t v = 0;
    std::memcpy(&v, p, 4);
    return v;
}

int32_t read_i32(const uint8_t* p) {
    int32_t v = 0;
    std::memcpy(&v, p, 4);
    return v;
}

uint64_t read_u64(const uint8_t* p) {
    uint64_t v = 0;
    std::memcpy(&v, p, 8);
    return v;
}

uint16_t read_u16(const uint8_t* p) {
    uint16_t v = 0;
    std::memcpy(&v, p, 2);
    return v;
}

uint32_t find_typedef(const Module& core, std::string_view ns, std::string_view name, uint32_t enclosing = 0) {
    const auto& t = core.tables;
    const uint32_t n = t.count(2);
    uint32_t found = 0;
    for (uint32_t r = 1; r <= n; ++r) {
        if (t.string(t.get(2, r, 1)) != name || t.string(t.get(2, r, 2)) != ns) continue;
        const uint32_t tok = 0x02000000u | r;
        const auto it = core.classes.find(tok);
        const uint32_t enc = (it != core.classes.end()) ? it->second.enclosing : 0u;
        if (enc != enclosing) continue;
        check_ba(!found, "ambiguous CoreLib BitArray TypeDef");
        found = tok;
    }
    check_ba(found != 0, "missing CoreLib BitArray TypeDef");
    return found;
}

uint32_t find_field(const Module& core, uint32_t owner_td, std::string_view name) {
    const auto& t = core.tables;
    const uint32_t row = owner_td & ba_mask;
    const uint32_t begin = t.get(2, row, 4);
    const uint32_t end = row == t.count(2) ? t.count(4) + 1u : t.get(2, row + 1u, 4);
    uint32_t found = 0;
    for (uint32_t f = begin; f < end; ++f) {
        if (t.string(t.get(4, f, 1)) == name) {
            check_ba(!found, "ambiguous CoreLib BitArray FieldDef");
            found = 0x04000000u | f;
        }
    }
    check_ba(found != 0, "missing CoreLib BitArray FieldDef");
    return found;
}

const Method& check_method_def(const Module& core, uint32_t token) {
    const uint32_t row = token & ba_mask;
    check_ba((token >> 24) == 6 && row && row <= core.image.methods.size(), "expected CoreLib MethodDef");
    const auto& method = core.image.methods[row - 1u];
    const auto& t = core.tables;
    const auto blob = t.blob(t.get(6, row, 4));
    check_ba(method.token == token && t.get(6, row, 0) == method.rva &&
            t.get(6, row, 1) == method.impl_flags && t.get(6, row, 2) == method.flags &&
            t.string(t.get(6, row, 3)) == method.name && blob.offset == method.signature_offset &&
            blob.size == method.signature_size, "BitArray MethodDef metadata mismatch");
    return method;
}

// Decode one TypeNode into our compact tag (primitive, var/mvar, nested op, or 0 for other).
uint8_t node_tag(const TypeTokens& tk, const metadata::TypeNode& node) {
    switch (node.kind) {
    case E::Boolean: return 2;
    case E::Char: return 3;
    case E::I1: return 4;
    case E::U1: return 5;
    case E::I2: return 6;
    case E::U2: return 7;
    case E::I4: return 8;
    case E::U4: return 9;
    case E::I8: return 10;
    case E::U8: return 11;
    case E::R4: return 12;
    case E::R8: return 13;
    case E::NativeInt: return 0x18;
    case E::NativeUInt: return 0x19;
    case E::Var: return node.variable == 0 ? tag_var0 : 0;
    case E::MethodVar: return node.variable == 0 ? tag_mvar0 : (node.variable == 1 ? tag_mvar1 : 0);
    case E::ValueType:
        if (node.type_token == tk.and_op) return tag_and_op;
        if (node.type_token == tk.or_op) return tag_or_op;
        if (node.type_token == tk.xor_op) return tag_xor_op;
        if (node.type_token == tk.not_op) return tag_not_op;
        if (node.type_token == tk.byte_td) return 5;
        if (node.type_token == tk.int32_td) return 8;
        if (node.type_token == tk.uint32_td) return 9;
        if (node.type_token == tk.bool_td) return 2;
        return 0;
    case E::GenericInst:
        if (!node.children.empty() &&
            (node.children[0].type_token == tk.span_td || node.children[0].type_token == tk.ro_span_td))
            return tag_span;
        return 0;
    default: return 0;
    }
}

uint32_t decode_compressed_uint(const uint8_t*& p, const uint8_t* end) {
    check_ba(p < end, "truncated metadata blob");
    const uint8_t b0 = *p++;
    if (b0 < 0x80u) return b0;
    if (b0 < 0xc0u) {
        check_ba(p < end, "truncated metadata blob");
        return ((static_cast<uint32_t>(b0 & 0x3fu) << 8) | *p++);
    }
    check_ba(b0 < 0xe0u && end - p >= 3, "truncated metadata blob");
    uint32_t v = static_cast<uint32_t>(b0 & 0x1fu) << 24;
    v |= static_cast<uint32_t>(*p++) << 16;
    v |= static_cast<uint32_t>(*p++) << 8;
    v |= static_cast<uint32_t>(*p++);
    return v;
}

// Parse a TypeSpec blob for generic instantiation arguments (Span<T>, ReadOnlySpan<T>, ValueTuple<T1,T2>, etc.)
// or simple TypeSpec (MVAR, VAR, SzArray(elem), etc.).
struct ParsedTypeSpec {
    uint32_t generic_def = 0;   // TypeDef token if GenericInst
    uint8_t simple_tag = 0;     // primitive / var / mvar / szarray-elem
    bool is_szarray = false;
    uint8_t arg0 = 0;
    uint8_t arg1 = 0;
};

uint8_t read_simple_type_from_blob(const TypeTokens& tk, const uint8_t*& p, const uint8_t* end) {
    check_ba(p < end, "truncated TypeSpec");
    const uint8_t k = *p++;
    if (k >= 2 && k <= 14) return k;
    if (k == 0x18 || k == 0x19 || k == 0x1c) return k;
    if (k == 0x13) {
        const uint32_t idx = decode_compressed_uint(p, end);
        return idx == 0 ? tag_var0 : 0;
    }
    if (k == 0x1e) {
        const uint32_t idx = decode_compressed_uint(p, end);
        return idx == 0 ? tag_mvar0 : (idx == 1 ? tag_mvar1 : 0);
    }
    if (k == 0x11 || k == 0x12) {
        const uint32_t coded = decode_compressed_uint(p, end);
        if ((coded & 3u) == 0) {
            const uint32_t td = 0x02000000u | (coded >> 2);
            if (td == tk.and_op) return tag_and_op;
            if (td == tk.or_op) return tag_or_op;
            if (td == tk.xor_op) return tag_xor_op;
            if (td == tk.not_op) return tag_not_op;
            if (td == tk.byte_td) return 5;
            if (td == tk.int32_td) return 8;
            if (td == tk.uint32_td) return 9;
            if (td == tk.bool_td) return 2;
        }
        return 0;
    }
    if (k == 0x15) {
        // Nested generic inst (e.g. Vector512<byte> in dead SIMD branches)
        (void)read_simple_type_from_blob(tk, p, end);
        const uint32_t arity = decode_compressed_uint(p, end);
        for (uint32_t i = 0; i < arity; ++i) (void)read_simple_type_from_blob(tk, p, end);
        return 0;
    }
    if (k == 0x1d) {
        (void)read_simple_type_from_blob(tk, p, end);
        return 0;
    }
    return 0;
}

ParsedTypeSpec parse_type_spec(const Module& core, const TypeTokens& tk, uint32_t ts_token) {
    ParsedTypeSpec res{};
    const uint32_t row = ts_token & ba_mask;
    check_ba((ts_token >> 24) == 27 && row && row <= core.tables.count(27), "invalid TypeSpec token");
    const auto blob = core.tables.blob(core.tables.get(27, row, 0));
    const uint8_t* p = core.image.bytes.data() + blob.offset;
    const uint8_t* end = p + blob.size;
    check_ba(p < end, "empty TypeSpec");
    const uint8_t first = *p;
    if (first == 0x1d) {
        ++p;
        res.is_szarray = true;
        res.simple_tag = read_simple_type_from_blob(tk, p, end);
        return res;
    }
    if (first == 0x15) {
        ++p;
        check_ba(p < end && (*p == 0x11 || *p == 0x12), "invalid GenericInst TypeSpec");
        ++p;
        const uint32_t coded = decode_compressed_uint(p, end);
        check_ba((coded & 3u) == 0, "expected local TypeDef in CoreLib TypeSpec");
        res.generic_def = 0x02000000u | (coded >> 2);
        const uint32_t arity = decode_compressed_uint(p, end);
        if (arity >= 1) res.arg0 = read_simple_type_from_blob(tk, p, end);
        if (arity >= 2) res.arg1 = read_simple_type_from_blob(tk, p, end);
        for (uint32_t i = 2; i < arity; ++i) (void)read_simple_type_from_blob(tk, p, end);
        if (res.generic_def == tk.span_td || res.generic_def == tk.ro_span_td) res.simple_tag = tag_span;
        return res;
    }
    res.simple_tag = read_simple_type_from_blob(tk, p, end);
    return res;
}

struct MethodSpecArgs {
    uint32_t method_token = 0; // MethodDef or MemberRef
    uint8_t arg0 = 0;
    uint8_t arg1 = 0;
};

MethodSpecArgs parse_method_spec(const Module& core, const TypeTokens& tk, uint32_t ms_token) {
    MethodSpecArgs out{};
    const uint32_t row = ms_token & ba_mask;
    check_ba((ms_token >> 24) == 43 && row && row <= core.tables.count(43), "invalid MethodSpec token");
    const uint32_t m = core.tables.get(43, row, 0);
    out.method_token = ((m & 1u) ? 0x0a000000u : 0x06000000u) | (m >> 1);
    const auto blob = core.tables.blob(core.tables.get(43, row, 1));
    const uint8_t* p = core.image.bytes.data() + blob.offset;
    const uint8_t* end = p + blob.size;
    check_ba(p < end && *p == 0x0au, "invalid MethodSpec blob");
    ++p;
    const uint32_t arity = decode_compressed_uint(p, end);
    if (arity >= 1) out.arg0 = read_simple_type_from_blob(tk, p, end);
    if (arity >= 2) out.arg1 = read_simple_type_from_blob(tk, p, end);
    for (uint32_t i = 2; i < arity; ++i) (void)read_simple_type_from_blob(tk, p, end);
    return out;
}

uint32_t find_method(const Module& core, metadata::MethodSignatureReader& reader,
                     uint32_t owner_td, std::string_view name,
                     const std::function<bool(const Method&, const metadata::MethodSignatureTree&)>& pred) {
    const auto& t = core.tables;
    const uint32_t row = owner_td & ba_mask;
    const uint32_t begin = t.get(2, row, 5);
    const uint32_t end = row == t.count(2) ? t.count(6) + 1u : t.get(2, row + 1u, 5);
    uint32_t found = 0;
    for (uint32_t m = begin; m < end; ++m) {
        if (t.string(t.get(6, m, 3)) != name) continue;
        const uint32_t tok = 0x06000000u | m;
        const auto& md = check_method_def(core, tok);
        const auto sig = reader.read(tok);
        if (!pred(md, sig)) continue;
        check_ba(!found, "ambiguous CoreLib BitArray MethodDef");
        found = tok;
    }
    check_ba(found != 0, "missing CoreLib BitArray MethodDef");
    return found;
}

}  // namespace bit_array_il

struct LinkedBitArray::Program final {
    const Module* core = nullptr;
    bit_array_il::TypeTokens tk{};
    std::array<bit_array_il::BoundBody, bit_array_il::body_count> bodies{};
    std::map<uint32_t, bit_array_il::BodyId> token_to_body;
    std::map<uint32_t, std::pair<bit_array_il::ServiceId, const Method*>> token_to_service;
    size_t total_bytes = 0;

    explicit Program(const Module& module, uint32_t bit_array_type);
};

namespace bit_array_il {

void decode_and_validate_body(const Module& core, LinkedBitArray::Program& prog, BodyId id) {
    auto& bound = prog.bodies[static_cast<size_t>(id)];
    const Method& method = *bound.method;
    const auto& t = core.tables;
    const auto header = core.pe.method_body(method.rva, t.offset(6, method.token & ba_mask, 0),
                                            {t.count(1), t.count(2), t.count(27)});
    check_ba(!method.has_sections && !header.has_sections && header.il.offset == method.il_offset &&
            header.il.size == method.il_size && method.il_size > 0 && method.il_size <= max_il_size &&
            header.local_signature == method.local_signature && header.max_stack == method.max_stack &&
            method.max_stack <= max_stack && method.local_count <= max_locals,
            "invalid BitArray CoreLib method body header");
    bound.local_count = method.local_count;
    bound.max_stack = method.max_stack;
    prog.total_bytes += method.il_size;

    const uint8_t* base = core.image.bytes.data() + method.il_offset;
    const uint32_t len = static_cast<uint32_t>(method.il_size);
    std::map<uint32_t, uint32_t> offset_to_idx;
    std::vector<std::pair<uint32_t, uint32_t>> pending_branches;
    metadata::UserStringHeap user_strings(core.pe);
    metadata::MethodSignatureReader reader(core.pe, t);

    uint32_t pos = 0;
    uint32_t pending_constraint = 0;
    uint32_t pending_constraint_il = 0;

    while (pos < len) {
        const uint32_t il = pos;
        const uint8_t b = base[pos++];
        uint16_t op = b;
        if (b == 0xfe) {
            check_ba(pos < len, "truncated 0xFE opcode");
            op = static_cast<uint16_t>(0xfe00u | base[pos++]);
        }
        if (op == 0xfe16) { // constrained. <type>
            check_ba(!pending_constraint && len - pos >= 4, "invalid constrained prefix");
            pending_constraint = read_u32(base + pos);
            pending_constraint_il = il;
            pos += 4;
            continue;
        }
        DecodedIns ins{};
        ins.il = pending_constraint ? pending_constraint_il : il;
        ins.op = op;
        ins.constraint = pending_constraint;
        const uint32_t idx = static_cast<uint32_t>(bound.code.size());
        offset_to_idx[ins.il] = idx;
        if (pending_constraint) {
            check_ba(op == 0x28 || op == 0x6f, "constrained prefix must precede call/callvirt");
            pending_constraint = 0;
        }

        switch (op) {
        // Zero-operand instructions
        case 0x00: // nop
        case 0x02: case 0x03: case 0x04: case 0x05: // ldarg.0..3
        case 0x06: case 0x07: case 0x08: case 0x09: // ldloc.0..3
        case 0x0a: case 0x0b: case 0x0c: case 0x0d: // stloc.0..3
        case 0x14: // ldnull
        case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
        case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: // ldc.i4.m1..8
        case 0x25: case 0x26: case 0x2a: // dup, pop, ret
        case 0x47: case 0x4a: case 0x50: case 0x51: case 0x52: case 0x54: // ldind/stind
        case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5e: // add..rem.un
        case 0x5f: case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: case 0x65: case 0x66: // bitwise/shift/neg/not
        case 0x69: case 0x6a: case 0x6d: case 0x6e: // conv.i4/i8/u4/u8
        case 0x7a: // throw
        case 0x84: // conv.ovf.i4.un
        case 0x8e: // ldlen
        case 0x91: case 0x94: case 0x9c: case 0x9e: // ldelem/stelem
        case 0xd2: case 0xd3: case 0xd8: case 0xe0: // conv.u1/i, mul.ovf, conv.u
        case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: // ceq..clt.un
            break;

        // 1-byte unsigned index (ldarg.s, ldarga.s, starg.s, ldloc.s, ldloca.s, stloc.s)
        case 0x0e: case 0x0f: case 0x10: case 0x11: case 0x12: case 0x13: {
            check_ba(pos < len, "truncated short slot op");
            ins.operand = base[pos++];
            if (op <= 0x10) check_ba(ins.operand < bound.arg_count, "arg index out of range");
            else check_ba(ins.operand < bound.local_count, "local index out of range");
            break;
        }
        // ldc.i4.s (signed int8)
        case 0x1f: {
            check_ba(pos < len, "truncated ldc.i4.s");
            const int8_t sv = static_cast<int8_t>(base[pos++]);
            ins.imm = static_cast<uint64_t>(static_cast<int64_t>(sv));
            break;
        }
        // ldc.i4 (int32)
        case 0x20: {
            check_ba(len - pos >= 4, "truncated ldc.i4");
            ins.imm = static_cast<uint64_t>(static_cast<int64_t>(read_i32(base + pos)));
            pos += 4;
            break;
        }
        // ldc.i8 (int64)
        case 0x21: {
            check_ba(len - pos >= 8, "truncated ldc.i8");
            ins.imm = read_u64(base + pos);
            pos += 8;
            break;
        }
        // Short branches (int8 delta)
        case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f: case 0x30:
        case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: {
            check_ba(pos < len, "truncated short branch");
            const int8_t delta = static_cast<int8_t>(base[pos++]);
            const int64_t dest = static_cast<int64_t>(pos) + delta;
            check_ba(dest >= 0 && dest < static_cast<int64_t>(len), "branch target out of range");
            pending_branches.emplace_back(idx, static_cast<uint32_t>(dest));
            break;
        }
        // Long branches (int32 delta)
        case 0x38: case 0x39: case 0x3a: case 0x3b: case 0x3c: case 0x3d:
        case 0x3e: case 0x3f: case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: {
            check_ba(len - pos >= 4, "truncated long branch");
            const int32_t delta = read_i32(base + pos);
            pos += 4;
            const int64_t dest = static_cast<int64_t>(pos) + delta;
            check_ba(dest >= 0 && dest < static_cast<int64_t>(len), "long branch target out of range");
            pending_branches.emplace_back(idx, static_cast<uint32_t>(dest));
            break;
        }
        // ldstr
        case 0x72: {
            check_ba(len - pos >= 4, "truncated ldstr");
            ins.operand = read_u32(base + pos);
            pos += 4;
            check_ba((ins.operand >> 24) == 0x70u, "expected UserString token");
            ins.literal = user_strings.read(ins.operand, 0);
            break;
        }
        // Field accesses: ldfld, ldflda, stfld, ldsfld
        case 0x7b: case 0x7c: case 0x7d: case 0x7e: {
            check_ba(len - pos >= 4, "truncated field opcode");
            ins.operand = read_u32(base + pos);
            pos += 4;
            const uint32_t tbl = ins.operand >> 24;
            const uint32_t row = ins.operand & ba_mask;
            if (tbl == 4) {
                if (ins.operand == prog.tk.f_array) ins.field = FieldId::BitArray_array;
                else if (ins.operand == prog.tk.f_bit_length) ins.field = FieldId::BitArray_bitLength;
                else if (ins.operand == prog.tk.f_version) ins.field = FieldId::BitArray_version;
                else if (ins.operand == prog.tk.f_is_little_endian) ins.field = FieldId::BitConverter_IsLittleEndian;
                else check_ba(false, "unsupported CoreLib FieldDef in BitArray");
            } else if (tbl == 10 && row && row <= t.count(10)) {
                const uint32_t parent = t.get(10, row, 0);
                check_ba((parent & 7u) == 4, "expected TypeSpec MemberRef field");
                const auto pts = parse_type_spec(core, prog.tk, 0x1b000000u | (parent >> 3));
                const auto fname = t.string(t.get(10, row, 1));
                if ((pts.generic_def == prog.tk.span_td || pts.generic_def == prog.tk.ro_span_td) && fname == "_reference")
                    ins.field = FieldId::Span_reference;
                else if ((pts.generic_def == prog.tk.span_td || pts.generic_def == prog.tk.ro_span_td) && fname == "_length")
                    ins.field = FieldId::Span_length;
                else if (pts.generic_def == prog.tk.tuple2_td && fname == "Item1")
                    ins.field = FieldId::Tuple2_Item1;
                else if (pts.generic_def == prog.tk.tuple2_td && fname == "Item2")
                    ins.field = FieldId::Tuple2_Item2;
                else if (pts.generic_def == prog.tk.empty_array_td && fname == "Value")
                    ins.field = FieldId::EmptyArray_Value;
                else check_ba(false, "unsupported CoreLib MemberRef field in BitArray");
            } else {
                check_ba(false, "invalid field token in BitArray");
            }
            break;
        }
        // Type-token opcodes: isinst, box, newarr, ldelema, stelem, ldtoken, initobj, sizeof
        case 0x75: case 0x8c: case 0x8d: case 0x8f: case 0xa4: case 0xd0: case 0xfe15: case 0xfe1c: {
            check_ba(len - pos >= 4, "truncated type opcode");
            ins.operand = read_u32(base + pos);
            pos += 4;
            const uint32_t tbl = ins.operand >> 24;
            if (tbl == 2) {
                if (ins.operand == prog.tk.byte_td) ins.tag = 5;
                else if (ins.operand == prog.tk.int32_td) ins.tag = 8;
                else if (ins.operand == prog.tk.bool_td) ins.tag = 2;
                else if (ins.operand == prog.tk.uint32_td) ins.tag = 9;
                else check_ba(false, "unsupported TypeDef operand in BitArray");
            } else if (tbl == 27) {
                const auto pts = parse_type_spec(core, prog.tk, ins.operand);
                if (op == 0x75) {
                    check_ba(pts.is_szarray && (pts.simple_tag == 8 || pts.simple_tag == 5 || pts.simple_tag == 2),
                            "unsupported isinst target in BitArray");
                }
                ins.tag = pts.simple_tag;
            } else {
                check_ba(false, "unsupported type token in BitArray");
            }
            break;
        }
        // Call instructions: call (0x28), callvirt (0x6f), newobj (0x73)
        case 0x28: case 0x6f: case 0x73: {
            check_ba(len - pos >= 4, "truncated call opcode");
            ins.operand = read_u32(base + pos);
            pos += 4;
            const uint32_t tok = ins.operand;
            const uint32_t tbl = tok >> 24;
            const uint32_t row = tok & ba_mask;

            const auto bind_target_md = [&](uint32_t md_tok, uint8_t ta0, uint8_t ma0, uint8_t ma1) {
                ins.type_arg0 = ta0;
                ins.method_arg0 = ma0;
                ins.method_arg1 = ma1;
                if (ins.constraint && md_tok == find_method(core, reader, prog.tk.binary_op_iface, "Invoke",
                        [](const Method& m, const metadata::MethodSignatureTree& s) {
                            return s.generic_arity == 0 && m.parameter_count == 2;
                        })) {
                    ins.is_binary_op_dispatch = true;
                    ins.pop_count = 2;
                    ins.push_count = 1;
                    return;
                }
                if (const auto bit = prog.token_to_body.find(md_tok); bit != prog.token_to_body.end()) {
                    ins.callee = bit->second;
                    const auto& target_body = prog.bodies[static_cast<size_t>(ins.callee)];
                    ins.pop_count = static_cast<uint8_t>(op == 0x73 ? target_body.arg_count - 1u : target_body.arg_count);
                    ins.push_count = static_cast<uint8_t>(op == 0x73 ? 1u : (target_body.returns_void ? 0u : 1u));
                    ins.is_span_ctor = (ins.callee == BodyId::SpanCtorArr || ins.callee == BodyId::SpanCtorArrRange ||
                                        ins.callee == BodyId::SpanCtorRef);
                    ins.is_ro_span_ctor = (ins.callee == BodyId::RoSpanCtorArr || ins.callee == BodyId::RoSpanCtorRef);
                    ins.is_tuple_ctor = (ins.callee == BodyId::Tuple2Ctor);
                    return;
                }
                if (const auto sit = prog.token_to_service.find(md_tok); sit != prog.token_to_service.end()) {
                    ins.service = sit->second.first;
                    ins.service_method = sit->second.second;
                    const auto sig = reader.read(md_tok);
                    const bool inst = (sig.signature.calling_convention & 0x20u) != 0;
                    const uint32_t total_args = static_cast<uint32_t>(sig.signature.children.size() - 1u) + (inst ? 1u : 0u);
                    ins.pop_count = static_cast<uint8_t>(op == 0x73 ? total_args - 1u : total_args);
                    ins.push_count = static_cast<uint8_t>(op == 0x73 ? 1u : (sig.signature.children[0].kind == E::Void ? 0u : 1u));
                    return;
                }
                // Check if this is an explicitly recognized dead-branch CoreLib call (SIMD / ref-array guard).
                const auto& md = check_method_def(core, md_tok);
                const auto sig = reader.read(md_tok);
                const bool inst = (sig.signature.calling_convention & 0x20u) != 0;
                const uint32_t total_args = static_cast<uint32_t>(sig.signature.children.size() - 1u) + (inst ? 1u : 0u);
                const bool allowed_dead =
                    md.type.rfind("System.Runtime.Intrinsics.", 0) == 0 ||
                    md.type == "System.ThrowHelper" ||
                    md.type == "System.Object" ||
                    md.type == "System.Type" ||
                    md.type == "System.Buffer" ||
                    md.type == "System.SpanHelpers" ||
                    md.type == "System.Runtime.CompilerServices.Unsafe" ||
                    (md.type == "System.Collections.BitArray" && md.name.find("Apply") != std::string::npos);
                check_ba(allowed_dead, "unsupported CoreLib call target in BitArray");
                ins.service = ServiceId::DeadGuard;
                ins.service_method = &md;
                ins.pop_count = static_cast<uint8_t>(op == 0x73 ? total_args - 1u : total_args);
                ins.push_count = static_cast<uint8_t>(op == 0x73 ? 1u : (sig.signature.children[0].kind == E::Void ? 0u : 1u));
            };

            if (tbl == 6) {
                bind_target_md(tok, 0, 0, 0);
            } else if (tbl == 43) {
                const auto ms = parse_method_spec(core, prog.tk, tok);
                check_ba((ms.method_token >> 24) == 6, "expected MethodDef inside MethodSpec");
                bind_target_md(ms.method_token, 0, ms.arg0, ms.arg1);
            } else if (tbl == 10 && row && row <= t.count(10)) {
                const uint32_t parent = t.get(10, row, 0);
                check_ba((parent & 7u) == 4, "expected TypeSpec MemberRef call");
                const auto pts = parse_type_spec(core, prog.tk, 0x1b000000u | (parent >> 3));
                const auto mname = t.string(t.get(10, row, 1));
                const auto msig_blob = t.blob(t.get(10, row, 2));
                if (ins.constraint && pts.generic_def == prog.tk.number_base_td && mname == "IsNegative") {
                    // Constrained INumberBase<T>::IsNegative -> Int32::IsNegative
                    ins.callee = BodyId::Int32IsNegative;
                    ins.type_arg0 = 8;
                    ins.pop_count = 1;
                    ins.push_count = 1;
                } else if (pts.generic_def == prog.tk.span_td || pts.generic_def == prog.tk.ro_span_td ||
                           pts.generic_def == prog.tk.tuple2_td || pts.generic_def == prog.tk.vec256_td) {
                    const uint32_t md_tok = find_method(core, reader, pts.generic_def, mname,
                        [&](const Method& md, const metadata::MethodSignatureTree&) {
                            return blob_matches(core, {md.signature_offset, md.signature_size},
                                std::vector<uint8_t>(core.image.bytes.data() + msig_blob.offset,
                                                     core.image.bytes.data() + msig_blob.offset + msig_blob.size));
                        });
                    bind_target_md(md_tok, pts.arg0, 0, 0);
                } else {
                    // Dead SIMD generic TypeSpec member (e.g. Vector512<byte>.get_Count / get_Zero)
                    const auto cls_it = core.classes.find(pts.generic_def);
                    check_ba(cls_it != core.classes.end(), "unknown MemberRef owner TypeDef");
                    const auto ns = t.string(t.get(2, pts.generic_def & ba_mask, 2));
                    check_ba(ns.rfind("System.Runtime.Intrinsics", 0) == 0, "unsupported MemberRef call in BitArray");
                    const uint32_t md_tok = find_method(core, reader, pts.generic_def, mname,
                        [&](const Method& md, const metadata::MethodSignatureTree&) {
                            return blob_matches(core, {md.signature_offset, md.signature_size},
                                std::vector<uint8_t>(core.image.bytes.data() + msig_blob.offset,
                                                     core.image.bytes.data() + msig_blob.offset + msig_blob.size));
                        });
                    bind_target_md(md_tok, pts.arg0, 0, 0);
                }
            } else {
                check_ba(false, "invalid call token in BitArray");
            }
            break;
        }
        default:
            check_ba(false, "unsupported IL opcode in BitArray CoreLib body");
        }
        bound.code.push_back(std::move(ins));
    }
    check_ba(!pending_constraint && !bound.code.empty(), "dangling prefix or empty BitArray body");

    // Resolve all branch targets to exact instruction indices.
    for (const auto& [src_idx, dst_il] : pending_branches) {
        const auto it = offset_to_idx.find(dst_il);
        check_ba(it != offset_to_idx.end(), "branch target does not land on instruction boundary");
        bound.code[src_idx].target = it->second;
    }

    // Static stack-height verification across all reachable instructions.
    const size_t n = bound.code.size();
    std::vector<int32_t> heights(n, -1);
    std::vector<uint32_t> worklist;
    heights[0] = 0;
    worklist.push_back(0);
    while (!worklist.empty()) {
        const uint32_t i = worklist.back();
        worklist.pop_back();
        const auto& ins = bound.code[i];
        int32_t h = heights[i];
        int32_t pop_n = 0, push_n = 0;
        bool fallthrough = true;
        bool has_branch = false;
        switch (ins.op) {
        case 0x00: break;
        case 0x02: case 0x03: case 0x04: case 0x05:
        case 0x06: case 0x07: case 0x08: case 0x09:
        case 0x0e: case 0x0f: case 0x11: case 0x12:
        case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
        case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
        case 0x1f: case 0x20: case 0x21: case 0x72: case 0x7e: case 0xd0: case 0xfe1c:
            push_n = 1; break;
        case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x10: case 0x13: case 0x26:
            pop_n = 1; break;
        case 0x25: pop_n = 1; push_n = 2; break;
        case 0x2a:
            pop_n = bound.returns_void ? 0 : 1;
            fallthrough = false;
            break;
        case 0x7a:
            pop_n = 1;
            fallthrough = false;
            break;
        case 0x2b: case 0x38:
            has_branch = true;
            fallthrough = false;
            break;
        case 0x2c: case 0x2d: case 0x39: case 0x3a:
            pop_n = 1; has_branch = true; break;
        case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x33:
        case 0x34: case 0x35: case 0x36: case 0x37:
        case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f: case 0x40:
        case 0x41: case 0x42: case 0x43: case 0x44:
            pop_n = 2; has_branch = true; break;
        case 0x47: case 0x4a: case 0x50: case 0x65: case 0x66:
        case 0x69: case 0x6a: case 0x6d: case 0x6e: case 0x75: case 0x7b: case 0x7c:
        case 0x84: case 0x8c: case 0x8d: case 0x8e: case 0xd2: case 0xd3: case 0xe0:
            pop_n = 1; push_n = 1; break;
        case 0x51: case 0x52: case 0x54: case 0x7d:
            pop_n = 2; break;
        case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5e:
        case 0x5f: case 0x60: case 0x61: case 0x62: case 0x63: case 0x64:
        case 0x8f: case 0x91: case 0x94: case 0xd8:
        case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05:
            pop_n = 2; push_n = 1; break;
        case 0x9c: case 0x9e: case 0xa4:
            pop_n = 3; break;
        case 0xfe15:
            pop_n = 1; break;
        case 0x28: case 0x6f: case 0x73:
            pop_n = ins.pop_count; push_n = ins.push_count; break;
        default:
            check_ba(false, "stack check hit unknown opcode");
        }
        check_ba(h >= pop_n, "BitArray IL stack underflow");
        h = h - pop_n + push_n;
        check_ba(h >= 0 && static_cast<uint32_t>(h) <= bound.max_stack, "BitArray IL stack overflow");
        if (ins.op == 0x2a) check_ba(h == 0, "BitArray IL non-empty stack at ret");
        const auto edge = [&](uint32_t next_idx) {
            check_ba(next_idx < n, "BitArray IL control flow past end");
            if (heights[next_idx] < 0) {
                heights[next_idx] = h;
                worklist.push_back(next_idx);
            } else {
                check_ba(heights[next_idx] == h, "BitArray IL stack height mismatch at merge");
            }
        };
        if (has_branch) edge(ins.target);
        if (fallthrough) edge(i + 1u);
    }
}

}  // namespace bit_array_il

LinkedBitArray::Program::Program(const Module& module, uint32_t bit_array_type) : core(&module) {
    using namespace bit_array_il;
    const auto& t = module.tables;
    metadata::MethodSignatureReader reader(module.pe, t);

    tk.bit_array = bit_array_type;
    const auto& ba_cls = module.classes.at(tk.bit_array);
    tk.object_td = find_typedef(module, "System", "Object");
    check_ba(!ba_cls.enclosing && ba_cls.sealed && !ba_cls.generic && ba_cls.base == tk.object_td &&
            t.string(t.get(2, tk.bit_array & ba_mask, 1)) == "BitArray" &&
            t.string(t.get(2, tk.bit_array & ba_mask, 2)) == "System.Collections",
            "invalid CoreLib System.Collections.BitArray TypeDef");

    // Nested BinaryOp types
    tk.and_op = find_typedef(module, "", "AndBinaryOp", tk.bit_array);
    tk.or_op = find_typedef(module, "", "OrBinaryOp", tk.bit_array);
    tk.xor_op = find_typedef(module, "", "XorBinaryOp", tk.bit_array);
    tk.not_op = find_typedef(module, "", "NotBinaryOp", tk.bit_array);
    tk.binary_op_iface = find_typedef(module, "", "IBinaryOp", tk.bit_array);

    // CoreLib supporting types
    tk.array_td = find_typedef(module, "System", "Array");
    tk.byte_td = find_typedef(module, "System", "Byte");
    tk.bool_td = find_typedef(module, "System", "Boolean");
    tk.int32_td = find_typedef(module, "System", "Int32");
    tk.uint32_td = find_typedef(module, "System", "UInt32");
    tk.span_td = find_typedef(module, "System", "Span`1");
    tk.ro_span_td = find_typedef(module, "System", "ReadOnlySpan`1");
    tk.tuple2_td = find_typedef(module, "System", "ValueTuple`2");
    tk.vec256_td = find_typedef(module, "System.Runtime.Intrinsics", "Vector256`1");
    tk.empty_array_td = find_typedef(module, "", "EmptyArray`1", tk.array_td);
    tk.bit_converter_td = find_typedef(module, "System", "BitConverter");
    tk.math_td = find_typedef(module, "System", "Math");
    tk.mem_ext_td = find_typedef(module, "System", "MemoryExtensions");
    tk.mem_marshal_td = find_typedef(module, "System.Runtime.InteropServices", "MemoryMarshal");
    tk.unsafe_td = find_typedef(module, "System.Runtime.CompilerServices", "Unsafe");
    tk.buffer_td = find_typedef(module, "System", "Buffer");
    tk.span_helpers_td = find_typedef(module, "System", "SpanHelpers");
    tk.runtime_helpers_td = find_typedef(module, "System.Runtime.CompilerServices", "RuntimeHelpers");
    tk.sr_td = find_typedef(module, "System", "SR");
    tk.arg_null_td = find_typedef(module, "System", "ArgumentNullException");
    tk.arg_range_td = find_typedef(module, "System", "ArgumentOutOfRangeException");
    tk.arg_ex_td = find_typedef(module, "System", "ArgumentException");
    tk.type_td = find_typedef(module, "System", "Type");
    tk.throw_helper_td = find_typedef(module, "System", "ThrowHelper");
    tk.number_base_td = find_typedef(module, "System.Numerics", "INumberBase`1");
    tk.vec512_td = find_typedef(module, "System.Runtime.Intrinsics", "Vector512");
    tk.vec256_s_td = find_typedef(module, "System.Runtime.Intrinsics", "Vector256");
    tk.vec128_td = find_typedef(module, "System.Runtime.Intrinsics", "Vector128");
    tk.avx512bw_td = find_typedef(module, "System.Runtime.Intrinsics.X86", "Avx512BW");
    tk.avx2_td = find_typedef(module, "System.Runtime.Intrinsics.X86", "Avx2");
    tk.ssse3_td = find_typedef(module, "System.Runtime.Intrinsics.X86", "Ssse3");

    // Fields
    tk.f_array = find_field(module, tk.bit_array, "_array");
    tk.f_bit_length = find_field(module, tk.bit_array, "_bitLength");
    tk.f_version = find_field(module, tk.bit_array, "_version");
    tk.f_is_little_endian = find_field(module, tk.bit_converter_td, "IsLittleEndian");
    tk.f_span_ref = find_field(module, tk.span_td, "_reference");
    tk.f_span_len = find_field(module, tk.span_td, "_length");
    tk.f_ro_span_ref = find_field(module, tk.ro_span_td, "_reference");
    tk.f_ro_span_len = find_field(module, tk.ro_span_td, "_length");
    tk.f_tuple_item1 = find_field(module, tk.tuple2_td, "Item1");
    tk.f_tuple_item2 = find_field(module, tk.tuple2_td, "Item2");
    tk.f_empty_val = find_field(module, tk.empty_array_td, "Value");
    check_ba(blob_matches(module, t.blob(t.get(4, tk.f_array & ba_mask, 2)), {6, 0x1d, 5}) &&
            blob_matches(module, t.blob(t.get(4, tk.f_bit_length & ba_mask, 2)), {6, 8}) &&
            blob_matches(module, t.blob(t.get(4, tk.f_version & ba_mask, 2)), {6, 8}),
            "unexpected BitArray field layout");

    const auto register_body = [&](BodyId id, uint32_t md_tok, bool returns_obj = false, bool ctor = false) {
        const auto& md = check_method_def(module, md_tok);
        const auto sig = reader.read(md_tok);
        auto& b = bodies[static_cast<size_t>(id)];
        b.method = &md;
        b.instance = (sig.signature.calling_convention & 0x20u) != 0;
        b.arg_count = static_cast<uint32_t>(sig.signature.children.size() - 1u) + (b.instance ? 1u : 0u);
        b.returns_void = sig.signature.children[0].kind == E::Void;
        b.returns_object = returns_obj;
        b.constructs = ctor;
        check_ba(token_to_body.emplace(md_tok, id).second, "duplicate BitArray body registration");
    };
    const auto register_svc = [&](ServiceId sid, uint32_t md_tok) {
        const auto& md = check_method_def(module, md_tok);
        token_to_service[md_tok] = {sid, &md};
    };

    // Match helpers
    const auto is_sz = [](const metadata::TypeNode& n, E elem) {
        return n.kind == E::SzArray && n.children.size() == 1 && n.children[0].kind == elem;
    };
    const auto is_cls = [](const metadata::TypeNode& n, uint32_t td) {
        return n.kind == E::Class && n.type_token == td;
    };
    const auto is_gen_inst = [](const metadata::TypeNode& n, uint32_t td) {
        return n.kind == E::GenericInst && !n.children.empty() && n.children[0].type_token == td;
    };

    // 1. Bind all 27 public BitArray entrypoints
    register_body(BodyId::CtorInt, find_method(module, reader, tk.bit_array, ".ctor",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && s.signature.children[1].kind == E::I4;
        }), true, true);
    register_body(BodyId::CtorIntBool, find_method(module, reader, tk.bit_array, ".ctor",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 3 && s.signature.children[1].kind == E::I4 &&
                   s.signature.children[2].kind == E::Boolean;
        }), true, true);
    register_body(BodyId::CtorBytes, find_method(module, reader, tk.bit_array, ".ctor",
        [&](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && is_sz(s.signature.children[1], E::U1);
        }), true, true);
    register_body(BodyId::CtorBools, find_method(module, reader, tk.bit_array, ".ctor",
        [&](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && is_sz(s.signature.children[1], E::Boolean);
        }), true, true);
    register_body(BodyId::CtorInts, find_method(module, reader, tk.bit_array, ".ctor",
        [&](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && is_sz(s.signature.children[1], E::I4);
        }), true, true);
    register_body(BodyId::CtorBitArray, find_method(module, reader, tk.bit_array, ".ctor",
        [&](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && is_cls(s.signature.children[1], tk.bit_array);
        }), true, true);

    const auto ba_m = [&](std::string_view name, uint32_t arity) {
        return find_method(module, reader, tk.bit_array, name,
            [arity](const Method& m, const metadata::MethodSignatureTree& s) {
                return s.generic_arity == 0 && m.parameter_count == arity;
            });
    };
    register_body(BodyId::GetItem, ba_m("get_Item", 1));
    register_body(BodyId::SetItem, ba_m("set_Item", 2));
    register_body(BodyId::Get, ba_m("Get", 1));
    register_body(BodyId::Set, ba_m("Set", 2));
    register_body(BodyId::SetAll, ba_m("SetAll", 1));
    register_body(BodyId::And, ba_m("And", 1), true);
    register_body(BodyId::Or, ba_m("Or", 1), true);
    register_body(BodyId::Xor, ba_m("Xor", 1), true);
    register_body(BodyId::Not, ba_m("Not", 0), true);
    register_body(BodyId::RightShift, ba_m("RightShift", 1), true);
    register_body(BodyId::LeftShift, ba_m("LeftShift", 1), true);
    register_body(BodyId::GetLength, ba_m("get_Length", 0));
    register_body(BodyId::SetLength, ba_m("set_Length", 1));
    register_body(BodyId::CopyTo, ba_m("CopyTo", 2));
    register_body(BodyId::HasAllSet, ba_m("HasAllSet", 0));
    register_body(BodyId::HasAnySet, ba_m("HasAnySet", 0));
    register_body(BodyId::GetCount, ba_m("get_Count", 0));
    register_body(BodyId::GetSyncRoot, ba_m("get_SyncRoot", 0), true);
    register_body(BodyId::GetIsSynchronized, ba_m("get_IsSynchronized", 0));
    register_body(BodyId::GetIsReadOnly, ba_m("get_IsReadOnly", 0));
    register_body(BodyId::Clone, ba_m("Clone", 0), true);

    // 2. Private/internal BitArray helpers
    register_body(BodyId::ClearHighExtraBits, ba_m("ClearHighExtraBits", 0));
    register_body(BodyId::Invoke, find_method(module, reader, tk.bit_array, "Invoke",
        [](const Method& m, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && m.parameter_count == 1;
        }), true);
    register_body(BodyId::GetInt32ArrayLength, ba_m("GetInt32ArrayLengthFromBitLength", 1));
    register_body(BodyId::GetByteArrayLength, ba_m("GetByteArrayLengthFromBitLength", 1));
    register_body(BodyId::RoundUpToInt32, ba_m("RoundUpToMultipleSizeOfInt32", 1));
    register_body(BodyId::GetAlignedByteLen, ba_m("GetAlignedByteArrayLength", 1));
    register_body(BodyId::AllocateByteArray, ba_m("AllocateByteArray", 1));
    register_body(BodyId::ReverseIfBE, ba_m("ReverseIfBE", 1));
    register_body(BodyId::ThrowIndexRange, ba_m("ThrowArgumentOutOfRangeException", 1));

    // 3. Nested BinaryOp scalar Invoke(int, int)
    const auto binop_invoke = [&](uint32_t op_td) {
        return find_method(module, reader, op_td, "Invoke",
            [](const Method& m, const metadata::MethodSignatureTree& s) {
                return s.generic_arity == 0 && m.parameter_count == 2 &&
                       s.signature.children[0].kind == E::I4 && s.signature.children[1].kind == E::I4;
            });
    };
    register_body(BodyId::AndOpInvoke, binop_invoke(tk.and_op));
    register_body(BodyId::OrOpInvoke, binop_invoke(tk.or_op));
    register_body(BodyId::XorOpInvoke, binop_invoke(tk.xor_op));
    register_body(BodyId::NotOpInvoke, binop_invoke(tk.not_op));

    // 4. CoreLib Tier-2 managed IL callees
    register_body(BodyId::ObjectCtor, find_method(module, reader, tk.object_td, ".ctor",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 0; }));
    register_body(BodyId::DivRemI32, find_method(module, reader, tk.math_td, "DivRem",
        [&](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 3 && is_gen_inst(s.signature.children[0], tk.tuple2_td) &&
                   s.signature.children[1].kind == E::I4 && s.signature.children[2].kind == E::I4;
        }));
    register_body(BodyId::DivRemU32, find_method(module, reader, tk.math_td, "DivRem",
        [&](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 3 && is_gen_inst(s.signature.children[0], tk.tuple2_td) &&
                   s.signature.children[1].kind == E::U4 && s.signature.children[2].kind == E::U4;
        }));
    register_body(BodyId::MathMin, find_method(module, reader, tk.math_td, "Min",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 3 && s.signature.children[0].kind == E::I4 &&
                   s.signature.children[1].kind == E::I4 && s.signature.children[2].kind == E::I4;
        }));
    register_body(BodyId::Tuple2Ctor, find_method(module, reader, tk.tuple2_td, ".ctor",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 2; }));
    register_body(BodyId::ThrowIfNull, find_method(module, reader, tk.arg_null_td, "ThrowIfNull",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 3 && s.signature.children[1].kind == E::Object &&
                   s.signature.children[2].kind == E::String;
        }));
    register_body(BodyId::ThrowNull, find_method(module, reader, tk.arg_null_td, "Throw",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && s.signature.children[1].kind == E::String;
        }));
    register_body(BodyId::ThrowIfNegative, find_method(module, reader, tk.arg_range_td, "ThrowIfNegative",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && s.signature.children.size() == 3 &&
                   s.signature.children[1].kind == E::MethodVar && s.signature.children[2].kind == E::String;
        }));
    register_body(BodyId::ThrowNegative, find_method(module, reader, tk.arg_range_td, "ThrowNegative",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && s.signature.children.size() == 3 &&
                   s.signature.children[1].kind == E::MethodVar && s.signature.children[2].kind == E::String;
        }));
    register_body(BodyId::Int32IsNegative, find_method(module, reader, tk.int32_td, "IsNegative",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && s.signature.children[0].kind == E::Boolean &&
                   s.signature.children[1].kind == E::I4;
        }));
    {
        metadata::TypeNode i4{};
        i4.kind = E::I4;
        metadata::validate_generic_method_constraints(module.pe, t, bodies[static_cast<size_t>(BodyId::ThrowIfNegative)].method->token, {}, {i4});
        metadata::validate_generic_method_constraints(module.pe, t, bodies[static_cast<size_t>(BodyId::ThrowNegative)].method->token, {}, {i4});
    }

    const auto sr_prop = [&](BodyId bid, std::string_view name) {
        register_body(bid, find_method(module, reader, tk.sr_td, name,
            [](const Method& m, const metadata::MethodSignatureTree& s) {
                return m.parameter_count == 0 && s.signature.children[0].kind == E::String;
            }));
    };
    sr_prop(BodyId::SR_ArrayLengthsDiffer, "get_Arg_ArrayLengthsDiffer");
    sr_prop(BodyId::SR_BitArrayTypeUnsupported, "get_Arg_BitArrayTypeUnsupported");
    sr_prop(BodyId::SR_RankMultiDimNotSupported, "get_Arg_RankMultiDimNotSupported");
    sr_prop(BodyId::SR_ArrayTooLarge, "get_Argument_ArrayTooLarge");
    sr_prop(BodyId::SR_InvalidOffLen, "get_Argument_InvalidOffLen");
    sr_prop(BodyId::SR_IndexMustBeLess, "get_ArgumentOutOfRange_IndexMustBeLess");
    sr_prop(BodyId::SR_MustBeNonNegative, "get_ArgumentOutOfRange_Generic_MustBeNonNegative");

    register_body(BodyId::ArrayEmpty, find_method(module, reader, tk.array_td, "Empty",
        [](const Method& m, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && m.parameter_count == 0;
        }));
    register_body(BodyId::ArrayResize, find_method(module, reader, tk.array_td, "Resize",
        [](const Method& m, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && m.parameter_count == 2;
        }));
    register_body(BodyId::ArrayFill, find_method(module, reader, tk.array_td, "Fill",
        [](const Method& m, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && m.parameter_count == 2;
        }));
    register_body(BodyId::MemExtAsSpan3, find_method(module, reader, tk.mem_ext_td, "AsSpan",
        [](const Method& m, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && m.parameter_count == 3 && s.signature.children[1].kind == E::SzArray &&
                   s.signature.children[2].kind == E::I4 && s.signature.children[3].kind == E::I4;
        }));
    register_body(BodyId::MemExtAsSpan2, find_method(module, reader, tk.mem_ext_td, "AsSpan",
        [](const Method& m, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && m.parameter_count == 2 && s.signature.children[1].kind == E::SzArray &&
                   s.signature.children[2].kind == E::I4;
        }));
    register_body(BodyId::MemExtContainsAnyExcept, find_method(module, reader, tk.mem_ext_td, "ContainsAnyExcept",
        [&](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && s.signature.children.size() == 3 &&
                   is_gen_inst(s.signature.children[1], tk.ro_span_td) && s.signature.children[2].kind == E::MethodVar;
        }));
    register_body(BodyId::MemExtIndexOfAnyExcept, find_method(module, reader, tk.mem_ext_td, "IndexOfAnyExcept",
        [&](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && s.signature.children.size() == 3 &&
                   is_gen_inst(s.signature.children[1], tk.ro_span_td) && s.signature.children[2].kind == E::MethodVar;
        }));
    register_body(BodyId::MemMarshalCast, find_method(module, reader, tk.mem_marshal_td, "Cast",
        [&](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 2 && s.signature.children.size() == 2 &&
                   is_gen_inst(s.signature.children[0], tk.span_td) &&
                   is_gen_inst(s.signature.children[1], tk.span_td);
        }));
    register_body(BodyId::MemMarshalAsBytes, find_method(module, reader, tk.mem_marshal_td, "AsBytes",
        [&](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && s.signature.children.size() == 2 &&
                   is_gen_inst(s.signature.children[0], tk.ro_span_td) &&
                   is_gen_inst(s.signature.children[1], tk.ro_span_td);
        }));
    register_body(BodyId::MemMarshalGetRef, find_method(module, reader, tk.mem_marshal_td, "GetReference",
        [&](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && s.signature.children.size() == 2 &&
                   is_gen_inst(s.signature.children[1], tk.ro_span_td);
        }));
    register_body(BodyId::BufferMemmove, find_method(module, reader, tk.buffer_td, "Memmove",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && s.signature.children.size() == 4 &&
                   s.signature.children[1].kind == E::ByRef && s.signature.children[2].kind == E::ByRef &&
                   s.signature.children[3].kind == E::NativeUInt;
        }));
    register_body(BodyId::Vec256GetCount, find_method(module, reader, tk.vec256_td, "get_Count",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 0; }));

    // Span<T>
    register_body(BodyId::SpanCtorArr, find_method(module, reader, tk.span_td, ".ctor",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && s.signature.children[1].kind == E::SzArray;
        }));
    register_body(BodyId::SpanCtorArrRange, find_method(module, reader, tk.span_td, ".ctor",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 4 && s.signature.children[1].kind == E::SzArray &&
                   s.signature.children[2].kind == E::I4 && s.signature.children[3].kind == E::I4;
        }));
    register_body(BodyId::SpanCtorRef, find_method(module, reader, tk.span_td, ".ctor",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 3 && s.signature.children[1].kind == E::ByRef &&
                   s.signature.children[2].kind == E::I4;
        }));
    register_body(BodyId::SpanGetItem, find_method(module, reader, tk.span_td, "get_Item",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && s.signature.children[1].kind == E::I4;
        }));
    register_body(BodyId::SpanGetLength, find_method(module, reader, tk.span_td, "get_Length",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 0; }));
    register_body(BodyId::SpanImplicitArr, find_method(module, reader, tk.span_td, "op_Implicit",
        [&](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && is_gen_inst(s.signature.children[0], tk.span_td) &&
                   s.signature.children[1].kind == E::SzArray;
        }));
    register_body(BodyId::SpanClear, find_method(module, reader, tk.span_td, "Clear",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 0; }));
    register_body(BodyId::SpanFill, find_method(module, reader, tk.span_td, "Fill",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 1; }));
    register_body(BodyId::SpanCopyTo, find_method(module, reader, tk.span_td, "CopyTo",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 1; }));
    register_body(BodyId::SpanImplicitRO, find_method(module, reader, tk.span_td, "op_Implicit",
        [&](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && is_gen_inst(s.signature.children[0], tk.ro_span_td) &&
                   is_gen_inst(s.signature.children[1], tk.span_td);
        }));
    register_body(BodyId::SpanSlice1, find_method(module, reader, tk.span_td, "Slice",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 1; }));
    register_body(BodyId::SpanSlice2, find_method(module, reader, tk.span_td, "Slice",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 2; }));

    // ReadOnlySpan<T>
    register_body(BodyId::RoSpanCtorArr, find_method(module, reader, tk.ro_span_td, ".ctor",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && s.signature.children[1].kind == E::SzArray;
        }));
    register_body(BodyId::RoSpanCtorRef, find_method(module, reader, tk.ro_span_td, ".ctor",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 3 && s.signature.children[1].kind == E::ByRef &&
                   s.signature.children[2].kind == E::I4;
        }));
    register_body(BodyId::RoSpanGetItem, find_method(module, reader, tk.ro_span_td, "get_Item",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && s.signature.children[1].kind == E::I4;
        }));
    register_body(BodyId::RoSpanGetLength, find_method(module, reader, tk.ro_span_td, "get_Length",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 0; }));
    register_body(BodyId::RoSpanImplicitArr, find_method(module, reader, tk.ro_span_td, "op_Implicit",
        [&](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && is_gen_inst(s.signature.children[0], tk.ro_span_td) &&
                   s.signature.children[1].kind == E::SzArray;
        }));
    register_body(BodyId::RoSpanCopyTo, find_method(module, reader, tk.ro_span_td, "CopyTo",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 1; }));

    // 5. Leaf CoreLib services / JIT intrinsics
    register_svc(ServiceId::SR_GetResourceString, find_method(module, reader, tk.sr_td, "GetResourceString",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && s.signature.children[1].kind == E::String;
        }));
    register_svc(ServiceId::SR_Format1, find_method(module, reader, tk.sr_td, "Format",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 3 && s.signature.children[1].kind == E::String &&
                   s.signature.children[2].kind == E::Object;
        }));
    register_svc(ServiceId::SR_Format2, find_method(module, reader, tk.sr_td, "Format",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 4 && s.signature.children[1].kind == E::String &&
                   s.signature.children[2].kind == E::Object && s.signature.children[3].kind == E::Object;
        }));
    register_svc(ServiceId::ArgNullCtor, find_method(module, reader, tk.arg_null_td, ".ctor",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && s.signature.children[1].kind == E::String;
        }));
    register_svc(ServiceId::ArgRangeCtor, find_method(module, reader, tk.arg_range_td, ".ctor",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 4 && s.signature.children[1].kind == E::String &&
                   s.signature.children[2].kind == E::Object && s.signature.children[3].kind == E::String;
        }));
    register_svc(ServiceId::ArgExCtor1, find_method(module, reader, tk.arg_ex_td, ".ctor",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 2 && s.signature.children[1].kind == E::String;
        }));
    register_svc(ServiceId::ArgExCtor2, find_method(module, reader, tk.arg_ex_td, ".ctor",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 3 && s.signature.children[1].kind == E::String &&
                   s.signature.children[2].kind == E::String;
        }));
    register_svc(ServiceId::ArrayCopy3, find_method(module, reader, tk.array_td, "Copy",
        [&](const Method&, const metadata::MethodSignatureTree& s) {
            return s.signature.children.size() == 4 && is_cls(s.signature.children[1], tk.array_td) &&
                   is_cls(s.signature.children[2], tk.array_td) && s.signature.children[3].kind == E::I4;
        }));
    register_svc(ServiceId::ArrayGetRank, find_method(module, reader, tk.array_td, "get_Rank",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 0; }));
    register_svc(ServiceId::ArrayGetLength, find_method(module, reader, tk.array_td, "get_Length",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 0; }));
    register_svc(ServiceId::GetArrayDataRef, find_method(module, reader, tk.mem_marshal_td, "GetArrayDataReference",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && s.signature.children.size() == 2 &&
                   s.signature.children[1].kind == E::SzArray;
        }));
    register_svc(ServiceId::UnsafeAsRef, find_method(module, reader, tk.unsafe_td, "As",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 2 && s.signature.children.size() == 2 &&
                   s.signature.children[0].kind == E::ByRef && s.signature.children[1].kind == E::ByRef;
        }));
    register_svc(ServiceId::UnsafeAdd, find_method(module, reader, tk.unsafe_td, "Add",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && s.signature.children.size() == 3 &&
                   s.signature.children[0].kind == E::ByRef && s.signature.children[1].kind == E::ByRef &&
                   s.signature.children[2].kind == E::NativeInt;
        }));
    register_svc(ServiceId::UnsafeBitCast, find_method(module, reader, tk.unsafe_td, "BitCast",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 2 && s.signature.children.size() == 2;
        }));
    register_svc(ServiceId::IsRefOrContainsRefs, find_method(module, reader, tk.runtime_helpers_td, "IsReferenceOrContainsReferences",
        [](const Method& m, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && m.parameter_count == 0;
        }));
    register_svc(ServiceId::IsBitwiseEquatable, find_method(module, reader, tk.runtime_helpers_td, "IsBitwiseEquatable",
        [](const Method& m, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && m.parameter_count == 0;
        }));
    register_svc(ServiceId::TypeFromHandle, find_method(module, reader, tk.type_td, "GetTypeFromHandle",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 1; }));
    register_svc(ServiceId::TypeIsValueType, find_method(module, reader, tk.type_td, "get_IsValueType",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 0; }));
    register_svc(ServiceId::SimdFalse, find_method(module, reader, tk.vec512_td, "get_IsHardwareAccelerated",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 0; }));
    register_svc(ServiceId::SimdFalse, find_method(module, reader, tk.vec256_s_td, "get_IsHardwareAccelerated",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 0; }));
    register_svc(ServiceId::SimdFalse, find_method(module, reader, tk.vec128_td, "get_IsHardwareAccelerated",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 0; }));
    register_svc(ServiceId::SimdFalse, find_method(module, reader, tk.avx512bw_td, "get_IsSupported",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 0; }));
    register_svc(ServiceId::SimdFalse, find_method(module, reader, tk.avx2_td, "get_IsSupported",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 0; }));
    register_svc(ServiceId::SimdFalse, find_method(module, reader, tk.ssse3_td, "get_IsSupported",
        [](const Method& m, const metadata::MethodSignatureTree&) { return m.parameter_count == 0; }));
    register_svc(ServiceId::Vec128Create2L, find_method(module, reader, tk.vec128_td, "Create",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 0 && s.signature.children.size() == 3 &&
                   s.signature.children[1].kind == E::I8 && s.signature.children[2].kind == E::I8;
        }));
    register_svc(ServiceId::Vec128AsByte, find_method(module, reader, tk.vec128_td, "AsByte",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && s.signature.children.size() == 2;
        }));
    register_svc(ServiceId::ThrowUnsupportedVec, find_method(module, reader, tk.throw_helper_td, "ThrowForUnsupportedIntrinsicsVector128BaseType",
        [](const Method& m, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && m.parameter_count == 0;
        }));
    register_svc(ServiceId::SpanMemmove, find_method(module, reader, tk.span_helpers_td, "Memmove",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 0 && s.signature.children.size() == 4 &&
                   s.signature.children[1].kind == E::ByRef && s.signature.children[2].kind == E::ByRef &&
                   s.signature.children[3].kind == E::NativeUInt;
        }));
    register_svc(ServiceId::SpanClearNoRefs, find_method(module, reader, tk.span_helpers_td, "ClearWithoutReferences",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 0 && s.signature.children.size() == 3 &&
                   s.signature.children[1].kind == E::ByRef && s.signature.children[2].kind == E::NativeUInt;
        }));
    register_svc(ServiceId::SpanFill, find_method(module, reader, tk.span_helpers_td, "Fill",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && s.signature.children.size() == 4 &&
                   s.signature.children[1].kind == E::ByRef && s.signature.children[2].kind == E::NativeUInt &&
                   s.signature.children[3].kind == E::MethodVar;
        }));
    register_svc(ServiceId::SpanIndexOfAnyExcept, find_method(module, reader, tk.span_helpers_td, "IndexOfAnyExceptValueType",
        [](const Method&, const metadata::MethodSignatureTree& s) {
            return s.generic_arity == 1 && s.signature.children.size() == 4 &&
                   s.signature.children[1].kind == E::ByRef && s.signature.children[2].kind == E::MethodVar &&
                   s.signature.children[3].kind == E::I4;
        }));

    // Decode & statically validate all 81 managed CoreLib IL bodies!
    for (size_t i = 0; i < body_count; ++i) {
        decode_and_validate_body(module, *this, static_cast<BodyId>(i));
    }
}

namespace bit_array_il {

enum class ValKind : uint8_t {
    Empty, Int, BitArray, Array, String, BoxInt, TypeHandle, Span, Tuple2, ByRef, PendingEx, Vec128
};

enum class RefKind : uint8_t { None, ArrayByte, FieldArray, Local, Arg, Temp };

struct PendingException {
    const char* type = nullptr;
    uint32_t param = 0;
    uint32_t message = 0;
    int32_t actual = 0;
    bool has_actual = false;
};

struct Slot {
    ValKind kind = ValKind::Empty;
    bool is_i64 = false;
    uint64_t bits = 0;
    LinkedBitArray::ArrayHandle array{};
    uint32_t offset = 0;     // span byte_offset or ByRef offset/slot
    int32_t length = 0;      // span length or Tuple2 item2
    uint32_t item1 = 0;      // Tuple2 item1 or ByRef frame_idx
    uint8_t elem_size = 0;   // span element size or TypeHandle tag
    RefKind ref_kind = RefKind::None;
    PendingException ex{};

    static Slot integer(uint32_t v) { Slot s; s.kind = ValKind::Int; s.bits = v; return s; }
    static Slot int64(uint64_t v) { Slot s; s.kind = ValKind::Int; s.is_i64 = true; s.bits = v; return s; }
    static Slot bit_array(uint32_t id) { Slot s; s.kind = ValKind::BitArray; s.bits = id; return s; }
    static Slot arr(LinkedBitArray::ArrayHandle a) { Slot s; s.kind = ValKind::Array; s.array = a; s.bits = a.id; return s; }
    static Slot str(uint32_t id) { Slot s; s.kind = ValKind::String; s.bits = id; return s; }
    static Slot box_i32(int32_t v) { Slot s; s.kind = ValKind::BoxInt; s.bits = static_cast<uint32_t>(v); return s; }
    static Slot type_tag(uint8_t tag) { Slot s; s.kind = ValKind::TypeHandle; s.elem_size = tag; return s; }
    static Slot array_ref(LinkedBitArray::ArrayHandle a, uint32_t off) {
        Slot s; s.kind = ValKind::ByRef; s.ref_kind = RefKind::ArrayByte; s.array = a; s.offset = off; return s;
    }
    static Slot field_array_ref(uint32_t ba_id) {
        Slot s; s.kind = ValKind::ByRef; s.ref_kind = RefKind::FieldArray; s.bits = ba_id; return s;
    }
    static Slot slot_ref(RefKind rk, uint32_t frame_idx, uint32_t slot_idx) {
        Slot s; s.kind = ValKind::ByRef; s.ref_kind = rk; s.item1 = frame_idx; s.offset = slot_idx; return s;
    }
};

struct RuntimeFrame {
    BodyId body = BodyId::Count;
    uint8_t type_arg0 = 0;
    uint8_t method_arg0 = 0;
    uint8_t method_arg1 = 0;
    std::vector<Slot> args;
    std::vector<Slot> locals;
    std::vector<Slot> stack;
    Slot temp{};
};

std::u16string i32_to_u16(int32_t v) {
    const std::string s = std::to_string(v);
    return std::u16string(s.begin(), s.end());
}

uint32_t format_sr(StringPool& strings, uint32_t fmt_id, const Slot* vals, size_t count) {
    const auto fmt = strings.text(fmt_id);
    std::u16string out;
    out.reserve(fmt.size() + 32u);
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] == u'{' && i + 2 < fmt.size() && fmt[i + 2] == u'}' &&
            (fmt[i + 1] == u'0' || fmt[i + 1] == u'1')) {
            const size_t idx = static_cast<size_t>(fmt[i + 1] - u'0');
            if (idx < count) {
                const auto& arg = vals[idx];
                if (arg.kind == ValKind::String) {
                    if (arg.bits) out += strings.text(static_cast<uint32_t>(arg.bits));
                } else if (arg.kind == ValKind::BoxInt || arg.kind == ValKind::Int) {
                    out += i32_to_u16(to_i32(static_cast<uint32_t>(arg.bits)));
                }
            }
            i += 2;
        } else {
            out.push_back(fmt[i]);
        }
    }
    return strings.create(out);
}

struct Executor {
    const LinkedBitArray::Program& prog;
    StringPool& strings;
    uint64_t& budget;
    uint32_t max_depth;
    const LinkedBitArray::Host& host;
    const LinkedManifest::Trace& trace;
    std::vector<RuntimeFrame> frames;

    [[noreturn]] void fail(const Method& m, uint32_t il, int32_t status, const char* reason) const {
        throw ir::Error{status, m.token, il, reason, &prog.core->image};
    }

    uint8_t resolve_tag(const RuntimeFrame& f, uint8_t t) const {
        if (t == tag_var0) return f.type_arg0;
        if (t == tag_mvar0) return f.method_arg0;
        if (t == tag_mvar1) return f.method_arg1;
        return t;
    }

    Slot& deref_slot(const Slot& ref, const Method& m, uint32_t il) {
        if (ref.kind != ValKind::ByRef) fail(m, il, 3, "expected ByRef slot");
        if (ref.item1 >= frames.size()) fail(m, il, 3, "invalid ByRef frame");
        auto& f = frames[ref.item1];
        if (ref.ref_kind == RefKind::Local) return f.locals.at(ref.offset);
        if (ref.ref_kind == RefKind::Arg) return f.args.at(ref.offset);
        if (ref.ref_kind == RefKind::Temp) return f.temp;
        fail(m, il, 3, "invalid slot ByRef kind");
    }

    uint32_t total_bytes(LinkedBitArray::ArrayHandle arr) const {
        if (!arr.id) return 0u;
        const uint32_t len = host.array_length(arr);
        if (arr.kind == LinkedBitArray::ArrayKind::Int) return len * 4u;
        return len;
    }

    Slot run_service(const Method& caller, const DecodedIns& ins, uint32_t frame_idx,
                     const std::vector<Slot>& args) {
        if (trace) {
            trace(caller, make_edge(ins.il, ins.op, ins.operand, ins.constraint), *ins.service_method, "service");
        }
        const auto& f = frames[frame_idx];
        const uint8_t ma0 = resolve_tag(f, ins.method_arg0);
        const uint8_t ta0 = resolve_tag(f, ins.type_arg0);
        switch (ins.service) {
        case ServiceId::SR_GetResourceString:
            return Slot::str(host.resource(*prog.core, static_cast<uint32_t>(args[0].bits)));
        case ServiceId::SR_Format1:
            return Slot::str(format_sr(strings, static_cast<uint32_t>(args[0].bits), &args[1], 1));
        case ServiceId::SR_Format2:
            return Slot::str(format_sr(strings, static_cast<uint32_t>(args[0].bits), &args[1], 2));
        case ServiceId::ArgNullCtor: {
            Slot s;
            s.kind = ValKind::PendingEx;
            s.ex = {"System.ArgumentNullException", static_cast<uint32_t>(args[0].bits), 0u, 0, false};
            return s;
        }
        case ServiceId::ArgRangeCtor: {
            Slot s;
            s.kind = ValKind::PendingEx;
            s.ex = {"System.ArgumentOutOfRangeException", static_cast<uint32_t>(args[0].bits),
                    static_cast<uint32_t>(args[2].bits), to_i32(static_cast<uint32_t>(args[1].bits)), true};
            return s;
        }
        case ServiceId::ArgExCtor1: {
            Slot s;
            s.kind = ValKind::PendingEx;
            s.ex = {"System.ArgumentException", 0u, static_cast<uint32_t>(args[0].bits), 0, false};
            return s;
        }
        case ServiceId::ArgExCtor2: {
            Slot s;
            s.kind = ValKind::PendingEx;
            s.ex = {"System.ArgumentException", static_cast<uint32_t>(args[1].bits),
                    static_cast<uint32_t>(args[0].bits), 0, false};
            return s;
        }
        case ServiceId::ArrayCopy3: {
            const auto src = args[0].array;
            const auto dst = args[1].array;
            const int32_t count = to_i32(static_cast<uint32_t>(args[2].bits));
            if (count < 0 || !src.id || !dst.id) fail(caller, ins.il, 3, "invalid Array.Copy");
            const uint32_t n = static_cast<uint32_t>(count);
            if (n > total_bytes(src) || n > total_bytes(dst)) fail(caller, ins.il, 3, "Array.Copy bounds");
            const bool back = (src.id == dst.id && src.kind == dst.kind);
            for (uint32_t i = 0; i < n; ++i) {
                const uint32_t k = back ? (n - 1u - i) : i;
                host.write_byte(dst, k, host.read_byte(src, k));
            }
            return {};
        }
        case ServiceId::ArrayGetRank:
            return Slot::integer(static_cast<uint32_t>(host.array_rank(args[0].array)));
        case ServiceId::ArrayGetLength:
            return Slot::integer(host.array_length(args[0].array));
        case ServiceId::GetArrayDataRef:
            return Slot::array_ref(args[0].array, 0u);
        case ServiceId::UnsafeAsRef:
            return args[0];
        case ServiceId::UnsafeAdd: {
            const uint8_t elem = ma0 ? ma0 : ta0;
            const uint32_t stride = elem_size_of(elem);
            if (!stride || args[0].kind != ValKind::ByRef || args[0].ref_kind != RefKind::ArrayByte)
                fail(caller, ins.il, 3, "invalid Unsafe.Add");
            const int64_t delta = args[1].is_i64 ? to_i64(args[1].bits)
                                                 : static_cast<int64_t>(to_i32(static_cast<uint32_t>(args[1].bits)));
            const int64_t next = static_cast<int64_t>(args[0].offset) + delta * static_cast<int64_t>(stride);
            if (next < 0 || next > static_cast<int64_t>(total_bytes(args[0].array)))
                fail(caller, ins.il, 3, "Unsafe.Add out of bounds");
            return Slot::array_ref(args[0].array, static_cast<uint32_t>(next));
        }
        case ServiceId::UnsafeBitCast:
            return args[0];
        case ServiceId::IsRefOrContainsRefs:
            return Slot::integer(0u);
        case ServiceId::IsBitwiseEquatable:
            return Slot::integer(1u);
        case ServiceId::TypeFromHandle:
            return args[0];
        case ServiceId::TypeIsValueType:
            return Slot::integer(elem_size_of(args[0].elem_size) != 0 ? 1u : 0u);
        case ServiceId::SimdFalse:
            return Slot::integer(0u);
        case ServiceId::Vec128Create2L:
        case ServiceId::Vec128AsByte: {
            Slot s; s.kind = ValKind::Vec128; return s;
        }
        case ServiceId::ThrowUnsupportedVec:
            if (!elem_size_of(ma0)) fail(caller, ins.il, 6, "System.NotSupportedException");
            return {};
        case ServiceId::SpanMemmove: {
            const uint64_t byte_count = args[2].bits;
            if (!byte_count) return {};
            if (args[0].ref_kind != RefKind::ArrayByte || args[1].ref_kind != RefKind::ArrayByte)
                fail(caller, ins.il, 3, "invalid SpanHelpers.Memmove target");
            const auto dst = args[0].array;
            const auto src = args[1].array;
            const uint32_t dst_off = args[0].offset;
            const uint32_t src_off = args[1].offset;
            if (byte_count > total_bytes(src) - src_off || byte_count > total_bytes(dst) - dst_off)
                fail(caller, ins.il, 3, "SpanHelpers.Memmove out of bounds");
            const uint32_t n = static_cast<uint32_t>(byte_count);
            const bool overlap_up = (src.id == dst.id && src.kind == dst.kind &&
                                     dst_off > src_off && dst_off < src_off + n);
            for (uint32_t i = 0; i < n; ++i) {
                const uint32_t k = overlap_up ? (n - 1u - i) : i;
                host.write_byte(dst, dst_off + k, host.read_byte(src, src_off + k));
            }
            return {};
        }
        case ServiceId::SpanClearNoRefs: {
            const uint64_t byte_count = args[1].bits;
            if (!byte_count) return {};
            if (args[0].ref_kind != RefKind::ArrayByte) fail(caller, ins.il, 3, "invalid ClearWithoutReferences");
            const auto dst = args[0].array;
            const uint32_t off = args[0].offset;
            if (byte_count > total_bytes(dst) - off) fail(caller, ins.il, 3, "ClearWithoutReferences out of bounds");
            const uint32_t n = static_cast<uint32_t>(byte_count);
            for (uint32_t i = 0; i < n; ++i) host.write_byte(dst, off + i, 0u);
            return {};
        }
        case ServiceId::SpanFill: {
            const uint64_t count = args[1].bits;
            if (!count) return {};
            if (args[0].ref_kind != RefKind::ArrayByte) fail(caller, ins.il, 3, "invalid SpanHelpers.Fill");
            const auto dst = args[0].array;
            const uint32_t off = args[0].offset;
            const uint8_t val = static_cast<uint8_t>(args[2].bits & 0xffu);
            if (count > total_bytes(dst) - off) fail(caller, ins.il, 3, "SpanHelpers.Fill out of bounds");
            const uint32_t n = static_cast<uint32_t>(count);
            for (uint32_t i = 0; i < n; ++i) host.write_byte(dst, off + i, val);
            return {};
        }
        case ServiceId::SpanIndexOfAnyExcept: {
            const int32_t len = to_i32(static_cast<uint32_t>(args[2].bits));
            if (len <= 0) return Slot::integer(static_cast<uint32_t>(-1));
            if (args[0].ref_kind != RefKind::ArrayByte) fail(caller, ins.il, 3, "invalid IndexOfAnyExceptValueType");
            const auto src = args[0].array;
            const uint32_t off = args[0].offset;
            const uint8_t target = static_cast<uint8_t>(args[1].bits & 0xffu);
            if (static_cast<uint32_t>(len) > total_bytes(src) - off)
                fail(caller, ins.il, 3, "IndexOfAnyExceptValueType out of bounds");
            for (int32_t i = 0; i < len; ++i) {
                if (host.read_byte(src, off + static_cast<uint32_t>(i)) != target)
                    return Slot::integer(static_cast<uint32_t>(i));
            }
            return Slot::integer(static_cast<uint32_t>(-1));
        }
        case ServiceId::DeadGuard:
        default:
            fail(caller, ins.il, 3, "unexpected guarded BitArray CoreLib branch");
        }
    }

    Slot run_body(BodyId id, std::vector<Slot> args, uint8_t type_arg0, uint8_t method_arg0, uint8_t method_arg1,
                  const Method* caller_method, const DecodedIns* call_ins) {
        if (frames.size() >= max_depth) {
            const auto& m = caller_method ? *caller_method : *prog.bodies[static_cast<size_t>(id)].method;
            fail(m, call_ins ? call_ins->il : 0u, 7, "BitArray call depth limit");
        }
        const auto& bound = prog.bodies[static_cast<size_t>(id)];
        const Method& self = *bound.method;
        if (caller_method && call_ins && trace) {
            trace(*caller_method, make_edge(call_ins->il, call_ins->op, call_ins->operand, call_ins->constraint), self, "enter");
        }
        const uint32_t frame_idx = static_cast<uint32_t>(frames.size());
        frames.push_back(RuntimeFrame{id, type_arg0, method_arg0, method_arg1, std::move(args),
                                      std::vector<Slot>(bound.local_count), {}, {}});
        frames.back().stack.reserve(bound.max_stack);

        const auto leave_trace = [&](bool unwound) {
            frames.pop_back();
            if (caller_method && call_ins && trace) {
                trace(*caller_method, make_edge(call_ins->il, call_ins->op, call_ins->operand, call_ins->constraint), self, unwound ? "unwind" : "return");
            }
        };

        try {
            uint32_t ip = 0;
            while (true) {
                if (!budget) fail(self, bound.code[ip].il, 7, "BitArray execution budget exhausted");
                --budget;
                const auto& ins = bound.code[ip];
                auto& f = frames[frame_idx];
                auto& st = f.stack;
                const auto pop = [&]() -> Slot {
                    Slot v = st.back();
                    st.pop_back();
                    return v;
                };
                const auto push = [&](Slot v) { st.push_back(v); };

                switch (ins.op) {
                case 0x00: ++ip; break;
                case 0x02: push(f.args[0]); ++ip; break;
                case 0x03: push(f.args[1]); ++ip; break;
                case 0x04: push(f.args[2]); ++ip; break;
                case 0x05: push(f.args[3]); ++ip; break;
                case 0x0e: push(f.args[ins.operand]); ++ip; break;
                case 0x0f: push(Slot::slot_ref(RefKind::Arg, frame_idx, ins.operand)); ++ip; break;
                case 0x10: f.args[ins.operand] = pop(); ++ip; break;
                case 0x06: push(f.locals[0]); ++ip; break;
                case 0x07: push(f.locals[1]); ++ip; break;
                case 0x08: push(f.locals[2]); ++ip; break;
                case 0x09: push(f.locals[3]); ++ip; break;
                case 0x11: push(f.locals[ins.operand]); ++ip; break;
                case 0x12: push(Slot::slot_ref(RefKind::Local, frame_idx, ins.operand)); ++ip; break;
                case 0x0a: f.locals[0] = pop(); ++ip; break;
                case 0x0b: f.locals[1] = pop(); ++ip; break;
                case 0x0c: f.locals[2] = pop(); ++ip; break;
                case 0x0d: f.locals[3] = pop(); ++ip; break;
                case 0x13: f.locals[ins.operand] = pop(); ++ip; break;
                case 0x14: push(Slot::arr({0u, LinkedBitArray::ArrayKind::Null})); ++ip; break;
                case 0x15: push(Slot::integer(0xffffffffu)); ++ip; break;
                case 0x16: push(Slot::integer(0u)); ++ip; break;
                case 0x17: push(Slot::integer(1u)); ++ip; break;
                case 0x18: push(Slot::integer(2u)); ++ip; break;
                case 0x19: push(Slot::integer(3u)); ++ip; break;
                case 0x1a: push(Slot::integer(4u)); ++ip; break;
                case 0x1b: push(Slot::integer(5u)); ++ip; break;
                case 0x1c: push(Slot::integer(6u)); ++ip; break;
                case 0x1d: push(Slot::integer(7u)); ++ip; break;
                case 0x1e: push(Slot::integer(8u)); ++ip; break;
                case 0x1f: case 0x20: push(Slot::integer(static_cast<uint32_t>(ins.imm))); ++ip; break;
                case 0x21: push(Slot::int64(ins.imm)); ++ip; break;
                case 0x25: push(st.back()); ++ip; break;
                case 0x26: st.pop_back(); ++ip; break;
                case 0x2a: {
                    Slot ret{};
                    if (!bound.returns_void) ret = pop();
                    leave_trace(false);
                    return ret;
                }
                case 0x2b: case 0x38: ip = ins.target; break;
                case 0x2c: case 0x39: {
                    const auto v = pop();
                    const bool truthy = (v.kind == ValKind::Array) ? (v.array.id != 0) : (v.bits != 0);
                    ip = !truthy ? ins.target : ip + 1u;
                    break;
                }
                case 0x2d: case 0x3a: {
                    const auto v = pop();
                    const bool truthy = (v.kind == ValKind::Array) ? (v.array.id != 0) : (v.bits != 0);
                    ip = truthy ? ins.target : ip + 1u;
                    break;
                }
                case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x33:
                case 0x34: case 0x35: case 0x36: case 0x37:
                case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f: case 0x40:
                case 0x41: case 0x42: case 0x43: case 0x44: {
                    const auto b = pop();
                    const auto a = pop();
                    const bool wide = a.is_i64 || b.is_i64;
                    const uint64_t ua = wide ? a.bits : static_cast<uint32_t>(a.bits);
                    const uint64_t ub = wide ? b.bits : static_cast<uint32_t>(b.bits);
                    const int64_t sa = wide ? to_i64(a.bits) : static_cast<int64_t>(to_i32(static_cast<uint32_t>(a.bits)));
                    const int64_t sb = wide ? to_i64(b.bits) : static_cast<int64_t>(to_i32(static_cast<uint32_t>(b.bits)));
                    const uint16_t base_op = ins.op >= 0x3b ? static_cast<uint16_t>(ins.op - 13u) : ins.op;
                    bool take = false;
                    switch (base_op) {
                    case 0x2e: take = (ua == ub); break;
                    case 0x2f: take = (sa >= sb); break;
                    case 0x30: take = (sa > sb); break;
                    case 0x31: take = (sa <= sb); break;
                    case 0x32: take = (sa < sb); break;
                    case 0x33: take = (ua != ub); break;
                    case 0x34: take = (ua >= ub); break;
                    case 0x35: take = (ua > ub); break;
                    case 0x36: take = (ua <= ub); break;
                    case 0x37: take = (ua < ub); break;
                    default: break;
                    }
                    ip = take ? ins.target : ip + 1u;
                    break;
                }
                case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5e:
                case 0x5f: case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: {
                    const auto b = pop();
                    const auto a = pop();
                    const bool wide = a.is_i64 || b.is_i64;
                    if (wide) {
                        const uint64_t ua = a.bits, ub = b.bits;
                        const int64_t sa = to_i64(ua), sb = to_i64(ub);
                        uint64_t r = 0;
                        switch (ins.op) {
                        case 0x58: r = ua + ub; break;
                        case 0x59: r = ua - ub; break;
                        case 0x5a: r = ua * ub; break;
                        case 0x5b: if (!sb) fail(self, ins.il, 6, "System.DivideByZeroException"); r = static_cast<uint64_t>(sa / sb); break;
                        case 0x5c: if (!ub) fail(self, ins.il, 6, "System.DivideByZeroException"); r = ua / ub; break;
                        case 0x5e: if (!ub) fail(self, ins.il, 6, "System.DivideByZeroException"); r = ua % ub; break;
                        case 0x5f: r = ua & ub; break;
                        case 0x60: r = ua | ub; break;
                        case 0x61: r = ua ^ ub; break;
                        case 0x62: r = ua << (ub & 63u); break;
                        case 0x63: r = static_cast<uint64_t>(sa >> (ub & 63u)); break;
                        case 0x64: r = ua >> (ub & 63u); break;
                        default: break;
                        }
                        push(Slot::int64(r));
                    } else {
                        const uint32_t ua = static_cast<uint32_t>(a.bits);
                        const uint32_t ub = static_cast<uint32_t>(b.bits);
                        const int32_t sa = to_i32(ua), sb = to_i32(ub);
                        uint32_t r = 0;
                        switch (ins.op) {
                        case 0x58: r = ua + ub; break;
                        case 0x59: r = ua - ub; break;
                        case 0x5a: r = ua * ub; break;
                        case 0x5b:
                            if (!sb) fail(self, ins.il, 6, "System.DivideByZeroException");
                            if (sa == INT32_MIN && sb == -1) fail(self, ins.il, 6, "System.OverflowException");
                            r = static_cast<uint32_t>(sa / sb);
                            break;
                        case 0x5c: if (!ub) fail(self, ins.il, 6, "System.DivideByZeroException"); r = ua / ub; break;
                        case 0x5e: if (!ub) fail(self, ins.il, 6, "System.DivideByZeroException"); r = ua % ub; break;
                        case 0x5f: r = ua & ub; break;
                        case 0x60: r = ua | ub; break;
                        case 0x61: r = ua ^ ub; break;
                        case 0x62: r = ua << (ub & 31u); break;
                        case 0x63: r = static_cast<uint32_t>(sa >> (ub & 31u)); break;
                        case 0x64: r = ua >> (ub & 31u); break;
                        default: break;
                        }
                        push(Slot::integer(r));
                    }
                    ++ip;
                    break;
                }
                case 0xd8: { // mul.ovf (i32)
                    const int64_t b = to_i32(static_cast<uint32_t>(pop().bits));
                    const int64_t a = to_i32(static_cast<uint32_t>(pop().bits));
                    const int64_t p = a * b;
                    if (p < INT32_MIN || p > INT32_MAX) fail(self, ins.il, 6, "System.OverflowException");
                    push(Slot::integer(static_cast<uint32_t>(static_cast<int32_t>(p))));
                    ++ip;
                    break;
                }
                case 0x65: { // neg
                    const auto a = pop();
                    if (a.is_i64) push(Slot::int64(0u - a.bits));
                    else push(Slot::integer(0u - static_cast<uint32_t>(a.bits)));
                    ++ip;
                    break;
                }
                case 0x66: { // not
                    const auto a = pop();
                    if (a.is_i64) push(Slot::int64(~a.bits));
                    else push(Slot::integer(~static_cast<uint32_t>(a.bits)));
                    ++ip;
                    break;
                }
                case 0x69: case 0x6d: push(Slot::integer(static_cast<uint32_t>(pop().bits))); ++ip; break;
                case 0xd2: push(Slot::integer(static_cast<uint32_t>(pop().bits) & 0xffu)); ++ip; break;
                case 0x6a: case 0xd3: { // conv.i8 / conv.i (sign-extend i32 -> i64)
                    const auto a = pop();
                    const int64_t v = a.is_i64 ? to_i64(a.bits) : static_cast<int64_t>(to_i32(static_cast<uint32_t>(a.bits)));
                    push(Slot::int64(static_cast<uint64_t>(v)));
                    ++ip;
                    break;
                }
                case 0x6e: case 0xe0: { // conv.u8 / conv.u (zero-extend u32 -> u64)
                    const auto a = pop();
                    push(Slot::int64(a.is_i64 ? a.bits : static_cast<uint64_t>(static_cast<uint32_t>(a.bits))));
                    ++ip;
                    break;
                }
                case 0x84: { // conv.ovf.i4.un
                    const auto a = pop();
                    const uint64_t uv = a.is_i64 ? a.bits : static_cast<uint64_t>(static_cast<uint32_t>(a.bits));
                    if (uv > static_cast<uint64_t>(INT32_MAX)) fail(self, ins.il, 6, "System.OverflowException");
                    push(Slot::integer(static_cast<uint32_t>(uv)));
                    ++ip;
                    break;
                }
                case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: {
                    const auto b = pop();
                    const auto a = pop();
                    const bool wide = a.is_i64 || b.is_i64;
                    const uint64_t ua = wide ? a.bits : static_cast<uint32_t>(a.bits);
                    const uint64_t ub = wide ? b.bits : static_cast<uint32_t>(b.bits);
                    const int64_t sa = wide ? to_i64(a.bits) : static_cast<int64_t>(to_i32(static_cast<uint32_t>(a.bits)));
                    const int64_t sb = wide ? to_i64(b.bits) : static_cast<int64_t>(to_i32(static_cast<uint32_t>(b.bits)));
                    bool r = false;
                    if (ins.op == 0xfe01) r = (ua == ub);
                    else if (ins.op == 0xfe02) r = (sa > sb);
                    else if (ins.op == 0xfe03) r = (ua > ub);
                    else if (ins.op == 0xfe04) r = (sa < sb);
                    else r = (ua < ub);
                    push(Slot::integer(r ? 1u : 0u));
                    ++ip;
                    break;
                }
                case 0x72: // ldstr
                    push(Slot::str(strings.create(ins.literal)));
                    ++ip;
                    break;
                case 0x75: { // isinst
                    const auto obj = pop();
                    bool match = false;
                    if (obj.kind == ValKind::Array && obj.array.id) {
                        if (ins.tag == 8 && obj.array.kind == LinkedBitArray::ArrayKind::Int) match = true;
                        else if (ins.tag == 5 && obj.array.kind == LinkedBitArray::ArrayKind::Byte) match = true;
                        else if (ins.tag == 2 && obj.array.kind == LinkedBitArray::ArrayKind::Bool) match = true;
                    }
                    push(match ? obj : Slot::arr({0u, LinkedBitArray::ArrayKind::Null}));
                    ++ip;
                    break;
                }
                case 0x8c: // box
                    push(Slot::box_i32(to_i32(static_cast<uint32_t>(pop().bits))));
                    ++ip;
                    break;
                case 0x8d: { // newarr
                    const int32_t n = to_i32(static_cast<uint32_t>(pop().bits));
                    const uint8_t etag = resolve_tag(f, ins.tag);
                    if (etag != 5) fail(self, ins.il, 3, "unexpected newarr element in BitArray");
                    push(Slot::arr({host.new_byte_array(n), LinkedBitArray::ArrayKind::Byte}));
                    ++ip;
                    break;
                }
                case 0x8e: // ldlen
                    push(Slot::integer(host.array_length(pop().array)));
                    ++ip;
                    break;
                case 0x8f: { // ldelema
                    const uint32_t idx = static_cast<uint32_t>(pop().bits);
                    const auto arr = pop().array;
                    const uint32_t len = host.array_length(arr);
                    if (idx >= len) fail(self, ins.il, 6, "System.IndexOutOfRangeException");
                    const uint32_t stride = arr.kind == LinkedBitArray::ArrayKind::Int ? 4u : 1u;
                    push(Slot::array_ref(arr, idx * stride));
                    ++ip;
                    break;
                }
                case 0x91: { // ldelem.u1
                    const uint32_t idx = static_cast<uint32_t>(pop().bits);
                    const auto arr = pop().array;
                    if (idx >= host.array_length(arr)) fail(self, ins.il, 6, "System.IndexOutOfRangeException");
                    push(Slot::integer(host.read_byte(arr, idx)));
                    ++ip;
                    break;
                }
                case 0x94: { // ldelem.i4
                    const uint32_t idx = static_cast<uint32_t>(pop().bits);
                    const auto arr = pop().array;
                    if (idx >= host.array_length(arr)) fail(self, ins.il, 6, "System.IndexOutOfRangeException");
                    uint32_t w = 0;
                    for (uint32_t b = 0; b < 4u; ++b) w |= static_cast<uint32_t>(host.read_byte(arr, idx * 4u + b)) << (b * 8u);
                    push(Slot::integer(w));
                    ++ip;
                    break;
                }
                case 0x9c: { // stelem.i1
                    const uint8_t v = static_cast<uint8_t>(pop().bits & 0xffu);
                    const uint32_t idx = static_cast<uint32_t>(pop().bits);
                    const auto arr = pop().array;
                    if (idx >= host.array_length(arr)) fail(self, ins.il, 6, "System.IndexOutOfRangeException");
                    host.write_byte(arr, idx, v);
                    ++ip;
                    break;
                }
                case 0x9e: { // stelem.i4
                    const uint32_t v = static_cast<uint32_t>(pop().bits);
                    const uint32_t idx = static_cast<uint32_t>(pop().bits);
                    const auto arr = pop().array;
                    if (idx >= host.array_length(arr)) fail(self, ins.il, 6, "System.IndexOutOfRangeException");
                    for (uint32_t b = 0; b < 4u; ++b) host.write_byte(arr, idx * 4u + b, static_cast<uint8_t>((v >> (b * 8u)) & 0xffu));
                    ++ip;
                    break;
                }
                case 0x47: { // ldind.u1
                    const auto ref = pop();
                    if (ref.ref_kind != RefKind::ArrayByte) fail(self, ins.il, 3, "invalid ldind.u1");
                    push(Slot::integer(host.read_byte(ref.array, ref.offset)));
                    ++ip;
                    break;
                }
                case 0x4a: { // ldind.i4
                    const auto ref = pop();
                    if (ref.ref_kind != RefKind::ArrayByte) fail(self, ins.il, 3, "invalid ldind.i4");
                    uint32_t w = 0;
                    for (uint32_t b = 0; b < 4u; ++b) w |= static_cast<uint32_t>(host.read_byte(ref.array, ref.offset + b)) << (b * 8u);
                    push(Slot::integer(w));
                    ++ip;
                    break;
                }
                case 0x52: { // stind.i1
                    const uint8_t v = static_cast<uint8_t>(pop().bits & 0xffu);
                    const auto ref = pop();
                    if (ref.ref_kind != RefKind::ArrayByte) fail(self, ins.il, 3, "invalid stind.i1");
                    host.write_byte(ref.array, ref.offset, v);
                    ++ip;
                    break;
                }
                case 0x54: { // stind.i4
                    const uint32_t v = static_cast<uint32_t>(pop().bits);
                    const auto ref = pop();
                    if (ref.ref_kind != RefKind::ArrayByte) fail(self, ins.il, 3, "invalid stind.i4");
                    for (uint32_t b = 0; b < 4u; ++b) host.write_byte(ref.array, ref.offset + b, static_cast<uint8_t>((v >> (b * 8u)) & 0xffu));
                    ++ip;
                    break;
                }
                case 0x50: { // ldind.ref
                    const auto ref = pop();
                    if (ref.ref_kind != RefKind::FieldArray) fail(self, ins.il, 3, "invalid ldind.ref");
                    const uint32_t aid = host.get_array(static_cast<uint32_t>(ref.bits));
                    push(Slot::arr({aid, aid ? LinkedBitArray::ArrayKind::Byte : LinkedBitArray::ArrayKind::Null}));
                    ++ip;
                    break;
                }
                case 0x51: { // stind.ref
                    const auto val = pop();
                    const auto ref = pop();
                    if (ref.ref_kind != RefKind::FieldArray) fail(self, ins.il, 3, "invalid stind.ref");
                    host.set_array(static_cast<uint32_t>(ref.bits), val.array.id);
                    ++ip;
                    break;
                }
                case 0x7b: { // ldfld
                    const auto obj = pop();
                    switch (ins.field) {
                    case FieldId::BitArray_array: {
                        const uint32_t aid = host.get_array(static_cast<uint32_t>(obj.bits));
                        push(Slot::arr({aid, aid ? LinkedBitArray::ArrayKind::Byte : LinkedBitArray::ArrayKind::Null}));
                        break;
                    }
                    case FieldId::BitArray_bitLength:
                        push(Slot::integer(static_cast<uint32_t>(host.get_length(static_cast<uint32_t>(obj.bits)))));
                        break;
                    case FieldId::BitArray_version:
                        push(Slot::integer(static_cast<uint32_t>(host.get_version(static_cast<uint32_t>(obj.bits)))));
                        break;
                    case FieldId::Span_reference: {
                        const Slot& sp = obj.kind == ValKind::ByRef ? deref_slot(obj, self, ins.il) : obj;
                        push(Slot::array_ref(sp.array, sp.offset));
                        break;
                    }
                    case FieldId::Span_length: {
                        const Slot& sp = obj.kind == ValKind::ByRef ? deref_slot(obj, self, ins.il) : obj;
                        push(Slot::integer(static_cast<uint32_t>(sp.length)));
                        break;
                    }
                    case FieldId::Tuple2_Item1: {
                        const Slot& tp = obj.kind == ValKind::ByRef ? deref_slot(obj, self, ins.il) : obj;
                        push(Slot::integer(tp.item1));
                        break;
                    }
                    case FieldId::Tuple2_Item2: {
                        const Slot& tp = obj.kind == ValKind::ByRef ? deref_slot(obj, self, ins.il) : obj;
                        push(Slot::integer(static_cast<uint32_t>(tp.length)));
                        break;
                    }
                    default: fail(self, ins.il, 3, "invalid ldfld");
                    }
                    ++ip;
                    break;
                }
                case 0x7c: { // ldflda
                    const auto obj = pop();
                    if (ins.field != FieldId::BitArray_array) fail(self, ins.il, 3, "invalid ldflda");
                    push(Slot::field_array_ref(static_cast<uint32_t>(obj.bits)));
                    ++ip;
                    break;
                }
                case 0x7d: { // stfld
                    const auto val = pop();
                    const auto obj = pop();
                    switch (ins.field) {
                    case FieldId::BitArray_array:
                        host.set_array(static_cast<uint32_t>(obj.bits), val.array.id);
                        break;
                    case FieldId::BitArray_bitLength:
                        host.set_length(static_cast<uint32_t>(obj.bits), to_i32(static_cast<uint32_t>(val.bits)));
                        break;
                    case FieldId::BitArray_version:
                        host.set_version(static_cast<uint32_t>(obj.bits), to_i32(static_cast<uint32_t>(val.bits)));
                        break;
                    case FieldId::Span_reference: {
                        Slot& sp = deref_slot(obj, self, ins.il);
                        sp.kind = ValKind::Span;
                        sp.array = val.array;
                        sp.offset = val.offset;
                        break;
                    }
                    case FieldId::Span_length: {
                        Slot& sp = deref_slot(obj, self, ins.il);
                        sp.kind = ValKind::Span;
                        sp.length = to_i32(static_cast<uint32_t>(val.bits));
                        break;
                    }
                    case FieldId::Tuple2_Item1: {
                        Slot& tp = deref_slot(obj, self, ins.il);
                        tp.kind = ValKind::Tuple2;
                        tp.item1 = static_cast<uint32_t>(val.bits);
                        break;
                    }
                    case FieldId::Tuple2_Item2: {
                        Slot& tp = deref_slot(obj, self, ins.il);
                        tp.kind = ValKind::Tuple2;
                        tp.length = to_i32(static_cast<uint32_t>(val.bits));
                        break;
                    }
                    default: fail(self, ins.il, 3, "invalid stfld");
                    }
                    ++ip;
                    break;
                }
                case 0x7e: { // ldsfld
                    if (ins.field == FieldId::BitConverter_IsLittleEndian) {
                        push(Slot::integer(1u));
                    } else if (ins.field == FieldId::EmptyArray_Value) {
                        push(Slot::arr({host.empty_byte_array(), LinkedBitArray::ArrayKind::Byte}));
                    } else {
                        fail(self, ins.il, 3, "invalid ldsfld");
                    }
                    ++ip;
                    break;
                }
                case 0xd0: // ldtoken
                    push(Slot::type_tag(resolve_tag(f, ins.tag)));
                    ++ip;
                    break;
                case 0xfe1c: { // sizeof
                    const uint32_t sz = elem_size_of(resolve_tag(f, ins.tag));
                    if (!sz) fail(self, ins.il, 3, "unsupported sizeof type");
                    push(Slot::integer(sz));
                    ++ip;
                    break;
                }
                case 0xfe15: { // initobj
                    const auto ref = pop();
                    Slot& target = deref_slot(ref, self, ins.il);
                    target = Slot{};
                    target.kind = ValKind::Span;
                    ++ip;
                    break;
                }
                case 0x7a: { // throw
                    const auto ex_slot = pop();
                    if (ex_slot.kind != ValKind::PendingEx || !ex_slot.ex.type)
                        fail(self, ins.il, 3, "invalid throw operand");
                    if (trace) {
                        trace(self, make_edge(ins.il, 0x7a, 0u, 0u), self, "throw");
                    }
                    LinkedBitArray::Failure failure{};
                    failure.status = 6;
                    failure.token = self.token;
                    failure.il_offset = ins.il;
                    failure.reason = ex_slot.ex.type;
                    failure.image = &prog.core->image;
                    failure.parameter = ex_slot.ex.param;
                    failure.message = ex_slot.ex.message;
                    failure.actual = ex_slot.ex.actual;
                    failure.has_actual = ex_slot.ex.has_actual;
                    throw failure;
                }
                case 0x28: case 0x6f: case 0x73: {
                    std::vector<Slot> call_args(ins.pop_count);
                    for (size_t k = ins.pop_count; k > 0; --k) call_args[k - 1u] = pop();
                    if (ins.service != ServiceId::None) {
                        const auto res = run_service(self, ins, frame_idx, call_args);
                        if (ins.push_count) push(res);
                    } else if (ins.is_binary_op_dispatch) {
                        BodyId target = BodyId::Count;
                        if (f.method_arg0 == tag_and_op) target = BodyId::AndOpInvoke;
                        else if (f.method_arg0 == tag_or_op) target = BodyId::OrOpInvoke;
                        else if (f.method_arg0 == tag_xor_op) target = BodyId::XorOpInvoke;
                        else if (f.method_arg0 == tag_not_op) target = BodyId::NotOpInvoke;
                        else fail(self, ins.il, 3, "invalid IBinaryOp type argument");
                        const auto res = run_body(target, std::move(call_args), 0, 0, 0, &self, &ins);
                        frames[frame_idx].stack.push_back(res);
                    } else {
                        const uint8_t cta0 = resolve_tag(f, ins.type_arg0);
                        const uint8_t cma0 = resolve_tag(f, ins.method_arg0);
                        const uint8_t cma1 = resolve_tag(f, ins.method_arg1);
                        if (ins.op == 0x73) {
                            if (ins.callee == BodyId::CtorBitArray) {
                                const uint32_t new_id = host.alloc_bit_array();
                                call_args.insert(call_args.begin(), Slot::bit_array(new_id));
                                (void)run_body(ins.callee, std::move(call_args), cta0, cma0, cma1, &self, &ins);
                                frames[frame_idx].stack.push_back(Slot::bit_array(new_id));
                            } else if (ins.is_span_ctor || ins.is_ro_span_ctor || ins.is_tuple_ctor) {
                                frames[frame_idx].temp = Slot{};
                                frames[frame_idx].temp.kind = ins.is_tuple_ctor ? ValKind::Tuple2 : ValKind::Span;
                                frames[frame_idx].temp.elem_size = static_cast<uint8_t>(elem_size_of(cta0));
                                call_args.insert(call_args.begin(), Slot::slot_ref(RefKind::Temp, frame_idx, 0u));
                                (void)run_body(ins.callee, std::move(call_args), cta0, cma0, cma1, &self, &ins);
                                frames[frame_idx].stack.push_back(frames[frame_idx].temp);
                            } else {
                                fail(self, ins.il, 3, "unsupported newobj in BitArray");
                            }
                        } else {
                            // callvirt null check for reference instance receivers
                            if (ins.op == 0x6f && prog.bodies[static_cast<size_t>(ins.callee)].instance &&
                                !call_args.empty() && call_args[0].kind == ValKind::BitArray && !call_args[0].bits) {
                                fail(self, ins.il, 6, "System.NullReferenceException");
                            }
                            const auto res = run_body(ins.callee, std::move(call_args), cta0, cma0, cma1, &self, &ins);
                            if (ins.push_count) frames[frame_idx].stack.push_back(res);
                        }
                    }
                    ++ip;
                    break;
                }
                default:
                    fail(self, ins.il, 3, "unsupported BitArray runtime opcode");
                }
            }
        } catch (...) {
            leave_trace(true);
            throw;
        }
    }
};

}  // namespace bit_array_il

std::shared_ptr<const LinkedBitArray::Program> LinkedBitArray::compile(const Module& core, uint32_t bit_array_type) {
    return std::make_shared<const Program>(core, bit_array_type);
}

LinkedBitArray::LinkedBitArray(std::shared_ptr<const Program> program, uint32_t declaration)
    : program_(std::move(program)) {
    const auto it = program_->token_to_body.find(declaration);
    bit_array_il::check_ba(it != program_->token_to_body.end() &&
                          static_cast<size_t>(it->second) < bit_array_il::public_count,
                          "invalid BitArray public entrypoint");
    root_ = static_cast<uint8_t>(it->second);
}

const Method& LinkedBitArray::target() const { return *program_->bodies[root_].method; }
const Image& LinkedBitArray::image() const { return program_->core->image; }
size_t LinkedBitArray::bytes() const { return program_->bodies[root_].method->il_size; }
size_t LinkedBitArray::program_bytes() const { return program_->total_bytes; }
bool LinkedBitArray::constructs() const { return program_->bodies[root_].constructs; }
bool LinkedBitArray::returns_object() const { return program_->bodies[root_].returns_object; }
bool LinkedBitArray::returns_void() const { return program_->bodies[root_].returns_void; }

LinkedBitArray::Outcome LinkedBitArray::execute(uint32_t receiver, const CallArg* args, size_t arg_count,
                                                StringPool& strings, uint64_t& budget, uint32_t depth,
                                                const Host& host, const LinkedManifest::Trace& trace) const {
    using namespace bit_array_il;
    std::vector<Slot> call_args;
    call_args.reserve(1u + arg_count);
    call_args.push_back(Slot::bit_array(receiver));
    for (size_t i = 0; i < arg_count; ++i) {
        if (args[i].is_bit_array) call_args.push_back(Slot::bit_array(args[i].id));
        else if (args[i].array_kind != ArrayKind::Null) call_args.push_back(Slot::arr({args[i].id, args[i].array_kind}));
        else call_args.push_back(Slot::integer(args[i].id));
    }
    Executor exec{*program_, strings, budget, depth, host, trace, {}};
    exec.frames.reserve(32);
    const auto res = exec.run_body(static_cast<BodyId>(root_), std::move(call_args), 0, 0, 0, nullptr, nullptr);
    return {static_cast<uint32_t>(res.bits), program_->bodies[root_].returns_object};
}

}  // namespace novaclr::vm::typed
