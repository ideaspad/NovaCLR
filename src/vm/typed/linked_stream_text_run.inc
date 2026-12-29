// Included by managed_calls.cpp right after linked_stream_text.inc.
#include "vm/typed/binary.h"
#include "vm/typed/char_span.h"
#include "vm/typed/rune.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <sstream>

namespace novaclr::vm::typed {
namespace stream_text_il {

enum class SlotKind : uint8_t {
    Null = 0,
    Int,
    F32,
    F64,
    String,
    ByteArray,
    CharArray,
    Stream,
    TextStream,
    Encoding,
    Decoder,
    Encoder,
    StringBuilder,
    ArrayPool,
    TaskCompleted,
    RuntimeType,
    CultureInfo,
    Exception,
    Span,
    ValueSb,
    Ref,
};

enum class SpanBacking : uint8_t {
    None = 0,
    ByteArray,
    CharArray,
    String,
    Localloc,
};

struct SpanVal {
    SpanBacking backing = SpanBacking::None;
    uint32_t owner = 0;
    uint32_t offset = 0; // in elements (bytes for Byte, chars for Char)
    uint32_t length = 0; // in elements
    SpanElem elem = SpanElem::Byte;
    bool readonly = false;
};

enum class RefKind : uint8_t {
    None = 0,
    Local,
    Arg,
    VsbCharsField,
    IgnoredField,
    DataPtr, // backed by SpanBacking + owner + byte_offset
};

struct RefVal {
    RefKind kind = RefKind::None;
    uint32_t frame_id = 0;
    uint32_t slot_idx = 0;
    SpanBacking backing = SpanBacking::None;
    uint32_t owner = 0;
    uint32_t byte_offset = 0;
    uint32_t byte_limit = 0; // exclusive byte bound when known
};

struct Slot {
    SlotKind kind = SlotKind::Null;
    uint64_t u64 = 0;
    uint32_t extra = 0; // e.g., encoding descriptor for Decoder/Encoder
    SpanVal span{};
    RefVal ref{};

    static Slot make_null() { return {}; }
    static Slot make_i32(int32_t v) { Slot s; s.kind = SlotKind::Int; s.u64 = static_cast<uint64_t>(static_cast<int64_t>(v)); return s; }
    static Slot make_u32(uint32_t v) { Slot s; s.kind = SlotKind::Int; s.u64 = v; return s; }
    static Slot make_i64(int64_t v) { Slot s; s.kind = SlotKind::Int; s.u64 = static_cast<uint64_t>(v); return s; }
    static Slot make_u64(uint64_t v) { Slot s; s.kind = SlotKind::Int; s.u64 = v; return s; }
    static Slot make_bool(bool b) { return make_i32(b ? 1 : 0); }
    static Slot make_f32(uint32_t bits) { Slot s; s.kind = SlotKind::F32; s.u64 = bits; return s; }
    static Slot make_f64(uint64_t bits) { Slot s; s.kind = SlotKind::F64; s.u64 = bits; return s; }
    static Slot make_str(uint32_t id) { Slot s; s.kind = id ? SlotKind::String : SlotKind::Null; s.u64 = id; return s; }
    static Slot make_barr(uint32_t id) { Slot s; s.kind = id ? SlotKind::ByteArray : SlotKind::Null; s.u64 = id; return s; }
    static Slot make_carr(uint32_t id) { Slot s; s.kind = id ? SlotKind::CharArray : SlotKind::Null; s.u64 = id; return s; }
    static Slot make_stream(uint32_t id) { Slot s; s.kind = id ? SlotKind::Stream : SlotKind::Null; s.u64 = id; return s; }
    static Slot make_text(uint32_t id) { Slot s; s.kind = id ? SlotKind::TextStream : SlotKind::Null; s.u64 = id; return s; }
    static Slot make_enc(uint32_t id) { Slot s; s.kind = id ? SlotKind::Encoding : SlotKind::Null; s.u64 = id; return s; }
    static Slot make_span(const SpanVal& sv) { Slot s; s.kind = SlotKind::Span; s.span = sv; return s; }
    static Slot make_ref(const RefVal& rv) { Slot s; s.kind = SlotKind::Ref; s.ref = rv; return s; }

    int32_t as_i32() const { return static_cast<int32_t>(u64); }
    uint32_t as_u32() const { return static_cast<uint32_t>(u64); }
    int64_t as_i64() const { return static_cast<int64_t>(u64); }
    bool is_truthy() const {
        if (kind == SlotKind::Null) return false;
        if (kind == SlotKind::Int) return u64 != 0;
        if (kind == SlotKind::Ref) return ref.kind != RefKind::None;
        return true;
    }
};

struct ExObj {
    uint32_t td = 0;
    std::string type_name;
    std::u16string message;
    std::u16string param;
    std::u16string obj_name;
    int32_t hresult = 0;
};

struct VsbObj {
    uint32_t pool_arr = 0;
    SpanVal chars{};
    int32_t pos = 0;
};

struct ThrownException {
    uint32_t ex_idx = 0;
};

struct Frame {
    uint32_t id = 0;
    std::vector<Slot> args;
    std::vector<Slot> locals;
};

struct PendingFinally {
    bool is_throw = false;
    uint32_t resume_pc = 0;
    uint32_t ex_idx = 0;
    uint32_t handler_end = 0;
};

struct Runner {
    const LinkedStreamText::Graph& g;
    LinkedStreamText::Host& host;
    const LinkedStreamText::Observer* observer = nullptr;
    uint64_t steps = 0;
    static constexpr uint64_t step_limit = 20000000ull;

    std::vector<Frame*> active_frames;
    uint32_t next_frame_id = 1;
    std::vector<std::vector<uint8_t>> locallocs;
    std::vector<std::u16string> sbs;
    std::vector<VsbObj> vsbs;
    std::vector<ExObj> exceptions;
    uint32_t s_core_nl_chars = 0;

    Runner(const LinkedStreamText::Graph& graph, LinkedStreamText::Host& h,
           const LinkedStreamText::Observer* obs)
        : g(graph), host(h), observer(obs) {}

    void emit(uint32_t caller_tok, uint32_t caller_il, uint32_t caller_op,
              uint32_t target_tok, const std::string& target_name, const char* ev) const {
        if (!observer || !observer->event) return;
        std::string caller_name;
        if (caller_tok) {
            const auto it = g.body_names.find(caller_tok);
            caller_name = it != g.body_names.end() ? it->second : method_display(g.core, caller_tok);
        }
        observer->event(g.core.image, caller_tok, caller_name, caller_il, caller_op,
                        g.core.image, target_tok, target_name, ev);
    }

    uint32_t throw_managed(uint32_t td, const std::string& tname,
                           std::u16string msg, std::u16string param = {}) {
        ExObj ex;
        ex.td = td;
        ex.type_name = tname;
        ex.message = std::move(msg);
        ex.param = std::move(param);
        exceptions.push_back(std::move(ex));
        return static_cast<uint32_t>(exceptions.size() - 1);
    }

    [[noreturn]] void raise_null_ref() {
        throw ThrownException{throw_managed(g.td_exception, "System.NullReferenceException",
                                            u"Object reference not set to an instance of an object.")};
    }

    [[noreturn]] void raise_index_oob() {
        throw ThrownException{throw_managed(g.td_exception, "System.IndexOutOfRangeException",
                                            u"Index was outside the bounds of the array.")};
    }

    [[noreturn]] void raise_arg_ex(std::u16string msg, std::u16string param = {}) {
        throw ThrownException{throw_managed(g.td_arg_ex, "System.ArgumentException", std::move(msg), std::move(param))};
    }

    [[noreturn]] void raise_arg_oor(std::u16string param, std::u16string msg = u"Specified argument was out of the range of valid values.") {
        throw ThrownException{throw_managed(g.td_arg_range, "System.ArgumentOutOfRangeException", std::move(msg), std::move(param))};
    }

    [[noreturn]] void raise_arg_null(std::u16string param) {
        std::u16string msg = u"Value cannot be null.";
        if (!param.empty()) msg += u" (Parameter '" + param + u"')";
        throw ThrownException{throw_managed(g.td_arg_null, "System.ArgumentNullException", std::move(msg), std::move(param))};
    }

    Frame* find_frame(uint32_t fid) const {
        for (auto it = active_frames.rbegin(); it != active_frames.rend(); ++it) {
            if ((*it)->id == fid) return *it;
        }
        throw StorageError{3, "dangling CoreLib frame ref"};
    }

    Slot& slot_of_ref(const RefVal& r) {
        if (r.kind == RefKind::Local) {
            auto* f = find_frame(r.frame_id);
            if (r.slot_idx >= f->locals.size()) f->locals.resize(r.slot_idx + 1);
            return f->locals[r.slot_idx];
        }
        if (r.kind == RefKind::Arg) {
            auto* f = find_frame(r.frame_id);
            if (r.slot_idx >= f->args.size()) throw StorageError{3, "invalid CoreLib arg ref"};
            return f->args[r.slot_idx];
        }
        throw StorageError{3, "expected local/arg ref"};
    }

    uint32_t ensure_vsb(Slot& s) {
        if (s.kind == SlotKind::ValueSb) return static_cast<uint32_t>(s.u64);
        vsbs.push_back(VsbObj{});
        const uint32_t idx = static_cast<uint32_t>(vsbs.size() - 1);
        s.kind = SlotKind::ValueSb;
        s.u64 = idx;
        return idx;
    }

    uint32_t ensure_core_newline_chars() {
        if (!s_core_nl_chars) {
#if defined(_WIN32)
            s_core_nl_chars = host.chars->create(u"\r\n");
#else
            s_core_nl_chars = host.chars->create(u"\n");
#endif
        }
        return s_core_nl_chars;
    }

    uint32_t backing_byte_size(SpanBacking bk, uint32_t owner) const {
        switch (bk) {
        case SpanBacking::ByteArray: return owner ? host.bytes->size(owner) : 0u;
        case SpanBacking::CharArray: return owner ? host.chars->size(owner) * 2u : 0u;
        case SpanBacking::String: return owner ? static_cast<uint32_t>(host.strings->text(owner).size() * 2u) : 0u;
        case SpanBacking::Localloc: return owner && owner <= locallocs.size() ? static_cast<uint32_t>(locallocs[owner - 1].size()) : 0u;
        default: return 0u;
        }
    }

    uint8_t read_backing_byte(SpanBacking bk, uint32_t owner, uint32_t boff) {
        switch (bk) {
        case SpanBacking::ByteArray:
            if (!owner || boff >= host.bytes->size(owner)) raise_index_oob();
            return host.bytes->read(owner, boff);
        case SpanBacking::CharArray: {
            const uint32_t ci = boff >> 1;
            if (!owner || ci >= host.chars->size(owner)) raise_index_oob();
            const uint16_t ch = host.chars->read(owner, ci);
            return static_cast<uint8_t>((boff & 1u) ? (ch >> 8) : (ch & 0xffu));
        }
        case SpanBacking::String: {
            const auto sv = host.strings->text(owner);
            const uint32_t ci = boff >> 1;
            if (!owner || ci >= sv.size()) raise_index_oob();
            const uint16_t ch = static_cast<uint16_t>(sv[ci]);
            return static_cast<uint8_t>((boff & 1u) ? (ch >> 8) : (ch & 0xffu));
        }
        case SpanBacking::Localloc:
            if (!owner || owner > locallocs.size() || boff >= locallocs[owner - 1].size()) raise_index_oob();
            return locallocs[owner - 1][boff];
        default:
            raise_null_ref();
        }
    }

    void write_backing_byte(SpanBacking bk, uint32_t owner, uint32_t boff, uint8_t val) {
        switch (bk) {
        case SpanBacking::ByteArray:
            if (!owner || boff >= host.bytes->size(owner)) raise_index_oob();
            host.bytes->write(owner, boff, val);
            return;
        case SpanBacking::CharArray: {
            const uint32_t ci = boff >> 1;
            if (!owner || ci >= host.chars->size(owner)) raise_index_oob();
            uint16_t ch = host.chars->read(owner, ci);
            if (boff & 1u) ch = static_cast<uint16_t>((ch & 0x00ffu) | (uint16_t{val} << 8));
            else ch = static_cast<uint16_t>((ch & 0xff00u) | val);
            host.chars->write(owner, ci, ch);
            return;
        }
        case SpanBacking::Localloc:
            if (!owner || owner > locallocs.size() || boff >= locallocs[owner - 1].size()) raise_index_oob();
            locallocs[owner - 1][boff] = val;
            return;
        default:
            throw StorageError{3, "write to immutable backing"};
        }
    }

