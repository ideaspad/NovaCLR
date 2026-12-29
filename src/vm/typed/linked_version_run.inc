// Included by linked_version.inc (compiled via linked_resource.cpp).
// Executes verified .NET 10.0.14 CoreLib IL for System.Version and its closed helper graph.

namespace version_il {

enum class Tag : uint8_t {
    Empty,
    I32,
    I64,
    Version,
    PendingVersion,
    Object,      // non-null non-Version object (e.g. passed to CompareTo/Equals(object))
    String,
    BoxedInt,    // boxed Int32 (for SR.Format and ArgumentOutOfRangeException)
    Exception,
    Ref,         // byte-addressed reference into String/CharSpan/ByteSpan/Scratch/RvaData
    SlotRef,     // managed reference to an Activation slot
    Span,        // value type Span<T> / ReadOnlySpan<T> (stored in spans_ vector)
    Tuple2,      // ValueTuple<uint, uint>
    TypeToken,   // RuntimeTypeHandle / System.Type identity
    InvariantCulture,
    InvariantInfo,
    Utf8Encoding,
};

enum class BufKind : uint8_t {
    None,
    String,
    CharSpan,
    ByteSpan,
    Scratch,
    RvaCountDigits,
    RvaLog2DeBruijn,
    RvaTwoDigitsBytes,
};

struct BufRef {
    BufKind kind = BufKind::None;
    uint32_t owner = 0;      // StringPool id, Chars/Bytes owner id, or Scratch buffer index
    uint32_t base_byte = 0;  // base byte offset in Chars/Bytes
    uint32_t limit_byte = 0; // total byte length of the underlying view
    uint32_t offset = 0;     // current byte offset in [0, limit_byte]
    uint8_t elem_tag = 0;    // element tag (3=char, 5=byte, 6=short, 8=int, 10=long)
    bool writable = false;
};

struct SpanVal {
    BufRef ref{};
    uint32_t length = 0; // element count
};

struct ExcVal {
    const char* type = nullptr;
    uint32_t message = 0;
    uint32_t parameter = 0;
    uint32_t actual = 0;
    bool has_actual = false;
    uint32_t arity = 0;
};

struct Val {
    Tag tag = Tag::Empty;
    uint64_t bits = 0;
    uint32_t aux = 0; // extra payload (tuple item2, or Span/Ref/Exc/Pending index)
};

inline int32_t sign_extend_elem(uint64_t raw, uint8_t elem_tag) {
    switch (elem_tag) {
    case 4: return static_cast<int8_t>(raw & 0xffu);
    case 6: return static_cast<int16_t>(raw & 0xffffu);
    default: return static_cast<int32_t>(raw & 0xffffffffu);
    }
}

}  // namespace version_il

struct LinkedVersion::Activation {
    using Tag = version_il::Tag;
    using BufKind = version_il::BufKind;
    using BufRef = version_il::BufRef;
    using SpanVal = version_il::SpanVal;
    using ExcVal = version_il::ExcVal;
    using Val = version_il::Val;
    using Service = version_il::Service;
    using FieldKind = version_il::FieldKind;
    using MethodNode = version_il::MethodNode;
    static constexpr uint8_t mask_bits_unused = 0;
    static constexpr uint32_t mask = version_il::mask;
    static constexpr uint8_t tag_dont_negate = version_il::tag_dont_negate;
    static constexpr uint8_t tag_negate = version_il::tag_negate;
    static void require(bool c, const char* r) { version_il::require(c, r); }
    static uint8_t elem_size_bytes(uint8_t t) { return version_il::elem_size_bytes(t); }
    const LinkedVersion::Program& prog;
    AppDomainState& domain;
    StringPool& strings;
    Chars& chars;
    Bytes& bytes;
    uint64_t& budget;
    const LinkedManifest::Trace& trace;
    const LinkedVersion::Resource& resource;

    std::vector<Val> slots;
    std::vector<BufRef> refs;
    std::vector<SpanVal> spans;
    std::vector<std::vector<uint8_t>> scratches;
    std::vector<std::array<int32_t, 4>> pending_versions;
    std::vector<ExcVal> exceptions;
    bool invariant_info_cached = true;

    // Last exception throw site inside CoreLib IL
    const Method* throw_method = nullptr;
    uint32_t throw_il = 0;

    uint32_t add_ref(const BufRef& r) {
        if (refs.size() >= 65536) throw ir::Error{7, 0, 0, "version reference limit", &prog.core->image};
        refs.push_back(r);
        return static_cast<uint32_t>(refs.size() - 1);
    }

    uint32_t add_span(const SpanVal& s) {
        if (spans.size() >= 65536) throw ir::Error{7, 0, 0, "version span limit", &prog.core->image};
        spans.push_back(s);
        return static_cast<uint32_t>(spans.size() - 1);
    }

    uint32_t add_pending() {
        if (pending_versions.size() >= 1024) throw ir::Error{7, 0, 0, "version constructor limit", &prog.core->image};
        pending_versions.push_back({0, 0, 0, 0});
        return static_cast<uint32_t>(pending_versions.size() - 1);
    }

    uint32_t add_exc(const ExcVal& e) {
        if (exceptions.size() >= 256) throw ir::Error{7, 0, 0, "version exception limit", &prog.core->image};
        exceptions.push_back(e);
        return static_cast<uint32_t>(exceptions.size() - 1);
    }

    const BufRef& get_ref(const Val& v) const {
        require(v.tag == Tag::Ref && v.aux < refs.size(), "invalid version buffer ref");
        return refs[v.aux];
    }

    SpanVal& get_span(const Val& v) {
        require(v.tag == Tag::Span && v.aux < spans.size(), "invalid version span");
        return spans[v.aux];
    }

    const SpanVal& get_span_c(const Val& v) const {
        require(v.tag == Tag::Span && v.aux < spans.size(), "invalid version span");
        return spans[v.aux];
    }

    Val& deref_slot(const Val& v) {
        require(v.tag == Tag::SlotRef && v.bits < slots.size(), "invalid version slot ref");
        return slots[static_cast<size_t>(v.bits)];
    }

    void read_bytes(const BufRef& r, uint8_t* dst, uint32_t count) const {
        if (!count) return;
        require(r.offset <= r.limit_byte && count <= r.limit_byte - r.offset, "version buffer read out of range");
        switch (r.kind) {
        case BufKind::String: {
            const auto& s = strings.text(r.owner);
            for (uint32_t i = 0; i < count; ++i) {
                const uint32_t pos = r.offset + i;
                const uint16_t ch = static_cast<uint16_t>(s.at(pos >> 1));
                dst[i] = static_cast<uint8_t>((pos & 1u) ? (ch >> 8) : (ch & 0xffu));
            }
            return;
        }
        case BufKind::CharSpan: {
            for (uint32_t i = 0; i < count; ++i) {
                const uint32_t pos = r.base_byte + r.offset + i;
                const uint16_t ch = chars.read(r.owner, pos >> 1, &strings);
                dst[i] = static_cast<uint8_t>((pos & 1u) ? (ch >> 8) : (ch & 0xffu));
            }
            return;
        }
        case BufKind::ByteSpan: {
            for (uint32_t i = 0; i < count; ++i) {
                dst[i] = bytes.read(r.owner, r.base_byte + r.offset + i);
            }
            return;
        }
        case BufKind::Scratch: {
            const auto& buf = scratches.at(r.owner);
            for (uint32_t i = 0; i < count; ++i) dst[i] = buf.at(r.offset + i);
            return;
        }
        case BufKind::RvaCountDigits:
            for (uint32_t i = 0; i < count; ++i) dst[i] = prog.rva_count_digits.at(r.offset + i);
            return;
        case BufKind::RvaLog2DeBruijn:
            for (uint32_t i = 0; i < count; ++i) dst[i] = prog.rva_log2_debruijn.at(r.offset + i);
            return;
        case BufKind::RvaTwoDigitsBytes:
            for (uint32_t i = 0; i < count; ++i) dst[i] = prog.rva_two_digits_bytes.at(r.offset + i);
            return;
        default:
            require(false, "invalid version read buffer");
        }
    }

