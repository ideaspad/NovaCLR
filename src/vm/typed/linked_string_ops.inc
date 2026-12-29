#include "vm/typed/linked_string_ops.h"

#include "metadata/user_string.h"
#include "vm/typed/char_span.h"
#include "vm/typed/linked_byte_move.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {
namespace string_ops_il {

constexpr uint32_t mask = 0xffffffu;
constexpr size_t max_bodies = 256;
constexpr size_t max_stack = 32;
constexpr size_t max_locals = 40;
constexpr size_t max_args = 8;
constexpr size_t max_string_len = 16u * 1024u * 1024u;
constexpr size_t max_localloc_bytes = 65536u;
constexpr size_t max_pool_ints = 16u * 1024u * 1024u;

static void require(bool ok, const char* reason) {
    if (!ok) throw metadata::ParseError{5, 0, reason};
}

enum class Elem : uint8_t {
    None, Char, String, Int32, Byte, Int16, UInt32, UInt16, NUInt, ProbMap, DontNegateInt16
};

static uint32_t elem_bytes(Elem e) {
    switch (e) {
    case Elem::Byte: return 1;
    case Elem::Char: case Elem::Int16: case Elem::UInt16: return 2;
    case Elem::Int32: case Elem::UInt32: return 4;
    case Elem::String: case Elem::NUInt: return 8;
    case Elem::ProbMap: return 32;
    default: throw metadata::ParseError{5, 0, "unsupported string op element width"};
    }
}

static bool elem_is_ref(Elem e) {
    return e == Elem::String;
}

static bool elem_bitwise_equatable(Elem e) {
    return e == Elem::Byte || e == Elem::Char || e == Elem::Int16 || e == Elem::UInt16 ||
           e == Elem::Int32 || e == Elem::UInt32 || e == Elem::NUInt;
}

enum class Service : uint8_t {
    None,
    FastAllocate,
    StringCtorSpan,
    SpanHelpersMemmove,
    BulkMoveWithWriteBarrier,
    UnsafeAdd,
    UnsafeAddByteOffset,
    UnsafeAs,
    UnsafeAsRef,
    UnsafeReadUnaligned,
    UnsafeAreSame,
    MemoryMarshalGetRef,
    MemoryMarshalGetArrayRef,
    IsRefOrContainsRef,
    IsBitwiseEquatable,
    NotHardwareAccelerated,
    ArrayPoolShared,
    ArrayPoolRent,
    ArrayPoolReturn,
    TypeEquality,
    TypeInequality,
    TypeIsValueType,
    ObjectGetType,
    SrGetResource,
    SrFormat2,
    SrFormat3,
    ExArgNullCtor1,
    ExArgCtor2,
    ExArgRangeCtor0,
    ExArgRangeCtor1,
    ExArgRangeCtor2,
    ExArgRangeCtor3,
    ExOomCtor1,
    ExIndexRangeCtor0,
    ExPlatformNotSupportedCtor0,
    UnreachableVector,
};

enum class FieldKind : uint8_t {
    None,
    StringLength,
    StringFirstChar,
    StringEmpty,
    SpanRef,
    SpanLen,
    VlbArray,
    VlbPos,
    VlbSpan,
    ProbMapWord,
    TypeHandleField,
    RuntimeHandleField,
    RuntimeTypeHandleField,
    IntPtrZero,
    EmptyArrayValue,
    BitConverterLittleEndian,
    CoreRvaBytes,
};

struct RvaField {
    uint32_t offset = 0;
    uint32_t size = 0;
};

struct Step {
    int32_t callee = -1;       // index into Graph::bodies, or -1
    Service service = Service::None;
    const Method* service_method = nullptr;
    Elem elem = Elem::None;    // resolved generic element for service / opcode
    uint32_t aux = 0;          // extra tag: field index, word index, rva idx, type tag
    FieldKind field = FieldKind::None;
    std::u16string literal;
};

enum class LocalKind : uint8_t {
    Scalar, ValueListBuilder, ProbMap, Span, TypeHandle, RuntimeHandle
};

struct Body {
    Function function;
    Elem elem = Elem::None;
    bool is_ctor = false;
    bool returns_void = false;
    uint32_t param_count = 0;
    std::vector<LocalKind> local_kinds;
    std::vector<Step> steps;
};

// Inspect a CoreLib signature blob reader (minimal self-contained helper).
static uint32_t enclosing_typedef(const metadata::Tables& t, uint32_t row) {
    uint32_t lo = 1, hi = t.count(41);
    while (lo <= hi) {
        const uint32_t mid = lo + (hi - lo) / 2;
        const uint32_t nested = t.get(41, mid, 0);
        if (nested == row) return t.get(41, mid, 1);
        if (nested < row) lo = mid + 1;
        else hi = mid - 1;
    }
    return 0;
}

static std::string full_typedef_name(const Module& core, uint32_t tok, uint32_t depth = 0) {
    if ((tok >> 24) != 2 || depth > 8) return {};
    const auto row = tok & mask;
    const auto& t = core.tables;
    if (!row || row > t.count(2)) return {};
    const auto name = std::string(t.string(t.get(2, row, 1)));
    if (const uint32_t enc = enclosing_typedef(t, row)) {
        return full_typedef_name(core, 0x02000000u | enc, depth + 1) + "+" + name;
    }
    const auto ns = t.string(t.get(2, row, 2));
    return ns.empty() ? name : std::string(ns) + "." + name;
}

class SigReader final {
public:
    SigReader(const Module& mod, metadata::FileRange range)
        : mod_(mod), data_(mod.image.bytes.data() + range.offset), size_(range.size) {}

    bool eof() const { return pos_ >= size_; }
    uint8_t byte() {
        require(pos_ < size_, "truncated CoreLib signature");
        return data_[pos_++];
    }
    uint32_t compressed() {
        const uint8_t first = byte();
        if ((first & 0x80u) == 0) return first;
        if ((first & 0xc0u) == 0x80u) return ((static_cast<uint32_t>(first & 0x3fu) << 8) | byte());
        require((first & 0xe0u) == 0xc0u, "invalid compressed signature uint");
        const uint32_t b1 = byte(), b2 = byte(), b3 = byte();
        return (static_cast<uint32_t>(first & 0x1fu) << 24) | (b1 << 16) | (b2 << 8) | b3;
    }
    uint32_t type_def_or_ref() {
        const auto coded = compressed();
        const auto tag = coded & 3u;
        const auto rid = coded >> 2;
        require(rid != 0, "null TypeDefOrRef in CoreLib signature");
        if (tag == 0) return 0x02000000u | rid;
        if (tag == 1) return 0x01000000u | rid;
        if (tag == 2) return 0x1b000000u | rid;
        throw metadata::ParseError{5, 0, "invalid TypeDefOrRef tag"};
    }
    std::string type_name(uint32_t tok) const {
        return full_typedef_name(mod_, tok);
    }
    Elem read_elem(Elem type_arg, Elem method_arg) {
        const uint8_t tag = byte();
        switch (tag) {
        case 0x03: return Elem::Char;
        case 0x05: return Elem::Byte;
        case 0x06: return Elem::Int16;
        case 0x07: return Elem::UInt16;
        case 0x08: return Elem::Int32;
        case 0x09: return Elem::UInt32;
        case 0x0e: return Elem::String;
        case 0x18: case 0x19: return Elem::NUInt;
        case 0x13: {
            const auto idx = compressed();
            require(idx == 0 && type_arg != Elem::None, "unbound CoreLib !0");
            return type_arg;
        }
        case 0x1e: {
            const auto idx = compressed();
            if (idx == 0) {
                require(method_arg != Elem::None, "unbound CoreLib !!0");
                return method_arg;
            }
            if (idx == 1 && method_arg == Elem::Int16) return Elem::DontNegateInt16;
            throw metadata::ParseError{5, 0, "unbound CoreLib !!1"};
        }
        case 0x11: case 0x12: {
            const auto tok = type_def_or_ref();
            const auto full = type_name(tok);
            if (full == "System.Buffers.ProbabilisticMap") return Elem::ProbMap;
            return Elem::None;
        }
        case 0x15: {
            const uint8_t kind = byte();
            require(kind == 0x11 || kind == 0x12, "invalid genericinst kind");
            const auto tok = type_def_or_ref();
            const auto arity = compressed();
            const auto full = type_name(tok);
            Elem inner = Elem::None;
            for (uint32_t i = 0; i < arity; ++i) {
                const auto e = read_elem(type_arg, method_arg);
                if (i == 0) inner = e;
            }
            if (full == "System.SpanHelpers+DontNegate`1" && inner == Elem::Int16) return Elem::DontNegateInt16;
            return inner;
        }
        case 0x10: // BYREF
        case 0x1d: // SZARRAY
        case 0x0f: // PTR
            return read_elem(type_arg, method_arg);
        case 0x1f: case 0x20: // CMOD_OPT / CMOD_REQD
            (void)type_def_or_ref();
            return read_elem(type_arg, method_arg);
        default:
            return Elem::None;
        }
    }
    void skip_type() {
        const uint8_t tag = byte();
        switch (tag) {
        case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07:
        case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x0e:
        case 0x16: case 0x18: case 0x19: case 0x1c:
            return;
        case 0x0f: case 0x10: case 0x1d: case 0x45:
            skip_type();
            return;
        case 0x11: case 0x12:
            (void)type_def_or_ref();
            return;
        case 0x13: case 0x1e:
            (void)compressed();
            return;
        case 0x15: {
            const uint8_t k = byte();
            require(k == 0x11 || k == 0x12, "invalid genericinst in skip");
            (void)type_def_or_ref();
            const auto n = compressed();
            for (uint32_t i = 0; i < n; ++i) skip_type();
            return;
        }
        case 0x1f: case 0x20:
            (void)type_def_or_ref();
            skip_type();
            return;
        default:
            throw metadata::ParseError{5, 0, "unsupported type tag in CoreLib signature"};
        }
    }

private:
    const Module& mod_;
    const uint8_t* data_;
    size_t size_;
    size_t pos_ = 0;
};

static bool sig_is_void_return(const Module& core, const Method& m) {
    const auto range = core.tables.blob(core.tables.get(6, m.token & mask, 4));
    SigReader sr(core, range);
    const uint8_t cc = sr.byte();
    if (cc & 0x10u) (void)sr.compressed();
    (void)sr.compressed();
    const uint8_t ret = sr.byte();
    return ret == 0x01;
}

struct GraphData {
    const Module* core = nullptr;
    std::unique_ptr<LinkedByteMove> byte_move;
    std::vector<Body> bodies;
    std::map<std::pair<uint32_t, Elem>, int32_t> index;
    std::vector<RvaField> rva_fields;
    std::map<uint32_t, uint32_t> rva_index;
    std::map<std::string, uint32_t> types;
    int32_t root = -1;
    bool returns_array = false;
    bool is_instance = false;
    uint32_t param_count = 0;
    size_t bytes = 0;
};

}  // namespace string_ops_il

struct LinkedStringOps::Graph final : string_ops_il::GraphData {
    explicit Graph(const Module& module, uint32_t declaration) {
        core = &module;
        using namespace string_ops_il;
        require(linked_core_module(module), "string ops require System.Private.CoreLib");
        const auto& t = module.tables;
        for (uint32_t row = 1; row <= t.count(2); ++row) {
            const uint32_t tok = 0x02000000u | row;
            const auto full = full_typedef_name(module, tok);
            if (!full.empty()) types[full] = tok;
        }
        const uint32_t str_tok = find_type("System.String");
        require(t.get(2, str_tok & mask, 0) == 0x102101 && module.classes.at(str_tok).sealed,
                "invalid CoreLib System.String");
        require((declaration >> 24) == 6 && (declaration & mask) <= module.image.methods.size(),
                "invalid string op MethodDef");
        const auto& root_method = module.image.methods[(declaration & mask) - 1];
        require(module.owners.at(declaration) == str_tok && root_method.type == "System.String" &&
                !root_method.impl_flags && !root_method.has_sections && root_method.rva && root_method.il_size,
                "invalid string op root declaration");
        if (root_method.name == "Split") {
            require(root_method.flags == 0x86 && root_method.calling_convention == 0x20, "invalid Split flags");
            returns_array = true;
            is_instance = true;
        } else if (root_method.name == "Join" || root_method.name == "Concat") {
            require(root_method.flags == 0x96 && root_method.calling_convention == 0x00, "invalid Join/Concat flags");
            returns_array = false;
            is_instance = false;
        } else {
            throw metadata::ParseError{5, 0, "unsupported string op root name"};
        }
        param_count = root_method.parameter_count;

        // Bind SpanHelpers::Memmove(ref byte, ref byte, nuint) through LinkedByteMove.
        const uint32_t sh_tok = find_type("System.SpanHelpers");
        const Method* memmove_method = find_method_sig(sh_tok, "Memmove", {0, 3, 1, 0x10, 5, 0x10, 5, 0x19});
        require(memmove_method != nullptr, "missing SpanHelpers.Memmove");
        byte_move = std::make_unique<LinkedByteMove>(module, *memmove_method);
        bytes += byte_move->bytes();

        root = compile(declaration, Elem::None);
        require(root == 0, "invalid string op root index");
    }

    uint32_t find_type(const char* name) const {
        const auto it = types.find(name);
        string_ops_il::require(it != types.end(), "missing CoreLib type for string ops");
        return it->second;
    }

    const Method* find_method_sig(uint32_t type_tok, std::string_view name,
                                  const std::vector<uint8_t>& expected_sig) const {
        using namespace string_ops_il;
        const auto& t = core->tables;
        const auto row = type_tok & mask;
        const auto start = t.get(2, row, 5);
        const auto end = row < t.count(2) ? t.get(2, row + 1, 5) : t.count(6) + 1;
        for (uint32_t m = start; m < end; ++m) {
            const auto& cand = core->image.methods.at(m - 1);
            if (cand.name != name) continue;
            const auto blob = t.blob(t.get(6, m, 4));
            if (blob.size == expected_sig.size() &&
                std::memcmp(core->image.bytes.data() + blob.offset, expected_sig.data(), blob.size) == 0)
                return &cand;
        }
        return nullptr;
    }

