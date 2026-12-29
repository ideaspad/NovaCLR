// Included by managed_calls.cpp so the image-owned graph outlives every site.
#include "vm/semantics/exceptions.h"
#include "vm/typed/io_binary.h"
#include "vm/typed/linked_binary_io.h"
#include "vm/typed/linked_resource.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/strings.h"

#include <cstring>
#include <deque>
#include <unordered_map>

namespace novaclr::vm::typed {
namespace binary_io_il {

inline void require(bool condition, const char* reason) {
    if (!condition) throw metadata::ParseError{5, 0, reason};
}

inline void check_image(const Module& core) {
    constexpr std::string_view hash = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
    constexpr auto hex = "0123456789abcdef";
    size_t i = 0;
    require(linked_core_module(core), "invalid binary I/O implementation");
    for (const auto b : core.image.sha256) {
        require(hash[i++] == hex[b >> 4] && hash[i++] == hex[b & 15], "unverified binary I/O CoreLib");
    }
}

inline std::vector<uint8_t> read_blob(const Module& module, metadata::FileRange slice) {
    if (!slice.size || slice.offset > module.image.bytes.size() ||
        slice.size > module.image.bytes.size() - slice.offset) return {};
    return std::vector<uint8_t>(module.image.bytes.begin() + slice.offset,
                                module.image.bytes.begin() + slice.offset + slice.size);
}

inline void decode_core_handlers(const Module& core, Function& fn) {
    const auto& m = *fn.method;
    if (!m.has_sections) return;
    const auto& bytes = core.image.bytes;
    const size_t end = m.body_offset + m.body_size;
    const size_t start = (m.il_offset + m.il_size + 3u) & ~size_t{3u};
    require(m.body_offset <= bytes.size() && m.body_size <= bytes.size() - m.body_offset &&
            start + 4 <= end, "invalid CoreLib EH section");
    const uint8_t flags = bytes[start];
    const bool fat = (flags & 0x40u) != 0;
    const size_t size = fat
        ? (uint32_t{bytes[start + 1]} | (uint32_t{bytes[start + 2]} << 8) | (uint32_t{bytes[start + 3]} << 16))
        : size_t{bytes[start + 1]};
    require((flags & 0x3fu) == 1u && size > 4 && start + size <= end, "invalid CoreLib EH header");
    std::vector<uint8_t> scratch(bytes.begin() + start, bytes.begin() + start + size);
    scratch.front() &= 0x7fu;
    semantics::Regions regions;
    require(regions.decode_typed(scratch.data(), scratch.size(), static_cast<uint32_t>(m.il_size)) ==
            semantics::RegionStatus::Ok, "invalid CoreLib EH clauses");
    const auto idx_of = [&](uint32_t off) -> uint32_t {
        if (off == m.il_size) return static_cast<uint32_t>(fn.code.size());
        const auto it = std::lower_bound(fn.code.begin(), fn.code.end(), off,
            [](const Instruction& ins, uint32_t k) { return ins.il < k; });
        require(it != fn.code.end() && it->il == off, "CoreLib EH boundary inside instruction");
        return static_cast<uint32_t>(it - fn.code.begin());
    };
    for (const auto& cl : regions.clauses()) {
        fn.handlers.push_back(Handler{
            idx_of(cl.guarded.begin), idx_of(cl.guarded.end),
            idx_of(cl.handler.begin), idx_of(cl.handler.end),
            cl.catch_token,
            cl.filter == UINT32_MAX ? UINT32_MAX : idx_of(cl.filter),
            cl.fault
        });
    }
}

inline uint32_t find_typedef(const Module& core, std::string_view ns, std::string_view name,
                             uint32_t enclosing = 0) {
    const auto& t = core.tables;
    const auto n = t.count(2);
    for (uint32_t row = 1; row <= n; ++row) {
        if (t.string(t.get(2, row, 1)) != name || t.string(t.get(2, row, 2)) != ns) continue;
        const uint32_t tok = 0x02000000u | row;
        const auto it = core.classes.find(tok);
        const uint32_t actual_enclosing = it == core.classes.end() ? 0u : it->second.enclosing;
        if (actual_enclosing == enclosing) return tok;
    }
    return 0;
}

inline uint32_t find_field(const Module& core, uint32_t owner_td, std::string_view name) {
    const auto& t = core.tables;
    const uint32_t row = owner_td & 0xffffffu;
    if ((owner_td >> 24) != 2 || !row || row > t.count(2)) return 0;
    const uint32_t first = t.get(2, row, 4);
    const uint32_t end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
    for (uint32_t rid = first; rid < end; ++rid) {
        if (t.string(t.get(4, rid, 1)) == name) return 0x04000000u | rid;
    }
    return 0;
}

inline uint32_t find_method_by_sig(const Module& core, uint32_t owner_td, std::string_view name,
                                   const std::vector<uint8_t>& expected_sig) {
    const auto& t = core.tables;
    const uint32_t row = owner_td & 0xffffffu;
    if ((owner_td >> 24) != 2 || !row || row > t.count(2)) return 0;
    const uint32_t first = t.get(2, row, 5);
    const uint32_t end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
    for (uint32_t rid = first; rid < end; ++rid) {
        if (t.string(t.get(6, rid, 3)) != name) continue;
        const auto sig = read_blob(core, t.blob(t.get(6, rid, 4)));
        if (sig == expected_sig) return 0x06000000u | rid;
    }
    return 0;
}

inline uint32_t find_method_single(const Module& core, uint32_t owner_td, std::string_view name,
                                   uint32_t param_count, bool is_static) {
    const auto& t = core.tables;
    const uint32_t row = owner_td & 0xffffffu;
    if ((owner_td >> 24) != 2 || !row || row > t.count(2)) return 0;
    const uint32_t first = t.get(2, row, 5);
    const uint32_t end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
    for (uint32_t rid = first; rid < end; ++rid) {
        if (t.string(t.get(6, rid, 3)) != name) continue;
        const auto& m = core.image.methods.at(rid - 1);
        const bool m_static = (m.flags & 0x10u) != 0;
        if (m_static == is_static && m.parameter_count == param_count) return 0x06000000u | rid;
    }
    return 0;
}

// Decodes a compressed unsigned integer from a metadata signature blob.
inline bool read_cu32(const std::vector<uint8_t>& blob, size_t& pos, uint32_t& out) {
    if (pos >= blob.size()) return false;
    const uint8_t b0 = blob[pos++];
    if ((b0 & 0x80u) == 0) { out = b0; return true; }
    if ((b0 & 0xc0u) == 0x80u) {
        if (pos >= blob.size()) return false;
        out = (static_cast<uint32_t>(b0 & 0x3fu) << 8) | blob[pos++];
        return true;
    }
    if ((b0 & 0xe0u) == 0xc0u) {
        if (pos + 3 > blob.size()) return false;
        out = (static_cast<uint32_t>(b0 & 0x1fu) << 24) |
              (static_cast<uint32_t>(blob[pos]) << 16) |
              (static_cast<uint32_t>(blob[pos + 1]) << 8) |
              static_cast<uint32_t>(blob[pos + 2]);
        pos += 3;
        return true;
    }
    return false;
}

inline uint32_t decode_typedef_or_ref(uint32_t coded) {
    const uint32_t tag = coded & 3u;
    const uint32_t row = coded >> 2;
    if (!row) return 0;
    if (tag == 0) return 0x02000000u | row;
    if (tag == 1) return 0x01000000u | row;
    if (tag == 2) return 0x1b000000u | row;
    return 0;
}

// Elementary CLI type tag parsed from a CoreLib signature or TypeSpec/MethodSpec.
struct ElemType {
    uint8_t tag = 0; // CLI ElementType (2=Bool, 3=Char, 4=I1, 5=U1, 6=I2, 7=U2, 8=I4, 9=U4, 10=I8, 11=U8, 12=R4, 13=R8, 14=Str, 0x11=VT, 0x12=Class, 0x13=Var, 0x1e=MVar, 0x1d=SzArray, 0x15=GenericInst, 0x18=I, 0x19=U, 0x1c=Obj)
    uint32_t token = 0; // TypeDef/TypeSpec token or var index
    uint8_t sub_tag = 0; // for SzArray or GenericInst single arg
    uint32_t sub_token = 0;
};

inline bool parse_elem_type(const std::vector<uint8_t>& blob, size_t& pos, ElemType& out) {
    out = {};
    while (pos < blob.size() && (blob[pos] == 0x1fu || blob[pos] == 0x20u || blob[pos] == 0x45u)) {
        const uint8_t mod = blob[pos++];
        if (mod != 0x45u) {
            uint32_t ignored = 0;
            if (!read_cu32(blob, pos, ignored)) return false;
        }
    }
    if (pos >= blob.size()) return false;
    const uint8_t tag = blob[pos++];
    out.tag = tag;
    switch (tag) {
    case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07:
    case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x0e:
    case 0x18: case 0x19: case 0x1c:
        return true;
    case 0x0f: // PTR
    case 0x10: // BYREF
    case 0x1d: { // SZARRAY
        ElemType sub{};
        if (!parse_elem_type(blob, pos, sub)) return false;
        out.sub_tag = sub.tag;
        out.sub_token = sub.token;
        return true;
    }
    case 0x11: // VALUETYPE
    case 0x12: { // CLASS
        uint32_t coded = 0;
        if (!read_cu32(blob, pos, coded)) return false;
        out.token = decode_typedef_or_ref(coded);
        return out.token != 0;
    }
    case 0x13: // VAR
    case 0x1e: { // MVAR
        uint32_t idx = 0;
        if (!read_cu32(blob, pos, idx)) return false;
        out.token = idx;
        return true;
    }
    case 0x15: { // GENERICINST
        if (pos >= blob.size()) return false;
        ++pos; // 0x11 or 0x12
        uint32_t coded = 0;
        if (!read_cu32(blob, pos, coded)) return false;
        out.token = decode_typedef_or_ref(coded);
        uint32_t argc = 0;
        if (!read_cu32(blob, pos, argc) || !argc) return false;
        for (uint32_t i = 0; i < argc; ++i) {
            ElemType arg{};
            if (!parse_elem_type(blob, pos, arg)) return false;
            if (i == 0) { out.sub_tag = arg.tag; out.sub_token = arg.token; }
        }
        return true;
    }
    default:
        return false;
    }
}

enum class FieldRole : uint8_t {
    None,
    // BinaryReader
    BrStream, BrEncoding, BrDecoder, BrCharBuffer, BrMaxCharsSize,
    BrTwoBytesPerChar, BrIsMemoryStream, BrLeaveOpen, BrDisposed,
    // BinaryWriter
    BwNull, BwOutStream, BwEncoding, BwLeaveOpen, BwUseFastUtf8,
    // Stream
    StreamNull,
    // MemoryStream
    MsBuffer, MsOrigin, MsPosition, MsLength, MsCapacity, MsExpandable, MsWritable, MsIsOpen, MsLastReadTask,
    // Span / ReadOnlySpan
    SpanReference, SpanLength,
    // Index / Range / ValueTuple<int,int>
    IndexValue, RangeStart, RangeEnd, TupleItem1, TupleItem2,
    // Statics & Runtime
    BitConverterLittleEndian, StringEmpty, SbCacheInstance,
    RawArrayData, RawDataData, MtComponentSize, MtBaseSize,
    // Exceptions
    ExMessage, ExParamName, ExObjectName, ExActualValue, ExHResult, ExXCode,
    // EmptyArray<T>.Value
    EmptyArrayValue
};

enum class IntrinsicKind : uint8_t {
    None,
    ObjectCtor,
    ObjectGetType,
    TypeGetTypeFromHandle,
    TypeEquality,
    TypeInequality,
    TypeIsValueType,
    GcSuppressFinalize,
    UnsafeAsRef,
    UnsafeAsObj,
    UnsafeAdd,
    UnsafeAddByteOffset,
    UnsafeReadUnaligned,
    UnsafeWriteUnaligned,
    MemoryMarshalGetArrayDataRef,
    RhIsRefOrContainsRefs,
    RhGetMethodTable,
    MtIsSzArray,
    MtContainsGcPointers,
    ArrayNativeLength,
    SpanHelpersMemmove,
    SpanHelpersClearNoRefs,
    SrUsingResourceKeys,
    SrInternalGetResourceString,
    StringGetLength,
    StringGetRawStringData,
    StringFormat1,
    StringFormat2,
    EncodingGetUtf8,
    EncodingIsUtf8CodePage,
    EncodingGetEncoderFallback,
    EncoderFallbackMaxCharCount,
    EncodingGetMaxCharCount,
    EncodingGetMaxByteCount,
    EncodingGetByteCountStr,
    EncodingGetBytesSpan,
    EncodingGetStringSpan,
    EncodingGetDecoder,
    EncodingGetEncoder,
    DecoderGetCharsSpan,
    EncoderConvertSpan,
    ArrayPoolShared,
    ArrayPoolRent,
    ArrayPoolReturn,
    SbCtorCap,
    SbGetCapacity,
    SbClear,
    SbAppendCharRef,
    SbToString
};

struct MethodBody {
    const Method* method = nullptr;
    uint32_t owner = 0;
    bool is_static = false;
    bool has_return = false;
    uint8_t ret_tag = 0;
    uint32_t param_count = 0;
    Function fn;
    std::vector<uint8_t> raw_sig;
    std::vector<uint8_t> local_tags;
    std::vector<uint32_t> local_tokens;
    IntrinsicKind intrinsic = IntrinsicKind::None;
};

}  // namespace binary_io_il

struct LinkedBinaryIO::Graph {
    const Module* core = nullptr;
    std::unique_ptr<metadata::UserStringHeap> user_strings;
    LinkedBinaryIO::Request request{};
    uint32_t entry_token = 0;
    size_t total_bytes = 0;

