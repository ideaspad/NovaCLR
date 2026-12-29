// Included by managed_calls.cpp so the image-owned graph outlives every site.
#include "metadata/user_string.h"
#include "vm/semantics/exceptions.h"
#include "vm/typed/io_text_stream.h"
#include "vm/typed/linked_byte_move.h"
#include "vm/typed/linked_resource.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/linked_stream_text.h"
#include "vm/typed/strings.h"

#include <cstring>
#include <deque>
#include <unordered_map>

namespace novaclr::vm::typed {
namespace stream_text_il {

inline void require(bool condition, const char* reason) {
    if (!condition) throw metadata::ParseError{5, 0, reason};
}

inline void check_image(const Module& core) {
    constexpr std::string_view hash = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
    constexpr auto hex = "0123456789abcdef";
    size_t i = 0;
    require(linked_core_module(core), "invalid text stream implementation");
    for (const auto b : core.image.sha256) {
        require(hash[i++] == hex[b >> 4] && hash[i++] == hex[b & 15], "unverified text stream CoreLib");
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
        const auto enc = core.classes.count(tok) ? core.classes.at(tok).enclosing : 0u;
        if (enc == enclosing) return tok;
    }
    return 0;
}

inline uint32_t find_field(const Module& core, uint32_t owner_td, std::string_view name) {
    if (!owner_td) return 0;
    const auto& t = core.tables;
    const uint32_t rid = owner_td & 0xffffffu;
    const uint32_t begin = t.get(2, rid, 4);
    const uint32_t end = rid < t.count(2) ? t.get(2, rid + 1, 4) : t.count(4) + 1;
    for (uint32_t row = begin; row < end; ++row) {
        if (t.string(t.get(4, row, 1)) == name) return 0x04000000u | row;
    }
    return 0;
}

inline uint32_t find_method_by_sig(const Module& core, uint32_t owner_td, std::string_view name,
                                   const std::vector<uint8_t>& sig) {
    if (!owner_td) return 0;
    const auto& t = core.tables;
    const uint32_t rid = owner_td & 0xffffffu;
    const uint32_t begin = t.get(2, rid, 5);
    const uint32_t end = rid < t.count(2) ? t.get(2, rid + 1, 5) : t.count(6) + 1;
    for (uint32_t row = begin; row < end; ++row) {
        const auto& m = core.image.methods.at(row - 1);
        if (m.name != name) continue;
        if (m.signature_size == sig.size() &&
            std::equal(sig.begin(), sig.end(), core.image.bytes.data() + m.signature_offset))
            return m.token;
    }
    return 0;
}

inline uint32_t find_override(const Module& core, uint32_t derived_td, uint32_t base_method) {
    if (!derived_td || !base_method) return 0;
    const auto& bm = core.image.methods.at((base_method & 0xffffffu) - 1);
    const std::vector<uint8_t> sig(core.image.bytes.data() + bm.signature_offset,
                                   core.image.bytes.data() + bm.signature_offset + bm.signature_size);
    return find_method_by_sig(core, derived_td, bm.name, sig);
}

inline std::string full_type_name(const Module& core, uint32_t td) {
    const uint32_t rid = td & 0xffffffu;
    if (!rid || rid > core.tables.count(2)) return {};
    const auto name = std::string(core.tables.string(core.tables.get(2, rid, 1)));
    const auto ns = std::string(core.tables.string(core.tables.get(2, rid, 2)));
    const auto enc = core.classes.count(td) ? core.classes.at(td).enclosing : 0u;
    if (enc) return full_type_name(core, enc) + "+" + name;
    return ns.empty() ? name : ns + "." + name;
}

inline std::string method_display(const Module& core, uint32_t tok) {
    const auto& m = core.image.methods.at((tok & 0xffffffu) - 1);
    const auto owner = core.owners.at(tok);
    return full_type_name(core, owner) + "::" + m.name;
}

struct CoreSigInfo {
    bool has_this = false;
    bool returns_void = true;
    uint8_t ret_tag = 1;
    uint32_t param_count = 0;
    uint32_t gen_param_count = 0;
    std::vector<uint8_t> param_tags;
};

inline uint32_t read_compressed_u32(const uint8_t* p, size_t n, size_t& pos) {
    if (pos >= n) return 0;
    const uint8_t b0 = p[pos++];
    if ((b0 & 0x80u) == 0) return b0;
    if ((b0 & 0xc0u) == 0x80u && pos < n) return ((uint32_t{b0 & 0x3fu}) << 8) | p[pos++];
    if ((b0 & 0xe0u) == 0xc0u && pos + 2 < n) {
        const uint32_t v = ((uint32_t{b0 & 0x1fu}) << 24) | (uint32_t{p[pos]} << 16) |
                           (uint32_t{p[pos + 1]} << 8) | p[pos + 2];
        pos += 3;
        return v;
    }
    return 0;
}

inline void skip_sig_type(const uint8_t* p, size_t n, size_t& pos) {
    if (pos >= n) return;
    const uint8_t et = p[pos++];
    switch (et) {
    case 0x0f: case 0x10: case 0x1d: case 0x45:
        skip_sig_type(p, n, pos);
        return;
    case 0x11: case 0x12:
        (void)read_compressed_u32(p, n, pos);
        return;
    case 0x13: case 0x1e:
        (void)read_compressed_u32(p, n, pos);
        return;
    case 0x15: {
        skip_sig_type(p, n, pos);
        const auto cnt = read_compressed_u32(p, n, pos);
        for (uint32_t i = 0; i < cnt; ++i) skip_sig_type(p, n, pos);
        return;
    }
    case 0x1f: case 0x20:
        (void)read_compressed_u32(p, n, pos);
        skip_sig_type(p, n, pos);
        return;
    case 0x14: {
        skip_sig_type(p, n, pos);
        (void)read_compressed_u32(p, n, pos);
        const auto ns = read_compressed_u32(p, n, pos);
        for (uint32_t i = 0; i < ns; ++i) (void)read_compressed_u32(p, n, pos);
        const auto nl = read_compressed_u32(p, n, pos);
        for (uint32_t i = 0; i < nl; ++i) (void)read_compressed_u32(p, n, pos);
        return;
    }
    default: return;
    }
}

inline CoreSigInfo parse_core_sig(const uint8_t* p, size_t n) {
    CoreSigInfo info;
    size_t pos = 0;
    if (!n) return info;
    const uint8_t cc = p[pos++];
    info.has_this = (cc & 0x20u) != 0;
    if (cc & 0x10u) info.gen_param_count = read_compressed_u32(p, n, pos);
    info.param_count = read_compressed_u32(p, n, pos);
    while (pos < n && (p[pos] == 0x1fu || p[pos] == 0x20u)) {
        ++pos;
        (void)read_compressed_u32(p, n, pos);
    }
    if (pos < n) {
        info.ret_tag = p[pos];
        info.returns_void = (info.ret_tag == 0x01u);
        skip_sig_type(p, n, pos);
    }
    info.param_tags.reserve(info.param_count);
    for (uint32_t i = 0; i < info.param_count && pos < n; ++i) {
        while (pos < n && (p[pos] == 0x1fu || p[pos] == 0x20u)) {
            ++pos;
            (void)read_compressed_u32(p, n, pos);
        }
        info.param_tags.push_back(pos < n ? p[pos] : 0);
        skip_sig_type(p, n, pos);
    }
    return info;
}

inline CoreSigInfo parse_method_sig(const Module& core, uint32_t tok) {
    const auto& m = core.image.methods.at((tok & 0xffffffu) - 1);
    return parse_core_sig(core.image.bytes.data() + m.signature_offset, m.signature_size);
}

enum class SpanElem : uint8_t { None = 0, Byte, Char };

inline bool decode_span_typespec(const Module& core, uint32_t ts_tok, uint32_t span_td,
                                 uint32_t rospan_td, bool& readonly, SpanElem& elem) {
    if ((ts_tok >> 24) != 0x1bu) return false;
    const auto blob = read_blob(core, core.tables.blob(core.tables.get(27, ts_tok & 0xffffffu, 0)));
    if (blob.size() < 4 || blob[0] != 0x15u) return false;
    size_t pos = 1;
    const uint8_t kind = blob[pos++];
    if (kind != 0x11u) return false;
    const uint32_t coded = read_compressed_u32(blob.data(), blob.size(), pos);
    if ((coded & 3u) != 0u) return false;
    const uint32_t td = 0x02000000u | (coded >> 2);
    if (td == span_td) readonly = false;
    else if (td == rospan_td) readonly = true;
    else return false;
    const uint32_t arity = read_compressed_u32(blob.data(), blob.size(), pos);
    if (arity != 1u || pos >= blob.size()) return false;
    const uint8_t et = blob[pos];
    if (et == 0x05u) { elem = SpanElem::Byte; return true; }
    if (et == 0x03u) { elem = SpanElem::Char; return true; }
    return false;
}

inline bool decode_arraypool_typespec(const Module& core, uint32_t ts_tok, uint32_t pool_td,
                                      SpanElem& elem) {
    if ((ts_tok >> 24) != 0x1bu) return false;
    const auto blob = read_blob(core, core.tables.blob(core.tables.get(27, ts_tok & 0xffffffu, 0)));
    if (blob.size() < 4 || blob[0] != 0x15u) return false;
    size_t pos = 1;
    const uint8_t kind = blob[pos++];
    if (kind != 0x12u) return false;
    const uint32_t coded = read_compressed_u32(blob.data(), blob.size(), pos);
    if ((coded & 3u) != 0u) return false;
    const uint32_t td = 0x02000000u | (coded >> 2);
    if (td != pool_td) return false;
    const uint32_t arity = read_compressed_u32(blob.data(), blob.size(), pos);
    if (arity != 1u || pos >= blob.size()) return false;
    if (blob[pos] == 0x03u) { elem = SpanElem::Char; return true; }
    if (blob[pos] == 0x05u) { elem = SpanElem::Byte; return true; }
    return false;
}

// Generic MethodSpec first argument tag (e.g. 0x08=Int32, 0x03=Char, 0x05=Byte)
inline uint8_t method_spec_first_arg(const Module& core, uint32_t ms_tok) {
    if ((ms_tok >> 24) != 0x2bu) return 0;
    const auto blob = read_blob(core, core.tables.blob(core.tables.get(43, ms_tok & 0xffffffu, 1)));
    if (blob.size() < 3 || blob[0] != 0x0au) return 0;
    size_t pos = 1;
    const uint32_t arity = read_compressed_u32(blob.data(), blob.size(), pos);
    if (arity < 1 || pos >= blob.size()) return 0;
    return blob[pos];
}

enum class IntrinsicKind : uint8_t {
    None = 0,
    // Span / ReadOnlySpan
    SpanCtorPtrLen,
    SpanCtorArr,
    SpanCtorArrOffLen,
    SpanGetLength,
    SpanGetItem,
    SpanSlice1,
    SpanSlice2,
    SpanCopyTo,
    SpanOpImplicitArr,
    SpanOpImplicitToRo,
    SpanToString,
    // MemoryExtensions / MemoryMarshal / Buffer / Array
    MemExtAsSpanString,
    MemExtAsSpanArr3,
    MemExtIndexOfAny2,
    MemoryMarshalGetRef,
    MemoryMarshalGetArrayDataRef,
    BufferMemoryCopy,
    BufferMemmove,
    BufferBlockCopy,
    SpanHelpersMemmove,
    ArrayEmpty,
    ArrayClear,
    ArrayCopy,
    // Encoding / Decoder / Encoder / UTF32Encoding
    EncodingGetUTF8,
    EncodingGetUnicode,
    EncodingGetBigEndianUnicode,
    EncodingGetUTF32,
    EncodingGetPreamble,
    EncodingGetDecoder,
    EncodingGetEncoder,
    EncodingGetMaxCharCount,
    EncodingGetMaxByteCount,
    Utf32EncodingCtor2,
    DecoderGetCharsArr,
    DecoderGetCharsSpan,
    EncoderGetBytesSpan,
    // String / StringBuilder / ArrayPool
    StringCtorRoSpan,
    StringConcatRoSpan2,
    StringToCharArray,
    StringGetLength,
    StringGetChars,
    StringBuilderCtorCap,
    StringBuilderAppendChars3,
    StringBuilderToString,
    ArrayPoolGetShared,
    ArrayPoolRent,
    ArrayPoolReturn,
    // Primitives ToString & CultureInfo
    PrimitiveToString,
    CultureInfoCurrentCulture,
    // Reflection / Runtime / Tasks / GC / SR
    ObjectGetType,
    ObjectToString,
    TypeGetTypeFromHandle,
    TypeOpEquality,
    TypeOpInequality,
    MemberInfoGetName,
    TaskGetCompletedTask,
    TaskGetIsCompleted,
    GcSuppressFinalize,
    MarshalByRefCtor,
    ObjectCtor,
    BinaryPrimitivesReadU16LE,
    SrGetResourceString,
    SrFormat,
    // Generic ThrowIf helpers that operate on !!0 (int)
    ThrowIfNegativeInt,
    ThrowIfNegativeOrZeroInt,
    ThrowHelperArgNull,
};

struct IntrinsicBinding {
    IntrinsicKind kind = IntrinsicKind::None;
    SpanElem elem = SpanElem::None;
    bool readonly_span = false;
    uint8_t prim_tag = 0; // for PrimitiveToString: 0x08=i32, 0x09=u32, 0x0a=i64, 0x0b=u64, 0x0c=f32, 0x0d=f64
    uint32_t token = 0;
    std::string display;
    CoreSigInfo sig;
};

struct Runner;

}  // namespace stream_text_il

struct LinkedStreamText::Graph {
    friend struct stream_text_il::Runner;
    const Module& core;
    metadata::UserStringHeap user_strings;
    uint32_t entry_token = 0;