    const Method* find_method_by_memberref(uint32_t type_tok, uint32_t member_ref_row) const {
        using namespace string_ops_il;
        const auto& t = core->tables;
        const auto name = t.string(t.get(10, member_ref_row, 1));
        const auto sig_blob = t.blob(t.get(10, member_ref_row, 2));
        const auto row = type_tok & mask;
        const auto start = t.get(2, row, 5);
        const auto end = row < t.count(2) ? t.get(2, row + 1, 5) : t.count(6) + 1;
        const Method* exact = nullptr;
        const Method* fallback = nullptr;
        SigReader ref_sr(*core, sig_blob);
        const uint8_t ref_cc = ref_sr.byte();
        const uint32_t ref_ga = (ref_cc & 0x10u) ? ref_sr.compressed() : 0u;
        const uint32_t ref_pc = ref_sr.compressed();
        for (uint32_t m = start; m < end; ++m) {
            const auto& cand = core->image.methods.at(m - 1);
            if (cand.name != name || cand.parameter_count != ref_pc) continue;
            const auto cand_blob = t.blob(t.get(6, m, 4));
            if (cand_blob.size == sig_blob.size &&
                std::memcmp(core->image.bytes.data() + cand_blob.offset,
                            core->image.bytes.data() + sig_blob.offset, sig_blob.size) == 0) {
                exact = &cand;
                break;
            }
            SigReader cs(*core, cand_blob);
            const uint8_t cc = cs.byte();
            const uint32_t ga = (cc & 0x10u) ? cs.compressed() : 0u;
            const uint32_t pc = cs.compressed();
            if ((cc & 0x20u) == (ref_cc & 0x20u) && ga == ref_ga && pc == ref_pc) {
                // Disambiguate constructors & Slice/Return overloads by matching first param tag when needed.
                const uint8_t c_ret = cs.byte();
                SigReader rs2(*core, sig_blob);
                (void)rs2.byte();
                if (ref_cc & 0x10u) (void)rs2.compressed();
                (void)rs2.compressed();
                const uint8_t r_ret = rs2.byte();
                if (c_ret == r_ret || c_ret == 0x13 || c_ret == 0x1e || c_ret == 0x1f || r_ret == 0x1f ||
                    c_ret == 0x15 || r_ret == 0x15) {
                    if (ref_pc == 0) { fallback = &cand; continue; }
                    // Re-skip return type and compare param tags.
                    SigReader c2(*core, cand_blob), r2(*core, sig_blob);
                    const uint8_t cc2 = c2.byte(); if (cc2 & 0x10u) (void)c2.compressed(); (void)c2.compressed(); c2.skip_type();
                    const uint8_t rc2 = r2.byte(); if (rc2 & 0x10u) (void)r2.compressed(); (void)r2.compressed(); r2.skip_type();
                    bool match = true;
                    for (uint32_t p = 0; p < ref_pc; ++p) {
                        const uint8_t ct = c2.byte();
                        const uint8_t rt = r2.byte();
                        // Re-read cleanly via tags: match Void*, T[], T&, Span<T>, Int32, Boolean
                        const auto norm = [](uint8_t x) -> uint8_t {
                            if (x == 0x13 || x == 0x1e) return 0xfe;
                            return x;
                        };
                        if (norm(ct) != norm(rt) && ct != 0x13 && ct != 0x1e && rt != 0x13 && rt != 0x1e) {
                            match = false;
                            break;
                        }
                        // Advance remaining bytes of this param.
                        auto skip_tail = [&](SigReader& s, uint8_t first_tag) {
                            if (first_tag == 0x0f || first_tag == 0x10 || first_tag == 0x1d || first_tag == 0x45) s.skip_type();
                            else if (first_tag == 0x11 || first_tag == 0x12) (void)s.type_def_or_ref();
                            else if (first_tag == 0x13 || first_tag == 0x1e) (void)s.compressed();
                            else if (first_tag == 0x15) {
                                (void)s.byte(); (void)s.type_def_or_ref();
                                const auto ar = s.compressed();
                                for (uint32_t k = 0; k < ar; ++k) s.skip_type();
                            } else if (first_tag == 0x1f || first_tag == 0x20) {
                                (void)s.type_def_or_ref(); s.skip_type();
                            }
                        };
                        skip_tail(c2, ct);
                        skip_tail(r2, rt);
                    }
                    if (match) fallback = &cand;
                }
            }
        }
        return exact ? exact : fallback;
    }

    uint32_t register_rva_field(uint32_t field_tok, uint32_t approx_max = 65536) {
        using namespace string_ops_il;
        const auto it = rva_index.find(field_tok);
        if (it != rva_index.end()) return it->second;
        const auto& t = core->tables;
        const auto rid = field_tok & mask;
        require((field_tok >> 24) == 4 && rid && rid <= t.count(4) && (t.get(4, rid, 0) & 0x0100u),
                "missing HasFieldRVA on CoreLib table field");
        uint32_t rva = 0;
        uint32_t rva_row = 0;
        for (uint32_t row = 1; row <= t.count(29); ++row) {
            if (t.get(29, row, 1) == rid) {
                rva = t.get(29, row, 0);
                rva_row = row;
                break;
            }
        }
        require(rva != 0, "missing FieldRVA row");
        const auto mapped = core->pe.map_payload_rva(rva, t.offset(29, rva_row, 0), "CoreLib FieldRVA");
        require(mapped.size > 0 && mapped.offset < core->image.bytes.size(), "CoreLib FieldRVA outside image");
        const auto avail = static_cast<uint32_t>(std::min<size_t>(mapped.size, approx_max));
        const auto id = static_cast<uint32_t>(rva_fields.size());
        rva_fields.push_back({static_cast<uint32_t>(mapped.offset), avail});
        rva_index[field_tok] = id;
        return id;
    }

    std::pair<string_ops_il::FieldKind, uint32_t> resolve_field(uint32_t tok) {
        using namespace string_ops_il;
        const auto& t = core->tables;
        std::string owner_name;
        std::string field_name;
        if ((tok >> 24) == 4) {
            const auto rid = tok & mask;
            require(rid && rid <= t.count(4), "invalid CoreLib FieldDef");
            field_name = std::string(t.string(t.get(4, rid, 1)));
            // Find owning TypeDef via binary search / scan of FieldList.
            uint32_t owner_row = 1;
            for (uint32_t r = 1; r <= t.count(2); ++r) {
                const auto f = t.get(2, r, 4);
                if (f <= rid) owner_row = r;
                else break;
            }
            owner_name = full_typedef_name(*core, 0x02000000u | owner_row);
            if (t.get(4, rid, 0) & 0x0100u) {
                return {FieldKind::CoreRvaBytes, register_rva_field(tok)};
            }
        } else if ((tok >> 24) == 10) {
            const auto rid = tok & mask;
            require(rid && rid <= t.count(10), "invalid CoreLib MemberRef field");
            field_name = std::string(t.string(t.get(10, rid, 1)));
            const auto parent = t.get(10, rid, 0);
            if ((parent & 7u) == 4u) {
                const auto spec_blob = t.blob(t.get(27, parent >> 3, 0));
                SigReader sr(*core, spec_blob);
                require(sr.byte() == 0x15, "expected genericinst field owner");
                const uint8_t k = sr.byte();
                require(k == 0x11 || k == 0x12, "invalid genericinst field kind");
                owner_name = full_typedef_name(*core, sr.type_def_or_ref());
            } else if ((parent & 7u) == 0u) {
                owner_name = full_typedef_name(*core, 0x02000000u | (parent >> 3));
            }
        } else {
            throw metadata::ParseError{5, 0, "unsupported field token in string ops"};
        }
        if (owner_name == "System.String") {
            if (field_name == "_stringLength") return {FieldKind::StringLength, 0};
            if (field_name == "_firstChar") return {FieldKind::StringFirstChar, 0};
            if (field_name == "Empty") return {FieldKind::StringEmpty, 0};
        }
        if (owner_name == "System.ReadOnlySpan`1" || owner_name == "System.Span`1") {
            if (field_name == "_reference") return {FieldKind::SpanRef, 0};
            if (field_name == "_length") return {FieldKind::SpanLen, 0};
        }
        if (owner_name == "System.Collections.Generic.ValueListBuilder`1") {
            if (field_name == "_arrayFromPool") return {FieldKind::VlbArray, 0};
            if (field_name == "_pos") return {FieldKind::VlbPos, 0};
            if (field_name == "_span") return {FieldKind::VlbSpan, 0};
        }
        if (owner_name == "System.Buffers.ProbabilisticMap" && field_name.size() == 3 &&
            field_name[0] == '_' && field_name[1] == 'e' && field_name[2] >= '0' && field_name[2] <= '7') {
            return {FieldKind::ProbMapWord, static_cast<uint32_t>(field_name[2] - '0')};
        }
        if (owner_name == "System.RuntimeTypeHandle" && field_name == "m_type")
            return {FieldKind::RuntimeHandleField, 0};
        if (owner_name == "System.RuntimeType" && field_name == "m_handle")
            return {FieldKind::RuntimeTypeHandleField, 0};
        if (owner_name == "System.IntPtr" && field_name == "Zero")
            return {FieldKind::IntPtrZero, 0};
        if (owner_name == "System.Runtime.CompilerServices.TypeHandle" && field_name == "m_asTAddr")
            return {FieldKind::TypeHandleField, 0};
        if ((owner_name == "EmptyArray`1" || owner_name == "System.Array+EmptyArray`1") && field_name == "Value")
            return {FieldKind::EmptyArrayValue, 0};
        if (owner_name == "System.BitConverter" && field_name == "IsLittleEndian")
            return {FieldKind::BitConverterLittleEndian, 0};
        throw metadata::ParseError{5, 0, "unsupported CoreLib field in string ops"};
    }

