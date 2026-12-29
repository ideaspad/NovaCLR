namespace novaclr::vm::typed {
namespace {

class UriRunner {
public:
    UriRunner(const LinkedUri& graph,
              const std::map<uint32_t, LinkedUri::TypeInfo>& types,
              const std::map<uint32_t, LinkedUri::FieldInfo>& fields,
              const std::map<uint32_t, LinkedUri::VerifiedMethod>& methods,
              const std::map<uint32_t, LinkedUri::ExternalTarget>& externals,
              const std::map<uint32_t, std::u16string>& user_strings,
              uint32_t uri_format_exc_def,
              uint32_t string_ref,
              uint32_t arg_exc_ref,
              uint32_t missing_res_ref,
              LinkedUriState& state, StringPool& strings, uint64_t& budget, uint32_t depth_limit,
              const LinkedUri::TraceFn& trace, const LinkedUri::ResourceFn& resource)
        : graph_(graph), types_(types), fields_(fields), methods_(methods), externals_(externals),
          user_strings_(user_strings), uri_format_exc_def_(uri_format_exc_def),
          string_ref_(string_ref), arg_exc_ref_(arg_exc_ref), missing_res_ref_(missing_res_ref),
          state_(state), strings_(strings), budget_(budget), depth_limit_(depth_limit),
          trace_(trace), resource_(resource) {}

    struct ActiveFault {
        uint32_t obj_id = 0;
        std::string type;
        uint32_t message = 0;
        uint32_t param = 0;
        const Image* image = nullptr;
        uint32_t token = 0;
        uint32_t il = 0;
    };

    struct PendingTransfer {
        bool is_fault = false;
        uint32_t target_pc = 0;
        ActiveFault fault;
        uint32_t handler_end = 0;
        size_t next_handler_idx = 0;
    };

    struct Frame {
        uint32_t frame_idx = 0;
        const LinkedUri::VerifiedMethod* vm = nullptr;
        std::vector<UriCell> args;
        std::vector<UriCell> locals;
        std::vector<UriCell> stack;
        std::deque<std::vector<uint8_t>> slabs;
        std::vector<PendingTransfer> pending;
        std::vector<std::pair<uint32_t, ActiveFault>> active_catches; // (handler_end, fault)
    };

    UriCell out_uri_slot_;

    [[noreturn]] void vm_error(int32_t status, uint32_t tok, uint32_t il, const char* reason) const {
        throw ir::Error{status, tok, il, reason, &graph_.uri_image()};
    }

    uint32_t alloc_obj(UriObj obj, uint32_t tok, uint32_t il) {
        if (state_.objects.size() >= 131072u) vm_error(7, tok, il, "URI object limit");
        state_.objects.push_back(std::move(obj));
        return static_cast<uint32_t>(state_.objects.size());
    }

    UriObj& get_obj(uint32_t id, uint32_t tok, uint32_t il) {
        if (!id || id > state_.objects.size()) vm_error(3, tok, il, "invalid URI object handle");
        return state_.objects[id - 1];
    }

    const UriObj& get_obj(uint32_t id, uint32_t tok, uint32_t il) const {
        if (!id || id > state_.objects.size()) vm_error(3, tok, il, "invalid URI object handle");
        return state_.objects[id - 1];
    }

    std::shared_ptr<UriStruct> make_struct(uint32_t type_tok) {
        auto s = std::make_shared<UriStruct>();
        s->type_token = type_tok;
        if (type_tok == 0x1b00000cu) { // ValueTuple<int, int>
            s->fields.assign(2, UriCell::i32(0));
            return s;
        }
        const auto it = types_.find(type_tok);
        if (it != types_.end()) {
            s->fields.resize(it->second.instance_field_count);
            for (size_t i = 0; i < it->second.instance_field_struct_types.size(); ++i) {
                if (it->second.instance_field_struct_types[i]) {
                    s->fields[i].tag = UriCellTag::Struct;
                    s->fields[i].struct_val = make_struct(it->second.instance_field_struct_types[i]);
                }
            }
        }
        return s;
    }

    UriCell make_struct_cell(uint32_t type_tok) {
        UriCell c;
        c.tag = UriCellTag::Struct;
        c.struct_val = make_struct(type_tok);
        return c;
    }

    UriCell clone_cell(const UriCell& c) {
        if (c.tag != UriCellTag::Struct || !c.struct_val) return c;
        UriCell out = c;
        auto copy = std::make_shared<UriStruct>();
        copy->type_token = c.struct_val->type_token;
        copy->fields.reserve(c.struct_val->fields.size());
        for (const auto& f : c.struct_val->fields) copy->fields.push_back(clone_cell(f));
        out.struct_val = std::move(copy);
        return out;
    }

    uint32_t new_class_obj(uint32_t type_def, uint32_t tok, uint32_t il) {
        const auto it = types_.find(type_def);
        if (it == types_.end()) vm_error(3, tok, il, "unknown URI TypeDef");
        UriObj o;
        o.kind = UriObjKind::Class;
        o.type_def = type_def;
        if (type_def == uri_format_exc_def_) {
            o.kind = UriObjKind::Exception;
            o.exception_type = "System.UriFormatException";
        }
        o.fields.resize(it->second.instance_field_count);
        for (size_t i = 0; i < it->second.instance_field_struct_types.size(); ++i) {
            if (it->second.instance_field_struct_types[i]) {
                o.fields[i].tag = UriCellTag::Struct;
                o.fields[i].struct_val = make_struct(it->second.instance_field_struct_types[i]);
            }
        }
        return alloc_obj(std::move(o), tok, il);
    }

    uint32_t new_exception(std::string type, uint32_t msg, uint32_t param, uint32_t tok, uint32_t il) {
        UriObj o;
        o.kind = UriObjKind::Exception;
        o.type_def = (type == "System.UriFormatException") ? uri_format_exc_def_ : 0u;
        o.exception_type = std::move(type);
        o.exception_message = msg;
        o.exception_param = param;
        return alloc_obj(std::move(o), tok, il);
    }

    bool is_subtype(uint32_t actual_td, uint32_t expected_td) const {
        uint32_t cur = actual_td;
        for (uint32_t steps = 0; cur && steps < 16; ++steps) {
            if (cur == expected_td) return true;
            const auto it = types_.find(cur);
            if (it == types_.end()) break;
            cur = it->second.base_type_def;
        }
        return false;
    }

    bool catch_matches(uint32_t catch_tok, const std::string& exc_type) const {
        if (!catch_tok) return false;
        if (catch_tok == uri_format_exc_def_) return exc_type == "System.UriFormatException";
        if (catch_tok == arg_exc_ref_) {
            return exc_type == "System.ArgumentException" ||
                   exc_type == "System.ArgumentNullException" ||
                   exc_type == "System.ArgumentOutOfRangeException";
        }
        if (catch_tok == missing_res_ref_) return exc_type == "System.Resources.MissingManifestResourceException";
        const auto name = graph_.uri_module().tables.count(1) ? std::string() : std::string();
        (void)name;
        const uint32_t tbl = catch_tok >> 24;
        const uint32_t rid = catch_tok & 0xffffffu;
        if (tbl == 1 && rid && rid <= graph_.uri_module().tables.count(1)) {
            const auto ns = std::string(graph_.uri_module().tables.string(graph_.uri_module().tables.get(1, rid, 2)));
            const auto nm = std::string(graph_.uri_module().tables.string(graph_.uri_module().tables.get(1, rid, 1)));
            const auto full = ns.empty() ? nm : (ns + "." + nm);
            if (full == "System.Exception" || full == exc_type) return true;
            if (full == "System.FormatException" && exc_type == "System.UriFormatException") return true;
            if (full == "System.ArgumentException" &&
                (exc_type == "System.ArgumentNullException" || exc_type == "System.ArgumentOutOfRangeException"))
                return true;
        }
        return false;
    }

    UriCell* resolve_slot_ref(const UriRef& r, uint32_t tok, uint32_t il) {
        switch (r.kind) {
        case UriRefKind::FrameLocal:
            if (r.id >= frames_.size() || r.index < 0 || static_cast<size_t>(r.index) >= frames_[r.id].locals.size())
                vm_error(3, tok, il, "invalid local ByRef");
            return &frames_[r.id].locals[static_cast<size_t>(r.index)];
        case UriRefKind::FrameArg:
            if (r.id >= frames_.size() || r.index < 0 || static_cast<size_t>(r.index) >= frames_[r.id].args.size())
                vm_error(3, tok, il, "invalid arg ByRef");
            return &frames_[r.id].args[static_cast<size_t>(r.index)];
        case UriRefKind::ObjField: {
            auto& o = get_obj(r.id, tok, il);
            if (r.index < 0 || static_cast<size_t>(r.index) >= o.fields.size())
                vm_error(3, tok, il, "invalid object field ByRef");
            return &o.fields[static_cast<size_t>(r.index)];
        }
        case UriRefKind::StructField:
            if (!r.struct_owner || r.index < 0 || static_cast<size_t>(r.index) >= r.struct_owner->fields.size())
                vm_error(3, tok, il, "invalid struct field ByRef");
            return &r.struct_owner->fields[static_cast<size_t>(r.index)];
        case UriRefKind::StaticField:
            return &state_.statics[r.id];
        case UriRefKind::ObjArrayElem: {
            auto& o = get_obj(r.id, tok, il);
            if (r.index < 0 || static_cast<size_t>(r.index) >= o.fields.size())
                vm_error(3, tok, il, "invalid object array ByRef");
            return &o.fields[static_cast<size_t>(r.index)];
        }
        case UriRefKind::OutUriSlot:
            return &out_uri_slot_;
        default:
            return nullptr;
        }
    }

    uint64_t read_indirect_scalar(const UriRef& r, uint8_t width, bool sign_ext, uint32_t tok, uint32_t il) {
        if (auto* slot = resolve_slot_ref(r, tok, il)) {
            uint64_t v = slot->bits;
            if (width == 1) v = sign_ext ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(v))) : (v & 0xffu);
            else if (width == 2) v = sign_ext ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(v))) : (v & 0xffffu);
            else if (width == 4) v = sign_ext ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v))) : (v & 0xffffffffu);
            return v;
        }
        auto read_bytes = [&](const uint8_t* ptr, size_t total, int64_t off) -> uint64_t {
            if (off < 0 || static_cast<uint64_t>(off) + width > total)
                vm_error(3, tok, il, "indirect memory read out of bounds");
            uint64_t v = 0;
            for (uint8_t i = 0; i < width; ++i) v |= uint64_t{ptr[static_cast<size_t>(off) + i]} << (8u * i);
            if (width == 1 && sign_ext) v = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(v)));
            else if (width == 2 && sign_ext) v = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(v)));
            else if (width == 4 && sign_ext) v = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v)));
            return v;
        };
        switch (r.kind) {
        case UriRefKind::StringChar: {
            const auto& s = r.id ? strings_.text(r.id) : empty_u16_;
            if (r.index < 0 || (r.index & 1) != 0 || width != 2) vm_error(3, tok, il, "invalid string char read");
            const size_t ci = static_cast<size_t>(r.index / 2);
            if (ci > s.size()) vm_error(3, tok, il, "string char read out of bounds");
            const uint16_t ch = ci == s.size() ? 0u : static_cast<uint16_t>(s[ci]);
            return sign_ext ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(ch))) : uint64_t{ch};
        }
        case UriRefKind::CharArrayElem: {
            const auto& o = get_obj(r.id, tok, il);
            if (r.index < 0 || (r.index & 1) != 0 || width != 2) vm_error(3, tok, il, "invalid char array read");
            const size_t ci = static_cast<size_t>(r.index / 2);
            if (ci >= o.chars.size()) vm_error(3, tok, il, "char array read out of bounds");
            const uint16_t ch = static_cast<uint16_t>(o.chars[ci]);
            return sign_ext ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(ch))) : uint64_t{ch};
        }
        case UriRefKind::U16ArrayElem: {
            const auto& o = get_obj(r.id, tok, il);
            if (r.index < 0 || (r.index & 1) != 0 || width != 2) vm_error(3, tok, il, "invalid u16 array read");
            const size_t ci = static_cast<size_t>(r.index / 2);
            if (ci >= o.u16s.size()) vm_error(3, tok, il, "u16 array read out of bounds");
            const uint16_t v = o.u16s[ci];
            return sign_ext ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(v))) : uint64_t{v};
        }
        case UriRefKind::ByteArrayElem: {
            const auto& o = get_obj(r.id, tok, il);
            return read_bytes(o.bytes.data(), o.bytes.size(), r.index);
        }
        case UriRefKind::StackBytes: {
            if (r.id >= frames_.size() || r.sub_id >= frames_[r.id].slabs.size())
                vm_error(3, tok, il, "invalid stack buffer ByRef");
            const auto& slab = frames_[r.id].slabs[r.sub_id];
            return read_bytes(slab.data(), slab.size(), r.index);
        }
        case UriRefKind::RvaBytes: {
            const auto& img = graph_.uri_image().bytes;
            if (static_cast<size_t>(r.id) + r.sub_id > img.size())
                vm_error(3, tok, il, "invalid RVA range");
            return read_bytes(img.data() + r.id, r.sub_id, r.index);
        }
        default:
            vm_error(3, tok, il, "unsupported indirect read");
        }
    }

    void write_indirect_scalar(const UriRef& r, uint8_t width, uint64_t val, uint32_t tok, uint32_t il) {
        if (auto* slot = resolve_slot_ref(r, tok, il)) {
            if (width == 8) *slot = UriCell::i64(val);
            else if (width == 4) *slot = UriCell::i32(static_cast<uint32_t>(val));
            else if (width == 2) *slot = UriCell::i32(static_cast<uint32_t>(val & 0xffffu));
            else *slot = UriCell::i32(static_cast<uint32_t>(val & 0xffu));
            return;
        }
        auto write_bytes = [&](uint8_t* ptr, size_t total, int64_t off) {
            if (off < 0 || static_cast<uint64_t>(off) + width > total)
                vm_error(3, tok, il, "indirect memory write out of bounds");
            for (uint8_t i = 0; i < width; ++i) ptr[static_cast<size_t>(off) + i] = static_cast<uint8_t>((val >> (8u * i)) & 0xffu);
        };
        switch (r.kind) {
        case UriRefKind::CharArrayElem: {
            auto& o = get_obj(r.id, tok, il);
            if (r.index < 0 || (r.index & 1) != 0 || width != 2) vm_error(3, tok, il, "invalid char array write");
            const size_t ci = static_cast<size_t>(r.index / 2);
            if (ci >= o.chars.size()) vm_error(3, tok, il, "char array write out of bounds");
            o.chars[ci] = static_cast<char16_t>(val & 0xffffu);
            return;
        }
        case UriRefKind::U16ArrayElem: {
            auto& o = get_obj(r.id, tok, il);
            if (r.index < 0 || (r.index & 1) != 0 || width != 2) vm_error(3, tok, il, "invalid u16 array write");
            const size_t ci = static_cast<size_t>(r.index / 2);
            if (ci >= o.u16s.size()) vm_error(3, tok, il, "u16 array write out of bounds");
            o.u16s[ci] = static_cast<uint16_t>(val & 0xffffu);
            return;
        }
        case UriRefKind::ByteArrayElem: {
            auto& o = get_obj(r.id, tok, il);
            write_bytes(o.bytes.data(), o.bytes.size(), r.index);
            return;
        }
        case UriRefKind::StackBytes: {
            if (r.id >= frames_.size() || r.sub_id >= frames_[r.id].slabs.size())
                vm_error(3, tok, il, "invalid stack buffer write");
            auto& slab = frames_[r.id].slabs[r.sub_id];
            write_bytes(slab.data(), slab.size(), r.index);
            return;
        }
        default:
            vm_error(3, tok, il, "unsupported indirect write");
        }
    }

    // Read a char/u16 span as std::u16string
    std::u16string span_to_u16(const UriSpan& sp, uint32_t tok, uint32_t il) const {
        if (!sp.length || sp.backing == UriSpanBacking::Empty) return {};
        std::u16string out;
        out.resize(sp.length);
        switch (sp.backing) {
        case UriSpanBacking::String: {
            const auto& s = sp.id ? strings_.text(sp.id) : empty_u16_;
            if (uint64_t{sp.offset} + sp.length > s.size()) vm_error(3, tok, il, "string span OOB");
            std::copy_n(s.data() + sp.offset, sp.length, out.data());
            return out;
        }
        case UriSpanBacking::CharArray: {
            const auto& o = get_obj(sp.id, tok, il);
            if (uint64_t{sp.offset} + sp.length > o.chars.size()) vm_error(3, tok, il, "char array span OOB");
            std::copy_n(o.chars.data() + sp.offset, sp.length, out.data());
            return out;
        }
        case UriSpanBacking::StackBytes: {
            if (sp.id >= frames_.size() || sp.sub_id >= frames_[sp.id].slabs.size())
                vm_error(3, tok, il, "invalid stack span");
            const auto& slab = frames_[sp.id].slabs[sp.sub_id];
            if (uint64_t{sp.offset} + uint64_t{sp.length} * 2u > slab.size()) vm_error(3, tok, il, "stack char span OOB");
            for (uint32_t i = 0; i < sp.length; ++i) {
                const size_t p = static_cast<size_t>(sp.offset) + 2u * i;
                out[i] = static_cast<char16_t>(uint16_t{slab[p]} | (uint16_t{slab[p + 1]} << 8));
            }
            return out;
        }
        case UriSpanBacking::RvaBytes: {
            const auto& img = graph_.uri_image().bytes;
            if (uint64_t{sp.offset} + uint64_t{sp.length} * 2u > sp.sub_id || uint64_t{sp.id} + sp.sub_id > img.size())
                vm_error(3, tok, il, "RVA char span OOB");
            for (uint32_t i = 0; i < sp.length; ++i) {
                const size_t p = static_cast<size_t>(sp.id) + sp.offset + 2u * i;
                out[i] = static_cast<char16_t>(uint16_t{img[p]} | (uint16_t{img[p + 1]} << 8));
            }
            return out;
        }
        default:
            vm_error(3, tok, il, "unsupported char span backing");
        }
    }

    void write_u16_to_span(const UriSpan& dst, std::u16string_view text, uint32_t tok, uint32_t il) {
        if (text.size() > dst.length) vm_error(3, tok, il, "span destination too short");
        if (text.empty()) return;
        switch (dst.backing) {
        case UriSpanBacking::CharArray: {
            auto& o = get_obj(dst.id, tok, il);
            if (uint64_t{dst.offset} + text.size() > o.chars.size()) vm_error(3, tok, il, "char array span write OOB");
            std::copy_n(text.data(), text.size(), o.chars.data() + dst.offset);
            return;
        }
        case UriSpanBacking::StackBytes: {
            if (dst.id >= frames_.size() || dst.sub_id >= frames_[dst.id].slabs.size())
                vm_error(3, tok, il, "invalid stack span write");
            auto& slab = frames_[dst.id].slabs[dst.sub_id];
            if (uint64_t{dst.offset} + text.size() * 2u > slab.size()) vm_error(3, tok, il, "stack span write OOB");
            for (size_t i = 0; i < text.size(); ++i) {
                const size_t p = static_cast<size_t>(dst.offset) + 2u * i;
                const uint16_t ch = static_cast<uint16_t>(text[i]);
                slab[p] = static_cast<uint8_t>(ch & 0xffu);
                slab[p + 1] = static_cast<uint8_t>(ch >> 8);
            }
            return;
        }
        default:
            vm_error(3, tok, il, "unsupported writable char span backing");
        }
    }

    std::vector<uint8_t> span_to_bytes(const UriSpan& sp, uint32_t tok, uint32_t il) const {
        if (!sp.length || sp.backing == UriSpanBacking::Empty) return {};
        std::vector<uint8_t> out(sp.length, 0);
        switch (sp.backing) {
        case UriSpanBacking::ByteArray: {
            const auto& o = get_obj(sp.id, tok, il);
            if (uint64_t{sp.offset} + sp.length > o.bytes.size()) vm_error(3, tok, il, "byte array span OOB");
            std::copy_n(o.bytes.data() + sp.offset, sp.length, out.data());
            return out;
        }
        case UriSpanBacking::StackBytes: {
            const auto& slab = frames_.at(sp.id).slabs.at(sp.sub_id);
            if (uint64_t{sp.offset} + sp.length > slab.size()) vm_error(3, tok, il, "stack byte span OOB");
            std::copy_n(slab.data() + sp.offset, sp.length, out.data());
            return out;
        }
        case UriSpanBacking::RvaBytes: {
            const auto& img = graph_.uri_image().bytes;
            if (uint64_t{sp.offset} + sp.length > sp.sub_id || uint64_t{sp.id} + sp.sub_id > img.size())
                vm_error(3, tok, il, "RVA byte span OOB");
            std::copy_n(img.data() + sp.id + sp.offset, sp.length, out.data());
            return out;
        }
        case UriSpanBacking::InlineStruct: {
            if (!sp.inline_owner || uint64_t{sp.offset} + sp.length > sp.inline_owner->fields.size())
                vm_error(3, tok, il, "inline byte span OOB");
            for (uint32_t i = 0; i < sp.length; ++i)
                out[i] = static_cast<uint8_t>(sp.inline_owner->fields[sp.offset + i].bits & 0xffu);
            return out;
        }
        default:
            vm_error(3, tok, il, "unsupported byte span backing");
        }
    }

    void write_bytes_to_span(const UriSpan& dst, const uint8_t* data, size_t n, uint32_t tok, uint32_t il) {
        if (n > dst.length) vm_error(3, tok, il, "byte span destination too short");
        if (!n) return;
        switch (dst.backing) {
        case UriSpanBacking::ByteArray: {
            auto& o = get_obj(dst.id, tok, il);
            std::copy_n(data, n, o.bytes.data() + dst.offset);
            return;
        }
        case UriSpanBacking::StackBytes: {
            auto& slab = frames_.at(dst.id).slabs.at(dst.sub_id);
            if (uint64_t{dst.offset} + n > slab.size()) vm_error(3, tok, il, "stack byte span write OOB");
            std::copy_n(data, n, slab.data() + dst.offset);
            return;
        }
        case UriSpanBacking::InlineStruct: {
            if (!dst.inline_owner || uint64_t{dst.offset} + n > dst.inline_owner->fields.size())
                vm_error(3, tok, il, "inline byte span write OOB");
            for (size_t i = 0; i < n; ++i) dst.inline_owner->fields[dst.offset + i] = UriCell::i32(data[i]);
            return;
        }
        default:
            vm_error(3, tok, il, "unsupported writable byte span");
        }
    }

    UriRef span_element_ref(const UriSpan& sp, uint32_t idx, uint32_t tok, uint32_t il) const {
        if (idx >= sp.length) vm_error(3, tok, il, "span index out of range");
        UriRef r;
        r.elem_size = sp.elem_size;
        switch (sp.backing) {
        case UriSpanBacking::String:
            r.kind = UriRefKind::StringChar; r.id = sp.id;
            r.index = static_cast<int64_t>(sp.offset + idx) * 2;
            return r;
        case UriSpanBacking::CharArray:
            r.kind = UriRefKind::CharArrayElem; r.id = sp.id;
            r.index = static_cast<int64_t>(sp.offset + idx) * 2;
            return r;
        case UriSpanBacking::ByteArray:
            r.kind = UriRefKind::ByteArrayElem; r.id = sp.id;
            r.index = static_cast<int64_t>(sp.offset + idx);
            return r;
        case UriSpanBacking::U16Array:
            r.kind = UriRefKind::U16ArrayElem; r.id = sp.id;
            r.index = static_cast<int64_t>(sp.offset + idx) * 2;
            return r;
        case UriSpanBacking::ObjArray:
            r.kind = UriRefKind::ObjArrayElem; r.id = sp.id;
            r.index = static_cast<int64_t>(sp.offset + idx);
            return r;
        case UriSpanBacking::StackBytes:
            r.kind = UriRefKind::StackBytes; r.id = sp.id; r.sub_id = sp.sub_id;
            r.index = static_cast<int64_t>(sp.offset) + static_cast<int64_t>(idx) * sp.elem_size;
            return r;
        case UriSpanBacking::RvaBytes:
            r.kind = UriRefKind::RvaBytes; r.id = sp.id; r.sub_id = sp.sub_id;
            r.index = static_cast<int64_t>(sp.offset) + static_cast<int64_t>(idx) * sp.elem_size;
            return r;
        case UriSpanBacking::InlineStruct:
            r.kind = UriRefKind::StructField; r.struct_owner = sp.inline_owner;
            r.index = static_cast<int64_t>(sp.offset + idx);
            return r;
        default:
            vm_error(3, tok, il, "cannot index empty span");
        }
    }

    UriSpan span_from_ref_len(const UriRef& r, uint32_t len, uint8_t elem_size, bool ro, uint32_t tok, uint32_t il) const {
        UriSpan sp;
        sp.elem_size = elem_size;
        sp.read_only = ro;
        sp.length = len;
        if (!len) { sp.backing = UriSpanBacking::Empty; return sp; }
        switch (r.kind) {
        case UriRefKind::StringChar:
            if (r.index < 0 || (r.index & 1) != 0) vm_error(3, tok, il, "invalid string span ptr");
            sp.backing = UriSpanBacking::String; sp.id = r.id;
            sp.offset = static_cast<uint32_t>(r.index / 2);
            return sp;
        case UriRefKind::CharArrayElem:
            if (r.index < 0 || (r.index & 1) != 0) vm_error(3, tok, il, "invalid char[] span ptr");
            sp.backing = UriSpanBacking::CharArray; sp.id = r.id;
            sp.offset = static_cast<uint32_t>(r.index / 2);
            return sp;
        case UriRefKind::ByteArrayElem:
            if (r.index < 0) vm_error(3, tok, il, "invalid byte[] span ptr");
            sp.backing = UriSpanBacking::ByteArray; sp.id = r.id;
            sp.offset = static_cast<uint32_t>(r.index);
            return sp;
        case UriRefKind::U16ArrayElem:
            if (r.index < 0 || (r.index & 1) != 0) vm_error(3, tok, il, "invalid u16[] span ptr");
            sp.backing = UriSpanBacking::U16Array; sp.id = r.id;
            sp.offset = static_cast<uint32_t>(r.index / 2);
            return sp;
        case UriRefKind::StackBytes:
            if (r.index < 0) vm_error(3, tok, il, "invalid stack span ptr");
            sp.backing = UriSpanBacking::StackBytes; sp.id = r.id; sp.sub_id = r.sub_id;
            sp.offset = static_cast<uint32_t>(r.index);
            return sp;
        case UriRefKind::RvaBytes:
            if (r.index < 0) vm_error(3, tok, il, "invalid RVA span ptr");
            sp.backing = UriSpanBacking::RvaBytes; sp.id = r.id; sp.sub_id = r.sub_id;
            sp.offset = static_cast<uint32_t>(r.index);
            return sp;
        case UriRefKind::StructField:
            sp.backing = UriSpanBacking::InlineStruct;
            sp.inline_owner = r.struct_owner;
            sp.offset = static_cast<uint32_t>(r.index);
            return sp;
        case UriRefKind::FrameLocal:
        case UriRefKind::FrameArg: {
            // InlineArray struct passed by ref directly (before field0 deref)
            const UriCell* slot = r.kind == UriRefKind::FrameLocal
                ? &frames_.at(r.id).locals.at(static_cast<size_t>(r.index))
                : &frames_.at(r.id).args.at(static_cast<size_t>(r.index));
            if (slot->tag == UriCellTag::Struct && slot->struct_val) {
                sp.backing = UriSpanBacking::InlineStruct;
                sp.inline_owner = slot->struct_val;
                sp.offset = 0;
                return sp;
            }
            vm_error(3, tok, il, "unsupported ref-to-span slot");
        }
        default:
            vm_error(3, tok, il, "unsupported pointer-to-span backing");
        }
    }

    void copy_span_to_span(const UriSpan& src, const UriSpan& dst, uint32_t tok, uint32_t il) {
        if (src.length > dst.length) vm_error(3, tok, il, "CopyTo destination too short");
        if (!src.length) return;
        if (src.elem_size == 2 && (src.backing == UriSpanBacking::String || src.backing == UriSpanBacking::CharArray ||
                                   src.backing == UriSpanBacking::StackBytes || src.backing == UriSpanBacking::RvaBytes) &&
            (dst.backing == UriSpanBacking::CharArray || dst.backing == UriSpanBacking::StackBytes)) {
            const auto text = span_to_u16(src, tok, il);
            write_u16_to_span(dst, text, tok, il);
            return;
        }
        if (src.elem_size == 1) {
            const auto bytes = span_to_bytes(src, tok, il);
            write_bytes_to_span(dst, bytes.data(), bytes.size(), tok, il);
            return;
        }
        // Generic element-wise copy (ObjArray / InlineStruct / ValueTuple)
        for (uint32_t i = 0; i < src.length; ++i) {
            const auto sr = span_element_ref(src, i, tok, il);
            const auto dr = span_element_ref(dst, i, tok, il);
            if (auto* ss = resolve_slot_ref(sr, tok, il)) {
                if (auto* ds = resolve_slot_ref(dr, tok, il)) {
                    *ds = clone_cell(*ss);
                    continue;
                }
            }
            const uint64_t v = read_indirect_scalar(sr, src.elem_size, false, tok, il);
            write_indirect_scalar(dr, dst.elem_size, v, tok, il);
        }
    }

    static bool is_ignore_case(uint32_t comp) noexcept {
        return comp == 1u || comp == 3u || comp == 5u;
    }

    std::u16string cell_to_text(const UriCell& c, uint32_t tok, uint32_t il) const {
        if (c.is_null()) return {};
        if (c.tag == UriCellTag::String) return strings_.text(c.u32());
        if (c.tag == UriCellTag::I32 || c.tag == UriCellTag::Boxed) {
            const auto s = std::to_string(c.s32());
            return std::u16string(s.begin(), s.end());
        }
        if (c.tag == UriCellTag::I64) {
            const auto s = std::to_string(static_cast<int64_t>(c.bits));
            return std::u16string(s.begin(), s.end());
        }
        if (c.tag == UriCellTag::Obj) {
            const auto& o = get_obj(c.u32(), tok, il);
            if (o.kind == UriObjKind::Exception && o.exception_message) return strings_.text(o.exception_message);
        }
        return {};
    }

    void emit_audit(const Image* src_img, uint32_t caller_tok, uint32_t caller_il, uint32_t operand,
                    const Image* tgt_img, uint32_t callee_tok, const char* ctype, const char* cname, const char* ev) {
        if (!trace_) return;
        trace_(LinkedUri::AuditEvent{src_img, caller_tok, caller_il, operand, tgt_img, callee_tok, ctype, cname, ev});
    }

    void ensure_cctor(uint32_t type_def, uint32_t caller_tok, uint32_t caller_il, uint32_t field_tok) {
        const auto it = types_.find(type_def);
        if (it == types_.end() || !it->second.cctor_token) return;
        if (!state_.initialized_types.insert(type_def).second) return;
        const uint32_t cctor_tok = it->second.cctor_token;
        const auto& cm = graph_.method_at(cctor_tok);
        emit_audit(&graph_.uri_image(), caller_tok, caller_il, field_tok,
                   &graph_.uri_image(), cm.token, cm.type.c_str(), cm.name.c_str(), "enter");
        try {
            (void)run_method(cctor_tok, {});
        } catch (...) {
            emit_audit(&graph_.uri_image(), caller_tok, caller_il, field_tok,
                       &graph_.uri_image(), cm.token, cm.type.c_str(), cm.name.c_str(), "unwind");
            throw;
        }
        emit_audit(&graph_.uri_image(), caller_tok, caller_il, field_tok,
                   &graph_.uri_image(), cm.token, cm.type.c_str(), cm.name.c_str(), "return");
    }

    UriCell invoke_core_service(const LinkedUri::ExternalTarget& ext, uint32_t caller_tok, uint32_t site_il,
                                uint32_t operand, bool is_newobj, std::vector<UriCell>& call_args) {
        const auto& core_m = graph_.core_module().image.methods.at((ext.target_token & 0xffffffu) - 1);

        // Special case 1: ArgumentNullException.ThrowIfNull — real CoreLib frame when throwing so audit unwind is valid!
        if (ext.kind == LinkedUri::ExternalTarget::Kind::CoreThrowIfNull) {
            emit_audit(&graph_.uri_image(), caller_tok, site_il, operand,
                       &graph_.core_image(), core_m.token, core_m.type.c_str(), core_m.name.c_str(), "enter");
            if (call_args.at(0).is_null()) {
                const uint32_t param_id = call_args.at(1).tag == UriCellTag::String ? call_args.at(1).u32() : 0u;
                const auto& throw_m = graph_.core_module().image.methods.at((ext.helper_token & 0xffffffu) - 1);
                const auto& ctor_m = graph_.core_module().image.methods.at((ext.helper_ctor_token & 0xffffffu) - 1);
                emit_audit(&graph_.core_image(), core_m.token, ext.helper_il, throw_m.token,
                           &graph_.core_image(), throw_m.token, throw_m.type.c_str(), throw_m.name.c_str(), "enter");
                emit_audit(&graph_.core_image(), throw_m.token, 1u, ctor_m.token,
                           &graph_.core_image(), ctor_m.token, ctor_m.type.c_str(), ctor_m.name.c_str(), "service");
                emit_audit(&graph_.core_image(), throw_m.token, ext.helper_throw_il, 0u,
                           &graph_.core_image(), throw_m.token, throw_m.type.c_str(), throw_m.name.c_str(), "throw");
                emit_audit(&graph_.core_image(), core_m.token, ext.helper_il, throw_m.token,
                           &graph_.core_image(), throw_m.token, throw_m.type.c_str(), throw_m.name.c_str(), "unwind");
                emit_audit(&graph_.uri_image(), caller_tok, site_il, operand,
                           &graph_.core_image(), core_m.token, core_m.type.c_str(), core_m.name.c_str(), "unwind");
                const uint32_t eid = new_exception("System.ArgumentNullException", 0u, param_id, caller_tok, site_il);
                throw ActiveFault{eid, "System.ArgumentNullException", 0u, param_id,
                                  &graph_.core_image(), throw_m.token, ext.helper_throw_il};
            }
            emit_audit(&graph_.uri_image(), caller_tok, site_il, operand,
                       &graph_.core_image(), core_m.token, core_m.type.c_str(), core_m.name.c_str(), "return");
            return UriCell::null_ref();
        }

        // Special case 2: String.Create<TState>(int length, TState state, SpanAction<char, TState> action)
        if (ext.kind == LinkedUri::ExternalTarget::Kind::CoreStringCreate) {
            emit_audit(&graph_.uri_image(), caller_tok, site_il, operand,
                       &graph_.core_image(), core_m.token, core_m.type.c_str(), core_m.name.c_str(), "enter");
            const int32_t len = call_args.at(0).s32();
            if (len < 0 || len > 1048576) {
                emit_audit(&graph_.uri_image(), caller_tok, site_il, operand,
                           &graph_.core_image(), core_m.token, core_m.type.c_str(), core_m.name.c_str(), "unwind");
                vm_error(5, caller_tok, site_il, "invalid String.Create length");
            }
            if (len == 0) {
                emit_audit(&graph_.uri_image(), caller_tok, site_il, operand,
                           &graph_.core_image(), core_m.token, core_m.type.c_str(), core_m.name.c_str(), "return");
                return UriCell::str(strings_.create(u""));
            }
            const auto& del = get_obj(call_args.at(2).u32(), caller_tok, site_il);
            if (del.kind != UriObjKind::Delegate || !del.delegate_target)
                vm_error(3, caller_tok, site_il, "invalid SpanAction delegate");
            UriObj buf;
            buf.kind = UriObjKind::CharArray;
            buf.chars.assign(static_cast<size_t>(len), u'\0');
            const uint32_t buf_id = alloc_obj(std::move(buf), caller_tok, site_il);
            UriCell span_arg;
            span_arg.tag = UriCellTag::Span;
            span_arg.span = UriSpan{UriSpanBacking::CharArray, buf_id, 0, 0, static_cast<uint32_t>(len), 2, false, {}};
            const auto& cb_vm = methods_.at(del.delegate_target);
            std::vector<UriCell> cb_args;
            if (cb_vm.has_this) cb_args.push_back(del.delegate_receiver);
            cb_args.push_back(span_arg);
            cb_args.push_back(clone_cell(call_args.at(1)));
            emit_audit(&graph_.core_image(), core_m.token, ext.helper_il, ext.helper_token,
                       &graph_.uri_image(), cb_vm.method->token, cb_vm.method->type.c_str(), cb_vm.method->name.c_str(), "enter");
            try {
                (void)run_method(del.delegate_target, std::move(cb_args));
            } catch (...) {
                emit_audit(&graph_.core_image(), core_m.token, ext.helper_il, ext.helper_token,
                           &graph_.uri_image(), cb_vm.method->token, cb_vm.method->type.c_str(), cb_vm.method->name.c_str(), "unwind");
                emit_audit(&graph_.uri_image(), caller_tok, site_il, operand,
                           &graph_.core_image(), core_m.token, core_m.type.c_str(), core_m.name.c_str(), "unwind");
                throw;
            }
            emit_audit(&graph_.core_image(), core_m.token, ext.helper_il, ext.helper_token,
                       &graph_.uri_image(), cb_vm.method->token, cb_vm.method->type.c_str(), cb_vm.method->name.c_str(), "return");
            emit_audit(&graph_.uri_image(), caller_tok, site_il, operand,
                       &graph_.core_image(), core_m.token, core_m.type.c_str(), core_m.name.c_str(), "return");
            const auto& finished = get_obj(buf_id, caller_tok, site_il);
            return UriCell::str(strings_.create(std::u16string_view(finished.chars.data(), finished.chars.size())));
        }

        // Standard CoreLib service
        emit_audit(&graph_.uri_image(), caller_tok, site_il, operand,
                   &graph_.core_image(), core_m.token, core_m.type.c_str(), core_m.name.c_str(), "service");

        auto throw_core_exc = [&](const char* etype, uint32_t msg_id, uint32_t param_id) -> UriCell {
            // Re-log an unwindable throw on caller? Wait: linked_events requires a throw event in caller if caller unwinds!
            emit_audit(&graph_.uri_image(), caller_tok, site_il, 0u,
                       &graph_.uri_image(), caller_tok,
                       graph_.method_at(caller_tok).type.c_str(), graph_.method_at(caller_tok).name.c_str(), "throw");
            const uint32_t eid = new_exception(etype, msg_id, param_id, caller_tok, site_il);
            throw ActiveFault{eid, etype, msg_id, param_id, &graph_.uri_image(), caller_tok, site_il};
        };

        auto get_span_from = [&](const UriCell& c) -> UriSpan {
            if (c.tag == UriCellTag::Span) return c.span;
            if (c.tag == UriCellTag::ByRef) {
                if (const auto* sl = resolve_slot_ref(c.ref, caller_tok, site_il)) {
                    if (sl->tag == UriCellTag::Span) return sl->span;
                }
            }
            return UriSpan{};
        };

        auto str_view = [&](const UriCell& c) -> std::u16string_view {
            return (c.tag == UriCellTag::String && c.bits) ? std::u16string_view(strings_.text(c.u32())) : std::u16string_view{};
        };

        switch (ext.service) {
        case UriCoreService::ObjectCtor:
            return UriCell::null_ref();
        case UriCoreService::ObjectGetType: {
            UriCell t;
            t.tag = UriCellTag::TypeHandle;
            if (call_args.at(0).tag == UriCellTag::Obj && call_args[0].bits) {
                t.bits = get_obj(call_args[0].u32(), caller_tok, site_il).type_def;
            }
            return t;
        }
        case UriCoreService::ObjectToString: {
            const auto& self = call_args.at(0);
            if (self.tag == UriCellTag::String) return self;
            return UriCell::str(strings_.create(cell_to_text(self, caller_tok, site_il)));
        }
        case UriCoreService::ObjectGetHashCode: {
            const auto& self = call_args.at(0);
            if (self.tag == UriCellTag::String && self.bits)
                return UriCell::i32(ordinal_string_hash(strings_.text(self.u32()), false));
            return UriCell::i32(self.u32());
        }
        case UriCoreService::ObjectEquals: {
            const auto& a = call_args.at(0);
            const auto& b = call_args.at(1);
            if (a.tag == UriCellTag::String && b.tag == UriCellTag::String)
                return UriCell::i32(strings_.equal(a.u32(), b.u32()) ? 1u : 0u);
            return UriCell::i32((a.tag == b.tag && a.bits == b.bits) ? 1u : 0u);
        }
        case UriCoreService::ArgumentExceptionCtor1: {
            const uint32_t msg = call_args.back().tag == UriCellTag::String ? call_args.back().u32() : 0u;
            return UriCell::obj(new_exception("System.ArgumentException", msg, 0u, caller_tok, site_il));
        }
        case UriCoreService::ArgumentExceptionCtor2: {
            const uint32_t base = is_newobj ? 0u : 1u;
            const uint32_t msg = call_args.at(base).tag == UriCellTag::String ? call_args[base].u32() : 0u;
            const uint32_t param = call_args.at(base + 1).tag == UriCellTag::String ? call_args[base + 1].u32() : 0u;
            return UriCell::obj(new_exception("System.ArgumentException", msg, param, caller_tok, site_il));
        }
        case UriCoreService::ArgumentOutOfRangeCtor1: {
            const uint32_t param = call_args.back().tag == UriCellTag::String ? call_args.back().u32() : 0u;
            return UriCell::obj(new_exception("System.ArgumentOutOfRangeException", 0u, param, caller_tok, site_il));
        }
        case UriCoreService::ArgumentOutOfRangeCtor3: {
            const uint32_t base = is_newobj ? 0u : 1u;
            const uint32_t param = call_args.at(base).tag == UriCellTag::String ? call_args[base].u32() : 0u;
            const uint32_t msg = call_args.at(base + 2).tag == UriCellTag::String ? call_args[base + 2].u32() : 0u;
            return UriCell::obj(new_exception("System.ArgumentOutOfRangeException", msg, param, caller_tok, site_il));
        }
        case UriCoreService::ArgumentOutOfRangeThrowIf: {
            const auto& nm = ext.member_name;
            bool bad = false;
            uint32_t param = 0;
            if (nm == "ThrowIfNegative") {
                bad = call_args.at(0).s32() < 0;
                param = call_args.at(1).u32();
            } else if (nm == "ThrowIfGreaterThan") {
                bad = call_args.at(0).s32() > call_args.at(1).s32();
                param = call_args.at(2).u32();
            } else if (nm == "ThrowIfGreaterThanOrEqual") {
                bad = call_args.at(0).s32() >= call_args.at(1).s32();
                param = call_args.at(2).u32();
            } else if (nm == "ThrowIfLessThan") {
                bad = call_args.at(0).s32() < call_args.at(1).s32();
                param = call_args.at(2).u32();
            } else if (nm == "ThrowIfEqual") {
                bad = call_args.at(0).s32() == call_args.at(1).s32();
                param = call_args.at(2).u32();
            }
            if (bad) return throw_core_exc("System.ArgumentOutOfRangeException", 0u, param);
            return UriCell::null_ref();
        }
        case UriCoreService::InvalidOperationCtor1: {
            const uint32_t msg = call_args.back().tag == UriCellTag::String ? call_args.back().u32() : 0u;
            return UriCell::obj(new_exception("System.InvalidOperationException", msg, 0u, caller_tok, site_il));
        }
        case UriCoreService::FormatExceptionCtor0: {
            if (!is_newobj && call_args.at(0).tag == UriCellTag::Obj && call_args[0].bits) return UriCell::null_ref();
            return UriCell::obj(new_exception("System.FormatException", 0u, 0u, caller_tok, site_il));
        }
        case UriCoreService::FormatExceptionCtor1: {
            const uint32_t msg = call_args.back().tag == UriCellTag::String ? call_args.back().u32() : 0u;
            if (!is_newobj && call_args.at(0).tag == UriCellTag::Obj && call_args[0].bits) {
                auto& o = get_obj(call_args[0].u32(), caller_tok, site_il);
                o.exception_message = msg;
                return UriCell::null_ref();
            }
            return UriCell::obj(new_exception("System.FormatException", msg, 0u, caller_tok, site_il));
        }
        case UriCoreService::TypeGetTypeFromHandle: {
            UriCell t;
            t.tag = UriCellTag::TypeHandle;
            t.bits = call_args.at(0).bits;
            return t;
        }
        case UriCoreService::TypeOpEquality:
            return UriCell::i32(call_args.at(0).bits == call_args.at(1).bits ? 1u : 0u);
        case UriCoreService::TypeGetIsPrimitive:
            return UriCell::i32(0u);
        case UriCoreService::ArrayClear: {
            if (call_args.at(0).tag == UriCellTag::Obj && call_args[0].bits) {
                auto& o = get_obj(call_args[0].u32(), caller_tok, site_il);
                const int32_t idx = call_args.at(1).s32();
                const int32_t len = call_args.at(2).s32();
                if (idx >= 0 && len > 0) {
                    if (o.kind == UriObjKind::ObjArray) {
                        for (int32_t i = idx; i < idx + len && static_cast<size_t>(i) < o.fields.size(); ++i)
                            o.fields[static_cast<size_t>(i)] = UriCell::null_ref();
                    } else if (o.kind == UriObjKind::CharArray) {
                        for (int32_t i = idx; i < idx + len && static_cast<size_t>(i) < o.chars.size(); ++i)
                            o.chars[static_cast<size_t>(i)] = 0;
                    }
                }
            }
            return UriCell::null_ref();
        }
        case UriCoreService::ArrayEmpty: {
            UriObj arr;
            arr.kind = UriObjKind::ObjArray;
            return UriCell::obj(alloc_obj(std::move(arr), caller_tok, site_il));
        }
        case UriCoreService::OperatingSystemIsWindows:
            return UriCell::i32(1u);
        case UriCoreService::AppContextTryGetSwitch: {
            if (call_args.at(1).tag == UriCellTag::ByRef) {
                write_indirect_scalar(call_args[1].ref, 1, 0, caller_tok, site_il);
            }
            return UriCell::i32(0u);
        }
        case UriCoreService::CultureInfoInvariant:
            return UriCell::i32(1u);
        case UriCoreService::StringComparerOrdinalIgnoreCase:
            return UriCell::i32(5u);
        case UriCoreService::StringComparerGetHashCode: {
            const auto sv = str_view(call_args.at(1));
            return UriCell::i32(ordinal_string_hash(sv, true));
        }
        case UriCoreService::RuntimeHelpersInitializeArray: {
            auto& arr = get_obj(call_args.at(0).u32(), caller_tok, site_il);
            const uint32_t ftok = static_cast<uint32_t>(call_args.at(1).bits);
            const auto fit = fields_.find(ftok);
            if (fit == fields_.end() || !fit->second.is_rva) vm_error(3, caller_tok, site_il, "invalid InitializeArray field");
            const uint8_t* raw = graph_.uri_image().bytes.data() + fit->second.rva_file_offset;
            const uint32_t sz = fit->second.rva_size;
            if (arr.kind == UriObjKind::CharArray) {
                const size_t n = std::min<size_t>(arr.chars.size(), sz / 2u);
                for (size_t i = 0; i < n; ++i)
                    arr.chars[i] = static_cast<char16_t>(uint16_t{raw[2u * i]} | (uint16_t{raw[2u * i + 1u]} << 8));
            } else if (arr.kind == UriObjKind::ByteArray) {
                const size_t n = std::min<size_t>(arr.bytes.size(), sz);
                std::copy_n(raw, n, arr.bytes.data());
            }
            return UriCell::null_ref();
        }
        case UriCoreService::ResourceManagerCtor: {
            UriObj rm;
            rm.kind = UriObjKind::ResourceManager;
            rm.resource_type_def = static_cast<uint32_t>(call_args.at(0).bits);
            return UriCell::obj(alloc_obj(std::move(rm), caller_tok, site_il));
        }
        case UriCoreService::ResourceManagerGetString: {
            const auto& rm = get_obj(call_args.at(0).u32(), caller_tok, site_il);
            const auto key = std::u16string(str_view(call_args.at(1)));
            if (resource_ && rm.resource_type_def) {
                const uint32_t sid = resource_(graph_.uri_module(), rm.resource_type_def, key);
                if (sid) return UriCell::str(sid);
            }
            return UriCell::null_ref();
        }
        case UriCoreService::InterlockedOrU64: {
            const auto& r = call_args.at(0).ref;
            const uint64_t mask = call_args.at(1).bits;
            const uint64_t prev = read_indirect_scalar(r, 8, false, caller_tok, site_il);
            write_indirect_scalar(r, 8, prev | mask, caller_tok, site_il);
            return UriCell::i64(prev);
        }
        case UriCoreService::InterlockedCompareExchange: {
            const auto& r = call_args.at(0).ref;
            const auto& val = call_args.at(1);
            const auto& cmp = call_args.at(2);
            auto* slot = resolve_slot_ref(r, caller_tok, site_il);
            if (!slot) vm_error(3, caller_tok, site_il, "invalid Interlocked.CompareExchange target");
            const UriCell orig = *slot;
            const bool eq = (orig.is_null() && cmp.is_null()) ||
                            (orig.tag == cmp.tag && orig.bits == cmp.bits);
            if (eq) *slot = clone_cell(val);
            return orig;
        }
        case UriCoreService::MonitorEnter: {
            if (call_args.at(1).tag == UriCellTag::ByRef)
                write_indirect_scalar(call_args[1].ref, 1, 1, caller_tok, site_il);
            return UriCell::null_ref();
        }
        case UriCoreService::MonitorExit:
            return UriCell::null_ref();
        case UriCoreService::UnsafeAs:
        case UriCoreService::UnsafeAsRef:
            return call_args.at(0);
        case UriCoreService::UnsafeAdd: {
            UriCell out = call_args.at(0);
            const int64_t delta = static_cast<int64_t>(call_args.at(1).s32());
            if (out.tag == UriCellTag::ByRef) {
                if (out.ref.kind == UriRefKind::FrameLocal || out.ref.kind == UriRefKind::FrameArg) {
                    // InlineArray struct ref -> point into struct_val->fields[delta]
                    const auto* sl = resolve_slot_ref(out.ref, caller_tok, site_il);
                    if (sl && sl->tag == UriCellTag::Struct && sl->struct_val) {
                        out.ref.kind = UriRefKind::StructField;
                        out.ref.struct_owner = sl->struct_val;
                        out.ref.index = delta;
                        return out;
                    }
                }
                if (out.ref.kind == UriRefKind::StructField || out.ref.kind == UriRefKind::ObjArrayElem) {
                    out.ref.index += delta;
                } else {
                    out.ref.index += delta * static_cast<int64_t>(out.ref.elem_size);
                }
            }
            return out;
        }
        case UriCoreService::UnsafeAreSame: {
            const auto& a = call_args.at(0).ref;
            const auto& b = call_args.at(1).ref;
            const bool same = a.kind == b.kind && a.id == b.id && a.sub_id == b.sub_id &&
                              a.index == b.index && a.struct_owner == b.struct_owner;
            return UriCell::i32(same ? 1u : 0u);
        }
        case UriCoreService::MemoryMarshalGetReference: {
            const auto sp = get_span_from(call_args.at(0));
            UriCell out;
            out.tag = UriCellTag::ByRef;
            if (!sp.length || sp.backing == UriSpanBacking::Empty) {
                out.ref.kind = UriRefKind::Null;
                return out;
            }
            out.ref = span_element_ref(sp, 0, caller_tok, site_il);
            return out;
        }
        case UriCoreService::MemoryMarshalCreateSpan:
        case UriCoreService::MemoryMarshalCreateReadOnlySpan: {
            const bool ro = (ext.service == UriCoreService::MemoryMarshalCreateReadOnlySpan);
            const uint32_t len = call_args.at(1).u32();
            UriCell out;
            out.tag = UriCellTag::Span;
            out.span = span_from_ref_len(call_args.at(0).ref, len, ext.span_elem_size, ro, caller_tok, site_il);
            return out;
        }
        case UriCoreService::SearchValuesCreate: {
            const auto chars = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            UriObj sv;
            sv.kind = UriObjKind::SearchValues;
            sv.chars.assign(chars.begin(), chars.end());
            return UriCell::obj(alloc_obj(std::move(sv), caller_tok, site_il));
        }
        case UriCoreService::SearchValuesContains: {
            const auto& sv = get_obj(call_args.at(0).u32(), caller_tok, site_il);
            const char16_t ch = static_cast<char16_t>(call_args.at(1).u32() & 0xffffu);
            const bool found = std::find(sv.chars.begin(), sv.chars.end(), ch) != sv.chars.end();
            return UriCell::i32(found ? 1u : 0u);
        }
        case UriCoreService::IdnMappingCtor: {
            UriObj idn;
            idn.kind = UriObjKind::IdnMapping;
            return UriCell::obj(alloc_obj(std::move(idn), caller_tok, site_il));
        }
        case UriCoreService::IdnMappingGetAscii1:
        case UriCoreService::IdnMappingGetUnicode1:
            return call_args.at(1);
        case UriCoreService::IdnMappingGetAscii:
        case UriCoreService::IdnMappingGetUnicode3: {
            const auto sv = str_view(call_args.at(1));
            const int32_t idx = call_args.at(2).s32();
            const int32_t cnt = call_args.at(3).s32();
            if (idx < 0 || cnt < 0 || static_cast<size_t>(idx + cnt) > sv.size())
                return throw_core_exc("System.ArgumentOutOfRangeException", 0u, 0u);
            return UriCell::str(strings_.create(sv.substr(static_cast<size_t>(idx), static_cast<size_t>(cnt))));
        }
        case UriCoreService::HashtableCtor: {
            UriObj ht;
            ht.kind = UriObjKind::Hashtable;
            return UriCell::obj(alloc_obj(std::move(ht), caller_tok, site_il));
        }
        case UriCoreService::HashtableGetCount: {
            const auto& ht = get_obj(call_args.at(0).u32(), caller_tok, site_il);
            return UriCell::i32(static_cast<uint32_t>(ht.table.size()));
        }
        case UriCoreService::HashtableGetItem: {
            const auto& ht = get_obj(call_args.at(0).u32(), caller_tok, site_il);
            const auto key = std::u16string(str_view(call_args.at(1)));
            const auto it = ht.table.find(key);
            return it == ht.table.end() ? UriCell::null_ref() : it->second;
        }
        case UriCoreService::HashtableSetItem:
        case UriCoreService::HashtableAdd: {
            auto& ht = get_obj(call_args.at(0).u32(), caller_tok, site_il);
            const auto key = std::u16string(str_view(call_args.at(1)));
            ht.table[key] = call_args.at(2);
            return UriCell::null_ref();
        }
        case UriCoreService::HashtableRemove: {
            auto& ht = get_obj(call_args.at(0).u32(), caller_tok, site_il);
            ht.table.erase(std::u16string(str_view(call_args.at(1))));
            return UriCell::null_ref();
        }
        case UriCoreService::ArrayPoolShared: {
            UriObj pool;
            pool.kind = UriObjKind::ArrayPool;
            pool.type_def = ext.span_elem_size; // remember element kind hint
            return UriCell::obj(alloc_obj(std::move(pool), caller_tok, site_il));
        }
        case UriCoreService::ArrayPoolRent: {
            const int32_t len = call_args.at(1).s32();
            if (len < 0 || len > 1048576) vm_error(7, caller_tok, site_il, "ArrayPool.Rent limit");
            const auto& pool = get_obj(call_args.at(0).u32(), caller_tok, site_il);
            UriObj arr;
            if (pool.type_def == 2) {
                arr.kind = UriObjKind::CharArray;
                arr.chars.assign(static_cast<size_t>(len), 0);
            } else {
                arr.kind = UriObjKind::ObjArray;
                arr.fields.resize(static_cast<size_t>(len));
            }
            return UriCell::obj(alloc_obj(std::move(arr), caller_tok, site_il));
        }
        case UriCoreService::ArrayPoolReturn:
            return UriCell::null_ref();
        case UriCoreService::SpanActionCtor: {
            UriObj del;
            del.kind = UriObjKind::Delegate;
            del.delegate_receiver = call_args.at(0);
            del.delegate_target = static_cast<uint32_t>(call_args.at(1).bits);
            return UriCell::obj(alloc_obj(std::move(del), caller_tok, site_il));
        }
        case UriCoreService::CharIsAscii:
            return UriCell::i32((call_args.at(0).u32() <= 127u) ? 1u : 0u);
        case UriCoreService::CharIsAsciiDigit: {
            const uint32_t c = call_args.at(0).u32();
            return UriCell::i32((c >= '0' && c <= '9') ? 1u : 0u);
        }
        case UriCoreService::CharIsAsciiHexDigit: {
            const uint32_t c = call_args.at(0).u32();
            return UriCell::i32(((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f')) ? 1u : 0u);
        }
        case UriCoreService::CharIsAsciiLetter: {
            const uint32_t c = call_args.at(0).u32();
            return UriCell::i32(((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) ? 1u : 0u);
        }
        case UriCoreService::CharIsAsciiLetterOrDigit: {
            const uint32_t c = call_args.at(0).u32();
            return UriCell::i32(((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) ? 1u : 0u);
        }
        case UriCoreService::CharIsBetween: {
            const uint32_t c = call_args.at(0).u32();
            const uint32_t lo = call_args.at(1).u32();
            const uint32_t hi = call_args.at(2).u32();
            return UriCell::i32((c >= lo && c <= hi) ? 1u : 0u);
        }
        case UriCoreService::CharIsHighSurrogate: {
            const uint32_t c = call_args.at(0).u32();
            return UriCell::i32((c >= 0xd800u && c <= 0xdbffu) ? 1u : 0u);
        }
        case UriCoreService::CharIsLetter: {
            const uint32_t c = call_args.at(0).u32();
            return UriCell::i32(((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) ? 1u : 0u);
        }
        case UriCoreService::CharToLowerInvariant: {
            uint32_t c = call_args.at(0).u32() & 0xffffu;
            if (c >= 'A' && c <= 'Z') c += 32u;
            return UriCell::i32(c);
        }
        case UriCoreService::AsciiIsValid: {
            const auto text = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            for (char16_t ch : text) if (ch > 127u) return UriCell::i32(0u);
            return UriCell::i32(1u);
        }
        case UriCoreService::BinaryReadInt32BigEndian: {
            const auto bytes = span_to_bytes(get_span_from(call_args.at(0)), caller_tok, site_il);
            if (bytes.size() < 4) vm_error(3, caller_tok, site_il, "ReadInt32BigEndian OOB");
            const uint32_t v = (uint32_t{bytes[0]} << 24) | (uint32_t{bytes[1]} << 16) |
                               (uint32_t{bytes[2]} << 8) | uint32_t{bytes[3]};
            return UriCell::i32(v);
        }
        case UriCoreService::NumberCreateTruncating:
            return UriCell::i32(call_args.at(0).u32() & 0xffffu);
        case UriCoreService::GenericEqualityOpEq:
            return UriCell::i32(call_args.at(0).u32() == call_args.at(1).u32() ? 1u : 0u);
        case UriCoreService::GenericEqualityOpNeq:
            return UriCell::i32(call_args.at(0).u32() != call_args.at(1).u32() ? 1u : 0u);
        case UriCoreService::MathMaxU32:
            return UriCell::i32(std::max(call_args.at(0).u32(), call_args.at(1).u32()));
        case UriCoreService::MathMinU32:
            return UriCell::i32(std::min(call_args.at(0).u32(), call_args.at(1).u32()));
        case UriCoreService::MathMaxI32:
            return UriCell::i32(static_cast<uint32_t>(std::max(call_args.at(0).s32(), call_args.at(1).s32())));
        case UriCoreService::StringCtorSpan: {
            const auto text = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            return UriCell::str(strings_.create(text));
        }
        case UriCoreService::StringCtorCharArray3: {
            const auto& arr = get_obj(call_args.at(0).u32(), caller_tok, site_il);
            const int32_t start = call_args.at(1).s32();
            const int32_t len = call_args.at(2).s32();
            if (start < 0 || len < 0 || static_cast<size_t>(start + len) > arr.chars.size())
                return throw_core_exc("System.ArgumentOutOfRangeException", 0u, 0u);
            return UriCell::str(strings_.create(std::u16string_view(arr.chars.data() + start, static_cast<size_t>(len))));
        }
        case UriCoreService::StringGetChars: {
            const auto sv = str_view(call_args.at(0));
            const int32_t idx = call_args.at(1).s32();
            if (idx < 0 || static_cast<size_t>(idx) >= sv.size())
                return throw_core_exc("System.IndexOutOfRangeException", 0u, 0u);
            return UriCell::i32(static_cast<uint16_t>(sv[static_cast<size_t>(idx)]));
        }
        case UriCoreService::StringGetLength:
            return UriCell::i32(static_cast<uint32_t>(str_view(call_args.at(0)).size()));
        case UriCoreService::StringGetPinnableReference: {
            UriCell out;
            out.tag = UriCellTag::ByRef;
            out.ref.kind = UriRefKind::StringChar;
            out.ref.id = call_args.at(0).u32();
            out.ref.index = 0;
            out.ref.elem_size = 2;
            return out;
        }
        case UriCoreService::StringIsNullOrEmpty:
            return UriCell::i32((call_args.at(0).is_null() || str_view(call_args[0]).empty()) ? 1u : 0u);
        case UriCoreService::StringEquals1: {
            if (call_args.at(0).is_null() || call_args.at(1).is_null())
                return UriCell::i32((call_args[0].is_null() && call_args[1].is_null()) ? 1u : 0u);
            return UriCell::i32(strings_.equal(call_args[0].u32(), call_args[1].u32()) ? 1u : 0u);
        }
        case UriCoreService::StringEquals2Inst: {
            if (call_args.at(1).is_null()) return UriCell::i32(0u);
            const auto a = str_view(call_args.at(0));
            const auto b = str_view(call_args.at(1));
            const bool fold = is_ignore_case(call_args.at(2).u32());
            return UriCell::i32(compare_char_text(a, b, fold) == 0 ? 1u : 0u);
        }
        case UriCoreService::StringEquals3: {
            if (call_args.at(0).is_null() || call_args.at(1).is_null())
                return UriCell::i32((call_args[0].is_null() && call_args[1].is_null()) ? 1u : 0u);
            const bool fold = is_ignore_case(call_args.at(2).u32());
            return UriCell::i32(compare_char_text(str_view(call_args[0]), str_view(call_args[1]), fold) == 0 ? 1u : 0u);
        }
        case UriCoreService::StringCompare3: {
            if (call_args.at(0).is_null() && call_args.at(1).is_null()) return UriCell::i32(0u);
            if (call_args.at(0).is_null()) return UriCell::i32(UINT32_MAX);
            if (call_args.at(1).is_null()) return UriCell::i32(1u);
            const bool fold = is_ignore_case(call_args.at(2).u32());
            return UriCell::i32(static_cast<uint32_t>(compare_char_text(str_view(call_args[0]), str_view(call_args[1]), fold)));
        }
        case UriCoreService::StringOpEquality: {
            if (call_args.at(0).is_null() || call_args.at(1).is_null())
                return UriCell::i32((call_args[0].is_null() && call_args[1].is_null()) ? 1u : 0u);
            return UriCell::i32(strings_.equal(call_args[0].u32(), call_args[1].u32()) ? 1u : 0u);
        }
        case UriCoreService::StringOpInequality: {
            if (call_args.at(0).is_null() || call_args.at(1).is_null())
                return UriCell::i32((call_args[0].is_null() && call_args[1].is_null()) ? 0u : 1u);
            return UriCell::i32(strings_.equal(call_args[0].u32(), call_args[1].u32()) ? 0u : 1u);
        }
        case UriCoreService::StringConcat2: {
            std::u16string out(str_view(call_args.at(0)));
            out.append(str_view(call_args.at(1)));
            return UriCell::str(strings_.create(out));
        }
        case UriCoreService::StringConcat3: {
            std::u16string out(str_view(call_args.at(0)));
            out.append(str_view(call_args.at(1)));
            out.append(str_view(call_args.at(2)));
            return UriCell::str(strings_.create(out));
        }
        case UriCoreService::StringConcatArray: {
            std::u16string out;
            if (!call_args.at(0).is_null()) {
                const auto& arr = get_obj(call_args[0].u32(), caller_tok, site_il);
                for (const auto& item : arr.fields) out.append(str_view(item));
            }
            return UriCell::str(strings_.create(out));
        }
        case UriCoreService::StringConcatSpans2:
        case UriCoreService::StringConcatSpans3:
        case UriCoreService::StringConcatSpans4: {
            std::u16string out;
            for (const auto& a : call_args) out.append(span_to_u16(get_span_from(a), caller_tok, site_il));
            return UriCell::str(strings_.create(out));
        }
        case UriCoreService::StringContainsChar: {
            const auto sv = str_view(call_args.at(0));
            const char16_t ch = static_cast<char16_t>(call_args.at(1).u32() & 0xffffu);
            return UriCell::i32(sv.find(ch) != std::u16string_view::npos ? 1u : 0u);
        }
        case UriCoreService::StringCopyTo: {
            const auto sv = str_view(call_args.at(0));
            write_u16_to_span(get_span_from(call_args.at(1)), sv, caller_tok, site_il);
            return UriCell::null_ref();
        }
        case UriCoreService::StringIndexOfChar: {
            const auto sv = str_view(call_args.at(0));
            const auto pos = sv.find(static_cast<char16_t>(call_args.at(1).u32() & 0xffffu));
            return UriCell::i32(pos == std::u16string_view::npos ? UINT32_MAX : static_cast<uint32_t>(pos));
        }
        case UriCoreService::StringIndexOfCharFrom: {
            const auto sv = str_view(call_args.at(0));
            const int32_t start = call_args.at(2).s32();
            if (start < 0 || static_cast<size_t>(start) > sv.size())
                return throw_core_exc("System.ArgumentOutOfRangeException", 0u, 0u);
            const auto pos = sv.find(static_cast<char16_t>(call_args.at(1).u32() & 0xffffu), static_cast<size_t>(start));
            return UriCell::i32(pos == std::u16string_view::npos ? UINT32_MAX : static_cast<uint32_t>(pos));
        }
        case UriCoreService::StringStartsWithChar: {
            const auto sv = str_view(call_args.at(0));
            const char16_t ch = static_cast<char16_t>(call_args.at(1).u32() & 0xffffu);
            return UriCell::i32((!sv.empty() && sv.front() == ch) ? 1u : 0u);
        }
        case UriCoreService::StringEndsWithChar: {
            const auto sv = str_view(call_args.at(0));
            const char16_t ch = static_cast<char16_t>(call_args.at(1).u32() & 0xffffu);
            return UriCell::i32((!sv.empty() && sv.back() == ch) ? 1u : 0u);
        }
        case UriCoreService::StringStartsWith: {
            const auto sv = str_view(call_args.at(0));
            const auto pfx = str_view(call_args.at(1));
            const bool fold = is_ignore_case(call_args.at(2).u32());
            if (pfx.size() > sv.size()) return UriCell::i32(0u);
            return UriCell::i32(compare_char_text(sv.substr(0, pfx.size()), pfx, fold) == 0 ? 1u : 0u);
        }
        case UriCoreService::StringSubstring1: {
            const auto sv = str_view(call_args.at(0));
            const int32_t start = call_args.at(1).s32();
            if (start < 0 || static_cast<size_t>(start) > sv.size())
                return throw_core_exc("System.ArgumentOutOfRangeException", 0u, 0u);
            return UriCell::str(strings_.create(sv.substr(static_cast<size_t>(start))));
        }
        case UriCoreService::StringSubstring2: {
            const auto sv = str_view(call_args.at(0));
            const int32_t start = call_args.at(1).s32();
            const int32_t len = call_args.at(2).s32();
            if (start < 0 || len < 0 || static_cast<size_t>(start + len) > sv.size())
                return throw_core_exc("System.ArgumentOutOfRangeException", 0u, 0u);
            return UriCell::str(strings_.create(sv.substr(static_cast<size_t>(start), static_cast<size_t>(len))));
        }
        case UriCoreService::StringToLowerInvariant: {
            std::u16string s(str_view(call_args.at(0)));
            for (auto& ch : s) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char16_t>(ch + 32);
            return UriCell::str(strings_.create(s));
        }
        case UriCoreService::StringRemove2: {
            const auto sv = str_view(call_args.at(0));
            const int32_t start = call_args.at(1).s32();
            const int32_t count = call_args.at(2).s32();
            if (start < 0 || count < 0 || static_cast<size_t>(start + count) > sv.size())
                return throw_core_exc("System.ArgumentOutOfRangeException", 0u, 0u);
            std::u16string out(sv.substr(0, static_cast<size_t>(start)));
            out.append(sv.substr(static_cast<size_t>(start + count)));
            return UriCell::str(strings_.create(out));
        }
        case UriCoreService::StringInsert2: {
            const auto sv = str_view(call_args.at(0));
            const int32_t start = call_args.at(1).s32();
            if (start < 0 || static_cast<size_t>(start) > sv.size())
                return throw_core_exc("System.ArgumentOutOfRangeException", 0u, 0u);
            std::u16string out(sv.substr(0, static_cast<size_t>(start)));
            out.append(str_view(call_args.at(2)));
            out.append(sv.substr(static_cast<size_t>(start)));
            return UriCell::str(strings_.create(out));
        }
        case UriCoreService::StringReplaceChar: {
            std::u16string out(str_view(call_args.at(0)));
            const char16_t from = static_cast<char16_t>(call_args.at(1).u32() & 0xffffu);
            const char16_t to = static_cast<char16_t>(call_args.at(2).u32() & 0xffffu);
            for (auto& ch : out) if (ch == from) ch = to;
            return UriCell::str(strings_.create(out));
        }
        case UriCoreService::StringReplaceStrComp: {
            const auto sv = str_view(call_args.at(0));
            const auto oldv = str_view(call_args.at(1));
            const auto newv = str_view(call_args.at(2));
            if (oldv.empty()) return call_args.at(0);
            std::u16string out;
            size_t pos = 0;
            while (pos < sv.size()) {
                const auto hit = sv.find(oldv, pos);
                if (hit == std::u16string_view::npos) { out.append(sv.substr(pos)); break; }
                out.append(sv.substr(pos, hit - pos));
                out.append(newv);
                pos = hit + oldv.size();
            }
            return UriCell::str(strings_.create(out));
        }
        case UriCoreService::StringTrimChars: {
            auto sv = str_view(call_args.at(0));
            std::u16string set;
            if (!call_args.at(1).is_null()) {
                const auto& o = get_obj(call_args[1].u32(), caller_tok, site_il);
                set.assign(o.chars.begin(), o.chars.end());
            }
            while (!sv.empty() && set.find(sv.front()) != std::u16string::npos) sv.remove_prefix(1);
            while (!sv.empty() && set.find(sv.back()) != std::u16string::npos) sv.remove_suffix(1);
            return UriCell::str(strings_.create(sv));
        }
        case UriCoreService::StringFormat2:
        case UriCoreService::StringFormat3: {
            std::u16string fmt(str_view(call_args.at(0)));
            const auto a0 = cell_to_text(call_args.at(1), caller_tok, site_il);
            const auto a1 = call_args.size() > 2 ? cell_to_text(call_args[2], caller_tok, site_il) : std::u16string{};
            auto rep = [&](std::u16string_view pat, std::u16string_view val) {
                size_t pos = 0;
                while ((pos = fmt.find(pat, pos)) != std::u16string::npos) {
                    fmt.replace(pos, pat.size(), val);
                    pos += val.size();
                }
            };
            rep(u"{0}", a0);
            if (call_args.size() > 2) rep(u"{1}", a1);
            return UriCell::str(strings_.create(fmt));
        }
        case UriCoreService::StringJoinSpan: {
            const auto sep = str_view(call_args.at(0));
            const auto sp = get_span_from(call_args.at(1));
            std::u16string out;
            for (uint32_t i = 0; i < sp.length; ++i) {
                if (i) out.append(sep);
                const auto r = span_element_ref(sp, i, caller_tok, site_il);
                if (const auto* sl = resolve_slot_ref(r, caller_tok, site_il))
                    out.append(cell_to_text(*sl, caller_tok, site_il));
            }
            return UriCell::str(strings_.create(out));
        }
        case UriCoreService::StringNormalizationTryNormalize: {
            const auto src = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            const auto dst = get_span_from(call_args.at(1));
            const bool fits = src.size() <= dst.length;
            if (fits) write_u16_to_span(dst, src, caller_tok, site_il);
            if (call_args.at(2).tag == UriCellTag::ByRef)
                write_indirect_scalar(call_args[2].ref, 4, fits ? static_cast<uint32_t>(src.size()) : 0u, caller_tok, site_il);
            return UriCell::i32(fits ? 1u : 0u);
        }
        case UriCoreService::MemExtAsSpan1: {
            UriCell out;
            out.tag = UriCellTag::Span;
            if (!call_args.at(0).is_null()) {
                const auto sv = str_view(call_args[0]);
                out.span = UriSpan{UriSpanBacking::String, call_args[0].u32(), 0, 0, static_cast<uint32_t>(sv.size()), 2, true, {}};
            }
            return out;
        }
        case UriCoreService::MemExtAsSpan2: {
            UriCell out;
            out.tag = UriCellTag::Span;
            if (!call_args.at(0).is_null()) {
                const auto sv = str_view(call_args[0]);
                const int32_t start = call_args.at(1).s32();
                if (start < 0 || static_cast<size_t>(start) > sv.size())
                    return throw_core_exc("System.ArgumentOutOfRangeException", 0u, 0u);
                out.span = UriSpan{UriSpanBacking::String, call_args[0].u32(), 0,
                                   static_cast<uint32_t>(start), static_cast<uint32_t>(sv.size() - start), 2, true, {}};
            }
            return out;
        }
        case UriCoreService::MemExtAsSpan3: {
            UriCell out;
            out.tag = UriCellTag::Span;
            if (!call_args.at(0).is_null()) {
                const auto sv = str_view(call_args[0]);
                const int32_t start = call_args.at(1).s32();
                const int32_t len = call_args.at(2).s32();
                if (start < 0 || len < 0 || static_cast<size_t>(start + len) > sv.size())
                    return throw_core_exc("System.ArgumentOutOfRangeException", 0u, 0u);
                out.span = UriSpan{UriSpanBacking::String, call_args[0].u32(), 0,
                                   static_cast<uint32_t>(start), static_cast<uint32_t>(len), 2, true, {}};
            }
            return out;
        }
        case UriCoreService::MemExtAsSpanArray2:
        case UriCoreService::MemExtAsSpanArray3: {
            UriCell out;
            out.tag = UriCellTag::Span;
            if (!call_args.at(0).is_null()) {
                const auto& arr = get_obj(call_args[0].u32(), caller_tok, site_il);
                const size_t total = arr.kind == UriObjKind::CharArray ? arr.chars.size()
                                   : arr.kind == UriObjKind::ByteArray ? arr.bytes.size()
                                   : arr.fields.size();
                const int32_t start = call_args.at(1).s32();
                const int32_t len = call_args.size() > 2 ? call_args[2].s32() : static_cast<int32_t>(total) - start;
                if (start < 0 || len < 0 || static_cast<size_t>(start + len) > total)
                    return throw_core_exc("System.ArgumentOutOfRangeException", 0u, 0u);
                const auto bk = arr.kind == UriObjKind::CharArray ? UriSpanBacking::CharArray
                              : arr.kind == UriObjKind::ByteArray ? UriSpanBacking::ByteArray
                              : UriSpanBacking::ObjArray;
                const uint8_t es = arr.kind == UriObjKind::CharArray ? 2 : (arr.kind == UriObjKind::ByteArray ? 1 : 8);
                out.span = UriSpan{bk, call_args[0].u32(), 0, static_cast<uint32_t>(start), static_cast<uint32_t>(len), es, false, {}};
            }
            return out;
        }
        case UriCoreService::MemExtEquals: {
            const auto a = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            const auto b = span_to_u16(get_span_from(call_args.at(1)), caller_tok, site_il);
            const bool fold = is_ignore_case(call_args.at(2).u32());
            return UriCell::i32(compare_char_text(a, b, fold) == 0 ? 1u : 0u);
        }
        case UriCoreService::MemExtStartsWith: {
            const auto a = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            const auto b = span_to_u16(get_span_from(call_args.at(1)), caller_tok, site_il);
            const bool fold = is_ignore_case(call_args.at(2).u32());
            if (b.size() > a.size()) return UriCell::i32(0u);
            return UriCell::i32(compare_char_text(std::u16string_view(a).substr(0, b.size()), b, fold) == 0 ? 1u : 0u);
        }
        case UriCoreService::MemExtToLowerInvariant: {
            auto src = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            const auto dst = get_span_from(call_args.at(1));
            if (src.size() > dst.length) return UriCell::i32(UINT32_MAX);
            for (auto& ch : src) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char16_t>(ch + 32);
            write_u16_to_span(dst, src, caller_tok, site_il);
            return UriCell::i32(static_cast<uint32_t>(src.size()));
        }
        case UriCoreService::MemExtContainsAnySearch: {
            const auto s = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            const auto& sv = get_obj(call_args.at(1).u32(), caller_tok, site_il);
            for (char16_t ch : s) {
                if (std::find(sv.chars.begin(), sv.chars.end(), ch) != sv.chars.end()) return UriCell::i32(1u);
            }
            return UriCell::i32(0u);
        }
        case UriCoreService::MemExtContainsAnyExcept: {
            const auto s = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            const auto& sv = get_obj(call_args.at(1).u32(), caller_tok, site_il);
            for (char16_t ch : s) {
                if (std::find(sv.chars.begin(), sv.chars.end(), ch) == sv.chars.end()) return UriCell::i32(1u);
            }
            return UriCell::i32(0u);
        }
        case UriCoreService::MemExtContainsAnyInRange: {
            const auto s = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            const char16_t lo = static_cast<char16_t>(call_args.at(1).u32() & 0xffffu);
            const char16_t hi = static_cast<char16_t>(call_args.at(2).u32() & 0xffffu);
            for (char16_t ch : s) if (ch >= lo && ch <= hi) return UriCell::i32(1u);
            return UriCell::i32(0u);
        }
        case UriCoreService::MemExtIndexOf: {
            const auto s = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            const auto pos = s.find(static_cast<char16_t>(call_args.at(1).u32() & 0xffffu));
            return UriCell::i32(pos == std::u16string::npos ? UINT32_MAX : static_cast<uint32_t>(pos));
        }
        case UriCoreService::MemExtIndexOfAnySpan: {
            const auto s = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            const auto v = span_to_u16(get_span_from(call_args.at(1)), caller_tok, site_il);
            const auto pos = s.find_first_of(v);
            return UriCell::i32(pos == std::u16string::npos ? UINT32_MAX : static_cast<uint32_t>(pos));
        }
        case UriCoreService::MemExtIndexOfAnySearch: {
            const auto s = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            const auto& sv = get_obj(call_args.at(1).u32(), caller_tok, site_il);
            for (size_t i = 0; i < s.size(); ++i) {
                if (std::find(sv.chars.begin(), sv.chars.end(), s[i]) != sv.chars.end())
                    return UriCell::i32(static_cast<uint32_t>(i));
            }
            return UriCell::i32(UINT32_MAX);
        }
        case UriCoreService::MemExtIndexOfAny2: {
            const auto s = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            const char16_t c0 = static_cast<char16_t>(call_args.at(1).u32() & 0xffffu);
            const char16_t c1 = static_cast<char16_t>(call_args.at(2).u32() & 0xffffu);
            for (size_t i = 0; i < s.size(); ++i) if (s[i] == c0 || s[i] == c1) return UriCell::i32(static_cast<uint32_t>(i));
            return UriCell::i32(UINT32_MAX);
        }
        case UriCoreService::MemExtIndexOfAnyExceptSearch: {
            const auto s = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            const auto& sv = get_obj(call_args.at(1).u32(), caller_tok, site_il);
            for (size_t i = 0; i < s.size(); ++i) {
                if (std::find(sv.chars.begin(), sv.chars.end(), s[i]) == sv.chars.end())
                    return UriCell::i32(static_cast<uint32_t>(i));
            }
            return UriCell::i32(UINT32_MAX);
        }
        case UriCoreService::MemExtIndexOfAnyInRange: {
            const auto s = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            const char16_t lo = static_cast<char16_t>(call_args.at(1).u32() & 0xffffu);
            const char16_t hi = static_cast<char16_t>(call_args.at(2).u32() & 0xffffu);
            for (size_t i = 0; i < s.size(); ++i) if (s[i] >= lo && s[i] <= hi) return UriCell::i32(static_cast<uint32_t>(i));
            return UriCell::i32(UINT32_MAX);
        }
        case UriCoreService::MemExtLastIndexOfAnySearch: {
            const auto s = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            const auto& sv = get_obj(call_args.at(1).u32(), caller_tok, site_il);
            for (size_t i = s.size(); i > 0; --i) {
                if (std::find(sv.chars.begin(), sv.chars.end(), s[i - 1]) != sv.chars.end())
                    return UriCell::i32(static_cast<uint32_t>(i - 1));
            }
            return UriCell::i32(UINT32_MAX);
        }
        case UriCoreService::MemExtReplace: {
            const auto sp = get_span_from(call_args.at(0));
            auto s = span_to_u16(sp, caller_tok, site_il);
            const char16_t from = static_cast<char16_t>(call_args.at(1).u32() & 0xffffu);
            const char16_t to = static_cast<char16_t>(call_args.at(2).u32() & 0xffffu);
            for (auto& ch : s) if (ch == from) ch = to;
            write_u16_to_span(sp, s, caller_tok, site_il);
            return UriCell::null_ref();
        }
        case UriCoreService::MemExtSequenceEqual: {
            const auto a = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            const auto b = span_to_u16(get_span_from(call_args.at(1)), caller_tok, site_il);
            return UriCell::i32(a == b ? 1u : 0u);
        }
        case UriCoreService::MemExtOverlaps: {
            const auto a = get_span_from(call_args.at(0));
            const auto b = get_span_from(call_args.at(1));
            if (!a.length || !b.length || a.backing != b.backing || a.id != b.id || a.sub_id != b.sub_id)
                return UriCell::i32(0u);
            const uint64_t a0 = a.offset, a1 = a0 + a.length;
            const uint64_t b0 = b.offset, b1 = b0 + b.length;
            return UriCell::i32((a0 < b1 && b0 < a1) ? 1u : 0u);
        }
        case UriCoreService::SpanCtorPtrLen: {
            const uint32_t base = is_newobj ? 0u : 1u;
            const auto& ptr_cell = call_args.at(base);
            const int32_t len = call_args.at(base + 1).s32();
            if (len < 0) return throw_core_exc("System.ArgumentOutOfRangeException", 0u, 0u);
            UriCell out;
            out.tag = UriCellTag::Span;
            if (len > 0 && ptr_cell.tag == UriCellTag::ByRef) {
                out.span = span_from_ref_len(ptr_cell.ref, static_cast<uint32_t>(len), ext.span_elem_size, ext.span_read_only, caller_tok, site_il);
            } else {
                out.span.elem_size = ext.span_elem_size;
                out.span.read_only = ext.span_read_only;
            }
            if (!is_newobj && call_args.at(0).tag == UriCellTag::ByRef) {
                if (auto* sl = resolve_slot_ref(call_args[0].ref, caller_tok, site_il)) *sl = out;
                return UriCell::null_ref();
            }
            return out;
        }
        case UriCoreService::SpanCopyTo: {
            copy_span_to_span(get_span_from(call_args.at(0)), get_span_from(call_args.at(1)), caller_tok, site_il);
            return UriCell::null_ref();
        }
        case UriCoreService::SpanTryCopyTo: {
            const auto src = get_span_from(call_args.at(0));
            const auto dst = get_span_from(call_args.at(1));
            if (src.length > dst.length) return UriCell::i32(0u);
            copy_span_to_span(src, dst, caller_tok, site_il);
            return UriCell::i32(1u);
        }
        case UriCoreService::SpanSlice1: {
            auto sp = get_span_from(call_args.at(0));
            const int32_t start = call_args.at(1).s32();
            if (start < 0 || static_cast<uint32_t>(start) > sp.length)
                return throw_core_exc("System.ArgumentOutOfRangeException", 0u, 0u);
            const uint32_t adv = static_cast<uint32_t>(start);
            if (sp.backing == UriSpanBacking::StackBytes || sp.backing == UriSpanBacking::RvaBytes)
                sp.offset += adv * sp.elem_size;
            else
                sp.offset += adv;
            sp.length -= adv;
            UriCell out; out.tag = UriCellTag::Span; out.span = sp;
            return out;
        }
        case UriCoreService::SpanSlice2: {
            auto sp = get_span_from(call_args.at(0));
            const int32_t start = call_args.at(1).s32();
            const int32_t len = call_args.at(2).s32();
            if (start < 0 || len < 0 || static_cast<uint64_t>(start) + static_cast<uint64_t>(len) > sp.length)
                return throw_core_exc("System.ArgumentOutOfRangeException", 0u, 0u);
            const uint32_t adv = static_cast<uint32_t>(start);
            if (sp.backing == UriSpanBacking::StackBytes || sp.backing == UriSpanBacking::RvaBytes)
                sp.offset += adv * sp.elem_size;
            else
                sp.offset += adv;
            sp.length = static_cast<uint32_t>(len);
            UriCell out; out.tag = UriCellTag::Span; out.span = sp;
            return out;
        }
        case UriCoreService::SpanClear: {
            const auto sp = get_span_from(call_args.at(0));
            for (uint32_t i = 0; i < sp.length; ++i) {
                const auto r = span_element_ref(sp, i, caller_tok, site_il);
                if (auto* sl = resolve_slot_ref(r, caller_tok, site_il)) *sl = UriCell::null_ref();
                else write_indirect_scalar(r, sp.elem_size, 0, caller_tok, site_il);
            }
            return UriCell::null_ref();
        }
        case UriCoreService::SpanToArray: {
            const auto sp = get_span_from(call_args.at(0));
            UriObj arr;
            if (sp.elem_size == 2 && (sp.backing == UriSpanBacking::String || sp.backing == UriSpanBacking::CharArray ||
                                      sp.backing == UriSpanBacking::StackBytes)) {
                arr.kind = UriObjKind::CharArray;
                const auto s = span_to_u16(sp, caller_tok, site_il);
                arr.chars.assign(s.begin(), s.end());
            } else {
                arr.kind = UriObjKind::ObjArray;
                arr.fields.resize(sp.length);
                for (uint32_t i = 0; i < sp.length; ++i) {
                    const auto r = span_element_ref(sp, i, caller_tok, site_il);
                    if (const auto* sl = resolve_slot_ref(r, caller_tok, site_il)) arr.fields[i] = clone_cell(*sl);
                }
            }
            return UriCell::obj(alloc_obj(std::move(arr), caller_tok, site_il));
        }
        case UriCoreService::SpanGetIsEmpty:
            return UriCell::i32(get_span_from(call_args.at(0)).length == 0 ? 1u : 0u);
        case UriCoreService::SpanGetEmpty: {
            UriCell out; out.tag = UriCellTag::Span;
            out.span.elem_size = ext.span_elem_size; out.span.read_only = ext.span_read_only;
            return out;
        }
        case UriCoreService::SpanGetLength:
            return UriCell::i32(get_span_from(call_args.at(0)).length);
        case UriCoreService::SpanGetItem: {
            const auto sp = get_span_from(call_args.at(0));
            const int32_t idx = call_args.at(1).s32();
            if (idx < 0 || static_cast<uint32_t>(idx) >= sp.length)
                return throw_core_exc("System.IndexOutOfRangeException", 0u, 0u);
            UriCell out;
            out.tag = UriCellTag::ByRef;
            out.ref = span_element_ref(sp, static_cast<uint32_t>(idx), caller_tok, site_il);
            return out;
        }
        case UriCoreService::SpanOpImplicitFromArray: {
            UriCell out;
            out.tag = UriCellTag::Span;
            out.span.elem_size = ext.span_elem_size;
            out.span.read_only = ext.span_read_only;
            if (!call_args.at(0).is_null()) {
                const auto& arr = get_obj(call_args[0].u32(), caller_tok, site_il);
                if (arr.kind == UriObjKind::CharArray) {
                    out.span.backing = UriSpanBacking::CharArray;
                    out.span.length = static_cast<uint32_t>(arr.chars.size());
                    out.span.elem_size = 2;
                } else if (arr.kind == UriObjKind::ByteArray) {
                    out.span.backing = UriSpanBacking::ByteArray;
                    out.span.length = static_cast<uint32_t>(arr.bytes.size());
                    out.span.elem_size = 1;
                } else if (arr.kind == UriObjKind::U16Array) {
                    out.span.backing = UriSpanBacking::U16Array;
                    out.span.length = static_cast<uint32_t>(arr.u16s.size());
                    out.span.elem_size = 2;
                } else {
                    out.span.backing = UriSpanBacking::ObjArray;
                    out.span.length = static_cast<uint32_t>(arr.fields.size());
                    out.span.elem_size = 8;
                }
                out.span.id = call_args[0].u32();
            }
            return out;
        }
        case UriCoreService::SpanOpImplicitToReadOnly: {
            UriCell out;
            out.tag = UriCellTag::Span;
            out.span = get_span_from(call_args.at(0));
            out.span.read_only = true;
            return out;
        }
        case UriCoreService::UInt16ToStringProvider: {
            const uint16_t v = static_cast<uint16_t>(read_indirect_scalar(call_args.at(0).ref, 2, false, caller_tok, site_il));
            const auto s = std::to_string(v);
            return UriCell::str(strings_.create(std::u16string(s.begin(), s.end())));
        }
        case UriCoreService::UInt16TryFormat:
        case UriCoreService::Int32TryFormat:
        case UriCoreService::ByteTryFormat: {
            const auto fmt_str = span_to_u16(get_span_from(call_args.at(3)), caller_tok, site_il);
            const bool hex = (!fmt_str.empty() && (fmt_str[0] == 'x' || fmt_str[0] == 'X'));
            const bool upper = (!fmt_str.empty() && fmt_str[0] == 'X');
            std::string s;
            if (ext.service == UriCoreService::Int32TryFormat) {
                const int32_t v = static_cast<int32_t>(read_indirect_scalar(call_args.at(0).ref, 4, true, caller_tok, site_il));
                if (hex) {
                    char buf[16];
                    std::snprintf(buf, sizeof(buf), upper ? "%X" : "%x", static_cast<unsigned>(v));
                    s = buf;
                } else {
                    s = std::to_string(v);
                }
            } else if (ext.service == UriCoreService::UInt16TryFormat) {
                const uint32_t v = static_cast<uint16_t>(read_indirect_scalar(call_args.at(0).ref, 2, false, caller_tok, site_il));
                if (hex) {
                    char buf[16];
                    std::snprintf(buf, sizeof(buf), upper ? "%X" : "%x", v);
                    s = buf;
                } else {
                    s = std::to_string(v);
                }
            } else {
                const uint32_t v = static_cast<uint8_t>(read_indirect_scalar(call_args.at(0).ref, 1, false, caller_tok, site_il));
                s = std::to_string(v);
            }
            const auto dst = get_span_from(call_args.at(1));
            const bool fits = s.size() <= dst.length;
            if (fits) write_u16_to_span(dst, std::u16string(s.begin(), s.end()), caller_tok, site_il);
            if (call_args.at(2).tag == UriCellTag::ByRef)
                write_indirect_scalar(call_args[2].ref, 4, fits ? static_cast<uint32_t>(s.size()) : 0u, caller_tok, site_il);
            return UriCell::i32(fits ? 1u : 0u);
        }
        case UriCoreService::RuneCtor2: {
            const uint32_t hi = call_args.at(is_newobj ? 0 : 1).u32() & 0xffffu;
            const uint32_t lo = call_args.at(is_newobj ? 1 : 2).u32() & 0xffffu;
            const uint32_t cp = 0x10000u + ((hi - 0xd800u) << 10) + (lo - 0xdc00u);
            if (!is_newobj && call_args.at(0).tag == UriCellTag::ByRef) {
                write_indirect_scalar(call_args[0].ref, 4, cp, caller_tok, site_il);
                return UriCell::null_ref();
            }
            return UriCell::i32(cp);
        }
        case UriCoreService::RuneGetReplacementChar:
            return UriCell::i32(0xfffdu);
        case UriCoreService::RuneGetValue:
            return UriCell::i32(static_cast<uint32_t>(read_indirect_scalar(call_args.at(0).ref, 4, false, caller_tok, site_il)));
        case UriCoreService::RuneTryCreate1: {
            const uint32_t c = call_args.at(0).u32() & 0xffffu;
            const bool ok = !(c >= 0xd800u && c <= 0xdfffu);
            write_indirect_scalar(call_args.at(1).ref, 4, ok ? c : 0u, caller_tok, site_il);
            return UriCell::i32(ok ? 1u : 0u);
        }
        case UriCoreService::RuneTryCreate2: {
            const uint32_t hi = call_args.at(0).u32() & 0xffffu;
            const uint32_t lo = call_args.at(1).u32() & 0xffffu;
            const bool ok = (hi >= 0xd800u && hi <= 0xdbffu && lo >= 0xdc00u && lo <= 0xdfffu);
            const uint32_t cp = ok ? (0x10000u + ((hi - 0xd800u) << 10) + (lo - 0xdc00u)) : 0u;
            write_indirect_scalar(call_args.at(2).ref, 4, cp, caller_tok, site_il);
            return UriCell::i32(ok ? 1u : 0u);
        }
        case UriCoreService::RuneEncodeToUtf8:
        case UriCoreService::RuneTryEncodeToUtf8: {
            const uint32_t cp = static_cast<uint32_t>(read_indirect_scalar(call_args.at(0).ref, 4, false, caller_tok, site_il));
            uint8_t tmp[4]{};
            uint32_t n = 0;
            if (cp < 0x80u) { tmp[0] = static_cast<uint8_t>(cp); n = 1; }
            else if (cp < 0x800u) { tmp[0] = static_cast<uint8_t>(0xc0u | (cp >> 6)); tmp[1] = static_cast<uint8_t>(0x80u | (cp & 0x3fu)); n = 2; }
            else if (cp < 0x10000u) { tmp[0] = static_cast<uint8_t>(0xe0u | (cp >> 12)); tmp[1] = static_cast<uint8_t>(0x80u | ((cp >> 6) & 0x3fu)); tmp[2] = static_cast<uint8_t>(0x80u | (cp & 0x3fu)); n = 3; }
            else { tmp[0] = static_cast<uint8_t>(0xf0u | (cp >> 18)); tmp[1] = static_cast<uint8_t>(0x80u | ((cp >> 12) & 0x3fu)); tmp[2] = static_cast<uint8_t>(0x80u | ((cp >> 6) & 0x3fu)); tmp[3] = static_cast<uint8_t>(0x80u | (cp & 0x3fu)); n = 4; }
            const auto dst = get_span_from(call_args.at(1));
            const bool fits = n <= dst.length;
            if (fits) write_bytes_to_span(dst, tmp, n, caller_tok, site_il);
            if (ext.service == UriCoreService::RuneTryEncodeToUtf8) {
                write_indirect_scalar(call_args.at(2).ref, 4, fits ? n : 0u, caller_tok, site_il);
                return UriCell::i32(fits ? 1u : 0u);
            }
            if (!fits) return throw_core_exc("System.ArgumentException", 0u, 0u);
            return UriCell::i32(n);
        }
        case UriCoreService::RuneDecodeFromUtf16: {
            const auto s = span_to_u16(get_span_from(call_args.at(0)), caller_tok, site_il);
            if (s.empty()) {
                write_indirect_scalar(call_args.at(1).ref, 4, 0xfffdu, caller_tok, site_il);
                write_indirect_scalar(call_args.at(2).ref, 4, 0u, caller_tok, site_il);
                return UriCell::i32(2u); // NeedMoreData
            }
            const uint32_t c0 = s[0];
            if (c0 < 0xd800u || c0 > 0xdfffu) {
                write_indirect_scalar(call_args.at(1).ref, 4, c0, caller_tok, site_il);
                write_indirect_scalar(call_args.at(2).ref, 4, 1u, caller_tok, site_il);
                return UriCell::i32(0u); // Done
            }
            if (c0 <= 0xdbffu) {
                if (s.size() < 2) {
                    write_indirect_scalar(call_args.at(1).ref, 4, 0xfffdu, caller_tok, site_il);
                    write_indirect_scalar(call_args.at(2).ref, 4, 1u, caller_tok, site_il);
                    return UriCell::i32(2u);
                }
                const uint32_t c1 = s[1];
                if (c1 >= 0xdc00u && c1 <= 0xdfffu) {
                    const uint32_t cp = 0x10000u + ((c0 - 0xd800u) << 10) + (c1 - 0xdc00u);
                    write_indirect_scalar(call_args.at(1).ref, 4, cp, caller_tok, site_il);
                    write_indirect_scalar(call_args.at(2).ref, 4, 2u, caller_tok, site_il);
                    return UriCell::i32(0u);
                }
            }
            write_indirect_scalar(call_args.at(1).ref, 4, 0xfffdu, caller_tok, site_il);
            write_indirect_scalar(call_args.at(2).ref, 4, 1u, caller_tok, site_il);
            return UriCell::i32(3u); // InvalidData
        }
        case UriCoreService::RuneDecodeFromUtf8: {
            const auto b = span_to_bytes(get_span_from(call_args.at(0)), caller_tok, site_il);
            if (b.empty()) {
                write_indirect_scalar(call_args.at(1).ref, 4, 0xfffdu, caller_tok, site_il);
                write_indirect_scalar(call_args.at(2).ref, 4, 0u, caller_tok, site_il);
                return UriCell::i32(2u);
            }
            const uint8_t b0 = b[0];
            uint32_t cp = 0xfffdu, used = 1, status = 3;
            if (b0 < 0x80u) { cp = b0; used = 1; status = 0; }
            else if ((b0 & 0xe0u) == 0xc0u && b0 >= 0xc2u) {
                if (b.size() < 2) { status = 2; }
                else if ((b[1] & 0xc0u) == 0x80u) { cp = ((uint32_t{b0 & 0x1fu}) << 6) | (b[1] & 0x3fu); used = 2; status = 0; }
            } else if ((b0 & 0xf0u) == 0xe0u) {
                if (b.size() < 3) { status = 2; }
                else if ((b[1] & 0xc0u) == 0x80u && (b[2] & 0xc0u) == 0x80u) {
                    cp = ((uint32_t{b0 & 0x0fu}) << 12) | ((uint32_t{b[1] & 0x3fu}) << 6) | (b[2] & 0x3fu);
                    if (cp >= 0x800u && !(cp >= 0xd800u && cp <= 0xdfffu)) { used = 3; status = 0; }
                }
            } else if ((b0 & 0xf8u) == 0xf0u && b0 <= 0xf4u) {
                if (b.size() < 4) { status = 2; }
                else if ((b[1] & 0xc0u) == 0x80u && (b[2] & 0xc0u) == 0x80u && (b[3] & 0xc0u) == 0x80u) {
                    cp = ((uint32_t{b0 & 0x07u}) << 18) | ((uint32_t{b[1] & 0x3fu}) << 12) |
                         ((uint32_t{b[2] & 0x3fu}) << 6) | (b[3] & 0x3fu);
                    if (cp >= 0x10000u && cp <= 0x10ffffu) { used = 4; status = 0; }
                }
            }
            write_indirect_scalar(call_args.at(1).ref, 4, cp, caller_tok, site_il);
            write_indirect_scalar(call_args.at(2).ref, 4, used, caller_tok, site_il);
            return UriCell::i32(status);
        }
        case UriCoreService::ValueTupleCtor2: {
            const uint32_t base = is_newobj ? 0u : 1u;
            auto sc = make_struct_cell(0x1b00000cu);
            sc.struct_val->fields[0] = clone_cell(call_args.at(base));
            sc.struct_val->fields[1] = clone_cell(call_args.at(base + 1));
            if (!is_newobj && call_args.at(0).tag == UriCellTag::ByRef) {
                if (auto* sl = resolve_slot_ref(call_args[0].ref, caller_tok, site_il)) *sl = sc;
                return UriCell::null_ref();
            }
            return sc;
        }
        default:
            vm_error(5, caller_tok, site_il, "unimplemented CoreLib service in System.Private.Uri");
        }
    }

    UriCell run_method(uint32_t method_token, std::vector<UriCell> args) {
        if (frames_.size() >= depth_limit_) vm_error(7, method_token, 0, "URI execution depth limit");
        const auto mit = methods_.find(method_token);
        if (mit == methods_.end()) vm_error(3, method_token, 0, "unverified System.Private.Uri method");
        const auto& vm = mit->second;

        const uint32_t fidx = static_cast<uint32_t>(frames_.size());
        frames_.emplace_back();
        Frame& frame = frames_.back();
        frame.frame_idx = fidx;
        frame.vm = &vm;
        frame.args = std::move(args);
        frame.locals.resize(vm.local_count);
        for (size_t i = 0; i < vm.local_struct_types.size(); ++i) {
            if (vm.local_struct_types[i]) frame.locals[i] = make_struct_cell(vm.local_struct_types[i]);
        }

        struct FrameGuard {
            std::deque<Frame>& q;
            ~FrameGuard() { q.pop_back(); }
        } guard{frames_};

        const auto& code = vm.code;
        const auto& handlers = vm.handlers;
        const uint32_t mtok = vm.method->token;
        uint32_t pc = 0;

        auto pop = [&](uint32_t il) -> UriCell {
            if (frame.stack.empty()) vm_error(3, mtok, il, "URI IL stack underflow");
            UriCell c = std::move(frame.stack.back());
            frame.stack.pop_back();
            return c;
        };

        auto truthy = [&](const UriCell& c) -> bool {
            if (c.tag == UriCellTag::Null) return false;
            if (c.tag == UriCellTag::ByRef) return c.ref.kind != UriRefKind::Null;
            return c.bits != 0;
        };

        auto compare_cells = [&](const UriCell& a, const UriCell& b, uint32_t cmp_op, uint32_t il) -> bool {
            if (a.tag == UriCellTag::ByRef && b.tag == UriCellTag::ByRef) {
                const bool same = a.ref.kind == b.ref.kind && a.ref.id == b.ref.id && a.ref.sub_id == b.ref.sub_id;
                if (cmp_op == 0) return same && a.ref.index == b.ref.index;
                if (cmp_op == 5) return !(same && a.ref.index == b.ref.index);
                if (!same) vm_error(3, mtok, il, "comparing disjoint pointers");
                const int64_t x = a.ref.index, y = b.ref.index;
                if (cmp_op == 1 || cmp_op == 6) return x >= y;
                if (cmp_op == 2 || cmp_op == 7) return x > y;
                if (cmp_op == 3 || cmp_op == 8) return x <= y;
                return x < y;
            }
            if ((a.tag == UriCellTag::Null || a.tag == UriCellTag::Obj || a.tag == UriCellTag::String ||
                 a.tag == UriCellTag::ByRef || a.tag == UriCellTag::TypeHandle) &&
                (b.tag == UriCellTag::Null || b.tag == UriCellTag::Obj || b.tag == UriCellTag::String ||
                 b.tag == UriCellTag::ByRef || b.tag == UriCellTag::TypeHandle)) {
                const bool eq = (a.is_null() && b.is_null()) ||
                                (a.tag == b.tag && a.bits == b.bits);
                if (cmp_op == 0) return eq;
                if (cmp_op == 5 || cmp_op == 7) return !eq;
                return false;
            }
            const bool wide = (a.tag == UriCellTag::I64 || b.tag == UriCellTag::I64);
            if (wide) {
                const int64_t sa = static_cast<int64_t>(a.bits), sb = static_cast<int64_t>(b.bits);
                const uint64_t ua = a.bits, ub = b.bits;
                switch (cmp_op) {
                case 0: return ua == ub;
                case 1: return sa >= sb;
                case 2: return sa > sb;
                case 3: return sa <= sb;
                case 4: return sa < sb;
                case 5: return ua != ub;
                case 6: return ua >= ub;
                case 7: return ua > ub;
                case 8: return ua <= ub;
                default: return ua < ub;
                }
            }
            const int32_t sa = a.s32(), sb = b.s32();
            const uint32_t ua = a.u32(), ub = b.u32();
            switch (cmp_op) {
            case 0: return ua == ub;
            case 1: return sa >= sb;
            case 2: return sa > sb;
            case 3: return sa <= sb;
            case 4: return sa < sb;
            case 5: return ua != ub;
            case 6: return ua >= ub;
            case 7: return ua > ub;
            case 8: return ua <= ub;
            default: return ua < ub;
            }
        };

        auto dispatch_fault = [&](ActiveFault& fault, uint32_t fault_pc, size_t start_idx) -> bool {
            // Find innermost enclosing handler >= start_idx (finally or matching catch)
            for (size_t i = start_idx; i < handlers.size(); ++i) {
                const auto& h = handlers[i];
                if (fault_pc < h.begin || fault_pc >= h.end) continue;
                if (!h.catch_type) {
                    // finally
                    frame.stack.clear();
                    frame.pending.push_back(PendingTransfer{true, 0, std::move(fault), h.handler_end, i + 1});
                    pc = h.handler;
                    return true;
                }
                if (catch_matches(h.catch_type, fault.type)) {
                    frame.stack.clear();
                    frame.stack.push_back(UriCell::obj(fault.obj_id));
                    frame.active_catches.push_back({h.handler_end, std::move(fault)});
                    pc = h.handler;
                    return true;
                }
            }
            return false;
        };

        auto dispatch_leave = [&](uint32_t origin_pc, uint32_t target_pc, size_t start_idx) {
            frame.stack.clear();
            for (size_t i = start_idx; i < handlers.size(); ++i) {
                const auto& h = handlers[i];
                if (h.catch_type) continue;
                if (origin_pc >= h.begin && origin_pc < h.end &&
                    !(target_pc >= h.begin && target_pc < h.end)) {
                    frame.pending.push_back(PendingTransfer{false, target_pc, {}, h.handler_end, i + 1});
                    pc = h.handler;
                    return;
                }
            }
            pc = target_pc;
        };

        while (pc < code.size()) {
            const uint32_t cur_pc = pc;
            const auto& ins = code[pc++];
            if (!budget_) vm_error(7, mtok, ins.il, "URI instruction budget exceeded");
            --budget_;

            // Clean up exited catch scopes
            while (!frame.active_catches.empty() && cur_pc >= frame.active_catches.back().first) {
                frame.active_catches.pop_back();
            }

            const uint32_t op = ins.op;
            try {
                switch (op) {
                case 0x00: break;
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0xfe09:
                    frame.stack.push_back(clone_cell(frame.args.at(ins.operand)));
                    break;
                case 0x0f: case 0xfe0a: {
                    UriCell r; r.tag = UriCellTag::ByRef;
                    r.ref.kind = UriRefKind::FrameArg; r.ref.id = fidx; r.ref.index = ins.operand;
                    frame.stack.push_back(std::move(r));
                    break;
                }
                case 0x10: case 0xfe0b:
                    frame.args.at(ins.operand) = clone_cell(pop(ins.il));
                    break;
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0xfe0c:
                    frame.stack.push_back(clone_cell(frame.locals.at(ins.operand)));
                    break;
                case 0x12: case 0xfe0d: {
                    UriCell r; r.tag = UriCellTag::ByRef;
                    r.ref.kind = UriRefKind::FrameLocal; r.ref.id = fidx; r.ref.index = ins.operand;
                    frame.stack.push_back(std::move(r));
                    break;
                }
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: case 0xfe0e:
                    frame.locals.at(ins.operand) = clone_cell(pop(ins.il));
                    break;
                case 0x14:
                    frame.stack.push_back(UriCell::null_ref());
                    break;
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
                case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
                case 0x1f: case 0x20:
                    frame.stack.push_back(UriCell::i32(ins.operand));
                    break;
                case 0x21:
                    frame.stack.push_back(UriCell::i64(ins.wide));
                    break;
                case 0x25: {
                    if (frame.stack.empty()) vm_error(3, mtok, ins.il, "dup underflow");
                    frame.stack.push_back(clone_cell(frame.stack.back()));
                    break;
                }
                case 0x26:
                    (void)pop(ins.il);
                    break;
                case 0x2a:
                    return vm.returns_void ? UriCell::null_ref() : clone_cell(pop(ins.il));
                case 0x2b: case 0x38:
                    pc = ins.target;
                    break;
                case 0x2c: case 0x39:
                    if (!truthy(pop(ins.il))) pc = ins.target;
                    break;
                case 0x2d: case 0x3a:
                    if (truthy(pop(ins.il))) pc = ins.target;
                    break;
                case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32:
                case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: {
                    const auto b = pop(ins.il);
                    const auto a = pop(ins.il);
                    if (compare_cells(a, b, op - 0x2eu, ins.il)) pc = ins.target;
                    break;
                }
                case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f:
                case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: {
                    const auto b = pop(ins.il);
                    const auto a = pop(ins.il);
                    if (compare_cells(a, b, op - 0x3bu, ins.il)) pc = ins.target;
                    break;
                }
                case 0x45: {
                    const uint32_t idx = pop(ins.il).u32();
                    if (idx < ins.targets.size()) pc = ins.targets[idx];
                    break;
                }
                case 0xfe01: { // ceq
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    frame.stack.push_back(UriCell::i32(compare_cells(a, b, 0, ins.il) ? 1u : 0u));
                    break;
                }
                case 0xfe02: { // cgt
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    frame.stack.push_back(UriCell::i32(compare_cells(a, b, 2, ins.il) ? 1u : 0u));
                    break;
                }
                case 0xfe03: { // cgt.un
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    frame.stack.push_back(UriCell::i32(compare_cells(a, b, 7, ins.il) ? 1u : 0u));
                    break;
                }
                case 0xfe04: { // clt
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    frame.stack.push_back(UriCell::i32(compare_cells(a, b, 4, ins.il) ? 1u : 0u));
                    break;
                }
                case 0xfe05: { // clt.un
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    frame.stack.push_back(UriCell::i32(compare_cells(a, b, 9, ins.il) ? 1u : 0u));
                    break;
                }
                case 0xd6: { // add.ovf
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    const int64_t sum = int64_t{a.s32()} + int64_t{b.s32()};
                    if (sum < INT32_MIN || sum > INT32_MAX) {
                        emit_audit(&graph_.uri_image(), mtok, ins.il, 0u,
                                   &graph_.uri_image(), mtok, vm.method->type.c_str(), vm.method->name.c_str(), "throw");
                        const uint32_t eid = new_exception("System.OverflowException", 0u, 0u, mtok, ins.il);
                        throw ActiveFault{eid, "System.OverflowException", 0u, 0u, &graph_.uri_image(), mtok, ins.il};
                    }
                    frame.stack.push_back(UriCell::i32(static_cast<uint32_t>(static_cast<int32_t>(sum))));
                    break;
                }
                case 0xfe1c: { // sizeof T (char / !!0 in IPv4AddressHelper -> 2)
                    frame.stack.push_back(UriCell::i32(2u));
                    break;
                }
                case 0x58: { // add
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::ByRef) {
                        UriCell out = a; out.ref.index += static_cast<int64_t>(b.bits);
                        frame.stack.push_back(std::move(out));
                    } else if (b.tag == UriCellTag::ByRef) {
                        UriCell out = b; out.ref.index += static_cast<int64_t>(a.bits);
                        frame.stack.push_back(std::move(out));
                    } else if (a.tag == UriCellTag::I64 || b.tag == UriCellTag::I64) {
                        frame.stack.push_back(UriCell::i64(a.bits + b.bits));
                    } else {
                        frame.stack.push_back(UriCell::i32(a.u32() + b.u32()));
                    }
                    break;
                }
                case 0x59: { // sub
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::ByRef && b.tag == UriCellTag::ByRef) {
                        if (a.ref.kind != b.ref.kind || a.ref.id != b.ref.id || a.ref.sub_id != b.ref.sub_id)
                            vm_error(3, mtok, ins.il, "subtracting disjoint pointers");
                        frame.stack.push_back(UriCell::i64(static_cast<uint64_t>(a.ref.index - b.ref.index)));
                    } else if (a.tag == UriCellTag::ByRef) {
                        UriCell out = a; out.ref.index -= static_cast<int64_t>(b.bits);
                        frame.stack.push_back(std::move(out));
                    } else if (a.tag == UriCellTag::I64 || b.tag == UriCellTag::I64) {
                        frame.stack.push_back(UriCell::i64(a.bits - b.bits));
                    } else {
                        frame.stack.push_back(UriCell::i32(a.u32() - b.u32()));
                    }
                    break;
                }
                case 0x5a: { // mul
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::I64 || b.tag == UriCellTag::I64)
                        frame.stack.push_back(UriCell::i64(a.bits * b.bits));
                    else
                        frame.stack.push_back(UriCell::i32(a.u32() * b.u32()));
                    break;
                }
                case 0x5b: { // div
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::I64 || b.tag == UriCellTag::I64) {
                        const int64_t d = static_cast<int64_t>(b.bits);
                        if (!d) vm_error(6, mtok, ins.il, "System.DivideByZeroException");
                        frame.stack.push_back(UriCell::i64(static_cast<uint64_t>(static_cast<int64_t>(a.bits) / d)));
                    } else {
                        const int32_t d = b.s32();
                        if (!d) vm_error(6, mtok, ins.il, "System.DivideByZeroException");
                        frame.stack.push_back(UriCell::i32(static_cast<uint32_t>(a.s32() / d)));
                    }
                    break;
                }
                case 0x5c: { // div.un
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::I64 || b.tag == UriCellTag::I64) {
                        if (!b.bits) vm_error(6, mtok, ins.il, "System.DivideByZeroException");
                        frame.stack.push_back(UriCell::i64(a.bits / b.bits));
                    } else {
                        if (!b.u32()) vm_error(6, mtok, ins.il, "System.DivideByZeroException");
                        frame.stack.push_back(UriCell::i32(a.u32() / b.u32()));
                    }
                    break;
                }
                case 0x5d: { // rem
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::I64 || b.tag == UriCellTag::I64) {
                        const int64_t d = static_cast<int64_t>(b.bits);
                        if (!d) vm_error(6, mtok, ins.il, "System.DivideByZeroException");
                        frame.stack.push_back(UriCell::i64(static_cast<uint64_t>(static_cast<int64_t>(a.bits) % d)));
                    } else {
                        const int32_t d = b.s32();
                        if (!d) vm_error(6, mtok, ins.il, "System.DivideByZeroException");
                        frame.stack.push_back(UriCell::i32(static_cast<uint32_t>(a.s32() % d)));
                    }
                    break;
                }
                case 0x5e: { // rem.un
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::I64 || b.tag == UriCellTag::I64) {
                        if (!b.bits) vm_error(6, mtok, ins.il, "System.DivideByZeroException");
                        frame.stack.push_back(UriCell::i64(a.bits % b.bits));
                    } else {
                        if (!b.u32()) vm_error(6, mtok, ins.il, "System.DivideByZeroException");
                        frame.stack.push_back(UriCell::i32(a.u32() % b.u32()));
                    }
                    break;
                }
                case 0x5f: { // and
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::I64 || b.tag == UriCellTag::I64) frame.stack.push_back(UriCell::i64(a.bits & b.bits));
                    else frame.stack.push_back(UriCell::i32(a.u32() & b.u32()));
                    break;
                }
                case 0x60: { // or
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::I64 || b.tag == UriCellTag::I64) frame.stack.push_back(UriCell::i64(a.bits | b.bits));
                    else frame.stack.push_back(UriCell::i32(a.u32() | b.u32()));
                    break;
                }
                case 0x61: { // xor
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::I64 || b.tag == UriCellTag::I64) frame.stack.push_back(UriCell::i64(a.bits ^ b.bits));
                    else frame.stack.push_back(UriCell::i32(a.u32() ^ b.u32()));
                    break;
                }
                case 0x62: { // shl
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::I64) frame.stack.push_back(UriCell::i64(a.bits << (b.u32() & 63u)));
                    else frame.stack.push_back(UriCell::i32(a.u32() << (b.u32() & 31u)));
                    break;
                }
                case 0x63: { // shr
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::I64) frame.stack.push_back(UriCell::i64(static_cast<uint64_t>(static_cast<int64_t>(a.bits) >> (b.u32() & 63u))));
                    else frame.stack.push_back(UriCell::i32(static_cast<uint32_t>(a.s32() >> (b.u32() & 31u))));
                    break;
                }
                case 0x64: { // shr.un
                    const auto b = pop(ins.il); const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::I64) frame.stack.push_back(UriCell::i64(a.bits >> (b.u32() & 63u)));
                    else frame.stack.push_back(UriCell::i32(a.u32() >> (b.u32() & 31u)));
                    break;
                }
                case 0x65: { // neg
                    const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::I64) frame.stack.push_back(UriCell::i64(0u - a.bits));
                    else frame.stack.push_back(UriCell::i32(0u - a.u32()));
                    break;
                }
                case 0x66: { // not
                    const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::I64) frame.stack.push_back(UriCell::i64(~a.bits));
                    else frame.stack.push_back(UriCell::i32(~a.u32()));
                    break;
                }
                case 0x67: frame.stack.push_back(UriCell::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(pop(ins.il).bits))))); break;
                case 0x68: frame.stack.push_back(UriCell::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(pop(ins.il).bits))))); break;
                case 0x69: frame.stack.push_back(UriCell::i32(pop(ins.il).u32())); break;
                case 0x6a: {
                    const auto a = pop(ins.il);
                    frame.stack.push_back(UriCell::i64(a.tag == UriCellTag::I64 ? a.bits : static_cast<uint64_t>(static_cast<int64_t>(a.s32()))));
                    break;
                }
                case 0x6d: frame.stack.push_back(UriCell::i32(pop(ins.il).u32())); break; // conv.u4
                case 0x6e: { // conv.u8
                    const auto a = pop(ins.il);
                    frame.stack.push_back(UriCell::i64(a.tag == UriCellTag::I64 ? a.bits : uint64_t{a.u32()}));
                    break;
                }
                case 0xd1: frame.stack.push_back(UriCell::i32(pop(ins.il).u32() & 0xffffu)); break; // conv.u2
                case 0xd2: frame.stack.push_back(UriCell::i32(pop(ins.il).u32() & 0xffu)); break; // conv.u1
                case 0xd3: { // conv.i
                    const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::ByRef || a.tag == UriCellTag::Null) frame.stack.push_back(a);
                    else frame.stack.push_back(UriCell::i64(a.tag == UriCellTag::I64 ? a.bits : static_cast<uint64_t>(static_cast<int64_t>(a.s32()))));
                    break;
                }
                case 0xe0: { // conv.u
                    const auto a = pop(ins.il);
                    if (a.tag == UriCellTag::ByRef || a.tag == UriCellTag::Null) frame.stack.push_back(a);
                    else frame.stack.push_back(UriCell::i64(a.tag == UriCellTag::I64 ? a.bits : uint64_t{a.u32()}));
                    break;
                }
                case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x4d: {
                    const auto addr = pop(ins.il);
                    if (addr.tag != UriCellTag::ByRef) vm_error(3, mtok, ins.il, "ldind requires ByRef");
                    const uint8_t w = (op == 0x46 || op == 0x47) ? 1 : ((op == 0x48 || op == 0x49) ? 2 : ((op == 0x4a || op == 0x4b) ? 4 : 8));
                    const bool sx = (op == 0x46 || op == 0x48 || op == 0x4a || op == 0x4c || op == 0x4d);
                    const uint64_t v = read_indirect_scalar(addr.ref, w, sx, mtok, ins.il);
                    frame.stack.push_back(w == 8 ? UriCell::i64(v) : UriCell::i32(static_cast<uint32_t>(v)));
                    break;
                }
                case 0x50: { // ldind.ref
                    const auto addr = pop(ins.il);
                    if (addr.tag != UriCellTag::ByRef) vm_error(3, mtok, ins.il, "ldind.ref requires ByRef");
                    auto* sl = resolve_slot_ref(addr.ref, mtok, ins.il);
                    if (!sl) vm_error(3, mtok, ins.il, "invalid ldind.ref target");
                    frame.stack.push_back(clone_cell(*sl));
                    break;
                }
                case 0x51: { // stind.ref
                    const auto val = pop(ins.il);
                    const auto addr = pop(ins.il);
                    if (addr.tag != UriCellTag::ByRef) vm_error(3, mtok, ins.il, "stind.ref requires ByRef");
                    auto* sl = resolve_slot_ref(addr.ref, mtok, ins.il);
                    if (!sl) vm_error(3, mtok, ins.il, "invalid stind.ref target");
                    *sl = clone_cell(val);
                    break;
                }
                case 0x52: case 0x53: case 0x54: case 0x55: {
                    const auto val = pop(ins.il);
                    const auto addr = pop(ins.il);
                    if (addr.tag != UriCellTag::ByRef) vm_error(3, mtok, ins.il, "stind requires ByRef");
                    const uint8_t w = op == 0x52 ? 1 : (op == 0x53 ? 2 : (op == 0x54 ? 4 : 8));
                    write_indirect_scalar(addr.ref, w, val.bits, mtok, ins.il);
                    break;
                }
                case 0x71: { // ldobj
                    const auto addr = pop(ins.il);
                    if (addr.tag != UriCellTag::ByRef) vm_error(3, mtok, ins.il, "ldobj requires ByRef");
                    if (auto* sl = resolve_slot_ref(addr.ref, mtok, ins.il)) {
                        frame.stack.push_back(clone_cell(*sl));
                    } else {
                        const uint64_t v = read_indirect_scalar(addr.ref, addr.ref.elem_size, false, mtok, ins.il);
                        frame.stack.push_back(UriCell::i32(static_cast<uint32_t>(v)));
                    }
                    break;
                }
                case 0x81: { // stobj
                    const auto val = pop(ins.il);
                    const auto addr = pop(ins.il);
                    if (addr.tag != UriCellTag::ByRef) vm_error(3, mtok, ins.il, "stobj requires ByRef");
                    if (auto* sl = resolve_slot_ref(addr.ref, mtok, ins.il)) {
                        *sl = clone_cell(val);
                    } else {
                        write_indirect_scalar(addr.ref, addr.ref.elem_size, val.bits, mtok, ins.il);
                    }
                    break;
                }
                case 0xfe15: { // initobj
                    const auto addr = pop(ins.il);
                    if (addr.tag != UriCellTag::ByRef) vm_error(3, mtok, ins.il, "initobj requires ByRef");
                    auto* sl = resolve_slot_ref(addr.ref, mtok, ins.il);
                    if (!sl) vm_error(3, mtok, ins.il, "invalid initobj target");
                    const uint32_t ttok = ins.operand;
                    if ((ttok >> 24) == 2 && types_.count(ttok) && types_.at(ttok).is_value_type && !types_.at(ttok).is_enum) {
                        *sl = make_struct_cell(ttok);
                    } else if ((ttok >> 24) == 0x1b) {
                        const uint32_t trid = ttok & 0xffffffu;
                        const auto tsb = graph_.uri_module().tables.blob(graph_.uri_module().tables.get(0x1b, trid, 0));
                        const uint8_t* td = graph_.uri_image().bytes.data() + tsb.offset;
                        if (tsb.size >= 4 && td[0] == 0x15u) {
                            size_t q = 2; uint32_t coded = 0;
                            if (uri_sig_detail::read_comp(td, tsb.size, q, coded)) {
                                const uint32_t btok = uri_sig_detail::decode_type_def_or_ref(coded);
                                if ((btok >> 24) == 2 && types_.count(btok)) {
                                    *sl = make_struct_cell(btok);
                                    break;
                                }
                                if ((btok >> 24) == 1) {
                                    const uint32_t brid = btok & 0xffffffu;
                                    const auto nm = graph_.uri_module().tables.string(graph_.uri_module().tables.get(1, brid, 1));
                                    if (nm == "Span`1" || nm == "ReadOnlySpan`1") {
                                        uint32_t argc = 0;
                                        uint8_t es = 2;
                                        if (uri_sig_detail::read_comp(td, tsb.size, q, argc) && q < tsb.size) {
                                            const uint8_t et = td[q];
                                            if (et == 0x04u || et == 0x05u) es = 1;
                                            else if (et == 0x03u || et == 0x06u || et == 0x07u) es = 2;
                                            else if (et == 0x08u || et == 0x09u) es = 4;
                                            else es = 8;
                                        }
                                        UriCell sc; sc.tag = UriCellTag::Span;
                                        sc.span.elem_size = es;
                                        sc.span.read_only = (nm == "ReadOnlySpan`1");
                                        *sl = sc;
                                        break;
                                    }
                                }
                            }
                        }
                        *sl = UriCell::null_ref();
                    } else {
                        *sl = UriCell::null_ref();
                    }
                    break;
                }
                case 0x72: { // ldstr
                    const auto& text = user_strings_.at(ins.operand);
                    frame.stack.push_back(UriCell::str(strings_.symbol(text)));
                    break;
                }
                case 0x74: { // castclass
                    const auto obj = pop(ins.il);
                    if (!obj.is_null()) {
                        if (obj.tag == UriCellTag::Obj) {
                            const auto& o = get_obj(obj.u32(), mtok, ins.il);
                            if (!is_subtype(o.type_def, ins.operand)) {
                                emit_audit(&graph_.uri_image(), mtok, ins.il, 0u,
                                           &graph_.uri_image(), mtok, vm.method->type.c_str(), vm.method->name.c_str(), "throw");
                                const uint32_t eid = new_exception("System.InvalidCastException", 0u, 0u, mtok, ins.il);
                                throw ActiveFault{eid, "System.InvalidCastException", 0u, 0u, &graph_.uri_image(), mtok, ins.il};
                            }
                        }
                    }
                    frame.stack.push_back(obj);
                    break;
                }
                case 0x75: { // isinst
                    const auto obj = pop(ins.il);
                    if (obj.is_null()) {
                        frame.stack.push_back(UriCell::null_ref());
                    } else if (ins.operand == string_ref_) {
                        frame.stack.push_back(obj.tag == UriCellTag::String ? obj : UriCell::null_ref());
                    } else if ((ins.operand >> 24) == 2) {
                        if (obj.tag == UriCellTag::Obj && is_subtype(get_obj(obj.u32(), mtok, ins.il).type_def, ins.operand))
                            frame.stack.push_back(obj);
                        else
                            frame.stack.push_back(UriCell::null_ref());
                    } else {
                        frame.stack.push_back(UriCell::null_ref());
                    }
                    break;
                }
                case 0x7b: case 0x7c: { // ldfld / ldflda
                    const auto recv = pop(ins.il);
                    uint32_t slot_idx = 0;
                    bool is_i64 = false;
                    if ((ins.operand >> 24) == 4) {
                        const auto& fi = fields_.at(ins.operand);
                        slot_idx = fi.slot;
                        is_i64 = fi.is_i64;
                    } else {
                        const auto& ext = externals_.at(ins.operand);
                        if (ext.local_type_def == 0x1b00000cu) slot_idx = ext.target_token;
                        else {
                            const auto& fi = fields_.at(ext.target_token);
                            slot_idx = fi.slot;
                            is_i64 = fi.is_i64;
                        }
                    }
                    if (recv.tag == UriCellTag::Obj) {
                        if (!recv.bits) {
                            emit_audit(&graph_.uri_image(), mtok, ins.il, 0u,
                                       &graph_.uri_image(), mtok, vm.method->type.c_str(), vm.method->name.c_str(), "throw");
                            const uint32_t eid = new_exception("System.NullReferenceException", 0u, 0u, mtok, ins.il);
                            throw ActiveFault{eid, "System.NullReferenceException", 0u, 0u, &graph_.uri_image(), mtok, ins.il};
                        }
                        if (op == 0x7c) {
                            UriCell r; r.tag = UriCellTag::ByRef;
                            r.ref.kind = UriRefKind::ObjField; r.ref.id = recv.u32(); r.ref.index = slot_idx;
                            frame.stack.push_back(std::move(r));
                        } else {
                            auto val = clone_cell(get_obj(recv.u32(), mtok, ins.il).fields.at(slot_idx));
                            if (val.tag == UriCellTag::Null && is_i64) val = UriCell::i64(0);
                            frame.stack.push_back(std::move(val));
                        }
                    } else if (recv.tag == UriCellTag::ByRef) {
                        auto* sl = resolve_slot_ref(recv.ref, mtok, ins.il);
                        if (!sl || sl->tag != UriCellTag::Struct || !sl->struct_val)
                            vm_error(3, mtok, ins.il, "invalid struct ByRef field access");
                        if (op == 0x7c) {
                            UriCell r; r.tag = UriCellTag::ByRef;
                            r.ref.kind = UriRefKind::StructField; r.ref.struct_owner = sl->struct_val; r.ref.index = slot_idx;
                            frame.stack.push_back(std::move(r));
                        } else {
                            auto val = clone_cell(sl->struct_val->fields.at(slot_idx));
                            if (val.tag == UriCellTag::Null && is_i64) val = UriCell::i64(0);
                            frame.stack.push_back(std::move(val));
                        }
                    } else if (recv.tag == UriCellTag::Struct && recv.struct_val) {
                        if (op == 0x7c) vm_error(3, mtok, ins.il, "ldflda on value struct");
                        frame.stack.push_back(clone_cell(recv.struct_val->fields.at(slot_idx)));
                    } else {
                        emit_audit(&graph_.uri_image(), mtok, ins.il, 0u,
                                   &graph_.uri_image(), mtok, vm.method->type.c_str(), vm.method->name.c_str(), "throw");
                        const uint32_t eid = new_exception("System.NullReferenceException", 0u, 0u, mtok, ins.il);
                        throw ActiveFault{eid, "System.NullReferenceException", 0u, 0u, &graph_.uri_image(), mtok, ins.il};
                    }
                    break;
                }
                case 0x7d: { // stfld
                    const auto val = pop(ins.il);
                    const auto recv = pop(ins.il);
                    uint32_t slot_idx = 0;
                    if ((ins.operand >> 24) == 4) slot_idx = fields_.at(ins.operand).slot;
                    else {
                        const auto& ext = externals_.at(ins.operand);
                        slot_idx = ext.local_type_def == 0x1b00000cu ? ext.target_token : fields_.at(ext.target_token).slot;
                    }
                    if (recv.tag == UriCellTag::Obj && recv.bits) {
                        get_obj(recv.u32(), mtok, ins.il).fields.at(slot_idx) = clone_cell(val);
                    } else if (recv.tag == UriCellTag::ByRef) {
                        auto* sl = resolve_slot_ref(recv.ref, mtok, ins.il);
                        if (!sl || sl->tag != UriCellTag::Struct || !sl->struct_val)
                            vm_error(3, mtok, ins.il, "invalid struct ByRef stfld");
                        sl->struct_val->fields.at(slot_idx) = clone_cell(val);
                    } else {
                        emit_audit(&graph_.uri_image(), mtok, ins.il, 0u,
                                   &graph_.uri_image(), mtok, vm.method->type.c_str(), vm.method->name.c_str(), "throw");
                        const uint32_t eid = new_exception("System.NullReferenceException", 0u, 0u, mtok, ins.il);
                        throw ActiveFault{eid, "System.NullReferenceException", 0u, 0u, &graph_.uri_image(), mtok, ins.il};
                    }
                    break;
                }
                case 0x7e: { // ldsfld
                    if ((ins.operand >> 24) == 4) {
                        const auto& fi = fields_.at(ins.operand);
                        ensure_cctor(fi.owner_type_def, mtok, ins.il, ins.operand);
                        const auto it = state_.statics.find(ins.operand);
                        frame.stack.push_back(it == state_.statics.end() ? (fi.is_i64 ? UriCell::i64(0) : UriCell::null_ref()) : clone_cell(it->second));
                    } else {
                        const auto& ext = externals_.at(ins.operand);
                        if (ext.service == UriCoreService::StringEmptyField) frame.stack.push_back(UriCell::str(strings_.symbol(u"")));
                        else if (ext.service == UriCoreService::BitConverterIsLittleEndian) frame.stack.push_back(UriCell::i32(1u));
                        else vm_error(5, mtok, ins.il, "unsupported static external field");
                    }
                    break;
                }
                case 0x7f: { // ldsflda
                    const auto& fi = fields_.at(ins.operand);
                    ensure_cctor(fi.owner_type_def, mtok, ins.il, ins.operand);
                    UriCell r; r.tag = UriCellTag::ByRef;
                    if (fi.is_rva) {
                        r.ref.kind = UriRefKind::RvaBytes;
                        r.ref.id = fi.rva_file_offset;
                        r.ref.sub_id = fi.rva_size;
                        r.ref.index = 0;
                        r.ref.elem_size = 1;
                    } else {
                        r.ref.kind = UriRefKind::StaticField;
                        r.ref.id = ins.operand;
                    }
                    frame.stack.push_back(std::move(r));
                    break;
                }
                case 0x80: { // stsfld
                    const auto val = pop(ins.il);
                    const auto& fi = fields_.at(ins.operand);
                    ensure_cctor(fi.owner_type_def, mtok, ins.il, ins.operand);
                    state_.statics[ins.operand] = clone_cell(val);
                    break;
                }
                case 0x8c: { // box
                    UriCell v = pop(ins.il);
                    v.tag = UriCellTag::Boxed;
                    v.aux = ins.operand;
                    frame.stack.push_back(std::move(v));
                    break;
                }
                case 0x8d: { // newarr
                    const int32_t len = pop(ins.il).s32();
                    if (len < 0 || len > 1048576) vm_error(7, mtok, ins.il, "URI array size limit");
                    UriObj arr;
                    const auto tn = graph_.uri_module().tables.count(1) && (ins.operand >> 24) == 1
                        ? std::string(graph_.uri_module().tables.string(graph_.uri_module().tables.get(1, ins.operand & 0xffffffu, 1)))
                        : std::string();
                    if (tn == "Char") {
                        arr.kind = UriObjKind::CharArray;
                        arr.chars.assign(static_cast<size_t>(len), 0);
                    } else if (tn == "Byte") {
                        arr.kind = UriObjKind::ByteArray;
                        arr.bytes.assign(static_cast<size_t>(len), 0);
                    } else if (tn == "UInt16") {
                        arr.kind = UriObjKind::U16Array;
                        arr.u16s.assign(static_cast<size_t>(len), 0);
                    } else {
                        arr.kind = UriObjKind::ObjArray;
                        arr.fields.resize(static_cast<size_t>(len));
                    }
                    frame.stack.push_back(UriCell::obj(alloc_obj(std::move(arr), mtok, ins.il)));
                    break;
                }
                case 0x8e: { // ldlen
                    const auto arr_cell = pop(ins.il);
                    const auto& arr = get_obj(arr_cell.u32(), mtok, ins.il);
                    const size_t n = arr.kind == UriObjKind::CharArray ? arr.chars.size()
                                   : arr.kind == UriObjKind::ByteArray ? arr.bytes.size()
                                   : arr.kind == UriObjKind::U16Array ? arr.u16s.size()
                                   : arr.fields.size();
                    frame.stack.push_back(UriCell::i32(static_cast<uint32_t>(n)));
                    break;
                }
                case 0x90: case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x9a: case 0xa3: {
                    const int32_t idx = pop(ins.il).s32();
                    const auto arr_cell = pop(ins.il);
                    const auto& arr = get_obj(arr_cell.u32(), mtok, ins.il);
                    if (idx < 0) vm_error(6, mtok, ins.il, "System.IndexOutOfRangeException");
                    const size_t ui = static_cast<size_t>(idx);
                    if (arr.kind == UriObjKind::CharArray && ui < arr.chars.size())
                        frame.stack.push_back(UriCell::i32(static_cast<uint16_t>(arr.chars[ui])));
                    else if (arr.kind == UriObjKind::ByteArray && ui < arr.bytes.size())
                        frame.stack.push_back(UriCell::i32(arr.bytes[ui]));
                    else if (arr.kind == UriObjKind::U16Array && ui < arr.u16s.size())
                        frame.stack.push_back(UriCell::i32(arr.u16s[ui]));
                    else if (arr.kind == UriObjKind::ObjArray && ui < arr.fields.size())
                        frame.stack.push_back(clone_cell(arr.fields[ui]));
                    else vm_error(6, mtok, ins.il, "System.IndexOutOfRangeException");
                    break;
                }
                case 0x9b: case 0x9c: case 0x9d: case 0x9e: case 0x9f: case 0xa2: case 0xa4: {
                    const auto val = pop(ins.il);
                    const int32_t idx = pop(ins.il).s32();
                    const auto arr_cell = pop(ins.il);
                    auto& arr = get_obj(arr_cell.u32(), mtok, ins.il);
                    if (idx < 0) vm_error(6, mtok, ins.il, "System.IndexOutOfRangeException");
                    const size_t ui = static_cast<size_t>(idx);
                    if (arr.kind == UriObjKind::CharArray && ui < arr.chars.size())
                        arr.chars[ui] = static_cast<char16_t>(val.u32() & 0xffffu);
                    else if (arr.kind == UriObjKind::ByteArray && ui < arr.bytes.size())
                        arr.bytes[ui] = static_cast<uint8_t>(val.u32() & 0xffu);
                    else if (arr.kind == UriObjKind::U16Array && ui < arr.u16s.size())
                        arr.u16s[ui] = static_cast<uint16_t>(val.u32() & 0xffffu);
                    else if (arr.kind == UriObjKind::ObjArray && ui < arr.fields.size())
                        arr.fields[ui] = clone_cell(val);
                    else vm_error(6, mtok, ins.il, "System.IndexOutOfRangeException");
                    break;
                }
                case 0xd0: { // ldtoken
                    UriCell h;
                    h.tag = (ins.operand >> 24) == 4 ? UriCellTag::FieldHandle : UriCellTag::TypeHandle;
                    h.bits = ins.operand;
                    frame.stack.push_back(std::move(h));
                    break;
                }
                case 0xfe06: { // ldftn
                    UriCell fn_ptr;
                    fn_ptr.tag = UriCellTag::MethodPtr;
                    fn_ptr.bits = ins.operand;
                    frame.stack.push_back(std::move(fn_ptr));
                    break;
                }
                case 0xfe0f: { // localloc
                    const uint64_t bytes = pop(ins.il).bits;
                    if (bytes > 65536u || total_slab_bytes_ + bytes > 524288u)
                        vm_error(7, mtok, ins.il, "URI localloc limit");
                    total_slab_bytes_ += static_cast<size_t>(bytes);
                    const uint32_t slab_idx = static_cast<uint32_t>(frame.slabs.size());
                    frame.slabs.emplace_back(static_cast<size_t>(bytes), uint8_t{0});
                    UriCell r; r.tag = UriCellTag::ByRef;
                    r.ref.kind = UriRefKind::StackBytes;
                    r.ref.id = fidx;
                    r.ref.sub_id = slab_idx;
                    r.ref.index = 0;
                    r.ref.elem_size = 1;
                    frame.stack.push_back(std::move(r));
                    break;
                }
                case 0x7a: { // throw
                    const auto exc = pop(ins.il);
                    emit_audit(&graph_.uri_image(), mtok, ins.il, 0u,
                               &graph_.uri_image(), mtok, vm.method->type.c_str(), vm.method->name.c_str(), "throw");
                    if (exc.is_null()) {
                        const uint32_t eid = new_exception("System.NullReferenceException", 0u, 0u, mtok, ins.il);
                        throw ActiveFault{eid, "System.NullReferenceException", 0u, 0u, &graph_.uri_image(), mtok, ins.il};
                    }
                    const auto& eo = get_obj(exc.u32(), mtok, ins.il);
                    throw ActiveFault{exc.u32(), eo.exception_type.empty() ? "System.Exception" : eo.exception_type,
                                      eo.exception_message, eo.exception_param, &graph_.uri_image(), mtok, ins.il};
                }
                case 0xfe1a: { // rethrow
                    if (frame.active_catches.empty()) vm_error(3, mtok, ins.il, "rethrow outside catch");
                    emit_audit(&graph_.uri_image(), mtok, ins.il, 0u,
                               &graph_.uri_image(), mtok, vm.method->type.c_str(), vm.method->name.c_str(), "rethrow");
                    throw frame.active_catches.back().second;
                }
                case 0xdd: case 0xde: { // leave / leave.s
                    dispatch_leave(cur_pc, ins.target, 0);
                    break;
                }
                case 0xdc: { // endfinally
                    if (frame.pending.empty()) vm_error(3, mtok, ins.il, "endfinally without transfer");
                    auto tr = std::move(frame.pending.back());
                    frame.pending.pop_back();
                    if (tr.is_fault) {
                        if (!dispatch_fault(tr.fault, cur_pc, tr.next_handler_idx)) {
                            throw std::move(tr.fault);
                        }
                    } else {
                        dispatch_leave(cur_pc, tr.target_pc, tr.next_handler_idx);
                    }
                    break;
                }
                case 0x28: case 0x6f: case 0x73: { // call / callvirt / newobj
                    const bool is_new = (op == 0x73);
                    const uint32_t site_il = ins.il + (ins.constraint ? 6u : 0u);
                    const uint32_t tbl = ins.operand >> 24;

                    bool local_call = (tbl == 6);
                    uint32_t target_tok = ins.operand;
                    const LinkedUri::ExternalTarget* ext_ptr = nullptr;
                    if (!local_call) {
                        ext_ptr = &externals_.at(ins.operand);
                        if (ext_ptr->kind == LinkedUri::ExternalTarget::Kind::LocalMethodSpec) {
                            local_call = true;
                            target_tok = ext_ptr->target_token;
                        }
                    }

                    if (local_call) {
                        const auto& callee_vm = methods_.at(target_tok);
                        const uint32_t explicit_n = callee_vm.param_count;
                        const uint32_t total_pop = explicit_n + (!is_new && callee_vm.has_this ? 1u : 0u);
                        if (frame.stack.size() < total_pop) vm_error(3, mtok, ins.il, "call stack underflow");
                        std::vector<UriCell> call_args;
                        call_args.reserve(total_pop + (is_new ? 1u : 0u));

                        UriCell created_cell;
                        bool is_struct_ctor = false;
                        if (is_new) {
                            const auto& oti = types_.at(callee_vm.owner_type_def);
                            if (oti.is_value_type && !oti.is_enum) {
                                is_struct_ctor = true;
                                created_cell = make_struct_cell(callee_vm.owner_type_def);
                                UriCell ref_to_new; ref_to_new.tag = UriCellTag::ByRef;
                                ref_to_new.ref.kind = UriRefKind::StructField; // temporary owner container!
                                // Wrap struct in 1-field holder so ctor mutating fields via `this` works
                                auto box_holder = std::make_shared<UriStruct>();
                                box_holder->fields.push_back(created_cell);
                                ref_to_new.ref.struct_owner = box_holder;
                                ref_to_new.ref.index = 0;
                                call_args.push_back(std::move(ref_to_new));
                            } else {
                                created_cell = UriCell::obj(new_class_obj(callee_vm.owner_type_def, mtok, ins.il));
                                call_args.push_back(created_cell);
                            }
                        }
                        const size_t first = frame.stack.size() - total_pop;
                        for (size_t i = first; i < frame.stack.size(); ++i) call_args.push_back(clone_cell(frame.stack[i]));
                        frame.stack.resize(first);

                        // Null receiver check on callvirt (non-constrained, class receiver)
                        if (op == 0x6f && !ins.constraint && callee_vm.has_this && call_args[0].is_null()) {
                            emit_audit(&graph_.uri_image(), mtok, site_il, 0u,
                                       &graph_.uri_image(), mtok, vm.method->type.c_str(), vm.method->name.c_str(), "throw");
                            const uint32_t eid = new_exception("System.NullReferenceException", 0u, 0u, mtok, site_il);
                            throw ActiveFault{eid, "System.NullReferenceException", 0u, 0u, &graph_.uri_image(), mtok, site_il};
                        }

                        const auto* cm = callee_vm.method;
                        emit_audit(&graph_.uri_image(), mtok, site_il, ins.operand,
                                   &graph_.uri_image(), cm->token, cm->type.c_str(), cm->name.c_str(), "enter");
                        UriCell ret;
                        try {
                            ret = run_method(target_tok, std::move(call_args));
                        } catch (...) {
                            emit_audit(&graph_.uri_image(), mtok, site_il, ins.operand,
                                       &graph_.uri_image(), cm->token, cm->type.c_str(), cm->name.c_str(), "unwind");
                            throw;
                        }
                        emit_audit(&graph_.uri_image(), mtok, site_il, ins.operand,
                                   &graph_.uri_image(), cm->token, cm->type.c_str(), cm->name.c_str(), "return");
                        if (is_new) {
                            if (is_struct_ctor) frame.stack.push_back(clone_cell(created_cell));
                            else frame.stack.push_back(created_cell);
                        } else if (!callee_vm.returns_void) {
                            frame.stack.push_back(std::move(ret));
                        }
                    } else {
                        const auto& ext = *ext_ptr;
                        const uint32_t total_pop = ext.param_count + (!is_new && ext.has_this ? 1u : 0u);
                        if (frame.stack.size() < total_pop) vm_error(3, mtok, ins.il, "external call underflow");
                        std::vector<UriCell> call_args;
                        call_args.reserve(total_pop);
                        const size_t first = frame.stack.size() - total_pop;
                        for (size_t i = first; i < frame.stack.size(); ++i) call_args.push_back(clone_cell(frame.stack[i]));
                        frame.stack.resize(first);

                        // Handle constrained. T callvirt Object::ToString() on ValueStringBuilder or Span<char>!
                        if (ins.constraint && ext.service == UriCoreService::ObjectToString) {
                            const auto& recv = call_args.at(0);
                            if (recv.tag == UriCellTag::ByRef) {
                                if (auto* sl = resolve_slot_ref(recv.ref, mtok, ins.il)) {
                                    if (sl->tag == UriCellTag::Struct && sl->struct_val &&
                                        types_.count(sl->struct_val->type_token) &&
                                        types_.at(sl->struct_val->type_token).full_name == "System.Text.ValueStringBuilder") {
                                        // Find ValueStringBuilder::ToString MethodDef and execute its real IL!
                                        uint32_t vsb_ts = 0;
                                        for (const auto& kv : methods_) {
                                            if (kv.second.owner_type_def == sl->struct_val->type_token &&
                                                kv.second.method->name == "ToString") {
                                                vsb_ts = kv.first; break;
                                            }
                                        }
                                        if (vsb_ts) {
                                            const auto& vsm = graph_.method_at(vsb_ts);
                                            emit_audit(&graph_.uri_image(), mtok, site_il, ins.operand,
                                                       &graph_.uri_image(), vsm.token, vsm.type.c_str(), vsm.name.c_str(), "enter");
                                            UriCell r;
                                            try { r = run_method(vsb_ts, std::move(call_args)); }
                                            catch (...) {
                                                emit_audit(&graph_.uri_image(), mtok, site_il, ins.operand,
                                                           &graph_.uri_image(), vsm.token, vsm.type.c_str(), vsm.name.c_str(), "unwind");
                                                throw;
                                            }
                                            emit_audit(&graph_.uri_image(), mtok, site_il, ins.operand,
                                                       &graph_.uri_image(), vsm.token, vsm.type.c_str(), vsm.name.c_str(), "return");
                                            frame.stack.push_back(std::move(r));
                                            break;
                                        }
                                    } else if (sl->tag == UriCellTag::Span) {
                                        const auto& core_m = graph_.core_module().image.methods.at((ext.target_token & 0xffffffu) - 1);
                                        emit_audit(&graph_.uri_image(), mtok, site_il, ins.operand,
                                                   &graph_.core_image(), core_m.token, core_m.type.c_str(), core_m.name.c_str(), "service");
                                        frame.stack.push_back(UriCell::str(strings_.create(span_to_u16(sl->span, mtok, ins.il))));
                                        break;
                                    }
                                }
                            }
                        }

                        auto ret = invoke_core_service(ext, mtok, site_il, ins.operand, is_new, call_args);
                        if (is_new || !ext.returns_void) frame.stack.push_back(std::move(ret));
                    }
                    break;
                }
                default:
                    vm_error(3, mtok, ins.il, "unsupported IL opcode in System.Private.Uri");
                }
            } catch (ActiveFault& fault) {
                if (!dispatch_fault(fault, cur_pc, 0)) {
                    throw;
                }
            }
        }
        vm_error(3, mtok, 0, "System.Private.Uri method fell off end");
    }