    uint16_t read_backing_char(SpanBacking bk, uint32_t owner, uint32_t ci) {
        switch (bk) {
        case SpanBacking::CharArray:
            if (!owner || ci >= host.chars->size(owner)) raise_index_oob();
            return host.chars->read(owner, ci);
        case SpanBacking::String: {
            const auto sv = host.strings->text(owner);
            if (!owner || ci >= sv.size()) raise_index_oob();
            return static_cast<uint16_t>(sv[ci]);
        }
        case SpanBacking::Localloc: {
            const uint32_t boff = ci * 2u;
            if (!owner || owner > locallocs.size() || boff + 2u > locallocs[owner - 1].size()) raise_index_oob();
            const auto& v = locallocs[owner - 1];
            return static_cast<uint16_t>(v[boff] | (uint16_t{v[boff + 1]} << 8));
        }
        default:
            raise_null_ref();
        }
    }

    void write_backing_char(SpanBacking bk, uint32_t owner, uint32_t ci, uint16_t ch) {
        switch (bk) {
        case SpanBacking::CharArray:
            if (!owner || ci >= host.chars->size(owner)) raise_index_oob();
            host.chars->write(owner, ci, ch);
            return;
        case SpanBacking::Localloc: {
            const uint32_t boff = ci * 2u;
            if (!owner || owner > locallocs.size() || boff + 2u > locallocs[owner - 1].size()) raise_index_oob();
            auto& v = locallocs[owner - 1];
            v[boff] = static_cast<uint8_t>(ch & 0xffu);
            v[boff + 1] = static_cast<uint8_t>(ch >> 8);
            return;
        }
        default:
            throw StorageError{3, "write to immutable char backing"};
        }
    }

    std::u16string read_char_span(const SpanVal& sp) {
        std::u16string out;
        out.resize(sp.length);
        for (uint32_t i = 0; i < sp.length; ++i)
            out[i] = static_cast<char16_t>(read_backing_char(sp.backing, sp.owner, sp.offset + i));
        return out;
    }

    std::vector<uint8_t> read_byte_span(const SpanVal& sp) {
        std::vector<uint8_t> out(sp.length);
        for (uint32_t i = 0; i < sp.length; ++i)
            out[i] = read_backing_byte(sp.backing, sp.owner, sp.offset + i);
        return out;
    }

    void copy_bytes_checked(SpanBacking dst_bk, uint32_t dst_owner, uint32_t dst_boff,
                            SpanBacking src_bk, uint32_t src_owner, uint32_t src_boff,
                            uint32_t n, uint32_t caller_tok, uint32_t caller_il, uint32_t caller_op) {
        if (!n) return;
        const uint32_t dsz = backing_byte_size(dst_bk, dst_owner);
        const uint32_t ssz = backing_byte_size(src_bk, src_owner);
        if (dst_boff > dsz || n > dsz - dst_boff || src_boff > ssz || n > ssz - src_boff)
            raise_index_oob();
        // Route pure ByteArray-to-ByteArray copies through CoreLib SpanHelpers::Memmove IL!
        if (g.byte_move && g.byte_move_token && dst_bk == SpanBacking::ByteArray && src_bk == SpanBacking::ByteArray) {
            std::vector<uint8_t> src_tmp(n);
            for (uint32_t i = 0; i < n; ++i) src_tmp[i] = host.bytes->read(src_owner, src_boff + i);
            std::vector<uint8_t> dst_tmp(n);
            const auto mm_tok = g.byte_move_token;
            const auto mm_name = method_display(g.core, mm_tok);
            uint64_t budget = 1000000ull;
            LinkedByteMove::Trace bm_trace;
            if (observer && observer->event) {
                bm_trace = [&](const Method& from_m, const Instruction& site_ins, const Method& to_m, const char* ev) {
                    emit(from_m.token, site_ins.il, site_ins.operand, to_m.token,
                         method_display(g.core, to_m.token), ev);
                };
            }
            emit(caller_tok, caller_il, caller_op, mm_tok, mm_name, "enter");
            try {
                g.byte_move->run(src_tmp.data(), dst_tmp.data(), n, budget,
                                 static_cast<uint32_t>(active_frames.size()), bm_trace);
            } catch (...) {
                emit(caller_tok, caller_il, caller_op, mm_tok, mm_name, "unwind");
                throw;
            }
            emit(caller_tok, caller_il, caller_op, mm_tok, mm_name, "return");
            for (uint32_t i = 0; i < n; ++i) host.bytes->write(dst_owner, dst_boff + i, dst_tmp[i]);
            return;
        }
        // Safe overlap-preserving copy
        std::vector<uint8_t> tmp(n);
        for (uint32_t i = 0; i < n; ++i) tmp[i] = read_backing_byte(src_bk, src_owner, src_boff + i);
        for (uint32_t i = 0; i < n; ++i) write_backing_byte(dst_bk, dst_owner, dst_boff + i, tmp[i]);
    }

    SpanVal deref_span(const Slot& s) {
        if (s.kind == SlotKind::Span) return s.span;
        if (s.kind == SlotKind::Ref) {
            if (s.ref.kind == RefKind::VsbCharsField) return vsbs.at(s.ref.slot_idx).chars;
            if (s.ref.kind == RefKind::Local || s.ref.kind == RefKind::Arg) {
                const auto& target = slot_of_ref(s.ref);
                if (target.kind == SlotKind::Span) return target.span;
            }
        }
        throw StorageError{3, "expected Span value or ref"};
    }

    static int32_t encoding_max_char_count(uint32_t enc, int32_t byte_count) {
        if (byte_count < 0) return -1;
        const auto fmt = codec_format(enc);
        switch (fmt) {
        case CodecFormat::Ascii:
        case CodecFormat::Latin1: return byte_count;
        case CodecFormat::Utf8: return byte_count + 1;
        case CodecFormat::Little16:
        case CodecFormat::Big16: return (byte_count >> 1) + (byte_count & 1) + 1;
        case CodecFormat::Little32:
        case CodecFormat::Big32: return (byte_count / 2) + 2;
        default: return byte_count + 1;
        }
    }

    static int32_t encoding_max_byte_count(uint32_t enc, int32_t char_count) {
        if (char_count < 0) return -1;
        const auto fmt = codec_format(enc);
        switch (fmt) {
        case CodecFormat::Ascii:
        case CodecFormat::Latin1: return char_count + 1;
        case CodecFormat::Utf8: return (char_count + 1) * 3;
        case CodecFormat::Little16:
        case CodecFormat::Big16: return (char_count + 1) * 2;
        case CodecFormat::Little32:
        case CodecFormat::Big32: return (char_count + 1) * 4;
        default: return (char_count + 1) * 3;
        }
    }

    // Stateful Decoder::GetChars over pending bytes on TextStreams
    int32_t decoder_get_chars(uint32_t text_handle, uint32_t enc,
                              const std::vector<uint8_t>& src,
                              SpanBacking dst_bk, uint32_t dst_owner, uint32_t dst_char_off,
                              uint32_t dst_char_len, bool flush) {
        std::vector<uint8_t> combined;
        if (text_handle) {
            auto& pend = host.text_streams->decoder_pending(text_handle);
            if (!pend.empty()) {
                combined = std::move(pend);
                pend.clear();
            }
        }
        combined.insert(combined.end(), src.begin(), src.end());
        if (!flush && !combined.empty()) {
            const size_t suffix = stream_pending(enc, combined);
            if (suffix > 0 && text_handle) {
                auto& pend = host.text_streams->decoder_pending(text_handle);
                pend.assign(combined.end() - static_cast<std::ptrdiff_t>(suffix), combined.end());
                combined.resize(combined.size() - suffix);
            }
        }
        if (combined.empty()) return 0;
        const std::u16string decoded = decode_io_text(enc, combined, true);
        if (decoded.size() > dst_char_len) raise_arg_ex(u"Output char buffer is too small.", u"chars");
        for (size_t i = 0; i < decoded.size(); ++i)
            write_backing_char(dst_bk, dst_owner, dst_char_off + static_cast<uint32_t>(i),
                               static_cast<uint16_t>(decoded[i]));
        return static_cast<int32_t>(decoded.size());
    }

    // Stateful Encoder::GetBytes over pending surrogate on TextStreams
    int32_t encoder_get_bytes(uint32_t text_handle, uint32_t enc,
                              const std::u16string& src,
                              SpanBacking dst_bk, uint32_t dst_owner, uint32_t dst_byte_off,
                              uint32_t dst_byte_len, bool flush) {
        std::u16string combined;
        if (text_handle) {
            char16_t& pend = host.text_streams->encoder_surrogate(text_handle);
            if (pend) {
                combined.push_back(pend);
                pend = 0;
            }
        }
        combined.append(src);
        if (!flush && !combined.empty()) {
            const uint16_t last = static_cast<uint16_t>(combined.back());
            if (last >= 0xd800u && last <= 0xdbffu && text_handle) {
                host.text_streams->encoder_surrogate(text_handle) = combined.back();
                combined.pop_back();
            }
        }
        if (combined.empty()) return 0;
        const std::vector<uint8_t> encoded = encode_io_text(enc, combined);
        if (encoded.size() > dst_byte_len) raise_arg_ex(u"Output byte buffer is too small.", u"bytes");
        for (size_t i = 0; i < encoded.size(); ++i)
            write_backing_byte(dst_bk, dst_owner, dst_byte_off + static_cast<uint32_t>(i), encoded[i]);
        return static_cast<int32_t>(encoded.size());
    }

    Slot read_field(const Slot& obj, uint32_t ftok) {
        if (obj.kind == SlotKind::Null) raise_null_ref();
        if (obj.kind == SlotKind::TextStream) {
            const uint32_t h = obj.as_u32();
            const auto& st = host.text_streams->read_linked(h);
            if (ftok == g.f_sr_stream || ftok == g.f_sw_stream) return Slot::make_stream(st.base);
            if (ftok == g.f_sr_encoding || ftok == g.f_sw_encoding) return Slot::make_enc(st.encoding);
            if (ftok == g.f_sr_decoder) {
                Slot d; d.kind = SlotKind::Decoder; d.u64 = h; d.extra = st.decoder_encoding ? st.decoder_encoding : st.encoding; return d;
            }
            if (ftok == g.f_sw_encoder) {
                Slot e; e.kind = SlotKind::Encoder; e.u64 = h; e.extra = st.encoder_encoding ? st.encoder_encoding : st.encoding; return e;
            }
            if (ftok == g.f_sr_byte_buf || ftok == g.f_sw_byte_buf) return Slot::make_barr(st.byte_buffer);
            if (ftok == g.f_sr_char_buf || ftok == g.f_sw_char_buf) return Slot::make_carr(st.char_buffer);
            if (ftok == g.f_sr_char_pos || ftok == g.f_sw_char_pos) return Slot::make_i32(st.char_pos);
            if (ftok == g.f_sr_char_len || ftok == g.f_sw_char_len) return Slot::make_i32(st.char_len);
            if (ftok == g.f_sr_byte_len) return Slot::make_i32(st.byte_len);
            if (ftok == g.f_sr_byte_pos) return Slot::make_i32(st.byte_pos);
            if (ftok == g.f_sr_max_chars) return Slot::make_i32(st.max_chars_per_buffer);
            if (ftok == g.f_sr_disposed || ftok == g.f_sw_disposed) return Slot::make_bool(st.disposed);
            if (ftok == g.f_sr_detect) return Slot::make_bool(st.detect_encoding);
            if (ftok == g.f_sr_check_preamble) return Slot::make_bool(st.check_preamble);
            if (ftok == g.f_sr_is_blocked) return Slot::make_bool(st.is_blocked);
            if (ftok == g.f_sr_closable || ftok == g.f_sw_closable) return Slot::make_bool(st.closable);
            if (ftok == g.f_sw_auto_flush) return Slot::make_bool(st.auto_flush);
            if (ftok == g.f_sw_wrote_preamble) return Slot::make_bool(st.have_written_preamble);
            if (ftok == g.f_sr_async_task || ftok == g.f_sw_async_task) {
                Slot t; t.kind = SlotKind::TaskCompleted; return t;
            }
            if (ftok == g.f_tw_core_nl) return Slot::make_carr(st.core_new_line ? st.core_new_line : ensure_core_newline_chars());
            if (ftok == g.f_tw_core_nl_str) return Slot::make_str(st.core_new_line_str);
            if (ftok == g.f_tw_fmt_prov) return Slot::make_null();
        }
        if (obj.kind == SlotKind::Stream) {
            const uint32_t h = obj.as_u32();
            if (host.memory->is_null_instance(h)) return Slot::make_i32(0);
            const auto st = host.memory->memory_fields(h);
            if (ftok == g.f_ms_buffer) return Slot::make_barr(st.buffer);
            if (ftok == g.f_ms_origin) return Slot::make_i32(static_cast<int32_t>(st.origin));
            if (ftok == g.f_ms_position) return Slot::make_i32(static_cast<int32_t>(st.position));
            if (ftok == g.f_ms_length) return Slot::make_i32(static_cast<int32_t>(st.length));
            if (ftok == g.f_ms_capacity) return Slot::make_i32(static_cast<int32_t>(st.capacity));
            if (ftok == g.f_ms_expandable) return Slot::make_bool(st.expandable);
            if (ftok == g.f_ms_writable) return Slot::make_bool(st.writable);
            if (ftok == g.f_ms_exposable) return Slot::make_bool(host.memory->exposable(h));
            if (ftok == g.f_ms_is_open) return Slot::make_bool(st.open);
        }
        if (obj.kind == SlotKind::Ref) {
            Slot& tgt = slot_of_ref(obj.ref);
            if (tgt.kind == SlotKind::ValueSb || ftok == g.f_vsb_pool_arr || ftok == g.f_vsb_chars || ftok == g.f_vsb_pos) {
                const uint32_t vi = ensure_vsb(tgt);
                const auto& v = vsbs[vi];
                if (ftok == g.f_vsb_pool_arr) return Slot::make_carr(v.pool_arr);
                if (ftok == g.f_vsb_chars) return Slot::make_span(v.chars);
                if (ftok == g.f_vsb_pos) return Slot::make_i32(v.pos);
            }
        }
        if (obj.kind == SlotKind::Exception) {
            const auto& ex = exceptions.at(obj.as_u32());
            if (ftok == g.f_ex_message) return Slot::make_str(ex.message.empty() ? 0u : host.strings->create(ex.message));
            if (ftok == g.f_ex_hresult) return Slot::make_i32(ex.hresult);
            if (ftok == g.f_arg_param) return Slot::make_str(ex.param.empty() ? 0u : host.strings->create(ex.param));
            if (ftok == g.f_od_objname) return Slot::make_str(ex.obj_name.empty() ? 0u : host.strings->create(ex.obj_name));
            return Slot::make_null();
        }
        throw StorageError{5, "unsupported CoreLib text stream field load"};
    }