    std::vector<string_ops_il::LocalKind> parse_locals(const Method& m) const {
        using namespace string_ops_il;
        std::vector<LocalKind> kinds;
        if (!m.local_signature) return kinds;
        const auto& t = core->tables;
        require((m.local_signature >> 24) == 17, "invalid local signature token");
        const auto blob = t.blob(t.get(17, m.local_signature & mask, 0));
        SigReader sr(*core, blob);
        require(sr.byte() == 7, "invalid local signature header");
        const auto count = sr.compressed();
        require(count == m.local_count && count <= max_locals, "invalid local variable count");
        kinds.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            const uint8_t tag = sr.byte();
            if (tag == 0x11) {
                const auto full = full_typedef_name(*core, sr.type_def_or_ref());
                if (full == "System.Buffers.ProbabilisticMap") kinds.push_back(LocalKind::ProbMap);
                else if (full == "System.Runtime.CompilerServices.TypeHandle") kinds.push_back(LocalKind::TypeHandle);
                else if (full == "System.RuntimeTypeHandle") kinds.push_back(LocalKind::RuntimeHandle);
                else kinds.push_back(LocalKind::Scalar);
            } else if (tag == 0x15) {
                const uint8_t k = sr.byte();
                require(k == 0x11 || k == 0x12, "invalid generic local kind");
                const auto full = full_typedef_name(*core, sr.type_def_or_ref());
                const auto ar = sr.compressed();
                for (uint32_t a = 0; a < ar; ++a) sr.skip_type();
                if (full == "System.Collections.Generic.ValueListBuilder`1")
                    kinds.push_back(LocalKind::ValueListBuilder);
                else if (full == "System.ReadOnlySpan`1" || full == "System.Span`1")
                    kinds.push_back(LocalKind::Span);
                else
                    kinds.push_back(LocalKind::Scalar);
            } else {
                // Skip remainder of non-struct local type.
                if (tag == 0x0f || tag == 0x10 || tag == 0x1d || tag == 0x45) sr.skip_type();
                else if (tag == 0x12) (void)sr.type_def_or_ref();
                else if (tag == 0x13 || tag == 0x1e) (void)sr.compressed();
                else if (tag == 0x1f || tag == 0x20) { (void)sr.type_def_or_ref(); sr.skip_type(); }
                kinds.push_back(LocalKind::Scalar);
            }
        }
        return kinds;
    }

    int32_t compile(uint32_t method_tok, string_ops_il::Elem elem) {
        using namespace string_ops_il;
        const auto key = std::make_pair(method_tok, elem);
        if (const auto it = index.find(key); it != index.end()) return it->second;
        require(bodies.size() < max_bodies, "string ops compiled method limit");
        require((method_tok >> 24) == 6 && (method_tok & mask) <= core->image.methods.size(),
                "invalid CoreLib MethodDef");
        const auto& m = core->image.methods[(method_tok & mask) - 1];
        const auto& t = core->tables;
        const auto header = core->pe.method_body(m.rva, t.offset(6, m.token & mask, 0),
                                                 {t.count(1), t.count(2), t.count(27)});
        require(m.rva && m.il_size && m.il_size <= 2048 && !m.has_sections && !header.has_sections &&
                header.il.offset == m.il_offset && header.il.size == m.il_size &&
                header.max_stack == m.max_stack && m.max_stack <= max_stack,
                "invalid CoreLib method body for string ops");

        const auto id = static_cast<int32_t>(bodies.size());
        index.emplace(key, id);
        bodies.emplace_back();
        {
            auto& b = bodies[id];
            b.elem = elem;
            b.is_ctor = (m.name == ".ctor");
            b.returns_void = sig_is_void_return(*core, m);
            b.param_count = m.parameter_count + ((m.flags & 0x10u) ? 0u : 1u);
            require(b.param_count <= max_args, "string ops parameter limit");
            b.local_kinds = parse_locals(m);
            b.function.method = &m;
            b.function.owner = core->owners.at(method_tok);
            b.function.origin = &core->image;
            decode(*core, b.function);
            require(!b.function.code.empty(), "empty CoreLib method body");
            bytes += m.il_size;
        }

        // Pre-resolve and statically validate every instruction in bodies[id].
        const size_t ncode = bodies[id].function.code.size();
        std::vector<Step> steps(ncode);
        for (size_t i = 0; i < ncode; ++i) {
            const auto ins = bodies[id].function.code[i];
            require(!ins.tail && !ins.read_only && !ins.is_volatile && !ins.alignment,
                    "unsupported instruction prefix in string ops");
            auto& st = steps[i];
            const auto op = ins.op;
            if (op == 0x00) {
                throw metadata::ParseError{5, ins.il, "unexpected nop in CoreLib string ops"};
            }
            if ((op >= 0x02 && op <= 0x14) || (op >= 0x15 && op <= 0x20) || op == 0x25 || op == 0x26 ||
                op == 0x2a || (op >= 0x58 && op <= 0x64) || op == 0x66 || op == 0x67 || op == 0x68 ||
                op == 0x69 || op == 0x6a || op == 0x6d || op == 0x6e || op == 0xd2 || op == 0xd3 ||
                op == 0xd6 || op == 0xe0 ||
                op == 0x47 || op == 0x49 || op == 0x4a || op == 0x4b || op == 0x50 || op == 0x52 ||
                op == 0x53 || op == 0x54 || op == 0x51 || op == 0x7a || op == 0x8e || op == 0x9a ||
                op == 0xa2 || op == 0xd1 || op == 0xfe01 || op == 0xfe02 || op == 0xfe03 ||
                op == 0xfe04 || op == 0xfe05 || op == 0xfe09 || op == 0xfe0a || op == 0xfe0b ||
                op == 0xfe0c || op == 0xfe0d || op == 0xfe0e || op == 0xfe0f) {
                continue;
            }
            if ((op >= 0x2b && op <= 0x44)) {
                require(ins.target < ncode, "branch target out of range");
                continue;
            }
            if (op == 0x45) {
                for (const auto tgt : ins.targets) require(tgt < ncode, "switch target out of range");
                continue;
            }
            if (op == 0x72) {
                st.literal = metadata::UserStringHeap(core->pe).read_with_control_flags(ins.operand, ins.il, 0x10000u);
                continue;
            }
            if (op == 0x7b || op == 0x7c || op == 0x7d || op == 0x7e || op == 0x7f) {
                const auto [fk, aux] = resolve_field(ins.operand);
                st.field = fk;
                st.aux = aux;
                continue;
            }
            if (op == 0x8d) { // newarr
                if ((ins.operand >> 24) == 2 && full_typedef_name(*core, ins.operand) == "System.String") {
                    st.elem = Elem::String;
                } else if ((ins.operand >> 24) == 27) {
                    const auto blob = t.blob(t.get(27, ins.operand & mask, 0));
                    if (op == 0xd0 && blob.size > 0 && core->image.bytes[blob.offset] == 0x1d)
                        st.aux = 1;
                    SigReader sr(*core, blob);
                    st.elem = sr.read_elem(elem, elem);
                } else {
                    throw metadata::ParseError{5, ins.il, "unsupported newarr element in string ops"};
                }
                continue;
            }
            if (op == 0xfe1c || op == 0xfe15 || op == 0x71 || op == 0x81 || op == 0x8c || op == 0xd0) {
                // sizeof / initobj / ldobj / stobj / box / ldtoken
                if ((ins.operand >> 24) == 2) {
                    const auto full = full_typedef_name(*core, ins.operand);
                    if (full == "System.Char") st.elem = Elem::Char;
                    else if (full == "System.String") st.elem = Elem::String;
                    else if (full == "System.Int32") st.elem = Elem::Int32;
                    else if (full == "System.Int16") st.elem = Elem::Int16;
                    else if (full == "System.Byte") st.elem = Elem::Byte;
                    else st.elem = Elem::None;
                } else if ((ins.operand >> 24) == 27) {
                    const auto blob = t.blob(t.get(27, ins.operand & mask, 0));
                    if (op == 0xd0 && blob.size > 0 && core->image.bytes[blob.offset] == 0x1d)
                        st.aux = 1;
                    SigReader sr(*core, blob);
                    st.elem = sr.read_elem(elem, elem);
                }
                continue;
            }
            if (op == 0x28 || op == 0x6f || op == 0x73) {
                resolve_call(ins, elem, st);
                continue;
            }
            throw metadata::ParseError{5, ins.il, "unsupported opcode in CoreLib string ops"};
        }
        bodies[id].steps = std::move(steps);
        return id;
    }

    void resolve_call(const Instruction& ins, string_ops_il::Elem caller_elem, string_ops_il::Step& st) {
        using namespace string_ops_il;
        const auto& t = core->tables;
        const uint32_t tok = ins.operand;
        const Method* target_method = nullptr;
        Elem target_elem = caller_elem;
        std::string owner_name;

        if ((tok >> 24) == 6) {
            const auto rid = tok & mask;
            require(rid && rid <= core->image.methods.size(), "invalid MethodDef call");
            target_method = &core->image.methods[rid - 1];
            owner_name = target_method->type;
            target_elem = Elem::None;
        } else if ((tok >> 24) == 10) {
            const auto rid = tok & mask;
            require(rid && rid <= t.count(10), "invalid MemberRef call");
            const auto parent = t.get(10, rid, 0);
            uint32_t owner_tok = 0;
            if ((parent & 7u) == 4u) {
                SigReader sr(*core, t.blob(t.get(27, parent >> 3, 0)));
                require(sr.byte() == 0x15, "expected genericinst call owner");
                const uint8_t k = sr.byte();
                require(k == 0x11 || k == 0x12, "invalid genericinst call kind");
                owner_tok = sr.type_def_or_ref();
                const auto ar = sr.compressed();
                Elem arg0 = Elem::None;
                for (uint32_t a = 0; a < ar; ++a) {
                    const auto e = sr.read_elem(caller_elem, caller_elem);
                    if (a == 0) arg0 = e;
                }
                owner_name = full_typedef_name(*core, owner_tok);
                target_elem = arg0;
            } else if ((parent & 7u) == 0u) {
                owner_tok = 0x02000000u | (parent >> 3);
                owner_name = full_typedef_name(*core, owner_tok);
                target_elem = Elem::None;
            } else {
                throw metadata::ParseError{5, ins.il, "unsupported MemberRef parent in string ops"};
            }
            // Handle constrained calls on generic/interface types before MethodDef lookup!
            if (ins.constraint) {
                const auto cname = t.string(t.get(10, rid, 1));
                Elem con_elem = caller_elem;
                if ((ins.constraint >> 24) == 27) {
                    SigReader csr(*core, t.blob(t.get(27, ins.constraint & mask, 0)));
                    con_elem = csr.read_elem(caller_elem, caller_elem);
                }
                if (owner_name == "System.Numerics.INumberBase`1" && cname == "IsNegative" && con_elem == Elem::Int32) {
                    target_method = find_method_sig(find_type("System.Int32"), "IsNegative", {0, 1, 2, 8});
                    owner_name = "System.Int32";
                    target_elem = Elem::None;
                } else if (owner_name == "System.IComparable`1" && cname == "CompareTo" && con_elem == Elem::Int32) {
                    target_method = find_method_sig(find_type("System.Int32"), "CompareTo", {0x20, 1, 8, 8});
                    owner_name = "System.Int32";
                    target_elem = Elem::None;
                } else if (owner_name == "System.Numerics.IEqualityOperators`3" && cname == "op_Equality" && con_elem == Elem::Int16) {
                    target_method = find_method_sig(
                        find_type("System.Int16"),
                        "System.Numerics.IEqualityOperators<System.Int16,System.Int16,System.Boolean>.op_Equality",
                        {0, 2, 2, 6, 6});
                    owner_name = "System.Int16";
                    target_elem = Elem::None;
                } else if (owner_name == "System.SpanHelpers+INegator`1" && cname == "NegateIfNeeded" &&
                           con_elem == Elem::DontNegateInt16) {
                    const auto msig = t.blob(t.get(10, rid, 2));
                    const uint8_t bool_sig[] = {0, 1, 2, 2};
                    if (msig.size == sizeof(bool_sig) &&
                        std::memcmp(core->image.bytes.data() + msig.offset, bool_sig, sizeof(bool_sig)) == 0) {
                        target_method = find_method_sig(find_type("System.SpanHelpers+DontNegate`1"),
                                                        "NegateIfNeeded", {0, 1, 2, 2});
                        owner_name = "System.SpanHelpers+DontNegate`1";
                        target_elem = Elem::Int16;
                    }
                }
            }
            if (!target_method) {
                target_method = find_method_by_memberref(owner_tok, rid);
            }
        } else if ((tok >> 24) == 43) {
            const auto rid = tok & mask;
            require(rid && rid <= t.count(43), "invalid MethodSpec call");
            const auto coded = t.get(43, rid, 0);
            if ((coded & 1u) == 1u) {
                const uint32_t mrid = coded >> 1;
                require(mrid && mrid <= t.count(10), "invalid MemberRef MethodSpec");
                const auto parent = t.get(10, mrid, 0);
                uint32_t owner_tok = 0;
                if ((parent & 7u) == 4u) {
                    SigReader psr(*core, t.blob(t.get(27, parent >> 3, 0)));
                    require(psr.byte() == 0x15, "expected genericinst MethodSpec owner");
                    const uint8_t k = psr.byte();
                    require(k == 0x11 || k == 0x12, "invalid genericinst MethodSpec kind");
                    owner_tok = psr.type_def_or_ref();
                } else if ((parent & 7u) == 0u) {
                    owner_tok = 0x02000000u | (parent >> 3);
                }
                owner_name = full_typedef_name(*core, owner_tok);
                target_method = find_method_by_memberref(owner_tok, mrid);
                target_elem = Elem::None;
            } else {
                const uint32_t mtok = 0x06000000u | (coded >> 1);
                require((mtok & mask) <= core->image.methods.size(), "invalid MethodSpec target");
                target_method = &core->image.methods[(mtok & mask) - 1];
                owner_name = target_method->type;
                SigReader sr(*core, t.blob(t.get(43, rid, 1)));
                require(sr.byte() == 10, "invalid MethodSpec sig");
                const auto ar = sr.compressed();
                Elem arg0 = Elem::None;
                for (uint32_t a = 0; a < ar; ++a) {
                    const auto e = sr.read_elem(caller_elem, caller_elem);
                    if (a == 0) arg0 = e;
                }
                target_elem = arg0;
            }
        } else {
            throw metadata::ParseError{5, ins.il, "unsupported call token in string ops"};
        }

        // Constrained Object::ToString() on ReadOnlySpan<char> -> ReadOnlySpan`1::ToString()!
        if (ins.constraint && target_method && target_method->type == "System.Object" &&
            target_method->name == "ToString") {
            require((ins.constraint >> 24) == 27, "expected ReadOnlySpan constraint on ToString");
            SigReader csr(*core, t.blob(t.get(27, ins.constraint & mask, 0)));
            require(csr.byte() == 0x15 && csr.byte() == 0x11, "expected generic struct constraint");
            const auto ctok = csr.type_def_or_ref();
            require(full_typedef_name(*core, ctok) == "System.ReadOnlySpan`1", "unexpected constrained ToString");
            require(csr.compressed() == 1, "unexpected ROS arity");
            target_elem = csr.read_elem(caller_elem, caller_elem);
            target_method = find_method_sig(ctok, "ToString", {0x20, 0, 0x0e});
            owner_name = "System.ReadOnlySpan`1";
        }

        // Virtual Type::get_TypeHandle -> RuntimeType::get_TypeHandle
        if (target_method && target_method->type == "System.Type" && target_method->name == "get_TypeHandle") {
            const auto rt_tok = find_type("System.RuntimeType");
            const auto& rtt = core->tables;
            const auto r = rt_tok & mask;
            const auto s = rtt.get(2, r, 5);
            const auto e = r < rtt.count(2) ? rtt.get(2, r + 1, 5) : rtt.count(6) + 1;
            for (uint32_t k = s; k < e; ++k) {
                if (core->image.methods[k - 1].name == "get_TypeHandle") {
                    target_method = &core->image.methods[k - 1];
                    owner_name = target_method->type;
                    break;
                }
            }
        }

        require(target_method != nullptr, "unresolved CoreLib call target in string ops");
        st.service_method = target_method;
        st.elem = target_elem;

        // Classify verified services & intrinsics vs compiled CoreLib IL methods.
        const auto& ty = target_method->type;
        const auto& nm = target_method->name;

        // 1. Hardware vector / ISA dead branches (Vector128/256/512, X86/Arm intrinsics)
        if (ty.rfind("System.Runtime.Intrinsics.", 0) == 0 &&
            (nm == "get_IsHardwareAccelerated" || nm == "get_IsSupported")) {
            st.service = Service::NotHardwareAccelerated;
            return;
        }
        if (ty.rfind("System.Runtime.Intrinsics.", 0) == 0 ||
            ty == "System.Numerics.BitOperations" ||
            ty == "System.SpanHelpers+INegator`1" ||
            (ty == "System.PackedSpanHelpers" && nm != "get_PackedIndexOfIsSupported") ||
            (ty == "System.UInt32" && nm == "TrailingZeroCount") ||
            (ty == "System.Runtime.CompilerServices.Unsafe" &&
             (nm == "IsAddressLessThanOrEqualTo" || nm == "BitCast")) ||
            (ty == "System.SpanHelpers" && nm == "ComputeFirstIndex") ||
            (ty == "System.String" && nm == "MakeSeparatorListVectorized") ||
            (ty == "System.SpanHelpers" && nm == "IndexOf" && target_method->parameter_count == 4 &&
             sig_is_byte_indexof(*target_method)) ||
            (ty == "System.SpanHelpers" && (nm == "IndexOf" || nm == "SequenceEqual") &&
             target_method->parameter_count == 4 && (target_method->calling_convention & 0x10u)) ||
            (ty == "System.SpanHelpers" && nm == "SequenceEqual" && target_method->parameter_count == 3 &&
             (target_method->calling_convention & 0x10u)) ||
            ty == "System.Runtime.CompilerServices.DefaultInterpolatedStringHandler" ||
            (ty == "System.Reflection.MemberInfo" && nm == "get_Name") ||
            (ty == "System.ThrowHelper" &&
             (nm == "ThrowInvalidTypeWithPointersNotSupported" || nm == "ThrowArrayTypeMismatchException"))) {
            st.service = Service::UnreachableVector;
            return;
        }
        // 2. InternalCalls & runtime intrinsics
        if (ty == "System.String" && nm == "FastAllocateString" && target_method->impl_flags == 0x1000) {
            require(!target_method->rva, "FastAllocateString service must be InternalCall");
            st.service = Service::FastAllocate;
            return;
        }
        if (ty == "System.String" && nm == ".ctor" && target_method->impl_flags == 0x1000 &&
            target_method->parameter_count == 1) {
            require(!target_method->rva, "String..ctor(ROS<char>) must be InternalCall");
            st.service = Service::StringCtorSpan;
            return;
        }
        if (ty == "System.SpanHelpers" && nm == "Memmove" && target_method->parameter_count == 3) {
            st.service = Service::SpanHelpersMemmove;
            return;
        }
        if (ty == "System.Buffer" && nm == "BulkMoveWithWriteBarrier") {
            st.service = Service::BulkMoveWithWriteBarrier;
            return;
        }
        if (ty == "System.Runtime.CompilerServices.Unsafe") {
            if (nm == "Add") { st.service = Service::UnsafeAdd; return; }
            if (nm == "AddByteOffset") { st.service = Service::UnsafeAddByteOffset; return; }
            if (nm == "As") { st.service = Service::UnsafeAs; return; }
            if (nm == "AsRef") { st.service = Service::UnsafeAsRef; return; }
            if (nm == "ReadUnaligned") { st.service = Service::UnsafeReadUnaligned; return; }
            if (nm == "AreSame") { st.service = Service::UnsafeAreSame; return; }
        }
        if (ty == "System.Runtime.InteropServices.MemoryMarshal") {
            if (nm == "GetReference") { st.service = Service::MemoryMarshalGetRef; return; }
            if (nm == "GetArrayDataReference") { st.service = Service::MemoryMarshalGetArrayRef; return; }
        }
        if (ty == "System.Runtime.CompilerServices.RuntimeHelpers") {
            if (nm == "IsReferenceOrContainsReferences") { st.service = Service::IsRefOrContainsRef; return; }
            if (nm == "IsBitwiseEquatable") { st.service = Service::IsBitwiseEquatable; return; }
        }
        if (ty == "System.Buffers.ArrayPool`1") {
            if (nm == "get_Shared") { st.service = Service::ArrayPoolShared; return; }
            if (nm == "Rent") { st.service = Service::ArrayPoolRent; return; }
            if (nm == "Return") { st.service = Service::ArrayPoolReturn; return; }
        }
        if (ty == "System.Type") {
            if (nm == "op_Equality") { st.service = Service::TypeEquality; return; }
            if (nm == "op_Inequality") { st.service = Service::TypeInequality; return; }
            if (nm == "get_IsValueType") { st.service = Service::TypeIsValueType; return; }
        }
        if (ty == "System.Object" && nm == "GetType" && target_method->parameter_count == 0) {
            st.service = Service::ObjectGetType; return;
        }
        if (ty == "System.SR") {
            if (nm == "GetResourceString") { st.service = Service::SrGetResource; return; }
            if (nm == "Format" && target_method->parameter_count == 3) { st.service = Service::SrFormat2; return; }
            if (nm == "Format" && target_method->parameter_count == 4) { st.service = Service::SrFormat3; return; }
        }
        // Exception constructors (matching LinkedStringSlice boundary)
        if (nm == ".ctor") {
            if (ty == "System.ArgumentNullException" && target_method->parameter_count == 1) {
                st.service = Service::ExArgNullCtor1; return;
            }
            if (ty == "System.ArgumentException" && target_method->parameter_count == 2) {
                st.service = Service::ExArgCtor2; return;
            }
            if (ty == "System.ArgumentOutOfRangeException") {
                if (target_method->parameter_count == 0) { st.service = Service::ExArgRangeCtor0; return; }
                if (target_method->parameter_count == 1) { st.service = Service::ExArgRangeCtor1; return; }
                if (target_method->parameter_count == 2) { st.service = Service::ExArgRangeCtor2; return; }
                if (target_method->parameter_count == 3) { st.service = Service::ExArgRangeCtor3; return; }
            }
            if (ty == "System.OutOfMemoryException" && target_method->parameter_count == 1) {
                st.service = Service::ExOomCtor1; return;
            }
            if (ty == "System.IndexOutOfRangeException" && target_method->parameter_count == 0) {
                st.service = Service::ExIndexRangeCtor0; return;
            }
            if (ty == "System.PlatformNotSupportedException" && target_method->parameter_count == 0) {
                st.service = Service::ExPlatformNotSupportedCtor0; return;
            }
        }

        // Everything else MUST be a real CoreLib IL method compiled into Graph::bodies!
        require(target_method->rva && target_method->il_size, "unexpected non-IL call in string ops");
        st.callee = compile(target_method->token, target_elem);
    }

    bool sig_is_byte_indexof(const Method& m) const {
        const auto blob = core->tables.blob(core->tables.get(6, m.token & string_ops_il::mask, 4));
        const uint8_t pat[] = {0, 4, 8, 0x10, 5, 8, 0x10, 5, 8};
        return blob.size == sizeof(pat) &&
               std::memcmp(core->image.bytes.data() + blob.offset, pat, sizeof(pat)) == 0;
    }
};

