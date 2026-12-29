#include "vm/typed/linked_json_writer.h"

#include "bcl/net10/encoding/utf8.h"
#include "metadata/assembly_refs.h"
#include "metadata/user_string.h"
#include "vm/loading/resource_reader.h"
#include "vm/typed/buffer_owner.h"
#include "vm/typed/binary.h"
#include "vm/typed/char_span.h"
#include "vm/typed/io_record.h"
#include "vm/typed/json_bind.h"
#include "vm/typed/storage.h"
#include "vm/typed/strings.h"
#include "vm/typed/web_encoder.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {
namespace json_writer_il {

constexpr uint32_t rid_mask = 0xffffffu;
constexpr size_t max_il_bytes = 8192;
constexpr uint16_t max_stack_limit = 64;
constexpr uint32_t max_locals_limit = 32;
constexpr uint32_t max_localloc_bytes = 4096;
constexpr uint32_t max_array_elements = 1u << 20;
constexpr uint32_t max_writers_limit = 4096;

constexpr std::string_view core_id =
    "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e, Flags=0";
constexpr std::string_view runtime_id =
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view memory_id =
    "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
constexpr std::string_view web_id =
    "System.Text.Encodings.Web, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
constexpr std::string_view json_id =
    "System.Text.Json, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";

static void require(bool ok, const char* reason) {
    if (!ok) throw metadata::ParseError{5, 0, reason};
}

// Compressed unsigned integer decoder for CLI signature blobs.
struct BlobCursor {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t pos = 0;

    bool at_end() const noexcept { return pos == size; }
    bool has(size_t n) const noexcept { return n <= size - pos; }
    uint8_t byte() {
        require(pos < size, "truncated JSON writer signature");
        return data[pos++];
    }
    uint32_t uint() {
        const uint8_t b0 = byte();
        if ((b0 & 0x80u) == 0) return b0;
        if ((b0 & 0xc0u) == 0x80u) return ((uint32_t(b0 & 0x3fu) << 8) | byte());
        require((b0 & 0xe0u) == 0xc0u, "invalid compressed uint");
        const uint8_t b1 = byte(), b2 = byte(), b3 = byte();
        return (uint32_t(b0 & 0x1fu) << 24) | (uint32_t(b1) << 16) | (uint32_t(b2) << 8) | b3;
    }
    uint32_t type_token() {
        const auto coded = uint();
        const auto tag = coded & 3u;
        const auto rid = coded >> 2;
        require(rid != 0 && tag <= 2u, "invalid coded type token");
        return ((tag == 0 ? 2u : tag == 1 ? 1u : 27u) << 24) | rid;
    }
};

struct TypeName {
    std::string ns;
    std::string name;
};

static TypeName type_name_of(const Module& mod, uint32_t token) {
    const auto table = token >> 24;
    const auto row = token & rid_mask;
    if (table == 2 && row && row <= mod.tables.count(2)) {
        return {std::string(mod.tables.string(mod.tables.get(2, row, 2))),
                std::string(mod.tables.string(mod.tables.get(2, row, 1)))};
    }
    if (table == 1 && row && row <= mod.tables.count(1)) {
        return {std::string(mod.tables.string(mod.tables.get(1, row, 2))),
                std::string(mod.tables.string(mod.tables.get(1, row, 1)))};
    }
    return {};
}

static uint32_t find_type_def(const Module& mod, std::string_view ns, std::string_view name,
                              uint32_t enclosing = 0) {
    uint32_t found = 0;
    for (const auto& [tok, cls] : mod.classes) {
        if (cls.enclosing != enclosing) continue;
        const auto row = tok & rid_mask;
        if (mod.tables.string(mod.tables.get(2, row, 1)) == name &&
            mod.tables.string(mod.tables.get(2, row, 2)) == ns) {
            require(!found, "duplicate TypeDef in JSON writer dependency");
            found = tok;
        }
    }
    return found;
}

static std::string describe_sig_type(const Module& mod, BlobCursor& c) {
    while (!c.at_end()) {
        const uint8_t peek = c.data[c.pos];
        if (peek == 0x1fu || peek == 0x20u) { // cmod_reqd / cmod_opt
            c.byte();
            c.uint();
            continue;
        }
        break;
    }
    const uint8_t tag = c.byte();
    switch (tag) {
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
    case 0x0f: return describe_sig_type(mod, c) + "*";
    case 0x10: return describe_sig_type(mod, c) + "&";
    case 0x11:
    case 0x12: {
        const auto tok = c.type_token();
        const auto tn = type_name_of(mod, tok);
        return tn.ns.empty() ? tn.name : (tn.ns + "." + tn.name);
    }
    case 0x13: return "!" + std::to_string(c.uint());
    case 0x14: {
        auto elem = describe_sig_type(mod, c);
        const auto rank = c.uint();
        const auto nsizes = c.uint();
        for (uint32_t i = 0; i < nsizes; ++i) c.uint();
        const auto nlobounds = c.uint();
        for (uint32_t i = 0; i < nlobounds; ++i) c.uint();
        return elem + "[" + std::to_string(rank) + "]";
    }
    case 0x15: {
        auto base = describe_sig_type(mod, c);
        const auto count = c.uint();
        std::string out = base + "<";
        for (uint32_t i = 0; i < count; ++i) {
            if (i) out += ",";
            out += describe_sig_type(mod, c);
        }
        return out + ">";
    }
    case 0x18: return "i";
    case 0x19: return "u";
    case 0x1c: return "object";
    case 0x1d: return describe_sig_type(mod, c) + "[]";
    case 0x1e: return "!!" + std::to_string(c.uint());
    case 0x45: return describe_sig_type(mod, c); // pinned
    default:
        throw metadata::ParseError{5, 0, "unsupported signature element in JSON writer"};
    }
}

struct ParsedSig {
    bool has_this = false;
    uint32_t gen_arity = 0;
    std::string ret;
    std::vector<std::string> params;
};

static ParsedSig parse_method_sig(const Module& mod, metadata::FileRange range) {
    BlobCursor c{mod.image.bytes.data() + range.offset, range.size, 0};
    const uint8_t cc = c.byte();
    ParsedSig sig;
    sig.has_this = (cc & 0x20u) != 0;
    if (cc & 0x10u) sig.gen_arity = c.uint();
    const uint32_t count = c.uint();
    sig.ret = describe_sig_type(mod, c);
    sig.params.reserve(count);
    for (uint32_t i = 0; i < count; ++i) sig.params.push_back(describe_sig_type(mod, c));
    require(c.at_end(), "trailing bytes in method signature");
    return sig;
}

static std::string describe_type_spec(const Module& mod, uint32_t token) {
    const auto row = token & rid_mask;
    require((token >> 24) == 27 && row && row <= mod.tables.count(27), "invalid TypeSpec");
    const auto range = mod.tables.blob(mod.tables.get(27, row, 0));
    BlobCursor c{mod.image.bytes.data() + range.offset, range.size, 0};
    auto res = describe_sig_type(mod, c);
    require(c.at_end(), "trailing bytes in TypeSpec");
    return res;
}

static std::vector<std::string> parse_method_spec_args(const Module& mod, uint32_t token, uint32_t& base_method) {
    const auto row = token & rid_mask;
    require((token >> 24) == 43 && row && row <= mod.tables.count(43), "invalid MethodSpec");
    const auto coded = mod.tables.get(43, row, 0);
    const auto rid = coded >> 1;
    require(rid != 0, "invalid MethodSpec base");
    base_method = (((coded & 1u) == 0 ? 6u : 10u) << 24) | rid;
    const auto range = mod.tables.blob(mod.tables.get(43, row, 1));
    BlobCursor c{mod.image.bytes.data() + range.offset, range.size, 0};
    require(c.byte() == 0x0au, "invalid MethodSpec calling convention");
    const auto n = c.uint();
    std::vector<std::string> args;
    args.reserve(n);
    for (uint32_t i = 0; i < n; ++i) args.push_back(describe_sig_type(mod, c));
    require(c.at_end(), "trailing bytes in MethodSpec");
    return args;
}

static std::string canonical_sig_key(const ParsedSig& sig) {
    std::string out = sig.has_this ? "I:" : "S:";
    if (sig.gen_arity) out += "G" + std::to_string(sig.gen_arity) + ":";
    out += sig.ret + "(";
    for (size_t i = 0; i < sig.params.size(); ++i) {
        if (i) out += ",";
        out += sig.params[i];
    }
    return out + ")";
}

static void verify_identities(const LinkedJsonWriter::Context& ctx) {
    require(metadata::token_identity(ctx.json.pe, ctx.json.tables) == json_id,
            "invalid System.Text.Json identity");
    require(metadata::token_identity(ctx.core.pe, ctx.core.tables) == core_id,
            "invalid System.Private.CoreLib identity");
    require(metadata::token_identity(ctx.memory.pe, ctx.memory.tables) == memory_id,
            "invalid System.Memory identity");
    require(metadata::token_identity(ctx.runtime.pe, ctx.runtime.tables) == runtime_id,
            "invalid System.Runtime identity");
    require(metadata::token_identity(ctx.web.pe, ctx.web.tables) == web_id,
            "invalid System.Text.Encodings.Web identity");

    // Verify System.Runtime type forwarders to System.Private.CoreLib.
    const auto& rt = ctx.runtime.tables;
    std::set<std::string> forwarded;
    for (uint32_t row = 1; row <= rt.count(39); ++row) {
        const auto flags = rt.get(39, row, 0);
        if ((flags & 0x00200000u) == 0) continue; // IsTypeForwarder
        const auto impl = rt.get(39, row, 4);
        if ((impl & 3u) != 1u) continue; // AssemblyRef
        const auto aref = impl >> 2;
        if (!aref || aref > rt.count(35)) continue;
        if (metadata::read_assembly_ref(ctx.runtime.pe, rt, aref) != core_id) continue;
        const auto name = rt.string(rt.get(39, row, 2));
        const auto ns = rt.string(rt.get(39, row, 3));
        forwarded.emplace(std::string(ns) + "." + std::string(name));
    }
    static constexpr std::string_view required_forwarders[] = {
        "System.Object", "System.String", "System.IO.Stream", "System.Span`1",
        "System.ReadOnlySpan`1", "System.Memory`1", "System.Array", "System.Math",
        "System.Environment", "System.ArgumentNullException", "System.ArgumentException",
        "System.ArgumentOutOfRangeException", "System.InvalidOperationException",
        "System.ObjectDisposedException", "System.OutOfMemoryException",
    };
    for (const auto req : required_forwarders) {
        require(forwarded.count(std::string(req)) != 0, "missing System.Runtime CoreLib forwarder");
    }
}

static std::u16string read_memory_resource(const Module& memory, const std::u16string& key) {
    namespace enc = bcl::net10::encoding;
    size_t remaining = 8u << 20;
    std::map<std::string, metadata::FileRange> files;
    io_record::resources::manifest_files(memory.pe, memory.tables, files, remaining, 0);
    const auto file = files.find("FxResources.System.Memory.SR.resources");
    if (file == files.end() || file->second.size > (8u << 20))
        throw StorageError{5, "missing System.Memory neutral resource set"};
    const auto* begin = memory.image.bytes.data() + file->second.offset;
    const std::vector<uint8_t> payload(begin, begin + file->second.size);
    const auto value = loading::detail::ResourceReader(payload).lookup(key);
    if (!value || !std::holds_alternative<std::string>(*value))
        throw StorageError{5, "missing System.Memory neutral resource entry"};
    const auto& text = std::get<std::string>(*value);
    std::u16string result(text.size(), 0);
    const auto decoded = enc::Decoder(enc::Fallback::Strict).convert(
        reinterpret_cast<const uint8_t*>(text.data()), text.size(), result.data(), result.size(), true);
    if (!decoded.completed || decoded.status != enc::Status::Ok)
        throw StorageError{3, "invalid System.Memory resource text"};
    result.resize(decoded.written);
    return result;
}

static const Method& find_method(const Module& mod, std::string_view ns, std::string_view type_name,
                                 std::string_view method_name, std::string_view sig_key) {
    const auto tdef = find_type_def(mod, ns, type_name);
    require(tdef != 0, "missing framework TypeDef");
    const Method* found = nullptr;
    for (const auto& m : mod.image.methods) {
        const auto owner = mod.owners.find(m.token);
        if (owner == mod.owners.end() || owner->second != tdef) continue;
        if (m.name != method_name) continue;
        const auto ps = parse_method_sig(mod, {m.signature_offset, m.signature_size});
        if (canonical_sig_key(ps) == sig_key) {
            require(!found, "ambiguous framework MethodDef");
            found = &m;
        }
    }
    require(found != nullptr, "missing framework MethodDef");
    return *found;
}

static const Method* find_method_loose(const Module& mod, std::string_view ns, std::string_view type_name,
                                       std::string_view method_name, size_t param_count, bool has_this,
                                       std::string_view ret_prefix = {}) {
    const auto tdef = find_type_def(mod, ns, type_name);
    if (!tdef) return nullptr;
    for (const auto& m : mod.image.methods) {
        const auto owner = mod.owners.find(m.token);
        if (owner == mod.owners.end() || owner->second != tdef) continue;
        if (m.name != method_name) continue;
        const auto ps = parse_method_sig(mod, {m.signature_offset, m.signature_size});
        if (ps.has_this != has_this || ps.params.size() != param_count) continue;
        if (!ret_prefix.empty() && ps.ret.find(ret_prefix) == std::string::npos) continue;
        return &m;
    }
    return nullptr;
}

enum class FieldId : uint8_t {
    None,
    W_Output, W_Stream, W_ArrayBuffer, W_BytesPending, W_BytesCommitted,
    W_Options, W_CurrentDepth, W_Memory, W_TokenType,
    W_IndentByte, W_IndentLength, W_NewLineLength,
    W_Enclosing, W_CommentAfter, W_BitStack, W_PartialData, W_PartialLen,
    O_OptionsMask, O_MaxDepth, O_AlternateNewLine, O_Encoder,
    B_Array, B_Bits, B_Depth,
    SR_UsingResourceKeys,
    RvaData,
    ABW_Buffer, ABW_Index,
};

enum class ServiceId : uint16_t {
    None,
    ObjectCtor,
    ArgNullThrowIfNull,
    ArgNullCtor1,
    ArgCtor1,
    ArgCtor2,
    ArgOutOfRangeCtor2,
    InvalidOpCtor1,
    ObjDisposedCtor1,
    OutOfMemCtor1,
    ExceptionSetSource,
    EnvironmentGetNewLine,
    MathMaxI32,
    StringGetLength,
    StringOpEq,
    StringOpNeq,
    StringAsSpan,
    StringConcat3,
    StringFormat1,
    StringFormat2,
    StringFormatArr,
    StringJoinSpan,
    StringJoinArr,
    ArrayEmptyObj,
    ArrayEmptyByte,
    ArrayResizeInt,
    ArrayResizeByte,
    ArrayPoolCharShared,
    ArrayPoolCharRent,
    ArrayPoolCharReturn,
    StreamCanWrite,
    StreamWriteSpan,
    StreamFlush,
    MemByteGetLength,
    MemByteGetSpan,
    MemByteAsMemory2,
    MemByteAsMemory3,
    MemByteImplicitRO,
    SpanByteGetItem,
    SpanByteSlice1,
    SpanByteSlice2,
    SpanByteFill,
    SpanByteClear,
    SpanByteImplicitRO,
    SpanByteAsSpan2,
    SpanByteAsSpan3,
    ROSpanByteCtorPtr,
    ROSpanByteGetItem,
    ROSpanByteGetLength,
    ROSpanByteCopyTo,
    SpanCharCtorPtr,
    SpanCharGetItem,
    SpanCharSlice1,
    SpanCharSlice2,
    SpanCharImplicitFromArr,
    SpanCharImplicitToRO,
    ROSpanCharGetItem,
    ROSpanCharGetLength,
    ROSpanCharIsEmpty,
    ROSpanCharGetPinnable,
    ROSpanCharSlice1,
    ROSpanCharSlice2,
    ROSpanCharCopyTo,
    Utf8FormatterTryFormatI64,
    Utf8FormatterTryFormatU64,
    Int32TryFormatCharSpan,
    Utf8FromUtf16,
    JsEncoderDefault,
    TextEncoderFindFirst,
    TextEncoderEncode,
    InterpCtor,
    InterpAppendLit,
    InterpAppendFmtI32,
    InterpToString,
    JsonSRGetResource,
    MemorySRGetResource,
    InlineArrayElementRef,
    InlineArrayAsROSpan,
};

enum class BoxKind : uint8_t {
    None, Char, I32, U32, I64, U64, JsonTokenType, Str,
};

enum class InitKind : uint8_t {
    None, MemoryByte, BitStack, Inline3Byte, StandardFormat, InlineObjArray,
};

enum class NewArrKind : uint8_t {
    None, Int32, Byte,
};

enum class Tag : uint8_t {
    Empty,
    I32,
    I64,
    Str,
    Writer,
    OptionsVal,
    BufferOwner,
    Stream,
    WebEncoder,
    ByteArray,
    CharArray,
    IntArray,
    ObjArray,
    ByteSpan,
    CharSpan,
    ByteMemory,
    StdFormat,
    InterpHandler,
    BoxObj,
    ExceptionObj,
    Ref,
};

enum class SpanBacking : uint8_t {
    Empty,
    BytesPool,
    RvaData,
    CharsPool,
    StringPool,
    FrameLocalloc,
};

enum class RefKind : uint8_t {
    None,
    RootOptions,
    Arg,
    Local,
    WriterField,
    BufferOwnerField,
    SpanByteElem,
    SpanCharElem,
    LocallocPtr,
    RvaPtr,
    CharSpanPin,
    InlineObjSlot,
};

struct Cell {
    Tag tag = Tag::Empty;
    uint64_t u64 = 0;
    uint32_t aux1 = 0; // offset / frame_id / param_id / writer_id / rva_index / elem_index
    uint32_t aux2 = 0; // length / slot_idx / msg_id / alloc_id / field_id
    uint32_t aux3 = 0; // source_id / span_id
    SpanBacking backing = SpanBacking::Empty;
    RefKind ref_kind = RefKind::None;
    BoxKind box_kind = BoxKind::None;
    LinkedJsonWriter::OptionsData opts{};
    const char* exc_type = nullptr;