    void write_field(const Slot& obj, uint32_t ftok, const Slot& val) {
        if (obj.kind == SlotKind::Null) raise_null_ref();
        if (obj.kind == SlotKind::TextStream) {
            const uint32_t h = obj.as_u32();
            auto& st = host.text_streams->write_linked(h);
            if (ftok == g.f_sr_stream || ftok == g.f_sw_stream) { st.base = val.as_u32(); return; }
            if (ftok == g.f_sr_encoding || ftok == g.f_sw_encoding) { st.encoding = val.as_u32(); return; }
            if (ftok == g.f_sr_decoder) {
                st.decoder_encoding = val.kind == SlotKind::Decoder ? val.extra : st.encoding;
                host.text_streams->decoder_pending(h).clear();
                return;
            }
            if (ftok == g.f_sw_encoder) {
                st.encoder_encoding = val.kind == SlotKind::Encoder ? val.extra : st.encoding;
                host.text_streams->encoder_surrogate(h) = 0;
                return;
            }
            if (ftok == g.f_sr_byte_buf || ftok == g.f_sw_byte_buf) { st.byte_buffer = val.as_u32(); return; }
            if (ftok == g.f_sr_char_buf || ftok == g.f_sw_char_buf) { st.char_buffer = val.as_u32(); return; }
            if (ftok == g.f_sr_char_pos || ftok == g.f_sw_char_pos) { st.char_pos = val.as_i32(); return; }
            if (ftok == g.f_sr_char_len || ftok == g.f_sw_char_len) { st.char_len = val.as_i32(); return; }
            if (ftok == g.f_sr_byte_len) { st.byte_len = val.as_i32(); return; }
            if (ftok == g.f_sr_byte_pos) { st.byte_pos = val.as_i32(); return; }
            if (ftok == g.f_sr_max_chars) { st.max_chars_per_buffer = val.as_i32(); return; }
            if (ftok == g.f_sr_disposed || ftok == g.f_sw_disposed) { st.disposed = val.is_truthy(); return; }
            if (ftok == g.f_sr_detect) { st.detect_encoding = val.is_truthy(); return; }
            if (ftok == g.f_sr_check_preamble) { st.check_preamble = val.is_truthy(); return; }
            if (ftok == g.f_sr_is_blocked) { st.is_blocked = val.is_truthy(); return; }
            if (ftok == g.f_sr_closable || ftok == g.f_sw_closable) { st.closable = val.is_truthy(); return; }
            if (ftok == g.f_sw_auto_flush) { st.auto_flush = val.is_truthy(); return; }
            if (ftok == g.f_sw_wrote_preamble) { st.have_written_preamble = val.is_truthy(); return; }
            if (ftok == g.f_sr_async_task || ftok == g.f_sw_async_task) { return; }
            if (ftok == g.f_tw_core_nl) { st.core_new_line = val.as_u32(); return; }
            if (ftok == g.f_tw_core_nl_str) { st.core_new_line_str = val.as_u32(); return; }
            if (ftok == g.f_tw_fmt_prov) { return; }
        }
        if (obj.kind == SlotKind::Stream) {
            const uint32_t h = obj.as_u32();
            if (host.memory->is_null_instance(h)) return;
            if (ftok == g.f_ms_position) { host.memory->store_position(h, static_cast<uint32_t>(val.as_i32()), false); return; }
            if (ftok == g.f_ms_length) { host.memory->store_length(h, static_cast<uint32_t>(val.as_i32()), true); return; }
            if (ftok == g.f_ms_buffer) {
                const uint32_t bid = val.as_u32();
                host.memory->store_buffer(h, *host.bytes, bid, bid ? host.bytes->size(bid) : 0u);
                return;
            }
            if (ftok == g.f_ms_capacity) {
                host.memory->store_capacity(h, *host.bytes, static_cast<uint32_t>(val.as_i32()));
                return;
            }
            if (ftok == g.f_ms_is_open) { host.memory->store_open(h, val.is_truthy()); return; }
            if (ftok == g.f_ms_writable) { host.memory->store_writable(h, val.is_truthy()); return; }
            if (ftok == g.f_ms_expandable) { host.memory->store_expandable(h, val.is_truthy()); return; }
            return; // e.g. _lastReadTask / _exposable cleared during MemoryStream::Dispose
        }
        if (obj.kind == SlotKind::Ref) {
            Slot& tgt = slot_of_ref(obj.ref);
            if (tgt.kind == SlotKind::ValueSb || ftok == g.f_vsb_pool_arr || ftok == g.f_vsb_chars || ftok == g.f_vsb_pos) {
                const uint32_t vi = ensure_vsb(tgt);
                auto& v = vsbs[vi];
                if (ftok == g.f_vsb_pool_arr) { v.pool_arr = val.as_u32(); return; }
                if (ftok == g.f_vsb_chars) { v.chars = val.span; return; }
                if (ftok == g.f_vsb_pos) { v.pos = val.as_i32(); return; }
            }
        }
        if (obj.kind == SlotKind::Exception) {
            auto& ex = exceptions.at(obj.as_u32());
            if (ftok == g.f_ex_message) { ex.message = val.kind == SlotKind::String ? std::u16string(host.strings->text(val.as_u32())) : std::u16string{}; return; }
            if (ftok == g.f_ex_hresult) { ex.hresult = val.as_i32(); return; }
            if (ftok == g.f_arg_param) { ex.param = val.kind == SlotKind::String ? std::u16string(host.strings->text(val.as_u32())) : std::u16string{}; return; }
            if (ftok == g.f_od_objname) { ex.obj_name = val.kind == SlotKind::String ? std::u16string(host.strings->text(val.as_u32())) : std::u16string{}; return; }
            return; // auxiliary Exception diagnostic fields (_innerException, _source, etc.)
        }
        throw StorageError{5, "unsupported CoreLib text stream field store"};
    }

    Slot read_static_field(uint32_t ftok) {
        if (ftok == g.f_ec_utf8_nobom) return Slot::make_enc(stream_writer_encoding());
        if (ftok == g.f_stream_null) return Slot::make_stream(host.memory->null_stream());
        if (ftok == g.f_tw_s_core_nl) return Slot::make_carr(ensure_core_newline_chars());
        if (ftok == g.f_sr_null) return Slot::make_text(host.text_streams->null_stream(*host.memory, false));
        if (ftok == g.f_sw_null) return Slot::make_text(host.text_streams->null_stream(*host.memory, true));
        // Static fields on Exception / Array / etc.
        return Slot::make_null();
    }

    static std::u16string format_primitive_str(uint8_t tag, const Slot& val) {
        char buf[64]{};
        switch (tag) {
        case 0x08u: std::snprintf(buf, sizeof(buf), "%d", val.as_i32()); break;
        case 0x09u: std::snprintf(buf, sizeof(buf), "%u", val.as_u32()); break;
        case 0x0au: std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(val.as_i64())); break;
        case 0x0bu: std::snprintf(buf, sizeof(buf), "%llu", static_cast<unsigned long long>(val.u64)); break;
        case 0x0cu: {
            float f = 0.0f;
            const uint32_t bits = val.as_u32();
            std::memcpy(&f, &bits, sizeof(f));
            std::snprintf(buf, sizeof(buf), "%.9g", static_cast<double>(f));
            break;
        }
        case 0x0du: {
            double d = 0.0;
            std::memcpy(&d, &val.u64, sizeof(d));
            std::snprintf(buf, sizeof(buf), "%.17g", d);
            break;
        }
        default: break;
        }
        std::u16string out;
        for (const char* p = buf; *p; ++p) out.push_back(static_cast<char16_t>(static_cast<unsigned char>(*p)));
        return out;
    }

    uint32_t resolve_virtual(uint32_t base_tok, const Slot& recv) const {
        if (recv.kind == SlotKind::Stream) {
            const uint32_t h = recv.as_u32();
            const auto& tbl = host.memory->is_null_instance(h) ? g.ns_overrides : g.ms_overrides;
            const auto it = tbl.find(base_tok);
            return it != tbl.end() ? it->second : base_tok;
        }
        if (recv.kind == SlotKind::TextStream) {
            const uint32_t h = recv.as_u32();
            const bool is_w = host.text_streams->is_writer(h);
            const bool is_null = host.text_streams->is_null_stream(h);
            if (is_w) {
                if (is_null) {
                    const auto it = g.nsw_overrides.find(base_tok);
                    if (it != g.nsw_overrides.end()) return it->second;
                }
                const auto it = g.sw_overrides.find(base_tok);
                return it != g.sw_overrides.end() ? it->second : base_tok;
            } else {
                if (is_null) {
                    const auto it = g.nsr_overrides.find(base_tok);
                    if (it != g.nsr_overrides.end()) return it->second;
                }
                const auto it = g.sr_overrides.find(base_tok);
                return it != g.sr_overrides.end() ? it->second : base_tok;
            }
        }
        return base_tok;
    }

    bool catch_matches(uint32_t catch_tok, uint32_t ex_idx) const {
        if (!catch_tok) return false;
        const auto& ex = exceptions.at(ex_idx);
        if (catch_tok == ex.td || catch_tok == g.td_exception || catch_tok == g.td_object) return true;
        // Walk base types inside CoreLib
        uint32_t cur = ex.td;
        for (int depth = 0; depth < 8 && cur && g.core.classes.count(cur); ++depth) {
            cur = g.core.classes.at(cur).base;
            if (cur == catch_tok) return true;
        }
        return false;
    }

