// Included by managed_calls.cpp right after linked_binary_io.inc.
// Executes verified original .NET 10.0.14 CoreLib IL for BinaryReader & BinaryWriter.

namespace novaclr::vm::typed {
namespace binary_io_il {

enum class RefKind : uint8_t {
    None,
    VarAddr,
    FieldAddr,
    StackBuf,
    ManagedBytes,
    CallerStack,
    ManagedChars,
    ManagedString
};

enum class ValKind : uint8_t {
    Null,
    Int32,
    Int64,
    Float32,
    Float64,
    Half,
    BinaryObj,
    StreamObj,
    EncodingObj,
    FallbackObj,
    DecoderObj,
    EncoderObj,
    ByteArray,
    CharArray,
    StringObj,
    ArrayPoolObj,
    SbObj,
    ExcObj,
    TypeHandle,
    MethodTable,
    BoxedInt32,
    BoxedInt64,
    Span,
    Index,
    Range,
    Tuple2,
    Ref
};

struct Val {
    ValKind kind = ValKind::Null;
    uint64_t u64 = 0;
    // Reference / Span / Range / Tuple payload
    RefKind ref_kind = RefKind::None;
    uint32_t ref_owner = 0;
    uint32_t ref_offset = 0;
    uint32_t span_len = 0;
    uint8_t elem_tag = 0;
    bool readonly = false;

    static Val make_null() { return {}; }
    static Val make_i32(uint32_t v) { Val r; r.kind = ValKind::Int32; r.u64 = v; return r; }
    static Val make_i64(uint64_t v) { Val r; r.kind = ValKind::Int64; r.u64 = v; return r; }
    static Val make_f32(uint32_t bits) { Val r; r.kind = ValKind::Float32; r.u64 = bits; return r; }
    static Val make_f64(uint64_t bits) { Val r; r.kind = ValKind::Float64; r.u64 = bits; return r; }
    static Val make_half(uint16_t bits) { Val r; r.kind = ValKind::Half; r.u64 = bits; return r; }
    static Val make_ref(RefKind rk, uint32_t owner, uint32_t offset) {
        Val r;
        r.kind = ValKind::Ref;
        r.ref_kind = rk;
        r.ref_owner = owner;
        r.ref_offset = offset;
        return r;
    }

    bool is_truthy() const {
        if (kind == ValKind::Null) return false;
        if (kind == ValKind::Int32 || kind == ValKind::Half || kind == ValKind::Float32)
            return static_cast<uint32_t>(u64) != 0;
        if (kind == ValKind::Int64 || kind == ValKind::Float64) return u64 != 0;
        if (kind == ValKind::Ref) return ref_kind != RefKind::None;
        return u64 != 0;
    }
    int32_t as_i32() const { return static_cast<int32_t>(static_cast<uint32_t>(u64)); }
    uint32_t as_u32() const { return static_cast<uint32_t>(u64); }
    int64_t as_i64() const {
        if (kind == ValKind::Int32) return static_cast<int64_t>(as_i32());
        return static_cast<int64_t>(u64);
    }
    uint64_t as_u64() const {
        if (kind == ValKind::Int32) return static_cast<uint64_t>(as_u32());
        return u64;
    }
};

struct ExcState {
    std::string type_name;
    std::u16string message;
    std::u16string param_name;
    std::u16string object_name;
    std::u16string actual_str;
    uint32_t hresult = 0;
    uint32_t xcode = 0;
    bool has_message = false;
    bool has_actual = false;
};

struct SbState {
    std::u16string text;
    int32_t capacity = 16;
};

struct ExecFrame {
    const MethodBody* body = nullptr;
    std::vector<Val> args;
    std::vector<Val> locals;
    std::vector<Val> stack;
    std::vector<Val> temps; // temporary struct slots (e.g. newobj Span/Index/Range)
    uint8_t owner_arg_tag = 0;
    uint32_t owner_arg_td = 0;
    uint8_t method_arg_tag = 0;
    uint32_t method_arg_td = 0;
};

struct Runner {
    const LinkedBinaryIO::Graph& graph;
    LinkedBinaryIO::Host& host;
    const std::vector<LinkedBinaryIO::Arg>& caller_args;
    uint64_t& budget;
    uint32_t max_depth;

    std::vector<ExecFrame> frames{};
    std::vector<std::vector<uint8_t>> stack_bufs{};
    std::vector<ExcState> exceptions{};
    std::vector<SbState> builders{};
    uint32_t cached_sb = 0;
    std::unordered_map<std::u16string, uint32_t> resource_cache{};

    [[noreturn]] void fail_vm(uint32_t method_tok, uint32_t il, int32_t status, const char* reason) const {
        throw ir::Error{status, method_tok, il, reason, &graph.core->image};
    }

    void step(uint32_t method_tok, uint32_t il) {
        if (!budget) fail_vm(method_tok, il, 7, "binary I/O instruction limit");
        --budget;
    }

    Val& var_slot(const Val& ref, uint32_t method_tok, uint32_t il) {
        if (ref.kind != ValKind::Ref || ref.ref_kind != RefKind::VarAddr)
            fail_vm(method_tok, il, 3, "invalid binary I/O variable address");
        const uint32_t fid = ref.ref_owner;
        if (fid >= frames.size()) fail_vm(method_tok, il, 3, "stale binary I/O frame reference");
        auto& f = frames[fid];
        const uint32_t enc = ref.ref_offset;
        const uint32_t kind = enc >> 28;
        const uint32_t idx = enc & 0x0fffffffu;
        if (kind == 0 && idx < f.args.size()) return f.args[idx];
        if (kind == 1 && idx < f.locals.size()) return f.locals[idx];
        if (kind == 2 && idx < f.temps.size()) return f.temps[idx];
        fail_vm(method_tok, il, 3, "invalid binary I/O slot index");
    }

    uint32_t type_size(uint8_t tag, uint32_t td, const ExecFrame& frame, uint32_t il) const {
        const uint32_t mt = frame.body->method->token;
        if (tag == 0x13u) { tag = frame.owner_arg_tag; td = frame.owner_arg_td; }
        else if (tag == 0x1eu) { tag = frame.method_arg_tag; td = frame.method_arg_td; }
        switch (tag) {
        case 0x02: case 0x04: case 0x05: return 1;
        case 0x03: case 0x06: case 0x07: return 2;
        case 0x08: case 0x09: case 0x0c: return 4;
        case 0x0a: case 0x0b: case 0x0d: case 0x18: case 0x19: return 8;
        case 0x11:
            if (td == graph.td_half) return 2;
            if (td == graph.td_intptr) return 8;
            if (td == graph.td_byte) return 1;
            if (td == graph.td_char) return 2;
            if (td == graph.td_int32) return 4;
            break;
        default: break;
        }
        fail_vm(mt, il, 5, "unsupported binary I/O sizeof type");
    }

    uint32_t tag_to_typedef(uint8_t tag, uint32_t td) const {
        if (td) return td;
        switch (tag) {
        case 0x05: return graph.td_byte;
        case 0x03: return graph.td_char;
        case 0x08: return graph.td_int32;
        default: return 0;
        }
    }

    uint64_t type_id_for_token(uint32_t token, const ExecFrame& frame) const {
        const uint32_t tbl = token >> 24;
        const uint32_t row = token & 0xffffffu;
        if (tbl == 2) return token;
        if (tbl == 27 && row && row <= graph.core->tables.count(27)) {
            const auto blob = read_blob(*graph.core, graph.core->tables.blob(graph.core->tables.get(27, row, 0)));
            size_t pos = 0;
            ElemType et{};
            if (!parse_elem_type(blob, pos, et)) return 0;
            if (et.tag == 0x13u) {
                const uint32_t td = tag_to_typedef(frame.owner_arg_tag, frame.owner_arg_td);
                return td ? uint64_t{td} : (uint64_t{2} << 32) | frame.owner_arg_tag;
            }
            if (et.tag == 0x1eu) {
                const uint32_t td = tag_to_typedef(frame.method_arg_tag, frame.method_arg_td);
                return td ? uint64_t{td} : (uint64_t{2} << 32) | frame.method_arg_tag;
            }
            if (et.tag == 0x1du) {
                uint8_t sub_tag = et.sub_tag;
                uint32_t sub_td = et.sub_token;
                if (sub_tag == 0x13u) { sub_tag = frame.owner_arg_tag; sub_td = frame.owner_arg_td; }
                else if (sub_tag == 0x1eu) { sub_tag = frame.method_arg_tag; sub_td = frame.method_arg_td; }
                const uint32_t td = tag_to_typedef(sub_tag, sub_td);
                return (uint64_t{1} << 32) | (td ? td : sub_tag);
            }
            return et.token;
        }
        return token;
    }

    uint64_t runtime_type_id(const Val& v, uint32_t mt, uint32_t il) const {
        switch (v.kind) {
        case ValKind::BinaryObj:
            return host.binary.is_writer(v.as_u32()) ? graph.td_binary_writer : graph.td_binary_reader;
        case ValKind::StreamObj: {
            const uint32_t sid = v.as_u32();
            if (host.streams.is_memory_instance(sid)) return graph.td_memory_stream;
            if (host.streams.is_null_instance(sid)) return graph.td_null_stream;
            fail_vm(mt, il, 5, "unsupported binary I/O stream type");
        }
        case ValKind::ByteArray: return (uint64_t{1} << 32) | graph.td_byte;
        case ValKind::CharArray: return (uint64_t{1} << 32) | graph.td_char;
        default: fail_vm(mt, il, 5, "unsupported binary I/O GetType receiver");
        }
    }

    uint8_t read_byte(const Val& ref, uint32_t delta, uint32_t mt, uint32_t il) {
        if (ref.kind != ValKind::Ref) fail_vm(mt, il, 3, "expected byte reference");
        const uint64_t off = uint64_t{ref.ref_offset} + delta;
        switch (ref.ref_kind) {
        case RefKind::StackBuf: {
            if (ref.ref_owner >= stack_bufs.size() || off >= stack_bufs[ref.ref_owner].size())
                fail_vm(mt, il, 3, "stack buffer read out of bounds");
            return stack_bufs[ref.ref_owner][static_cast<size_t>(off)];
        }
        case RefKind::ManagedBytes: {
            if (!ref.ref_owner || off >= host.bytes.size(ref.ref_owner))
                fail_vm(mt, il, 3, "byte array read out of bounds");
            return host.bytes.read(ref.ref_owner, static_cast<uint32_t>(off));
        }
        case RefKind::CallerStack: {
            if (ref.ref_owner >= caller_args.size() || !caller_args[ref.ref_owner].span_storage ||
                off >= caller_args[ref.ref_owner].span_storage->size())
                fail_vm(mt, il, 3, "caller span read out of bounds");
            return (*caller_args[ref.ref_owner].span_storage)[static_cast<size_t>(off)];
        }
        default:
            fail_vm(mt, il, 3, "invalid byte reference kind");
        }
    }