    static Cell i32(uint32_t v) { Cell c; c.tag = Tag::I32; c.u64 = v; return c; }
    static Cell i64(uint64_t v) { Cell c; c.tag = Tag::I64; c.u64 = v; return c; }
    static Cell str(uint32_t id) { Cell c; c.tag = Tag::Str; c.u64 = id; return c; }
    static Cell null_ref() { Cell c; c.tag = Tag::Empty; c.u64 = 0; return c; }
    static Cell options(const LinkedJsonWriter::OptionsData& d) {
        Cell c; c.tag = Tag::OptionsVal; c.opts = d; return c;
    }
};

struct StepInfo {
    uint32_t target_body = UINT32_MAX; // index in Graph::bodies (if internal IL call)
    ServiceId service = ServiceId::None;
    const Image* service_image = nullptr;
    const Method* service_method = nullptr;
    uint32_t call_pop = 0;
    uint32_t call_push = 0;
    FieldId field = FieldId::None;
    uint32_t rva_index = UINT32_MAX;
    std::u16string literal;
    BoxKind box_kind = BoxKind::None;
    InitKind init_kind = InitKind::None;
    NewArrKind newarr_kind = NewArrKind::None;
    bool triggers_options_cctor = false;
};

struct DecodedBody {
    bool is_memory = false;
    const Image* image = nullptr;
    const Method* method = nullptr;
    bool has_this = false;
    bool returns_value = false;
    uint32_t param_count = 0; // including this
    uint32_t local_count = 0;
    std::vector<Tag> local_tags;
    std::vector<Instruction> code;
    std::vector<StepInfo> steps;
};

struct GraphData {
    const Module* json_mod = nullptr;
    const Module* memory_mod = nullptr;
    const Image* json_img = nullptr;
    const Image* memory_img = nullptr;
    uint32_t entry_body = 0;
    uint32_t options_cctor_body = UINT32_MAX;
    Call call{};
    bool is_options = false;
    bool is_ctor = false;
    const LinkedJsonWriter* disposer = nullptr;
    size_t total_il_bytes = 0;
    std::vector<DecodedBody> bodies;
    std::vector<std::vector<uint8_t>> rva_blobs;
    std::map<int32_t, std::u16string> token_type_names;
};

static Tag local_tag_from_desc(const std::string& d) {
    if (d == "i8" || d == "u8") return Tag::I64;
    if (d == "string") return Tag::Str;
    if (d.find("Span`1<u1>") != std::string::npos) return Tag::ByteSpan;
    if (d.find("Span`1<char>") != std::string::npos) return Tag::CharSpan;
    if (d.find("Memory`1<u1>") != std::string::npos) return Tag::ByteMemory;
    if (d.find("StandardFormat") != std::string::npos) return Tag::StdFormat;
    if (d.find("DefaultInterpolatedStringHandler") != std::string::npos) return Tag::InterpHandler;
    if (d.find("JsonWriterOptions") != std::string::npos) return Tag::OptionsVal;
    if (d == "char[]") return Tag::CharArray;
    if (d == "u1[]") return Tag::ByteArray;
    if (d == "i4[]") return Tag::IntArray;
    if (d == "object[]" || d.find("InlineArray") != std::string::npos) return Tag::ObjArray;
    if (d.find("&") != std::string::npos || d.find("*") != std::string::npos) return Tag::Ref;
    if (d.find("Exception") != std::string::npos) return Tag::ExceptionObj;
    if (d == "object") return Tag::BoxObj;
    if (d.find("JavaScriptEncoder") != std::string::npos || d.find("TextEncoder") != std::string::npos)
        return Tag::WebEncoder;
    if (d.find("Stream") != std::string::npos) return Tag::Stream;
    if (d.find("BufferWriter") != std::string::npos) return Tag::BufferOwner;
    if (d.find("Utf8JsonWriter") != std::string::npos) return Tag::Writer;
    return Tag::I32;
}

static std::vector<Tag> parse_local_tags(const Module& mod, const Method& m) {
    std::vector<Tag> tags;
    if (!m.local_signature) return tags;
    const auto row = m.local_signature & rid_mask;
    require((m.local_signature >> 24) == 0x11 && row && row <= mod.tables.count(17),
            "invalid local signature token");
    const auto range = mod.tables.blob(mod.tables.get(17, row, 0));
    BlobCursor c{mod.image.bytes.data() + range.offset, range.size, 0};
    require(c.byte() == 0x07u, "invalid local signature calling convention");
    const auto n = c.uint();
    require(n == m.local_count && n <= max_locals_limit, "invalid local count");
    tags.reserve(n);
    for (uint32_t i = 0; i < n; ++i) tags.push_back(local_tag_from_desc(describe_sig_type(mod, c)));
    require(c.at_end(), "trailing bytes in local signature");
    return tags;
}

static std::vector<uint8_t> read_rva_field_bytes(const Module& mod, uint32_t field_token) {
    const auto row = field_token & rid_mask;
    require((field_token >> 24) == 4 && row && row <= mod.tables.count(4), "invalid RVA FieldDef");
    const auto flags = mod.tables.get(4, row, 0);
    require((flags & 0x0100u) != 0, "field missing HasFieldRVA flag");
    uint32_t rva = 0;
    size_t rva_off = 0;
    for (uint32_t i = 1; i <= mod.tables.count(29); ++i) {
        if (mod.tables.get(29, i, 1) == row) {
            rva = mod.tables.get(29, i, 0);
            rva_off = mod.tables.offset(29, i, 0);
            break;
        }
    }
    require(rva != 0, "missing FieldRVA entry");
    const auto sig_range = mod.tables.blob(mod.tables.get(4, row, 2));
    BlobCursor c{mod.image.bytes.data() + sig_range.offset, sig_range.size, 0};
    require(c.byte() == 0x06u && c.byte() == 0x11u, "invalid RVA field signature");
    const auto struct_tok = c.type_token();
    require((struct_tok >> 24) == 2, "RVA field type must be local TypeDef");
    const auto struct_rid = struct_tok & rid_mask;
    uint32_t class_size = 0;
    for (uint32_t i = 1; i <= mod.tables.count(15); ++i) {
        if (mod.tables.get(15, i, 2) == struct_rid) {
            class_size = mod.tables.get(15, i, 1);
            break;
        }
    }
    require(class_size > 0 && class_size <= 4096, "invalid RVA field ClassSize");
    const auto mapped = mod.pe.map_payload_rva(rva, rva_off, "JSON writer RVA field");
    require(mapped.size >= class_size, "RVA payload truncated");
    const auto* ptr = mod.image.bytes.data() + mapped.offset;
    return std::vector<uint8_t>(ptr, ptr + class_size);
}

static std::map<int32_t, std::u16string> read_json_token_type_enum(const Module& json) {
    const auto tdef = find_type_def(json, "System.Text.Json", "JsonTokenType");
    require(tdef != 0, "missing JsonTokenType enum");
    const auto rid = tdef & rid_mask;
    const auto& t = json.tables;
    const uint32_t start = t.get(2, rid, 4);
    const uint32_t end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    std::map<uint32_t, uint32_t> field_const;
    for (uint32_t i = 1; i <= t.count(11); ++i) {
        const auto parent = t.get(11, i, 1);
        if ((parent & 3u) == 0) { // FieldDef
            field_const[parent >> 2] = i;
        }
    }
    std::map<int32_t, std::u16string> names;
    for (uint32_t f = start; f < end; ++f) {
        const auto flags = t.get(4, f, 0);
        if ((flags & 0x0050u) != 0x0050u) continue; // Static | Literal
        const auto it = field_const.find(f);
        if (it == field_const.end()) continue;
        const auto blob = t.blob(t.get(11, it->second, 2));
        require(blob.size >= 1, "invalid JsonTokenType constant");
        const int32_t val = static_cast<int32_t>(json.image.bytes[blob.offset]);
        const auto ascii = t.string(t.get(4, f, 1));
        std::u16string u16(ascii.begin(), ascii.end());
        names.emplace(val, std::move(u16));
    }
    require(names.size() >= 10, "incomplete JsonTokenType enum metadata");
    return names;
}

class Builder final {
public:
    Builder(const LinkedJsonWriter::Context& ctx, uint32_t entry_token, Call call,
            bool is_options, bool is_ctor, const LinkedJsonWriter* disposer)
        : ctx_(ctx), graph_(std::make_shared<GraphData>()) {
        verify_identities(ctx_);
        graph_->json_mod = &ctx_.json;
        graph_->memory_mod = &ctx_.memory;
        graph_->json_img = &ctx_.json.image;
        graph_->memory_img = &ctx_.memory.image;
        graph_->call = std::move(call);
        graph_->is_options = is_options;
        graph_->is_ctor = is_ctor;
        graph_->disposer = disposer;
        graph_->token_type_names = read_json_token_type_enum(ctx_.json);

        // Locate ArrayBufferWriter`1 in System.Memory.dll.
        abw_type_ = find_type_def(ctx_.memory, "System.Buffers", "ArrayBufferWriter`1");
        require(abw_type_ != 0, "missing System.Buffers.ArrayBufferWriter`1");
        json_writer_type_ = find_type_def(ctx_.json, "System.Text.Json", "Utf8JsonWriter");
        json_options_type_ = find_type_def(ctx_.json, "System.Text.Json", "JsonWriterOptions");
        bit_stack_type_ = find_type_def(ctx_.json, "System.Text.Json", "BitStack");
        json_sr_type_ = find_type_def(ctx_.json, "System", "SR");
        mem_sr_type_ = find_type_def(ctx_.memory, "System", "SR");
        json_token_type_ = find_type_def(ctx_.json, "System.Text.Json", "JsonTokenType");
        require(json_writer_type_ && json_options_type_ && bit_stack_type_ &&
                json_sr_type_ && mem_sr_type_ && json_token_type_,
                "missing required JSON writer metadata types");

        // Locate JsonWriterOptions::.cctor if present.
        for (const auto& m : ctx_.json.image.methods) {
            const auto it = ctx_.json.owners.find(m.token);
            if (it != ctx_.json.owners.end() && it->second == json_options_type_ && m.name == ".cctor") {
                options_cctor_token_ = m.token;
                break;
            }
        }
        require(options_cctor_token_ != 0, "missing JsonWriterOptions..cctor");

        graph_->entry_body = enqueue(false, entry_token);
        while (!work_.empty()) {
            const auto idx = work_.front();
            work_.pop();
            process_body(idx);
        }
    }

    std::shared_ptr<const GraphData> finish() const { return graph_; }

private:
    const LinkedJsonWriter::Context& ctx_;
    std::shared_ptr<GraphData> graph_;
    std::map<std::pair<bool, uint32_t>, uint32_t> body_map_;
    std::map<uint32_t, uint32_t> rva_map_;
    std::queue<uint32_t> work_;
    uint32_t abw_type_ = 0;
    uint32_t json_writer_type_ = 0;
    uint32_t json_options_type_ = 0;
    uint32_t bit_stack_type_ = 0;
    uint32_t json_sr_type_ = 0;
    uint32_t mem_sr_type_ = 0;
    uint32_t json_token_type_ = 0;
    uint32_t options_cctor_token_ = 0;

    uint32_t enqueue(bool is_memory, uint32_t method_token) {
        const auto key = std::make_pair(is_memory, method_token);
        if (const auto it = body_map_.find(key); it != body_map_.end()) return it->second;
        const auto& mod = is_memory ? ctx_.memory : ctx_.json;
        const auto row = method_token & rid_mask;
        require((method_token >> 24) == 6 && row && row <= mod.image.methods.size(),
                "invalid JSON writer MethodDef token");
        const auto& m = mod.image.methods[row - 1];
        require(m.rva != 0 && m.il_size > 0 && m.il_size <= max_il_bytes &&
                !m.has_sections && m.max_stack <= max_stack_limit && m.local_count <= max_locals_limit,
                "invalid or unsupported JSON writer method body");
        const auto header = mod.pe.method_body(
            m.rva, mod.tables.offset(6, row, 0),
            {mod.tables.count(1), mod.tables.count(2), mod.tables.count(27)});
        require(!header.has_sections && header.il.offset == m.il_offset &&
                header.il.size == m.il_size && header.max_stack == m.max_stack &&
                header.local_signature == m.local_signature,
                "inconsistent JSON writer method body header");
        const auto ps = parse_method_sig(mod, {m.signature_offset, m.signature_size});
        DecodedBody body;
        body.is_memory = is_memory;
        body.image = &mod.image;
        body.method = &m;
        body.has_this = ps.has_this;
        body.returns_value = ps.ret != "void";
        body.param_count = static_cast<uint32_t>(ps.params.size()) + (ps.has_this ? 1u : 0u);
        body.local_count = m.local_count;
        body.local_tags = parse_local_tags(mod, m);
        Function fn;
        fn.method = &m;
        decode(mod.image, mod.tables, fn);
        body.code = std::move(fn.code);
        body.steps.resize(body.code.size());
        graph_->total_il_bytes += m.il_size;
        require(graph_->total_il_bytes <= (1u << 20), "JSON writer IL size limit");
        const auto idx = static_cast<uint32_t>(graph_->bodies.size());
        graph_->bodies.push_back(std::move(body));
        body_map_.emplace(key, idx);
        work_.push(idx);
        return idx;
    }

    uint32_t find_abw_method(std::string_view name, size_t param_count, bool has_this) const {
        const Method* found = nullptr;
        for (const auto& m : ctx_.memory.image.methods) {
            const auto it = ctx_.memory.owners.find(m.token);
            if (it == ctx_.memory.owners.end() || it->second != abw_type_) continue;
            if (m.name != name) continue;
            const auto ps = parse_method_sig(ctx_.memory, {m.signature_offset, m.signature_size});
            if (ps.has_this == has_this && ps.params.size() == param_count) {
                require(!found, "ambiguous ArrayBufferWriter method");
                found = &m;
            }
        }
        require(found != nullptr, "missing ArrayBufferWriter method");
        return found->token;
    }

    void resolve_field(bool is_memory, uint32_t token, StepInfo& step) {
        const auto& mod = is_memory ? ctx_.memory : ctx_.json;
        const auto table = token >> 24;
        const auto row = token & rid_mask;
        if (is_memory && table == 10) {
            // MemberRef on TSpec(ArrayBufferWriter<T>)
            require(row && row <= mod.tables.count(10), "invalid Memory field MemberRef");
            const auto parent = mod.tables.get(10, row, 0);
            require((parent & 7u) == 4u, "expected TypeSpec parent for ArrayBufferWriter field");
            const auto ts = describe_type_spec(mod, 0x1b000000u | (parent >> 3));
            require(ts == "System.Buffers.ArrayBufferWriter`1<!0>", "unexpected Memory field owner");
            const auto fname = mod.tables.string(mod.tables.get(10, row, 1));
            if (fname == "_buffer") { step.field = FieldId::ABW_Buffer; return; }
            if (fname == "_index") { step.field = FieldId::ABW_Index; return; }
            throw metadata::ParseError{5, 0, "unsupported ArrayBufferWriter field"};
        }
        require(table == 4 && row && row <= mod.tables.count(4),
                "expected FieldDef in JSON writer dependency");
        // Find declaring TypeDef of FieldDef.
        uint32_t owner_tok = 0;
        const auto& t = mod.tables;
        const auto tc = t.count(2);
        for (uint32_t tr = 1; tr <= tc; ++tr) {
            const auto start = t.get(2, tr, 4);
            const auto end = tr == tc ? t.count(4) + 1 : t.get(2, tr + 1, 4);
            if (row >= start && row < end) { owner_tok = 0x02000000u | tr; break; }
        }
        require(owner_tok != 0, "unowned FieldDef");
        const auto fname = t.string(t.get(4, row, 1));
        const auto flags = t.get(4, row, 0);
        if (flags & 0x0100u) { // HasFieldRVA
            step.field = FieldId::RvaData;
            auto it = rva_map_.find(token);
            if (it == rva_map_.end()) {
                auto data = read_rva_field_bytes(mod, token);
                const auto idx = static_cast<uint32_t>(graph_->rva_blobs.size());
                graph_->rva_blobs.push_back(std::move(data));
                rva_map_.emplace(token, idx);
                step.rva_index = idx;
            } else {
                step.rva_index = it->second;
            }
            return;
        }
        if (is_memory) {
            if (owner_tok == mem_sr_type_ && fname == "s_usingResourceKeys") {
                step.field = FieldId::SR_UsingResourceKeys;
                return;
            }
            throw metadata::ParseError{5, 0, "unsupported FieldDef in System.Memory"};
        }
        if (owner_tok == json_writer_type_) {
            if (fname == "_output") { step.field = FieldId::W_Output; return; }
            if (fname == "_stream") { step.field = FieldId::W_Stream; return; }
            if (fname == "_arrayBufferWriter") { step.field = FieldId::W_ArrayBuffer; return; }
            if (fname == "<BytesPending>k__BackingField") { step.field = FieldId::W_BytesPending; return; }
            if (fname == "<BytesCommitted>k__BackingField") { step.field = FieldId::W_BytesCommitted; return; }
            if (fname == "_options") { step.field = FieldId::W_Options; return; }
            if (fname == "_currentDepth") { step.field = FieldId::W_CurrentDepth; return; }
            if (fname == "_memory") { step.field = FieldId::W_Memory; return; }
            if (fname == "_tokenType") { step.field = FieldId::W_TokenType; return; }
            if (fname == "_indentByte") { step.field = FieldId::W_IndentByte; return; }
            if (fname == "_indentLength") { step.field = FieldId::W_IndentLength; return; }
            if (fname == "_newLineLength") { step.field = FieldId::W_NewLineLength; return; }
            if (fname == "_enclosingContainer") { step.field = FieldId::W_Enclosing; return; }
            if (fname == "_commentAfterNoneOrPropertyName") { step.field = FieldId::W_CommentAfter; return; }
            if (fname == "_bitStack") { step.field = FieldId::W_BitStack; return; }
            if (fname == "_partialStringData") { step.field = FieldId::W_PartialData; return; }
            if (fname == "_partialStringDataLength") { step.field = FieldId::W_PartialLen; return; }
        } else if (owner_tok == json_options_type_) {
            if (fname == "_optionsMask") { step.field = FieldId::O_OptionsMask; return; }
            if (fname == "_maxDepth") { step.field = FieldId::O_MaxDepth; return; }
            if (fname == "s_alternateNewLine") {
                step.field = FieldId::O_AlternateNewLine;
                step.triggers_options_cctor = true;
                if (graph_->options_cctor_body == UINT32_MAX) {
                    graph_->options_cctor_body = enqueue(false, options_cctor_token_);
                }
                return;
            }
            if (fname == "<Encoder>k__BackingField") { step.field = FieldId::O_Encoder; return; }
        } else if (owner_tok == bit_stack_type_) {
            if (fname == "_array") { step.field = FieldId::B_Array; return; }
            if (fname == "_allocationFreeContainer") { step.field = FieldId::B_Bits; return; }
            if (fname == "_currentDepth") { step.field = FieldId::B_Depth; return; }
        } else if (owner_tok == json_sr_type_ || owner_tok == mem_sr_type_) {
            if (fname == "s_usingResourceKeys") { step.field = FieldId::SR_UsingResourceKeys; return; }
        }
        throw metadata::ParseError{5, 0, "unsupported field in JSON writer IL"};
    }

    void bind_service(StepInfo& step, ServiceId id, const Image& img, const Method& m,
                      uint32_t pop, uint32_t push) {
        step.service = id;
        step.service_image = &img;
        step.service_method = &m;
        step.call_pop = pop;
        step.call_push = push;
    }