    // Key TypeDefs
    uint32_t td_stream = 0, td_null_stream = 0, td_memory_stream = 0;
    uint32_t td_text_reader = 0, td_stream_reader = 0, td_null_stream_reader = 0;
    uint32_t td_text_writer = 0, td_stream_writer = 0, td_null_stream_writer = 0;
    uint32_t td_encoding_cache = 0, td_value_sb = 0, td_sb = 0;
    uint32_t td_encoding = 0, td_decoder = 0, td_encoder = 0, td_utf32_encoding = 0;
    uint32_t td_span = 0, td_rospan = 0, td_array_pool = 0;
    uint32_t td_byte = 0, td_char = 0, td_string = 0, td_object = 0;
    uint32_t td_type = 0, td_member_info = 0, td_task = 0, td_culture = 0;
    uint32_t td_gc = 0, td_mbro = 0, td_array = 0, td_buffer = 0, td_span_helpers = 0;
    uint32_t td_mem_ext = 0, td_mem_marshal = 0, td_bin_prim = 0, td_math = 0;
    uint32_t td_sr = 0, td_throw_helper = 0;
    uint32_t td_exception = 0, td_arg_ex = 0, td_arg_null = 0, td_arg_range = 0;
    uint32_t td_obj_disposed = 0, td_invalid_op = 0, td_not_supported = 0, td_io_ex = 0;

