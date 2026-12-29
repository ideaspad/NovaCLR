// Included by linked_string_format.inc. Executes verified .NET 10.0.14 CoreLib IL
// for System.String.Format and System.Text.CompositeFormat.
namespace strfmt_il {

enum class MemKind : uint8_t {
    None = 0,
    String,
    PendingString,
    Chars,
};

enum class VTag : uint8_t {
    Empty = 0,
    Int,
    Native,
    I64,
    String,
    Obj,
    Provider,
    CharArray,
    ObjArray,
    SegArray,
    CharSpan,
    ObjSpan,
    CharRef,
    ObjRef,
    SlotAddr,
    VsbCharsAddr,
    DishCharsAddr,
    Vsb,
    Dish,
    Segment,
    SegList,
    Composite,
    ObjBuf,
    Pool,
    TypeHandle,
    TypeObj,
    ExceptionObj,
};

struct Val {
    VTag tag = VTag::Empty;
    MemKind mem = MemKind::None;
    bool writable = false;
    bool pending = false;
    uint8_t scale = 2; // 1 = byte, 2 = char/int16
    uint32_t id = 0;   // pool/heap/arena id
    uint32_t offset = 0;
    uint32_t count = 0; // span length, array ticket, or buf length
    uint64_t bits = 0;
    LinkedStringFormat::ObjVal obj{};

    static Val empty() { return {}; }
    static Val i32(uint32_t v) {
        Val x{};
        x.tag = VTag::Int;
        x.bits = v;
        return x;
    }
    static Val native(uint64_t v) {
        Val x{};
        x.tag = VTag::Native;
        x.bits = v;
        return x;
    }
    static Val i64(uint64_t v) {
        Val x{};
        x.tag = VTag::I64;
        x.bits = v;
        return x;
    }
    static Val str(uint32_t sid, bool is_pending = false) {
        Val x{};
        x.tag = VTag::String;
        x.id = sid;
        x.pending = is_pending;
        return x;
    }
    static Val make_obj(LinkedStringFormat::ObjVal ov) {
        Val x{};
        x.tag = VTag::Obj;
        x.obj = ov;
        return x;
    }
    static Val provider(uint32_t handle) {
        Val x{};
        x.tag = VTag::Provider;
        x.id = handle;
        return x;
    }
    static Val slot_addr(uint32_t idx) {
        Val x{};
        x.tag = VTag::SlotAddr;
        x.id = idx;
        return x;
    }
};

struct VsbData {
    uint32_t array_id = 0;
    uint32_t ticket = 0;
    Val chars{};
    uint32_t pos = 0;
};

struct DishData {
    uint32_t provider = 0;
    uint32_t array_id = 0;
    uint32_t ticket = 0;
    Val chars{};
    uint32_t pos = 0;
    bool has_custom = false;
};

struct ListData {
    uint32_t items_id = 0; // 1-based index into seg_arrays
    int32_t size = 0;
    int32_t version = 0;
};

struct ExceptionData {
    const char* type_name = nullptr;
    uint32_t message = 0;
    uint32_t param = 0;
    int32_t hresult = 0;
};

inline LinkedStringFormat::ObjKind obj_kind_for_tag(uint8_t tag) {
    using K = LinkedStringFormat::ObjKind;
    switch (tag) {
    case 2: return K::Bool;
    case 3: return K::Char;
    case 4: return K::I8;
    case 5: return K::U8;
    case 6: return K::I16;
    case 7: return K::U16;
    case 8: return K::I32;
    case 9: return K::U32;
    case 10: return K::I64;
    case 11: return K::U64;
    case 14: return K::String;
    default: return K::Null;
    }
}

inline bool is_span_formattable_obj(LinkedStringFormat::ObjKind k) {
    using K = LinkedStringFormat::ObjKind;
    return k == K::Char || k == K::I8 || k == K::U8 || k == K::I16 || k == K::U16 ||
           k == K::I32 || k == K::U32 || k == K::I64 || k == K::U64;
}

inline thread_local const LinkedManifest::Trace* g_strfmt_trace = nullptr;

inline void strfmt_interp_observer(const Image&, const Method& caller, const Instruction& site,
                                   const Method& callee, const char* ev) {
    if (g_strfmt_trace && *g_strfmt_trace) (*g_strfmt_trace)(caller, site, callee, ev);
}

}  // namespace strfmt_il

struct LinkedStringFormat::Activation {
    using Val = strfmt_il::Val;
    using VTag = strfmt_il::VTag;
    using MemKind = strfmt_il::MemKind;
    using FieldKind = strfmt_il::FieldKind;
    using Service = strfmt_il::Service;

    const Program& prog;
    StringPool& strings;
    Chars& chars;
    LinkedInterpolation::NumberStatics& statics;
    const std::map<uint32_t, CompositeObj>& caller_composites;
    uint64_t& budget;
    const LinkedManifest::Trace& trace;
    const Resource& resource;

    std::vector<Val> slots;
    std::vector<strfmt_il::VsbData> vsbs;
    std::vector<strfmt_il::DishData> dishes;
    std::vector<Segment> segments;
    std::vector<std::vector<Segment>> seg_arrays; // index 0 = empty array (id 1)
    std::vector<strfmt_il::ListData> seg_lists;
    std::vector<CompositeObj> local_composites;
    std::vector<std::vector<ObjVal>> obj_bufs;
    std::vector<std::u16string> pending_strings;
    std::vector<strfmt_il::ExceptionData> exceptions;
    std::vector<uint32_t> leased_tickets;
    uint32_t active_method = 0;
    uint32_t active_il = 0;

    Activation(const Program& p, StringPool& s, Chars& c, LinkedInterpolation::NumberStatics& st,
               const std::map<uint32_t, CompositeObj>& cc, uint64_t& b,
               const LinkedManifest::Trace& tr, const Resource& res)
        : prog(p), strings(s), chars(c), statics(st), caller_composites(cc),
          budget(b), trace(tr), resource(res) {
        seg_arrays.emplace_back(); // id 1 == List<Segment>.s_emptyArray
    }

    [[noreturn]] void fail(int32_t status, const char* reason) const {
        throw ir::Error{status, active_method, active_il, reason, &prog.core->image};
    }

    void check(bool ok, const char* reason = "invalid string format state") const {
        if (!ok) fail(3, reason);
    }

    void cleanup_leases() {
        for (const auto ticket : leased_tickets) statics.live.erase(ticket);
        leased_tickets.clear();
    }

    void untrack_lease(uint32_t ticket) {
        const auto it = std::find(leased_tickets.begin(), leased_tickets.end(), ticket);
        if (it != leased_tickets.end()) leased_tickets.erase(it);
    }

    LinkedInterpolation::BuilderObserver make_interp_observer() const {
        if (!trace) return {};
        return [this](const Image&, const Method& caller, const Instruction& site,
                      const Method& callee, const char* ev) {
            trace(caller, site, callee, ev);
        };
    }

    Val& slot_at(uint32_t idx) {
        check(idx < slots.size(), "string format slot out of range");
        return slots[idx];
    }

    uint32_t ensure_string(const Val& v) {
        if (v.tag == VTag::Empty) return 0;
        if (v.tag == VTag::String) {
            if (!v.pending) return v.id;
            check(v.id > 0 && v.id <= pending_strings.size(), "invalid pending string");
            return strings.create(pending_strings[v.id - 1]);
        }
        if (v.tag == VTag::Obj) {
            if (v.obj.kind == ObjKind::Null) return 0;
            if (v.obj.kind == ObjKind::String) return static_cast<uint32_t>(v.obj.bits);
        }
        fail(3, "expected string operand");
    }

    ObjVal to_obj(const Val& v) {
        if (v.tag == VTag::Empty) return {ObjKind::Null, 0};
        if (v.tag == VTag::Obj) return v.obj;
        if (v.tag == VTag::String) {
            const uint32_t sid = ensure_string(v);
            return sid ? ObjVal{ObjKind::String, sid} : ObjVal{ObjKind::Null, 0};
        }
        if (v.tag == VTag::Provider) return {ObjKind::Null, 0};
        if (v.tag == VTag::Composite) return {ObjKind::OpaqueObj, v.id};
        fail(3, "expected object operand");
    }

    uint32_t as_u32(const Val& v) const {
        if (v.tag == VTag::Empty) return 0;
        if (v.tag == VTag::Int || v.tag == VTag::Native || v.tag == VTag::I64)
            return static_cast<uint32_t>(v.bits);
        fail(3, "expected int32 operand");
    }

    int32_t as_i32(const Val& v) const { return static_cast<int32_t>(as_u32(v)); }