    void resolve_call(bool is_memory, uint32_t op, uint32_t token, StepInfo& step) {
        const auto& mod = is_memory ? ctx_.memory : ctx_.json;
        const auto table = token >> 24;
        const auto row = token & rid_mask;
        const bool is_newobj = op == 0x73u;

        // 1. Direct MethodDef in same assembly
        if (table == 6) {
            require(row && row <= mod.image.methods.size(), "invalid MethodDef call");
            const auto& m = mod.image.methods[row - 1];
            const auto owner_tok = mod.owners.at(m.token);
            const auto ps = parse_method_sig(mod, {m.signature_offset, m.signature_size});
            const uint32_t pop = static_cast<uint32_t>(ps.params.size()) +
                                 (ps.has_this && !is_newobj ? 1u : 0u);
            const uint32_t push = (is_newobj || ps.ret != "void") ? 1u : 0u;
            // Intercept SR::GetResourceString as neutral resource service (has EH catch).
            if ((owner_tok == json_sr_type_ || owner_tok == mem_sr_type_) &&
                m.name == "GetResourceString") {
                bind_service(step, is_memory ? ServiceId::MemorySRGetResource : ServiceId::JsonSRGetResource,
                             mod.image, m, pop, push);
                return;
            }
            step.target_body = enqueue(is_memory, m.token);
            step.call_pop = pop;
            step.call_push = push;
            return;
        }

        // 2. MethodSpec (generic method instantiation)
        if (table == 43) {
            uint32_t base = 0;
            const auto gen_args = parse_method_spec_args(mod, token, base);
            const auto bt = base >> 24;
            const auto br = base & rid_mask;
            if (bt == 6) {
                require(br && br <= mod.image.methods.size(), "invalid MethodSpec MethodDef");
                const auto& m = mod.image.methods[br - 1];
                const auto ps = parse_method_sig(mod, {m.signature_offset, m.signature_size});
                const uint32_t pop = static_cast<uint32_t>(ps.params.size()) + (ps.has_this ? 1u : 0u);
                const uint32_t push = ps.ret != "void" ? 1u : 0u;
                if (m.name == "InlineArrayElementRef") {
                    bind_service(step, ServiceId::InlineArrayElementRef, mod.image, m, pop, push);
                    return;
                }
                if (m.name == "InlineArrayAsReadOnlySpan") {
                    bind_service(step, ServiceId::InlineArrayAsROSpan, mod.image, m, pop, push);
                    return;
                }
                throw metadata::ParseError{5, 0, "unsupported local MethodSpec in JSON writer"};
            }
            require(bt == 10 && br && br <= mod.tables.count(10), "invalid MethodSpec MemberRef");
            const auto parent = mod.tables.get(10, br, 0);
            const auto mname = mod.tables.string(mod.tables.get(10, br, 1));
            const auto ps = parse_method_sig(mod, mod.tables.blob(mod.tables.get(10, br, 2)));
            require((parent & 7u) == 1u, "expected TypeRef parent for MethodSpec");
            const auto pt = type_name_of(mod, 0x01000000u | (parent >> 3));
            const auto full = pt.ns.empty() ? pt.name : (pt.ns + "." + pt.name);
            const uint32_t pop = static_cast<uint32_t>(ps.params.size()) + (ps.has_this ? 1u : 0u);
            const uint32_t push = ps.ret != "void" ? 1u : 0u;

            if (full == "System.Array" && mname == "Empty" && gen_args.size() == 1) {
                const auto* cm = find_method_loose(ctx_.core, "System", "Array", "Empty", 0, false);
                require(cm != nullptr, "missing Array.Empty");
                const bool is_byte = (gen_args[0] == "!0" && is_memory) || gen_args[0] == "u1";
                bind_service(step, is_byte ? ServiceId::ArrayEmptyByte : ServiceId::ArrayEmptyObj,
                             ctx_.core.image, *cm, pop, push);
                return;
            }
            if (full == "System.Array" && mname == "Resize" && gen_args.size() == 1) {
                const auto* cm = find_method_loose(ctx_.core, "System", "Array", "Resize", 2, false);
                require(cm != nullptr, "missing Array.Resize");
                const bool is_byte = (gen_args[0] == "!0" && is_memory) || gen_args[0] == "u1";
                require(is_byte || gen_args[0] == "i4", "unsupported Array.Resize element type");
                bind_service(step, is_byte ? ServiceId::ArrayResizeByte : ServiceId::ArrayResizeInt,
                             ctx_.core.image, *cm, pop, push);
                return;
            }
            if (full == "System.MemoryExtensions" && mname == "AsMemory" && gen_args.size() == 1 &&
                is_memory && gen_args[0] == "!0") {
                const auto* cm = find_method_loose(ctx_.core, "System", "MemoryExtensions", "AsMemory",
                                                   ps.params.size(), false);
                require(cm != nullptr, "missing MemoryExtensions.AsMemory");
                bind_service(step, ps.params.size() == 2 ? ServiceId::MemByteAsMemory2 : ServiceId::MemByteAsMemory3,
                             ctx_.core.image, *cm, pop, push);
                return;
            }
            if (full == "System.MemoryExtensions" && mname == "AsSpan" && gen_args.size() == 1 &&
                is_memory && gen_args[0] == "!0") {
                const auto* cm = find_method_loose(ctx_.core, "System", "MemoryExtensions", "AsSpan",
                                                   ps.params.size(), false);
                require(cm != nullptr, "missing MemoryExtensions.AsSpan");
                bind_service(step, ps.params.size() == 2 ? ServiceId::SpanByteAsSpan2 : ServiceId::SpanByteAsSpan3,
                             ctx_.core.image, *cm, pop, push);
                return;
            }
            if (full == "System.Runtime.CompilerServices.DefaultInterpolatedStringHandler" &&
                mname == "AppendFormatted" && gen_args.size() == 1 && gen_args[0] == "i4" &&
                ps.params.size() == 2) {
                const auto* cm = find_method_loose(ctx_.core, "System.Runtime.CompilerServices",
                                                   "DefaultInterpolatedStringHandler", "AppendFormatted", 2, true);
                require(cm != nullptr, "missing DefaultInterpolatedStringHandler.AppendFormatted");
                bind_service(step, ServiceId::InterpAppendFmtI32, ctx_.core.image, *cm, pop, push);
                return;
            }
            throw metadata::ParseError{5, 0, "unsupported MethodSpec in JSON writer"};
        }

        // 3. MemberRef (external framework call or generic TypeSpec call)
        require(table == 10 && row && row <= mod.tables.count(10), "invalid MemberRef call");
        const auto parent = mod.tables.get(10, row, 0);
        const auto mname = mod.tables.string(mod.tables.get(10, row, 1));
        const auto ps = parse_method_sig(mod, mod.tables.blob(mod.tables.get(10, row, 2)));
        const uint32_t pop = static_cast<uint32_t>(ps.params.size()) +
                             (ps.has_this && !is_newobj ? 1u : 0u);
        const uint32_t push = (is_newobj || ps.ret != "void") ? 1u : 0u;

        if ((parent & 7u) == 4u) {
            // Generic TypeSpec parent
            const auto ts = describe_type_spec(mod, 0x1b000000u | (parent >> 3));
            // ArrayBufferWriter<byte> / IBufferWriter<byte> / ArrayBufferWriter<!0> -> REAL System.Memory IL!
            if (ts == "System.Buffers.ArrayBufferWriter`1<u1>" ||
                ts == "System.Buffers.IBufferWriter`1<u1>" ||
                (is_memory && ts == "System.Buffers.ArrayBufferWriter`1<!0>")) {
                const auto target_tok = find_abw_method(mname, ps.params.size(), ps.has_this);
                step.target_body = enqueue(true, target_tok);
                step.call_pop = pop;
                step.call_push = push;
                return;
            }
            // Memory<byte> / Memory<!0>
            if (ts == "System.Memory`1<u1>" || (is_memory && ts == "System.Memory`1<!0>")) {
                if (mname == "get_Length" && ps.params.empty()) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "Memory`1", "get_Length", 0, true);
                    require(cm != nullptr, "missing Memory.get_Length");
                    bind_service(step, ServiceId::MemByteGetLength, ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "get_Span" && ps.params.empty()) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "Memory`1", "get_Span", 0, true);
                    require(cm != nullptr, "missing Memory.get_Span");
                    bind_service(step, ServiceId::MemByteGetSpan, ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "op_Implicit" && ps.params.size() == 1) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "Memory`1", "op_Implicit", 1, false);
                    require(cm != nullptr, "missing Memory.op_Implicit");
                    bind_service(step, ServiceId::MemByteImplicitRO, ctx_.core.image, *cm, pop, push);
                    return;
                }
            }
            // Span<byte> / Span<!0>
            if (ts == "System.Span`1<u1>" || (is_memory && ts == "System.Span`1<!0>")) {
                if (mname == "get_Item" && ps.params.size() == 1) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "Span`1", "get_Item", 1, true);
                    require(cm != nullptr, "missing Span.get_Item");
                    bind_service(step, ServiceId::SpanByteGetItem, ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "Slice" && (ps.params.size() == 1 || ps.params.size() == 2)) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "Span`1", "Slice", ps.params.size(), true);
                    require(cm != nullptr, "missing Span.Slice");
                    bind_service(step, ps.params.size() == 1 ? ServiceId::SpanByteSlice1 : ServiceId::SpanByteSlice2,
                                 ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "Fill" && ps.params.size() == 1) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "Span`1", "Fill", 1, true);
                    require(cm != nullptr, "missing Span.Fill");
                    bind_service(step, ServiceId::SpanByteFill, ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "Clear" && ps.params.empty()) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "Span`1", "Clear", 0, true);
                    require(cm != nullptr, "missing Span.Clear");
                    bind_service(step, ServiceId::SpanByteClear, ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "op_Implicit" && ps.params.size() == 1) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "Span`1", "op_Implicit", 1, false);
                    require(cm != nullptr, "missing Span.op_Implicit");
                    bind_service(step, ServiceId::SpanByteImplicitRO, ctx_.core.image, *cm, pop, push);
                    return;
                }
            }
            // ReadOnlySpan<byte>
            if (ts == "System.ReadOnlySpan`1<u1>") {
                if (mname == ".ctor" && ps.params.size() == 2 && ps.params[0] == "void*" && ps.params[1] == "i4") {
                    const auto* cm = find_method_loose(ctx_.core, "System", "ReadOnlySpan`1", ".ctor", 2, true);
                    require(cm != nullptr, "missing ReadOnlySpan..ctor");
                    bind_service(step, ServiceId::ROSpanByteCtorPtr, ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "get_Item" && ps.params.size() == 1) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "ReadOnlySpan`1", "get_Item", 1, true);
                    require(cm != nullptr, "missing ReadOnlySpan.get_Item");
                    bind_service(step, ServiceId::ROSpanByteGetItem, ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "get_Length" && ps.params.empty()) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "ReadOnlySpan`1", "get_Length", 0, true);
                    require(cm != nullptr, "missing ReadOnlySpan.get_Length");
                    bind_service(step, ServiceId::ROSpanByteGetLength, ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "CopyTo" && ps.params.size() == 1) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "ReadOnlySpan`1", "CopyTo", 1, true);
                    require(cm != nullptr, "missing ReadOnlySpan.CopyTo");
                    bind_service(step, ServiceId::ROSpanByteCopyTo, ctx_.core.image, *cm, pop, push);
                    return;
                }
            }
            // Span<char>
            if (ts == "System.Span`1<char>") {
                if (mname == ".ctor" && ps.params.size() == 2 && ps.params[0] == "void*" && ps.params[1] == "i4") {
                    const auto* cm = find_method_loose(ctx_.core, "System", "Span`1", ".ctor", 2, true);
                    require(cm != nullptr, "missing Span..ctor");
                    bind_service(step, ServiceId::SpanCharCtorPtr, ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "get_Item" && ps.params.size() == 1) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "Span`1", "get_Item", 1, true);
                    require(cm != nullptr, "missing Span.get_Item");
                    bind_service(step, ServiceId::SpanCharGetItem, ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "Slice" && (ps.params.size() == 1 || ps.params.size() == 2)) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "Span`1", "Slice", ps.params.size(), true);
                    require(cm != nullptr, "missing Span.Slice");
                    bind_service(step, ps.params.size() == 1 ? ServiceId::SpanCharSlice1 : ServiceId::SpanCharSlice2,
                                 ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "op_Implicit" && ps.params.size() == 1) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "Span`1", "op_Implicit", 1, false);
                    require(cm != nullptr, "missing Span.op_Implicit");
                    const bool from_arr = ps.params[0].find("[]") != std::string::npos;
                    bind_service(step, from_arr ? ServiceId::SpanCharImplicitFromArr : ServiceId::SpanCharImplicitToRO,
                                 ctx_.core.image, *cm, pop, push);
                    return;
                }
            }
            // ReadOnlySpan<char>
            if (ts == "System.ReadOnlySpan`1<char>") {
                if (mname == "get_Item" && ps.params.size() == 1) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "ReadOnlySpan`1", "get_Item", 1, true);
                    require(cm != nullptr, "missing ReadOnlySpan.get_Item");
                    bind_service(step, ServiceId::ROSpanCharGetItem, ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "get_Length" && ps.params.empty()) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "ReadOnlySpan`1", "get_Length", 0, true);
                    require(cm != nullptr, "missing ReadOnlySpan.get_Length");
                    bind_service(step, ServiceId::ROSpanCharGetLength, ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "get_IsEmpty" && ps.params.empty()) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "ReadOnlySpan`1", "get_IsEmpty", 0, true);
                    require(cm != nullptr, "missing ReadOnlySpan.get_IsEmpty");
                    bind_service(step, ServiceId::ROSpanCharIsEmpty, ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "GetPinnableReference" && ps.params.empty()) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "ReadOnlySpan`1", "GetPinnableReference", 0, true);
                    require(cm != nullptr, "missing ReadOnlySpan.GetPinnableReference");
                    bind_service(step, ServiceId::ROSpanCharGetPinnable, ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "Slice" && (ps.params.size() == 1 || ps.params.size() == 2)) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "ReadOnlySpan`1", "Slice", ps.params.size(), true);
                    require(cm != nullptr, "missing ReadOnlySpan.Slice");
                    bind_service(step, ps.params.size() == 1 ? ServiceId::ROSpanCharSlice1 : ServiceId::ROSpanCharSlice2,
                                 ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "CopyTo" && ps.params.size() == 1) {
                    const auto* cm = find_method_loose(ctx_.core, "System", "ReadOnlySpan`1", "CopyTo", 1, true);
                    require(cm != nullptr, "missing ReadOnlySpan.CopyTo");
                    bind_service(step, ServiceId::ROSpanCharCopyTo, ctx_.core.image, *cm, pop, push);
                    return;
                }
            }
            // ArrayPool<char>
            if (ts == "System.Buffers.ArrayPool`1<char>") {
                if (mname == "get_Shared" && ps.params.empty()) {
                    const auto* cm = find_method_loose(ctx_.core, "System.Buffers", "ArrayPool`1", "get_Shared", 0, false);
                    require(cm != nullptr, "missing ArrayPool.get_Shared");
                    bind_service(step, ServiceId::ArrayPoolCharShared, ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "Rent" && ps.params.size() == 1) {
                    const auto* cm = find_method_loose(ctx_.core, "System.Buffers", "ArrayPool`1", "Rent", 1, true);
                    require(cm != nullptr, "missing ArrayPool.Rent");
                    bind_service(step, ServiceId::ArrayPoolCharRent, ctx_.core.image, *cm, pop, push);
                    return;
                }
                if (mname == "Return" && ps.params.size() == 2) {
                    const auto* cm = find_method_loose(ctx_.core, "System.Buffers", "ArrayPool`1", "Return", 2, true);
                    require(cm != nullptr, "missing ArrayPool.Return");
                    bind_service(step, ServiceId::ArrayPoolCharReturn, ctx_.core.image, *cm, pop, push);
                    return;
                }
            }
            throw metadata::ParseError{5, 0, "unsupported TypeSpec MemberRef in JSON writer"};
        }

        // Non-generic TypeRef parent
        require((parent & 7u) == 1u, "expected TypeRef parent for MemberRef");
        const auto pt = type_name_of(mod, 0x01000000u | (parent >> 3));
        const auto full = pt.ns.empty() ? pt.name : (pt.ns + "." + pt.name);

        const auto core_svc = [&](ServiceId id, std::string_view ns, std::string_view tn,
                                  std::string_view mn, size_t arity, bool inst) {
            const auto* cm = find_method_loose(ctx_.core, ns, tn, mn, arity, inst);
            require(cm != nullptr, "missing CoreLib service method for JSON writer");
            bind_service(step, id, ctx_.core.image, *cm, pop, push);
        };

        if (full == "System.Object" && mname == ".ctor" && ps.params.empty()) {
            core_svc(ServiceId::ObjectCtor, "System", "Object", ".ctor", 0, true); return;
        }
        if (full == "System.ArgumentNullException" && mname == "ThrowIfNull" && ps.params.size() == 2) {
            core_svc(ServiceId::ArgNullThrowIfNull, "System", "ArgumentNullException", "ThrowIfNull", 2, false); return;
        }
        if (full == "System.ArgumentNullException" && mname == ".ctor" && ps.params.size() == 1) {
            core_svc(ServiceId::ArgNullCtor1, "System", "ArgumentNullException", ".ctor", 1, true); return;
        }
        if (full == "System.ArgumentException" && mname == ".ctor" && (ps.params.size() == 1 || ps.params.size() == 2)) {
            core_svc(ps.params.size() == 1 ? ServiceId::ArgCtor1 : ServiceId::ArgCtor2,
                     "System", "ArgumentException", ".ctor", ps.params.size(), true);
            return;
        }
        if (full == "System.ArgumentOutOfRangeException" && mname == ".ctor" && ps.params.size() == 2) {
            core_svc(ServiceId::ArgOutOfRangeCtor2, "System", "ArgumentOutOfRangeException", ".ctor", 2, true); return;
        }
        if (full == "System.InvalidOperationException" && mname == ".ctor" && ps.params.size() == 1) {
            core_svc(ServiceId::InvalidOpCtor1, "System", "InvalidOperationException", ".ctor", 1, true); return;
        }
        if (full == "System.ObjectDisposedException" && mname == ".ctor" && ps.params.size() == 1) {
            core_svc(ServiceId::ObjDisposedCtor1, "System", "ObjectDisposedException", ".ctor", 1, true); return;
        }
        if (full == "System.OutOfMemoryException" && mname == ".ctor" && ps.params.size() == 1) {
            core_svc(ServiceId::OutOfMemCtor1, "System", "OutOfMemoryException", ".ctor", 1, true); return;
        }
        if (full == "System.Exception" && mname == "set_Source" && ps.params.size() == 1) {
            core_svc(ServiceId::ExceptionSetSource, "System", "Exception", "set_Source", 1, true); return;
        }
        if (full == "System.Environment" && mname == "get_NewLine" && ps.params.empty()) {
            core_svc(ServiceId::EnvironmentGetNewLine, "System", "Environment", "get_NewLine", 0, false); return;
        }
        if (full == "System.Math" && mname == "Max" && ps.params.size() == 2 && ps.params[0] == "i4") {
            const auto& cm = find_method(ctx_.core, "System", "Math", "Max", "S:i4(i4,i4)");
            bind_service(step, ServiceId::MathMaxI32, ctx_.core.image, cm, pop, push);
            return;
        }
        if (full == "System.String" && mname == "get_Length" && ps.params.empty()) {
            core_svc(ServiceId::StringGetLength, "System", "String", "get_Length", 0, true); return;
        }
        if (full == "System.String" && mname == "op_Equality" && ps.params.size() == 2) {
            core_svc(ServiceId::StringOpEq, "System", "String", "op_Equality", 2, false); return;
        }
        if (full == "System.String" && mname == "op_Inequality" && ps.params.size() == 2) {
            core_svc(ServiceId::StringOpNeq, "System", "String", "op_Inequality", 2, false); return;
        }
        if (full == "System.MemoryExtensions" && mname == "AsSpan" && ps.params.size() == 1 && ps.params[0] == "string") {
            const auto& cm = find_method(ctx_.core, "System", "MemoryExtensions", "AsSpan",
                                         "S:System.ReadOnlySpan`1<char>(string)");
            bind_service(step, ServiceId::StringAsSpan, ctx_.core.image, cm, pop, push);
            return;
        }
        if (full == "System.String" && mname == "Concat" && ps.params.size() == 3) {
            core_svc(ServiceId::StringConcat3, "System", "String", "Concat", 3, false); return;
        }
        if (full == "System.String" && mname == "Format") {
            if (ps.params.size() == 2 && ps.params[1] == "object") {
                core_svc(ServiceId::StringFormat1, "System", "String", "Format", 2, false); return;
            }
            if (ps.params.size() == 3 && ps.params[1] == "object" && ps.params[2] == "object") {
                core_svc(ServiceId::StringFormat2, "System", "String", "Format", 3, false); return;
            }
            if (ps.params.size() == 2 && ps.params[1] == "object[]") {
                core_svc(ServiceId::StringFormatArr, "System", "String", "Format", 2, false); return;
            }
        }
        if (full == "System.String" && mname == "Join" && ps.params.size() == 2) {
            const bool is_arr = ps.params[1] == "object[]";
            core_svc(is_arr ? ServiceId::StringJoinArr : ServiceId::StringJoinSpan,
                     "System", "String", "Join", 2, false);
            return;
        }
        if (full == "System.IO.Stream") {
            if (mname == "get_CanWrite" && ps.params.empty()) {
                core_svc(ServiceId::StreamCanWrite, "System.IO", "Stream", "get_CanWrite", 0, true); return;
            }
            if (mname == "Write" && ps.params.size() == 1 && ps.params[0] == "System.ReadOnlySpan`1<u1>") {
                const auto& cm = find_method(ctx_.core, "System.IO", "Stream", "Write",
                                             "I:void(System.ReadOnlySpan`1<u1>)");
                bind_service(step, ServiceId::StreamWriteSpan, ctx_.core.image, cm, pop, push);
                return;
            }
            if (mname == "Flush" && ps.params.empty()) {
                core_svc(ServiceId::StreamFlush, "System.IO", "Stream", "Flush", 0, true); return;
            }
        }
        if (full == "System.Buffers.Text.Utf8Formatter" && mname == "TryFormat" && ps.params.size() == 4) {
            if (ps.params[0] == "i8") {
                const auto& cm = find_method(ctx_.core, "System.Buffers.Text", "Utf8Formatter", "TryFormat",
                    "S:bool(i8,System.Span`1<u1>,i4&,System.Buffers.StandardFormat)");
                bind_service(step, ServiceId::Utf8FormatterTryFormatI64, ctx_.core.image, cm, pop, push);
                return;
            }
            if (ps.params[0] == "u8") {
                const auto& cm = find_method(ctx_.core, "System.Buffers.Text", "Utf8Formatter", "TryFormat",
                    "S:bool(u8,System.Span`1<u1>,i4&,System.Buffers.StandardFormat)");
                bind_service(step, ServiceId::Utf8FormatterTryFormatU64, ctx_.core.image, cm, pop, push);
                return;
            }
        }
        if (full == "System.Int32" && mname == "TryFormat" && ps.params.size() == 4) {
            const auto& cm = find_method(ctx_.core, "System", "Int32", "TryFormat",
                "I:bool(System.Span`1<char>,i4&,System.ReadOnlySpan`1<char>,System.IFormatProvider)");
            bind_service(step, ServiceId::Int32TryFormatCharSpan, ctx_.core.image, cm, pop, push);
            return;
        }
        if (full == "System.Text.Unicode.Utf8" && mname == "FromUtf16" && ps.params.size() == 6) {
            const auto* cm = find_method_loose(ctx_.core, "System.Text.Unicode", "Utf8", "FromUtf16", 6, false);
            require(cm != nullptr, "missing Utf8.FromUtf16");
            bind_service(step, ServiceId::Utf8FromUtf16, ctx_.core.image, *cm, pop, push);
            return;
        }
        if (full == "System.Text.Encodings.Web.JavaScriptEncoder" && mname == "get_Default" && ps.params.empty()) {
            const auto* wm = find_method_loose(ctx_.web, "System.Text.Encodings.Web",
                                               "JavaScriptEncoder", "get_Default", 0, false);
            require(wm != nullptr, "missing JavaScriptEncoder.get_Default");
            bind_service(step, ServiceId::JsEncoderDefault, ctx_.web.image, *wm, pop, push);
            return;
        }
        if (full == "System.Text.Encodings.Web.TextEncoder") {
            if (mname == "FindFirstCharacterToEncode" && ps.params.size() == 2) {
                const auto* wm = find_method_loose(ctx_.web, "System.Text.Encodings.Web",
                                                   "TextEncoder", "FindFirstCharacterToEncode", 2, true);
                require(wm != nullptr, "missing TextEncoder.FindFirstCharacterToEncode");
                bind_service(step, ServiceId::TextEncoderFindFirst, ctx_.web.image, *wm, pop, push);
                return;
            }
            if (mname == "Encode" && ps.params.size() == 5) {
                const auto* wm = find_method_loose(ctx_.web, "System.Text.Encodings.Web",
                                                   "TextEncoder", "Encode", 5, true);
                require(wm != nullptr, "missing TextEncoder.Encode");
                bind_service(step, ServiceId::TextEncoderEncode, ctx_.web.image, *wm, pop, push);
                return;
            }
        }
        if (full == "System.Runtime.CompilerServices.DefaultInterpolatedStringHandler") {
            if (mname == ".ctor" && ps.params.size() == 2) {
                core_svc(ServiceId::InterpCtor, "System.Runtime.CompilerServices",
                         "DefaultInterpolatedStringHandler", ".ctor", 2, true);
                return;
            }
            if (mname == "AppendLiteral" && ps.params.size() == 1) {
                core_svc(ServiceId::InterpAppendLit, "System.Runtime.CompilerServices",
                         "DefaultInterpolatedStringHandler", "AppendLiteral", 1, true);
                return;
            }
            if (mname == "ToStringAndClear" && ps.params.empty()) {
                core_svc(ServiceId::InterpToString, "System.Runtime.CompilerServices",
                         "DefaultInterpolatedStringHandler", "ToStringAndClear", 0, true);
                return;
            }
        }
        throw metadata::ParseError{5, 0, "unsupported external MemberRef in JSON writer"};
    }

    void process_body(uint32_t body_idx) {
        // Resolve every instruction operand, then run CFG stack-height verification.
        const auto is_memory = graph_->bodies[body_idx].is_memory;
        const auto& mod = is_memory ? ctx_.memory : ctx_.json;
        const auto code_len = graph_->bodies[body_idx].code.size();
        require(code_len > 0, "empty JSON writer method body");

        for (size_t i = 0; i < code_len; ++i) {
            // Note: graph_->bodies can reallocate during enqueue, so index by body_idx each iteration!
            const auto ins = graph_->bodies[body_idx].code[i];
            require(!ins.constraint && !ins.tail && !ins.read_only && !ins.alignment,
                    "unsupported prefix in JSON writer IL");
            StepInfo step;
            switch (ins.op) {
            case 0x28: case 0x6f: case 0x73:
                resolve_call(is_memory, ins.op, ins.operand, step);
                break;
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f: case 0x80:
                resolve_field(is_memory, ins.operand, step);
                break;
            case 0x72: {
                const auto il_off = graph_->bodies[body_idx].method->il_offset + ins.il;
                step.literal = metadata::UserStringHeap(mod.pe).read_with_control_flags(ins.operand, il_off, 4096);
                break;
            }
            case 0x8c: {
                const auto table = ins.operand >> 24;
                if (table == 2 && !is_memory && ins.operand == json_token_type_) {
                    step.box_kind = BoxKind::JsonTokenType;
                } else if (table == 1) {
                    const auto tn = type_name_of(mod, ins.operand);
                    if (tn.ns == "System" && tn.name == "Char") step.box_kind = BoxKind::Char;
                    else if (tn.ns == "System" && tn.name == "Int32") step.box_kind = BoxKind::I32;
                    else if (tn.ns == "System" && tn.name == "UInt32") step.box_kind = BoxKind::U32;
                    else if (tn.ns == "System" && tn.name == "Int64") step.box_kind = BoxKind::I64;
                    else if (tn.ns == "System" && tn.name == "UInt64") step.box_kind = BoxKind::U64;
                    else throw metadata::ParseError{5, 0, "unsupported box type in JSON writer"};
                } else {
                    throw metadata::ParseError{5, 0, "unsupported box token in JSON writer"};
                }
                break;
            }
            case 0xfe15: {
                const auto table = ins.operand >> 24;
                if (table == 27) {
                    const auto ts = describe_type_spec(mod, ins.operand);
                    if (ts == "System.Memory`1<u1>") step.init_kind = InitKind::MemoryByte;
                    else if (ts.find("InlineArray") != std::string::npos) step.init_kind = InitKind::InlineObjArray;
                    else throw metadata::ParseError{5, 0, "unsupported initobj TypeSpec"};
                } else if (table == 2) {
                    const auto tn = type_name_of(mod, ins.operand);
                    if (tn.name == "BitStack") step.init_kind = InitKind::BitStack;
                    else if (tn.name == "Inline3ByteArray") step.init_kind = InitKind::Inline3Byte;
                    else throw metadata::ParseError{5, 0, "unsupported initobj TypeDef"};
                } else if (table == 1) {
                    const auto tn = type_name_of(mod, ins.operand);
                    if (tn.ns == "System.Buffers" && tn.name == "StandardFormat")
                        step.init_kind = InitKind::StandardFormat;
                    else throw metadata::ParseError{5, 0, "unsupported initobj TypeRef"};
                } else {
                    throw metadata::ParseError{5, 0, "unsupported initobj token"};
                }
                break;
            }
            case 0x8d: {
                const auto table = ins.operand >> 24;
                if (table == 1) {
                    const auto tn = type_name_of(mod, ins.operand);
                    if (tn.ns == "System" && tn.name == "Int32") step.newarr_kind = NewArrKind::Int32;
                    else if (tn.ns == "System" && tn.name == "Byte") step.newarr_kind = NewArrKind::Byte;
                    else throw metadata::ParseError{5, 0, "unsupported newarr TypeRef"};
                } else if (table == 27 && is_memory && describe_type_spec(mod, ins.operand) == "!0") {
                    step.newarr_kind = NewArrKind::Byte;
                } else {
                    throw metadata::ParseError{5, 0, "unsupported newarr token"};
                }
                break;
            }
            default:
                break;
            }
            graph_->bodies[body_idx].steps[i] = std::move(step);
        }

        // Fixed-point CFG stack-height & opcode verification.
        const auto& body = graph_->bodies[body_idx];
        const auto max_s = static_cast<int32_t>(body.method->max_stack);
        std::vector<int32_t> height(code_len, -1);
        std::queue<size_t> q;
        const auto visit = [&](size_t target, int32_t h) {
            require(target < code_len && h >= 0 && h <= max_s, "JSON writer stack/branch verification failed");
            if (height[target] == -1) {
                height[target] = h;
                q.push(target);
            } else {
                require(height[target] == h, "JSON writer CFG stack height mismatch");
            }
        };
        visit(0, 0);
        while (!q.empty()) {
            const auto pc = q.front();
            q.pop();
            const int32_t h = height[pc];
            const auto& ins = body.code[pc];
            const auto& st = body.steps[pc];
            int32_t pop = 0, push = 0;
            bool fallthrough = true;
            switch (ins.op) {
            case 0x00: break;
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0xfe09:
            case 0x0f: case 0xfe0a:
                require(ins.operand < body.param_count, "arg index out of range");
                push = 1; break;
            case 0x10: case 0xfe0b:
                require(ins.operand < body.param_count, "starg index out of range");
                pop = 1; break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0xfe0c:
            case 0x12: case 0xfe0d:
                require(ins.operand < body.local_count, "local index out of range");
                push = 1; break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: case 0xfe0e:
                require(ins.operand < body.local_count, "stloc index out of range");
                pop = 1; break;
            case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
            case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20: case 0x21:
            case 0x72: case 0x7e: case 0x7f:
                push = 1; break;
            case 0x25: pop = 1; push = 2; break;
            case 0x26: case 0x80: case 0xfe15: pop = 1; break;
            case 0x28: case 0x6f: case 0x73:
                pop = static_cast<int32_t>(st.call_pop);
                push = static_cast<int32_t>(st.call_push);
                break;
            case 0x2a:
                require(h == (body.returns_value ? 1 : 0), "ret stack height mismatch");
                fallthrough = false;
                break;
            case 0x7a:
                require(h >= 1, "throw stack underflow");
                fallthrough = false;
                break;
            case 0x2b: case 0x38:
                visit(ins.target, h);
                fallthrough = false;
                break;
            case 0x2c: case 0x2d: case 0x39: case 0x3a:
                pop = 1;
                require(h >= pop, "cond branch underflow");
                visit(ins.target, h - pop);
                break;
            case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x33:
            case 0x34: case 0x35: case 0x36: case 0x37:
            case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f: case 0x40:
            case 0x41: case 0x42: case 0x43: case 0x44:
                pop = 2;
                require(h >= pop, "cmp branch underflow");
                visit(ins.target, h - pop);
                break;
            case 0x45:
                pop = 1;
                require(h >= 1, "switch underflow");
                for (const auto tgt : ins.targets) visit(tgt, h - 1);
                break;
            case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x50:
            case 0x65: case 0x66:
            case 0x67: case 0x68: case 0x69: case 0x6a: case 0x6d: case 0x6e:
            case 0xd1: case 0xd2: case 0xd3: case 0xe0:
            case 0x7b: case 0x7c: case 0x8c: case 0x8d: case 0x8e: case 0xfe0f:
                pop = 1; push = 1; break;
            case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x7d:
                pop = 2; break;
            case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e:
            case 0x5f: case 0x60: case 0x61: case 0x62: case 0x63: case 0x64:
            case 0x94: case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05:
                pop = 2; push = 1; break;
            case 0x9e:
                pop = 3; break;
            default:
                throw metadata::ParseError{5, 0, "unsupported opcode in JSON writer IL"};
            }
            if (fallthrough) {
                require(h >= pop, "JSON writer stack underflow");
                const int32_t next_h = h - pop + push;
                require(next_h <= max_s, "JSON writer stack overflow");
                require(pc + 1 < code_len, "JSON writer IL falls through method end");
                visit(pc + 1, next_h);
            }
        }
    }
};

