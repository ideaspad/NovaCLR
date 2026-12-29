#include "vm/typed/linked_convert_base64.h"

#include "metadata/field_data.h"
#include "metadata/generic_constraints.h"
#include "metadata/member_ref.h"
#include "metadata/signature.h"
#include "metadata/type_spec.h"
#include "metadata/user_string.h"
#include "vm/typed/binary.h"
#include "vm/typed/char_span.h"
#include "vm/typed/linked_array_empty.h"
#include "vm/typed/linked_format.h"
#include "vm/typed/plan.h"
#include "vm/typed/storage.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {
namespace convert_base64_detail {

using BytesVec = std::vector<uint8_t>;

constexpr uint32_t op_base64 = 0x20000u;
constexpr uint32_t op_unbase64 = 0x20001u;
constexpr uint32_t max_locals = 20;
constexpr uint32_t max_stack = 16;
constexpr uint32_t max_localloc = 1024;

// Canonical closed-graph method roles (zero hardcoded MethodDef RIDs).
enum class Id : uint8_t {
    // 12 public System.Convert Base64 roots
    ToB64Arr = 0,
    ToB64ArrOpt,
    ToB64ArrRange,
    ToB64ArrRangeOpt,
    ToB64SpanOpt,
    ToB64CharArr,
    ToB64CharArrOpt,
    TryToB64Chars,
    FromB64Str,
    TryFromB64Str,
    TryFromB64Chars,
    FromB64CharArr,
    RootCount,

    // Private System.Convert Base64 helpers
    ConvertToB64Arr = RootCount,
    CalcOutLen,
    CopyWithoutWs,
    IsSpace,
    FromB64CharPtr,
    ComputeResultLen,
    TryDecodeUtf16,
    Decode,
    WriteThreeLow,
    GetDecodingMap,

    // Math / ValueTuple / String / MemoryExtensions
    MathDivRemU32,
    ValueTupleCtor,
    StringFastAlloc,
    StringGetPinnable,
    StringGetRaw,
    StringGetLen,
    MemExtAsSpan,

    // ReadOnlySpan<T> / Span<T> / MemoryMarshal managed IL
    RosCtorArray,
    RosCtorArraySlice,
    RosCtorPtrLen,
    RosCtorRefLen,
    RosGetItem,
    RosGetLen,
    RosGetPinnable,
    RosSlice1,
    SpanCtorArray,
    SpanCtorPtrLen,
    SpanCtorRefLen,
    SpanGetItem,
    SpanGetLen,
    SpanImplicitArray,
    SpanImplicitRos,
    SpanSlice1,
    SpanSlice2,
    MarshalGetRefSpan,
    MarshalGetRefRos,

    // Exceptions / ThrowHelper / SR / Int32
    NullThrowIfNull,
    NullThrow,
    RangeThrowIfNegative,
    RangeThrowNegative,
    RangeThrowIfGreater,
    RangeThrowGreater,
    Int32IsNegative,
    Int32CompareTo,
    ThrowHelperNull,
    ThrowHelperArgName,
    SrEnumIllegalVal,
    SrBadBase64Char,
    SrMustBeNonNegative,
    SrMustBeLessOrEqual,

    // Type / RuntimeType / RuntimeTypeHandle / TypeHandle / MethodTable / GC
    TypeGetIsValueType,
    RuntimeTypeIsValueTypeImpl,
    RuntimeTypeGetHandle,
    RuntimeTypeGetNativeHandle,
    RuntimeHandleCtor,
    RuntimeHandleGetValue,
    RuntimeHandleToIntPtr,
    TypeHandleOf,
    TypeHandleCtor,
    TypeHandleIsTypeDesc,
    TypeHandleAsMt,
    MtIsValueType,
    GcKeepAlive,

    // Services and virtual declaration slots (no managed body executed directly)
    FirstService,
    ArrayEmpty = FirstService,
    FastAllocInternal,
    Vec128Hw,
    IsRefOrContainsRefs,
    UnsafeAddInt,
    UnsafeAddNuint,
    UnsafeNullRef,
    ArrayDataRef,
    TypeFromHandle,
    SrGetResource,
    SrFormat1,
    SrFormat2,
    SrFormat3,
    FormatCtor,
    NullCtor,
    ArgCtor,
    RangeActualCtor,
    RangeParamCtor,
    OomCtor,
    ThrowRangeVoid,
    ThrowIndexVoid,
    TypeGetHandle,
    TypeIsValueTypeImpl,
    SignSlot,
    CompareSlot,
    Count,
};

constexpr bool is_root(Id id) { return static_cast<uint8_t>(id) < static_cast<uint8_t>(Id::RootCount); }
constexpr bool is_service(Id id) { return static_cast<uint8_t>(id) >= static_cast<uint8_t>(Id::FirstService); }

enum class K : uint8_t {
    Void,
    Int,
    Long,
    Native,
    Ptr,            // Bounded pointer / managed ref into a checked backing buffer
    IntRef,         // Managed ref to int32 (caller out param or local slot)
    Text,           // Published or draft string
    ByteArray,
    CharArray,
    RosByte,
    RosChar,
    RosSByte,
    SpanByte,
    SpanChar,
    RosByteRef,
    RosCharRef,
    RosSByteRef,
    SpanByteRef,
    SpanCharRef,
    TupleU32,       // ValueTuple<uint, uint>
    TupleU32Ref,
    BoxInt,
    RuntimeType,
    RuntimeHandle,
    RuntimeHandleRef,
    TypeHandle,
    TypeHandleRef,
    MethodTablePtr,
    FormatError,
    NullError,
    ArgError,
    RangeError,
    OomError,
};

enum class Backing : uint8_t {
    None,
    InputByteView,
    OutputByteView,
    InputCharView,
    OutputCharView,
    ByteArray,
    CharArray,
    String,
    DraftString,
    EncodeTable,
    DecodeTable,
    Localloc,
};

struct PtrVal {
    Backing backing = Backing::None;
    uint32_t handle = 0;
    int64_t byte_offset = 0;
    uint32_t byte_limit = 0;
    uint32_t base_offset = 0;
    bool writable = false;
};

struct SpanVal {
    PtrVal ptr{};
    uint32_t length = 0;
    uint8_t elem_size = 1;  // 1 for byte/sbyte, 2 for char
    bool writable = false;
};

struct Cell {
    K kind = K::Void;
    uint32_t id = 0;
    uint64_t u64 = 0;
    uint32_t aux = 0;
    PtrVal ptr{};
    SpanVal span{};
};

struct Contract {
    K result = K::Void;
    std::vector<K> parameters;
    std::vector<K> types;
};

enum class FieldKind : uint8_t {
    None,
    StringEmpty,
    StringLen,
    StringFirst,
    EncodeRva,
    DecodeRva,
    RosRef,
    RosLen,
    SpanRef,
    SpanLen,
    Tuple1,
    Tuple2,
    HandleType,
    ThAddr,
    RtHandle,
    MtFlags,
};

struct Step {
    Id callee = Id::Count;
    bool direct_call = false;
    bool service_call = false;
    bool constrained_sign = false;
    bool constrained_compare = false;
    uint8_t closed_elem = 0;  // 3=Char, 4=I1, 5=U1, 14=String
    FieldKind field = FieldKind::None;
    uint32_t token = 0;
};

struct Body {
    Function function;
    Contract contract;
    std::vector<Step> steps;
    size_t dead_begin = 0;
    size_t dead_end = 0;
    size_t dead2_begin = 0;
    size_t dead2_end = 0;
};

struct Spec {
    std::string_view owner;
    std::string_view name;
    uint16_t flags = 0;
    uint16_t impl = 0;
    BytesVec signature;
    K result = K::Void;
    std::vector<K> parameters;
};

BytesVec concat(BytesVec a, const BytesVec& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

BytesVec concat(BytesVec a, const BytesVec& b, const BytesVec& c) {
    a.insert(a.end(), b.begin(), b.end());
    a.insert(a.end(), c.begin(), c.end());
    return a;
}

void require(bool ok, const char* reason, int32_t status = 5) {
    if (!ok) throw metadata::ParseError{status, 0, reason};
}

class Binder {
public:
    explicit Binder(const Module& core) : core_(core), tables_(core.tables) {
        for (const auto& entry : core.classes) {
            const uint32_t row = entry.first & 0xffffffu;
            const auto ns = tables_.string(tables_.get(2, row, 2));
            const auto name = tables_.string(tables_.get(2, row, 1));
            const std::string full = ns.empty() ? std::string(name) : (std::string(ns) + "." + std::string(name));
            auto ins = names_.emplace(full, entry.first);
            if (!ins.second) ins.first->second = 0;
        }
    }

    uint32_t type_token(std::string_view full) const {
        const auto it = names_.find(std::string(full));
        require(it != names_.end() && it->second != 0, "missing convert base64 CoreLib type");
        return it->second;
    }

    void append_coded(BytesVec& out, uint32_t type_tok) const {
        require(type_tok >> 24 == 2, "invalid CoreLib type token");
        const uint32_t coded = (type_tok & 0xffffffu) << 2;
        if (coded < 0x80u) {
            out.push_back(static_cast<uint8_t>(coded));
        } else if (coded < 0x4000u) {
            out.push_back(static_cast<uint8_t>(0x80u | (coded >> 8)));
            out.push_back(static_cast<uint8_t>(coded & 0xffu));
        } else {
            out.push_back(static_cast<uint8_t>(0xc0u | (coded >> 24)));
            out.push_back(static_cast<uint8_t>((coded >> 16) & 0xffu));
            out.push_back(static_cast<uint8_t>((coded >> 8) & 0xffu));
            out.push_back(static_cast<uint8_t>(coded & 0xffu));
        }
    }

    BytesVec typed(BytesVec prefix, std::string_view full, const BytesVec& tail = {}) const {
        append_coded(prefix, type_token(full));
        prefix.insert(prefix.end(), tail.begin(), tail.end());
        return prefix;
    }

    bool matches_blob(uint32_t table, uint32_t row, uint32_t col, const BytesVec& expected) const {
        const auto range = tables_.blob(tables_.get(table, row, col));
        return range.size == expected.size() &&
               std::equal(expected.begin(), expected.end(), core_.image.bytes.data() + range.offset);
    }

    BytesVec read_blob(uint32_t table, uint32_t row, uint32_t col) const {
        const auto range = tables_.blob(tables_.get(table, row, col));
        const auto* ptr = core_.image.bytes.data() + range.offset;
        return BytesVec(ptr, ptr + range.size);
    }

    const Method& method(const Spec& spec) const {
        const uint32_t owner_tok = type_token(spec.owner);
        const Method* found = nullptr;
        for (const auto& entry : core_.image.methods) {
            if (entry.type != spec.owner || entry.name != spec.name ||
                !matches_blob(6, entry.token & 0xffffffu, 4, spec.signature))
                continue;
            const uint32_t row = entry.token & 0xffffffu;
            require(!found && entry.token >> 24 == 6 && core_.owners.at(entry.token) == owner_tok &&
                    entry.flags == spec.flags && entry.impl_flags == spec.impl &&
                    tables_.get(6, row, 2) == spec.flags && tables_.get(6, row, 1) == spec.impl &&
                    tables_.get(6, row, 0) == entry.rva && tables_.string(tables_.get(6, row, 3)) == spec.name,
                    "invalid or duplicate convert base64 MethodDef");
            found = &entry;
        }
        require(found != nullptr, "convert base64 MethodDef not found");
        return *found;
    }

    uint32_t field(std::string_view owner, std::string_view name, uint16_t flags, const BytesVec& sig) const {
        const uint32_t row = type_token(owner) & 0xffffffu;
        const uint32_t first = tables_.get(2, row, 4);
        const uint32_t end = row == tables_.count(2) ? tables_.count(4) + 1 : tables_.get(2, row + 1, 4);
        uint32_t found = 0;
        for (uint32_t i = first; i < end; ++i) {
            if (tables_.string(tables_.get(4, i, 1)) != name) continue;
            require(!found && tables_.get(4, i, 0) == flags && matches_blob(4, i, 2, sig),
                    "invalid convert base64 field declaration");
            found = 0x04000000u | i;
        }
        require(found != 0, "missing convert base64 field");
        return found;
    }

    Function body(const Method& m, size_t& total_bytes) const {
        const auto header = core_.pe.method_body(m.rva, tables_.offset(6, m.token & 0xffffffu, 0),
                                                 {tables_.count(1), tables_.count(2), tables_.count(27)});
        require(m.rva && m.il_size > 0 && m.il_size <= 2048 && !m.has_sections && !header.has_sections &&
                header.il.offset == m.il_offset && header.il.size == m.il_size &&
                header.local_signature == m.local_signature && header.max_stack == m.max_stack &&
                m.max_stack <= max_stack && !(m.impl_flags & 0x1007u) && !(m.flags & 0x2400u),
                "invalid convert base64 frame header");
        total_bytes += m.il_size;
        Function fn{};
        fn.method = &m;
        fn.owner = core_.owners.at(m.token);
        fn.origin = &core_.image;
        decode(core_, fn);
        require(!fn.code.empty(), "empty convert base64 body");
        return fn;
    }

    std::vector<K> parse_locals(const Method& m, uint32_t ros_tok, uint32_t span_tok,
                                uint32_t th_tok, uint32_t rh_tok, uint32_t rt_tok, uint32_t mt_tok) const {
        if (!m.local_signature) return {};
        require(m.local_signature >> 24 == 0x11, "invalid local signature token");
        const auto blob = read_blob(17, m.local_signature & 0xffffffu, 0);
        size_t pos = 0;
        auto read_u = [&]() -> uint32_t {
            require(pos < blob.size(), "truncated local signature");
            const uint8_t b0 = blob[pos++];
            if ((b0 & 0x80u) == 0) return b0;
            require(pos < blob.size(), "truncated local compressed int");
            if ((b0 & 0xc0u) == 0x80u) return ((uint32_t)(b0 & 0x3fu) << 8) | blob[pos++];
            require(pos + 2 < blob.size(), "truncated local 4-byte int");
            const uint32_t b1 = blob[pos++];
            const uint32_t b2 = blob[pos++];
            const uint32_t b3 = blob[pos++];
            return ((uint32_t)(b0 & 0x1fu) << 24) | (b1 << 16) | (b2 << 8) | b3;
        };
        require(read_u() == 7, "invalid local signature header");
        const uint32_t count = read_u();
        require(count <= max_locals, "convert base64 local limit");
        std::vector<K> result;
        result.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            uint32_t tag = read_u();
            while (tag == 0x45u || tag == 0x1fu || tag == 0x20u) {
                if (tag == 0x1fu || tag == 0x20u) (void)read_u();
                tag = read_u();
            }
            if (tag == 2 || tag == 3 || tag == 4 || tag == 5 || tag == 6 || tag == 7 || tag == 8 || tag == 9) {
                result.push_back(K::Int);
            } else if (tag == 10 || tag == 11) {
                result.push_back(K::Long);
            } else if (tag == 0x18 || tag == 0x19) {
                result.push_back(K::Native);
            } else if (tag == 14) {
                result.push_back(K::Text);
            } else if (tag == 0x0f || tag == 0x10) {
                const uint32_t inner = read_u();
                if (inner == 3 || inner == 4 || inner == 5 || inner == 1) {
                    result.push_back(K::Ptr);
                } else if (inner == 0x13) {
                    (void)read_u();
                    result.push_back(K::Ptr);
                } else if (inner == 0x11) {
                    const uint32_t tok = decode_type_coded(read_u());
                    require(tok == mt_tok, "unsupported local pointer type");
                    result.push_back(K::MethodTablePtr);
                } else {
                    throw metadata::ParseError{5, 0, "unsupported local pointer target"};
                }
            } else if (tag == 0x1d) {
                const uint32_t elem = read_u();
                if (elem == 5) result.push_back(K::ByteArray);
                else if (elem == 3) result.push_back(K::CharArray);
                else throw metadata::ParseError{5, 0, "unsupported local array type"};
            } else if (tag == 0x11 || tag == 0x12) {
                const uint32_t tok = decode_type_coded(read_u());
                if (tok == th_tok) result.push_back(K::TypeHandle);
                else if (tok == rh_tok) result.push_back(K::RuntimeHandle);
                else if (tok == rt_tok) result.push_back(K::RuntimeType);
                else throw metadata::ParseError{5, 0, "unsupported local value/class type"};
            } else if (tag == 0x15) {
                const uint32_t kind = read_u();
                require(kind == 0x11, "unsupported generic local kind");
                const uint32_t def = decode_type_coded(read_u());
                const uint32_t arity = read_u();
                require(arity == 1, "unsupported generic local arity");
                const uint32_t elem = read_u();
                if (def == ros_tok) {
                    if (elem == 5) result.push_back(K::RosByte);
                    else if (elem == 3) result.push_back(K::RosChar);
                    else if (elem == 4) result.push_back(K::RosSByte);
                    else throw metadata::ParseError{5, 0, "unsupported ReadOnlySpan local element"};
                } else if (def == span_tok) {
                    if (elem == 5) result.push_back(K::SpanByte);
                    else if (elem == 3) result.push_back(K::SpanChar);
                    else throw metadata::ParseError{5, 0, "unsupported Span local element"};
                } else {
                    throw metadata::ParseError{5, 0, "unsupported generic local type"};
                }
            } else {
                throw metadata::ParseError{5, 0, "unsupported convert base64 local type"};
            }
        }
        require(pos == blob.size(), "trailing convert base64 local signature bytes");
        return result;
    }

    static uint32_t decode_type_coded(uint32_t coded) {
        static constexpr uint32_t tables[] = {0x02000000u, 0x01000000u, 0x1b000000u};
        const uint32_t tag = coded & 3u;
        require(tag < 3 && (coded >> 2) != 0, "invalid coded TypeDefOrRef");
        return tables[tag] | (coded >> 2);
    }

    const Module& core() const { return core_; }

private:
    const Module& core_;
    const metadata::Tables& tables_;
    std::map<std::string, uint32_t> names_;
};

struct DraftString {
    std::u16string chars;
    std::vector<uint8_t> written;
};

struct RuntimeContext {
    const LinkedConvertBase64::Input& input;
    LinkedConvertBase64::Host& host;
    const Module& core;
    const std::vector<uint8_t>& encode_table;
    const std::vector<uint8_t>& decode_table;
    std::vector<DraftString> drafts;
    std::vector<std::vector<uint8_t>> locallocs;