    uint64_t as_u64(const Val& v) const {
        if (v.tag == VTag::Empty) return 0;
        if (v.tag == VTag::Int) return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.bits)));
        if (v.tag == VTag::Native || v.tag == VTag::I64) return v.bits;
        fail(3, "expected int64/native operand");
    }

    bool is_truthy(const Val& v) const {
        switch (v.tag) {
        case VTag::Empty: return false;
        case VTag::Int: case VTag::Native: case VTag::I64: return v.bits != 0;
        case VTag::String: return v.id != 0;
        case VTag::Obj: return v.obj.kind != ObjKind::Null;
        case VTag::Provider: return v.id != 0;
        case VTag::CharArray: case VTag::ObjArray: case VTag::SegArray:
        case VTag::SegList: case VTag::Composite: case VTag::TypeObj:
        case VTag::ExceptionObj: case VTag::Pool:
            return v.id != 0;
        default: return true;
        }
    }

    bool same_value(const Val& a, const Val& b) const {
        if ((a.tag == VTag::Int || a.tag == VTag::Native || a.tag == VTag::I64 || a.tag == VTag::Empty) &&
            (b.tag == VTag::Int || b.tag == VTag::Native || b.tag == VTag::I64 || b.tag == VTag::Empty)) {
            if (a.tag == VTag::I64 || b.tag == VTag::I64 || a.tag == VTag::Native || b.tag == VTag::Native)
                return as_u64(a) == as_u64(b);
            return as_u32(a) == as_u32(b);
        }
        if (a.tag == VTag::Empty || b.tag == VTag::Empty) return !is_truthy(a) && !is_truthy(b);
        if (a.tag == VTag::String && b.tag == VTag::String) return a.pending == b.pending && a.id == b.id;
        if (a.tag == VTag::Obj && b.tag == VTag::Obj) return a.obj.kind == b.obj.kind && a.obj.bits == b.obj.bits;
        if (a.tag == b.tag) return a.id == b.id && a.offset == b.offset && a.bits == b.bits;
        return false;
    }

    uint32_t char_capacity(MemKind mem, uint32_t id) const {
        switch (mem) {
        case MemKind::None: return 0;
        case MemKind::String: return id ? static_cast<uint32_t>(strings.text(id).size()) : 0u;
        case MemKind::PendingString:
            check(id > 0 && id <= pending_strings.size(), "invalid pending string id");
            return static_cast<uint32_t>(pending_strings[id - 1].size());
        case MemKind::Chars: return id ? chars.size(id) : 0u;
        }
        fail(3, "unknown char memory kind");
    }

    char16_t read_char(MemKind mem, uint32_t id, uint32_t idx) const {
        check(idx < char_capacity(mem, id), "char read out of range");
        switch (mem) {
        case MemKind::String: return strings.text(id)[idx];
        case MemKind::PendingString: return pending_strings[id - 1][idx];
        case MemKind::Chars: return chars.read(id, idx);
        default: fail(3, "invalid char read source");
        }
    }

    void write_char(MemKind mem, uint32_t id, uint32_t idx, char16_t ch) {
        check(idx < char_capacity(mem, id), "char write out of range");
        if (mem == MemKind::Chars) {
            chars.write(id, idx, ch);
        } else if (mem == MemKind::PendingString) {
            pending_strings[id - 1][idx] = ch;
        } else {
            fail(3, "readonly char write target");
        }
    }

    std::u16string copy_chars(MemKind mem, uint32_t id, uint32_t off, uint32_t len) const {
        if (!len) return {};
        const auto cap = char_capacity(mem, id);
        check(off <= cap && len <= cap - off, "char range out of bounds");
        if (mem == MemKind::String) {
            const auto& s = strings.text(id);
            return std::u16string(s.data() + off, len);
        }
        if (mem == MemKind::PendingString) {
            const auto& s = pending_strings[id - 1];
            return std::u16string(s.data() + off, len);
        }
        if (mem == MemKind::Chars) {
            const auto& arr = chars.array(id);
            return std::u16string(arr.data() + off, len);
        }
        fail(3, "invalid char copy source");
    }

    uint32_t init_vsb_slot(Val& dst) {
        if (dst.tag != VTag::Vsb || !dst.id) {
            vsbs.emplace_back();
            dst = {};
            dst.tag = VTag::Vsb;
            dst.id = static_cast<uint32_t>(vsbs.size());
        }
        return dst.id - 1;
    }

    uint32_t init_dish_slot(Val& dst) {
        if (dst.tag != VTag::Dish || !dst.id) {
            dishes.emplace_back();
            dst = {};
            dst.tag = VTag::Dish;
            dst.id = static_cast<uint32_t>(dishes.size());
        }
        return dst.id - 1;
    }

    uint32_t init_seg_slot(Val& dst) {
        if (dst.tag != VTag::Segment || !dst.id) {
            segments.emplace_back();
            dst = {};
            dst.tag = VTag::Segment;
            dst.id = static_cast<uint32_t>(segments.size());
        }
        return dst.id - 1;
    }

    const CompositeObj& get_composite(uint32_t cid) const {
        if (cid & 0x80000000u) {
            const uint32_t idx = cid & 0x7fffffffu;
            check(idx > 0 && idx <= local_composites.size(), "invalid local CompositeFormat");
            return local_composites[idx - 1];
        }
        const auto it = caller_composites.find(cid);
        check(it != caller_composites.end(), "missing linked CompositeFormat");
        return it->second;
    }

    CompositeObj& get_local_composite(uint32_t cid) {
        check((cid & 0x80000000u) != 0, "cannot mutate caller CompositeFormat");
        const uint32_t idx = cid & 0x7fffffffu;
        check(idx > 0 && idx <= local_composites.size(), "invalid local CompositeFormat");
        return local_composites[idx - 1];
    }

    uint32_t type_token_for_tag(uint8_t tag) const {
        switch (tag) {
        case 2: return prog.bool_type;
        case 3: return prog.char_type;
        case 4: return prog.sbyte_type;
        case 5: return prog.byte_type;
        case 6: return prog.int16_type;
        case 7: return prog.uint16_type;
        case 8: return prog.int32_type;
        case 9: return prog.uint32_type;
        case 10: return prog.int64_type;
        case 11: return prog.uint64_type;
        case 14: return prog.string_type;
        case 0x1c: return prog.obj_type;
        default: return 0;
        }
    }

    uint32_t resolve_type_token(uint32_t tok, const std::array<uint8_t, 3>& margs, uint8_t targ) const {
        if ((tok >> 24) == 2) return tok;
        if ((tok >> 24) == 27) {
            const auto it = prog.type_specs.find(tok);
            check(it != prog.type_specs.end(), "unresolved TypeSpec in String.Format");
            const auto& info = it->second;
            if (info.var_kind == 1) return type_token_for_tag(margs[0] ? margs[0] : targ);
            if (info.var_kind == 2) return type_token_for_tag(margs[1]);
            if (info.var_kind == 3) return type_token_for_tag(margs[2]);
            if (info.var_kind == 8) return prog.dont_negate_type;
            return info.token;
        }
        return tok;
    }

    [[noreturn]] void throw_exception(const Method& method, const Instruction& ins,
                                      const strfmt_il::ExceptionData& ex) {
        if (trace) {
            Instruction site = ins;
            site.operand = 0;
            site.constraint = 0;
            trace(method, site, method, "throw");
        }
        Failure f{};
        f.status = 6;
        f.token = method.token;
        f.il_offset = ins.il;
        f.reason = ex.type_name ? ex.type_name : "System.Exception";
        f.image = &prog.core->image;
        f.parameter = ex.param;
        f.message = ex.message;
        f.hresult = ex.hresult;
        throw f;
    }

    Val execute_service(const Method& caller, const Instruction& ins, const strfmt_il::MethodNode& callee_node,
                        const std::array<uint8_t, 3>& callee_margs, uint8_t callee_targ,
                        std::vector<Val>& stack, uint32_t depth) {
        const auto& callee = *callee_node.fn.method;
        const auto pop = [&]() {
            check(!stack.empty(), "service stack underflow");
            Val v = stack.back();
            stack.pop_back();
            return v;
        };
        const auto rec = [&](const char* ev) {
            if (trace) trace(caller, ins, callee, ev);
        };

        switch (callee_node.service) {
        case Service::ReturnFalse:
            rec("service");
            return Val::i32(0);

        case Service::RuntimeHelpersBitwiseEquatable: {
            rec("service");
            const uint8_t t = callee_margs[0] ? callee_margs[0] : callee_targ;
            const bool ok = (t >= 2 && t <= 11);
            return Val::i32(ok ? 1u : 0u);
        }

        case Service::RuntimeHelpersIsRefOrContainsRef: {
            rec("service");
            const uint8_t t = callee_margs[0] ? callee_margs[0] : callee_targ;
            const bool is_ref = !(t >= 2 && t <= 11);
            return Val::i32(is_ref ? 1u : 0u);
        }

        case Service::UnsafeAsRef: {
            auto r = pop();
            rec("service");
            return r;
        }

        case Service::UnsafeAs: {
            auto r = pop();
            rec("service");
            if (r.tag == VTag::SlotAddr) {
                const auto& s = slot_at(r.id);
                if (s.tag == VTag::ObjBuf) {
                    Val ref{};
                    ref.tag = VTag::ObjRef;
                    ref.id = s.id;
                    ref.offset = 0;
                    return ref;
                }
            }
            if (r.tag == VTag::CharRef) {
                const uint8_t to = callee_margs[1];
                if (to == 5 && r.scale == 2) {
                    r.offset *= 2;
                    r.scale = 1;
                } else if ((to == 3 || to == 6) && r.scale == 1) {
                    check((r.offset & 1u) == 0, "unaligned Unsafe.As char ref");
                    r.offset /= 2;
                    r.scale = 2;
                }
                return r;
            }
            return r;
        }

        case Service::UnsafeAdd: {
            const auto delta_v = pop();
            auto ref_v = pop();
            rec("service");
            const int64_t step = (delta_v.tag == VTag::Int)
                ? static_cast<int64_t>(static_cast<int32_t>(delta_v.bits))
                : static_cast<int64_t>(delta_v.bits);
            if (ref_v.tag == VTag::ObjRef) {
                check(ref_v.id > 0 && ref_v.id <= obj_bufs.size(), "invalid ObjRef");
                const int64_t cap = static_cast<int64_t>(obj_bufs[ref_v.id - 1].size());
                const int64_t next = static_cast<int64_t>(ref_v.offset) + step;
                check(next >= 0 && next <= cap, "Unsafe.Add<object> out of range");
                ref_v.offset = static_cast<uint32_t>(next);
                return ref_v;
            }
            if (ref_v.tag == VTag::SlotAddr) {
                check(step == 0, "Unsafe.Add on single-slot ref must be 0");
                return ref_v;
            }
            check(ref_v.tag == VTag::CharRef, "Unsafe.Add requires managed ref");
            const int64_t cap = static_cast<int64_t>(char_capacity(ref_v.mem, ref_v.id)) * 2;
            const int64_t cur_bytes = ref_v.scale == 1 ? static_cast<int64_t>(ref_v.offset)
                                                       : static_cast<int64_t>(ref_v.offset) * 2;
            const int64_t next_bytes = cur_bytes + step * static_cast<int64_t>(ref_v.scale);
            check(next_bytes >= 0 && next_bytes <= cap, "Unsafe.Add<char> out of range");
            ref_v.offset = ref_v.scale == 1 ? static_cast<uint32_t>(next_bytes)
                                            : static_cast<uint32_t>(next_bytes / 2);
            return ref_v;
        }

        case Service::UnsafeBitCast: {
            const auto v = pop();
            rec("service");
            const uint8_t to = callee_margs[1];
            const uint32_t u = as_u32(v);
            if (to == 6) return Val::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(u & 0xffffu))));
            if (to == 3 || to == 7) return Val::i32(u & 0xffffu);
            if (to == 5) return Val::i32(u & 0xffu);
            return Val::i32(u);
        }

        case Service::MemoryMarshalGetArrayDataRef: {
            const auto arr = pop();
            rec("service");
            if (arr.tag == VTag::CharArray) {
                check(arr.id != 0, "null char[] GetArrayDataReference");
                Val r{};
                r.tag = VTag::CharRef;
                r.mem = MemKind::Chars;
                r.writable = true;
                r.scale = 2;
                r.id = arr.id;
                r.offset = 0;
                return r;
            }
            if (arr.tag == VTag::ObjArray) {
                check(arr.id > 0 && arr.id <= obj_bufs.size(), "invalid object[] GetArrayDataReference");
                Val r{};
                r.tag = VTag::ObjRef;
                r.id = arr.id;
                r.offset = 0;
                return r;
            }
            fail(3, "unsupported GetArrayDataReference operand");
        }

        case Service::BufferMemmove: {
            const auto cnt_v = pop();
            const auto src = pop();
            const auto dst = pop();
            rec("service");
            const uint64_t n = as_u64(cnt_v);
            if (!n) return Val::empty();
            check(dst.tag == VTag::CharRef && src.tag == VTag::CharRef && dst.writable &&
                  dst.scale == 2 && src.scale == 2 && n <= 0x800000u, "invalid Buffer.Memmove");
            const uint32_t len = static_cast<uint32_t>(n);
            const auto copied = copy_chars(src.mem, src.id, src.offset, len);
            if (dst.mem == MemKind::Chars) {
                chars.copy(dst.id, dst.offset, copied);
            } else if (dst.mem == MemKind::PendingString) {
                check(dst.id > 0 && dst.id <= pending_strings.size() &&
                      dst.offset + len <= pending_strings[dst.id - 1].size(), "pending string memmove OOB");
                std::copy(copied.begin(), copied.end(), pending_strings[dst.id - 1].begin() + dst.offset);
            } else {
                fail(3, "unsupported Memmove destination");
            }
            return Val::empty();
        }

        case Service::ArrayCopy: {
            const auto len_v = pop();
            const auto dst = pop();
            const auto src = pop();
            rec("service");
            const int32_t len = as_i32(len_v);
            check(len >= 0 && src.tag == VTag::SegArray && dst.tag == VTag::SegArray &&
                  src.id > 0 && src.id <= seg_arrays.size() &&
                  dst.id > 0 && dst.id <= seg_arrays.size(), "invalid Array.Copy");
            const auto& sa = seg_arrays[src.id - 1];
            auto& da = seg_arrays[dst.id - 1];
            check(static_cast<size_t>(len) <= sa.size() && static_cast<size_t>(len) <= da.size(),
                  "Array.Copy length out of range");
            for (int32_t i = 0; i < len; ++i) da[static_cast<size_t>(i)] = sa[static_cast<size_t>(i)];
            return Val::empty();
        }

        case Service::StringFastAllocate: {
            const auto len_v = pop();
            rec("service");
            const uint64_t n = as_u64(len_v);
            check(n <= 0x800000u, "FastAllocateString size limit");
            pending_strings.emplace_back(static_cast<size_t>(n), u'\0');
            return Val::str(static_cast<uint32_t>(pending_strings.size()), true);
        }

        case Service::StringFromSpan: {
            const auto sp = pop();
            rec("service");
            check(sp.tag == VTag::CharSpan || sp.tag == VTag::Empty, "invalid String(ROS<char>) operand");
            if (sp.tag == VTag::Empty || !sp.count) return Val::str(strings.create(u""));
            const auto txt = copy_chars(sp.mem, sp.id, sp.offset, sp.count);
            return Val::str(strings.create(txt));
        }

        case Service::TypeGetTypeFromHandle: {
            const auto h = pop();
            rec("service");
            check(h.tag == VTag::TypeHandle, "Type.GetTypeFromHandle requires handle");
            Val t{};
            t.tag = VTag::TypeObj;
            t.id = h.id;
            return t;
        }

        case Service::TypeOpEquality:
        case Service::TypeOpInequality: {
            const auto b = pop();
            const auto a = pop();
            rec("service");
            check(a.tag == VTag::TypeObj && b.tag == VTag::TypeObj, "Type equality requires Type objects");
            const bool eq = (a.id == b.id);
            return Val::i32((callee_node.service == Service::TypeOpEquality ? eq : !eq) ? 1u : 0u);
        }

        case Service::TypeGetIsValueType: {
            const auto t = pop();
            rec("service");
            check(t.tag == VTag::TypeObj, "Type.get_IsValueType requires Type");
            const bool vt = (t.id == prog.char_type || t.id == prog.bool_type ||
                             t.id == prog.sbyte_type || t.id == prog.byte_type ||
                             t.id == prog.int16_type || t.id == prog.uint16_type ||
                             t.id == prog.int32_type || t.id == prog.uint32_type ||
                             t.id == prog.int64_type || t.id == prog.uint64_type);
            return Val::i32(vt ? 1u : 0u);
        }

        case Service::TypeGetIsEnum: {
            const auto t = pop();
            rec("service");
            check(t.tag == VTag::TypeObj, "Type.get_IsEnum requires Type");
            return Val::i32(0);
        }

        case Service::ObjectGetType: {
            const auto obj = pop();
            rec("service");
            Val t{};
            t.tag = VTag::TypeObj;
            if (obj.tag == VTag::Provider) {
                check(obj.id != 0, "null provider GetType");
                t.id = (obj.id & 0x10000u) ? prog.nfi_type : prog.culture_type;
                return t;
            }
            if (obj.tag == VTag::String) { t.id = prog.string_type; return t; }
            if (obj.tag == VTag::Obj) {
                switch (obj.obj.kind) {
                case ObjKind::String: t.id = prog.string_type; return t;
                case ObjKind::Bool: t.id = prog.bool_type; return t;
                case ObjKind::Char: t.id = prog.char_type; return t;
                case ObjKind::I8: t.id = prog.sbyte_type; return t;
                case ObjKind::U8: t.id = prog.byte_type; return t;
                case ObjKind::I16: t.id = prog.int16_type; return t;
                case ObjKind::U16: t.id = prog.uint16_type; return t;
                case ObjKind::I32: t.id = prog.int32_type; return t;
                case ObjKind::U32: t.id = prog.uint32_type; return t;
                case ObjKind::I64: t.id = prog.int64_type; return t;
                case ObjKind::U64: t.id = prog.uint64_type; return t;
                case ObjKind::OpaqueObj: t.id = prog.obj_type; return t;
                case ObjKind::Null: fail(6, "System.NullReferenceException");
                }
            }
            fail(3, "unsupported Object.GetType receiver");
        }

        case Service::ArrayPoolGetShared: {
            if (depth < 2) fail(7, "ArrayPool depth limit");
            const auto& target = prog.interp.pool->pool_shared_target();
            if (trace) trace(caller, ins, target, "enter");
            try {
                prog.interp.pool->pool_get_shared(strings, statics, budget, depth - 1, make_interp_observer());
            } catch (...) {
                if (trace) trace(caller, ins, target, "unwind");
                throw;
            }
            if (trace) trace(caller, ins, target, "return");
            Val p{};
            p.tag = VTag::Pool;
            p.id = 1;
            return p;
        }

        case Service::ArrayPoolRent: {
            const auto min_len = pop();
            const auto pool = pop();
            check(pool.tag == VTag::Pool && pool.id != 0, "invalid ArrayPool.Rent receiver");
            if (depth < 2) fail(7, "ArrayPool depth limit");
            const auto& target = prog.interp.pool->pool_rent_target();
            if (trace) trace(caller, ins, target, "enter");
            uint32_t ticket = 0;
            uint32_t owner = 0;
            try {
                // Acquire tracking storage before publishing a new lease.
                leased_tickets.reserve(leased_tickets.size() + 1);
                owner = prog.interp.pool->pool_rent_chars(as_u32(min_len), ticket, strings, statics,
                                                          budget, depth - 1, make_interp_observer());
                leased_tickets.push_back(ticket);
            } catch (...) {
                if (trace) trace(caller, ins, target, "unwind");
                throw;
            }
            if (trace) trace(caller, ins, target, "return");
            Val arr{};
            arr.tag = VTag::CharArray;
            arr.id = owner;
            arr.count = ticket;
            return arr;
        }

        case Service::ArrayPoolReturn: {
            const auto clear = pop();
            const auto arr = pop();
            const auto pool = pop();
            check(pool.tag == VTag::Pool && pool.id != 0 && arr.tag == VTag::CharArray &&
                  arr.count != 0 && !as_u32(clear), "invalid ArrayPool.Return call");
            if (depth < 2) fail(7, "ArrayPool depth limit");
            const auto& target = prog.interp.pool->pool_return_target();
            if (trace) trace(caller, ins, target, "enter");
            try {
                prog.interp.pool->pool_return_chars(arr.count, strings, statics, budget, depth - 1,
                                                    make_interp_observer());
                untrack_lease(arr.count);
            } catch (...) {
                if (trace) trace(caller, ins, target, "unwind");
                throw;
            }
            if (trace) trace(caller, ins, target, "return");
            return Val::empty();
        }

        case Service::SrInternalGetResourceString: {
            const auto key = pop();
            rec("service");
            const uint32_t kid = ensure_string(key);
            check(kid != 0, "null SR resource key");
            const uint32_t tid = resource(*prog.core, kid);
            check(tid != 0, "missing CoreLib SR resource");
            return Val::str(tid);
        }

        case Service::ArgNullCtor1: {
            const auto param = pop();
            rec("service");
            const uint32_t pid = ensure_string(param);
            exceptions.push_back({"System.ArgumentNullException", 0, pid, -2147467261});
            Val ex{};
            ex.tag = VTag::ExceptionObj;
            ex.id = static_cast<uint32_t>(exceptions.size());
            return ex;
        }

        case Service::FormatCtor1: {
            const auto msg = pop();
            rec("service");
            const uint32_t mid = ensure_string(msg);
            exceptions.push_back({"System.FormatException", mid, 0, -2146233033});
            Val ex{};
            ex.tag = VTag::ExceptionObj;
            ex.id = static_cast<uint32_t>(exceptions.size());
            return ex;
        }

        case Service::ThrowIndexOutOfRange:
            rec("service");
            throw_exception(caller, ins, {"System.IndexOutOfRangeException", 0, 0, -2146233080});

        case Service::ThrowArgOutOfRange:
            for (uint32_t k = 0; k < callee_node.arg_count; ++k) (void)pop();
            rec("service");
            throw_exception(caller, ins, {"System.ArgumentOutOfRangeException", 0, 0, -2146233086});

        case Service::ThrowDestTooShort:
            rec("service");
            throw_exception(caller, ins, {"System.ArgumentException", 0, 0, -2147024809});

        case Service::None:
            fail(5, "unexpected non-service dispatch");
        }
        fail(5, "unhandled service");
    }

    Val call_managed(const Method& caller, const Instruction& ins, uint32_t target_tok,
                     const std::vector<Val>& call_args, const std::array<uint8_t, 3>& margs,
                     uint8_t targ, uint32_t depth) {
        const auto& cnode = prog.node(target_tok);
        const auto& callee = *cnode.fn.method;
        if (trace) trace(caller, ins, callee, "enter");
        Val res{};
        try {
            res = run(cnode, call_args, margs, targ, depth - 1);
        } catch (...) {
            if (trace) trace(caller, ins, callee, "unwind");
            throw;
        }
        if (trace) trace(caller, ins, callee, "return");
        return res;
    }

    Val call_span_formattable(const Method& caller, const Instruction& ins, ObjVal ov,
                              const Val& dst_span, const Val& written_ref, const Val& fmt_span,
                              const Val& prov_val, uint32_t depth) {
        check(written_ref.tag == VTag::SlotAddr, "TryFormat out charsWritten requires slot address");
        check(dst_span.tag == VTag::CharSpan || dst_span.tag == VTag::Empty, "TryFormat destination must be Span<char>");
        check(fmt_span.tag == VTag::CharSpan || fmt_span.tag == VTag::Empty, "TryFormat format must be ROS<char>");
        const uint32_t prov_handle = prov_val.tag == VTag::Provider ? prov_val.id : 0u;

        if (ov.kind == ObjKind::Char) {
            const uint32_t temp_slot = static_cast<uint32_t>(slots.size());
            slots.push_back(Val::i32(static_cast<uint32_t>(ov.bits & 0xffffu)));
            Val res{};
            try {
                res = call_managed(caller, ins, prog.char_try_format,
                                   {Val::slot_addr(temp_slot), dst_span, written_ref, fmt_span, prov_val},
                                   {}, 0, depth);
            } catch (...) {
                slots.resize(temp_slot);
                throw;
            }
            slots.resize(temp_slot);
            return res;
        }

        std::u16string fmt_copy;
        if (fmt_span.tag == VTag::CharSpan && fmt_span.count > 0) {
            fmt_copy = copy_chars(fmt_span.mem, fmt_span.id, fmt_span.offset, fmt_span.count);
        }

        uint8_t ftag = 0;
        uint64_t bits = 0;
        const bool hex_or_bin = !fmt_copy.empty() &&
            (fmt_copy[0] == u'X' || fmt_copy[0] == u'x' || fmt_copy[0] == u'B' || fmt_copy[0] == u'b');
        switch (ov.kind) {
        case ObjKind::I8: {
            const int8_t sv = static_cast<int8_t>(ov.bits & 0xffu);
            if (sv < 0 && hex_or_bin) { ftag = 9; bits = static_cast<uint8_t>(sv); }
            else { ftag = 8; bits = static_cast<uint32_t>(static_cast<int32_t>(sv)); }
            break;
        }
        case ObjKind::U8: ftag = 9; bits = ov.bits & 0xffu; break;
        case ObjKind::I16: {
            const int16_t sv = static_cast<int16_t>(ov.bits & 0xffffu);
            if (sv < 0 && hex_or_bin) { ftag = 9; bits = static_cast<uint16_t>(sv); }
            else { ftag = 8; bits = static_cast<uint32_t>(static_cast<int32_t>(sv)); }
            break;
        }
        case ObjKind::U16: ftag = 9; bits = ov.bits & 0xffffu; break;
        case ObjKind::I32: ftag = 8; bits = static_cast<uint32_t>(ov.bits); break;
        case ObjKind::U32: ftag = 9; bits = static_cast<uint32_t>(ov.bits); break;
        case ObjKind::I64: ftag = 10; bits = ov.bits; break;
        case ObjKind::U64: ftag = 11; bits = ov.bits; break;
        default: fail(5, "unsupported ISpanFormattable type");
        }

        const auto& formatter = prog.interp.formatters[ftag];
        check(formatter != nullptr, "missing numeric formatter");
        if (depth < 2) fail(7, "numeric formatter depth limit");
        const uint32_t dst_owner = (dst_span.tag == VTag::CharSpan && dst_span.mem == MemKind::Chars) ? dst_span.id : 0u;
        const uint32_t dst_off = dst_owner ? dst_span.offset : 0u;
        const uint32_t dst_cap = dst_span.tag == VTag::CharSpan ? dst_span.count : 0u;
        check(dst_owner != 0 || dst_cap == 0, "TryFormat destination must be Chars-backed");
        const LinkedInterpolation::Buffer buf{dst_owner, dst_off, 0u, fmt_copy};
        uint32_t written = 0;
        const auto& target = formatter->entry();
        if (trace) trace(caller, ins, target, "enter");
        bool ok = false;
        try {
            ok = formatter->try_format_observed(bits, prov_handle, dst_cap, buf, written, strings, statics,
                                                budget, depth - 1, make_interp_observer());
        } catch (...) {
            if (trace) trace(caller, ins, target, "unwind");
            throw;
        }
        if (trace) trace(caller, ins, target, "return");
        slot_at(written_ref.id) = Val::i32(written);
        return Val::i32(ok ? 1u : 0u);
    }

    Val call_iformattable_to_string(const Method& caller, const Instruction& ins, ObjVal ov,
                                    const Val& fmt_val, const Val& prov_val, uint32_t depth) {
        const uint32_t prov_handle = prov_val.tag == VTag::Provider ? prov_val.id : 0u;
        if (ov.kind == ObjKind::Char) {
            const uint32_t temp_slot = static_cast<uint32_t>(slots.size());
            slots.push_back(Val::i32(static_cast<uint32_t>(ov.bits & 0xffffu)));
            Val res{};
            try {
                res = call_managed(caller, ins, prog.char_iformattable_to_string,
                                   {Val::slot_addr(temp_slot), fmt_val, prov_val}, {}, 0, depth);
            } catch (...) {
                slots.resize(temp_slot);
                throw;
            }
            slots.resize(temp_slot);
            return res;
        }

        const uint32_t fmt_id = ensure_string(fmt_val);
        bool hex_or_bin = false;
        if (fmt_id) {
            const auto& fs = strings.text(fmt_id);
            hex_or_bin = !fs.empty() && (fs[0] == u'X' || fs[0] == u'x' || fs[0] == u'B' || fs[0] == u'b');
        }

        uint8_t ftag = 0;
        uint64_t bits = 0;
        switch (ov.kind) {
        case ObjKind::I8: {
            const int8_t sv = static_cast<int8_t>(ov.bits & 0xffu);
            if (sv < 0 && hex_or_bin) { ftag = 9; bits = static_cast<uint8_t>(sv); }
            else { ftag = 8; bits = static_cast<uint32_t>(static_cast<int32_t>(sv)); }
            break;
        }
        case ObjKind::U8: ftag = 9; bits = ov.bits & 0xffu; break;
        case ObjKind::I16: {
            const int16_t sv = static_cast<int16_t>(ov.bits & 0xffffu);
            if (sv < 0 && hex_or_bin) { ftag = 9; bits = static_cast<uint16_t>(sv); }
            else { ftag = 8; bits = static_cast<uint32_t>(static_cast<int32_t>(sv)); }
            break;
        }
        case ObjKind::U16: ftag = 9; bits = ov.bits & 0xffffu; break;
        case ObjKind::I32: ftag = 8; bits = static_cast<uint32_t>(ov.bits); break;
        case ObjKind::U32: ftag = 9; bits = static_cast<uint32_t>(ov.bits); break;
        case ObjKind::I64: ftag = 10; bits = ov.bits; break;
        case ObjKind::U64: ftag = 11; bits = ov.bits; break;
        default: fail(5, "unsupported IFormattable type");
        }

        const auto& formatter = prog.interp.text_formatters[ftag];
        check(formatter != nullptr, "missing numeric text formatter");
        if (depth < 2) fail(7, "numeric text formatter depth limit");
        const auto& target = formatter->entry();
        if (trace) trace(caller, ins, target, "enter");
        struct TraceGuard {
            const LinkedManifest::Trace* prev;
            ~TraceGuard() { strfmt_il::g_strfmt_trace = prev; }
        } tg{strfmt_il::g_strfmt_trace};
        strfmt_il::g_strfmt_trace = trace ? &trace : nullptr;
        uint32_t sid = 0;
        try {
            sid = formatter->integer_text(bits, fmt_id, prov_handle, strings, statics, budget,
                                          depth - 1, trace ? &strfmt_il::strfmt_interp_observer : nullptr);
        } catch (...) {
            if (trace) trace(caller, ins, target, "unwind");
            throw;
        }
        if (trace) trace(caller, ins, target, "return");
        return Val::str(sid);
    }

    Val call_object_to_string(const Method& caller, const Instruction& ins, ObjVal ov, uint32_t depth) {
        switch (ov.kind) {
        case ObjKind::Null:
            throw_exception(caller, ins, {"System.NullReferenceException", 0, 0, -2147467261});
        case ObjKind::String:
            return call_managed(caller, ins, prog.str_to_string, {Val::str(static_cast<uint32_t>(ov.bits))}, {}, 0, depth);
        case ObjKind::Char: {
            const uint32_t temp_slot = static_cast<uint32_t>(slots.size());
            slots.push_back(Val::i32(static_cast<uint32_t>(ov.bits & 0xffffu)));
            Val res{};
            try {
                res = call_managed(caller, ins, prog.char_to_string, {Val::slot_addr(temp_slot)}, {}, 0, depth);
            } catch (...) {
                slots.resize(temp_slot);
                throw;
            }
            slots.resize(temp_slot);
            return res;
        }
        case ObjKind::Bool: {
            const uint32_t temp_slot = static_cast<uint32_t>(slots.size());
            slots.push_back(Val::i32(ov.bits ? 1u : 0u));
            Val res{};
            try {
                res = call_managed(caller, ins, prog.bool_to_string, {Val::slot_addr(temp_slot)}, {}, 0, depth);
            } catch (...) {
                slots.resize(temp_slot);
                throw;
            }
            slots.resize(temp_slot);
            return res;
        }
        case ObjKind::OpaqueObj:
            return Val::str(strings.create(u"System.Object"));
        default:
            fail(5, "unsupported Object.ToString receiver");
        }
    }

    Val run(const strfmt_il::MethodNode& node, const std::vector<Val>& call_args,
            const std::array<uint8_t, 3>& margs, uint8_t targ, uint32_t depth) {
        if (!depth) fail(7, "string format call depth limit");
        const auto& fn = node.fn;
        const auto& method = *fn.method;
        const uint32_t prev_method = active_method;
        const uint32_t prev_il = active_il;
        const uint32_t arg_base = static_cast<uint32_t>(slots.size());
        const uint32_t nargs = static_cast<uint32_t>(call_args.size());
        const uint32_t nlocs = method.local_count;
        const uint32_t loc_base = arg_base + nargs;
        slots.resize(static_cast<size_t>(loc_base) + nlocs);
        for (uint32_t i = 0; i < nargs; ++i) slots[arg_base + i] = call_args[i];

        struct FrameGuard {
            Activation& self;
            uint32_t saved_slots;
            uint32_t saved_method;
            uint32_t saved_il;
            ~FrameGuard() {
                self.slots.resize(saved_slots);
                self.active_method = saved_method;
                self.active_il = saved_il;
            }
        } guard{*this, arg_base, prev_method, prev_il};

        active_method = method.token;
        std::vector<Val> stack;
        stack.reserve(method.max_stack ? method.max_stack : 8u);

        const auto pop = [&]() {
            check(!stack.empty(), "string format stack underflow");
            Val v = stack.back();
            stack.pop_back();
            return v;
        };
        const auto push = [&](const Val& v) {
            check(stack.size() < 64, "string format stack overflow");
            stack.push_back(v);
        };

        size_t pc = 0;
        while (pc < fn.code.size()) {
            const auto& ins = fn.code[pc];
            active_il = ins.il;
            if (!budget) fail(7, "string format instruction budget");
            --budget;
            if (trace) trace(method, ins, method, nullptr);
            size_t next_pc = pc + 1;
            const uint32_t op = ins.op;

            switch (op) {
            case 0x00: break; // nop

            // ldarg
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0xfe09:
                check(ins.operand < nargs, "ldarg out of range");
                push(slots[arg_base + ins.operand]);
                break;

            // ldarga
            case 0x0f: case 0xfe0a:
                check(ins.operand < nargs, "ldarga out of range");
                push(Val::slot_addr(arg_base + ins.operand));
                break;

            // starg
            case 0x10: case 0xfe0b:
                check(ins.operand < nargs, "starg out of range");
                slots[arg_base + ins.operand] = pop();
                break;

            // ldloc
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0xfe0c:
                check(ins.operand < nlocs, "ldloc out of range");
                push(slots[loc_base + ins.operand]);
                break;

            // ldloca
            case 0x12: case 0xfe0d:
                check(ins.operand < nlocs, "ldloca out of range");
                push(Val::slot_addr(loc_base + ins.operand));
                break;

            // stloc
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: case 0xfe0e:
                check(ins.operand < nlocs, "stloc out of range");
                slots[loc_base + ins.operand] = pop();
                break;

            case 0x14: push(Val::empty()); break; // ldnull
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
            case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
            case 0x1f: case 0x20:
                push(Val::i32(ins.operand));
                break;
            case 0x21: push(Val::i64(ins.wide)); break;
            case 0x25: check(!stack.empty(), "dup underflow"); push(stack.back()); break;
            case 0x26: (void)pop(); break;

            case 0x2a: { // ret
                if (!node.has_return) return Val::empty();
                Val r = pop();
                if (r.tag == VTag::String && r.pending) r = Val::str(ensure_string(r));
                return r;
            }

            // Unconditional & conditional branches
            case 0x2b: case 0x38: next_pc = ins.target; break;
            case 0x2c: case 0x39: if (!is_truthy(pop())) next_pc = ins.target; break;
            case 0x2d: case 0x3a: if (is_truthy(pop())) next_pc = ins.target; break;

            case 0x2e: case 0x3b: { // beq
                const auto b = pop(); const auto a = pop();
                if (same_value(a, b)) next_pc = ins.target;
                break;
            }
            case 0x33: case 0x40: { // bne.un
                const auto b = pop(); const auto a = pop();
                if (!same_value(a, b)) next_pc = ins.target;
                break;
            }
            case 0x2f: case 0x3c: { // bge
                const auto b = pop(); const auto a = pop();
                if (a.tag == VTag::I64 || b.tag == VTag::I64 || a.tag == VTag::Native || b.tag == VTag::Native) {
                    if (static_cast<int64_t>(as_u64(a)) >= static_cast<int64_t>(as_u64(b))) next_pc = ins.target;
                } else if (as_i32(a) >= as_i32(b)) next_pc = ins.target;
                break;
            }
            case 0x30: case 0x3d: { // bgt
                const auto b = pop(); const auto a = pop();
                if (a.tag == VTag::I64 || b.tag == VTag::I64 || a.tag == VTag::Native || b.tag == VTag::Native) {
                    if (static_cast<int64_t>(as_u64(a)) > static_cast<int64_t>(as_u64(b))) next_pc = ins.target;
                } else if (as_i32(a) > as_i32(b)) next_pc = ins.target;
                break;
            }
            case 0x31: case 0x3e: { // ble
                const auto b = pop(); const auto a = pop();
                if (a.tag == VTag::I64 || b.tag == VTag::I64 || a.tag == VTag::Native || b.tag == VTag::Native) {
                    if (static_cast<int64_t>(as_u64(a)) <= static_cast<int64_t>(as_u64(b))) next_pc = ins.target;
                } else if (as_i32(a) <= as_i32(b)) next_pc = ins.target;
                break;
            }
            case 0x32: case 0x3f: { // blt
                const auto b = pop(); const auto a = pop();
                if (a.tag == VTag::I64 || b.tag == VTag::I64 || a.tag == VTag::Native || b.tag == VTag::Native) {
                    if (static_cast<int64_t>(as_u64(a)) < static_cast<int64_t>(as_u64(b))) next_pc = ins.target;
                } else if (as_i32(a) < as_i32(b)) next_pc = ins.target;
                break;
            }
            case 0x34: case 0x41: { // bge.un
                const auto b = pop(); const auto a = pop();
                if (a.tag == VTag::I64 || b.tag == VTag::I64 || a.tag == VTag::Native || b.tag == VTag::Native) {
                    if (as_u64(a) >= as_u64(b)) next_pc = ins.target;
                } else if (as_u32(a) >= as_u32(b)) next_pc = ins.target;
                break;
            }
            case 0x35: case 0x42: { // bgt.un
                const auto b = pop(); const auto a = pop();
                if (a.tag == VTag::I64 || b.tag == VTag::I64 || a.tag == VTag::Native || b.tag == VTag::Native) {
                    if (as_u64(a) > as_u64(b)) next_pc = ins.target;
                } else if (as_u32(a) > as_u32(b)) next_pc = ins.target;
                break;
            }
            case 0x36: case 0x43: { // ble.un
                const auto b = pop(); const auto a = pop();
                if (a.tag == VTag::I64 || b.tag == VTag::I64 || a.tag == VTag::Native || b.tag == VTag::Native) {
                    if (as_u64(a) <= as_u64(b)) next_pc = ins.target;
                } else if (as_u32(a) <= as_u32(b)) next_pc = ins.target;
                break;
            }
            case 0x37: case 0x44: { // blt.un
                const auto b = pop(); const auto a = pop();
                if (a.tag == VTag::I64 || b.tag == VTag::I64 || a.tag == VTag::Native || b.tag == VTag::Native) {
                    if (as_u64(a) < as_u64(b)) next_pc = ins.target;
                } else if (as_u32(a) < as_u32(b)) next_pc = ins.target;
                break;
            }

            case 0x45: { // switch
                const uint32_t idx = as_u32(pop());
                if (idx < ins.targets.size()) next_pc = ins.targets[idx];
                break;
            }

            // Indirect loads/stores
            case 0x47: { // ldind.u1
                const auto addr = pop();
                check(addr.tag == VTag::SlotAddr, "ldind.u1 requires slot address");
                push(Val::i32(as_u32(slot_at(addr.id)) & 0xffu));
                break;
            }
            case 0x49: { // ldind.u2
                const auto addr = pop();
                if (addr.tag == VTag::CharRef) {
                    check(addr.scale == 2, "ldind.u2 requires char-scaled ref");
                    push(Val::i32(read_char(addr.mem, addr.id, addr.offset)));
                } else if (addr.tag == VTag::SlotAddr) {
                    push(Val::i32(as_u32(slot_at(addr.id)) & 0xffffu));
                } else {
                    fail(3, "invalid ldind.u2 address");
                }
                break;
            }
            case 0x4a: { // ldind.i4
                const auto addr = pop();
                check(addr.tag == VTag::SlotAddr, "ldind.i4 requires slot address");
                push(Val::i32(as_u32(slot_at(addr.id))));
                break;
            }
            case 0x50: { // ldind.ref
                const auto addr = pop();
                if (addr.tag == VTag::ObjRef) {
                    check(addr.id > 0 && addr.id <= obj_bufs.size() &&
                          addr.offset < obj_bufs[addr.id - 1].size(), "ldind.ref ObjRef OOB");
                    push(Val::make_obj(obj_bufs[addr.id - 1][addr.offset]));
                } else if (addr.tag == VTag::SlotAddr) {
                    push(Val::make_obj(to_obj(slot_at(addr.id))));
                } else {
                    fail(3, "invalid ldind.ref address");
                }
                break;
            }
            case 0x51: { // stind.ref
                const auto val = pop();
                const auto addr = pop();
                const auto ov = to_obj(val);
                if (addr.tag == VTag::ObjRef) {
                    check(addr.id > 0 && addr.id <= obj_bufs.size() &&
                          addr.offset < obj_bufs[addr.id - 1].size(), "stind.ref ObjRef OOB");
                    obj_bufs[addr.id - 1][addr.offset] = ov;
                } else if (addr.tag == VTag::SlotAddr) {
                    slot_at(addr.id) = Val::make_obj(ov);
                } else {
                    fail(3, "invalid stind.ref address");
                }
                break;
            }
            case 0x53: { // stind.i2
                const auto val = pop();
                const auto addr = pop();
                const char16_t ch = static_cast<char16_t>(as_u32(val) & 0xffffu);
                if (addr.tag == VTag::CharRef) {
                    check(addr.writable && addr.scale == 2, "stind.i2 requires writable char ref");
                    write_char(addr.mem, addr.id, addr.offset, ch);
                } else if (addr.tag == VTag::SlotAddr) {
                    slot_at(addr.id) = Val::i32(ch);
                } else {
                    fail(3, "invalid stind.i2 address");
                }
                break;
            }
            case 0x54: { // stind.i4
                const auto val = pop();
                const auto addr = pop();
                check(addr.tag == VTag::SlotAddr, "stind.i4 requires slot address");
                slot_at(addr.id) = Val::i32(as_u32(val));
                break;
            }

            // Arithmetic & bitwise
            case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c:
            case 0x5d: case 0x5e: case 0x5f: case 0x60: case 0x61:
            case 0x62: case 0x63: case 0x64: {
                const auto b = pop(); const auto a = pop();
                const bool wide = (a.tag == VTag::I64 || b.tag == VTag::I64);
                const bool nat = !wide && (a.tag == VTag::Native || b.tag == VTag::Native);
                if (wide || nat) {
                    const uint64_t x = as_u64(a);
                    const uint64_t y = (op >= 0x62 && op <= 0x64) ? (as_u32(b) & 63u) : as_u64(b);
                    uint64_t r = 0;
                    switch (op) {
                    case 0x58: r = x + y; break;
                    case 0x59: r = x - y; break;
                    case 0x5a: r = x * y; break;
                    case 0x5b: check(y != 0, "div by zero"); r = static_cast<uint64_t>(static_cast<int64_t>(x) / static_cast<int64_t>(y)); break;
                    case 0x5c: check(y != 0, "div.un by zero"); r = x / y; break;
                    case 0x5d: check(y != 0, "rem by zero"); r = static_cast<uint64_t>(static_cast<int64_t>(x) % static_cast<int64_t>(y)); break;
                    case 0x5e: check(y != 0, "rem.un by zero"); r = x % y; break;
                    case 0x5f: r = x & y; break;
                    case 0x60: r = x | y; break;
                    case 0x61: r = x ^ y; break;
                    case 0x62: r = x << y; break;
                    case 0x63: r = static_cast<uint64_t>(static_cast<int64_t>(x) >> y); break;
                    case 0x64: r = x >> y; break;
                    }
                    push(wide ? Val::i64(r) : Val::native(r));
                } else {
                    const uint32_t x = as_u32(a);
                    const uint32_t y = (op >= 0x62 && op <= 0x64) ? (as_u32(b) & 31u) : as_u32(b);
                    uint32_t r = 0;
                    switch (op) {
                    case 0x58: r = x + y; break;
                    case 0x59: r = x - y; break;
                    case 0x5a: r = x * y; break;
                    case 0x5b: check(y != 0, "div by zero"); r = static_cast<uint32_t>(static_cast<int32_t>(x) / static_cast<int32_t>(y)); break;
                    case 0x5c: check(y != 0, "div.un by zero"); r = x / y; break;
                    case 0x5d: check(y != 0, "rem by zero"); r = static_cast<uint32_t>(static_cast<int32_t>(x) % static_cast<int32_t>(y)); break;
                    case 0x5e: check(y != 0, "rem.un by zero"); r = x % y; break;
                    case 0x5f: r = x & y; break;
                    case 0x60: r = x | y; break;
                    case 0x61: r = x ^ y; break;
                    case 0x62: r = x << y; break;
                    case 0x63: r = static_cast<uint32_t>(static_cast<int32_t>(x) >> y); break;
                    case 0x64: r = x >> y; break;
                    }
                    push(Val::i32(r));
                }
                break;
            }
            case 0x65: { // neg
                const auto a = pop();
                if (a.tag == VTag::I64) push(Val::i64(0ull - a.bits));
                else if (a.tag == VTag::Native) push(Val::native(0ull - a.bits));
                else push(Val::i32(0u - as_u32(a)));
                break;
            }
            case 0x66: { // not
                const auto a = pop();
                if (a.tag == VTag::I64) push(Val::i64(~a.bits));
                else if (a.tag == VTag::Native) push(Val::native(~a.bits));
                else push(Val::i32(~as_u32(a)));
                break;
            }

            // Conversions
            case 0x67: push(Val::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(as_u32(pop())))))); break;
            case 0x68: push(Val::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(as_u32(pop())))))); break;
            case 0x69: push(Val::i32(as_u32(pop()))); break;
            case 0x6a: push(Val::i64(as_u64(pop()))); break;
            case 0x6d: push(Val::i32(as_u32(pop()))); break;
            case 0x6e: {
                const auto v = pop();
                const uint64_t u = (v.tag == VTag::Int) ? static_cast<uint64_t>(as_u32(v)) : as_u64(v);
                push(Val::i64(u));
                break;
            }
            case 0xd1: push(Val::i32(as_u32(pop()) & 0xffffu)); break;
            case 0xd2: push(Val::i32(as_u32(pop()) & 0xffu)); break;
            case 0xd3: push(Val::native(as_u64(pop()))); break;
            case 0xe0: {
                const auto v = pop();
                if (v.tag == VTag::CharRef || v.tag == VTag::ObjRef || v.tag == VTag::SlotAddr) {
                    push(v);
                } else {
                    const uint64_t u = (v.tag == VTag::Int) ? static_cast<uint64_t>(as_u32(v)) : as_u64(v);
                    push(Val::native(u));
                }
                break;
            }

            // Comparisons
            case 0xfe01: { // ceq
                const auto b = pop(); const auto a = pop();
                push(Val::i32(same_value(a, b) ? 1u : 0u));
                break;
            }
            case 0xfe02: { // cgt
                const auto b = pop(); const auto a = pop();
                const bool r = (a.tag == VTag::I64 || b.tag == VTag::I64 || a.tag == VTag::Native || b.tag == VTag::Native)
                    ? static_cast<int64_t>(as_u64(a)) > static_cast<int64_t>(as_u64(b))
                    : as_i32(a) > as_i32(b);
                push(Val::i32(r ? 1u : 0u));
                break;
            }
            case 0xfe03: { // cgt.un
                const auto b = pop(); const auto a = pop();
                bool r = false;
                if (a.tag == VTag::Obj || b.tag == VTag::Obj || a.tag == VTag::String || b.tag == VTag::String ||
                    a.tag == VTag::Provider || b.tag == VTag::Provider || a.tag == VTag::Empty || b.tag == VTag::Empty) {
                    r = is_truthy(a) && !is_truthy(b);
                } else if (a.tag == VTag::I64 || b.tag == VTag::I64 || a.tag == VTag::Native || b.tag == VTag::Native) {
                    r = as_u64(a) > as_u64(b);
                } else {
                    r = as_u32(a) > as_u32(b);
                }
                push(Val::i32(r ? 1u : 0u));
                break;
            }
            case 0xfe04: { // clt
                const auto b = pop(); const auto a = pop();
                const bool r = (a.tag == VTag::I64 || b.tag == VTag::I64 || a.tag == VTag::Native || b.tag == VTag::Native)
                    ? static_cast<int64_t>(as_u64(a)) < static_cast<int64_t>(as_u64(b))
                    : as_i32(a) < as_i32(b);
                push(Val::i32(r ? 1u : 0u));
                break;
            }
            case 0xfe05: { // clt.un
                const auto b = pop(); const auto a = pop();
                const bool r = (a.tag == VTag::I64 || b.tag == VTag::I64 || a.tag == VTag::Native || b.tag == VTag::Native)
                    ? as_u64(a) < as_u64(b)
                    : as_u32(a) < as_u32(b);
                push(Val::i32(r ? 1u : 0u));
                break;
            }

            case 0x71: { // ldobj
                const auto addr = pop();
                check(addr.tag == VTag::CharRef && addr.scale == 2, "ldobj requires char/short ref");
                const uint32_t ty = resolve_type_token(ins.operand, margs, targ);
                const char16_t ch = read_char(addr.mem, addr.id, addr.offset);
                if (ty == prog.int16_type)
                    push(Val::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(ch)))));
                else
                    push(Val::i32(ch));
                break;
            }
            case 0x81: { // stobj
                const auto val = pop();
                const auto addr = pop();
                check(addr.tag == VTag::CharRef && addr.writable && addr.scale == 2, "stobj requires writable char ref");
                write_char(addr.mem, addr.id, addr.offset, static_cast<char16_t>(as_u32(val) & 0xffffu));
                break;
            }

            case 0x72: { // ldstr
                const auto it = prog.user_strings.find(ins.operand);
                check(it != prog.user_strings.end(), "unresolved CoreLib user string");
                push(Val::str(strings.create(it->second)));
                break;
            }

            case 0x74: case 0x75: { // castclass / isinst
                const auto val = pop();
                const auto ov = to_obj(val);
                bool matches = false;
                if (ov.kind == ObjKind::Null) {
                    matches = (op == 0x74); // castclass on null yields null; isinst yields null
                } else if (ins.operand == prog.ispan_fmt_type || ins.operand == prog.iformattable_type) {
                    matches = strfmt_il::is_span_formattable_obj(ov.kind);
                } else if (ins.operand == prog.icust_type) {
                    matches = false;
                } else if (ins.operand == prog.string_type) {
                    matches = (ov.kind == ObjKind::String);
                } else if (ins.operand == prog.obj_type) {
                    matches = true;
                }
                if (matches) push(Val::make_obj(ov));
                else if (op == 0x75) push(Val::make_obj({ObjKind::Null, 0}));
                else throw_exception(method, ins, {"System.InvalidCastException", 0, 0, -2147467262});
                break;
            }

            case 0x8c: { // box
                const auto val = pop();
                const uint32_t ty = resolve_type_token(ins.operand, margs, targ);
                if (ty == prog.obj_type) {
                    push(Val::make_obj(to_obj(val)));
                } else if (ty == prog.string_type) {
                    const uint32_t sid = ensure_string(val);
                    push(Val::make_obj(sid ? ObjVal{ObjKind::String, sid} : ObjVal{ObjKind::Null, 0}));
                } else if (ty == prog.bool_type) {
                    push(Val::make_obj({ObjKind::Bool, as_u32(val) ? 1ull : 0ull}));
                } else if (ty == prog.char_type) {
                    push(Val::make_obj({ObjKind::Char, as_u32(val) & 0xffffu}));
                } else if (ty == prog.sbyte_type) {
                    push(Val::make_obj({ObjKind::I8, as_u32(val) & 0xffu}));
                } else if (ty == prog.byte_type) {
                    push(Val::make_obj({ObjKind::U8, as_u32(val) & 0xffu}));
                } else if (ty == prog.int16_type) {
                    push(Val::make_obj({ObjKind::I16, as_u32(val) & 0xffffu}));
                } else if (ty == prog.uint16_type) {
                    push(Val::make_obj({ObjKind::U16, as_u32(val) & 0xffffu}));
                } else if (ty == prog.int32_type) {
                    push(Val::make_obj({ObjKind::I32, as_u32(val)}));
                } else if (ty == prog.uint32_type) {
                    push(Val::make_obj({ObjKind::U32, as_u32(val)}));
                } else if (ty == prog.int64_type) {
                    push(Val::make_obj({ObjKind::I64, as_u64(val)}));
                } else if (ty == prog.uint64_type) {
                    push(Val::make_obj({ObjKind::U64, as_u64(val)}));
                } else {
                    fail(5, "unsupported box type in String.Format");
                }
                break;
            }

            case 0x8d: { // newarr
                const int32_t len = as_i32(pop());
                check(len >= 0 && len <= 65536, "invalid segment array length");
                seg_arrays.emplace_back(static_cast<size_t>(len));
                Val a{};
                a.tag = VTag::SegArray;
                a.id = static_cast<uint32_t>(seg_arrays.size());
                push(a);
                break;
            }

            case 0x8e: { // ldlen
                const auto a = pop();
                if (a.tag == VTag::SegArray) {
                    check(a.id > 0 && a.id <= seg_arrays.size(), "null segment[] ldlen");
                    push(Val::native(seg_arrays[a.id - 1].size()));
                } else if (a.tag == VTag::ObjArray) {
                    check(a.id > 0 && a.id <= obj_bufs.size(), "null object[] ldlen");
                    push(Val::native(obj_bufs[a.id - 1].size()));
                } else if (a.tag == VTag::CharArray) {
                    check(a.id != 0, "null char[] ldlen");
                    push(Val::native(chars.size(a.id)));
                } else {
                    fail(3, "unsupported ldlen operand");
                }
                break;
            }

            case 0xa3: { // ldelem
                const int32_t idx = as_i32(pop());
                const auto arr = pop();
                check(arr.tag == VTag::SegArray && arr.id > 0 && arr.id <= seg_arrays.size(), "ldelem requires SegArray");
                const auto& vec = seg_arrays[arr.id - 1];
                check(idx >= 0 && static_cast<size_t>(idx) < vec.size(), "ldelem index out of range");
                segments.push_back(vec[static_cast<size_t>(idx)]);
                Val s{};
                s.tag = VTag::Segment;
                s.id = static_cast<uint32_t>(segments.size());
                push(s);
                break;
            }

            case 0xa4: { // stelem
                const auto val = pop();
                const int32_t idx = as_i32(pop());
                const auto arr = pop();
                check(arr.tag == VTag::SegArray && arr.id > 0 && arr.id <= seg_arrays.size() &&
                      val.tag == VTag::Segment && val.id > 0 && val.id <= segments.size(), "invalid stelem");
                auto& vec = seg_arrays[arr.id - 1];
                check(idx >= 0 && static_cast<size_t>(idx) < vec.size(), "stelem index out of range");
                vec[static_cast<size_t>(idx)] = segments[val.id - 1];
                break;
            }

            case 0x7a: { // throw
                const auto ex_val = pop();
                check(ex_val.tag == VTag::ExceptionObj && ex_val.id > 0 && ex_val.id <= exceptions.size(),
                      "invalid throw operand");
                throw_exception(method, ins, exceptions[ex_val.id - 1]);
            }

            case 0xd0: { // ldtoken
                Val h{};
                h.tag = VTag::TypeHandle;
                h.id = resolve_type_token(ins.operand, margs, targ);
                push(h);
                break;
            }

            case 0xfe0f: { // localloc
                const uint64_t bytes = as_u64(pop());
                check(bytes > 0 && bytes <= 8192 && (bytes & 1u) == 0, "invalid localloc size");
                const uint32_t cid = chars.create(static_cast<int32_t>(bytes / 2));
                Val r{};
                r.tag = VTag::CharRef;
                r.mem = MemKind::Chars;
                r.writable = true;
                r.scale = 2;
                r.id = cid;
                r.offset = 0;
                push(r);
                break;
            }

            case 0xfe15: { // initobj
                const auto addr = pop();
                if (addr.tag == VTag::VsbCharsAddr) {
                    vsbs[addr.id].chars = Val::empty();
                    break;
                }
                if (addr.tag == VTag::DishCharsAddr) {
                    dishes[addr.id].chars = Val::empty();
                    break;
                }
                check(addr.tag == VTag::SlotAddr, "initobj requires slot address");
                auto& dst = slot_at(addr.id);
                if (ins.operand == prog.vsb_type) {
                    const uint32_t idx = init_vsb_slot(dst);
                    vsbs[idx] = {};
                } else if (ins.operand == prog.two_objs_type) {
                    obj_bufs.emplace_back(2);
                    dst = {};
                    dst.tag = VTag::ObjBuf;
                    dst.id = static_cast<uint32_t>(obj_bufs.size());
                    dst.count = 2;
                } else if (ins.operand == prog.three_objs_type) {
                    obj_bufs.emplace_back(3);
                    dst = {};
                    dst.tag = VTag::ObjBuf;
                    dst.id = static_cast<uint32_t>(obj_bufs.size());
                    dst.count = 3;
                } else if ((ins.operand >> 24) == 27) {
                    const auto it = prog.type_specs.find(ins.operand);
                    check(it != prog.type_specs.end(), "unknown initobj TypeSpec");
                    const auto vk = it->second.var_kind;
                    if (vk == 4 || vk == 5) {
                        dst = {};
                        dst.tag = VTag::CharSpan;
                        dst.mem = MemKind::None;
                        dst.writable = (vk == 5);
                    } else if (vk == 6) {
                        dst = {};
                        dst.tag = VTag::ObjSpan;
                    } else {
                        dst = Val::empty();
                    }
                } else {
                    dst = Val::empty();
                }
                break;
            }

            case 0xfe1c: { // sizeof
                const uint32_t ty = resolve_type_token(ins.operand, margs, targ);
                if (ty == prog.char_type || ty == prog.int16_type || ty == prog.uint16_type) push(Val::i32(2));
                else if (ty == prog.byte_type || ty == prog.sbyte_type || ty == prog.bool_type) push(Val::i32(1));
                else if (ty == prog.int32_type || ty == prog.uint32_type) push(Val::i32(4));
                else if (ty == prog.int64_type || ty == prog.uint64_type) push(Val::i32(8));
                else fail(5, "unsupported sizeof type");
                break;
            }

            case 0x7e: { // ldsfld
                const auto it = prog.fields.find(ins.operand);
                check(it != prog.fields.end(), "unbound static field");
                if (it->second == FieldKind::StringEmpty) {
                    push(Val::str(strings.create(u"")));
                } else if (it->second == FieldKind::ListEmptyArray) {
                    Val a{};
                    a.tag = VTag::SegArray;
                    a.id = 1; // pre-populated empty segment array
                    push(a);
                } else {
                    fail(5, "unsupported static field load");
                }
                break;
            }

            case 0x7b: case 0x7c: { // ldfld / ldflda
                const auto owner = pop();
                const auto it = prog.fields.find(ins.operand);
                check(it != prog.fields.end(), "unbound instance field");
                const bool addr = (op == 0x7c);
                const auto deref = [&](const Val& v) -> Val& {
                    check(v.tag == VTag::SlotAddr, "struct field requires slot address");
                    return slot_at(v.id);
                };
                switch (it->second) {
                case FieldKind::CfSegments: {
                    check(owner.tag == VTag::Composite && !addr, "Cf._segments");
                    const auto& cf = get_composite(owner.id);
                    seg_arrays.push_back(cf.segments);
                    Val a{};
                    a.tag = VTag::SegArray;
                    a.id = static_cast<uint32_t>(seg_arrays.size());
                    push(a);
                    break;
                }
                case FieldKind::CfLiteralLength:
                    check(owner.tag == VTag::Composite && !addr, "Cf._literalLength");
                    push(Val::i32(static_cast<uint32_t>(get_composite(owner.id).literal_length)));
                    break;
                case FieldKind::CfFormattedCount:
                    check(owner.tag == VTag::Composite && !addr, "Cf._formattedCount");
                    push(Val::i32(static_cast<uint32_t>(get_composite(owner.id).formatted_count)));
                    break;
                case FieldKind::CfArgsRequired:
                    check(owner.tag == VTag::Composite && !addr, "Cf._argsRequired");
                    push(Val::i32(static_cast<uint32_t>(get_composite(owner.id).args_required)));
                    break;
                case FieldKind::CfFormat:
                    check(owner.tag == VTag::Composite && !addr, "Cf.Format");
                    push(Val::str(get_composite(owner.id).format_str));
                    break;

                case FieldKind::VsbArray: {
                    const uint32_t idx = init_vsb_slot(deref(owner));
                    Val a{};
                    if (vsbs[idx].array_id) {
                        a.tag = VTag::CharArray;
                        a.id = vsbs[idx].array_id;
                        a.count = vsbs[idx].ticket;
                    }
                    push(a);
                    break;
                }
                case FieldKind::VsbChars: {
                    const uint32_t idx = init_vsb_slot(deref(owner));
                    if (addr) {
                        Val a{};
                        a.tag = VTag::VsbCharsAddr;
                        a.id = idx;
                        push(a);
                    } else {
                        push(vsbs[idx].chars);
                    }
                    break;
                }
                case FieldKind::VsbPos: {
                    const uint32_t idx = init_vsb_slot(deref(owner));
                    push(Val::i32(vsbs[idx].pos));
                    break;
                }

                case FieldKind::DishProvider: {
                    const uint32_t idx = init_dish_slot(deref(owner));
                    push(Val::provider(dishes[idx].provider));
                    break;
                }
                case FieldKind::DishArray: {
                    const uint32_t idx = init_dish_slot(deref(owner));
                    Val a{};
                    if (dishes[idx].array_id) {
                        a.tag = VTag::CharArray;
                        a.id = dishes[idx].array_id;
                        a.count = dishes[idx].ticket;
                    }
                    push(a);
                    break;
                }
                case FieldKind::DishChars: {
                    const uint32_t idx = init_dish_slot(deref(owner));
                    if (addr) {
                        Val a{};
                        a.tag = VTag::DishCharsAddr;
                        a.id = idx;
                        push(a);
                    } else {
                        push(dishes[idx].chars);
                    }
                    break;
                }
                case FieldKind::DishPos: {
                    const uint32_t idx = init_dish_slot(deref(owner));
                    push(Val::i32(dishes[idx].pos));
                    break;
                }
                case FieldKind::DishHasCustom: {
                    const uint32_t idx = init_dish_slot(deref(owner));
                    push(Val::i32(dishes[idx].has_custom ? 1u : 0u));
                    break;
                }

                case FieldKind::SpanRef: {
                    const Val& sp = owner.tag == VTag::SlotAddr ? slot_at(owner.id) :
                                    owner.tag == VTag::VsbCharsAddr ? vsbs[owner.id].chars :
                                    owner.tag == VTag::DishCharsAddr ? dishes[owner.id].chars : owner;
                    if (sp.tag == VTag::CharSpan) {
                        Val r{};
                        r.tag = VTag::CharRef;
                        r.mem = sp.mem;
                        r.writable = sp.writable;
                        r.scale = 2;
                        r.id = sp.id;
                        r.offset = sp.offset;
                        push(r);
                    } else if (sp.tag == VTag::ObjSpan) {
                        if (sp.bits == 1) {
                            push(Val::slot_addr(sp.id));
                        } else {
                            Val r{};
                            r.tag = VTag::ObjRef;
                            r.id = sp.id;
                            r.offset = sp.offset;
                            push(r);
                        }
                    } else {
                        Val r{};
                        r.tag = VTag::CharRef;
                        r.mem = MemKind::None;
                        push(r);
                    }
                    break;
                }
                case FieldKind::SpanLen: {
                    const Val& sp = owner.tag == VTag::SlotAddr ? slot_at(owner.id) :
                                    owner.tag == VTag::VsbCharsAddr ? vsbs[owner.id].chars :
                                    owner.tag == VTag::DishCharsAddr ? dishes[owner.id].chars : owner;
                    if (sp.tag == VTag::CharSpan || sp.tag == VTag::ObjSpan) push(Val::i32(sp.count));
                    else push(Val::i32(0));
                    break;
                }

                case FieldKind::TupleItem1:
                case FieldKind::TupleItem2:
                case FieldKind::TupleItem3:
                case FieldKind::TupleItem4: {
                    const Val& tv = owner.tag == VTag::SlotAddr ? slot_at(owner.id) : owner;
                    check(tv.tag == VTag::Segment && tv.id > 0 && tv.id <= segments.size(), "Tuple4 field");
                    const auto& seg = segments[tv.id - 1];
                    if (it->second == FieldKind::TupleItem1) push(Val::str(seg.literal));
                    else if (it->second == FieldKind::TupleItem2) push(Val::i32(static_cast<uint32_t>(seg.arg_index)));
                    else if (it->second == FieldKind::TupleItem3) push(Val::i32(static_cast<uint32_t>(seg.alignment)));
                    else push(Val::str(seg.format));
                    break;
                }

                case FieldKind::ListItems: {
                    check(owner.tag == VTag::SegList && owner.id > 0 && owner.id <= seg_lists.size(), "List._items");
                    Val a{};
                    a.tag = VTag::SegArray;
                    a.id = seg_lists[owner.id - 1].items_id;
                    push(a);
                    break;
                }
                case FieldKind::ListSize: {
                    check(owner.tag == VTag::SegList && owner.id > 0 && owner.id <= seg_lists.size(), "List._size");
                    push(Val::i32(static_cast<uint32_t>(seg_lists[owner.id - 1].size)));
                    break;
                }
                case FieldKind::ListVersion: {
                    check(owner.tag == VTag::SegList && owner.id > 0 && owner.id <= seg_lists.size(), "List._version");
                    push(Val::i32(static_cast<uint32_t>(seg_lists[owner.id - 1].version)));
                    break;
                }

                case FieldKind::StringFirstChar: {
                    check(owner.tag == VTag::String && owner.id != 0, "String._firstChar on null");
                    Val r{};
                    r.tag = VTag::CharRef;
                    r.mem = owner.pending ? MemKind::PendingString : MemKind::String;
                    r.writable = owner.pending;
                    r.scale = 2;
                    r.id = owner.id;
                    r.offset = 0;
                    push(r);
                    break;
                }
                case FieldKind::StringLength: {
                    check(owner.tag == VTag::String && owner.id != 0, "String._stringLength on null");
                    const uint32_t len = owner.pending
                        ? static_cast<uint32_t>(pending_strings[owner.id - 1].size())
                        : static_cast<uint32_t>(strings.text(owner.id).size());
                    push(Val::i32(len));
                    break;
                }
                default:
                    fail(5, "unsupported field load");
                }
                break;
            }

            case 0x7d: { // stfld
                const auto val = pop();
                const auto owner = pop();
                const auto it = prog.fields.find(ins.operand);
                check(it != prog.fields.end(), "unbound stfld");
                switch (it->second) {
                case FieldKind::CfSegments: {
                    check(owner.tag == VTag::Composite && val.tag == VTag::SegArray &&
                          val.id > 0 && val.id <= seg_arrays.size(), "stfld Cf._segments");
                    get_local_composite(owner.id).segments = seg_arrays[val.id - 1];
                    break;
                }
                case FieldKind::CfLiteralLength:
                    get_local_composite(owner.id).literal_length = as_i32(val);
                    break;
                case FieldKind::CfFormattedCount:
                    get_local_composite(owner.id).formatted_count = as_i32(val);
                    break;
                case FieldKind::CfArgsRequired:
                    get_local_composite(owner.id).args_required = as_i32(val);
                    break;
                case FieldKind::CfFormat:
                    get_local_composite(owner.id).format_str = ensure_string(val);
                    break;

                case FieldKind::VsbArray: {
                    check(owner.tag == VTag::SlotAddr, "stfld Vsb._array");
                    const uint32_t idx = init_vsb_slot(slot_at(owner.id));
                    if (val.tag == VTag::Empty) { vsbs[idx].array_id = 0; vsbs[idx].ticket = 0; }
                    else { check(val.tag == VTag::CharArray, "VSB array must be CharArray"); vsbs[idx].array_id = val.id; vsbs[idx].ticket = val.count; }
                    break;
                }
                case FieldKind::VsbChars: {
                    check(owner.tag == VTag::SlotAddr, "stfld Vsb._chars");
                    const uint32_t idx = init_vsb_slot(slot_at(owner.id));
                    vsbs[idx].chars = val;
                    break;
                }
                case FieldKind::VsbPos: {
                    check(owner.tag == VTag::SlotAddr, "stfld Vsb._pos");
                    const uint32_t idx = init_vsb_slot(slot_at(owner.id));
                    vsbs[idx].pos = as_u32(val);
                    break;
                }

                case FieldKind::DishProvider: {
                    check(owner.tag == VTag::SlotAddr, "stfld Dish._provider");
                    const uint32_t idx = init_dish_slot(slot_at(owner.id));
                    dishes[idx].provider = (val.tag == VTag::Provider) ? val.id : 0u;
                    break;
                }
                case FieldKind::DishArray: {
                    check(owner.tag == VTag::SlotAddr, "stfld Dish._array");
                    const uint32_t idx = init_dish_slot(slot_at(owner.id));
                    if (val.tag == VTag::Empty) { dishes[idx].array_id = 0; dishes[idx].ticket = 0; }
                    else { check(val.tag == VTag::CharArray, "DISH array must be CharArray"); dishes[idx].array_id = val.id; dishes[idx].ticket = val.count; }
                    break;
                }
                case FieldKind::DishChars: {
                    check(owner.tag == VTag::SlotAddr, "stfld Dish._chars");
                    const uint32_t idx = init_dish_slot(slot_at(owner.id));
                    dishes[idx].chars = val;
                    break;
                }
                case FieldKind::DishPos: {
                    check(owner.tag == VTag::SlotAddr, "stfld Dish._pos");
                    const uint32_t idx = init_dish_slot(slot_at(owner.id));
                    dishes[idx].pos = as_u32(val);
                    break;
                }
                case FieldKind::DishHasCustom: {
                    check(owner.tag == VTag::SlotAddr, "stfld Dish._hasCustom");
                    const uint32_t idx = init_dish_slot(slot_at(owner.id));
                    dishes[idx].has_custom = (as_u32(val) != 0);
                    break;
                }

                case FieldKind::SpanRef: {
                    check(owner.tag == VTag::SlotAddr, "stfld Span._reference");
                    auto& sp = slot_at(owner.id);
                    if (val.tag == VTag::CharRef) {
                        sp.tag = VTag::CharSpan;
                        sp.mem = val.mem;
                        sp.writable = (node.fn.owner == prog.span_type);
                        sp.id = val.id;
                        sp.offset = val.offset;
                    } else if (val.tag == VTag::ObjRef) {
                        sp.tag = VTag::ObjSpan;
                        sp.id = val.id;
                        sp.offset = val.offset;
                        sp.bits = 0;
                    } else if (val.tag == VTag::SlotAddr) {
                        sp.tag = VTag::ObjSpan;
                        sp.id = val.id;
                        sp.offset = 0;
                        sp.bits = 1; // single-slot in-ref
                    } else {
                        fail(3, "unsupported Span._reference store");
                    }
                    break;
                }
                case FieldKind::SpanLen: {
                    check(owner.tag == VTag::SlotAddr, "stfld Span._length");
                    slot_at(owner.id).count = as_u32(val);
                    break;
                }

                case FieldKind::TupleItem1:
                case FieldKind::TupleItem2:
                case FieldKind::TupleItem3:
                case FieldKind::TupleItem4: {
                    check(owner.tag == VTag::SlotAddr, "stfld Tuple4");
                    const uint32_t idx = init_seg_slot(slot_at(owner.id));
                    if (it->second == FieldKind::TupleItem1) segments[idx].literal = ensure_string(val);
                    else if (it->second == FieldKind::TupleItem2) segments[idx].arg_index = as_i32(val);
                    else if (it->second == FieldKind::TupleItem3) segments[idx].alignment = as_i32(val);
                    else segments[idx].format = ensure_string(val);
                    break;
                }

                case FieldKind::ListItems:
                    check(owner.tag == VTag::SegList && owner.id > 0 && owner.id <= seg_lists.size() &&
                          val.tag == VTag::SegArray, "stfld List._items");
                    seg_lists[owner.id - 1].items_id = val.id;
                    break;
                case FieldKind::ListSize:
                    check(owner.tag == VTag::SegList && owner.id > 0 && owner.id <= seg_lists.size(), "stfld List._size");
                    seg_lists[owner.id - 1].size = as_i32(val);
                    break;
                case FieldKind::ListVersion:
                    check(owner.tag == VTag::SegList && owner.id > 0 && owner.id <= seg_lists.size(), "stfld List._version");
                    seg_lists[owner.id - 1].version = as_i32(val);
                    break;

                case FieldKind::StringFirstChar:
                    check(owner.tag == VTag::String && owner.pending && owner.id > 0 &&
                          owner.id <= pending_strings.size() && !pending_strings[owner.id - 1].empty(),
                          "stfld String._firstChar");
                    pending_strings[owner.id - 1][0] = static_cast<char16_t>(as_u32(val) & 0xffffu);
                    break;

                default:
                    fail(5, "unsupported field store");
                }
                break;
            }

            case 0x28: case 0x6f: case 0x73: { // call / callvirt / newobj
                // 1. Handle constrained calls (0xFE16 prefix)
                if (ins.constraint) {
                    const uint32_t cty = resolve_type_token(ins.constraint, margs, targ);
                    if (ins.operand == prog.obj_to_string) {
                        const auto recv = pop();
                        if (ins.constraint == prog.vsb_type) {
                            push(call_managed(method, ins, prog.vsb_to_string, {recv}, {}, 0, depth));
                        } else if ((ins.constraint >> 24) == 27 && prog.type_specs.count(ins.constraint) &&
                                   prog.type_specs.at(ins.constraint).var_kind == 5) {
                            push(call_managed(method, ins, prog.span_to_string, {recv}, {}, 3, depth));
                        } else if ((ins.constraint >> 24) == 27 && prog.type_specs.count(ins.constraint) &&
                                   prog.type_specs.at(ins.constraint).var_kind == 4) {
                            push(call_managed(method, ins, prog.ros_to_string, {recv}, {}, 3, depth));
                        } else {
                            check(recv.tag == VTag::SlotAddr, "constrained ToString requires slot address");
                            if (cty == prog.bool_type) {
                                push(call_managed(method, ins, prog.bool_to_string, {recv}, {}, 0, depth));
                            } else if (cty == prog.string_type) {
                                const uint32_t sid = ensure_string(slot_at(recv.id));
                                push(call_managed(method, ins, prog.str_to_string, {Val::str(sid)}, {}, 0, depth));
                            } else if (cty == prog.obj_type) {
                                push(call_object_to_string(method, ins, to_obj(slot_at(recv.id)), depth));
                            } else {
                                fail(5, "unsupported constrained Object.ToString");
                            }
                        }
                        break;
                    }
                    const auto mr_it = prog.constrained_refs.find(ins.operand);
                    check(mr_it != prog.constrained_refs.end(), "unbound constrained MemberRef");
                    if (mr_it->second == "op_Equality") {
                        const auto b = pop(); const auto a = pop();
                        push(call_managed(method, ins, prog.int16_op_eq, {a, b}, {}, 0, depth));
                        break;
                    }
                    if (mr_it->second == "NegateIfNeeded") {
                        const auto a = pop();
                        push(call_managed(method, ins, prog.dont_negate_fn, {a}, {}, 0, depth));
                        break;
                    }
                    fail(5, "unsupported constrained call");
                }

                // 2. Interface / virtual dispatch on ISpanFormattable, IFormattable, IFormatProvider, Object.ToString
                if (op == 0x6f && ins.operand == prog.ispan_try_format) {
                    const auto prov = pop();
                    const auto fmt = pop();
                    const auto written = pop();
                    const auto dst = pop();
                    const auto recv = pop();
                    push(call_span_formattable(method, ins, to_obj(recv), dst, written, fmt, prov, depth));
                    break;
                }
                if (op == 0x6f && ins.operand == prog.iformattable_to_string) {
                    const auto prov = pop();
                    const auto fmt = pop();
                    const auto recv = pop();
                    push(call_iformattable_to_string(method, ins, to_obj(recv), fmt, prov, depth));
                    break;
                }
                if (op == 0x6f && ins.operand == prog.ifmt_get_format) {
                    const auto ty = pop();
                    const auto prov = pop();
                    check(prov.tag == VTag::Provider && prov.id != 0, "null IFormatProvider.GetFormat");
                    const uint32_t impl_tok = (prov.id & 0x10000u) ? prog.nfi_get_format : prog.culture_get_format;
                    push(call_managed(method, ins, impl_tok, {prov, ty}, {}, 0, depth));
                    break;
                }
                if (op == 0x6f && ins.operand == prog.obj_to_string) {
                    const auto recv = pop();
                    push(call_object_to_string(method, ins, to_obj(recv), depth));
                    break;
                }

                // 3. Resolve MethodDef / MemberRef / MethodSpec
                uint32_t target_tok = 0;
                std::array<uint8_t, 3> callee_margs{};
                uint8_t callee_targ = targ;
                const auto resolve_arg_tag = [&](uint8_t a) -> uint8_t {
                    if (a == 0xfdu) return margs[0];
                    if (a == 0xfeu) return margs[1];
                    if (a == 0xffu) return margs[2];
                    if (a == 0xfcu) return targ;
                    return a;
                };
                if ((ins.operand >> 24) == 6) {
                    target_tok = ins.operand;
                } else if ((ins.operand >> 24) == 10) {
                    const auto it = prog.member_ref_methods.find(ins.operand);
                    check(it != prog.member_ref_methods.end(), "unbound MemberRef call");
                    target_tok = it->second.method_token;
                    if (it->second.elem_tag) callee_targ = resolve_arg_tag(it->second.elem_tag);
                } else if ((ins.operand >> 24) == 43) {
                    const auto it = prog.method_specs.find(ins.operand);
                    check(it != prog.method_specs.end(), "unbound MethodSpec call");
                    target_tok = it->second.method_token;
                    for (uint8_t k = 0; k < 3; ++k) callee_margs[k] = resolve_arg_tag(it->second.args[k]);
                } else {
                    fail(5, "unsupported call token kind");
                }

                const auto& cnode = prog.node(target_tok);
                if (cnode.service != Service::None) {
                    const Val sres = execute_service(method, ins, cnode, callee_margs, callee_targ, stack, depth);
                    if (cnode.has_return || op == 0x73) push(sres);
                    break;
                }

                const bool is_newobj = (op == 0x73);
                const uint32_t pop_count = is_newobj ? (cnode.arg_count - 1u) : cnode.arg_count;
                std::vector<Val> cargs(cnode.arg_count);
                for (uint32_t i = pop_count; i > 0; --i) {
                    cargs[is_newobj ? i : (i - 1)] = pop();
                }

                uint32_t new_slot = 0;
                bool allocated_slot = false;
                if (is_newobj) {
                    if (cnode.is_list_ctor) {
                        seg_lists.emplace_back();
                        Val lv{};
                        lv.tag = VTag::SegList;
                        lv.id = static_cast<uint32_t>(seg_lists.size());
                        cargs[0] = lv;
                    } else if (cnode.is_cf_ctor) {
                        local_composites.emplace_back();
                        Val cv{};
                        cv.tag = VTag::Composite;
                        cv.id = 0x80000000u | static_cast<uint32_t>(local_composites.size());
                        cargs[0] = cv;
                    } else {
                        new_slot = static_cast<uint32_t>(slots.size());
                        slots.push_back(Val::empty());
                        cargs[0] = Val::slot_addr(new_slot);
                        allocated_slot = true;
                    }
                } else if (op == 0x6f && cnode.instance) {
                    // Null-check reference-type virtual calls (e.g. String.get_Length, CompositeFormat.get_Format)
                    if (!is_truthy(cargs[0])) {
                        throw_exception(method, ins, {"System.NullReferenceException", 0, 0, -2147467261});
                    }
                }

                Val res{};
                try {
                    res = call_managed(method, ins, target_tok, cargs, callee_margs, callee_targ, depth);
                } catch (...) {
                    if (allocated_slot) slots.resize(new_slot);
                    throw;
                }

                if (is_newobj) {
                    if (allocated_slot) {
                        const Val created = slots[new_slot];
                        slots.resize(new_slot);
                        push(created);
                    } else {
                        push(cargs[0]);
                    }
                } else if (cnode.has_return) {
                    push(res);
                }
                break;
            }

            default:
                fail(5, "unsupported IL opcode in String.Format");
            }
            pc = next_pc;
        }
        fail(3, "missing ret in CoreLib String.Format method");
    }
};