// Runtime execution context across nested frames in one LinkedJsonWriter::execute call.
struct FrameState {
    std::vector<Cell> args;
    std::vector<Cell> locals;
    std::vector<std::vector<char16_t>> locallocs;
};

struct Runner final {
    const GraphData& graph;
    LinkedJsonWriter::Store& store;
    LinkedJsonWriter::Host& host;
    uint64_t& budget;
    LinkedJsonWriter::OptionsData root_options{};
    bool root_options_modified = false;
    std::vector<FrameState> frames;
    std::vector<std::vector<Cell>> obj_arrays;
    std::vector<std::u16string> interp_bufs;
    std::vector<Cell> exc_records;

    [[noreturn]] void fail_il(const DecodedBody& b, const Instruction& ins, int32_t status, const char* reason) const {
        throw ir::Error{status, b.method->token, ins.il, reason, b.image};
    }

    uint8_t read_byte_span(const Cell& span, uint32_t idx, const DecodedBody& b, const Instruction& ins) const {
        if (idx >= span.aux2) fail_il(b, ins, 6, "System.IndexOutOfRangeException");
        const uint32_t pos = span.aux1 + idx;
        if (span.backing == SpanBacking::BytesPool) {
            return host.bytes.read(static_cast<uint32_t>(span.u64), pos);
        }
        if (span.backing == SpanBacking::RvaData) {
            return graph.rva_blobs.at(static_cast<size_t>(span.u64)).at(pos);
        }
        fail_il(b, ins, 3, "invalid byte span backing");
    }

    void write_byte_span(const Cell& span, uint32_t idx, uint8_t val, const DecodedBody& b, const Instruction& ins) {
        if (idx >= span.aux2) fail_il(b, ins, 6, "System.IndexOutOfRangeException");
        if (span.backing != SpanBacking::BytesPool) fail_il(b, ins, 3, "read-only byte span write");
        host.bytes.write(static_cast<uint32_t>(span.u64), span.aux1 + idx, val);
    }

    char16_t read_char_span(const Cell& span, uint32_t idx, const DecodedBody& b, const Instruction& ins) const {
        if (idx >= span.aux2) fail_il(b, ins, 6, "System.IndexOutOfRangeException");
        const uint32_t pos = span.aux1 + idx;
        if (span.backing == SpanBacking::StringPool) {
            return host.strings.text(static_cast<uint32_t>(span.u64)).at(pos);
        }
        if (span.backing == SpanBacking::CharsPool) {
            return static_cast<char16_t>(host.chars.read(static_cast<uint32_t>(span.u64), pos, &host.strings));
        }
        if (span.backing == SpanBacking::FrameLocalloc) {
            const uint32_t fid = static_cast<uint32_t>(span.u64 >> 32);
            const uint32_t aid = static_cast<uint32_t>(span.u64 & 0xffffffffu);
            return frames.at(fid).locallocs.at(aid).at(pos);
        }
        fail_il(b, ins, 3, "invalid char span backing");
    }

    void write_char_span(const Cell& span, uint32_t idx, char16_t val, const DecodedBody& b, const Instruction& ins) {
        if (idx >= span.aux2) fail_il(b, ins, 6, "System.IndexOutOfRangeException");
        const uint32_t pos = span.aux1 + idx;
        if (span.backing == SpanBacking::CharsPool) {
            host.chars.write(static_cast<uint32_t>(span.u64), pos, val);
            return;
        }
        if (span.backing == SpanBacking::FrameLocalloc) {
            const uint32_t fid = static_cast<uint32_t>(span.u64 >> 32);
            const uint32_t aid = static_cast<uint32_t>(span.u64 & 0xffffffffu);
            frames.at(fid).locallocs.at(aid).at(pos) = val;
            return;
        }
        fail_il(b, ins, 3, "read-only char span write");
    }

    std::u16string view_char_span(const Cell& span, const DecodedBody& b, const Instruction& ins) const {
        if (span.aux2 == 0) return {};
        if (span.backing == SpanBacking::StringPool) {
            const auto& sv = host.strings.text(static_cast<uint32_t>(span.u64));
            if (span.aux1 > sv.size() || span.aux2 > sv.size() - span.aux1)
                fail_il(b, ins, 6, "System.ArgumentOutOfRangeException");
            return sv.substr(span.aux1, span.aux2);
        }
        if (span.backing == SpanBacking::CharsPool) {
            const auto sv = host.chars.view(static_cast<uint32_t>(span.u64), span.aux1, span.aux2, host.strings);
            return std::u16string(sv.begin(), sv.end());
        }
        if (span.backing == SpanBacking::FrameLocalloc) {
            const uint32_t fid = static_cast<uint32_t>(span.u64 >> 32);
            const uint32_t aid = static_cast<uint32_t>(span.u64 & 0xffffffffu);
            const auto& vec = frames.at(fid).locallocs.at(aid);
            if (span.aux1 > vec.size() || span.aux2 > vec.size() - span.aux1)
                fail_il(b, ins, 6, "System.ArgumentOutOfRangeException");
            return std::u16string(vec.data() + span.aux1, span.aux2);
        }
        fail_il(b, ins, 3, "invalid char span view");
    }

    Cell* ref_cell_ptr(const Cell& ref, const DecodedBody& b, const Instruction& ins) {
        if (ref.tag != Tag::Ref) fail_il(b, ins, 3, "expected managed reference");
        if (ref.ref_kind == RefKind::Arg) return &frames.at(ref.aux1).args.at(ref.aux2);
        if (ref.ref_kind == RefKind::Local) return &frames.at(ref.aux1).locals.at(ref.aux2);
        return nullptr;
    }

    LinkedJsonWriter::OptionsData* options_ptr(Cell& target, const DecodedBody& b, const Instruction& ins) {
        if (target.tag == Tag::OptionsVal) return &target.opts;
        if (target.tag == Tag::Ref) {
            if (target.ref_kind == RefKind::RootOptions) return &root_options;
            if (target.ref_kind == RefKind::WriterField &&
                static_cast<FieldId>(target.aux2) == FieldId::W_Options) {
                return &store.writers.at(target.aux1 - 1).options;
            }
            if (auto* cell = ref_cell_ptr(target, b, ins)) {
                if (cell->tag == Tag::OptionsVal || cell->tag == Tag::Empty) {
                    cell->tag = Tag::OptionsVal;
                    return &cell->opts;
                }
            }
        }
        fail_il(b, ins, 3, "invalid JsonWriterOptions receiver");
    }

    uint32_t writer_index_from_ref(const Cell& target, const DecodedBody& b, const Instruction& ins) const {
        if (target.tag == Tag::Writer && target.u64 != 0) return static_cast<uint32_t>(target.u64);
        if (target.tag == Tag::Ref && target.ref_kind == RefKind::WriterField && target.aux1 != 0)
            return target.aux1;
        fail_il(b, ins, 6, "System.NullReferenceException");
    }

    Cell read_field(Cell target, FieldId fid, const DecodedBody& b, const Instruction& ins) {
        switch (fid) {
        case FieldId::W_Output: {
            const auto& w = store.writers.at(writer_index_from_ref(target, b, ins) - 1);
            Cell c; c.tag = Tag::BufferOwner; c.u64 = w.output; return c;
        }
        case FieldId::W_Stream: {
            const auto& w = store.writers.at(writer_index_from_ref(target, b, ins) - 1);
            Cell c; c.tag = Tag::Stream; c.u64 = w.stream; return c;
        }
        case FieldId::W_ArrayBuffer: {
            const auto& w = store.writers.at(writer_index_from_ref(target, b, ins) - 1);
            Cell c; c.tag = Tag::BufferOwner; c.u64 = w.array_buffer; return c;
        }
        case FieldId::W_BytesPending:
            return Cell::i32(static_cast<uint32_t>(store.writers.at(writer_index_from_ref(target, b, ins) - 1).bytes_pending));
        case FieldId::W_BytesCommitted:
            return Cell::i64(static_cast<uint64_t>(store.writers.at(writer_index_from_ref(target, b, ins) - 1).bytes_committed));
        case FieldId::W_Options:
            return Cell::options(store.writers.at(writer_index_from_ref(target, b, ins) - 1).options);
        case FieldId::W_CurrentDepth:
            return Cell::i32(static_cast<uint32_t>(store.writers.at(writer_index_from_ref(target, b, ins) - 1).current_depth));
        case FieldId::W_Memory: {
            const auto& w = store.writers.at(writer_index_from_ref(target, b, ins) - 1);
            Cell c; c.tag = Tag::ByteMemory; c.u64 = w.memory_array;
            c.aux1 = w.memory_offset; c.aux2 = w.memory_length; return c;
        }
        case FieldId::W_TokenType:
            return Cell::i32(static_cast<uint32_t>(store.writers.at(writer_index_from_ref(target, b, ins) - 1).token_type));
        case FieldId::W_IndentByte:
            return Cell::i32(store.writers.at(writer_index_from_ref(target, b, ins) - 1).indent_byte);
        case FieldId::W_IndentLength:
            return Cell::i32(static_cast<uint32_t>(store.writers.at(writer_index_from_ref(target, b, ins) - 1).indent_length));
        case FieldId::W_NewLineLength:
            return Cell::i32(static_cast<uint32_t>(store.writers.at(writer_index_from_ref(target, b, ins) - 1).newline_length));
        case FieldId::W_Enclosing:
            return Cell::i32(static_cast<uint32_t>(store.writers.at(writer_index_from_ref(target, b, ins) - 1).enclosing));
        case FieldId::W_CommentAfter:
            return Cell::i32(store.writers.at(writer_index_from_ref(target, b, ins) - 1).comment_after);
        case FieldId::W_PartialLen:
            return Cell::i32(store.writers.at(writer_index_from_ref(target, b, ins) - 1).partial_len);
        case FieldId::O_OptionsMask:
            return Cell::i32(static_cast<uint32_t>(options_ptr(target, b, ins)->options_mask));
        case FieldId::O_MaxDepth:
            return Cell::i32(static_cast<uint32_t>(options_ptr(target, b, ins)->max_depth));
        case FieldId::O_Encoder: {
            Cell c; c.tag = Tag::WebEncoder; c.u64 = options_ptr(target, b, ins)->encoder; return c;
        }
        case FieldId::B_Array: {
            const auto& w = store.writers.at(writer_index_from_ref(target, b, ins) - 1);
            Cell c; c.tag = Tag::IntArray; c.u64 = w.bit_stack_array; return c;
        }
        case FieldId::B_Bits:
            return Cell::i64(store.writers.at(writer_index_from_ref(target, b, ins) - 1).bit_stack_bits);
        case FieldId::B_Depth:
            return Cell::i32(static_cast<uint32_t>(store.writers.at(writer_index_from_ref(target, b, ins) - 1).bit_stack_depth));
        case FieldId::ABW_Buffer: {
            if (!target.u64) fail_il(b, ins, 6, "System.NullReferenceException");
            uint32_t arr = 0, written = 0;
            host.read_buffer_owner(static_cast<uint32_t>(target.u64), arr, written);
            Cell c; c.tag = Tag::ByteArray; c.u64 = arr; return c;
        }
        case FieldId::ABW_Index: {
            if (!target.u64) fail_il(b, ins, 6, "System.NullReferenceException");
            uint32_t arr = 0, written = 0;
            host.read_buffer_owner(static_cast<uint32_t>(target.u64), arr, written);
            return Cell::i32(written);
        }
        default:
            fail_il(b, ins, 3, "unsupported ldfld in JSON writer");
        }
    }