    static constexpr uint32_t draft_bit = 0x80000000u;

    uint32_t create_draft(int32_t len, uint32_t method_tok, uint32_t il_off) {
        if (len < 0) throw ir::Error{3, method_tok, il_off, "negative string allocation", &core.image};
        const uint32_t idx = static_cast<uint32_t>(drafts.size());
        drafts.push_back({std::u16string(static_cast<size_t>(len), u'\0'),
                          std::vector<uint8_t>(static_cast<size_t>(len), 0)});
        return draft_bit | idx;
    }

    uint32_t publish_text(uint32_t id, uint32_t method_tok, uint32_t il_off) {
        if ((id & draft_bit) == 0) return id;
        const auto& d = drafts.at(id & ~draft_bit);
        for (uint8_t w : d.written) {
            if (!w) throw StorageError{3, "incomplete string construction"};
        }
        (void)method_tok;
        (void)il_off;
        return host.strings.create(d.chars);
    }

    uint32_t text_length(uint32_t id) const {
        if (!id) return 0;
        if (id & draft_bit) return static_cast<uint32_t>(drafts.at(id & ~draft_bit).chars.size());
        return static_cast<uint32_t>(host.strings.text(id).size());
    }

    PtrVal create_localloc(uint32_t size, uint32_t method_tok, uint32_t il_off) {
        if (size == 0 || size > max_localloc)
            throw ir::Error{7, method_tok, il_off, "convert base64 localloc limit", &core.image};
        const uint32_t idx = static_cast<uint32_t>(locallocs.size());
        locallocs.emplace_back(size, uint8_t{0});
        return {Backing::Localloc, idx, 0, size, 0, true};
    }

    uint8_t read_u8(const PtrVal& p, uint32_t method_tok, uint32_t il_off) const {
        if (p.backing == Backing::None || p.byte_offset < 0 ||
            static_cast<uint64_t>(p.byte_offset) + 1 > p.byte_limit)
            throw ir::Error{3, method_tok, il_off, "convert base64 byte read out of bounds", &core.image};
        const uint32_t off = static_cast<uint32_t>(p.byte_offset);
        switch (p.backing) {
        case Backing::InputByteView:
            return input.source_bytes.read(off);
        case Backing::OutputByteView:
            return input.dest_bytes.read(off);
        case Backing::ByteArray:
            return host.bytes.read(p.handle, off);
        case Backing::EncodeTable:
            return encode_table[off];
        case Backing::DecodeTable:
            return decode_table[off];
        case Backing::Localloc:
            return locallocs.at(p.handle)[off];
        default:
            throw ir::Error{3, method_tok, il_off, "invalid convert base64 byte backing", &core.image};
        }
    }

    uint16_t read_u16(const PtrVal& p, uint32_t method_tok, uint32_t il_off) const {
        if (p.backing == Backing::None || p.byte_offset < 0 || (p.byte_offset & 1) != 0 ||
            static_cast<uint64_t>(p.byte_offset) + 2 > p.byte_limit)
            throw ir::Error{3, method_tok, il_off, "convert base64 char read out of bounds", &core.image};
        const uint32_t idx = static_cast<uint32_t>(p.byte_offset / 2);
        switch (p.backing) {
        case Backing::InputCharView: {
            const auto view = host.chars.view(p.handle, p.base_offset, p.byte_limit / 2, host.strings);
            return static_cast<uint16_t>(view[idx]);
        }
        case Backing::OutputCharView:
            return host.chars.read(p.handle, p.base_offset + idx);
        case Backing::CharArray:
            return host.chars.read(p.handle, idx);
        case Backing::String:
            return static_cast<uint16_t>(host.strings.text(p.handle)[idx]);
        case Backing::DraftString:
            return static_cast<uint16_t>(drafts.at(p.handle).chars[idx]);
        case Backing::Localloc: {
            const auto& buf = locallocs.at(p.handle);
            const uint32_t off = static_cast<uint32_t>(p.byte_offset);
            return static_cast<uint16_t>(buf[off] | (static_cast<uint16_t>(buf[off + 1]) << 8));
        }
        default:
            throw ir::Error{3, method_tok, il_off, "invalid convert base64 char backing", &core.image};
        }
    }

    void write_u8(const PtrVal& p, uint8_t value, uint32_t method_tok, uint32_t il_off) {
        if (!p.writable || p.backing == Backing::None || p.byte_offset < 0 ||
            static_cast<uint64_t>(p.byte_offset) + 1 > p.byte_limit)
            throw ir::Error{3, method_tok, il_off, "convert base64 byte write out of bounds", &core.image};
        const uint32_t off = static_cast<uint32_t>(p.byte_offset);
        switch (p.backing) {
        case Backing::OutputByteView:
            input.dest_bytes.write(off, value);
            return;
        case Backing::ByteArray:
            host.bytes.write(p.handle, off, value);
            return;
        case Backing::Localloc:
            locallocs.at(p.handle)[off] = value;
            return;
        default:
            throw ir::Error{3, method_tok, il_off, "invalid convert base64 byte write backing", &core.image};
        }
    }

    void write_u16(const PtrVal& p, uint16_t value, uint32_t method_tok, uint32_t il_off) {
        if (!p.writable || p.backing == Backing::None || p.byte_offset < 0 || (p.byte_offset & 1) != 0 ||
            static_cast<uint64_t>(p.byte_offset) + 2 > p.byte_limit)
            throw ir::Error{3, method_tok, il_off, "convert base64 char write out of bounds", &core.image};
        const uint32_t idx = static_cast<uint32_t>(p.byte_offset / 2);
        switch (p.backing) {
        case Backing::OutputCharView:
            host.chars.write(p.handle, p.base_offset + idx, value);
            return;
        case Backing::CharArray:
            host.chars.write(p.handle, idx, value);
            return;
        case Backing::DraftString: {
            auto& d = drafts.at(p.handle);
            d.chars[idx] = static_cast<char16_t>(value);
            d.written[idx] = 1;
            return;
        }
        case Backing::Localloc: {
            auto& buf = locallocs.at(p.handle);
            const uint32_t off = static_cast<uint32_t>(p.byte_offset);
            buf[off] = static_cast<uint8_t>(value & 0xffu);
            buf[off + 1] = static_cast<uint8_t>((value >> 8) & 0xffu);
            return;
        }
        default:
            throw ir::Error{3, method_tok, il_off, "invalid convert base64 char write backing", &core.image};
        }
    }

    PtrVal ptr_add(const PtrVal& p, int64_t delta, uint32_t method_tok, uint32_t il_off) const {
        if (p.backing == Backing::None && delta == 0) return p;
        if (p.backing == Backing::None)
            throw ir::Error{3, method_tok, il_off, "null pointer arithmetic in convert base64", &core.image};
        const int64_t next = p.byte_offset + delta;
        if (next < 0 || static_cast<uint64_t>(next) > static_cast<uint64_t>(p.byte_limit) + 16)
            throw ir::Error{3, method_tok, il_off, "pointer arithmetic overflow in convert base64", &core.image};
        PtrVal out = p;
        out.byte_offset = next;
        return out;
    }

    PtrVal string_ptr(uint32_t id) const {
        if (!id) return {};
        if (id & draft_bit) {
            const uint32_t idx = id & ~draft_bit;
            const uint32_t len = static_cast<uint32_t>(drafts.at(idx).chars.size());
            return {Backing::DraftString, idx, 0, len * 2, 0, true};
        }
        const uint32_t len = static_cast<uint32_t>(host.strings.text(id).size());
        return {Backing::String, id, 0, len * 2, 0, false};
    }

    PtrVal byte_array_ptr(uint32_t h) const {
        if (!h) return {};
        return {Backing::ByteArray, h, 0, host.bytes.size(h), 0, true};
    }

    PtrVal char_array_ptr(uint32_t h) const {
        if (!h) return {};
        return {Backing::CharArray, h, 0, host.chars.size(h) * 2, 0, true};
    }
};

class Program {
public:
    using Args = std::array<Cell, 8>;