    Slot exec_intrinsic(const IntrinsicBinding& ib, const std::vector<Slot>& args,
                        uint32_t caller_tok, uint32_t caller_il, uint32_t caller_op,
                        uint32_t constraint, uint32_t opcode) {
        const auto log_svc = [&]() {
            emit(caller_tok, caller_il, caller_op, ib.token, ib.display, "service");
        };
        switch (ib.kind) {
        case IntrinsicKind::SpanCtorPtrLen: {
            // new Span<T>(void* ptr, int len)
            const auto& ptr = args.at(0);
            const int32_t len = args.at(1).as_i32();
            if (len < 0) raise_arg_oor(u"length");
            SpanVal sv{};
            sv.elem = ib.elem;
            sv.readonly = ib.readonly_span;
            sv.length = static_cast<uint32_t>(len);
            if (len > 0) {
                if (ptr.kind != SlotKind::Ref || ptr.ref.kind != RefKind::DataPtr) raise_null_ref();
                const uint32_t esz = ib.elem == SpanElem::Char ? 2u : 1u;
                sv.backing = ptr.ref.backing;
                sv.owner = ptr.ref.owner;
                sv.offset = ptr.ref.byte_offset / esz;
            }
            return Slot::make_span(sv);
        }
        case IntrinsicKind::SpanCtorArr: {
            // new Span<T>(T[] array)
            const auto& arr = args.at(0);
            SpanVal sv{};
            sv.elem = ib.elem;
            sv.readonly = ib.readonly_span;
            if (arr.kind != SlotKind::Null) {
                sv.backing = ib.elem == SpanElem::Char ? SpanBacking::CharArray : SpanBacking::ByteArray;
                sv.owner = arr.as_u32();
                sv.offset = 0;
                sv.length = ib.elem == SpanElem::Char ? host.chars->size(sv.owner) : host.bytes->size(sv.owner);
            }
            return Slot::make_span(sv);
        }
        case IntrinsicKind::SpanCtorArrOffLen: {
            // new Span<T>(T[] array, int start, int length)
            const auto& arr = args.at(0);
            const int32_t start = args.at(1).as_i32();
            const int32_t len = args.at(2).as_i32();
            SpanVal sv{};
            sv.elem = ib.elem;
            sv.readonly = ib.readonly_span;
            if (arr.kind == SlotKind::Null) {
                if (start != 0 || len != 0) raise_arg_oor(u"start");
                return Slot::make_span(sv);
            }
            const uint32_t owner = arr.as_u32();
            const uint32_t sz = ib.elem == SpanElem::Char ? host.chars->size(owner) : host.bytes->size(owner);
            if (start < 0 || len < 0 || static_cast<uint64_t>(start) + static_cast<uint64_t>(len) > sz)
                raise_arg_oor(u"start");
            sv.backing = ib.elem == SpanElem::Char ? SpanBacking::CharArray : SpanBacking::ByteArray;
            sv.owner = owner;
            sv.offset = static_cast<uint32_t>(start);
            sv.length = static_cast<uint32_t>(len);
            return Slot::make_span(sv);
        }
        case IntrinsicKind::SpanGetLength:
            return Slot::make_i32(static_cast<int32_t>(deref_span(args.at(0)).length));
        case IntrinsicKind::SpanGetItem: {
            const auto sp = deref_span(args.at(0));
            const int32_t idx = args.at(1).as_i32();
            if (idx < 0 || static_cast<uint32_t>(idx) >= sp.length) raise_index_oob();
            const uint32_t esz = sp.elem == SpanElem::Char ? 2u : 1u;
            RefVal rv{};
            rv.kind = RefKind::DataPtr;
            rv.backing = sp.backing;
            rv.owner = sp.owner;
            rv.byte_offset = (sp.offset + static_cast<uint32_t>(idx)) * esz;
            rv.byte_limit = (sp.offset + sp.length) * esz;
            return Slot::make_ref(rv);
        }
        case IntrinsicKind::SpanSlice1: {
            auto sp = deref_span(args.at(0));
            const int32_t start = args.at(1).as_i32();
            if (start < 0 || static_cast<uint32_t>(start) > sp.length) raise_arg_oor(u"start");
            sp.offset += static_cast<uint32_t>(start);
            sp.length -= static_cast<uint32_t>(start);
            return Slot::make_span(sp);
        }
        case IntrinsicKind::SpanSlice2: {
            auto sp = deref_span(args.at(0));
            const int32_t start = args.at(1).as_i32();
            const int32_t len = args.at(2).as_i32();
            if (start < 0 || len < 0 || static_cast<uint64_t>(start) + static_cast<uint64_t>(len) > sp.length)
                raise_arg_oor(u"start");
            sp.offset += static_cast<uint32_t>(start);
            sp.length = static_cast<uint32_t>(len);
            return Slot::make_span(sp);
        }
        case IntrinsicKind::SpanCopyTo: {
            const auto src = deref_span(args.at(0));
            const auto dst = deref_span(args.at(1));
            if (src.length > dst.length) raise_arg_ex(u"Destination is too short.", u"destination");
            if (src.length) {
                const uint32_t esz = src.elem == SpanElem::Char ? 2u : 1u;
                copy_bytes_checked(dst.backing, dst.owner, dst.offset * esz,
                                   src.backing, src.owner, src.offset * esz,
                                   src.length * esz, caller_tok, caller_il, caller_op);
            }
            return {};
        }
        case IntrinsicKind::SpanOpImplicitArr: {
            const auto& arr = args.at(0);
            SpanVal sv{};
            sv.elem = ib.elem;
            sv.readonly = ib.readonly_span;
            if (arr.kind != SlotKind::Null) {
                sv.backing = ib.elem == SpanElem::Char ? SpanBacking::CharArray : SpanBacking::ByteArray;
                sv.owner = arr.as_u32();
                sv.offset = 0;
                sv.length = ib.elem == SpanElem::Char ? host.chars->size(sv.owner) : host.bytes->size(sv.owner);
            }
            return Slot::make_span(sv);
        }
        case IntrinsicKind::SpanOpImplicitToRo: {
            auto sp = deref_span(args.at(0));
            sp.readonly = true;
            return Slot::make_span(sp);
        }
        case IntrinsicKind::SpanToString: {
            const auto sp = deref_span(args.at(0));
            return Slot::make_str(host.strings->create(read_char_span(sp)));
        }
        case IntrinsicKind::MemExtAsSpanString: {
            const auto& s = args.at(0);
            SpanVal sv{};
            sv.elem = SpanElem::Char;
            sv.readonly = true;
            if (s.kind == SlotKind::String && s.as_u32()) {
                sv.backing = SpanBacking::String;
                sv.owner = s.as_u32();
                sv.offset = 0;
                sv.length = static_cast<uint32_t>(host.strings->text(sv.owner).size());
            }
            return Slot::make_span(sv);
        }
        case IntrinsicKind::MemExtAsSpanArr3: {
            const auto& arr = args.at(0);
            const int32_t start = args.at(1).as_i32();
            const int32_t len = args.at(2).as_i32();
            SpanVal sv{};
            sv.elem = ib.elem;
            sv.readonly = false;
            if (arr.kind == SlotKind::Null) {
                if (start != 0 || len != 0) raise_arg_oor(u"start");
                return Slot::make_span(sv);
            }
            const uint32_t owner = arr.as_u32();
            const uint32_t sz = ib.elem == SpanElem::Char ? host.chars->size(owner) : host.bytes->size(owner);
            if (start < 0 || len < 0 || static_cast<uint64_t>(start) + static_cast<uint64_t>(len) > sz)
                raise_arg_oor(u"start");
            sv.backing = ib.elem == SpanElem::Char ? SpanBacking::CharArray : SpanBacking::ByteArray;
            sv.owner = owner;
            sv.offset = static_cast<uint32_t>(start);
            sv.length = static_cast<uint32_t>(len);
            return Slot::make_span(sv);
        }
        case IntrinsicKind::MemExtIndexOfAny2: {
            log_svc();
            const auto sp = deref_span(args.at(0));
            const uint32_t v0 = args.at(1).as_u32();
            const uint32_t v1 = args.at(2).as_u32();
            if (sp.elem == SpanElem::Char) {
                for (uint32_t i = 0; i < sp.length; ++i) {
                    const uint16_t c = read_backing_char(sp.backing, sp.owner, sp.offset + i);
                    if (c == v0 || c == v1) return Slot::make_i32(static_cast<int32_t>(i));
                }
            } else {
                for (uint32_t i = 0; i < sp.length; ++i) {
                    const uint8_t b = read_backing_byte(sp.backing, sp.owner, sp.offset + i);
                    if (b == v0 || b == v1) return Slot::make_i32(static_cast<int32_t>(i));
                }
            }
            return Slot::make_i32(-1);
        }
        case IntrinsicKind::MemoryMarshalGetRef: {
            const auto sp = deref_span(args.at(0));
            const uint32_t esz = sp.elem == SpanElem::Char ? 2u : 1u;
            RefVal rv{};
            rv.kind = RefKind::DataPtr;
            rv.backing = sp.backing;
            rv.owner = sp.owner;
            rv.byte_offset = sp.offset * esz;
            rv.byte_limit = (sp.offset + sp.length) * esz;
            return Slot::make_ref(rv);
        }
        case IntrinsicKind::MemoryMarshalGetArrayDataRef: {
            const auto& arr = args.at(0);
            if (arr.kind == SlotKind::Null) raise_null_ref();
            RefVal rv{};
            rv.kind = RefKind::DataPtr;
            rv.backing = arr.kind == SlotKind::CharArray ? SpanBacking::CharArray : SpanBacking::ByteArray;
            rv.owner = arr.as_u32();
            rv.byte_offset = 0;
            rv.byte_limit = backing_byte_size(rv.backing, rv.owner);
            return Slot::make_ref(rv);
        }
        case IntrinsicKind::BufferMemoryCopy: {
            log_svc();
            const auto& src = args.at(0);
            const auto& dst = args.at(1);
            const int64_t dst_len = args.at(2).as_i64();
            const int64_t src_len = args.at(3).as_i64();
            if (src_len < 0 || dst_len < 0 || src_len > dst_len) raise_arg_oor(u"sourceBytesToCopy");
            if (src_len == 0) return {};
            if (src.kind != SlotKind::Ref || dst.kind != SlotKind::Ref ||
                src.ref.kind != RefKind::DataPtr || dst.ref.kind != RefKind::DataPtr)
                raise_null_ref();
            copy_bytes_checked(dst.ref.backing, dst.ref.owner, dst.ref.byte_offset,
                               src.ref.backing, src.ref.owner, src.ref.byte_offset,
                               static_cast<uint32_t>(src_len), caller_tok, caller_il, caller_op);
            return {};
        }
        case IntrinsicKind::BufferMemmove:
        case IntrinsicKind::SpanHelpersMemmove: {
            const auto& dst = args.at(0);
            const auto& src = args.at(1);
            const uint64_t len = args.at(2).u64;
            if (!len) return {};
            if (dst.kind != SlotKind::Ref || src.kind != SlotKind::Ref ||
                dst.ref.kind != RefKind::DataPtr || src.ref.kind != RefKind::DataPtr)
                raise_null_ref();
            copy_bytes_checked(dst.ref.backing, dst.ref.owner, dst.ref.byte_offset,
                               src.ref.backing, src.ref.owner, src.ref.byte_offset,
                               static_cast<uint32_t>(len), caller_tok, caller_il, caller_op);
            return {};
        }
        case IntrinsicKind::BufferBlockCopy: {
            log_svc();
            const auto& src = args.at(0);
            const int32_t so = args.at(1).as_i32();
            const auto& dst = args.at(2);
            const int32_t dof = args.at(3).as_i32();
            const int32_t cnt = args.at(4).as_i32();
            if (src.kind == SlotKind::Null) raise_arg_null(u"src");
            if (dst.kind == SlotKind::Null) raise_arg_null(u"dst");
            if (so < 0 || dof < 0 || cnt < 0) raise_arg_oor(u"count");
            if (cnt) {
                const SpanBacking sb = src.kind == SlotKind::CharArray ? SpanBacking::CharArray : SpanBacking::ByteArray;
                const SpanBacking db = dst.kind == SlotKind::CharArray ? SpanBacking::CharArray : SpanBacking::ByteArray;
                copy_bytes_checked(db, dst.as_u32(), static_cast<uint32_t>(dof),
                                   sb, src.as_u32(), static_cast<uint32_t>(so),
                                   static_cast<uint32_t>(cnt), caller_tok, caller_il, caller_op);
            }
            return {};
        }
        case IntrinsicKind::ArrayCopy: {
            log_svc();
            // Array.Copy(src, srcIdx, dst, dstIdx, len) or Array.Copy(src, dst, len)
            const bool five = args.size() >= 5;
            const auto& src = args.at(0);
            const int32_t si = five ? args.at(1).as_i32() : 0;
            const auto& dst = five ? args.at(2) : args.at(1);
            const int32_t di = five ? args.at(3).as_i32() : 0;
            const int32_t len = five ? args.at(4).as_i32() : args.at(2).as_i32();
            if (src.kind == SlotKind::Null || dst.kind == SlotKind::Null) raise_arg_null(u"array");
            if (si < 0 || di < 0 || len < 0) raise_arg_oor(u"length");
            if (len) {
                const bool ch = src.kind == SlotKind::CharArray;
                const uint32_t esz = ch ? 2u : 1u;
                const SpanBacking bk = ch ? SpanBacking::CharArray : SpanBacking::ByteArray;
                copy_bytes_checked(bk, dst.as_u32(), static_cast<uint32_t>(di) * esz,
                                   bk, src.as_u32(), static_cast<uint32_t>(si) * esz,
                                   static_cast<uint32_t>(len) * esz, caller_tok, caller_il, caller_op);
            }
            return {};
        }
        case IntrinsicKind::ArrayEmpty:
            return ib.elem == SpanElem::Char ? Slot::make_carr(host.empty_char_array)
                                             : Slot::make_barr(host.empty_byte_array);
        case IntrinsicKind::ArrayClear: {
            log_svc();
            const auto& arr = args.at(0);
            if (arr.kind == SlotKind::Null) raise_arg_null(u"array");
            const int32_t idx = args.size() >= 3 ? args.at(1).as_i32() : 0;
            const int32_t len = args.size() >= 3 ? args.at(2).as_i32()
                : static_cast<int32_t>(arr.kind == SlotKind::CharArray ? host.chars->size(arr.as_u32()) : host.bytes->size(arr.as_u32()));
            if (idx < 0 || len < 0) raise_index_oob();
            const uint32_t owner = arr.as_u32();
            if (arr.kind == SlotKind::CharArray) {
                for (int32_t i = 0; i < len; ++i) host.chars->write(owner, static_cast<uint32_t>(idx + i), 0);
            } else {
                for (int32_t i = 0; i < len; ++i) host.bytes->write(owner, static_cast<uint32_t>(idx + i), 0);
            }
            return {};
        }
        case IntrinsicKind::EncodingGetUTF8: return Slot::make_enc(shared_utf8_encoding());
        case IntrinsicKind::EncodingGetUnicode: return Slot::make_enc(shared_utf16_encoding());
        case IntrinsicKind::EncodingGetBigEndianUnicode: return Slot::make_enc(5u | 8u);
        case IntrinsicKind::EncodingGetUTF32: return Slot::make_enc(6u | 8u);
        case IntrinsicKind::Utf32EncodingCtor2: {
            const bool big_endian = args.at(0).is_truthy();
            const bool bom_flag = args.at(1).is_truthy();
            return Slot::make_enc((big_endian ? 7u : 6u) | (bom_flag ? 8u : 0u));
        }
        case IntrinsicKind::EncodingGetPreamble: {
            log_svc();
            if (args.at(0).kind == SlotKind::Null) raise_null_ref();
            const auto pre = stream_preamble(args.at(0).as_u32());
            SpanVal sv{};
            sv.elem = SpanElem::Byte;
            sv.readonly = true;
            if (!pre.empty()) {
                locallocs.push_back(pre);
                sv.backing = SpanBacking::Localloc;
                sv.owner = static_cast<uint32_t>(locallocs.size());
                sv.offset = 0;
                sv.length = static_cast<uint32_t>(pre.size());
            }
            return Slot::make_span(sv);
        }
        case IntrinsicKind::EncodingGetDecoder: {
            log_svc();
            if (args.at(0).kind == SlotKind::Null) raise_null_ref();
            Slot d;
            d.kind = SlotKind::Decoder;
            d.u64 = 0; // bound to text handle on stfld _decoder
            d.extra = args.at(0).as_u32();
            return d;
        }
        case IntrinsicKind::EncodingGetEncoder: {
            log_svc();
            if (args.at(0).kind == SlotKind::Null) raise_null_ref();
            Slot e;
            e.kind = SlotKind::Encoder;
            e.u64 = 0;
            e.extra = args.at(0).as_u32();
            return e;
        }
        case IntrinsicKind::EncodingGetMaxCharCount: {
            log_svc();
            if (args.at(0).kind == SlotKind::Null) raise_null_ref();
            const int32_t n = encoding_max_char_count(args.at(0).as_u32(), args.at(1).as_i32());
            if (n < 0) raise_arg_oor(u"byteCount");
            return Slot::make_i32(n);
        }
        case IntrinsicKind::EncodingGetMaxByteCount: {
            log_svc();
            if (args.at(0).kind == SlotKind::Null) raise_null_ref();
            const int32_t n = encoding_max_byte_count(args.at(0).as_u32(), args.at(1).as_i32());
            if (n < 0) raise_arg_oor(u"charCount");
            return Slot::make_i32(n);
        }
        case IntrinsicKind::DecoderGetCharsArr: {
            log_svc();
            // Decoder.GetChars(byte[] bytes, int byteIndex, int byteCount, char[] chars, int charIndex, bool flush)
            const auto& dec = args.at(0);
            if (dec.kind == SlotKind::Null) raise_null_ref();
            const uint32_t barr = args.at(1).as_u32();
            const int32_t bidx = args.at(2).as_i32();
            const int32_t bcnt = args.at(3).as_i32();
            const uint32_t carr = args.at(4).as_u32();
            const int32_t cidx = args.at(5).as_i32();
            const bool flush = args.at(6).is_truthy();
            if (!barr) raise_arg_null(u"bytes");
            if (!carr) raise_arg_null(u"chars");
            const uint32_t bsz = host.bytes->size(barr);
            const uint32_t csz = host.chars->size(carr);
            if (bidx < 0 || bcnt < 0 || static_cast<uint64_t>(bidx) + static_cast<uint64_t>(bcnt) > bsz)
                raise_arg_oor(u"byteIndex");
            if (cidx < 0 || static_cast<uint32_t>(cidx) > csz) raise_arg_oor(u"charIndex");
            std::vector<uint8_t> src(static_cast<size_t>(bcnt));
            for (int32_t i = 0; i < bcnt; ++i)
                src[static_cast<size_t>(i)] = host.bytes->read(barr, static_cast<uint32_t>(bidx + i));
            const int32_t written = decoder_get_chars(dec.as_u32(), dec.extra, src,
                SpanBacking::CharArray, carr, static_cast<uint32_t>(cidx),
                csz - static_cast<uint32_t>(cidx), flush);
            return Slot::make_i32(written);
        }
        case IntrinsicKind::DecoderGetCharsSpan: {
            log_svc();
            // Decoder.GetChars(ReadOnlySpan<byte> bytes, Span<char> chars, bool flush)
            const auto& dec = args.at(0);
            if (dec.kind == SlotKind::Null) raise_null_ref();
            const auto bsp = deref_span(args.at(1));
            const auto csp = deref_span(args.at(2));
            const bool flush = args.at(3).is_truthy();
            const auto src = read_byte_span(bsp);
            const int32_t written = decoder_get_chars(dec.as_u32(), dec.extra, src,
                csp.backing, csp.owner, csp.offset, csp.length, flush);
            return Slot::make_i32(written);
        }
        case IntrinsicKind::EncoderGetBytesSpan: {
            log_svc();
            // Encoder.GetBytes(ReadOnlySpan<char> chars, Span<byte> bytes, bool flush)
            const auto& enc_obj = args.at(0);
            if (enc_obj.kind == SlotKind::Null) raise_null_ref();
            const auto csp = deref_span(args.at(1));
            const auto bsp = deref_span(args.at(2));
            const bool flush = args.at(3).is_truthy();
            const auto src = read_char_span(csp);
            const int32_t written = encoder_get_bytes(enc_obj.as_u32(), enc_obj.extra, src,
                bsp.backing, bsp.owner, bsp.offset, bsp.length, flush);
            return Slot::make_i32(written);
        }
        case IntrinsicKind::StringCtorRoSpan: {
            log_svc();
            const auto sp = deref_span(args.at(0));
            return Slot::make_str(host.strings->create(read_char_span(sp)));
        }
        case IntrinsicKind::StringConcatRoSpan2: {
            log_svc();
            const auto a = read_char_span(deref_span(args.at(0)));
            const auto b = read_char_span(deref_span(args.at(1)));
            std::u16string out;
            out.reserve(a.size() + b.size());
            out.append(a);
            out.append(b);
            return Slot::make_str(host.strings->create(out));
        }
        case IntrinsicKind::StringToCharArray: {
            log_svc();
            if (args.at(0).kind == SlotKind::Null) raise_null_ref();
            return Slot::make_carr(host.chars->create(host.strings->text(args.at(0).as_u32())));
        }
        case IntrinsicKind::StringGetLength:
            if (args.at(0).kind == SlotKind::Null) raise_null_ref();
            return Slot::make_i32(static_cast<int32_t>(host.strings->text(args.at(0).as_u32()).size()));
        case IntrinsicKind::StringGetChars: {
            if (args.at(0).kind == SlotKind::Null) raise_null_ref();
            const auto sv = host.strings->text(args.at(0).as_u32());
            const int32_t idx = args.at(1).as_i32();
            if (idx < 0 || static_cast<uint32_t>(idx) >= sv.size()) raise_index_oob();
            return Slot::make_u32(static_cast<uint16_t>(sv[static_cast<size_t>(idx)]));
        }
        case IntrinsicKind::StringBuilderCtorCap: {
            log_svc();
            const int32_t cap = args.empty() ? 16 : args.at(0).as_i32();
            if (cap < 0) raise_arg_oor(u"capacity");
            sbs.emplace_back();
            sbs.back().reserve(static_cast<size_t>(cap));
            Slot s; s.kind = SlotKind::StringBuilder; s.u64 = sbs.size() - 1; return s;
        }
        case IntrinsicKind::StringBuilderAppendChars3: {
            log_svc();
            const auto& sb = args.at(0);
            if (sb.kind != SlotKind::StringBuilder) raise_null_ref();
            const auto& carr = args.at(1);
            const int32_t off = args.at(2).as_i32();
            const int32_t cnt = args.at(3).as_i32();
            if (cnt > 0) {
                if (carr.kind == SlotKind::Null) raise_arg_null(u"value");
                const uint32_t owner = carr.as_u32();
                const uint32_t sz = host.chars->size(owner);
                if (off < 0 || static_cast<uint64_t>(off) + static_cast<uint64_t>(cnt) > sz)
                    raise_arg_oor(u"startIndex");
                auto& dst = sbs.at(sb.as_u32());
                dst.reserve(dst.size() + static_cast<size_t>(cnt));
                for (int32_t i = 0; i < cnt; ++i)
                    dst.push_back(static_cast<char16_t>(host.chars->read(owner, static_cast<uint32_t>(off + i))));
            }
            return sb;
        }
        case IntrinsicKind::StringBuilderToString: {
            log_svc();
            const auto& sb = args.at(0);
            if (sb.kind != SlotKind::StringBuilder) raise_null_ref();
            return Slot::make_str(host.strings->create(sbs.at(sb.as_u32())));
        }
        case IntrinsicKind::ArrayPoolGetShared: {
            Slot p; p.kind = SlotKind::ArrayPool; return p;
        }
        case IntrinsicKind::ArrayPoolRent: {
            log_svc();
            const int32_t min_len = args.at(1).as_i32();
            if (min_len < 0) raise_arg_oor(u"minimumLength");
            return ib.elem == SpanElem::Char ? Slot::make_carr(host.chars->create(min_len))
                                             : Slot::make_barr(host.bytes->create(min_len));
        }
        case IntrinsicKind::ArrayPoolReturn:
            log_svc();
            return {};
        case IntrinsicKind::PrimitiveToString: {
            log_svc();
            Slot recv = args.at(0);
            if (recv.kind == SlotKind::Ref) recv = slot_of_ref(recv.ref);
            return Slot::make_str(host.strings->create(format_primitive_str(ib.prim_tag, recv)));
        }
        case IntrinsicKind::CultureInfoCurrentCulture: {
            Slot c; c.kind = SlotKind::CultureInfo; return c;
        }
        case IntrinsicKind::ObjectGetType: {
            const auto& o = args.at(0);
            if (o.kind == SlotKind::Null) raise_null_ref();
            uint32_t td = g.td_object;
            if (o.kind == SlotKind::TextStream) {
                const uint32_t h = o.as_u32();
                const bool w = host.text_streams->is_writer(h);
                const bool n = host.text_streams->is_null_stream(h);
                td = w ? (n ? g.td_null_stream_writer : g.td_stream_writer)
                       : (n ? g.td_null_stream_reader : g.td_stream_reader);
            } else if (o.kind == SlotKind::Stream) {
                td = host.memory->is_null_instance(o.as_u32()) ? g.td_null_stream : g.td_memory_stream;
            } else if (o.kind == SlotKind::String) td = g.td_string;
            else if (o.kind == SlotKind::StringBuilder) td = g.td_sb;
            Slot t; t.kind = SlotKind::RuntimeType; t.u64 = td; return t;
        }
        case IntrinsicKind::ObjectToString: {
            const auto& o = args.at(0);
            if (constraint == g.td_value_sb) {
                const uint32_t vsb_ts = find_method_by_sig(g.core, g.td_value_sb, "ToString", {0x20, 0, 0x0e});
                return exec_body(vsb_ts, args, caller_tok, caller_il, caller_op);
            }
            bool ro = false;
            SpanElem el = SpanElem::None;
            if (constraint && decode_span_typespec(g.core, constraint, g.td_span, g.td_rospan, ro, el) &&
                el == SpanElem::Char) {
                const auto sp = deref_span(o);
                return Slot::make_str(host.strings->create(read_char_span(sp)));
            }
            if (o.kind == SlotKind::StringBuilder)
                return Slot::make_str(host.strings->create(sbs.at(o.as_u32())));
            if (o.kind == SlotKind::String) return o;
            if (o.kind == SlotKind::Null) raise_null_ref();
            return Slot::make_str(host.strings->create(u"System.Object"));
        }
        case IntrinsicKind::TypeGetTypeFromHandle: {
            Slot t; t.kind = SlotKind::RuntimeType; t.u64 = args.at(0).u64; return t;
        }
        case IntrinsicKind::TypeOpEquality:
            return Slot::make_bool(args.at(0).u64 == args.at(1).u64);
        case IntrinsicKind::TypeOpInequality:
            return Slot::make_bool(args.at(0).u64 != args.at(1).u64);
        case IntrinsicKind::MemberInfoGetName: {
            const uint32_t td = args.at(0).as_u32();
            const uint32_t rid = td & 0xffffffu;
            std::u16string nm = u"Object";
            if (rid && rid <= g.core.tables.count(2)) {
                const auto sv = g.core.tables.string(g.core.tables.get(2, rid, 1));
                nm.assign(sv.begin(), sv.end());
            }
            return Slot::make_str(host.strings->create(nm));
        }
        case IntrinsicKind::TaskGetCompletedTask: {
            Slot t; t.kind = SlotKind::TaskCompleted; return t;
        }
        case IntrinsicKind::TaskGetIsCompleted:
            return Slot::make_bool(true);
        case IntrinsicKind::GcSuppressFinalize:
        case IntrinsicKind::MarshalByRefCtor:
        case IntrinsicKind::ObjectCtor:
            return {};
        case IntrinsicKind::BinaryPrimitivesReadU16LE: {
            log_svc();
            const auto sp = deref_span(args.at(0));
            if (sp.length < 2) raise_arg_oor(u"source");
            const uint8_t b0 = read_backing_byte(sp.backing, sp.owner, sp.offset);
            const uint8_t b1 = read_backing_byte(sp.backing, sp.owner, sp.offset + 1);
            return Slot::make_u32(static_cast<uint32_t>(b0) | (static_cast<uint32_t>(b1) << 8));
        }
        case IntrinsicKind::SrGetResourceString: {
            log_svc();
            const std::u16string key = args.at(0).kind == SlotKind::String
                ? std::u16string(host.strings->text(args.at(0).as_u32())) : std::u16string{};
            if (!key.empty()) {
                try {
                    const auto resolved = linked_resource(g.core, key);
                    if (!resolved.empty()) return Slot::make_str(host.strings->create(resolved));
                } catch (...) {
                }
            }
            return args.at(0);
        }
        case IntrinsicKind::SrFormat: {
            log_svc();
            const std::u16string fmt = args.at(0).kind == SlotKind::String
                ? std::u16string(host.strings->text(args.at(0).as_u32())) : std::u16string{};
            std::u16string out;
            for (size_t i = 0; i < fmt.size(); ++i) {
                if (fmt[i] == u'{' && i + 2 < fmt.size() && fmt[i + 1] >= u'0' && fmt[i + 1] <= u'3' && fmt[i + 2] == u'}') {
                    const size_t idx = static_cast<size_t>(fmt[i + 1] - u'0') + 1u;
                    if (idx < args.size()) {
                        const auto& a = args[idx];
                        if (a.kind == SlotKind::String) out.append(host.strings->text(a.as_u32()));
                        else if (a.kind == SlotKind::Int) out.append(format_primitive_str(0x08u, a));
                    }
                    i += 2;
                } else {
                    out.push_back(fmt[i]);
                }
            }
            return Slot::make_str(host.strings->create(out));
        }
        case IntrinsicKind::ThrowIfNegativeInt: {
            log_svc();
            const int32_t v = args.at(0).as_i32();
            if (v < 0) {
                const std::u16string p = args.size() > 1 && args[1].kind == SlotKind::String
                    ? std::u16string(host.strings->text(args[1].as_u32())) : std::u16string{};
                std::u16string msg = p + u" ('" + format_primitive_str(0x08u, args[0]) +
                                     u"') must be a non-negative value.";
                if (!p.empty()) msg += u" (Parameter '" + p + u"')";
                raise_arg_oor(p, msg);
            }
            return {};
        }
        case IntrinsicKind::ThrowIfNegativeOrZeroInt: {
            log_svc();
            const int32_t v = args.at(0).as_i32();
            if (v <= 0) {
                const std::u16string p = args.size() > 1 && args[1].kind == SlotKind::String
                    ? std::u16string(host.strings->text(args[1].as_u32())) : std::u16string{};
                std::u16string msg = p + u" ('" + format_primitive_str(0x08u, args[0]) +
                                     u"') must be a non-negative and non-zero value.";
                if (!p.empty()) msg += u" (Parameter '" + p + u"')";
                raise_arg_oor(p, msg);
            }
            return {};
        }
        case IntrinsicKind::ThrowHelperArgNull: {
            log_svc();
            // ThrowHelper.ThrowArgumentNullException(ExceptionArgument)
            // ExceptionArgument enum values used by StreamReader/StreamWriter/MemoryStream:
            // stream=11/10/etc. -> resolve exact ExceptionArgument name or default "stream"
            const int32_t arg_enum = args.empty() ? 0 : args[0].as_i32();
            std::u16string pname = u"stream";
            const uint32_t ea_td = find_typedef(g.core, "System", "ExceptionArgument");
            if (ea_td) {
                const uint32_t rid = ea_td & 0xffffffu;
                const uint32_t fbegin = g.core.tables.get(2, rid, 4);
                const uint32_t fend = rid < g.core.tables.count(2) ? g.core.tables.get(2, rid + 1, 4) : g.core.tables.count(4) + 1;
                const uint32_t ccount = g.core.tables.count(11); // Constant table
                for (uint32_t cr = 1; cr <= ccount; ++cr) {
                    const uint32_t parent = g.core.tables.get(11, cr, 1);
                    if ((parent & 3u) != 0u) continue;
                    const uint32_t frow = parent >> 2;
                    if (frow < fbegin || frow >= fend) continue;
                    const auto cblob = read_blob(g.core, g.core.tables.blob(g.core.tables.get(11, cr, 2)));
                    if (cblob.size() >= 4) {
                        int32_t cv = 0;
                        std::memcpy(&cv, cblob.data(), 4);
                        if (cv == arg_enum) {
                            const auto nm = g.core.tables.string(g.core.tables.get(4, frow, 1));
                            pname.assign(nm.begin(), nm.end());
                            break;
                        }
                    }
                }
            }
            raise_arg_null(pname);
        }
        default:
            (void)opcode;
            throw StorageError{5, "unhandled CoreLib text stream intrinsic"};
        }
    }