    void write_field(Cell target, FieldId fid, const Cell& val, const DecodedBody& b, const Instruction& ins) {
        switch (fid) {
        case FieldId::W_Output:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).output = static_cast<uint32_t>(val.u64); return;
        case FieldId::W_Stream:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).stream = static_cast<uint32_t>(val.u64); return;
        case FieldId::W_ArrayBuffer:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).array_buffer = static_cast<uint32_t>(val.u64); return;
        case FieldId::W_BytesPending:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).bytes_pending = static_cast<int32_t>(val.u64); return;
        case FieldId::W_BytesCommitted:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).bytes_committed = static_cast<int64_t>(val.u64); return;
        case FieldId::W_Options:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).options = val.opts; return;
        case FieldId::W_CurrentDepth:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).current_depth = static_cast<int32_t>(val.u64); return;
        case FieldId::W_Memory: {
            auto& w = store.writers.at(writer_index_from_ref(target, b, ins) - 1);
            w.memory_array = static_cast<uint32_t>(val.u64);
            w.memory_offset = val.aux1;
            w.memory_length = val.aux2;
            return;
        }
        case FieldId::W_TokenType:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).token_type = static_cast<int32_t>(val.u64); return;
        case FieldId::W_IndentByte:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).indent_byte = static_cast<uint8_t>(val.u64); return;
        case FieldId::W_IndentLength:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).indent_length = static_cast<int32_t>(val.u64); return;
        case FieldId::W_NewLineLength:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).newline_length = static_cast<int32_t>(val.u64); return;
        case FieldId::W_Enclosing:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).enclosing = static_cast<int32_t>(val.u64); return;
        case FieldId::W_CommentAfter:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).comment_after = static_cast<uint8_t>(val.u64 != 0); return;
        case FieldId::W_PartialLen:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).partial_len = static_cast<uint8_t>(val.u64); return;
        case FieldId::O_OptionsMask:
            options_ptr(target, b, ins)->options_mask = static_cast<int32_t>(val.u64);
            if (target.tag == Tag::Ref && target.ref_kind == RefKind::RootOptions) root_options_modified = true;
            return;
        case FieldId::O_MaxDepth:
            options_ptr(target, b, ins)->max_depth = static_cast<int32_t>(val.u64);
            if (target.tag == Tag::Ref && target.ref_kind == RefKind::RootOptions) root_options_modified = true;
            return;
        case FieldId::O_Encoder:
            options_ptr(target, b, ins)->encoder = static_cast<uint32_t>(val.u64);
            if (target.tag == Tag::Ref && target.ref_kind == RefKind::RootOptions) root_options_modified = true;
            return;
        case FieldId::B_Array:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).bit_stack_array = static_cast<uint32_t>(val.u64); return;
        case FieldId::B_Bits:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).bit_stack_bits = val.u64; return;
        case FieldId::B_Depth:
            store.writers.at(writer_index_from_ref(target, b, ins) - 1).bit_stack_depth = static_cast<int32_t>(val.u64); return;
        case FieldId::ABW_Buffer: {
            if (!target.u64) fail_il(b, ins, 6, "System.NullReferenceException");
            uint32_t arr = 0, written = 0;
            host.read_buffer_owner(static_cast<uint32_t>(target.u64), arr, written);
            host.write_buffer_owner(static_cast<uint32_t>(target.u64), static_cast<uint32_t>(val.u64), written);
            return;
        }
        case FieldId::ABW_Index: {
            if (!target.u64) fail_il(b, ins, 6, "System.NullReferenceException");
            uint32_t arr = 0, written = 0;
            host.read_buffer_owner(static_cast<uint32_t>(target.u64), arr, written);
            host.write_buffer_owner(static_cast<uint32_t>(target.u64), arr, static_cast<uint32_t>(val.u64));
            return;
        }
        default:
            fail_il(b, ins, 3, "unsupported stfld in JSON writer");
        }
    }

    std::u16string format_arg(const Cell& arg) const {
        if (arg.tag == Tag::Str) return arg.u64 ? std::u16string(host.strings.text(static_cast<uint32_t>(arg.u64))) : std::u16string();
        if (arg.tag == Tag::BoxObj) {
            if (arg.box_kind == BoxKind::Char) return std::u16string(1, static_cast<char16_t>(arg.u64 & 0xffffu));
            if (arg.box_kind == BoxKind::I32) {
                const auto s = std::to_string(static_cast<int32_t>(arg.u64));
                return std::u16string(s.begin(), s.end());
            }
            if (arg.box_kind == BoxKind::U32) {
                const auto s = std::to_string(static_cast<uint32_t>(arg.u64));
                return std::u16string(s.begin(), s.end());
            }
            if (arg.box_kind == BoxKind::I64) {
                const auto s = format_decimal_i64(static_cast<int64_t>(arg.u64));
                return std::u16string(s.begin(), s.end());
            }
            if (arg.box_kind == BoxKind::U64) {
                const auto s = format_decimal_u64(arg.u64);
                return std::u16string(s.begin(), s.end());
            }
            if (arg.box_kind == BoxKind::JsonTokenType) {
                const auto it = graph.token_type_names.find(static_cast<int32_t>(arg.u64));
                if (it != graph.token_type_names.end()) return it->second;
                const auto s = std::to_string(static_cast<int32_t>(arg.u64));
                return std::u16string(s.begin(), s.end());
            }
            if (arg.box_kind == BoxKind::Str) {
                return arg.u64 ? std::u16string(host.strings.text(static_cast<uint32_t>(arg.u64))) : std::u16string();
            }
        }
        return {};
    }

    uint32_t format_pattern(uint32_t fmt_id, const std::vector<Cell>& items) const {
        const auto pat = fmt_id ? host.strings.text(fmt_id) : std::u16string_view{};
        std::u16string out;
        out.reserve(pat.size() + 32);
        for (size_t i = 0; i < pat.size(); ++i) {
            if (pat[i] == u'{' && i + 1 < pat.size()) {
                if (pat[i + 1] == u'{') { out.push_back(u'{'); ++i; continue; }
                size_t j = i + 1;
                uint32_t idx = 0;
                bool digits = false;
                while (j < pat.size() && pat[j] >= u'0' && pat[j] <= u'9') {
                    digits = true;
                    idx = idx * 10u + static_cast<uint32_t>(pat[j] - u'0');
                    ++j;
                }
                if (digits && j < pat.size() && pat[j] == u'}' && idx < items.size()) {
                    out += format_arg(items[idx]);
                    i = j;
                    continue;
                }
            } else if (pat[i] == u'}' && i + 1 < pat.size() && pat[i + 1] == u'}') {
                out.push_back(u'}');
                ++i;
                continue;
            }
            out.push_back(pat[i]);
        }
        return host.strings.create(out);
    }

    Cell make_exc(const char* type_name, uint32_t msg_id, uint32_t param_id = 0) const {
        Cell c;
        c.tag = Tag::ExceptionObj;
        c.exc_type = type_name;
        c.aux1 = param_id;
        c.aux2 = msg_id;
        return c;
    }

    static std::string format_decimal_i64(int64_t v) {
        char buf[32]{};
        char* end = buf + sizeof(buf);
        char* p = end;
        const bool neg = v < 0;
        uint64_t mag = neg ? (0u - static_cast<uint64_t>(v)) : static_cast<uint64_t>(v);
        do {
            *--p = static_cast<char>('0' + (mag % 10u));
            mag /= 10u;
        } while (mag != 0);
        if (neg) *--p = '-';
        return std::string(p, end);
    }

    static std::string format_decimal_u64(uint64_t mag) {
        char buf[32]{};
        char* end = buf + sizeof(buf);
        char* p = end;
        do {
            *--p = static_cast<char>('0' + (mag % 10u));
            mag /= 10u;
        } while (mag != 0);
        return std::string(p, end);
    }

    static std::u16string format_int_hex_or_dec(int32_t value, std::u16string_view fmt) {
        if (!fmt.empty() && (fmt[0] == u'X' || fmt[0] == u'x')) {
            const char16_t* digits = fmt[0] == u'X' ? u"0123456789ABCDEF" : u"0123456789abcdef";
            uint32_t min_width = 1;
            if (fmt.size() > 1) {
                min_width = 0;
                for (size_t i = 1; i < fmt.size(); ++i) {
                    if (fmt[i] >= u'0' && fmt[i] <= u'9')
                        min_width = min_width * 10u + static_cast<uint32_t>(fmt[i] - u'0');
                }
            }
            uint32_t u = static_cast<uint32_t>(value);
            std::u16string rev;
            do {
                rev.push_back(digits[u & 15u]);
                u >>= 4u;
            } while (u != 0);
            while (rev.size() < min_width) rev.push_back(u'0');
            std::reverse(rev.begin(), rev.end());
            return rev;
        }
        const auto s = std::to_string(value);
        return std::u16string(s.begin(), s.end());
    }

    Cell call_service(const DecodedBody& b, const Instruction& ins, const StepInfo& st,
                      std::vector<Cell>& args) {
        if (host.trace_il && st.service_image && st.service_method) {
            host.trace_il(*b.image, *b.method, ins, *st.service_image, *st.service_method, "service");
        }
        switch (st.service) {
        case ServiceId::ObjectCtor:
            return {};
        case ServiceId::ArgNullThrowIfNull:
            if (args[0].u64 == 0) {
                const uint32_t param = static_cast<uint32_t>(args[1].u64);
                throw LinkedJsonWriter::Failure{
                    {6, b.method->token, ins.il, "System.ArgumentNullException", b.image},
                    param, 0, 0};
            }
            return {};
        case ServiceId::ArgNullCtor1:
            return make_exc("System.ArgumentNullException", 0, static_cast<uint32_t>(args[0].u64));
        case ServiceId::ArgCtor1:
            return make_exc("System.ArgumentException", static_cast<uint32_t>(args[0].u64), 0);
        case ServiceId::ArgCtor2:
            return make_exc("System.ArgumentException", static_cast<uint32_t>(args[0].u64),
                            static_cast<uint32_t>(args[1].u64));
        case ServiceId::ArgOutOfRangeCtor2:
            return make_exc("System.ArgumentOutOfRangeException", static_cast<uint32_t>(args[1].u64),
                            static_cast<uint32_t>(args[0].u64));
        case ServiceId::InvalidOpCtor1:
            return make_exc("System.InvalidOperationException", static_cast<uint32_t>(args[0].u64), 0);
        case ServiceId::ObjDisposedCtor1:
            return make_exc("System.ObjectDisposedException", 0, static_cast<uint32_t>(args[0].u64));
        case ServiceId::OutOfMemCtor1:
            return make_exc("System.OutOfMemoryException", static_cast<uint32_t>(args[0].u64), 0);
        case ServiceId::ExceptionSetSource:
            args[0].aux3 = static_cast<uint32_t>(args[1].u64);
            // Note: Exception::set_Source is called after `dup` in ThrowHelper; write back via return?
            // Wait: in ThrowHelper::GetInvalidOperationException, IL does:
            //   call GetInvalidOperationException -> dup -> ldstr "System.Text.Json.Rethrowable" -> callvirt set_Source -> ret!
            // `dup` copies the Cell by value on the stack, so mutating args[0] wouldn't update the duplicated Cell!
            // We handle `ExceptionSetSource` directly in the caller stack or store exception records in a vector!
            // Returning a marker handled below; see execute_body for ExceptionSetSource!
            return {};
        case ServiceId::EnvironmentGetNewLine:
#ifdef _WIN32
            return Cell::str(host.strings.create(u"\r\n"));
#else
            return Cell::str(host.strings.create(u"\n"));
#endif
        case ServiceId::MathMaxI32: {
            const int32_t a = static_cast<int32_t>(args[0].u64);
            const int32_t c = static_cast<int32_t>(args[1].u64);
            return Cell::i32(static_cast<uint32_t>(a > c ? a : c));
        }
        case ServiceId::StringGetLength: {
            if (!args[0].u64) fail_il(b, ins, 6, "System.NullReferenceException");
            return Cell::i32(static_cast<uint32_t>(host.strings.text(static_cast<uint32_t>(args[0].u64)).size()));
        }
        case ServiceId::StringOpEq:
        case ServiceId::StringOpNeq: {
            const uint32_t a = static_cast<uint32_t>(args[0].u64);
            const uint32_t c = static_cast<uint32_t>(args[1].u64);
            const bool eq = (a == c) || (a && c && host.strings.text(a) == host.strings.text(c));
            return Cell::i32((st.service == ServiceId::StringOpEq) ? (eq ? 1u : 0u) : (eq ? 0u : 1u));
        }
        case ServiceId::StringAsSpan: {
            Cell sp;
            sp.tag = Tag::CharSpan;
            if (args[0].u64) {
                const uint32_t sid = static_cast<uint32_t>(args[0].u64);
                sp.backing = SpanBacking::StringPool;
                sp.u64 = sid;
                sp.aux1 = 0;
                sp.aux2 = static_cast<uint32_t>(host.strings.text(sid).size());
            } else {
                sp.backing = SpanBacking::Empty;
            }
            return sp;
        }
        case ServiceId::StringConcat3: {
            std::u16string res;
            for (int k = 0; k < 3; ++k) {
                if (args[k].u64) res += host.strings.text(static_cast<uint32_t>(args[k].u64));
            }
            return Cell::str(host.strings.create(res));
        }
        case ServiceId::StringFormat1:
            return Cell::str(format_pattern(static_cast<uint32_t>(args[0].u64), {args[1]}));
        case ServiceId::StringFormat2:
            return Cell::str(format_pattern(static_cast<uint32_t>(args[0].u64), {args[1], args[2]}));
        case ServiceId::StringFormatArr: {
            std::vector<Cell> items;
            if (args[1].u64) items = obj_arrays.at(static_cast<size_t>(args[1].u64) - 1);
            return Cell::str(format_pattern(static_cast<uint32_t>(args[0].u64), items));
        }
        case ServiceId::StringJoinSpan:
        case ServiceId::StringJoinArr: {
            const auto sep = args[0].u64 ? host.strings.text(static_cast<uint32_t>(args[0].u64)) : std::u16string_view{};
            std::u16string out;
            if (args[1].u64) {
                const auto& items = obj_arrays.at(static_cast<size_t>(args[1].u64) - 1);
                for (size_t i = 0; i < items.size(); ++i) {
                    if (i) out += sep;
                    out += format_arg(items[i]);
                }
            }
            return Cell::str(host.strings.create(out));
        }
        case ServiceId::ArrayEmptyObj: {
            obj_arrays.emplace_back();
            Cell c; c.tag = Tag::ObjArray; c.u64 = obj_arrays.size(); return c;
        }
        case ServiceId::ArrayEmptyByte: {
            Cell c; c.tag = Tag::ByteArray; c.u64 = host.empty_bytes(); return c;
        }
        case ServiceId::ArrayResizeInt: {
            const int32_t new_size = static_cast<int32_t>(args[1].u64);
            if (new_size < 0) fail_il(b, ins, 6, "System.ArgumentOutOfRangeException");
            if (static_cast<uint32_t>(new_size) > max_array_elements) fail_il(b, ins, 7, "JSON writer BitStack array limit");
            const uint32_t next = new_size ? host.storage.array(new_size) : host.storage.empty_array();
            uint32_t old = 0;
            if (args[0].tag == Tag::Ref && args[0].ref_kind == RefKind::WriterField &&
                static_cast<FieldId>(args[0].aux2) == FieldId::B_Array) {
                auto& w = store.writers.at(args[0].aux1 - 1);
                old = w.bit_stack_array;
                if (old) {
                    const auto old_len = host.storage.length(old);
                    const auto copy_n = std::min(old_len, new_size);
                    for (int32_t k = 0; k < copy_n; ++k)
                        host.storage.set_element(next, k, host.storage.element(old, k));
                }
                w.bit_stack_array = next;
                return {};
            }
            fail_il(b, ins, 3, "invalid Array.Resize<int> target");
        }
        case ServiceId::ArrayResizeByte: {
            const int32_t new_size = static_cast<int32_t>(args[1].u64);
            if (new_size < 0) fail_il(b, ins, 6, "System.ArgumentOutOfRangeException");
            if (static_cast<uint32_t>(new_size) > max_array_elements) fail_il(b, ins, 7, "JSON writer buffer size limit");
            const uint32_t next = new_size ? host.bytes.create(new_size) : host.empty_bytes();
            if (args[0].tag == Tag::Ref && args[0].ref_kind == RefKind::BufferOwnerField &&
                static_cast<FieldId>(args[0].aux2) == FieldId::ABW_Buffer) {
                uint32_t old = 0, written = 0;
                host.read_buffer_owner(args[0].aux1, old, written);
                if (old) {
                    const auto old_len = host.bytes.size(old);
                    const auto copy_n = std::min(old_len, static_cast<uint32_t>(new_size));
                    for (uint32_t k = 0; k < copy_n; ++k) host.bytes.write(next, k, host.bytes.read(old, k));
                }
                host.write_buffer_owner(args[0].aux1, next, written);
                return {};
            }
            fail_il(b, ins, 3, "invalid Array.Resize<byte> target");
        }
        case ServiceId::ArrayPoolCharShared:
            return Cell::i32(1);
        case ServiceId::ArrayPoolCharRent: {
            const int32_t min_len = static_cast<int32_t>(args[1].u64);
            if (min_len < 0) fail_il(b, ins, 6, "System.ArgumentOutOfRangeException");
            if (static_cast<uint32_t>(min_len) > max_array_elements) fail_il(b, ins, 7, "JSON writer char pool limit");
            uint32_t bucket = 0;
            uint32_t size = 16;
            while (size < static_cast<uint32_t>(min_len) && bucket < 20) { size <<= 1; ++bucket; }
            if (min_len == 0) size = 0;
            if (bucket < store.char_pool.size() && !store.char_pool[bucket].empty() && size > 0) {
                const auto id = store.char_pool[bucket].back();
                store.char_pool[bucket].pop_back();
                Cell c; c.tag = Tag::CharArray; c.u64 = id; return c;
            }
            Cell c; c.tag = Tag::CharArray; c.u64 = host.chars.create(static_cast<int32_t>(size)); return c;
        }
        case ServiceId::ArrayPoolCharReturn: {
            const uint32_t id = static_cast<uint32_t>(args[1].u64);
            if (!id) fail_il(b, ins, 6, "System.ArgumentNullException");
            const auto len = host.chars.size(id);
            if (args[2].u64 != 0) {
                for (uint32_t k = 0; k < len; ++k) host.chars.write(id, k, 0);
            }
            if (len >= 16 && (len & (len - 1u)) == 0) {
                uint32_t bucket = 0;
                uint32_t s = 16;
                while (s < len && bucket < 20) { s <<= 1; ++bucket; }
                if (s == len) {
                    if (store.char_pool.size() <= bucket) store.char_pool.resize(bucket + 1);
                    if (store.char_pool[bucket].size() < 16) store.char_pool[bucket].push_back(id);
                }
            }
            return {};
        }
        case ServiceId::StreamCanWrite: {
            if (!args[0].u64) fail_il(b, ins, 6, "System.NullReferenceException");
            return Cell::i32(host.stream_can_write(static_cast<uint32_t>(args[0].u64)) ? 1u : 0u);
        }
        case ServiceId::StreamWriteSpan: {
            if (!args[0].u64) fail_il(b, ins, 6, "System.NullReferenceException");
            const auto& sp = args[1];
            if (sp.aux2 > 0) {
                if (sp.backing != SpanBacking::BytesPool) fail_il(b, ins, 3, "invalid Stream.Write span");
                host.stream_write(static_cast<uint32_t>(args[0].u64),
                                  static_cast<uint32_t>(sp.u64), sp.aux1, sp.aux2);
            }
            return {};
        }
        case ServiceId::StreamFlush: {
            if (!args[0].u64) fail_il(b, ins, 6, "System.NullReferenceException");
            host.stream_flush(static_cast<uint32_t>(args[0].u64));
            return {};
        }
        case ServiceId::MemByteGetLength: {
            const auto& ref = args[0];
            if (ref.tag == Tag::Ref && ref.ref_kind == RefKind::WriterField &&
                static_cast<FieldId>(ref.aux2) == FieldId::W_Memory) {
                return Cell::i32(store.writers.at(ref.aux1 - 1).memory_length);
            }
            if (auto* cell = ref_cell_ptr(ref, b, ins)) return Cell::i32(cell->aux2);
            fail_il(b, ins, 3, "invalid Memory.get_Length receiver");
        }
        case ServiceId::MemByteGetSpan: {
            const auto& ref = args[0];
            Cell sp;
            sp.tag = Tag::ByteSpan;
            if (ref.tag == Tag::Ref && ref.ref_kind == RefKind::WriterField &&
                static_cast<FieldId>(ref.aux2) == FieldId::W_Memory) {
                const auto& w = store.writers.at(ref.aux1 - 1);
                sp.u64 = w.memory_array;
                sp.aux1 = w.memory_offset;
                sp.aux2 = w.memory_length;
                sp.backing = w.memory_array ? SpanBacking::BytesPool : SpanBacking::Empty;
                return sp;
            }
            if (auto* cell = ref_cell_ptr(ref, b, ins)) {
                sp.u64 = cell->u64;
                sp.aux1 = cell->aux1;
                sp.aux2 = cell->aux2;
                sp.backing = cell->u64 ? SpanBacking::BytesPool : SpanBacking::Empty;
                return sp;
            }
            fail_il(b, ins, 3, "invalid Memory.get_Span receiver");
        }
        case ServiceId::MemByteAsMemory2:
        case ServiceId::MemByteAsMemory3: {
            const uint32_t arr = static_cast<uint32_t>(args[0].u64);
            const uint32_t total = arr ? host.bytes.size(arr) : 0u;
            const int32_t start = static_cast<int32_t>(args[1].u64);
            const int32_t len = st.service == ServiceId::MemByteAsMemory2
                ? static_cast<int32_t>(total) - start
                : static_cast<int32_t>(args[2].u64);
            if (start < 0 || len < 0 || static_cast<uint64_t>(start) + static_cast<uint64_t>(len) > total)
                fail_il(b, ins, 6, "System.ArgumentOutOfRangeException");
            Cell m;
            m.tag = Tag::ByteMemory;
            m.u64 = arr;
            m.aux1 = static_cast<uint32_t>(start);
            m.aux2 = static_cast<uint32_t>(len);
            return m;
        }
        case ServiceId::MemByteImplicitRO:
            return args[0];
        case ServiceId::SpanByteAsSpan2:
        case ServiceId::SpanByteAsSpan3: {
            const uint32_t arr = static_cast<uint32_t>(args[0].u64);
            const uint32_t total = arr ? host.bytes.size(arr) : 0u;
            const int32_t start = static_cast<int32_t>(args[1].u64);
            const int32_t len = st.service == ServiceId::SpanByteAsSpan2
                ? static_cast<int32_t>(total) - start
                : static_cast<int32_t>(args[2].u64);
            if (start < 0 || len < 0 || static_cast<uint64_t>(start) + static_cast<uint64_t>(len) > total)
                fail_il(b, ins, 6, "System.ArgumentOutOfRangeException");
            Cell sp;
            sp.tag = Tag::ByteSpan;
            sp.backing = arr ? SpanBacking::BytesPool : SpanBacking::Empty;
            sp.u64 = arr;
            sp.aux1 = static_cast<uint32_t>(start);
            sp.aux2 = static_cast<uint32_t>(len);
            return sp;
        }
        case ServiceId::SpanByteImplicitRO:
            return args[0];
        case ServiceId::SpanByteGetItem:
        case ServiceId::ROSpanByteGetItem: {
            auto* sp = ref_cell_ptr(args[0], b, ins);
            if (!sp) fail_il(b, ins, 3, "invalid byte span receiver");
            const uint32_t idx = static_cast<uint32_t>(args[1].u64);
            if (idx >= sp->aux2) fail_il(b, ins, 6, "System.IndexOutOfRangeException");
            Cell ref;
            ref.tag = Tag::Ref;
            ref.ref_kind = RefKind::SpanByteElem;
            ref.backing = sp->backing;
            ref.u64 = sp->u64;
            ref.aux1 = sp->aux1 + idx;
            ref.aux2 = sp->aux2;
            return ref;
        }
        case ServiceId::SpanByteSlice1:
        case ServiceId::SpanByteSlice2: {
            auto* sp = ref_cell_ptr(args[0], b, ins);
            if (!sp) fail_il(b, ins, 3, "invalid byte span Slice receiver");
            const int32_t start = static_cast<int32_t>(args[1].u64);
            const int32_t len = st.service == ServiceId::SpanByteSlice1
                ? static_cast<int32_t>(sp->aux2) - start
                : static_cast<int32_t>(args[2].u64);
            if (start < 0 || len < 0 || static_cast<uint64_t>(start) + static_cast<uint64_t>(len) > sp->aux2)
                fail_il(b, ins, 6, "System.ArgumentOutOfRangeException");
            Cell out = *sp;
            out.aux1 += static_cast<uint32_t>(start);
            out.aux2 = static_cast<uint32_t>(len);
            return out;
        }
        case ServiceId::SpanByteFill: {
            auto* sp = ref_cell_ptr(args[0], b, ins);
            if (!sp) fail_il(b, ins, 3, "invalid byte span Fill receiver");
            const uint8_t val = static_cast<uint8_t>(args[1].u64);
            for (uint32_t k = 0; k < sp->aux2; ++k) write_byte_span(*sp, k, val, b, ins);
            return {};
        }
        case ServiceId::SpanByteClear: {
            auto* sp = ref_cell_ptr(args[0], b, ins);
            if (!sp) fail_il(b, ins, 3, "invalid byte span Clear receiver");
            for (uint32_t k = 0; k < sp->aux2; ++k) write_byte_span(*sp, k, 0, b, ins);
            return {};
        }
        case ServiceId::ROSpanByteCtorPtr: {
            if (args[0].tag != Tag::Ref || args[0].ref_kind != RefKind::RvaPtr)
                fail_il(b, ins, 3, "ReadOnlySpan<byte>(void*, int) requires RVA static pointer");
            const int32_t len = static_cast<int32_t>(args[1].u64);
            const auto& blob = graph.rva_blobs.at(args[0].aux1);
            if (len < 0 || static_cast<size_t>(len) > blob.size())
                fail_il(b, ins, 6, "System.ArgumentOutOfRangeException");
            Cell sp;
            sp.tag = Tag::ByteSpan;
            sp.backing = SpanBacking::RvaData;
            sp.u64 = args[0].aux1;
            sp.aux1 = 0;
            sp.aux2 = static_cast<uint32_t>(len);
            return sp;
        }
        case ServiceId::ROSpanByteGetLength: {
            auto* sp = ref_cell_ptr(args[0], b, ins);
            if (!sp) fail_il(b, ins, 3, "invalid ReadOnlySpan<byte>.get_Length receiver");
            return Cell::i32(sp->aux2);
        }
        case ServiceId::ROSpanByteCopyTo: {
            auto* src = ref_cell_ptr(args[0], b, ins);
            if (!src) fail_il(b, ins, 3, "invalid ReadOnlySpan<byte>.CopyTo receiver");
            const auto& dst = args[1];
            if (src->aux2 > dst.aux2) fail_il(b, ins, 6, "System.ArgumentException");
            std::vector<uint8_t> tmp(src->aux2);
            for (uint32_t k = 0; k < src->aux2; ++k) tmp[k] = read_byte_span(*src, k, b, ins);
            for (uint32_t k = 0; k < src->aux2; ++k) write_byte_span(dst, k, tmp[k], b, ins);
            return {};
        }
        case ServiceId::SpanCharCtorPtr: {
            if (args[0].tag != Tag::Ref || args[0].ref_kind != RefKind::LocallocPtr)
                fail_il(b, ins, 3, "Span<char>(void*, int) requires localloc buffer");
            const int32_t len = static_cast<int32_t>(args[1].u64);
            const auto& vec = frames.at(args[0].aux1).locallocs.at(args[0].aux2);
            if (len < 0 || static_cast<size_t>(len) > vec.size())
                fail_il(b, ins, 6, "System.ArgumentOutOfRangeException");
            Cell sp;
            sp.tag = Tag::CharSpan;
            sp.backing = SpanBacking::FrameLocalloc;
            sp.u64 = (uint64_t(args[0].aux1) << 32) | uint64_t(args[0].aux2);
            sp.aux1 = 0;
            sp.aux2 = static_cast<uint32_t>(len);
            return sp;
        }
        case ServiceId::SpanCharGetItem:
        case ServiceId::ROSpanCharGetItem: {
            auto* sp = ref_cell_ptr(args[0], b, ins);
            if (!sp) fail_il(b, ins, 3, "invalid char span get_Item receiver");
            const uint32_t idx = static_cast<uint32_t>(args[1].u64);
            if (idx >= sp->aux2) fail_il(b, ins, 6, "System.IndexOutOfRangeException");
            Cell ref;
            ref.tag = Tag::Ref;
            ref.ref_kind = RefKind::SpanCharElem;
            ref.backing = sp->backing;
            ref.u64 = sp->u64;
            ref.aux1 = sp->aux1 + idx;
            ref.aux2 = sp->aux2;
            return ref;
        }
        case ServiceId::SpanCharSlice1:
        case ServiceId::SpanCharSlice2:
        case ServiceId::ROSpanCharSlice1:
        case ServiceId::ROSpanCharSlice2: {
            auto* sp = ref_cell_ptr(args[0], b, ins);
            if (!sp) fail_il(b, ins, 3, "invalid char span Slice receiver");
            const bool one = (st.service == ServiceId::SpanCharSlice1 || st.service == ServiceId::ROSpanCharSlice1);
            const int32_t start = static_cast<int32_t>(args[1].u64);
            const int32_t len = one ? static_cast<int32_t>(sp->aux2) - start : static_cast<int32_t>(args[2].u64);
            if (start < 0 || len < 0 || static_cast<uint64_t>(start) + static_cast<uint64_t>(len) > sp->aux2)
                fail_il(b, ins, 6, "System.ArgumentOutOfRangeException");
            Cell out = *sp;
            out.aux1 += static_cast<uint32_t>(start);
            out.aux2 = static_cast<uint32_t>(len);
            return out;
        }
        case ServiceId::SpanCharImplicitFromArr: {
            Cell sp;
            sp.tag = Tag::CharSpan;
            if (args[0].u64) {
                const uint32_t cid = static_cast<uint32_t>(args[0].u64);
                sp.backing = SpanBacking::CharsPool;
                sp.u64 = cid;
                sp.aux1 = 0;
                sp.aux2 = host.chars.size(cid);
            } else {
                sp.backing = SpanBacking::Empty;
            }
            return sp;
        }
        case ServiceId::SpanCharImplicitToRO:
            return args[0];
        case ServiceId::ROSpanCharGetLength: {
            auto* sp = ref_cell_ptr(args[0], b, ins);
            if (!sp) fail_il(b, ins, 3, "invalid ReadOnlySpan<char>.get_Length receiver");
            return Cell::i32(sp->aux2);
        }
        case ServiceId::ROSpanCharIsEmpty: {
            auto* sp = ref_cell_ptr(args[0], b, ins);
            if (!sp) fail_il(b, ins, 3, "invalid ReadOnlySpan<char>.get_IsEmpty receiver");
            return Cell::i32(sp->aux2 == 0 ? 1u : 0u);
        }
        case ServiceId::ROSpanCharGetPinnable: {
            auto* sp = ref_cell_ptr(args[0], b, ins);
            if (!sp) fail_il(b, ins, 3, "invalid ReadOnlySpan<char>.GetPinnableReference receiver");
            Cell ref;
            ref.tag = Tag::Ref;
            ref.ref_kind = RefKind::CharSpanPin;
            ref.backing = sp->backing;
            ref.u64 = sp->u64;
            ref.aux1 = sp->aux1;
            ref.aux2 = sp->aux2;
            return ref;
        }
        case ServiceId::ROSpanCharCopyTo: {
            auto* src = ref_cell_ptr(args[0], b, ins);
            if (!src) fail_il(b, ins, 3, "invalid ReadOnlySpan<char>.CopyTo receiver");
            const auto& dst = args[1];
            if (src->aux2 > dst.aux2) fail_il(b, ins, 6, "System.ArgumentException");
            std::vector<char16_t> tmp(src->aux2);
            for (uint32_t k = 0; k < src->aux2; ++k) tmp[k] = read_char_span(*src, k, b, ins);
            for (uint32_t k = 0; k < src->aux2; ++k) write_char_span(dst, k, tmp[k], b, ins);
            return {};
        }
        case ServiceId::Utf8FormatterTryFormatI64:
        case ServiceId::Utf8FormatterTryFormatU64: {
            const auto text = st.service == ServiceId::Utf8FormatterTryFormatI64
                ? format_decimal_i64(static_cast<int64_t>(args[0].u64))
                : format_decimal_u64(args[0].u64);
            const auto& dst = args[1];
            auto* out_written = ref_cell_ptr(args[2], b, ins);
            if (!out_written) fail_il(b, ins, 3, "invalid Utf8Formatter bytesWritten ref");
            if (text.size() > dst.aux2) {
                *out_written = Cell::i32(0);
                return Cell::i32(0);
            }
            for (size_t k = 0; k < text.size(); ++k)
                write_byte_span(dst, static_cast<uint32_t>(k), static_cast<uint8_t>(text[k]), b, ins);
            *out_written = Cell::i32(static_cast<uint32_t>(text.size()));
            return Cell::i32(1);
        }
        case ServiceId::Int32TryFormatCharSpan: {
            auto* val_ptr = ref_cell_ptr(args[0], b, ins);
            if (!val_ptr) fail_il(b, ins, 3, "invalid Int32.TryFormat receiver");
            const int32_t val = static_cast<int32_t>(val_ptr->u64);
            const auto& dst = args[1];
            auto* out_written = ref_cell_ptr(args[2], b, ins);
            if (!out_written) fail_il(b, ins, 3, "invalid Int32.TryFormat charsWritten ref");
            const auto fmt = view_char_span(args[3], b, ins);
            const auto formatted = format_int_hex_or_dec(val, fmt);
            if (formatted.size() > dst.aux2) {
                *out_written = Cell::i32(0);
                return Cell::i32(0);
            }
            for (size_t k = 0; k < formatted.size(); ++k)
                write_char_span(dst, static_cast<uint32_t>(k), formatted[k], b, ins);
            *out_written = Cell::i32(static_cast<uint32_t>(formatted.size()));
            return Cell::i32(1);
        }
        case ServiceId::Utf8FromUtf16: {
            const auto src = view_char_span(args[0], b, ins);
            const auto& dst = args[1];
            auto* out_read = ref_cell_ptr(args[2], b, ins);
            auto* out_written = ref_cell_ptr(args[3], b, ins);
            if (!out_read || !out_written) fail_il(b, ins, 3, "invalid Utf8.FromUtf16 out refs");
            const bool replace_invalid = args[4].u64 != 0;
            const bool is_final = args[5].u64 != 0;
            namespace enc = bcl::net10::encoding;
            enc::Encoder encoder(replace_invalid ? enc::Fallback::Replace : enc::Fallback::Strict);
            std::vector<uint8_t> out_buf(dst.aux2);
            const auto conv = encoder.convert(
                src.empty() ? nullptr : src.data(), src.size(),
                out_buf.empty() ? nullptr : out_buf.data(), out_buf.size(), is_final);
            for (size_t k = 0; k < conv.written; ++k)
                write_byte_span(dst, static_cast<uint32_t>(k), out_buf[k], b, ins);
            *out_read = Cell::i32(static_cast<uint32_t>(conv.consumed));
            *out_written = Cell::i32(static_cast<uint32_t>(conv.written));
            if (conv.status == enc::Status::InvalidData) return Cell::i32(3); // InvalidData
            if (conv.status == enc::Status::NoSpace || !conv.completed) {
                if (!is_final && conv.consumed + 1 == src.size() &&
                    src[conv.consumed] >= 0xd800u && src[conv.consumed] <= 0xdbffu)
                    return Cell::i32(2); // NeedMoreData
                return Cell::i32(1); // DestinationTooSmall
            }
            return Cell::i32(0); // Done
        }
        case ServiceId::JsEncoderDefault: {
            Cell c; c.tag = Tag::WebEncoder; c.u64 = host.default_js_encoder(); return c;
        }
        case ServiceId::TextEncoderFindFirst: {
            const uint32_t enc_id = static_cast<uint32_t>(args[0].u64);
            if (!enc_id) fail_il(b, ins, 6, "System.NullReferenceException");
            const auto& ptr_ref = args[1];
            const int32_t len = static_cast<int32_t>(args[2].u64);
            if (len <= 0) return Cell::i32(static_cast<uint32_t>(-1));
            if (ptr_ref.tag != Tag::Ref || ptr_ref.ref_kind != RefKind::CharSpanPin)
                fail_il(b, ins, 3, "invalid FindFirstCharacterToEncode pointer");
            Cell sp;
            sp.tag = Tag::CharSpan;
            sp.backing = ptr_ref.backing;
            sp.u64 = ptr_ref.u64;
            sp.aux1 = ptr_ref.aux1;
            sp.aux2 = static_cast<uint32_t>(len);
            const auto sv = view_char_span(sp, b, ins);
            return Cell::i32(static_cast<uint32_t>(host.encoder_find_first(enc_id, sv)));
        }
        case ServiceId::TextEncoderEncode: {
            const uint32_t enc_id = static_cast<uint32_t>(args[0].u64);
            if (!enc_id) fail_il(b, ins, 6, "System.NullReferenceException");
            const auto src = view_char_span(args[1], b, ins);
            const auto& dst = args[2];
            auto* out_consumed = ref_cell_ptr(args[3], b, ins);
            auto* out_written = ref_cell_ptr(args[4], b, ins);
            if (!out_consumed || !out_written) fail_il(b, ins, 3, "invalid TextEncoder.Encode out refs");
            const bool is_final = args[5].u64 != 0;
            std::u16string out_buf(dst.aux2, 0);
            int32_t consumed = 0, written = 0;
            const int32_t status = host.encoder_encode(enc_id, src, out_buf, consumed, written, is_final);
            for (int32_t k = 0; k < written; ++k)
                write_char_span(dst, static_cast<uint32_t>(k), out_buf[static_cast<size_t>(k)], b, ins);
            *out_consumed = Cell::i32(static_cast<uint32_t>(consumed));
            *out_written = Cell::i32(static_cast<uint32_t>(written));
            return Cell::i32(static_cast<uint32_t>(status));
        }
        case ServiceId::InterpCtor: {
            auto* cell = ref_cell_ptr(args[0], b, ins);
            if (!cell) fail_il(b, ins, 3, "invalid DefaultInterpolatedStringHandler receiver");
            interp_bufs.emplace_back();
            cell->tag = Tag::InterpHandler;
            cell->u64 = interp_bufs.size();
            return {};
        }
        case ServiceId::InterpAppendLit: {
            auto* cell = ref_cell_ptr(args[0], b, ins);
            if (!cell || !cell->u64) fail_il(b, ins, 3, "invalid DefaultInterpolatedStringHandler");
            if (args[1].u64)
                interp_bufs.at(static_cast<size_t>(cell->u64) - 1) +=
                    host.strings.text(static_cast<uint32_t>(args[1].u64));
            return {};
        }
        case ServiceId::InterpAppendFmtI32: {
            auto* cell = ref_cell_ptr(args[0], b, ins);
            if (!cell || !cell->u64) fail_il(b, ins, 3, "invalid DefaultInterpolatedStringHandler");
            const auto fmt = args[2].u64 ? host.strings.text(static_cast<uint32_t>(args[2].u64)) : std::u16string_view{};
            interp_bufs.at(static_cast<size_t>(cell->u64) - 1) +=
                format_int_hex_or_dec(static_cast<int32_t>(args[1].u64), fmt);
            return {};
        }
        case ServiceId::InterpToString: {
            auto* cell = ref_cell_ptr(args[0], b, ins);
            if (!cell || !cell->u64) fail_il(b, ins, 3, "invalid DefaultInterpolatedStringHandler");
            auto& buf = interp_bufs.at(static_cast<size_t>(cell->u64) - 1);
            const uint32_t sid = host.strings.create(buf);
            buf.clear();
            return Cell::str(sid);
        }
        case ServiceId::JsonSRGetResource: {
            const uint32_t key_id = static_cast<uint32_t>(args[0].u64);
            return Cell::str(host.json_resource(*graph.json_mod, key_id));
        }
        case ServiceId::MemorySRGetResource: {
            const uint32_t key_id = static_cast<uint32_t>(args[0].u64);
            const auto text = read_memory_resource(*graph.memory_mod,
                                                   std::u16string(host.strings.text(key_id)));
            return Cell::str(host.strings.create(text));
        }
        case ServiceId::InlineArrayElementRef: {
            auto* cell = ref_cell_ptr(args[0], b, ins);
            if (!cell) fail_il(b, ins, 3, "invalid InlineArrayElementRef receiver");
            if (!cell->u64) {
                obj_arrays.emplace_back();
                cell->tag = Tag::ObjArray;
                cell->u64 = obj_arrays.size();
            }
            const uint32_t idx = static_cast<uint32_t>(args[1].u64);
            auto& vec = obj_arrays.at(static_cast<size_t>(cell->u64) - 1);
            if (vec.size() <= idx) vec.resize(idx + 1);
            Cell ref;
            ref.tag = Tag::Ref;
            ref.ref_kind = RefKind::InlineObjSlot;
            ref.u64 = cell->u64;
            ref.aux1 = idx;
            return ref;
        }
        case ServiceId::InlineArrayAsROSpan: {
            auto* cell = ref_cell_ptr(args[0], b, ins);
            if (!cell) fail_il(b, ins, 3, "invalid InlineArrayAsReadOnlySpan receiver");
            return *cell;
        }
        default:
            fail_il(b, ins, 5, "unsupported service in JSON writer");
        }
    }

    Cell run_body(uint32_t body_idx, std::vector<Cell> args, uint32_t depth,
                  const DecodedBody* caller_body = nullptr, const Instruction* call_site = nullptr) {
        const auto& b = graph.bodies.at(body_idx);
        if (!depth) {
            throw ir::Error{7, b.method->token, 0, "JSON writer recursion depth limit", b.image};
        }
        const bool emit_edge = host.trace_il && caller_body && call_site;
        if (emit_edge) {
            host.trace_il(*caller_body->image, *caller_body->method, *call_site,
                          *b.image, *b.method, "enter");
        }
        const uint32_t frame_id = static_cast<uint32_t>(frames.size());
        frames.emplace_back();
        frames.back().args = std::move(args);
        frames.back().locals.resize(b.local_count);
        for (uint32_t i = 0; i < b.local_count; ++i) {
            frames.back().locals[i].tag = b.local_tags[i];
        }

        // Frames share Runner::exc_records so dup + Exception.set_Source updates the same instance.

        auto finish_frame = [&](bool unwound) {
            frames.pop_back();
            if (emit_edge) {
                host.trace_il(*caller_body->image, *caller_body->method, *call_site,
                              *b.image, *b.method, unwound ? "unwind" : "return");
            }
        };

        std::vector<Cell> stack;
        stack.reserve(b.method->max_stack + 2u);
        size_t pc = 0;

        try {
            while (pc < b.code.size()) {
                if (!budget) fail_il(b, b.code[pc], 7, "JSON writer fuel limit");
                --budget;
                const auto& ins = b.code[pc];
                const auto& st = b.steps[pc];
                if (host.trace_op) host.trace_op(*b.method, ins);

                const auto pop = [&]() -> Cell {
                    auto c = stack.back();
                    stack.pop_back();
                    return c;
                };

                switch (ins.op) {
                case 0x00: ++pc; break;
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0xfe09:
                    stack.push_back(frames[frame_id].args[ins.operand]);
                    ++pc; break;
                case 0x0f: case 0xfe0a: {
                    Cell ref; ref.tag = Tag::Ref; ref.ref_kind = RefKind::Arg;
                    ref.aux1 = frame_id; ref.aux2 = ins.operand;
                    stack.push_back(ref);
                    ++pc; break;
                }
                case 0x10: case 0xfe0b:
                    frames[frame_id].args[ins.operand] = pop();
                    ++pc; break;
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0xfe0c:
                    stack.push_back(frames[frame_id].locals[ins.operand]);
                    ++pc; break;
                case 0x12: case 0xfe0d: {
                    Cell ref; ref.tag = Tag::Ref; ref.ref_kind = RefKind::Local;
                    ref.aux1 = frame_id; ref.aux2 = ins.operand;
                    stack.push_back(ref);
                    ++pc; break;
                }
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: case 0xfe0e:
                    frames[frame_id].locals[ins.operand] = pop();
                    ++pc; break;
                case 0x14:
                    stack.push_back(Cell::null_ref());
                    ++pc; break;
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
                case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                    stack.push_back(Cell::i32(ins.operand));
                    ++pc; break;
                case 0x21:
                    stack.push_back(Cell::i64(ins.wide));
                    ++pc; break;
                case 0x25:
                    stack.push_back(stack.back());
                    ++pc; break;
                case 0x26:
                    stack.pop_back();
                    ++pc; break;
                case 0x72:
                    stack.push_back(Cell::str(host.strings.create(st.literal)));
                    ++pc; break;
                case 0x2a: {
                    Cell ret = b.returns_value ? pop() : Cell{};
                    finish_frame(false);
                    return ret;
                }
                case 0x7a: {
                    Cell ex = pop();
                    if (ex.tag == Tag::ExceptionObj && ex.u64 != 0 && ex.u64 <= exc_records.size()) {
                        ex = exc_records[static_cast<size_t>(ex.u64) - 1];
                    }
                    if (ex.tag != Tag::ExceptionObj || !ex.exc_type)
                        fail_il(b, ins, 6, "System.NullReferenceException");
                    throw LinkedJsonWriter::Failure{
                        {6, b.method->token, ins.il, ex.exc_type, b.image},
                        ex.aux1, ex.aux2, ex.aux3};
                }
                case 0x28: case 0x6f: case 0x73: {
                    std::vector<Cell> cargs(st.call_pop);
                    for (uint32_t k = st.call_pop; k > 0; --k) cargs[k - 1] = pop();
                    Cell res;
                    if (st.target_body != UINT32_MAX) {
                        if (ins.op == 0x73) {
                            // newobj ArrayBufferWriter<byte>() inside Utf8JsonWriter..ctor(Stream)!
                            const auto& tb = graph.bodies.at(st.target_body);
                            if (!tb.is_memory) fail_il(b, ins, 3, "unexpected internal newobj");
                            const uint32_t buf_id = host.new_buffer_owner();
                            Cell self; self.tag = Tag::BufferOwner; self.u64 = buf_id;
                            cargs.insert(cargs.begin(), self);
                            run_body(st.target_body, std::move(cargs), depth - 1, &b, &ins);
                            res = self;
                        } else {
                            if (ins.op == 0x6f && graph.bodies.at(st.target_body).has_this &&
                                !cargs.empty() && cargs[0].tag != Tag::Ref && cargs[0].u64 == 0) {
                                fail_il(b, ins, 6, "System.NullReferenceException");
                            }
                            res = run_body(st.target_body, std::move(cargs), depth - 1, &b, &ins);
                        }
                    } else if (st.service == ServiceId::ExceptionSetSource) {
                        if (host.trace_il && st.service_image && st.service_method) {
                            host.trace_il(*b.image, *b.method, ins, *st.service_image, *st.service_method, "service");
                        }
                        if (cargs[0].tag == Tag::ExceptionObj) {
                            const uint32_t src_id = static_cast<uint32_t>(cargs[1].u64);
                            if (cargs[0].u64 != 0 && cargs[0].u64 <= exc_records.size()) {
                                exc_records[static_cast<size_t>(cargs[0].u64) - 1].aux3 = src_id;
                            } else if (!stack.empty() && stack.back().tag == Tag::ExceptionObj) {
                                stack.back().aux3 = src_id;
                            }
                        }
                    } else {
                        res = call_service(b, ins, st, cargs);
                        if (res.tag == Tag::ExceptionObj) {
                            exc_records.push_back(res);
                            res.u64 = exc_records.size();
                        }
                    }
                    if (st.call_push) stack.push_back(res);
                    ++pc; break;
                }
                case 0x2b: case 0x38: pc = ins.target; break;
                case 0x2c: case 0x39: {
                    const auto v = pop();
                    pc = (v.u64 == 0) ? ins.target : (pc + 1);
                    break;
                }
                case 0x2d: case 0x3a: {
                    const auto v = pop();
                    pc = (v.u64 != 0) ? ins.target : (pc + 1);
                    break;
                }
                case 0x2e: case 0x3b:
                case 0x2f: case 0x3c:
                case 0x30: case 0x3d:
                case 0x31: case 0x3e:
                case 0x32: case 0x3f:
                case 0x33: case 0x40:
                case 0x34: case 0x41:
                case 0x35: case 0x42:
                case 0x36: case 0x43:
                case 0x37: case 0x44: {
                    const auto rhs = pop();
                    const auto lhs = pop();
                    const bool wide = (lhs.tag == Tag::I64 || rhs.tag == Tag::I64);
                    bool take = false;
                    const uint32_t norm = ins.op >= 0x3b ? (ins.op - 0x0du) : ins.op;
                    if (wide) {
                        const int64_t a = static_cast<int64_t>(lhs.u64), c = static_cast<int64_t>(rhs.u64);
                        const uint64_t ua = lhs.u64, uc = rhs.u64;
                        switch (norm) {
                        case 0x2e: take = a == c; break;
                        case 0x2f: take = a >= c; break;
                        case 0x30: take = a > c; break;
                        case 0x31: take = a <= c; break;
                        case 0x32: take = a < c; break;
                        case 0x33: take = ua != uc; break;
                        case 0x34: take = ua >= uc; break;
                        case 0x35: take = ua > uc; break;
                        case 0x36: take = ua <= uc; break;
                        case 0x37: take = ua < uc; break;
                        default: break;
                        }
                    } else {
                        const int32_t a = static_cast<int32_t>(lhs.u64), c = static_cast<int32_t>(rhs.u64);
                        const uint32_t ua = static_cast<uint32_t>(lhs.u64), uc = static_cast<uint32_t>(rhs.u64);
                        switch (norm) {
                        case 0x2e: take = ua == uc; break;
                        case 0x2f: take = a >= c; break;
                        case 0x30: take = a > c; break;
                        case 0x31: take = a <= c; break;
                        case 0x32: take = a < c; break;
                        case 0x33: take = ua != uc; break;
                        case 0x34: take = ua >= uc; break;
                        case 0x35: take = ua > uc; break;
                        case 0x36: take = ua <= uc; break;
                        case 0x37: take = ua < uc; break;
                        default: break;
                        }
                    }
                    pc = take ? ins.target : (pc + 1);
                    break;
                }
                case 0x45: {
                    const uint32_t idx = static_cast<uint32_t>(pop().u64);
                    pc = idx < ins.targets.size() ? ins.targets[idx] : (pc + 1);
                    break;
                }
                case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x50: {
                    const auto ref = pop();
                    if (ref.tag != Tag::Ref) fail_il(b, ins, 3, "invalid ldind address");
                    if (ref.ref_kind == RefKind::SpanByteElem) {
                        Cell sp; sp.backing = ref.backing; sp.u64 = ref.u64; sp.aux1 = 0; sp.aux2 = ref.aux1 + 1;
                        const uint8_t v = read_byte_span(sp, ref.aux1, b, ins);
                        stack.push_back(Cell::i32(ins.op == 0x46 ? static_cast<uint32_t>(static_cast<int8_t>(v)) : uint32_t(v)));
                    } else if (ref.ref_kind == RefKind::SpanCharElem) {
                        Cell sp; sp.backing = ref.backing; sp.u64 = ref.u64; sp.aux1 = 0; sp.aux2 = ref.aux1 + 1;
                        const uint16_t v = read_char_span(sp, ref.aux1, b, ins);
                        stack.push_back(Cell::i32(ins.op == 0x48 ? static_cast<uint32_t>(static_cast<int16_t>(v)) : uint32_t(v)));
                    } else if (auto* cell = ref_cell_ptr(ref, b, ins)) {
                        stack.push_back(*cell);
                    } else {
                        fail_il(b, ins, 3, "unsupported ldind target");
                    }
                    ++pc; break;
                }
                case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: {
                    const auto val = pop();
                    const auto ref = pop();
                    if (ref.tag != Tag::Ref) fail_il(b, ins, 3, "invalid stind address");
                    if (ref.ref_kind == RefKind::SpanByteElem) {
                        Cell sp; sp.backing = ref.backing; sp.u64 = ref.u64; sp.aux1 = 0; sp.aux2 = ref.aux1 + 1;
                        write_byte_span(sp, ref.aux1, static_cast<uint8_t>(val.u64), b, ins);
                    } else if (ref.ref_kind == RefKind::SpanCharElem) {
                        Cell sp; sp.backing = ref.backing; sp.u64 = ref.u64; sp.aux1 = 0; sp.aux2 = ref.aux1 + 1;
                        write_char_span(sp, ref.aux1, static_cast<char16_t>(val.u64), b, ins);
                    } else if (ref.ref_kind == RefKind::InlineObjSlot) {
                        obj_arrays.at(static_cast<size_t>(ref.u64) - 1).at(ref.aux1) = val;
                    } else if (auto* cell = ref_cell_ptr(ref, b, ins)) {
                        *cell = val;
                    } else {
                        fail_il(b, ins, 3, "unsupported stind target");
                    }
                    ++pc; break;
                }
                case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e:
                case 0x5f: case 0x60: case 0x61: {
                    const auto rhs = pop();
                    const auto lhs = pop();
                    const bool wide = (lhs.tag == Tag::I64 || rhs.tag == Tag::I64);
                    if (wide) {
                        const uint64_t a = lhs.u64, c = rhs.u64;
                        uint64_t r = 0;
                        switch (ins.op) {
                        case 0x58: r = a + c; break;
                        case 0x59: r = a - c; break;
                        case 0x5a: r = a * c; break;
                        case 0x5b: {
                            const int64_t sa = static_cast<int64_t>(a), sc = static_cast<int64_t>(c);
                            if (sc == 0) fail_il(b, ins, 6, "System.DivideByZeroException");
                            if (sa == (std::numeric_limits<int64_t>::min)() && sc == -1)
                                fail_il(b, ins, 6, "System.OverflowException");
                            r = static_cast<uint64_t>(sa / sc);
                            break;
                        }
                        case 0x5c:
                            if (c == 0) fail_il(b, ins, 6, "System.DivideByZeroException");
                            r = a / c; break;
                        case 0x5d: {
                            const int64_t sa = static_cast<int64_t>(a), sc = static_cast<int64_t>(c);
                            if (sc == 0) fail_il(b, ins, 6, "System.DivideByZeroException");
                            if (sa == (std::numeric_limits<int64_t>::min)() && sc == -1)
                                fail_il(b, ins, 6, "System.OverflowException");
                            r = static_cast<uint64_t>(sa % sc);
                            break;
                        }
                        case 0x5e:
                            if (c == 0) fail_il(b, ins, 6, "System.DivideByZeroException");
                            r = a % c; break;
                        case 0x5f: r = a & c; break;
                        case 0x60: r = a | c; break;
                        case 0x61: r = a ^ c; break;
                        default: break;
                        }
                        stack.push_back(Cell::i64(r));
                    } else {
                        const uint32_t a = static_cast<uint32_t>(lhs.u64), c = static_cast<uint32_t>(rhs.u64);
                        uint32_t r = 0;
                        switch (ins.op) {
                        case 0x58: r = a + c; break;
                        case 0x59: r = a - c; break;
                        case 0x5a: r = a * c; break;
                        case 0x5b: {
                            const int32_t sa = static_cast<int32_t>(a), sc = static_cast<int32_t>(c);
                            if (sc == 0) fail_il(b, ins, 6, "System.DivideByZeroException");
                            if (sa == (std::numeric_limits<int32_t>::min)() && sc == -1)
                                fail_il(b, ins, 6, "System.OverflowException");
                            r = static_cast<uint32_t>(sa / sc);
                            break;
                        }
                        case 0x5c:
                            if (c == 0) fail_il(b, ins, 6, "System.DivideByZeroException");
                            r = a / c; break;
                        case 0x5d: {
                            const int32_t sa = static_cast<int32_t>(a), sc = static_cast<int32_t>(c);
                            if (sc == 0) fail_il(b, ins, 6, "System.DivideByZeroException");
                            if (sa == (std::numeric_limits<int32_t>::min)() && sc == -1)
                                fail_il(b, ins, 6, "System.OverflowException");
                            r = static_cast<uint32_t>(sa % sc);
                            break;
                        }
                        case 0x5e:
                            if (c == 0) fail_il(b, ins, 6, "System.DivideByZeroException");
                            r = a % c; break;
                        case 0x5f: r = a & c; break;
                        case 0x60: r = a | c; break;
                        case 0x61: r = a ^ c; break;
                        default: break;
                        }
                        stack.push_back(Cell::i32(r));
                    }
                    ++pc; break;
                }
                case 0x62: case 0x63: case 0x64: {
                    const uint32_t shift = static_cast<uint32_t>(pop().u64);
                    const auto lhs = pop();
                    if (lhs.tag == Tag::I64) {
                        const uint32_t s = shift & 63u;
                        uint64_t r = 0;
                        if (ins.op == 0x62) r = lhs.u64 << s;
                        else if (ins.op == 0x63) r = static_cast<uint64_t>(static_cast<int64_t>(lhs.u64) >> s);
                        else r = lhs.u64 >> s;
                        stack.push_back(Cell::i64(r));
                    } else {
                        const uint32_t s = shift & 31u;
                        const uint32_t a = static_cast<uint32_t>(lhs.u64);
                        uint32_t r = 0;
                        if (ins.op == 0x62) r = a << s;
                        else if (ins.op == 0x63) r = static_cast<uint32_t>(static_cast<int32_t>(a) >> s);
                        else r = a >> s;
                        stack.push_back(Cell::i32(r));
                    }
                    ++pc; break;
                }
                case 0x65: {
                    const auto v = pop();
                    if (v.tag == Tag::I64) stack.push_back(Cell::i64(0u - v.u64));
                    else stack.push_back(Cell::i32(0u - static_cast<uint32_t>(v.u64)));
                    ++pc; break;
                }
                case 0x66: {
                    const auto v = pop();
                    if (v.tag == Tag::I64) stack.push_back(Cell::i64(~v.u64));
                    else stack.push_back(Cell::i32(~static_cast<uint32_t>(v.u64)));
                    ++pc; break;
                }
                case 0x67: stack.push_back(Cell::i32(static_cast<uint32_t>(static_cast<int8_t>(pop().u64)))); ++pc; break;
                case 0x68: stack.push_back(Cell::i32(static_cast<uint32_t>(static_cast<int16_t>(pop().u64)))); ++pc; break;
                case 0x69: stack.push_back(Cell::i32(static_cast<uint32_t>(pop().u64))); ++pc; break;
                case 0x6a: {
                    const auto v = pop();
                    const int64_t ext = v.tag == Tag::I64 ? static_cast<int64_t>(v.u64)
                                                          : static_cast<int64_t>(static_cast<int32_t>(v.u64));
                    stack.push_back(Cell::i64(static_cast<uint64_t>(ext)));
                    ++pc; break;
                }
                case 0x6d: stack.push_back(Cell::i32(static_cast<uint32_t>(pop().u64))); ++pc; break;
                case 0x6e: {
                    const auto v = pop();
                    stack.push_back(Cell::i64(v.tag == Tag::I64 ? v.u64 : uint64_t(static_cast<uint32_t>(v.u64))));
                    ++pc; break;
                }
                case 0xd1: stack.push_back(Cell::i32(static_cast<uint32_t>(pop().u64 & 0xffffu))); ++pc; break;
                case 0xd2: stack.push_back(Cell::i32(static_cast<uint32_t>(pop().u64 & 0xffu))); ++pc; break;
                case 0xd3: case 0xe0: {
                    const auto v = pop();
                    if (v.tag == Tag::Ref) stack.push_back(v);
                    else if (v.tag == Tag::I64) stack.push_back(v);
                    else stack.push_back(Cell::i32(static_cast<uint32_t>(v.u64)));
                    ++pc; break;
                }
                case 0x7b: {
                    const auto obj = pop();
                    stack.push_back(read_field(obj, st.field, b, ins));
                    ++pc; break;
                }
                case 0x7c: {
                    const auto obj = pop();
                    Cell ref;
                    ref.tag = Tag::Ref;
                    if (st.field == FieldId::ABW_Buffer) {
                        if (!obj.u64) fail_il(b, ins, 6, "System.NullReferenceException");
                        ref.ref_kind = RefKind::BufferOwnerField;
                        ref.aux1 = static_cast<uint32_t>(obj.u64);
                        ref.aux2 = static_cast<uint32_t>(st.field);
                    } else {
                        ref.ref_kind = RefKind::WriterField;
                        ref.aux1 = writer_index_from_ref(obj, b, ins);
                        ref.aux2 = static_cast<uint32_t>(st.field);
                    }
                    stack.push_back(ref);
                    ++pc; break;
                }
                case 0x7d: {
                    const auto val = pop();
                    const auto obj = pop();
                    write_field(obj, st.field, val, b, ins);
                    ++pc; break;
                }
                case 0x7e: {
                    if (st.field == FieldId::SR_UsingResourceKeys) {
                        stack.push_back(Cell::i32(0));
                    } else if (st.field == FieldId::O_AlternateNewLine) {
                        if (!store.cctor_done) {
                            store.cctor_done = true;
                            if (graph.options_cctor_body != UINT32_MAX) {
                                run_body(graph.options_cctor_body, {}, depth - 1, &b, &ins);
                            }
                        }
                        stack.push_back(Cell::str(host.strings.create(store.alternate_newline)));
                    } else {
                        fail_il(b, ins, 3, "unsupported ldsfld in JSON writer");
                    }
                    ++pc; break;
                }
                case 0x7f: {
                    if (st.field != FieldId::RvaData || st.rva_index == UINT32_MAX)
                        fail_il(b, ins, 3, "unsupported ldsflda in JSON writer");
                    Cell ref;
                    ref.tag = Tag::Ref;
                    ref.ref_kind = RefKind::RvaPtr;
                    ref.aux1 = st.rva_index;
                    stack.push_back(ref);
                    ++pc; break;
                }
                case 0x80: {
                    const auto val = pop();
                    if (st.field == FieldId::O_AlternateNewLine) {
                        store.alternate_newline = val.u64
                            ? std::u16string(host.strings.text(static_cast<uint32_t>(val.u64)))
                            : std::u16string();
                    } else {
                        fail_il(b, ins, 3, "unsupported stsfld in JSON writer");
                    }
                    ++pc; break;
                }
                case 0x8c: {
                    const auto v = pop();
                    Cell boxed;
                    boxed.tag = Tag::BoxObj;
                    boxed.box_kind = st.box_kind;
                    boxed.u64 = v.u64;
                    stack.push_back(boxed);
                    ++pc; break;
                }
                case 0x8d: {
                    const int32_t len = static_cast<int32_t>(pop().u64);
                    if (len < 0) fail_il(b, ins, 6, "System.OverflowException");
                    if (static_cast<uint32_t>(len) > max_array_elements)
                        fail_il(b, ins, 7, "JSON writer newarr limit");
                    Cell arr;
                    if (st.newarr_kind == NewArrKind::Int32) {
                        arr.tag = Tag::IntArray;
                        arr.u64 = len ? host.storage.array(len) : host.storage.empty_array();
                    } else if (st.newarr_kind == NewArrKind::Byte) {
                        arr.tag = Tag::ByteArray;
                        arr.u64 = len ? host.bytes.create(len) : host.empty_bytes();
                    } else {
                        fail_il(b, ins, 3, "unsupported newarr kind");
                    }
                    stack.push_back(arr);
                    ++pc; break;
                }
                case 0x8e: {
                    const auto arr = pop();
                    if (!arr.u64) fail_il(b, ins, 6, "System.NullReferenceException");
                    if (arr.tag == Tag::IntArray) {
                        stack.push_back(Cell::i32(static_cast<uint32_t>(host.storage.length(static_cast<uint32_t>(arr.u64)))));
                    } else if (arr.tag == Tag::ByteArray) {
                        stack.push_back(Cell::i32(host.bytes.size(static_cast<uint32_t>(arr.u64))));
                    } else if (arr.tag == Tag::CharArray) {
                        stack.push_back(Cell::i32(host.chars.size(static_cast<uint32_t>(arr.u64))));
                    } else {
                        fail_il(b, ins, 3, "unsupported ldlen array kind");
                    }
                    ++pc; break;
                }
                case 0x94: {
                    const int32_t idx = static_cast<int32_t>(pop().u64);
                    const auto arr = pop();
                    if (!arr.u64) fail_il(b, ins, 6, "System.NullReferenceException");
                    if (arr.tag != Tag::IntArray) fail_il(b, ins, 3, "ldelem.i4 requires int[]");
                    const uint32_t id = static_cast<uint32_t>(arr.u64);
                    if (idx < 0 || idx >= host.storage.length(id))
                        fail_il(b, ins, 6, "System.IndexOutOfRangeException");
                    stack.push_back(Cell::i32(static_cast<uint32_t>(host.storage.element(id, idx))));
                    ++pc; break;
                }
                case 0x9e: {
                    const int32_t val = static_cast<int32_t>(pop().u64);
                    const int32_t idx = static_cast<int32_t>(pop().u64);
                    const auto arr = pop();
                    if (!arr.u64) fail_il(b, ins, 6, "System.NullReferenceException");
                    if (arr.tag != Tag::IntArray) fail_il(b, ins, 3, "stelem.i4 requires int[]");
                    const uint32_t id = static_cast<uint32_t>(arr.u64);
                    if (idx < 0 || idx >= host.storage.length(id))
                        fail_il(b, ins, 6, "System.IndexOutOfRangeException");
                    host.storage.set_element(id, idx, val);
                    ++pc; break;
                }
                case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: {
                    const auto rhs = pop();
                    const auto lhs = pop();
                    const bool wide = (lhs.tag == Tag::I64 || rhs.tag == Tag::I64);
                    bool res = false;
                    if (wide) {
                        const int64_t a = static_cast<int64_t>(lhs.u64), c = static_cast<int64_t>(rhs.u64);
                        const uint64_t ua = lhs.u64, uc = rhs.u64;
                        if (ins.op == 0xfe01) res = ua == uc;
                        else if (ins.op == 0xfe02) res = a > c;
                        else if (ins.op == 0xfe03) res = ua > uc;
                        else if (ins.op == 0xfe04) res = a < c;
                        else res = ua < uc;
                    } else {
                        const int32_t a = static_cast<int32_t>(lhs.u64), c = static_cast<int32_t>(rhs.u64);
                        const uint32_t ua = static_cast<uint32_t>(lhs.u64), uc = static_cast<uint32_t>(rhs.u64);
                        if (ins.op == 0xfe01) res = ua == uc;
                        else if (ins.op == 0xfe02) res = a > c;
                        else if (ins.op == 0xfe03) res = ua > uc;
                        else if (ins.op == 0xfe04) res = a < c;
                        else res = ua < uc;
                    }
                    stack.push_back(Cell::i32(res ? 1u : 0u));
                    ++pc; break;
                }
                case 0xfe0f: {
                    const uint32_t nbytes = static_cast<uint32_t>(pop().u64);
                    if (nbytes > max_localloc_bytes || (nbytes & 1u) != 0)
                        fail_il(b, ins, 7, "JSON writer localloc limit");
                    const uint32_t aid = static_cast<uint32_t>(frames[frame_id].locallocs.size());
                    frames[frame_id].locallocs.emplace_back(nbytes / 2u, char16_t{0});
                    Cell ref;
                    ref.tag = Tag::Ref;
                    ref.ref_kind = RefKind::LocallocPtr;
                    ref.aux1 = frame_id;
                    ref.aux2 = aid;
                    stack.push_back(ref);
                    ++pc; break;
                }
                case 0xfe15: {
                    const auto ref = pop();
                    if (st.init_kind == InitKind::MemoryByte) {
                        if (ref.tag == Tag::Ref && ref.ref_kind == RefKind::WriterField &&
                            static_cast<FieldId>(ref.aux2) == FieldId::W_Memory) {
                            auto& w = store.writers.at(ref.aux1 - 1);
                            w.memory_array = 0; w.memory_offset = 0; w.memory_length = 0;
                        } else if (auto* cell = ref_cell_ptr(ref, b, ins)) {
                            *cell = Cell{}; cell->tag = Tag::ByteMemory;
                        } else fail_il(b, ins, 3, "invalid initobj Memory<byte>");
                    } else if (st.init_kind == InitKind::BitStack) {
                        if (ref.tag == Tag::Ref && ref.ref_kind == RefKind::WriterField &&
                            static_cast<FieldId>(ref.aux2) == FieldId::W_BitStack) {
                            auto& w = store.writers.at(ref.aux1 - 1);
                            w.bit_stack_array = 0; w.bit_stack_bits = 0; w.bit_stack_depth = 0;
                        } else fail_il(b, ins, 3, "invalid initobj BitStack");
                    } else if (st.init_kind == InitKind::Inline3Byte) {
                        if (ref.tag == Tag::Ref && ref.ref_kind == RefKind::WriterField &&
                            static_cast<FieldId>(ref.aux2) == FieldId::W_PartialData) {
                            auto& w = store.writers.at(ref.aux1 - 1);
                            w.partial_data[0] = 0; w.partial_data[1] = 0; w.partial_data[2] = 0;
                        } else fail_il(b, ins, 3, "invalid initobj Inline3ByteArray");
                    } else if (st.init_kind == InitKind::StandardFormat) {
                        if (auto* cell = ref_cell_ptr(ref, b, ins)) {
                            *cell = Cell{}; cell->tag = Tag::StdFormat;
                        } else fail_il(b, ins, 3, "invalid initobj StandardFormat");
                    } else if (st.init_kind == InitKind::InlineObjArray) {
                        if (auto* cell = ref_cell_ptr(ref, b, ins)) {
                            *cell = Cell{}; cell->tag = Tag::ObjArray;
                        } else fail_il(b, ins, 3, "invalid initobj InlineArray");
                    } else {
                        fail_il(b, ins, 3, "unsupported initobj target");
                    }
                    ++pc; break;
                }
                default:
                    fail_il(b, ins, 5, "unsupported opcode during JSON writer execution");
                }
            }
            fail_il(b, b.code.back(), 3, "JSON writer method fell through");
        } catch (...) {
            finish_frame(true);
            throw;
        }
    }
};

}  // namespace json_writer_il