    void write_byte(const Val& ref, uint32_t delta, uint8_t b, uint32_t mt, uint32_t il) {
        if (ref.kind != ValKind::Ref) fail_vm(mt, il, 3, "expected writable byte reference");
        const uint64_t off = uint64_t{ref.ref_offset} + delta;
        switch (ref.ref_kind) {
        case RefKind::StackBuf: {
            if (ref.ref_owner >= stack_bufs.size() || off >= stack_bufs[ref.ref_owner].size())
                fail_vm(mt, il, 3, "stack buffer write out of bounds");
            stack_bufs[ref.ref_owner][static_cast<size_t>(off)] = b;
            return;
        }
        case RefKind::ManagedBytes: {
            if (!ref.ref_owner || off >= host.bytes.size(ref.ref_owner))
                fail_vm(mt, il, 3, "byte array write out of bounds");
            host.bytes.write(ref.ref_owner, static_cast<uint32_t>(off), b);
            return;
        }
        case RefKind::CallerStack: {
            if (ref.ref_owner >= caller_args.size() || caller_args[ref.ref_owner].span_readonly ||
                !caller_args[ref.ref_owner].span_storage ||
                off >= caller_args[ref.ref_owner].span_storage->size())
                fail_vm(mt, il, 3, "caller span write out of bounds");
            (*caller_args[ref.ref_owner].span_storage)[static_cast<size_t>(off)] = b;
            return;
        }
        default:
            fail_vm(mt, il, 3, "invalid writable byte reference kind");
        }
    }

    char16_t read_char(const Val& ref, uint32_t delta, uint32_t mt, uint32_t il) {
        if (ref.kind != ValKind::Ref) fail_vm(mt, il, 3, "expected char reference");
        const uint64_t off = uint64_t{ref.ref_offset} + delta;
        if (ref.ref_kind == RefKind::ManagedChars) {
            if (!ref.ref_owner || off >= host.chars.size(ref.ref_owner))
                fail_vm(mt, il, 3, "char array read out of bounds");
            return host.chars.read(ref.ref_owner, static_cast<uint32_t>(off));
        }
        if (ref.ref_kind == RefKind::ManagedString) {
            if (!ref.ref_owner) fail_vm(mt, il, 3, "null string char read");
            const auto text = host.strings.text(ref.ref_owner);
            if (off >= text.size()) fail_vm(mt, il, 3, "string char read out of bounds");
            return text[static_cast<size_t>(off)];
        }
        fail_vm(mt, il, 3, "invalid char reference kind");
    }

    void write_char(const Val& ref, uint32_t delta, char16_t ch, uint32_t mt, uint32_t il) {
        if (ref.kind != ValKind::Ref || ref.ref_kind != RefKind::ManagedChars)
            fail_vm(mt, il, 3, "expected writable char reference");
        const uint64_t off = uint64_t{ref.ref_offset} + delta;
        if (!ref.ref_owner || off >= host.chars.size(ref.ref_owner))
            fail_vm(mt, il, 3, "char array write out of bounds");
        host.chars.write(ref.ref_owner, static_cast<uint32_t>(off), ch);
    }

    uint32_t buffer_total_size(RefKind rk, uint32_t owner, uint32_t mt, uint32_t il) const {
        if (rk == RefKind::StackBuf) {
            if (owner >= stack_bufs.size()) fail_vm(mt, il, 3, "invalid stack buffer id");
            return static_cast<uint32_t>(stack_bufs[owner].size());
        }
        if (rk == RefKind::ManagedBytes) return owner ? host.bytes.size(owner) : 0u;
        if (rk == RefKind::CallerStack) {
            if (owner >= caller_args.size() || !caller_args[owner].span_storage)
                fail_vm(mt, il, 3, "invalid caller span id");
            return static_cast<uint32_t>(caller_args[owner].span_storage->size());
        }
        return 0;
    }

    void run_memmove(const Val& dst_ref, const Val& src_ref, uint64_t count,
                     uint32_t mt, uint32_t il, uint32_t depth) {
        if (!count) return;
        if (count > 0x10000000u) fail_vm(mt, il, 7, "binary I/O memmove size limit");
        const uint32_t n = static_cast<uint32_t>(count);
        if (dst_ref.kind != ValKind::Ref || src_ref.kind != ValKind::Ref)
            fail_vm(mt, il, 3, "invalid memmove endpoint");
        const uint32_t dst_total = buffer_total_size(dst_ref.ref_kind, dst_ref.ref_owner, mt, il);
        const uint32_t src_total = buffer_total_size(src_ref.ref_kind, src_ref.ref_owner, mt, il);
        if (dst_ref.ref_offset > dst_total || n > dst_total - dst_ref.ref_offset ||
            src_ref.ref_offset > src_total || n > src_total - src_ref.ref_offset)
            fail_vm(mt, il, 3, "memmove range out of bounds");

        // Delegate actual byte transfer to CoreLib SpanHelpers::Memmove IL via LinkedByteMove!
        LinkedByteMove::Trace move_trace;
        if (host.trace) {
            move_trace = [this](const Method& caller, const Instruction& site,
                                const Method& callee, const char* ev) {
                if (!ev) return;
                host.trace(graph.core->image, caller, site, callee, ev);
            };
        }
        const bool same_owner = dst_ref.ref_kind == src_ref.ref_kind && dst_ref.ref_owner == src_ref.ref_owner;
        if (same_owner) {
            const uint32_t lo = std::min(src_ref.ref_offset, dst_ref.ref_offset);
            const uint32_t hi = std::max(src_ref.ref_offset, dst_ref.ref_offset) + n;
            const uint32_t span_sz = hi - lo;
            std::vector<unsigned char> buf(span_sz);
            for (uint32_t i = 0; i < span_sz; ++i)
                buf[i] = read_byte(Val::make_ref(src_ref.ref_kind, src_ref.ref_owner, lo), i, mt, il);
            const LinkedByteMove::Region reg{buf.data(), span_sz, src_ref.ref_offset - lo, dst_ref.ref_offset - lo};
            graph.byte_move->run(reg, n, budget, depth, move_trace);
            for (uint32_t i = 0; i < n; ++i) write_byte(dst_ref, i, buf[(dst_ref.ref_offset - lo) + i], mt, il);
        } else {
            std::vector<unsigned char> src_buf(n);
            std::vector<unsigned char> dst_buf(n);
            for (uint32_t i = 0; i < n; ++i) src_buf[i] = read_byte(src_ref, i, mt, il);
            graph.byte_move->run(src_buf.data(), dst_buf.data(), n, budget, depth, move_trace);
            for (uint32_t i = 0; i < n; ++i) write_byte(dst_ref, i, dst_buf[i], mt, il);
        }
    }

    std::u16string format_arg_text(const Val& v) const {
        if (v.kind == ValKind::StringObj) return v.as_u32() ? std::u16string(host.strings.text(v.as_u32())) : std::u16string{};
        if (v.kind == ValKind::BoxedInt32 || v.kind == ValKind::Int32) {
            const std::string s = std::to_string(v.as_i32());
            return std::u16string(s.begin(), s.end());
        }
        if (v.kind == ValKind::BoxedInt64 || v.kind == ValKind::Int64) {
            const std::string s = std::to_string(v.as_i64());
            return std::u16string(s.begin(), s.end());
        }
        return {};
    }

    static std::u16string simple_format(std::u16string_view fmt, const std::u16string& a0,
                                        const std::u16string* a1) {
        std::u16string out;
        out.reserve(fmt.size() + a0.size() + (a1 ? a1->size() : 0));
        for (size_t i = 0; i < fmt.size(); ++i) {
            if (fmt[i] == u'{' && i + 2 < fmt.size() && fmt[i + 2] == u'}') {
                if (fmt[i + 1] == u'0') { out.append(a0); i += 2; continue; }
                if (fmt[i + 1] == u'1' && a1) { out.append(*a1); i += 2; continue; }
            }
            out.push_back(fmt[i]);
        }
        return out;
    }

    uint32_t load_resource_string(uint32_t key_id) {
        if (!key_id) return 0;
        const std::u16string key(host.strings.text(key_id));
        if (const auto it = resource_cache.find(key); it != resource_cache.end()) return it->second;
        const auto text = linked_resource(*graph.core, key);
        const uint32_t id = host.strings.create(text);
        resource_cache.emplace(key, id);
        return id;
    }

    Val load_field(const Val& obj, FieldRole role, uint32_t mt, uint32_t il) {
        switch (role) {
        case FieldRole::BrStream: case FieldRole::BwOutStream: {
            const auto f = host.binary.read_linked(obj.as_u32());
            Val r; r.kind = f.stream ? ValKind::StreamObj : ValKind::Null; r.u64 = f.stream; return r;
        }
        case FieldRole::BrEncoding: case FieldRole::BwEncoding: {
            const auto f = host.binary.read_linked(obj.as_u32());
            Val r; r.kind = f.encoding ? ValKind::EncodingObj : ValKind::Null; r.u64 = f.encoding; return r;
        }
        case FieldRole::BrDecoder: {
            const auto f = host.binary.read_linked(obj.as_u32());
            Val r; r.kind = f.decoder ? ValKind::DecoderObj : ValKind::Null; r.u64 = f.decoder; return r;
        }
        case FieldRole::BrCharBuffer: {
            const auto f = host.binary.read_linked(obj.as_u32());
            Val r; r.kind = f.char_buffer ? ValKind::CharArray : ValKind::Null; r.u64 = f.char_buffer; return r;
        }
        case FieldRole::BrMaxCharsSize:
            return Val::make_i32(static_cast<uint32_t>(host.binary.read_linked(obj.as_u32()).max_chars_size));
        case FieldRole::BrTwoBytesPerChar:
            return Val::make_i32(host.binary.read_linked(obj.as_u32()).two_bytes_per_char ? 1u : 0u);
        case FieldRole::BrIsMemoryStream:
            return Val::make_i32(host.binary.read_linked(obj.as_u32()).is_memory_stream ? 1u : 0u);
        case FieldRole::BrLeaveOpen: case FieldRole::BwLeaveOpen:
            return Val::make_i32(host.binary.read_linked(obj.as_u32()).leave_open ? 1u : 0u);
        case FieldRole::BrDisposed:
            return Val::make_i32(host.binary.read_linked(obj.as_u32()).disposed ? 1u : 0u);
        case FieldRole::BwUseFastUtf8:
            return Val::make_i32(host.binary.read_linked(obj.as_u32()).use_fast_utf8 ? 1u : 0u);
        case FieldRole::MsBuffer: {
            const auto f = host.streams.memory_fields(obj.as_u32());
            Val r; r.kind = f.buffer ? ValKind::ByteArray : ValKind::Null; r.u64 = f.buffer; return r;
        }
        case FieldRole::MsOrigin: return Val::make_i32(host.streams.memory_fields(obj.as_u32()).origin);
        case FieldRole::MsPosition: return Val::make_i32(host.streams.memory_fields(obj.as_u32()).position);
        case FieldRole::MsLength: return Val::make_i32(host.streams.memory_fields(obj.as_u32()).length);
        case FieldRole::MsCapacity: return Val::make_i32(host.streams.memory_fields(obj.as_u32()).capacity);
        case FieldRole::MsExpandable: return Val::make_i32(host.streams.memory_fields(obj.as_u32()).expandable ? 1u : 0u);
        case FieldRole::MsWritable: return Val::make_i32(host.streams.memory_fields(obj.as_u32()).writable ? 1u : 0u);
        case FieldRole::MsIsOpen: return Val::make_i32(host.streams.memory_fields(obj.as_u32()).open ? 1u : 0u);
        case FieldRole::SpanReference: {
            const Val& s = obj.kind == ValKind::Ref ? var_slot(obj, mt, il) : obj;
            return Val::make_ref(s.ref_kind, s.ref_owner, s.ref_offset);
        }
        case FieldRole::SpanLength: {
            const Val& s = obj.kind == ValKind::Ref ? var_slot(obj, mt, il) : obj;
            return Val::make_i32(s.span_len);
        }
        case FieldRole::IndexValue: {
            const Val& s = obj.kind == ValKind::Ref ? var_slot(obj, mt, il) : obj;
            return Val::make_i32(s.as_u32());
        }
        case FieldRole::RangeStart: {
            const Val& s = obj.kind == ValKind::Ref ? var_slot(obj, mt, il) : obj;
            Val r; r.kind = ValKind::Index; r.u64 = static_cast<uint32_t>(s.u64); return r;
        }
        case FieldRole::RangeEnd: {
            const Val& s = obj.kind == ValKind::Ref ? var_slot(obj, mt, il) : obj;
            Val r; r.kind = ValKind::Index; r.u64 = static_cast<uint32_t>(s.u64 >> 32); return r;
        }
        case FieldRole::TupleItem1: {
            const Val& s = obj.kind == ValKind::Ref ? var_slot(obj, mt, il) : obj;
            return Val::make_i32(static_cast<uint32_t>(s.u64));
        }
        case FieldRole::TupleItem2: {
            const Val& s = obj.kind == ValKind::Ref ? var_slot(obj, mt, il) : obj;
            return Val::make_i32(static_cast<uint32_t>(s.u64 >> 32));
        }
        case FieldRole::MtComponentSize:
            return Val::make_i32(obj.as_u32());
        case FieldRole::MtBaseSize:
            return Val::make_i32(16u); // 2 * sizeof(IntPtr) on x64 so RawData::Data + (BaseSize - 16) == offset 0
        default:
            fail_vm(mt, il, 5, "unsupported binary I/O ldfld");
        }
    }