    explicit Program(const Module& core_module) : core_(&core_module) {
        Binder bind(core_module);
        const auto& t = core_module.tables;

        constexpr std::string_view convert_type = "System.Convert";
        constexpr std::string_view opt_type = "System.Base64FormattingOptions";
        constexpr std::string_view text_type = "System.String";
        constexpr std::string_view ros_type = "System.ReadOnlySpan`1";
        constexpr std::string_view span_type_name = "System.Span`1";
        constexpr std::string_view tuple_type = "System.ValueTuple`2";
        constexpr std::string_view math_type = "System.Math";
        constexpr std::string_view mem_ext = "System.MemoryExtensions";
        constexpr std::string_view marshal_type = "System.Runtime.InteropServices.MemoryMarshal";
        constexpr std::string_view unsafe_type = "System.Runtime.CompilerServices.Unsafe";
        constexpr std::string_view rh_helpers = "System.Runtime.CompilerServices.RuntimeHelpers";
        constexpr std::string_view vec128_type = "System.Runtime.Intrinsics.Vector128";
        constexpr std::string_view throw_helper = "System.ThrowHelper";
        constexpr std::string_view arg_enum = "System.ExceptionArgument";
        constexpr std::string_view format_exc = "System.FormatException";
        constexpr std::string_view null_exc = "System.ArgumentNullException";
        constexpr std::string_view arg_exc = "System.ArgumentException";
        constexpr std::string_view range_exc = "System.ArgumentOutOfRangeException";
        constexpr std::string_view oom_exc = "System.OutOfMemoryException";
        constexpr std::string_view type_name = "System.Type";
        constexpr std::string_view runtime_type = "System.RuntimeType";
        constexpr std::string_view runtime_handle = "System.RuntimeTypeHandle";
        constexpr std::string_view type_handle = "System.Runtime.CompilerServices.TypeHandle";
        constexpr std::string_view method_table = "System.Runtime.CompilerServices.MethodTable";
        constexpr std::string_view in_attr = "System.Runtime.InteropServices.InAttribute";

        // Validate Base64FormattingOptions enum layout (int32 value__)
        (void)bind.field(opt_type, "value__", 0x606, {6, 8});

        string_type_tok = bind.type_token(text_type);
        byte_type_tok = bind.type_token("System.Byte");
        char_type_tok = bind.type_token("System.Char");
        int32_type_tok = bind.type_token("System.Int32");
        ros_type_tok = bind.type_token(ros_type);
        span_type_tok = bind.type_token(span_type_name);
        th_type_tok = bind.type_token(type_handle);
        rh_type_tok = bind.type_token(runtime_handle);
        rt_type_tok = bind.type_token(runtime_type);
        mt_type_tok = bind.type_token(method_table);

        // Signature building blocks
        const BytesVec opt_sig = bind.typed({0x11}, opt_type);
        const BytesVec ros_b = bind.typed({0x15, 0x11}, ros_type, {1, 5});
        const BytesVec ros_c = bind.typed({0x15, 0x11}, ros_type, {1, 3});
        const BytesVec ros_sb = bind.typed({0x15, 0x11}, ros_type, {1, 4});
        const BytesVec ros_t = bind.typed({0x15, 0x11}, ros_type, {1, 0x13, 0});
        const BytesVec ros_m0 = bind.typed({0x15, 0x11}, ros_type, {1, 0x1e, 0});
        const BytesVec sp_b = bind.typed({0x15, 0x11}, span_type_name, {1, 5});
        const BytesVec sp_c = bind.typed({0x15, 0x11}, span_type_name, {1, 3});
        const BytesVec sp_t = bind.typed({0x15, 0x11}, span_type_name, {1, 0x13, 0});
        const BytesVec sp_m0 = bind.typed({0x15, 0x11}, span_type_name, {1, 0x1e, 0});
        const BytesVec tuple_uu = bind.typed({0x15, 0x11}, tuple_type, {2, 9, 9});
        const BytesVec type_sig = bind.typed({0x12}, type_name);
        const BytesVec rt_sig = bind.typed({0x12}, runtime_type);
        const BytesVec rh_sig = bind.typed({0x11}, runtime_handle);
        const BytesVec th_sig = bind.typed({0x11}, type_handle);
        const BytesVec mt_ptr_sig = bind.typed({0x0f, 0x11}, method_table);
        const BytesVec in_mod = bind.typed({0x1f}, in_attr);

        auto add = [&](Id id, const Spec& spec) {
            auto& node = nodes_.at(static_cast<size_t>(id));
            const auto& m = bind.method(spec);
            node.contract.result = spec.result;
            node.contract.parameters = spec.parameters;
            if (is_service(id)) {
                node.function.method = &m;
                return;
            }
            node.function = bind.body(m, bytes);
            node.contract.types = bind.parse_locals(
                m, ros_type_tok, span_type_tok, th_type_tok, rh_type_tok, rt_type_tok, mt_type_tok);
        };

        // 12 public System.Convert Base64 roots
        add(Id::ToB64Arr, {convert_type, "ToBase64String", 0x96, 0, {0, 1, 14, 0x1d, 5}, K::Text, {K::ByteArray}});
        add(Id::ToB64ArrOpt, {convert_type, "ToBase64String", 0x96, 0,
                              concat({0, 2, 14, 0x1d, 5}, opt_sig), K::Text, {K::ByteArray, K::Int}});
        add(Id::ToB64ArrRange, {convert_type, "ToBase64String", 0x96, 0, {0, 3, 14, 0x1d, 5, 8, 8},
                                K::Text, {K::ByteArray, K::Int, K::Int}});
        add(Id::ToB64ArrRangeOpt, {convert_type, "ToBase64String", 0x96, 0,
                                   concat({0, 4, 14, 0x1d, 5, 8, 8}, opt_sig),
                                   K::Text, {K::ByteArray, K::Int, K::Int, K::Int}});
        add(Id::ToB64SpanOpt, {convert_type, "ToBase64String", 0x96, 0,
                               concat({0, 2, 14}, ros_b, opt_sig), K::Text, {K::RosByte, K::Int}});
        add(Id::ToB64CharArr, {convert_type, "ToBase64CharArray", 0x96, 0,
                               {0, 5, 8, 0x1d, 5, 8, 8, 0x1d, 3, 8},
                               K::Int, {K::ByteArray, K::Int, K::Int, K::CharArray, K::Int}});
        add(Id::ToB64CharArrOpt, {convert_type, "ToBase64CharArray", 0x96, 0,
                                  concat({0, 6, 8, 0x1d, 5, 8, 8, 0x1d, 3, 8}, opt_sig),
                                  K::Int, {K::ByteArray, K::Int, K::Int, K::CharArray, K::Int, K::Int}});
        add(Id::TryToB64Chars, {convert_type, "TryToBase64Chars", 0x96, 0,
                                concat(concat({0, 4, 2}, ros_b, sp_c), {0x10, 8}, opt_sig),
                                K::Int, {K::RosByte, K::SpanChar, K::IntRef, K::Int}});
        add(Id::FromB64Str, {convert_type, "FromBase64String", 0x96, 0, {0, 1, 0x1d, 5, 14},
                             K::ByteArray, {K::Text}});
        add(Id::TryFromB64Str, {convert_type, "TryFromBase64String", 0x96, 0,
                                concat({0, 3, 2, 14}, sp_b, {0x10, 8}),
                                K::Int, {K::Text, K::SpanByte, K::IntRef}});
        add(Id::TryFromB64Chars, {convert_type, "TryFromBase64Chars", 0x96, 0,
                                  concat(concat({0, 3, 2}, ros_c, sp_b), {0x10, 8}),
                                  K::Int, {K::RosChar, K::SpanByte, K::IntRef}});
        add(Id::FromB64CharArr, {convert_type, "FromBase64CharArray", 0x96, 0,
                                 {0, 3, 0x1d, 5, 0x1d, 3, 8, 8},
                                 K::ByteArray, {K::CharArray, K::Int, K::Int}});

        // Private System.Convert Base64 helpers
        add(Id::ConvertToB64Arr, {convert_type, "ConvertToBase64Array", 0x91, 0,
                                  {0, 5, 8, 0xf, 3, 0xf, 5, 8, 8, 2},
                                  K::Int, {K::Ptr, K::Ptr, K::Int, K::Int, K::Int}});
        add(Id::CalcOutLen, {convert_type, "ToBase64_CalculateAndValidateOutputLength", 0x91, 0,
                             {0, 2, 8, 8, 2}, K::Int, {K::Int, K::Int}});
        add(Id::CopyWithoutWs, {convert_type, "CopyToTempBufferWithoutWhiteSpace", 0x91, 0,
                                concat(concat({0, 4, 1}, ros_c, sp_c), {0x10, 8, 0x10, 8}),
                                K::Void, {K::RosChar, K::SpanChar, K::IntRef, K::IntRef}});
        add(Id::IsSpace, {convert_type, "IsSpace", 0x91, 0x100, {0, 1, 2, 3}, K::Int, {K::Int}});
        add(Id::FromB64CharPtr, {convert_type, "FromBase64CharPtr", 0x91, 0,
                                 {0, 2, 0x1d, 5, 0xf, 3, 8}, K::ByteArray, {K::Ptr, K::Int}});
        add(Id::ComputeResultLen, {convert_type, "FromBase64_ComputeResultLength", 0x91, 0,
                                   {0, 2, 8, 0xf, 3, 8}, K::Int, {K::Ptr, K::Int}});
        add(Id::TryDecodeUtf16, {convert_type, "TryDecodeFromUtf16", 0x91, 0,
                                 concat(concat({0, 4, 2}, ros_c, sp_b), {0x10, 8, 0x10, 8}),
                                 K::Int, {K::RosChar, K::SpanByte, K::IntRef, K::IntRef}});
        add(Id::Decode, {convert_type, "Decode", 0x91, 0x100, {0, 2, 8, 0x10, 3, 0x10, 4},
                         K::Int, {K::Ptr, K::Ptr}});
        add(Id::WriteThreeLow, {convert_type, "WriteThreeLowOrderBytes", 0x91, 0x100,
                                {0, 2, 1, 0x10, 5, 8}, K::Void, {K::Ptr, K::Int}});
        add(Id::GetDecodingMap, {convert_type, "get_DecodingMap", 0x891, 0,
                                 concat({0, 0}, ros_sb), K::RosSByte, {}});

        // Math / ValueTuple / String / MemoryExtensions
        add(Id::MathDivRemU32, {math_type, "DivRem", 0x96, 0x100,
                                concat({0, 2}, tuple_uu, {9, 9}), K::TupleU32, {K::Int, K::Int}});
        add(Id::ValueTupleCtor, {tuple_type, ".ctor", 0x1886, 0, {0x20, 2, 1, 0x13, 0, 0x13, 1},
                                 K::Void, {K::TupleU32Ref, K::Int, K::Int}});
        add(Id::StringFastAlloc, {text_type, "FastAllocateString", 0x93, 0, {0, 1, 14, 0x18},
                                  K::Text, {K::Native}});
        add(Id::StringGetPinnable, {text_type, "GetPinnableReference", 0x86, 0,
                                    concat({0x20, 0}, in_mod, {0x10, 3}), K::Ptr, {K::Text}});
        add(Id::StringGetRaw, {text_type, "GetRawStringData", 0x83, 0, {0x20, 0, 0x10, 3}, K::Ptr, {K::Text}});
        add(Id::StringGetLen, {text_type, "get_Length", 0x886, 0, {0x20, 0, 8}, K::Int, {K::Text}});
        add(Id::MemExtAsSpan, {mem_ext, "AsSpan", 0x96, 0x100, concat({0, 1}, ros_c, {14}),
                               K::RosChar, {K::Text}});

        // ReadOnlySpan<T> / Span<T> / MemoryMarshal
        add(Id::RosCtorArray, {ros_type, ".ctor", 0x1886, 0x100, {0x20, 1, 1, 0x1d, 0x13, 0},
                               K::Void, {K::RosByteRef, K::ByteArray}});
        add(Id::RosCtorArraySlice, {ros_type, ".ctor", 0x1886, 0x100, {0x20, 3, 1, 0x1d, 0x13, 0, 8, 8},
                                    K::Void, {K::RosByteRef, K::ByteArray, K::Int, K::Int}});
        add(Id::RosCtorPtrLen, {ros_type, ".ctor", 0x1886, 0x100, {0x20, 2, 1, 0xf, 1, 8},
                                K::Void, {K::RosByteRef, K::Ptr, K::Int}});
        add(Id::RosCtorRefLen, {ros_type, ".ctor", 0x1883, 0x100, {0x20, 2, 1, 0x10, 0x13, 0, 8},
                                K::Void, {K::RosByteRef, K::Ptr, K::Int}});
        add(Id::RosGetItem, {ros_type, "get_Item", 0x886, 0x100,
                             concat({0x20, 1}, in_mod, {0x10, 0x13, 0, 8}), K::Ptr, {K::RosCharRef, K::Int}});
        add(Id::RosGetLen, {ros_type, "get_Length", 0x886, 0, {0x20, 0, 8}, K::Int, {K::RosByteRef}});
        add(Id::RosGetPinnable, {ros_type, "GetPinnableReference", 0x86, 0,
                                 concat({0x20, 0}, in_mod, {0x10, 0x13, 0}), K::Ptr, {K::RosByteRef}});
        add(Id::RosSlice1, {ros_type, "Slice", 0x86, 0x100, concat({0x20, 1}, ros_t, {8}),
                            K::RosChar, {K::RosCharRef, K::Int}});
        add(Id::SpanCtorArray, {span_type_name, ".ctor", 0x1886, 0x100, {0x20, 1, 1, 0x1d, 0x13, 0},
                                K::Void, {K::SpanByteRef, K::ByteArray}});
        add(Id::SpanCtorPtrLen, {span_type_name, ".ctor", 0x1886, 0x100, {0x20, 2, 1, 0xf, 1, 8},
                                 K::Void, {K::SpanCharRef, K::Ptr, K::Int}});
        add(Id::SpanCtorRefLen, {span_type_name, ".ctor", 0x1883, 0x100, {0x20, 2, 1, 0x10, 0x13, 0, 8},
                                 K::Void, {K::SpanByteRef, K::Ptr, K::Int}});
        add(Id::SpanGetItem, {span_type_name, "get_Item", 0x886, 0x100, {0x20, 1, 0x10, 0x13, 0, 8},
                              K::Ptr, {K::SpanCharRef, K::Int}});
        add(Id::SpanGetLen, {span_type_name, "get_Length", 0x886, 0, {0x20, 0, 8}, K::Int, {K::SpanByteRef}});
        add(Id::SpanImplicitArray, {span_type_name, "op_Implicit", 0x896, 0,
                                    concat({0, 1}, sp_t, {0x1d, 0x13, 0}), K::SpanByte, {K::ByteArray}});
        add(Id::SpanImplicitRos, {span_type_name, "op_Implicit", 0x896, 0,
                                  concat({0, 1}, ros_t, sp_t), K::RosChar, {K::SpanChar}});
        add(Id::SpanSlice1, {span_type_name, "Slice", 0x86, 0x100, concat({0x20, 1}, sp_t, {8}),
                             K::SpanByte, {K::SpanByteRef, K::Int}});
        add(Id::SpanSlice2, {span_type_name, "Slice", 0x86, 0x100, concat({0x20, 2}, sp_t, {8, 8}),
                             K::SpanChar, {K::SpanCharRef, K::Int, K::Int}});
        add(Id::MarshalGetRefSpan, {marshal_type, "GetReference", 0x96, 0,
                                    concat({0x10, 1, 1, 0x10, 0x1e, 0}, sp_m0), K::Ptr, {K::SpanByte}});
        add(Id::MarshalGetRefRos, {marshal_type, "GetReference", 0x96, 0,
                                   concat({0x10, 1, 1, 0x10, 0x1e, 0}, ros_m0), K::Ptr, {K::RosByte}});

        // Exceptions / ThrowHelper / SR / Int32
        add(Id::NullThrowIfNull, {null_exc, "ThrowIfNull", 0x96, 0, {0, 2, 1, 28, 14}, K::Void, {K::ByteArray, K::Text}});
        add(Id::NullThrow, {null_exc, "Throw", 0x93, 0, {0, 1, 1, 14}, K::Void, {K::Text}});
        add(Id::RangeThrowIfNegative, {range_exc, "ThrowIfNegative", 0x96, 0, {0x10, 1, 2, 1, 0x1e, 0, 14},
                                       K::Void, {K::Int, K::Text}});
        add(Id::RangeThrowNegative, {range_exc, "ThrowNegative", 0x91, 0, {0x10, 1, 2, 1, 0x1e, 0, 14},
                                     K::Void, {K::Int, K::Text}});
        add(Id::RangeThrowIfGreater, {range_exc, "ThrowIfGreaterThan", 0x96, 0,
                                      {0x10, 1, 3, 1, 0x1e, 0, 0x1e, 0, 14}, K::Void, {K::Int, K::Int, K::Text}});
        add(Id::RangeThrowGreater, {range_exc, "ThrowGreater", 0x91, 0,
                                    {0x10, 1, 3, 1, 0x1e, 0, 0x1e, 0, 14}, K::Void, {K::Int, K::Int, K::Text}});
        add(Id::Int32IsNegative, {"System.Int32", "IsNegative", 0x96, 0, {0, 1, 2, 8}, K::Int, {K::Int}});
        add(Id::Int32CompareTo, {"System.Int32", "CompareTo", 0x1e6, 0, {0x20, 1, 8, 8}, K::Int, {K::IntRef, K::Int}});
        add(Id::ThrowHelperNull, {throw_helper, "ThrowArgumentNullException", 0x93, 0,
                                  bind.typed({0, 1, 1, 0x11}, arg_enum), K::Void, {K::Int}});
        add(Id::ThrowHelperArgName, {throw_helper, "GetArgumentName", 0x91, 0,
                                     bind.typed({0, 1, 14, 0x11}, arg_enum), K::Text, {K::Int}});
        add(Id::SrEnumIllegalVal, {"System.SR", "get_Arg_EnumIllegalVal", 0x893, 0, {0, 0, 14}, K::Text, {}});
        add(Id::SrBadBase64Char, {"System.SR", "get_Format_BadBase64Char", 0x893, 0, {0, 0, 14}, K::Text, {}});
        add(Id::SrMustBeNonNegative, {"System.SR", "get_ArgumentOutOfRange_Generic_MustBeNonNegative",
                                      0x893, 0, {0, 0, 14}, K::Text, {}});
        add(Id::SrMustBeLessOrEqual, {"System.SR", "get_ArgumentOutOfRange_Generic_MustBeLessOrEqual",
                                      0x893, 0, {0, 0, 14}, K::Text, {}});

        // Type / RuntimeType / TypeHandle / MethodTable / GC
        add(Id::TypeGetIsValueType, {type_name, "get_IsValueType", 0x886, 0, {0x20, 0, 2}, K::Int, {K::RuntimeType}});
        add(Id::RuntimeTypeIsValueTypeImpl, {runtime_type, "IsValueTypeImpl", 0xc4, 0, {0x20, 0, 2},
                                             K::Int, {K::RuntimeType}});
        add(Id::RuntimeTypeGetHandle, {runtime_type, "get_TypeHandle", 0x8c6, 0,
                                       concat({0x20, 0}, rh_sig), K::RuntimeHandle, {K::RuntimeType}});
        add(Id::RuntimeTypeGetNativeHandle, {runtime_type, "GetNativeTypeHandle", 0x83, 0,
                                             concat({0x20, 0}, th_sig), K::TypeHandle, {K::RuntimeType}});
        add(Id::RuntimeHandleCtor, {runtime_handle, ".ctor", 0x1883, 0,
                                    concat({0x20, 1, 1}, rt_sig), K::Void, {K::RuntimeHandleRef, K::RuntimeType}});
        add(Id::RuntimeHandleGetValue, {runtime_handle, "get_Value", 0x886, 0,
                                        {0x20, 0, 0x18}, K::Native, {K::RuntimeHandleRef}});
        add(Id::RuntimeHandleToIntPtr, {runtime_handle, "ToIntPtr", 0x96, 0,
                                        concat({0, 1, 0x18}, rh_sig), K::Native, {K::RuntimeHandle}});
        add(Id::TypeHandleOf, {type_handle, "TypeHandleOf", 0x96, 0x100,
                               concat({0x10, 1, 0}, th_sig), K::TypeHandle, {}});
        add(Id::TypeHandleCtor, {type_handle, ".ctor", 0x1886, 0x100, {0x20, 1, 1, 0xf, 1},
                                 K::Void, {K::TypeHandleRef, K::Native}});
        add(Id::TypeHandleIsTypeDesc, {type_handle, "get_IsTypeDesc", 0x886, 0x100, {0x20, 0, 2},
                                       K::Int, {K::TypeHandleRef}});
        add(Id::TypeHandleAsMt, {type_handle, "AsMethodTable", 0x86, 0x100,
                                 concat({0x20, 0}, mt_ptr_sig), K::MethodTablePtr, {K::TypeHandleRef}});
        add(Id::MtIsValueType, {method_table, "get_IsValueType", 0x886, 0, {0x20, 0, 2},
                                K::Int, {K::MethodTablePtr}});
        add(Id::GcKeepAlive, {"System.GC", "KeepAlive", 0x96, 0x8, {0, 1, 1, 28}, K::Void, {K::RuntimeType}});

        // Services & virtual slots
        add(Id::ArrayEmpty, {"System.Array", "Empty", 0x96, 0, {0x10, 1, 0, 0x1d, 0x1e, 0}, K::ByteArray, {}});
        array_empty_ = std::make_unique<LinkedArrayEmpty>(
            core_module, at(Id::ArrayEmpty).function.method->token, bind.type_token("System.Array"), Kind::ByteArray);
        add(Id::FastAllocInternal, {text_type, "FastAllocateString", 0x93, 0x1000,
                                    concat({0, 2, 14}, mt_ptr_sig, {0x18}), K::Text, {K::MethodTablePtr, K::Native}});
        add(Id::Vec128Hw, {vec128_type, "get_IsHardwareAccelerated", 0x896, 0, {0, 0, 2}, K::Int, {}});
        add(Id::IsRefOrContainsRefs, {rh_helpers, "IsReferenceOrContainsReferences", 0x96, 0,
                                      {0x10, 1, 0, 2}, K::Int, {}});
        add(Id::UnsafeAddInt, {unsafe_type, "Add", 0x96, 0x100,
                               {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8}, K::Ptr, {K::Ptr, K::Int}});
        add(Id::UnsafeAddNuint, {unsafe_type, "Add", 0x96, 0x100,
                                 {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18}, K::Ptr, {K::Ptr, K::Native}});
        add(Id::UnsafeNullRef, {unsafe_type, "NullRef", 0x96, 0x100,
                                {0x10, 1, 0, 0x10, 0x1e, 0}, K::Ptr, {}});
        add(Id::ArrayDataRef, {marshal_type, "GetArrayDataReference", 0x96, 0,
                               {0x10, 1, 1, 0x10, 0x1e, 0, 0x1d, 0x1e, 0}, K::Ptr, {K::ByteArray}});
        add(Id::TypeFromHandle, {type_name, "GetTypeFromHandle", 0x96, 0,
                                 concat({0, 1}, type_sig, rh_sig), K::RuntimeType, {K::RuntimeHandle}});
        add(Id::SrGetResource, {"System.SR", "GetResourceString", 0x93, 0, {0, 1, 14, 14}, K::Text, {K::Text}});
        add(Id::SrFormat1, {"System.SR", "Format", 0x93, 0, {0, 2, 14, 14, 28}, K::Text, {K::Text, K::BoxInt}});
        add(Id::SrFormat2, {"System.SR", "Format", 0x93, 0, {0, 3, 14, 14, 28, 28},
                            K::Text, {K::Text, K::Text, K::BoxInt}});
        add(Id::SrFormat3, {"System.SR", "Format", 0x93, 0, {0, 4, 14, 14, 28, 28, 28},
                            K::Text, {K::Text, K::Text, K::BoxInt, K::BoxInt}});
        add(Id::FormatCtor, {format_exc, ".ctor", 0x1886, 0, {0x20, 1, 1, 14}, K::FormatError, {K::Text}});
        add(Id::NullCtor, {null_exc, ".ctor", 0x1886, 0, {0x20, 1, 1, 14}, K::NullError, {K::Text}});
        add(Id::ArgCtor, {arg_exc, ".ctor", 0x1886, 0, {0x20, 2, 1, 14, 14}, K::ArgError, {K::Text, K::Text}});
        add(Id::RangeActualCtor, {range_exc, ".ctor", 0x1886, 0, {0x20, 3, 1, 14, 28, 14},
                                  K::RangeError, {K::Text, K::BoxInt, K::Text}});
        add(Id::RangeParamCtor, {range_exc, ".ctor", 0x1886, 0, {0x20, 1, 1, 14}, K::RangeError, {K::Text}});
        add(Id::OomCtor, {oom_exc, ".ctor", 0x1886, 0, {0x20, 0, 1}, K::OomError, {}});
        add(Id::ThrowRangeVoid, {throw_helper, "ThrowArgumentOutOfRangeException", 0x93, 0, {0, 0, 1}, K::Void, {}});
        add(Id::ThrowIndexVoid, {throw_helper, "ThrowIndexOutOfRangeException", 0x93, 0, {0, 0, 1}, K::Void, {}});
        add(Id::TypeGetHandle, {type_name, "get_TypeHandle", 0x9c6, 0,
                                concat({0x20, 0}, rh_sig), K::RuntimeHandle, {K::RuntimeType}});
        add(Id::TypeIsValueTypeImpl, {type_name, "IsValueTypeImpl", 0x1c4, 0, {0x20, 0, 2},
                                      K::Int, {K::RuntimeType}});
        add(Id::SignSlot, {"System.Numerics.INumberBase`1", "IsNegative", 0x4d6, 0,
                           {0, 1, 2, 0x13, 0}, K::Int, {K::Int}});
        add(Id::CompareSlot, {"System.IComparable`1", "CompareTo", 0x5c6, 0,
                              {0x20, 1, 8, 0x13, 0}, K::Int, {K::IntRef, K::Int}});

        // Validate generic constraints for ThrowIfNegative<int> / ThrowIfGreaterThan<int>
        metadata::TypeNode i4_node;
        i4_node.kind = metadata::ElementType::I4;
        for (const auto id : {Id::RangeThrowIfNegative, Id::RangeThrowIfGreater,
                              Id::RangeThrowNegative, Id::RangeThrowGreater}) {
            metadata::validate_generic_method_constraints(
                core_module.pe, t, at(id).function.method->token, {}, {i4_node});
        }

        // Bind fields
        f_string_empty_ = bind.field(text_type, "Empty", 0x36, {6, 14});
        f_string_len_ = bind.field(text_type, "_stringLength", 0xa1, {6, 8});
        f_string_first_ = bind.field(text_type, "_firstChar", 0x81, {6, 3});
        f_handle_type_ = bind.field(runtime_handle, "m_type", 3, bind.typed({6, 0x12}, runtime_type));
        f_th_addr_ = bind.field(type_handle, "m_asTAddr", 0x21, {6, 0xf, 1});
        f_rt_handle_ = bind.field(runtime_type, "m_handle", 3, {6, 0x18});
        f_mt_flags_ = bind.field(method_table, "Flags", 1, {6, 9});
        (void)bind.field(ros_type, "_reference", 0x23, {6, 0x10, 0x13, 0});
        (void)bind.field(ros_type, "_length", 0x21, {6, 8});
        (void)bind.field(span_type_name, "_reference", 0x23, {6, 0x10, 0x13, 0});
        (void)bind.field(span_type_name, "_length", 0x21, {6, 8});
        (void)bind.field(tuple_type, "Item1", 6, {6, 0x13, 0});
        (void)bind.field(tuple_type, "Item2", 6, {6, 0x13, 1});

        // Locate & verify the 65-byte encoding alphabet FieldRVA inside ConvertToBase64Array
        // and the 256-byte decoding map FieldRVA inside Convert.get_DecodingMap.
        bind_rva_tables();

        // Validate every managed body and build step table
        validate_all();
    }