struct LinkedJsonWriter::Graph {
    std::shared_ptr<const json_writer_il::GraphData> data;
};

bool LinkedJsonWriter::candidate_ref(const Module& source, uint32_t token) {
    const auto row = token & json_writer_il::rid_mask;
    if ((token >> 24) != 10 || !row || row > source.tables.count(10)) return false;
    const auto parent = source.tables.get(10, row, 0);
    if ((parent & 7u) != 1u) return false;
    const auto owner = json_write::identity(source, parent >> 3);
    return owner == json_write::writer || owner == json_write::options;
}

bool LinkedJsonWriter::match_call(const Module& caller, uint32_t member_token,
                                  const Module& json, Call& out_call,
                                  uint32_t& out_method_def, bool& out_is_options, bool& out_is_ctor) {
    using namespace json_writer_il;
    const auto row = member_token & rid_mask;
    if ((member_token >> 24) != 10 || !row || row > caller.tables.count(10)) return false;
    const auto parent = caller.tables.get(10, row, 0);
    if ((parent & 7u) != 1u) return false;
    const auto owner = json_write::identity(caller, parent >> 3);
    if (owner != json_write::writer && owner != json_write::options) return false;

    const auto name = caller.tables.string(caller.tables.get(10, row, 1));
    const auto sig_blob = caller.tables.blob(caller.tables.get(10, row, 2));
    Shape s(caller, sig_blob);

    const auto find_json_def = [&](std::string_view type_name, std::string_view sig_key) -> uint32_t {
        const auto& m = find_method(json, "System.Text.Json", type_name, name, sig_key);
        return m.token;
    };

    if (owner == json_write::options) {
        out_is_options = true;
        out_is_ctor = false;
        const auto save_opt = [&](Type ret, std::vector<Type> params, std::string_view sig_key) {
            out_method_def = find_json_def("JsonWriterOptions", sig_key);
            out_call = {{ret, std::move(params), true}, json_write::options, member_token,
                        Builtin::LinkedJsonWriter, 0};
            return true;
        };
        if (name == "get_Indented" && s.end({0x20, 0, 2})) return save_opt({Kind::I32}, {}, "I:bool()");
        if (name == "set_Indented" && s.end({0x20, 1, 1, 2})) return save_opt({}, {{Kind::I32}}, "I:void(bool)");
        if (name == "get_SkipValidation" && s.end({0x20, 0, 2})) return save_opt({Kind::I32}, {}, "I:bool()");
        if (name == "set_SkipValidation" && s.end({0x20, 1, 1, 2})) return save_opt({}, {{Kind::I32}}, "I:void(bool)");
        if (name == "get_IndentCharacter" && s.end({0x20, 0, 3})) return save_opt({Kind::I32}, {}, "I:char()");
        if (name == "set_IndentCharacter" && s.end({0x20, 1, 1, 3})) return save_opt({}, {{Kind::I32}}, "I:void(char)");
        if (name == "get_IndentSize" && s.end({0x20, 0, 8})) return save_opt({Kind::I32}, {}, "I:i4()");
        if (name == "set_IndentSize" && s.end({0x20, 1, 1, 8})) return save_opt({}, {{Kind::I32}}, "I:void(i4)");
        if (name == "get_MaxDepth" && s.end({0x20, 0, 8})) return save_opt({Kind::I32}, {}, "I:i4()");
        if (name == "set_MaxDepth" && s.end({0x20, 1, 1, 8})) return save_opt({}, {{Kind::I32}}, "I:void(i4)");
        if (name == "get_NewLine" && s.end({0x20, 0, 14})) return save_opt({Kind::String}, {}, "I:string()");
        if (name == "set_NewLine" && s.end({0x20, 1, 1, 14})) return save_opt({}, {{Kind::String}}, "I:void(string)");
        if (name == "get_Encoder") {
            uint32_t ref = 0;
            if (s.take({0x20, 0, 0x12}) && s.type_ref(ref) &&
                web_encoder::identity(caller, ref & rid_mask) == Type{Kind::WebEncoder, web_encoder::JavaScript} &&
                s.end()) {
                return save_opt({Kind::WebEncoder, web_encoder::JavaScript}, {},
                                "I:System.Text.Encodings.Web.JavaScriptEncoder()");
            }
        }
        if (name == "set_Encoder") {
            uint32_t ref = 0;
            if (s.take({0x20, 1, 1, 0x12}) && s.type_ref(ref) &&
                web_encoder::identity(caller, ref & rid_mask) == Type{Kind::WebEncoder, web_encoder::JavaScript} &&
                s.end()) {
                return save_opt({}, {{Kind::WebEncoder, web_encoder::JavaScript}},
                                "I:void(System.Text.Encodings.Web.JavaScriptEncoder)");
            }
        }
        return false;
    }

    // Utf8JsonWriter
    out_is_options = false;
    out_is_ctor = (name == ".ctor");
    const auto save_w = [&](Type ret, std::vector<Type> params, std::string_view sig_key) {
        out_method_def = find_json_def("Utf8JsonWriter", sig_key);
        out_call = {{ret, std::move(params), true}, json_write::writer, member_token,
                    Builtin::LinkedJsonWriter, out_is_ctor ? 1u : 0u};
        return true;
    };

    const auto take_ibw_byte = [&](Shape& sh) -> bool {
        auto next = sh;
        uint32_t ref = 0;
        if (next.take({0x15, 0x12}) && next.type_ref(ref) &&
            buffer_owner::owner(caller, ref) == buffer_owner::contract &&
            next.take({1, 5})) {
            sh.commit(next);
            return true;
        }
        return false;
    };

    const auto take_ro_char_span = [&](Shape& sh) -> bool {
        auto next = sh;
        if (next.take({0x15, 0x11}) && next.runtime("ReadOnlySpan`1") && next.take({1, 3})) {
            sh.commit(next);
            return true;
        }
        return false;
    };

    const Type ibw_byte{Kind::BufferOwner, buffer_owner::contract};
    const Type ro_chars{Kind::ReadOnlyCharSpan};

    if (name == ".ctor") {
        if (s.take({0x20, 2, 1})) {
            auto s1 = s;
            if (take_ibw_byte(s1) && json_write::struct_type(s1, json_write::options) && s1.end()) {
                return save_w({}, {ibw_byte, json_write::options},
                              "I:void(System.Buffers.IBufferWriter`1<u1>,System.Text.Json.JsonWriterOptions)");
            }
            if (s.take({0x12}) && s.runtime("Stream", "System.IO") &&
                json_write::struct_type(s, json_write::options) && s.end()) {
                return save_w({}, {io_record::stream_type, json_write::options},
                              "I:void(System.IO.Stream,System.Text.Json.JsonWriterOptions)");
            }
        }
        return false;
    }

    if (name == "get_BytesCommitted" && s.end({0x20, 0, 10})) return save_w({Kind::I64}, {}, "I:i8()");
    if (name == "get_BytesPending" && s.end({0x20, 0, 8})) return save_w({Kind::I32}, {}, "I:i4()");
    if (name == "get_CurrentDepth" && s.end({0x20, 0, 8})) return save_w({Kind::I32}, {}, "I:i4()");
    if (name == "get_Options" && s.take({0x20, 0}) && json_write::struct_type(s, json_write::options) && s.end())
        return save_w(json_write::options, {}, "I:System.Text.Json.JsonWriterOptions()");

    if (s.end({0x20, 0, 1})) {
        if (name == "Flush" || name == "Dispose" || name == "Reset" ||
            name == "WriteStartObject" || name == "WriteEndObject" ||
            name == "WriteStartArray" || name == "WriteEndArray" ||
            name == "WriteNullValue") {
            return save_w({}, {}, "I:void()");
        }
        return false;
    }

    if (name == "Reset" && s.take({0x20, 1, 1})) {
        auto s1 = s;
        if (take_ibw_byte(s1) && s1.end())
            return save_w({}, {ibw_byte}, "I:void(System.Buffers.IBufferWriter`1<u1>)");
        if (s.take({0x12}) && s.runtime("Stream", "System.IO") && s.end())
            return save_w({}, {io_record::stream_type}, "I:void(System.IO.Stream)");
        return false;
    }

    if (s.take({0x20, 1, 1})) {
        if (name == "WriteBooleanValue" && s.end({2})) return save_w({}, {{Kind::I32}}, "I:void(bool)");
        if (name == "WriteNumberValue") {
            if (s.end({8})) return save_w({}, {{Kind::I32}}, "I:void(i4)");
            if (s.end({9})) return save_w({}, {{Kind::I32}}, "I:void(u4)");
            if (s.end({10})) return save_w({}, {{Kind::I64}}, "I:void(i8)");
            if (s.end({11})) return save_w({}, {{Kind::I64}}, "I:void(u8)");
            return false;
        }
        if (name == "WriteStartObject" || name == "WriteStartArray" ||
            name == "WritePropertyName" || name == "WriteNull" || name == "WriteStringValue") {
            if (s.end({14})) return save_w({}, {{Kind::String}}, "I:void(string)");
            if (take_ro_char_span(s) && s.end())
                return save_w({}, {ro_chars}, "I:void(System.ReadOnlySpan`1<char>)");
        }
        return false;
    }

    if (s.take({0x20, 2, 1})) {
        Type key_type;
        std::string key_sig;
        if (s.take({14})) {
            key_type = {Kind::String};
            key_sig = "string";
        } else if (take_ro_char_span(s)) {
            key_type = ro_chars;
            key_sig = "System.ReadOnlySpan`1<char>";
        } else {
            return false;
        }
        if (name == "WriteBoolean" && s.end({2}))
            return save_w({}, {key_type, {Kind::I32}}, "I:void(" + key_sig + ",bool)");
        if (name == "WriteNumber") {
            if (s.end({8})) return save_w({}, {key_type, {Kind::I32}}, "I:void(" + key_sig + ",i4)");
            if (s.end({9})) return save_w({}, {key_type, {Kind::I32}}, "I:void(" + key_sig + ",u4)");
            if (s.end({10})) return save_w({}, {key_type, {Kind::I64}}, "I:void(" + key_sig + ",i8)");
            if (s.end({11})) return save_w({}, {key_type, {Kind::I64}}, "I:void(" + key_sig + ",u8)");
            return false;
        }
        if (name == "WriteString") {
            if (s.end({14})) return save_w({}, {key_type, {Kind::String}}, "I:void(" + key_sig + ",string)");
            if (take_ro_char_span(s) && s.end())
                return save_w({}, {key_type, ro_chars}, "I:void(" + key_sig + ",System.ReadOnlySpan`1<char>)");
            return false;
        }
    }
    return false;
}

