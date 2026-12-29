// Included by managed_calls.cpp in novaclr::vm.
// Executes deterministic seeded System.Random(int) strictly via verified
// .NET 10.0.14 System.Private.CoreLib IL (Random -> CompatSeedImpl -> CompatPrng,
// Math.Abs, BitOperations, ThrowHelper, ArgumentOutOfRangeException, SR).
#include "vm/numeric/float_ops.h"
#include "vm/typed/linked_random.h"
#include "vm/typed/linked_resource.h"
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
namespace random_detail {

using E = metadata::ElementType;
constexpr uint32_t mask = 0xffffffu;
constexpr uint32_t max_stack = 16;
constexpr uint32_t max_locals = 16;

void require(bool ok, const char* reason) {
    if (!ok) throw metadata::ParseError{5, 0, reason};
}

enum BodyId : uint32_t {
    RandomCtorInt,
    RandomNext0,
    RandomNext1,
    RandomNext2,
    RandomNextInt64_0,
    RandomNextInt64_1,
    RandomNextInt64_2,
    RandomNextSingle,
    RandomNextDouble,
    RandomNextBytesArr,
    RandomNextBytesSpan,
    RandomThrowMinMax,
    ObjectCtor,
    ImplBaseCtor,
    SeedCtor,
    SeedNext0,
    SeedNext1,
    SeedNext2,
    SeedNextInt64_0,
    SeedNextInt64_1,
    SeedNextInt64_2,
    SeedNextUInt64,
    SeedNextSingle,
    SeedNextDouble,
    SeedNextBytesArr,
    SeedNextBytesSpan,
    PrngEnsure,
    PrngInit,
    PrngSample,
    PrngNextBytes,
    PrngInternalSample,
    PrngLargeRange,
    MathAbsInt,
    BitLog2Ceiling,
    BitLog2U64,
    BitLog2U32,
    BitLog2Fallback,
    BitLog2DeBruijn,
    BitPopCountU64,
    BitPopCountFallback,
    ThrowIfNegativeI32,
    ThrowIfNegativeI64,
    ThrowNegativeI32,
    ThrowNegativeI64,
    Int32IsNegative,
    Int64IsNegative,
    ThrowArgNull,
    GetArgName,
    SrMinMax,
    SrMustBeNonNeg,
    SrUsingKeys,
    SrFormat,
    BodyCount
};

enum ServiceId : uint8_t {
    NoService = 0,
    ObjGetType,
    TypeFromHandle,
    TypeEqual,
    ConvertDoubleToI32,
    ConvertDoubleToI64,
    IsaFalse,
    SpanFromArray,
    SpanGetLength,
    SpanGetItem,
    RoSpanCtor,
    RoSpanGetItem,
    SrGetResource,
    StrFormat2,
    ArgOutOfRangeCtor2,
    ArgOutOfRangeCtor3,
    ArgNullCtor1,
    ThrowOverflow,
};

enum FieldId : uint8_t {
    NoField = 0,
    RandomImpl,
    SeedPrng,
    PrngSeedArray,
    PrngInext,
    PrngInextp,
    SrUsingKeysField,
    Log2DeBruijnField,
};

struct Edge {
    uint32_t body = BodyCount;
    ServiceId service = NoService;
    FieldId field = NoField;
    const Method* method = nullptr;
};

struct Body {
    Function fn;
    uint8_t type_arg = 0;  // For ThrowIfNegative<T>/ThrowNegative<T>: 8 (I4) or 10 (I8)
    std::vector<Edge> edges;
};

    enum class Tag : uint8_t {
        Empty, I32, I64, F32, F64, RandomRef, ImplRef, PrngAddr,
        IntArray, IntElemAddr, ByteArr, ByteSpan, ByteSpanAddr, ByteElemAddr,
        RoSpan, RoSpanAddr, RoElemAddr, RvaAddr, Str, BoxI32, BoxI64, TypeTok, TypeObj, Exc
    };
    struct Val {
        Tag tag;
        uint64_t bits;
        uint32_t aux;
    };

}  // namespace random_detail

struct LinkedRandom::Graph {
    const Module* core = nullptr;
    uint32_t random_type = 0;
    uint32_t impl_base_type = 0;
    uint32_t seed_impl_type = 0;
    uint32_t prng_type = 0;
    uint32_t int32_type = 0;
    std::array<random_detail::Body, random_detail::BodyCount> bodies{};
    std::map<uint32_t, uint32_t> entry_map;  // MethodDef token -> BodyId (RandomCtorInt..RandomNextBytesSpan)
    std::map<uint32_t, std::u16string> user_strings;
    std::vector<uint8_t> log2_debruijn;
    size_t total_bytes = 0;
};

namespace random_detail {

const Method& checked_def(const Module& core, uint32_t token) {
    const auto row = token & mask;
    require((token >> 24) == 6 && row && row <= core.image.methods.size(), "expected Random MethodDef");
    const auto& method = core.image.methods[row - 1];
    const auto& t = core.tables;
    const auto blob = t.blob(t.get(6, row, 4));
    require(method.token == token && t.get(6, row, 0) == method.rva &&
            t.get(6, row, 1) == method.impl_flags && t.get(6, row, 2) == method.flags &&
            t.string(t.get(6, row, 3)) == method.name && blob.offset == method.signature_offset &&
            blob.size == method.signature_size, "Random MethodDef metadata mismatch");
    return method;
}

uint32_t find_type(const Module& core, std::string_view ns, std::string_view name, uint32_t enclosing = 0) {
    const auto& t = core.tables;
    uint32_t found = 0;
    for (uint32_t row = 1; row <= t.count(2); ++row) {
        const auto token = 0x02000000u | row;
        const auto it = core.classes.find(token);
        if (it == core.classes.end() || it->second.enclosing != enclosing) continue;
        if (t.string(t.get(2, row, 1)) != name || t.string(t.get(2, row, 2)) != ns) continue;
        require(!found, "ambiguous Random CoreLib type");
        found = token;
    }
    require(found != 0, "missing Random CoreLib type");
    return found;
}

uint32_t find_field(const Module& core, uint32_t owner, std::string_view name) {
    const auto& t = core.tables;
    const auto row = owner & mask;
    const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
    uint32_t found = 0;
    for (auto i = t.get(2, row, 4); i < end; ++i) {
        if (t.string(t.get(4, i, 1)) != name) continue;
        require(!found, "ambiguous Random field");
        found = 0x04000000u | i;
    }
    require(found != 0, "missing Random field");
    return found;
}

bool match_sig(const Module& core, const Method& m, std::initializer_list<uint8_t> sig) {
    return m.signature_size == sig.size() &&
           std::equal(sig.begin(), sig.end(), core.image.bytes.data() + m.signature_offset);
}

const Method& find_method_exact(const Module& core, uint32_t owner, std::string_view name,
                                std::initializer_list<uint8_t> sig) {
    const auto& t = core.tables;
    const auto row = owner & mask;
    const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
    const Method* found = nullptr;
    for (auto i = t.get(2, row, 5); i < end; ++i) {
        const auto& m = checked_def(core, 0x06000000u | i);
        if (m.name != name || !match_sig(core, m, sig)) continue;
        require(!found, "ambiguous Random method");
        found = &m;
    }
    require(found != nullptr, "missing Random method");
    return *found;
}

const Method& find_method_by_tree(const Module& core, uint32_t owner, std::string_view name,
                                  const std::function<bool(const Method&, const metadata::MethodSignatureTree&)>& pred) {
    const auto& t = core.tables;
    metadata::MethodSignatureReader reader(core.pe, t);
    const auto row = owner & mask;
    const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
    const Method* found = nullptr;
    for (auto i = t.get(2, row, 5); i < end; ++i) {
        const auto& m = checked_def(core, 0x06000000u | i);
        if (m.name != name) continue;
        const auto sig = reader.read(m.token);
        if (!pred(m, sig)) continue;
        require(!found, "ambiguous Random typed method");
        found = &m;
    }
    require(found != nullptr, "missing Random typed method");
    return *found;
}

void verify_self_call_intrinsic(const Module& core, const Method& method) {
    Function fn;
    fn.origin = &core.image;
    fn.owner = core.owners.at(method.token);
    fn.method = &method;
    decode(core, fn);
    require(fn.code.size() == 2 && fn.code[0].op == 0x28 && fn.code[0].operand == method.token &&
            !fn.code[0].constraint && !fn.code[0].tail && fn.code[1].op == 0x2a,
            "unexpected Random hardware intrinsic body");
}

void verify_convert_to_integer_native(const Module& core, const Method& method) {
    Function fn;
    fn.origin = &core.image;
    fn.owner = core.owners.at(method.token);
    fn.method = &method;
    decode(core, fn);
    // Double.ConvertToIntegerNative<T> is a recursive CoreLib intrinsic guarded by typeof(T).IsPrimitive.
    bool has_self = false;
    for (const auto& ins : fn.code) {
        if (ins.op == 0x28 && (ins.operand >> 24) == 43) {
            const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand, {0, 1});
            if (spec.method_token == method.token) has_self = true;
        }
    }
    require(has_self && method.il_size <= 128 && !method.has_sections, "invalid ConvertToIntegerNative intrinsic");
}