    // Resolved CoreLib TypeDefs
    uint32_t td_binary_reader = 0;
    uint32_t td_binary_writer = 0;
    uint32_t td_stream = 0;
    uint32_t td_memory_stream = 0;
    uint32_t td_null_stream = 0;
    uint32_t td_span = 0;
    uint32_t td_ro_span = 0;
    uint32_t td_index = 0;
    uint32_t td_range = 0;
    uint32_t td_value_tuple2 = 0;
    uint32_t td_unicode_encoding = 0;
    uint32_t td_encoding = 0;
    uint32_t td_decoder = 0;
    uint32_t td_encoder = 0;
    uint32_t td_encoder_fallback = 0;
    uint32_t td_array_pool = 0;
    uint32_t td_string_builder = 0;
    uint32_t td_sb_cache = 0;
    uint32_t td_empty_array = 0;
    uint32_t td_half = 0;
    uint32_t td_int32 = 0;
    uint32_t td_byte = 0;
    uint32_t td_char = 0;
    uint32_t td_intptr = 0;
    uint32_t td_raw_array_data = 0;
    uint32_t td_raw_data = 0;
    uint32_t td_method_table = 0;
    uint32_t td_inumber_base = 0;

    // Virtual dispatch maps: Stream MethodDef token -> (MemoryStream MethodDef, NullStream MethodDef)
    std::unordered_map<uint32_t, uint32_t> ms_overrides;
    std::unordered_map<uint32_t, uint32_t> null_overrides;
    // Constrained interface dispatch: INumberBase::IsNegative -> Int32::IsNegative
    uint32_t md_int32_is_negative = 0;