    // StreamReader FieldDefs
    uint32_t f_sr_null = 0, f_sr_stream = 0, f_sr_encoding = 0, f_sr_decoder = 0;
    uint32_t f_sr_byte_buf = 0, f_sr_char_buf = 0;
    uint32_t f_sr_char_pos = 0, f_sr_char_len = 0, f_sr_byte_len = 0, f_sr_byte_pos = 0;
    uint32_t f_sr_max_chars = 0, f_sr_disposed = 0, f_sr_detect = 0;
    uint32_t f_sr_check_preamble = 0, f_sr_is_blocked = 0, f_sr_closable = 0, f_sr_async_task = 0;

    // StreamWriter FieldDefs
    uint32_t f_sw_null = 0, f_sw_stream = 0, f_sw_encoding = 0, f_sw_encoder = 0;
    uint32_t f_sw_byte_buf = 0, f_sw_char_buf = 0;
    uint32_t f_sw_char_pos = 0, f_sw_char_len = 0;
    uint32_t f_sw_auto_flush = 0, f_sw_wrote_preamble = 0, f_sw_closable = 0;
    uint32_t f_sw_disposed = 0, f_sw_async_task = 0;

    // TextWriter FieldDefs
    uint32_t f_tw_null = 0, f_tw_s_core_nl = 0, f_tw_core_nl = 0, f_tw_core_nl_str = 0, f_tw_fmt_prov = 0;

    // EncodingCache & Stream static fields
    uint32_t f_ec_utf8_nobom = 0, f_stream_null = 0;

    // MemoryStream FieldDefs
    uint32_t f_ms_buffer = 0, f_ms_origin = 0, f_ms_position = 0, f_ms_length = 0, f_ms_capacity = 0;
    uint32_t f_ms_expandable = 0, f_ms_writable = 0, f_ms_exposable = 0, f_ms_is_open = 0;

    // ValueStringBuilder FieldDefs
    uint32_t f_vsb_pool_arr = 0, f_vsb_chars = 0, f_vsb_pos = 0;

    // Exception FieldDefs
    uint32_t f_ex_message = 0, f_ex_hresult = 0, f_arg_param = 0, f_od_objname = 0;

    // Decoded CoreLib IL bodies
    std::unordered_map<uint32_t, Function> bodies;
    std::unordered_map<uint32_t, stream_text_il::CoreSigInfo> body_sigs;
    std::unordered_map<uint32_t, std::string> body_names;
    std::unordered_map<uint32_t, stream_text_il::IntrinsicBinding> intrinsics;

    // Virtual dispatch maps: base MethodDef -> derived MethodDef
    std::unordered_map<uint32_t, uint32_t> ms_overrides;
    std::unordered_map<uint32_t, uint32_t> ns_overrides;
    std::unordered_map<uint32_t, uint32_t> sr_overrides;
    std::unordered_map<uint32_t, uint32_t> nsr_overrides;
    std::unordered_map<uint32_t, uint32_t> sw_overrides;
    std::unordered_map<uint32_t, uint32_t> nsw_overrides;

    // CoreLib SpanHelpers::Memmove via LinkedByteMove (for MemoryStream byte copies)
    std::unique_ptr<LinkedByteMove> byte_move;
    uint32_t byte_move_token = 0;

    explicit Graph(const Module& c) : core(c), user_strings(c.pe) {}