LinkedJsonWriter::LinkedJsonWriter(const Context& modules, uint32_t entry_method, Call call,
                                   bool is_options, bool is_ctor, const LinkedJsonWriter* disposer) {
    json_writer_il::Builder builder(modules, entry_method, std::move(call), is_options, is_ctor, disposer);
    graph_ = std::make_shared<Graph>(Graph{builder.finish()});
}

const Method& LinkedJsonWriter::target() const {
    return *graph_->data->bodies.at(graph_->data->entry_body).method;
}

const Image& LinkedJsonWriter::image() const {
    return *graph_->data->json_img;
}

const Call& LinkedJsonWriter::binding() const {
    return graph_->data->call;
}

bool LinkedJsonWriter::is_options() const noexcept {
    return graph_->data->is_options;
}

bool LinkedJsonWriter::is_ctor() const noexcept {
    return graph_->data->is_ctor;
}

size_t LinkedJsonWriter::bytes() const {
    return graph_->data->total_il_bytes;
}

LinkedJsonWriter::Result LinkedJsonWriter::execute(Store& store, uint32_t receiver,
                                                   const std::vector<Arg>& args,
                                                   Host& host, uint64_t& budget, uint32_t depth) const {
    using namespace json_writer_il;
    const auto& g = *graph_->data;
    Runner runner{g, store, host, budget};

    std::vector<Cell> call_args;
    call_args.reserve(args.size() + 1u);

    uint32_t new_writer_idx = 0;
    if (g.is_options) {
        runner.root_options = store.get_options(receiver);
        Cell ref;
        ref.tag = Tag::Ref;
        ref.ref_kind = RefKind::RootOptions;
        call_args.push_back(ref);
    } else if (g.is_ctor) {
        if (store.writers.size() >= max_writers_limit)
            throw ir::Error{7, target().token, 0, "JSON writer instance limit", g.json_img};
        WriterState ws;
        ws.disposer = g.disposer;
        store.writers.push_back(ws);
        new_writer_idx = static_cast<uint32_t>(store.writers.size());
        Cell self;
        self.tag = Tag::Writer;
        self.u64 = new_writer_idx;
        call_args.push_back(self);
    } else {
        if (!store.owns(receiver))
            throw ir::Error{6, target().token, 0, "System.NullReferenceException", g.json_img};
        Cell self;
        self.tag = Tag::Writer;
        self.u64 = receiver & ~handle_tag;
        call_args.push_back(self);
    }

    const auto& params = g.call.signature.parameters;
    for (size_t i = 0; i < args.size(); ++i) {
        const auto& a = args[i];
        const auto pk = params.at(i).kind;
        Cell c;
        switch (pk) {
        case Kind::I32: c = Cell::i32(static_cast<uint32_t>(a.bits)); break;
        case Kind::I64: c = Cell::i64(a.bits); break;
        case Kind::String: c = Cell::str(static_cast<uint32_t>(a.bits)); break;
        case Kind::JsonOptions: c = Cell::options(store.get_options(static_cast<uint32_t>(a.bits))); break;
        case Kind::BufferOwner: c.tag = Tag::BufferOwner; c.u64 = a.bits; break;
        case Kind::IoRecord: c.tag = Tag::Stream; c.u64 = a.bits; break;
        case Kind::WebEncoder: c.tag = Tag::WebEncoder; c.u64 = a.bits; break;
        case Kind::ReadOnlyCharSpan: {
            c.tag = Tag::CharSpan;
            c.aux1 = a.index;
            c.aux2 = a.count;
            c.u64 = a.bits;
            c.backing = a.bits ? SpanBacking::CharsPool : SpanBacking::Empty;
            break;
        }
        default:
            throw ir::Error{3, target().token, 0, "unsupported JSON writer parameter kind", g.json_img};
        }
        call_args.push_back(c);
    }

    const Cell ret = runner.run_body(g.entry_body, std::move(call_args), depth);

    Result out;
    if (g.is_ctor) {
        out.bits = handle_tag | new_writer_idx;
    } else if (g.is_options) {
        if (runner.root_options_modified) {
            out.options_modified = true;
            out.updated_options = store.snapshot_options(runner.root_options);
        }
        if (g.call.signature.result.kind != Kind::Void) out.bits = ret.u64;
    } else if (g.call.signature.result.kind == Kind::JsonOptions) {
        out.bits = store.snapshot_options(ret.opts);
    } else if (g.call.signature.result.kind != Kind::Void) {
        out.bits = ret.u64;
    }
    return out;
}

}  // namespace novaclr::vm::typed
