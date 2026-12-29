namespace novaclr::vm::typed {
namespace path_il {

enum class MemKind : uint8_t {
    None,
    InputSpan,
    OutputSpan,
    String,
    PendingString,
    StackAlloc,
    PooledArray,
};

enum class Tag : uint8_t {
    Empty,
    Int,
    Native,
    UInt64,
    String,
    StringArray,
    CharArray,
    CharRef,
    StringRef,
    Span,
    StringSpan,
    SlotAddr,
    Vsb,
    JoinState,
    Delegate,
    Closure,
    Pool,
    TypeObj,
    TypeHandle,
    ExceptionObj,
    OutIntRef,
};

struct Val {
    Tag tag = Tag::Empty;
    MemKind mem = MemKind::None;
    bool writable = false;
    bool pending = false;
    uint8_t scale = 2;       // 1 = byte, 2 = char/int16
    uint32_t id = 0;         // StringPool id / Chars id / buffer index / slot index / type id
    uint32_t offset = 0;     // element or byte offset
    uint32_t count = 0;      // span length or array ticket
    uint64_t bits = 0;       // numeric payload / frame-encoded slot address

    static Val i32(uint32_t v) {
        Val x{};
        x.tag = Tag::Int;
        x.bits = v;
        return x;
    }
    static Val native(uint64_t v) {
        Val x{};
        x.tag = Tag::Native;
        x.bits = v;
        return x;
    }
    static Val u64(uint64_t v) {
        Val x{};
        x.tag = Tag::UInt64;
        x.bits = v;
        return x;
    }
    static Val str(uint32_t sid, bool is_pending = false) {
        Val x{};
        x.tag = Tag::String;
        x.id = sid;
        x.pending = is_pending;
        return x;
    }
};

struct VsbState {
    uint32_t array_id = 0;
    uint32_t ticket = 0;
    Val chars{};
    uint32_t pos = 0;
};

struct JoinStateData {
    uint64_t ptr[4]{};
    uint8_t sep[3]{};
};

struct ExceptionData {
    const char* type_name = nullptr;
    uint32_t message = 0;
    uint32_t param = 0;
    int32_t hresult = 0;
};

struct Run {
    const Graph& graph;
    const std::vector<LinkedPath::Input>& inputs;
    StringPool& strings;
    Chars& chars;
    LinkedInterpolation::NumberStatics& pool_statics;
    uint64_t& budget;
    const LinkedPath::Trace& trace;
    const LinkedPath::Resource& resource;

    // Flat slot arena so SlotAddr (index into slots) stays valid across calls
    // within the synchronous invocation (including JoinInternalState span ptrs).
    std::vector<Val> slots;
    std::vector<std::vector<char16_t>> scratch_buffers;
    std::vector<VsbState> vsbs;
    std::vector<JoinStateData> join_states;
    std::vector<ExceptionData> exceptions;
    LinkedStringConstruction pending_string{};
    bool has_pending = false;
    uint32_t pending_owner_method = 0;
    uint32_t out_chars_written = 0;
    uint32_t active_method = 0;
    uint32_t active_il = 0;
    std::vector<uint32_t> leased_tickets;

    [[noreturn]] void fail(int32_t status, const char* reason) const {
        throw ir::Error{status, active_method, active_il, reason, &graph.core.image};
    }

    void check(bool ok, const char* reason = "invalid linked path state") const {
        if (!ok) fail(3, reason);
    }

    Val& slot_at(uint32_t index) {
        check(index < slots.size(), "path slot address out of range");
        return slots[index];
    }

    uint32_t char_capacity(MemKind mem, uint32_t id) const {
        switch (mem) {
        case MemKind::None: return 0;
        case MemKind::InputSpan:
        case MemKind::OutputSpan:
            check(id < inputs.size(), "invalid path input span id");
            return inputs[id].count;
        case MemKind::String:
            return id ? static_cast<uint32_t>(strings.text(id).size()) : 0u;
        case MemKind::PendingString:
            check(has_pending, "missing pending path string");
            return pending_string.length();
        case MemKind::StackAlloc:
            check(id < scratch_buffers.size(), "invalid path scratch id");
            return static_cast<uint32_t>(scratch_buffers[id].size());
        case MemKind::PooledArray:
            return id ? chars.size(id) : 0u;
        }
        fail(3, "unknown path storage kind");
    }

    char16_t read_char(MemKind mem, uint32_t id, uint32_t index) const {
        check(index < char_capacity(mem, id), "path char read out of bounds");
        switch (mem) {
        case MemKind::InputSpan:
        case MemKind::OutputSpan: {
            const auto& in = inputs[id];
            if (in.kind == Kind::CharSpan) return chars.read(in.id, in.index + index);
            return chars.view(in.id, in.index, in.count, strings)[index];
        }
        case MemKind::String:
            return strings.text(id)[index];
        case MemKind::StackAlloc:
            return scratch_buffers[id][index];
        case MemKind::PooledArray:
            return chars.read(id, index);
        default:
            fail(3, "unreadable path storage");
        }
    }

    void write_char(MemKind mem, uint32_t id, uint32_t index, char16_t ch) {
        check(index < char_capacity(mem, id), "path char write out of bounds");
        switch (mem) {
        case MemKind::OutputSpan: {
            const auto& in = inputs[id];
            check(in.kind == Kind::CharSpan && in.id != 0, "readonly path destination");
            chars.write(in.id, in.index + index, ch);
            return;
        }
        case MemKind::PendingString: {
            auto* dst = pending_string.region(index, 1);
            dst[0] = static_cast<unsigned char>(ch & 0xffu);
            dst[1] = static_cast<unsigned char>((ch >> 8) & 0xffu);
            return;
        }
        case MemKind::StackAlloc:
            scratch_buffers[id][index] = ch;
            return;
        case MemKind::PooledArray:
            check(id != 0, "null pooled char array");
            chars.write(id, index, ch);
            return;
        default:
            fail(3, "immutable path storage write");
        }
    }

    std::u16string copy_chars(MemKind mem, uint32_t id, uint32_t offset, uint32_t count) const {
        const auto cap = char_capacity(mem, id);
        check(offset <= cap && count <= cap - offset, "path char copy out of range");
        std::u16string out;
        out.resize(count);
        if (!count) return out;
        switch (mem) {
        case MemKind::InputSpan:
        case MemKind::OutputSpan: {
            const auto& in = inputs[id];
            if (in.kind == Kind::CharSpan) {
                const auto view = chars.array(in.id).substr(in.index + offset, count);
                std::copy(view.begin(), view.end(), out.begin());
            } else {
                const auto view = chars.view(in.id, in.index, in.count, strings).substr(offset, count);
                std::copy(view.begin(), view.end(), out.begin());
            }
            return out;
        }
        case MemKind::String: {
            const auto& s = strings.text(id);
            std::copy(s.begin() + offset, s.begin() + offset + count, out.begin());
            return out;
        }
        case MemKind::StackAlloc: {
            const auto& b = scratch_buffers[id];
            std::copy(b.begin() + offset, b.begin() + offset + count, out.begin());
            return out;
        }
        case MemKind::PooledArray: {
            const auto view = chars.array(id).substr(offset, count);
            std::copy(view.begin(), view.end(), out.begin());
            return out;
        }
        default:
            fail(3, "invalid path copy source");
        }
    }

    void write_chars_memmove(const Val& dst_ref, const Val& src_ref, uint64_t byte_count, uint32_t depth) {
        check(dst_ref.tag == Tag::CharRef && src_ref.tag == Tag::CharRef && dst_ref.writable &&
              (byte_count & 1u) == 0 && (dst_ref.offset & 1u) == 0 && (src_ref.offset & 1u) == 0 &&
              graph.byte_move != nullptr, "invalid path Memmove arguments");
        const auto char_count = static_cast<uint32_t>(byte_count / 2);
        const auto dst_off = dst_ref.offset / 2;
        const auto src_off = src_ref.offset / 2;
        const auto dst_cap = char_capacity(dst_ref.mem, dst_ref.id);
        check(dst_off <= dst_cap && char_count <= dst_cap - dst_off, "path Memmove destination overflow");
        std::u16string src_copy = copy_chars(src_ref.mem, src_ref.id, src_off, char_count);
        LinkedByteMove::Trace bm_trace;
        if (trace) {
            bm_trace = [&](const Method& parent, const Instruction& site, const Method& child, const char* ev) {
                trace(parent, site, child, ev);
            };
        }
        if (dst_ref.mem == MemKind::PendingString) {
            auto* raw_dst = pending_string.region(dst_off, char_count);
            graph.byte_move->run(reinterpret_cast<const unsigned char*>(src_copy.data()), raw_dst,
                                 static_cast<size_t>(byte_count), budget, depth, bm_trace);
            return;
        }
        std::u16string dst_buf(char_count, u'\0');
        graph.byte_move->run(reinterpret_cast<const unsigned char*>(src_copy.data()),
                             reinterpret_cast<unsigned char*>(dst_buf.data()),
                             static_cast<size_t>(byte_count), budget, depth, bm_trace);
        if (!char_count) return;
        if (dst_ref.mem == MemKind::OutputSpan) {
            const auto& in = inputs[dst_ref.id];
            chars.copy(in.id, in.index + dst_off, dst_buf);
        } else if (dst_ref.mem == MemKind::StackAlloc) {
            std::copy(dst_buf.begin(), dst_buf.end(), scratch_buffers[dst_ref.id].begin() + dst_off);
        } else if (dst_ref.mem == MemKind::PooledArray) {
            chars.copy(dst_ref.id, dst_off, dst_buf);
        } else {
            fail(3, "unsupported path Memmove destination");
        }
    }

    uint32_t type_token_for(TypeKind tk, uint8_t elem_tag) const {
        switch (tk) {
        case TypeKind::Char: return graph.types.char_type;
        case TypeKind::Byte: return graph.types.byte_type;
        case TypeKind::Int16: return graph.types.i16_type;
        case TypeKind::String: return graph.types.string_type;
        case TypeKind::RuntimeType: return graph.types.runtime_type;
        case TypeKind::TypeVar0:
        case TypeKind::MethodVar0:
            if (elem_tag == tag_char) return graph.types.char_type;
            if (elem_tag == tag_i16) return graph.types.i16_type;
            if (elem_tag == tag_string_ref) return graph.types.string_type;
            fail(5, "unsupported generic type token in path");
        default:
            fail(5, "unsupported type token in path");
        }
    }

    uint32_t init_vsb_slot(Val& target) {
        if (target.tag != Tag::Vsb || !target.id) {
            vsbs.emplace_back();
            target = {};
            target.tag = Tag::Vsb;
            target.id = static_cast<uint32_t>(vsbs.size());
        }
        return target.id - 1;
    }

    uint32_t init_join_state_slot(Val& target) {
        if (target.tag != Tag::JoinState || !target.id) {
            join_states.emplace_back();
            target = {};
            target.tag = Tag::JoinState;
            target.id = static_cast<uint32_t>(join_states.size());
        }
        return target.id - 1;
    }

    void cleanup_leases() {
        for (const auto ticket : leased_tickets) {
            pool_statics.live.erase(ticket);
        }
        leased_tickets.clear();
    }

    void untrack_lease(uint32_t ticket) {
        auto it = std::find(leased_tickets.begin(), leased_tickets.end(), ticket);
        if (it != leased_tickets.end()) leased_tickets.erase(it);
    }

    LinkedInterpolation::BuilderObserver make_pool_observer() const {
        if (!trace) return {};
        return [this](const Image&, const Method& caller, const Instruction& site,
                      const Method& callee, const char* ev) {
            trace(caller, site, callee, ev);
        };
    }

    [[noreturn]] void throw_exception(const Method& method, const Instruction& ins, const ExceptionData& ex) {
        if (trace) trace(method, ins, method, "throw");
        LinkedPath::Failure failure{};
        failure.status = 6;
        failure.token = method.token;
        failure.il_offset = ins.il;
        failure.reason = ex.type_name ? ex.type_name : "System.Exception";
        failure.image = &graph.core.image;
        failure.parameter = ex.param;
        failure.message = ex.message;
        failure.hresult = ex.hresult;
        throw failure;
    }

    Val execute_service(const Body& node, const Instruction& ins, const Edge& edge,
                        std::vector<Val>& stack, uint32_t depth) {
        const auto& callee = *edge.callee;
        const auto pop = [&]() {
            check(!stack.empty(), "path service stack underflow");
            Val v = stack.back();
            stack.pop_back();
            return v;
        };
        const auto record = [&](const char* ev) {
            if (trace) trace(*node.function.method, ins, callee, ev);
        };

        switch (edge.kind) {
        case EdgeKind::FastAllocate: {
            const auto len_val = pop();
            const auto mt = pop();
            check(mt.tag == Tag::TypeHandle && mt.id == graph.types.string_type &&
                  (len_val.tag == Tag::Native || len_val.tag == Tag::Int) && len_val.bits <= INT32_MAX,
                  "invalid FastAllocateString call");
            record("service");
            pending_string.allocate(strings, static_cast<uint32_t>(len_val.bits));
            has_pending = true;
            return Val::str(0, true);
        }
        case EdgeKind::NewStringFromSpan: {
            const auto sp = pop();
            check(sp.tag == Tag::Span, "invalid String(ReadOnlySpan<char>) operand");
            record("service");
            if (!sp.count) return Val::str(strings.create(u""));
            auto text = copy_chars(sp.mem, sp.id, sp.offset, sp.count);
            return Val::str(strings.create(text));
        }
        case EdgeKind::ResourceLookup: {
            const auto key = pop();
            check(key.tag == Tag::String && key.id != 0, "invalid SR.GetResourceString key");
            record("service");
            const auto text_id = resource(graph.core, key.id);
            check(text_id != 0, "missing CoreLib SR resource");
            return Val::str(text_id);
        }
        case EdgeKind::IsKnownConstant:
            (void)pop();
            record("service");
            return Val::i32(0);
        case EdgeKind::IsBitwiseEquatable:
            record("service");
            return Val::i32(static_cast<uint32_t>(edge.extra));
        case EdgeKind::IsReferenceOrContains:
            record("service");
            return Val::i32(static_cast<uint32_t>(edge.extra));
        case EdgeKind::HardwareUnavailable:
            record("service");
            return Val::i32(0);
        case EdgeKind::GetArrayDataRef: {
            const auto arr = pop();
            record("service");
            if (edge.extra == tag_string_ref) {
                check(arr.tag == Tag::StringArray && arr.id != 0, "invalid string[] data ref");
                Val r{};
                r.tag = Tag::StringRef;
                r.id = arr.id;
                r.offset = 0;
                return r;
            }
            check(arr.tag == Tag::CharArray && arr.id != 0, "invalid char[] data ref");
            Val r{};
            r.tag = Tag::CharRef;
            r.mem = MemKind::PooledArray;
            r.writable = true;
            r.scale = 2;
            r.id = arr.id;
            r.offset = 0;
            r.count = arr.count;
            return r;
        }
        case EdgeKind::UnsafeAdd: {
            const auto delta_v = pop();
            auto ref_v = pop();
            record("service");
            const uint8_t offset_tag = static_cast<uint8_t>(edge.extra & 0xff);
            const int64_t step = offset_tag == 8
                ? static_cast<int64_t>(static_cast<int32_t>(delta_v.bits))
                : static_cast<int64_t>(delta_v.bits);
            if (ref_v.tag == Tag::StringRef) {
                const auto cap = static_cast<int64_t>(strings.array_length(ref_v.id));
                const int64_t next = static_cast<int64_t>(ref_v.offset) + step;
                check(next >= 0 && next <= cap, "Unsafe.Add<string> out of range");
                ref_v.offset = static_cast<uint32_t>(next);
                return ref_v;
            }
            check(ref_v.tag == Tag::CharRef, "Unsafe.Add requires managed ref");
            const auto cap = static_cast<int64_t>(char_capacity(ref_v.mem, ref_v.id)) * 2;
            const int64_t cur_bytes = ref_v.scale == 1 ? static_cast<int64_t>(ref_v.offset)
                                                       : static_cast<int64_t>(ref_v.offset) * 2;
            const int64_t next_bytes = cur_bytes + step * static_cast<int64_t>(ref_v.scale);
            check(next_bytes >= 0 && next_bytes <= cap, "Unsafe.Add<char> out of range");
            ref_v.offset = ref_v.scale == 1 ? static_cast<uint32_t>(next_bytes)
                                            : static_cast<uint32_t>(next_bytes / 2);
            return ref_v;
        }
        case EdgeKind::UnsafeAs: {
            auto ref_v = pop();
            record("service");
            check(ref_v.tag == Tag::CharRef, "Unsafe.As requires char ref");
            const uint8_t to = static_cast<uint8_t>(edge.extra & 0xff);
            if (to == 5 && ref_v.scale == 2) {
                ref_v.offset *= 2;
                ref_v.scale = 1;
            } else if ((to == tag_char || to == tag_i16) && ref_v.scale == 1) {
                check((ref_v.offset & 1u) == 0, "unaligned Unsafe.As char ref");
                ref_v.offset /= 2;
                ref_v.scale = 2;
            }
            return ref_v;
        }
        case EdgeKind::UnsafeBitCast: {
            const auto v = pop();
            record("service");
            check(v.tag == Tag::Int, "Unsafe.BitCast requires scalar");
            return Val::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v.bits & 0xffffu))));
        }
        case EdgeKind::TypeFromHandle: {
            const auto h = pop();
            record("service");
            check(h.tag == Tag::TypeHandle, "Type.GetTypeFromHandle requires handle");
            Val t{};
            t.tag = Tag::TypeObj;
            t.id = h.id;
            return t;
        }
        case EdgeKind::TypeIsValueType: {
            const auto t = pop();
            record("service");
            check(t.tag == Tag::TypeObj, "Type.get_IsValueType requires Type");
            const bool vt = t.id == graph.types.char_type || t.id == graph.types.byte_type ||
                            t.id == graph.types.i16_type;
            return Val::i32(vt ? 1u : 0u);
        }
        case EdgeKind::RuntimeHandleOf: {
            const auto t = pop();
            record("service");
            check(t.tag == Tag::TypeObj, "Type.get_TypeHandle requires Type");
            Val h{};
            h.tag = Tag::TypeHandle;
            h.id = t.id;
            return h;
        }
        case EdgeKind::RuntimeHandleToIntPtr: {
            const auto h = pop();
            record("service");
            check(h.tag == Tag::TypeHandle, "RuntimeTypeHandle.ToIntPtr requires handle");
            return h;
        }
        case EdgeKind::ObjectCtor:
            (void)pop();
            record("service");
            return {};
        case EdgeKind::DelegateCtor: {
            const auto fn = pop();
            const auto target = pop();
            check(fn.tag == Tag::Delegate && target.tag == Tag::Closure, "invalid SpanAction constructor");
            record("service");
            return fn;
        }
        case EdgeKind::Memmove: {
            const auto count = pop();
            const auto src = pop();
            const auto dst = pop();
            if (depth < 2) fail(7, "path Memmove depth limit");
            record("enter");
            try {
                write_chars_memmove(dst, src, count.bits, depth - 1);
            } catch (...) {
                record("unwind");
                throw;
            }
            record("return");
            return {};
        }
        case EdgeKind::PoolGetShared: {
            check(graph.pool_bridge != nullptr, "missing ArrayPool bridge");
            if (depth < 2) fail(7, "path ArrayPool depth limit");
            const auto& target = graph.pool_bridge->pool_shared_target();
            if (trace) trace(*node.function.method, ins, target, "enter");
            try {
                graph.pool_bridge->pool_get_shared(strings, pool_statics, budget, depth - 1, make_pool_observer());
            } catch (...) {
                if (trace) trace(*node.function.method, ins, target, "unwind");
                throw;
            }
            if (trace) trace(*node.function.method, ins, target, "return");
            Val p{};
            p.tag = Tag::Pool;
            return p;
        }
        case EdgeKind::PoolRent: {
            const auto min_len = pop();
            const auto pool = pop();
            check(pool.tag == Tag::Pool && min_len.tag == Tag::Int && graph.pool_bridge != nullptr,
                  "invalid ArrayPool.Rent call");
            if (depth < 2) fail(7, "path ArrayPool depth limit");
            const auto& target = graph.pool_bridge->pool_rent_target();
            if (trace) trace(*node.function.method, ins, target, "enter");
            uint32_t ticket = 0;
            uint32_t owner = 0;
            try {
                owner = graph.pool_bridge->pool_rent_chars(
                    static_cast<uint32_t>(min_len.bits), ticket, strings, pool_statics, budget,
                    depth - 1, make_pool_observer());
                leased_tickets.push_back(ticket);
            } catch (...) {
                if (trace) trace(*node.function.method, ins, target, "unwind");
                throw;
            }
            if (trace) trace(*node.function.method, ins, target, "return");
            Val arr{};
            arr.tag = Tag::CharArray;
            arr.id = owner;
            arr.count = ticket;
            return arr;
        }
        case EdgeKind::PoolReturn: {
            const auto clear = pop();
            const auto arr = pop();
            const auto pool = pop();
            check(pool.tag == Tag::Pool && arr.tag == Tag::CharArray && arr.count != 0 &&
                  clear.tag == Tag::Int && !clear.bits && graph.pool_bridge != nullptr,
                  "invalid ArrayPool.Return call");
            if (depth < 2) fail(7, "path ArrayPool depth limit");
            const auto& target = graph.pool_bridge->pool_return_target();
            if (trace) trace(*node.function.method, ins, target, "enter");
            try {
                untrack_lease(arr.count);
                graph.pool_bridge->pool_return_chars(arr.count, strings, pool_statics, budget,
                                                     depth - 1, make_pool_observer());
            } catch (...) {
                if (trace) trace(*node.function.method, ins, target, "unwind");
                throw;
            }
            if (trace) trace(*node.function.method, ins, target, "return");
            return {};
        }
        case EdgeKind::ThrowHelperOutOfRange: {
            record("service");
            throw_exception(*node.function.method, ins,
                            {"System.ArgumentOutOfRangeException", 0, 0, -2146233086});
        }
        case EdgeKind::ThrowHelperOutOfRangeArg: {
            (void)pop();
            record("service");
            throw_exception(*node.function.method, ins,
                            {"System.ArgumentOutOfRangeException", 0, 0, -2146233086});
        }
        case EdgeKind::ThrowHelperNullArg: {
            (void)pop();
            record("service");
            throw_exception(*node.function.method, ins,
                            {"System.ArgumentNullException", 0, 0, -2147467261});
        }
        case EdgeKind::ThrowHelperIndexOutOfRange: {
            record("service");
            throw_exception(*node.function.method, ins,
                            {"System.IndexOutOfRangeException", 0, 0, -2146233080});
        }
        default:
            fail(5, "unavailable path specialization");
        }
    }

    Val run(const Body& node, const std::vector<Val>& args, uint32_t depth) {
        if (!depth) fail(7, "linked path call depth limit");
        const auto& method = *node.function.method;
        const size_t base = slots.size();
        const size_t arg_count = args.size();
        const size_t loc_base = base + arg_count;
        slots.insert(slots.end(), args.begin(), args.end());
        slots.resize(loc_base + method.local_count);

        struct FrameGuard {
            std::vector<Val>& s;
            size_t saved;
            ~FrameGuard() { s.resize(saved); }
        } guard{slots, base};

        std::vector<Val> stack;
        stack.reserve(method.max_stack);
        const auto push = [&](Val v) {
            check(stack.size() < method.max_stack, "path stack overflow");
            stack.push_back(v);
        };
        const auto pop = [&]() {
            check(!stack.empty(), "path stack underflow");
            Val v = stack.back();
            stack.pop_back();
            return v;
        };

        auto is_truthy = [](const Val& v) -> bool {
            switch (v.tag) {
            case Tag::Empty: return false;
            case Tag::Int: return static_cast<uint32_t>(v.bits) != 0;
            case Tag::Native:
            case Tag::UInt64: return v.bits != 0;
            case Tag::String: return v.pending || v.id != 0;
            case Tag::StringArray:
            case Tag::CharArray:
            case Tag::TypeObj:
            case Tag::Delegate:
            case Tag::Closure:
            case Tag::Pool:
            case Tag::ExceptionObj: return v.id != 0 || v.tag == Tag::Pool || v.tag == Tag::Closure;
            default: return true;
            }
        };

        uint32_t pc = 0;
        while (pc < node.function.code.size()) {
            const auto& ins = node.function.code[pc];
            const auto& edge = node.edges[pc];
            active_method = method.token;
            active_il = ins.il;
            if (!budget) fail(7, "linked path instruction budget");
            --budget;
            const auto op = ins.op;
            const auto operand = ins.operand;
            uint32_t next_pc = pc + 1;

            switch (op) {
            case 0x00: break;
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0xfe09:
                check(operand < arg_count, "path ldarg out of range");
                push(slots[base + operand]);
                break;
            case 0x0f: case 0xfe0a: {
                check(operand < arg_count, "path ldarga out of range");
                Val addr{};
                addr.tag = Tag::SlotAddr;
                addr.id = static_cast<uint32_t>(base + operand);
                push(addr);
                break;
            }
            case 0x10: case 0xfe0b:
                check(operand < arg_count, "path starg out of range");
                slots[base + operand] = pop();
                break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0xfe0c:
                check(operand < method.local_count, "path ldloc out of range");
                push(slots[loc_base + operand]);
                break;
            case 0x12: case 0xfe0d: {
                check(operand < method.local_count, "path ldloca out of range");
                Val addr{};
                addr.tag = Tag::SlotAddr;
                addr.id = static_cast<uint32_t>(loc_base + operand);
                push(addr);
                break;
            }
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: case 0xfe0e:
                check(operand < method.local_count, "path stloc out of range");
                slots[loc_base + operand] = pop();
                break;
            case 0x14:
                push(Val{});
                break;
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
            case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
            case 0x1f: case 0x20:
                push(Val::i32(operand));
                break;
            case 0x25: {
                check(!stack.empty(), "path dup underflow");
                push(stack.back());
                break;
            }
            case 0x26:
                (void)pop();
                break;
            case 0x2a: {
                Val ret{};
                if (!stack.empty()) {
                    ret = pop();
                    check(stack.empty(), "path return stack imbalance");
                }
                if (ret.tag == Tag::String && ret.pending && method.token == pending_owner_method) {
                    check(has_pending, "missing pending path string at return");
                    const auto published = pending_string.publish(strings);
                    has_pending = false;
                    pending_owner_method = 0;
                    ret = Val::str(published, false);
                }
                return ret;
            }
            case 0x2b: case 0x38:
                next_pc = ins.target;
                break;
            case 0x2c: case 0x39:
                if (!is_truthy(pop())) next_pc = ins.target;
                break;
            case 0x2d: case 0x3a:
                if (is_truthy(pop())) next_pc = ins.target;
                break;
            case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32:
            case 0x33: case 0x34: case 0x35: case 0x36: case 0x37:
            case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f:
            case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: {
                const auto rhs = pop();
                const auto lhs = pop();
                const uint32_t norm = op >= 0x3b ? op - 13u : op;
                bool taken = false;
                if (lhs.tag == Tag::TypeObj && rhs.tag == Tag::TypeObj) {
                    check(norm == 0x2e || norm == 0x33, "invalid TypeObj comparison");
                    taken = norm == 0x2e ? (lhs.id == rhs.id) : (lhs.id != rhs.id);
                } else {
                    const bool wide = lhs.tag == Tag::Native || rhs.tag == Tag::Native ||
                                      lhs.tag == Tag::UInt64 || rhs.tag == Tag::UInt64;
                    const uint64_t lu = wide ? lhs.bits : static_cast<uint32_t>(lhs.bits);
                    const uint64_t ru = wide ? rhs.bits : static_cast<uint32_t>(rhs.bits);
                    const int64_t ls = wide ? static_cast<int64_t>(lhs.bits) : static_cast<int32_t>(lhs.bits);
                    const int64_t rs = wide ? static_cast<int64_t>(rhs.bits) : static_cast<int32_t>(rhs.bits);
                    switch (norm) {
                    case 0x2e: taken = lu == ru; break;
                    case 0x2f: taken = ls >= rs; break;
                    case 0x30: taken = ls > rs; break;
                    case 0x31: taken = ls <= rs; break;
                    case 0x32: taken = ls < rs; break;
                    case 0x33: taken = lu != ru; break;
                    case 0x34: taken = lu >= ru; break;
                    case 0x35: taken = lu > ru; break;
                    case 0x36: taken = lu <= ru; break;
                    case 0x37: taken = lu < ru; break;
                    default: fail(5, "unsupported path branch");
                    }
                }
                if (taken) next_pc = ins.target;
                break;
            }
            case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: {
                const auto rhs = pop();
                const auto lhs = pop();
                bool res = false;
                if (lhs.tag == Tag::TypeObj && rhs.tag == Tag::TypeObj) {
                    check(op == 0xfe01, "invalid TypeObj ceq");
                    res = lhs.id == rhs.id;
                } else {
                    const bool wide = lhs.tag == Tag::Native || rhs.tag == Tag::Native ||
                                      lhs.tag == Tag::UInt64 || rhs.tag == Tag::UInt64;
                    const uint64_t lu = wide ? lhs.bits : static_cast<uint32_t>(lhs.bits);
                    const uint64_t ru = wide ? rhs.bits : static_cast<uint32_t>(rhs.bits);
                    const int64_t ls = wide ? static_cast<int64_t>(lhs.bits) : static_cast<int32_t>(lhs.bits);
                    const int64_t rs = wide ? static_cast<int64_t>(rhs.bits) : static_cast<int32_t>(rhs.bits);
                    if (op == 0xfe01) res = lu == ru;
                    else if (op == 0xfe02) res = ls > rs;
                    else if (op == 0xfe03) res = lu > ru;
                    else if (op == 0xfe04) res = ls < rs;
                    else res = lu < ru;
                }
                push(Val::i32(res ? 1u : 0u));
                break;
            }
            case 0x58: case 0x59: case 0x5a: case 0x60: {
                const auto rhs = pop();
                const auto lhs = pop();
                const bool wide = lhs.tag == Tag::Native || rhs.tag == Tag::Native ||
                                  lhs.tag == Tag::UInt64 || rhs.tag == Tag::UInt64;
                uint64_t out = 0;
                if (op == 0x58) out = lhs.bits + rhs.bits;
                else if (op == 0x59) out = lhs.bits - rhs.bits;
                else if (op == 0x5a) out = lhs.bits * rhs.bits;
                else out = lhs.bits | rhs.bits;
                if (lhs.tag == Tag::UInt64 || rhs.tag == Tag::UInt64) push(Val::u64(out));
                else if (wide) push(Val::native(out));
                else push(Val::i32(static_cast<uint32_t>(out)));
                break;
            }
            case 0xd6: { // add.ovf (signed i32)
                const auto rhs = pop();
                const auto lhs = pop();
                const int64_t sum = static_cast<int64_t>(static_cast<int32_t>(lhs.bits)) +
                                    static_cast<int64_t>(static_cast<int32_t>(rhs.bits));
                if (sum < INT32_MIN || sum > INT32_MAX) {
                    throw_exception(method, ins, {"System.OverflowException", 0, 0, -2146233066});
                }
                push(Val::i32(static_cast<uint32_t>(static_cast<int32_t>(sum))));
                break;
            }
            case 0x69: { // conv.i4
                const auto v = pop();
                push(Val::i32(static_cast<uint32_t>(v.bits)));
                break;
            }
            case 0x6e: { // conv.u8
                const auto v = pop();
                const uint64_t u = (v.tag == Tag::Int) ? static_cast<uint64_t>(static_cast<uint32_t>(v.bits))
                                                       : v.bits;
                push(Val::u64(u));
                break;
            }
            case 0xd3: { // conv.i
                const auto v = pop();
                const uint64_t s = (v.tag == Tag::Int)
                    ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.bits)))
                    : v.bits;
                push(Val::native(s));
                break;
            }
            case 0xe0: { // conv.u
                const auto v = pop();
                if (v.tag == Tag::SlotAddr) {
                    // JoinInternal(4) converts ldarga.s 0..3 -> nint pointer stored in JoinInternalState.
                    push(Val::native(0x100000000ull | v.id));
                } else {
                    const uint64_t u = (v.tag == Tag::Int)
                        ? static_cast<uint64_t>(static_cast<uint32_t>(v.bits))
                        : v.bits;
                    push(Val::native(u));
                }
                break;
            }
            case 0x49: { // ldind.u2
                const auto r = pop();
                check(r.tag == Tag::CharRef && r.scale == 2, "path ldind.u2 requires char ref");
                push(Val::i32(read_char(r.mem, r.id, r.offset)));
                break;
            }
            case 0x4a: { // ldind.i4
                const auto r = pop();
                check(r.tag == Tag::OutIntRef, "path ldind.i4 requires out int ref");
                push(Val::i32(out_chars_written));
                break;
            }
            case 0x50: { // ldind.ref
                const auto r = pop();
                check(r.tag == Tag::StringRef, "path ldind.ref requires string ref");
                const auto sid = strings.element(r.id, static_cast<int32_t>(r.offset));
                push(Val::str(sid));
                break;
            }
            case 0x53: { // stind.i2
                const auto val = pop();
                const auto r = pop();
                check(r.tag == Tag::CharRef && r.writable && r.scale == 2, "path stind.i2 requires writable char ref");
                write_char(r.mem, r.id, r.offset, static_cast<char16_t>(val.bits & 0xffffu));
                break;
            }
            case 0x54: { // stind.i4
                const auto val = pop();
                const auto r = pop();
                check(r.tag == Tag::OutIntRef, "path stind.i4 requires out int ref");
                out_chars_written = static_cast<uint32_t>(val.bits);
                break;
            }
            case 0x71: { // ldobj
                const auto ptr = pop();
                if (edge.type == TypeKind::ReadOnlyCharSpan) {
                    check(ptr.tag == Tag::Native && (ptr.bits >> 32) == 1u, "invalid JoinInternalState span ptr");
                    const auto& sp = slot_at(static_cast<uint32_t>(ptr.bits & 0xffffffffu));
                    check(sp.tag == Tag::Span, "JoinInternalState ptr does not reference span");
                    push(sp);
                } else if (edge.type == TypeKind::MethodVar0 && node.elem_tag == tag_i16) {
                    check(ptr.tag == Tag::CharRef && ptr.scale == 2, "ldobj Int16 requires ref");
                    const auto ch = read_char(ptr.mem, ptr.id, ptr.offset);
                    push(Val::i32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(ch)))));
                } else {
                    fail(5, "unsupported path ldobj");
                }
                break;
            }
            case 0x72: { // ldstr
                check(edge.literal_index > 0 && edge.literal_index <= graph.literals.size(), "missing path literal");
                push(Val::str(strings.create(graph.literals[edge.literal_index - 1])));
                break;
            }
            case 0x75: { // isinst
                const auto obj = pop();
                if (edge.type == TypeKind::RuntimeType) {
                    push(obj.tag == Tag::TypeObj ? obj : Val{});
                } else {
                    fail(5, "unsupported path isinst");
                }
                break;
            }
            case 0x7a: { // throw
                const auto ex = pop();
                check(ex.tag == Tag::ExceptionObj && ex.id > 0 && ex.id <= exceptions.size(),
                      "invalid path throw operand");
                throw_exception(method, ins, exceptions[ex.id - 1]);
            }
            case 0x7e: { // ldsfld
                if (edge.kind == EdgeKind::Dead) fail(5, "dead path static field load");
                switch (edge.field) {
                case FieldKind::StringEmpty: push(Val::str(strings.create(u""))); break;
                case FieldKind::PathDirSep: push(Val::i32(graph.dir_sep)); break;
                case FieldKind::ClosureInstance: {
                    Val c{};
                    c.tag = Tag::Closure;
                    c.id = 1;
                    push(c);
                    break;
                }
                case FieldKind::ClosureCachedAction:
                    // Always return null on first load so JoinInternal(4) executes its real ldftn + newobj SpanAction.
                    push(Val{});
                    break;
                default:
                    fail(5, "unsupported path ldsfld");
                }
                break;
            }
            case 0x80: { // stsfld
                const auto v = pop();
                if (edge.field == FieldKind::ClosureCachedAction) {
                    check(v.tag == Tag::Delegate, "invalid SpanAction cache store");
                } else {
                    fail(5, "unsupported path stsfld");
                }
                break;
            }
            case 0x7b: case 0x7c: { // ldfld / ldflda
                if (edge.kind == EdgeKind::Dead) fail(5, "dead path field load");
                const bool addr = op == 0x7c;
                const auto obj = pop();
                switch (edge.field) {
                case FieldKind::StringLength:
                    check(!addr && obj.tag == Tag::String, "invalid String._stringLength load");
                    if (!obj.pending && !obj.id) fail(6, "System.NullReferenceException");
                    push(Val::i32(obj.pending ? pending_string.length()
                                              : static_cast<uint32_t>(strings.text(obj.id).size())));
                    break;
                case FieldKind::StringFirstChar:
                    check(obj.tag == Tag::String, "invalid String._firstChar load");
                    if (!obj.pending && !obj.id) fail(6, "System.NullReferenceException");
                    if (addr) {
                        Val r{};
                        r.tag = Tag::CharRef;
                        r.mem = obj.pending ? MemKind::PendingString : MemKind::String;
                        r.writable = obj.pending;
                        r.scale = 2;
                        r.id = obj.id;
                        r.offset = 0;
                        push(r);
                    } else {
                        const auto& s = strings.text(obj.id);
                        push(Val::i32(s.empty() ? 0u : static_cast<uint32_t>(s[0])));
                    }
                    break;
                case FieldKind::RosRef:
                case FieldKind::SpanRef: {
                    check(!addr, "unexpected ldflda on span _reference");
                    const auto& sp = obj.tag == Tag::SlotAddr ? slot_at(obj.id) : obj;
                    if (sp.tag == Tag::StringSpan) {
                        Val r{};
                        r.tag = Tag::StringRef;
                        r.id = sp.id;
                        r.offset = sp.offset;
                        push(r);
                    } else if (sp.tag == Tag::Span) {
                        Val r{};
                        r.tag = Tag::CharRef;
                        r.mem = sp.mem;
                        r.writable = sp.writable;
                        r.scale = 2;
                        r.id = sp.id;
                        r.offset = sp.offset;
                        r.count = sp.count;
                        push(r);
                    } else if (sp.tag == Tag::Empty) {
                        Val r{};
                        r.tag = node.elem_tag == tag_string_ref ? Tag::StringRef : Tag::CharRef;
                        push(r);
                    } else {
                        fail(3, "invalid span _reference receiver");
                    }
                    break;
                }
                case FieldKind::RosLen:
                case FieldKind::SpanLen: {
                    check(!addr, "unexpected ldflda on span _length");
                    const auto& sp = obj.tag == Tag::SlotAddr ? slot_at(obj.id) : obj;
                    if (sp.tag == Tag::Empty) push(Val::i32(0));
                    else {
                        check(sp.tag == Tag::Span || sp.tag == Tag::StringSpan, "invalid span _length receiver");
                        push(Val::i32(sp.count));
                    }
                    break;
                }
                case FieldKind::VsbArray: {
                    check(!addr && obj.tag == Tag::SlotAddr, "invalid VSB _arrayToReturnToPool load");
                    const auto idx = init_vsb_slot(slot_at(obj.id));
                    const auto& v = vsbs[idx];
                    if (v.array_id) {
                        Val a{};
                        a.tag = Tag::CharArray;
                        a.id = v.array_id;
                        a.count = v.ticket;
                        push(a);
                    } else {
                        push(Val{});
                    }
                    break;
                }
                case FieldKind::VsbChars: {
                    check(obj.tag == Tag::SlotAddr, "invalid VSB _chars load");
                    const auto idx = init_vsb_slot(slot_at(obj.id));
                    if (addr) {
                        // Materialize a temporary slot holding the span value for read-only/slice calls on _chars.
                        const auto sidx = static_cast<uint32_t>(slots.size());
                        slots.push_back(vsbs[idx].chars);
                        Val a{};
                        a.tag = Tag::SlotAddr;
                        a.id = sidx;
                        push(a);
                    } else {
                        push(vsbs[idx].chars);
                    }
                    break;
                }
                case FieldKind::VsbPos: {
                    check(!addr && obj.tag == Tag::SlotAddr, "invalid VSB _pos load");
                    const auto idx = init_vsb_slot(slot_at(obj.id));
                    push(Val::i32(vsbs[idx].pos));
                    break;
                }
                case FieldKind::JoinPtr1: case FieldKind::JoinPtr2:
                case FieldKind::JoinPtr3: case FieldKind::JoinPtr4: {
                    check(!addr, "unexpected ldflda on JoinInternalState ptr");
                    const auto& st = obj.tag == Tag::SlotAddr ? slot_at(obj.id) : obj;
                    check(st.tag == Tag::JoinState && st.id > 0 && st.id <= join_states.size(),
                          "invalid JoinInternalState load");
                    const auto k = static_cast<size_t>(edge.field) - static_cast<size_t>(FieldKind::JoinPtr1);
                    push(Val::native(join_states[st.id - 1].ptr[k]));
                    break;
                }
                case FieldKind::JoinSep1: case FieldKind::JoinSep2: case FieldKind::JoinSep3: {
                    check(!addr, "unexpected ldflda on JoinInternalState sep");
                    const auto& st = obj.tag == Tag::SlotAddr ? slot_at(obj.id) : obj;
                    check(st.tag == Tag::JoinState && st.id > 0 && st.id <= join_states.size(),
                          "invalid JoinInternalState sep load");
                    const auto k = static_cast<size_t>(edge.field) - static_cast<size_t>(FieldKind::JoinSep1);
                    push(Val::i32(join_states[st.id - 1].sep[k]));
                    break;
                }
                case FieldKind::TypeHandleAddr: {
                    check(!addr, "unexpected ldflda on TypeHandle");
                    const auto& th = obj.tag == Tag::SlotAddr ? slot_at(obj.id) : obj;
                    check(th.tag == Tag::TypeHandle, "invalid TypeHandle field load");
                    push(th);
                    break;
                }
                default:
                    fail(5, "unsupported path field load");
                }
                break;
            }
            case 0x7d: { // stfld
                if (edge.kind == EdgeKind::Dead) fail(5, "dead path field store");
                const auto val = pop();
                const auto obj = pop();
                switch (edge.field) {
                case FieldKind::RosRef:
                case FieldKind::SpanRef: {
                    check(obj.tag == Tag::SlotAddr, "span _reference store requires address");
                    auto& dst = slot_at(obj.id);
                    if (val.tag == Tag::StringRef) {
                        dst.tag = Tag::StringSpan;
                        dst.id = val.id;
                        dst.offset = val.offset;
                    } else {
                        check(val.tag == Tag::CharRef, "span _reference store requires char ref");
                        dst.tag = Tag::Span;
                        dst.mem = val.mem;
                        dst.writable = (edge.field == FieldKind::SpanRef) && val.writable;
                        dst.id = val.id;
                        dst.offset = val.offset;
                    }
                    break;
                }
                case FieldKind::RosLen:
                case FieldKind::SpanLen: {
                    check(obj.tag == Tag::SlotAddr && val.tag == Tag::Int, "span _length store requires int");
                    auto& dst = slot_at(obj.id);
                    dst.count = static_cast<uint32_t>(val.bits);
                    if (dst.tag == Tag::Span) {
                        const auto cap = char_capacity(dst.mem, dst.id);
                        check(dst.offset <= cap && dst.count <= cap - dst.offset, "span _length exceeds storage");
                    } else if (dst.tag == Tag::StringSpan) {
                        const auto cap = dst.id ? static_cast<uint32_t>(strings.array_length(dst.id)) : 0u;
                        check(dst.offset <= cap && dst.count <= cap - dst.offset, "string span _length exceeds storage");
                    }
                    break;
                }
                case FieldKind::VsbArray: {
                    check(obj.tag == Tag::SlotAddr, "VSB _arrayToReturnToPool store requires address");
                    const auto idx = init_vsb_slot(slot_at(obj.id));
                    if (val.tag == Tag::Empty) {
                        vsbs[idx].array_id = 0;
                        vsbs[idx].ticket = 0;
                    } else {
                        check(val.tag == Tag::CharArray, "VSB _arrayToReturnToPool requires char[]");
                        vsbs[idx].array_id = val.id;
                        vsbs[idx].ticket = val.count;
                    }
                    break;
                }
                case FieldKind::VsbChars: {
                    check(obj.tag == Tag::SlotAddr && val.tag == Tag::Span && val.writable,
                          "VSB _chars store requires writable Span<char>");
                    const auto idx = init_vsb_slot(slot_at(obj.id));
                    vsbs[idx].chars = val;
                    break;
                }
                case FieldKind::VsbPos: {
                    check(obj.tag == Tag::SlotAddr && val.tag == Tag::Int, "VSB _pos store requires int");
                    const auto idx = init_vsb_slot(slot_at(obj.id));
                    vsbs[idx].pos = static_cast<uint32_t>(val.bits);
                    break;
                }
                case FieldKind::JoinPtr1: case FieldKind::JoinPtr2:
                case FieldKind::JoinPtr3: case FieldKind::JoinPtr4: {
                    check(obj.tag == Tag::SlotAddr && val.tag == Tag::Native, "JoinInternalState ptr store");
                    const auto idx = init_join_state_slot(slot_at(obj.id));
                    const auto k = static_cast<size_t>(edge.field) - static_cast<size_t>(FieldKind::JoinPtr1);
                    join_states[idx].ptr[k] = val.bits;
                    break;
                }
                case FieldKind::JoinSep1: case FieldKind::JoinSep2: case FieldKind::JoinSep3: {
                    check(obj.tag == Tag::SlotAddr && val.tag == Tag::Int, "JoinInternalState sep store");
                    const auto idx = init_join_state_slot(slot_at(obj.id));
                    const auto k = static_cast<size_t>(edge.field) - static_cast<size_t>(FieldKind::JoinSep1);
                    join_states[idx].sep[k] = static_cast<uint8_t>(val.bits & 0xffu);
                    break;
                }
                case FieldKind::TypeHandleAddr: {
                    check(obj.tag == Tag::SlotAddr && val.tag == Tag::TypeHandle, "TypeHandle store");
                    slot_at(obj.id) = val;
                    break;
                }
                case FieldKind::ExceptionMessage:
                    check(obj.tag == Tag::ExceptionObj && obj.id > 0 && obj.id <= exceptions.size(),
                          "Exception._message store");
                    exceptions[obj.id - 1].message = val.tag == Tag::String ? val.id : 0u;
                    break;
                case FieldKind::ExceptionXcode:
                    check(obj.tag == Tag::ExceptionObj && obj.id > 0 && obj.id <= exceptions.size(),
                          "Exception._xcode store");
                    break;
                case FieldKind::ExceptionHResult:
                    check(obj.tag == Tag::ExceptionObj && obj.id > 0 && obj.id <= exceptions.size(),
                          "Exception._HResult store");
                    exceptions[obj.id - 1].hresult = static_cast<int32_t>(val.bits);
                    break;
                case FieldKind::ArgumentParamName:
                    check(obj.tag == Tag::ExceptionObj && obj.id > 0 && obj.id <= exceptions.size(),
                          "ArgumentException._paramName store");
                    exceptions[obj.id - 1].param = val.tag == Tag::String ? val.id : 0u;
                    break;
                default:
                    fail(5, "unsupported path field store");
                }
                break;
            }
            case 0x8e: { // ldlen
                const auto arr = pop();
                if (arr.tag == Tag::StringArray) {
                    check(arr.id != 0, "null string[] ldlen");
                    push(Val::native(static_cast<uint64_t>(strings.array_length(arr.id))));
                } else if (arr.tag == Tag::CharArray) {
                    check(arr.id != 0, "null char[] ldlen");
                    push(Val::native(static_cast<uint64_t>(chars.size(arr.id))));
                } else {
                    fail(3, "unsupported path ldlen");
                }
                break;
            }
            case 0xd0: { // ldtoken
                if (edge.kind == EdgeKind::Dead) fail(5, "dead path ldtoken");
                Val h{};
                h.tag = Tag::TypeHandle;
                h.id = type_token_for(edge.type, node.elem_tag);
                push(h);
                break;
            }
            case 0xfe06: { // ldftn
                Val d{};
                d.tag = Tag::Delegate;
                d.id = edge.callee ? edge.callee->token : 0u;
                push(d);
                break;
            }
            case 0xfe0f: { // localloc
                const auto bytes_val = pop();
                check((bytes_val.tag == Tag::Native || bytes_val.tag == Tag::Int) &&
                      bytes_val.bits > 0 && bytes_val.bits <= 8192 && (bytes_val.bits & 1u) == 0 &&
                      scratch_buffers.size() < 8, "invalid path localloc size");
                const auto sid = static_cast<uint32_t>(scratch_buffers.size());
                scratch_buffers.emplace_back(static_cast<size_t>(bytes_val.bits / 2), u'\0');
                Val r{};
                r.tag = Tag::CharRef;
                r.mem = MemKind::StackAlloc;
                r.writable = true;
                r.scale = 2;
                r.id = sid;
                r.offset = 0;
                push(r);
                break;
            }
            case 0xfe15: { // initobj
                const auto addr = pop();
                check(addr.tag == Tag::SlotAddr, "path initobj requires slot address");
                auto& dst = slot_at(addr.id);
                if (edge.type == TypeKind::ReadOnlyCharSpan) {
                    dst = {};
                    dst.tag = Tag::Span;
                    dst.mem = MemKind::None;
                } else if (edge.type == TypeKind::ReadOnlyStringSpan) {
                    dst = {};
                    dst.tag = Tag::StringSpan;
                } else if (edge.type == TypeKind::CharSpan) {
                    dst = {};
                    dst.tag = Tag::Span;
                    dst.mem = MemKind::None;
                    dst.writable = true;
                } else if (edge.type == TypeKind::ValueStringBuilder) {
                    const auto idx = init_vsb_slot(dst);
                    vsbs[idx] = {};
                } else if (edge.type == TypeKind::JoinInternalState) {
                    const auto idx = init_join_state_slot(dst);
                    join_states[idx] = {};
                } else {
                    fail(5, "unsupported path initobj");
                }
                break;
            }
            case 0xfe1c: { // sizeof
                if (edge.type == TypeKind::Char || edge.type == TypeKind::Int16 ||
                    (edge.type == TypeKind::MethodVar0 && (node.elem_tag == tag_char || node.elem_tag == tag_i16))) {
                    push(Val::i32(2));
                } else {
                    fail(5, "unsupported path sizeof");
                }
                break;
            }
            case 0x28: case 0x6f: case 0x73: {
                if (edge.kind == EdgeKind::Dead || !edge.callee)
                    fail(5, "unavailable path specialization");
                if (edge.kind != EdgeKind::Body && edge.kind != EdgeKind::ConstructBody &&
                    edge.kind != EdgeKind::DelegateInvoke) {
                    const auto res = execute_service(node, ins, edge, stack, depth);
                    if (res.tag != Tag::Empty) push(res);
                    break;
                }
                const auto& callee = *edge.callee;
                const auto& child_body = graph.bodies.at(edge.child);
                const bool instance = !(callee.flags & 0x10u);
                const bool construct = edge.kind == EdgeKind::ConstructBody;
                const size_t total = callee.parameter_count + (instance ? 1u : 0u);
                std::vector<Val> child_args(total);
                for (size_t i = total; i > (construct ? 1u : 0u); --i) child_args[i - 1] = pop();
                if (edge.kind == EdgeKind::DelegateInvoke) {
                    // SpanAction<char, JoinInternalState>.Invoke(Span<char>, JoinInternalState)
                    // pops delegate receiver + 2 args, passes Closure receiver + 2 args to b__42_0.
                    check(child_args[0].tag == Tag::Delegate, "invalid SpanAction receiver");
                    Val c{};
                    c.tag = Tag::Closure;
                    c.id = 1;
                    child_args[0] = c;
                }
                uint32_t constructed_slot = 0;
                bool constructed_exception = false;
                if (construct) {
                    const auto owner = core_owner_of(callee);
                    if (owner == graph.types.arg_null || owner == graph.types.arg_ex ||
                        owner == graph.types.arg_range || owner == graph.types.index_ex) {
                        const char* name =
                            owner == graph.types.arg_null ? "System.ArgumentNullException" :
                            owner == graph.types.arg_range ? "System.ArgumentOutOfRangeException" :
                            owner == graph.types.index_ex ? "System.IndexOutOfRangeException" :
                                                            "System.ArgumentException";
                        exceptions.push_back({name, 0, 0, 0});
                        Val ex{};
                        ex.tag = Tag::ExceptionObj;
                        ex.id = static_cast<uint32_t>(exceptions.size());
                        child_args[0] = ex;
                        constructed_exception = true;
                    } else {
                        constructed_slot = static_cast<uint32_t>(slots.size());
                        slots.push_back({});
                        Val a{};
                        a.tag = Tag::SlotAddr;
                        a.id = constructed_slot;
                        child_args[0] = a;
                    }
                } else if (instance && op == 0x6f && !ins.constraint &&
                           child_args[0].tag == Tag::String && !child_args[0].pending && !child_args[0].id) {
                    fail(6, "System.NullReferenceException");
                }
                if (trace) trace(method, ins, callee, "enter");
                Val res{};
                try {
                    res = run(child_body, child_args, depth - 1);
                } catch (...) {
                    if (trace) trace(method, ins, callee, "unwind");
                    throw;
                }
                if (trace) trace(method, ins, callee, "return");
                if (construct) {
                    if (constructed_exception) {
                        push(child_args[0]);
                    } else {
                        const Val created = slots[constructed_slot];
                        slots.resize(constructed_slot);
                        push(created);
                    }
                } else if (res.tag != Tag::Empty) {
                    if (res.tag == Tag::String && res.pending && !pending_owner_method)
                        pending_owner_method = method.token;
                    push(res);
                }
                break;
            }
            default:
                fail(5, "unsupported path IL opcode");
            }
            pc = next_pc;
        }
        fail(3, "missing return in path IL method");
    }

    uint32_t core_owner_of(const Method& m) const {
        return graph.core.owners.at(m.token);
    }
};

}  // namespace path_il
}  // namespace novaclr::vm::typed