    // FieldDef -> FieldRole
    std::unordered_map<uint32_t, binary_io_il::FieldRole> field_roles;
    // Exception TypeDef -> qualified name
    std::unordered_map<uint32_t, std::string> exception_names;
    // Loaded CoreLib MethodDef bodies
    std::unordered_map<uint32_t, binary_io_il::MethodBody> methods;
    // CoreLib SpanHelpers::Memmove via existing LinkedByteMove
    std::unique_ptr<LinkedByteMove> byte_move;
    uint32_t md_span_helpers_memmove = 0;

    bool is_exception_type(uint32_t td) const { return exception_names.count(td) != 0; }

    binary_io_il::IntrinsicKind classify_intrinsic(const Method& m, uint32_t owner_td) const {
        using K = binary_io_il::IntrinsicKind;
        const std::string_view type = m.type;
        const std::string_view name = m.name;
        if (type == "System.Object" && name == ".ctor") return K::ObjectCtor;
        if (type == "System.Object" && name == "GetType") return K::ObjectGetType;
        if (type == "System.Type" && name == "GetTypeFromHandle") return K::TypeGetTypeFromHandle;
        if (type == "System.Type" && name == "op_Equality") return K::TypeEquality;
        if (type == "System.Type" && name == "op_Inequality") return K::TypeInequality;
        if (type == "System.Type" && name == "get_IsValueType") return K::TypeIsValueType;
        if (type == "System.GC" && name == "SuppressFinalize") return K::GcSuppressFinalize;
        if (type == "System.Runtime.CompilerServices.Unsafe") {
            if (name == "As") return m.parameter_count == 1 && (m.flags & 0x10u) ?
                (read_blob_sig_has_byref(m) ? K::UnsafeAsRef : K::UnsafeAsObj) : K::None;
            if (name == "Add") return K::UnsafeAdd;
            if (name == "AddByteOffset") return K::UnsafeAddByteOffset;
            if (name == "ReadUnaligned") return K::UnsafeReadUnaligned;
            if (name == "WriteUnaligned") return K::UnsafeWriteUnaligned;
        }
        if (type == "System.Runtime.InteropServices.MemoryMarshal" &&
            name == "GetArrayDataReference" && (m.calling_convention & 0x10u))
            return K::MemoryMarshalGetArrayDataRef;
        if (type == "System.Runtime.CompilerServices.RuntimeHelpers") {
            if (name == "IsReferenceOrContainsReferences") return K::RhIsRefOrContainsRefs;
            if (name == "GetMethodTable") return K::RhGetMethodTable;
        }
        if (owner_td == td_method_table) {
            if (name == "get_IsSzArray") return K::MtIsSzArray;
            if (name == "get_ContainsGCPointers") return K::MtContainsGcPointers;
        }
        if (type == "System.Array" && name == "get_NativeLength") return K::ArrayNativeLength;
        if (type == "System.SpanHelpers" && name == "Memmove") return K::SpanHelpersMemmove;
        if (type == "System.SpanHelpers" && name == "ClearWithoutReferences") return K::SpanHelpersClearNoRefs;
        if (type == "System.SR" && name == "UsingResourceKeys") return K::SrUsingResourceKeys;
        if (type == "System.SR" && name == "InternalGetResourceString") return K::SrInternalGetResourceString;
        if (type == "System.String") {
            if (name == "get_Length") return K::StringGetLength;
            if (name == "GetRawStringData") return K::StringGetRawStringData;
            if (name == "Format" && m.parameter_count == 2) return K::StringFormat1;
            if (name == "Format" && m.parameter_count == 3) return K::StringFormat2;
        }
        if (owner_td == td_encoding || type == "System.Text.Encoding") {
            if (name == "get_UTF8") return K::EncodingGetUtf8;
            if (name == "get_IsUTF8CodePage") return K::EncodingIsUtf8CodePage;
            if (name == "get_EncoderFallback") return K::EncodingGetEncoderFallback;
            if (name == "GetMaxCharCount") return K::EncodingGetMaxCharCount;
            if (name == "GetMaxByteCount") return K::EncodingGetMaxByteCount;
            if (name == "GetByteCount" && m.parameter_count == 1) return K::EncodingGetByteCountStr;
            if (name == "GetBytes" && m.parameter_count == 2) return K::EncodingGetBytesSpan;
            if (name == "GetString" && m.parameter_count == 1) return K::EncodingGetStringSpan;
            if (name == "GetDecoder") return K::EncodingGetDecoder;
            if (name == "GetEncoder") return K::EncodingGetEncoder;
        }
        if (owner_td == td_encoder_fallback && name == "get_MaxCharCount") return K::EncoderFallbackMaxCharCount;
        if (owner_td == td_decoder && name == "GetChars" && m.parameter_count == 3) return K::DecoderGetCharsSpan;
        if (owner_td == td_encoder && name == "Convert" && m.parameter_count == 6) return K::EncoderConvertSpan;
        if (owner_td == td_array_pool) {
            if (name == "get_Shared") return K::ArrayPoolShared;
            if (name == "Rent") return K::ArrayPoolRent;
            if (name == "Return") return K::ArrayPoolReturn;
        }
        if (owner_td == td_string_builder) {
            if (name == ".ctor" && m.parameter_count == 1) return K::SbCtorCap;
            if (name == "get_Capacity") return K::SbGetCapacity;
            if (name == "Clear") return K::SbClear;
            if (name == "Append" && m.parameter_count == 2) return K::SbAppendCharRef;
            if (name == "ToString" && m.parameter_count == 0) return K::SbToString;
        }
        if (type == "System.Object" && name == "ToString") return K::SbToString;
        return K::None;
    }

