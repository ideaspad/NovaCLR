// Included inside Machine in src/vm/typed/execute.cpp.
// Executes verified .NET 10.0.14 System.Private.CoreLib.dll IL for
// System.TimeOnly formatting (ToString, ToShortTimeString, ToLongTimeString,
// TryFormat<char>, TryFormat<byte>, and boxed interfaces).

    enum class TfSTag : uint8_t {
        Void, Int, Ptr, Span, Builder, String, Dtfi, Culture, Calendar, Encoding,
        Tuple2, Delegate, MethodPtr, Type, Object, StringArray, ByteArray, Exception, Rune
    };

    enum class TfRKind : uint8_t {
        Localloc,
        ScratchBytes,
        CallerCharSpan,
        CallerByteSpan,
        StringChars,
        WritableString,
        ReadOnlyBytes,
        LocalSlot,
        BuilderSpanField,
        OutIntCell,
    };

    Value run_time_format(const LinkedTimeFormat& graph, Frame& caller_frame, const Instruction& call_ins,
                          uint64_t ticks, const std::vector<Value>& args, Location site) {
        using Body = LinkedTimeFormat::Body;
        using Step = LinkedTimeFormat::Step;
        using FieldId = LinkedTimeFormat::FieldId;
        using TypeKind = LinkedTimeFormat::TypeKind;
        using ServiceOp = LinkedTimeFormat::ServiceOp;
        using LocalKind = LinkedTimeFormat::LocalKind;
        using EntryKind = LinkedTimeFormat::EntryKind;
        using STag = TfSTag;
        using RKind = TfRKind;

        struct Slot {
            TfSTag tag = TfSTag::Int;
            uint64_t a = 0;      // int64/uint64 value, region id, string id, builder id, handle, etc.
            uint32_t b = 0;      // byte offset (Ptr/Span) or second word (Tuple2.Item2 / Exception msg)
            uint32_t c = 0;      // element count (Span) or hresult (Exception)
            uint8_t d = 0;       // elem byte size (Span: 1/2/4) or flags (String: 1=writable region)
        };

        struct Region {
            TfRKind kind = TfRKind::Localloc;
            std::vector<uint8_t> buf;
            std::u16string u16;
            uint32_t handle = 0;   // caller Chars/Bytes handle, StringPool id, frame_idx, or builder_idx
            uint32_t start = 0;    // caller span start index or slot_idx
            uint32_t count = 0;    // caller span element count
            const std::vector<uint8_t>* ro = nullptr;
            bool read_only = false;
        };

        struct BuilderState {
            Slot span{};           // Span<T>
            uint32_t array_reg = 0;
            int32_t pos = 0;
        };

        struct ExecFrame {
            uint32_t body_idx = 0;
            std::vector<Slot> args;
            std::vector<Slot> locals;
        };

        struct RaisedFormat {
            std::string type;
            uint32_t message = 0;
            int32_t hresult = 0;
            const Method* method = nullptr;
            uint32_t il_offset = 0;
        };

        struct AuditEntry {
            const Method* caller = nullptr;
            uint32_t il = 0;
            uint32_t operand = 0;
            const Method* callee = nullptr;
            const char* phase = nullptr;
        };

        std::vector<Region> regions(1); // index 0 = null
        std::vector<BuilderState> builders(1);
        std::vector<ExecFrame> call_frames;
        std::vector<std::vector<uint32_t>> string_arrays(1);
        std::vector<std::vector<uint8_t>> byte_arrays(1);
        std::map<uint32_t, std::array<uint32_t, 3>> dtfi_utf8_cache; // dtfi_handle -> {am, pm, sep} byte_array ids
        std::array<Slot, 2> cached_actions{};
        uint32_t dtf_invariant = 0;
        uint32_t dtf_abbrev_months = 0;
        uint32_t dtf_abbrev_days = 0;
        uint32_t dtf_fixed_formats = 0;
        bool cctor_done = false;
        const Value* out_int_cell = nullptr;
        std::vector<AuditEntry> audit_log;

        const auto add_region = [&](Region r) -> uint32_t {
            if (regions.size() >= 65536) site.error(7, "TimeOnly formatting region limit");
            const auto id = static_cast<uint32_t>(regions.size());
            regions.push_back(std::move(r));
            return id;
        };

        const auto reg_byte_len = [&](uint32_t rid) -> uint32_t {
            if (!rid || rid >= regions.size()) site.error(3, "invalid TimeOnly formatting region");
            const auto& r = regions[rid];
            switch (r.kind) {
            case RKind::Localloc:
            case RKind::ScratchBytes: return static_cast<uint32_t>(r.buf.size());
            case RKind::CallerCharSpan: return r.count * 2u;
            case RKind::CallerByteSpan: return r.count;
            case RKind::StringChars: return static_cast<uint32_t>(strings_.text(r.handle).size()) * 2u;
            case RKind::WritableString: return static_cast<uint32_t>(r.u16.size()) * 2u;
            case RKind::ReadOnlyBytes: return static_cast<uint32_t>(r.ro ? r.ro->size() : r.buf.size());
            default: return 0;
            }
        };

        const auto read_byte = [&](uint32_t rid, uint32_t off) -> uint8_t {
            if (!rid || rid >= regions.size()) site.error(3, "invalid formatting memory read");
            const auto& r = regions[rid];
            switch (r.kind) {
            case RKind::Localloc:
            case RKind::ScratchBytes:
                if (off >= r.buf.size()) site.error(3, "formatting buffer read out of range");
                return r.buf[off];
            case RKind::CallerCharSpan: {
                if (off >= r.count * 2u) site.error(3, "caller char span read out of range");
                const uint16_t ch = chars_.read(r.handle, r.start + (off >> 1), &strings_);
                return static_cast<uint8_t>((off & 1u) ? (ch >> 8) : (ch & 0xffu));
            }
            case RKind::CallerByteSpan:
                if (off >= r.count) site.error(3, "caller byte span read out of range");
                return bytes_.read(r.handle, r.start + off);
            case RKind::StringChars: {
                const auto sv = strings_.text(r.handle);
                if (off >= sv.size() * 2u) site.error(3, "string read out of range");
                const uint16_t ch = static_cast<uint16_t>(sv[off >> 1]);
                return static_cast<uint8_t>((off & 1u) ? (ch >> 8) : (ch & 0xffu));
            }
            case RKind::WritableString: {
                if (off >= r.u16.size() * 2u) site.error(3, "writable string read out of range");
                const uint16_t ch = static_cast<uint16_t>(r.u16[off >> 1]);
                return static_cast<uint8_t>((off & 1u) ? (ch >> 8) : (ch & 0xffu));
            }
            case RKind::ReadOnlyBytes: {
                const auto& vec = r.ro ? *r.ro : r.buf;
                if (off >= vec.size()) site.error(3, "readonly table read out of range");
                return vec[off];
            }
            default:
                site.error(3, "unsupported formatting memory read");
            }
        };

        const auto write_byte = [&](uint32_t rid, uint32_t off, uint8_t val) {
            if (!rid || rid >= regions.size()) site.error(3, "invalid formatting memory write");
            auto& r = regions[rid];
            if (r.read_only) site.error(3, "write to readonly formatting region");
            switch (r.kind) {
            case RKind::Localloc:
            case RKind::ScratchBytes:
                if (off >= r.buf.size()) site.error(3, "formatting buffer write out of range");
                r.buf[off] = val;
                return;
            case RKind::CallerByteSpan:
                if (off >= r.count) site.error(3, "caller byte span write out of range");
                bytes_.write(r.handle, r.start + off, val);
                return;
            case RKind::CallerCharSpan: {
                if (off >= r.count * 2u) site.error(3, "caller char span write out of range");
                const uint32_t idx = r.start + (off >> 1);
                uint16_t cur = chars_.read(r.handle, idx, &strings_);
                if (off & 1u) cur = static_cast<uint16_t>((cur & 0x00ffu) | (static_cast<uint16_t>(val) << 8));
                else cur = static_cast<uint16_t>((cur & 0xff00u) | val);
                chars_.write(r.handle, idx, cur);
                return;
            }
            case RKind::WritableString: {
                if (off >= r.u16.size() * 2u) site.error(3, "writable string write out of range");
                uint16_t cur = static_cast<uint16_t>(r.u16[off >> 1]);
                if (off & 1u) cur = static_cast<uint16_t>((cur & 0x00ffu) | (static_cast<uint16_t>(val) << 8));
                else cur = static_cast<uint16_t>((cur & 0xff00u) | val);
                r.u16[off >> 1] = static_cast<char16_t>(cur);
                return;
            }
            default:
                site.error(3, "unsupported formatting memory write");
            }
        };

        const auto read_u16 = [&](uint32_t rid, uint32_t off) -> uint16_t {
            const uint16_t lo = read_byte(rid, off);
            const uint16_t hi = read_byte(rid, off + 1u);
            return static_cast<uint16_t>(lo | (hi << 8));
        };

        const auto read_u32 = [&](uint32_t rid, uint32_t off) -> uint32_t {
            return static_cast<uint32_t>(read_u16(rid, off)) |
                   (static_cast<uint32_t>(read_u16(rid, off + 2u)) << 16);
        };

        const auto write_u16 = [&](uint32_t rid, uint32_t off, uint16_t val) {
            if (!rid || rid >= regions.size()) site.error(3, "invalid formatting u16 write");
            auto& r = regions[rid];
            if (r.kind == RKind::CallerCharSpan && !(off & 1u)) {
                if (off + 2u > r.count * 2u) site.error(3, "caller char span write out of range");
                chars_.write(r.handle, r.start + (off >> 1), val);
                return;
            }
            if (r.kind == RKind::WritableString && !(off & 1u)) {
                if (off + 2u > r.u16.size() * 2u) site.error(3, "writable string write out of range");
                r.u16[off >> 1] = static_cast<char16_t>(val);
                return;
            }
            write_byte(rid, off, static_cast<uint8_t>(val & 0xffu));
            write_byte(rid, off + 1u, static_cast<uint8_t>(val >> 8));
        };

        const auto copy_bytes = [&](uint32_t dst_r, uint32_t dst_off, uint32_t src_r, uint32_t src_off, uint32_t len) {
            if (!len) return;
            const uint32_t dst_lim = reg_byte_len(dst_r);
            const uint32_t src_lim = reg_byte_len(src_r);
            if (dst_off > dst_lim || len > dst_lim - dst_off || src_off > src_lim || len > src_lim - src_off)
                site.error(3, "formatting copy out of range");
            std::vector<uint8_t> tmp(len);
            for (uint32_t i = 0; i < len; ++i) tmp[i] = read_byte(src_r, src_off + i);
            for (uint32_t i = 0; i < len; ++i) write_byte(dst_r, dst_off + i, tmp[i]);
        };

        const auto read_u16_span = [&](const Slot& sp) -> std::u16string {
            if (sp.tag != STag::Span || sp.d != 2u) site.error(3, "expected char span");
            std::u16string out;
            out.resize(sp.c);
            const uint32_t rid = static_cast<uint32_t>(sp.a);
            for (uint32_t i = 0; i < sp.c; ++i) out[i] = static_cast<char16_t>(read_u16(rid, sp.b + i * 2u));
            return out;
        };

        const auto materialize_string = [&](const Slot& s) -> uint32_t {
            if (s.tag != STag::String) site.error(3, "expected string slot");
            if (!s.a) return 0;
            if (s.d == 1u) {
                const auto rid = static_cast<uint32_t>(s.a);
                if (!rid || rid >= regions.size() || regions[rid].kind != RKind::WritableString)
                    site.error(3, "invalid writable string");
                return strings_.create(regions[rid].u16);
            }
            return static_cast<uint32_t>(s.a);
        };

        const auto string_text = [&](const Slot& s) -> std::u16string_view {
            if (s.tag != STag::String || !s.a) site.error(6, "System.NullReferenceException");
            if (s.d == 1u) {
                const auto rid = static_cast<uint32_t>(s.a);
                return regions.at(rid).u16;
            }
            return strings_.text(static_cast<uint32_t>(s.a));
        };

        const auto utf8_encode = [](std::u16string_view sv) -> std::vector<uint8_t> {
            std::vector<uint8_t> out;
            out.reserve(sv.size());
            for (size_t i = 0; i < sv.size(); ++i) {
                uint32_t cp = static_cast<uint16_t>(sv[i]);
                if (cp >= 0xd800u && cp <= 0xdbffu && i + 1 < sv.size()) {
                    const uint32_t lo = static_cast<uint16_t>(sv[i + 1]);
                    if (lo >= 0xdc00u && lo <= 0xdfffu) {
                        cp = 0x10000u + (((cp - 0xd800u) << 10) | (lo - 0xdc00u));
                        ++i;
                    }
                }
                if (cp < 0x80u) {
                    out.push_back(static_cast<uint8_t>(cp));
                } else if (cp < 0x800u) {
                    out.push_back(static_cast<uint8_t>(0xc0u | (cp >> 6)));
                    out.push_back(static_cast<uint8_t>(0x80u | (cp & 0x3fu)));
                } else if (cp < 0x10000u) {
                    out.push_back(static_cast<uint8_t>(0xe0u | (cp >> 12)));
                    out.push_back(static_cast<uint8_t>(0x80u | ((cp >> 6) & 0x3fu)));
                    out.push_back(static_cast<uint8_t>(0x80u | (cp & 0x3fu)));
                } else {
                    out.push_back(static_cast<uint8_t>(0xf0u | (cp >> 18)));
                    out.push_back(static_cast<uint8_t>(0x80u | ((cp >> 12) & 0x3fu)));
                    out.push_back(static_cast<uint8_t>(0x80u | ((cp >> 6) & 0x3fu)));
                    out.push_back(static_cast<uint8_t>(0x80u | (cp & 0x3fu)));
                }
            }
            return out;
        };

        const auto slot_ref = [&](const Slot& ptr) -> Slot& {
            if (ptr.tag != STag::Ptr) site.error(3, "expected local/field address");
            const auto rid = static_cast<uint32_t>(ptr.a);
            if (!rid || rid >= regions.size()) site.error(3, "invalid address region");
            const auto& r = regions[rid];
            if (r.kind == RKind::LocalSlot) {
                auto& f = call_frames.at(r.handle);
                const uint32_t is_local = r.count;
                return is_local ? f.locals.at(r.start) : f.args.at(r.start);
            }
            if (r.kind == RKind::BuilderSpanField) {
                return builders.at(r.handle).span;
            }
            site.error(3, "address does not refer to a slot");
        };

        const auto read_slot_or_val = [&](const Slot& v) -> Slot {
            if (v.tag == STag::Ptr) {
                const auto rid = static_cast<uint32_t>(v.a);
                const auto& r = regions.at(rid);
                if (r.kind == RKind::LocalSlot || r.kind == RKind::BuilderSpanField) return slot_ref(v);
            }
            return v;
        };

        const auto dtfi_invariant_handle = [&]() -> uint32_t {
            return static_cast<uint32_t>(
                date_formats_.property_value("get_InvariantInfo", 0, {}, strings_, calendars_).bits);
        };

        const auto dtfi_get_instance = [&](const Slot& prov) -> uint32_t {
            if (prov.tag == STag::Dtfi && prov.a) return static_cast<uint32_t>(prov.a);
            if (prov.tag == STag::Culture && prov.a) {
                return static_cast<uint32_t>(
                    date_formats_.property_value("GetInstance", 0, {{Kind::InvariantCulture, prov.a}},
                                                 strings_, calendars_).bits);
            }
            return static_cast<uint32_t>(
                date_formats_.property_value("get_CurrentInfo", 0, {}, strings_, calendars_).bits);
        };

        const auto dtfi_string_prop = [&](uint32_t handle, std::string_view prop) -> uint32_t {
            return static_cast<uint32_t>(
                date_formats_.property_value(prop, handle, {}, strings_, calendars_).bits);
        };

        std::function<Slot(uint32_t, std::vector<Slot>, const Method*, const Instruction*)> exec_body;

        const auto ensure_cctor = [&](const Method* caller_m, const Instruction* at_ins) {
            if (cctor_done || graph.cctor_index() == UINT32_MAX) return;
            cctor_done = true;
            (void)exec_body(graph.cctor_index(), {}, caller_m, at_ins);
        };

        exec_body = [&](uint32_t body_idx, std::vector<Slot> in_args,
                        const Method* audit_caller, const Instruction* audit_ins) -> Slot {
            if (frames_.size() + call_frames.size() >= depth_) site.error(7, "TimeOnly formatting call depth");
            const auto& body = graph.bodies().at(body_idx);
            if (in_args.size() != body.arg_count) site.error(3, "TimeOnly formatting argument arity mismatch");

#ifdef NOVACLR_BCL_AUDIT
            if (audit_caller && audit_ins) {
                audit_log.push_back({audit_caller, audit_ins->il, audit_ins->operand, body.method, "enter"});
            }
#else
            (void)audit_caller;
            (void)audit_ins;
#endif
            const auto frame_idx = static_cast<uint32_t>(call_frames.size());
            call_frames.push_back({body_idx, std::move(in_args), {}});
            auto& locals = call_frames[frame_idx].locals;
            locals.resize(body.locals.size());
            for (size_t i = 0; i < body.locals.size(); ++i) {
                switch (body.locals[i]) {
                case LocalKind::ValueListBuilder: {
                    const auto bid = static_cast<uint32_t>(builders.size());
                    builders.emplace_back();
                    locals[i] = {STag::Builder, bid};
                    break;
                }
                case LocalKind::Span:
                case LocalKind::ReadOnlySpan:
                    locals[i] = {STag::Span, 0, 0, 0, body.char_size ? body.char_size : uint8_t{2}};
                    break;
                case LocalKind::Tuple2:
                    locals[i] = {STag::Tuple2, 0, 0};
                    break;
                default:
                    locals[i] = {STag::Int, 0};
                    break;
                }
            }

            const auto& code = body.fn.code;
            const auto& steps = body.steps;
            std::vector<Slot> stk;
            stk.reserve(body.method->max_stack + 4u);
            const auto pop = [&]() -> Slot {
                if (stk.empty()) site.error(3, "TimeOnly formatting stack underflow");
                auto v = stk.back();
                stk.pop_back();
                return v;
            };
            const auto branch_to = [&](size_t& pc, uint32_t target_idx) {
                if (target_idx >= code.size()) site.error(3, "invalid TimeOnly formatting branch target");
                pc = target_idx;
            };

            size_t pc = 0;
            try {
                while (pc < code.size()) {
                    if (!remaining_) site.error(7, "TimeOnly formatting instruction budget");
                    --remaining_;
                    const auto& ins = code[pc];
                    const auto& step = steps[pc];
                    ++pc;

                    switch (ins.op) {
                    case 0x00: break;
                    case 0x02: case 0x03: case 0x04: case 0x05:
                        stk.push_back(call_frames[frame_idx].args.at(ins.op - 2u));
                        break;
                    case 0x0e:
                        stk.push_back(call_frames[frame_idx].args.at(ins.operand));
                        break;
                    case 0x0f: { // ldarga.s
                        Region r;
                        r.kind = RKind::LocalSlot;
                        r.handle = frame_idx;
                        r.start = ins.operand;
                        r.count = 0; // arg
                        stk.push_back({STag::Ptr, add_region(std::move(r)), 0});
                        break;
                    }
                    case 0x10: // starg.s
                        call_frames[frame_idx].args.at(ins.operand) = pop();
                        break;
                    case 0x06: case 0x07: case 0x08: case 0x09:
                        stk.push_back(call_frames[frame_idx].locals.at(ins.op - 6u));
                        break;
                    case 0x11:
                        stk.push_back(call_frames[frame_idx].locals.at(ins.operand));
                        break;
                    case 0x12: { // ldloca.s
                        Region r;
                        r.kind = RKind::LocalSlot;
                        r.handle = frame_idx;
                        r.start = ins.operand;
                        r.count = 1; // local
                        stk.push_back({STag::Ptr, add_region(std::move(r)), 0});
                        break;
                    }
                    case 0x0a: case 0x0b: case 0x0c: case 0x0d:
                        call_frames[frame_idx].locals.at(ins.op - 0x0au) = pop();
                        break;
                    case 0x13:
                        call_frames[frame_idx].locals.at(ins.operand) = pop();
                        break;
                    case 0x14: stk.push_back({STag::String, 0}); break; // ldnull
                    case 0x15: stk.push_back({STag::Int, static_cast<uint64_t>(int64_t{-1})}); break;
                    case 0x16: case 0x17: case 0x18: case 0x19:
                    case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
                        stk.push_back({STag::Int, static_cast<uint64_t>(ins.op - 0x16u)});
                        break;
                    case 0x1f: case 0x20:
                        stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(ins.operand)))});
                        break;
                    case 0x21:
                        stk.push_back({STag::Int, ins.wide});
                        break;
                    case 0x25:
                        if (stk.empty()) site.error(3, "dup underflow");
                        stk.push_back(stk.back());
                        break;
                    case 0x26: (void)pop(); break;

                    // Branches
                    case 0x2b: case 0x38: branch_to(pc, ins.target); break;
                    case 0x2c: case 0x39: {
                        const auto v = pop();
                        if (v.a == 0) branch_to(pc, ins.target);
                        break;
                    }
                    case 0x2d: case 0x3a: {
                        const auto v = pop();
                        if (v.a != 0) branch_to(pc, ins.target);
                        break;
                    }
                    case 0x2e: case 0x3b: {
                        const auto r = pop(); const auto l = pop();
                        const bool eq = (l.tag == STag::Ptr && r.tag == STag::Ptr) ? (l.a == r.a && l.b == r.b) : (l.a == r.a);
                        if (eq) branch_to(pc, ins.target);
                        break;
                    }
                    case 0x33: case 0x40: {
                        const auto r = pop(); const auto l = pop();
                        const bool ne = (l.tag == STag::Ptr && r.tag == STag::Ptr) ? (l.a != r.a || l.b != r.b) : (l.a != r.a);
                        if (ne) branch_to(pc, ins.target);
                        break;
                    }
                    case 0x2f: case 0x3c: {
                        const auto r = pop(); const auto l = pop();
                        if (static_cast<int64_t>(l.a) >= static_cast<int64_t>(r.a)) branch_to(pc, ins.target);
                        break;
                    }
                    case 0x30: case 0x3d: {
                        const auto r = pop(); const auto l = pop();
                        if (static_cast<int64_t>(l.a) > static_cast<int64_t>(r.a)) branch_to(pc, ins.target);
                        break;
                    }
                    case 0x31: case 0x3e: {
                        const auto r = pop(); const auto l = pop();
                        if (static_cast<int64_t>(l.a) <= static_cast<int64_t>(r.a)) branch_to(pc, ins.target);
                        break;
                    }
                    case 0x32: case 0x3f: {
                        const auto r = pop(); const auto l = pop();
                        if (static_cast<int64_t>(l.a) < static_cast<int64_t>(r.a)) branch_to(pc, ins.target);
                        break;
                    }
                    case 0x34: case 0x41: {
                        const auto r = pop(); const auto l = pop();
                        const bool ge = (l.tag == STag::Ptr && r.tag == STag::Ptr && l.a == r.a)
                            ? (l.b >= r.b) : (l.a >= r.a);
                        if (ge) branch_to(pc, ins.target);
                        break;
                    }
                    case 0x35: case 0x42: {
                        const auto r = pop(); const auto l = pop();
                        const bool gt = (l.tag == STag::Ptr && r.tag == STag::Ptr && l.a == r.a)
                            ? (l.b > r.b) : (l.a > r.a);
                        if (gt) branch_to(pc, ins.target);
                        break;
                    }
                    case 0x36: case 0x43: {
                        const auto r = pop(); const auto l = pop();
                        const bool le = (l.tag == STag::Ptr && r.tag == STag::Ptr && l.a == r.a)
                            ? (l.b <= r.b) : (l.a <= r.a);
                        if (le) branch_to(pc, ins.target);
                        break;
                    }
                    case 0x37: case 0x44: {
                        const auto r = pop(); const auto l = pop();
                        const bool lt = (l.tag == STag::Ptr && r.tag == STag::Ptr && l.a == r.a)
                            ? (l.b < r.b) : (l.a < r.a);
                        if (lt) branch_to(pc, ins.target);
                        break;
                    }
                    case 0x45: { // switch
                        const uint32_t idx = static_cast<uint32_t>(pop().a);
                        if (idx < ins.targets.size()) branch_to(pc, ins.targets[idx]);
                        break;
                    }

                    // Indirect loads / stores
                    case 0x47: { // ldind.u1
                        const auto p = pop();
                        stk.push_back({STag::Int, read_byte(static_cast<uint32_t>(p.a), p.b)});
                        break;
                    }
                    case 0x49: { // ldind.u2
                        const auto p = pop();
                        stk.push_back({STag::Int, read_u16(static_cast<uint32_t>(p.a), p.b)});
                        break;
                    }
                    case 0x4a: { // ldind.i4
                        const auto p = pop();
                        const auto rid = static_cast<uint32_t>(p.a);
                        if (regions.at(rid).kind == RKind::LocalSlot) {
                            stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(slot_ref(p).a)))});
                        } else {
                            stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(read_u32(rid, p.b))))});
                        }
                        break;
                    }
                    case 0x52: { // stind.i1
                        const auto val = pop(); const auto p = pop();
                        write_byte(static_cast<uint32_t>(p.a), p.b, static_cast<uint8_t>(val.a));
                        break;
                    }
                    case 0x53: { // stind.i2
                        const auto val = pop(); const auto p = pop();
                        write_u16(static_cast<uint32_t>(p.a), p.b, static_cast<uint16_t>(val.a));
                        break;
                    }
                    case 0x54: { // stind.i4
                        const auto val = pop(); const auto p = pop();
                        const auto rid = static_cast<uint32_t>(p.a);
                        const auto& r = regions.at(rid);
                        const int32_t i32 = static_cast<int32_t>(val.a);
                        if (r.kind == RKind::OutIntCell) {
                            if (!out_int_cell) site.error(3, "missing out int destination");
                            write(*out_int_cell, {static_cast<uint32_t>(i32)}, site);
                        } else if (r.kind == RKind::LocalSlot) {
                            slot_ref(p) = {STag::Int, static_cast<uint64_t>(static_cast<int64_t>(i32))};
                        } else {
                            write_u16(rid, p.b, static_cast<uint16_t>(static_cast<uint32_t>(i32) & 0xffffu));
                            write_u16(rid, p.b + 2u, static_cast<uint16_t>(static_cast<uint32_t>(i32) >> 16));
                        }
                        break;
                    }

                    // Arithmetic / Bitwise (handles pointer arithmetic on Ptr + int and Ptr - Ptr!)
                    case 0x58: { // add
                        const auto r = pop(); const auto l = pop();
                        if (l.tag == STag::Ptr) {
                            const int64_t delta = static_cast<int64_t>(r.a);
                            const int64_t next = static_cast<int64_t>(l.b) + delta;
                            if (next < 0 || static_cast<uint64_t>(next) > reg_byte_len(static_cast<uint32_t>(l.a)))
                                site.error(3, "pointer add out of bounds");
                            stk.push_back({STag::Ptr, l.a, static_cast<uint32_t>(next)});
                        } else if (r.tag == STag::Ptr) {
                            const int64_t delta = static_cast<int64_t>(l.a);
                            const int64_t next = static_cast<int64_t>(r.b) + delta;
                            if (next < 0 || static_cast<uint64_t>(next) > reg_byte_len(static_cast<uint32_t>(r.a)))
                                site.error(3, "pointer add out of bounds");
                            stk.push_back({STag::Ptr, r.a, static_cast<uint32_t>(next)});
                        } else {
                            stk.push_back({STag::Int, l.a + r.a});
                        }
                        break;
                    }
                    case 0x59: { // sub
                        const auto r = pop(); const auto l = pop();
                        if (l.tag == STag::Ptr && r.tag == STag::Ptr) {
                            if (l.a != r.a) site.error(3, "pointer difference across regions");
                            stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(l.b) - static_cast<int64_t>(r.b))});
                        } else if (l.tag == STag::Ptr) {
                            const int64_t next = static_cast<int64_t>(l.b) - static_cast<int64_t>(r.a);
                            if (next < 0) site.error(3, "pointer sub underflow");
                            stk.push_back({STag::Ptr, l.a, static_cast<uint32_t>(next)});
                        } else {
                            stk.push_back({STag::Int, l.a - r.a});
                        }
                        break;
                    }
                    case 0x5a: { const auto r = pop(); const auto l = pop(); stk.push_back({STag::Int, l.a * r.a}); break; }
                    case 0x5b: {
                        const auto r = pop(); const auto l = pop();
                        if (!r.a) site.error(6, "System.DivideByZeroException");
                        stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(l.a) / static_cast<int64_t>(r.a))});
                        break;
                    }
                    case 0x5c: {
                        const auto r = pop(); const auto l = pop();
                        if (!r.a) site.error(6, "System.DivideByZeroException");
                        stk.push_back({STag::Int, l.a / r.a});
                        break;
                    }
                    case 0x5d: {
                        const auto r = pop(); const auto l = pop();
                        if (!r.a) site.error(6, "System.DivideByZeroException");
                        stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(l.a) % static_cast<int64_t>(r.a))});
                        break;
                    }
                    case 0x5e: {
                        const auto r = pop(); const auto l = pop();
                        if (!r.a) site.error(6, "System.DivideByZeroException");
                        stk.push_back({STag::Int, l.a % r.a});
                        break;
                    }
                    case 0x5f: { const auto r = pop(); const auto l = pop(); stk.push_back({STag::Int, l.a & r.a}); break; }
                    case 0x60: { const auto r = pop(); const auto l = pop(); stk.push_back({STag::Int, l.a | r.a}); break; }
                    case 0x61: { const auto r = pop(); const auto l = pop(); stk.push_back({STag::Int, l.a ^ r.a}); break; }
                    case 0x62: { const auto r = pop(); const auto l = pop(); stk.push_back({STag::Int, l.a << (r.a & 63u)}); break; }
                    case 0x63: {
                        const auto r = pop(); const auto l = pop();
                        stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(l.a) >> (r.a & 63u))});
                        break;
                    }
                    case 0x64: { const auto r = pop(); const auto l = pop(); stk.push_back({STag::Int, l.a >> (r.a & 63u)}); break; }
                    case 0x65: { const auto v = pop(); stk.push_back({STag::Int, static_cast<uint64_t>(-static_cast<int64_t>(v.a))}); break; }
                    case 0x66: { const auto v = pop(); stk.push_back({STag::Int, ~v.a}); break; }

                    // Conversions
                    case 0x67: { const auto v = pop(); stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(v.a)))}); break; }
                    case 0x68: { const auto v = pop(); stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(v.a)))}); break; }
                    case 0x69: { const auto v = pop(); stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.a)))}); break; }
                    case 0x6a: { const auto v = pop(); stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(v.a))}); break; }
                    case 0x6d: { const auto v = pop(); stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<uint32_t>(v.a))}); break; }
                    case 0x6e: { const auto v = pop(); stk.push_back({STag::Int, v.a}); break; }
                    case 0xd1: { const auto v = pop(); stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<uint16_t>(v.a))}); break; }
                    case 0xd2: { const auto v = pop(); stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<uint8_t>(v.a))}); break; }
                    case 0xd3: case 0xe0: {
                        // conv.i / conv.u: preserve Ptr as pinned pointer!
                        const auto v = pop();
                        stk.push_back(v);
                        break;
                    }
                    case 0xd9: { // mul.ovf.un
                        const auto r = pop(); const auto l = pop();
                        if (r.a && l.a > UINT64_MAX / r.a) site.error(6, "System.OverflowException");
                        stk.push_back({STag::Int, l.a * r.a});
                        break;
                    }

                    // Comparisons
                    case 0xfe01: {
                        const auto r = pop(); const auto l = pop();
                        const bool eq = (l.tag == STag::Ptr && r.tag == STag::Ptr) ? (l.a == r.a && l.b == r.b) : (l.a == r.a);
                        stk.push_back({STag::Int, eq ? 1u : 0u});
                        break;
                    }
                    case 0xfe02: {
                        const auto r = pop(); const auto l = pop();
                        stk.push_back({STag::Int, static_cast<int64_t>(l.a) > static_cast<int64_t>(r.a) ? 1u : 0u});
                        break;
                    }
                    case 0xfe03: {
                        const auto r = pop(); const auto l = pop();
                        stk.push_back({STag::Int, l.a > r.a ? 1u : 0u});
                        break;
                    }
                    case 0xfe04: {
                        const auto r = pop(); const auto l = pop();
                        stk.push_back({STag::Int, static_cast<int64_t>(l.a) < static_cast<int64_t>(r.a) ? 1u : 0u});
                        break;
                    }
                    case 0xfe05: {
                        const auto r = pop(); const auto l = pop();
                        stk.push_back({STag::Int, l.a < r.a ? 1u : 0u});
                        break;
                    }

                    // Strings, tokens, sizeof, localloc, arrays, ldobj/stobj/initobj/box
                    case 0x72: {
                        const auto sid = strings_.create(graph.literals().at(step.index));
                        stk.push_back({STag::String, sid});
                        break;
                    }
                    case 0xfe06: // ldftn
                        stk.push_back({STag::MethodPtr, step.index});
                        break;
                    case 0xd0: // ldtoken
                        stk.push_back({STag::Type, static_cast<uint64_t>(step.type)});
                        break;
                    case 0xfe1c: { // sizeof
                        uint32_t sz = 0;
                        if (step.type == TypeKind::TChar) sz = body.char_size;
                        else if (step.type == TypeKind::Char) sz = 2;
                        else if (step.type == TypeKind::Byte) sz = 1;
                        else site.error(5, "unsupported sizeof in TimeOnly formatting");
                        stk.push_back({STag::Int, sz});
                        break;
                    }
                    case 0xfe0f: { // localloc
                        const uint64_t bytes_needed = pop().a;
                        if (bytes_needed > 4096) site.error(7, "TimeOnly formatting localloc limit");
                        Region r;
                        r.kind = RKind::Localloc;
                        r.buf.assign(static_cast<size_t>(bytes_needed), 0u);
                        stk.push_back({STag::Ptr, add_region(std::move(r)), 0});
                        break;
                    }
                    case 0x71: { // ldobj
                        const auto p = pop();
                        const auto rid = static_cast<uint32_t>(p.a);
                        const auto& r = regions.at(rid);
                        if (r.kind == RKind::LocalSlot) {
                            stk.push_back(slot_ref(p));
                        } else if (step.type == TypeKind::TChar) {
                            const uint64_t v = body.char_size == 1 ? read_byte(rid, p.b) : read_u16(rid, p.b);
                            stk.push_back({STag::Int, v});
                        } else {
                            site.error(5, "unsupported ldobj in TimeOnly formatting");
                        }
                        break;
                    }
                    case 0x81: { // stobj
                        const auto val = pop(); const auto p = pop();
                        const auto rid = static_cast<uint32_t>(p.a);
                        const auto& r = regions.at(rid);
                        if (r.kind == RKind::LocalSlot) {
                            slot_ref(p) = val;
                        } else if (step.type == TypeKind::TChar) {
                            if (body.char_size == 1) write_byte(rid, p.b, static_cast<uint8_t>(val.a));
                            else write_u16(rid, p.b, static_cast<uint16_t>(val.a));
                        } else {
                            site.error(5, "unsupported stobj in TimeOnly formatting");
                        }
                        break;
                    }
                    case 0xfe15: { // initobj
                        const auto p = pop();
                        if (step.type == TypeKind::SpanTChar)
                            slot_ref(p) = {STag::Span, 0, 0, 0, body.char_size ? body.char_size : uint8_t{2}};
                        else
                            slot_ref(p) = {STag::Int, 0};
                        break;
                    }
                    case 0x8c: { // box (used by ParseQuoteString for SR.Format(msg, char))
                        const auto v = pop();
                        if (step.type == TypeKind::Char) {
                            const char16_t ch = static_cast<char16_t>(v.a);
                            stk.push_back({STag::String, strings_.create(std::u16string_view(&ch, 1))});
                        } else {
                            stk.push_back({STag::Object, v.a});
                        }
                        break;
                    }
                    case 0x8d: { // newarr (String[] in DateTimeFormat..cctor)
                        const int32_t len = static_cast<int32_t>(pop().a);
                        if (len < 0 || len > 1024) site.error(7, "TimeOnly formatting array size limit");
                        if (step.type == TypeKind::String) {
                            const auto aid = static_cast<uint32_t>(string_arrays.size());
                            string_arrays.emplace_back(static_cast<size_t>(len), 0u);
                            stk.push_back({STag::StringArray, aid});
                        } else {
                            site.error(5, "unsupported newarr in TimeOnly formatting");
                        }
                        break;
                    }
                    case 0x8e: { // ldlen
                        const auto arr = pop();
                        if (arr.tag == STag::StringArray) {
                            stk.push_back({STag::Int, string_arrays.at(static_cast<size_t>(arr.a)).size()});
                        } else if (arr.tag == STag::ByteArray) {
                            stk.push_back({STag::Int, byte_arrays.at(static_cast<size_t>(arr.a)).size()});
                        } else {
                            site.error(3, "invalid ldlen target");
                        }
                        break;
                    }
                    case 0x9a: { // ldelem.ref
                        const int32_t idx = static_cast<int32_t>(pop().a);
                        const auto arr = pop();
                        if (arr.tag != STag::StringArray || !arr.a) site.error(3, "invalid ldelem.ref target");
                        const auto& vec = string_arrays.at(static_cast<size_t>(arr.a));
                        if (idx < 0 || static_cast<size_t>(idx) >= vec.size())
                            site.error(6, "System.IndexOutOfRangeException");
                        stk.push_back({STag::String, vec[static_cast<size_t>(idx)]});
                        break;
                    }
                    case 0xa2: { // stelem.ref
                        const auto val = pop();
                        const int32_t idx = static_cast<int32_t>(pop().a);
                        const auto arr = pop();
                        if (arr.tag != STag::StringArray || !arr.a) site.error(3, "invalid stelem.ref target");
                        auto& vec = string_arrays.at(static_cast<size_t>(arr.a));
                        if (idx < 0 || static_cast<size_t>(idx) >= vec.size())
                            site.error(6, "System.IndexOutOfRangeException");
                        vec[static_cast<size_t>(idx)] = materialize_string(val);
                        break;
                    }

                    // Fields (instance & static)
                    case 0x7b: { // ldfld
                        const auto obj = pop();
                        switch (step.field) {
                        case FieldId::TimeOnly_Ticks:
                        case FieldId::DateTime_DateData:
                        case FieldId::TimeSpan_Ticks:
                            stk.push_back({STag::Int, read_slot_or_val(obj).a});
                            break;
                        case FieldId::Vlb_Span: {
                            const auto b = read_slot_or_val(obj);
                            stk.push_back(builders.at(static_cast<size_t>(b.a)).span);
                            break;
                        }
                        case FieldId::Vlb_Array: {
                            const auto b = read_slot_or_val(obj);
                            stk.push_back({STag::Ptr, builders.at(static_cast<size_t>(b.a)).array_reg, 0});
                            break;
                        }
                        case FieldId::Vlb_Pos: {
                            const auto b = read_slot_or_val(obj);
                            stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(builders.at(static_cast<size_t>(b.a)).pos))});
                            break;
                        }
                        case FieldId::Tuple_Item1:
                            stk.push_back({STag::Int, read_slot_or_val(obj).a});
                            break;
                        case FieldId::Tuple_Item2:
                            stk.push_back({STag::Int, read_slot_or_val(obj).b});
                            break;
                        case FieldId::Dtfi_AmUtf8:
                        case FieldId::Dtfi_PmUtf8:
                        case FieldId::Dtfi_SepUtf8: {
                            const auto dh = static_cast<uint32_t>(obj.a);
                            const size_t slot_i = step.field == FieldId::Dtfi_AmUtf8 ? 0u :
                                                  step.field == FieldId::Dtfi_PmUtf8 ? 1u : 2u;
                            const auto it = dtfi_utf8_cache.find(dh);
                            const uint32_t aid = it == dtfi_utf8_cache.end() ? 0u : it->second[slot_i];
                            stk.push_back({STag::ByteArray, aid});
                            break;
                        }
                        default:
                            site.error(5, "unsupported ldfld in TimeOnly formatting");
                        }
                        break;
                    }
                    case 0x7c: { // ldflda
                        const auto obj = pop();
                        if (step.field == FieldId::Vlb_Span) {
                            const auto b = read_slot_or_val(obj);
                            Region r;
                            r.kind = RKind::BuilderSpanField;
                            r.handle = static_cast<uint32_t>(b.a);
                            stk.push_back({STag::Ptr, add_region(std::move(r)), 0});
                        } else {
                            site.error(5, "unsupported ldflda in TimeOnly formatting");
                        }
                        break;
                    }
                    case 0x7d: { // stfld
                        const auto val = pop();
                        const auto obj = pop();
                        switch (step.field) {
                        case FieldId::DateTime_DateData:
                        case FieldId::TimeSpan_Ticks:
                            slot_ref(obj) = {STag::Int, val.a};
                            break;
                        case FieldId::Vlb_Span: {
                            const auto b = read_slot_or_val(obj);
                            builders.at(static_cast<size_t>(b.a)).span = val;
                            break;
                        }
                        case FieldId::Vlb_Array: {
                            const auto b = read_slot_or_val(obj);
                            builders.at(static_cast<size_t>(b.a)).array_reg = static_cast<uint32_t>(val.a);
                            break;
                        }
                        case FieldId::Vlb_Pos: {
                            const auto b = read_slot_or_val(obj);
                            builders.at(static_cast<size_t>(b.a)).pos = static_cast<int32_t>(val.a);
                            break;
                        }
                        case FieldId::Dtfi_AmUtf8:
                        case FieldId::Dtfi_PmUtf8:
                        case FieldId::Dtfi_SepUtf8: {
                            const auto dh = static_cast<uint32_t>(obj.a);
                            const size_t slot_i = step.field == FieldId::Dtfi_AmUtf8 ? 0u :
                                                  step.field == FieldId::Dtfi_PmUtf8 ? 1u : 2u;
                            dtfi_utf8_cache[dh][slot_i] = static_cast<uint32_t>(val.a);
                            break;
                        }
                        default:
                            site.error(5, "unsupported stfld in TimeOnly formatting");
                        }
                        break;
                    }
                    case 0x7e: { // ldsfld
                        switch (step.field) {
                        case FieldId::String_Empty:
                            stk.push_back({STag::String, strings_.create(u"")});
                            break;
                        case FieldId::Dtf_InvariantInfo:
                            ensure_cctor(body.method, &ins);
                            stk.push_back({STag::Dtfi, dtf_invariant});
                            break;
                        case FieldId::Dtf_FixedNumberFormats:
                            ensure_cctor(body.method, &ins);
                            stk.push_back({STag::StringArray, dtf_fixed_formats});
                            break;
                        case FieldId::TimeOnly_C9:
                            stk.push_back({STag::Object, 1u});
                            break;
                        case FieldId::TimeOnly_C90_0:
                            stk.push_back(cached_actions[0]);
                            break;
                        case FieldId::TimeOnly_C90_1:
                            stk.push_back(cached_actions[1]);
                            break;
                        default:
                            site.error(5, "unsupported ldsfld in TimeOnly formatting");
                        }
                        break;
                    }
                    case 0x7f: { // ldsflda
                        if (step.field == FieldId::Rva_TwoDigitsBytes) {
                            Region r;
                            r.kind = RKind::ReadOnlyBytes;
                            r.ro = &graph.two_digits_bytes();
                            r.read_only = true;
                            stk.push_back({STag::Ptr, add_region(std::move(r)), 0});
                        } else {
                            site.error(5, "unsupported ldsflda in TimeOnly formatting");
                        }
                        break;
                    }
                    case 0x80: { // stsfld
                        const auto val = pop();
                        switch (step.field) {
                        case FieldId::Dtf_InvariantInfo: dtf_invariant = static_cast<uint32_t>(val.a); break;
                        case FieldId::Dtf_AbbrevMonths: dtf_abbrev_months = static_cast<uint32_t>(val.a); break;
                        case FieldId::Dtf_AbbrevDays: dtf_abbrev_days = static_cast<uint32_t>(val.a); break;
                        case FieldId::Dtf_FixedNumberFormats: dtf_fixed_formats = static_cast<uint32_t>(val.a); break;
                        case FieldId::TimeOnly_C90_0: cached_actions[0] = val; break;
                        case FieldId::TimeOnly_C90_1: cached_actions[1] = val; break;
                        default: site.error(5, "unsupported stsfld in TimeOnly formatting");
                        }
                        break;
                    }

                    // Throw
                    case 0x7a: {
                        const auto ex = pop();
                        if (ex.tag != STag::Exception) site.error(3, "invalid exception object in TimeOnly formatting");
#ifdef NOVACLR_BCL_AUDIT
                        audit_log.push_back({body.method, ins.il, 0u, body.method, "throw"});
#endif
                        throw RaisedFormat{"System.FormatException", ex.b, static_cast<int32_t>(ex.c),
                                           body.method, ins.il};
                    }

                    // Calls & newobj
                    case 0x28: case 0x6f: case 0x73: {
                        if (step.kind == Step::Kind::UnsupportedBranch) {
                            site.error(5, "unsupported DateTime branch reached in TimeOnly formatting");
                        }
                        if (step.kind == Step::Kind::DelegateCtor) {
                            const auto ftn = pop();
                            const auto target_obj = pop();
                            (void)target_obj;
                            if (ftn.tag != STag::MethodPtr) site.error(3, "invalid SpanAction method pointer");
                            stk.push_back({STag::Delegate, ftn.a});
                            break;
                        }
                        if (step.kind == Step::Kind::CallBody) {
                            const auto& callee = graph.bodies().at(step.index);
                            if (ins.op == 0x73) {
                                // newobj on value type (DateTime, TimeSpan) or FormatException
                                const auto pcount = static_cast<size_t>(callee.arg_count - 1u);
                                std::vector<Slot> cargs(callee.arg_count);
                                for (size_t i = pcount; i > 0; --i) cargs[i] = pop();
                                const bool is_ex = callee.method->type == "System.FormatException";
                                // Allocate temporary local-like cell for 'this'
                                const auto tmp_idx = static_cast<uint32_t>(call_frames[frame_idx].locals.size());
                                call_frames[frame_idx].locals.push_back(is_ex ? Slot{STag::Exception, 1u, 0u, 0u} : Slot{STag::Int, 0u});
                                Region r;
                                r.kind = RKind::LocalSlot;
                                r.handle = frame_idx;
                                r.start = tmp_idx;
                                r.count = 1;
                                cargs[0] = {STag::Ptr, add_region(std::move(r)), 0};
                                (void)exec_body(step.index, std::move(cargs), body.method, &ins);
                                stk.push_back(call_frames[frame_idx].locals[tmp_idx]);
                                call_frames[frame_idx].locals.pop_back();
                            } else {
                                std::vector<Slot> cargs(callee.arg_count);
                                for (size_t i = callee.arg_count; i > 0; --i) cargs[i - 1] = pop();
                                auto res = exec_body(step.index, std::move(cargs), body.method, &ins);
                                if (callee.returns_value) stk.push_back(res);
                            }
                            break;
                        }
                        if (step.kind != Step::Kind::Service) {
                            site.error(3, "unbound call step in TimeOnly formatting");
                        }

                        // Verified CoreLib service leaf execution:
                        switch (step.service) {
                        case ServiceOp::String_GetLength: {
                            const auto s = pop();
                            stk.push_back({STag::Int, string_text(s).size()});
                            break;
                        }
                        case ServiceOp::String_GetChars: {
                            const int32_t idx = static_cast<int32_t>(pop().a);
                            const auto s = pop();
                            const auto sv = string_text(s);
                            if (idx < 0 || static_cast<size_t>(idx) >= sv.size())
                                site.error(6, "System.IndexOutOfRangeException");
                            stk.push_back({STag::Int, static_cast<uint16_t>(sv[static_cast<size_t>(idx)])});
                            break;
                        }
                        case ServiceOp::String_GetRawStringData: {
                            const auto s = pop();
                            if (s.tag != STag::String || !s.a) site.error(6, "System.NullReferenceException");
                            if (s.d == 1u) {
                                stk.push_back({STag::Ptr, s.a, 0});
                            } else {
                                Region r;
                                r.kind = RKind::StringChars;
                                r.handle = static_cast<uint32_t>(s.a);
                                r.read_only = true;
                                stk.push_back({STag::Ptr, add_region(std::move(r)), 0});
                            }
                            break;
                        }
                        case ServiceOp::String_FastAllocateString: {
                            const int64_t len = static_cast<int64_t>(pop().a);
                            if (len < 0 || len > 65536) site.error(7, "TimeOnly string allocation limit");
                            Region r;
                            r.kind = RKind::WritableString;
                            r.u16.assign(static_cast<size_t>(len), u'\0');
                            stk.push_back({STag::String, add_region(std::move(r)), 0, 0, 1u});
                            break;
                        }
                        case ServiceOp::String_Concat2: {
                            const auto s2 = pop(); const auto s1 = pop();
                            std::u16string out;
                            if (s1.a) out.append(string_text(s1));
                            if (s2.a) out.append(string_text(s2));
                            stk.push_back({STag::String, strings_.create(out)});
                            break;
                        }
                        case ServiceOp::String_Concat3: {
                            const auto s3 = pop(); const auto s2 = pop(); const auto s1 = pop();
                            std::u16string out;
                            if (s1.a) out.append(string_text(s1));
                            if (s2.a) out.append(string_text(s2));
                            if (s3.a) out.append(string_text(s3));
                            stk.push_back({STag::String, strings_.create(out)});
                            break;
                        }
                        case ServiceOp::Span_CtorPtr:
                        case ServiceOp::Span_CtorRef:
                        case ServiceOp::RoSpan_CtorPtr:
                        case ServiceOp::RoSpan_CtorRef: {
                            const uint8_t esz = step.arg_size ? step.arg_size : (body.char_size ? body.char_size : uint8_t{2});
                            const auto make_single_ref_span = [&](const Slot& ptr) -> Slot {
                                if (ptr.tag == STag::Ptr && ptr.a && regions.at(static_cast<uint32_t>(ptr.a)).kind == RKind::LocalSlot) {
                                    Region r;
                                    r.kind = RKind::WritableString;
                                    r.u16.assign(1u, static_cast<char16_t>(slot_ref(ptr).a));
                                    r.read_only = true;
                                    return {STag::Span, add_region(std::move(r)), 0, 1u, 2u};
                                }
                                return {STag::Span, ptr.a, ptr.b, 1u, esz};
                            };
                            if (step.service == ServiceOp::RoSpan_CtorRef &&
                                (step.target ? step.target->parameter_count == 1 : false)) {
                                stk.push_back(make_single_ref_span(pop()));
                            } else if (ins.op == 0x73) {
                                const auto top = pop();
                                if (step.service == ServiceOp::RoSpan_CtorRef && top.tag == STag::Ptr) {
                                    stk.push_back(make_single_ref_span(top));
                                } else {
                                    const int32_t len = static_cast<int32_t>(top.a);
                                    const auto ptr = pop();
                                    if (len < 0) site.error(6, "System.ArgumentOutOfRangeException");
                                    if (len > 0 && ptr.tag == STag::Ptr) {
                                        const uint32_t lim = reg_byte_len(static_cast<uint32_t>(ptr.a));
                                        if (ptr.b > lim || static_cast<uint64_t>(len) * esz > lim - ptr.b)
                                            site.error(3, "Span constructor out of bounds");
                                    }
                                    stk.push_back({STag::Span, ptr.a, ptr.b, static_cast<uint32_t>(len), esz});
                                }
                            } else {
                                site.error(5, "unsupported direct Span.ctor call");
                            }
                            break;
                        }
                        case ServiceOp::Span_GetLength:
                        case ServiceOp::RoSpan_GetLength: {
                            const auto sp = read_slot_or_val(pop());
                            stk.push_back({STag::Int, sp.c});
                            break;
                        }
                        case ServiceOp::RoSpan_GetIsEmpty: {
                            const auto sp = read_slot_or_val(pop());
                            stk.push_back({STag::Int, sp.c == 0 ? 1u : 0u});
                            break;
                        }
                        case ServiceOp::Span_GetItem:
                        case ServiceOp::RoSpan_GetItem: {
                            const int32_t idx = static_cast<int32_t>(pop().a);
                            const auto sp = read_slot_or_val(pop());
                            if (idx < 0 || static_cast<uint32_t>(idx) >= sp.c)
                                site.error(6, "System.IndexOutOfRangeException");
                            stk.push_back({STag::Ptr, sp.a, sp.b + static_cast<uint32_t>(idx) * sp.d});
                            break;
                        }
                        case ServiceOp::Span_Slice1: {
                            const int32_t start = static_cast<int32_t>(pop().a);
                            const auto sp = read_slot_or_val(pop());
                            if (start < 0 || static_cast<uint32_t>(start) > sp.c)
                                site.error(6, "System.ArgumentOutOfRangeException");
                            stk.push_back({STag::Span, sp.a, sp.b + static_cast<uint32_t>(start) * sp.d,
                                           sp.c - static_cast<uint32_t>(start), sp.d});
                            break;
                        }
                        case ServiceOp::Span_Slice2: {
                            const int32_t len = static_cast<int32_t>(pop().a);
                            const int32_t start = static_cast<int32_t>(pop().a);
                            const auto sp = read_slot_or_val(pop());
                            if (start < 0 || len < 0 || static_cast<uint32_t>(start) > sp.c ||
                                static_cast<uint32_t>(len) > sp.c - static_cast<uint32_t>(start))
                                site.error(6, "System.ArgumentOutOfRangeException");
                            stk.push_back({STag::Span, sp.a, sp.b + static_cast<uint32_t>(start) * sp.d,
                                           static_cast<uint32_t>(len), sp.d});
                            break;
                        }
                        case ServiceOp::Span_CopyTo:
                        case ServiceOp::RoSpan_CopyTo: {
                            const auto dst = pop();
                            const auto src = read_slot_or_val(pop());
                            if (src.c > dst.c) site.error(6, "System.ArgumentException");
                            copy_bytes(static_cast<uint32_t>(dst.a), dst.b,
                                       static_cast<uint32_t>(src.a), src.b, src.c * src.d);
                            break;
                        }
                        case ServiceOp::Span_TryCopyTo: {
                            const auto dst = pop();
                            const auto src = read_slot_or_val(pop());
                            if (src.c > dst.c) {
                                stk.push_back({STag::Int, 0u});
                            } else {
                                copy_bytes(static_cast<uint32_t>(dst.a), dst.b,
                                           static_cast<uint32_t>(src.a), src.b, src.c * src.d);
                                stk.push_back({STag::Int, 1u});
                            }
                            break;
                        }
                        case ServiceOp::Span_OpImplicitArray: {
                            const auto arr = pop();
                            const uint8_t esz = step.arg_size ? step.arg_size : body.char_size;
                            if (!arr.a) {
                                stk.push_back({STag::Span, 0, 0, 0, esz});
                            } else {
                                const uint32_t rid = static_cast<uint32_t>(arr.a);
                                const uint32_t len = reg_byte_len(rid) / esz;
                                stk.push_back({STag::Span, rid, 0, len, esz});
                            }
                            break;
                        }
                        case ServiceOp::RoSpan_OpImplicitArray: {
                            const auto arr = pop();
                            const uint8_t esz = step.arg_size ? step.arg_size : uint8_t{1};
                            if (!arr.a) {
                                stk.push_back({STag::Span, 0, 0, 0, esz});
                            } else if (arr.tag == STag::ByteArray) {
                                const auto& vec = byte_arrays.at(static_cast<size_t>(arr.a));
                                Region r;
                                r.kind = RKind::ReadOnlyBytes;
                                r.buf = vec;
                                r.read_only = true;
                                const uint32_t len = static_cast<uint32_t>(vec.size());
                                stk.push_back({STag::Span, add_region(std::move(r)), 0, len, 1u});
                            } else {
                                const uint32_t rid = static_cast<uint32_t>(arr.a);
                                const uint32_t len = reg_byte_len(rid) / esz;
                                stk.push_back({STag::Span, rid, 0, len, esz});
                            }
                            break;
                        }
                        case ServiceOp::Span_OpImplicitReadOnly: {
                            const auto sp = pop();
                            stk.push_back(sp);
                            break;
                        }
                        case ServiceOp::Span_ToString:
                        case ServiceOp::RoSpan_ToString: {
                            const auto sp = read_slot_or_val(pop());
                            const auto text = read_u16_span(sp);
                            stk.push_back({STag::String, strings_.create(text)});
                            break;
                        }
                        case ServiceOp::MemoryExtensions_AsSpan: {
                            const auto s = pop();
                            if (!s.a) {
                                stk.push_back({STag::Span, 0, 0, 0, 2u});
                            } else if (s.d == 1u) {
                                const auto rid = static_cast<uint32_t>(s.a);
                                stk.push_back({STag::Span, rid, 0, static_cast<uint32_t>(regions.at(rid).u16.size()), 2u});
                            } else {
                                Region r;
                                r.kind = RKind::StringChars;
                                r.handle = static_cast<uint32_t>(s.a);
                                r.read_only = true;
                                const auto len = static_cast<uint32_t>(strings_.text(r.handle).size());
                                stk.push_back({STag::Span, add_region(std::move(r)), 0, len, 2u});
                            }
                            break;
                        }
                        case ServiceOp::MemoryMarshal_GetReferenceSpan:
                        case ServiceOp::MemoryMarshal_GetReferenceRoSpan: {
                            const auto sp = pop();
                            stk.push_back({STag::Ptr, sp.a, sp.b});
                            break;
                        }
                        case ServiceOp::MemoryMarshal_AsBytesSpan:
                        case ServiceOp::MemoryMarshal_AsBytesRoSpan: {
                            const auto sp = pop();
                            stk.push_back({STag::Span, sp.a, sp.b, sp.c * sp.d, 1u});
                            break;
                        }
                        case ServiceOp::RuntimeHelpers_CreateSpan: {
                            const auto tok = pop();
                            if (tok.tag != STag::Type || static_cast<TypeKind>(tok.a) != TypeKind::RvaPow10)
                                site.error(5, "unsupported RuntimeHelpers.CreateSpan handle");
                            Region r;
                            r.kind = RKind::ReadOnlyBytes;
                            r.ro = &graph.pow10_table();
                            r.read_only = true;
                            const uint8_t esz = step.arg_size ? step.arg_size : uint8_t{4};
                            const uint32_t count = static_cast<uint32_t>(graph.pow10_table().size()) / esz;
                            stk.push_back({STag::Span, add_region(std::move(r)), 0, count, esz});
                            break;
                        }
                        case ServiceOp::RuntimeHelpers_IsRefOrContainsRef:
                            stk.push_back({STag::Int, 0u}); // char and byte contain no references
                            break;
                        case ServiceOp::Unsafe_Add: {
                            const uint64_t delta = pop().a;
                            const auto p = pop();
                            const uint8_t esz = step.arg_size ? step.arg_size : uint8_t{1};
                            const uint64_t next = p.b + delta * esz;
                            if (next > reg_byte_len(static_cast<uint32_t>(p.a)))
                                site.error(3, "Unsafe.Add out of bounds");
                            stk.push_back({STag::Ptr, p.a, static_cast<uint32_t>(next)});
                            break;
                        }
                        case ServiceOp::Unsafe_AreSame: {
                            const auto p2 = pop(); const auto p1 = pop();
                            stk.push_back({STag::Int, (p1.a == p2.a && p1.b == p2.b) ? 1u : 0u});
                            break;
                        }
                        case ServiceOp::Unsafe_BitCast: {
                            auto sp = pop();
                            const uint8_t dst_sz = step.arg_size ? step.arg_size : sp.d;
                            if (sp.d && dst_sz && sp.d != dst_sz) site.error(3, "Unsafe.BitCast size mismatch");
                            sp.d = dst_sz;
                            stk.push_back(sp);
                            break;
                        }
                        case ServiceOp::Unsafe_CopyBlockUnaligned: {
                            const uint32_t count = static_cast<uint32_t>(pop().a);
                            const auto src = pop();
                            const auto dst = pop();
                            copy_bytes(static_cast<uint32_t>(dst.a), dst.b,
                                       static_cast<uint32_t>(src.a), src.b, count);
                            break;
                        }
                        case ServiceOp::Type_GetTypeFromHandle: {
                            const auto h = pop();
                            auto tk = static_cast<TypeKind>(h.a);
                            if (tk == TypeKind::TChar) tk = (body.char_size == 2) ? TypeKind::Char : TypeKind::Byte;
                            stk.push_back({STag::Type, static_cast<uint64_t>(tk)});
                            break;
                        }
                        case ServiceOp::Type_OpEquality: {
                            const auto r = pop(); const auto l = pop();
                            stk.push_back({STag::Int, l.a == r.a ? 1u : 0u});
                            break;
                        }
                        case ServiceOp::UtfChar_CastFrom:
                        case ServiceOp::NumberBase_CreateTruncating: {
                            const auto v = pop();
                            const uint64_t mask_v = step.arg_size == 1 ? 0xffu : 0xffffu;
                            stk.push_back({STag::Int, v.a & mask_v});
                            break;
                        }
                        case ServiceOp::EqOps_OpEquality: {
                            const auto r = pop(); const auto l = pop();
                            const uint64_t mask_v = step.arg_size == 1 ? 0xffu : 0xffffu;
                            stk.push_back({STag::Int, ((l.a & mask_v) == (r.a & mask_v)) ? 1u : 0u});
                            break;
                        }
                        case ServiceOp::SpanAction_Invoke: {
                            const auto state = pop();
                            const auto span = pop();
                            const auto del = pop();
                            if (del.tag != STag::Delegate) site.error(3, "invalid SpanAction delegate");
                            const uint32_t target_body = static_cast<uint32_t>(del.a);
                            (void)exec_body(target_body, {{STag::Object, 1u}, span, state}, body.method, &ins);
                            break;
                        }
                        case ServiceOp::ArrayPool_GetShared:
                            stk.push_back({STag::Object, 2u});
                            break;
                        case ServiceOp::ArrayPool_Rent: {
                            const int32_t min_len = static_cast<int32_t>(pop().a);
                            const auto pool_obj = pop();
                            (void)pool_obj;
                            if (min_len < 0 || min_len > 65536) site.error(7, "TimeOnly ArrayPool rent limit");
                            const uint8_t esz = step.arg_size ? step.arg_size : body.char_size;
                            Region r;
                            r.kind = RKind::ScratchBytes;
                            r.buf.assign(static_cast<size_t>(min_len) * esz, 0u);
                            stk.push_back({STag::Ptr, add_region(std::move(r)), 0});
                            break;
                        }
                        case ServiceOp::ArrayPool_Return: {
                            const auto clear_flag = pop();
                            const auto arr = pop();
                            const auto pool_obj = pop();
                            (void)clear_flag; (void)arr; (void)pool_obj;
                            break;
                        }
                        case ServiceOp::Dtfi_GetInstance: {
                            const auto prov = pop();
                            stk.push_back({STag::Dtfi, dtfi_get_instance(prov)});
                            break;
                        }
                        case ServiceOp::Dtfi_GetInvariantInfo:
                            stk.push_back({STag::Dtfi, dtfi_invariant_handle()});
                            break;
                        case ServiceOp::Dtfi_GetCurrentInfo:
                            stk.push_back({STag::Dtfi, dtfi_get_instance({STag::Int, 0})});
                            break;
                        case ServiceOp::Dtfi_GetShortTimePattern: {
                            const auto dh = static_cast<uint32_t>(pop().a);
                            stk.push_back({STag::String, dtfi_string_prop(dh, "get_ShortTimePattern")});
                            break;
                        }
                        case ServiceOp::Dtfi_GetLongTimePattern: {
                            const auto dh = static_cast<uint32_t>(pop().a);
                            stk.push_back({STag::String, dtfi_string_prop(dh, "get_LongTimePattern")});
                            break;
                        }
                        case ServiceOp::Dtfi_GetTimeSeparator: {
                            const auto dh = static_cast<uint32_t>(pop().a);
                            stk.push_back({STag::String, dtfi_string_prop(dh, "get_TimeSeparator")});
                            break;
                        }
                        case ServiceOp::Dtfi_GetAMDesignator: {
                            const auto dh = static_cast<uint32_t>(pop().a);
                            stk.push_back({STag::String, dtfi_string_prop(dh, "get_AMDesignator")});
                            break;
                        }
                        case ServiceOp::Dtfi_GetPMDesignator: {
                            const auto dh = static_cast<uint32_t>(pop().a);
                            stk.push_back({STag::String, dtfi_string_prop(dh, "get_PMDesignator")});
                            break;
                        }
                        case ServiceOp::Dtfi_GetEraName: {
                            const auto era = static_cast<int32_t>(pop().a);
                            const auto dh = static_cast<uint32_t>(pop().a);
                            const auto sid = static_cast<uint32_t>(
                                date_formats_.property_value("GetEraName", dh, {{Kind::I32, static_cast<uint32_t>(era)}},
                                                             strings_, calendars_).bits);
                            stk.push_back({STag::String, sid});
                            break;
                        }
                        case ServiceOp::Dtfi_GetCalendar: {
                            const auto dh = static_cast<uint32_t>(pop().a);
                            const auto cid = static_cast<uint32_t>(
                                date_formats_.property_value("get_Calendar", dh, {}, strings_, calendars_).bits);
                            stk.push_back({STag::Calendar, cid});
                            break;
                        }
                        case ServiceOp::Dtfi_GetAbbrevMonths:
                        case ServiceOp::Dtfi_GetAbbrevDays: {
                            (void)pop();
                            stk.push_back({STag::StringArray, 0});
                            break;
                        }
                        case ServiceOp::CultureInfo_GetInvariant:
                            stk.push_back({STag::Culture, 1u});
                            break;
                        case ServiceOp::CultureInfo_GetDateTimeFormat: {
                            const auto ci = pop();
                            stk.push_back({STag::Dtfi, dtfi_get_instance(ci)});
                            break;
                        }
                        case ServiceOp::Calendar_GetId: {
                            (void)pop();
                            stk.push_back({STag::Int, 1u}); // CalendarId.GREGORIAN
                            break;
                        }
                        case ServiceOp::Calendar_GetEra: {
                            (void)pop(); // DateTime
                            (void)pop(); // Calendar
                            stk.push_back({STag::Int, 1u}); // Gregorian Era 1 (A.D.)
                            break;
                        }
                        case ServiceOp::Encoding_GetUtf8:
                            stk.push_back({STag::Encoding, 1u});
                            break;
                        case ServiceOp::Encoding_GetByteCount: {
                            const auto sp = pop();
                            (void)pop(); // Encoding
                            const auto bytes_out = utf8_encode(read_u16_span(sp));
                            stk.push_back({STag::Int, bytes_out.size()});
                            break;
                        }
                        case ServiceOp::Encoding_GetBytesSpan: {
                            const auto dst = pop();
                            const auto src = pop();
                            (void)pop(); // Encoding
                            const auto bytes_out = utf8_encode(read_u16_span(src));
                            if (bytes_out.size() > dst.c) site.error(6, "System.ArgumentException");
                            for (size_t i = 0; i < bytes_out.size(); ++i)
                                write_byte(static_cast<uint32_t>(dst.a), dst.b + static_cast<uint32_t>(i), bytes_out[i]);
                            stk.push_back({STag::Int, bytes_out.size()});
                            break;
                        }
                        case ServiceOp::Encoding_GetBytesString: {
                            const auto s = pop();
                            (void)pop(); // Encoding
                            const auto bytes_out = utf8_encode(string_text(s));
                            const auto aid = static_cast<uint32_t>(byte_arrays.size());
                            byte_arrays.push_back(bytes_out);
                            stk.push_back({STag::ByteArray, aid});
                            break;
                        }
                        case ServiceOp::Rune_CtorChar: {
                            const uint32_t ch = static_cast<uint16_t>(pop().a);
                            const auto p = pop();
                            if (ch >= 0xd800u && ch <= 0xdfffu) site.error(6, "System.ArgumentOutOfRangeException");
                            slot_ref(p) = {STag::Rune, ch};
                            break;
                        }
                        case ServiceOp::Rune_GetUtf8Len: {
                            const uint32_t cp = static_cast<uint32_t>(read_slot_or_val(pop()).a);
                            const uint32_t len = cp < 0x80u ? 1u : cp < 0x800u ? 2u : cp < 0x10000u ? 3u : 4u;
                            stk.push_back({STag::Int, len});
                            break;
                        }
                        case ServiceOp::Rune_EncodeToUtf8: {
                            const auto dst = pop();
                            const uint32_t cp = static_cast<uint32_t>(read_slot_or_val(pop()).a);
                            const char16_t ch = static_cast<char16_t>(cp);
                            const auto enc = utf8_encode(std::u16string_view(&ch, 1));
                            if (enc.size() > dst.c) site.error(6, "System.ArgumentException");
                            for (size_t i = 0; i < enc.size(); ++i)
                                write_byte(static_cast<uint32_t>(dst.a), dst.b + static_cast<uint32_t>(i), enc[i]);
                            stk.push_back({STag::Int, enc.size()});
                            break;
                        }
                        case ServiceOp::Int32_TryFormatChars:
                        case ServiceOp::Int32_TryFormatBytes: {
                            const auto prov = pop(); (void)prov;
                            const auto fmt = read_u16_span(pop());
                            const auto out_p = pop();
                            const auto dst = pop();
                            const int32_t val = static_cast<int32_t>(read_slot_or_val(pop()).a);
                            // FormatFraction passes positive fraction (0..9999999) and "0".."0000000".
                            if (val < 0 || fmt.empty() || fmt.size() > 7u ||
                                std::any_of(fmt.begin(), fmt.end(), [](char16_t c) { return c != u'0'; }))
                                site.error(5, "unexpected Int32.TryFormat pattern in DateTimeFormat.FormatFraction");
                            const size_t width = fmt.size();
                            std::string digits = std::to_string(val);
                            if (digits.size() < width) digits.insert(0, width - digits.size(), '0');
                            const bool ok = digits.size() <= dst.c;
                            if (ok) {
                                const auto rid = static_cast<uint32_t>(dst.a);
                                for (size_t i = 0; i < digits.size(); ++i) {
                                    if (step.service == ServiceOp::Int32_TryFormatChars)
                                        write_u16(rid, dst.b + static_cast<uint32_t>(i) * 2u, static_cast<uint8_t>(digits[i]));
                                    else
                                        write_byte(rid, dst.b + static_cast<uint32_t>(i), static_cast<uint8_t>(digits[i]));
                                }
                                slot_ref(out_p) = {STag::Int, static_cast<uint64_t>(digits.size())};
                            } else {
                                slot_ref(out_p) = {STag::Int, 0u};
                            }
                            stk.push_back({STag::Int, ok ? 1u : 0u});
                            break;
                        }
                        case ServiceOp::Tuple2_Ctor: {
                            const auto item2 = pop();
                            const auto item1 = pop();
                            stk.push_back({STag::Tuple2, item1.a, static_cast<uint32_t>(item2.a)});
                            break;
                        }
                        case ServiceOp::SR_GetResource: {
                            const auto sid = strings_.create(graph.literals().at(step.index));
                            stk.push_back({STag::String, sid});
                            break;
                        }
                        case ServiceOp::SR_Format1: {
                            const auto a1 = pop();
                            const auto pat = pop();
                            const auto rendered = linked_format(std::u16string(string_text(pat)),
                                                                std::u16string(string_text(a1)));
                            stk.push_back({STag::String, strings_.create(rendered)});
                            break;
                        }
                        case ServiceOp::SR_Format2: {
                            const auto a2 = pop();
                            const auto a1 = pop();
                            const auto pat = pop();
                            const auto rendered = linked_format(std::u16string(string_text(pat)),
                                                                std::u16string(string_text(a1)),
                                                                std::u16string(string_text(a2)));
                            stk.push_back({STag::String, strings_.create(rendered)});
                            break;
                        }
                        case ServiceOp::SystemException_Ctor: {
                            const auto msg = pop();
                            const auto ex_p = pop();
                            auto& ex = slot_ref(ex_p);
                            ex.tag = STag::Exception;
                            ex.b = msg.a ? materialize_string(msg) : 0u;
                            break;
                        }
                        case ServiceOp::Exception_SetHResult: {
                            const int32_t hr = static_cast<int32_t>(pop().a);
                            const auto ex_p = pop();
                            auto& ex = slot_ref(ex_p);
                            ex.c = static_cast<uint32_t>(hr);
                            break;
                        }
                        case ServiceOp::Throw_ArgumentNull:
                            throw RaisedFormat{"System.ArgumentNullException", 0u, static_cast<int32_t>(0x80004003u),
                                               body.method, ins.il};
                        case ServiceOp::Throw_ArgumentOutOfRange:
                            throw RaisedFormat{"System.ArgumentOutOfRangeException", 0u, static_cast<int32_t>(0x80131502u),
                                               body.method, ins.il};
                        default:
                            site.error(5, "unhandled service in TimeOnly formatting");
                        }
                        break;
                    }

                    case 0x2a: { // ret
                        Slot ret_val{};
                        if (body.returns_value) {
                            ret_val = pop();
                            // Finalize writable strings created by String.Create before popping frame.
                            if (ret_val.tag == STag::String && ret_val.d == 1u) {
                                ret_val = {STag::String, materialize_string(ret_val)};
                            }
                        }
                        call_frames.pop_back();
#ifdef NOVACLR_BCL_AUDIT
                        if (audit_caller && audit_ins) {
                            audit_log.push_back({audit_caller, audit_ins->il, audit_ins->operand, body.method, "return"});
                        }
#endif
                        return ret_val;
                    }
                    default:
                        site.error(5, "unexpected opcode during TimeOnly formatting execution");
                    }
                }
                site.error(3, "fell off end of CoreLib TimeOnly formatting body");
            } catch (const RaisedFormat&) {
                call_frames.pop_back();
#ifdef NOVACLR_BCL_AUDIT
                if (audit_caller && audit_ins) {
                    audit_log.push_back({audit_caller, audit_ins->il, audit_ins->operand, body.method, "unwind"});
                }
#endif
                throw;
            }
        };

        // Construct entry arguments for the root TimeOnly formatting method.
        // Arg 0 is a LocalSlot address holding the TimeOnly _ticks value.
        call_frames.push_back({UINT32_MAX, {{STag::Int, ticks}}, {}});
        Region self_reg;
        self_reg.kind = RKind::LocalSlot;
        self_reg.handle = 0;
        self_reg.start = 0;
        self_reg.count = 0;
        const Slot self_ptr{STag::Ptr, add_region(std::move(self_reg)), 0};

        const auto make_provider = [](const Value& v) -> Slot {
            if (!v.bits) return {STag::Int, 0};
            if (v.kind == Kind::DateFormatInfo) return {STag::Dtfi, v.bits};
            return {STag::Culture, v.bits};
        };

        std::vector<Slot> root_args;
        root_args.push_back(self_ptr);
        switch (graph.kind()) {
        case EntryKind::ToLongTimeString:
        case EntryKind::ToShortTimeString:
        case EntryKind::ToString0:
            break;
        case EntryKind::ToStringFormat:
            root_args.push_back({STag::String, args.at(0).bits});
            break;
        case EntryKind::ToStringProvider:
            root_args.push_back(make_provider(args.at(0)));
            break;
        case EntryKind::ToStringFormatProvider:
            root_args.push_back({STag::String, args.at(0).bits});
            root_args.push_back(make_provider(args.at(1)));
            break;
        case EntryKind::TryFormatChars:
        case EntryKind::TryFormatBytes: {
            const bool utf8 = graph.kind() == EntryKind::TryFormatBytes;
            const auto& dest = args.at(0);
            Region dst_r;
            dst_r.kind = utf8 ? RKind::CallerByteSpan : RKind::CallerCharSpan;
            dst_r.handle = dest.bits;
            dst_r.start = dest.index;
            dst_r.count = dest.count;
            const uint32_t dst_id = dest.count ? add_region(std::move(dst_r)) : 0u;
            root_args.push_back({STag::Span, dst_id, 0, dest.count, utf8 ? uint8_t{1} : uint8_t{2}});

            out_int_cell = &args.at(1);
            Region out_r;
            out_r.kind = RKind::OutIntCell;
            root_args.push_back({STag::Ptr, add_region(std::move(out_r)), 0});

            const auto& fmt_arg = args.at(2);
            const auto fmt_view = chars_.view(fmt_arg.bits, fmt_arg.index, fmt_arg.count, strings_);
            Region fmt_r;
            fmt_r.kind = RKind::WritableString;
            fmt_r.u16.assign(fmt_view.begin(), fmt_view.end());
            fmt_r.read_only = true;
            const uint32_t fmt_id = fmt_arg.count ? add_region(std::move(fmt_r)) : 0u;
            root_args.push_back({STag::Span, fmt_id, 0, fmt_arg.count, 2u});

            root_args.push_back(make_provider(args.at(3)));
            break;
        }
        }

        Slot result{};
        bool thrown = false;
        RaisedFormat raised{};
        try {
            result = exec_body(graph.entry_index(), std::move(root_args), nullptr, nullptr);
        } catch (const RaisedFormat& ex) {
            thrown = true;
            raised = ex;
        }