    void resolve_schema() {
        using namespace stream_text_il;
        td_stream = find_typedef(core, "System.IO", "Stream");
        td_null_stream = find_typedef(core, "", "NullStream", td_stream);
        td_memory_stream = find_typedef(core, "System.IO", "MemoryStream");
        td_text_reader = find_typedef(core, "System.IO", "TextReader");
        td_stream_reader = find_typedef(core, "System.IO", "StreamReader");
        td_null_stream_reader = find_typedef(core, "", "NullStreamReader", td_stream_reader);
        td_text_writer = find_typedef(core, "System.IO", "TextWriter");
        td_stream_writer = find_typedef(core, "System.IO", "StreamWriter");
        td_null_stream_writer = find_typedef(core, "", "NullStreamWriter", td_stream_writer);
        td_encoding_cache = find_typedef(core, "System.IO", "EncodingCache");
        td_value_sb = find_typedef(core, "System.Text", "ValueStringBuilder");
        td_sb = find_typedef(core, "System.Text", "StringBuilder");
        td_encoding = find_typedef(core, "System.Text", "Encoding");
        td_decoder = find_typedef(core, "System.Text", "Decoder");
        td_encoder = find_typedef(core, "System.Text", "Encoder");
        td_utf32_encoding = find_typedef(core, "System.Text", "UTF32Encoding");
        td_span = find_typedef(core, "System", "Span`1");
        td_rospan = find_typedef(core, "System", "ReadOnlySpan`1");
        td_array_pool = find_typedef(core, "System.Buffers", "ArrayPool`1");
        td_byte = find_typedef(core, "System", "Byte");
        td_char = find_typedef(core, "System", "Char");
        td_string = find_typedef(core, "System", "String");
        td_object = find_typedef(core, "System", "Object");
        td_type = find_typedef(core, "System", "Type");
        td_member_info = find_typedef(core, "System.Reflection", "MemberInfo");
        td_task = find_typedef(core, "System.Threading.Tasks", "Task");
        td_culture = find_typedef(core, "System.Globalization", "CultureInfo");
        td_gc = find_typedef(core, "System", "GC");
        td_mbro = find_typedef(core, "System", "MarshalByRefObject");
        td_array = find_typedef(core, "System", "Array");
        td_buffer = find_typedef(core, "System", "Buffer");
        td_span_helpers = find_typedef(core, "System", "SpanHelpers");
        td_mem_ext = find_typedef(core, "System", "MemoryExtensions");
        td_mem_marshal = find_typedef(core, "System.Runtime.InteropServices", "MemoryMarshal");
        td_bin_prim = find_typedef(core, "System.Buffers.Binary", "BinaryPrimitives");
        td_math = find_typedef(core, "System", "Math");
        td_sr = find_typedef(core, "System", "SR");
        td_throw_helper = find_typedef(core, "System", "ThrowHelper");
        td_exception = find_typedef(core, "System", "Exception");
        td_arg_ex = find_typedef(core, "System", "ArgumentException");
        td_arg_null = find_typedef(core, "System", "ArgumentNullException");
        td_arg_range = find_typedef(core, "System", "ArgumentOutOfRangeException");
        td_obj_disposed = find_typedef(core, "System", "ObjectDisposedException");
        td_invalid_op = find_typedef(core, "System", "InvalidOperationException");
        td_not_supported = find_typedef(core, "System", "NotSupportedException");
        td_io_ex = find_typedef(core, "System.IO", "IOException");

        require(td_stream && td_null_stream && td_memory_stream &&
                td_text_reader && td_stream_reader && td_null_stream_reader &&
                td_text_writer && td_stream_writer && td_null_stream_writer &&
                td_value_sb && td_span && td_rospan && td_encoding && td_decoder && td_encoder,
                "missing CoreLib text stream types");

        f_sr_null = find_field(core, td_stream_reader, "Null");
        f_sr_stream = find_field(core, td_stream_reader, "_stream");
        f_sr_encoding = find_field(core, td_stream_reader, "_encoding");
        f_sr_decoder = find_field(core, td_stream_reader, "_decoder");
        f_sr_byte_buf = find_field(core, td_stream_reader, "_byteBuffer");
        f_sr_char_buf = find_field(core, td_stream_reader, "_charBuffer");
        f_sr_char_pos = find_field(core, td_stream_reader, "_charPos");
        f_sr_char_len = find_field(core, td_stream_reader, "_charLen");
        f_sr_byte_len = find_field(core, td_stream_reader, "_byteLen");
        f_sr_byte_pos = find_field(core, td_stream_reader, "_bytePos");
        f_sr_max_chars = find_field(core, td_stream_reader, "_maxCharsPerBuffer");
        f_sr_disposed = find_field(core, td_stream_reader, "_disposed");
        f_sr_detect = find_field(core, td_stream_reader, "_detectEncoding");
        f_sr_check_preamble = find_field(core, td_stream_reader, "_checkPreamble");
        f_sr_is_blocked = find_field(core, td_stream_reader, "_isBlocked");
        f_sr_closable = find_field(core, td_stream_reader, "_closable");
        f_sr_async_task = find_field(core, td_stream_reader, "_asyncReadTask");

        f_sw_null = find_field(core, td_stream_writer, "Null");
        f_sw_stream = find_field(core, td_stream_writer, "_stream");
        f_sw_encoding = find_field(core, td_stream_writer, "_encoding");
        f_sw_encoder = find_field(core, td_stream_writer, "_encoder");
        f_sw_byte_buf = find_field(core, td_stream_writer, "_byteBuffer");
        f_sw_char_buf = find_field(core, td_stream_writer, "_charBuffer");
        f_sw_char_pos = find_field(core, td_stream_writer, "_charPos");
        f_sw_char_len = find_field(core, td_stream_writer, "_charLen");
        f_sw_auto_flush = find_field(core, td_stream_writer, "_autoFlush");
        f_sw_wrote_preamble = find_field(core, td_stream_writer, "_haveWrittenPreamble");
        f_sw_closable = find_field(core, td_stream_writer, "_closable");
        f_sw_disposed = find_field(core, td_stream_writer, "_disposed");
        f_sw_async_task = find_field(core, td_stream_writer, "_asyncWriteTask");

        f_tw_null = find_field(core, td_text_writer, "Null");
        f_tw_s_core_nl = find_field(core, td_text_writer, "s_coreNewLine");
        f_tw_core_nl = find_field(core, td_text_writer, "CoreNewLine");
        f_tw_core_nl_str = find_field(core, td_text_writer, "CoreNewLineStr");
        f_tw_fmt_prov = find_field(core, td_text_writer, "_internalFormatProvider");

        f_ec_utf8_nobom = find_field(core, td_encoding_cache, "UTF8NoBOM");
        f_stream_null = find_field(core, td_stream, "Null");

        f_ms_buffer = find_field(core, td_memory_stream, "_buffer");
        f_ms_origin = find_field(core, td_memory_stream, "_origin");
        f_ms_position = find_field(core, td_memory_stream, "_position");
        f_ms_length = find_field(core, td_memory_stream, "_length");
        f_ms_capacity = find_field(core, td_memory_stream, "_capacity");
        f_ms_expandable = find_field(core, td_memory_stream, "_expandable");
        f_ms_writable = find_field(core, td_memory_stream, "_writable");
        f_ms_exposable = find_field(core, td_memory_stream, "_exposable");
        f_ms_is_open = find_field(core, td_memory_stream, "_isOpen");

        f_vsb_pool_arr = find_field(core, td_value_sb, "_arrayToReturnToPool");
        f_vsb_chars = find_field(core, td_value_sb, "_chars");
        f_vsb_pos = find_field(core, td_value_sb, "_pos");

        f_ex_message = find_field(core, td_exception, "_message");
        f_ex_hresult = find_field(core, td_exception, "_HResult");
        f_arg_param = find_field(core, td_arg_ex, "_paramName");
        f_od_objname = find_field(core, td_obj_disposed, "_objectName");

        require(f_sr_stream && f_sr_encoding && f_sr_byte_buf && f_sr_char_buf &&
                f_sw_stream && f_sw_encoding && f_sw_char_buf && f_tw_core_nl && f_vsb_chars,
                "missing CoreLib text stream fields");

        if (const uint32_t mm = find_method_by_sig(core, td_span_helpers, "Memmove",
                                                   {0x00, 3, 0x01, 0x10, 0x05, 0x10, 0x05, 0x19})) {
            byte_move_token = mm;
            byte_move = std::make_unique<LinkedByteMove>(core, core.image.methods.at((mm & 0xffffffu) - 1));
        }
    }