    const Body& at(Id id) const { return nodes_.at(static_cast<size_t>(id)); }
    const Module& core() const { return *core_; }
    const LinkedArrayEmpty& array_empty() const { return *array_empty_; }
    const std::vector<uint8_t>& encode_table() const { return encode_table_; }
    const std::vector<uint8_t>& decode_table() const { return decode_table_; }

    size_t bytes = 0;
    uint32_t string_type_tok = 0;
    uint32_t byte_type_tok = 0;
    uint32_t char_type_tok = 0;
    uint32_t int32_type_tok = 0;
    uint32_t ros_type_tok = 0;
    uint32_t span_type_tok = 0;
    uint32_t th_type_tok = 0;
    uint32_t rh_type_tok = 0;
    uint32_t rt_type_tok = 0;
    uint32_t mt_type_tok = 0;

    Cell execute_body(Id id, Args args, RuntimeContext& ctx, uint32_t depth, uint8_t closed_elem = 5) const;

private:
    void bind_rva_tables() {
        // 1. 65-byte encoding alphabet in ConvertToBase64Array: ldsflda <FieldDef>; ldc.i4.s 65; newobj Ros<byte>(void*,int)
        const auto& enc_code = at(Id::ConvertToB64Arr).function.code;
        uint32_t enc_field = 0;
        for (size_t i = 0; i + 2 < enc_code.size(); ++i) {
            if (enc_code[i].op == 0x7f) {
                require(!enc_field && enc_code[i + 1].op == 0x1f && enc_code[i + 1].operand == 65 &&
                        enc_code[i + 2].op == 0x73, "invalid Base64 encode table pattern");
                enc_field = enc_code[i].operand;
            }
        }
        require(enc_field >> 24 == 4, "missing Base64 encode table FieldRVA");
        // Roslyn emits a trailing NUL for UTF-8 string literals ("...="u8 -> 66-byte FieldRVA, 65-byte Span).
        encode_table_ = metadata::read_core_byte_data(core_->pe, core_->tables, enc_field, 66);
        require(encode_table_.size() == 66 && encode_table_[65] == 0, "invalid Base64 encode table size");
        encode_table_.resize(65);
        f_encode_rva_ = enc_field;

        // 2. 256-byte decoding map in get_DecodingMap: ldsflda <FieldDef>; ldc.i4 256; newobj Ros<sbyte>(void*,int); ret
        const auto& dec_code = at(Id::GetDecodingMap).function.code;
        require(dec_code.size() == 4 && dec_code[0].op == 0x7f &&
                dec_code[1].op == 0x20 && dec_code[2].op == 0x73 && dec_code[3].op == 0x2a,
                "invalid Base64 DecodingMap body");
        const uint32_t dec_field = dec_code[0].operand;
        const uint32_t dec_len = dec_code[1].operand;
        require(dec_field >> 24 == 4, "missing Base64 DecodingMap FieldRVA");
        decode_table_ = metadata::read_core_byte_data(core_->pe, core_->tables, dec_field, dec_len);
        require(decode_table_.size() == 256, "invalid Base64 DecodingMap size");
        f_decode_rva_ = dec_field;
    }

    static size_t check_target(const std::vector<Instruction>& code, uint32_t target) {
        require(target < code.size(), "invalid convert base64 branch target", 3);
        return target;
    }

    static bool is_span_or_ros(K k) {
        return k == K::RosByte || k == K::RosChar || k == K::RosSByte || k == K::SpanByte || k == K::SpanChar;
    }

    static bool is_span_or_ros_ref(K k) {
        return k == K::RosByteRef || k == K::RosCharRef || k == K::RosSByteRef ||
               k == K::SpanByteRef || k == K::SpanCharRef;
    }

    static bool is_int_like(K k) { return k == K::Int || k == K::Native; }

    static bool compatible(K expected, K actual) {
        if (expected == actual) return true;
        if (expected == K::ByteArray && actual == K::CharArray) return true;
        if (expected == K::CharArray && actual == K::ByteArray) return true;
        if (expected == K::Ptr && actual == K::Native) return true;
        if (expected == K::Native && actual == K::Ptr) return true;
        if (expected == K::Int && actual == K::Native) return true;
        if (expected == K::Native && actual == K::Int) return true;
        if (is_span_or_ros(expected) && is_span_or_ros(actual)) return true;
        if (is_span_or_ros_ref(expected) && is_span_or_ros_ref(actual)) return true;
        return false;
    }

    static std::optional<K> merge_kind(K a, K b) {
        if (a == b) return a;
        if ((a == K::Ptr && b == K::Native) || (a == K::Native && b == K::Ptr)) return K::Ptr;
        if ((a == K::Int && b == K::Native) || (a == K::Native && b == K::Int)) return K::Int;
        return std::nullopt;
    }

    BytesVec read_blob(uint32_t table, uint32_t row, uint32_t col) const {
        const auto range = core_->tables.blob(core_->tables.get(table, row, col));
        const auto* ptr = core_->image.bytes.data() + range.offset;
        return BytesVec(ptr, ptr + range.size);
    }

    bool matches_blob(uint32_t table, uint32_t row, uint32_t col, const BytesVec& expected) const {
        const auto range = core_->tables.blob(core_->tables.get(table, row, col));
        return range.size == expected.size() &&
               std::equal(expected.begin(), expected.end(), core_->image.bytes.data() + range.offset);
    }

    std::string type_name_for(uint32_t def_tok) const {
        const uint32_t row = def_tok & 0xffffffu;
        const auto ns = core_->tables.string(core_->tables.get(2, row, 2));
        const auto name = core_->tables.string(core_->tables.get(2, row, 1));
        return ns.empty() ? std::string(name) : (std::string(ns) + "." + std::string(name));
    }

    std::pair<Id, uint8_t> resolve_call_token(uint32_t token) const {
        const auto& t = core_->tables;
        uint32_t method_tok = token;
        uint8_t elem = 0;

        if (token >> 24 == 0x2b) {
            const uint32_t row = token & 0xffffffu;
            const uint32_t coded = t.get(43, row, 0);
            const auto blob = read_blob(43, row, 1);
            if (blob.size() >= 3 && blob[0] == 0x0a && blob[1] == 1) {
                elem = blob[2];
                require(elem == 3 || elem == 4 || elem == 5 || elem == 8 || elem == 14 ||
                        elem == 0x13 || elem == 0x1e,
                        "unsupported convert base64 MethodSpec element");
                if (elem == 0x13 || elem == 0x1e) elem = 0;
            } else {
                throw metadata::ParseError{5, 0, "unsupported convert base64 MethodSpec arity"};
            }
            require((coded & 1u) == 0, "MethodSpec must target MethodDef in CoreLib");
            method_tok = 0x06000000u | (coded >> 1);
        } else if (token >> 24 == 0x0a) {
            const uint32_t row = token & 0xffffffu;
            const uint32_t parent = t.get(10, row, 0);
            const uint32_t ptag = parent & 7u;
            const uint32_t prid = parent >> 3;
            require(ptag == 4 && prid != 0, "MemberRef must target TypeSpec in CoreLib");
            const auto ts = read_blob(27, prid, 0);
            size_t pos = 0;
            auto read_u = [&]() -> uint32_t {
                require(pos < ts.size(), "truncated TypeSpec");
                const uint8_t b0 = ts[pos++];
                if ((b0 & 0x80u) == 0) return b0;
                require(pos < ts.size(), "truncated TypeSpec int");
                if ((b0 & 0xc0u) == 0x80u) return ((uint32_t)(b0 & 0x3fu) << 8) | ts[pos++];
                require(pos + 2 < ts.size(), "truncated TypeSpec 4-byte int");
                const uint32_t b1 = ts[pos++];
                const uint32_t b2 = ts[pos++];
                const uint32_t b3 = ts[pos++];
                return ((uint32_t)(b0 & 0x1fu) << 24) | (b1 << 16) | (b2 << 8) | b3;
            };
            require(read_u() == 0x15, "unsupported MemberRef TypeSpec kind");
            const uint32_t kind_tag = read_u();
            require(kind_tag == 0x11 || kind_tag == 0x12, "unsupported MemberRef TypeSpec kind");
            const uint32_t def_tok = Binder::decode_type_coded(read_u());
            const uint32_t arity = read_u();
            if (arity == 1) {
                const uint32_t e = read_u();
                if (e == 3 || e == 4 || e == 5) elem = static_cast<uint8_t>(e);
                else if (e == 0x13 || e == 0x1e) { (void)read_u(); elem = 0; }
                else throw metadata::ParseError{5, 0, "unsupported MemberRef TypeSpec arg"};
            } else if (arity == 2) {
                require(read_u() == 9 && read_u() == 9, "unsupported 2-arg TypeSpec");
            } else {
                throw metadata::ParseError{5, 0, "unsupported MemberRef TypeSpec arity"};
            }
            const auto owner_name = type_name_for(def_tok);
            const auto name = t.string(t.get(10, row, 1));
            const auto sig = read_blob(10, row, 2);
            method_tok = 0;
            for (size_t i = 0; i < static_cast<size_t>(Id::Count); ++i) {
                const auto* m = nodes_[i].function.method;
                if (m && m->type == owner_name && m->name == name &&
                    matches_blob(6, m->token & 0xffffffu, 4, sig)) {
                    method_tok = m->token;
                    break;
                }
            }
            require(method_tok != 0, "unbound convert base64 MemberRef");
        }

        for (size_t i = 0; i < static_cast<size_t>(Id::Count); ++i) {
            if (nodes_[i].function.method && nodes_[i].function.method->token == method_tok) {
                return {static_cast<Id>(i), elem};
            }
        }
        throw metadata::ParseError{5, 0, "unsupported convert base64 call target"};
    }

    FieldKind resolve_field_token(uint32_t token, uint8_t op) const {
        if (token == f_string_empty_ && op == 0x7e) return FieldKind::StringEmpty;
        if (token == f_string_len_ && op == 0x7b) return FieldKind::StringLen;
        if (token == f_string_first_ && op == 0x7c) return FieldKind::StringFirst;
        if (token == f_encode_rva_ && op == 0x7f) return FieldKind::EncodeRva;
        if (token == f_decode_rva_ && op == 0x7f) return FieldKind::DecodeRva;
        if (token == f_handle_type_ && (op == 0x7b || op == 0x7d)) return FieldKind::HandleType;
        if (token == f_th_addr_ && (op == 0x7b || op == 0x7d)) return FieldKind::ThAddr;
        if (token == f_rt_handle_ && op == 0x7b) return FieldKind::RtHandle;
        if (token == f_mt_flags_ && op == 0x7b) return FieldKind::MtFlags;
        if (token >> 24 == 0x0a && (op == 0x7b || op == 0x7d)) {
            const auto& t = core_->tables;
            const uint32_t row = token & 0xffffffu;
            const uint32_t parent = t.get(10, row, 0);
            const auto name = t.string(t.get(10, row, 1));
            const uint32_t ptag = parent & 7u;
            const uint32_t prid = parent >> 3;
            require(ptag == 4 && prid != 0, "invalid MemberRef field parent");
            const auto ts = read_blob(27, prid, 0);
            size_t pos = 0;
            auto read_u = [&]() -> uint32_t {
                require(pos < ts.size(), "truncated field TypeSpec");
                const uint8_t b0 = ts[pos++];
                if ((b0 & 0x80u) == 0) return b0;
                require(pos < ts.size(), "truncated field TypeSpec int");
                if ((b0 & 0xc0u) == 0x80u) return ((uint32_t)(b0 & 0x3fu) << 8) | ts[pos++];
                require(pos + 2 < ts.size(), "truncated field TypeSpec 4-byte");
                const uint32_t b1 = ts[pos++];
                const uint32_t b2 = ts[pos++];
                const uint32_t b3 = ts[pos++];
                return ((uint32_t)(b0 & 0x1fu) << 24) | (b1 << 16) | (b2 << 8) | b3;
            };
            require(read_u() == 0x15 && read_u() == 0x11, "invalid field TypeSpec");
            const uint32_t def = Binder::decode_type_coded(read_u());
            if (def == ros_type_tok) {
                if (name == "_reference") return FieldKind::RosRef;
                if (name == "_length") return FieldKind::RosLen;
            } else if (def == span_type_tok) {
                if (name == "_reference") return FieldKind::SpanRef;
                if (name == "_length") return FieldKind::SpanLen;
            } else if (name == "Item1") {
                return FieldKind::Tuple1;
            } else if (name == "Item2") {
                return FieldKind::Tuple2;
            }
        }
        if (token >> 24 == 4 && op == 0x7d) {
            const auto name = core_->tables.string(core_->tables.get(4, token & 0xffffffu, 1));
            if (name == "Item1") return FieldKind::Tuple1;
            if (name == "Item2") return FieldKind::Tuple2;
        }
        throw metadata::ParseError{5, 0, "unsupported convert base64 field access"};
    }

