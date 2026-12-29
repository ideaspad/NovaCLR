// Included inside Machine in src/vm/typed/execute.cpp.
// Executes verified .NET 10.0.14 System.Private.CoreLib.dll IL for
// System.TimeSpan formatting and parsing (ToString, TryFormat<char/byte>,
// constrained Object.ToString, boxed interfaces, Parse, TryParse,
// ParseExact, TryParseExact).

    enum class TsSTag : uint8_t {
        Void, Int, Ptr, Span, Struct, String, Dtfi, Culture, Encoding,
        Tuple2, NullableChar, Type, Object, StringArray, ByteArray, CharArray, Exception, Rune
    };

    enum class TsRKind : uint8_t {
        Localloc,
        ScratchBytes,
        CallerCharSpan,
        CallerByteSpan,
        StringChars,
        WritableString,
        ReadOnlyBytes,
        LocalSlot,
        StructField,
        OutIntCell,
        OutTimeSpanCell,
    };

    Value run_timespan_text(const LinkedTimeSpanText& graph, Frame& caller_frame, const Instruction& call_ins,
                            bool has_receiver, uint64_t receiver_ticks, const std::vector<Value>& args,
                            Location site) {
#ifndef NOVACLR_BCL_AUDIT
        (void)caller_frame;
        (void)call_ins;
#endif
        using Body = LinkedTimeSpanText::Body;
        using Step = LinkedTimeSpanText::Step;
        using StructKind = LinkedTimeSpanText::StructKind;
        using FieldId = LinkedTimeSpanText::FieldId;
        using TypeKind = LinkedTimeSpanText::TypeKind;
        using ServiceOp = LinkedTimeSpanText::ServiceOp;
        using LocalKind = LinkedTimeSpanText::LocalKind;
        using EntryKind = LinkedTimeSpanText::EntryKind;
        using STag = TsSTag;
        using RKind = TsRKind;

        struct Slot {
            TsSTag tag = TsSTag::Int;
            uint64_t a = 0;      // int64/uint64/ticks, region id, struct id, string/array id, handle, Nullable.hasValue
            uint64_t b = 0;      // byte offset (Ptr/Span), Tuple2.Item2 (64-bit!), Nullable.char, Exception.msg
            uint32_t c = 0;      // element count (Span), Exception.hresult
            uint32_t e = 0;      // Exception.type_code (0=Format,1=Overflow,2=ArgNull,3=Arg)
            uint32_t f = 0;      // Exception.paramName string id
            uint8_t d = 0;       // elem byte size (Span: 1/2/4/8)
        };

        struct Region {
            TsRKind kind = TsRKind::Localloc;
            std::vector<uint8_t> buf;
            std::u16string u16;
            uint32_t handle = 0; // caller Chars/Bytes handle, StringPool id, frame_idx, or struct_idx
            uint32_t start = 0;  // caller span start index, slot_idx, or field_idx
            uint32_t count = 0;  // caller span element count, or 0=arg/1=local
            const std::vector<uint8_t>* ro = nullptr;
            bool read_only = false;
        };

        struct StructBox {
            LinkedTimeSpanText::StructKind kind = LinkedTimeSpanText::StructKind::None;
            std::vector<Slot> fields;
        };

        struct ExecFrame {
            uint32_t body_idx = 0;
            std::vector<Slot> args;
            std::vector<Slot> locals;
        };

        struct RaisedText {
            const char* type = "System.FormatException";
            uint32_t message = 0;
            uint32_t param = 0;
            int32_t hresult = static_cast<int32_t>(0x80131537u);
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
        std::vector<StructBox> structs(1); // index 0 = null
        std::vector<std::u16string> vsbs(1); // ValueStringBuilder backing strings
        std::vector<ExecFrame> call_frames;
        std::vector<std::vector<uint32_t>> string_arrays(1);
        std::vector<std::vector<uint8_t>> byte_arrays(1);
        std::vector<std::vector<uint16_t>> char_arrays(1);
        std::map<uint32_t, uint32_t> dtfi_dec_sep;
        std::map<uint32_t, uint32_t> dtfi_dec_utf8;
        std::map<uint32_t, uint32_t> dtfi_full_pos;
        std::map<uint32_t, uint32_t> dtfi_full_neg;

        uint32_t dtf_invariant = 0;
        uint32_t dtf_abbrev_months = 0;
        uint32_t dtf_abbrev_days = 0;
        uint32_t dtf_fixed_formats = 0;
        bool dtf_cctor_done = false;
        Slot tsf_pos_inv{};
        Slot tsf_neg_inv{};
        bool tsf_cctor_done = false;
        Slot out_int_cell{STag::Int, 0};
        Slot out_ts_cell{STag::Int, 0};
        std::vector<AuditEntry> audit_log;

        const auto add_region = [&](Region&& r) -> uint32_t {
            if (regions.size() >= 131072) site.error(7, "TimeSpan text region limit");
            const auto id = static_cast<uint32_t>(regions.size());
            regions.push_back(std::move(r));
            return id;
        };

        std::function<uint32_t(StructKind, uint8_t)> make_struct;
        make_struct = [&](StructKind kind, uint8_t char_size) -> uint32_t {
            if (structs.size() >= 131072) site.error(7, "TimeSpan text struct limit");
            const auto sid = static_cast<uint32_t>(structs.size());
            structs.emplace_back();
            structs[sid].kind = kind;
            auto& f = structs[sid].fields;
            switch (kind) {
            case StructKind::FormatLiterals:
                f.assign(7, {STag::Int, 0});
                f[0] = {STag::String, 0};
                f[6] = {STag::StringArray, 0};
                break;
            case StructKind::TimeSpanToken:
                f.assign(4, {STag::Int, 0});
                f[3] = {STag::Span, 0, 0, 0, 0, 0, 2u};
                break;
            case StructKind::TimeSpanTokenizer:
                f.assign(2, {STag::Int, 0});
                f[0] = {STag::Span, 0, 0, 0, 0, 0, 2u};
                break;
            case StructKind::TimeSpanRawInfo: {
                f.assign(21, {STag::Int, 0});
                const auto p_loc = make_struct(StructKind::FormatLiterals, 2);
                const auto n_loc = make_struct(StructKind::FormatLiterals, 2);
                uint32_t nums[5];
                for (int k = 0; k < 5; ++k) nums[k] = make_struct(StructKind::TimeSpanToken, 2);
                // Re-fetch reference after recursive make_struct calls may reallocate structs vector!
                auto& rf = structs[sid].fields;
                rf[4] = {STag::Struct, p_loc};
                rf[5] = {STag::Struct, n_loc};
                rf[8] = {STag::String, 0};
                rf[9] = {STag::String, 0};
                for (int k = 0; k < 5; ++k) rf[10 + k] = {STag::Struct, nums[k]};
                for (int k = 0; k < 6; ++k) rf[15 + k] = {STag::Span, 0, 0, 0, 0, 0, 2u};
                break;
            }
            case StructKind::TimeSpanResult:
                f.assign(3, {STag::Int, 0});
                f[2] = {STag::Span, 0, 0, 0, 0, 0, 2u};
                break;
            case StructKind::StringParser:
                f.assign(3, {STag::Int, 0});
                f[0] = {STag::Span, 0, 0, 0, 0, 0, 2u};
                break;
            case StructKind::ValueListBuilder:
                f.assign(3, {STag::Int, 0});
                f[0] = {STag::Span, 0, 0, 0, 0, 0, char_size ? char_size : uint8_t{2}};
                f[1] = {STag::Ptr, 0, 0};
                break;
            case StructKind::ValueStringBuilder: {
                const auto vid = static_cast<uint32_t>(vsbs.size());
                vsbs.emplace_back();
                f.assign(1, {STag::Int, vid});
                break;
            }
            default:
                break;
            }
            return sid;
        };

        std::function<uint32_t(uint32_t)> clone_struct;
        clone_struct = [&](uint32_t src_sid) -> uint32_t {
            if (!src_sid) return 0u;
            if (structs.size() >= 131072) site.error(7, "TimeSpan text struct limit");
            const auto dst_sid = static_cast<uint32_t>(structs.size());
            const StructBox copy = structs.at(src_sid);
            structs.push_back(copy);
            for (size_t i = 0; i < copy.fields.size(); ++i) {
                if (copy.fields[i].tag == STag::Struct && copy.fields[i].a) {
                    const auto child = clone_struct(static_cast<uint32_t>(copy.fields[i].a));
                    structs[dst_sid].fields[i].a = child;
                }
            }
            return dst_sid;
        };

        const auto clone_if_struct = [&](const Slot& s) -> Slot {
            if (s.tag == STag::Struct && s.a) return {STag::Struct, clone_struct(static_cast<uint32_t>(s.a))};
            return s;
        };

        const auto field_index = [&](FieldId fid) -> std::pair<StructKind, uint32_t> {
            switch (fid) {
            case FieldId::Vlb_Span: return {StructKind::ValueListBuilder, 0};
            case FieldId::Vlb_Array: return {StructKind::ValueListBuilder, 1};
            case FieldId::Vlb_Pos: return {StructKind::ValueListBuilder, 2};
            case FieldId::Fl_AppCompat: return {StructKind::FormatLiterals, 0};
            case FieldId::Fl_dd: return {StructKind::FormatLiterals, 1};
            case FieldId::Fl_hh: return {StructKind::FormatLiterals, 2};
            case FieldId::Fl_mm: return {StructKind::FormatLiterals, 3};
            case FieldId::Fl_ss: return {StructKind::FormatLiterals, 4};
            case FieldId::Fl_ff: return {StructKind::FormatLiterals, 5};
            case FieldId::Fl_Literals: return {StructKind::FormatLiterals, 6};
            case FieldId::Tok_ttt: return {StructKind::TimeSpanToken, 0};
            case FieldId::Tok_num: return {StructKind::TimeSpanToken, 1};
            case FieldId::Tok_zeroes: return {StructKind::TimeSpanToken, 2};
            case FieldId::Tok_sep: return {StructKind::TimeSpanToken, 3};
            case FieldId::Tz_value: return {StructKind::TimeSpanTokenizer, 0};
            case FieldId::Tz_pos: return {StructKind::TimeSpanTokenizer, 1};
            case FieldId::Raw_lastSeenTTT: return {StructKind::TimeSpanRawInfo, 0};
            case FieldId::Raw_tokenCount: return {StructKind::TimeSpanRawInfo, 1};
            case FieldId::Raw_sepCount: return {StructKind::TimeSpanRawInfo, 2};
            case FieldId::Raw_numCount: return {StructKind::TimeSpanRawInfo, 3};
            case FieldId::Raw_posLoc: return {StructKind::TimeSpanRawInfo, 4};
            case FieldId::Raw_negLoc: return {StructKind::TimeSpanRawInfo, 5};
            case FieldId::Raw_posLocInit: return {StructKind::TimeSpanRawInfo, 6};
            case FieldId::Raw_negLocInit: return {StructKind::TimeSpanRawInfo, 7};
            case FieldId::Raw_fullPosPattern: return {StructKind::TimeSpanRawInfo, 8};
            case FieldId::Raw_fullNegPattern: return {StructKind::TimeSpanRawInfo, 9};
            case FieldId::Raw_numbers0: return {StructKind::TimeSpanRawInfo, 10};
            case FieldId::Raw_numbers1: return {StructKind::TimeSpanRawInfo, 11};
            case FieldId::Raw_numbers2: return {StructKind::TimeSpanRawInfo, 12};
            case FieldId::Raw_numbers3: return {StructKind::TimeSpanRawInfo, 13};
            case FieldId::Raw_numbers4: return {StructKind::TimeSpanRawInfo, 14};
            case FieldId::Raw_literals0: return {StructKind::TimeSpanRawInfo, 15};
            case FieldId::Raw_literals1: return {StructKind::TimeSpanRawInfo, 16};
            case FieldId::Raw_literals2: return {StructKind::TimeSpanRawInfo, 17};
            case FieldId::Raw_literals3: return {StructKind::TimeSpanRawInfo, 18};
            case FieldId::Raw_literals4: return {StructKind::TimeSpanRawInfo, 19};
            case FieldId::Raw_literals5: return {StructKind::TimeSpanRawInfo, 20};
            case FieldId::Res_parsedTimeSpan: return {StructKind::TimeSpanResult, 0};
            case FieldId::Res_throwOnFailure: return {StructKind::TimeSpanResult, 1};
            case FieldId::Res_originalString: return {StructKind::TimeSpanResult, 2};
            case FieldId::Sp_str: return {StructKind::StringParser, 0};
            case FieldId::Sp_ch: return {StructKind::StringParser, 1};
            case FieldId::Sp_pos: return {StructKind::StringParser, 2};
            default: return {StructKind::None, 0};
            }
        };

        const auto slot_ref = [&](const Slot& ptr) -> Slot& {
            if (ptr.tag != STag::Ptr || !ptr.a || ptr.a >= regions.size())
                site.error(3, "invalid managed reference in TimeSpan text");
            const auto& r = regions[static_cast<size_t>(ptr.a)];
            if (r.kind == RKind::LocalSlot) {
                auto& f = call_frames.at(r.handle);
                return r.count ? f.locals.at(r.start) : f.args.at(r.start);
            }
            if (r.kind == RKind::StructField) {
                return structs.at(r.handle).fields.at(r.start);
            }
            if (r.kind == RKind::OutIntCell) return out_int_cell;
            if (r.kind == RKind::OutTimeSpanCell) return out_ts_cell;
            site.error(3, "reference does not point to a slot in TimeSpan text");
            return out_int_cell;
        };

        const auto read_slot_or_val = [&](const Slot& v) -> Slot {
            if (v.tag == STag::Ptr && v.a && v.a < regions.size()) {
                const auto k = regions[static_cast<size_t>(v.a)].kind;
                if (k == RKind::LocalSlot || k == RKind::StructField ||
                    k == RKind::OutIntCell || k == RKind::OutTimeSpanCell) {
                    return slot_ref(v);
                }
            }
            return v;
        };

        const auto reg_byte_len = [&](uint32_t rid) -> uint32_t {
            if (!rid || rid >= regions.size()) return 0;
            const auto& r = regions[rid];
            switch (r.kind) {
            case RKind::Localloc:
            case RKind::ScratchBytes:
                return static_cast<uint32_t>(r.buf.size());
            case RKind::CallerCharSpan:
                return r.count * 2u;
            case RKind::CallerByteSpan:
                return r.count;
            case RKind::StringChars:
                return static_cast<uint32_t>(strings_.text(r.handle).size()) * 2u;
            case RKind::WritableString:
                return static_cast<uint32_t>(r.u16.size()) * 2u;
            case RKind::ReadOnlyBytes:
                return r.ro ? static_cast<uint32_t>(r.ro->size()) : static_cast<uint32_t>(r.buf.size());
            default:
                return 0;
            }
        };

        const auto read_byte = [&](uint32_t rid, uint32_t off) -> uint8_t {
            if (!rid || rid >= regions.size()) site.error(3, "null pointer read in TimeSpan text");
            const auto& r = regions[rid];
            switch (r.kind) {
            case RKind::Localloc:
            case RKind::ScratchBytes:
                if (off >= r.buf.size()) site.error(3, "buffer read out of bounds");
                return r.buf[off];
            case RKind::ReadOnlyBytes: {
                const auto& v = r.ro ? *r.ro : r.buf;
                if (off >= v.size()) site.error(3, "readonly buffer read out of bounds");
                return v[off];
            }
            case RKind::CallerByteSpan:
                if (off >= r.count) site.error(3, "caller byte span read out of bounds");
                return bytes_.read(r.handle, r.start + off);
            case RKind::CallerCharSpan: {
                if (off >= r.count * 2u) site.error(3, "caller char span read out of bounds");
                const auto view = chars_.view(r.handle, r.start, r.count, strings_);
                const uint16_t ch = static_cast<uint16_t>(view[off / 2u]);
                return static_cast<uint8_t>((off & 1u) ? (ch >> 8) : (ch & 0xffu));
            }
            case RKind::StringChars: {
                const auto sv = strings_.text(r.handle);
                if (off >= sv.size() * 2u) site.error(3, "string read out of bounds");
                const uint16_t ch = static_cast<uint16_t>(sv[off / 2u]);
                return static_cast<uint8_t>((off & 1u) ? (ch >> 8) : (ch & 0xffu));
            }
            case RKind::WritableString: {
                if (off >= r.u16.size() * 2u) site.error(3, "writable string read out of bounds");
                const uint16_t ch = static_cast<uint16_t>(r.u16[off / 2u]);
                return static_cast<uint8_t>((off & 1u) ? (ch >> 8) : (ch & 0xffu));
            }
            default:
                site.error(3, "unsupported memory read region in TimeSpan text");
                return 0;
            }
        };

        const auto write_byte = [&](uint32_t rid, uint32_t off, uint8_t val) {
            if (!rid || rid >= regions.size()) site.error(3, "null pointer write in TimeSpan text");
            auto& r = regions[rid];
            if (r.read_only) site.error(3, "write to read-only memory in TimeSpan text");
            switch (r.kind) {
            case RKind::Localloc:
            case RKind::ScratchBytes:
                if (off >= r.buf.size()) site.error(3, "buffer write out of bounds");
                r.buf[off] = val;
                return;
            case RKind::CallerByteSpan:
                if (off >= r.count) site.error(3, "caller byte span write out of bounds");
                bytes_.write(r.handle, r.start + off, val);
                return;
            case RKind::CallerCharSpan: {
                if (off >= r.count * 2u) site.error(3, "caller char span write out of bounds");
                const auto view = chars_.view(r.handle, r.start, r.count, strings_);
                uint16_t ch = static_cast<uint16_t>(view[off / 2u]);
                if (off & 1u) ch = static_cast<uint16_t>((ch & 0x00ffu) | (uint16_t{val} << 8));
                else ch = static_cast<uint16_t>((ch & 0xff00u) | val);
                const char16_t c16 = static_cast<char16_t>(ch);
                chars_.copy(r.handle, r.start + off / 2u, std::u16string_view(&c16, 1));
                return;
            }
            case RKind::WritableString: {
                if (off >= r.u16.size() * 2u) site.error(3, "writable string write out of bounds");
                uint16_t ch = static_cast<uint16_t>(r.u16[off / 2u]);
                if (off & 1u) ch = static_cast<uint16_t>((ch & 0x00ffu) | (uint16_t{val} << 8));
                else ch = static_cast<uint16_t>((ch & 0xff00u) | val);
                r.u16[off / 2u] = static_cast<char16_t>(ch);
                return;
            }
            default:
                site.error(3, "unsupported memory write region in TimeSpan text");
            }
        };

        const auto read_u16 = [&](uint32_t rid, uint32_t off) -> uint16_t {
            return static_cast<uint16_t>(uint16_t{read_byte(rid, off)} | (uint16_t{read_byte(rid, off + 1u)} << 8));
        };
        const auto write_u16 = [&](uint32_t rid, uint32_t off, uint16_t val) {
            write_byte(rid, off, static_cast<uint8_t>(val & 0xffu));
            write_byte(rid, off + 1u, static_cast<uint8_t>(val >> 8));
        };
        const auto read_u32 = [&](uint32_t rid, uint32_t off) -> uint32_t {
            return uint32_t{read_u16(rid, off)} | (uint32_t{read_u16(rid, off + 2u)} << 16);
        };
        const auto read_u64 = [&](uint32_t rid, uint32_t off) -> uint64_t {
            return uint64_t{read_u32(rid, off)} | (uint64_t{read_u32(rid, off + 4u)} << 32);
        };
        const auto copy_bytes = [&](uint32_t dr, uint32_t doff, uint32_t sr, uint32_t soff, uint32_t len) {
            if (!len) return;
            std::vector<uint8_t> tmp(len);
            for (uint32_t i = 0; i < len; ++i) tmp[i] = read_byte(sr, soff + i);
            for (uint32_t i = 0; i < len; ++i) write_byte(dr, doff + i, tmp[i]);
        };

        const auto string_text = [&](const Slot& s) -> std::u16string_view {
            if (s.tag != STag::String || !s.a) site.error(6, "System.NullReferenceException");
            return strings_.text(static_cast<uint32_t>(s.a));
        };

        const auto read_u16_span = [&](const Slot& sp) -> std::u16string {
            std::u16string out;
            out.reserve(sp.c);
            const auto rid = static_cast<uint32_t>(sp.a);
            const auto boff = static_cast<uint32_t>(sp.b);
            for (uint32_t i = 0; i < sp.c; ++i) out.push_back(static_cast<char16_t>(read_u16(rid, boff + i * 2u)));
            return out;
        };

        const auto utf8_encode = [&](std::u16string_view text) -> std::vector<uint8_t> {
            std::vector<uint8_t> out;
            out.reserve(text.size());
            for (size_t i = 0; i < text.size(); ++i) {
                uint32_t cp = static_cast<uint16_t>(text[i]);
                if (cp >= 0xd800u && cp <= 0xdbffu && i + 1 < text.size()) {
                    const uint32_t lo = static_cast<uint16_t>(text[i + 1]);
                    if (lo >= 0xdc00u && lo <= 0xdfffu) {
                        cp = 0x10000u + (((cp - 0xd800u) << 10) | (lo - 0xdc00u));
                        ++i;
                    } else cp = 0xfffdu;
                } else if (cp >= 0xd800u && cp <= 0xdfffu) {
                    cp = 0xfffdu;
                }
                if (cp < 0x80u) out.push_back(static_cast<uint8_t>(cp));
                else if (cp < 0x800u) {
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

        const auto dtfi_invariant_handle = [&]() -> uint32_t {
            return static_cast<uint32_t>(date_formats_.culture_format(1u, strings_, calendars_).bits);
        };
        const auto dtfi_get_instance = [&](const Slot& prov) -> uint32_t {
            if (prov.tag == STag::Dtfi && prov.a) return static_cast<uint32_t>(prov.a);
            if (prov.tag == STag::Culture && prov.a) {
                return static_cast<uint32_t>(date_formats_.culture_format(prov.a, strings_, calendars_).bits);
            }
            return dtfi_invariant_handle();
        };
        const auto dtfi_decimal_sep = [&](uint32_t dh) -> uint32_t {
            if (const auto it = dtfi_dec_sep.find(dh); it != dtfi_dec_sep.end() && it->second) return it->second;
            const auto sid = strings_.create(u".");
            dtfi_dec_sep[dh] = sid;
            return sid;
        };

        std::function<Slot(uint32_t, std::vector<Slot>, const Method*, const Instruction*)> exec_body;
        const auto ensure_dtf_cctor = [&](const Method* caller_m, const Instruction* ins) {
            if (dtf_cctor_done || graph.dtf_cctor_index() == UINT32_MAX) return;
            dtf_cctor_done = true;
            (void)exec_body(graph.dtf_cctor_index(), {}, caller_m, ins);
        };
        const auto ensure_tsf_cctor = [&](const Method* caller_m, const Instruction* ins) {
            if (tsf_cctor_done || graph.tsf_cctor_index() == UINT32_MAX) return;
            tsf_cctor_done = true;
            (void)exec_body(graph.tsf_cctor_index(), {}, caller_m, ins);
        };

        exec_body = [&](uint32_t body_idx, std::vector<Slot> in_args,
                        const Method* audit_caller, const Instruction* audit_ins) -> Slot {
            if (call_frames.size() >= 64) site.error(7, "TimeSpan text recursion limit");
            const auto& body = graph.bodies().at(body_idx);
            if (in_args.size() != body.arg_count) site.error(3, "TimeSpan text argument count mismatch");
            // Value-type struct parameters passed by value must be copied on entry.
            for (auto& a : in_args) a = clone_if_struct(a);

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
                case LocalKind::FormatLiterals:
                    locals[i] = {STag::Struct, make_struct(StructKind::FormatLiterals, 2)}; break;
                case LocalKind::TimeSpanToken:
                    locals[i] = {STag::Struct, make_struct(StructKind::TimeSpanToken, 2)}; break;
                case LocalKind::TimeSpanTokenizer:
                    locals[i] = {STag::Struct, make_struct(StructKind::TimeSpanTokenizer, 2)}; break;
                case LocalKind::TimeSpanRawInfo:
                    locals[i] = {STag::Struct, make_struct(StructKind::TimeSpanRawInfo, 2)}; break;
                case LocalKind::TimeSpanResult:
                    locals[i] = {STag::Struct, make_struct(StructKind::TimeSpanResult, 2)}; break;
                case LocalKind::StringParser:
                    locals[i] = {STag::Struct, make_struct(StructKind::StringParser, 2)}; break;
                case LocalKind::ValueListBuilder:
                    locals[i] = {STag::Struct, make_struct(StructKind::ValueListBuilder, body.char_size ? body.char_size : uint8_t{2})}; break;
                case LocalKind::ValueStringBuilder:
                    locals[i] = {STag::Struct, make_struct(StructKind::ValueStringBuilder, 2)}; break;
                case LocalKind::Span:
                case LocalKind::ReadOnlySpan:
                    locals[i] = {STag::Span, 0, 0, 0, 0, 0, body.char_size ? body.char_size : uint8_t{2}}; break;
                case LocalKind::Tuple2:
                    locals[i] = {STag::Tuple2, 0, 0}; break;
                case LocalKind::NullableChar:
                    locals[i] = {STag::NullableChar, 0, 0}; break;
                default:
                    locals[i] = {STag::Int, 0}; break;
                }
            }

            const auto& code = body.fn.code;
            const auto& steps = body.steps;
            std::vector<Slot> stk;
            stk.reserve(body.method->max_stack + 4u);
            const auto pop = [&]() -> Slot {
                if (stk.empty()) site.error(3, "TimeSpan text stack underflow");
                auto v = stk.back();
                stk.pop_back();
                return v;
            };
            const auto branch_to = [&](size_t& pc, uint32_t target_idx) {
                if (target_idx >= code.size()) site.error(3, "invalid TimeSpan text branch target");
                pc = target_idx;
            };

            size_t pc = 0;
            try {
                while (pc < code.size()) {
                    if (!remaining_) site.error(7, "TimeSpan text instruction budget");
                    --remaining_;
                    const auto& ins = code[pc];
                    const auto& step = steps[pc];
                    ++pc;

                    switch (ins.op) {
                    case 0x00: break;
                    case 0x02: case 0x03: case 0x04: case 0x05:
                        stk.push_back(clone_if_struct(call_frames[frame_idx].args.at(ins.op - 2u)));
                        break;
                    case 0x0e:
                        stk.push_back(clone_if_struct(call_frames[frame_idx].args.at(ins.operand)));
                        break;
                    case 0x0f: {
                        Region r;
                        r.kind = RKind::LocalSlot;
                        r.handle = frame_idx;
                        r.start = ins.operand;
                        r.count = 0;
                        stk.push_back({STag::Ptr, add_region(std::move(r)), 0});
                        break;
                    }
                    case 0x10:
                        call_frames[frame_idx].args.at(ins.operand) = clone_if_struct(pop());
                        break;
                    case 0x06: case 0x07: case 0x08: case 0x09:
                        stk.push_back(clone_if_struct(call_frames[frame_idx].locals.at(ins.op - 6u)));
                        break;
                    case 0x11:
                        stk.push_back(clone_if_struct(call_frames[frame_idx].locals.at(ins.operand)));
                        break;
                    case 0x12: {
                        Region r;
                        r.kind = RKind::LocalSlot;
                        r.handle = frame_idx;
                        r.start = ins.operand;
                        r.count = 1;
                        stk.push_back({STag::Ptr, add_region(std::move(r)), 0});
                        break;
                    }
                    case 0x0a: case 0x0b: case 0x0c: case 0x0d:
                        call_frames[frame_idx].locals.at(ins.op - 0x0au) = clone_if_struct(pop());
                        break;
                    case 0x13:
                        call_frames[frame_idx].locals.at(ins.operand) = clone_if_struct(pop());
                        break;
                    case 0x14: stk.push_back({STag::String, 0}); break;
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
                        stk.push_back(clone_if_struct(stk.back()));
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
                    case 0x45: {
                        const uint32_t idx = static_cast<uint32_t>(pop().a);
                        if (idx < ins.targets.size()) branch_to(pc, ins.targets[idx]);
                        break;
                    }

                    // Indirect loads / stores
                    case 0x47: {
                        const auto p = pop();
                        stk.push_back({STag::Int, read_byte(static_cast<uint32_t>(p.a), static_cast<uint32_t>(p.b))});
                        break;
                    }
                    case 0x49: {
                        const auto p = pop();
                        stk.push_back({STag::Int, read_u16(static_cast<uint32_t>(p.a), static_cast<uint32_t>(p.b))});
                        break;
                    }
                    case 0x4a: {
                        const auto p = pop();
                        const auto rid = static_cast<uint32_t>(p.a);
                        const auto rk = regions.at(rid).kind;
                        if (rk == RKind::LocalSlot || rk == RKind::StructField || rk == RKind::OutIntCell) {
                            stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(slot_ref(p).a)))});
                        } else {
                            stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(read_u32(rid, static_cast<uint32_t>(p.b)))))});
                        }
                        break;
                    }
                    case 0x4b: {
                        const auto p = pop();
                        const auto rid = static_cast<uint32_t>(p.a);
                        const auto rk = regions.at(rid).kind;
                        if (rk == RKind::LocalSlot || rk == RKind::StructField || rk == RKind::OutIntCell) {
                            stk.push_back({STag::Int, static_cast<uint32_t>(slot_ref(p).a)});
                        } else {
                            stk.push_back({STag::Int, read_u32(rid, static_cast<uint32_t>(p.b))});
                        }
                        break;
                    }
                    case 0x4c: {
                        const auto p = pop();
                        const auto rid = static_cast<uint32_t>(p.a);
                        const auto rk = regions.at(rid).kind;
                        if (rk == RKind::LocalSlot || rk == RKind::StructField || rk == RKind::OutTimeSpanCell) {
                            stk.push_back({STag::Int, slot_ref(p).a});
                        } else {
                            stk.push_back({STag::Int, read_u64(rid, static_cast<uint32_t>(p.b))});
                        }
                        break;
                    }
                    case 0x50: {
                        const auto p = pop();
                        stk.push_back(slot_ref(p));
                        break;
                    }
                    case 0x51: {
                        const auto v = pop(); const auto p = pop();
                        slot_ref(p) = v;
                        break;
                    }
                    case 0x52: {
                        const auto v = pop(); const auto p = pop();
                        write_byte(static_cast<uint32_t>(p.a), static_cast<uint32_t>(p.b), static_cast<uint8_t>(v.a));
                        break;
                    }
                    case 0x53: {
                        const auto v = pop(); const auto p = pop();
                        write_u16(static_cast<uint32_t>(p.a), static_cast<uint32_t>(p.b), static_cast<uint16_t>(v.a));
                        break;
                    }
                    case 0x54: {
                        const auto v = pop(); const auto p = pop();
                        slot_ref(p) = {STag::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.a)))};
                        break;
                    }
                    case 0x55: {
                        const auto v = pop(); const auto p = pop();
                        slot_ref(p) = {STag::Int, v.a};
                        break;
                    }

                    // Arithmetic & bitwise
                    case 0x58: {
                        const auto r = pop(); const auto l = pop();
                        if (l.tag == STag::Ptr) {
                            const int64_t next = static_cast<int64_t>(l.b) + static_cast<int64_t>(r.a);
                            if (next < 0 || static_cast<uint64_t>(next) > reg_byte_len(static_cast<uint32_t>(l.a)))
                                site.error(3, "pointer add out of bounds");
                            stk.push_back({STag::Ptr, l.a, static_cast<uint64_t>(next)});
                        } else if (r.tag == STag::Ptr) {
                            const int64_t next = static_cast<int64_t>(r.b) + static_cast<int64_t>(l.a);
                            if (next < 0 || static_cast<uint64_t>(next) > reg_byte_len(static_cast<uint32_t>(r.a)))
                                site.error(3, "pointer add out of bounds");
                            stk.push_back({STag::Ptr, r.a, static_cast<uint64_t>(next)});
                        } else {
                            stk.push_back({STag::Int, l.a + r.a});
                        }
                        break;
                    }
                    case 0x59: {
                        const auto r = pop(); const auto l = pop();
                        if (l.tag == STag::Ptr && r.tag == STag::Ptr) {
                            if (l.a != r.a) site.error(3, "pointer difference across regions");
                            stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(l.b) - static_cast<int64_t>(r.b))});
                        } else if (l.tag == STag::Ptr) {
                            const int64_t next = static_cast<int64_t>(l.b) - static_cast<int64_t>(r.a);
                            if (next < 0) site.error(3, "pointer sub underflow");
                            stk.push_back({STag::Ptr, l.a, static_cast<uint64_t>(next)});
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
                    case 0x65: { const auto v = pop(); stk.push_back({STag::Int, static_cast<uint64_t>(0u - v.a)}); break; }
                    case 0x66: { const auto v = pop(); stk.push_back({STag::Int, ~v.a}); break; }

                    // Conversions & overflow arithmetic
                    case 0x67: { const auto v = pop(); stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(v.a)))}); break; }
                    case 0x68: { const auto v = pop(); stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(v.a)))}); break; }
                    case 0x69: { const auto v = pop(); stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.a)))}); break; }
                    case 0x6a: { const auto v = pop(); stk.push_back({STag::Int, v.a}); break; }
                    case 0x6d: { const auto v = pop(); stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<uint32_t>(v.a))}); break; }
                    case 0x6e: { const auto v = pop(); stk.push_back({STag::Int, v.a}); break; }
                    case 0xd1: { const auto v = pop(); stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<uint16_t>(v.a))}); break; }
                    case 0xd2: { const auto v = pop(); stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<uint8_t>(v.a))}); break; }
                    case 0xd3: case 0xe0: { const auto v = pop(); stk.push_back(v); break; }
                    case 0xd6: { // add.ovf (signed 32-bit in FormatG)
                        const int64_t r = static_cast<int32_t>(pop().a);
                        const int64_t l = static_cast<int32_t>(pop().a);
                        const int64_t s = l + r;
                        if (s < INT32_MIN || s > INT32_MAX) site.error(6, "System.OverflowException");
                        stk.push_back({STag::Int, static_cast<uint64_t>(s)});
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

                    // Literals, tokens, sizeof, localloc, ldobj/stobj/initobj, box, arrays
                    case 0x72: {
                        const auto sid = strings_.create(graph.literals().at(step.index));
                        stk.push_back({STag::String, sid});
                        break;
                    }
                    case 0xd0:
                        stk.push_back({STag::Type, static_cast<uint64_t>(step.type)});
                        break;
                    case 0xfe1c: {
                        uint32_t sz = 0;
                        if (step.type == TypeKind::TChar) sz = body.char_size;
                        else if (step.type == TypeKind::Char) sz = 2;
                        else if (step.type == TypeKind::Byte) sz = 1;
                        else site.error(5, "unsupported sizeof in TimeSpan text");
                        stk.push_back({STag::Int, sz});
                        break;
                    }
                    case 0xfe0f: {
                        const uint64_t bytes_needed = pop().a;
                        if (bytes_needed > 4096) site.error(7, "TimeSpan text localloc limit");
                        Region r;
                        r.kind = RKind::Localloc;
                        r.buf.assign(static_cast<size_t>(bytes_needed), 0u);
                        stk.push_back({STag::Ptr, add_region(std::move(r)), 0});
                        break;
                    }
                    case 0x71: { // ldobj
                        const auto p = pop();
                        const auto rid = static_cast<uint32_t>(p.a);
                        const auto rk = regions.at(rid).kind;
                        if (rk == RKind::LocalSlot || rk == RKind::StructField ||
                            rk == RKind::OutIntCell || rk == RKind::OutTimeSpanCell) {
                            stk.push_back(clone_if_struct(slot_ref(p)));
                        } else if (step.type == TypeKind::TChar) {
                            const uint64_t v = body.char_size == 1
                                ? read_byte(rid, static_cast<uint32_t>(p.b))
                                : read_u16(rid, static_cast<uint32_t>(p.b));
                            stk.push_back({STag::Int, v});
                        } else {
                            site.error(5, "unsupported ldobj in TimeSpan text");
                        }
                        break;
                    }
                    case 0x81: { // stobj
                        const auto val = pop(); const auto p = pop();
                        const auto rid = static_cast<uint32_t>(p.a);
                        const auto rk = regions.at(rid).kind;
                        if (rk == RKind::LocalSlot || rk == RKind::StructField ||
                            rk == RKind::OutIntCell || rk == RKind::OutTimeSpanCell) {
                            slot_ref(p) = clone_if_struct(val);
                        } else if (step.type == TypeKind::TChar) {
                            if (body.char_size == 1) write_byte(rid, static_cast<uint32_t>(p.b), static_cast<uint8_t>(val.a));
                            else write_u16(rid, static_cast<uint32_t>(p.b), static_cast<uint16_t>(val.a));
                        } else {
                            site.error(5, "unsupported stobj in TimeSpan text");
                        }
                        break;
                    }
                    case 0xfe15: { // initobj
                        const auto p = pop();
                        switch (step.type) {
                        case TypeKind::FormatLiterals:
                            slot_ref(p) = {STag::Struct, make_struct(StructKind::FormatLiterals, 2)}; break;
                        case TypeKind::TimeSpanToken:
                            slot_ref(p) = {STag::Struct, make_struct(StructKind::TimeSpanToken, 2)}; break;
                        case TypeKind::TimeSpanTokenizer:
                            slot_ref(p) = {STag::Struct, make_struct(StructKind::TimeSpanTokenizer, 2)}; break;
                        case TypeKind::TimeSpanRawInfo:
                            slot_ref(p) = {STag::Struct, make_struct(StructKind::TimeSpanRawInfo, 2)}; break;
                        case TypeKind::TimeSpanResult:
                            slot_ref(p) = {STag::Struct, make_struct(StructKind::TimeSpanResult, 2)}; break;
                        case TypeKind::StringParser:
                            slot_ref(p) = {STag::Struct, make_struct(StructKind::StringParser, 2)}; break;
                        case TypeKind::SpanTChar:
                        case TypeKind::ReadOnlySpanChar:
                        case TypeKind::ReadOnlySpanTChar:
                            slot_ref(p) = {STag::Span, 0, 0, 0, 0, 0, body.char_size ? body.char_size : uint8_t{2}}; break;
                        case TypeKind::NullableChar:
                            slot_ref(p) = {STag::NullableChar, 0, 0}; break;
                        default:
                            slot_ref(p) = {STag::Int, 0}; break;
                        }
                        break;
                    }
                    case 0x8c: { // box (Char or Nullable<Char> for SR.Format)
                        const auto v = pop();
                        if (step.type == TypeKind::Char) {
                            const char16_t ch = static_cast<char16_t>(v.a);
                            stk.push_back({STag::String, strings_.create(std::u16string_view(&ch, 1))});
                        } else if (step.type == TypeKind::NullableChar) {
                            if (v.tag == STag::NullableChar && v.a) {
                                const char16_t ch = static_cast<char16_t>(v.b);
                                stk.push_back({STag::String, strings_.create(std::u16string_view(&ch, 1))});
                            } else {
                                stk.push_back({STag::String, 0u});
                            }
                        } else {
                            stk.push_back({STag::Object, v.a});
                        }
                        break;
                    }
                    case 0x8d: { // newarr (String[] or Char[])
                        const int32_t len = static_cast<int32_t>(pop().a);
                        if (len < 0 || len > 65536) site.error(7, "TimeSpan text array size limit");
                        if (step.type == TypeKind::String) {
                            const auto aid = static_cast<uint32_t>(string_arrays.size());
                            string_arrays.emplace_back(static_cast<size_t>(len), 0u);
                            stk.push_back({STag::StringArray, aid});
                        } else if (step.type == TypeKind::Char) {
                            const auto aid = static_cast<uint32_t>(char_arrays.size());
                            char_arrays.emplace_back(static_cast<size_t>(len), uint16_t{0});
                            stk.push_back({STag::CharArray, aid});
                        } else {
                            site.error(5, "unsupported newarr in TimeSpan text");
                        }
                        break;
                    }
                    case 0x8e: { // ldlen
                        const auto arr = pop();
                        if (arr.tag == STag::StringArray) {
                            if (!arr.a) site.error(6, "System.NullReferenceException");
                            stk.push_back({STag::Int, string_arrays.at(static_cast<size_t>(arr.a)).size()});
                        } else if (arr.tag == STag::ByteArray) {
                            if (!arr.a) site.error(6, "System.NullReferenceException");
                            stk.push_back({STag::Int, byte_arrays.at(static_cast<size_t>(arr.a)).size()});
                        } else if (arr.tag == STag::CharArray) {
                            if (!arr.a) site.error(6, "System.NullReferenceException");
                            stk.push_back({STag::Int, char_arrays.at(static_cast<size_t>(arr.a)).size()});
                        } else {
                            site.error(3, "invalid ldlen target in TimeSpan text");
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
                        vec[static_cast<size_t>(idx)] = static_cast<uint32_t>(val.a);
                        break;
                    }

                    // Fields
                    case 0x7b: { // ldfld
                        const auto obj = pop();
                        if (step.field == FieldId::TimeSpan_Ticks) {
                            stk.push_back({STag::Int, read_slot_or_val(obj).a});
                        } else if (step.field == FieldId::Tuple_Item1) {
                            stk.push_back({STag::Int, read_slot_or_val(obj).a});
                        } else if (step.field == FieldId::Tuple_Item2) {
                            stk.push_back({STag::Int, read_slot_or_val(obj).b});
                        } else if (step.field == FieldId::Dtfi_DecSep) {
                            const auto it = dtfi_dec_sep.find(static_cast<uint32_t>(obj.a));
                            stk.push_back({STag::String, it == dtfi_dec_sep.end() ? 0u : it->second});
                        } else if (step.field == FieldId::Dtfi_DecSepUtf8) {
                            const auto it = dtfi_dec_utf8.find(static_cast<uint32_t>(obj.a));
                            stk.push_back({STag::ByteArray, it == dtfi_dec_utf8.end() ? 0u : it->second});
                        } else if (step.field == FieldId::Dtfi_FullTsPos) {
                            const auto it = dtfi_full_pos.find(static_cast<uint32_t>(obj.a));
                            stk.push_back({STag::String, it == dtfi_full_pos.end() ? 0u : it->second});
                        } else if (step.field == FieldId::Dtfi_FullTsNeg) {
                            const auto it = dtfi_full_neg.find(static_cast<uint32_t>(obj.a));
                            stk.push_back({STag::String, it == dtfi_full_neg.end() ? 0u : it->second});
                        } else {
                            const auto [sk, fidx] = field_index(step.field);
                            if (sk == StructKind::None) site.error(5, "unsupported ldfld in TimeSpan text");
                            const auto box_slot = read_slot_or_val(obj);
                            if (box_slot.tag != STag::Struct || !box_slot.a) site.error(3, "invalid struct ldfld receiver");
                            stk.push_back(clone_if_struct(structs.at(static_cast<size_t>(box_slot.a)).fields.at(fidx)));
                        }
                        break;
                    }
                    case 0x7c: { // ldflda
                        const auto obj = pop();
                        const auto [sk, fidx] = field_index(step.field);
                        if (sk == StructKind::None) site.error(5, "unsupported ldflda in TimeSpan text");
                        const auto box_slot = read_slot_or_val(obj);
                        if (box_slot.tag != STag::Struct || !box_slot.a) site.error(3, "invalid struct ldflda receiver");
                        Region r;
                        r.kind = RKind::StructField;
                        r.handle = static_cast<uint32_t>(box_slot.a);
                        r.start = fidx;
                        stk.push_back({STag::Ptr, add_region(std::move(r)), 0});
                        break;
                    }
                    case 0x7d: { // stfld
                        const auto val = pop();
                        const auto obj = pop();
                        if (step.field == FieldId::TimeSpan_Ticks) {
                            slot_ref(obj) = {STag::Int, val.a};
                        } else if (step.field == FieldId::ArgEx_ParamName) {
                            slot_ref(obj).f = static_cast<uint32_t>(val.a);
                        } else if (step.field == FieldId::Dtfi_DecSep) {
                            dtfi_dec_sep[static_cast<uint32_t>(obj.a)] = static_cast<uint32_t>(val.a);
                        } else if (step.field == FieldId::Dtfi_DecSepUtf8) {
                            dtfi_dec_utf8[static_cast<uint32_t>(obj.a)] = static_cast<uint32_t>(val.a);
                        } else if (step.field == FieldId::Dtfi_FullTsPos) {
                            dtfi_full_pos[static_cast<uint32_t>(obj.a)] = static_cast<uint32_t>(val.a);
                        } else if (step.field == FieldId::Dtfi_FullTsNeg) {
                            dtfi_full_neg[static_cast<uint32_t>(obj.a)] = static_cast<uint32_t>(val.a);
                        } else {
                            const auto [sk, fidx] = field_index(step.field);
                            if (sk == StructKind::None) site.error(5, "unsupported stfld in TimeSpan text");
                            const auto box_slot = read_slot_or_val(obj);
                            if (box_slot.tag != STag::Struct || !box_slot.a) site.error(3, "invalid struct stfld receiver");
                            structs.at(static_cast<size_t>(box_slot.a)).fields.at(fidx) = clone_if_struct(val);
                        }
                        break;
                    }
                    case 0x7e: { // ldsfld
                        switch (step.field) {
                        case FieldId::String_Empty:
                            stk.push_back({STag::String, strings_.create(u"")});
                            break;
                        case FieldId::Dtf_InvariantInfo:
                            ensure_dtf_cctor(body.method, &ins);
                            stk.push_back({STag::Dtfi, dtf_invariant});
                            break;
                        case FieldId::Dtf_FixedNumberFormats:
                            ensure_dtf_cctor(body.method, &ins);
                            stk.push_back({STag::StringArray, dtf_fixed_formats});
                            break;
                        case FieldId::Tsf_PosInvariant:
                            ensure_tsf_cctor(body.method, &ins);
                            stk.push_back(clone_if_struct(tsf_pos_inv));
                            break;
                        case FieldId::Tsf_NegInvariant:
                            ensure_tsf_cctor(body.method, &ins);
                            stk.push_back(clone_if_struct(tsf_neg_inv));
                            break;
                        default:
                            site.error(5, "unsupported ldsfld in TimeSpan text");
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
                            site.error(5, "unsupported ldsflda in TimeSpan text");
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
                        case FieldId::Tsf_PosInvariant: tsf_pos_inv = clone_if_struct(val); break;
                        case FieldId::Tsf_NegInvariant: tsf_neg_inv = clone_if_struct(val); break;
                        default: site.error(5, "unsupported stsfld in TimeSpan text");
                        }
                        break;
                    }

                    // Throw
                    case 0x7a: {
                        const auto ex = pop();
                        if (ex.tag != STag::Exception) site.error(3, "invalid exception object in TimeSpan text");
#ifdef NOVACLR_BCL_AUDIT
                        audit_log.push_back({body.method, ins.il, 0u, body.method, "throw"});
#endif
                        const char* tname = ex.e == 1 ? "System.OverflowException" :
                                            ex.e == 2 ? "System.ArgumentNullException" :
                                            ex.e == 3 ? "System.ArgumentException" :
                                            "System.FormatException";
                        throw RaisedText{tname, static_cast<uint32_t>(ex.b), ex.f,
                                         static_cast<int32_t>(ex.c), body.method, ins.il};
                    }

                    // Calls & newobj
                    case 0x28: case 0x6f: case 0x73: {
                        if (step.kind == Step::Kind::CallBody) {
                            const auto& callee = graph.bodies().at(step.index);
                            if (ins.op == 0x73) {
                                const auto pcount = static_cast<size_t>(callee.arg_count - 1u);
                                std::vector<Slot> cargs(callee.arg_count);
                                for (size_t i = pcount; i > 0; --i) cargs[i] = pop();
                                Slot init_this{STag::Int, 0u};
                                const auto& ct = callee.method->type;
                                if (ct == "System.FormatException") init_this = {STag::Exception, 1u, 0u, 0x80131537u, 0u, 0u};
                                else if (ct == "System.OverflowException") init_this = {STag::Exception, 1u, 0u, 0x80131516u, 1u, 0u};
                                else if (ct == "System.ArgumentNullException") init_this = {STag::Exception, 1u, 0u, 0x80004003u, 2u, 0u};
                                else if (ct == "System.ArgumentException") init_this = {STag::Exception, 1u, 0u, 0x80070057u, 3u, 0u};
                                else if (ct == "System.Globalization.TimeSpanParse+TimeSpanToken")
                                    init_this = {STag::Struct, make_struct(StructKind::TimeSpanToken, 2)};
                                else if (ct == "System.Globalization.TimeSpanParse+TimeSpanTokenizer")
                                    init_this = {STag::Struct, make_struct(StructKind::TimeSpanTokenizer, 2)};
                                else if (ct == "System.Globalization.TimeSpanParse+TimeSpanResult")
                                    init_this = {STag::Struct, make_struct(StructKind::TimeSpanResult, 2)};
                                else if (ct == "System.Globalization.TimeSpanFormat+FormatLiterals")
                                    init_this = {STag::Struct, make_struct(StructKind::FormatLiterals, 2)};
                                const auto tmp_idx = static_cast<uint32_t>(call_frames[frame_idx].locals.size());
                                call_frames[frame_idx].locals.push_back(init_this);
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
                        if (step.kind != Step::Kind::Service)
                            site.error(3, "unbound call step in TimeSpan text");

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
                        case ServiceOp::String_CtorRoCharSpan: {
                            const auto sp = pop();
                            stk.push_back({STag::String, strings_.create(read_u16_span(sp))});
                            break;
                        }
                        case ServiceOp::Span_CtorPtr:
                        case ServiceOp::Span_CtorRef:
                        case ServiceOp::RoSpan_CtorPtr:
                        case ServiceOp::RoSpan_CtorRef: {
                            const uint8_t esz = step.arg_size ? step.arg_size : (body.char_size ? body.char_size : uint8_t{2});
                            const auto make_single_ref_span = [&](const Slot& ptr) -> Slot {
                                if (ptr.tag == STag::Ptr && ptr.a &&
                                    (regions.at(static_cast<uint32_t>(ptr.a)).kind == RKind::LocalSlot ||
                                     regions.at(static_cast<uint32_t>(ptr.a)).kind == RKind::StructField)) {
                                    Region r;
                                    r.kind = RKind::WritableString;
                                    r.u16.assign(1u, static_cast<char16_t>(slot_ref(ptr).a));
                                    r.read_only = true;
                                    return {STag::Span, add_region(std::move(r)), 0, 1u, 0, 0, 2u};
                                }
                                return {STag::Span, ptr.a, ptr.b, 1u, 0, 0, esz};
                            };
                            if (ins.op == 0x73) {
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
                                    stk.push_back({STag::Span, ptr.a, ptr.b, static_cast<uint32_t>(len), 0, 0, esz});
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
                            stk.push_back({STag::Ptr, sp.a, sp.b + static_cast<uint64_t>(idx) * sp.d});
                            break;
                        }
                        case ServiceOp::Span_Slice1:
                        case ServiceOp::RoSpan_Slice1: {
                            const int32_t start = static_cast<int32_t>(pop().a);
                            const auto sp = read_slot_or_val(pop());
                            if (start < 0 || static_cast<uint32_t>(start) > sp.c)
                                site.error(6, "System.ArgumentOutOfRangeException");
                            stk.push_back({STag::Span, sp.a, sp.b + static_cast<uint64_t>(start) * sp.d,
                                           sp.c - static_cast<uint32_t>(start), 0, 0, sp.d});
                            break;
                        }
                        case ServiceOp::Span_Slice2:
                        case ServiceOp::RoSpan_Slice2: {
                            const int32_t len = static_cast<int32_t>(pop().a);
                            const int32_t start = static_cast<int32_t>(pop().a);
                            const auto sp = read_slot_or_val(pop());
                            if (start < 0 || len < 0 || static_cast<uint32_t>(start) > sp.c ||
                                static_cast<uint32_t>(len) > sp.c - static_cast<uint32_t>(start))
                                site.error(6, "System.ArgumentOutOfRangeException");
                            stk.push_back({STag::Span, sp.a, sp.b + static_cast<uint64_t>(start) * sp.d,
                                           static_cast<uint32_t>(len), 0, 0, sp.d});
                            break;
                        }
                        case ServiceOp::Span_CopyTo:
                        case ServiceOp::RoSpan_CopyTo: {
                            const auto dst = pop();
                            const auto src = read_slot_or_val(pop());
                            if (src.c > dst.c) site.error(6, "System.ArgumentException");
                            copy_bytes(static_cast<uint32_t>(dst.a), static_cast<uint32_t>(dst.b),
                                       static_cast<uint32_t>(src.a), static_cast<uint32_t>(src.b), src.c * src.d);
                            break;
                        }
                        case ServiceOp::Span_TryCopyTo: {
                            const auto dst = pop();
                            const auto src = read_slot_or_val(pop());
                            if (src.c > dst.c) {
                                stk.push_back({STag::Int, 0u});
                            } else {
                                copy_bytes(static_cast<uint32_t>(dst.a), static_cast<uint32_t>(dst.b),
                                           static_cast<uint32_t>(src.a), static_cast<uint32_t>(src.b), src.c * src.d);
                                stk.push_back({STag::Int, 1u});
                            }
                            break;
                        }
                        case ServiceOp::Span_OpImplicitArray: {
                            const auto arr = pop();
                            const uint8_t esz = step.arg_size ? step.arg_size : (body.char_size ? body.char_size : uint8_t{2});
                            if (!arr.a) {
                                stk.push_back({STag::Span, 0, 0, 0, 0, 0, esz});
                            } else if (arr.tag == STag::CharArray) {
                                const auto& vec = char_arrays.at(static_cast<size_t>(arr.a));
                                Region r;
                                r.kind = RKind::ScratchBytes;
                                r.buf.resize(vec.size() * 2u);
                                for (size_t i = 0; i < vec.size(); ++i) {
                                    r.buf[i * 2u] = static_cast<uint8_t>(vec[i] & 0xffu);
                                    r.buf[i * 2u + 1u] = static_cast<uint8_t>(vec[i] >> 8);
                                }
                                stk.push_back({STag::Span, add_region(std::move(r)), 0, static_cast<uint32_t>(vec.size()), 0, 0, 2u});
                            } else {
                                const uint32_t rid = static_cast<uint32_t>(arr.a);
                                stk.push_back({STag::Span, rid, 0, reg_byte_len(rid) / esz, 0, 0, esz});
                            }
                            break;
                        }
                        case ServiceOp::RoSpan_OpImplicitArray: {
                            const auto arr = pop();
                            const uint8_t esz = step.arg_size ? step.arg_size : uint8_t{1};
                            if (!arr.a) {
                                stk.push_back({STag::Span, 0, 0, 0, 0, 0, esz});
                            } else if (arr.tag == STag::ByteArray) {
                                const auto& vec = byte_arrays.at(static_cast<size_t>(arr.a));
                                Region r;
                                r.kind = RKind::ReadOnlyBytes;
                                r.buf = vec;
                                r.read_only = true;
                                stk.push_back({STag::Span, add_region(std::move(r)), 0, static_cast<uint32_t>(vec.size()), 0, 0, 1u});
                            } else {
                                const uint32_t rid = static_cast<uint32_t>(arr.a);
                                stk.push_back({STag::Span, rid, 0, reg_byte_len(rid) / esz, 0, 0, esz});
                            }
                            break;
                        }
                        case ServiceOp::Span_OpImplicitReadOnly: {
                            stk.push_back(pop());
                            break;
                        }
                        case ServiceOp::RoSpan_ToString: {
                            const auto sp = read_slot_or_val(pop());
                            stk.push_back({STag::String, strings_.create(read_u16_span(sp))});
                            break;
                        }
                        case ServiceOp::MemoryExtensions_AsSpan: {
                            const auto s = pop();
                            if (!s.a) {
                                stk.push_back({STag::Span, 0, 0, 0, 0, 0, 2u});
                            } else {
                                Region r;
                                r.kind = RKind::StringChars;
                                r.handle = static_cast<uint32_t>(s.a);
                                r.read_only = true;
                                const auto len = static_cast<uint32_t>(strings_.text(r.handle).size());
                                stk.push_back({STag::Span, add_region(std::move(r)), 0, len, 0, 0, 2u});
                            }
                            break;
                        }
                        case ServiceOp::MemoryExtensions_EqualsOrdinal: {
                            const auto b = pop(); const auto a = pop();
                            bool eq = (a.c == b.c);
                            for (uint32_t i = 0; eq && i < a.c; ++i) {
                                if (read_u16(static_cast<uint32_t>(a.a), static_cast<uint32_t>(a.b) + i * 2u) !=
                                    read_u16(static_cast<uint32_t>(b.a), static_cast<uint32_t>(b.b) + i * 2u))
                                    eq = false;
                            }
                            stk.push_back({STag::Int, eq ? 1u : 0u});
                            break;
                        }
                        case ServiceOp::MemoryExtensions_Trim: {
                            const auto sp = pop();
                            uint32_t lo = 0, hi = sp.c;
                            const auto rid = static_cast<uint32_t>(sp.a);
                            const auto boff = static_cast<uint32_t>(sp.b);
                            while (lo < hi && char_value(CharOp::IsWhiteSpace, static_cast<char16_t>(read_u16(rid, boff + lo * 2u))))
                                ++lo;
                            while (hi > lo && char_value(CharOp::IsWhiteSpace, static_cast<char16_t>(read_u16(rid, boff + (hi - 1u) * 2u))))
                                --hi;
                            stk.push_back({STag::Span, sp.a, sp.b + uint64_t{lo} * 2u, hi - lo, 0, 0, 2u});
                            break;
                        }
                        case ServiceOp::MemoryExtensions_IndexOfAnyExceptInRange: {
                            const uint16_t high = static_cast<uint16_t>(pop().a);
                            const uint16_t low = static_cast<uint16_t>(pop().a);
                            const auto sp = pop();
                            const auto rid = static_cast<uint32_t>(sp.a);
                            const auto boff = static_cast<uint32_t>(sp.b);
                            int32_t found = -1;
                            for (uint32_t i = 0; i < sp.c; ++i) {
                                const uint16_t ch = read_u16(rid, boff + i * 2u);
                                if (ch < low || ch > high) { found = static_cast<int32_t>(i); break; }
                            }
                            stk.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(found))});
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
                            stk.push_back({STag::Span, sp.a, sp.b, sp.c * sp.d, 0, 0, 1u});
                            break;
                        }
                        case ServiceOp::RuntimeHelpers_CreateSpan: {
                            const auto tok = pop();
                            const auto tk = static_cast<TypeKind>(tok.a);
                            Region r;
                            r.kind = RKind::ReadOnlyBytes;
                            r.read_only = true;
                            if (tk == TypeKind::RvaPow10) {
                                r.ro = &graph.pow10_table();
                                const uint32_t cnt = static_cast<uint32_t>(graph.pow10_table().size()) / 4u;
                                stk.push_back({STag::Span, add_region(std::move(r)), 0, cnt, 0, 0, 4u});
                            } else if (tk == TypeKind::RvaCountDigits) {
                                r.ro = &graph.count_digits_table();
                                const uint32_t cnt = static_cast<uint32_t>(graph.count_digits_table().size()) / 8u;
                                stk.push_back({STag::Span, add_region(std::move(r)), 0, cnt, 0, 0, 8u});
                            } else {
                                site.error(5, "unsupported RuntimeHelpers.CreateSpan handle in TimeSpan text");
                            }
                            break;
                        }
                        case ServiceOp::RuntimeHelpers_IsRefOrContainsRef:
                            stk.push_back({STag::Int, 0u});
                            break;
                        case ServiceOp::Unsafe_Add: {
                            const uint64_t delta = pop().a;
                            const auto p = pop();
                            const uint8_t esz = step.arg_size ? step.arg_size : uint8_t{1};
                            const uint64_t next = p.b + delta * esz;
                            if (next > reg_byte_len(static_cast<uint32_t>(p.a)))
                                site.error(3, "Unsafe.Add out of bounds");
                            stk.push_back({STag::Ptr, p.a, next});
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
                            copy_bytes(static_cast<uint32_t>(dst.a), static_cast<uint32_t>(dst.b),
                                       static_cast<uint32_t>(src.a), static_cast<uint32_t>(src.b), count);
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
                        case ServiceOp::UtfChar_CastFrom: {
                            const auto v = pop();
                            const uint64_t mask_v = step.arg_size == 1 ? 0xffu : 0xffffu;
                            stk.push_back({STag::Int, v.a & mask_v});
                            break;
                        }
                        case ServiceOp::ArrayPool_GetShared:
                            stk.push_back({STag::Object, 2u});
                            break;
                        case ServiceOp::ArrayPool_Rent: {
                            const int32_t min_len = static_cast<int32_t>(pop().a);
                            (void)pop();
                            if (min_len < 0 || min_len > 65536) site.error(7, "TimeSpan ArrayPool rent limit");
                            const uint8_t esz = step.arg_size ? step.arg_size : body.char_size;
                            Region r;
                            r.kind = RKind::ScratchBytes;
                            r.buf.assign(static_cast<size_t>(min_len) * esz, 0u);
                            stk.push_back({STag::Ptr, add_region(std::move(r)), 0});
                            break;
                        }
                        case ServiceOp::ArrayPool_Return:
                            (void)pop(); (void)pop(); (void)pop();
                            break;
                        case ServiceOp::Dtfi_GetInstance:
                            stk.push_back({STag::Dtfi, dtfi_get_instance(pop())});
                            break;
                        case ServiceOp::Dtfi_GetInvariantInfo:
                            stk.push_back({STag::Dtfi, dtfi_invariant_handle()});
                            break;
                        case ServiceOp::Dtfi_GetDecimalSeparator:
                            stk.push_back({STag::String, dtfi_decimal_sep(static_cast<uint32_t>(pop().a))});
                            break;
                        case ServiceOp::Dtfi_GetAbbrevMonths:
                        case ServiceOp::Dtfi_GetAbbrevDays:
                            (void)pop();
                            stk.push_back({STag::StringArray, 0});
                            break;
                        case ServiceOp::CultureInfo_GetInvariant:
                            stk.push_back({STag::Culture, 1u});
                            break;
                        case ServiceOp::CultureInfo_GetDateTimeFormat:
                            stk.push_back({STag::Dtfi, dtfi_get_instance(pop())});
                            break;
                        case ServiceOp::Encoding_GetUtf8:
                            stk.push_back({STag::Encoding, 1u});
                            break;
                        case ServiceOp::Encoding_GetByteCount: {
                            const auto sp = pop(); (void)pop();
                            stk.push_back({STag::Int, utf8_encode(read_u16_span(sp)).size()});
                            break;
                        }
                        case ServiceOp::Encoding_GetBytesSpan: {
                            const auto dst = pop(); const auto src = pop(); (void)pop();
                            const auto bytes_out = utf8_encode(read_u16_span(src));
                            if (bytes_out.size() > dst.c) site.error(6, "System.ArgumentException");
                            for (size_t i = 0; i < bytes_out.size(); ++i)
                                write_byte(static_cast<uint32_t>(dst.a), static_cast<uint32_t>(dst.b) + static_cast<uint32_t>(i), bytes_out[i]);
                            stk.push_back({STag::Int, bytes_out.size()});
                            break;
                        }
                        case ServiceOp::Encoding_GetBytesString: {
                            const auto s = pop(); (void)pop();
                            const auto aid = static_cast<uint32_t>(byte_arrays.size());
                            byte_arrays.push_back(utf8_encode(string_text(s)));
                            stk.push_back({STag::ByteArray, aid});
                            break;
                        }
                        case ServiceOp::Rune_CtorChar: {
                            const uint32_t ch = static_cast<uint16_t>(pop().a);
                            const auto p = pop();
                            if (ch >= 0xd800u && ch <= 0xdfffu) {
                                // A single UTF-16 surrogate is not a Rune. Unwind through
                                // the linked formatter before publishing the out count.
                                throw RaisedText{"System.ArgumentOutOfRangeException", 0u, strings_.create(u"ch"),
                                                 static_cast<int32_t>(0x80131502u), body.method, ins.il};
                            }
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
                            const char16_t ch = static_cast<char16_t>(read_slot_or_val(pop()).a);
                            const auto enc = utf8_encode(std::u16string_view(&ch, 1));
                            if (enc.size() > dst.c) site.error(6, "System.ArgumentException");
                            for (size_t i = 0; i < enc.size(); ++i)
                                write_byte(static_cast<uint32_t>(dst.a), static_cast<uint32_t>(dst.b) + static_cast<uint32_t>(i), enc[i]);
                            stk.push_back({STag::Int, enc.size()});
                            break;
                        }
                        case ServiceOp::Int32_TryFormatChars:
                        case ServiceOp::Int32_TryFormatBytes: {
                            (void)pop(); // provider
                            const auto fmt = read_u16_span(pop());
                            const auto out_p = pop();
                            const auto dst = pop();
                            const int32_t val = static_cast<int32_t>(read_slot_or_val(pop()).a);
                            if (val < 0 || fmt.empty() || fmt.size() > 8u ||
                                std::any_of(fmt.begin(), fmt.end(), [](char16_t c) { return c != u'0'; }))
                                site.error(5, "unexpected Int32.TryFormat pattern in TimeSpan formatting");
                            std::string digits = std::to_string(val);
                            if (digits.size() < fmt.size()) digits.insert(0, fmt.size() - digits.size(), '0');
                            const bool ok = digits.size() <= dst.c;
                            if (ok) {
                                const auto rid = static_cast<uint32_t>(dst.a);
                                const auto boff = static_cast<uint32_t>(dst.b);
                                for (size_t i = 0; i < digits.size(); ++i) {
                                    if (step.service == ServiceOp::Int32_TryFormatChars)
                                        write_u16(rid, boff + static_cast<uint32_t>(i) * 2u, static_cast<uint8_t>(digits[i]));
                                    else
                                        write_byte(rid, boff + static_cast<uint32_t>(i), static_cast<uint8_t>(digits[i]));
                                }
                                slot_ref(out_p) = {STag::Int, static_cast<uint64_t>(digits.size())};
                            } else {
                                slot_ref(out_p) = {STag::Int, 0u};
                            }
                            stk.push_back({STag::Int, ok ? 1u : 0u});
                            break;
                        }
                        case ServiceOp::UInt32_Log2: {
                            uint32_t v = static_cast<uint32_t>(pop().a);
                            uint32_t r = 0;
                            while (v >>= 1u) ++r;
                            stk.push_back({STag::Int, r});
                            break;
                        }
                        case ServiceOp::Tuple2_Ctor: {
                            const auto item2 = pop();
                            const auto item1 = pop();
                            stk.push_back({STag::Tuple2, item1.a, item2.a});
                            break;
                        }
                        case ServiceOp::NullableChar_Ctor: {
                            const uint16_t ch = static_cast<uint16_t>(pop().a);
                            stk.push_back({STag::NullableChar, 1u, ch});
                            break;
                        }
                        case ServiceOp::Vsb_CtorCapacity: {
                            const int32_t cap = static_cast<int32_t>(pop().a);
                            const auto p = pop();
                            const auto sid = static_cast<uint32_t>(read_slot_or_val(p).a);
                            const auto vid = static_cast<size_t>(structs.at(sid).fields.at(0).a);
                            vsbs.at(vid).clear();
                            if (cap > 0 && cap <= 4096) vsbs[vid].reserve(static_cast<size_t>(cap));
                            break;
                        }
                        case ServiceOp::Vsb_CtorSpan: {
                            (void)pop(); // initial Span<char>
                            const auto p = pop();
                            const auto sid = static_cast<uint32_t>(read_slot_or_val(p).a);
                            const auto vid = static_cast<size_t>(structs.at(sid).fields.at(0).a);
                            vsbs.at(vid).clear();
                            break;
                        }
                        case ServiceOp::Vsb_AppendChar: {
                            const char16_t ch = static_cast<char16_t>(pop().a);
                            const auto p = pop();
                            const auto sid = static_cast<uint32_t>(read_slot_or_val(p).a);
                            const auto vid = static_cast<size_t>(structs.at(sid).fields.at(0).a);
                            if (vsbs.at(vid).size() >= 65536) site.error(7, "TimeSpan ValueStringBuilder limit");
                            vsbs[vid].push_back(ch);
                            break;
                        }
                        case ServiceOp::Vsb_AsSpan: {
                            const auto p = pop();
                            const auto sid = static_cast<uint32_t>(read_slot_or_val(p).a);
                            const auto vid = static_cast<size_t>(structs.at(sid).fields.at(0).a);
                            Region r;
                            r.kind = RKind::WritableString;
                            r.u16 = vsbs.at(vid);
                            r.read_only = true;
                            const auto len = static_cast<uint32_t>(r.u16.size());
                            stk.push_back({STag::Span, add_region(std::move(r)), 0, len, 0, 0, 2u});
                            break;
                        }
                        case ServiceOp::Vsb_SetLength: {
                            const int32_t len = static_cast<int32_t>(pop().a);
                            const auto p = pop();
                            const auto sid = static_cast<uint32_t>(read_slot_or_val(p).a);
                            const auto vid = static_cast<size_t>(structs.at(sid).fields.at(0).a);
                            if (len < 0 || static_cast<size_t>(len) > vsbs.at(vid).size())
                                site.error(6, "System.ArgumentOutOfRangeException");
                            vsbs[vid].resize(static_cast<size_t>(len));
                            break;
                        }
                        case ServiceOp::Vsb_Dispose: {
                            const auto p = pop();
                            const auto sid = static_cast<uint32_t>(read_slot_or_val(p).a);
                            const auto vid = static_cast<size_t>(structs.at(sid).fields.at(0).a);
                            vsbs.at(vid).clear();
                            break;
                        }
                        case ServiceOp::SR_GetResource:
                            stk.push_back({STag::String, strings_.create(graph.literals().at(step.index))});
                            break;
                        case ServiceOp::SR_Format1: {
                            const auto a1 = pop();
                            const auto pat = pop();
                            const std::u16string arg_text = a1.a ? std::u16string(string_text(a1)) : std::u16string{};
                            const auto rendered = linked_format(std::u16string(string_text(pat)), arg_text);
                            stk.push_back({STag::String, strings_.create(rendered)});
                            break;
                        }
                        case ServiceOp::SystemException_Ctor:
                        case ServiceOp::ArithmeticException_Ctor: {
                            const auto msg = pop();
                            const auto ex_p = pop();
                            auto& ex = slot_ref(ex_p);
                            ex.tag = STag::Exception;
                            ex.b = msg.a;
                            break;
                        }
                        case ServiceOp::Exception_SetHResult: {
                            const uint32_t hr = static_cast<uint32_t>(pop().a);
                            const auto ex_p = pop();
                            slot_ref(ex_p).c = hr;
                            break;
                        }
                        case ServiceOp::Throw_ArgumentOutOfRange:
                            throw RaisedText{"System.ArgumentOutOfRangeException", 0u, 0u,
                                             static_cast<int32_t>(0x80131502u), body.method, ins.il};
                        default:
                            site.error(5, "unhandled service in TimeSpan text");
                        }
                        break;
                    }

                    case 0x2a: { // ret
                        Slot ret_val{};
                        if (body.returns_value) ret_val = pop();
                        call_frames.pop_back();
#ifdef NOVACLR_BCL_AUDIT
                        if (audit_caller && audit_ins) {
                            audit_log.push_back({audit_caller, audit_ins->il, audit_ins->operand, body.method, "return"});
                        }
#endif
                        return ret_val;
                    }
                    default:
                        site.error(5, "unexpected opcode during TimeSpan text execution");
                    }
                }
            } catch (const RaisedText&) {
                call_frames.pop_back();
#ifdef NOVACLR_BCL_AUDIT
                if (audit_caller && audit_ins) {
                    audit_log.push_back({audit_caller, audit_ins->il, audit_ins->operand, body.method, "unwind"});
                }
#endif
                throw;
            }
            site.error(3, "fell off end of TimeSpan text method");
            return {};
        };

        // Helper to marshal caller arguments into CoreLib IL slots.
        const auto wrap_ro_char_span = [&](const Value& v) -> Slot {
            Region r;
            r.kind = RKind::CallerCharSpan;
            r.handle = v.bits;
            r.start = v.index;
            r.count = v.count;
            r.read_only = true;
            return {STag::Span, add_region(std::move(r)), 0, v.count, 0, 0, 2u};
        };
        const auto wrap_rw_span = [&](const Value& v, bool utf8) -> Slot {
            Region r;
            r.kind = utf8 ? RKind::CallerByteSpan : RKind::CallerCharSpan;
            r.handle = v.bits;
            r.start = v.index;
            r.count = v.count;
            r.read_only = false;
            return {STag::Span, add_region(std::move(r)), 0, v.count, 0, 0, utf8 ? uint8_t{1} : uint8_t{2}};
        };
        const auto wrap_provider = [&](const Value& v) -> Slot {
            if (!v.bits) return {STag::Int, 0};
            if (v.kind == Kind::DateFormatInfo) return {STag::Dtfi, v.bits};
            if (v.kind == Kind::InvariantCulture) return {STag::Culture, v.bits};
            return {STag::Int, 0};
        };
        const auto wrap_string_array = [&](const Value& v) -> Slot {
            if (!v.bits) return {STag::StringArray, 0};
            const auto aid = static_cast<uint32_t>(string_arrays.size());
            string_arrays.push_back(strings_.array(v.bits));
            return {STag::StringArray, aid};
        };
        const auto make_out_int = [&]() -> Slot {
            Region r;
            r.kind = RKind::OutIntCell;
            return {STag::Ptr, add_region(std::move(r)), 0};
        };
        const auto make_out_ts = [&]() -> Slot {
            Region r;
            r.kind = RKind::OutTimeSpanCell;
            return {STag::Ptr, add_region(std::move(r)), 0};
        };

        std::vector<Slot> entry_args;
        Slot receiver_cell{STag::Int, receiver_ticks};
        const auto ek = graph.entry_kind();
        const bool is_try_format = (ek == EntryKind::TryFormatChars || ek == EntryKind::TryFormatBytes);
        const bool is_try_parse = (ek == EntryKind::TryParseStr2 || ek == EntryKind::TryParseStr3 ||
                                   ek == EntryKind::TryParseSpan2 || ek == EntryKind::TryParseSpan3 ||
                                   ek >= EntryKind::TryParseExactStr4);
        const bool returns_ts = (ek >= EntryKind::ParseStr1 && ek <= EntryKind::ParseSpan2) ||
                                (ek >= EntryKind::ParseExactStr3 && ek <= EntryKind::ParseExactMultiSpan4);

        if (has_receiver) {
            // Allocate frame-0 placeholder? Easier: store receiver in out_ts_cell for instance calls (TryFormat doesn't use out_ts_cell!).
            out_ts_cell = receiver_cell;
            Region r;
            r.kind = RKind::OutTimeSpanCell;
            entry_args.push_back({STag::Ptr, add_region(std::move(r)), 0});
        }

        switch (ek) {
        case EntryKind::ToString0:
            break;
        case EntryKind::ToString1:
            entry_args.push_back({STag::String, args.at(0).bits});
            break;
        case EntryKind::ToString2:
            entry_args.push_back({STag::String, args.at(0).bits});
            entry_args.push_back(wrap_provider(args.at(1)));
            break;
        case EntryKind::TryFormatChars:
        case EntryKind::TryFormatBytes:
            entry_args.push_back(wrap_rw_span(args.at(0), ek == EntryKind::TryFormatBytes));
            entry_args.push_back(make_out_int());
            entry_args.push_back(wrap_ro_char_span(args.at(2)));
            entry_args.push_back(wrap_provider(args.at(3)));
            break;
        case EntryKind::ParseStr1:
            entry_args.push_back({STag::String, args.at(0).bits});
            break;
        case EntryKind::ParseStr2:
            entry_args.push_back({STag::String, args.at(0).bits});
            entry_args.push_back(wrap_provider(args.at(1)));
            break;
        case EntryKind::ParseSpan2:
            entry_args.push_back(wrap_ro_char_span(args.at(0)));
            entry_args.push_back(wrap_provider(args.at(1)));
            break;
        case EntryKind::TryParseStr2:
            entry_args.push_back({STag::String, args.at(0).bits});
            entry_args.push_back(make_out_ts());
            break;
        case EntryKind::TryParseStr3:
            entry_args.push_back({STag::String, args.at(0).bits});
            entry_args.push_back(wrap_provider(args.at(1)));
            entry_args.push_back(make_out_ts());
            break;
        case EntryKind::TryParseSpan2:
            entry_args.push_back(wrap_ro_char_span(args.at(0)));
            entry_args.push_back(make_out_ts());
            break;
        case EntryKind::TryParseSpan3:
            entry_args.push_back(wrap_ro_char_span(args.at(0)));
            entry_args.push_back(wrap_provider(args.at(1)));
            entry_args.push_back(make_out_ts());
            break;
        case EntryKind::ParseExactStr3:
            entry_args.push_back({STag::String, args.at(0).bits});
            entry_args.push_back({STag::String, args.at(1).bits});
            entry_args.push_back(wrap_provider(args.at(2)));
            break;
        case EntryKind::ParseExactStr4:
            entry_args.push_back({STag::String, args.at(0).bits});
            entry_args.push_back({STag::String, args.at(1).bits});
            entry_args.push_back(wrap_provider(args.at(2)));
            entry_args.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(args.at(3).integer()))});
            break;
        case EntryKind::ParseExactSpan4:
            entry_args.push_back(wrap_ro_char_span(args.at(0)));
            entry_args.push_back(wrap_ro_char_span(args.at(1)));
            entry_args.push_back(wrap_provider(args.at(2)));
            entry_args.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(args.at(3).integer()))});
            break;
        case EntryKind::ParseExactMultiStr3:
            entry_args.push_back({STag::String, args.at(0).bits});
            entry_args.push_back(wrap_string_array(args.at(1)));
            entry_args.push_back(wrap_provider(args.at(2)));
            break;
        case EntryKind::ParseExactMultiStr4:
            entry_args.push_back({STag::String, args.at(0).bits});
            entry_args.push_back(wrap_string_array(args.at(1)));
            entry_args.push_back(wrap_provider(args.at(2)));
            entry_args.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(args.at(3).integer()))});
            break;
        case EntryKind::ParseExactMultiSpan4:
            entry_args.push_back(wrap_ro_char_span(args.at(0)));
            entry_args.push_back(wrap_string_array(args.at(1)));
            entry_args.push_back(wrap_provider(args.at(2)));
            entry_args.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(args.at(3).integer()))});
            break;
        case EntryKind::TryParseExactStr4:
            entry_args.push_back({STag::String, args.at(0).bits});
            entry_args.push_back({STag::String, args.at(1).bits});
            entry_args.push_back(wrap_provider(args.at(2)));
            entry_args.push_back(make_out_ts());
            break;
        case EntryKind::TryParseExactStr5:
            entry_args.push_back({STag::String, args.at(0).bits});
            entry_args.push_back({STag::String, args.at(1).bits});
            entry_args.push_back(wrap_provider(args.at(2)));
            entry_args.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(args.at(3).integer()))});
            entry_args.push_back(make_out_ts());
            break;
        case EntryKind::TryParseExactSpan4:
            entry_args.push_back(wrap_ro_char_span(args.at(0)));
            entry_args.push_back(wrap_ro_char_span(args.at(1)));
            entry_args.push_back(wrap_provider(args.at(2)));
            entry_args.push_back(make_out_ts());
            break;
        case EntryKind::TryParseExactSpan5:
            entry_args.push_back(wrap_ro_char_span(args.at(0)));
            entry_args.push_back(wrap_ro_char_span(args.at(1)));
            entry_args.push_back(wrap_provider(args.at(2)));
            entry_args.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(args.at(3).integer()))});
            entry_args.push_back(make_out_ts());
            break;
        case EntryKind::TryParseExactMultiStr4:
            entry_args.push_back({STag::String, args.at(0).bits});
            entry_args.push_back(wrap_string_array(args.at(1)));
            entry_args.push_back(wrap_provider(args.at(2)));
            entry_args.push_back(make_out_ts());
            break;
        case EntryKind::TryParseExactMultiStr5:
            entry_args.push_back({STag::String, args.at(0).bits});
            entry_args.push_back(wrap_string_array(args.at(1)));
            entry_args.push_back(wrap_provider(args.at(2)));
            entry_args.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(args.at(3).integer()))});
            entry_args.push_back(make_out_ts());
            break;
        case EntryKind::TryParseExactMultiSpan4:
            entry_args.push_back(wrap_ro_char_span(args.at(0)));
            entry_args.push_back(wrap_string_array(args.at(1)));
            entry_args.push_back(wrap_provider(args.at(2)));
            entry_args.push_back(make_out_ts());
            break;
        case EntryKind::TryParseExactMultiSpan5:
            entry_args.push_back(wrap_ro_char_span(args.at(0)));
            entry_args.push_back(wrap_string_array(args.at(1)));
            entry_args.push_back(wrap_provider(args.at(2)));
            entry_args.push_back({STag::Int, static_cast<uint64_t>(static_cast<int64_t>(args.at(3).integer()))});
            entry_args.push_back(make_out_ts());
            break;
        }

        const auto flush_audit = [&](bool unwound) {
#ifdef NOVACLR_BCL_AUDIT
            const auto& caller_m = *caller_frame.function->method;
            const auto& root_m = *graph.bodies().at(graph.entry_index()).method;
            const auto& core_img = *graph.core_image();
            const auto* core_digest = core_img.sha256.data();
            linked_event(caller_frame, call_ins, core_img, root_m, "enter");
            for (const auto& e : audit_log) {
                priority_linked(core_digest, e.caller->token, e.il, e.operand, core_digest,
                                e.callee->token, e.callee->type.c_str(), e.callee->name.c_str(), e.phase);
            }
            linked_event(caller_frame, call_ins, core_img, root_m, unwound ? "unwind" : "return");
            priority_trace(root_m.type.c_str(), root_m.name.c_str(), caller_m.token,
                           call_ins.il, unwound ? 0x20001u : 0x20000u, root_m.token);
#else
            (void)unwound;
#endif
        };

        try {
            const auto res = exec_body(graph.entry_index(), std::move(entry_args), nullptr, nullptr);
            flush_audit(false);
            if (is_try_format) {
                write(args.at(1), {static_cast<uint32_t>(out_int_cell.a)}, site);
                return Value::number(res.a != 0 ? 1 : 0);
            }
            if (is_try_parse) {
                slot(args.back(), site) = Value::from({Kind::TimeSpan, out_ts_cell.a});
                return Value::number(res.a != 0 ? 1 : 0);
            }
            if (returns_ts) {
                return Value::from({Kind::TimeSpan, res.a});
            }
            return {static_cast<uint32_t>(res.a), Kind::String};
        } catch (const RaisedText& ex) {
            flush_audit(true);
            const auto id = exception_id(ex.type, site);
            auto& record = exception_types_.at(id - 1);
            if (ex.message) record.message = ex.message;
            if (ex.param) record.parameter = ex.param;
            record.hresult = static_cast<uint32_t>(ex.hresult);
            throw Raised{{6, site.token, site.il, ex.type}, id};
        }
    }