    bool classify_call(uint32_t tok, stream_text_il::IntrinsicBinding& out) const {
        using namespace stream_text_il;
        out = {};
        out.token = tok;
        const uint8_t tag = static_cast<uint8_t>(tok >> 24);
        if (tag == 0x0au) {
            // CoreLib internal MemberRef on TypeSpec (Span<T>, ReadOnlySpan<T>, ArrayPool<T>)
            const uint32_t row = tok & 0xffffffu;
            const uint32_t parent = core.tables.get(10, row, 0);
            const auto name = core.tables.string(core.tables.get(10, row, 1));
            const auto sig_blob = read_blob(core, core.tables.blob(core.tables.get(10, row, 2)));
            out.sig = parse_core_sig(sig_blob.data(), sig_blob.size());
            if ((parent & 7u) == 4u) {
                const uint32_t ts = 0x1b000000u | (parent >> 3);
                bool ro = false;
                SpanElem el = SpanElem::None;
                if (decode_span_typespec(core, ts, td_span, td_rospan, ro, el)) {
                    out.readonly_span = ro;
                    out.elem = el;
                    out.display = std::string(ro ? "System.ReadOnlySpan`1::" : "System.Span`1::") + std::string(name);
                    if (name == ".ctor") {
                        if (out.sig.param_count == 1) out.kind = IntrinsicKind::SpanCtorArr;
                        else if (out.sig.param_count == 2) out.kind = IntrinsicKind::SpanCtorPtrLen;
                        else if (out.sig.param_count == 3) out.kind = IntrinsicKind::SpanCtorArrOffLen;
                    } else if (name == "get_Length") out.kind = IntrinsicKind::SpanGetLength;
                    else if (name == "get_Item") out.kind = IntrinsicKind::SpanGetItem;
                    else if (name == "Slice") out.kind = out.sig.param_count == 1 ? IntrinsicKind::SpanSlice1 : IntrinsicKind::SpanSlice2;
                    else if (name == "CopyTo") out.kind = IntrinsicKind::SpanCopyTo;
                    else if (name == "op_Implicit") {
                        out.kind = (!out.sig.param_tags.empty() && out.sig.param_tags[0] == 0x1du)
                            ? IntrinsicKind::SpanOpImplicitArr : IntrinsicKind::SpanOpImplicitToRo;
                    } else if (name == "ToString") out.kind = IntrinsicKind::SpanToString;
                    return out.kind != IntrinsicKind::None;
                }
                if (decode_arraypool_typespec(core, ts, td_array_pool, el)) {
                    out.elem = el;
                    out.display = "System.Buffers.ArrayPool`1::" + std::string(name);
                    if (name == "get_Shared") out.kind = IntrinsicKind::ArrayPoolGetShared;
                    else if (name == "Rent") out.kind = IntrinsicKind::ArrayPoolRent;
                    else if (name == "Return") out.kind = IntrinsicKind::ArrayPoolReturn;
                    return out.kind != IntrinsicKind::None;
                }
            }
            return false;
        }
        if (tag == 0x2bu) {
            const uint32_t row = tok & 0xffffffu;
            const uint32_t coded = core.tables.get(43, row, 0);
            if ((coded & 1u) != 0u) return false;
            const uint32_t mtok = 0x06000000u | (coded >> 1);
            const auto& m = core.image.methods.at((mtok & 0xffffffu) - 1);
            const uint32_t owner = core.owners.at(mtok);
            const uint8_t arg0 = method_spec_first_arg(core, tok);
            out.sig = parse_method_sig(core, mtok);
            out.display = method_display(core, mtok);
            if (owner == td_array && m.name == "Empty") {
                out.kind = IntrinsicKind::ArrayEmpty;
                out.elem = arg0 == 0x03u ? SpanElem::Char : SpanElem::Byte;
                return true;
            }
            if (owner == td_mem_ext && m.name == "AsSpan" && out.sig.param_count == 3) {
                out.kind = IntrinsicKind::MemExtAsSpanArr3;
                out.elem = arg0 == 0x03u ? SpanElem::Char : SpanElem::Byte;
                return true;
            }
            if (owner == td_mem_ext && m.name == "IndexOfAny" && out.sig.param_count == 3) {
                out.kind = IntrinsicKind::MemExtIndexOfAny2;
                out.elem = arg0 == 0x03u ? SpanElem::Char : SpanElem::Byte;
                return true;
            }
            if (owner == td_mem_marshal && m.name == "GetReference") {
                out.kind = IntrinsicKind::MemoryMarshalGetRef;
                out.elem = arg0 == 0x03u ? SpanElem::Char : SpanElem::Byte;
                return true;
            }
            if (owner == td_mem_marshal && m.name == "GetArrayDataReference") {
                out.kind = IntrinsicKind::MemoryMarshalGetArrayDataRef;
                out.elem = arg0 == 0x03u ? SpanElem::Char : SpanElem::Byte;
                return true;
            }
            if (owner == td_arg_range && m.name == "ThrowIfNegative") {
                out.kind = IntrinsicKind::ThrowIfNegativeInt;
                return true;
            }
            if (owner == td_arg_range && m.name == "ThrowIfNegativeOrZero") {
                out.kind = IntrinsicKind::ThrowIfNegativeOrZeroInt;
                return true;
            }
            return false;
        }
        if (tag != 0x06u) return false;
        const auto& m = core.image.methods.at((tok & 0xffffffu) - 1);
        const uint32_t owner = core.owners.at(tok);
        out.sig = parse_method_sig(core, tok);
        out.display = method_display(core, tok);
        if (owner == td_encoding) {
            if (m.name == "get_UTF8") { out.kind = IntrinsicKind::EncodingGetUTF8; return true; }
            if (m.name == "get_Unicode") { out.kind = IntrinsicKind::EncodingGetUnicode; return true; }
            if (m.name == "get_BigEndianUnicode") { out.kind = IntrinsicKind::EncodingGetBigEndianUnicode; return true; }
            if (m.name == "get_UTF32") { out.kind = IntrinsicKind::EncodingGetUTF32; return true; }
            if (m.name == "get_Preamble") { out.kind = IntrinsicKind::EncodingGetPreamble; return true; }
            if (m.name == "GetDecoder") { out.kind = IntrinsicKind::EncodingGetDecoder; return true; }
            if (m.name == "GetEncoder") { out.kind = IntrinsicKind::EncodingGetEncoder; return true; }
            if (m.name == "GetMaxCharCount") { out.kind = IntrinsicKind::EncodingGetMaxCharCount; return true; }
            if (m.name == "GetMaxByteCount") { out.kind = IntrinsicKind::EncodingGetMaxByteCount; return true; }
        }
        if (owner == td_utf32_encoding && m.name == ".ctor" && out.sig.param_count == 2) {
            out.kind = IntrinsicKind::Utf32EncodingCtor2;
            return true;
        }
        if (owner == td_decoder && m.name == "GetChars") {
            out.kind = out.sig.param_count == 6 ? IntrinsicKind::DecoderGetCharsArr : IntrinsicKind::DecoderGetCharsSpan;
            return true;
        }
        if (owner == td_encoder && m.name == "GetBytes" && out.sig.param_count == 3) {
            out.kind = IntrinsicKind::EncoderGetBytesSpan;
            return true;
        }
        if (owner == td_mem_ext && m.name == "AsSpan" && out.sig.param_count == 1) {
            out.kind = IntrinsicKind::MemExtAsSpanString;
            out.elem = SpanElem::Char;
            return true;
        }
        if (owner == td_buffer && m.name == "MemoryCopy") {
            out.kind = IntrinsicKind::BufferMemoryCopy;
            return true;
        }
        if (owner == td_buffer && m.name == "Memmove") {
            out.kind = IntrinsicKind::BufferMemmove;
            return true;
        }
        if (owner == td_buffer && (m.name == "BlockCopy" || m.name == "InternalBlockCopy")) {
            out.kind = IntrinsicKind::BufferBlockCopy;
            return true;
        }
        if (owner == td_span_helpers && m.name == "Memmove") {
            out.kind = IntrinsicKind::SpanHelpersMemmove;
            return true;
        }
        if (owner == td_array && m.name == "Clear") {
            out.kind = IntrinsicKind::ArrayClear;
            return true;
        }
        if (owner == td_array && m.name == "Copy") {
            out.kind = IntrinsicKind::ArrayCopy;
            return true;
        }
        if (owner == td_string) {
            if (m.name == ".ctor" && out.sig.param_count == 1) { out.kind = IntrinsicKind::StringCtorRoSpan; return true; }
            if (m.name == "Concat" && out.sig.param_count == 2) { out.kind = IntrinsicKind::StringConcatRoSpan2; return true; }
            if (m.name == "ToCharArray" && out.sig.param_count == 0) { out.kind = IntrinsicKind::StringToCharArray; return true; }
            if (m.name == "get_Length") { out.kind = IntrinsicKind::StringGetLength; return true; }
            if (m.name == "get_Chars") { out.kind = IntrinsicKind::StringGetChars; return true; }
        }
        if (owner == td_sb) {
            if (m.name == ".ctor") { out.kind = IntrinsicKind::StringBuilderCtorCap; return true; }
            if (m.name == "Append" && out.sig.param_count == 3) { out.kind = IntrinsicKind::StringBuilderAppendChars3; return true; }
            if (m.name == "ToString" && out.sig.param_count == 0) { out.kind = IntrinsicKind::StringBuilderToString; return true; }
        }
        if (m.name == "ToString" && out.sig.param_count == 1) {
            const auto tname = full_type_name(core, owner);
            if (tname == "System.Int32") { out.kind = IntrinsicKind::PrimitiveToString; out.prim_tag = 0x08u; return true; }
            if (tname == "System.UInt32") { out.kind = IntrinsicKind::PrimitiveToString; out.prim_tag = 0x09u; return true; }
            if (tname == "System.Int64") { out.kind = IntrinsicKind::PrimitiveToString; out.prim_tag = 0x0au; return true; }
            if (tname == "System.UInt64") { out.kind = IntrinsicKind::PrimitiveToString; out.prim_tag = 0x0bu; return true; }
            if (tname == "System.Single") { out.kind = IntrinsicKind::PrimitiveToString; out.prim_tag = 0x0cu; return true; }
            if (tname == "System.Double") { out.kind = IntrinsicKind::PrimitiveToString; out.prim_tag = 0x0du; return true; }
        }
        if (owner == td_culture && m.name == "get_CurrentCulture") { out.kind = IntrinsicKind::CultureInfoCurrentCulture; return true; }
        if (owner == td_object && m.name == "GetType") { out.kind = IntrinsicKind::ObjectGetType; return true; }
        if (owner == td_object && m.name == "ToString") { out.kind = IntrinsicKind::ObjectToString; return true; }
        if (owner == td_object && m.name == ".ctor") { out.kind = IntrinsicKind::ObjectCtor; return true; }
        if (owner == td_mbro && m.name == ".ctor") { out.kind = IntrinsicKind::MarshalByRefCtor; return true; }
        if (owner == td_type && m.name == "GetTypeFromHandle") { out.kind = IntrinsicKind::TypeGetTypeFromHandle; return true; }
        if (owner == td_type && m.name == "op_Equality") { out.kind = IntrinsicKind::TypeOpEquality; return true; }
        if (owner == td_type && m.name == "op_Inequality") { out.kind = IntrinsicKind::TypeOpInequality; return true; }
        if (owner == td_member_info && m.name == "get_Name") { out.kind = IntrinsicKind::MemberInfoGetName; return true; }
        if (owner == td_task && m.name == "get_CompletedTask") { out.kind = IntrinsicKind::TaskGetCompletedTask; return true; }
        if (owner == td_task && m.name == "get_IsCompleted") { out.kind = IntrinsicKind::TaskGetIsCompleted; return true; }
        if (owner == td_gc && m.name == "SuppressFinalize") { out.kind = IntrinsicKind::GcSuppressFinalize; return true; }
        if (owner == td_bin_prim && m.name == "ReadUInt16LittleEndian") { out.kind = IntrinsicKind::BinaryPrimitivesReadU16LE; return true; }
        if (owner == td_sr && m.name == "GetResourceString") { out.kind = IntrinsicKind::SrGetResourceString; return true; }
        if (owner == td_sr && m.name == "Format") { out.kind = IntrinsicKind::SrFormat; return true; }
        if (owner == td_throw_helper && m.name == "ThrowArgumentNullException") { out.kind = IntrinsicKind::ThrowHelperArgNull; return true; }
        return false;
    }