    bool read_blob_sig_has_byref(const Method& m) const {
        const auto sig = binary_io_il::read_blob(*core, core->tables.blob(core->tables.get(6, m.token & 0xffffffu, 4)));
        return sig.size() >= 5 && sig[0] == 0x10 && sig[3] == 0x10;
    }

    uint32_t resolve_member_to_methoddef(uint32_t token, uint32_t constraint = 0) const {
        const auto& t = core->tables;
        const uint32_t tbl = token >> 24;
        const uint32_t row = token & 0xffffffu;
        if (tbl == 6) return token;
        if (tbl == 43) {
            binary_io_il::require(row && row <= t.count(43), "invalid MethodSpec in CoreLib");
            const uint32_t coded = t.get(43, row, 0);
            const uint32_t inner = ((coded & 1u) ? 0x0a000000u : 0x06000000u) | (coded >> 1);
            return resolve_member_to_methoddef(inner, constraint);
        }
        if (tbl == 10) {
            binary_io_il::require(row && row <= t.count(10), "invalid MemberRef in CoreLib");
            const uint32_t parent = t.get(10, row, 0);
            const auto name = t.string(t.get(10, row, 1));
            const auto sig = binary_io_il::read_blob(*core, t.blob(t.get(10, row, 2)));
            const uint32_t pt = parent & 7u;
            const uint32_t pr = parent >> 3;
            uint32_t owner_td = 0;
            if (pt == 0) {
                owner_td = 0x02000000u | pr;
            } else if (pt == 4) {
                binary_io_il::require(pr && pr <= t.count(27), "invalid MemberRef TypeSpec");
                const auto ts = binary_io_il::read_blob(*core, t.blob(t.get(27, pr, 0)));
                size_t pos = 0;
                binary_io_il::ElemType et{};
                binary_io_il::require(binary_io_il::parse_elem_type(ts, pos, et), "invalid TypeSpec blob");
                if (et.tag == 0x15u) owner_td = et.token;
                else if (et.tag == 0x11u || et.tag == 0x12u) owner_td = et.token;
                else return 0;
            } else {
                return 0;
            }
            if (owner_td == td_inumber_base && name == "IsNegative" && constraint) {
                return md_int32_is_negative;
            }
            return binary_io_il::find_method_by_sig(*core, owner_td, name, sig);
        }
        return 0;
    }