namespace string_ops_il {

struct PendingString {
    std::u16string data;
    std::vector<uint8_t> written;
    uint32_t published_id = 0;
};

enum class BufKind : uint8_t {
    Empty, String, PendingStr, CharArray, CallerCharSpan, StringArray, IntBuf, CoreRva, ProbMap, SingleChar
};

struct SpanVal {
    BufKind buf = BufKind::Empty;
    uint32_t id = 0;
    uint32_t byte_off = 0;
    uint32_t length = 0;
    uint8_t elem_size = 0;
    bool writable = false;
};

struct VlbState {
    uint32_t pool_arr = 0; // IntBuf id (1-based) or 0
    int32_t pos = 0;
    SpanVal span{};
};

struct ExObj {
    const char* type = "System.Exception";
    uint32_t param = 0;
    uint32_t msg = 0;
    uint32_t actual = 0;
    bool has_actual = false;
};

enum class CellKind : uint8_t {
    Void, Int, String, PendingStr, CharArray, StringArray, IntBuf,
    Span, ByRef, FrameSlotRef, VlbRef, ProbMapRef, TypeVal, TypeHandle, RuntimeHandle,
    ArrayPool, BoxInt, Exception
};

struct Cell {
    CellKind kind = CellKind::Void;
    uint64_t u = 0;
    SpanVal span{};
    // For ByRef: buf=span.buf, id=span.id, byte_off=span.byte_off, limit_bytes=span.length, elem_size=span.elem_size, writable=span.writable
    // For FrameSlotRef: u = frame_idx, span.id = slot_idx, span.writable = is_arg
};

struct EvalFrame {
    std::array<Cell, max_args> args{};
    std::array<Cell, max_locals> locals{};
};

class Runner final {
public:
    Runner(const GraphData& g, StringPool& s, Chars& c,
           uint64_t& b, const LinkedStringOps::Trace& t, const LinkedStringOps::Resource& r)
        : graph(g), strings(s), chars(c), budget(b), trace(t), resource(r) {
        empty_str = strings.create(u"");
        frames.reserve(32);
    }

    uint32_t run_root(const std::vector<LinkedStringOps::Input>& inputs, uint32_t depth) {
        std::array<Cell, max_args> args{};
        for (size_t i = 0; i < inputs.size(); ++i) {
            const auto& in = inputs[i];
            Cell c{};
            switch (in.kind) {
            case LinkedStringOps::Input::Kind::Int:
                c.kind = CellKind::Int;
                c.u = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(in.id)));
                break;
            case LinkedStringOps::Input::Kind::String:
                c.kind = CellKind::String; c.u = in.id; break;
            case LinkedStringOps::Input::Kind::CharArray:
                c.kind = CellKind::CharArray; c.u = in.id; break;
            case LinkedStringOps::Input::Kind::StringArray:
                c.kind = CellKind::StringArray; c.u = in.id; break;
            case LinkedStringOps::Input::Kind::CharSpan: {
                const auto sid = static_cast<uint32_t>(caller_spans.size());
                caller_spans.push_back(in.chars);
                c.kind = CellKind::Span;
                c.span = {BufKind::CallerCharSpan, sid, 0, static_cast<uint32_t>(in.chars.size()), 2, false};
                break;
            }
            case LinkedStringOps::Input::Kind::StringSpan:
                c.kind = CellKind::Span;
                c.span = {in.id ? BufKind::StringArray : BufKind::Empty, in.id, in.offset * 8u, in.length, 8, false};
                break;
            }
            args[i] = c;
        }
        const auto res = exec(graph.root, args, depth);
        if (graph.returns_array) {
            require(res.kind == CellKind::StringArray, "invalid Split array result");
            return static_cast<uint32_t>(res.u);
        }
        return materialize_string(res);
    }