    void write_bytes(const BufRef& r, const uint8_t* src, uint32_t count) {
        if (!count) return;
        require(r.writable && r.offset <= r.limit_byte && count <= r.limit_byte - r.offset,
                "version buffer write out of range");
        switch (r.kind) {
        case BufKind::CharSpan: {
            require((r.offset & 1u) == 0 && (count & 1u) == 0 && (r.base_byte & 1u) == 0,
                    "unaligned char span write");
            for (uint32_t i = 0; i < count; i += 2) {
                const uint16_t ch = static_cast<uint16_t>(src[i] | (static_cast<uint16_t>(src[i + 1]) << 8));
                chars.write(r.owner, (r.base_byte + r.offset + i) >> 1, ch);
            }
            return;
        }
        case BufKind::ByteSpan: {
            for (uint32_t i = 0; i < count; ++i) {
                bytes.write(r.owner, r.base_byte + r.offset + i, src[i]);
            }
            return;
        }
        case BufKind::Scratch: {
            auto& buf = scratches.at(r.owner);
            for (uint32_t i = 0; i < count; ++i) buf.at(r.offset + i) = src[i];
            return;
        }
        default:
            require(false, "invalid version write buffer");
        }
    }

    uint64_t read_elem(const BufRef& r, uint8_t tag) const {
        const uint8_t w = elem_size_bytes(tag);
        require(w != 0, "invalid version element size");
        uint8_t tmp[8]{};
        read_bytes(r, tmp, w);
        uint64_t v = 0;
        for (uint8_t i = 0; i < w; ++i) v |= static_cast<uint64_t>(tmp[i]) << (8u * i);
        if (tag == 6) return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v)));
        if (tag == 4) return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(v)));
        return v;
    }

    void write_elem(const BufRef& r, uint8_t tag, uint64_t value) {
        const uint8_t w = elem_size_bytes(tag);
        require(w != 0, "invalid version write element size");
        uint8_t tmp[8]{};
        for (uint8_t i = 0; i < w; ++i) tmp[i] = static_cast<uint8_t>((value >> (8u * i)) & 0xffu);
        write_bytes(r, tmp, w);
    }

    BufRef advance_ref(BufRef r, int64_t delta_bytes) const {
        const int64_t next = static_cast<int64_t>(r.offset) + delta_bytes;
        require(next >= 0 && static_cast<uint64_t>(next) <= r.limit_byte, "version pointer out of range");
        r.offset = static_cast<uint32_t>(next);
        return r;
    }

    uint8_t resolve_type_tag(uint32_t tok, uint8_t t0, uint8_t t1) const {
        if ((tok >> 24) == 2) {
            if (tok == prog.bool_type) return 2;
            if (tok == prog.char_type) return 3;
            if (tok == prog.byte_type) return 5;
            if (tok == prog.int16_type) return 6;
            if (tok == prog.int32_type) return 8;
            if (tok == prog.uint32_type) return 9;
            if (tok == prog.int64_type) return 10;
            return 0;
        }
        const auto it = prog.type_specs.find(tok);
        if (it == prog.type_specs.end()) return 0;
        if (it->second.var_kind == 1) return t0;
        if (it->second.var_kind == 2) return t1;
        return it->second.elem_tag;
    }

    uint32_t resolve_type_identity(uint32_t tok, uint8_t t0, uint8_t t1) const {
        if ((tok >> 24) == 2) return tok;
        const auto it = prog.type_specs.find(tok);
        require(it != prog.type_specs.end(), "unsupported version type token");
        if (it->second.var_kind == 1) {
            const uint32_t td = prog.primitive_typedef(t0);
            require(td != 0, "unsupported generic type token t0");
            return td;
        }
        if (it->second.var_kind == 2) {
            if (t1 == tag_dont_negate) return 0xfe000001u;
            if (t1 == tag_negate) return 0xfe000002u;
            const uint32_t td = prog.primitive_typedef(t1);
            require(td != 0, "unsupported generic type token t1");
            return td;
        }
        if (it->second.var_kind == 3) return 0xfe000001u; // DontNegate<short>
        return it->second.concrete_token ? it->second.concrete_token : tok;
    }

    std::u16string format_arg_text(const Val& v) const {
        if (v.tag == Tag::Empty) return {};
        if (v.tag == Tag::String) return v.bits ? strings.text(static_cast<uint32_t>(v.bits)) : std::u16string{};
        if (v.tag == Tag::BoxedInt || v.tag == Tag::I32) {
            const std::string s = std::to_string(static_cast<int32_t>(v.bits));
            return std::u16string(s.begin(), s.end());
        }
        require(false, "unsupported SR.Format argument");
        return {};
    }

    std::u16string apply_sr_format(std::u16string_view fmt, const std::u16string& a0,
                                   const std::u16string* a1) const {
        std::u16string out;
        out.reserve(fmt.size() + a0.size() + (a1 ? a1->size() : 0));
        for (size_t i = 0; i < fmt.size();) {
            if (fmt[i] == u'{' && i + 2 < fmt.size() && fmt[i + 2] == u'}') {
                if (fmt[i + 1] == u'0') { out += a0; i += 3; continue; }
                if (fmt[i + 1] == u'1' && a1) { out += *a1; i += 3; continue; }
            }
            if (fmt[i] == u'{' && i + 1 < fmt.size() && fmt[i + 1] == u'{') { out.push_back(u'{'); i += 2; continue; }
            if (fmt[i] == u'}' && i + 1 < fmt.size() && fmt[i + 1] == u'}') { out.push_back(u'}'); i += 2; continue; }
            out.push_back(fmt[i++]);
        }
        return out;
    }

    Val invoke_service(const MethodNode& callee, const std::vector<Val>& call_args,
                       uint8_t child_t0, uint8_t child_t1) {
        switch (callee.service) {
        case Service::ReturnFalse:
            return {Tag::I32, 0};
        case Service::RuntimeHelpersBitwiseEquatable:
            return {Tag::I32, (child_t0 == 3 || child_t0 == 5 || child_t0 == 6 || child_t0 == 8 || child_t0 == 10) ? 1u : 0u};
        case Service::RuntimeHelpersIsRefOrContainsRef:
            return {Tag::I32, 0};
        case Service::RuntimeHelpersCreateSpan: {
            require(call_args.size() == 1 && call_args[0].tag == Tag::TypeToken &&
                    call_args[0].bits == prog.count_digits_field && child_t0 == 10,
                    "unsupported CreateSpan field");
            BufRef r{};
            r.kind = BufKind::RvaCountDigits;
            r.limit_byte = static_cast<uint32_t>(prog.rva_count_digits.size());
            r.elem_tag = 10;
            return {Tag::Span, 0, add_span({r, 32u})};
        }
        case Service::TypeGetTypeFromHandle:
            require(call_args.size() == 1 && call_args[0].tag == Tag::TypeToken, "invalid RuntimeTypeHandle");
            return call_args[0];
        case Service::TypeOpEquality:
            require(call_args.size() == 2 && call_args[0].tag == Tag::TypeToken && call_args[1].tag == Tag::TypeToken,
                    "invalid Type.op_Equality");
            return {Tag::I32, call_args[0].bits == call_args[1].bits ? 1u : 0u};
        case Service::UnsafeAs: {
            require(call_args.size() == 1, "invalid Unsafe.As");
            if (call_args[0].tag == Tag::Ref) {
                BufRef r = get_ref(call_args[0]);
                if (child_t1) r.elem_tag = child_t1;
                return {Tag::Ref, 0, add_ref(r)};
            }
            return call_args[0];
        }
        case Service::UnsafeAdd: {
            require(call_args.size() == 2 && call_args[0].tag == Tag::Ref, "invalid Unsafe.Add");
            const uint8_t tag = child_t0 ? child_t0 : get_ref(call_args[0]).elem_tag;
            const uint8_t w = elem_size_bytes(tag);
            require(w != 0, "invalid Unsafe.Add width");
            const int64_t idx = call_args[1].tag == Tag::I64
                ? static_cast<int64_t>(call_args[1].bits)
                : static_cast<int64_t>(static_cast<int32_t>(call_args[1].bits));
            BufRef r = advance_ref(get_ref(call_args[0]), idx * static_cast<int64_t>(w));
            r.elem_tag = tag;
            return {Tag::Ref, 0, add_ref(r)};
        }
        case Service::UnsafeBitCast: {
            require(call_args.size() == 1, "invalid Unsafe.BitCast");
            const Val& v = call_args[0];
            if (v.tag == Tag::Span) {
                SpanVal s = get_span_c(v);
                if (child_t1) s.ref.elem_tag = child_t1;
                return {Tag::Span, 0, add_span(s)};
            }
            if (child_t1 == 6) {
                return {Tag::I32, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v.bits & 0xffffu)))};
            }
            if (child_t1 == 5) return {Tag::I32, v.bits & 0xffu};
            if (child_t1 == 3) return {Tag::I32, v.bits & 0xffffu};
            return {Tag::I32, static_cast<uint32_t>(v.bits)};
        }
        case Service::UnsafeCopyBlockUnaligned: {
            require(call_args.size() == 3 && call_args[0].tag == Tag::Ref && call_args[1].tag == Tag::Ref,
                    "invalid CopyBlockUnaligned");
            const uint32_t count = static_cast<uint32_t>(call_args[2].bits);
            require(count <= 64, "excessive CopyBlockUnaligned size");
            uint8_t tmp[64]{};
            read_bytes(get_ref(call_args[1]), tmp, count);
            write_bytes(get_ref(call_args[0]), tmp, count);
            return {};
        }
        case Service::StringFromSpan: {
            require(call_args.size() == 1 && call_args[0].tag == Tag::Span, "invalid String(ReadOnlySpan<char>)");
            const SpanVal& s = get_span_c(call_args[0]);
            std::u16string out(s.length, 0);
            if (s.length) {
                std::vector<uint8_t> raw(static_cast<size_t>(s.length) * 2u);
                read_bytes(s.ref, raw.data(), static_cast<uint32_t>(raw.size()));
                for (uint32_t i = 0; i < s.length; ++i) {
                    out[i] = static_cast<char16_t>(raw[2u * i] | (static_cast<uint16_t>(raw[2u * i + 1u]) << 8));
                }
            }
            return {Tag::String, strings.create(out)};
        }
        case Service::SrGetResourceString: {
            require(call_args.size() == 1 && call_args[0].tag == Tag::String && call_args[0].bits,
                    "invalid SR.GetResourceString");
            return {Tag::String, resource(*prog.core, static_cast<uint32_t>(call_args[0].bits))};
        }
        case Service::SrFormat1: {
            require(call_args.size() == 2 && call_args[0].tag == Tag::String && call_args[0].bits,
                    "invalid SR.Format(1)");
            const auto a0 = format_arg_text(call_args[1]);
            const auto text = apply_sr_format(strings.text(static_cast<uint32_t>(call_args[0].bits)), a0, nullptr);
            return {Tag::String, strings.create(text)};
        }
        case Service::SrFormat2: {
            require(call_args.size() == 3 && call_args[0].tag == Tag::String && call_args[0].bits,
                    "invalid SR.Format(2)");
            const auto a0 = format_arg_text(call_args[1]);
            const auto a1 = format_arg_text(call_args[2]);
            const auto text = apply_sr_format(strings.text(static_cast<uint32_t>(call_args[0].bits)), a0, &a1);
            return {Tag::String, strings.create(text)};
        }
        case Service::ArgOutOfRangeCtor3: {
            // (paramName, actualValue, message)
            require(call_args.size() == 3, "invalid ArgumentOutOfRangeException ctor");
            ExcVal e{};
            e.type = "System.ArgumentOutOfRangeException";
            e.parameter = call_args[0].tag == Tag::String ? static_cast<uint32_t>(call_args[0].bits) : 0u;
            e.has_actual = (call_args[1].tag == Tag::BoxedInt || call_args[1].tag == Tag::I32);
            e.actual = static_cast<uint32_t>(call_args[1].bits);
            e.message = call_args[2].tag == Tag::String ? static_cast<uint32_t>(call_args[2].bits) : 0u;
            e.arity = 3;
            return {Tag::Exception, 0, add_exc(e)};
        }
        case Service::ArgNullCtor1: {
            require(call_args.size() == 1, "invalid ArgumentNullException ctor");
            ExcVal e{};
            e.type = "System.ArgumentNullException";
            e.parameter = call_args[0].tag == Tag::String ? static_cast<uint32_t>(call_args[0].bits) : 0u;
            e.arity = 1;
            return {Tag::Exception, 0, add_exc(e)};
        }
        case Service::ArgCtor2: {
            // (message, paramName)
            require(call_args.size() == 2, "invalid ArgumentException ctor");
            ExcVal e{};
            e.type = "System.ArgumentException";
            e.message = call_args[0].tag == Tag::String ? static_cast<uint32_t>(call_args[0].bits) : 0u;
            e.parameter = call_args[1].tag == Tag::String ? static_cast<uint32_t>(call_args[1].bits) : 0u;
            e.arity = 2;
            return {Tag::Exception, 0, add_exc(e)};
        }
        case Service::FormatCtor1: {
            require(call_args.size() == 1, "invalid FormatException ctor");
            ExcVal e{};
            e.type = "System.FormatException";
            e.message = call_args[0].tag == Tag::String ? static_cast<uint32_t>(call_args[0].bits) : 0u;
            e.arity = 1;
            return {Tag::Exception, 0, add_exc(e)};
        }
        case Service::OverflowCtor1: {
            require(call_args.size() == 1, "invalid OverflowException ctor");
            ExcVal e{};
            e.type = "System.OverflowException";
            e.message = call_args[0].tag == Tag::String ? static_cast<uint32_t>(call_args[0].bits) : 0u;
            e.arity = 1;
            return {Tag::Exception, 0, add_exc(e)};
        }
        case Service::Utf8IsValid: {
            require(call_args.size() == 1 && call_args[0].tag == Tag::Span, "invalid Utf8.IsValid");
            const SpanVal& s = get_span_c(call_args[0]);
            std::vector<uint8_t> raw(s.length);
            read_bytes(s.ref, raw.data(), s.length);
            std::u16string tmp(s.length, 0);
            const auto dec = bcl::net10::encoding::Decoder(bcl::net10::encoding::Fallback::Strict)
                .convert(raw.data(), raw.size(), tmp.data(), tmp.size(), true);
            return {Tag::I32, (dec.completed && dec.status == bcl::net10::encoding::Status::Ok) ? 1u : 0u};
        }
        case Service::EncodingGetUtf8:
            return {Tag::Utf8Encoding, 1};
        case Service::EncodingGetString: {
            require(call_args.size() == 2 && call_args[0].tag == Tag::Utf8Encoding && call_args[1].tag == Tag::Span,
                    "invalid Encoding.GetString");
            const SpanVal& s = get_span_c(call_args[1]);
            std::vector<uint8_t> raw(s.length);
            read_bytes(s.ref, raw.data(), s.length);
            std::u16string out(s.length, 0);
            const auto dec = bcl::net10::encoding::Decoder(bcl::net10::encoding::Fallback::Strict)
                .convert(raw.data(), raw.size(), out.data(), out.size(), true);
            require(dec.completed && dec.status == bcl::net10::encoding::Status::Ok, "invalid UTF-8 bytes");
            out.resize(dec.written);
            return {Tag::String, strings.create(out)};
        }
        default:
            require(false, "unhandled version service");
            return {};
        }
    }

    uint32_t resolve_constrained_target(uint32_t constraint_tok, uint32_t member_tok,
                                        uint8_t t0, uint8_t t1, uint8_t& out_t0, uint8_t& out_t1) const {
        out_t0 = 0; out_t1 = 0;
        const auto ct_it = prog.type_specs.find(constraint_tok);
        require(ct_it != prog.type_specs.end(), "unsupported constrained type");
        const auto& cinfo = ct_it->second;

        // Object.ToString on Span<char> or ReadOnlySpan<char>
        if ((member_tok >> 24) == 6) {
            const auto& m = prog.core->image.methods.at((member_tok & mask) - 1);
            require(m.type == "System.Object" && m.name == "ToString", "unsupported constrained MethodDef");
            if (cinfo.var_kind == 4) { out_t0 = 3; return prog.span_to_string; }
            if (cinfo.var_kind == 5) { out_t0 = 3; return prog.ros_to_string; }
            if (cinfo.var_kind == 8) { out_t0 = t0; return prog.span_to_string; }
            if (cinfo.var_kind == 9) { out_t0 = t0; return prog.ros_to_string; }
            require(false, "unsupported constrained ToString receiver");
        }

        uint32_t mr_tok = member_tok;
        uint8_t spec_a0 = 0;
        if ((member_tok >> 24) == 43) {
            const auto ms_it = prog.method_specs.find(member_tok);
            require(ms_it != prog.method_specs.end(), "unsupported constrained MethodSpec");
            mr_tok = ms_it->second.method_token;
            spec_a0 = ms_it->second.arg0 == 0xfeu ? t0 : ms_it->second.arg0 == 0xffu ? t1 : ms_it->second.arg0;
        }
        const auto cr_it = prog.constrained_refs.find(mr_tok);
        require(cr_it != prog.constrained_refs.end(), "unsupported constrained MemberRef");
        const auto& name = cr_it->second.name;
        const uint8_t target_tag = cinfo.var_kind == 1 ? t0 : cinfo.var_kind == 2 ? t1 : cinfo.elem_tag;

        if (name == "CastFrom") {
            const uint8_t ptag = cr_it->second.param0_tag;
            if (target_tag == 3) return ptag == 3 ? prog.char_cast_from_char : prog.char_cast_from_uint;
            if (target_tag == 5) return ptag == 3 ? prog.byte_cast_from_char : prog.byte_cast_from_uint;
        } else if (name == "CastToUInt32") {
            if (target_tag == 3) return prog.char_cast_to_u32;
            if (target_tag == 5) return prog.byte_cast_to_u32;
        } else if (name == "IsNegative") {
            if (target_tag == 8) return prog.int32_is_neg;
        } else if (name == "op_Equality") {
            if (target_tag == 5) return prog.byte_op_eq;
            if (target_tag == 6) return prog.int16_op_eq;
            if (target_tag == 8) return prog.int32_op_eq;
        } else if (name == "NegateIfNeeded") {
            if (target_tag == tag_dont_negate) { out_t0 = t0; return prog.dont_negate_fn; }
            if (target_tag == tag_negate) { out_t0 = t0; return prog.negate_fn; }
        } else if (name == "get_IsSigned") {
            if (target_tag == 8) return prog.int32_is_signed;
        } else if (name == "get_MaxDigitCount") {
            if (target_tag == 8) return prog.int32_max_digits;
        } else if (name == "get_MaxValueDiv10") {
            if (target_tag == 8) return prog.int32_max_div10;
        } else if (name == "get_OverflowMessage") {
            if (target_tag == 8) return prog.int32_overflow_msg;
        } else if (name == "IsGreaterThanAsUnsigned") {
            if (target_tag == 8) return prog.int32_gt_unsigned;
        } else if (name == "MultiplyBy10") {
            if (target_tag == 8) return prog.int32_mul10;
        } else if (name == "get_Zero") {
            if (target_tag == 8) return prog.int32_zero;
        } else if (name == "get_One") {
            if (target_tag == 8) return prog.int32_one;
        } else if (name == "get_MaxValue") {
            if (target_tag == 8) return prog.int32_max_val;
        } else if (name == "op_Addition") {
            if (target_tag == 8) return prog.int32_op_add;
        } else if (name == "op_GreaterThan") {
            if (target_tag == 8) return prog.int32_op_gt;
        } else if (name == "op_UnaryNegation") {
            if (target_tag == 8) return prog.int32_op_neg;
        } else if (name == "CreateTruncating") {
            if (target_tag == 8) { out_t0 = spec_a0; return prog.int32_create_trunc; }
        } else if (name == "TryConvertToTruncating") {
            if (target_tag == 9) { out_t0 = spec_a0; return prog.uint32_try_conv_to_trunc; }
        }
        require(false, "unmapped constrained version call");
        return 0;
    }

    Val run(uint32_t method_token, const std::vector<Val>& args, uint8_t t0, uint8_t t1, uint32_t depth) {
        const auto& node = prog.node(method_token);
        const auto& fn = node.fn;
        const auto& method = *fn.method;
        if (!depth) throw ir::Error{7, method.token, 0, "version call depth", &prog.core->image};
        require(args.size() == node.arg_count, "version argument count mismatch");

        const size_t base = slots.size();
        const size_t locals_base = base + args.size();
        slots.insert(slots.end(), args.begin(), args.end());
        slots.resize(locals_base + method.local_count);

        std::vector<Val> stack;
        stack.reserve(method.max_stack ? method.max_stack : 8);
        const auto push = [&](const Val& v) {
            require(stack.size() < std::max<uint32_t>(method.max_stack, 8u), "version stack overflow");
            stack.push_back(v);
        };
        const auto pop = [&]() -> Val {
            require(!stack.empty(), "version stack underflow");
            Val v = stack.back();
            stack.pop_back();
            return v;
        };

        auto cleanup = [&]() { slots.resize(base); };

        for (uint32_t pc = 0;;) {
            require(pc < fn.code.size(), "version pc out of bounds");
            const auto& ins = fn.code[pc];
            if (!budget) {
                cleanup();
                throw ir::Error{7, method.token, ins.il, "version instruction budget", &prog.core->image};
            }
            --budget;
            bool jumped = false;

            switch (ins.op) {
            case 0x00: break; // nop
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                push(slots.at(base + ins.operand));
                break;
            case 0x0f: // ldarga.s
                push({Tag::SlotRef, static_cast<uint64_t>(base + ins.operand)});
                break;
            case 0x10: // starg.s
                slots.at(base + ins.operand) = pop();
                break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                push(slots.at(locals_base + ins.operand));
                break;
            case 0x12: // ldloca.s
                push({Tag::SlotRef, static_cast<uint64_t>(locals_base + ins.operand)});
                break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                slots.at(locals_base + ins.operand) = pop();
                break;
            case 0x14: // ldnull
                push({Tag::Empty, 0});
                break;
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c:
            case 0x1d: case 0x1e: case 0x1f: case 0x20:
                push({Tag::I32, ins.operand});
                break;
            case 0x25: { // dup
                const Val v = pop();
                push(v);
                push(v);
                break;
            }
            case 0x26: // pop
                (void)pop();
                break;
            case 0x2a: { // ret
                Val res{};
                if (node.has_return) res = pop();
                require(stack.empty(), "unbalanced version return stack");
                cleanup();
                return res;
            }
            case 0x2b: case 0x38: // br
                jumped = true;
                break;
            case 0x2c: case 0x2d: case 0x39: case 0x3a: {
                const Val v = pop();
                const bool truthy = (v.tag == Tag::Empty) ? false :
                    (v.tag == Tag::Version || v.tag == Tag::String || v.tag == Tag::Object ||
                     v.tag == Tag::I32 || v.tag == Tag::I64) ? (v.bits != 0) : true;
                jumped = (truthy == (ins.op == 0x2d || ins.op == 0x3a));
                break;
            }
            case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x33:
            case 0x34: case 0x35: case 0x36: case 0x37:
            case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f: case 0x40:
            case 0x41: case 0x42: case 0x43: case 0x44: {
                const Val r = pop();
                const Val l = pop();
                const uint32_t op = ins.op >= 0x3b ? (ins.op - 13u) : ins.op;
                if (l.tag == Tag::Version || r.tag == Tag::Version ||
                    l.tag == Tag::PendingVersion || r.tag == Tag::PendingVersion ||
                    l.tag == Tag::Empty || r.tag == Tag::Empty ||
                    l.tag == Tag::String || r.tag == Tag::String ||
                    l.tag == Tag::Object || r.tag == Tag::Object) {
                    const bool same = (l.tag == Tag::Empty && r.tag == Tag::Empty) ||
                                      (l.tag == r.tag && l.bits == r.bits && l.aux == r.aux) ||
                                      ((l.tag == Tag::Empty || !l.bits) && (r.tag == Tag::Empty || !r.bits) &&
                                       l.tag != Tag::PendingVersion && r.tag != Tag::PendingVersion);
                    if (op == 0x2e) jumped = same;
                    else if (op == 0x33) jumped = !same;
                    else require(false, "invalid reference comparison branch");
                } else if (l.tag == Tag::I64 || r.tag == Tag::I64) {
                    const uint64_t lu = l.bits, ru = r.bits;
                    const int64_t ls = static_cast<int64_t>(lu), rs = static_cast<int64_t>(ru);
                    switch (op) {
                    case 0x2e: jumped = lu == ru; break;
                    case 0x2f: jumped = ls >= rs; break;
                    case 0x30: jumped = ls > rs; break;
                    case 0x31: jumped = ls <= rs; break;
                    case 0x32: jumped = ls < rs; break;
                    case 0x33: jumped = lu != ru; break;
                    case 0x34: jumped = lu >= ru; break;
                    case 0x35: jumped = lu > ru; break;
                    case 0x36: jumped = lu <= ru; break;
                    case 0x37: jumped = lu < ru; break;
                    default: break;
                    }
                } else {
                    const uint32_t lu = static_cast<uint32_t>(l.bits);
                    const uint32_t ru = static_cast<uint32_t>(r.bits);
                    const int32_t ls = static_cast<int32_t>(lu);
                    const int32_t rs = static_cast<int32_t>(ru);
                    switch (op) {
                    case 0x2e: jumped = lu == ru; break;
                    case 0x2f: jumped = ls >= rs; break;
                    case 0x30: jumped = ls > rs; break;
                    case 0x31: jumped = ls <= rs; break;
                    case 0x32: jumped = ls < rs; break;
                    case 0x33: jumped = lu != ru; break;
                    case 0x34: jumped = lu >= ru; break;
                    case 0x35: jumped = lu > ru; break;
                    case 0x36: jumped = lu <= ru; break;
                    case 0x37: jumped = lu < ru; break;
                    default: break;
                    }
                }
                break;
            }
            case 0x45: { // switch
                const uint32_t idx = static_cast<uint32_t>(pop().bits);
                if (idx < ins.targets.size()) {
                    pc = ins.targets[idx];
                    continue;
                }
                break;
            }
            case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: { // ldind.*
                const Val addr = pop();
                if (addr.tag == Tag::SlotRef) {
                    const Val& s = deref_slot(addr);
                    push({ins.op == 0x4c ? Tag::I64 : Tag::I32, s.bits});
                } else {
                    const uint8_t tag = ins.op == 0x47 ? 5 : ins.op == 0x48 ? 6 : ins.op == 0x49 ? 3 :
                                        ins.op == 0x4a ? 8 : ins.op == 0x4b ? 9 : 10;
                    const uint64_t v = read_elem(get_ref(addr), tag);
                    push({ins.op == 0x4c ? Tag::I64 : Tag::I32, v});
                }
                break;
            }
            case 0x50: { // ldind.ref
                const Val addr = pop();
                push(deref_slot(addr));
                break;
            }
            case 0x51: { // stind.ref
                const Val value = pop();
                const Val addr = pop();
                deref_slot(addr) = value;
                break;
            }
            case 0x52: case 0x53: case 0x54: { // stind.i1 / i2 / i4
                const Val value = pop();
                const Val addr = pop();
                if (addr.tag == Tag::SlotRef) {
                    deref_slot(addr) = {Tag::I32, static_cast<uint32_t>(value.bits)};
                } else {
                    const uint8_t tag = ins.op == 0x52 ? 5 : ins.op == 0x53 ? 3 : 8;
                    write_elem(get_ref(addr), tag, value.bits);
                }
                break;
            }
            case 0x71: { // ldobj
                const Val addr = pop();
                const uint8_t tag = resolve_type_tag(ins.operand, t0, t1);
                if (addr.tag == Tag::SlotRef) {
                    push(deref_slot(addr));
                } else {
                    const uint8_t eff = tag ? tag : get_ref(addr).elem_tag;
                    const uint64_t v = read_elem(get_ref(addr), eff);
                    push({eff == 10 ? Tag::I64 : Tag::I32, v});
                }
                break;
            }
            case 0x81: { // stobj
                const Val value = pop();
                const Val addr = pop();
                const uint8_t tag = resolve_type_tag(ins.operand, t0, t1);
                if (addr.tag == Tag::SlotRef) {
                    deref_slot(addr) = value;
                } else {
                    const uint8_t eff = tag ? tag : get_ref(addr).elem_tag;
                    write_elem(get_ref(addr), eff, value.bits);
                }
                break;
            }
            case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e:
            case 0x5f: case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: {
                const Val r = pop();
                const Val l = pop();
                if (l.tag == Tag::Ref && (ins.op == 0x58 || ins.op == 0x59)) {
                    const int64_t delta = r.tag == Tag::I64
                        ? static_cast<int64_t>(r.bits)
                        : static_cast<int64_t>(static_cast<int32_t>(r.bits));
                    BufRef next = advance_ref(get_ref(l), ins.op == 0x58 ? delta : -delta);
                    push({Tag::Ref, 0, add_ref(next)});
                } else if (l.tag == Tag::I64 || r.tag == Tag::I64) {
                    const uint64_t a = l.bits, b = r.bits;
                    uint64_t out = 0;
                    switch (ins.op) {
                    case 0x58: out = a + b; break;
                    case 0x59: out = a - b; break;
                    case 0x5a: out = a * b; break;
                    case 0x5b: require(b != 0, "version div0"); out = static_cast<uint64_t>(static_cast<int64_t>(a) / static_cast<int64_t>(b)); break;
                    case 0x5c: require(b != 0, "version div0"); out = a / b; break;
                    case 0x5d: require(b != 0, "version rem0"); out = static_cast<uint64_t>(static_cast<int64_t>(a) % static_cast<int64_t>(b)); break;
                    case 0x5e: require(b != 0, "version rem0"); out = a % b; break;
                    case 0x5f: out = a & b; break;
                    case 0x60: out = a | b; break;
                    case 0x61: out = a ^ b; break;
                    case 0x62: out = a << (b & 63u); break;
                    case 0x63: out = static_cast<uint64_t>(static_cast<int64_t>(a) >> (b & 63u)); break;
                    case 0x64: out = a >> (b & 63u); break;
                    default: break;
                    }
                    push({Tag::I64, out});
                } else {
                    const uint32_t a = static_cast<uint32_t>(l.bits), b = static_cast<uint32_t>(r.bits);
                    uint32_t out = 0;
                    switch (ins.op) {
                    case 0x58: out = a + b; break;
                    case 0x59: out = a - b; break;
                    case 0x5a: out = a * b; break;
                    case 0x5b: require(b != 0, "version div0"); out = static_cast<uint32_t>(static_cast<int32_t>(a) / static_cast<int32_t>(b)); break;
                    case 0x5c: require(b != 0, "version div0"); out = a / b; break;
                    case 0x5d: require(b != 0, "version rem0"); out = static_cast<uint32_t>(static_cast<int32_t>(a) % static_cast<int32_t>(b)); break;
                    case 0x5e: require(b != 0, "version rem0"); out = a % b; break;
                    case 0x5f: out = a & b; break;
                    case 0x60: out = a | b; break;
                    case 0x61: out = a ^ b; break;
                    case 0x62: out = a << (b & 31u); break;
                    case 0x63: out = static_cast<uint32_t>(static_cast<int32_t>(a) >> (b & 31u)); break;
                    case 0x64: out = a >> (b & 31u); break;
                    default: break;
                    }
                    push({Tag::I32, out});
                }
                break;
            }
            case 0x65: { // neg
                const Val v = pop();
                if (v.tag == Tag::I64) push({Tag::I64, static_cast<uint64_t>(-static_cast<int64_t>(v.bits))});
                else push({Tag::I32, static_cast<uint32_t>(-static_cast<int32_t>(v.bits))});
                break;
            }
            case 0x66: { // not
                const Val v = pop();
                if (v.tag == Tag::I64) push({Tag::I64, ~v.bits});
                else push({Tag::I32, static_cast<uint32_t>(~static_cast<uint32_t>(v.bits))});
                break;
            }
            case 0xd8: { // mul.ovf
                const int32_t r = static_cast<int32_t>(pop().bits);
                const int32_t l = static_cast<int32_t>(pop().bits);
                const int64_t p = static_cast<int64_t>(l) * static_cast<int64_t>(r);
                require(p >= INT32_MIN && p <= INT32_MAX, "version mul.ovf overflow");
                push({Tag::I32, static_cast<uint32_t>(static_cast<int32_t>(p))});
                break;
            }
            case 0x67: push({Tag::I32, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(pop().bits & 0xffu)))}); break;
            case 0x68: push({Tag::I32, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(pop().bits & 0xffffu)))}); break;
            case 0x69: push({Tag::I32, static_cast<uint32_t>(pop().bits)}); break;
            case 0x6a: {
                const Val v = pop();
                push({Tag::I64, v.tag == Tag::I64 ? v.bits : static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.bits)))});
                break;
            }
            case 0x6d: push({Tag::I32, static_cast<uint32_t>(pop().bits)}); break;
            case 0x6e: {
                const Val v = pop();
                push({Tag::I64, v.tag == Tag::I64 ? v.bits : static_cast<uint64_t>(static_cast<uint32_t>(v.bits))});
                break;
            }
            case 0xd1: push({Tag::I32, pop().bits & 0xffffu}); break;
            case 0xd2: push({Tag::I32, pop().bits & 0xffu}); break;
            case 0xd3: { // conv.i
                const Val v = pop();
                if (v.tag == Tag::Ref) push(v);
                else push({Tag::I64, v.tag == Tag::I64 ? v.bits : static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.bits)))});
                break;
            }
            case 0xe0: { // conv.u
                const Val v = pop();
                if (v.tag == Tag::Ref) push(v);
                else push({Tag::I64, v.tag == Tag::I64 ? v.bits : static_cast<uint64_t>(static_cast<uint32_t>(v.bits))});
                break;
            }
            case 0x72: { // ldstr
                const auto it = prog.user_strings.find(ins.operand);
                require(it != prog.user_strings.end(), "missing core UserString");
                push({Tag::String, strings.create(it->second)});
                break;
            }
            case 0x75: { // isinst
                const Val v = pop();
                require(ins.operand == prog.version_type, "unsupported isinst target");
                if (v.tag == Tag::Version && v.bits) push(v);
                else push({Tag::Empty, 0});
                break;
            }
            case 0x7a: { // throw
                const Val exc = pop();
                require(exc.tag == Tag::Exception && exc.aux < exceptions.size(), "invalid version exception");
                const ExcVal& e = exceptions[exc.aux];
                if (trace) {
                    trace(method, ins, method, "throw");
                }
                throw_method = &method;
                throw_il = ins.il;
                cleanup();
                LinkedVersion::Failure f{};
                f.status = 6;
                f.token = method.token;
                f.il_offset = ins.il;
                f.reason = e.type;
                f.image = &prog.core->image;
                f.parameter = e.parameter;
                f.message = e.message;
                f.actual = e.actual;
                f.has_actual = e.has_actual;
                f.arity = e.arity;
                throw f;
            }
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f: case 0x80: {
                const auto fit = prog.fields.find(ins.operand);
                require(fit != prog.fields.end(), "unsupported version field");
                const FieldKind fk = fit->second;
                if (ins.op == 0x7e) { // ldsfld
                    if (fk == FieldKind::NumberFormatInvariantInfo) {
                        push(invariant_info_cached ? Val{Tag::InvariantInfo, 1} : Val{Tag::Empty, 0});
                    } else if (fk == FieldKind::CultureInvariant) {
                        push({Tag::InvariantCulture, 1});
                    } else require(false, "unsupported version ldsfld");
                } else if (ins.op == 0x7f) { // ldsflda
                    BufRef r{};
                    if (fk == FieldKind::RvaLog2DeBruijn) {
                        r.kind = BufKind::RvaLog2DeBruijn;
                        r.limit_byte = static_cast<uint32_t>(prog.rva_log2_debruijn.size());
                        r.elem_tag = 5;
                    } else if (fk == FieldKind::RvaTwoDigitsBytes) {
                        r.kind = BufKind::RvaTwoDigitsBytes;
                        r.limit_byte = static_cast<uint32_t>(prog.rva_two_digits_bytes.size());
                        r.elem_tag = 5;
                    } else require(false, "unsupported version ldsflda");
                    push({Tag::Ref, 0, add_ref(r)});
                } else if (ins.op == 0x80) { // stsfld
                    (void)pop();
                    require(fk == FieldKind::NumberFormatInvariantInfo, "unsupported version stsfld");
                    invariant_info_cached = true;
                } else if (ins.op == 0x7b) { // ldfld
                    const Val recv = pop();
                    if (fk >= FieldKind::VersionMajor && fk <= FieldKind::VersionRevision) {
                        const size_t idx = static_cast<size_t>(fk) - static_cast<size_t>(FieldKind::VersionMajor);
                        if (recv.tag == Tag::PendingVersion) {
                            push({Tag::I32, static_cast<uint32_t>(pending_versions.at(recv.aux)[idx])});
                        } else {
                            require(recv.tag == Tag::Version && recv.bits, "null version receiver");
                            push({Tag::I32, static_cast<uint32_t>(domain.version_fields(static_cast<uint32_t>(recv.bits))[idx])});
                        }
                    } else if (fk == FieldKind::SpanRef || fk == FieldKind::SpanLen) {
                        const Val& sv = (recv.tag == Tag::SlotRef) ? deref_slot(recv) : recv;
                        if (sv.tag == Tag::Empty) {
                            if (fk == FieldKind::SpanLen) push({Tag::I32, 0});
                            else push({Tag::Ref, 0, add_ref(BufRef{})});
                        } else {
                            const SpanVal& s = get_span_c(sv);
                            if (fk == FieldKind::SpanLen) push({Tag::I32, s.length});
                            else push({Tag::Ref, 0, add_ref(s.ref)});
                        }
                    } else if (fk == FieldKind::TupleItem1 || fk == FieldKind::TupleItem2) {
                        const Val& tv = (recv.tag == Tag::SlotRef) ? deref_slot(recv) : recv;
                        require(tv.tag == Tag::Tuple2, "invalid ValueTuple receiver");
                        push({Tag::I32, fk == FieldKind::TupleItem1 ? static_cast<uint32_t>(tv.bits) : tv.aux});
                    } else if (fk == FieldKind::NumberFormatHasInvariantSigns) {
                        require(recv.tag == Tag::InvariantInfo, "invalid NumberFormatInfo receiver");
                        push({Tag::I32, 1});
                    } else if (fk == FieldKind::StringLength) {
                        require(recv.tag == Tag::String && recv.bits, "null string receiver");
                        push({Tag::I32, static_cast<uint32_t>(strings.text(static_cast<uint32_t>(recv.bits)).size())});
                    } else {
                        require(false, "unsupported version ldfld");
                    }
                } else if (ins.op == 0x7c) { // ldflda
                    const Val recv = pop();
                    require(fk == FieldKind::StringFirstChar && recv.tag == Tag::String && recv.bits,
                            "unsupported version ldflda");
                    BufRef r{};
                    r.kind = BufKind::String;
                    r.owner = static_cast<uint32_t>(recv.bits);
                    r.limit_byte = static_cast<uint32_t>(strings.text(r.owner).size() * 2u);
                    r.elem_tag = 3;
                    push({Tag::Ref, 0, add_ref(r)});
                } else { // stfld (0x7d)
                    const Val value = pop();
                    const Val recv = pop();
                    if (fk >= FieldKind::VersionMajor && fk <= FieldKind::VersionRevision) {
                        require(recv.tag == Tag::PendingVersion, "cannot mutate published Version");
                        const size_t idx = static_cast<size_t>(fk) - static_cast<size_t>(FieldKind::VersionMajor);
                        pending_versions.at(recv.aux)[idx] = static_cast<int32_t>(value.bits);
                    } else if (fk == FieldKind::SpanRef || fk == FieldKind::SpanLen) {
                        Val& sv = deref_slot(recv);
                        if (sv.tag != Tag::Span) sv = {Tag::Span, 0, add_span(SpanVal{})};
                        SpanVal& s = get_span(sv);
                        if (fk == FieldKind::SpanRef) {
                            s.ref = value.tag == Tag::Ref ? get_ref(value) : BufRef{};
                        } else {
                            s.length = static_cast<uint32_t>(value.bits);
                        }
                    } else if (fk == FieldKind::TupleItem1 || fk == FieldKind::TupleItem2) {
                        Val& tv = deref_slot(recv);
                        if (tv.tag != Tag::Tuple2) tv = {Tag::Tuple2, 0, 0};
                        if (fk == FieldKind::TupleItem1) tv.bits = static_cast<uint32_t>(value.bits);
                        else tv.aux = static_cast<uint32_t>(value.bits);
                    } else {
                        require(false, "unsupported version stfld");
                    }
                }
                break;
            }
            case 0x8c: { // box
                const Val v = pop();
                push({Tag::BoxedInt, v.bits});
                break;
            }
            case 0xa5: { // unbox.any
                const Val v = pop();
                push({Tag::I32, static_cast<uint32_t>(v.bits)});
                break;
            }
            case 0xd0: { // ldtoken
                if ((ins.operand >> 24) == 4) {
                    push({Tag::TypeToken, ins.operand});
                } else {
                    push({Tag::TypeToken, resolve_type_identity(ins.operand, t0, t1)});
                }
                break;
            }
            case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: {
                const Val r = pop();
                const Val l = pop();
                bool cmp = false;
                if (l.tag == Tag::Version || r.tag == Tag::Version ||
                    l.tag == Tag::Empty || r.tag == Tag::Empty ||
                    l.tag == Tag::String || r.tag == Tag::String ||
                    l.tag == Tag::Object || r.tag == Tag::Object) {
                    const bool same = (l.tag == Tag::Empty && r.tag == Tag::Empty) ||
                                      (l.tag == r.tag && l.bits == r.bits && l.aux == r.aux) ||
                                      ((l.tag == Tag::Empty || !l.bits) && (r.tag == Tag::Empty || !r.bits));
                    if (ins.op == 0xfe01) cmp = same;
                    else if (ins.op == 0xfe03) cmp = !same && l.tag != Tag::Empty && l.bits != 0; // non-null > null
                    else require(false, "invalid reference comparison");
                } else if (l.tag == Tag::I64 || r.tag == Tag::I64) {
                    const uint64_t lu = l.bits, ru = r.bits;
                    const int64_t ls = static_cast<int64_t>(lu), rs = static_cast<int64_t>(ru);
                    if (ins.op == 0xfe01) cmp = lu == ru;
                    else if (ins.op == 0xfe02) cmp = ls > rs;
                    else if (ins.op == 0xfe03) cmp = lu > ru;
                    else if (ins.op == 0xfe04) cmp = ls < rs;
                    else cmp = lu < ru;
                } else {
                    const uint32_t lu = static_cast<uint32_t>(l.bits), ru = static_cast<uint32_t>(r.bits);
                    const int32_t ls = static_cast<int32_t>(lu), rs = static_cast<int32_t>(ru);
                    if (ins.op == 0xfe01) cmp = lu == ru;
                    else if (ins.op == 0xfe02) cmp = ls > rs;
                    else if (ins.op == 0xfe03) cmp = lu > ru;
                    else if (ins.op == 0xfe04) cmp = ls < rs;
                    else cmp = lu < ru;
                }
                push({Tag::I32, cmp ? 1u : 0u});
                break;
            }
            case 0xfe0f: { // localloc
                const uint64_t sz = pop().bits;
                require(sz > 0 && sz <= 1024, "invalid version localloc size");
                const uint32_t id = static_cast<uint32_t>(scratches.size());
                scratches.emplace_back(static_cast<size_t>(sz), uint8_t{0});
                BufRef r{};
                r.kind = BufKind::Scratch;
                r.owner = id;
                r.limit_byte = static_cast<uint32_t>(sz);
                r.elem_tag = 3;
                r.writable = true;
                push({Tag::Ref, 0, add_ref(r)});
                break;
            }
            case 0xfe15: { // initobj
                const Val addr = pop();
                Val& dst = deref_slot(addr);
                const auto it = prog.type_specs.find(ins.operand);
                if (it != prog.type_specs.end() && it->second.var_kind >= 4 && it->second.var_kind <= 9) {
                    dst = {Tag::Span, 0, add_span(SpanVal{})};
                } else {
                    dst = {Tag::Empty, 0};
                }
                break;
            }
            case 0xfe1c: { // sizeof
                const uint8_t tag = resolve_type_tag(ins.operand, t0, t1);
                const uint8_t w = elem_size_bytes(tag);
                require(w != 0, "unsupported version sizeof");
                push({Tag::I32, w});
                break;
            }
            case 0x28: case 0x6f: case 0x73: { // call / callvirt / newobj
                uint32_t target_md = 0;
                uint8_t child_t0 = 0, child_t1 = 0;
                if (ins.constraint) {
                    target_md = resolve_constrained_target(ins.constraint, ins.operand, t0, t1, child_t0, child_t1);
                } else if ((ins.operand >> 24) == 6) {
                    target_md = ins.operand;
                    // Instance calls on Span<T>/ReadOnlySpan<T> inherit t0
                    const auto& cnode = prog.node(target_md);
                    if (cnode.fn.owner == prog.span_type || cnode.fn.owner == prog.ros_type) child_t0 = t0;
                } else if ((ins.operand >> 24) == 10) {
                    const auto it = prog.member_ref_methods.find(ins.operand);
                    require(it != prog.member_ref_methods.end(), "unbound version MemberRef call");
                    target_md = it->second.method_token;
                    const uint8_t et = it->second.elem_tag;
                    child_t0 = et == 0xfeu ? t0 : et;
                } else if ((ins.operand >> 24) == 43) {
                    const auto it = prog.method_specs.find(ins.operand);
                    require(it != prog.method_specs.end(), "unbound version MethodSpec call");
                    target_md = it->second.method_token;
                    child_t0 = it->second.arg0 == 0xfeu ? t0 : it->second.arg0 == 0xffu ? t1 : it->second.arg0;
                    child_t1 = it->second.arg1 == 0xfeu ? t0 : it->second.arg1 == 0xffu ? t1 : it->second.arg1;
                } else {
                    require(false, "invalid version call operand");
                }

                const auto& callee = prog.node(target_md);
                const bool is_newobj = (ins.op == 0x73);
                const uint32_t pop_count = is_newobj ? (callee.arg_count - 1u) : callee.arg_count;
                std::vector<Val> cargs(callee.arg_count);
                for (uint32_t k = pop_count; k > 0; --k) {
                    cargs[is_newobj ? k : (k - 1u)] = pop();
                }

                if (callee.service != Service::None) {
                    if (trace) {
                        trace(method, ins, *callee.fn.method, nullptr);
                        trace(method, ins, *callee.fn.method, "service");
                    }
                    // For service ctors (StringFromSpan, Exception ctors), drop unused `this` slot 0
                    std::vector<Val> sargs;
                    if (is_newobj) sargs.assign(cargs.begin() + 1, cargs.end());
                    else sargs = std::move(cargs);
                    const Val sres = invoke_service(callee, sargs, child_t0, child_t1);
                    if (is_newobj || callee.has_return) push(sres);
                    break;
                }

                size_t temp_slot = 0;
                uint32_t pending_idx = UINT32_MAX;
                if (is_newobj) {
                    if (callee.is_version_ctor) {
                        pending_idx = add_pending();
                        cargs[0] = {Tag::PendingVersion, 0, pending_idx};
                    } else if (callee.is_span_ctor || callee.is_tuple_ctor) {
                        temp_slot = slots.size();
                        slots.push_back(callee.is_span_ctor ? Val{Tag::Span, 0, add_span(SpanVal{})}
                                                            : Val{Tag::Tuple2, 0, 0});
                        cargs[0] = {Tag::SlotRef, static_cast<uint64_t>(temp_slot)};
                    } else {
                        require(false, "unsupported version newobj target");
                    }
                } else if (ins.op == 0x6f) {
                    // callvirt null receiver check
                    const Val& recv = cargs.at(0);
                    require(recv.tag != Tag::Empty &&
                            (recv.tag != Tag::Version || recv.bits != 0) &&
                            (recv.tag != Tag::String || recv.bits != 0),
                            "null receiver in version callvirt");
                }

                if (trace) {
                    trace(method, ins, *callee.fn.method, nullptr);
                    trace(method, ins, *callee.fn.method, "enter");
                }
                Val cres{};
                try {
                    cres = run(target_md, cargs, child_t0, child_t1, depth - 1u);
                } catch (...) {
                    if (trace) trace(method, ins, *callee.fn.method, "unwind");
                    cleanup();
                    throw;
                }
                if (trace) trace(method, ins, *callee.fn.method, "return");

                if (is_newobj) {
                    if (callee.is_version_ctor) {
                        const uint32_t handle = domain.add_version(pending_versions.at(pending_idx));
                        push({Tag::Version, handle});
                    } else {
                        const Val constructed = slots.at(temp_slot);
                        slots.resize(temp_slot);
                        push(constructed);
                    }
                } else if (callee.has_return) {
                    push(cres);
                }
                break;
            }
            default:
                cleanup();
                throw metadata::ParseError{5, 0, "unsupported version IL opcode"};
            }
            pc = jumped ? ins.target : (pc + 1u);
        }
    }
};