private:
    const LinkedUri& graph_;
    const std::map<uint32_t, LinkedUri::TypeInfo>& types_;
    const std::map<uint32_t, LinkedUri::FieldInfo>& fields_;
    const std::map<uint32_t, LinkedUri::VerifiedMethod>& methods_;
    const std::map<uint32_t, LinkedUri::ExternalTarget>& externals_;
    const std::map<uint32_t, std::u16string>& user_strings_;
    uint32_t uri_format_exc_def_;
    uint32_t string_ref_;
    uint32_t arg_exc_ref_;
    uint32_t missing_res_ref_;
    LinkedUriState& state_;
    StringPool& strings_;
    uint64_t& budget_;
    uint32_t depth_limit_;
    const LinkedUri::TraceFn& trace_;
    const LinkedUri::ResourceFn& resource_;
    std::deque<Frame> frames_;
    size_t total_slab_bytes_ = 0;
    const std::u16string empty_u16_;
};

}  // namespace

LinkedUri::Result LinkedUri::execute(uint32_t entry_token, bool is_ctor, const std::vector<UriCell>& args,
                                     LinkedUriState& state, StringPool& strings, uint64_t& budget,
                                     uint32_t depth_limit, const TraceFn& trace, const ResourceFn& resource) const {
    state.bind_image(&uri_module_.image);
    UriRunner runner(*this, types_, fields_, methods_, externals_, user_strings_,
                     uri_format_exception_def_, string_type_ref_, arg_exception_ref_, missing_manifest_ref_,
                     state, strings, budget, depth_limit, trace, resource);
    std::vector<UriCell> call_args;
    uint32_t new_uri_id = 0;
    if (is_ctor) {
        new_uri_id = runner.new_class_obj(uri_type_def_, entry_token, 0);
        call_args.push_back(UriCell::obj(new_uri_id));
    }
    for (const auto& a : args) call_args.push_back(a);
    try {
        const UriCell ret = runner.run_method(entry_token, std::move(call_args));
        LinkedUri::Result out;
        out.value = is_ctor ? UriCell::obj(new_uri_id) : ret;
        out.out_uri_handle = runner.out_uri_slot_.tag == UriCellTag::Obj
            ? LinkedUriState::encode(runner.out_uri_slot_.u32()) : 0u;
        return out;
    } catch (const UriRunner::ActiveFault& fault) {
        throw LinkedUri::Fault{fault.type, fault.message, fault.param, fault.image, fault.token, fault.il};
    }
}

}  // namespace novaclr::vm::typed