private:
    const GraphData& graph;
    StringPool& strings;
    Chars& chars;
    uint64_t& budget;
    const LinkedStringOps::Trace& trace;
    const LinkedStringOps::Resource& resource;
    uint32_t empty_str = 0;
    uint32_t empty_str_arr = 0;
    std::vector<std::u16string_view> caller_spans;
    std::vector<PendingString> pending_strings;
    std::vector<std::vector<int32_t>> int_bufs;
    std::vector<VlbState> vlbs;
    std::vector<std::array<uint32_t, 8>> prob_maps;
    std::vector<ExObj> exceptions;
    std::vector<EvalFrame> frames;

    uint32_t materialize_string(const Cell& c) {
        if (c.kind == CellKind::String) return static_cast<uint32_t>(c.u);
        if (c.kind == CellKind::PendingStr) {
            auto& p = pending_strings.at(static_cast<size_t>(c.u));
            if (p.published_id) return p.published_id;
            for (const uint8_t w : p.written) {
                if (!w) throw StorageError{3, "incomplete string construction"};
            }
            p.published_id = strings.create(p.data);
            return p.published_id;
        }
        throw StorageError{3, "invalid string op result"};
    }

    void emit_throw(const Method& m, const Instruction& ins) const {
        if (!trace) return;
        Instruction fault = ins;
        fault.operand = 0;
        trace(m, fault, m, "throw");
    }

    uint32_t string_len(const Cell& c, const Method& m, const Instruction& ins) {
        if (c.kind == CellKind::String) {
            if (!c.u) {
                emit_throw(m, ins);
                throw LinkedStringOps::Failure{{6, m.token, ins.il, "System.NullReferenceException", &graph.core->image}};
            }
            return static_cast<uint32_t>(strings.text(static_cast<uint32_t>(c.u)).size());
        }
        if (c.kind == CellKind::PendingStr) {
            return static_cast<uint32_t>(pending_strings.at(static_cast<size_t>(c.u)).data.size());
        }
        throw StorageError{3, "invalid string receiver"};
    }

    Cell& slot_ref(const Cell& ref) {
        require(ref.kind == CellKind::FrameSlotRef, "expected frame slot reference");
        auto& f = frames.at(static_cast<size_t>(ref.u));
        return ref.span.writable ? f.args.at(ref.span.id) : f.locals.at(ref.span.id);
    }

    // Resolve read-only byte view of any byte/char/int/probmap/rva buffer.
    std::pair<const uint8_t*, size_t> ro_bytes(const SpanVal& ref) const {
        switch (ref.buf) {
        case BufKind::Empty: return {nullptr, 0};
        case BufKind::String: {
            if (!ref.id) return {nullptr, 0};
            const auto& s = strings.text(ref.id);
            return {reinterpret_cast<const uint8_t*>(s.data()), s.size() * 2};
        }
        case BufKind::PendingStr: {
            const auto& p = pending_strings.at(ref.id);
            return {reinterpret_cast<const uint8_t*>(p.data.data()), p.data.size() * 2};
        }
        case BufKind::CharArray: {
            if (!ref.id) return {nullptr, 0};
            const auto v = chars.array(ref.id);
            return {reinterpret_cast<const uint8_t*>(v.data()), v.size() * 2};
        }
        case BufKind::CallerCharSpan: {
            const auto v = caller_spans.at(ref.id);
            return {reinterpret_cast<const uint8_t*>(v.data()), v.size() * 2};
        }
        case BufKind::IntBuf: {
            const auto& v = int_bufs.at(ref.id);
            return {reinterpret_cast<const uint8_t*>(v.data()), v.size() * 4};
        }
        case BufKind::CoreRva: {
            const auto& rf = graph.rva_fields.at(ref.id);
            return {graph.core->image.bytes.data() + rf.offset, rf.size};
        }
        case BufKind::ProbMap: {
            const auto& pm = prob_maps.at(ref.id);
            return {reinterpret_cast<const uint8_t*>(pm.data()), 32};
        }
        case BufKind::SingleChar: {
            // Byte offset 0..1 reads the 16-bit char from frames[id>>16].args/locals[id&0xff]
            return {nullptr, 2};
        }
        default:
            throw StorageError{3, "unsupported byte buffer in string ops"};
        }
    }

    uint8_t read_u8(const Cell& ref) {
        require(ref.kind == CellKind::ByRef, "expected ByRef for ldind.u1");
        const auto [ptr, sz] = ro_bytes(ref.span);
        if (ref.span.byte_off + 1 > sz) throw StorageError{3, "ByRef byte read out of bounds"};
        return ptr[ref.span.byte_off];
    }

    uint16_t read_u16(const Cell& ref) {
        if (ref.kind == CellKind::FrameSlotRef) {
            return static_cast<uint16_t>(slot_ref(ref).u);
        }
        require(ref.kind == CellKind::ByRef, "expected ByRef for ldind.u2");
        if (ref.span.buf == BufKind::SingleChar) {
            if (ref.span.byte_off != 0) throw StorageError{3, "SingleChar offset out of bounds"};
            const uint32_t fi = ref.span.id >> 16;
            const uint32_t si = ref.span.id & 0xffu;
            const bool is_arg = (ref.span.id & 0x100u) != 0;
            const auto& f = frames.at(fi);
            return static_cast<uint16_t>(is_arg ? f.args.at(si).u : f.locals.at(si).u);
        }
        const auto [ptr, sz] = ro_bytes(ref.span);
        if (ref.span.byte_off + 2 > sz) throw StorageError{3, "ByRef u16 read out of bounds"};
        uint16_t val = 0;
        std::memcpy(&val, ptr + ref.span.byte_off, 2);
        return val;
    }

    uint32_t read_u32(const Cell& ref) {
        if (ref.kind == CellKind::FrameSlotRef) return static_cast<uint32_t>(slot_ref(ref).u);
        require(ref.kind == CellKind::ByRef, "expected ByRef for ldind.i4");
        const auto [ptr, sz] = ro_bytes(ref.span);
        if (ref.span.byte_off + 4 > sz) throw StorageError{3, "ByRef u32 read out of bounds"};
        uint32_t val = 0;
        std::memcpy(&val, ptr + ref.span.byte_off, 4);
        return val;
    }

    uint64_t read_u64(const Cell& ref) {
        require(ref.kind == CellKind::ByRef, "expected ByRef for ReadUnaligned<nuint>");
        const auto [ptr, sz] = ro_bytes(ref.span);
        if (ref.span.byte_off + 8 > sz) throw StorageError{3, "ByRef u64 read out of bounds"};
        uint64_t val = 0;
        std::memcpy(&val, ptr + ref.span.byte_off, 8);
        return val;
    }

    void write_u16(const Cell& ref, uint16_t val) {
        require(ref.kind == CellKind::ByRef && ref.span.writable, "expected writable ByRef for stind.i2");
        if (ref.span.buf == BufKind::PendingStr) {
            auto& p = pending_strings.at(ref.span.id);
            if ((ref.span.byte_off & 1u) || ref.span.byte_off + 2 > p.data.size() * 2)
                throw StorageError{3, "PendingString char write out of bounds"};
            const size_t idx = ref.span.byte_off / 2;
            p.data[idx] = static_cast<char16_t>(val);
            p.written[idx] = 1;
            return;
        }
        throw StorageError{3, "unsupported stind.i2 destination"};
    }

    void write_u32(const Cell& ref, uint32_t val) {
        if (ref.kind == CellKind::FrameSlotRef) { slot_ref(ref) = {CellKind::Int, val}; return; }
        require(ref.kind == CellKind::ByRef && ref.span.writable, "expected writable ByRef for stind.i4");
        if (ref.span.buf == BufKind::IntBuf) {
            auto& v = int_bufs.at(ref.span.id);
            if ((ref.span.byte_off & 3u) || ref.span.byte_off + 4 > v.size() * 4)
                throw StorageError{3, "IntBuf write out of bounds"};
            v[ref.span.byte_off / 4] = static_cast<int32_t>(val);
            return;
        }
        if (ref.span.buf == BufKind::ProbMap) {
            auto& pm = prob_maps.at(ref.span.id);
            if ((ref.span.byte_off & 3u) || ref.span.byte_off + 4 > 32)
                throw StorageError{3, "ProbMap write out of bounds"};
            pm[ref.span.byte_off / 4] = val;
            return;
        }
        throw StorageError{3, "unsupported stind.i4 destination"};
    }

    void write_u8(const Cell& ref, uint8_t val) {
        require(ref.kind == CellKind::ByRef && ref.span.writable, "expected writable ByRef for stind.i1");
        if (ref.span.buf == BufKind::ProbMap) {
            auto& pm = prob_maps.at(ref.span.id);
            if (ref.span.byte_off >= 32) throw StorageError{3, "ProbMap byte write out of bounds"};
            reinterpret_cast<uint8_t*>(pm.data())[ref.span.byte_off] = val;
            return;
        }
        throw StorageError{3, "unsupported stind.i1 destination"};
    }

    Cell read_ref(const Cell& ref) {
        if (ref.kind == CellKind::FrameSlotRef) return slot_ref(ref);
        require(ref.kind == CellKind::ByRef && ref.span.buf == BufKind::StringArray,
                "expected StringArray ByRef for ldind.ref");
        if ((ref.span.byte_off & 7u) != 0) throw StorageError{3, "unaligned StringArray ref read"};
        const int32_t idx = static_cast<int32_t>(ref.span.byte_off / 8);
        return {CellKind::String, strings.element(ref.span.id, idx)};
    }

    void write_ref(const Cell& ref, const Cell& val) {
        if (ref.kind == CellKind::FrameSlotRef) { slot_ref(ref) = val; return; }
        require(ref.kind == CellKind::ByRef && ref.span.writable && ref.span.buf == BufKind::StringArray,
                "expected writable StringArray ByRef for stind.ref");
        if ((ref.span.byte_off & 7u) != 0) throw StorageError{3, "unaligned StringArray ref write"};
        const int32_t idx = static_cast<int32_t>(ref.span.byte_off / 8);
        strings.set_element(ref.span.id, idx, materialize_string(val));
    }

    std::u16string format_arg_text(const Cell& c) {
        if (c.kind == CellKind::String || c.kind == CellKind::PendingStr) {
            const auto id = materialize_string(c);
            return id ? strings.text(id) : std::u16string{};
        }
        if (c.kind == CellKind::BoxInt || c.kind == CellKind::Int) {
            const auto s = std::to_string(static_cast<int32_t>(c.u));
            return std::u16string(s.begin(), s.end());
        }
        return {};
    }

    uint32_t format_sr(uint32_t fmt_id, const std::vector<Cell>& vals) {
        const auto& fmt = strings.text(fmt_id);
        std::u16string out;
        out.reserve(fmt.size() + 32);
        for (size_t i = 0; i < fmt.size(); ++i) {
            if (fmt[i] == u'{' && i + 2 < fmt.size() && fmt[i + 2] == u'}' &&
                fmt[i + 1] >= u'0' && fmt[i + 1] <= u'2') {
                const size_t idx = static_cast<size_t>(fmt[i + 1] - u'0');
                if (idx < vals.size()) out += format_arg_text(vals[idx]);
                i += 2;
            } else {
                out.push_back(fmt[i]);
            }
        }
        return strings.create(out);
    }

    Cell invoke_service(const Method& caller, const Instruction& ins, const Step& st,
                        const std::array<Cell, max_args>& args, uint32_t depth) {
        const auto& callee = *st.service_method;
        if (st.service == Service::SpanHelpersMemmove) {
            // Delegate SpanHelpers::Memmove to LinkedByteMove (real CoreLib IL)!
            if (trace) trace(caller, ins, callee, "enter");
            try {
                const auto& dst = args[0];
                const auto& src = args[1];
                const size_t nbytes = static_cast<size_t>(args[2].u);
                if (nbytes > 0) {
                    require(dst.kind == CellKind::ByRef && dst.span.writable && src.kind == CellKind::ByRef,
                            "invalid Memmove byte operands");
                    const auto [sp, ssz] = ro_bytes(src.span);
                    if (src.span.buf == BufKind::SingleChar) {
                        require(nbytes == 2 && src.span.byte_off == 0, "invalid SingleChar Memmove");
                        const uint16_t ch = read_u16(src);
                        write_u16(dst, ch);
                    } else {
                        if (src.span.byte_off > ssz || nbytes > ssz - src.span.byte_off)
                            throw StorageError{3, "Memmove source out of bounds"};
                        unsigned char* dp = nullptr;
                        size_t dsz = 0;
                        if (dst.span.buf == BufKind::PendingStr) {
                            auto& p = pending_strings.at(dst.span.id);
                            dp = reinterpret_cast<unsigned char*>(p.data.data());
                            dsz = p.data.size() * 2;
                            if (dst.span.byte_off > dsz || nbytes > dsz - dst.span.byte_off ||
                                (dst.span.byte_off & 1u) || (nbytes & 1u))
                                throw StorageError{3, "PendingString Memmove out of bounds"};
                            graph.byte_move->run(sp + src.span.byte_off, dp + dst.span.byte_off, nbytes,
                                                 budget, depth, trace);
                            const size_t first = dst.span.byte_off / 2;
                            const size_t cnt = nbytes / 2;
                            for (size_t k = 0; k < cnt; ++k) p.written[first + k] = 1;
                        } else if (dst.span.buf == BufKind::IntBuf) {
                            auto& v = int_bufs.at(dst.span.id);
                            dp = reinterpret_cast<unsigned char*>(v.data());
                            dsz = v.size() * 4;
                            if (dst.span.byte_off > dsz || nbytes > dsz - dst.span.byte_off)
                                throw StorageError{3, "IntBuf Memmove out of bounds"};
                            if (src.span.buf == BufKind::IntBuf && src.span.id == dst.span.id) {
                                LinkedByteMove::Region reg{dp, dsz, src.span.byte_off, dst.span.byte_off};
                                graph.byte_move->run(reg, nbytes, budget, depth, trace);
                            } else {
                                graph.byte_move->run(sp + src.span.byte_off, dp + dst.span.byte_off, nbytes,
                                                     budget, depth, trace);
                            }
                        } else {
                            throw StorageError{3, "unsupported Memmove destination"};
                        }
                    }
                }
            } catch (...) {
                if (trace) trace(caller, ins, callee, "unwind");
                throw;
            }
            if (trace) trace(caller, ins, callee, "return");
            return {};
        }

        if (trace) trace(caller, ins, callee, "service");
        switch (st.service) {
        case Service::NotHardwareAccelerated:
            return {CellKind::Int, 0};
        case Service::FastAllocate: {
            require(args[0].kind == CellKind::Int && args[0].u == 0x53545249u,
                    "invalid FastAllocateString MethodTable");
            const int64_t len = static_cast<int64_t>(args[1].u);
            if (len < 0 || static_cast<size_t>(len) > max_string_len)
                throw LinkedStringOps::Failure{{6, caller.token, ins.il, "System.OutOfMemoryException", &graph.core->image}};
            const auto pid = static_cast<uint32_t>(pending_strings.size());
            pending_strings.push_back({std::u16string(static_cast<size_t>(len), u'\0'),
                                       std::vector<uint8_t>(static_cast<size_t>(len), 0), 0});
            return {CellKind::PendingStr, pid};
        }
        case Service::StringCtorSpan: {
            const auto& sp = args[1];
            require(sp.kind == CellKind::Span && sp.span.elem_size == 2, "invalid String..ctor(ROS<char>)");
            if (!sp.span.length) return {CellKind::String, empty_str};
            const auto [ptr, sz] = ro_bytes(sp.span);
            if (sp.span.buf == BufKind::SingleChar) {
                char16_t ch = read_u16({CellKind::ByRef, 0, sp.span});
                return {CellKind::String, strings.create(std::u16string_view(&ch, 1))};
            }
            const size_t nbytes = static_cast<size_t>(sp.span.length) * 2;
            if (sp.span.byte_off > sz || nbytes > sz - sp.span.byte_off)
                throw StorageError{3, "String..ctor span out of bounds"};
            const auto* cp = reinterpret_cast<const char16_t*>(ptr + sp.span.byte_off);
            return {CellKind::String, strings.create(std::u16string_view(cp, sp.span.length))};
        }
        case Service::BulkMoveWithWriteBarrier: {
            const auto& dst = args[0];
            const auto& src = args[1];
            const size_t nbytes = static_cast<size_t>(args[2].u);
            if (!nbytes) return {};
            require(dst.kind == CellKind::ByRef && dst.span.writable && dst.span.buf == BufKind::StringArray &&
                    src.kind == CellKind::ByRef && src.span.buf == BufKind::StringArray &&
                    (nbytes & 7u) == 0 && (dst.span.byte_off & 7u) == 0 && (src.span.byte_off & 7u) == 0,
                    "invalid BulkMoveWithWriteBarrier operands");
            const size_t count = nbytes / 8;
            const size_t si = src.span.byte_off / 8;
            const size_t di = dst.span.byte_off / 8;
            std::vector<uint32_t> tmp(count);
            for (size_t k = 0; k < count; ++k) tmp[k] = strings.element(src.span.id, static_cast<int32_t>(si + k));
            for (size_t k = 0; k < count; ++k) strings.set_element(dst.span.id, static_cast<int32_t>(di + k), tmp[k]);
            return {};
        }
        case Service::UnsafeAdd: {
            auto ref = args[0];
            const int64_t delta = static_cast<int64_t>(args[1].u);
            const uint32_t stride = elem_bytes(st.elem != Elem::None ? st.elem : Elem::Char);
            require(ref.kind == CellKind::ByRef, "invalid Unsafe.Add target");
            const int64_t next = static_cast<int64_t>(ref.span.byte_off) + delta * static_cast<int64_t>(stride);
            if (next < 0) throw StorageError{3, "negative Unsafe.Add offset"};
            ref.span.byte_off = static_cast<uint32_t>(next);
            return ref;
        }
        case Service::UnsafeAddByteOffset: {
            auto ref = args[0];
            const uint64_t delta = args[1].u;
            require(ref.kind == CellKind::ByRef, "invalid Unsafe.AddByteOffset target");
            if (delta > UINT32_MAX - ref.span.byte_off) throw StorageError{3, "Unsafe.AddByteOffset overflow"};
            ref.span.byte_off += static_cast<uint32_t>(delta);
            return ref;
        }
        case Service::UnsafeAs: {
            const auto& in = args[0];
            if (in.kind == CellKind::ProbMapRef) {
                Cell r{};
                r.kind = CellKind::ByRef;
                r.span = {BufKind::ProbMap, static_cast<uint32_t>(in.u), 0, 32, 4, true};
                return r;
            }
            require(in.kind == CellKind::ByRef, "invalid Unsafe.As target");
            return in;
        }
        case Service::UnsafeAsRef: {
            const auto& in = args[0];
            if (in.kind == CellKind::FrameSlotRef) {
                // Convert ref char argument to SingleChar ByRef so it survives across Span ctors.
                const uint32_t encoded = (static_cast<uint32_t>(in.u) << 16) |
                                         (in.span.writable ? 0x100u : 0u) | (in.span.id & 0xffu);
                Cell r{};
                r.kind = CellKind::ByRef;
                r.span = {BufKind::SingleChar, encoded, 0, 2, 2, false};
                return r;
            }
            return in;
        }
        case Service::UnsafeReadUnaligned: {
            const uint32_t w = elem_bytes(st.elem);
            if (w == 2) return {CellKind::Int, read_u16(args[0])};
            if (w == 4) return {CellKind::Int, read_u32(args[0])};
            if (w == 8) return {CellKind::Int, read_u64(args[0])};
            throw StorageError{3, "unsupported ReadUnaligned width"};
        }
        case Service::UnsafeAreSame: {
            const auto& a = args[0];
            const auto& b = args[1];
            const bool same = a.kind == CellKind::ByRef && b.kind == CellKind::ByRef &&
                              a.span.buf == b.span.buf && a.span.id == b.span.id &&
                              a.span.byte_off == b.span.byte_off;
            return {CellKind::Int, same ? 1u : 0u};
        }
        case Service::MemoryMarshalGetRef: {
            const auto& sp = args[0];
            require(sp.kind == CellKind::Span, "invalid MemoryMarshal.GetReference operand");
            Cell r{};
            r.kind = CellKind::ByRef;
            r.span = sp.span;
            return r;
        }
        case Service::MemoryMarshalGetArrayRef: {
            const auto& arr = args[0];
            Cell r{};
            r.kind = CellKind::ByRef;
            if (arr.kind == CellKind::CharArray) {
                r.span = {BufKind::CharArray, static_cast<uint32_t>(arr.u), 0,
                          static_cast<uint32_t>(chars.size(static_cast<uint32_t>(arr.u)) * 2), 2, false};
            } else if (arr.kind == CellKind::StringArray) {
                r.span = {BufKind::StringArray, static_cast<uint32_t>(arr.u), 0,
                          static_cast<uint32_t>(strings.array_length(static_cast<uint32_t>(arr.u)) * 8), 8, true};
            } else if (arr.kind == CellKind::IntBuf) {
                const auto id = static_cast<uint32_t>(arr.u);
                r.span = {BufKind::IntBuf, id, 0, static_cast<uint32_t>(int_bufs.at(id).size() * 4), 4, true};
            } else {
                throw StorageError{3, "unsupported GetArrayDataReference operand"};
            }
            return r;
        }
        case Service::IsRefOrContainsRef:
            return {CellKind::Int, elem_is_ref(st.elem) ? 1u : 0u};
        case Service::IsBitwiseEquatable:
            return {CellKind::Int, elem_bitwise_equatable(st.elem) ? 1u : 0u};
        case Service::ArrayPoolShared:
            return {CellKind::ArrayPool, 1};
        case Service::ArrayPoolRent: {
            const int32_t n = static_cast<int32_t>(args[1].u);
            if (n < 0 || static_cast<size_t>(n) > max_pool_ints)
                throw StorageError{7, "ArrayPool rent budget exceeded"};
            const auto bid = static_cast<uint32_t>(int_bufs.size());
            int_bufs.emplace_back(static_cast<size_t>(n), 0);
            return {CellKind::IntBuf, bid};
        }
        case Service::ArrayPoolReturn:
            return {};
        case Service::TypeEquality:
            return {CellKind::Int, args[0].u == args[1].u ? 1u : 0u};
        case Service::TypeInequality:
            return {CellKind::Int, args[0].u != args[1].u ? 1u : 0u};
        case Service::TypeIsValueType: {
            const bool is_ref = (args[0].u == 0x53545249u || (args[0].u & 0x4100u) != 0);
            return {CellKind::Int, is_ref ? 0u : 1u};
        }
        case Service::ObjectGetType: {
            if (args[0].kind == CellKind::StringArray)
                return {CellKind::TypeVal, 0x4100u | static_cast<uint64_t>(Elem::String)};
            if (args[0].kind == CellKind::CharArray)
                return {CellKind::TypeVal, 0x4100u | static_cast<uint64_t>(Elem::Char)};
            if (args[0].kind == CellKind::IntBuf)
                return {CellKind::TypeVal, 0x4100u | static_cast<uint64_t>(Elem::Int32)};
            if (args[0].kind == CellKind::String || args[0].kind == CellKind::PendingStr)
                return {CellKind::TypeVal, 0x53545249u};
            throw StorageError{3, "unsupported Object.GetType operand in string ops"};
        }
        case Service::SrGetResource: {
            const auto key_id = materialize_string(args[0]);
            const auto resolved = resource(*graph.core, key_id);
            return {CellKind::String, resolved};
        }
        case Service::SrFormat2: {
            const auto fmt = materialize_string(args[0]);
            return {CellKind::String, format_sr(fmt, {args[1], args[2]})};
        }
        case Service::SrFormat3: {
            const auto fmt = materialize_string(args[0]);
            return {CellKind::String, format_sr(fmt, {args[1], args[2], args[3]})};
        }
        case Service::ExArgNullCtor1: {
            const auto eid = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentNullException", materialize_string(args[1]), 0, 0, false});
            return {CellKind::Exception, eid};
        }
        case Service::ExArgCtor2: {
            const auto eid = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentException", materialize_string(args[2]),
                                  materialize_string(args[1]), 0, false});
            return {CellKind::Exception, eid};
        }
        case Service::ExArgRangeCtor0: {
            const auto eid = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentOutOfRangeException", 0, 0, 0, false});
            return {CellKind::Exception, eid};
        }
        case Service::ExArgRangeCtor1: {
            const auto eid = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentOutOfRangeException", materialize_string(args[1]), 0, 0, false});
            return {CellKind::Exception, eid};
        }
        case Service::ExArgRangeCtor2: {
            const auto eid = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentOutOfRangeException", materialize_string(args[1]),
                                  materialize_string(args[2]), 0, false});
            return {CellKind::Exception, eid};
        }
        case Service::ExArgRangeCtor3: {
            const auto eid = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentOutOfRangeException", materialize_string(args[1]),
                                  materialize_string(args[3]), static_cast<uint32_t>(args[2].u), true});
            return {CellKind::Exception, eid};
        }
        case Service::ExOomCtor1: {
            const auto eid = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.OutOfMemoryException", 0, materialize_string(args[1]), 0, false});
            return {CellKind::Exception, eid};
        }
        case Service::ExIndexRangeCtor0: {
            const auto eid = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.IndexOutOfRangeException", 0, 0, 0, false});
            return {CellKind::Exception, eid};
        }
        case Service::ExPlatformNotSupportedCtor0: {
            const auto eid = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.PlatformNotSupportedException", 0, 0, 0, false});
            return {CellKind::Exception, eid};
        }
        default:
            throw ir::Error{5, caller.token, ins.il, "unreachable vector or unsupported CoreLib call", &graph.core->image};
        }
    }

    Cell exec(int32_t body_id, const std::array<Cell, max_args>& incoming, uint32_t depth) {
        if (!depth) throw ir::Error{7, graph.bodies[body_id].function.method->token, 0, "string op call depth limit", &graph.core->image};
        const auto& b = graph.bodies[body_id];
        const auto& m = *b.function.method;
        const auto& code = b.function.code;
        const size_t fi = frames.size();
        frames.emplace_back();
        auto pop_frame = [&]() { frames.pop_back(); };

        // Initialize args and typed locals cleanly.
        for (uint32_t i = 0; i < b.param_count; ++i) frames[fi].args[i] = incoming[i];
        for (size_t i = 0; i < b.local_kinds.size(); ++i) {
            auto& loc = frames[fi].locals[i];
            switch (b.local_kinds[i]) {
            case LocalKind::ValueListBuilder: {
                const auto id = static_cast<uint32_t>(vlbs.size());
                vlbs.emplace_back();
                loc = {CellKind::VlbRef, id};
                break;
            }
            case LocalKind::ProbMap: {
                const auto id = static_cast<uint32_t>(prob_maps.size());
                prob_maps.emplace_back();
                loc = {CellKind::ProbMapRef, id};
                break;
            }
            case LocalKind::Span:
                loc = {CellKind::Span, 0, {}};
                break;
            case LocalKind::TypeHandle:
                loc = {CellKind::TypeHandle, 0};
                break;
            case LocalKind::RuntimeHandle:
                loc = {CellKind::RuntimeHandle, 0};
                break;
            case LocalKind::Scalar:
                loc = {CellKind::Int, 0};
                break;
            }
        }

        std::array<Cell, max_stack> stack{};
        size_t sp = 0;
        const auto push = [&](Cell c) {
            if (sp >= max_stack) throw StorageError{3, "string op stack overflow"};
            stack[sp++] = c;
        };
        const auto pop = [&]() -> Cell {
            if (!sp) throw StorageError{3, "string op stack underflow"};
            return stack[--sp];
        };

        try {
            size_t pc = 0;
            while (pc < code.size()) {
                if (!budget) throw ir::Error{7, m.token, code[pc].il, "string op fuel budget exhausted", &graph.core->image};
                --budget;
                const auto& ins = code[pc];
                const auto& st = b.steps[pc];
                const uint32_t op = ins.op;
                size_t next = pc + 1;

                switch (op) {
                case 0x02: case 0x03: case 0x04: case 0x05:
                    push(frames[fi].args[op - 0x02]); break;
                case 0x0e: case 0xfe09:
                    push(frames[fi].args[ins.operand]); break;
                case 0x0f: case 0xfe0a: {
                    const auto& a = frames[fi].args[ins.operand];
                    if (a.kind == CellKind::VlbRef || a.kind == CellKind::ProbMapRef) push(a);
                    else {
                        Cell r{};
                        r.kind = CellKind::FrameSlotRef;
                        r.u = fi;
                        r.span.id = ins.operand;
                        r.span.writable = true; // is_arg
                        push(r);
                    }
                    break;
                }
                case 0x10: case 0xfe0b:
                    frames[fi].args[ins.operand] = pop(); break;
                case 0x06: case 0x07: case 0x08: case 0x09:
                    push(frames[fi].locals[op - 0x06]); break;
                case 0x11: case 0xfe0c:
                    push(frames[fi].locals[ins.operand]); break;
                case 0x12: case 0xfe0d: {
                    const auto& l = frames[fi].locals[ins.operand];
                    if (l.kind == CellKind::VlbRef || l.kind == CellKind::ProbMapRef) push(l);
                    else {
                        Cell r{};
                        r.kind = CellKind::FrameSlotRef;
                        r.u = fi;
                        r.span.id = ins.operand;
                        r.span.writable = false; // is_local
                        push(r);
                    }
                    break;
                }
                case 0x0a: case 0x0b: case 0x0c: case 0x0d:
                    frames[fi].locals[op - 0x0a] = pop(); break;
                case 0x13: case 0xfe0e:
                    frames[fi].locals[ins.operand] = pop(); break;
                case 0x14: // ldnull
                    push({CellKind::String, 0}); break;
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
                case 0x1b: case 0x1c: case 0x1d: case 0x1e:
                    push({CellKind::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(op) - 0x16))}); break;
                case 0x1f: case 0x20:
                    push({CellKind::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(ins.operand)))}); break;
                case 0x25: { // dup
                    if (!sp) throw StorageError{3, "string op dup underflow"};
                    push(stack[sp - 1]); break;
                }
                case 0x26: (void)pop(); break; // pop
                case 0x2a: { // ret
                    Cell ret{};
                    if (!b.returns_void) ret = pop();
                    // Auto-publish pending strings on return from public roots or InternalSubString/JoinCore/Concat
                    if (ret.kind == CellKind::PendingStr &&
                        (m.name == "InternalSubString" || m.name == "JoinCore" || m.name == "Concat" ||
                         m.name == "CreateFromChar" || m.name == "CreateTrimmedString" || m.name == "Ctor")) {
                        ret = {CellKind::String, materialize_string(ret)};
                    }
                    pop_frame();
                    return ret;
                }
                case 0x2b: case 0x38: next = ins.target; break;
                case 0x2c: case 0x39: { // brfalse
                    const auto v = pop();
                    const bool truthy = v.kind == CellKind::PendingStr ? true :
                                        v.kind == CellKind::IntBuf ? true :
                                        v.kind == CellKind::ByRef ? (v.span.buf != BufKind::Empty) : (v.u != 0);
                    if (!truthy) next = ins.target;
                    break;
                }
                case 0x2d: case 0x3a: { // brtrue
                    const auto v = pop();
                    const bool truthy = v.kind == CellKind::PendingStr ? true :
                                        v.kind == CellKind::IntBuf ? true :
                                        v.kind == CellKind::ByRef ? (v.span.buf != BufKind::Empty) : (v.u != 0);
                    if (truthy) next = ins.target;
                    break;
                }
                case 0x2e: case 0x3b: { // beq
                    const auto r = pop(), l = pop();
                    if (l.u == r.u) next = ins.target;
                    break;
                }
                case 0x2f: case 0x3c: { // bge
                    const auto r = pop(), l = pop();
                    if (static_cast<int64_t>(l.u) >= static_cast<int64_t>(r.u)) next = ins.target;
                    break;
                }
                case 0x30: case 0x3d: { // bgt
                    const auto r = pop(), l = pop();
                    if (static_cast<int64_t>(l.u) > static_cast<int64_t>(r.u)) next = ins.target;
                    break;
                }
                case 0x31: case 0x3e: { // ble
                    const auto r = pop(), l = pop();
                    if (static_cast<int64_t>(l.u) <= static_cast<int64_t>(r.u)) next = ins.target;
                    break;
                }
                case 0x32: case 0x3f: { // blt
                    const auto r = pop(), l = pop();
                    if (static_cast<int64_t>(l.u) < static_cast<int64_t>(r.u)) next = ins.target;
                    break;
                }
                case 0x33: case 0x40: { // bne.un
                    const auto r = pop(), l = pop();
                    if (l.u != r.u) next = ins.target;
                    break;
                }
                case 0x34: case 0x41: { // bge.un
                    const auto r = pop(), l = pop();
                    if (l.u >= r.u) next = ins.target;
                    break;
                }
                case 0x35: case 0x42: { // bgt.un
                    const auto r = pop(), l = pop();
                    if (l.u > r.u) next = ins.target;
                    break;
                }
                case 0x36: case 0x43: { // ble.un
                    const auto r = pop(), l = pop();
                    if (l.u <= r.u) next = ins.target;
                    break;
                }
                case 0x37: case 0x44: { // blt.un
                    const auto r = pop(), l = pop();
                    if (l.u < r.u) next = ins.target;
                    break;
                }
                case 0x45: { // switch
                    const auto v = pop().u;
                    if (v < ins.targets.size()) next = ins.targets[static_cast<size_t>(v)];
                    break;
                }
                case 0x58: { // add
                    const auto r = pop().u, l = pop().u;
                    push({CellKind::Int, l + r}); break;
                }
                case 0xd6: { // add.ovf (signed i32)
                    const int64_t r = static_cast<int32_t>(pop().u);
                    const int64_t l = static_cast<int32_t>(pop().u);
                    const int64_t s = l + r;
                    if (s < INT32_MIN || s > INT32_MAX)
                        throw LinkedStringOps::Failure{{6, m.token, ins.il, "System.OverflowException", &graph.core->image}};
                    push({CellKind::Int, static_cast<uint64_t>(s)}); break;
                }
                case 0x59: { // sub
                    const auto r = pop().u, l = pop().u;
                    push({CellKind::Int, l - r}); break;
                }
                case 0x5a: { // mul
                    const auto r = pop().u, l = pop().u;
                    push({CellKind::Int, l * r}); break;
                }
                case 0x5b: { // div
                    const int64_t r = static_cast<int64_t>(pop().u), l = static_cast<int64_t>(pop().u);
                    if (!r) throw StorageError{6, "System.DivideByZeroException"};
                    push({CellKind::Int, static_cast<uint64_t>(l / r)}); break;
                }
                case 0x5c: { // div.un
                    const uint64_t r = pop().u, l = pop().u;
                    if (!r) throw StorageError{6, "System.DivideByZeroException"};
                    push({CellKind::Int, l / r}); break;
                }
                case 0x5d: { // rem
                    const int64_t r = static_cast<int64_t>(pop().u), l = static_cast<int64_t>(pop().u);
                    if (!r) throw StorageError{6, "System.DivideByZeroException"};
                    push({CellKind::Int, static_cast<uint64_t>(l % r)}); break;
                }
                case 0x5e: { // rem.un
                    const uint64_t r = pop().u, l = pop().u;
                    if (!r) throw StorageError{6, "System.DivideByZeroException"};
                    push({CellKind::Int, l % r}); break;
                }
                case 0x5f: { const auto r = pop().u, l = pop().u; push({CellKind::Int, l & r}); break; }
                case 0x60: { const auto r = pop().u, l = pop().u; push({CellKind::Int, l | r}); break; }
                case 0x61: { const auto r = pop().u, l = pop().u; push({CellKind::Int, l ^ r}); break; }
                case 0x62: { const auto s = pop().u & 63u, l = pop().u; push({CellKind::Int, l << s}); break; }
                case 0x63: { const auto s = pop().u & 31u; const int32_t l = static_cast<int32_t>(pop().u);
                    push({CellKind::Int, static_cast<uint64_t>(static_cast<int64_t>(l >> s))}); break; }
                case 0x64: { const auto s = pop().u & 31u; const uint32_t l = static_cast<uint32_t>(pop().u);
                    push({CellKind::Int, static_cast<uint64_t>(l >> s)}); break; }
                case 0x66: { // not
                    push({CellKind::Int, ~pop().u}); break;
                }
                case 0x67: // conv.i1
                    push({CellKind::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(pop().u)))}); break;
                case 0x68: // conv.i2
                    push({CellKind::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(pop().u)))}); break;
                case 0x69: // conv.i4
                    push({CellKind::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(pop().u)))}); break;
                case 0x6a: // conv.i8
                    push({CellKind::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(pop().u)))}); break;
                case 0xd2: // conv.u1
                    push({CellKind::Int, pop().u & 0xffu}); break;
                case 0xd1: // conv.u2
                    push({CellKind::Int, pop().u & 0xffffu}); break;
                case 0x6d: // conv.u4
                    push({CellKind::Int, pop().u & 0xffffffffu}); break;
                case 0x6e: // conv.u8
                    push({CellKind::Int, pop().u & 0xffffffffu}); break;
                case 0xd3: // conv.i (nint = i64 on x64, sign-extend from i32)
                    push({CellKind::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(pop().u)))}); break;
                case 0xe0: // conv.u (nuint = u64 on x64, zero-extend from u32)
                    push({CellKind::Int, pop().u & 0xffffffffu}); break;
                case 0xfe01: { const auto r = pop().u, l = pop().u; push({CellKind::Int, l == r ? 1u : 0u}); break; }
                case 0xfe02: { const auto r = pop().u, l = pop().u;
                    push({CellKind::Int, static_cast<int64_t>(l) > static_cast<int64_t>(r) ? 1u : 0u}); break; }
                case 0xfe03: { const auto r = pop(), l = pop();
                    const uint64_t lu = l.kind == CellKind::PendingStr ? 1u : l.u;
                    const uint64_t ru = r.kind == CellKind::PendingStr ? 1u : r.u;
                    push({CellKind::Int, lu > ru ? 1u : 0u}); break; }
                case 0xfe04: { const auto r = pop().u, l = pop().u;
                    push({CellKind::Int, static_cast<int64_t>(l) < static_cast<int64_t>(r) ? 1u : 0u}); break; }
                case 0xfe05: { const auto r = pop().u, l = pop().u;
                    push({CellKind::Int, l < r ? 1u : 0u}); break; }
                case 0x47: push({CellKind::Int, read_u8(pop())}); break; // ldind.u1
                case 0x49: push({CellKind::Int, read_u16(pop())}); break; // ldind.u2
                case 0x4a: push({CellKind::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(read_u32(pop()))))}); break; // ldind.i4
                case 0x4b: push({CellKind::Int, read_u32(pop())}); break; // ldind.u4
                case 0x50: push(read_ref(pop())); break; // ldind.ref
                case 0x52: { const auto v = pop(); write_u8(pop(), static_cast<uint8_t>(v.u)); break; } // stind.i1
                case 0x53: { const auto v = pop(); write_u16(pop(), static_cast<uint16_t>(v.u)); break; } // stind.i2
                case 0x54: { const auto v = pop(); write_u32(pop(), static_cast<uint32_t>(v.u)); break; } // stind.i4
                case 0x51: { const auto v = pop(); write_ref(pop(), v); break; } // stind.ref
                case 0x71: { // ldobj
                    const auto ref = pop();
                    if (st.elem == Elem::Int16) push({CellKind::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(read_u16(ref))))});
                    else if (st.elem == Elem::Int32) push({CellKind::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(read_u32(ref))))});
                    else throw StorageError{3, "unsupported ldobj in string ops"};
                    break;
                }
                case 0x81: { // stobj
                    const auto val = pop();
                    const auto ref = pop();
                    if (st.elem == Elem::Int32) write_u32(ref, static_cast<uint32_t>(val.u));
                    else if (st.elem == Elem::Char || st.elem == Elem::Int16) write_u16(ref, static_cast<uint16_t>(val.u));
                    else throw StorageError{3, "unsupported stobj in string ops"};
                    break;
                }
                case 0x72: // ldstr
                    push({CellKind::String, strings.create(st.literal)}); break;
                case 0xfe0f: { // localloc
                    const uint64_t nbytes = pop().u;
                    if (nbytes > max_localloc_bytes || (nbytes & 3u))
                        throw StorageError{7, "invalid localloc size in string ops"};
                    const auto bid = static_cast<uint32_t>(int_bufs.size());
                    int_bufs.emplace_back(static_cast<size_t>(nbytes / 4), 0);
                    Cell r{};
                    r.kind = CellKind::ByRef;
                    r.span = {BufKind::IntBuf, bid, 0, static_cast<uint32_t>(nbytes), 4, true};
                    push(r);
                    break;
                }
                case 0xfe15: { // initobj
                    const auto ref = pop();
                    if (ref.kind == CellKind::FrameSlotRef) {
                        slot_ref(ref) = {CellKind::Span, 0, {}};
                    }
                    break;
                }
                case 0xfe1c: // sizeof
                    push({CellKind::Int, elem_bytes(st.elem)}); break;
                case 0xd0: { // ldtoken produces a RuntimeTypeHandle.
                    const auto type = (st.aux ? 0x4100u : 0u) | static_cast<uint64_t>(st.elem);
                    // m_type carries the same identity returned by Object.GetType.
                    push({CellKind::RuntimeHandle, type == static_cast<uint64_t>(Elem::String) ? 0x53545249u : type});
                    break;
                }
                case 0x8c: { // box
                    const auto v = pop();
                    push({CellKind::BoxInt, v.u}); break;
                }
                case 0x8d: { // newarr
                    const int32_t count = static_cast<int32_t>(pop().u);
                    if (count < 0) throw LinkedStringOps::Failure{{6, m.token, ins.il, "System.OverflowException", &graph.core->image}};
                    require(st.elem == Elem::String, "unsupported newarr element");
                    push({CellKind::StringArray, strings.new_array(count)});
                    break;
                }
                case 0x8e: { // ldlen
                    const auto arr = pop();
                    if (arr.kind == CellKind::StringArray) {
                        if (!arr.u) {
                            emit_throw(m, ins);
                            throw LinkedStringOps::Failure{{6, m.token, ins.il, "System.NullReferenceException", &graph.core->image}};
                        }
                        push({CellKind::Int, static_cast<uint64_t>(strings.array_length(static_cast<uint32_t>(arr.u)))});
                    } else if (arr.kind == CellKind::CharArray) {
                        if (!arr.u) {
                            emit_throw(m, ins);
                            throw LinkedStringOps::Failure{{6, m.token, ins.il, "System.NullReferenceException", &graph.core->image}};
                        }
                        push({CellKind::Int, static_cast<uint64_t>(chars.size(static_cast<uint32_t>(arr.u)))});
                    } else if (arr.kind == CellKind::IntBuf) {
                        push({CellKind::Int, static_cast<uint64_t>(int_bufs.at(static_cast<size_t>(arr.u)).size())});
                    } else {
                        throw StorageError{3, "unsupported ldlen operand"};
                    }
                    break;
                }
                case 0x9a: { // ldelem.ref
                    const int32_t idx = static_cast<int32_t>(pop().u);
                    const auto arr = pop();
                    require(arr.kind == CellKind::StringArray && arr.u, "invalid ldelem.ref array");
                    push({CellKind::String, strings.element(static_cast<uint32_t>(arr.u), idx)});
                    break;
                }
                case 0xa2: { // stelem.ref
                    const auto val = pop();
                    const int32_t idx = static_cast<int32_t>(pop().u);
                    const auto arr = pop();
                    require(arr.kind == CellKind::StringArray && arr.u, "invalid stelem.ref array");
                    strings.set_element(static_cast<uint32_t>(arr.u), idx, materialize_string(val));
                    break;
                }
                case 0x7e: { // ldsfld
                    if (st.field == FieldKind::StringEmpty) push({CellKind::String, empty_str});
                    else if (st.field == FieldKind::BitConverterLittleEndian) push({CellKind::Int, 1});
                    else if (st.field == FieldKind::IntPtrZero) push({CellKind::Int, 0});
                    else if (st.field == FieldKind::EmptyArrayValue) {
                        if (!empty_str_arr) empty_str_arr = strings.new_array(0);
                        push({CellKind::StringArray, empty_str_arr});
                    } else throw StorageError{3, "unsupported ldsfld in string ops"};
                    break;
                }
                case 0x7f: { // ldsflda
                    require(st.field == FieldKind::CoreRvaBytes, "unsupported ldsflda in string ops");
                    Cell r{};
                    r.kind = CellKind::ByRef;
                    r.span = {BufKind::CoreRva, st.aux, 0, graph.rva_fields.at(st.aux).size, 1, false};
                    push(r);
                    break;
                }
                case 0x7b: { // ldfld
                    const auto obj = pop();
                    switch (st.field) {
                    case FieldKind::StringLength:
                        push({CellKind::Int, string_len(obj, m, ins)}); break;
                    case FieldKind::StringFirstChar: {
                        const auto len = string_len(obj, m, ins);
                        if (!len) push({CellKind::Int, 0});
                        else if (obj.kind == CellKind::String)
                            push({CellKind::Int, strings.text(static_cast<uint32_t>(obj.u))[0]});
                        else
                            push({CellKind::Int, pending_strings.at(static_cast<size_t>(obj.u)).data[0]});
                        break;
                    }
                    case FieldKind::SpanRef: {
                        const auto& s = obj.kind == CellKind::FrameSlotRef ? slot_ref(obj) : obj;
                        require(s.kind == CellKind::Span, "invalid _reference load");
                        Cell r{};
                        r.kind = CellKind::ByRef;
                        r.span = s.span;
                        push(r);
                        break;
                    }
                    case FieldKind::SpanLen: {
                        const auto& s = obj.kind == CellKind::FrameSlotRef ? slot_ref(obj) : obj;
                        require(s.kind == CellKind::Span, "invalid _length load");
                        push({CellKind::Int, s.span.length});
                        break;
                    }
                    case FieldKind::VlbArray: {
                        const auto& v = vlbs.at(static_cast<size_t>(obj.u));
                        push(v.pool_arr ? Cell{CellKind::IntBuf, v.pool_arr - 1} : Cell{CellKind::String, 0});
                        break;
                    }
                    case FieldKind::VlbPos:
                        push({CellKind::Int, static_cast<uint64_t>(static_cast<int64_t>(vlbs.at(static_cast<size_t>(obj.u)).pos))}); break;
                    case FieldKind::VlbSpan:
                        push({CellKind::Span, 0, vlbs.at(static_cast<size_t>(obj.u)).span}); break;
                    case FieldKind::RuntimeHandleField: {
                        const auto& h = obj.kind == CellKind::FrameSlotRef ? slot_ref(obj) : obj;
                        require(h.kind == CellKind::RuntimeHandle, "invalid RuntimeTypeHandle.m_type load");
                        push({CellKind::TypeVal, h.u}); break;
                    }
                    case FieldKind::RuntimeTypeHandleField: {
                        const auto& h = obj.kind == CellKind::FrameSlotRef ? slot_ref(obj) : obj;
                        push({CellKind::Int, h.u}); break;
                    }
                    case FieldKind::TypeHandleField: {
                        const auto& h = obj.kind == CellKind::FrameSlotRef ? slot_ref(obj) : obj;
                        push({CellKind::Int, h.u}); break;
                    }
                    default: throw StorageError{3, "unsupported ldfld in string ops"};
                    }
                    break;
                }
                case 0x7c: { // ldflda
                    const auto obj = pop();
                    if (st.field == FieldKind::StringFirstChar) {
                        const auto len = string_len(obj, m, ins);
                        Cell r{};
                        r.kind = CellKind::ByRef;
                        if (obj.kind == CellKind::String)
                            r.span = {BufKind::String, static_cast<uint32_t>(obj.u), 0, len * 2, 2, false};
                        else
                            r.span = {BufKind::PendingStr, static_cast<uint32_t>(obj.u), 0, len * 2, 2, true};
                        push(r);
                    } else if (st.field == FieldKind::ProbMapWord) {
                        require(obj.kind == CellKind::ProbMapRef, "invalid ProbMap ldflda");
                        Cell r{};
                        r.kind = CellKind::ByRef;
                        r.span = {BufKind::ProbMap, static_cast<uint32_t>(obj.u), st.aux * 4, 32, 4, true};
                        push(r);
                    } else if (st.field == FieldKind::VlbSpan) {
                        // Expose _span of ValueListBuilder via a synthetic temporary FrameSlotRef?
                        // Better: create a dedicated FrameSlotRef-like ref or push Span directly with VlbSpan handle!
                        // Wait: Vlb.AsSpan and Vlb.Grow call Span<int>.get_Length/get_Item/Slice/CopyTo on ldflda _span!
                        // Store VlbRef's span slot tag in FrameSlotRef with high bit 0x80000000u!
                        Cell r{};
                        r.kind = CellKind::FrameSlotRef;
                        r.u = 0x80000000u | obj.u;
                        push(r);
                    } else {
                        throw StorageError{3, "unsupported ldflda in string ops"};
                    }
                    break;
                }
                case 0x7d: { // stfld
                    const auto val = pop();
                    const auto obj = pop();
                    switch (st.field) {
                    case FieldKind::SpanRef: {
                        auto& s = slot_ref(obj);
                        if (s.kind != CellKind::Span) s = {CellKind::Span, 0, {}};
                        if (val.kind == CellKind::ByRef) {
                            s.span.buf = val.span.buf;
                            s.span.id = val.span.id;
                            s.span.byte_off = val.span.byte_off;
                            s.span.elem_size = val.span.elem_size;
                            s.span.writable = val.span.writable;
                        } else if (val.kind == CellKind::FrameSlotRef) {
                            const uint32_t encoded = (static_cast<uint32_t>(val.u) << 16) |
                                                     (val.span.writable ? 0x100u : 0u) | (val.span.id & 0xffu);
                            s.span.buf = BufKind::SingleChar;
                            s.span.id = encoded;
                            s.span.byte_off = 0;
                            s.span.elem_size = 2;
                            s.span.writable = false;
                        }
                        break;
                    }
                    case FieldKind::SpanLen: {
                        auto& s = slot_ref(obj);
                        if (s.kind != CellKind::Span) s = {CellKind::Span, 0, {}};
                        s.span.length = static_cast<uint32_t>(val.u);
                        break;
                    }
                    case FieldKind::VlbArray: {
                        auto& v = vlbs.at(static_cast<size_t>(obj.u));
                        v.pool_arr = val.kind == CellKind::IntBuf ? static_cast<uint32_t>(val.u) + 1 : 0u;
                        break;
                    }
                    case FieldKind::VlbPos:
                        vlbs.at(static_cast<size_t>(obj.u)).pos = static_cast<int32_t>(val.u); break;
                    case FieldKind::VlbSpan:
                        require(val.kind == CellKind::Span, "invalid Vlb _span store");
                        vlbs.at(static_cast<size_t>(obj.u)).span = val.span;
                        break;
                    case FieldKind::ProbMapWord:
                        prob_maps.at(static_cast<size_t>(obj.u))[st.aux] = static_cast<uint32_t>(val.u); break;
                    case FieldKind::RuntimeHandleField:
                        slot_ref(obj) = {CellKind::RuntimeHandle, val.u}; break;
                    case FieldKind::TypeHandleField:
                        slot_ref(obj) = {CellKind::TypeHandle, val.u}; break;
                    default: throw StorageError{3, "unsupported stfld in string ops"};
                    }
                    break;
                }
                case 0x7a: { // throw
                    const auto ex_cell = pop();
                    require(ex_cell.kind == CellKind::Exception, "invalid thrown exception in string ops");
                    const auto& ex = exceptions.at(static_cast<size_t>(ex_cell.u));
                    emit_throw(m, ins);
                    throw LinkedStringOps::Failure{
                        {6, m.token, ins.il, ex.type, &graph.core->image},
                        ex.param, ex.msg, ex.actual, ex.has_actual};
                }
                case 0x28: case 0x6f: case 0x73: { // call / callvirt / newobj
                    std::array<Cell, max_args> call_args{};
                    if (st.callee >= 0) {
                        const auto& cb = graph.bodies[st.callee];
                        const bool is_newobj = (op == 0x73);
                        const uint32_t explicit_n = is_newobj ? (cb.param_count - 1) : cb.param_count;
                        for (uint32_t a = explicit_n; a > 0; --a)
                            call_args[is_newobj ? a : (a - 1)] = pop();
                        // Special handling for Vlb _span FrameSlotRef (0x80000000u | vlb_id):
                        // Materialize temporary Span local in current frame? No — handle in a tiny helper!
                        Cell temp_vlb_span{};
                        bool is_vlb_span_recv = false;
                        size_t vlb_idx = 0;
                        if (!is_newobj && cb.param_count > 0 && call_args[0].kind == CellKind::FrameSlotRef &&
                            (call_args[0].u & 0x80000000u)) {
                            is_vlb_span_recv = true;
                            vlb_idx = static_cast<size_t>(call_args[0].u & 0x7fffffffu);
                            temp_vlb_span = {CellKind::Span, 0, vlbs.at(vlb_idx).span};
                            // Place into a scratch slot at end of frames[fi].locals!
                            frames[fi].locals[max_locals - 1] = temp_vlb_span;
                            Cell sref{};
                            sref.kind = CellKind::FrameSlotRef;
                            sref.u = fi;
                            sref.span.id = max_locals - 1;
                            sref.span.writable = false;
                            call_args[0] = sref;
                        }
                        if (is_newobj) {
                            // Value-type constructor (ReadOnlySpan/Span/RuntimeTypeHandle/TypeHandle):
                            // allocate scratch local slot in current frame, pass FrameSlotRef as arg 0, return slot value!
                            frames[fi].locals[max_locals - 1] = {CellKind::Span, 0, {}};
                            Cell sref{};
                            sref.kind = CellKind::FrameSlotRef;
                            sref.u = fi;
                            sref.span.id = max_locals - 1;
                            sref.span.writable = false;
                            call_args[0] = sref;
                        } else if (op == 0x6f && !ins.constraint && cb.param_count > 0) {
                            const auto& recv = call_args[0];
                            if ((recv.kind == CellKind::String || recv.kind == CellKind::StringArray ||
                                 recv.kind == CellKind::CharArray) && !recv.u) {
                                emit_throw(m, ins);
                                throw LinkedStringOps::Failure{{6, m.token, ins.il, "System.NullReferenceException", &graph.core->image}};
                            }
                        }
                        if (trace) trace(m, ins, *cb.function.method, "enter");
                        Cell res{};
                        try {
                            res = exec(st.callee, call_args, depth - 1);
                        } catch (...) {
                            if (trace) trace(m, ins, *cb.function.method, "unwind");
                            throw;
                        }
                        if (trace) trace(m, ins, *cb.function.method, "return");
                        if (is_vlb_span_recv) {
                            vlbs.at(vlb_idx).span = frames[fi].locals[max_locals - 1].span;
                        }
                        if (is_newobj) {
                            auto built = frames[fi].locals[max_locals - 1];
                            if (built.kind == CellKind::Span && !built.span.elem_size && cb.elem != Elem::None)
                                built.span.elem_size = static_cast<uint8_t>(elem_bytes(cb.elem));
                            push(built);
                        } else if (!cb.returns_void) {
                            push(res);
                        }
                    } else {
                        const auto& cm = *st.service_method;
                        const bool is_newobj = (op == 0x73);
                        const bool has_this = !(cm.flags & 0x10u);
                        const uint32_t explicit_n = is_newobj ? cm.parameter_count :
                            (cm.parameter_count + (has_this ? 1u : 0u));
                        for (uint32_t a = explicit_n; a > 0; --a)
                            call_args[is_newobj ? a : (a - 1)] = pop();
                        const auto res = invoke_service(m, ins, st, call_args, depth - 1);
                        if (res.kind != CellKind::Void) push(res);
                    }
                    break;
                }
                default:
                    throw ir::Error{5, m.token, ins.il, "unsupported runtime opcode in string ops", &graph.core->image};
                }
                pc = next;
            }
        } catch (...) {
            pop_frame();
            throw;
        }
        pop_frame();
        throw StorageError{3, "CoreLib string op fell off end of method"};
    }
};

}  // namespace string_ops_il