void extract_rva_table(const Module& core, uint32_t field_token, std::vector<uint8_t>& out, uint32_t size) {
    const auto& t = core.tables;
    const auto row = field_token & mask;
    require((field_token >> 24) == 4 && row && row <= t.count(4) && (t.get(4, row, 0) & 0x110u) == 0x110u,
            "invalid Log2DeBruijn RVA field");
    const auto sig = t.blob(t.get(4, row, 2));
    bool layout_ok = false;
    for (uint32_t n = 1; n <= t.count(15); ++n) {
        if (t.get(15, n, 1) != size) continue;
        const auto coded = t.get(15, n, 2) << 2;
        if (coded < 0x80 || coded >= 0x4000) continue;
        const uint8_t expected[4] = {6, 0x11, static_cast<uint8_t>(0x80u | (coded >> 8)),
                                     static_cast<uint8_t>(coded & 0xffu)};
        if (sig.size == 4 && std::equal(expected, expected + 4, core.image.bytes.data() + sig.offset)) {
            require(!layout_ok && (t.get(2, coded >> 2, 0) & 0x18u) == 0x10u, "invalid Log2DeBruijn layout");
            layout_ok = true;
        }
    }
    require(layout_ok && out.empty(), "missing Log2DeBruijn layout");
    for (uint32_t i = 1; i <= t.count(29); ++i) {
        if (t.get(29, i, 1) != row) continue;
        const auto span = core.pe.map_payload_rva(t.get(29, i, 0), t.offset(29, i, 0),
                                                  "invalid Log2DeBruijn field RVA");
        require(out.empty() && span.size >= size, "truncated Log2DeBruijn RVA data");
        const auto from = core.image.bytes.begin() + span.offset;
        out.assign(from, from + size);
    }
    require(out.size() == size, "missing Log2DeBruijn RVA data");
}

void decode_body(const Module& core, Body& dst, const Method& method, uint8_t type_arg = 0) {
    const auto& t = core.tables;
    const auto header = core.pe.method_body(method.rva, t.offset(6, method.token & mask, 0),
                                            {t.count(1), t.count(2), t.count(27)});
    require(!method.has_sections && !header.has_sections && method.rva && method.il_size &&
            method.il_size <= 2048 && header.il.offset == method.il_offset && header.il.size == method.il_size &&
            header.local_signature == method.local_signature && header.max_stack == method.max_stack &&
            method.max_stack <= max_stack && method.local_count <= max_locals && !(method.impl_flags & ~0x0348u),
            "unsupported Random CoreLib frame");
    dst.fn.origin = &core.image;
    dst.fn.owner = core.owners.at(method.token);
    dst.fn.method = &method;
    dst.type_arg = type_arg;
    decode(core, dst.fn);
}

std::u16string format_sr_two(const std::u16string& fmt, const std::u16string& a0, const std::u16string& a1) {
    std::u16string out;
    out.reserve(fmt.size() + a0.size() + a1.size());
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] == u'{' && i + 2 < fmt.size() && fmt[i + 2] == u'}') {
            if (fmt[i + 1] == u'0') { out += a0; i += 2; continue; }
            if (fmt[i + 1] == u'1') { out += a1; i += 2; continue; }
        }
        out.push_back(fmt[i]);
    }
    return out;
}

std::u16string decimal_text(int64_t v) {
    const std::string s = std::to_string(v);
    return std::u16string(s.begin(), s.end());
}

}  // namespace random_detail