    void store_field(const Val& obj, FieldRole role, const Val& val, uint32_t mt, uint32_t il) {
        switch (role) {
        case FieldRole::BrStream: case FieldRole::BwOutStream: {
            auto f = host.binary.read_linked(obj.as_u32());
            f.stream = val.as_u32();
            host.binary.write_linked(obj.as_u32(), f);
            return;
        }
        case FieldRole::BrEncoding: case FieldRole::BwEncoding: {
            auto f = host.binary.read_linked(obj.as_u32());
            f.encoding = val.as_u32();
            host.binary.write_linked(obj.as_u32(), f);
            return;
        }
        case FieldRole::BrDecoder: {
            auto f = host.binary.read_linked(obj.as_u32());
            f.decoder = val.as_u32();
            host.binary.write_linked(obj.as_u32(), f);
            return;
        }
        case FieldRole::BrCharBuffer: {
            auto f = host.binary.read_linked(obj.as_u32());
            f.char_buffer = val.as_u32();
            host.binary.write_linked(obj.as_u32(), f);
            return;
        }
        case FieldRole::BrMaxCharsSize: {
            auto f = host.binary.read_linked(obj.as_u32());
            f.max_chars_size = val.as_i32();
            host.binary.write_linked(obj.as_u32(), f);
            return;
        }
        case FieldRole::BrTwoBytesPerChar: {
            auto f = host.binary.read_linked(obj.as_u32());
            f.two_bytes_per_char = val.is_truthy();
            host.binary.write_linked(obj.as_u32(), f);
            return;
        }
        case FieldRole::BrIsMemoryStream: {
            auto f = host.binary.read_linked(obj.as_u32());
            f.is_memory_stream = val.is_truthy();
            host.binary.write_linked(obj.as_u32(), f);
            return;
        }
        case FieldRole::BrLeaveOpen: case FieldRole::BwLeaveOpen: {
            auto f = host.binary.read_linked(obj.as_u32());
            f.leave_open = val.is_truthy();
            host.binary.write_linked(obj.as_u32(), f);
            return;
        }
        case FieldRole::BrDisposed: {
            auto f = host.binary.read_linked(obj.as_u32());
            f.disposed = val.is_truthy();
            host.binary.write_linked(obj.as_u32(), f);
            return;
        }
        case FieldRole::BwUseFastUtf8: {
            auto f = host.binary.read_linked(obj.as_u32());
            f.use_fast_utf8 = val.is_truthy();
            host.binary.write_linked(obj.as_u32(), f);
            return;
        }
        case FieldRole::MsBuffer: {
            const uint32_t bid = val.as_u32();
            host.streams.store_buffer(obj.as_u32(), host.bytes, bid, host.bytes.size(bid));
            return;
        }
        case FieldRole::MsPosition:
            host.streams.store_position(obj.as_u32(), val.as_u32(), false);
            return;
        case FieldRole::MsLength:
            host.streams.store_length(obj.as_u32(), val.as_u32(), false);
            return;
        case FieldRole::MsCapacity:
            host.streams.store_capacity(obj.as_u32(), host.bytes, val.as_u32());
            return;
        case FieldRole::MsIsOpen:
            host.streams.store_open(obj.as_u32(), val.is_truthy());
            return;
        case FieldRole::MsWritable:
            host.streams.store_writable(obj.as_u32(), val.is_truthy());
            return;
        case FieldRole::MsExpandable:
            host.streams.store_expandable(obj.as_u32(), val.is_truthy());
            return;
        case FieldRole::SpanReference: {
            auto& s = var_slot(obj, mt, il);
            s.kind = ValKind::Span;
            s.ref_kind = val.ref_kind;
            s.ref_owner = val.ref_owner;
            s.ref_offset = val.ref_offset;
            return;
        }
        case FieldRole::SpanLength: {
            auto& s = var_slot(obj, mt, il);
            s.kind = ValKind::Span;
            s.span_len = val.as_u32();
            return;
        }
        case FieldRole::IndexValue: {
            auto& s = var_slot(obj, mt, il);
            s.kind = ValKind::Index;
            s.u64 = val.as_u32();
            return;
        }
        case FieldRole::RangeStart: {
            auto& s = var_slot(obj, mt, il);
            s.kind = ValKind::Range;
            s.u64 = (s.u64 & 0xffffffff00000000ull) | uint64_t{val.as_u32()};
            return;
        }
        case FieldRole::RangeEnd: {
            auto& s = var_slot(obj, mt, il);
            s.kind = ValKind::Range;
            s.u64 = (s.u64 & 0xffffffffull) | (uint64_t{val.as_u32()} << 32);
            return;
        }
        case FieldRole::TupleItem1: {
            auto& s = var_slot(obj, mt, il);
            s.kind = ValKind::Tuple2;
            s.u64 = (s.u64 & 0xffffffff00000000ull) | uint64_t{val.as_u32()};
            return;
        }
        case FieldRole::TupleItem2: {
            auto& s = var_slot(obj, mt, il);
            s.kind = ValKind::Tuple2;
            s.u64 = (s.u64 & 0xffffffffull) | (uint64_t{val.as_u32()} << 32);
            return;
        }
        case FieldRole::ExMessage: {
            auto& e = exceptions.at(obj.as_u32() - 1);
            if (val.kind == ValKind::StringObj && val.as_u32()) {
                e.message = std::u16string(host.strings.text(val.as_u32()));
                e.has_message = true;
            }
            return;
        }
        case FieldRole::ExParamName: {
            auto& e = exceptions.at(obj.as_u32() - 1);
            if (val.kind == ValKind::StringObj && val.as_u32())
                e.param_name = std::u16string(host.strings.text(val.as_u32()));
            return;
        }
        case FieldRole::ExObjectName: {
            auto& e = exceptions.at(obj.as_u32() - 1);
            if (val.kind == ValKind::StringObj && val.as_u32())
                e.object_name = std::u16string(host.strings.text(val.as_u32()));
            return;
        }
        case FieldRole::ExActualValue: {
            auto& e = exceptions.at(obj.as_u32() - 1);
            if (val.kind != ValKind::Null) {
                e.actual_str = format_arg_text(val);
                e.has_actual = true;
            }
            return;
        }
        case FieldRole::ExHResult:
            exceptions.at(obj.as_u32() - 1).hresult = val.as_u32();
            return;
        case FieldRole::ExXCode:
            exceptions.at(obj.as_u32() - 1).xcode = val.as_u32();
            return;
        default:
            fail_vm(mt, il, 5, "unsupported binary I/O stfld");
        }
    }

    // Parse closed generic arguments for a call instruction's MemberRef/MethodSpec operand.
    void call_generic_args(uint32_t operand, const ExecFrame& caller,
                           uint8_t& out_owner_tag, uint32_t& out_owner_td,
                           uint8_t& out_method_tag, uint32_t& out_method_td) const {
        out_owner_tag = 0; out_owner_td = 0; out_method_tag = 0; out_method_td = 0;
        const auto& t = graph.core->tables;
        const auto subst = [&](uint8_t& tag, uint32_t& td) {
            if (tag == 0x13u) { tag = caller.owner_arg_tag; td = caller.owner_arg_td; }
            else if (tag == 0x1eu) { tag = caller.method_arg_tag; td = caller.method_arg_td; }
        };
        uint32_t mref = operand;
        if ((operand >> 24) == 43) {
            const uint32_t row = operand & 0xffffffu;
            const auto blob = read_blob(*graph.core, t.blob(t.get(43, row, 1)));
            size_t pos = 0;
            if (blob.size() >= 3 && blob[pos++] == 0x0au) {
                uint32_t cnt = 0;
                if (read_cu32(blob, pos, cnt) && cnt >= 1) {
                    ElemType et{};
                    if (parse_elem_type(blob, pos, et)) {
                        out_method_tag = et.tag;
                        out_method_td = et.token;
                        subst(out_method_tag, out_method_td);
                    }
                }
            }
            const uint32_t coded = t.get(43, row, 0);
            mref = ((coded & 1u) ? 0x0a000000u : 0x06000000u) | (coded >> 1);
        }
        if ((mref >> 24) == 10) {
            const uint32_t row = mref & 0xffffffu;
            const uint32_t parent = t.get(10, row, 0);
            if ((parent & 7u) == 4) {
                const auto ts = read_blob(*graph.core, t.blob(t.get(27, parent >> 3, 0)));
                size_t pos = 0;
                ElemType et{};
                if (parse_elem_type(ts, pos, et) && et.tag == 0x15u) {
                    out_owner_tag = et.sub_tag;
                    out_owner_td = et.sub_token;
                    subst(out_owner_tag, out_owner_td);
                }
            }
        }
    }