    void mark_dead_branches(Id id, Body& node) const {
        const auto& code = node.function.code;
        if (id == Id::ToB64SpanOpt || id == Id::ToB64CharArrOpt || id == Id::TryToB64Chars) {
            bool found = false;
            const uint32_t vec_tok = at(Id::Vec128Hw).function.method->token;
            for (size_t i = 0; i + 1 < code.size(); ++i) {
                if (code[i].op == 0x28 && code[i].operand == vec_tok) {
                    require(!found && (code[i + 1].op == 0x2c || code[i + 1].op == 0x39),
                            "invalid Base64 SIMD guard");
                    const size_t skip = check_target(code, code[i + 1].target);
                    require(skip > i + 2 && (code[skip - 1].op == 0x2b || code[skip - 1].op == 0x38),
                            "invalid Base64 SIMD skip block");
                    node.dead_begin = i + 2;
                    node.dead_end = skip;
                    found = true;
                    break;
                }
            }
            require(found, "missing Base64 SIMD guard");
        }
        // 2. Dead IsReferenceOrContainsReferences guard in ReadOnlySpan/Span .ctor(void*, int)
        if (id == Id::RosCtorPtrLen || id == Id::SpanCtorPtrLen) {
            require(code.size() > 5 && code[0].op == 0x28 && (code[1].op == 0x2c || code[1].op == 0x39),
                    "invalid Span ptr ctor guard");
            const auto [callee, elem] = resolve_call_token(code[0].operand);
            (void)elem;
            require(callee == Id::IsRefOrContainsRefs, "missing IsReferenceOrContainsReferences guard");
            const size_t skip = check_target(code, code[1].target);
            require(skip > 2, "invalid Span ptr ctor skip");
            node.dead_begin = 2;
            node.dead_end = skip;
        }
        // 3. Dead reference-array check in Span<T>::.ctor(T[]) after Type::get_IsValueType -> brtrue.s
        if (id == Id::SpanCtorArray) {
            bool found = false;
            for (size_t i = 0; i + 1 < code.size(); ++i) {
                if (code[i].op == 0x28 && code[i].operand == at(Id::TypeGetIsValueType).function.method->token) {
                    require(!found && (code[i + 1].op == 0x2d || code[i + 1].op == 0x3a),
                            "invalid Span array ctor IsValueType guard");
                    const size_t skip = check_target(code, code[i + 1].target);
                    require(skip > i + 2, "invalid Span array ctor skip");
                    node.dead_begin = i + 2;
                    node.dead_end = skip;
                    found = true;
                    break;
                }
            }
            require(found, "missing Span array ctor IsValueType guard");
        }
        // 4. Dead TypeDesc branch in RuntimeType::IsValueTypeImpl after TypeHandle::get_IsTypeDesc -> brfalse.s
        if (id == Id::RuntimeTypeIsValueTypeImpl) {
            bool found = false;
            for (size_t i = 0; i + 1 < code.size(); ++i) {
                if (code[i].op == 0x28 && code[i].operand == at(Id::TypeHandleIsTypeDesc).function.method->token) {
                    require(!found && (code[i + 1].op == 0x2c || code[i + 1].op == 0x39),
                            "invalid IsValueTypeImpl TypeDesc guard");
                    const size_t skip = check_target(code, code[i + 1].target);
                    require(skip > i + 2 && code[skip - 1].op == 0x2a, "invalid IsValueTypeImpl skip");
                    node.dead_begin = i + 2;
                    node.dead_end = skip;
                    found = true;
                    break;
                }
            }
            require(found, "missing IsValueTypeImpl TypeDesc guard");
        }
        // 5. Dead null branch in ToBase64String(ROS) & FromBase64String (`if (s == null)` inside fixed) is kept live
        //    and verified cleanly by the dataflow verifier!
    }

    void validate_all() {
        for (size_t i = 0; i < static_cast<size_t>(Id::FirstService); ++i) {
            const auto id = static_cast<Id>(i);
            auto& node = nodes_[i];
            mark_dead_branches(id, node);
            validate_body(id, node);
        }
    }

    void validate_body(Id id, Body& node) const {
        const auto& code = node.function.code;
        const auto& c = node.contract;
        node.steps.assign(code.size(), Step{});
        std::vector<std::optional<std::vector<K>>> states(code.size());
        std::vector<size_t> work;

        const auto in_dead = [&](size_t pc) {
            return (pc >= node.dead_begin && pc < node.dead_end) ||
                   (pc >= node.dead2_begin && pc < node.dead2_end);
        };

        const auto enqueue = [&](size_t pc, const std::vector<K>& stack) {
            require(pc < code.size() && !in_dead(pc) && stack.size() <= max_stack,
                    "convert base64 invalid branch or stack depth");
            if (!states[pc]) {
                states[pc] = stack;
                work.push_back(pc);
                return;
            }
            auto& cur = *states[pc];
            require(cur.size() == stack.size(), "convert base64 stack height mismatch");
            bool changed = false;
            for (size_t k = 0; k < cur.size(); ++k) {
                const auto merged = merge_kind(cur[k], stack[k]);
                require(merged.has_value(), "convert base64 stack type merge mismatch");
                if (*merged != cur[k]) {
                    cur[k] = *merged;
                    changed = true;
                }
            }
            if (changed) work.push_back(pc);
        };

        enqueue(0, {});

        while (!work.empty()) {
            const size_t pc = work.back();
            work.pop_back();
            auto stack = *states[pc];
            const auto& ins = code[pc];
            auto& step = node.steps[pc];
            const uint32_t op = ins.op;
            const uint32_t arg = ins.operand;

            auto pop = [&]() -> K {
                require(!stack.empty(), "convert base64 stack underflow", 3);
                const K v = stack.back();
                stack.pop_back();
                return v;
            };
            auto push = [&](K k) {
                require(stack.size() < max_stack, "convert base64 stack overflow", 3);
                stack.push_back(k);
            };

            if (ins.tail || (ins.constraint && op != 0x6f && op != 0x28))
                throw metadata::ParseError{5, 0, "unsupported convert base64 prefix"};

            if (op == 0x00) {
                enqueue(pc + 1, stack);
            } else if ((op >= 2 && op <= 5) || op == 0x0e) {
                require(arg < c.parameters.size(), "convert base64 arg index out of range", 3);
                push(c.parameters[arg]);
                enqueue(pc + 1, stack);
            } else if (op == 0x10) {
                require(arg < c.parameters.size(), "convert base64 starg out of range", 3);
                require(compatible(c.parameters[arg], pop()), "convert base64 starg type mismatch", 3);
                enqueue(pc + 1, stack);
            } else if (op == 0x0f) {
                require(arg < c.parameters.size(), "convert base64 ldarga out of range", 3);
                const K pk = c.parameters[arg];
                if (pk == K::RosByte) push(K::RosByteRef);
                else if (pk == K::RosChar) push(K::RosCharRef);
                else if (pk == K::RosSByte) push(K::RosSByteRef);
                else if (pk == K::SpanByte) push(K::SpanByteRef);
                else if (pk == K::SpanChar) push(K::SpanCharRef);
                else if (pk == K::Int) push(K::IntRef);
                else if (pk == K::RuntimeHandle) push(K::RuntimeHandleRef);
                else throw metadata::ParseError{5, 0, "unsupported convert base64 ldarga"};
                enqueue(pc + 1, stack);
            } else if ((op >= 6 && op <= 9) || op == 0x11) {
                require(arg < c.types.size(), "convert base64 ldloc out of range", 3);
                push(c.types[arg]);
                enqueue(pc + 1, stack);
            } else if ((op >= 10 && op <= 13) || op == 0x13) {
                require(arg < c.types.size(), "convert base64 stloc out of range", 3);
                require(compatible(c.types[arg], pop()), "convert base64 stloc type mismatch", 3);
                enqueue(pc + 1, stack);
            } else if (op == 0x12) {
                require(arg < c.types.size(), "convert base64 ldloca out of range", 3);
                const K lk = c.types[arg];
                if (lk == K::Int) push(K::IntRef);
                else if (lk == K::RosByte) push(K::RosByteRef);
                else if (lk == K::RosChar) push(K::RosCharRef);
                else if (lk == K::RosSByte) push(K::RosSByteRef);
                else if (lk == K::SpanByte) push(K::SpanByteRef);
                else if (lk == K::SpanChar) push(K::SpanCharRef);
                else if (lk == K::TypeHandle) push(K::TypeHandleRef);
                else if (lk == K::RuntimeHandle) push(K::RuntimeHandleRef);
                else throw metadata::ParseError{5, 0, "unsupported convert base64 ldloca"};
                enqueue(pc + 1, stack);
            } else if (op == 0x14) {
                push(K::Text);
                enqueue(pc + 1, stack);
            } else if ((op >= 0x15 && op <= 0x20)) {
                push(K::Int);
                enqueue(pc + 1, stack);
            } else if (op == 0x25) {
                const K top = pop();
                push(top);
                push(top);
                enqueue(pc + 1, stack);
            } else if (op == 0x26) {
                (void)pop();
                enqueue(pc + 1, stack);
            } else if (op == 0x2a) {
                if (c.result == K::Void) {
                    require(stack.empty(), "convert base64 void ret stack non-empty", 3);
                } else {
                    require(stack.size() == 1 && compatible(c.result, pop()), "convert base64 ret mismatch", 3);
                }
            } else if (op == 0x2b || op == 0x38) {
                enqueue(check_target(code, ins.target), stack);
            } else if (op == 0x2c || op == 0x2d || op == 0x39 || op == 0x3a) {
                const K cond = pop();
                require(cond == K::Int || cond == K::Long || cond == K::Native ||
                        cond == K::Text || cond == K::ByteArray || cond == K::CharArray ||
                        cond == K::Ptr || cond == K::RuntimeType,
                        "convert base64 invalid branch condition", 3);
                const size_t target = check_target(code, ins.target);
                if (pc + 1 == node.dead_begin && node.dead_end > node.dead_begin) {
                    enqueue(target, stack);
                } else {
                    enqueue(target, stack);
                    enqueue(pc + 1, stack);
                }
            } else if ((op >= 0x2e && op <= 0x37) || (op >= 0x3b && op <= 0x44)) {
                const K r = pop();
                const K l = pop();
                const bool int_cmp = is_int_like(l) && is_int_like(r);
                const bool long_cmp = (l == K::Long && r == K::Long);
                const bool ptr_cmp = (l == K::Ptr && r == K::Ptr && (op == 0x37 || op == 0x44));
                require(int_cmp || long_cmp || ptr_cmp, "convert base64 invalid comparison", 3);
                enqueue(check_target(code, ins.target), stack);
                enqueue(pc + 1, stack);
            } else if (op == 0x45) {
                require(pop() == K::Int, "convert base64 switch requires int", 3);
                for (uint32_t dest : ins.targets) enqueue(check_target(code, dest), stack);
                enqueue(pc + 1, stack);
            } else if (op == 0x46 || op == 0x47 || op == 0x49) {
                require(pop() == K::Ptr, "convert base64 ldind requires ptr", 3);
                push(K::Int);
                enqueue(pc + 1, stack);
            } else if (op == 0x4a) {
                require(pop() == K::IntRef, "convert base64 ldind.i4 requires IntRef", 3);
                push(K::Int);
                enqueue(pc + 1, stack);
            } else if (op == 0x52 || op == 0x53) {
                require(pop() == K::Int && pop() == K::Ptr, "convert base64 stind requires (Ptr, Int)", 3);
                enqueue(pc + 1, stack);
            } else if (op == 0x54) {
                require(pop() == K::Int && pop() == K::IntRef, "convert base64 stind.i4 requires (IntRef, Int)", 3);
                enqueue(pc + 1, stack);
            } else if (op == 0x58) {
                const K r = pop();
                const K l = pop();
                if (l == K::Ptr && is_int_like(r)) push(K::Ptr);
                else if (is_int_like(l) && r == K::Ptr) push(K::Ptr);
                else if (l == K::Long && r == K::Long) push(K::Long);
                else if (is_int_like(l) && is_int_like(r)) push(K::Int);
                else throw metadata::ParseError{3, 0, "convert base64 invalid add"};
                enqueue(pc + 1, stack);
            } else if (op == 0x59 || op == 0x5a || op == 0x5b || op == 0x5c || op == 0x5d || op == 0x5e ||
                       op == 0x5f || op == 0x60 || op == 0x61 || op == 0x62 || op == 0x63 || op == 0x64) {
                const K r = pop();
                const K l = pop();
                if (op == 0x5f && l == K::Long && r == K::Long) push(K::Long);
                else if (op == 0x5f && l == K::MethodTablePtr && is_int_like(r)) push(K::Native);
                else if (op == 0x5a && ((l == K::Native && r == K::Int) || (l == K::Int && r == K::Native) ||
                                        (l == K::Native && r == K::Native))) push(K::Native);
                else if (is_int_like(l) && is_int_like(r)) push(K::Int);
                else throw metadata::ParseError{3, 0, "convert base64 invalid binary op"};
                enqueue(pc + 1, stack);
            } else if (op == 0x69 || op == 0xd1 || op == 0xd2) {
                const K v = pop();
                require(is_int_like(v), "convert base64 invalid conv.i4/u2/u1", 3);
                push(K::Int);
                enqueue(pc + 1, stack);
            } else if (op == 0x6a || op == 0x6e) {
                const K v = pop();
                require(is_int_like(v) || v == K::Long, "convert base64 invalid conv.i8/u8", 3);
                push(K::Long);
                enqueue(pc + 1, stack);
            } else if (op == 0xd3 || op == 0xe0) {
                const K v = pop();
                if (v == K::Ptr) push(K::Ptr);
                else if (is_int_like(v)) push(K::Native);
                else throw metadata::ParseError{3, 0, "convert base64 invalid conv.i/u"};
                enqueue(pc + 1, stack);
            } else if (op == 0x72) {
                (void)metadata::UserStringHeap(core_->pe).read_with_control_flags(arg, 0, 256);
                push(K::Text);
                enqueue(pc + 1, stack);
            } else if (op == 0x7a) {
                const K err = pop();
                require(err == K::FormatError || err == K::NullError || err == K::ArgError ||
                        err == K::RangeError || err == K::OomError, "convert base64 invalid throw type", 3);
            } else if (op == 0x7b || op == 0x7c || op == 0x7d || op == 0x7e || op == 0x7f) {
                step.field = resolve_field_token(arg, static_cast<uint8_t>(op));
                if (op == 0x7e) {
                    require(step.field == FieldKind::StringEmpty, "unsupported ldsfld");
                    push(K::Text);
                } else if (op == 0x7f) {
                    require(step.field == FieldKind::EncodeRva || step.field == FieldKind::DecodeRva,
                            "unsupported ldsflda");
                    push(K::Ptr);
                } else if (op == 0x7c) {
                    require(step.field == FieldKind::StringFirst && pop() == K::Text, "invalid ldflda");
                    push(K::Ptr);
                } else if (op == 0x7b) {
                    const K obj = pop();
                    switch (step.field) {
                    case FieldKind::StringLen: require(obj == K::Text, "bad _stringLength"); push(K::Int); break;
                    case FieldKind::RosRef:
                        require(obj == K::RosByteRef || obj == K::RosCharRef || obj == K::RosSByteRef, "bad Ros._ref");
                        push(K::Ptr);
                        break;
                    case FieldKind::RosLen:
                        require(obj == K::RosByteRef || obj == K::RosCharRef || obj == K::RosSByteRef, "bad Ros._len");
                        push(K::Int);
                        break;
                    case FieldKind::SpanRef:
                        require(obj == K::SpanByteRef || obj == K::SpanCharRef, "bad Span._ref");
                        push(K::Ptr);
                        break;
                    case FieldKind::SpanLen:
                        require(obj == K::SpanByteRef || obj == K::SpanCharRef ||
                                obj == K::SpanByte || obj == K::SpanChar, "bad Span._len");
                        push(K::Int);
                        break;
                    case FieldKind::Tuple1:
                    case FieldKind::Tuple2:
                        require(obj == K::TupleU32, "bad Tuple field");
                        push(K::Int);
                        break;
                    case FieldKind::HandleType:
                        require(obj == K::RuntimeHandle || obj == K::RuntimeHandleRef, "bad m_type");
                        push(K::RuntimeType);
                        break;
                    case FieldKind::ThAddr:
                        require(obj == K::TypeHandleRef, "bad m_asTAddr");
                        push(K::MethodTablePtr);
                        break;
                    case FieldKind::RtHandle:
                        require(obj == K::RuntimeType, "bad m_handle");
                        push(K::Native);
                        break;
                    case FieldKind::MtFlags:
                        require(obj == K::MethodTablePtr, "bad Mt.Flags");
                        push(K::Int);
                        break;
                    default:
                        throw metadata::ParseError{5, 0, "unsupported ldfld"};
                    }
                } else {
                    const K val = pop();
                    const K obj = pop();
                    switch (step.field) {
                    case FieldKind::RosRef:
                        require(is_span_or_ros_ref(obj) && compatible(K::Ptr, val), "bad stfld Ros._ref");
                        break;
                    case FieldKind::RosLen:
                        require(is_span_or_ros_ref(obj) && val == K::Int, "bad stfld Ros._len");
                        break;
                    case FieldKind::SpanRef:
                        require(is_span_or_ros_ref(obj) && compatible(K::Ptr, val), "bad stfld Span._ref");
                        break;
                    case FieldKind::SpanLen:
                        require(is_span_or_ros_ref(obj) && val == K::Int, "bad stfld Span._len");
                        break;
                    case FieldKind::Tuple1:
                    case FieldKind::Tuple2:
                        require(obj == K::TupleU32Ref && val == K::Int, "bad stfld Tuple");
                        break;
                    case FieldKind::HandleType:
                        require(obj == K::RuntimeHandleRef && val == K::RuntimeType, "bad stfld m_type");
                        break;
                    case FieldKind::ThAddr:
                        require(obj == K::TypeHandleRef && compatible(K::Native, val), "bad stfld m_asTAddr");
                        break;
                    default:
                        throw metadata::ParseError{5, 0, "unsupported stfld"};
                    }
                }
                enqueue(pc + 1, stack);
            } else if (op == 0x8c) {
                require(arg == int32_type_tok || (arg >> 24 == 0x1b), "unsupported convert base64 box");
                require(pop() == K::Int, "box requires Int");
                push(K::BoxInt);
                enqueue(pc + 1, stack);
            } else if (op == 0x8d) {
                require(arg == byte_type_tok, "newarr only supported for System.Byte");
                require(pop() == K::Int, "newarr requires Int length");
                push(K::ByteArray);
                enqueue(pc + 1, stack);
            } else if (op == 0x8e) {
                const K a = pop();
                require(a == K::ByteArray || a == K::CharArray, "ldlen requires array");
                push(K::Native);
                enqueue(pc + 1, stack);
            } else if (op == 0x8f) {
                const K idx = pop();
                const K arr = pop();
                require(is_int_like(idx), "ldelema index requires int");
                require((arg == byte_type_tok && arr == K::ByteArray) ||
                        (arg == char_type_tok && arr == K::CharArray), "unsupported ldelema");
                step.token = arg;
                push(K::Ptr);
                enqueue(pc + 1, stack);
            } else if (op == 0xd0) {
                step.token = arg;
                push(K::RuntimeHandle);
                enqueue(pc + 1, stack);
            } else if (op == 0xfe01 || op == 0xfe02 || op == 0xfe03 || op == 0xfe04 || op == 0xfe05) {
                const K r = pop();
                const K l = pop();
                require(is_int_like(l) && is_int_like(r), "convert base64 compare op requires int");
                push(K::Int);
                enqueue(pc + 1, stack);
            } else if (op == 0xfe0f) {
                require(is_int_like(pop()), "localloc requires native/int size");
                push(K::Ptr);
                enqueue(pc + 1, stack);
            } else if (op == 0xfe15) {
                require(is_span_or_ros_ref(pop()), "initobj requires Span/ROS ref");
                enqueue(pc + 1, stack);
            } else if (op == 0x28 || op == 0x6f || op == 0x73) {
                const auto [callee, elem] = resolve_call_token(arg);
                step.callee = callee;
                step.closed_elem = elem;
                if (ins.constraint) {
                    require((callee == Id::SignSlot && (op == 0x28 || op == 0x6f)) ||
                            (callee == Id::CompareSlot && op == 0x6f),
                            "unsupported constrained call in convert base64");
                    if (callee == Id::SignSlot) {
                        step.callee = Id::Int32IsNegative;
                        step.constrained_sign = true;
                        step.direct_call = true;
                    } else {
                        step.callee = Id::Int32CompareTo;
                        step.constrained_compare = true;
                        step.direct_call = true;
                    }
                } else if (callee == Id::TypeGetHandle) {
                    require(op == 0x6f && id == Id::TypeHandleOf, "unexpected get_TypeHandle");
                    step.callee = Id::RuntimeTypeGetHandle;
                    step.direct_call = true;
                } else if (callee == Id::TypeIsValueTypeImpl) {
                    require(op == 0x6f && id == Id::TypeGetIsValueType, "unexpected IsValueTypeImpl");
                    step.callee = Id::RuntimeTypeIsValueTypeImpl;
                    step.direct_call = true;
                } else if (is_service(callee)) {
                    step.service_call = true;
                } else {
                    step.direct_call = true;
                }

                const auto& target_c = at(step.callee).contract;
                if (op == 0x73) {
                    if (step.service_call) {
                        // Exception constructors
                        for (size_t k = target_c.parameters.size(); k-- > 0;) {
                            require(compatible(target_c.parameters[k], pop()), "newobj service arg mismatch", 3);
                        }
                        push(target_c.result);
                    } else {
                        // Struct constructors (ReadOnlySpan, Span, ValueTuple, RuntimeTypeHandle, TypeHandle)
                        require(!target_c.parameters.empty(), "struct ctor missing this");
                        for (size_t k = target_c.parameters.size(); k-- > 1;) {
                            require(compatible(target_c.parameters[k], pop()), "newobj struct arg mismatch", 3);
                        }
                        if (step.callee >= Id::RosCtorArray && step.callee <= Id::RosCtorRefLen) {
                            push(elem == 3 ? K::RosChar : elem == 4 ? K::RosSByte : K::RosByte);
                        } else if (step.callee >= Id::SpanCtorArray && step.callee <= Id::SpanCtorRefLen) {
                            push(elem == 3 ? K::SpanChar : K::SpanByte);
                        } else if (step.callee == Id::ValueTupleCtor) {
                            push(K::TupleU32);
                        } else if (step.callee == Id::RuntimeHandleCtor) {
                            push(K::RuntimeHandle);
                        } else if (step.callee == Id::TypeHandleCtor) {
                            push(K::TypeHandle);
                        } else {
                            throw metadata::ParseError{5, 0, "unsupported newobj target"};
                        }
                    }
                } else {
                    for (size_t k = target_c.parameters.size(); k-- > 0;) {
                        require(compatible(target_c.parameters[k], pop()), "call arg type mismatch", 3);
                    }
                    if (target_c.result != K::Void) {
                        if (step.callee == Id::RosSlice1 || step.callee == Id::SpanImplicitRos) {
                            push(elem == 3 ? K::RosChar : elem == 4 ? K::RosSByte : K::RosByte);
                        } else if (step.callee == Id::SpanImplicitArray || step.callee == Id::SpanSlice1 ||
                                   step.callee == Id::SpanSlice2) {
                            push(elem == 3 ? K::SpanChar : K::SpanByte);
                        } else {
                            push(target_c.result);
                        }
                    }
                }

                // Throwing helpers never return
                if (step.callee != Id::NullThrow && step.callee != Id::RangeThrowNegative &&
                    step.callee != Id::RangeThrowGreater && step.callee != Id::ThrowHelperNull &&
                    step.callee != Id::ThrowRangeVoid && step.callee != Id::ThrowIndexVoid) {
                    enqueue(pc + 1, stack);
                }
            } else {
                throw metadata::ParseError{5, 0, "unsupported convert base64 IL opcode"};
            }
        }
    }

