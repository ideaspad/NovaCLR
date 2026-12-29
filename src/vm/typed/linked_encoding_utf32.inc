#include "vm/typed/linked_encoding_utf32.h"

#include "metadata/field_data.h"
#include "metadata/generic_constraints.h"
#include "metadata/linked_generic.h"
#include "metadata/user_string.h"
#include "vm/typed/binary.h"
#include "vm/typed/blocks.h"
#include "vm/typed/char_span.h"
#include "vm/typed/linked_byte_move.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/rune.h"
#include "vm/typed/span_bind.h"
#include "vm/typed/static_interface_target.h"
#include "vm/typed/strings.h"

#include <array>
#include <deque>
#include <limits>
#include <map>
#include <unordered_map>
#include <unordered_set>

namespace novaclr::vm::typed {

uint32_t char_case(uint32_t scalar, bool upper);

namespace encoding_utf32_il {

constexpr uint32_t mask = 0xffffffu;
constexpr uint32_t page_ascii = 1;
constexpr uint32_t page_latin1 = 2;
constexpr uint32_t page_utf8 = 3;
constexpr uint32_t page_little16 = 4;
constexpr uint32_t page_big16 = 5;
constexpr uint32_t page_little32 = 6;
constexpr uint32_t page_big32 = 7;
constexpr uint32_t flag_bom = 8;
constexpr uint32_t flag_strict = 16;
constexpr uint32_t flag_configured = 32;

constexpr uint32_t op_utf32 = encoding_base + 6;
constexpr uint32_t op_get = encoding_base + 7;
constexpr uint32_t op_preamble = encoding_base + 26;
constexpr uint32_t op_byte_count = encoding_base + 29;
constexpr uint32_t op_bytes = encoding_base + 30;
constexpr uint32_t op_try_bytes = encoding_base + 31;
constexpr uint32_t op_char_count = encoding_base + 32;
constexpr uint32_t op_chars = encoding_base + 33;
constexpr uint32_t op_try_chars = encoding_base + 34;
constexpr uint32_t op_string = encoding_base + 35;

constexpr uint64_t virtual_base_addr = 0x10000000ull;

static void require(bool ok, const char* reason) {
    if (!ok) throw metadata::ParseError{5, 0, reason};
}

enum class VK : uint8_t { Void, I32, I64, NInt, Ptr, Obj, Span };

enum class BufKind : uint8_t {
    Null,
    NonNullEmpty,
    String,
    PendingString,
    ByteArray,
    CharArray,
    StackBlock,
    Localloc,
    RvaData,
    FrameSlot,
    TempSlot,
    CallerOutInt
};

enum class ObjKind : uint8_t {
    Null,
    Encoding,
    String,
    PendingString,
    ByteArray,
    CharArray,
    EncReplFallback,
    DecReplFallback,
    EncExcFallback,
    DecExcFallback,
    EncReplBuffer,
    DecReplBuffer,
    EncExcBuffer,
    DecExcBuffer,
    StringBuilder,
    SbHandler,
    NameCache,
    CultureInfo,
    TextInfo,
    TypeObj,
    RuntimeHandle,
    TypeHandle,
    FieldHandle,
    BoxInt,
    BoxChar,
    Exception
};

struct Ptr {
    BufKind kind = BufKind::Null;
    uint32_t id = 0;
    int64_t byte_off = 0;
    uint32_t byte_len = 0;
    uint32_t extra = 0;
};

struct SpanVal {
    Ptr ref{};
    int32_t length = 0;
    uint8_t elem_size = 1;
    bool writable = false;
};

struct Val {
    VK kind = VK::Void;
    uint64_t u = 0;
    ObjKind obj = ObjKind::Null;
    uint32_t id = 0;
    Ptr ptr{};
    SpanVal span{};