    Slot exec_body(uint32_t mtok, std::vector<Slot> args,
                   uint32_t caller_tok, uint32_t caller_il, uint32_t caller_op) {
        if (active_frames.size() >= 32u) throw StorageError{7, "CoreLib text stream recursion limit"};
        const auto bit = g.bodies.find(mtok);
        if (bit == g.bodies.end()) throw StorageError{5, "missing CoreLib text stream method body"};
        const auto& fn = bit->second;
        const auto& mname = g.body_names.at(mtok);
        const auto& msig = g.body_sigs.at(mtok);

        emit(caller_tok, caller_il, caller_op, mtok, mname, "enter");

        Frame frame{};
        frame.id = next_frame_id++;
        frame.args = std::move(args);
        frame.locals.resize(32);
        active_frames.push_back(&frame);

        struct PopGuard {
            std::vector<Frame*>& st;
            ~PopGuard() { st.pop_back(); }
        } pop_guard{active_frames};

        std::vector<Slot> eval;
        eval.reserve(32);
        std::vector<PendingFinally> fin_stack;

        const auto pop = [&]() -> Slot {
            if (eval.empty()) throw StorageError{3, "CoreLib eval stack underflow"};
            Slot s = std::move(eval.back());
            eval.pop_back();
            return s;
        };

        auto dispatch_exception = [&](uint32_t cur_pc, uint32_t ex_idx, uint32_t& next_pc) -> bool {
            for (const auto& h : fn.handlers) {
                if (cur_pc < h.begin || cur_pc >= h.end) continue;
                if (!h.catch_type) {
                    // finally or fault
                    fin_stack.push_back(PendingFinally{true, 0, ex_idx, h.handler_end});
                    eval.clear();
                    next_pc = h.handler;
                    return true;
                }
                if (h.filter == UINT32_MAX && catch_matches(h.catch_type, ex_idx)) {
                    eval.clear();
                    Slot exs; exs.kind = SlotKind::Exception; exs.u64 = ex_idx;
                    eval.push_back(exs);
                    next_pc = h.handler;
                    return true;
                }
            }
            return false;
        };

        uint32_t pc = 0;
        try {
            while (pc < fn.code.size()) {
                if (++steps > step_limit) throw StorageError{7, "CoreLib text stream step budget"};
                const auto& ins = fn.code[pc];
                const uint32_t cur_pc = pc;
                ++pc;
                const uint32_t op = ins.op;

                try {
                    switch (op) {
                    case 0x00u: break; // nop
                    case 0x02u: case 0x03u: case 0x04u: case 0x05u:
                        eval.push_back(frame.args.at(op - 0x02u)); break;
                    case 0x0eu: case 0xfe09u:
                        eval.push_back(frame.args.at(ins.operand)); break;
                    case 0x0fu: case 0xfe0au: {
                        RefVal rv{}; rv.kind = RefKind::Arg; rv.frame_id = frame.id; rv.slot_idx = ins.operand;
                        eval.push_back(Slot::make_ref(rv)); break;
                    }
                    case 0x10u: case 0xfe0bu:
                        frame.args.at(ins.operand) = pop(); break;
                    case 0x06u: case 0x07u: case 0x08u: case 0x09u:
                        eval.push_back(frame.locals.at(op - 0x06u)); break;
                    case 0x11u: case 0xfe0cu:
                        if (ins.operand >= frame.locals.size()) frame.locals.resize(ins.operand + 1);
                        eval.push_back(frame.locals[ins.operand]); break;
                    case 0x12u: case 0xfe0du: {
                        if (ins.operand >= frame.locals.size()) frame.locals.resize(ins.operand + 1);
                        RefVal rv{}; rv.kind = RefKind::Local; rv.frame_id = frame.id; rv.slot_idx = ins.operand;
                        eval.push_back(Slot::make_ref(rv)); break;
                    }
                    case 0x0au: case 0x0bu: case 0x0cu: case 0x0du:
                        frame.locals.at(op - 0x0au) = pop(); break;
                    case 0x13u: case 0xfe0eu:
                        if (ins.operand >= frame.locals.size()) frame.locals.resize(ins.operand + 1);
                        frame.locals[ins.operand] = pop(); break;
                    case 0x14u: eval.push_back(Slot::make_null()); break;
                    case 0x15u: eval.push_back(Slot::make_i32(-1)); break;
                    case 0x16u: case 0x17u: case 0x18u: case 0x19u: case 0x1au:
                    case 0x1bu: case 0x1cu: case 0x1du: case 0x1eu:
                        eval.push_back(Slot::make_i32(static_cast<int32_t>(op - 0x16u))); break;
                    case 0x1fu: case 0x20u:
                        eval.push_back(Slot::make_i32(static_cast<int32_t>(ins.operand))); break;
                    case 0x21u: eval.push_back(Slot::make_i64(static_cast<int64_t>(ins.wide))); break;
                    case 0x22u: eval.push_back(Slot::make_f32(ins.operand)); break;
                    case 0x23u: eval.push_back(Slot::make_f64(ins.wide)); break;
                    case 0x25u: eval.push_back(eval.back()); break; // dup
                    case 0x26u: (void)pop(); break; // pop
                    case 0x2au: { // ret
                        Slot ret = msig.returns_void ? Slot{} : pop();
                        emit(caller_tok, caller_il, caller_op, mtok, mname, "return");
                        return ret;
                    }
                    case 0x2bu: case 0x38u: pc = ins.target; break; // br
                    case 0x2cu: case 0x39u: if (!pop().is_truthy()) pc = ins.target; break; // brfalse
                    case 0x2du: case 0x3au: if (pop().is_truthy()) pc = ins.target; break; // brtrue
                    case 0x2eu: case 0x3bu: { // beq
                        const auto b = pop(), a = pop();
                        const bool eq = (a.kind == b.kind && a.u64 == b.u64) ||
                            ((a.kind == SlotKind::Null && b.kind == SlotKind::Int && b.u64 == 0) ||
                             (b.kind == SlotKind::Null && a.kind == SlotKind::Int && a.u64 == 0));
                        if (eq) pc = ins.target;
                        break;
                    }
                    case 0x2fu: case 0x3cu: { const auto b = pop(), a = pop(); if (a.as_i64() >= b.as_i64()) pc = ins.target; break; }
                    case 0x30u: case 0x3du: { const auto b = pop(), a = pop(); if (a.as_i64() > b.as_i64()) pc = ins.target; break; }
                    case 0x31u: case 0x3eu: { const auto b = pop(), a = pop(); if (a.as_i64() <= b.as_i64()) pc = ins.target; break; }
                    case 0x32u: case 0x3fu: { const auto b = pop(), a = pop(); if (a.as_i64() < b.as_i64()) pc = ins.target; break; }
                    case 0x33u: case 0x40u: { // bne.un
                        const auto b = pop(), a = pop();
                        const bool eq = (a.kind == b.kind && a.u64 == b.u64) ||
                            ((a.kind == SlotKind::Null && b.kind == SlotKind::Int && b.u64 == 0) ||
                             (b.kind == SlotKind::Null && a.kind == SlotKind::Int && a.u64 == 0));
                        if (!eq) pc = ins.target;
                        break;
                    }
                    case 0x34u: case 0x41u: { const auto b = pop(), a = pop(); if (a.u64 >= b.u64) pc = ins.target; break; }
                    case 0x35u: case 0x42u: { const auto b = pop(), a = pop(); if (a.u64 > b.u64) pc = ins.target; break; }
                    case 0x36u: case 0x43u: { const auto b = pop(), a = pop(); if (a.u64 <= b.u64) pc = ins.target; break; }
                    case 0x37u: case 0x44u: { const auto b = pop(), a = pop(); if (a.u64 < b.u64) pc = ins.target; break; }
                    case 0x45u: { // switch
                        const uint32_t v = pop().as_u32();
                        if (v < ins.targets.size()) pc = ins.targets[v];
                        break;
                    }
                    case 0x46u: case 0x47u: { // ldind.i1 / ldind.u1
                        const auto r = pop();
                        if (r.kind != SlotKind::Ref) raise_null_ref();
                        if (r.ref.kind == RefKind::DataPtr) {
                            const uint8_t b = read_backing_byte(r.ref.backing, r.ref.owner, r.ref.byte_offset);
                            eval.push_back(op == 0x46u ? Slot::make_i32(static_cast<int8_t>(b)) : Slot::make_u32(b));
                        } else {
                            eval.push_back(slot_of_ref(r.ref));
                        }
                        break;
                    }
                    case 0x48u: case 0x49u: { // ldind.i2 / ldind.u2 (char!)
                        const auto r = pop();
                        if (r.kind != SlotKind::Ref) raise_null_ref();
                        if (r.ref.kind == RefKind::DataPtr) {
                            const uint8_t b0 = read_backing_byte(r.ref.backing, r.ref.owner, r.ref.byte_offset);
                            const uint8_t b1 = read_backing_byte(r.ref.backing, r.ref.owner, r.ref.byte_offset + 1);
                            const uint16_t u = static_cast<uint16_t>(b0 | (uint16_t{b1} << 8));
                            eval.push_back(op == 0x48u ? Slot::make_i32(static_cast<int16_t>(u)) : Slot::make_u32(u));
                        } else {
                            eval.push_back(slot_of_ref(r.ref));
                        }
                        break;
                    }
                    case 0x4au: case 0x4bu: case 0x4cu: case 0x4du: case 0x50u: { // ldind.i4/u4/i8/i/ref
                        const auto r = pop();
                        if (r.kind != SlotKind::Ref) raise_null_ref();
                        eval.push_back(slot_of_ref(r.ref));
                        break;
                    }
                    case 0x51u: case 0x52u: case 0x53u: case 0x54u: case 0x55u: { // stind.ref/i1/i2/i4/i8
                        const auto val = pop();
                        const auto r = pop();
                        if (r.kind != SlotKind::Ref) raise_null_ref();
                        if (r.ref.kind == RefKind::DataPtr) {
                            if (op == 0x52u) {
                                write_backing_byte(r.ref.backing, r.ref.owner, r.ref.byte_offset, static_cast<uint8_t>(val.u64));
                            } else if (op == 0x53u) {
                                write_backing_byte(r.ref.backing, r.ref.owner, r.ref.byte_offset, static_cast<uint8_t>(val.u64 & 0xffu));
                                write_backing_byte(r.ref.backing, r.ref.owner, r.ref.byte_offset + 1, static_cast<uint8_t>((val.u64 >> 8) & 0xffu));
                            } else throw StorageError{5, "unsupported DataPtr stind"};
                        } else {
                            slot_of_ref(r.ref) = val;
                        }
                        break;
                    }
                    case 0x58u: { // add (supports Ref + Int byte offset!)
                        const auto b = pop(), a = pop();
                        if (a.kind == SlotKind::Ref && a.ref.kind == RefKind::DataPtr) {
                            Slot out = a;
                            out.ref.byte_offset = static_cast<uint32_t>(static_cast<int64_t>(out.ref.byte_offset) + b.as_i64());
                            eval.push_back(out);
                        } else if (b.kind == SlotKind::Ref && b.ref.kind == RefKind::DataPtr) {
                            Slot out = b;
                            out.ref.byte_offset = static_cast<uint32_t>(static_cast<int64_t>(out.ref.byte_offset) + a.as_i64());
                            eval.push_back(out);
                        } else {
                            eval.push_back(Slot::make_i64(a.as_i64() + b.as_i64()));
                        }
                        break;
                    }
                    case 0x59u: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_i64(a.as_i64() - b.as_i64())); break; }
                    case 0x5au: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_i64(a.as_i64() * b.as_i64())); break; }
                    case 0x5bu: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_i64(a.as_i64() / b.as_i64())); break; }
                    case 0x5cu: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_u64(a.u64 / b.u64)); break; }
                    case 0x5du: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_i64(a.as_i64() % b.as_i64())); break; }
                    case 0x5eu: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_u64(a.u64 % b.u64)); break; }
                    case 0x5fu: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_u64(a.u64 & b.u64)); break; }
                    case 0x60u: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_u64(a.u64 | b.u64)); break; }
                    case 0x61u: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_u64(a.u64 ^ b.u64)); break; }
                    case 0x62u: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_u64(a.u64 << (b.u64 & 63u))); break; }
                    case 0x63u: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_i64(a.as_i64() >> (b.u64 & 63u))); break; }
                    case 0x64u: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_u64(a.u64 >> (b.u64 & 63u))); break; }
                    case 0x65u: { eval.push_back(Slot::make_i64(-pop().as_i64())); break; }
                    case 0x66u: { eval.push_back(Slot::make_u64(~pop().u64)); break; }
                    case 0x67u: eval.push_back(Slot::make_i32(static_cast<int8_t>(pop().as_i32()))); break;
                    case 0x68u: eval.push_back(Slot::make_i32(static_cast<int16_t>(pop().as_i32()))); break;
                    case 0x69u: eval.push_back(Slot::make_i32(pop().as_i32())); break;
                    case 0x6au: eval.push_back(Slot::make_i64(pop().as_i64())); break;
                    case 0x6bu: { // conv.r4
                        const float f = static_cast<float>(pop().as_i64());
                        uint32_t bits = 0; std::memcpy(&bits, &f, 4);
                        eval.push_back(Slot::make_f32(bits));
                        break;
                    }
                    case 0x6cu: { // conv.r8
                        const double d = static_cast<double>(pop().as_i64());
                        uint64_t bits = 0; std::memcpy(&bits, &d, 8);
                        eval.push_back(Slot::make_f64(bits));
                        break;
                    }
                    case 0x6du: eval.push_back(Slot::make_u32(pop().as_u32())); break; // conv.u4
                    case 0x6eu: eval.push_back(Slot::make_u64(pop().u64)); break; // conv.u8
                    case 0x76u: { // conv.r.un
                        const double d = static_cast<double>(pop().u64);
                        uint64_t bits = 0; std::memcpy(&bits, &d, 8);
                        eval.push_back(Slot::make_f64(bits));
                        break;
                    }
                    case 0xb3u: case 0xb5u: case 0xb7u: case 0xb9u: case 0xd4u:
                        eval.push_back(Slot::make_i64(pop().as_i64())); break;
                    case 0xb4u: case 0xb6u: case 0xb8u: case 0xbau: case 0xd5u:
                        eval.push_back(Slot::make_u64(pop().u64)); break;
                    case 0xd1u: eval.push_back(Slot::make_u32(static_cast<uint16_t>(pop().as_u32()))); break;
                    case 0xd2u: eval.push_back(Slot::make_u32(static_cast<uint8_t>(pop().as_u32()))); break;
                    case 0xd3u: { // conv.i
                        const auto v = pop();
                        eval.push_back(v.kind == SlotKind::Ref ? v : Slot::make_i64(v.as_i64()));
                        break;
                    }
                    case 0xd6u: case 0xd7u: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_i64(a.as_i64() + b.as_i64())); break; }
                    case 0xd8u: case 0xd9u: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_i64(a.as_i64() * b.as_i64())); break; }
                    case 0xdau: case 0xdbu: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_i64(a.as_i64() - b.as_i64())); break; }
                    case 0xe0u: { // conv.u
                        const auto v = pop();
                        eval.push_back(v.kind == SlotKind::Ref ? v : Slot::make_u64(v.u64));
                        break;
                    }
                    case 0xfe01u: { // ceq
                        const auto b = pop(), a = pop();
                        const bool eq = (a.kind == b.kind && a.u64 == b.u64) ||
                            ((a.kind == SlotKind::Null && b.kind == SlotKind::Int && b.u64 == 0) ||
                             (b.kind == SlotKind::Null && a.kind == SlotKind::Int && a.u64 == 0));
                        eval.push_back(Slot::make_bool(eq));
                        break;
                    }
                    case 0xfe02u: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_bool(a.as_i64() > b.as_i64())); break; }
                    case 0xfe03u: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_bool(a.u64 > b.u64)); break; }
                    case 0xfe04u: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_bool(a.as_i64() < b.as_i64())); break; }
                    case 0xfe05u: { const auto b = pop(), a = pop(); eval.push_back(Slot::make_bool(a.u64 < b.u64)); break; }
                    case 0xfe0fu: { // localloc
                        const uint64_t n = pop().u64;
                        if (n > 65536u) throw StorageError{7, "CoreLib localloc limit"};
                        locallocs.emplace_back(static_cast<size_t>(n), uint8_t{0});
                        RefVal rv{};
                        rv.kind = RefKind::DataPtr;
                        rv.backing = SpanBacking::Localloc;
                        rv.owner = static_cast<uint32_t>(locallocs.size());
                        rv.byte_offset = 0;
                        rv.byte_limit = static_cast<uint32_t>(n);
                        eval.push_back(Slot::make_ref(rv));
                        break;
                    }
                    case 0xfe15u: { // initobj
                        const auto r = pop();
                        if (r.kind != SlotKind::Ref) raise_null_ref();
                        if (r.ref.kind == RefKind::IgnoredField) break;
                        Slot& tgt = slot_of_ref(r.ref);
                        if (ins.operand == g.td_value_sb) {
                            const uint32_t vi = ensure_vsb(tgt);
                            vsbs[vi] = VsbObj{};
                        } else {
                            tgt = Slot::make_null();
                        }
                        break;
                    }
                    case 0xfe16u: break; // constrained prefix already attached to next callvirt
                    case 0x71u: { // ldobj
                        const auto r = pop();
                        if (r.kind != SlotKind::Ref) raise_null_ref();
                        eval.push_back(slot_of_ref(r.ref));
                        break;
                    }
                    case 0x81u: { // stobj
                        const auto val = pop();
                        const auto r = pop();
                        if (r.kind != SlotKind::Ref) raise_null_ref();
                        if (r.ref.kind == RefKind::IgnoredField) break;
                        slot_of_ref(r.ref) = val;
                        break;
                    }
                    case 0x72u: { // ldstr
                        const auto txt = g.user_strings.read_with_control_flags(ins.operand, 0, 65536u);
                        eval.push_back(Slot::make_str(host.strings->create(txt)));
                        break;
                    }
                    case 0x74u: case 0x75u: { // castclass / isinst (pass-through for known types)
                        break;
                    }
                    case 0x7au: { // throw
                        const auto ex = pop();
                        if (ex.kind != SlotKind::Exception) raise_null_ref();
                        throw ThrownException{ex.as_u32()};
                    }
                    case 0x7bu: { // ldfld
                        const auto obj = pop();
                        eval.push_back(read_field(obj, ins.operand));
                        break;
                    }
                    case 0x7cu: { // ldflda
                        const auto obj = pop();
                        if (obj.kind == SlotKind::Ref && ins.operand == g.f_vsb_chars) {
                            const uint32_t vi = ensure_vsb(slot_of_ref(obj.ref));
                            RefVal rv{}; rv.kind = RefKind::VsbCharsField; rv.slot_idx = vi;
                            eval.push_back(Slot::make_ref(rv));
                            break;
                        }
                        if (obj.kind == SlotKind::Stream || obj.kind == SlotKind::TextStream) {
                            RefVal rv{}; rv.kind = RefKind::IgnoredField;
                            eval.push_back(Slot::make_ref(rv));
                            break;
                        }
                        throw StorageError{5, "unsupported CoreLib ldflda"};
                    }
                    case 0x7du: { // stfld
                        const auto val = pop();
                        const auto obj = pop();
                        write_field(obj, ins.operand, val);
                        break;
                    }
                    case 0x7eu: eval.push_back(read_static_field(ins.operand)); break; // ldsfld
                    case 0x80u: (void)pop(); break; // stsfld (unused in instance paths)
                    case 0x8du: { // newarr
                        const int32_t len = pop().as_i32();
                        if (len < 0) throw ThrownException{throw_managed(g.td_exception, "System.OverflowException", u"Arithmetic operation resulted in an overflow.")};
                        if (ins.operand == g.td_byte) eval.push_back(Slot::make_barr(host.bytes->create(len)));
                        else if (ins.operand == g.td_char) eval.push_back(Slot::make_carr(host.chars->create(len)));
                        else throw StorageError{5, "unsupported CoreLib newarr element"};
                        break;
                    }
                    case 0x8eu: { // ldlen
                        const auto arr = pop();
                        if (arr.kind == SlotKind::Null) raise_null_ref();
                        if (arr.kind == SlotKind::ByteArray) eval.push_back(Slot::make_u32(host.bytes->size(arr.as_u32())));
                        else if (arr.kind == SlotKind::CharArray) eval.push_back(Slot::make_u32(host.chars->size(arr.as_u32())));
                        else throw StorageError{5, "unsupported CoreLib ldlen"};
                        break;
                    }
                    case 0x8fu: { // ldelema
                        const int32_t idx = pop().as_i32();
                        const auto arr = pop();
                        if (arr.kind == SlotKind::Null) raise_null_ref();
                        if (arr.kind == SlotKind::CharArray) {
                            const uint32_t sz = host.chars->size(arr.as_u32());
                            if (idx < 0 || static_cast<uint32_t>(idx) > sz) raise_index_oob();
                            RefVal rv{};
                            rv.kind = RefKind::DataPtr;
                            rv.backing = SpanBacking::CharArray;
                            rv.owner = arr.as_u32();
                            rv.byte_offset = static_cast<uint32_t>(idx) * 2u;
                            rv.byte_limit = sz * 2u;
                            eval.push_back(Slot::make_ref(rv));
                        } else if (arr.kind == SlotKind::ByteArray) {
                            const uint32_t sz = host.bytes->size(arr.as_u32());
                            if (idx < 0 || static_cast<uint32_t>(idx) > sz) raise_index_oob();
                            RefVal rv{};
                            rv.kind = RefKind::DataPtr;
                            rv.backing = SpanBacking::ByteArray;
                            rv.owner = arr.as_u32();
                            rv.byte_offset = static_cast<uint32_t>(idx);
                            rv.byte_limit = sz;
                            eval.push_back(Slot::make_ref(rv));
                        } else throw StorageError{5, "unsupported CoreLib ldelema"};
                        break;
                    }
                    case 0x90u: case 0x91u: { // ldelem.i1 / ldelem.u1
                        const int32_t idx = pop().as_i32();
                        const auto arr = pop();
                        if (arr.kind != SlotKind::ByteArray) raise_null_ref();
                        if (idx < 0 || static_cast<uint32_t>(idx) >= host.bytes->size(arr.as_u32())) raise_index_oob();
                        const uint8_t b = host.bytes->read(arr.as_u32(), static_cast<uint32_t>(idx));
                        eval.push_back(op == 0x90u ? Slot::make_i32(static_cast<int8_t>(b)) : Slot::make_u32(b));
                        break;
                    }
                    case 0x92u: case 0x93u: { // ldelem.i2 / ldelem.u2 (char)
                        const int32_t idx = pop().as_i32();
                        const auto arr = pop();
                        if (arr.kind != SlotKind::CharArray) raise_null_ref();
                        if (idx < 0 || static_cast<uint32_t>(idx) >= host.chars->size(arr.as_u32())) raise_index_oob();
                        const uint16_t c = host.chars->read(arr.as_u32(), static_cast<uint32_t>(idx));
                        eval.push_back(op == 0x92u ? Slot::make_i32(static_cast<int16_t>(c)) : Slot::make_u32(c));
                        break;
                    }
                    case 0x9cu: { // stelem.i1
                        const uint8_t v = static_cast<uint8_t>(pop().u64);
                        const int32_t idx = pop().as_i32();
                        const auto arr = pop();
                        if (arr.kind != SlotKind::ByteArray) raise_null_ref();
                        if (idx < 0 || static_cast<uint32_t>(idx) >= host.bytes->size(arr.as_u32())) raise_index_oob();
                        host.bytes->write(arr.as_u32(), static_cast<uint32_t>(idx), v);
                        break;
                    }
                    case 0x9du: { // stelem.i2 (char)
                        const uint16_t v = static_cast<uint16_t>(pop().u64);
                        const int32_t idx = pop().as_i32();
                        const auto arr = pop();
                        if (arr.kind != SlotKind::CharArray) raise_null_ref();
                        if (idx < 0 || static_cast<uint32_t>(idx) >= host.chars->size(arr.as_u32())) raise_index_oob();
                        host.chars->write(arr.as_u32(), static_cast<uint32_t>(idx), v);
                        break;
                    }
                    case 0xd0u: { // ldtoken
                        eval.push_back(Slot::make_u32(ins.operand));
                        break;
                    }
                    case 0xddu: case 0xdeu: { // leave / leave.s
                        eval.clear();
                        const uint32_t target = ins.target;
                        bool ran_finally = false;
                        for (const auto& h : fn.handlers) {
                            if (h.catch_type) continue; // only finally
                            if (cur_pc >= h.begin && cur_pc < h.end &&
                                (target < h.begin || target >= h.end)) {
                                fin_stack.push_back(PendingFinally{false, target, 0, h.handler_end});
                                pc = h.handler;
                                ran_finally = true;
                                break;
                            }
                        }
                        if (!ran_finally) pc = target;
                        break;
                    }
                    case 0xdcu: { // endfinally
                        if (fin_stack.empty()) throw StorageError{3, "unmatched CoreLib endfinally"};
                        const auto pf = fin_stack.back();
                        fin_stack.pop_back();
                        if (pf.is_throw) {
                            uint32_t next_pc = 0;
                            if (dispatch_exception(pf.handler_end, pf.ex_idx, next_pc)) {
                                pc = next_pc;
                            } else {
                                throw ThrownException{pf.ex_idx};
                            }
                        } else {
                            // Check if any outer finally still needs to run before reaching resume_pc
                            bool ran_outer = false;
                            for (const auto& h : fn.handlers) {
                                if (h.catch_type) continue;
                                if (pf.handler_end >= h.begin && pf.handler_end < h.end &&
                                    (pf.resume_pc < h.begin || pf.resume_pc >= h.end)) {
                                    fin_stack.push_back(PendingFinally{false, pf.resume_pc, 0, h.handler_end});
                                    pc = h.handler;
                                    ran_outer = true;
                                    break;
                                }
                            }
                            if (!ran_outer) pc = pf.resume_pc;
                        }
                        break;
                    }
                    case 0x28u: case 0x6fu: case 0x73u: { // call / callvirt / newobj
                        const uint32_t ct = ins.operand;
                        const bool is_newobj = (op == 0x73u);
                        const bool is_virt = (op == 0x6fu);

                        // 1. Check intrinsic
                        const auto iit = g.intrinsics.find(ct);
                        if (iit != g.intrinsics.end()) {
                            const auto& ib = iit->second;
                            const uint32_t argc = ib.sig.param_count + ((ib.sig.has_this && !is_newobj) ? 1u : 0u);
                            std::vector<Slot> cargs(argc);
                            for (uint32_t k = argc; k > 0; --k) cargs[k - 1] = pop();
                            Slot res = exec_intrinsic(ib, cargs, mtok, ins.il, ct, ins.constraint, op);
                            if (is_newobj || !ib.sig.returns_void) eval.push_back(std::move(res));
                            break;
                        }

                        // 2. Real CoreLib IL MethodDef
                        if ((ct >> 24) != 0x06u) throw StorageError{5, "unbound CoreLib text stream callee"};
                        const auto& csig = g.body_sigs.count(ct) ? g.body_sigs.at(ct) : parse_method_sig(g.core, ct);
                        const uint32_t argc = csig.param_count + ((csig.has_this && !is_newobj) ? 1u : 0u);
                        std::vector<Slot> cargs(argc);
                        for (uint32_t k = argc; k > 0; --k) cargs[k - 1] = pop();

                        if (is_newobj) {
                            // Exception or managed object newobj inside CoreLib
                            const uint32_t owner_td = g.core.owners.at(ct);
                            ExObj ex{};
                            ex.td = owner_td;
                            ex.type_name = full_type_name(g.core, owner_td);
                            exceptions.push_back(std::move(ex));
                            const uint32_t ex_idx = static_cast<uint32_t>(exceptions.size() - 1);
                            Slot self{};
                            self.kind = SlotKind::Exception;
                            self.u64 = ex_idx;
                            std::vector<Slot> ctor_args;
                            ctor_args.reserve(cargs.size() + 1);
                            ctor_args.push_back(self);
                            for (auto& a : cargs) ctor_args.push_back(std::move(a));
                            (void)exec_body(ct, std::move(ctor_args), mtok, ins.il, ct);
                            eval.push_back(self);
                            break;
                        }

                        uint32_t target_tok = ct;
                        if (is_virt && !cargs.empty()) {
                            if (cargs[0].kind == SlotKind::Null) raise_null_ref();
                            target_tok = resolve_virtual(ct, cargs[0]);
                        }
                        // Re-check if virtual override is an intrinsic
                        const auto vit = g.intrinsics.find(target_tok);
                        if (vit != g.intrinsics.end()) {
                            Slot res = exec_intrinsic(vit->second, cargs, mtok, ins.il, ct, ins.constraint, op);
                            if (!vit->second.sig.returns_void) eval.push_back(std::move(res));
                            break;
                        }
                        Slot res = exec_body(target_tok, std::move(cargs), mtok, ins.il, ct);
                        if (!csig.returns_void) eval.push_back(std::move(res));
                        break;
                    }
                    default:
                        throw StorageError{5, "unsupported CoreLib text stream IL opcode"};
                    }
                } catch (const ThrownException& te) {
                    uint32_t next_pc = 0;
                    if (dispatch_exception(cur_pc, te.ex_idx, next_pc)) {
                        pc = next_pc;
                    } else {
                        throw;
                    }
                }
            }
            throw StorageError{3, "fell off end of CoreLib text stream method"};
        } catch (...) {
            emit(caller_tok, caller_il, caller_op, mtok, mname, "unwind");
            throw;
        }
    }
};

}  // namespace stream_text_il