bool LinkedStringOps::candidate(const Call& call) {
    if (call.builtin == Builtin::StringExtra) {
        const auto op = static_cast<StringOp>(call.id);
        switch (op) {
        case StringOp::SplitChars:
        case StringOp::SplitCharsOptions:
        case StringOp::SplitChar:
        case StringOp::SplitSpan:
        case StringOp::SplitStrings:
        case StringOp::SplitText:
        case StringOp::ConcatSpans:
            return true;
        case StringOp::ConcatArray:
            return call.signature.parameters.size() == 1 &&
                   call.signature.parameters[0] == Type{Kind::StringArray};
        case StringOp::JoinChar:
        case StringOp::JoinText:
            return (call.signature.parameters.size() == 2 || call.signature.parameters.size() == 4) &&
                   call.signature.parameters[1] == Type{Kind::StringArray};
        default:
            return false;
        }
    }
    if (call.builtin == Builtin::StringJoin) {
        return !call.signature.instance && !call.signature.parameters.empty() &&
               call.signature.parameters.back() == Type{Kind::ReadOnlyStringSpan};
    }
    return false;
}

bool LinkedStringOps::matches_signature(const Module& source, uint32_t token,
                                        const metadata::MemberIdentity& ref) {
    if (ref.type != "System.String" || (token >> 24) != 10) return false;
    const auto row = token & 0xffffffu;
    const auto blob = source.tables.blob(source.tables.get(10, row, 2));
    const auto fresh = [&]() { return Shape(source, blob); };
    const auto ros_char = [](Shape& s) {
        return s.take({0x15, 0x11}) && s.runtime("ReadOnlySpan`1") && s.take({1, 3});
    };
    const auto ros_str = [](Shape& s) {
        return s.take({0x15, 0x11}) && s.runtime("ReadOnlySpan`1") && s.take({1, 0x0e});
    };
    const auto split_opts = [](Shape& s) {
        return s.take({0x11}) && s.runtime("StringSplitOptions") && s.end();
    };
    if (ref.name == "Split") {
        if (auto s = fresh(); s.end({0x20, 1, 0x1d, 0x0e, 0x1d, 3})) return true;
        if (auto s = fresh(); s.end({0x20, 2, 0x1d, 0x0e, 0x1d, 3, 8})) return true;
        if (auto s = fresh(); s.take({0x20, 1, 0x1d, 0x0e}) && ros_char(s) && s.end()) return true;
        for (uint8_t n : {uint8_t{2}, uint8_t{3}}) {
            auto s = fresh();
            if (!s.take({0x20, n, 0x1d, 0x0e})) continue;
            (void)s.take({0x1d});
            if (!s.take({3}) && !s.take({0x0e})) continue;
            if (n == 3 && !s.take({8})) continue;
            if (split_opts(s)) return true;
        }
        return false;
    }
    if (ref.name == "Join") {
        if (auto s = fresh(); s.end({0, 2, 0x0e, 3, 0x1d, 0x0e})) return true;
        if (auto s = fresh(); s.end({0, 2, 0x0e, 0x0e, 0x1d, 0x0e})) return true;
        if (auto s = fresh(); s.end({0, 4, 0x0e, 3, 0x1d, 0x0e, 8, 8})) return true;
        if (auto s = fresh(); s.end({0, 4, 0x0e, 0x0e, 0x1d, 0x0e, 8, 8})) return true;
        if (auto s = fresh(); s.take({0, 2, 0x0e}) && (s.take({3}) || s.take({0x0e})) && ros_str(s) && s.end())
            return true;
        return false;
    }
    if (ref.name == "Concat") {
        if (auto s = fresh(); s.end({0, 1, 0x0e, 0x1d, 0x0e})) return true;
        if (auto s = fresh(); s.take({0, 1, 0x0e}) && ros_str(s) && s.end()) return true;
        for (uint8_t n = 2; n <= 4; ++n) {
            auto s = fresh();
            if (!s.take({0, n, 0x0e})) continue;
            bool ok = true;
            for (uint8_t i = 0; i < n && ok; ++i) ok = ros_char(s);
            if (ok && s.end()) return true;
        }
        return false;
    }
    return false;
}

LinkedStringOps::LinkedStringOps(const Module& core, uint32_t declaration)
    : graph_(std::make_shared<Graph>(core, declaration)) {}

const Method& LinkedStringOps::target() const { return *graph_->bodies[graph_->root].function.method; }
const Image& LinkedStringOps::image() const { return graph_->core->image; }
size_t LinkedStringOps::bytes() const { return graph_->bytes; }
bool LinkedStringOps::returns_array() const { return graph_->returns_array; }
bool LinkedStringOps::is_instance() const { return graph_->is_instance; }
uint32_t LinkedStringOps::parameter_count() const { return graph_->param_count; }

uint32_t LinkedStringOps::execute(const std::vector<Input>& inputs, StringPool& strings, Chars& chars,
                                  uint64_t& budget, uint32_t depth, const Trace& trace,
                                  const Resource& resource) const {
    string_ops_il::Runner runner(*graph_, strings, chars, budget, trace, resource);
    return runner.run_root(inputs, depth);
}

}  // namespace novaclr::vm::typed