std::shared_ptr<const LinkedRandom::Graph> LinkedRandom::bind_graph(const Module& core) {
    using namespace random_detail;
    require(linked_core_module(core), "Random requires authenticated CoreLib");
    auto g = std::make_shared<Graph>();
    g->core = &core;

    const auto object_type = find_type(core, "System", "Object");
    const auto value_type = find_type(core, "System", "ValueType");
    const auto type_type = find_type(core, "System", "Type");
    const auto string_type = find_type(core, "System", "String");
    const auto int32_type = find_type(core, "System", "Int32");
    const auto int64_type = find_type(core, "System", "Int64");
    const auto double_type = find_type(core, "System", "Double");
    const auto math_type = find_type(core, "System", "Math");
    const auto span_type = find_type(core, "System", "Span`1");
    const auto ro_span_type = find_type(core, "System", "ReadOnlySpan`1");
    const auto bitops_type = find_type(core, "System.Numerics", "BitOperations");
    const auto number_base_type = find_type(core, "System.Numerics", "INumberBase`1");
    const auto aoor_type = find_type(core, "System", "ArgumentOutOfRangeException");
    const auto argnull_type = find_type(core, "System", "ArgumentNullException");
    const auto throw_helper_type = find_type(core, "System", "ThrowHelper");
    const auto sr_type = find_type(core, "System", "SR");

    g->int32_type = int32_type;
    g->random_type = find_type(core, "System", "Random");
    g->impl_base_type = find_type(core, "", "ImplBase", g->random_type);
    g->seed_impl_type = find_type(core, "", "CompatSeedImpl", g->random_type);
    g->prng_type = find_type(core, "", "CompatPrng", g->random_type);

    require(core.classes.at(g->random_type).base == object_type &&
            core.classes.at(g->impl_base_type).base == object_type &&
            core.classes.at(g->seed_impl_type).base == g->impl_base_type &&
            core.classes.at(g->seed_impl_type).sealed &&
            core.classes.at(g->prng_type).base == value_type &&
            core.classes.at(g->prng_type).sealed,
            "invalid System.Random class hierarchy");

    const auto f_random_impl = find_field(core, g->random_type, "_impl");
    const auto f_seed_prng = find_field(core, g->seed_impl_type, "_prng");
    const auto f_prng_array = find_field(core, g->prng_type, "_seedArray");
    const auto f_prng_inext = find_field(core, g->prng_type, "_inext");
    const auto f_prng_inextp = find_field(core, g->prng_type, "_inextp");
    const auto f_sr_using_keys = find_field(core, sr_type, "s_usingResourceKeys");

    const auto is_byte_span = [&](const metadata::TypeNode& node) {
        return node.kind == E::GenericInst && node.children.size() == 2 &&
               node.children[0].kind == E::ValueType && node.children[0].type_token == span_type &&
               node.children[1].kind == E::U1;
    };
    const auto next_bytes_span_pred = [&](const Method&, const metadata::MethodSignatureTree& sig) {
        return !sig.generic_arity && sig.signature.calling_convention == 0x20 &&
               sig.signature.children.size() == 2 && sig.signature.children[0].kind == E::Void &&
               is_byte_span(sig.signature.children[1]);
    };

    const auto& m_rand_ctor = find_method_exact(core, g->random_type, ".ctor", {0x20, 1, 1, 8});
    const auto& m_rand_next0 = find_method_exact(core, g->random_type, "Next", {0x20, 0, 8});
    const auto& m_rand_next1 = find_method_exact(core, g->random_type, "Next", {0x20, 1, 8, 8});
    const auto& m_rand_next2 = find_method_exact(core, g->random_type, "Next", {0x20, 2, 8, 8, 8});
    const auto& m_rand_i64_0 = find_method_exact(core, g->random_type, "NextInt64", {0x20, 0, 0x0a});
    const auto& m_rand_i64_1 = find_method_exact(core, g->random_type, "NextInt64", {0x20, 1, 0x0a, 0x0a});
    const auto& m_rand_i64_2 = find_method_exact(core, g->random_type, "NextInt64", {0x20, 2, 0x0a, 0x0a, 0x0a});
    const auto& m_rand_single = find_method_exact(core, g->random_type, "NextSingle", {0x20, 0, 0x0c});
    const auto& m_rand_double = find_method_exact(core, g->random_type, "NextDouble", {0x20, 0, 0x0d});
    const auto& m_rand_bytes_a = find_method_exact(core, g->random_type, "NextBytes", {0x20, 1, 1, 0x1d, 5});
    const auto& m_rand_bytes_s = find_method_by_tree(core, g->random_type, "NextBytes", next_bytes_span_pred);
    const auto& m_rand_minmax = find_method_exact(core, g->random_type, "ThrowMinMaxValueSwapped", {0, 0, 1});

    const auto& m_obj_ctor = find_method_exact(core, object_type, ".ctor", {0x20, 0, 1});
    const auto& m_impl_ctor = find_method_exact(core, g->impl_base_type, ".ctor", {0x20, 0, 1});

    // Map abstract ImplBase virtual slots -> sealed CompatSeedImpl overrides.
    const std::map<uint32_t, BodyId> virtual_map{
        {find_method_exact(core, g->impl_base_type, "Next", {0x20, 0, 8}).token, SeedNext0},
        {find_method_exact(core, g->impl_base_type, "Next", {0x20, 1, 8, 8}).token, SeedNext1},
        {find_method_exact(core, g->impl_base_type, "Next", {0x20, 2, 8, 8, 8}).token, SeedNext2},
        {find_method_exact(core, g->impl_base_type, "NextInt64", {0x20, 0, 0x0a}).token, SeedNextInt64_0},
        {find_method_exact(core, g->impl_base_type, "NextInt64", {0x20, 1, 0x0a, 0x0a}).token, SeedNextInt64_1},
        {find_method_exact(core, g->impl_base_type, "NextInt64", {0x20, 2, 0x0a, 0x0a, 0x0a}).token, SeedNextInt64_2},
        {find_method_exact(core, g->impl_base_type, "NextSingle", {0x20, 0, 0x0c}).token, SeedNextSingle},
        {find_method_exact(core, g->impl_base_type, "NextDouble", {0x20, 0, 0x0d}).token, SeedNextDouble},
        {find_method_exact(core, g->impl_base_type, "NextBytes", {0x20, 1, 1, 0x1d, 5}).token, SeedNextBytesArr},
        {find_method_by_tree(core, g->impl_base_type, "NextBytes", next_bytes_span_pred).token, SeedNextBytesSpan},
    };

    const auto& m_seed_ctor = find_method_exact(core, g->seed_impl_type, ".ctor", {0x20, 1, 1, 8});
    const auto& m_seed_next0 = find_method_exact(core, g->seed_impl_type, "Next", {0x20, 0, 8});
    const auto& m_seed_next1 = find_method_exact(core, g->seed_impl_type, "Next", {0x20, 1, 8, 8});
    const auto& m_seed_next2 = find_method_exact(core, g->seed_impl_type, "Next", {0x20, 2, 8, 8, 8});
    const auto& m_seed_i64_0 = find_method_exact(core, g->seed_impl_type, "NextInt64", {0x20, 0, 0x0a});
    const auto& m_seed_i64_1 = find_method_exact(core, g->seed_impl_type, "NextInt64", {0x20, 1, 0x0a, 0x0a});
    const auto& m_seed_i64_2 = find_method_exact(core, g->seed_impl_type, "NextInt64", {0x20, 2, 0x0a, 0x0a, 0x0a});
    const auto& m_seed_u64 = find_method_exact(core, g->seed_impl_type, "NextUInt64", {0x20, 0, 0x0b});
    const auto& m_seed_single = find_method_exact(core, g->seed_impl_type, "NextSingle", {0x20, 0, 0x0c});
    const auto& m_seed_double = find_method_exact(core, g->seed_impl_type, "NextDouble", {0x20, 0, 0x0d});
    const auto& m_seed_bytes_a = find_method_exact(core, g->seed_impl_type, "NextBytes", {0x20, 1, 1, 0x1d, 5});
    const auto& m_seed_bytes_s = find_method_by_tree(core, g->seed_impl_type, "NextBytes", next_bytes_span_pred);

    const auto& m_prng_ensure = find_method_exact(core, g->prng_type, "EnsureInitialized", {0x20, 1, 1, 8});
    const auto& m_prng_init = find_method_exact(core, g->prng_type, "Initialize", {0x20, 1, 1, 8});
    const auto& m_prng_sample = find_method_exact(core, g->prng_type, "Sample", {0x20, 0, 0x0d});
    const auto& m_prng_bytes = find_method_by_tree(core, g->prng_type, "NextBytes", next_bytes_span_pred);
    const auto& m_prng_internal = find_method_exact(core, g->prng_type, "InternalSample", {0x20, 0, 8});
    const auto& m_prng_large = find_method_exact(core, g->prng_type, "GetSampleForLargeRange", {0x20, 0, 0x0d});

    const auto& m_math_abs = find_method_exact(core, math_type, "Abs", {0, 1, 8, 8});
    const auto& m_bit_log2c = find_method_exact(core, bitops_type, "Log2Ceiling", {0, 1, 8, 0x0b});
    const auto& m_bit_log2_64 = find_method_exact(core, bitops_type, "Log2", {0, 1, 8, 0x0b});
    const auto& m_bit_log2_32 = find_method_exact(core, bitops_type, "Log2", {0, 1, 8, 9});
    const auto& m_bit_log2_fb = find_method_exact(core, bitops_type, "Log2SoftwareFallback", {0, 1, 8, 9});
    const auto& m_bit_debruijn = find_method_by_tree(core, bitops_type, "get_Log2DeBruijn",
        [&](const Method&, const metadata::MethodSignatureTree& sig) {
            return !sig.generic_arity && !sig.signature.calling_convention && sig.signature.children.size() == 1 &&
                   sig.signature.children[0].kind == E::GenericInst && sig.signature.children[0].children.size() == 2 &&
                   sig.signature.children[0].children[0].type_token == ro_span_type &&
                   sig.signature.children[0].children[1].kind == E::U1;
        });
    const auto& m_bit_pop64 = find_method_exact(core, bitops_type, "PopCount", {0, 1, 8, 0x0b});
    const auto& m_bit_pop_fb = find_method_by_tree(core, bitops_type, "<PopCount>g__SoftwareFallback|23_0",
        [&](const Method&, const metadata::MethodSignatureTree& sig) {
            return !sig.generic_arity && !sig.signature.calling_convention && sig.signature.children.size() == 2 &&
                   sig.signature.children[0].kind == E::I4 && sig.signature.children[1].kind == E::U8;
        });

    const auto& m_throw_if_neg = find_method_exact(core, aoor_type, "ThrowIfNegative", {0x10, 1, 2, 1, 0x1e, 0, 0x0e});
    const auto& m_throw_neg = find_method_exact(core, aoor_type, "ThrowNegative", {0x10, 1, 2, 1, 0x1e, 0, 0x0e});
    const auto& m_i32_neg = find_method_exact(core, int32_type, "IsNegative", {0, 1, 2, 8});
    const auto& m_i64_neg = find_method_exact(core, int64_type, "IsNegative", {0, 1, 2, 0x0a});
    const auto& m_throw_null = find_method_by_tree(core, throw_helper_type, "ThrowArgumentNullException",
        [](const Method& m, const metadata::MethodSignatureTree& sig) {
            return !sig.generic_arity && !sig.signature.calling_convention && m.parameter_count == 1 &&
                   sig.signature.children.size() == 2 && sig.signature.children[0].kind == E::Void &&
                   sig.signature.children[1].kind == E::ValueType;
        });
    const auto& m_get_arg_name = find_method_by_tree(core, throw_helper_type, "GetArgumentName",
        [](const Method& m, const metadata::MethodSignatureTree& sig) {
            return !sig.generic_arity && !sig.signature.calling_convention && m.parameter_count == 1 &&
                   sig.signature.children.size() == 2 && sig.signature.children[0].kind == E::String &&
                   sig.signature.children[1].kind == E::ValueType;
        });
    const auto& m_sr_minmax = find_method_exact(core, sr_type, "get_Argument_MinMaxValue", {0, 0, 0x0e});
    const auto& m_sr_nonneg = find_method_exact(core, sr_type, "get_ArgumentOutOfRange_Generic_MustBeNonNegative", {0, 0, 0x0e});
    const auto& m_sr_using = find_method_exact(core, sr_type, "UsingResourceKeys", {0, 0, 2});
    const auto& m_sr_format = find_method_exact(core, sr_type, "Format", {0, 3, 0x0e, 0x0e, 0x1c, 0x1c});

    const auto& m_convert_native = find_method_exact(core, double_type, "ConvertToIntegerNative",
                                                     {0x10, 1, 1, 0x1e, 0, 0x0d});
    verify_convert_to_integer_native(core, m_convert_native);

    const std::pair<BodyId, const Method*> decls[] = {
        {RandomCtorInt, &m_rand_ctor}, {RandomNext0, &m_rand_next0}, {RandomNext1, &m_rand_next1},
        {RandomNext2, &m_rand_next2}, {RandomNextInt64_0, &m_rand_i64_0}, {RandomNextInt64_1, &m_rand_i64_1},
        {RandomNextInt64_2, &m_rand_i64_2}, {RandomNextSingle, &m_rand_single}, {RandomNextDouble, &m_rand_double},
        {RandomNextBytesArr, &m_rand_bytes_a}, {RandomNextBytesSpan, &m_rand_bytes_s},
        {RandomThrowMinMax, &m_rand_minmax}, {ObjectCtor, &m_obj_ctor}, {ImplBaseCtor, &m_impl_ctor},
        {SeedCtor, &m_seed_ctor}, {SeedNext0, &m_seed_next0}, {SeedNext1, &m_seed_next1},
        {SeedNext2, &m_seed_next2}, {SeedNextInt64_0, &m_seed_i64_0}, {SeedNextInt64_1, &m_seed_i64_1},
        {SeedNextInt64_2, &m_seed_i64_2}, {SeedNextUInt64, &m_seed_u64}, {SeedNextSingle, &m_seed_single},
        {SeedNextDouble, &m_seed_double}, {SeedNextBytesArr, &m_seed_bytes_a}, {SeedNextBytesSpan, &m_seed_bytes_s},
        {PrngEnsure, &m_prng_ensure}, {PrngInit, &m_prng_init}, {PrngSample, &m_prng_sample},
        {PrngNextBytes, &m_prng_bytes}, {PrngInternalSample, &m_prng_internal}, {PrngLargeRange, &m_prng_large},
        {MathAbsInt, &m_math_abs}, {BitLog2Ceiling, &m_bit_log2c}, {BitLog2U64, &m_bit_log2_64},
        {BitLog2U32, &m_bit_log2_32}, {BitLog2Fallback, &m_bit_log2_fb}, {BitLog2DeBruijn, &m_bit_debruijn},
        {BitPopCountU64, &m_bit_pop64}, {BitPopCountFallback, &m_bit_pop_fb},
        {Int32IsNegative, &m_i32_neg}, {Int64IsNegative, &m_i64_neg},
        {ThrowArgNull, &m_throw_null}, {GetArgName, &m_get_arg_name},
        {SrMinMax, &m_sr_minmax}, {SrMustBeNonNeg, &m_sr_nonneg}, {SrUsingKeys, &m_sr_using}, {SrFormat, &m_sr_format},
    };
    std::map<uint32_t, BodyId> by_token;
    for (const auto& [id, method] : decls) {
        decode_body(core, g->bodies[id], *method);
        by_token.emplace(method->token, id);
        g->total_bytes += method->il_size;
        if (id <= RandomNextBytesSpan) g->entry_map.emplace(method->token, id);
    }
    decode_body(core, g->bodies[ThrowIfNegativeI32], m_throw_if_neg, 8);
    decode_body(core, g->bodies[ThrowIfNegativeI64], m_throw_if_neg, 10);
    decode_body(core, g->bodies[ThrowNegativeI32], m_throw_neg, 8);
    decode_body(core, g->bodies[ThrowNegativeI64], m_throw_neg, 10);
    g->total_bytes += m_throw_if_neg.il_size + m_throw_neg.il_size;

    // Extract verified 32-byte Log2DeBruijn RVA table from BitOperations::get_Log2DeBruijn.
    uint32_t debruijn_field = 0;
    for (const auto& ins : g->bodies[BitLog2DeBruijn].fn.code) {
        if (ins.op == 0x7f) {
            require(!debruijn_field, "duplicate Log2DeBruijn field");
            debruijn_field = ins.operand;
        }
    }
    require(debruijn_field != 0, "missing Log2DeBruijn field");
    extract_rva_table(core, debruijn_field, g->log2_debruijn, 32);

    // Resolve and validate every instruction edge in every decoded body.
    const auto& t = core.tables;
    const auto resolve_field = [&](uint32_t tok) -> FieldId {
        if (tok == f_random_impl) return RandomImpl;
        if (tok == f_seed_prng) return SeedPrng;
        if (tok == f_prng_array) return PrngSeedArray;
        if (tok == f_prng_inext) return PrngInext;
        if (tok == f_prng_inextp) return PrngInextp;
        if (tok == f_sr_using_keys) return SrUsingKeysField;
        if (tok == debruijn_field) return Log2DeBruijnField;
        throw metadata::ParseError{5, 0, "unexpected field in Random CoreLib IL"};
    };
    const auto resolve_member_ref = [&](uint32_t tok, uint8_t type_arg) -> Edge {
        const auto row = tok & mask;
        require((tok >> 24) == 10 && row && row <= t.count(10), "expected Random MemberRef");
        const auto name = t.string(t.get(10, row, 1));
        const auto parent = t.get(10, row, 0);
        require((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27), "expected Random TypeSpec parent");
        const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {0, 1});
        if (spec.type.kind == E::GenericInst && spec.type.children.size() == 2 &&
            spec.type.children[0].type_token == span_type && spec.type.children[1].kind == E::U1) {
            if (name == "op_Implicit") return {BodyCount, SpanFromArray, NoField, &find_method_by_tree(core, span_type, "op_Implicit",
                [](const Method& m, const metadata::MethodSignatureTree& s) { return m.parameter_count == 1 && !s.signature.calling_convention && s.signature.children[1].kind == E::SzArray; })};
            if (name == "get_Length") return {BodyCount, SpanGetLength, NoField, &find_method_exact(core, span_type, "get_Length", {0x20, 0, 8})};
            if (name == "get_Item") return {BodyCount, SpanGetItem, NoField, &find_method_by_tree(core, span_type, "get_Item",
                [](const Method& m, const metadata::MethodSignatureTree& s) { return m.parameter_count == 1 && s.signature.calling_convention == 0x20 && s.signature.children[1].kind == E::I4; })};
        }
        if (spec.type.kind == E::GenericInst && spec.type.children.size() == 2 &&
            spec.type.children[0].type_token == ro_span_type && spec.type.children[1].kind == E::U1) {
            if (name == ".ctor") return {BodyCount, RoSpanCtor, NoField, &find_method_exact(core, ro_span_type, ".ctor", {0x20, 2, 1, 0x0f, 1, 8})};
            if (name == "get_Item") return {BodyCount, RoSpanGetItem, NoField, &find_method_by_tree(core, ro_span_type, "get_Item",
                [](const Method& m, const metadata::MethodSignatureTree& s) { return m.parameter_count == 1 && s.signature.calling_convention == 0x20 && s.signature.children[1].kind == E::I4; })};
        }
        if (name == "IsNegative" && type_arg &&
            spec.type.kind == E::GenericInst && spec.type.children.size() == 2 &&
            spec.type.children[0].type_token == number_base_type &&
            spec.type.children[1].kind == E::MethodVar && !spec.type.children[1].variable) {
            const auto id = type_arg == 8 ? Int32IsNegative : Int64IsNegative;
            return {id, NoService, NoField, g->bodies[id].fn.method};
        }
        throw metadata::ParseError{5, 0, "unsupported MemberRef in Random CoreLib IL"};
    };

    const metadata::UserStringHeap us_heap(core.pe);
    for (uint32_t bid = 0; bid < BodyCount; ++bid) {
        auto& body = g->bodies[bid];
        body.edges.resize(body.fn.code.size());
        for (size_t i = 0; i < body.fn.code.size(); ++i) {
            const auto& ins = body.fn.code[i];
            require(!ins.tail && !ins.alignment && !ins.read_only && !ins.is_volatile,
                    "unexpected Random instruction prefix");
            if (ins.op == 0x72) {
                g->user_strings.try_emplace(ins.operand,
                    us_heap.read_with_control_flags(ins.operand, body.fn.method->il_offset + ins.il + 1, 1024));
                continue;
            }
            if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d || ins.op == 0x7e || ins.op == 0x7f) {
                body.edges[i].field = resolve_field(ins.operand);
                continue;
            }
            if (ins.op != 0x28 && ins.op != 0x6f && ins.op != 0x73) continue;
            const auto tok = ins.operand;
            if ((tok >> 24) == 10) {
                body.edges[i] = resolve_member_ref(tok, body.type_arg);
                continue;
            }
            if ((tok >> 24) == 43) {
                const auto spec = metadata::read_method_spec(core.pe, t, tok, {0, body.type_arg ? 1u : 0u});
                const auto& m = checked_def(core, spec.method_token);
                if (m.token == m_convert_native.token) {
                    require(spec.arguments.size() == 1 &&
                            (spec.arguments[0].kind == E::I4 || spec.arguments[0].kind == E::I8),
                            "unsupported ConvertToIntegerNative arg");
                    body.edges[i] = {BodyCount, spec.arguments[0].kind == E::I4 ? ConvertDoubleToI32 : ConvertDoubleToI64,
                                     NoField, &m};
                } else if (m.token == m_throw_if_neg.token) {
                    require(spec.arguments.size() == 1 &&
                            (spec.arguments[0].kind == E::I4 || spec.arguments[0].kind == E::I8),
                            "unsupported ThrowIfNegative arg");
                    const auto target = spec.arguments[0].kind == E::I4 ? ThrowIfNegativeI32 : ThrowIfNegativeI64;
                    body.edges[i] = {target, NoService, NoField, &m};
                } else if (m.token == m_throw_neg.token && body.type_arg) {
                    require(spec.arguments.size() == 1 && spec.arguments[0].kind == E::MethodVar &&
                            !spec.arguments[0].variable, "unsupported ThrowNegative arg");
                    const auto target = body.type_arg == 8 ? ThrowNegativeI32 : ThrowNegativeI64;
                    body.edges[i] = {target, NoService, NoField, &m};
                } else if (bid == SrFormat) {
                    // Dead UsingResourceKeys()==true formatting branch (never entered when UsingResourceKeys()==false).
                    body.edges[i] = {BodyCount, NoService, NoField, &m};
                } else {
                    throw metadata::ParseError{5, 0, "unsupported MethodSpec in Random CoreLib IL"};
                }
                continue;
            }
            const auto& m = checked_def(core, tok);
            if (const auto vit = virtual_map.find(tok); vit != virtual_map.end()) {
                body.edges[i] = {vit->second, NoService, NoField, g->bodies[vit->second].fn.method};
                continue;
            }
            if (const auto bit = by_token.find(tok); bit != by_token.end()) {
                body.edges[i] = {bit->second, NoService, NoField, &m};
                continue;
            }
            const auto owner = core.owners.at(tok);
            if (owner == object_type && m.name == "GetType") {
                body.edges[i] = {BodyCount, ObjGetType, NoField, &m};
            } else if (owner == type_type && m.name == "GetTypeFromHandle") {
                body.edges[i] = {BodyCount, TypeFromHandle, NoField, &m};
            } else if (owner == type_type && m.name == "op_Equality") {
                body.edges[i] = {BodyCount, TypeEqual, NoField, &m};
            } else if (owner == sr_type && m.name == "GetResourceString") {
                body.edges[i] = {BodyCount, SrGetResource, NoField, &m};
            } else if (owner == string_type && m.name == "Format" && m.parameter_count == 3) {
                body.edges[i] = {BodyCount, StrFormat2, NoField, &m};
            } else if (owner == aoor_type && m.name == ".ctor" && m.parameter_count == 2) {
                body.edges[i] = {BodyCount, ArgOutOfRangeCtor2, NoField, &m};
            } else if (owner == aoor_type && m.name == ".ctor" && m.parameter_count == 3) {
                body.edges[i] = {BodyCount, ArgOutOfRangeCtor3, NoField, &m};
            } else if (owner == argnull_type && m.name == ".ctor" && m.parameter_count == 1) {
                body.edges[i] = {BodyCount, ArgNullCtor1, NoField, &m};
            } else if (owner == math_type && m.name == "ThrowNegateTwosCompOverflow") {
                body.edges[i] = {BodyCount, ThrowOverflow, NoField, &m};
            } else if (m.name == "get_IsSupported" &&
                       (m.type == "System.Runtime.Intrinsics.X86.Lzcnt" ||
                        m.type == "System.Runtime.Intrinsics.X86.Lzcnt+X64" ||
                        m.type == "System.Runtime.Intrinsics.X86.X86Base" ||
                        m.type == "System.Runtime.Intrinsics.X86.X86Base+X64" ||
                        m.type == "System.Runtime.Intrinsics.X86.Popcnt+X64")) {
                verify_self_call_intrinsic(core, m);
                body.edges[i] = {BodyCount, IsaFalse, NoField, &m};
            } else if (bid == RandomCtorInt || bid == BitLog2U64 || bid == BitLog2U32 ||
                       bid == BitPopCountU64 || bid == SrFormat) {
                // Dead branch targets (CompatDerivedImpl..ctor, hardware ISA calls when IsSupported==false,
                // or String.Join when UsingResourceKeys==false). Never executed at runtime.
                body.edges[i] = {BodyCount, NoService, NoField, &m};
            } else {
                throw metadata::ParseError{5, 0, "unexpected callee in Random CoreLib IL"};
            }
        }
    }
    return g;
}