LinkedStreamText::Arg LinkedStreamText::invoke(Host& host, uint32_t receiver_handle,
                                               const std::vector<Arg>& args,
                                               const Observer* observer,
                                               Failure& failure) const {
    using namespace stream_text_il;
    failure = {};
    Runner runner(*graph_, host, observer);

    std::vector<Slot> call_args;
    call_args.reserve(args.size() + 1);
    call_args.push_back(Slot::make_text(receiver_handle));
    for (size_t i = 0; i < args.size(); ++i) {
        const auto& a = args[i];
        const Kind pk = i < request_.signature.parameters.size() ? request_.signature.parameters[i].kind : a.kind;
        switch (pk) {
        case Kind::IoRecord:
            call_args.push_back(Slot::make_stream(static_cast<uint32_t>(a.bits)));
            break;
        case Kind::Encoding:
            call_args.push_back(Slot::make_enc(static_cast<uint32_t>(a.bits)));
            break;
        case Kind::String:
            call_args.push_back(Slot::make_str(static_cast<uint32_t>(a.bits)));
            break;
        case Kind::CharArray:
            call_args.push_back(Slot::make_carr(static_cast<uint32_t>(a.bits)));
            break;
        case Kind::ByteArray:
            call_args.push_back(Slot::make_barr(static_cast<uint32_t>(a.bits)));
            break;
        case Kind::CharSpan:
        case Kind::ReadOnlyCharSpan: {
            SpanVal sv{};
            sv.elem = SpanElem::Char;
            sv.readonly = (pk == Kind::ReadOnlyCharSpan);
            sv.offset = a.index;
            sv.length = a.count;
            const uint32_t raw_id = static_cast<uint32_t>(a.bits);
            if (raw_id & 0x80000000u) {
                sv.backing = SpanBacking::String;
                sv.owner = raw_id & 0x7fffffffu;
            } else if (raw_id) {
                sv.backing = SpanBacking::CharArray;
                sv.owner = raw_id;
            }
            call_args.push_back(Slot::make_span(sv));
            break;
        }
        case Kind::I64:
            call_args.push_back(Slot::make_i64(static_cast<int64_t>(a.bits)));
            break;
        case Kind::F32:
            call_args.push_back(Slot::make_f32(static_cast<uint32_t>(a.bits)));
            break;
        case Kind::F64:
            call_args.push_back(Slot::make_f64(a.bits));
            break;
        default:
            call_args.push_back(Slot::make_i32(static_cast<int32_t>(a.bits)));
            break;
        }
    }

    uint32_t entry_tok = graph_->entry_token;
    if (!request_.construct) {
        entry_tok = runner.resolve_virtual(entry_tok, call_args[0]);
    }

    try {
        const Slot res = runner.exec_body(entry_tok, std::move(call_args), 0, 0, request_.token);
        Arg out{};
        out.kind = request_.signature.result.kind;
        out.bits = res.u64;
        return out;
    } catch (const ThrownException& te) {
        const auto& ex = runner.exceptions.at(te.ex_idx);
        failure.status = 6;
        failure.type = ex.type_name;
        failure.message = ex.message;
        failure.param = ex.param;
        return {};
    }
}

}  // namespace novaclr::vm::typed