    static Val i32(uint32_t v) {
        Val out;
        out.kind = VK::I32;
        out.u = v;
        return out;
    }
    static Val i64(uint64_t v) {
        Val out;
        out.kind = VK::I64;
        out.u = v;
        return out;
    }
    static Val nint(uint64_t v) {
        Val out;
        out.kind = VK::NInt;
        out.u = v;
        return out;
    }
    static Val make_ptr(Ptr p) {
        Val out;
        out.kind = VK::Ptr;
        out.ptr = p;
        return out;
    }
    static Val make_obj(ObjKind k, uint32_t oid) {
        Val out;
        out.kind = VK::Obj;
        out.obj = k;
        out.id = oid;
        return out;
    }
    static Val null_obj() { return make_obj(ObjKind::Null, 0); }
    static Val make_span(SpanVal s) {
        Val out;
        out.kind = VK::Span;
        out.span = s;
        return out;
    }
};

enum class FieldKind : uint8_t {
    None,
    StringEmpty,
    StringLength,
    StringFirstChar,
    BitConverterLittleEndian,
    EncodingDefault,
    AsciiDefault,
    Latin1Default,
    Utf8Default,
    UnicodeLittleDefault,
    UnicodeBigDefault,
    Utf32Default,
    Utf32BigDefault,
    Utf32BigEndian,
    Utf32EmitBom,
    Utf32IsThrowException,
    EncodingCodePage,
    EncodingEncFallback,
    EncodingDecFallback,
    EncExcDefault,
    DecExcDefault,
    EncReplDefaultStr,
    DecReplDefaultStr,
    EncBufDefaultStr,
    EncBufCount,
    EncBufIndex,
    DecBufDefaultStr,
    DecBufCount,
    DecBufIndex,
    EncBaseCharStart,
    EncBaseCharEnd,
    EncBaseEncoder,
    EncBaseSetEncoder,
    EncBaseUsedEncoder,
    EncBaseFallingBack,
    EncBaseRecursion,
    EncBaseEncoding,
    EncBaseOrigCount,
    DecBaseByteStart,
    DecBaseCharEnd,
    DecBaseEncoding,
    DecBaseDecoder,
    DecBaseOrigCount,
    EncFbExCharUnknown,
    EncFbExCharHigh,
    EncFbExCharLow,
    EncFbExIndex,
    DecFbExBytesUnknown,
    DecFbExIndex,
    ExceptionHResult,
    SbHandlerBuilder,
    SbHandlerProvider,
    SbHandlerHasCustom,
    EncodingTableNameCache,
    EncodingProviderList,
    CultureInvariant,
    TextInfoInvariant,
    SpanRef,
    SpanLen,
    RuntimeHandleType,
    RuntimeTypeHandle,
    TypeHandleAddr,
    IntPtrZero,
    EmptyArrayValue,
    RvaBytes,
    DeadField
};

enum class ServiceKind : uint8_t {
    None,
    FastAllocateString,
    StringCtorSpan,
    StringCtorChars,
    StringGetChars,
    StringGetLength,
    StringFormat1,
    SrGetResourceString,
    SrFormat1,
    SrFormat2,
    SrFormat3,
    ArgCtor1,
    ArgCtor2,
    ArgNullCtor1,
    ArgNullCtor2,
    ArgRangeCtor0,
    ArgRangeCtor1,
    ArgRangeCtor2,
    ArgRangeCtor3,
    IndexRangeCtor0,
    SystemExceptionCtor1,
    ObjectCtor,
    ObjectGetType,
    TypeFromHandle,
    TypeIsValueType,
    TypeInequality,
    RuntimeHelpersIsRef,
    RuntimeHelpersIsBitwise,
    RuntimeHelpersCreateSpan,
    UnsafeReadUnaligned,
    UnsafeWriteUnalignedPtr,
    UnsafeWriteUnalignedRef,
    UnsafeAsPointer,
    UnsafeAreSame,
    UnsafeByteOffset,
    UnsafeAddNuint,
    UnsafeAddInt,
    UnsafeAddByteOffset,
    UnsafeAs,
    UnsafeAsRefPtr,
    UnsafeAsRefIn,
    MarshalArrayDataRef,
    SpanHelpersMemmove,
    EnableUnsafeUtf7,
    NameCacheGet,
    NameCacheSet,
    TextInfoToLower,
    SbCtor1,
    SbAppendString,
    SbHandlerAppendFormattedByte,
    AlwaysFalseIntrinsic,
    DeadBranch
};

enum class TypeOpKind : uint8_t {
    None,
    Byte,
    Char,
    Int32,
    UInt16,
    String,
    Utf32Encoding,
    Utf32Decoder,
    EncReplFallback,
    DecReplFallback,
    EncExcFallback,
    DecExcFallback,
    SpanByte,
    SpanChar,
    RoSpanByte,
    RoSpanChar,
    RoSpanInt,
    RoSpanUInt16,
    GenericElem,
    FieldRvaToken,
    DeadType
};

struct CallTarget {
    uint32_t method_token = 0;
    ServiceKind service = ServiceKind::None;
    uint8_t elem_size = 0;  // 0=inherit/none, 1=byte, 2=char/u16, 4=i32/u32, 8=u64/nuint
    bool virtual_dispatch = false;
    bool constructor = false;
    bool span_writable = false;
    bool copy_elem_from_caller = false;
};

struct Step {
    CallTarget call{};
    FieldKind field = FieldKind::None;
    TypeOpKind type_op = TypeOpKind::None;
    uint32_t type_token = 0;
    uint32_t rva_index = 0;
    std::u16string literal;
};

struct Body {
    Function function;
    uint32_t owner_type = 0;
    bool is_instance = false;
    bool returns_value = false;
    uint32_t total_args = 0;
    uint32_t local_count = 0;
    std::vector<VK> local_kinds;
    std::vector<uint8_t> local_elem_sizes;
    std::vector<bool> local_span_writable;
    std::vector<Step> steps;
    bool is_create_string = false;
    bool is_string_concat = false;
};

struct EncReplFallbackObj {
    uint32_t default_str = 0;
};

struct DecReplFallbackObj {
    uint32_t default_str = 0;
};

struct EncBaseBufferObj {
    Ptr char_start{};
    Ptr char_end{};
    Val encoder = Val::null_obj();
    uint32_t set_encoder = 0;
    uint32_t used_encoder = 0;
    uint32_t falling_back = 0;
    int32_t recursion = 0;
    Val encoding = Val::null_obj();
    int32_t orig_count = 0;
};

struct EncReplBufferObj : EncBaseBufferObj {
    uint32_t default_str = 0;
    int32_t fallback_count = 0;
    int32_t fallback_index = 0;
};

struct EncExcBufferObj : EncBaseBufferObj {};

struct DecBaseBufferObj {
    Ptr byte_start{};
    Ptr char_end{};
    Val encoding = Val::null_obj();
    Val decoder = Val::null_obj();
    int32_t orig_count = 0;
};

struct DecReplBufferObj : DecBaseBufferObj {
    uint32_t default_str = 0;
    int32_t fallback_count = 0;
    int32_t fallback_index = 0;
};

struct DecExcBufferObj : DecBaseBufferObj {};

struct SbHandlerObj {
    Val builder = Val::null_obj();
    Val provider = Val::null_obj();
    uint32_t has_custom = 0;
};

struct ExceptionObj {
    const char* type_name = "System.Exception";
    uint32_t message = 0;
    uint32_t parameter = 0;
    uint32_t actual = 0;
    uint32_t unknown_bytes = 0;
    uint32_t unknown_unit = 0;
    uint32_t unknown_low = 0;
    uint32_t fallback_index = 0;
    int32_t hresult = 0;
    bool has_actual = false;
    bool has_fallback = false;
};

struct ExecFrame {
    const Body* body = nullptr;
    uint8_t type_elem = 0;
    std::vector<Val> args;
    std::vector<Val> locals;
    std::vector<Val> stack;
};

struct Context {
    Bytes& bytes;
    Chars& chars;
    StringPool& strings;
    FrameBlocks* blocks;
    uint64_t& budget;
    uint32_t depth;
    const LinkedManifest::Trace& trace;
    const LinkedEncodingUtf32::Resource& resource;