    Cell invoke_service(const Method& caller, const Instruction& ins, const Step& step,
                        const Args& args, RuntimeContext& ctx, uint8_t parent_elem) const {
        const auto id = step.callee;
        const auto& callee_m = *at(id).function.method;
        if (id == Id::ArrayEmpty) {
            if (ctx.host.trace) ctx.host.trace(caller, ins, callee_m, "enter");
            uint32_t arr = 0;
            try {
                arr = ctx.host.array_empty(*array_empty_);
            } catch (...) {
                if (ctx.host.trace) ctx.host.trace(caller, ins, callee_m, "unwind");
                throw;
            }
            if (ctx.host.trace) ctx.host.trace(caller, ins, callee_m, "return");
            return {K::ByteArray, arr};
        }
        if (ctx.host.trace) ctx.host.trace(caller, ins, callee_m, "service");

        const uint8_t elem = step.closed_elem ? step.closed_elem : parent_elem;
        const uint32_t elem_size = elem == 3 ? 2u : 1u;

        switch (id) {
        case Id::FastAllocInternal:
            return {K::Text, ctx.create_draft(static_cast<int32_t>(args[1].u64), caller.token, ins.il)};
        case Id::Vec128Hw:
            return {K::Int, 0, 0};
        case Id::IsRefOrContainsRefs:
            return {K::Int, 0, 0};
        case Id::UnsafeAddInt: {
            const int64_t delta = static_cast<int64_t>(static_cast<int32_t>(args[1].u64)) * elem_size;
            Cell out{K::Ptr};
            out.ptr = ctx.ptr_add(args[0].ptr, delta, caller.token, ins.il);
            return out;
        }
        case Id::UnsafeAddNuint: {
            const int64_t delta = static_cast<int64_t>(args[1].u64) * elem_size;
            Cell out{K::Ptr};
            out.ptr = ctx.ptr_add(args[0].ptr, delta, caller.token, ins.il);
            return out;
        }
        case Id::UnsafeNullRef:
            return {K::Ptr};
        case Id::ArrayDataRef: {
            Cell out{K::Ptr};
            if (args[0].kind == K::CharArray || elem == 3) {
                out.ptr = ctx.char_array_ptr(args[0].id);
            } else {
                out.ptr = ctx.byte_array_ptr(args[0].id);
            }
            return out;
        }
        case Id::TypeFromHandle:
            return {K::RuntimeType, args[0].id};
        case Id::SrGetResource:
            return {K::Text, ctx.host.resource(*core_, args[0].id)};
        case Id::SrFormat1: {
            const auto pattern = ctx.host.strings.text(args[0].id);
            const auto formatted = linked_format(pattern, 8, static_cast<uint32_t>(args[1].u64), nullptr);
            return {K::Text, ctx.host.strings.create(formatted)};
        }
        case Id::SrFormat2: {
            const auto pattern = ctx.host.strings.text(args[0].id);
            const auto param = ctx.host.strings.text(args[1].id);
            const auto formatted = linked_format(pattern, param, 8, static_cast<uint32_t>(args[2].u64), nullptr);
            return {K::Text, ctx.host.strings.create(formatted)};
        }
        case Id::SrFormat3: {
            const auto pattern = ctx.host.strings.text(args[0].id);
            const auto param = ctx.host.strings.text(args[1].id);
            const auto formatted = linked_format(
                pattern, 8, static_cast<uint32_t>(args[2].u64), 8, static_cast<uint32_t>(args[3].u64), nullptr, &param);
            return {K::Text, ctx.host.strings.create(formatted)};
        }
        case Id::FormatCtor: {
            Cell e{K::FormatError};
            e.aux = args[0].id;  // message
            return e;
        }
        case Id::NullCtor: {
            Cell e{K::NullError};
            e.id = args[0].id;   // paramName
            return e;
        }
        case Id::ArgCtor: {
            Cell e{K::ArgError};
            e.aux = args[0].id;  // message
            e.id = args[1].id;   // paramName
            return e;
        }
        case Id::RangeActualCtor: {
            Cell e{K::RangeError};
            e.id = args[0].id;   // paramName
            e.u64 = (1ULL << 32) | static_cast<uint32_t>(args[1].u64);
            e.aux = args[2].id;  // message
            return e;
        }
        case Id::RangeParamCtor: {
            Cell e{K::RangeError};
            e.id = args[0].id;   // paramName
            return e;
        }
        case Id::OomCtor:
            return {K::OomError};
        case Id::ThrowRangeVoid: {
            LinkedConvertBase64::Failure f{{6, caller.token, ins.il, "System.ArgumentOutOfRangeException", &core_->image}};
            throw f;
        }
        case Id::ThrowIndexVoid: {
            LinkedConvertBase64::Failure f{{6, caller.token, ins.il, "System.IndexOutOfRangeException", &core_->image}};
            throw f;
        }
        default:
            throw ir::Error{5, caller.token, ins.il, "unsupported convert base64 service", &core_->image};
        }
    }

    const Module* core_ = nullptr;
    std::array<Body, static_cast<size_t>(Id::Count)> nodes_{};
    std::unique_ptr<LinkedArrayEmpty> array_empty_;
    std::vector<uint8_t> encode_table_;
    std::vector<uint8_t> decode_table_;