    binary_io_il::FieldRole resolve_field_role(uint32_t token) const {
        const auto& t = core->tables;
        const uint32_t tbl = token >> 24;
        const uint32_t row = token & 0xffffffu;
        if (tbl == 4) {
            const auto it = field_roles.find(token);
            return it == field_roles.end() ? binary_io_il::FieldRole::None : it->second;
        }
        if (tbl == 10 && row && row <= t.count(10)) {
            const uint32_t parent = t.get(10, row, 0);
            const auto name = t.string(t.get(10, row, 1));
            if ((parent & 7u) == 4) {
                const uint32_t pr = parent >> 3;
                if (pr && pr <= t.count(27)) {
                    const auto ts = binary_io_il::read_blob(*core, t.blob(t.get(27, pr, 0)));
                    size_t pos = 0;
                    binary_io_il::ElemType et{};
                    if (binary_io_il::parse_elem_type(ts, pos, et) && et.tag == 0x15u) {
                        const uint32_t fd = binary_io_il::find_field(*core, et.token, name);
                        const auto it = field_roles.find(fd);
                        if (it != field_roles.end()) return it->second;
                    }
                }
            }
        }
        return binary_io_il::FieldRole::None;
    }

    void init_metadata() {
        using namespace binary_io_il;
        const auto& c = *core;
        td_binary_reader = find_typedef(c, "System.IO", "BinaryReader");
        td_binary_writer = find_typedef(c, "System.IO", "BinaryWriter");
        td_stream = find_typedef(c, "System.IO", "Stream");
        td_memory_stream = find_typedef(c, "System.IO", "MemoryStream");
        td_null_stream = find_typedef(c, "", "NullStream", td_stream);
        td_span = find_typedef(c, "System", "Span`1");
        td_ro_span = find_typedef(c, "System", "ReadOnlySpan`1");
        td_index = find_typedef(c, "System", "Index");
        td_range = find_typedef(c, "System", "Range");
        td_value_tuple2 = find_typedef(c, "System", "ValueTuple`2");
        td_unicode_encoding = find_typedef(c, "System.Text", "UnicodeEncoding");
        td_encoding = find_typedef(c, "System.Text", "Encoding");
        td_decoder = find_typedef(c, "System.Text", "Decoder");
        td_encoder = find_typedef(c, "System.Text", "Encoder");
        td_encoder_fallback = find_typedef(c, "System.Text", "EncoderFallback");
        td_array_pool = find_typedef(c, "System.Buffers", "ArrayPool`1");
        td_string_builder = find_typedef(c, "System.Text", "StringBuilder");
        td_sb_cache = find_typedef(c, "System.Text", "StringBuilderCache");
        td_empty_array = find_typedef(c, "", "EmptyArray`1", find_typedef(c, "System", "Array"));
        td_half = find_typedef(c, "System", "Half");
        td_int32 = find_typedef(c, "System", "Int32");
        td_byte = find_typedef(c, "System", "Byte");
        td_char = find_typedef(c, "System", "Char");
        td_intptr = find_typedef(c, "System", "IntPtr");
        td_raw_array_data = find_typedef(c, "System.Runtime.CompilerServices", "RawArrayData");
        td_raw_data = find_typedef(c, "System.Runtime.CompilerServices", "RawData");
        td_method_table = find_typedef(c, "System.Runtime.CompilerServices", "MethodTable");
        td_inumber_base = find_typedef(c, "System.Numerics", "INumberBase`1");
        require(td_binary_reader && td_binary_writer && td_stream && td_memory_stream &&
                td_null_stream && td_span && td_ro_span && td_index && td_range &&
                td_value_tuple2 && td_encoding && td_half && td_int32 && td_byte && td_char,
                "missing CoreLib binary I/O definitions");

        const auto reg_field = [&](uint32_t td, std::string_view name, FieldRole role) {
            if (!td) return;
            const uint32_t fd = find_field(c, td, name);
            require(fd != 0, "missing CoreLib binary I/O field");
            field_roles.emplace(fd, role);
        };
        reg_field(td_binary_reader, "_stream", FieldRole::BrStream);
        reg_field(td_binary_reader, "_encoding", FieldRole::BrEncoding);
        reg_field(td_binary_reader, "_decoder", FieldRole::BrDecoder);
        reg_field(td_binary_reader, "_charBuffer", FieldRole::BrCharBuffer);
        reg_field(td_binary_reader, "_maxCharsSize", FieldRole::BrMaxCharsSize);
        reg_field(td_binary_reader, "_2BytesPerChar", FieldRole::BrTwoBytesPerChar);
        reg_field(td_binary_reader, "_isMemoryStream", FieldRole::BrIsMemoryStream);
        reg_field(td_binary_reader, "_leaveOpen", FieldRole::BrLeaveOpen);
        reg_field(td_binary_reader, "_disposed", FieldRole::BrDisposed);

        reg_field(td_binary_writer, "Null", FieldRole::BwNull);
        reg_field(td_binary_writer, "OutStream", FieldRole::BwOutStream);
        reg_field(td_binary_writer, "_encoding", FieldRole::BwEncoding);
        reg_field(td_binary_writer, "_leaveOpen", FieldRole::BwLeaveOpen);
        reg_field(td_binary_writer, "_useFastUtf8", FieldRole::BwUseFastUtf8);

        reg_field(td_stream, "Null", FieldRole::StreamNull);

        reg_field(td_memory_stream, "_buffer", FieldRole::MsBuffer);
        reg_field(td_memory_stream, "_origin", FieldRole::MsOrigin);
        reg_field(td_memory_stream, "_position", FieldRole::MsPosition);
        reg_field(td_memory_stream, "_length", FieldRole::MsLength);
        reg_field(td_memory_stream, "_capacity", FieldRole::MsCapacity);
        reg_field(td_memory_stream, "_expandable", FieldRole::MsExpandable);
        reg_field(td_memory_stream, "_writable", FieldRole::MsWritable);
        reg_field(td_memory_stream, "_isOpen", FieldRole::MsIsOpen);
        reg_field(td_memory_stream, "_lastReadTask", FieldRole::MsLastReadTask);

        reg_field(td_span, "_reference", FieldRole::SpanReference);
        reg_field(td_span, "_length", FieldRole::SpanLength);
        reg_field(td_ro_span, "_reference", FieldRole::SpanReference);
        reg_field(td_ro_span, "_length", FieldRole::SpanLength);

        reg_field(td_index, "_value", FieldRole::IndexValue);
        reg_field(td_range, "<Start>k__BackingField", FieldRole::RangeStart);
        reg_field(td_range, "<End>k__BackingField", FieldRole::RangeEnd);
        reg_field(td_value_tuple2, "Item1", FieldRole::TupleItem1);
        reg_field(td_value_tuple2, "Item2", FieldRole::TupleItem2);

        reg_field(find_typedef(c, "System", "BitConverter"), "IsLittleEndian", FieldRole::BitConverterLittleEndian);
        reg_field(find_typedef(c, "System", "String"), "Empty", FieldRole::StringEmpty);
        reg_field(td_sb_cache, "t_cachedInstance", FieldRole::SbCacheInstance);
        reg_field(td_raw_array_data, "Data", FieldRole::RawArrayData);
        reg_field(td_raw_data, "Data", FieldRole::RawDataData);
        reg_field(td_method_table, "ComponentSize", FieldRole::MtComponentSize);
        reg_field(td_method_table, "BaseSize", FieldRole::MtBaseSize);
        if (td_empty_array) reg_field(td_empty_array, "Value", FieldRole::EmptyArrayValue);

        const auto reg_exc = [&](std::string_view ns, std::string_view name) {
            const uint32_t td = find_typedef(c, ns, name);
            require(td != 0, "missing CoreLib exception type");
            std::string full(ns);
            full.push_back('.');
            full.append(name);
            exception_names.emplace(td, std::move(full));
            return td;
        };
        const uint32_t td_ex = reg_exc("System", "Exception");
        reg_exc("System", "SystemException");
        const uint32_t td_arg = reg_exc("System", "ArgumentException");
        reg_exc("System", "ArgumentNullException");
        const uint32_t td_aoor = reg_exc("System", "ArgumentOutOfRangeException");
        reg_exc("System", "InvalidOperationException");
        const uint32_t td_ode = reg_exc("System", "ObjectDisposedException");
        reg_exc("System", "FormatException");
        reg_exc("System", "NotSupportedException");
        reg_exc("System", "IndexOutOfRangeException");
        reg_exc("System", "ArrayTypeMismatchException");
        reg_exc("System.IO", "IOException");
        reg_exc("System.IO", "EndOfStreamException");

        reg_field(td_ex, "_message", FieldRole::ExMessage);
        reg_field(td_ex, "_HResult", FieldRole::ExHResult);
        reg_field(td_ex, "_xcode", FieldRole::ExXCode);
        reg_field(td_arg, "_paramName", FieldRole::ExParamName);
        reg_field(td_aoor, "_actualValue", FieldRole::ExActualValue);
        reg_field(td_ode, "_objectName", FieldRole::ExObjectName);

        md_int32_is_negative = find_method_single(c, td_int32, "IsNegative", 1, true);
        require(md_int32_is_negative != 0, "missing Int32::IsNegative");

        const uint32_t td_span_helpers = find_typedef(c, "System", "SpanHelpers");
        md_span_helpers_memmove = find_method_single(c, td_span_helpers, "Memmove", 3, true);
        require(md_span_helpers_memmove != 0, "missing SpanHelpers::Memmove");

        // Build virtual dispatch tables for Stream methods overridden on MemoryStream and NullStream.
        const auto& t = c.tables;
        const uint32_t s_row = td_stream & 0xffffffu;
        const uint32_t s_first = t.get(2, s_row, 5);
        const uint32_t s_end = s_row == t.count(2) ? t.count(6) + 1 : t.get(2, s_row + 1, 5);
        for (uint32_t rid = s_first; rid < s_end; ++rid) {
            const uint32_t s_tok = 0x06000000u | rid;
            const auto& sm = c.image.methods.at(rid - 1);
            if (!(sm.flags & 0x40u)) continue; // non-virtual
            const auto sig = read_blob(c, t.blob(t.get(6, rid, 4)));
            if (const uint32_t m_ov = find_method_by_sig(c, td_memory_stream, sm.name, sig))
                ms_overrides.emplace(s_tok, m_ov);
            if (const uint32_t n_ov = find_method_by_sig(c, td_null_stream, sm.name, sig))
                null_overrides.emplace(s_tok, n_ov);
        }
    }