#ifdef NOVACLR_BCL_AUDIT
        linked_event(caller_frame, call_ins, graph.image(), graph.target(), "enter");
        const auto* digest = graph.image().sha256.data();
        for (const auto& ev : audit_log) {
            priority_linked(digest, ev.caller->token, ev.il, ev.operand, digest,
                            ev.callee->token, ev.callee->type.c_str(), ev.callee->name.c_str(), ev.phase);
        }
        linked_event(caller_frame, call_ins, graph.image(), graph.target(), thrown ? "unwind" : "return");
        priority_trace(graph.target().type.c_str(), graph.target().name.c_str(),
                       caller_frame.function->method->token, call_ins.il,
                       thrown ? 0x20001u : 0x20000u, graph.target().token);
#else
        (void)caller_frame;
        (void)call_ins;
#endif

        if (thrown) {
            const auto id = exception_id(raised.type.c_str(), site);
            auto& record = exception_types_.at(id - 1);
            if (raised.hresult) record.hresult = raised.hresult;
            if (raised.message) {
                record.arity = 1;
                record.original = raised.message;
                record.message = raised.message;
            }
            throw Raised{{6, raised.method ? raised.method->token : graph.target().token,
                          raised.il_offset, raised.type.c_str(),
                          &graph.image(), plan_.image,
                          caller_frame.function->method->token, call_ins.il}, id};
        }

        if (graph.kind() == EntryKind::TryFormatChars || graph.kind() == EntryKind::TryFormatBytes) {
            return Value::number(result.a != 0);
        }
        return {materialize_string(result), Kind::String};
    }