    size_t load_closure(uint32_t root_tok) {
        using namespace stream_text_il;
        entry_token = root_tok;
        std::deque<uint32_t> queue;
        const auto enqueue = [&](uint32_t tok) {
            if (!tok || (tok >> 24) != 0x06u) return;
            if (bodies.count(tok) || intrinsics.count(tok)) return;
            IntrinsicBinding ib;
            if (classify_call(tok, ib)) {
                intrinsics.emplace(tok, std::move(ib));
                return;
            }
            const auto& m = core.image.methods.at((tok & 0xffffffu) - 1);
            if (!m.il_size) return; // abstract base slot resolved via virtual overrides
            queue.push_back(tok);
        };

        const auto register_virtuals = [&](uint32_t tok) {
            if (!tok || (tok >> 24) != 0x06u) return;
            const uint32_t owner = core.owners.at(tok);
            if (owner == td_stream) {
                if (const auto mo = find_override(core, td_memory_stream, tok)) {
                    ms_overrides[tok] = mo;
                    enqueue(mo);
                }
                if (const auto no = find_override(core, td_null_stream, tok)) {
                    ns_overrides[tok] = no;
                    enqueue(no);
                }
            } else if (owner == td_text_reader) {
                if (const auto sro = find_override(core, td_stream_reader, tok)) {
                    sr_overrides[tok] = sro;
                    enqueue(sro);
                }
                if (const auto nsro = find_override(core, td_null_stream_reader, tok)) {
                    nsr_overrides[tok] = nsro;
                    enqueue(nsro);
                }
            } else if (owner == td_stream_reader) {
                if (const auto nsro = find_override(core, td_null_stream_reader, tok)) {
                    nsr_overrides[tok] = nsro;
                    enqueue(nsro);
                }
            } else if (owner == td_text_writer) {
                if (const auto swo = find_override(core, td_stream_writer, tok)) {
                    sw_overrides[tok] = swo;
                    enqueue(swo);
                }
                if (const auto nswo = find_override(core, td_null_stream_writer, tok)) {
                    nsw_overrides[tok] = nswo;
                    enqueue(nswo);
                }
            } else if (owner == td_stream_writer) {
                if (const auto nswo = find_override(core, td_null_stream_writer, tok)) {
                    nsw_overrides[tok] = nswo;
                    enqueue(nswo);
                }
            }
        };

        enqueue(root_tok);
        register_virtuals(root_tok);
        // Always ensure ValueStringBuilder::ToString is available if ReadLine is loaded via constrained Object::ToString
        if (const auto vsb_ts = find_method_by_sig(core, td_value_sb, "ToString", {0x20, 0, 0x0e})) {
            // Only needed when constrained ValueStringBuilder::ToString is reached; enqueued on demand below.
            (void)vsb_ts;
        }

        size_t total = 0;
        while (!queue.empty()) {
            const uint32_t tok = queue.front();
            queue.pop_front();
            if (bodies.count(tok)) continue;
            const auto& m = core.image.methods.at((tok & 0xffffffu) - 1);
            require(m.il_size > 0 && m.il_offset + m.il_size <= core.image.bytes.size(),
                    "missing CoreLib text stream method body");
            Function fn;
            fn.method = &m;
            try {
                typed::decode(core.image, core.tables, fn);
            } catch (...) {
                require(false, "failed to decode CoreLib text stream IL");
            }
            decode_core_handlers(core, fn);
            total += m.il_size;
            require(total <= 512u * 1024u, "CoreLib text stream closure budget exceeded");

            // Scan callees and constrained calls
            uint32_t pending_constraint = 0;
            for (auto& ins : fn.code) {
                if (ins.op == 0xfe16u) {
                    pending_constraint = ins.operand;
                    continue;
                }
                if (ins.op == 0x28u || ins.op == 0x6fu || ins.op == 0x73u) {
                    if (pending_constraint) {
                        ins.constraint = pending_constraint;
                        pending_constraint = 0;
                    }
                    const uint32_t ct = ins.operand;
                    if (ins.constraint == td_value_sb && ct >> 24 == 0x06u &&
                        core.owners.at(ct) == td_object &&
                        core.image.methods.at((ct & 0xffffffu) - 1).name == "ToString") {
                        if (const auto vsb_ts = find_method_by_sig(core, td_value_sb, "ToString", {0x20, 0, 0x0e}))
                            enqueue(vsb_ts);
                    }
                    if (!intrinsics.count(ct)) {
                        IntrinsicBinding ib;
                        if (classify_call(ct, ib)) {
                            intrinsics.emplace(ct, std::move(ib));
                            continue;
                        }
                    }
                    if ((ct >> 24) == 0x06u) {
                        enqueue(ct);
                        if (ins.op == 0x6fu) register_virtuals(ct);
                    }
                } else {
                    pending_constraint = 0;
                }
            }

            body_sigs[tok] = parse_method_sig(core, tok);
            body_names[tok] = method_display(core, tok);
            bodies.emplace(tok, std::move(fn));
        }
        return total;
    }
};

bool LinkedStreamText::parse_request(const Module& source, uint32_t member, Request& out) {
    if ((member >> 24) != 10u) return false;
    const uint32_t row = member & 0xffffffu;
    if (!row || row > source.tables.count(10)) return false;
    const uint32_t parent = source.tables.get(10, row, 0);
    if ((parent & 7u) != 1u) return false;
    const uint32_t tr_row = parent >> 3;
    const bool is_sr = runtime_type(source, tr_row, "StreamReader", "System.IO");
    const bool is_sw = !is_sr && runtime_type(source, tr_row, "StreamWriter", "System.IO");
    const bool is_tr = !is_sr && !is_sw && runtime_type(source, tr_row, "TextReader", "System.IO");
    const bool is_tw = !is_sr && !is_sw && !is_tr && runtime_type(source, tr_row, "TextWriter", "System.IO");
    if (!is_sr && !is_sw && !is_tr && !is_tw) return false;

    const auto name = source.tables.string(source.tables.get(10, row, 1));
    Shape s(source, source.tables.blob(source.tables.get(10, row, 2)));
    constexpr Type i32{Kind::I32}, i64{Kind::I64}, f32{Kind::F32}, f64{Kind::F64};
    constexpr Type str{Kind::String}, enc{Kind::Encoding}, chr_arr{Kind::CharArray};
    constexpr Type chr_span{Kind::CharSpan}, ro_chr_span{Kind::ReadOnlyCharSpan};
    constexpr Type fmt_prov{Kind::InvariantCulture};

    const bool writing = is_sw || is_tw;
    const Type recv = is_sr ? io_record::stream_reader :
                      is_sw ? io_record::stream_writer :
                      is_tr ? io_record::reader : io_record::writer;

    const auto finish = [&](bool ctor, Type ret, std::vector<Type> params) {
        out = {};
        out.token = member;
        out.writer = writing;
        out.base_contract = is_tr || is_tw;
        out.construct = ctor;
        out.name = name;
        out.receiver = recv;
        out.signature = {ret, std::move(params), true};
        return true;
    };

    if (name == ".ctor") {
        if (is_tr || is_tw) return false;
        const uint8_t max_n = is_sw ? 4 : 5;
        uint8_t n = 1;
        while (n <= max_n && !s.take({0x20, n, 1, 0x12})) ++n;
        if (n > max_n || !s.runtime("Stream", "System.IO")) return false;
        if (n == 1) return s.end() && finish(true, {}, {io_record::stream_type});
        if (is_sr && n == 2 && s.end({2})) return finish(true, {}, {io_record::stream_type, i32});
        if (!s.take({0x12}) || !s.runtime("Encoding", "System.Text")) return false;
        std::vector<Type> ps{io_record::stream_type, enc};
        if (is_sr && n > 2) {
            if (!s.take({2})) return false;
            ps.push_back(i32);
        }
        if (n >= max_n - 1) {
            if (!s.take({8})) return false;
            ps.push_back(i32);
        }
        if (n == max_n) {
            if (!s.take({2})) return false;
            ps.push_back(i32);
        }
        return s.end() && finish(true, {}, std::move(ps));
    }

    if (is_sr || is_tr) {
        if (is_sr && name == "get_BaseStream")
            return s.take({0x20, 0, 0x12}) && s.runtime("Stream", "System.IO") && s.end() &&
                   finish(false, io_record::stream_type, {});
        if (is_sr && name == "get_CurrentEncoding")
            return s.take({0x20, 0, 0x12}) && s.runtime("Encoding", "System.Text") && s.end() &&
                   finish(false, enc, {});
        if (is_sr && name == "get_EndOfStream")
            return s.end({0x20, 0, 2}) && finish(false, i32, {});
        if (is_sr && name == "DiscardBufferedData")
            return s.end({0x20, 0, 1}) && finish(false, {}, {});
        if (name == "Close" || (is_tr && name == "Dispose"))
            return s.end({0x20, 0, 1}) && finish(false, {}, {});
        if (name == "Peek") return s.end({0x20, 0, 8}) && finish(false, i32, {});
        if (name == "ReadLine" || name == "ReadToEnd")
            return s.end({0x20, 0, 14}) && finish(false, str, {});
        if (name == "Read") {
            if (s.end({0x20, 0, 8})) return finish(false, i32, {});
            if (s.end({0x20, 3, 8, 0x1d, 3, 8, 8})) return finish(false, i32, {chr_arr, i32, i32});
            if (s.take({0x20, 1, 8, 0x15, 0x11}) && s.runtime("Span`1") && s.end({1, 3}))
                return finish(false, i32, {chr_span});
        }
        if (name == "ReadBlock") {
            if (s.end({0x20, 3, 8, 0x1d, 3, 8, 8})) return finish(false, i32, {chr_arr, i32, i32});
            if (s.take({0x20, 1, 8, 0x15, 0x11}) && s.runtime("Span`1") && s.end({1, 3}))
                return finish(false, i32, {chr_span});
        }
        return false;
    }

    // StreamWriter / TextWriter
    if (is_sw && name == "get_BaseStream")
        return s.take({0x20, 0, 0x12}) && s.runtime("Stream", "System.IO") && s.end() &&
               finish(false, io_record::stream_type, {});
    if (is_sw && name == "get_AutoFlush")
        return s.end({0x20, 0, 2}) && finish(false, i32, {});
    if (is_sw && name == "set_AutoFlush")
        return s.end({0x20, 1, 1, 2}) && finish(false, {}, {i32});
    if (name == "get_Encoding")
        return s.take({0x20, 0, 0x12}) && s.runtime("Encoding", "System.Text") && s.end() &&
               finish(false, enc, {});
    if (is_tw && name == "get_FormatProvider")
        return s.take({0x20, 0, 0x12}) && s.runtime("IFormatProvider") && s.end() &&
               finish(false, fmt_prov, {});
    if (name == "Flush" || name == "Close" || (is_tw && name == "Dispose"))
        return s.end({0x20, 0, 1}) && finish(false, {}, {});
    if (is_tw && name == "get_NewLine")
        return s.end({0x20, 0, 14}) && finish(false, str, {});
    if (is_tw && name == "set_NewLine")
        return s.end({0x20, 1, 1, 14}) && finish(false, {}, {str});
    const bool wl = (name == "WriteLine");
    if (!wl && name != "Write") return false;
    if (wl && is_tw && s.end({0x20, 0, 1})) return finish(false, {}, {});
    if ((!wl || is_tw) && s.end({0x20, 3, 1, 0x1d, 3, 8, 8}))
        return finish(false, {}, {chr_arr, i32, i32});
    if (!s.take({0x20, 1, 1})) return false;
    if (s.take({0x15, 0x11}) && s.runtime("ReadOnlySpan`1") && s.end({1, 3}))
        return finish(false, {}, {ro_chr_span});
    if (s.end({14})) return finish(false, {}, {str});
    if (is_sw && wl) return false;
    if (s.end({3})) return finish(false, {}, {i32});
    if (s.end({0x1d, 3})) return finish(false, {}, {chr_arr});
    if (!is_tw) return false;
    if (s.end({2}) || s.end({8}) || s.end({9})) return finish(false, {}, {i32});
    if (s.end({10}) || s.end({11})) return finish(false, {}, {i64});
    if (s.end({12})) return finish(false, {}, {f32});
    if (s.end({13})) return finish(false, {}, {f64});
    return false;
}

LinkedStreamText::LinkedStreamText(const Module& core, uint32_t target_token, const Request& request)
    : core_(core), request_(request), graph_(std::make_unique<Graph>(core)) {
    stream_text_il::check_image(core);
    graph_->resolve_schema();
    total_bytes_ = graph_->load_closure(target_token);
}

LinkedStreamText::~LinkedStreamText() = default;

const metadata::Method& LinkedStreamText::target() const noexcept {
    return core_.image.methods.at((graph_->entry_token & 0xffffffu) - 1);
}

}  // namespace novaclr::vm::typed