    uint32_t f_string_empty_ = 0;
    uint32_t f_string_len_ = 0;
    uint32_t f_string_first_ = 0;
    uint32_t f_encode_rva_ = 0;
    uint32_t f_decode_rva_ = 0;
    uint32_t f_handle_type_ = 0;
    uint32_t f_th_addr_ = 0;
    uint32_t f_rt_handle_ = 0;
    uint32_t f_mt_flags_ = 0;
};

Cell Program::execute_body(Id id, Args args, RuntimeContext& ctx, uint32_t depth, uint8_t closed_elem) const {
    const auto& node = at(id);
    const auto& fn = node.function;
    const auto& m = *fn.method;
    const auto& c = node.contract;
    const auto& code = fn.code;
    std::array<Cell, max_locals> locals{};
    for (size_t i = 0; i < c.types.size(); ++i) locals[i].kind = c.types[i];
    std::array<Cell, max_stack> stack{};
    size_t sp = 0;

    Cell self{};
    const bool is_ros_ctor = id >= Id::RosCtorArray && id <= Id::RosCtorRefLen;
    const bool is_span_ctor = id >= Id::SpanCtorArray && id <= Id::SpanCtorRefLen;
    const bool is_value_ctor = is_ros_ctor || is_span_ctor || id == Id::ValueTupleCtor ||
                               id == Id::RuntimeHandleCtor || id == Id::TypeHandleCtor;
    if (is_ros_ctor) {
        self.kind = closed_elem == 3 ? K::RosChar : closed_elem == 4 ? K::RosSByte : K::RosByte;
        self.span.elem_size = closed_elem == 3 ? 2 : 1;
    } else if (is_span_ctor) {
        self.kind = closed_elem == 3 ? K::SpanChar : K::SpanByte;
        self.span.elem_size = closed_elem == 3 ? 2 : 1;
        self.span.writable = true;
    } else if (id == Id::ValueTupleCtor) {
        self.kind = K::TupleU32;
    } else if (id == Id::RuntimeHandleCtor) {
        self.kind = K::RuntimeHandle;
    } else if (id == Id::TypeHandleCtor) {
        self.kind = K::TypeHandle;
    }

    const auto push = [&](Cell v) { stack[sp++] = v; };
    const auto pop = [&]() -> Cell { return stack[--sp]; };
    const auto resolve_cell = [&](const Cell& ref) -> Cell* {
        // aux == 1 => args[ref.id]; aux == 2 => locals[ref.id]; aux == 3 => &self
        if (ref.aux == 1) return &args[ref.id];
        if (ref.aux == 2) return &locals[ref.id];
        if (ref.aux == 3) return &self;
        return nullptr;
    };

    for (size_t pc = 0; pc < code.size();) {
        if ((pc >= node.dead_begin && pc < node.dead_end) || (pc >= node.dead2_begin && pc < node.dead2_end))
            throw ir::Error{5, m.token, code[pc].il, "unreachable hardware or non-primitive branch", &core_->image};
        const auto& ins = code[pc];
        const auto& step = node.steps[pc];
        const auto op = ins.op;
        const auto arg = ins.operand;
        if (!ctx.host.budget) throw ir::Error{7, m.token, ins.il, "convert base64 instruction limit", &core_->image};
        --ctx.host.budget;

        size_t next = pc + 1;
        if (op == 0x00) {
            // nop
        } else if ((op >= 2 && op <= 5) || op == 0x0e) {
            if (arg == 0 && is_value_ctor) {
                push({c.parameters[0], 0, 0, 3});
            } else {
                push(args[arg]);
            }
        } else if (op == 0x10) {
            args[arg] = pop();
        } else if (op == 0x0f) {
            const K pk = c.parameters[arg];
            K rk = K::IntRef;
            if (pk == K::RosByte) rk = K::RosByteRef;
            else if (pk == K::RosChar) rk = K::RosCharRef;
            else if (pk == K::RosSByte) rk = K::RosSByteRef;
            else if (pk == K::SpanByte) rk = K::SpanByteRef;
            else if (pk == K::SpanChar) rk = K::SpanCharRef;
            else if (pk == K::RuntimeHandle) rk = K::RuntimeHandleRef;
            push({rk, arg, 0, 1});
        } else if ((op >= 6 && op <= 9) || op == 0x11) {
            push(locals[arg]);
        } else if ((op >= 10 && op <= 13) || op == 0x13) {
            Cell v = pop();
            if (c.types[arg] == K::Ptr && v.kind == K::Native) {
                if (v.u64 != 0) throw ir::Error{3, m.token, ins.il, "non-zero integer cast to pointer", &core_->image};
                v = {K::Ptr};
            }
            locals[arg] = v;
        } else if (op == 0x12) {
            const K lk = c.types[arg];
            K rk = K::IntRef;
            if (lk == K::RosByte) rk = K::RosByteRef;
            else if (lk == K::RosChar) rk = K::RosCharRef;
            else if (lk == K::RosSByte) rk = K::RosSByteRef;
            else if (lk == K::SpanByte) rk = K::SpanByteRef;
            else if (lk == K::SpanChar) rk = K::SpanCharRef;
            else if (lk == K::TypeHandle) rk = K::TypeHandleRef;
            else if (lk == K::RuntimeHandle) rk = K::RuntimeHandleRef;
            push({rk, arg, 0, 2});
        } else if (op == 0x14) {
            push({K::Text, 0});
        } else if (op >= 0x15 && op <= 0x1e) {
            const int32_t imm = static_cast<int32_t>(op) - 0x16;
            push({K::Int, 0, static_cast<uint64_t>(static_cast<uint32_t>(imm))});
        } else if (op == 0x1f) {
            const int32_t imm = static_cast<int8_t>(arg);
            push({K::Int, 0, static_cast<uint64_t>(static_cast<uint32_t>(imm))});
        } else if (op == 0x20) {
            push({K::Int, 0, arg});
        } else if (op == 0x25) {
            push(stack[sp - 1]);
        } else if (op == 0x26) {
            (void)pop();
        } else if (op == 0x2a) {
            if (is_value_ctor) return self;
            return c.result == K::Void ? Cell{} : pop();
        } else if (op == 0x2b || op == 0x38) {
            next = ins.target;
        } else if (op == 0x2c || op == 0x2d || op == 0x39 || op == 0x3a) {
            const Cell v = pop();
            const bool truthy = (v.kind == K::Text || v.kind == K::ByteArray ||
                                 v.kind == K::CharArray || v.kind == K::RuntimeType)
                                    ? (v.id != 0)
                                    : (v.kind == K::Ptr ? (v.ptr.backing != Backing::None) : (v.u64 != 0));
            const bool take = (op == 0x2d || op == 0x3a) ? truthy : !truthy;
            if (take) next = ins.target;
        } else if ((op >= 0x2e && op <= 0x37) || (op >= 0x3b && op <= 0x44)) {
            const Cell r = pop();
            const Cell l = pop();
            const uint32_t base = op >= 0x3b ? (op - 0x0du) : op;
            bool take = false;
            if (l.kind == K::Ptr && r.kind == K::Ptr) {
                if (l.ptr.backing != r.ptr.backing || l.ptr.handle != r.ptr.handle)
                    throw ir::Error{3, m.token, ins.il, "disjoint pointer comparison", &core_->image};
                take = l.ptr.byte_offset < r.ptr.byte_offset;
            } else if (l.kind == K::Long) {
                const uint64_t lu = l.u64, ru = r.u64;
                const int64_t ls = static_cast<int64_t>(lu), rs = static_cast<int64_t>(ru);
                switch (base) {
                case 0x2e: take = lu == ru; break;
                case 0x2f: take = ls >= rs; break;
                case 0x30: take = ls > rs; break;
                case 0x31: take = ls <= rs; break;
                case 0x32: take = ls < rs; break;
                case 0x33: take = lu != ru; break;
                case 0x34: take = lu >= ru; break;
                case 0x35: take = lu > ru; break;
                case 0x36: take = lu <= ru; break;
                case 0x37: take = lu < ru; break;
                default: break;
                }
            } else {
                const uint32_t lu = static_cast<uint32_t>(l.u64), ru = static_cast<uint32_t>(r.u64);
                const int32_t ls = static_cast<int32_t>(lu), rs = static_cast<int32_t>(ru);
                switch (base) {
                case 0x2e: take = lu == ru; break;
                case 0x2f: take = ls >= rs; break;
                case 0x30: take = ls > rs; break;
                case 0x31: take = ls <= rs; break;
                case 0x32: take = ls < rs; break;
                case 0x33: take = lu != ru; break;
                case 0x34: take = lu >= ru; break;
                case 0x35: take = lu > ru; break;
                case 0x36: take = lu <= ru; break;
                case 0x37: take = lu < ru; break;
                default: break;
                }
            }
            if (take) next = ins.target;
        } else if (op == 0x45) {
            const uint32_t idx = static_cast<uint32_t>(pop().u64);
            if (idx < ins.targets.size()) next = ins.targets[idx];
        } else if (op == 0x46) {
            const int8_t val = static_cast<int8_t>(ctx.read_u8(pop().ptr, m.token, ins.il));
            push({K::Int, 0, static_cast<uint64_t>(static_cast<uint32_t>(static_cast<int32_t>(val)))});
        } else if (op == 0x47) {
            push({K::Int, 0, ctx.read_u8(pop().ptr, m.token, ins.il)});
        } else if (op == 0x49) {
            push({K::Int, 0, ctx.read_u16(pop().ptr, m.token, ins.il)});
        } else if (op == 0x4a) {
            const Cell ref = pop();
            if (ref.aux == 100) {
                const int32_t val = ctx.host.read_out(ref.id);
                push({K::Int, 0, static_cast<uint64_t>(static_cast<uint32_t>(val))});
            } else if (ref.aux == 200) {
                const Cell* target = reinterpret_cast<const Cell*>(ref.u64);
                push({K::Int, 0, target->u64});
            } else {
                const Cell* target = resolve_cell(ref);
                if (!target) throw ir::Error{3, m.token, ins.il, "invalid IntRef read", &core_->image};
                push({K::Int, 0, target->u64});
            }
        } else if (op == 0x52) {
            const uint8_t val = static_cast<uint8_t>(pop().u64 & 0xffu);
            ctx.write_u8(pop().ptr, val, m.token, ins.il);
        } else if (op == 0x53) {
            const uint16_t val = static_cast<uint16_t>(pop().u64 & 0xffffu);
            ctx.write_u16(pop().ptr, val, m.token, ins.il);
        } else if (op == 0x54) {
            const int32_t val = static_cast<int32_t>(static_cast<uint32_t>(pop().u64));
            const Cell ref = pop();
            if (ref.aux == 100) {
                ctx.host.write_out(ref.id, val);
            } else if (ref.aux == 200) {
                Cell* target = reinterpret_cast<Cell*>(ref.u64);
                target->u64 = static_cast<uint64_t>(static_cast<uint32_t>(val));
            } else {
                Cell* target = resolve_cell(ref);
                if (!target) throw ir::Error{3, m.token, ins.il, "invalid IntRef write", &core_->image};
                target->u64 = static_cast<uint64_t>(static_cast<uint32_t>(val));
            }
        } else if (op == 0x58) {
            const Cell r = pop();
            const Cell l = pop();
            if (l.kind == K::Ptr) {
                const int64_t delta = r.kind == K::Native ? static_cast<int64_t>(r.u64)
                                                          : static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(r.u64)));
                Cell out{K::Ptr};
                out.ptr = ctx.ptr_add(l.ptr, delta, m.token, ins.il);
                push(out);
            } else if (r.kind == K::Ptr) {
                const int64_t delta = l.kind == K::Native ? static_cast<int64_t>(l.u64)
                                                          : static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(l.u64)));
                Cell out{K::Ptr};
                out.ptr = ctx.ptr_add(r.ptr, delta, m.token, ins.il);
                push(out);
            } else if (l.kind == K::Long) {
                push({K::Long, 0, l.u64 + r.u64});
            } else {
                const uint32_t sum = static_cast<uint32_t>(l.u64) + static_cast<uint32_t>(r.u64);
                push({K::Int, 0, sum});
            }
        } else if (op >= 0x59 && op <= 0x64) {
            const Cell r = pop();
            const Cell l = pop();
            if (op == 0x5f && l.kind == K::Long) {
                push({K::Long, 0, l.u64 & r.u64});
            } else if (op == 0x5a && (l.kind == K::Native || r.kind == K::Native)) {
                const int64_t lv = l.kind == K::Native ? static_cast<int64_t>(l.u64)
                                                       : static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(l.u64)));
                const int64_t rv = r.kind == K::Native ? static_cast<int64_t>(r.u64)
                                                       : static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(r.u64)));
                push({K::Native, 0, static_cast<uint64_t>(lv * rv)});
            } else {
                const uint32_t lu = static_cast<uint32_t>(l.u64);
                const uint32_t ru = static_cast<uint32_t>(r.u64);
                const int32_t ls = static_cast<int32_t>(lu);
                const int32_t rs = static_cast<int32_t>(ru);
                uint32_t res = 0;
                switch (op) {
                case 0x59: res = lu - ru; break;
                case 0x5a: res = lu * ru; break;
                case 0x5b:
                    if (!rs || (ls == INT32_MIN && rs == -1))
                        throw ir::Error{6, m.token, ins.il, "System.DivideByZeroException", &core_->image};
                    res = static_cast<uint32_t>(ls / rs);
                    break;
                case 0x5c:
                    if (!ru) throw ir::Error{6, m.token, ins.il, "System.DivideByZeroException", &core_->image};
                    res = lu / ru;
                    break;
                case 0x5d:
                    if (!rs || (ls == INT32_MIN && rs == -1))
                        throw ir::Error{6, m.token, ins.il, "System.DivideByZeroException", &core_->image};
                    res = static_cast<uint32_t>(ls % rs);
                    break;
                case 0x5e:
                    if (!ru) throw ir::Error{6, m.token, ins.il, "System.DivideByZeroException", &core_->image};
                    res = lu % ru;
                    break;
                case 0x5f: res = lu & ru; break;
                case 0x60: res = lu | ru; break;
                case 0x61: res = lu ^ ru; break;
                case 0x62: res = lu << (ru & 31u); break;
                case 0x63: res = static_cast<uint32_t>(ls >> (ru & 31u)); break;
                case 0x64: res = lu >> (ru & 31u); break;
                default: break;
                }
                push({K::Int, 0, res});
            }
        } else if (op == 0x69) {
            push({K::Int, 0, static_cast<uint32_t>(pop().u64)});
        } else if (op == 0x6a) {
            const Cell v = pop();
            const int64_t ext = v.kind == K::Long ? static_cast<int64_t>(v.u64)
                                                  : static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(v.u64)));
            push({K::Long, 0, static_cast<uint64_t>(ext)});
        } else if (op == 0x6e) {
            const Cell v = pop();
            const uint64_t ext = v.kind == K::Long ? v.u64 : static_cast<uint64_t>(static_cast<uint32_t>(v.u64));
            push({K::Long, 0, ext});
        } else if (op == 0xd1) {
            push({K::Int, 0, pop().u64 & 0xffffu});
        } else if (op == 0xd2) {
            push({K::Int, 0, pop().u64 & 0xffu});
        } else if (op == 0xd3) {
            const Cell v = pop();
            if (v.kind == K::Ptr) push(v);
            else push({K::Native, 0, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(v.u64))))});
        } else if (op == 0xe0) {
            const Cell v = pop();
            if (v.kind == K::Ptr) push(v);
            else push({K::Native, 0, static_cast<uint64_t>(static_cast<uint32_t>(v.u64))});
        } else if (op == 0x72) {
            const auto text = metadata::UserStringHeap(core_->pe).read_with_control_flags(arg, 0, 256);
            push({K::Text, ctx.host.strings.create(text)});
        } else if (op == 0x7a) {
            const Cell err = pop();
            if (ctx.host.trace_throw) ctx.host.trace_throw(m, ins.il);
            const char* exc_name = "System.Exception";
            if (err.kind == K::FormatError) exc_name = "System.FormatException";
            else if (err.kind == K::NullError) exc_name = "System.ArgumentNullException";
            else if (err.kind == K::ArgError) exc_name = "System.ArgumentException";
            else if (err.kind == K::RangeError) exc_name = "System.ArgumentOutOfRangeException";
            else if (err.kind == K::OomError) exc_name = "System.OutOfMemoryException";
            LinkedConvertBase64::Failure f{{6, m.token, ins.il, exc_name, &core_->image}};
            f.parameter = err.id;
            f.message = err.aux;
            if (err.kind == K::RangeError && (err.u64 >> 32) != 0) {
                f.has_actual = true;
                f.actual = static_cast<uint32_t>(err.u64 & 0xffffffffu);
            }
            throw f;
        } else if (op == 0x7e) {
            push({K::Text, ctx.host.strings.create(u"")});
        } else if (op == 0x7f) {
            Cell out{K::Ptr};
            if (step.field == FieldKind::EncodeRva) {
                out.ptr = {Backing::EncodeTable, 0, 0, static_cast<uint32_t>(ctx.encode_table.size()), 0, false};
            } else {
                out.ptr = {Backing::DecodeTable, 0, 0, static_cast<uint32_t>(ctx.decode_table.size()), 0, false};
            }
            push(out);
        } else if (op == 0x7c) {
            Cell out{K::Ptr};
            out.ptr = ctx.string_ptr(pop().id);
            push(out);
        } else if (op == 0x7b) {
            const Cell obj = pop();
            switch (step.field) {
            case FieldKind::StringLen:
                push({K::Int, 0, ctx.text_length(obj.id)});
                break;
            case FieldKind::RosRef:
            case FieldKind::SpanRef: {
                const Cell* target = resolve_cell(obj);
                Cell out{K::Ptr};
                out.ptr = target ? target->span.ptr : obj.span.ptr;
                push(out);
                break;
            }
            case FieldKind::RosLen:
            case FieldKind::SpanLen: {
                const Cell* target = resolve_cell(obj);
                push({K::Int, 0, target ? target->span.length : obj.span.length});
                break;
            }
            case FieldKind::Tuple1:
                push({K::Int, 0, obj.id});
                break;
            case FieldKind::Tuple2:
                push({K::Int, 0, obj.aux});
                break;
            case FieldKind::HandleType: {
                const Cell* target = resolve_cell(obj);
                push({K::RuntimeType, target ? target->id : obj.id});
                break;
            }
            case FieldKind::ThAddr: {
                const Cell* target = resolve_cell(obj);
                const uint32_t tok = target ? target->id : obj.id;
                push({K::MethodTablePtr, tok, static_cast<uint64_t>(tok) << 2});
                break;
            }
            case FieldKind::RtHandle:
                push({K::Native, obj.id, obj.id});
                break;
            case FieldKind::MtFlags: {
                // MethodTable::get_IsValueType checks (Flags & 0x000C0000) == 0x00040000
                const bool is_vt = (obj.id != string_type_tok);
                push({K::Int, 0, is_vt ? 0x00040000u : 0u});
                break;
            }
            default:
                throw ir::Error{5, m.token, ins.il, "unsupported ldfld", &core_->image};
            }
        } else if (op == 0x7d) {
            const Cell val = pop();
            const Cell obj = pop();
            Cell* target = resolve_cell(obj);
            if (!target) throw ir::Error{3, m.token, ins.il, "invalid stfld target", &core_->image};
            switch (step.field) {
            case FieldKind::RosRef:
            case FieldKind::SpanRef:
                target->span.ptr = val.ptr;
                break;
            case FieldKind::RosLen:
            case FieldKind::SpanLen:
                target->span.length = static_cast<uint32_t>(val.u64);
                break;
            case FieldKind::Tuple1:
                target->id = static_cast<uint32_t>(val.u64);
                break;
            case FieldKind::Tuple2:
                target->aux = static_cast<uint32_t>(val.u64);
                break;
            case FieldKind::HandleType:
                target->id = val.id;
                break;
            case FieldKind::ThAddr:
                target->id = val.id ? val.id : static_cast<uint32_t>(val.u64);
                break;
            default:
                throw ir::Error{5, m.token, ins.il, "unsupported stfld", &core_->image};
            }
        } else if (op == 0x8c) {
            const Cell v = pop();
            push({K::BoxInt, 0, static_cast<uint32_t>(v.u64)});
        } else if (op == 0x8d) {
            const int32_t len = static_cast<int32_t>(static_cast<uint32_t>(pop().u64));
            if (len < 0) throw ir::Error{6, m.token, ins.il, "System.OverflowException", &core_->image};
            push({K::ByteArray, ctx.host.allocate_bytes(static_cast<uint32_t>(len))});
        } else if (op == 0x8e) {
            const Cell a = pop();
            if (!a.id) throw ir::Error{6, m.token, ins.il, "System.NullReferenceException", &core_->image};
            const uint32_t len = a.kind == K::CharArray ? ctx.host.chars.size(a.id) : ctx.host.bytes.size(a.id);
            push({K::Native, 0, len});
        } else if (op == 0x8f) {
            const int32_t idx = static_cast<int32_t>(static_cast<uint32_t>(pop().u64));
            const Cell a = pop();
            if (!a.id) throw ir::Error{6, m.token, ins.il, "System.NullReferenceException", &core_->image};
            const bool is_char = step.token == char_type_tok;
            const uint32_t len = is_char ? ctx.host.chars.size(a.id) : ctx.host.bytes.size(a.id);
            if (idx < 0 || static_cast<uint32_t>(idx) >= len)
                throw ir::Error{6, m.token, ins.il, "System.IndexOutOfRangeException", &core_->image};
            Cell out{K::Ptr};
            out.ptr = is_char ? ctx.char_array_ptr(a.id) : ctx.byte_array_ptr(a.id);
            out.ptr.byte_offset = static_cast<int64_t>(idx) * (is_char ? 2 : 1);
            push(out);
        } else if (op == 0xd0) {
            uint32_t tok = step.token;
            if (tok >> 24 == 0x1b) {
                tok = closed_elem == 14 ? string_type_tok : (closed_elem == 3 ? char_type_tok : byte_type_tok);
            }
            push({K::RuntimeHandle, tok});
        } else if (op >= 0xfe01 && op <= 0xfe05) {
            const Cell r = pop();
            const Cell l = pop();
            const uint32_t lu = static_cast<uint32_t>(l.u64), ru = static_cast<uint32_t>(r.u64);
            const int32_t ls = static_cast<int32_t>(lu), rs = static_cast<int32_t>(ru);
            bool res = false;
            if (op == 0xfe01) res = lu == ru;
            else if (op == 0xfe02) res = ls > rs;
            else if (op == 0xfe03) res = lu > ru;
            else if (op == 0xfe04) res = ls < rs;
            else if (op == 0xfe05) res = lu < ru;
            push({K::Int, 0, res ? 1u : 0u});
        } else if (op == 0xfe0f) {
            const uint64_t sz = pop().u64;
            if (sz > max_localloc) throw ir::Error{7, m.token, ins.il, "localloc limit", &core_->image};
            Cell out{K::Ptr};
            out.ptr = ctx.create_localloc(static_cast<uint32_t>(sz), m.token, ins.il);
            push(out);
        } else if (op == 0xfe15) {
            const Cell ref = pop();
            Cell* target = resolve_cell(ref);
            if (!target) throw ir::Error{3, m.token, ins.il, "invalid initobj target", &core_->image};
            target->span = SpanVal{};
            target->span.elem_size = (target->kind == K::RosChar || target->kind == K::SpanChar) ? 2 : 1;
            target->span.writable = (target->kind == K::SpanByte || target->kind == K::SpanChar);
        } else if (op == 0x28 || op == 0x6f || op == 0x73) {
            const auto callee = step.callee;
            const auto& callee_c = at(callee).contract;
            const auto& callee_m = *at(callee).function.method;
            const uint8_t child_elem = step.closed_elem ? step.closed_elem : closed_elem;
            Args call_args{};
            if (op == 0x73 && !step.service_call) {
                for (size_t k = callee_c.parameters.size(); k-- > 1;) call_args[k] = pop();
            } else {
                for (size_t k = callee_c.parameters.size(); k-- > 0;) {
                    Cell a = pop();
                    if (callee_c.parameters[k] == K::IntRef && a.aux != 100 && a.aux != 200) {
                        // Bind caller's local/arg Cell* so callee's ldind.i4/stind.i4 updates caller's slot!
                        Cell* slot_ptr = resolve_cell(a);
                        if (!slot_ptr) throw ir::Error{3, m.token, ins.il, "invalid IntRef pass", &core_->image};
                        a.aux = 200;
                        a.u64 = reinterpret_cast<uint64_t>(slot_ptr);
                    }
                    call_args[k] = a;
                }
            }
            if (step.service_call) {
                const Cell res = invoke_service(m, ins, step, call_args, ctx, closed_elem);
                if (op == 0x73 || callee_c.result != K::Void) push(res);
            } else {
                if (depth == 0) throw ir::Error{7, m.token, ins.il, "convert base64 call depth limit", &core_->image};
                if (ctx.host.trace) ctx.host.trace(m, ins, callee_m, "enter");
                Cell res{};
                try {
                    // For Span/ROS instance calls (get_Length, get_Item, Slice, GetPinnableReference),
                    // copy receiver struct value into call_args[0] so callee sees target->span directly.
                    if (!callee_c.parameters.empty() && is_span_or_ros_ref(callee_c.parameters[0]) && op != 0x73) {
                        const Cell* target = resolve_cell(call_args[0]);
                        if (target) {
                            call_args[0].span = target->span;
                            call_args[0].aux = 0;
                        }
                    } else if (!callee_c.parameters.empty() &&
                               (callee_c.parameters[0] == K::TypeHandleRef || callee_c.parameters[0] == K::RuntimeHandleRef) &&
                               op != 0x73) {
                        const Cell* target = resolve_cell(call_args[0]);
                        if (target) {
                            call_args[0].id = target->id;
                            call_args[0].aux = 0;
                        }
                    }
                    res = execute_body(callee, call_args, ctx, depth - 1, child_elem);
                } catch (...) {
                    if (ctx.host.trace) ctx.host.trace(m, ins, callee_m, "unwind");
                    throw;
                }
                if (ctx.host.trace) ctx.host.trace(m, ins, callee_m, "return");
                if (op == 0x73 || callee_c.result != K::Void) push(res);
            }
        }
        pc = next;
    }
    throw ir::Error{3, m.token, 0, "convert base64 fell off end of IL", &core_->image};
}

}  // namespace convert_base64_detail