LinkedRandom::LinkedRandom(std::shared_ptr<const Graph> graph, uint32_t entry_method_token)
    : graph_(std::move(graph)) {
    using namespace random_detail;
    const auto found = graph_->entry_map.find(entry_method_token);
    require(found != graph_->entry_map.end(), "unsupported System.Random entry");
    entry_index_ = found->second;
    signature_.instance = true;
    switch (entry_index_) {
    case RandomCtorInt: signature_.parameters = {{Kind::I32}}; break;
    case RandomNext0: signature_.result = {Kind::I32}; break;
    case RandomNext1: signature_.result = {Kind::I32}; signature_.parameters = {{Kind::I32}}; break;
    case RandomNext2: signature_.result = {Kind::I32}; signature_.parameters = {{Kind::I32}, {Kind::I32}}; break;
    case RandomNextInt64_0: signature_.result = {Kind::I64}; break;
    case RandomNextInt64_1: signature_.result = {Kind::I64}; signature_.parameters = {{Kind::I64}}; break;
    case RandomNextInt64_2: signature_.result = {Kind::I64}; signature_.parameters = {{Kind::I64}, {Kind::I64}}; break;
    case RandomNextSingle: signature_.result = {Kind::F32}; break;
    case RandomNextDouble: signature_.result = {Kind::F64}; break;
    case RandomNextBytesArr: signature_.parameters = {{Kind::ByteArray}}; takes_bytes_ = true; break;
    case RandomNextBytesSpan: signature_.parameters = {{Kind::ByteSpan}}; takes_span_ = true; break;
    default: throw metadata::ParseError{5, 0, "invalid Random entry"};
    }
}