    Val run_intrinsic(const MethodBody& body, std::vector<Val>& args,
                      uint8_t method_tag, uint32_t method_td,
                      uint32_t caller_tok, uint32_t caller_il, uint32_t depth) {
        const auto k = body.intrinsic;
        switch (k) {
        case IntrinsicKind::ObjectCtor:
        case IntrinsicKind::GcSuppressFinalize:
        case IntrinsicKind::ArrayPoolReturn:
            return Val::make_null();
        case IntrinsicKind::ObjectGetType: {
            Val r; r.kind = ValKind::TypeHandle;
            r.u64 = runtime_type_id(args.at(0), caller_tok, caller_il);
            return r;
        }
        case IntrinsicKind::TypeGetTypeFromHandle:
            return args.at(0);
        case IntrinsicKind::TypeEquality:
            return Val::make_i32(args.at(0).u64 == args.at(1).u64 ? 1u : 0u);
        case IntrinsicKind::TypeInequality:
            return Val::make_i32(args.at(0).u64 != args.at(1).u64 ? 1u : 0u);
        case IntrinsicKind::TypeIsValueType: {
            const uint64_t tid = args.at(0).u64;
            const bool vt = (tid == graph.td_byte || tid == graph.td_char || tid == graph.td_int32 ||
                             tid == graph.td_half || tid == graph.td_intptr ||
                             ((tid >> 32) == 2 && (tid & 0xffu) >= 0x02u && (tid & 0xffu) <= 0x0du));
            return Val::make_i32(vt ? 1u : 0u);
        }
        case IntrinsicKind::UnsafeAsObj:
        case IntrinsicKind::UnsafeAsRef:
            return args.at(0);
        case IntrinsicKind::UnsafeAdd: {
            Val r = args.at(0);
            const uint32_t sz = type_size(method_tag, method_td, frames.back(), caller_il);
            const int64_t delta = args.at(1).as_i64();
            const uint32_t step_units = (r.ref_kind == RefKind::ManagedChars || r.ref_kind == RefKind::ManagedString)
                ? 1u : sz;
            const int64_t next = int64_t{r.ref_offset} + delta * int64_t{step_units};
            if (next < 0 || next > 0x7fffffffll) fail_vm(caller_tok, caller_il, 3, "Unsafe.Add out of range");
            r.ref_offset = static_cast<uint32_t>(next);
            return r;
        }
        case IntrinsicKind::UnsafeAddByteOffset: {
            Val r = args.at(0);
            const uint64_t next = uint64_t{r.ref_offset} + args.at(1).as_u64();
            if (next > 0x7fffffffu) fail_vm(caller_tok, caller_il, 3, "Unsafe.AddByteOffset out of range");
            r.ref_offset = static_cast<uint32_t>(next);
            return r;
        }
        case IntrinsicKind::UnsafeReadUnaligned: {
            const Val& ref = args.at(0);
            const uint32_t sz = type_size(method_tag, method_td, frames.back(), caller_il);
            uint64_t bits = 0;
            for (uint32_t i = 0; i < sz; ++i)
                bits |= uint64_t{read_byte(ref, i, caller_tok, caller_il)} << (i * 8);
            if (method_tag == 0x06u) return Val::make_i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(bits))));
            if (method_tag == 0x07u) return Val::make_i32(static_cast<uint32_t>(bits & 0xffffu));
            if (method_tag == 0x08u || method_tag == 0x09u) return Val::make_i32(static_cast<uint32_t>(bits));
            if (method_tag == 0x0au || method_tag == 0x0bu) return Val::make_i64(bits);
            if (method_tag == 0x0cu) return Val::make_f32(static_cast<uint32_t>(bits));
            if (method_tag == 0x0du) return Val::make_f64(bits);
            if (method_tag == 0x11u && method_td == graph.td_half) return Val::make_half(static_cast<uint16_t>(bits));
            fail_vm(caller_tok, caller_il, 5, "unsupported Unsafe.ReadUnaligned type");
        }
        case IntrinsicKind::UnsafeWriteUnaligned: {
            const Val& ref = args.at(0);
            const Val& val = args.at(1);
            const uint32_t sz = type_size(method_tag, method_td, frames.back(), caller_il);
            const uint64_t bits = val.u64;
            for (uint32_t i = 0; i < sz; ++i)
                write_byte(ref, i, static_cast<uint8_t>((bits >> (i * 8)) & 0xffu), caller_tok, caller_il);
            return Val::make_null();
        }
        case IntrinsicKind::MemoryMarshalGetArrayDataRef: {
            const Val& arr = args.at(0);
            if (arr.kind == ValKind::ByteArray && arr.as_u32())
                return Val::make_ref(RefKind::ManagedBytes, arr.as_u32(), 0u);
            if (arr.kind == ValKind::CharArray && arr.as_u32())
                return Val::make_ref(RefKind::ManagedChars, arr.as_u32(), 0u);
            fail_vm(caller_tok, caller_il, 6, "System.NullReferenceException");
        }
        case IntrinsicKind::RhIsRefOrContainsRefs:
            return Val::make_i32(0u);
        case IntrinsicKind::RhGetMethodTable: {
            Val r; r.kind = ValKind::MethodTable;
            r.u64 = args.at(0).kind == ValKind::CharArray ? 2u : 1u;
            return r;
        }
        case IntrinsicKind::MtIsSzArray: return Val::make_i32(1u);
        case IntrinsicKind::MtContainsGcPointers: return Val::make_i32(0u);
        case IntrinsicKind::ArrayNativeLength: {
            const Val& arr = args.at(0);
            if (arr.kind == ValKind::ByteArray) return Val::make_i64(host.bytes.size(arr.as_u32()));
            if (arr.kind == ValKind::CharArray) return Val::make_i64(host.chars.size(arr.as_u32()));
            fail_vm(caller_tok, caller_il, 3, "invalid Array.NativeLength receiver");
        }
        case IntrinsicKind::SpanHelpersMemmove:
            run_memmove(args.at(0), args.at(1), args.at(2).as_u64(), caller_tok, caller_il, depth);
            return Val::make_null();
        case IntrinsicKind::SpanHelpersClearNoRefs: {
            const Val& dst = args.at(0);
            const uint64_t len = args.at(1).as_u64();
            if (len > 0x10000000u) fail_vm(caller_tok, caller_il, 7, "binary I/O clear size limit");
            for (uint32_t i = 0; i < static_cast<uint32_t>(len); ++i)
                write_byte(dst, i, 0u, caller_tok, caller_il);
            return Val::make_null();
        }
        case IntrinsicKind::SrUsingResourceKeys:
            return Val::make_i32(0u);
        case IntrinsicKind::SrInternalGetResourceString: {
            const uint32_t id = load_resource_string(args.at(0).as_u32());
            Val r; r.kind = id ? ValKind::StringObj : ValKind::Null; r.u64 = id; return r;
        }
        case IntrinsicKind::StringGetLength: {
            const uint32_t sid = args.at(0).as_u32();
            if (!sid) fail_vm(caller_tok, caller_il, 6, "System.NullReferenceException");
            return Val::make_i32(static_cast<uint32_t>(host.strings.text(sid).size()));
        }
        case IntrinsicKind::StringGetRawStringData: {
            const uint32_t sid = args.at(0).as_u32();
            if (!sid) fail_vm(caller_tok, caller_il, 6, "System.NullReferenceException");
            return Val::make_ref(RefKind::ManagedString, sid, 0u);
        }
        case IntrinsicKind::StringFormat1: {
            const uint32_t fid = args.at(0).as_u32();
            const auto fmt = fid ? std::u16string_view(host.strings.text(fid)) : std::u16string_view{};
            const auto res = simple_format(fmt, format_arg_text(args.at(1)), nullptr);
            Val r; r.kind = ValKind::StringObj; r.u64 = host.strings.create(res); return r;
        }
        case IntrinsicKind::StringFormat2: {
            const uint32_t fid = args.at(0).as_u32();
            const auto fmt = fid ? std::u16string_view(host.strings.text(fid)) : std::u16string_view{};
            const auto a1 = format_arg_text(args.at(2));
            const auto res = simple_format(fmt, format_arg_text(args.at(1)), &a1);
            Val r; r.kind = ValKind::StringObj; r.u64 = host.strings.create(res); return r;
        }
        case IntrinsicKind::EncodingGetUtf8: {
            Val r; r.kind = ValKind::EncodingObj; r.u64 = shared_utf8_encoding(); return r;
        }
        case IntrinsicKind::EncodingIsUtf8CodePage:
            return Val::make_i32(codec_format(args.at(0).as_u32()) == CodecFormat::Utf8 ? 1u : 0u);
        case IntrinsicKind::EncodingGetEncoderFallback: {
            Val r; r.kind = ValKind::FallbackObj; r.u64 = args.at(0).as_u32(); return r;
        }
        case IntrinsicKind::EncoderFallbackMaxCharCount: {
            const auto fb = encoding_fallback(args.at(0).as_u32(), true);
            return Val::make_i32(fb == EncodingFallback::Exception ? 0u : 1u);
        }
        case IntrinsicKind::EncodingGetMaxCharCount: {
            const int32_t byte_count = args.at(1).as_i32();
            if (byte_count < 0) fail_vm(caller_tok, caller_il, 6, "System.ArgumentOutOfRangeException");
            const auto fmt = codec_format(args.at(0).as_u32());
            const uint64_t n = static_cast<uint64_t>(byte_count);
            uint64_t res = 0;
            if (fmt == CodecFormat::Ascii || fmt == CodecFormat::Latin1) res = n;
            else if (fmt == CodecFormat::Utf8) res = n + 1;
            else if (fmt == CodecFormat::Little16 || fmt == CodecFormat::Big16) res = (n + 1) / 2 + 1;
            else res = n / 2 + 2;
            if (res > INT32_MAX) fail_vm(caller_tok, caller_il, 6, "System.ArgumentOutOfRangeException");
            return Val::make_i32(static_cast<uint32_t>(res));
        }
        case IntrinsicKind::EncodingGetMaxByteCount: {
            const int32_t char_count = args.at(1).as_i32();
            if (char_count < 0) fail_vm(caller_tok, caller_il, 6, "System.ArgumentOutOfRangeException");
            const auto fmt = codec_format(args.at(0).as_u32());
            const uint64_t scale = (fmt == CodecFormat::Ascii || fmt == CodecFormat::Latin1) ? 1u :
                                   fmt == CodecFormat::Utf8 ? 3u :
                                   (fmt == CodecFormat::Little16 || fmt == CodecFormat::Big16) ? 2u : 4u;
            const uint64_t res = (static_cast<uint64_t>(char_count) + 1) * scale;
            if (res > INT32_MAX) fail_vm(caller_tok, caller_il, 6, "System.ArgumentOutOfRangeException");
            return Val::make_i32(static_cast<uint32_t>(res));
        }
        case IntrinsicKind::EncodingGetByteCountStr: {
            const uint32_t sid = args.at(1).as_u32();
            if (!sid) fail_vm(caller_tok, caller_il, 6, "System.ArgumentNullException");
            const auto encoded = encode_io_text(args.at(0).as_u32(), host.strings.text(sid));
            return Val::make_i32(static_cast<uint32_t>(encoded.size()));
        }
        case IntrinsicKind::EncodingGetBytesSpan: {
            const uint32_t enc = args.at(0).as_u32();
            const Val& cspan = args.at(1);
            const Val& bspan = args.at(2);
            std::u16string text;
            text.reserve(cspan.span_len);
            const Val cref = Val::make_ref(cspan.ref_kind, cspan.ref_owner, cspan.ref_offset);
            for (uint32_t i = 0; i < cspan.span_len; ++i) text.push_back(read_char(cref, i, caller_tok, caller_il));
            const auto encoded = encode_io_text(enc, text);
            if (encoded.size() > bspan.span_len) fail_vm(caller_tok, caller_il, 6, "System.ArgumentException");
            const Val bref = Val::make_ref(bspan.ref_kind, bspan.ref_owner, bspan.ref_offset);
            for (uint32_t i = 0; i < encoded.size(); ++i) write_byte(bref, i, encoded[i], caller_tok, caller_il);
            return Val::make_i32(static_cast<uint32_t>(encoded.size()));
        }
        case IntrinsicKind::EncodingGetStringSpan: {
            const uint32_t enc = args.at(0).as_u32();
            const Val& bspan = args.at(1);
            std::vector<uint8_t> data(bspan.span_len);
            const Val bref = Val::make_ref(bspan.ref_kind, bspan.ref_owner, bspan.ref_offset);
            for (uint32_t i = 0; i < bspan.span_len; ++i) data[i] = read_byte(bref, i, caller_tok, caller_il);
            const auto text = decode_io_text(enc, data, true);
            Val r; r.kind = ValKind::StringObj; r.u64 = host.strings.create(text); return r;
        }
        case IntrinsicKind::EncodingGetDecoder: {
            // Bind the decoder to the active BinaryReader receiver in the caller frame so stateful
            // multi-chunk decoding persists pending bytes on BinaryStreams::State.
            uint32_t br_handle = 0;
            for (auto it = frames.rbegin(); it != frames.rend(); ++it) {
                if (!it->args.empty() && it->args[0].kind == ValKind::BinaryObj &&
                    !host.binary.is_writer(it->args[0].as_u32())) {
                    br_handle = it->args[0].as_u32();
                    break;
                }
            }
            Val r; r.kind = ValKind::DecoderObj;
            r.u64 = br_handle ? br_handle : args.at(0).as_u32();
            return r;
        }
        case IntrinsicKind::EncodingGetEncoder: {
            Val r; r.kind = ValKind::EncoderObj; r.u64 = args.at(0).as_u32(); return r;
        }
        case IntrinsicKind::DecoderGetCharsSpan: {
            const uint32_t dec = args.at(0).as_u32();
            const Val& bspan = args.at(1);
            const Val& cspan = args.at(2);
            const bool flush = args.at(3).is_truthy();
            const bool is_br = io_record::BinaryStreams::is_binary(dec);
            const uint32_t enc = is_br ? host.binary.read_linked(dec).encoding : dec;
            std::vector<uint8_t> combined;
            if (is_br) {
                auto& pend = host.binary.decoder_pending(dec);
                combined.swap(pend);
            }
            const Val bref = Val::make_ref(bspan.ref_kind, bspan.ref_owner, bspan.ref_offset);
            const size_t base = combined.size();
            combined.resize(base + bspan.span_len);
            for (uint32_t i = 0; i < bspan.span_len; ++i)
                combined[base + i] = read_byte(bref, i, caller_tok, caller_il);
            size_t tail = flush ? 0u : stream_pending(enc, combined);
            if (tail > combined.size()) tail = combined.size();
            if (is_br && tail) {
                auto& pend = host.binary.decoder_pending(dec);
                pend.assign(combined.end() - static_cast<ptrdiff_t>(tail), combined.end());
            }
            combined.resize(combined.size() - tail);
            std::u16string decoded;
            if (!combined.empty()) decoded = decode_io_text(enc, combined, true);
            if (decoded.size() > cspan.span_len) fail_vm(caller_tok, caller_il, 6, "System.ArgumentException");
            const Val cref = Val::make_ref(cspan.ref_kind, cspan.ref_owner, cspan.ref_offset);
            for (uint32_t i = 0; i < decoded.size(); ++i)
                write_char(cref, i, decoded[i], caller_tok, caller_il);
            return Val::make_i32(static_cast<uint32_t>(decoded.size()));
        }
        case IntrinsicKind::EncoderConvertSpan: {
            const uint32_t enc = args.at(0).as_u32();
            const Val& cspan = args.at(1);
            const Val& bspan = args.at(2);
            // args[3] = flush, args[4] = out charsUsed, args[5] = out bytesUsed, args[6] = out completed
            const uint32_t max_chars = std::max(1u, bspan.span_len / 4u);
            uint32_t take = std::min(cspan.span_len, max_chars);
            const Val cref = Val::make_ref(cspan.ref_kind, cspan.ref_owner, cspan.ref_offset);
            if (take > 1 && take < cspan.span_len) {
                const char16_t last = read_char(cref, take - 1, caller_tok, caller_il);
                if (last >= 0xd800u && last <= 0xdbffu) --take;
            }
            std::u16string chunk;
            chunk.reserve(take);
            for (uint32_t i = 0; i < take; ++i) chunk.push_back(read_char(cref, i, caller_tok, caller_il));
            const auto encoded = encode_io_text(enc, chunk);
            if (encoded.size() > bspan.span_len) fail_vm(caller_tok, caller_il, 6, "System.ArgumentException");
            const Val bref = Val::make_ref(bspan.ref_kind, bspan.ref_owner, bspan.ref_offset);
            for (uint32_t i = 0; i < encoded.size(); ++i) write_byte(bref, i, encoded[i], caller_tok, caller_il);
            var_slot(args.at(4), caller_tok, caller_il) = Val::make_i32(take);
            var_slot(args.at(5), caller_tok, caller_il) = Val::make_i32(static_cast<uint32_t>(encoded.size()));
            var_slot(args.at(6), caller_tok, caller_il) = Val::make_i32(take == cspan.span_len ? 1u : 0u);
            return Val::make_null();
        }
        case IntrinsicKind::ArrayPoolShared: {
            Val r; r.kind = ValKind::ArrayPoolObj; r.u64 = 1u; return r;
        }
        case IntrinsicKind::ArrayPoolRent: {
            const int32_t len = args.at(1).as_i32();
            if (len < 0) fail_vm(caller_tok, caller_il, 6, "System.ArgumentOutOfRangeException");
            Val r; r.kind = ValKind::ByteArray;
            r.u64 = len ? host.bytes.create(len) : host.empty_bytes();
            return r;
        }
        case IntrinsicKind::SbCtorCap: {
            const int32_t cap = std::max(16, args.at(1).as_i32());
            auto& sb = builders.at(args.at(0).as_u32() - 1);
            sb.capacity = cap;
            sb.text.reserve(static_cast<size_t>(cap));
            return Val::make_null();
        }
        case IntrinsicKind::SbGetCapacity:
            return Val::make_i32(static_cast<uint32_t>(builders.at(args.at(0).as_u32() - 1).capacity));
        case IntrinsicKind::SbClear: {
            builders.at(args.at(0).as_u32() - 1).text.clear();
            return args.at(0);
        }
        case IntrinsicKind::SbAppendCharRef: {
            auto& sb = builders.at(args.at(0).as_u32() - 1);
            const Val& cref = args.at(1);
            const int32_t count = args.at(2).as_i32();
            if (count < 0) fail_vm(caller_tok, caller_il, 6, "System.ArgumentOutOfRangeException");
            if (sb.text.size() + static_cast<size_t>(count) > 4u * 1024u * 1024u)
                fail_vm(caller_tok, caller_il, 7, "binary I/O string builder limit");
            for (int32_t i = 0; i < count; ++i)
                sb.text.push_back(read_char(cref, static_cast<uint32_t>(i), caller_tok, caller_il));
            if (static_cast<int32_t>(sb.text.size()) > sb.capacity)
                sb.capacity = static_cast<int32_t>(sb.text.size());
            return Val::make_null();
        }
        case IntrinsicKind::SbToString: {
            const auto& sb = builders.at(args.at(0).as_u32() - 1);
            Val r; r.kind = ValKind::StringObj; r.u64 = host.strings.create(sb.text); return r;
        }
        default:
            fail_vm(caller_tok, caller_il, 5, "unsupported binary I/O intrinsic");
        }
    }

    Val invoke_method(uint32_t target_tok, std::vector<Val> call_args,
                      uint8_t owner_tag, uint32_t owner_td,
                      uint8_t method_tag, uint32_t method_td,
                      const Method* caller_method, const Instruction* call_site, uint32_t depth) {
        if (!depth) fail_vm(target_tok, 0, 7, "binary I/O call depth limit");
        const auto it = graph.methods.find(target_tok);
        if (it == graph.methods.end())
            fail_vm(caller_method ? caller_method->token : target_tok,
                    call_site ? call_site->il : 0, 5, "unbound binary I/O CoreLib target");
        const auto& body = it->second;
        const bool emit_trace = host.trace && caller_method && call_site &&
                                body.intrinsic == IntrinsicKind::None;
        const bool emit_memmove = host.trace && caller_method && call_site &&
                                  body.intrinsic == IntrinsicKind::SpanHelpersMemmove;
        if (emit_trace || emit_memmove)
            host.trace(graph.core->image, *caller_method, *call_site, *body.method, "enter");
        try {
            Val res;
            if (body.intrinsic != IntrinsicKind::None) {
                res = run_intrinsic(body, call_args, method_tag, method_td,
                                    caller_method ? caller_method->token : target_tok,
                                    call_site ? call_site->il : 0, depth - 1);
            } else {
                res = run_body(body, std::move(call_args), owner_tag, owner_td,
                               method_tag, method_td, depth - 1);
            }
            if (emit_trace || emit_memmove)
                host.trace(graph.core->image, *caller_method, *call_site, *body.method, "return");
            return res;
        } catch (...) {
            if (emit_trace || emit_memmove)
                host.trace(graph.core->image, *caller_method, *call_site, *body.method, "unwind");
            throw;
        }
    }

    Val run_body(const MethodBody& body, std::vector<Val> call_args,
                 uint8_t owner_tag, uint32_t owner_td,
                 uint8_t method_tag, uint32_t method_td, uint32_t depth) {
        const uint32_t fid = static_cast<uint32_t>(frames.size());
        frames.emplace_back();
        {
            auto& f = frames.back();
            f.body = &body;
            f.args = std::move(call_args);
            f.locals.resize(body.fn.method->local_count);
            for (size_t i = 0; i < f.locals.size(); ++i) {
                if (i < body.local_tags.size() && body.local_tags[i] == 0x15u &&
                    (body.local_tokens[i] == graph.td_span || body.local_tokens[i] == graph.td_ro_span)) {
                    f.locals[i].kind = ValKind::Span;
                    f.locals[i].readonly = body.local_tokens[i] == graph.td_ro_span;
                } else {
                    f.locals[i] = Val::make_null();
                }
            }
            f.owner_arg_tag = owner_tag;
            f.owner_arg_td = owner_td;
            f.method_arg_tag = method_tag;
            f.method_arg_td = method_td;
        }

        struct FrameGuard {
            std::vector<ExecFrame>& frames;
            ~FrameGuard() { frames.pop_back(); }
        } guard{frames};

        const auto& code = body.fn.code;
        const auto& handlers = body.fn.handlers;
        const uint32_t mt = body.method->token;
        uint32_t pc = 0;

        auto pop = [&](uint32_t il) -> Val {
            auto& st = frames[fid].stack;
            if (st.empty()) fail_vm(mt, il, 3, "binary I/O evaluation stack underflow");
            Val v = st.back();
            st.pop_back();
            return v;
        };
        auto push = [&](const Val& v) { frames[fid].stack.push_back(v); };

        auto compare_values = [&](const Val& a, const Val& b, uint32_t op, uint32_t il) -> bool {
            const bool wide = a.kind == ValKind::Int64 || b.kind == ValKind::Int64;
            switch (op) {
            case 0x2e: case 0x3b: case 0xfe01: // beq / ceq
                return wide ? (a.as_u64() == b.as_u64()) : (a.as_u32() == b.as_u32());
            case 0x33: case 0x40: // bne.un
                return wide ? (a.as_u64() != b.as_u64()) : (a.as_u32() != b.as_u32());
            case 0x2f: case 0x3c: // bge
                return wide ? (a.as_i64() >= b.as_i64()) : (a.as_i32() >= b.as_i32());
            case 0x30: case 0x3d: case 0xfe02: // bgt / cgt
                return wide ? (a.as_i64() > b.as_i64()) : (a.as_i32() > b.as_i32());
            case 0x31: case 0x3e: // ble
                return wide ? (a.as_i64() <= b.as_i64()) : (a.as_i32() <= b.as_i32());
            case 0x32: case 0x3f: case 0xfe04: // blt / clt
                return wide ? (a.as_i64() < b.as_i64()) : (a.as_i32() < b.as_i32());
            case 0x34: case 0x41: // bge.un
                return wide ? (a.as_u64() >= b.as_u64()) : (a.as_u32() >= b.as_u32());
            case 0x35: case 0x42: case 0xfe03: // bgt.un / cgt.un
                return wide ? (a.as_u64() > b.as_u64()) : (a.as_u32() > b.as_u32());
            case 0x36: case 0x43: // ble.un
                return wide ? (a.as_u64() <= b.as_u64()) : (a.as_u32() <= b.as_u32());
            case 0x37: case 0x44: case 0xfe05: // blt.un / clt.un
                return wide ? (a.as_u64() < b.as_u64()) : (a.as_u32() < b.as_u32());
            default:
                fail_vm(mt, il, 5, "unsupported binary I/O compare");
            }
        };

        std::vector<uint32_t> finally_resume;
        std::exception_ptr pending_exception;

        while (pc < code.size()) {
            const auto& ins = code[pc];
            step(mt, ins.il);
            const uint32_t cur_pc = pc++;
            try {
                switch (ins.op) {
                case 0x00: break; // nop
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0xfe09:
                    push(frames[fid].args.at(ins.operand));
                    break;
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0xfe0c:
                    push(frames[fid].locals.at(ins.operand));
                    break;
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: case 0xfe0e:
                    frames[fid].locals.at(ins.operand) = pop(ins.il);
                    break;
                case 0x0f: case 0xfe0a:
                    push(Val::make_ref(RefKind::VarAddr, fid, ins.operand));
                    break;
                case 0x10: case 0xfe0b:
                    frames[fid].args.at(ins.operand) = pop(ins.il);
                    break;
                case 0x12: case 0xfe0d:
                    push(Val::make_ref(RefKind::VarAddr, fid, (1u << 28) | ins.operand));
                    break;
                case 0x14: push(Val::make_null()); break;
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
                case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
                case 0x1f: case 0x20:
                    push(Val::make_i32(ins.operand));
                    break;
                case 0x21: push(Val::make_i64(ins.wide)); break;
                case 0x22: push(Val::make_f32(static_cast<uint32_t>(ins.wide))); break;
                case 0x23: push(Val::make_f64(ins.wide)); break;
                case 0x25: {
                    auto& st = frames[fid].stack;
                    if (st.empty()) fail_vm(mt, ins.il, 3, "dup on empty stack");
                    st.push_back(st.back());
                    break;
                }
                case 0x26: (void)pop(ins.il); break;
                case 0x2a:
                    return body.has_return ? pop(ins.il) : Val::make_null();
                case 0x2b: case 0x38: pc = ins.target; break;
                case 0x2c: case 0x39: if (!pop(ins.il).is_truthy()) pc = ins.target; break;
                case 0x2d: case 0x3a: if (pop(ins.il).is_truthy()) pc = ins.target; break;
                case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32:
                case 0x33: case 0x34: case 0x35: case 0x36: case 0x37:
                case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f:
                case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: {
                    const Val rhs = pop(ins.il);
                    const Val lhs = pop(ins.il);
                    if (compare_values(lhs, rhs, ins.op, ins.il)) pc = ins.target;
                    break;
                }
                case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: {
                    const Val rhs = pop(ins.il);
                    const Val lhs = pop(ins.il);
                    push(Val::make_i32(compare_values(lhs, rhs, ins.op, ins.il) ? 1u : 0u));
                    break;
                }
                case 0x45: {
                    const uint32_t idx = pop(ins.il).as_u32();
                    if (idx < ins.targets.size()) pc = ins.targets[idx];
                    break;
                }
                case 0x46: { const Val r = pop(ins.il); push(Val::make_i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(read_byte(r, 0, mt, ins.il)))))); break; }
                case 0x47: { const Val r = pop(ins.il); push(Val::make_i32(read_byte(r, 0, mt, ins.il))); break; }
                case 0x4a: {
                    const Val r = pop(ins.il);
                    if (r.ref_kind == RefKind::VarAddr) push(var_slot(r, mt, ins.il));
                    else fail_vm(mt, ins.il, 5, "unsupported ldind.i4 target");
                    break;
                }
                case 0x52: {
                    const Val v = pop(ins.il);
                    const Val r = pop(ins.il);
                    write_byte(r, 0, static_cast<uint8_t>(v.as_u32() & 0xffu), mt, ins.il);
                    break;
                }
                case 0x54: {
                    const Val v = pop(ins.il);
                    const Val r = pop(ins.il);
                    if (r.ref_kind == RefKind::VarAddr) var_slot(r, mt, ins.il) = Val::make_i32(v.as_u32());
                    else fail_vm(mt, ins.il, 5, "unsupported stind.i4 target");
                    break;
                }
                case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c:
                case 0x5d: case 0x5e: case 0x5f: case 0x60: case 0x61:
                case 0x62: case 0x63: case 0x64: {
                    const Val rhs = pop(ins.il);
                    const Val lhs = pop(ins.il);
                    const bool shift_op = ins.op == 0x62u || ins.op == 0x63u || ins.op == 0x64u;
                    const bool wide = shift_op ? (lhs.kind == ValKind::Int64)
                                               : (lhs.kind == ValKind::Int64 || rhs.kind == ValKind::Int64);
                    if (wide) {
                        const uint64_t a = lhs.as_u64(), b = rhs.as_u64();
                        const int64_t sa = lhs.as_i64(), sb = rhs.as_i64();
                        uint64_t res = 0;
                        switch (ins.op) {
                        case 0x58: res = a + b; break;
                        case 0x59: res = a - b; break;
                        case 0x5a: res = a * b; break;
                        case 0x5b:
                            if (!sb) fail_vm(mt, ins.il, 6, "System.DivideByZeroException");
                            res = static_cast<uint64_t>(sa / sb);
                            break;
                        case 0x5c:
                            if (!b) fail_vm(mt, ins.il, 6, "System.DivideByZeroException");
                            res = a / b;
                            break;
                        case 0x5d:
                            if (!sb) fail_vm(mt, ins.il, 6, "System.DivideByZeroException");
                            res = static_cast<uint64_t>(sa % sb);
                            break;
                        case 0x5e:
                            if (!b) fail_vm(mt, ins.il, 6, "System.DivideByZeroException");
                            res = a % b;
                            break;
                        case 0x5f: res = a & b; break;
                        case 0x60: res = a | b; break;
                        case 0x61: res = a ^ b; break;
                        case 0x62: res = a << (rhs.as_u32() & 63u); break;
                        case 0x63: res = static_cast<uint64_t>(sa >> (rhs.as_u32() & 63u)); break;
                        case 0x64: res = a >> (rhs.as_u32() & 63u); break;
                        }
                        push(Val::make_i64(res));
                    } else {
                        const uint32_t a = lhs.as_u32(), b = rhs.as_u32();
                        const int32_t sa = lhs.as_i32(), sb = rhs.as_i32();
                        uint32_t res = 0;
                        switch (ins.op) {
                        case 0x58: res = a + b; break;
                        case 0x59: res = a - b; break;
                        case 0x5a: res = a * b; break;
                        case 0x5b:
                            if (!sb) fail_vm(mt, ins.il, 6, "System.DivideByZeroException");
                            res = static_cast<uint32_t>(sa / sb);
                            break;
                        case 0x5c:
                            if (!b) fail_vm(mt, ins.il, 6, "System.DivideByZeroException");
                            res = a / b;
                            break;
                        case 0x5d:
                            if (!sb) fail_vm(mt, ins.il, 6, "System.DivideByZeroException");
                            res = static_cast<uint32_t>(sa % sb);
                            break;
                        case 0x5e:
                            if (!b) fail_vm(mt, ins.il, 6, "System.DivideByZeroException");
                            res = a % b;
                            break;
                        case 0x5f: res = a & b; break;
                        case 0x60: res = a | b; break;
                        case 0x61: res = a ^ b; break;
                        case 0x62: res = a << (b & 31u); break;
                        case 0x63: res = static_cast<uint32_t>(sa >> (b & 31u)); break;
                        case 0x64: res = a >> (b & 31u); break;
                        }
                        push(Val::make_i32(res));
                    }
                    break;
                }
                case 0x65: {
                    const Val v = pop(ins.il);
                    if (v.kind == ValKind::Int64) push(Val::make_i64(0ull - v.as_u64()));
                    else push(Val::make_i32(0u - v.as_u32()));
                    break;
                }
                case 0x66: {
                    const Val v = pop(ins.il);
                    if (v.kind == ValKind::Int64) push(Val::make_i64(~v.as_u64()));
                    else push(Val::make_i32(~v.as_u32()));
                    break;
                }
                case 0x67: push(Val::make_i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(pop(ins.il).as_u32()))))); break;
                case 0x68: push(Val::make_i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(pop(ins.il).as_u32()))))); break;
                case 0x69: push(Val::make_i32(pop(ins.il).as_u32())); break;
                case 0x6a: push(Val::make_i64(static_cast<uint64_t>(pop(ins.il).as_i64()))); break;
                case 0x6d: push(Val::make_i32(pop(ins.il).as_u32())); break;
                case 0x6e: push(Val::make_i64(pop(ins.il).as_u64())); break;
                case 0xd1: push(Val::make_i32(pop(ins.il).as_u32() & 0xffffu)); break;
                case 0xd2: push(Val::make_i32(pop(ins.il).as_u32() & 0xffu)); break;
                case 0xd3: push(Val::make_i64(static_cast<uint64_t>(pop(ins.il).as_i64()))); break;
                case 0xe0: push(Val::make_i64(pop(ins.il).as_u64())); break;
                case 0x71: { // ldobj
                    const Val addr = pop(ins.il);
                    if (addr.ref_kind == RefKind::VarAddr) push(var_slot(addr, mt, ins.il));
                    else fail_vm(mt, ins.il, 5, "unsupported binary I/O ldobj");
                    break;
                }
                case 0x72: { // ldstr
                    const auto text = graph.user_strings->read_with_control_flags(ins.operand, 0, 0x00ffffffu);
                    Val r; r.kind = ValKind::StringObj; r.u64 = host.strings.create(text);
                    push(r);
                    break;
                }
                case 0x75: { // isinst
                    const Val v = pop(ins.il);
                    if (v.kind == ValKind::Null) { push(Val::make_null()); break; }
                    if (ins.operand == graph.td_unicode_encoding && v.kind == ValKind::EncodingObj) {
                        const auto fmt = codec_format(v.as_u32());
                        push((fmt == CodecFormat::Little16 || fmt == CodecFormat::Big16) ? v : Val::make_null());
                        break;
                    }
                    push(Val::make_null());
                    break;
                }
                case 0x7a: { // throw
                    const Val ex = pop(ins.il);
                    if (ex.kind != ValKind::ExcObj || !ex.as_u32() || ex.as_u32() > exceptions.size())
                        fail_vm(mt, ins.il, 6, "System.NullReferenceException");
                    const auto& e = exceptions[ex.as_u32() - 1];
                    LinkedBinaryIO::Failure fault;
                    fault.status = 6;
                    fault.token = mt;
                    fault.il_offset = ins.il;
                    fault.reason = exception_reason(e.type_name);
                    if (!fault.reason) fault.reason = "System.Exception";
                    fault.image = &graph.core->image;
                    fault.message = e.message;
                    fault.parameter = e.type_name == "System.ObjectDisposedException" ? e.object_name : e.param_name;
                    fault.actual = e.actual_str;
                    fault.hresult = e.hresult;
                    fault.has_message = e.has_message;
                    fault.has_actual = e.has_actual;
                    throw fault;
                }
                case 0x7b: { // ldfld
                    const Val obj = pop(ins.il);
                    const auto role = graph.resolve_field_role(ins.operand);
                    push(load_field(obj, role, mt, ins.il));
                    break;
                }
                case 0x7c: { // ldflda
                    const Val obj = pop(ins.il);
                    const auto role = graph.resolve_field_role(ins.operand);
                    if (role == FieldRole::RawArrayData || role == FieldRole::RawDataData) {
                        if (obj.kind == ValKind::ByteArray)
                            push(Val::make_ref(RefKind::ManagedBytes, obj.as_u32(), 0u));
                        else if (obj.kind == ValKind::CharArray)
                            push(Val::make_ref(RefKind::ManagedChars, obj.as_u32(), 0u));
                        else fail_vm(mt, ins.il, 3, "invalid RawData ldflda receiver");
                    } else if (role == FieldRole::MsLastReadTask) {
                        push(Val::make_ref(RefKind::FieldAddr, obj.as_u32(), 0u));
                    } else {
                        fail_vm(mt, ins.il, 5, "unsupported binary I/O ldflda");
                    }
                    break;
                }
                case 0x7d: { // stfld
                    const Val val = pop(ins.il);
                    const Val obj = pop(ins.il);
                    const auto role = graph.resolve_field_role(ins.operand);
                    store_field(obj, role, val, mt, ins.il);
                    break;
                }
                case 0x7e: { // ldsfld
                    const auto role = graph.resolve_field_role(ins.operand);
                    if (role == FieldRole::BitConverterLittleEndian) {
                        push(Val::make_i32(1u));
                    } else if (role == FieldRole::StringEmpty) {
                        Val r; r.kind = ValKind::StringObj; r.u64 = host.strings.symbol(u""); push(r);
                    } else if (role == FieldRole::StreamNull) {
                        Val r; r.kind = ValKind::StreamObj; r.u64 = host.streams.null_stream(); push(r);
                    } else if (role == FieldRole::SbCacheInstance) {
                        Val r; r.kind = cached_sb ? ValKind::SbObj : ValKind::Null; r.u64 = cached_sb; push(r);
                    } else if (role == FieldRole::EmptyArrayValue) {
                        if (frames[fid].method_arg_tag != 0x05u)
                            fail_vm(mt, ins.il, 5, "unsupported EmptyArray<T> element");
                        Val r; r.kind = ValKind::ByteArray; r.u64 = host.empty_bytes(); push(r);
                    } else {
                        fail_vm(mt, ins.il, 5, "unsupported binary I/O ldsfld");
                    }
                    break;
                }
                case 0x80: { // stsfld
                    const Val val = pop(ins.il);
                    const auto role = graph.resolve_field_role(ins.operand);
                    if (role == FieldRole::SbCacheInstance) {
                        cached_sb = val.kind == ValKind::SbObj ? val.as_u32() : 0u;
                    } else {
                        fail_vm(mt, ins.il, 5, "unsupported binary I/O stsfld");
                    }
                    break;
                }
                case 0x8c: { // box
                    const Val v = pop(ins.il);
                    Val b;
                    if (v.kind == ValKind::Int64) { b.kind = ValKind::BoxedInt64; b.u64 = v.u64; }
                    else { b.kind = ValKind::BoxedInt32; b.u64 = v.as_u32(); }
                    push(b);
                    break;
                }
                case 0x8d: { // newarr
                    const int32_t len = pop(ins.il).as_i32();
                    if (len < 0) fail_vm(mt, ins.il, 6, "System.OverflowException");
                    uint32_t elem_td = ins.operand;
                    if ((elem_td >> 24) == 27) {
                        const uint64_t tid = type_id_for_token(elem_td, frames[fid]);
                        elem_td = static_cast<uint32_t>(tid);
                    }
                    if (elem_td == graph.td_byte) {
                        Val r; r.kind = ValKind::ByteArray;
                        r.u64 = len ? host.bytes.create(len) : host.empty_bytes();
                        push(r);
                    } else if (elem_td == graph.td_char) {
                        Val r; r.kind = ValKind::CharArray;
                        r.u64 = host.chars.create(len);
                        push(r);
                    } else {
                        fail_vm(mt, ins.il, 5, "unsupported binary I/O newarr element");
                    }
                    break;
                }
                case 0x8e: { // ldlen
                    const Val arr = pop(ins.il);
                    if (arr.kind == ValKind::ByteArray && arr.as_u32())
                        push(Val::make_i32(host.bytes.size(arr.as_u32())));
                    else if (arr.kind == ValKind::CharArray && arr.as_u32())
                        push(Val::make_i32(host.chars.size(arr.as_u32())));
                    else fail_vm(mt, ins.il, 6, "System.NullReferenceException");
                    break;
                }
                case 0x8f: { // ldelema
                    const uint32_t idx = pop(ins.il).as_u32();
                    const Val arr = pop(ins.il);
                    if (arr.kind == ValKind::CharArray && arr.as_u32()) {
                        if (idx >= host.chars.size(arr.as_u32()))
                            fail_vm(mt, ins.il, 6, "System.IndexOutOfRangeException");
                        push(Val::make_ref(RefKind::ManagedChars, arr.as_u32(), idx));
                    } else if (arr.kind == ValKind::ByteArray && arr.as_u32()) {
                        if (idx >= host.bytes.size(arr.as_u32()))
                            fail_vm(mt, ins.il, 6, "System.IndexOutOfRangeException");
                        push(Val::make_ref(RefKind::ManagedBytes, arr.as_u32(), idx));
                    } else {
                        fail_vm(mt, ins.il, 6, "System.NullReferenceException");
                    }
                    break;
                }
                case 0x91: { // ldelem.u1
                    const uint32_t idx = pop(ins.il).as_u32();
                    const Val arr = pop(ins.il);
                    if (arr.kind != ValKind::ByteArray || !arr.as_u32())
                        fail_vm(mt, ins.il, 6, "System.NullReferenceException");
                    if (idx >= host.bytes.size(arr.as_u32()))
                        fail_vm(mt, ins.il, 6, "System.IndexOutOfRangeException");
                    push(Val::make_i32(host.bytes.read(arr.as_u32(), idx)));
                    break;
                }
                case 0x9c: { // stelem.i1
                    const uint8_t val = static_cast<uint8_t>(pop(ins.il).as_u32() & 0xffu);
                    const uint32_t idx = pop(ins.il).as_u32();
                    const Val arr = pop(ins.il);
                    if (arr.kind != ValKind::ByteArray || !arr.as_u32())
                        fail_vm(mt, ins.il, 6, "System.NullReferenceException");
                    if (idx >= host.bytes.size(arr.as_u32()))
                        fail_vm(mt, ins.il, 6, "System.IndexOutOfRangeException");
                    host.bytes.write(arr.as_u32(), idx, val);
                    break;
                }
                case 0xd0: { // ldtoken
                    Val r; r.kind = ValKind::TypeHandle;
                    r.u64 = type_id_for_token(ins.operand, frames[fid]);
                    push(r);
                    break;
                }
                case 0xfe0f: { // localloc
                    const uint64_t sz = pop(ins.il).as_u64();
                    if (sz > 65536u || stack_bufs.size() >= 64)
                        fail_vm(mt, ins.il, 7, "binary I/O stackalloc limit");
                    const uint32_t bid = static_cast<uint32_t>(stack_bufs.size());
                    stack_bufs.emplace_back(static_cast<size_t>(sz), uint8_t{0});
                    push(Val::make_ref(RefKind::StackBuf, bid, 0u));
                    break;
                }
                case 0xfe15: { // initobj
                    const Val addr = pop(ins.il);
                    if (addr.ref_kind == RefKind::VarAddr) {
                        auto& slot = var_slot(addr, mt, ins.il);
                        const bool is_span = slot.kind == ValKind::Span;
                        const bool ro = slot.readonly;
                        slot = Val::make_null();
                        if (is_span) { slot.kind = ValKind::Span; slot.readonly = ro; }
                    }
                    break;
                }
                case 0xfe1c: { // sizeof
                    uint8_t tag = 0; uint32_t td = 0;
                    if ((ins.operand >> 24) == 2) { tag = 0x11u; td = ins.operand; }
                    else if ((ins.operand >> 24) == 27) {
                        const auto blob = read_blob(*graph.core, graph.core->tables.blob(
                            graph.core->tables.get(27, ins.operand & 0xffffffu, 0)));
                        size_t pos = 0;
                        ElemType et{};
                        parse_elem_type(blob, pos, et);
                        tag = et.tag; td = et.token;
                    }
                    push(Val::make_i32(type_size(tag, td, frames[fid], ins.il)));
                    break;
                }
                case 0xdd: case 0xde: { // leave / leave.s
                    frames[fid].stack.clear();
                    // Check if leaving any protected try block with a finally handler.
                    uint32_t next_pc = ins.target;
                    for (const auto& h : handlers) {
                        if (!h.catch_type && !h.fault && h.filter == UINT32_MAX &&
                            cur_pc >= h.begin && cur_pc < h.end &&
                            (ins.target < h.begin || ins.target >= h.end)) {
                            finally_resume.push_back(ins.target);
                            next_pc = h.handler;
                            break;
                        }
                    }
                    pc = next_pc;
                    break;
                }
                case 0xdc: { // endfinally
                    if (pending_exception) {
                        auto ex = pending_exception;
                        pending_exception = nullptr;
                        std::rethrow_exception(ex);
                    }
                    if (!finally_resume.empty()) {
                        pc = finally_resume.back();
                        finally_resume.pop_back();
                    }
                    break;
                }
                case 0x28: case 0x6f: case 0x73: { // call / callvirt / newobj
                    uint32_t target = graph.resolve_member_to_methoddef(ins.operand, ins.constraint);
                    if (!target) fail_vm(mt, ins.il, 5, "unresolvable binary I/O CoreLib call");
                    const auto it_orig = graph.methods.find(target);
                    if (it_orig == graph.methods.end() &&
                        !(ins.op == 0x6fu && graph.core->owners.at(target) == graph.td_stream))
                        fail_vm(mt, ins.il, 5, "unbound binary I/O CoreLib callee");

                    uint8_t c_otag = 0, c_mtag = 0;
                    uint32_t c_otd = 0, c_mtd = 0;
                    call_generic_args(ins.operand, frames[fid], c_otag, c_otd, c_mtag, c_mtd);

                    // Determine argument count from target MethodDef metadata.
                    const auto& tm = graph.core->image.methods.at((target & 0xffffffu) - 1);
                    const bool is_static = (tm.flags & 0x10u) != 0;
                    const bool is_newobj = ins.op == 0x73u;
                    const uint32_t explicit_argc = tm.parameter_count;
                    const uint32_t pop_argc = explicit_argc + (!is_static && !is_newobj ? 1u : 0u);
                    std::vector<Val> cargs(pop_argc + (is_newobj ? 1u : 0u));
                    for (uint32_t i = pop_argc; i > 0; --i)
                        cargs[is_newobj ? i : (i - 1)] = pop(ins.il);

                    const uint32_t callee_owner_td = graph.core->owners.at(target);
                    uint32_t temp_idx = UINT32_MAX;
                    Val constructed_obj;

                    if (is_newobj) {
                        if (callee_owner_td == graph.td_span || callee_owner_td == graph.td_ro_span) {
                            temp_idx = static_cast<uint32_t>(frames[fid].temps.size());
                            Val s; s.kind = ValKind::Span; s.readonly = (callee_owner_td == graph.td_ro_span);
                            s.elem_tag = c_otag;
                            frames[fid].temps.push_back(s);
                            cargs[0] = Val::make_ref(RefKind::VarAddr, fid, (2u << 28) | temp_idx);
                        } else if (callee_owner_td == graph.td_index || callee_owner_td == graph.td_range ||
                                   callee_owner_td == graph.td_value_tuple2) {
                            temp_idx = static_cast<uint32_t>(frames[fid].temps.size());
                            Val s;
                            s.kind = callee_owner_td == graph.td_index ? ValKind::Index :
                                     callee_owner_td == graph.td_range ? ValKind::Range : ValKind::Tuple2;
                            frames[fid].temps.push_back(s);
                            cargs[0] = Val::make_ref(RefKind::VarAddr, fid, (2u << 28) | temp_idx);
                        } else if (graph.is_exception_type(callee_owner_td)) {
                            ExcState es;
                            es.type_name = graph.exception_names.at(callee_owner_td);
                            exceptions.push_back(std::move(es));
                            constructed_obj.kind = ValKind::ExcObj;
                            constructed_obj.u64 = static_cast<uint32_t>(exceptions.size());
                            cargs[0] = constructed_obj;
                        } else if (callee_owner_td == graph.td_string_builder) {
                            builders.emplace_back();
                            constructed_obj.kind = ValKind::SbObj;
                            constructed_obj.u64 = static_cast<uint32_t>(builders.size());
                            cargs[0] = constructed_obj;
                        } else {
                            fail_vm(mt, ins.il, 5, "unsupported binary I/O newobj type");
                        }
                    } else if (ins.op == 0x6fu && !is_static) {
                        const Val& recv = cargs[0];
                        if (recv.kind == ValKind::Null)
                            fail_vm(mt, ins.il, 6, "System.NullReferenceException");
                        if (callee_owner_td == graph.td_stream) {
                            if (recv.kind != ValKind::StreamObj)
                                fail_vm(mt, ins.il, 3, "invalid Stream virtual receiver");
                            const uint32_t sid = recv.as_u32();
                            if (host.streams.is_memory_instance(sid)) {
                                if (const auto ov = graph.ms_overrides.find(target); ov != graph.ms_overrides.end())
                                    target = ov->second;
                            } else if (host.streams.is_null_instance(sid)) {
                                if (const auto ov = graph.null_overrides.find(target); ov != graph.null_overrides.end())
                                    target = ov->second;
                            } else {
                                fail_vm(mt, ins.il, 5, "unsupported binary I/O stream receiver");
                            }
                        }
                    }

                    const Val ret = invoke_method(target, std::move(cargs), c_otag, c_otd,
                                                  c_mtag, c_mtd, body.method, &ins, depth);
                    if (is_newobj) {
                        if (temp_idx != UINT32_MAX) push(frames[fid].temps[temp_idx]);
                        else push(constructed_obj);
                    } else if (graph.methods.at(target).has_return) {
                        push(ret);
                    }
                    break;
                }
                default:
                    fail_vm(mt, ins.il, 5, "unsupported binary I/O CoreLib opcode");
                }
            } catch (...) {
                // Run matching finally handler in this frame before unwinding.
                bool handled = false;
                for (const auto& h : handlers) {
                    if (cur_pc >= h.begin && cur_pc < h.end) {
                        if (!h.catch_type && !h.fault && h.filter == UINT32_MAX) {
                            pending_exception = std::current_exception();
                            frames[fid].stack.clear();
                            pc = h.handler;
                            handled = true;
                            break;
                        }
                    }
                }
                if (!handled) throw;
            }
        }
        fail_vm(mt, 0, 3, "fell off end of binary I/O CoreLib method");
    }
};

}  // namespace binary_io_il