class LinkedConvertBase64::Shared {
public:
    explicit Shared(const Module& core) : program(core) {}
    convert_base64_detail::Program program;
};

bool LinkedConvertBase64::candidate(const Call& call) {
    return call.builtin == Builtin::ConvertValue &&
           (call.id == convert_base64_detail::op_base64 || call.id == convert_base64_detail::op_unbase64);
}

std::shared_ptr<const LinkedConvertBase64::Shared> LinkedConvertBase64::share(const Module& core) {
    return std::make_shared<const Shared>(core);
}

LinkedConvertBase64::LinkedConvertBase64(std::shared_ptr<const Shared> shared, uint32_t entry_token)
    : shared_(std::move(shared)) {
    using namespace convert_base64_detail;
    for (uint8_t i = 0; i < static_cast<uint8_t>(Id::RootCount); ++i) {
        if (shared_->program.at(static_cast<Id>(i)).function.method->token == entry_token) {
            root_ = i;
            return;
        }
    }
    throw metadata::ParseError{5, 0, "unsupported convert base64 entry method"};
}


const metadata::Image& LinkedConvertBase64::image() const { return shared_->program.core().image; }

const Method& LinkedConvertBase64::target() const {
    return *shared_->program.at(static_cast<convert_base64_detail::Id>(root_)).function.method;
}

LinkedConvertBase64::ResultKind LinkedConvertBase64::result_kind() const {
    using namespace convert_base64_detail;
    switch (static_cast<Id>(root_)) {
    case Id::ToB64Arr:
    case Id::ToB64ArrOpt:
    case Id::ToB64ArrRange:
    case Id::ToB64ArrRangeOpt:
    case Id::ToB64SpanOpt:
        return ResultKind::String;
    case Id::ToB64CharArr:
    case Id::ToB64CharArrOpt:
        return ResultKind::Int32;
    case Id::TryToB64Chars:
    case Id::TryFromB64Str:
    case Id::TryFromB64Chars:
        return ResultKind::Boolean;
    case Id::FromB64Str:
    case Id::FromB64CharArr:
        return ResultKind::ByteArray;
    default:
        return ResultKind::Int32;
    }
}

size_t LinkedConvertBase64::size_bytes() const { return shared_->program.bytes; }

bool LinkedConvertBase64::matches_call(const Call& call) const {
    using namespace convert_base64_detail;
    if (!candidate(call)) return false;
    const auto& p = call.signature.parameters;
    const auto rk = call.signature.result.kind;
    switch (static_cast<Id>(root_)) {
    case Id::ToB64Arr:
        return call.id == op_base64 && rk == Kind::String && p.size() == 1 && p[0].kind == Kind::ByteArray;
    case Id::ToB64ArrOpt:
        return call.id == op_base64 && rk == Kind::String && p.size() == 2 &&
               p[0].kind == Kind::ByteArray && p[1].kind == Kind::I32;
    case Id::ToB64ArrRange:
        return call.id == op_base64 && rk == Kind::String && p.size() == 3 &&
               p[0].kind == Kind::ByteArray && p[1].kind == Kind::I32 && p[2].kind == Kind::I32;
    case Id::ToB64ArrRangeOpt:
        return call.id == op_base64 && rk == Kind::String && p.size() == 4 &&
               p[0].kind == Kind::ByteArray && p[1].kind == Kind::I32 &&
               p[2].kind == Kind::I32 && p[3].kind == Kind::I32;
    case Id::ToB64SpanOpt:
        return call.id == op_base64 && rk == Kind::String && p.size() == 2 &&
               p[0].kind == Kind::ReadOnlyByteSpan && p[1].kind == Kind::I32;
    case Id::ToB64CharArr:
        return call.id == op_base64 && rk == Kind::I32 && p.size() == 5 &&
               p[0].kind == Kind::ByteArray && p[1].kind == Kind::I32 && p[2].kind == Kind::I32 &&
               p[3].kind == Kind::CharArray && p[4].kind == Kind::I32;
    case Id::ToB64CharArrOpt:
        return call.id == op_base64 && rk == Kind::I32 && p.size() == 6 &&
               p[0].kind == Kind::ByteArray && p[1].kind == Kind::I32 && p[2].kind == Kind::I32 &&
               p[3].kind == Kind::CharArray && p[4].kind == Kind::I32 && p[5].kind == Kind::I32;
    case Id::TryToB64Chars:
        return call.id == op_base64 && rk == Kind::I32 && p.size() == 4 &&
               p[0].kind == Kind::ReadOnlyByteSpan && p[1].kind == Kind::CharSpan &&
               p[2].kind == Kind::ByRef && p[3].kind == Kind::I32;
    case Id::FromB64Str:
        return call.id == op_unbase64 && rk == Kind::ByteArray && p.size() == 1 && p[0].kind == Kind::String;
    case Id::TryFromB64Str:
        return call.id == op_unbase64 && rk == Kind::I32 && p.size() == 3 &&
               p[0].kind == Kind::String && p[1].kind == Kind::ByteSpan && p[2].kind == Kind::ByRef;
    case Id::TryFromB64Chars:
        return call.id == op_unbase64 && rk == Kind::I32 && p.size() == 3 &&
               p[0].kind == Kind::ReadOnlyCharSpan && p[1].kind == Kind::ByteSpan && p[2].kind == Kind::ByRef;
    case Id::FromB64CharArr:
        return call.id == op_unbase64 && rk == Kind::ByteArray && p.size() == 3 &&
               p[0].kind == Kind::CharArray && p[1].kind == Kind::I32 && p[2].kind == Kind::I32;
    default:
        return false;
    }
}

uint32_t LinkedConvertBase64::execute(const Input& input, Host& host) const {
    using namespace convert_base64_detail;
    const auto& prog = shared_->program;
    RuntimeContext ctx{input, host, prog.core(), prog.encode_table(), prog.decode_table(), {}, {}};
    Program::Args args{};

    const auto make_ros_byte = [&]() {
        Cell c{K::RosByte};
        c.span.ptr = {Backing::InputByteView, 0, 0, input.source_bytes.length, 0, false};
        c.span.length = input.source_bytes.length;
        c.span.elem_size = 1;
        return c;
    };
    const auto make_span_byte = [&]() {
        Cell c{K::SpanByte};
        c.span.ptr = {Backing::OutputByteView, 0, 0, input.dest_bytes.length, 0, true};
        c.span.length = input.dest_bytes.length;
        c.span.elem_size = 1;
        c.span.writable = true;
        return c;
    };
    const auto make_ros_char = [&]() {
        Cell c{K::RosChar};
        c.span.ptr = {Backing::InputCharView, input.source_chars.handle, 0,
                      input.source_chars.length * 2, input.source_chars.offset, false};
        c.span.length = input.source_chars.length;
        c.span.elem_size = 2;
        return c;
    };
    const auto make_span_char = [&]() {
        Cell c{K::SpanChar};
        c.span.ptr = {Backing::OutputCharView, input.dest_chars.handle, 0,
                      input.dest_chars.length * 2, input.dest_chars.offset, true};
        c.span.length = input.dest_chars.length;
        c.span.elem_size = 2;
        c.span.writable = true;
        return c;
    };
    const auto make_out_ref = [](uint32_t idx) {
        return Cell{K::IntRef, idx, 0, 100};
    };

    const auto id = static_cast<Id>(root_);
    switch (id) {
    case Id::ToB64Arr:
        args[0] = {K::ByteArray, input.handle};
        break;
    case Id::ToB64ArrOpt:
        args[0] = {K::ByteArray, input.handle};
        args[1] = {K::Int, 0, input.options};
        break;
    case Id::ToB64ArrRange:
        args[0] = {K::ByteArray, input.handle};
        args[1] = {K::Int, 0, input.first};
        args[2] = {K::Int, 0, input.second};
        break;
    case Id::ToB64ArrRangeOpt:
        args[0] = {K::ByteArray, input.handle};
        args[1] = {K::Int, 0, input.first};
        args[2] = {K::Int, 0, input.second};
        args[3] = {K::Int, 0, input.options};
        break;
    case Id::ToB64SpanOpt:
        args[0] = make_ros_byte();
        args[1] = {K::Int, 0, input.options};
        break;
    case Id::ToB64CharArr:
        args[0] = {K::ByteArray, input.handle};
        args[1] = {K::Int, 0, input.first};
        args[2] = {K::Int, 0, input.second};
        args[3] = {K::CharArray, input.secondary};
        args[4] = {K::Int, 0, input.third};
        break;
    case Id::ToB64CharArrOpt:
        args[0] = {K::ByteArray, input.handle};
        args[1] = {K::Int, 0, input.first};
        args[2] = {K::Int, 0, input.second};
        args[3] = {K::CharArray, input.secondary};
        args[4] = {K::Int, 0, input.third};
        args[5] = {K::Int, 0, input.options};
        break;
    case Id::TryToB64Chars:
        args[0] = make_ros_byte();
        args[1] = make_span_char();
        args[2] = make_out_ref(0);
        args[3] = {K::Int, 0, input.options};
        break;
    case Id::FromB64Str:
        args[0] = {K::Text, input.handle};
        break;
    case Id::TryFromB64Str:
        args[0] = {K::Text, input.handle};
        args[1] = make_span_byte();
        args[2] = make_out_ref(0);
        break;
    case Id::TryFromB64Chars:
        args[0] = make_ros_char();
        args[1] = make_span_byte();
        args[2] = make_out_ref(0);
        break;
    case Id::FromB64CharArr:
        args[0] = {K::CharArray, input.handle};
        args[1] = {K::Int, 0, input.first};
        args[2] = {K::Int, 0, input.second};
        break;
    default:
        throw ir::Error{5, target().token, 0, "invalid convert base64 root", &image()};
    }

    const Cell out = prog.execute_body(id, args, ctx, host.depth);
    switch (result_kind()) {
    case ResultKind::String:
        return ctx.publish_text(out.id, target().token, 0);
    case ResultKind::ByteArray:
        return out.id;
    case ResultKind::Int32:
        return static_cast<uint32_t>(out.u64);
    case ResultKind::Boolean:
        return out.u64 != 0 ? 1u : 0u;
    }
    return 0;
}

}  // namespace novaclr::vm::typed