    uint32_t empty_byte_array = 0;
    uint32_t empty_char_array = 0;
    std::vector<std::u16string> pending_strings;
    std::vector<std::vector<uint8_t>> scratches;
    std::vector<EncReplFallbackObj> enc_fallbacks;
    std::vector<DecReplFallbackObj> dec_fallbacks;
    std::vector<EncReplBufferObj> enc_buffers;
    std::vector<EncExcBufferObj> enc_exc_buffers;
    std::vector<DecReplBufferObj> dec_buffers;
    std::vector<DecExcBufferObj> dec_exc_buffers;
    std::vector<std::u16string> builders;
    std::vector<SbHandlerObj> sb_handlers;
    std::vector<ExceptionObj> exceptions;
    std::deque<ExecFrame> frames;
    std::vector<Val> temp_slots;
    std::map<std::u16string, uint32_t> name_cache;
    uint32_t caller_out_value = 0;
    bool caller_has_out = false;
    uint32_t utf32_enc_fb = 0;
    uint32_t utf32_dec_fb = 0;
};

enum class RuntimeClass : uint8_t {
    Encoding,
    Utf32Encoding,
    EncReplFallback,
    DecReplFallback,
    EncExcFallback,
    DecExcFallback,
    EncReplBuffer,
    DecReplBuffer,
    EncExcBuffer,
    DecExcBuffer,
    RuntimeType,
    Count
};

struct Program {
    const Module& core;
    size_t bytes = 0;
    uint32_t type_encoding = 0;
    uint32_t type_utf32 = 0;
    uint32_t type_utf32_decoder = 0;
    uint32_t type_enc_repl_fb = 0;
    uint32_t type_dec_repl_fb = 0;
    uint32_t type_enc_exc_fb = 0;
    uint32_t type_dec_exc_fb = 0;
    uint32_t type_enc_repl_buf = 0;
    uint32_t type_dec_repl_buf = 0;
    uint32_t type_enc_exc_buf = 0;
    uint32_t type_dec_exc_buf = 0;
    uint32_t type_enc_fb_ex = 0;
    uint32_t type_dec_fb_ex = 0;
    uint32_t type_not_supported_ex = 0;
    uint32_t type_sb = 0;
    uint32_t type_sb_handler = 0;
    uint32_t type_string = 0;
    uint32_t type_byte = 0;
    uint32_t type_char = 0;
    uint32_t type_int32 = 0;
    uint32_t type_uint16 = 0;
    uint32_t type_ro_span = 0;
    uint32_t type_span = 0;
    uint32_t type_sr = 0;
    uint32_t type_runtime_type = 0;
    uint32_t type_type = 0;
    uint32_t type_runtime_handle = 0;
    uint32_t type_type_handle = 0;
    uint32_t type_field_handle = 0;
    uint32_t type_method_table = 0;