    void load_closure(uint32_t root_token) {
        using namespace binary_io_il;
        const auto& c = *core;
        std::deque<uint32_t> queue;
        const auto enqueue = [&](uint32_t tok) {
            if (!tok || (tok >> 24) != 6 || methods.count(tok)) return;
            const uint32_t rid = tok & 0xffffffu;
            require(rid && rid <= c.image.methods.size(), "invalid CoreLib MethodDef");
            const auto& m = c.image.methods.at(rid - 1);
            const uint32_t owner_td = c.owners.at(tok);
            MethodBody body;
            body.method = &m;
            body.owner = owner_td;
            body.is_static = (m.flags & 0x10u) != 0;
            body.param_count = m.parameter_count;
            body.raw_sig = read_blob(c, c.tables.blob(c.tables.get(6, rid, 4)));
            size_t pos = 0;
            if (body.raw_sig.size() >= 3) {
                const uint8_t cc = body.raw_sig[pos++];
                if (cc & 0x10u) { uint32_t gp = 0; read_cu32(body.raw_sig, pos, gp); }
                uint32_t pc = 0;
                read_cu32(body.raw_sig, pos, pc);
                ElemType rt{};
                if (parse_elem_type(body.raw_sig, pos, rt)) {
                    body.ret_tag = rt.tag;
                    body.has_return = rt.tag != 0x01u;
                }
            }
            body.intrinsic = classify_intrinsic(m, owner_td);
            if (body.intrinsic == IntrinsicKind::SpanHelpersMemmove && !byte_move) {
                byte_move = std::make_unique<LinkedByteMove>(c, m);
                total_bytes += byte_move->bytes();
            }
            if (body.intrinsic == IntrinsicKind::None) {
                require(m.il_size > 0, "unexpected native CoreLib method in binary I/O closure");
                body.fn.method = &m;
                body.fn.owner = owner_td;
                body.fn.origin = &c.image;
                decode(c, body.fn);
                if (m.has_sections) decode_core_handlers(c, body.fn);
                if (m.local_signature && (m.local_signature >> 24) == 17) {
                    const uint32_t lrow = m.local_signature & 0xffffffu;
                    const auto lblob = read_blob(c, c.tables.blob(c.tables.get(17, lrow, 0)));
                    size_t lpos = 0;
                    if (!lblob.empty() && lblob[lpos++] == 0x07u) {
                        uint32_t lcnt = 0;
                        if (read_cu32(lblob, lpos, lcnt)) {
                            body.local_tags.reserve(lcnt);
                            body.local_tokens.reserve(lcnt);
                            for (uint32_t i = 0; i < lcnt; ++i) {
                                ElemType lt{};
                                parse_elem_type(lblob, lpos, lt);
                                body.local_tags.push_back(lt.tag);
                                body.local_tokens.push_back(lt.token);
                            }
                        }
                    }
                }
                total_bytes += m.il_size;
                methods.emplace(tok, std::move(body));
                queue.push_back(tok);
            } else {
                methods.emplace(tok, std::move(body));
            }
        };

        enqueue(root_token);
        while (!queue.empty()) {
            const uint32_t cur = queue.front();
            queue.pop_front();
            const auto& fn = methods.at(cur).fn;
            for (const auto& ins : fn.code) {
                if (ins.op != 0x28u && ins.op != 0x6fu && ins.op != 0x73u) continue;
                const uint32_t target = resolve_member_to_methoddef(ins.operand, ins.constraint);
                if (!target) continue;
                const uint32_t t_owner = c.owners.at(target);
                const auto& tm = c.image.methods.at((target & 0xffffffu) - 1);
                // Do not expand unreachable cold paths (e.g. SR.UsingResourceKeys==true inline array join,
                // derived Stream.Read/Write base fallback with ArrayPool, or non-byte Array.CreateInstanceFromArrayType).
                if (tm.type == "System.String" && tm.name == "Join") continue;
                if (tm.type == "System.Array" && (tm.name == "CreateInstanceFromArrayType" ||
                                                  tm.name == "GetCorElementTypeOfElementType")) continue;
                if (tm.type == "System.Runtime.CompilerServices.RuntimeHelpers" &&
                    (tm.name == "IsPrimitiveType" || tm.name == "GetElementSize")) continue;
                if (tm.type == "System.Buffer" && tm.name == "BulkMoveWithWriteBarrier") continue;
                if (tm.type == "System.SpanHelpers" && tm.name == "ClearWithReferences") continue;
                if (tm.type == "<PrivateImplementationDetails>") continue;
                if (tm.type == "System.Runtime.CompilerServices.MethodTable" &&
                    tm.name == "get_MultiDimensionalArrayRank") continue;
                if (tm.type == "System.ThrowHelper" && tm.name == "ThrowInvalidTypeWithPointersNotSupported") continue;
                // Abstract Stream methods have no IL body on Stream itself; enqueue MemoryStream + NullStream overrides!
                if (t_owner == td_stream && (tm.flags & 0x400u)) {
                    if (const auto it = ms_overrides.find(target); it != ms_overrides.end()) enqueue(it->second);
                    if (const auto it = null_overrides.find(target); it != null_overrides.end()) enqueue(it->second);
                    continue;
                }
                enqueue(target);
                if (ins.op == 0x6fu && t_owner == td_stream) {
                    if (const auto it = ms_overrides.find(target); it != ms_overrides.end()) enqueue(it->second);
                    if (const auto it = null_overrides.find(target); it != null_overrides.end()) enqueue(it->second);
                }
            }
        }
    }
};

bool LinkedBinaryIO::parse_request(const Module& source, uint32_t token, Request& out) {
    out = {};
    if ((token >> 24) != 10) return false;
    const uint32_t row = token & 0xffffffu;
    if (!row || row > source.tables.count(10)) return false;
    const uint32_t parent = source.tables.get(10, row, 0);
    if ((parent & 7u) != 1) return false;
    const uint32_t rid = parent >> 3;
    const bool is_writer = runtime_type(source, rid, "BinaryWriter", "System.IO");
    const bool is_reader = !is_writer && runtime_type(source, rid, "BinaryReader", "System.IO");
    if (!is_writer && !is_reader) return false;

    const auto name = source.tables.string(source.tables.get(10, row, 1));
    const auto slice = source.tables.blob(source.tables.get(10, row, 2));
    Shape shape(source, slice);

    constexpr Type i{Kind::I32}, wide{Kind::I64}, enc{Kind::Encoding};
    constexpr Type bytes{Kind::ByteArray}, str{Kind::String};
    const Type owner = is_writer ? io_record::binary_writer : io_record::binary_reader;

    const auto accept = [&](bool ctor, Type ret, std::vector<Type> params) {
        out.token = token;
        out.writer = is_writer;
        out.ctor = ctor;
        out.name = std::string(name);
        out.receiver = owner;
        out.signature = {ret, std::move(params), true};
        out.raw_signature = binary_io_il::read_blob(source, slice);
        return true;
    };

    if (name == ".ctor") {
        for (uint8_t count = 1; count <= 3; ++count) {
            Shape s(source, slice);
            if (!s.take({0x20, count, 1, 0x12})) continue;
            if (!s.runtime("Stream", "System.IO")) return false;
            if (count == 1) return s.end() && accept(true, {}, {io_record::stream_type});
            if (!s.take({0x12}) || !s.runtime("Encoding", "System.Text")) return false;
            if (count == 2) return s.end() && accept(true, {}, {io_record::stream_type, enc});
            return s.end({2}) && accept(true, {}, {io_record::stream_type, enc, i});
        }
        return false;
    }
    if (name == "get_BaseStream") {
        return shape.take({0x20, 0, 0x12}) && shape.runtime("Stream", "System.IO") &&
               shape.end() && accept(false, io_record::stream_type, {});
    }
    if (name == "Close" || name == "Dispose") {
        return shape.end({0x20, 0, 1}) && accept(false, {}, {});
    }
    if (is_writer) {
        if (name == "Flush") return shape.end({0x20, 0, 1}) && accept(false, {}, {});
        if (name == "Seek") {
            return shape.take({0x20, 2, 10, 8, 0x11}) && shape.runtime("SeekOrigin", "System.IO") &&
                   shape.end() && accept(false, wide, {i, i});
        }
        if (name == "Write7BitEncodedInt") return shape.end({0x20, 1, 1, 8}) && accept(false, {}, {i});
        if (name == "Write7BitEncodedInt64") return shape.end({0x20, 1, 1, 10}) && accept(false, {}, {wide});
        if (name != "Write") return false;
        if (shape.end({0x20, 1, 1, 14})) return accept(false, {}, {str});
        if (shape.end({0x20, 1, 1, 0x1d, 5})) return accept(false, {}, {bytes});
        if (shape.end({0x20, 3, 1, 0x1d, 5, 8, 8})) return accept(false, {}, {bytes, i, i});
        {
            Shape s(source, slice);
            if (s.take({0x20, 1, 1, 0x15, 0x11}) && s.runtime("ReadOnlySpan`1") && s.end({1, 5}))
                return accept(false, {}, {{Kind::ReadOnlyByteSpan}});
        }
        {
            Shape s(source, slice);
            if (s.take({0x20, 1, 1, 0x11}) && s.runtime("Half") && s.end())
                return accept(false, {}, {{Kind::HalfBits}});
        }
        if (shape.take({0x20, 1, 1})) {
            for (const auto& item : io_record::binary_scalars) {
                if (item.tag == 3) continue; // char uses existing char codec path
                Shape s = shape;
                if (s.end({item.tag})) return accept(false, {}, {{item.kind}});
            }
        }
        return false;
    }

    // BinaryReader
    if (name == "Read7BitEncodedInt") return shape.end({0x20, 0, 8}) && accept(false, i, {});
    if (name == "Read7BitEncodedInt64") return shape.end({0x20, 0, 10}) && accept(false, wide, {});
    if (name == "ReadString") return shape.end({0x20, 0, 14}) && accept(false, str, {});
    if (name == "ReadBytes") return shape.end({0x20, 1, 0x1d, 5, 8}) && accept(false, bytes, {i});
    if (name == "ReadExactly") {
        return shape.take({0x20, 1, 1, 0x15, 0x11}) && shape.runtime("Span`1") &&
               shape.end({1, 5}) && accept(false, {}, {{Kind::ByteSpan}});
    }
    if (name == "Read") {
        if (shape.end({0x20, 3, 8, 0x1d, 5, 8, 8})) return accept(false, i, {bytes, i, i});
        Shape s(source, slice);
        if (s.take({0x20, 1, 8, 0x15, 0x11}) && s.runtime("Span`1") && s.end({1, 5}))
            return accept(false, i, {{Kind::ByteSpan}});
        return false;
    }
    if (name == "ReadHalf") {
        return shape.take({0x20, 0, 0x11}) && shape.runtime("Half") && shape.end() &&
               accept(false, {Kind::HalfBits}, {});
    }
    if (shape.take({0x20, 0})) {
        for (const auto& item : io_record::binary_scalars) {
            if (item.tag == 3) continue; // ReadChar stays unmigrated
            if (name == item.name && shape.end({item.tag})) return accept(false, {item.kind}, {});
        }
    }
    return false;
}

LinkedBinaryIO::LinkedBinaryIO(const Module& core, uint32_t entry_method_token, const Request& request) {
    binary_io_il::check_image(core);
    auto g = std::make_shared<Graph>();
    g->core = &core;
    g->user_strings = std::make_unique<metadata::UserStringHeap>(core.pe);
    g->request = request;
    g->entry_token = entry_method_token;
    g->init_metadata();
    g->load_closure(entry_method_token);
    binary_io_il::require(g->methods.count(entry_method_token) != 0, "missing entry CoreLib method");
    graph_ = std::move(g);
}

LinkedBinaryIO::~LinkedBinaryIO() = default;

const Image& LinkedBinaryIO::image() const { return graph_->core->image; }
const Method& LinkedBinaryIO::target() const { return *graph_->methods.at(graph_->entry_token).method; }
const Signature& LinkedBinaryIO::signature() const { return graph_->request.signature; }
Type LinkedBinaryIO::receiver() const { return graph_->request.receiver; }
bool LinkedBinaryIO::writer() const { return graph_->request.writer; }
bool LinkedBinaryIO::constructs() const { return graph_->request.ctor; }
size_t LinkedBinaryIO::bytes() const { return graph_->total_bytes; }

bool LinkedBinaryIO::matches(const Call& call, uint32_t token) const {
    return call.builtin == Builtin::LinkedBinaryIO && call.method == token &&
           call.owner == graph_->request.receiver &&
           indirect::equal(call.signature, graph_->request.signature);
}

}  // namespace novaclr::vm::typed