Number LinkedBinaryIO::execute(Host& host, uint32_t receiver, const std::vector<Arg>& args,
                               uint64_t& budget, uint32_t depth) const {
    using namespace binary_io_il;
    Runner runner{*graph_, host, args, budget, depth};
    std::vector<Val> call_args;
    call_args.reserve(args.size() + 1);

    uint32_t created = 0;
    if (graph_->request.ctor) {
        created = host.binary.allocate_linked(graph_->request.writer);
        Val self;
        self.kind = ValKind::BinaryObj;
        self.u64 = created;
        call_args.push_back(self);
    } else {
        Val self;
        self.kind = ValKind::BinaryObj;
        self.u64 = receiver;
        call_args.push_back(self);
    }

    for (size_t i = 0; i < args.size(); ++i) {
        const auto& a = args[i];
        Val v;
        switch (a.kind) {
        case Kind::I32: v = Val::make_i32(static_cast<uint32_t>(a.bits)); break;
        case Kind::I64: v = Val::make_i64(a.bits); break;
        case Kind::F32: v = Val::make_f32(static_cast<uint32_t>(a.bits)); break;
        case Kind::F64: v = Val::make_f64(a.bits); break;
        case Kind::HalfBits: v = Val::make_half(static_cast<uint16_t>(a.bits)); break;
        case Kind::IoRecord:
            v.kind = a.bits ? ValKind::StreamObj : ValKind::Null;
            v.u64 = a.bits;
            break;
        case Kind::Encoding:
            v.kind = a.bits ? ValKind::EncodingObj : ValKind::Null;
            v.u64 = a.bits;
            break;
        case Kind::ByteArray:
            v.kind = a.bits ? ValKind::ByteArray : ValKind::Null;
            v.u64 = a.bits;
            break;
        case Kind::String:
            v.kind = a.bits ? ValKind::StringObj : ValKind::Null;
            v.u64 = a.bits;
            break;
        case Kind::ByteSpan:
        case Kind::ReadOnlyByteSpan:
            v.kind = ValKind::Span;
            v.readonly = a.span_readonly || a.kind == Kind::ReadOnlyByteSpan;
            v.elem_tag = 0x05u;
            v.span_len = a.span_length;
            if (a.span_stack) {
                v.ref_kind = RefKind::CallerStack;
                v.ref_owner = static_cast<uint32_t>(i);
                v.ref_offset = 0u;
            } else if (a.bits) {
                v.ref_kind = RefKind::ManagedBytes;
                v.ref_owner = static_cast<uint32_t>(a.bits);
                v.ref_offset = a.span_offset;
            } else {
                v.ref_kind = RefKind::None;
                v.ref_owner = 0u;
                v.ref_offset = 0u;
            }
            break;
        default:
            v = Val::make_null();
            break;
        }
        call_args.push_back(v);
    }

    try {
        const uint32_t bounded_depth = std::min(depth, 32u);
        const Val ret = runner.invoke_method(graph_->entry_token, std::move(call_args),
                                             0, 0, 0, 0, nullptr, nullptr, bounded_depth);
        if (graph_->request.ctor) return {Kind::IoRecord, created};
        const Kind rk = graph_->request.signature.result.kind;
        if (rk == Kind::Void) return {Kind::Void, 0};
        return {rk, ret.u64};
    } catch (...) {
        if (created) host.binary.rollback_linked(created);
        throw;
    }
}

}  // namespace novaclr::vm::typed