const Image& LinkedRandom::image() const { return graph_->core->image; }
const Method& LinkedRandom::target() const { return *graph_->bodies[entry_index_].fn.method; }
bool LinkedRandom::constructs() const { return entry_index_ == random_detail::RandomCtorInt; }
size_t LinkedRandom::bytes() const { return graph_->total_bytes; }

LinkedRandom::Outcome LinkedRandom::execute(State& state, const uint64_t* args, size_t arg_count,
                                            const ByteTarget* buffer, const interp::Options& options,
                                            Trace* trace) const {
    using namespace random_detail;
    Outcome out;
    struct Thrown {
        const Method* method;
        uint32_t il;
        const char* reason;
        std::u16string parameter;
        std::u16string message;
        std::u16string original;
        std::u16string actual_value;
        unsigned arity;
    };
    struct RuntimeError {
        int32_t status;
        const Method* method;
        uint32_t il;
        const char* reason;
    };

    struct ExcData {
        const char* reason = nullptr;
        std::u16string parameter;
        std::u16string message;
        std::u16string original;
        std::u16string actual_value;
        unsigned arity = 0;
    };

    std::vector<std::u16string> strings;
    std::vector<ExcData> exceptions;
    std::vector<std::vector<int32_t>> temp_arrays;
    uint64_t steps = 0;

    const auto make_str = [&](std::u16string s) -> Val {
        strings.push_back(std::move(s));
        return {Tag::Str, strings.size() - 1, 0};
    };
    const auto emit = [&](const Method& caller, uint32_t il, uint32_t operand, const Method& callee, const char* stage) {
        if (trace) trace->events.push_back({&caller, il, operand, &callee, stage});
    };

    std::function<Val(uint32_t, const std::array<Val, 4>&, size_t, uint32_t)> run;
    run = [&](uint32_t bid, const std::array<Val, 4>& in_args, size_t in_count, uint32_t depth) -> Val {
        const auto& body = graph_->bodies[bid];
        const auto& fn = body.fn;
        const auto& method = *fn.method;
        if (depth > options.max_depth) throw RuntimeError{7, &method, 0, "Random call depth limit"};

        std::array<Val, 4> a = in_args;
        std::array<Val, max_locals> locals{};
        std::array<Val, max_stack> stack{};
        size_t top = 0;
        uint32_t cur_il = 0;

        const auto fail = [&](int32_t status, const char* reason) -> void {
            throw RuntimeError{status, &method, cur_il, reason};
        };
        const auto push = [&](Val v) {
            if (top >= max_stack) fail(3, "Random stack overflow");
            stack[top++] = v;
        };
        const auto pop = [&]() -> Val {
            if (!top) fail(3, "Random stack underflow");
            return stack[--top];
        };
        const auto array_vec = [&](uint64_t ref) -> std::vector<int32_t>& {
            if (ref == 0) return state.seed_array;
            return temp_arrays.at(static_cast<size_t>(ref - 1));
        };

        size_t pc = 0;
        while (pc < fn.code.size()) {
            const auto& ins = fn.code[pc];
            const auto& edge = body.edges[pc];
            cur_il = ins.il;
            if (steps >= options.budget) fail(7, "Random instruction budget");
            ++steps;
            ++pc;

            switch (ins.op) {
            case 0x00: break;
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                if (ins.operand >= in_count) fail(3, "Random arg out of range");
                push(a[ins.operand]);
                break;
            case 0x0f:
                if (ins.operand >= in_count) fail(3, "Random arga out of range");
                if (a[ins.operand].tag == Tag::ByteSpan) push({Tag::ByteSpanAddr, ins.operand, 0});
                else fail(3, "unsupported Random ldarga");
                break;
            case 0x10:
                if (ins.operand >= in_count) fail(3, "Random starg out of range");
                a[ins.operand] = pop();
                break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                if (ins.operand >= max_locals) fail(3, "Random local out of range");
                push(locals[ins.operand]);
                break;
            case 0x12:
                if (ins.operand >= max_locals) fail(3, "Random loca out of range");
                if (locals[ins.operand].tag == Tag::RoSpan) push({Tag::RoSpanAddr, ins.operand, 0});
                else fail(3, "unsupported Random ldloca");
                break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                if (ins.operand >= max_locals) fail(3, "Random stloc out of range");
                locals[ins.operand] = pop();
                break;
            case 0x14: push({Tag::Empty, 0, 0}); break;
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
            case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                push({Tag::I32, ins.operand, 0});
                break;
            case 0x21: push({Tag::I64, ins.wide, 0}); break;
            case 0x22: push({Tag::F32, ins.wide & 0xffffffffu, 0}); break;
            case 0x23: push({Tag::F64, ins.wide, 0}); break;
            case 0x25:
                if (!top) fail(3, "Random dup underflow");
                push(stack[top - 1]);
                break;
            case 0x26: (void)pop(); break;

            case 0x2b: case 0x38: pc = ins.target; break;
            case 0x2c: case 0x39: {
                const auto v = pop();
                const bool zero = (v.tag == Tag::IntArray) ? (v.bits == 0 && state.seed_array.empty()) :
                                  (v.tag == Tag::ByteArr) ? (buffer == nullptr || buffer->is_null) :
                                  (v.bits == 0);
                if (zero) pc = ins.target;
                break;
            }
            case 0x2d: case 0x3a: {
                const auto v = pop();
                const bool nz = (v.tag == Tag::IntArray) ? (v.bits != 0 || !state.seed_array.empty()) :
                                (v.tag == Tag::ByteArr) ? (buffer != nullptr && !buffer->is_null) :
                                (v.bits != 0);
                if (nz) pc = ins.target;
                break;
            }
            case 0x2e: case 0x3b: case 0x2f: case 0x3c: case 0x30: case 0x3d:
            case 0x31: case 0x3e: case 0x32: case 0x3f: case 0x33: case 0x40:
            case 0x34: case 0x41: case 0x35: case 0x42: case 0x36: case 0x43:
            case 0x37: case 0x44: {
                const auto r = pop();
                const auto l = pop();
                bool take = false;
                const uint32_t base = ins.op >= 0x3b ? (ins.op - 0x0du) : ins.op;
                if (l.tag == Tag::F32 && r.tag == Tag::F32) {
                    const auto cmp = numeric::float_binary(base, {numeric::FloatKind::F32, l.bits},
                                                           {numeric::FloatKind::F32, r.bits});
                    if (cmp.status) fail(3, "Random float compare error");
                    take = cmp.value.bits != 0;
                } else if (l.tag == Tag::F64 && r.tag == Tag::F64) {
                    const auto cmp = numeric::float_binary(base, {numeric::FloatKind::F64, l.bits},
                                                           {numeric::FloatKind::F64, r.bits});
                    if (cmp.status) fail(3, "Random double compare error");
                    take = cmp.value.bits != 0;
                } else if (l.tag == Tag::I64 && r.tag == Tag::I64) {
                    const int64_t sl = static_cast<int64_t>(l.bits), sr = static_cast<int64_t>(r.bits);
                    const uint64_t ul = l.bits, ur = r.bits;
                    switch (base) {
                    case 0x2e: take = ul == ur; break;
                    case 0x2f: take = sl >= sr; break;
                    case 0x30: take = sl > sr; break;
                    case 0x31: take = sl <= sr; break;
                    case 0x32: take = sl < sr; break;
                    case 0x33: take = ul != ur; break;
                    case 0x34: take = ul >= ur; break;
                    case 0x35: take = ul > ur; break;
                    case 0x36: take = ul <= ur; break;
                    case 0x37: take = ul < ur; break;
                    default: fail(3, "Random I64 branch");
                    }
                } else if (l.tag == Tag::I32 && r.tag == Tag::I32) {
                    const int32_t sl = static_cast<int32_t>(l.bits), sr = static_cast<int32_t>(r.bits);
                    const uint32_t ul = static_cast<uint32_t>(l.bits), ur = static_cast<uint32_t>(r.bits);
                    switch (base) {
                    case 0x2e: take = ul == ur; break;
                    case 0x2f: take = sl >= sr; break;
                    case 0x30: take = sl > sr; break;
                    case 0x31: take = sl <= sr; break;
                    case 0x32: take = sl < sr; break;
                    case 0x33: take = ul != ur; break;
                    case 0x34: take = ul >= ur; break;
                    case 0x35: take = ul > ur; break;
                    case 0x36: take = ul <= ur; break;
                    case 0x37: take = ul < ur; break;
                    default: fail(3, "Random I32 branch");
                    }
                } else {
                    fail(3, "Random branch type mismatch");
                }
                if (take) pc = ins.target;
                break;
            }
            case 0x45: {
                const auto v = pop();
                if (v.tag != Tag::I32) fail(3, "Random switch non-I32");
                const uint32_t idx = static_cast<uint32_t>(v.bits);
                if (idx < ins.targets.size()) pc = ins.targets[idx];
                break;
            }

            case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5d:
            case 0x5f: case 0x60: case 0x61: {
                const auto r = pop();
                const auto l = pop();
                if (l.tag != r.tag) fail(3, "Random binary op type mismatch");
                if (l.tag == Tag::F64) {
                    const auto res = numeric::float_binary(ins.op, {numeric::FloatKind::F64, l.bits},
                                                           {numeric::FloatKind::F64, r.bits});
                    if (res.status) fail(3, "Random double op error");
                    push({Tag::F64, res.value.bits, 0});
                } else if (l.tag == Tag::I64) {
                    uint64_t res = 0;
                    if (ins.op == 0x58) res = l.bits + r.bits;
                    else if (ins.op == 0x59) res = l.bits - r.bits;
                    else if (ins.op == 0x5a) res = l.bits * r.bits;
                    else if (ins.op == 0x5f) res = l.bits & r.bits;
                    else if (ins.op == 0x60) res = l.bits | r.bits;
                    else if (ins.op == 0x61) res = l.bits ^ r.bits;
                    else fail(3, "unsupported Random I64 binary op");
                    push({Tag::I64, res, 0});
                } else if (l.tag == Tag::I32) {
                    const uint32_t ul = static_cast<uint32_t>(l.bits), ur = static_cast<uint32_t>(r.bits);
                    uint32_t res = 0;
                    if (ins.op == 0x58) res = ul + ur;
                    else if (ins.op == 0x59) res = ul - ur;
                    else if (ins.op == 0x5a) res = ul * ur;
                    else if (ins.op == 0x5d) {
                        const int32_t sl = static_cast<int32_t>(ul), sr = static_cast<int32_t>(ur);
                        if (!sr || (sl == INT32_MIN && sr == -1)) fail(3, "Random I32 rem fault");
                        res = static_cast<uint32_t>(sl % sr);
                    } else if (ins.op == 0x5f) res = ul & ur;
                    else if (ins.op == 0x60) res = ul | ur;
                    else if (ins.op == 0x61) res = ul ^ ur;
                    else fail(3, "unsupported Random I32 binary op");
                    push({Tag::I32, res, 0});
                } else {
                    fail(3, "unsupported Random arithmetic operand");
                }
                break;
            }
            case 0x62: case 0x64: {
                const auto shift = pop();
                const auto val = pop();
                if (shift.tag != Tag::I32) fail(3, "Random shift amount type");
                if (val.tag == Tag::I64) {
                    const unsigned s = static_cast<unsigned>(shift.bits) & 63u;
                    push({Tag::I64, ins.op == 0x62 ? (val.bits << s) : (val.bits >> s), 0});
                } else if (val.tag == Tag::I32) {
                    const unsigned s = static_cast<unsigned>(shift.bits) & 31u;
                    const uint32_t u = static_cast<uint32_t>(val.bits);
                    push({Tag::I32, ins.op == 0x62 ? (u << s) : (u >> s), 0});
                } else {
                    fail(3, "Random shift operand type");
                }
                break;
            }
            case 0x65: {
                const auto v = pop();
                if (v.tag == Tag::I32) push({Tag::I32, 0u - static_cast<uint32_t>(v.bits), 0});
                else if (v.tag == Tag::I64) push({Tag::I64, 0ull - v.bits, 0});
                else fail(3, "Random neg operand type");
                break;
            }
            case 0xfe04: {
                const auto r = pop();
                const auto l = pop();
                if (l.tag == Tag::I32 && r.tag == Tag::I32) {
                    push({Tag::I32, static_cast<int32_t>(l.bits) < static_cast<int32_t>(r.bits) ? 1u : 0u, 0});
                } else if (l.tag == Tag::I64 && r.tag == Tag::I64) {
                    push({Tag::I32, static_cast<int64_t>(l.bits) < static_cast<int64_t>(r.bits) ? 1u : 0u, 0});
                } else {
                    fail(3, "Random clt type mismatch");
                }
                break;
            }
            case 0x69: {
                const auto v = pop();
                if (v.tag == Tag::I32 || v.tag == Tag::I64) push({Tag::I32, static_cast<uint32_t>(v.bits), 0});
                else fail(3, "Random conv.i4 operand");
                break;
            }
            case 0x6a: {
                const auto v = pop();
                if (v.tag == Tag::I32)
                    push({Tag::I64, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.bits))), 0});
                else if (v.tag == Tag::I64) push(v);
                else fail(3, "Random conv.i8 operand");
                break;
            }
            case 0x6b: {
                const auto v = pop();
                if (v.tag == Tag::F64) {
                    const auto res = numeric::float_unary(0x6b, {numeric::FloatKind::F64, v.bits});
                    if (res.status) fail(3, "Random conv.r4 failed");
                    push({Tag::F32, res.value.bits & 0xffffffffu, 0});
                } else fail(3, "Random conv.r4 operand");
                break;
            }
            case 0x6c: {
                const auto v = pop();
                if (v.tag == Tag::I32) {
                    const auto res = numeric::float_unary(0x6c, {numeric::FloatKind::I32, static_cast<uint32_t>(v.bits)});
                    if (res.status) fail(3, "Random conv.r8 I32 failed");
                    push({Tag::F64, res.value.bits, 0});
                } else if (v.tag == Tag::I64) {
                    const auto res = numeric::float_unary(0x6c, {numeric::FloatKind::I64, v.bits});
                    if (res.status) fail(3, "Random conv.r8 I64 failed");
                    push({Tag::F64, res.value.bits, 0});
                } else fail(3, "Random conv.r8 operand");
                break;
            }
            case 0x6d: {
                const auto v = pop();
                if (v.tag == Tag::I32 || v.tag == Tag::I64) push({Tag::I32, static_cast<uint32_t>(v.bits), 0});
                else fail(3, "Random conv.u4 operand");
                break;
            }
            case 0x6e: {
                const auto v = pop();
                if (v.tag == Tag::I32) push({Tag::I64, static_cast<uint64_t>(static_cast<uint32_t>(v.bits)), 0});
                else if (v.tag == Tag::I64) push(v);
                else fail(3, "Random conv.u8 operand");
                break;
            }
            case 0xd2: {
                const auto v = pop();
                if (v.tag == Tag::I32 || v.tag == Tag::I64) push({Tag::I32, v.bits & 0xffu, 0});
                else fail(3, "Random conv.u1 operand");
                break;
            }

            case 0x72: {
                const auto it = graph_->user_strings.find(ins.operand);
                if (it == graph_->user_strings.end()) fail(3, "missing Random user string");
                push(make_str(it->second));
                break;
            }
            case 0xd0:
                if (ins.operand != graph_->random_type) fail(3, "unexpected Random ldtoken");
                push({Tag::TypeTok, ins.operand, 0});
                break;
            case 0x8c: {
                const auto v = pop();
                if (v.tag == Tag::I32) push({Tag::BoxI32, v.bits, 0});
                else if (v.tag == Tag::I64) push({Tag::BoxI64, v.bits, 0});
                else fail(3, "unexpected Random box operand");
                break;
            }
            case 0x8d: {
                const auto len = pop();
                if (ins.operand != graph_->int32_type || len.tag != Tag::I32 ||
                    static_cast<int32_t>(len.bits) < 0 || len.bits > 1024)
                    fail(3, "invalid Random newarr");
                temp_arrays.emplace_back(static_cast<size_t>(len.bits), 0);
                push({Tag::IntArray, temp_arrays.size(), 0});
                break;
            }
            case 0x8f: {
                const auto idx = pop();
                const auto arr = pop();
                if (ins.operand != graph_->int32_type || arr.tag != Tag::IntArray || idx.tag != Tag::I32)
                    fail(3, "invalid Random ldelema");
                const auto& vec = array_vec(arr.bits);
                if (static_cast<uint32_t>(idx.bits) >= vec.size()) fail(3, "Random ldelema bounds");
                push({Tag::IntElemAddr, arr.bits, static_cast<uint32_t>(idx.bits)});
                break;
            }
            case 0x94: {
                const auto idx = pop();
                const auto arr = pop();
                if (arr.tag != Tag::IntArray || idx.tag != Tag::I32) fail(3, "invalid Random ldelem.i4");
                const auto& vec = array_vec(arr.bits);
                if (static_cast<uint32_t>(idx.bits) >= vec.size()) fail(3, "Random ldelem.i4 bounds");
                push({Tag::I32, static_cast<uint32_t>(vec[static_cast<uint32_t>(idx.bits)]), 0});
                break;
            }
            case 0x9e: {
                const auto val = pop();
                const auto idx = pop();
                const auto arr = pop();
                if (arr.tag != Tag::IntArray || idx.tag != Tag::I32 || val.tag != Tag::I32)
                    fail(3, "invalid Random stelem.i4");
                auto& vec = array_vec(arr.bits);
                if (static_cast<uint32_t>(idx.bits) >= vec.size()) fail(3, "Random stelem.i4 bounds");
                vec[static_cast<uint32_t>(idx.bits)] = static_cast<int32_t>(val.bits);
                break;
            }
            case 0x47: {
                const auto addr = pop();
                if (addr.tag != Tag::RoElemAddr || addr.bits >= graph_->log2_debruijn.size())
                    fail(3, "invalid Random ldind.u1");
                push({Tag::I32, graph_->log2_debruijn[static_cast<size_t>(addr.bits)], 0});
                break;
            }
            case 0x4a: {
                const auto addr = pop();
                if (addr.tag != Tag::IntElemAddr) fail(3, "invalid Random ldind.i4");
                const auto& vec = array_vec(addr.bits);
                if (addr.aux >= vec.size()) fail(3, "Random ldind.i4 bounds");
                push({Tag::I32, static_cast<uint32_t>(vec[addr.aux]), 0});
                break;
            }
            case 0x54: {
                const auto val = pop();
                const auto addr = pop();
                if (addr.tag != Tag::IntElemAddr || val.tag != Tag::I32) fail(3, "invalid Random stind.i4");
                auto& vec = array_vec(addr.bits);
                if (addr.aux >= vec.size()) fail(3, "Random stind.i4 bounds");
                vec[addr.aux] = static_cast<int32_t>(val.bits);
                break;
            }
            case 0x52: {
                const auto val = pop();
                const auto addr = pop();
                if (addr.tag != Tag::ByteElemAddr || val.tag != Tag::I32 || !buffer ||
                    addr.bits >= buffer->length)
                    fail(3, "invalid Random stind.i1");
                buffer->write(static_cast<uint32_t>(addr.bits), static_cast<uint8_t>(val.bits & 0xffu));
                break;
            }

            case 0x7b: {
                const auto obj = pop();
                switch (edge.field) {
                case RandomImpl:
                    if (obj.tag != Tag::RandomRef || !state.has_impl) fail(3, "uninitialized Random._impl");
                    push({Tag::ImplRef, 1, 0});
                    break;
                case PrngSeedArray:
                    if (obj.tag != Tag::PrngAddr) fail(3, "invalid _seedArray load");
                    push({Tag::IntArray, 0, 0});
                    break;
                case PrngInext:
                    if (obj.tag != Tag::PrngAddr) fail(3, "invalid _inext load");
                    push({Tag::I32, static_cast<uint32_t>(state.inext), 0});
                    break;
                case PrngInextp:
                    if (obj.tag != Tag::PrngAddr) fail(3, "invalid _inextp load");
                    push({Tag::I32, static_cast<uint32_t>(state.inextp), 0});
                    break;
                default: fail(3, "unexpected Random ldfld");
                }
                break;
            }
            case 0x7c: {
                const auto obj = pop();
                if (edge.field != SeedPrng || obj.tag != Tag::ImplRef) fail(3, "invalid _prng ldflda");
                push({Tag::PrngAddr, 1, 0});
                break;
            }
            case 0x7d: {
                const auto val = pop();
                const auto obj = pop();
                switch (edge.field) {
                case RandomImpl:
                    if (obj.tag != Tag::RandomRef || val.tag != Tag::ImplRef) fail(3, "invalid _impl store");
                    state.has_impl = true;
                    break;
                case PrngSeedArray:
                    if (obj.tag != Tag::PrngAddr || val.tag != Tag::IntArray || val.bits == 0)
                        fail(3, "invalid _seedArray store");
                    state.seed_array = std::move(temp_arrays.at(static_cast<size_t>(val.bits - 1)));
                    break;
                case PrngInext:
                    if (obj.tag != Tag::PrngAddr || val.tag != Tag::I32) fail(3, "invalid _inext store");
                    state.inext = static_cast<int32_t>(val.bits);
                    break;
                case PrngInextp:
                    if (obj.tag != Tag::PrngAddr || val.tag != Tag::I32) fail(3, "invalid _inextp store");
                    state.inextp = static_cast<int32_t>(val.bits);
                    break;
                default: fail(3, "unexpected Random stfld");
                }
                break;
            }
            case 0x7e:
                if (edge.field != SrUsingKeysField) fail(3, "unexpected Random ldsfld");
                push({Tag::I32, 0, 0});  // s_usingResourceKeys == false
                break;
            case 0x7f:
                if (edge.field != Log2DeBruijnField) fail(3, "unexpected Random ldsflda");
                push({Tag::RvaAddr, 0, 0});
                break;

            case 0x28: case 0x6f: case 0x73: {
                const uint32_t call_il = ins.il + (ins.constraint ? 6u : 0u);
                if (edge.body < BodyCount) {
                    const auto& callee_fn = graph_->bodies[edge.body].fn;
                    const auto& callee = *callee_fn.method;
                    const bool is_newobj = ins.op == 0x73;
                    const bool has_this = !is_newobj && (callee.calling_convention & 0x20u) != 0;
                    const size_t total_args = callee.parameter_count + (has_this ? 1u : 0u) + (is_newobj ? 1u : 0u);
                    if (total_args > 4) fail(3, "Random call arity limit");
                    std::array<Val, 4> cargs{};
                    for (size_t k = callee.parameter_count; k > 0; --k)
                        cargs[k - 1 + (has_this || is_newobj ? 1u : 0u)] = pop();
                    if (is_newobj) cargs[0] = {Tag::ImplRef, 1, 0};
                    else if (has_this) cargs[0] = pop();
                    emit(method, call_il, ins.operand, callee, "enter");
                    Val ret;
                    try {
                        ret = run(edge.body, cargs, total_args, depth + 1);
                    } catch (const Thrown&) {
                        emit(method, call_il, ins.operand, callee, "unwind");
                        throw;
                    }
                    emit(method, call_il, ins.operand, callee, "return");
                    if (is_newobj) push({Tag::ImplRef, 1, 0});
                    else if (ret.tag != Tag::Empty) push(ret);
                    break;
                }
                if (edge.service == NoService || !edge.method)
                    fail(5, "unexpected dead-branch call in Random CoreLib IL");
                emit(method, call_il, ins.operand, *edge.method, "service");
                switch (edge.service) {
                case ObjGetType:
                    if (pop().tag != Tag::RandomRef) fail(3, "Random GetType receiver");
                    push({Tag::TypeObj, graph_->random_type, 0});
                    break;
                case TypeFromHandle: {
                    const auto tok = pop();
                    if (tok.tag != Tag::TypeTok) fail(3, "Random GetTypeFromHandle arg");
                    push({Tag::TypeObj, tok.bits, 0});
                    break;
                }
                case TypeEqual: {
                    const auto b = pop();
                    const auto x = pop();
                    if (x.tag != Tag::TypeObj || b.tag != Tag::TypeObj) fail(3, "Random Type.op_Equality");
                    push({Tag::I32, x.bits == b.bits ? 1u : 0u, 0});
                    break;
                }
                case ConvertDoubleToI32: {
                    const auto d = pop();
                    if (d.tag != Tag::F64) fail(3, "Random ConvertToIntegerNative<I4>");
                    const auto conv = numeric::float_unary(0x69, {numeric::FloatKind::F64, d.bits});
                    if (conv.status) fail(3, "Random double->I32 conversion");
                    push({Tag::I32, static_cast<uint32_t>(conv.value.bits), 0});
                    break;
                }
                case ConvertDoubleToI64: {
                    const auto d = pop();
                    if (d.tag != Tag::F64) fail(3, "Random ConvertToIntegerNative<I8>");
                    const auto conv = numeric::float_unary(0x6a, {numeric::FloatKind::F64, d.bits});
                    if (conv.status) fail(3, "Random double->I64 conversion");
                    push({Tag::I64, conv.value.bits, 0});
                    break;
                }
                case IsaFalse:
                    push({Tag::I32, 0, 0});
                    break;
                case SpanFromArray: {
                    const auto arr = pop();
                    if (arr.tag != Tag::ByteArr || !buffer || buffer->is_null) fail(3, "Random Span.op_Implicit");
                    push({Tag::ByteSpan, buffer->length, 0});
                    break;
                }
                case SpanGetLength: {
                    const auto addr = pop();
                    if (addr.tag != Tag::ByteSpanAddr || !buffer) fail(3, "Random Span.get_Length");
                    push({Tag::I32, buffer->length, 0});
                    break;
                }
                case SpanGetItem: {
                    const auto idx = pop();
                    const auto addr = pop();
                    if (addr.tag != Tag::ByteSpanAddr || idx.tag != Tag::I32 || !buffer ||
                        static_cast<uint32_t>(idx.bits) >= buffer->length)
                        fail(3, "Random Span.get_Item bounds");
                    push({Tag::ByteElemAddr, static_cast<uint32_t>(idx.bits), 0});
                    break;
                }
                case RoSpanCtor: {
                    const auto len = pop();
                    const auto ptr = pop();
                    if (ptr.tag != Tag::RvaAddr || len.tag != Tag::I32 ||
                        static_cast<uint32_t>(len.bits) != graph_->log2_debruijn.size())
                        fail(3, "Random ReadOnlySpan..ctor");
                    push({Tag::RoSpan, len.bits, 0});
                    break;
                }
                case RoSpanGetItem: {
                    const auto idx = pop();
                    const auto addr = pop();
                    if (addr.tag != Tag::RoSpanAddr || idx.tag != Tag::I32 ||
                        static_cast<uint32_t>(idx.bits) >= graph_->log2_debruijn.size())
                        fail(3, "Random ReadOnlySpan.get_Item bounds");
                    push({Tag::RoElemAddr, static_cast<uint32_t>(idx.bits), 0});
                    break;
                }
                case SrGetResource: {
                    const auto key = pop();
                    if (key.tag != Tag::Str) fail(3, "Random SR.GetResourceString key");
                    push(make_str(linked_resource(*graph_->core, strings.at(static_cast<size_t>(key.bits)))));
                    break;
                }
                case StrFormat2: {
                    const auto p2 = pop();
                    const auto p1 = pop();
                    const auto fmt = pop();
                    if (fmt.tag != Tag::Str) fail(3, "Random String.Format template");
                    const auto to_text = [&](Val v) -> std::u16string {
                        if (v.tag == Tag::Str) return strings.at(static_cast<size_t>(v.bits));
                        if (v.tag == Tag::BoxI32) return decimal_text(static_cast<int32_t>(v.bits));
                        if (v.tag == Tag::BoxI64) return decimal_text(static_cast<int64_t>(v.bits));
                        fail(3, "Random String.Format arg");
                        return {};
                    };
                    push(make_str(format_sr_two(strings.at(static_cast<size_t>(fmt.bits)), to_text(p1), to_text(p2))));
                    break;
                }
                case ArgOutOfRangeCtor2: {
                    const auto msg = pop();
                    const auto param = pop();
                    if (param.tag != Tag::Str || msg.tag != Tag::Str) fail(3, "Random AOOR ctor(2)");
                    exceptions.push_back({"System.ArgumentOutOfRangeException",
                                          strings.at(static_cast<size_t>(param.bits)),
                                          strings.at(static_cast<size_t>(msg.bits)),
                                          strings.at(static_cast<size_t>(msg.bits)), {}, 2});
                    push({Tag::Exc, exceptions.size() - 1, 0});
                    break;
                }
                case ArgOutOfRangeCtor3: {
                    const auto msg = pop();
                    const auto actual = pop();
                    const auto param = pop();
                    if (param.tag != Tag::Str || msg.tag != Tag::Str) fail(3, "Random AOOR ctor(3)");
                    std::u16string actual_text;
                    if (actual.tag == Tag::BoxI32) actual_text = decimal_text(static_cast<int32_t>(actual.bits));
                    else if (actual.tag == Tag::BoxI64) actual_text = decimal_text(static_cast<int64_t>(actual.bits));
                    exceptions.push_back({"System.ArgumentOutOfRangeException",
                                          strings.at(static_cast<size_t>(param.bits)),
                                          strings.at(static_cast<size_t>(msg.bits)),
                                          strings.at(static_cast<size_t>(msg.bits)), std::move(actual_text), 2});
                    push({Tag::Exc, exceptions.size() - 1, 0});
                    break;
                }
                case ArgNullCtor1: {
                    const auto param = pop();
                    if (param.tag != Tag::Str) fail(3, "Random ArgNull ctor(1)");
                    exceptions.push_back({"System.ArgumentNullException",
                                          strings.at(static_cast<size_t>(param.bits)), {}, {}, {}, 1});
                    push({Tag::Exc, exceptions.size() - 1, 0});
                    break;
                }
                case ThrowOverflow:
                    throw Thrown{&method, cur_il, "System.OverflowException", {}, {}, {}, {}, 0};
                default:
                    fail(5, "unhandled Random service");
                }
                break;
            }
            case 0x7a: {
                const auto ex = pop();
                if (ex.tag != Tag::Exc) fail(3, "Random throw non-exception");
                const auto& data = exceptions.at(static_cast<size_t>(ex.bits));
                emit(method, cur_il, 0, method, "throw");
                throw Thrown{&method, cur_il, data.reason, data.parameter, data.message, data.original,
                             data.actual_value, data.arity};
            }
            case 0x2a: {
                if (top > 1) fail(3, "Random return stack imbalance");
                return top ? pop() : Val{};
            }
            default:
                fail(5, "unsupported opcode in Random CoreLib IL");
            }
        }
        fail(3, "missing return in Random CoreLib IL");
        return {};
    };

    try {
        std::array<Val, 4> entry_args{};
        entry_args[0] = {Tag::RandomRef, 1, 0};
        if (arg_count != signature_.parameters.size())
            throw RuntimeError{3, &target(), 0, "Random argument count mismatch"};
        for (size_t i = 0; i < arg_count; ++i) {
            const auto k = signature_.parameters[i].kind;
            if (k == Kind::I32) entry_args[i + 1] = {Tag::I32, static_cast<uint32_t>(args[i]), 0};
            else if (k == Kind::I64) entry_args[i + 1] = {Tag::I64, args[i], 0};
            else if (k == Kind::ByteArray) entry_args[i + 1] = {Tag::ByteArr, buffer && !buffer->is_null ? 1u : 0u, 0};
            else if (k == Kind::ByteSpan) entry_args[i + 1] = {Tag::ByteSpan, buffer ? buffer->length : 0u, 0};
            else throw RuntimeError{3, &target(), 0, "unsupported Random parameter kind"};
        }
        const auto ret = run(entry_index_, entry_args, arg_count + 1, 1);
        out.value = ret.bits;
        out.result.value = static_cast<int32_t>(ret.bits);
    } catch (const Thrown& t) {
        out.result.status = 6;
        out.result.image = &graph_->core->image;
        out.result.method = t.method;
        out.result.il_offset = t.il;
        out.result.reason = t.reason;
        out.parameter = t.parameter;
        out.message = t.message;
        out.original = t.original;
        out.actual_value = t.actual_value;
        out.arity = t.arity;
    } catch (const RuntimeError& e) {
        out.result.status = e.status;
        out.result.image = &graph_->core->image;
        out.result.method = e.method;
        out.result.il_offset = e.il;
        out.result.reason = e.reason;
    }
    out.result.steps = steps;
    return out;
}

}  // namespace novaclr::vm::typed