    std::vector<std::vector<uint8_t>> rva_blobs;
    std::unordered_map<uint32_t, Body> bodies;
    std::unordered_map<uint32_t, const Method*> service_methods;
    std::unordered_set<uint32_t> roots;
    std::map<std::pair<RuntimeClass, uint32_t>, uint32_t> vtable;
    std::unique_ptr<LinkedByteMove> byte_move;

    explicit Program(const Module& source);

    uint32_t resolve_virtual(RuntimeClass rc, uint32_t slot) const {
        const auto it = vtable.find({rc, slot});
        return it == vtable.end() ? slot : it->second;
    }

    const Method& method_of(uint32_t token) const {
        const auto bi = bodies.find(token);
        if (bi != bodies.end()) return *bi->second.function.method;
        const auto si = service_methods.find(token);
        require(si != service_methods.end(), "missing utf32 encoding method");
        return *si->second;
    }

    Val invoke(uint32_t token, uint8_t type_elem, std::vector<Val> args, Context& ctx) const;
};

#include "vm/typed/linked_encoding_utf32_bind.inc"
#include "vm/typed/linked_encoding_utf32_exec.inc"

}  // namespace encoding_utf32_il

struct LinkedEncodingUtf32::Program final : encoding_utf32_il::Program {
    explicit Program(const Module& core) : encoding_utf32_il::Program(core) {}
};

bool LinkedEncodingUtf32::candidate(const Call& call) {
    using namespace encoding_utf32_il;
    if (call.builtin != Builtin::TextCodec) return false;
    const auto id = call.id;
    if (!call.signature.instance) {
        if (id == op_utf32) return call.signature.parameters.empty();
        if (id == op_get) return call.signature.parameters.size() == 1;
        return false;
    }
    if (call.owner != Type{Kind::Encoding}) return false;
    return id == op_preamble || id == op_byte_count || id == op_bytes || id == op_try_bytes ||
           id == op_char_count || id == op_chars || id == op_try_chars || id == op_string;
}

bool LinkedEncodingUtf32::handles_receiver(uint32_t descriptor) {
    using namespace encoding_utf32_il;
    const auto page = descriptor & 7u;
    if (page != page_little32 && page != page_big32) return false;
    return (descriptor & flag_configured) == 0;
}

LinkedEncodingUtf32::LinkedEncodingUtf32(const Module& core, uint32_t declaration)
    : program_(std::make_shared<Program>(core)), root_(declaration) {
    encoding_utf32_il::require(program_->roots.count(declaration) != 0, "unsupported utf32 encoding root");
}

LinkedEncodingUtf32::LinkedEncodingUtf32(const LinkedEncodingUtf32& shared, uint32_t declaration)
    : program_(shared.program_), root_(declaration) {
    encoding_utf32_il::require(program_ && program_->roots.count(declaration) != 0,
                               "unsupported utf32 encoding root");
}

const Method& LinkedEncodingUtf32::target() const { return program_->method_of(root_); }

const Method& LinkedEncodingUtf32::dispatch_target(uint32_t, bool virtual_call) const {
    using namespace encoding_utf32_il;
    if (!virtual_call) return program_->method_of(root_);
    return program_->method_of(program_->resolve_virtual(RuntimeClass::Utf32Encoding, root_));
}

const Image& LinkedEncodingUtf32::image() const { return program_->core.image; }
size_t LinkedEncodingUtf32::bytes() const { return program_->bytes; }

LinkedEncodingUtf32::Result LinkedEncodingUtf32::execute(
    uint32_t receiver, bool virtual_call, const Operand* args, size_t arg_count,
    Bytes& bytes, Chars& chars, StringPool& strings, FrameBlocks* frame_blocks,
    uint64_t& budget, uint32_t depth, const LinkedManifest::Trace& trace,
    const Resource& resource) const {
    using namespace encoding_utf32_il;
    Context ctx{bytes, chars, strings, frame_blocks, budget, depth, trace, resource};
    uint32_t entry = root_;
    std::vector<Val> call_args;
    const auto& root_decl = program_->method_of(root_);
    if ((root_decl.calling_convention & 0x20u) != 0) {
        if (!handles_receiver(receiver))
            throw ir::Error{3, root_, 0, "unsupported utf32 encoding receiver", &program_->core.image};
        if (virtual_call) entry = program_->resolve_virtual(RuntimeClass::Utf32Encoding, root_);
        if (!program_->bodies.count(entry))
            throw ir::Error{3, entry, 0, "abstract utf32 encoding call", &program_->core.image};
        call_args.push_back(Val::make_obj(ObjKind::Encoding, receiver));
    }
    for (size_t i = 0; i < arg_count; ++i) {
        const auto& a = args[i];
        switch (a.kind) {
        case Kind::I32:
            call_args.push_back(Val::i32(a.id));
            break;
        case Kind::String:
            call_args.push_back(a.id ? Val::make_obj(ObjKind::String, a.id) : Val::null_obj());
            break;
        case Kind::ByteArray:
            call_args.push_back(a.id ? Val::make_obj(ObjKind::ByteArray, a.id) : Val::null_obj());
            break;
        case Kind::CharArray:
            call_args.push_back(a.id ? Val::make_obj(ObjKind::CharArray, a.id) : Val::null_obj());
            break;
        case Kind::ReadOnlyByteSpan:
        case Kind::ByteSpan: {
            const bool wr = a.kind == Kind::ByteSpan;
            Ptr p{};
            if (a.id) {
                if (a.stack_backed) {
                    if (!frame_blocks) throw ir::Error{3, entry, 0, "missing stack block", &program_->core.image};
                    const auto sz = frame_blocks->size(a.id);
                    if (sz > UINT32_MAX) throw ir::Error{3, entry, 0, "stack block limit", &program_->core.image};
                    p = {BufKind::StackBlock, a.id, static_cast<int64_t>(a.index), static_cast<uint32_t>(sz), 0};
                } else {
                    const auto sz = bytes.size(a.id);
                    p = {BufKind::ByteArray, a.id, static_cast<int64_t>(a.index), sz, 0};
                }
            }
            call_args.push_back(Val::make_span({p, static_cast<int32_t>(a.count), 1, wr}));
            break;
        }
        case Kind::ReadOnlyCharSpan:
        case Kind::CharSpan: {
            const bool wr = a.kind == Kind::CharSpan;
            Ptr p{};
            if (a.id) {
                if (a.stack_backed) {
                    if (!frame_blocks) throw ir::Error{3, entry, 0, "missing stack block", &program_->core.image};
                    const auto sz = frame_blocks->size(a.id);
                    if (sz > UINT32_MAX) throw ir::Error{3, entry, 0, "stack block limit", &program_->core.image};
                    p = {BufKind::StackBlock, a.id, static_cast<int64_t>(a.index) * 2,
                         static_cast<uint32_t>(sz), 0};
                } else if (a.id & 0x80000000u) {
                    const auto sid = a.id & 0x7fffffffu;
                    const auto sz = static_cast<uint32_t>(strings.text(sid).size()) * 2u;
                    p = {BufKind::String, sid, static_cast<int64_t>(a.index) * 2, sz, 0};
                } else {
                    const auto sz = chars.size(a.id) * 2u;
                    p = {BufKind::CharArray, a.id, static_cast<int64_t>(a.index) * 2, sz, 0};
                }
            }
            call_args.push_back(Val::make_span({p, static_cast<int32_t>(a.count), 2, wr}));
            break;
        }
        case Kind::ByRef:
            ctx.caller_has_out = true;
            call_args.push_back(Val::make_ptr({BufKind::CallerOutInt, 0, 0, 4, 0}));
            break;
        default:
            throw ir::Error{3, entry, 0, "unsupported utf32 encoding operand", &program_->core.image};
        }
    }
    const auto out = program_->invoke(entry, 0, std::move(call_args), ctx);
    Result res{};
    if (out.kind == VK::I32) {
        res.value = static_cast<uint32_t>(out.u);
    } else if (out.kind == VK::Obj) {
        res.value = out.id;
    } else if (out.kind == VK::Span) {
        if (out.span.elem_size != 1 || out.span.writable || out.span.length < 0)
            throw ir::Error{3, entry, 0, "invalid utf32 encoding span return", &program_->core.image};
        if (out.span.length > 0) {
            const auto bid = bytes.create(out.span.length);
            for (int32_t bi = 0; bi < out.span.length; ++bi) {
                Ptr bp = out.span.ref;
                bp.byte_off += bi;
                const auto b = static_cast<uint8_t>(read_mem(*program_, program_->method_of(entry), 0, ctx, bp, 1));
                bytes.write(bid, static_cast<uint32_t>(bi), b);
            }
            res.value = bid;
            res.count = static_cast<uint32_t>(out.span.length);
        }
    } else if (out.kind != VK::Void) {
        throw ir::Error{3, entry, 0, "invalid utf32 encoding return value", &program_->core.image};
    }
    res.out_value = ctx.caller_out_value;
    res.has_out = ctx.caller_has_out;
    return res;
}

}  // namespace novaclr::vm::typed
