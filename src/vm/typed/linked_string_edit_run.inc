// Verified abstract-stack analyzer (verify=true) and synchronous CoreLib IL
// interpreter (verify=false) for LinkedStringEdit. No raw pointer escapes.
struct LinkedStringEdit::Program::Execution {
    const Program& plan;
    StringPool* strings = nullptr;
    Chars* chars = nullptr;
    uint64_t* budget = nullptr;
    const Trace* trace = nullptr;
    const Resource* resource = nullptr;

    static constexpr uint32_t pending_string_id = UINT32_MAX;
    static constexpr size_t max_pool_arrays = 32;
    static constexpr size_t max_pool_elements = 2000000;

    enum class Space : uint8_t {
        None, StringSource, PendingString, CopyDest, Localloc, PoolIntArray, FieldRva
    };

    struct Slot {
        Tag tag = Nil;
        uint32_t bits = 0;
        uint32_t high = 0;
        Space space = Space::None;
    };

    struct SpanData {
        Space space = Space::None;
        uint32_t id = 0;
        uint32_t byte_offset = 0;
        uint32_t length = 0;
    };

    struct ValueListState {
        uint32_t span_idx = 0;
        uint32_t pool_arr = 0;
        uint32_t pos = 0;
    };

    struct Frame {
        bool reached = false;
        size_t count = 0;
        std::array<Slot, 16> stack{};
        std::array<Slot, 10> locals{};
    };

    struct Fault {
        uint32_t parameter = 0;
        uint32_t message = 0;
        uint32_t actual = 0;
        bool has_actual = false;
        bool actual_unsigned = false;
    };

    LinkedStringConstruction pending{};
    bool pending_active = false;
    bool copy_staged = false;
    uint32_t copy_dest_id = 0;
    uint32_t copy_dest_offset = 0;
    std::u16string copy_dest_data{};

    std::vector<SpanData> spans{};
    ValueListState vlb{};
    bool vlb_init = false;
    std::vector<uint8_t> localloc_buf{};
    std::vector<std::vector<int32_t>> int_arrays{};
    size_t total_pool_elements = 0;
    std::array<uint32_t, 27> tls_buckets{};
    uint32_t worker_stack_local = 0;
    bool worker_stack_bound = false;
    uint32_t temp_handle_type = 0;
    uint32_t temp_native_addr = 0;
    uint32_t temp_stack_ptr = 0;
    uint32_t temp_tls_arr = 0;
    Fault fault{};

    using Args = std::array<Slot, 6>;

    uint32_t alloc_span(SpanData data = {}) {
        const auto idx = static_cast<uint32_t>(spans.size());
        spans.push_back(data);
        return idx;
    }

    uint32_t text_length(uint32_t id) const {
        if (id == pending_string_id) return pending.length();
        return static_cast<uint32_t>(strings->text(id).size());
    }

    size_t space_bytes(Space sp, uint32_t id) const {
        switch (sp) {
        case Space::StringSource:
            return strings->text(id).size() * 2;
        case Space::PendingString:
            return static_cast<size_t>(pending.length()) * 2;
        case Space::CopyDest:
            return static_cast<size_t>(chars->size(id)) * 2;
        case Space::Localloc:
            return localloc_buf.size();
        case Space::PoolIntArray:
            if (!id || id > int_arrays.size()) throw StorageError{3, "invalid pooled int array"};
            return int_arrays[id - 1].size() * 4;
        case Space::FieldRva:
            return plan.log2_debruijn.size();
        default:
            throw StorageError{3, "invalid string edit memory space"};
        }
    }

    Slot advance_ref(Slot base, int64_t count, uint32_t elem_bytes, Tag out_tag) const {
        if (count < 0) throw StorageError{3, "negative byref advance"};
        const auto limit = space_bytes(base.space, base.bits);
        const uint64_t delta = static_cast<uint64_t>(count) * elem_bytes;
        const uint64_t next = static_cast<uint64_t>(base.high) + delta;
        if (delta / elem_bytes != static_cast<uint64_t>(count) || next > limit || next > UINT32_MAX)
            throw StorageError{3, "out-of-bounds byref advance"};
        return {out_tag, base.bits, static_cast<uint32_t>(next), base.space};
    }

    uint16_t read_u16(Space sp, uint32_t id, uint32_t byte_off) const {
        if (byte_off & 1u) throw StorageError{3, "unaligned UTF-16 read"};
        if (sp == Space::StringSource) {
            const auto view = strings->text(id);
            const auto idx = byte_off / 2;
            if (idx >= view.size()) throw StorageError{3, "out-of-bounds string read"};
            return static_cast<uint16_t>(view[idx]);
        }
        throw StorageError{3, "unsupported UTF-16 read space"};
    }

    uint8_t read_u8(Space sp, uint32_t id, uint32_t byte_off) const {
        if (sp == Space::FieldRva) {
            if (byte_off >= plan.log2_debruijn.size()) throw StorageError{3, "out-of-bounds table read"};
            return plan.log2_debruijn[byte_off];
        }
        if (sp == Space::StringSource) {
            const auto view = strings->text(id);
            const auto idx = byte_off / 2;
            if (idx >= view.size()) throw StorageError{3, "out-of-bounds string byte read"};
            const uint16_t ch = static_cast<uint16_t>(view[idx]);
            return static_cast<uint8_t>((byte_off & 1u) ? (ch >> 8) : (ch & 0xffu));
        }
        throw StorageError{3, "unsupported byte read space"};
    }

    int32_t read_i32(Space sp, uint32_t id, uint32_t byte_off) const {
        if (byte_off & 3u) throw StorageError{3, "unaligned int32 read"};
        if (sp == Space::Localloc) {
            if (byte_off + 4 > localloc_buf.size()) throw StorageError{3, "out-of-bounds localloc read"};
            uint32_t v = 0;
            for (uint32_t i = 0; i < 4; ++i) v |= static_cast<uint32_t>(localloc_buf[byte_off + i]) << (i * 8);
            return static_cast<int32_t>(v);
        }
        if (sp == Space::PoolIntArray) {
            if (!id || id > int_arrays.size()) throw StorageError{3, "invalid pool array"};
            const auto idx = byte_off / 4;
            if (idx >= int_arrays[id - 1].size()) throw StorageError{3, "out-of-bounds pool array read"};
            return int_arrays[id - 1][idx];
        }
        throw StorageError{3, "unsupported int32 read space"};
    }

    void write_i32(Space sp, uint32_t id, uint32_t byte_off, int32_t value) {
        if (byte_off & 3u) throw StorageError{3, "unaligned int32 write"};
        const auto u = static_cast<uint32_t>(value);
        if (sp == Space::Localloc) {
            if (byte_off + 4 > localloc_buf.size()) throw StorageError{3, "out-of-bounds localloc write"};
            for (uint32_t i = 0; i < 4; ++i) localloc_buf[byte_off + i] = static_cast<uint8_t>((u >> (i * 8)) & 0xffu);
            return;
        }
        if (sp == Space::PoolIntArray) {
            if (!id || id > int_arrays.size()) throw StorageError{3, "invalid pool array"};
            const auto idx = byte_off / 4;
            if (idx >= int_arrays[id - 1].size()) throw StorageError{3, "out-of-bounds pool array write"};
            int_arrays[id - 1][idx] = value;
            return;
        }
        throw StorageError{3, "unsupported int32 write space"};
    }

    uint32_t alloc_int_array(uint32_t len) {
        if (int_arrays.size() >= max_pool_arrays || len > max_pool_elements ||
            total_pool_elements > max_pool_elements - len)
            throw StorageError{7, "string edit scratch array limit"};
        int_arrays.emplace_back(len, 0);
        total_pool_elements += len;
        return static_cast<uint32_t>(int_arrays.size());
    }

    uint32_t resolve_resource(uint32_t key_id) {
        if (resource && *resource) return (*resource)(plan.core, key_id);
        return strings->create(linked_resource(plan.core, strings->text(key_id)));
    }

    uint32_t format_box(const Slot& slot) {
        if (slot.tag == BoxedUInt) {
            const auto s = std::to_string(slot.bits);
            return strings->create(std::u16string(s.begin(), s.end()));
        }
        const auto s = std::to_string(static_cast<int32_t>(slot.bits));
        return strings->create(std::u16string(s.begin(), s.end()));
    }

    static bool compatible_arg(Tag have, Tag want, Role callee, size_t idx) {
        if (have == want) return true;
        if (callee == ThrowIfNull && idx == 0 && (have == Text || have == CharArray)) return true;
        if ((callee == SrFormat3 || callee == SrFormat4) && want == BoxedInt && have == BoxedUInt) return true;
        if (callee == RangeActualCtor && idx == 1 && have == BoxedUInt) return true;
        if ((callee == TlsSlotCtor || callee == PartTryPush) && want == IntArray && have == AnyArray) return true;
        if (callee == PartTryPush && want == AnyArray && have == IntArray) return true;
        return false;
    }

    static Tag local_tag(Role role, uint32_t idx) {
        switch (role) {
        case Insert: return Num;
        case ReplaceChar:
            if (idx == 1 || idx == 6) return NativeCount;
            if (idx == 2) return Text;
            if (idx == 4 || idx == 5) return UShortRef;
            return Num;
        case ReplaceString:
            if (idx == 0) return VlbAddr;
            if (idx == 1) return WriteIntSpan;
            return Num;
        case ReplaceHelper:
            if (idx == 0) return Text;
            if (idx == 1) return WriteCharSpan;
            if (idx == 6) return ReadCharSpan;
            return Num;
        case FastAllocate:
        case RuntimeIsValueImpl:
            return NativeHandleVal;
        case SpanNonPackedVal:
            return NativeCount;
        case ReplaceValueU16:
            return idx == 0 ? NativeCount : Num;
        case SpanIndexOfChars:
            if (idx == 1) return NativeCount;
            if (idx == 4) return ByteRef;
            return Num;
        case VlbAppend:
            return idx == 0 ? Num : WriteIntSpan;
        case VlbAddResize:
            return Num;
        case VlbGrow:
            return idx == 0 ? Num : IntArray;
        case VlbDispose:
            return IntArray;
        case MemExtAsSpan2:
        case MemExtAsSpan3:
            return ReadCharSpan;
        case SharedRent:
            if (idx == 0) return EventLog;
            if (idx == 1) return IntArray;
            if (idx == 3) return TlsArray;
            if (idx == 4) return PartitionsArray;
            if (idx == 5) return PartitionObj;
            return Num;
        case SharedReturn:
            if (idx == 1) return TlsArray;
            if (idx == 4) return EventLog;
            if (idx == 5) return AnyArray;
            return Num;
        case Log2Fallback:
            return ReadByteSpan;
        case GcAllocWorker:
            return idx == 0 ? Num : IntArray;
        default:
            return Nil;
        }
    }

    static Tag constructed(Role target) {
        switch (target) {
        case TypeHandleCtor: return NativeHandleVal;
        case RuntimeHandleCtor: return HandleVal;
        case StackHandleCtor: return StackHandleVal;
        case SpanIntPtrCtor: case SpanIntArrCtor: case SpanIntRefCtor: return WriteIntSpan;
        case RoIntRefCtor: return ReadIntSpan;
        case SpanCharRefCtor: return WriteCharSpan;
        case RoCharRefCtor: return ReadCharSpan;
        case RoBytePtrCtor: return ReadByteSpan;
        case TlsSlotCtor: return TlsSlotVal;
        case NullCtor: case ArgCtor: case RangeActualCtor: case RangeDefaultCtor:
        case RangeNamedCtor: case OomCtor: case IndexCtor: case MismatchCtor:
            return ExceptionObj;
        default:
            return Nil;
        }
    }

    void run_memmove(const Method& caller, const Instruction& ins, const Args& args, uint32_t depth) {
        const auto& dst = args[0];
        const auto& src = args[1];
        const uint64_t byte_count = (uint64_t{args[2].high} << 32) | args[2].bits;
        if (byte_count > space_bytes(src.space, src.bits) - src.high)
            throw StorageError{3, "memmove source out of bounds"};

        static const unsigned char empty_byte = 0;
        unsigned char dummy_dst = 0;
        const unsigned char* src_ptr = &empty_byte;
        unsigned char* dst_ptr = &dummy_dst;

        if (byte_count > 0) {
            if (src.space == Space::StringSource) {
                const auto& view = strings->text(src.bits);
                src_ptr = reinterpret_cast<const unsigned char*>(view.data()) + src.high;
            } else if (src.space == Space::Localloc) {
                src_ptr = localloc_buf.data() + src.high;
            } else if (src.space == Space::PoolIntArray) {
                src_ptr = reinterpret_cast<const unsigned char*>(int_arrays[src.bits - 1].data()) + src.high;
            } else {
                throw StorageError{3, "unsupported memmove source space"};
            }
        }

        if (dst.space == Space::PendingString) {
            if ((dst.high & 1u) || (byte_count & 1u)) throw StorageError{3, "unaligned pending string move"};
            const auto char_start = dst.high / 2;
            const auto char_count = static_cast<uint32_t>(byte_count / 2);
            dst_ptr = pending.region(char_start, char_count);
            if (!dst_ptr) dst_ptr = &dummy_dst;
        } else if (dst.space == Space::CopyDest) {
            if ((dst.high & 1u) || (byte_count & 1u) || copy_staged)
                throw StorageError{3, "invalid CopyTo destination move"};
            const auto char_start = dst.high / 2;
            const auto char_count = static_cast<uint32_t>(byte_count / 2);
            const auto total = chars->size(dst.bits);
            if (char_start > total || char_count > total - char_start)
                throw StorageError{3, "CopyTo destination out of bounds"};
            copy_dest_id = dst.bits;
            copy_dest_offset = char_start;
            copy_dest_data.resize(char_count);
            copy_staged = true;
            dst_ptr = char_count ? reinterpret_cast<unsigned char*>(copy_dest_data.data()) : &dummy_dst;
        } else if (dst.space == Space::PoolIntArray) {
            if (!dst.bits || dst.bits > int_arrays.size() ||
                byte_count > space_bytes(dst.space, dst.bits) - dst.high)
                throw StorageError{3, "pool array destination out of bounds"};
            dst_ptr = byte_count
                ? reinterpret_cast<unsigned char*>(int_arrays[dst.bits - 1].data()) + dst.high
                : &dummy_dst;
        } else {
            throw StorageError{3, "unsupported memmove destination space"};
        }

        if (!*budget) throw ir::Error{7, caller.token, ins.il, "string edit instruction budget", &plan.core.image};
        if (!depth) throw ir::Error{7, caller.token, ins.il, "string edit call depth", &plan.core.image};
        const auto& callee = *plan.bodies[SpanHelpersMove].fn.method;
        if (trace && *trace) (*trace)(caller, ins, callee, "enter");
        uint64_t sub_budget = *budget;
        try {
            plan.move->run(src_ptr, dst_ptr, static_cast<size_t>(byte_count), sub_budget, depth,
                           trace ? *trace : LinkedByteMove::Trace{});
            *budget = sub_budget;
        } catch (...) {
            *budget = sub_budget <= *budget ? sub_budget : 0;
            if (trace && *trace) (*trace)(caller, ins, callee, "unwind");
            throw;
        }
        if (trace && *trace) (*trace)(caller, ins, callee, "return");
    }

    uint32_t run_sequence_equal(const Method& caller, const Instruction& ins, const Args& args, uint32_t depth) {
        const auto& a = args[0];
        const auto& b = args[1];
        const uint64_t byte_count = (uint64_t{args[2].high} << 32) | args[2].bits;
        if (!byte_count || byte_count > UINT32_MAX ||
            a.space != Space::StringSource || b.space != Space::StringSource ||
            byte_count > space_bytes(a.space, a.bits) - a.high ||
            byte_count > space_bytes(b.space, b.bits) - b.high)
            throw StorageError{3, "invalid SequenceEqual byte regions"};

        const auto make_region = [&](const Slot& s) {
            SpanOrderRegion r{};
            r.storage = (uint64_t{1} << 32) | s.bits;
            r.start = s.high;
            r.count = static_cast<uint32_t>(byte_count);
            const auto sid = s.bits;
            const auto off = s.high;
            r.read = [this, sid, off](uint32_t i) -> uint64_t {
                return read_u8(Space::StringSource, sid, off + i);
            };
            return r;
        };
        if (!*budget) throw ir::Error{7, caller.token, ins.il, "string edit instruction budget", &plan.core.image};
        if (!depth) throw ir::Error{7, caller.token, ins.il, "string edit call depth", &plan.core.image};
        const std::array<SpanOrderRegion, 2> views{make_region(a), make_region(b)};
        const auto& callee = *plan.bodies[SpanSequenceEqual].fn.method;
        if (trace && *trace) (*trace)(caller, ins, callee, "enter");
        int32_t eq = 0;
        try {
            eq = plan.equal->equal_bytes(views, *budget, depth,
                                         trace ? *trace : LinkedSpanOrder::NestedAudit{});
        } catch (...) {
            if (trace && *trace) (*trace)(caller, ins, callee, "unwind");
            throw;
        }
        if (trace && *trace) (*trace)(caller, ins, callee, "return");
        return static_cast<uint32_t>(eq ? 1 : 0);
    }

    Slot invoke_service(Role target, const Args& args, Frame& caller_frame) {
        if (is_zero_intrinsic(target)) return {Num, 0};
        switch (target) {
        case FastAllocateNative: {
            if (args[0].bits != plan.string_type_token) throw StorageError{3, "invalid string allocator method table"};
            const uint64_t raw_len = (uint64_t{args[1].high} << 32) | args[1].bits;
            if (static_cast<int64_t>(raw_len) < 0 || raw_len > UINT32_MAX)
                throw StorageError{3, "invalid string allocation length"};
            pending.allocate(*strings, static_cast<uint32_t>(raw_len));
            pending_active = true;
            return {Text, pending_string_id};
        }
        case ContainsRefs:
            return {Num, 0};
        case UnsafeAsCharByte:
            return {ByteRef, args[0].bits, args[0].high, args[0].space};
        case UnsafeAsCharShort:
            return {ShortRef, args[0].bits, args[0].high, args[0].space};
        case UnsafeAsCharU16:
            return {UShortRef, args[0].bits, args[0].high, args[0].space};
        case UnsafeAsIntByte:
            return {ByteRef, args[0].bits, args[0].high, args[0].space};
        case UnsafeAsObjIntArray:
            return {IntArray, args[0].bits};
        case UnsafeAddCharInt:
            return advance_ref(args[0], static_cast<int32_t>(args[1].bits), 2, CharRef);
        case UnsafeAddCharNint:
            return advance_ref(args[0], static_cast<int64_t>((uint64_t{args[1].high} << 32) | args[1].bits), 2, CharRef);
        case UnsafeAddShortNuint:
            return advance_ref(args[0], static_cast<int64_t>((uint64_t{args[1].high} << 32) | args[1].bits), 2, ShortRef);
        case UnsafeAddU16Nuint:
            return advance_ref(args[0], static_cast<int64_t>((uint64_t{args[1].high} << 32) | args[1].bits), 2, UShortRef);
        case UnsafeAddIntNint:
            return advance_ref(args[0], static_cast<int64_t>((uint64_t{args[1].high} << 32) | args[1].bits), 4, IntRef);
        case UnsafeAddByteNint:
            return advance_ref(args[0], static_cast<int64_t>((uint64_t{args[1].high} << 32) | args[1].bits), 1, ByteRef);
        case ArrayDataChar:
            if (!args[0].bits) throw StorageError{3, "null char array data reference"};
            return {CharRef, args[0].bits, 0, Space::CopyDest};
        case ArrayDataInt:
            if (!args[0].bits || args[0].bits > int_arrays.size())
                throw StorageError{3, "invalid int array data reference"};
            return {IntRef, args[0].bits, 0, Space::PoolIntArray};
        case SrGetResource:
            return {Text, resolve_resource(args[0].bits)};
        case SrFormat3: {
            const uint32_t ids[]{args[1].bits, format_box(args[2])};
            return {Text, strings->format(strings->text(args[0].bits), ids, 2)};
        }
        case SrFormat4: {
            const uint32_t ids[]{args[1].bits, format_box(args[2]), format_box(args[3])};
            return {Text, strings->format(strings->text(args[0].bits), ids, 3)};
        }
        case NullCtor:
            fault = {};
            fault.parameter = args[0].bits;
            return {ExceptionObj, static_cast<uint32_t>(NullCtor)};
        case ArgCtor:
            fault = {};
            fault.message = args[0].bits;
            fault.parameter = args[1].bits;
            return {ExceptionObj, static_cast<uint32_t>(ArgCtor)};
        case RangeActualCtor:
            fault = {};
            fault.parameter = args[0].bits;
            fault.actual = args[1].bits;
            fault.has_actual = true;
            fault.actual_unsigned = args[1].tag == BoxedUInt;
            fault.message = args[2].bits;
            return {ExceptionObj, static_cast<uint32_t>(RangeActualCtor)};
        case RangeDefaultCtor:
            fault = {};
            return {ExceptionObj, static_cast<uint32_t>(RangeDefaultCtor)};
        case RangeNamedCtor:
            fault = {};
            fault.parameter = args[0].bits;
            return {ExceptionObj, static_cast<uint32_t>(RangeNamedCtor)};
        case OomCtor:
            fault = {};
            fault.message = args[0].bits;
            return {ExceptionObj, static_cast<uint32_t>(OomCtor)};
        case IndexCtor:
            fault = {};
            return {ExceptionObj, static_cast<uint32_t>(IndexCtor)};
        case MismatchCtor:
            fault = {};
            return {ExceptionObj, static_cast<uint32_t>(MismatchCtor)};
        case UnsafeAsPtr:
            return {CellPtr, args[0].bits};
        case GcAllocNewArray: {
            if (args[0].bits != 12 || args[2].bits != 0x10 || !worker_stack_bound || args[3].bits != 1 ||
                caller_frame.locals[worker_stack_local].tag != IntArray ||
                caller_frame.locals[worker_stack_local].bits != 0)
                throw StorageError{3, "invalid GC.AllocateNewArray call"};
            caller_frame.locals[worker_stack_local].bits = alloc_int_array(args[1].bits);
            worker_stack_bound = false;
            return {Nil, 0};
        }
        default:
            throw StorageError{5, "unsupported string edit service"};
        }
    }

    Slot run(Role role, Args args, uint32_t depth, bool verify) {
        const auto& body = plan.bodies[role];
        const auto& spec = rule(role);
        const auto& method = *body.fn.method;
        const auto& code = body.fn.code;
        uint32_t il = 0;

        const auto fail_at = [&](int32_t status, const char* why) -> void {
            if (verify) throw metadata::ParseError{status, il, why};
            throw ir::Error{status, method.token, il, why, &plan.core.image};
        };
        const auto check = [&](bool ok) {
            if (!ok) fail_at(3, "invalid string edit stack or storage");
        };

        Frame frame{};
        frame.reached = true;
        std::vector<uint32_t> pending_pcs;
        std::vector<Frame> incoming;
        if (verify) {
            incoming.resize(code.size());
            incoming.at(0) = frame;
            pending_pcs.push_back(0);
        } else {
            if (!depth) fail_at(7, "string edit call depth");
        }

        const auto merge = [&](uint32_t target_pc) {
            check(target_pc < incoming.size());
            if (!body.reachable[target_pc]) return;
            auto& dest = incoming[target_pc];
            if (!dest.reached) {
                dest = frame;
                pending_pcs.push_back(target_pc);
                return;
            }
            check(frame.count == dest.count);
            for (size_t i = 0; i < frame.count; ++i) check(frame.stack[i].tag == dest.stack[i].tag);
            bool changed = false;
            for (size_t i = 0; i < frame.locals.size(); ++i) {
                if (dest.locals[i].tag == Nil || frame.locals[i].tag == dest.locals[i].tag) continue;
                dest.locals[i] = {};
                changed = true;
            }
            if (changed) pending_pcs.push_back(target_pc);
        };

        const auto push = [&](Slot slot) {
            check(slot.tag != Nil && frame.count < method.max_stack && frame.count < frame.stack.size());
            frame.stack[frame.count++] = slot;
        };
        const auto take = [&]() -> Slot {
            check(frame.count != 0);
            return frame.stack[--frame.count];
        };
        const auto pop = [&](Tag expected) -> Slot {
            const auto slot = take();
            check(slot.tag == expected);
            return slot;
        };
        const auto wide_val = [](const Slot& s) -> uint64_t {
            return (uint64_t{s.high} << 32) | s.bits;
        };
        const auto make_wide = [](Tag tag, uint64_t v) -> Slot {
            return {tag, static_cast<uint32_t>(v), static_cast<uint32_t>(v >> 32)};
        };

        uint32_t pc = 0;
        while (verify ? !pending_pcs.empty() : pc < code.size()) {
            if (verify) {
                pc = pending_pcs.back();
                pending_pcs.pop_back();
                frame = incoming[pc];
                check(frame.reached);
            } else {
                if (!body.reachable[pc]) fail_at(5, "unreachable string edit instruction");
                if (!*budget) fail_at(7, "string edit instruction budget");
                --(*budget);
            }

            const auto& ins = code[pc];
            const auto& edge = body.edges[pc];
            il = ins.il;
            ++pc;
            bool next = true;

            const auto branch = [&](bool take_it) {
                if (verify) {
                    merge(ins.target);
                } else if (take_it) {
                    pc = ins.target;
                }
            };

            const auto op = ins.op;
            try {
                switch (op) {
                case 0x00: break;

                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: {
                    check(ins.operand < spec.args.size());
                    auto slot = args[ins.operand];
                    if (verify) slot = {spec.args[ins.operand]};
                    push(slot);
                    break;
                }
                case 0x10: {
                    check(ins.operand < spec.args.size());
                    const auto v = pop(spec.args[ins.operand]);
                    if (!verify) args[ins.operand] = v;
                    break;
                }
                case 0x0f: {
                    check(ins.operand < spec.args.size());
                    const auto arg_tag = spec.args[ins.operand];
                    if (arg_tag == Num && (role == ThrowIfGreaterInt || role == ThrowIfGreaterUInt)) {
                        push({NumAddress, ins.operand});
                    } else if (arg_tag == Num && role == GenericComparerEquals) {
                        push({UnitAddress, ins.operand});
                    } else if (arg_tag == HandleVal) {
                        push({HandleAddr, args[ins.operand].bits});
                    } else if (arg_tag == WriteCharSpan) {
                        push({WriteCharSpanAddr, args[ins.operand].bits});
                    } else if (arg_tag == WriteIntSpan) {
                        push({WriteIntSpanAddr, args[ins.operand].bits});
                    } else if (arg_tag == ReadIntSpan) {
                        push({ReadIntSpanAddr, args[ins.operand].bits});
                    } else {
                        fail_at(5, "unsupported ldarga in string edit");
                    }
                    break;
                }

                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: {
                    check(ins.operand < method.local_count && ins.operand < frame.locals.size());
                    const auto slot = frame.locals[ins.operand];
                    check(slot.tag != Nil);
                    push(slot);
                    break;
                }
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: {
                    check(ins.operand < method.local_count && ins.operand < frame.locals.size());
                    const auto expected = local_tag(role, ins.operand);
                    check(expected != Nil);
                    const auto v = pop(expected);
                    frame.locals[ins.operand] = verify ? Slot{expected} : v;
                    break;
                }
                case 0x12: {
                    check(ins.operand < method.local_count && ins.operand < frame.locals.size());
                    auto& slot = frame.locals[ins.operand];
                    const auto expected = local_tag(role, ins.operand);
                    if (expected == VlbAddr) {
                        if (!verify && !vlb_init) {
                            vlb.span_idx = alloc_span();
                            vlb.pool_arr = 0;
                            vlb.pos = 0;
                            vlb_init = true;
                        }
                        push({VlbAddr, 1});
                    } else if (expected == WriteCharSpan) {
                        if (!verify && slot.tag == Nil) slot = {WriteCharSpan, alloc_span()};
                        else check(slot.tag == WriteCharSpan);
                        push({WriteCharSpanAddr, slot.bits});
                    } else if (expected == ReadCharSpan) {
                        if (slot.tag == Nil) slot = {ReadCharSpan, verify ? 0u : alloc_span()};
                        else check(slot.tag == ReadCharSpan);
                        push({ReadCharSpanAddr, slot.bits});
                    } else if (expected == WriteIntSpan) {
                        if (slot.tag == Nil) slot = {WriteIntSpan, verify ? 0u : alloc_span()};
                        else check(slot.tag == WriteIntSpan);
                        push({WriteIntSpanAddr, slot.bits});
                    } else if (expected == ReadByteSpan) {
                        if (slot.tag == Nil) slot = {ReadByteSpan, verify ? 0u : alloc_span()};
                        else check(slot.tag == ReadByteSpan);
                        push({ReadByteSpanAddr, slot.bits});
                    } else if (expected == NativeHandleVal) {
                        check(slot.tag == NativeHandleVal);
                        push({NativeHandleAddr, slot.bits});
                    } else if (role == GcAllocWorker && ins.operand == 1) {
                        check(slot.tag == IntArray);
                        if (!verify) {
                            worker_stack_local = ins.operand;
                            worker_stack_bound = true;
                        }
                        push({CellRef, 1});
                    } else {
                        fail_at(5, "unsupported ldloca in string edit");
                    }
                    break;
                }

                case 0x14: {
                    if (role == SharedRent) push({AnyArray, 0});
                    else push({IntArray, 0});
                    break;
                }
                case 0x15: push({Num, UINT32_MAX}); break;
                case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
                case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                    push({Num, ins.operand});
                    break;
                case 0x25: {
                    check(frame.count != 0);
                    push(frame.stack[frame.count - 1]);
                    break;
                }
                case 0x26:
                    (void)take();
                    break;

                case 0x72:
                    push({Text, verify ? 0u : strings->symbol(edge.literal)});
                    break;

                case 0x7b: {
                    // ldfld
                    switch (edge.field) {
                    case StringLengthField: {
                        const auto obj = pop(Text);
                        if (!verify && !obj.bits) fail_at(6, "System.NullReferenceException");
                        push({Num, verify ? 0u : text_length(obj.bits)});
                        break;
                    }
                    case SpanRefField: {
                        const auto sp = take();
                        if (sp.tag == WriteCharSpanAddr || sp.tag == WriteCharSpan) {
                            if (verify) push({CharRef});
                            else {
                                const auto& d = spans.at(sp.bits);
                                push({CharRef, d.id, d.byte_offset, d.space});
                            }
                        } else if (sp.tag == WriteIntSpanAddr || sp.tag == WriteIntSpan) {
                            if (verify) push({IntRef});
                            else {
                                const auto& d = spans.at(sp.bits);
                                push({IntRef, d.id, d.byte_offset, d.space});
                            }
                        } else fail_at(3, "invalid Span._reference receiver");
                        break;
                    }
                    case SpanLenField: {
                        const auto sp = take();
                        check(sp.tag == WriteCharSpanAddr || sp.tag == WriteCharSpan ||
                              sp.tag == WriteIntSpanAddr || sp.tag == WriteIntSpan);
                        push({Num, verify ? 0u : spans.at(sp.bits).length});
                        break;
                    }
                    case RoSpanRefField: {
                        const auto sp = take();
                        if (sp.tag == ReadCharSpanAddr) {
                            if (verify) push({CharRef});
                            else {
                                const auto& d = spans.at(sp.bits);
                                push({CharRef, d.id, d.byte_offset, d.space});
                            }
                        } else if (sp.tag == ReadIntSpanAddr) {
                            if (verify) push({IntRef});
                            else {
                                const auto& d = spans.at(sp.bits);
                                push({IntRef, d.id, d.byte_offset, d.space});
                            }
                        } else if (sp.tag == ReadByteSpanAddr) {
                            if (verify) push({ByteRef});
                            else {
                                const auto& d = spans.at(sp.bits);
                                push({ByteRef, d.id, d.byte_offset, d.space});
                            }
                        } else fail_at(3, "invalid ReadOnlySpan._reference receiver");
                        break;
                    }
                    case RoSpanLenField: {
                        const auto sp = take();
                        check(sp.tag == ReadCharSpanAddr || sp.tag == ReadIntSpanAddr || sp.tag == ReadByteSpanAddr);
                        push({Num, verify ? 0u : spans.at(sp.bits).length});
                        break;
                    }
                    case VlbPosField:
                        (void)pop(VlbAddr);
                        push({Num, verify ? 0u : vlb.pos});
                        break;
                    case VlbPoolField:
                        (void)pop(VlbAddr);
                        push({IntArray, verify ? 0u : vlb.pool_arr});
                        break;
                    case VlbSpanField:
                        (void)pop(VlbAddr);
                        push({WriteIntSpan, verify ? 0u : alloc_span(spans.at(vlb.span_idx))});
                        break;
                    case SharedBucketsField:
                        (void)pop(PoolObj);
                        push({PartitionsArray, 1});
                        break;
                    case TlsSlotArrayField: {
                        const auto slot_addr = pop(TlsSlotAddr);
                        push({AnyArray, verify ? 0u : tls_buckets.at(slot_addr.bits)});
                        break;
                    }
                    case EventEnabledField:
                        (void)pop(EventLog);
                        push({Num, 0});
                        break;
                    case RuntimeHandleTypeField: {
                        const auto addr = pop(HandleAddr);
                        push({TypeObj, addr.bits});
                        break;
                    }
                    case RuntimeTypeHandleField: {
                        const auto obj = pop(TypeObj);
                        push({NativeType, obj.bits});
                        break;
                    }
                    case TypeHandleAddrField: {
                        const auto addr = pop(NativeHandleAddr);
                        push({NativeType, addr.bits});
                        break;
                    }
                    case MethodTableFlagsField: {
                        const auto mt = pop(NativeType);
                        // 4 = Int32 (ValueType flag 0x40000); 8/12 = String/Int32[] (reference type, 0).
                        push({Num, (!verify && mt.bits == 4) ? 0x00040000u : 0u});
                        break;
                    }
                    default:
                        fail_at(5, "unsupported ldfld in string edit");
                    }
                    break;
                }

                case 0x7c: {
                    // ldflda
                    if (edge.field == StringFirstChar) {
                        const auto obj = pop(Text);
                        if (!verify && !obj.bits) fail_at(6, "System.NullReferenceException");
                        const auto sp = (!verify && obj.bits == pending_string_id)
                            ? Space::PendingString : Space::StringSource;
                        push({CharRef, obj.bits, 0, sp});
                    } else if (edge.field == VlbSpanField) {
                        (void)pop(VlbAddr);
                        push({WriteIntSpanAddr, verify ? 0u : vlb.span_idx});
                    } else {
                        fail_at(5, "unsupported ldflda in string edit");
                    }
                    break;
                }

                case 0x7d: {
                    // stfld
                    switch (edge.field) {
                    case SpanRefField: {
                        const auto ref = take();
                        const auto addr = take();
                        check((addr.tag == WriteCharSpanAddr && ref.tag == CharRef) ||
                              (addr.tag == WriteIntSpanAddr && (ref.tag == IntRef || ref.tag == Ptr)));
                        if (!verify) {
                            auto& d = spans.at(addr.bits);
                            d.space = ref.space;
                            d.id = ref.bits;
                            d.byte_offset = ref.high;
                        }
                        break;
                    }
                    case SpanLenField: {
                        const auto len = pop(Num);
                        const auto addr = take();
                        check(addr.tag == WriteCharSpanAddr || addr.tag == WriteIntSpanAddr);
                        if (!verify) {
                            auto& d = spans.at(addr.bits);
                            d.length = len.bits;
                            if (d.space == Space::Localloc && static_cast<uint64_t>(d.length) * 4 > localloc_buf.size())
                                throw StorageError{3, "Span<int> exceeds localloc buffer"};
                        }
                        break;
                    }
                    case RoSpanRefField: {
                        const auto ref = take();
                        const auto addr = take();
                        check((addr.tag == ReadCharSpanAddr && ref.tag == CharRef) ||
                              (addr.tag == ReadIntSpanAddr && ref.tag == IntRef) ||
                              (addr.tag == ReadByteSpanAddr && (ref.tag == ByteRef || ref.tag == Ptr)));
                        if (!verify) {
                            auto& d = spans.at(addr.bits);
                            d.space = ref.space;
                            d.id = ref.bits;
                            d.byte_offset = ref.high;
                        }
                        break;
                    }
                    case RoSpanLenField: {
                        const auto len = pop(Num);
                        const auto addr = take();
                        check(addr.tag == ReadCharSpanAddr || addr.tag == ReadIntSpanAddr || addr.tag == ReadByteSpanAddr);
                        if (!verify) {
                            auto& d = spans.at(addr.bits);
                            d.length = len.bits;
                            if (d.space == Space::FieldRva && d.length > plan.log2_debruijn.size())
                                throw StorageError{3, "ReadOnlySpan<byte> exceeds FieldRVA"};
                        }
                        break;
                    }
                    case VlbPosField: {
                        const auto v = pop(Num);
                        (void)pop(VlbAddr);
                        if (!verify) vlb.pos = v.bits;
                        break;
                    }
                    case VlbPoolField: {
                        const auto v = pop(IntArray);
                        (void)pop(VlbAddr);
                        if (!verify) vlb.pool_arr = v.bits;
                        break;
                    }
                    case VlbSpanField: {
                        const auto v = pop(WriteIntSpan);
                        (void)pop(VlbAddr);
                        if (!verify) spans.at(vlb.span_idx) = spans.at(v.bits);
                        break;
                    }
                    case TlsSlotArrayField: {
                        const auto arr = take();
                        check(arr.tag == IntArray || arr.tag == AnyArray);
                        const auto addr = pop(TlsSlotAddr);
                        if (!verify) {
                            if (role == TlsSlotCtor) temp_tls_arr = arr.bits;
                            else tls_buckets.at(addr.bits) = arr.bits;
                        }
                        break;
                    }
                    case TlsSlotStampField: {
                        (void)pop(Num);
                        (void)pop(TlsSlotAddr);
                        break;
                    }
                    case RuntimeHandleTypeField: {
                        const auto ty = pop(TypeObj);
                        (void)pop(HandleAddr);
                        if (!verify) temp_handle_type = ty.bits;
                        break;
                    }
                    case TypeHandleAddrField: {
                        const auto addr = pop(NativeType);
                        (void)pop(NativeHandleAddr);
                        if (!verify) temp_native_addr = addr.bits;
                        break;
                    }
                    case StackHandlePtrField: {
                        const auto ptr = pop(CellPtr);
                        (void)pop(StackHandleAddr);
                        if (!verify) temp_stack_ptr = ptr.bits;
                        break;
                    }
                    default:
                        fail_at(5, "unsupported stfld in string edit");
                    }
                    break;
                }

                case 0x7e: {
                    // ldsfld
                    switch (edge.field) {
                    case StringEmpty:
                        push({Text, verify ? 0u : strings->symbol(u"")});
                        break;
                    case ComparerDefaultField:
                        push({Comparer, 1});
                        break;
                    case PoolSharedField:
                        push({PoolObj, 1});
                        break;
                    case SharedTlsField:
                        push({TlsArray, 1});
                        break;
                    case EventLogField:
                        push({EventLog, 1});
                        break;
                    default:
                        fail_at(5, "unsupported ldsfld in string edit");
                    }
                    break;
                }

                case 0x7f: {
                    check(edge.field == Log2DeBruijnField);
                    push({Ptr, 0, 0, Space::FieldRva});
                    break;
                }

                case 0x47: {
                    // ldind.u1
                    const auto ref = pop(ByteRef);
                    push({Num, verify ? 0u : static_cast<uint32_t>(read_u8(ref.space, ref.bits, ref.high))});
                    break;
                }
                case 0x49: {
                    // ldind.u2
                    const auto ref = take();
                    if (ref.tag == UnitAddress) {
                        push({Num, verify ? 0u : (args[0].bits & 0xffffu)});
                    } else {
                        check(ref.tag == CharRef);
                        push({Num, verify ? 0u : static_cast<uint32_t>(read_u16(ref.space, ref.bits, ref.high))});
                    }
                    break;
                }
                case 0x4a: {
                    // ldind.i4
                    const auto ref = take();
                    if (ref.tag == NumAddress) {
                        push({Num, verify ? 0u : args[0].bits});
                    } else {
                        check(ref.tag == IntRef);
                        push({Num, verify ? 0u : static_cast<uint32_t>(read_i32(ref.space, ref.bits, ref.high))});
                    }
                    break;
                }
                case 0x4b: {
                    // ldind.u4
                    (void)pop(NumAddress);
                    push({Num, verify ? 0u : args[0].bits});
                    break;
                }

                case 0x71: {
                    // ldobj
                    const auto ref = take();
                    if (role == SpanNonPackedVal) {
                        check(ref.tag == ShortRef);
                        const uint32_t v = verify ? 0u
                            : static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(
                                read_u16(ref.space, ref.bits, ref.high))));
                        push({Num, v});
                    } else if (role == ReplaceValueU16) {
                        check(ref.tag == UShortRef);
                        push({Num, verify ? 0u : static_cast<uint32_t>(read_u16(ref.space, ref.bits, ref.high))});
                    } else {
                        fail_at(5, "unsupported ldobj in string edit");
                    }
                    break;
                }

                case 0x81: {
                    // stobj
                    if (role == ReplaceValueU16) {
                        const auto val = pop(Num);
                        const auto dst = pop(UShortRef);
                        if (!verify) {
                            if (dst.space != Space::PendingString || (dst.high & 1u))
                                throw StorageError{3, "invalid ReplaceValueType destination"};
                            auto* out = pending.region(dst.high / 2, 1);
                            const uint16_t ch = static_cast<uint16_t>(val.bits & 0xffffu);
                            out[0] = static_cast<unsigned char>(ch & 0xffu);
                            out[1] = static_cast<unsigned char>(ch >> 8);
                        }
                    } else if (role == VlbAppend || role == VlbAddResize) {
                        const auto val = pop(Num);
                        const auto dst = pop(IntRef);
                        if (!verify) write_i32(dst.space, dst.bits, dst.high, static_cast<int32_t>(val.bits));
                    } else if (role == SharedReturn) {
                        const auto val = pop(TlsSlotVal);
                        const auto addr = pop(TlsSlotAddr);
                        if (!verify) tls_buckets.at(addr.bits) = val.bits;
                    } else {
                        fail_at(5, "unsupported stobj in string edit");
                    }
                    break;
                }

                case 0x8c: {
                    // box
                    const auto v = pop(Num);
                    if (role == ThrowGreaterUInt) push({BoxedUInt, v.bits});
                    else if (role == GenericComparerEquals) push({BoxedU16, (v.bits & 0xffffu) | 0x10000u});
                    else push({BoxedInt, v.bits});
                    break;
                }

                case 0x8d: {
                    // newarr
                    const auto len = pop(Num);
                    if (verify) push({IntArray});
                    else {
                        if (static_cast<int32_t>(len.bits) < 0) fail_at(6, "System.OverflowException");
                        push({IntArray, alloc_int_array(len.bits)});
                    }
                    break;
                }

                case 0x8e: {
                    // ldlen
                    const auto arr = take();
                    uint32_t len = 0;
                    if (arr.tag == CharArray) {
                        if (!verify) {
                            if (!arr.bits) fail_at(6, "System.NullReferenceException");
                            len = chars->size(arr.bits);
                        }
                    } else if (arr.tag == IntArray) {
                        if (!verify) {
                            if (!arr.bits || arr.bits > int_arrays.size())
                                fail_at(6, "System.NullReferenceException");
                            len = static_cast<uint32_t>(int_arrays[arr.bits - 1].size());
                        }
                    } else if (arr.tag == TlsArray || arr.tag == PartitionsArray) {
                        len = static_cast<uint32_t>(tls_buckets.size());
                    } else {
                        fail_at(3, "invalid ldlen operand");
                    }
                    push({NativeCount, len, 0});
                    break;
                }

                case 0x8f: {
                    // ldelema SharedArrayPoolThreadLocalArray
                    const auto idx = pop(Num);
                    (void)pop(TlsArray);
                    if (!verify && idx.bits >= tls_buckets.size()) fail_at(6, "System.IndexOutOfRangeException");
                    push({TlsSlotAddr, idx.bits});
                    break;
                }

                case 0x9a: {
                    // ldelem.ref on SharedArrayPoolPartitions[]
                    const auto idx = pop(Num);
                    (void)pop(PartitionsArray);
                    if (!verify && idx.bits >= tls_buckets.size()) fail_at(6, "System.IndexOutOfRangeException");
                    push({PartitionObj, 0});
                    break;
                }

                case 0xd0:
                    push({HandleVal, edge.token});
                    break;

                case 0xfe0f: {
                    // localloc
                    const auto sz = pop(NativeCount);
                    if (!verify) {
                        const auto n = wide_val(sz);
                        if (!localloc_buf.empty() || n > 4096)
                            throw StorageError{7, "invalid string edit localloc"};
                        localloc_buf.assign(static_cast<size_t>(n), 0);
                    }
                    push({Ptr, 1, 0, Space::Localloc});
                    break;
                }

                case 0xfe15: {
                    // initobj
                    const auto addr = take();
                    check(addr.tag == ReadCharSpanAddr || addr.tag == WriteIntSpanAddr);
                    if (!verify) spans.at(addr.bits) = {};
                    break;
                }

                case 0xfe1c: {
                    // sizeof
                    push({Num, role == BufferMoveChar ? 2u : 4u});
                    break;
                }

                case 0x68: {
                    // conv.i2
                    const auto v = pop(Num);
                    push({Num, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v.bits & 0xffffu)))});
                    break;
                }
                case 0x69: {
                    // conv.i4
                    const auto v = take();
                    check(v.tag == Num || v.tag == NativeCount || v.tag == Wide);
                    push({Num, v.bits});
                    break;
                }
                case 0x6a: {
                    // conv.i8
                    const auto v = pop(Num);
                    push(make_wide(Wide, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.bits)))));
                    break;
                }
                case 0x6e: {
                    // conv.u8
                    const auto v = pop(Num);
                    push(make_wide(Wide, static_cast<uint64_t>(v.bits)));
                    break;
                }
                case 0xd3: {
                    // conv.i
                    const auto v = take();
                    check(v.tag == Num || v.tag == NativeCount);
                    const uint64_t w = v.tag == NativeCount
                        ? wide_val(v)
                        : static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.bits)));
                    push(make_wide(NativeCount, w));
                    break;
                }
                case 0xe0: {
                    // conv.u
                    const auto v = take();
                    check(v.tag == Num || v.tag == NativeCount);
                    const uint64_t w = v.tag == NativeCount ? wide_val(v) : static_cast<uint64_t>(v.bits);
                    push(make_wide(NativeCount, w));
                    break;
                }

                case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5f: case 0x60: case 0x61: case 0x62: case 0x64: {
                    const auto b = take();
                    const auto a = take();
                    if (a.tag == Num && b.tag == Num) {
                        uint32_t r = 0;
                        if (op == 0x58) r = a.bits + b.bits;
                        else if (op == 0x59) r = a.bits - b.bits;
                        else if (op == 0x5a) r = a.bits * b.bits;
                        else if (op == 0x5b) {
                            if (!verify && !b.bits) fail_at(6, "System.DivideByZeroException");
                            const auto ai = static_cast<int32_t>(a.bits);
                            const auto bi = static_cast<int32_t>(b.bits);
                            if (!verify && ai == INT32_MIN && bi == -1) fail_at(6, "System.OverflowException");
                            r = verify ? 0u : static_cast<uint32_t>(ai / bi);
                        } else if (op == 0x5f) r = a.bits & b.bits;
                        else if (op == 0x60) r = a.bits | b.bits;
                        else if (op == 0x61) r = a.bits ^ b.bits;
                        else if (op == 0x62) r = a.bits << (b.bits & 31u);
                        else r = a.bits >> (b.bits & 31u);
                        push({Num, r});
                    } else if (a.tag == Wide && b.tag == Wide && (op == 0x58 || op == 0x59 || op == 0x5a)) {
                        const uint64_t aw = wide_val(a), bw = wide_val(b);
                        const uint64_t rw = op == 0x58 ? aw + bw : op == 0x59 ? aw - bw : aw * bw;
                        push(make_wide(Wide, rw));
                    } else if ((a.tag == NativeCount || a.tag == NativeType) &&
                               (b.tag == NativeCount || b.tag == Num) &&
                               (op == 0x58 || op == 0x59 || op == 0x5a || op == 0x5f)) {
                        const uint64_t aw = wide_val(a);
                        const uint64_t bw = b.tag == NativeCount
                            ? wide_val(b)
                            : static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(b.bits)));
                        const uint64_t rw = op == 0x58 ? aw + bw : op == 0x59 ? aw - bw
                                          : op == 0x5a ? aw * bw : (aw & bw);
                        push(make_wide(a.tag, rw));
                    } else {
                        fail_at(3, "invalid arithmetic operand types");
                    }
                    break;
                }

                case 0xfe01: case 0xfe03: case 0xfe04: {
                    const auto b = take();
                    const auto a = take();
                    uint32_t r = 0;
                    if (a.tag == Num && b.tag == Num) {
                        if (op == 0xfe01) r = (a.bits == b.bits) ? 1u : 0u;
                        else if (op == 0xfe03) r = (a.bits > b.bits) ? 1u : 0u;
                        else r = (static_cast<int32_t>(a.bits) < static_cast<int32_t>(b.bits)) ? 1u : 0u;
                    } else if ((a.tag == NativeCount || a.tag == NativeType) &&
                               (b.tag == NativeCount || b.tag == NativeType) && op == 0xfe03) {
                        r = (wide_val(a) > wide_val(b)) ? 1u : 0u;
                    } else {
                        fail_at(3, "invalid comparison operand types");
                    }
                    push({Num, r});
                    break;
                }

                case 0x2b: case 0x38:
                    branch(true);
                    next = false;
                    break;

                case 0x2c: case 0x39: case 0x2d: case 0x3a: {
                    const auto v = take();
                    check(v.tag == Num || v.tag == NativeCount || v.tag == Text || v.tag == CharArray ||
                          v.tag == IntArray || v.tag == AnyArray || v.tag == TlsArray ||
                          v.tag == PartitionObj || v.tag == BoxedU16 || v.tag == TypeObj);
                    const bool nonzero = (v.tag == NativeCount) ? (wide_val(v) != 0) : (v.bits != 0);
                    const bool cond = (op == 0x2d || op == 0x3a) ? nonzero : !nonzero;
                    branch(cond);
                    break;
                }

                case 0x2e: case 0x3b: case 0x2f: case 0x3c: case 0x30: case 0x3d:
                case 0x31: case 0x3e: case 0x32: case 0x3f: case 0x33: case 0x40:
                case 0x34: case 0x41: case 0x35: case 0x42: case 0x36: case 0x43:
                case 0x37: case 0x44: {
                    const auto b = take();
                    const auto a = take();
                    bool take_it = false;
                    if (a.tag == Num && b.tag == Num) {
                        const auto as = static_cast<int32_t>(a.bits), bs = static_cast<int32_t>(b.bits);
                        const auto au = a.bits, bu = b.bits;
                        if (op == 0x2e || op == 0x3b) take_it = (au == bu);
                        else if (op == 0x2f || op == 0x3c) take_it = (as >= bs);
                        else if (op == 0x30 || op == 0x3d) take_it = (as > bs);
                        else if (op == 0x31 || op == 0x3e) take_it = (as <= bs);
                        else if (op == 0x32 || op == 0x3f) take_it = (as < bs);
                        else if (op == 0x33 || op == 0x40) take_it = (au != bu);
                        else if (op == 0x34 || op == 0x41) take_it = (au >= bu);
                        else if (op == 0x35 || op == 0x42) take_it = (au > bu);
                        else if (op == 0x36 || op == 0x43) take_it = (au <= bu);
                        else take_it = (au < bu);
                    } else if ((a.tag == Wide && b.tag == Wide) ||
                               (a.tag == NativeCount && b.tag == NativeCount)) {
                        const uint64_t au = wide_val(a), bu = wide_val(b);
                        const int64_t as = static_cast<int64_t>(au), bs = static_cast<int64_t>(bu);
                        if (op == 0x2e || op == 0x3b) take_it = (au == bu);
                        else if (op == 0x2f || op == 0x3c) take_it = (as >= bs);
                        else if (op == 0x30 || op == 0x3d) take_it = (as > bs);
                        else if (op == 0x31 || op == 0x3e) take_it = (as <= bs);
                        else if (op == 0x32 || op == 0x3f) take_it = (as < bs);
                        else if (op == 0x33 || op == 0x40) take_it = (au != bu);
                        else if (op == 0x34 || op == 0x41) take_it = (au >= bu);
                        else if (op == 0x35 || op == 0x42) take_it = (au > bu);
                        else if (op == 0x36 || op == 0x43) take_it = (au <= bu);
                        else take_it = (au < bu);
                    } else {
                        fail_at(3, "invalid branch comparison operand types");
                    }
                    branch(take_it);
                    break;
                }

                case 0x45: {
                    // switch
                    const auto sel = pop(Num);
                    if (verify) {
                        for (const auto tgt : ins.targets) merge(tgt);
                    } else if (sel.bits < ins.targets.size()) {
                        pc = ins.targets[sel.bits];
                    }
                    break;
                }

                case 0x28: case 0x6f: case 0x73: {
                    const auto target = edge.target;
                    check(target != Count);
                    const auto& callee_spec = rule(target);
                    const auto& callee = *plan.bodies[target].fn.method;
                    const bool is_ctor = op == 0x73;
                    const bool service_ctor = is_ctor && is_service(target);
                    const size_t pop_count = (is_ctor && !service_ctor)
                        ? callee_spec.args.size() - 1 : callee_spec.args.size();
                    Args call_args{};
                    for (size_t i = pop_count; i > 0; --i) {
                        const size_t arg_idx = (is_ctor && !service_ctor) ? i : (i - 1);
                        check(arg_idx < call_args.size());
                        const auto v = take();
                        check(compatible_arg(v.tag, callee_spec.args[arg_idx], target, arg_idx));
                        call_args[arg_idx] = v;
                    }
                    const auto out_tag = is_ctor ? constructed(target) : callee_spec.result;
                    Slot ret_slot{out_tag};

                    if (!verify) {
                        if (is_stub(target)) fail_at(5, "unexpected non-primitive branch in string edit");
                        if (target == SpanHelpersMove) {
                            run_memmove(method, ins, call_args, depth - 1);
                        } else if (target == SpanSequenceEqual) {
                            ret_slot = {Num, run_sequence_equal(method, ins, call_args, depth - 1)};
                        } else if (is_service(target)) {
                            if (trace && *trace) (*trace)(method, ins, callee, "service");
                            ret_slot = invoke_service(target, call_args, frame);
                        } else {
                            // Managed IL call (or managed value-type constructor).
                            if (op == 0x6f && !ins.constraint && !call_args[0].bits)
                                fail_at(6, "System.NullReferenceException");
                            if (is_ctor) {
                                if (out_tag == WriteCharSpan || out_tag == ReadCharSpan ||
                                    out_tag == WriteIntSpan || out_tag == ReadIntSpan ||
                                    out_tag == ReadByteSpan) {
                                    call_args[0] = {callee_spec.args[0], alloc_span()};
                                } else {
                                    call_args[0] = {callee_spec.args[0], 1};
                                }
                            } else if (ins.constraint && (target == IntCompareTo || target == UIntCompareTo)) {
                                // arg0 was NumAddress holding caller arg index.
                                call_args[0] = {NumAddress, args[call_args[0].bits].bits};
                            } else if (ins.constraint && target == UInt16Equals) {
                                call_args[0] = {UnitAddress, args[call_args[0].bits].bits};
                            }
                            if (trace && *trace) (*trace)(method, ins, callee, "enter");
                            try {
                                ret_slot = run(target, call_args, depth - 1, false);
                            } catch (...) {
                                if (trace && *trace) (*trace)(method, ins, callee, "unwind");
                                throw;
                            }
                            if (trace && *trace) (*trace)(method, ins, callee, "return");
                            if (is_ctor) {
                                if (target == RuntimeHandleCtor) ret_slot = {HandleVal, temp_handle_type};
                                else if (target == TypeHandleCtor) ret_slot = {NativeHandleVal, temp_native_addr};
                                else if (target == StackHandleCtor) ret_slot = {StackHandleVal, temp_stack_ptr};
                                else if (target == TlsSlotCtor) ret_slot = {TlsSlotVal, temp_tls_arr};
                                else ret_slot = {out_tag, call_args[0].bits};
                            }
                        }
                    }
                    if (out_tag != Nil) push(verify ? Slot{out_tag} : ret_slot);
                    break;
                }

                case 0x7a: {
                    const auto ex = pop(ExceptionObj);
                    check(!frame.count);
                    if (!verify) {
                        if (trace && *trace) (*trace)(method, ins, method, "throw");
                        const auto kind = static_cast<Role>(ex.bits);
                        const char* type_name =
                            kind == NullCtor ? "System.ArgumentNullException" :
                            kind == ArgCtor ? "System.ArgumentException" :
                            kind == OomCtor ? "System.OutOfMemoryException" :
                            kind == IndexCtor ? "System.IndexOutOfRangeException" :
                            kind == MismatchCtor ? "System.ArrayTypeMismatchException" :
                                                   "System.ArgumentOutOfRangeException";
                        Failure err{};
                        err.status = 6;
                        err.token = method.token;
                        err.il_offset = il;
                        err.reason = type_name;
                        err.image = &plan.core.image;
                        err.parameter = fault.parameter;
                        err.message = fault.message;
                        err.actual = fault.actual;
                        err.has_actual = fault.has_actual;
                        err.actual_unsigned = fault.actual_unsigned;
                        throw err;
                    }
                    next = false;
                    break;
                }

                case 0x2a: {
                    Slot ret{Nil};
                    if (spec.result != Nil) {
                        ret = take();
                        check(ret.tag == spec.result ||
                              (role == RuntimeHandleValue && spec.result == NativeType && ret.tag == NativeCount));
                    }
                    check(!frame.count);
                    if (!verify) return ret;
                    next = false;
                    break;
                }

                default:
                    fail_at(5, "unsupported string edit instruction");
                }
            } catch (const StorageError& error) {
                fail_at(error.status, error.reason);
            } catch (const std::out_of_range&) {
                fail_at(3, "string edit index out of range");
            } catch (const std::bad_alloc&) {
                fail_at(7, "string edit storage limit");
            }

            if (verify && next) merge(pc);
        }

        if (verify) {
            for (size_t i = 0; i < incoming.size(); ++i) {
                check(!body.reachable[i] || incoming[i].reached);
            }
            return {spec.result};
        }
        fail_at(3, "unterminated string edit method");
        return {Nil};
    }
};

LinkedStringEdit::Program::Program(const Module& module, uint32_t declaration)
    : core(module) {
    Binder{*this, module, module.tables}.build(declaration);
    for (unsigned i = 0; i < Count; ++i) {
        const auto role = static_cast<Role>(i);
        if (active[i] && managed(role)) Execution{*this}.run(role, {}, 1, true);
    }
}

uint32_t LinkedStringEdit::execute(uint32_t receiver, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4,
                                   StringPool& strings, Chars& chars, uint64_t& budget, uint32_t depth,
                                   const Trace& trace, const Resource& resource) const {
    Program::Execution exec{*program_, &strings, &chars, &budget, &trace, &resource};
    Program::Execution::Args args{};
    const auto root = program_->root;
    if (root == Program::CopyTo) {
        args[0] = {Program::Text, receiver};
        args[1] = {Program::Num, a1};
        args[2] = {Program::CharArray, a2};
        args[3] = {Program::Num, a3};
        args[4] = {Program::Num, a4};
    } else if (root == Program::Insert) {
        args[0] = {Program::Text, receiver};
        args[1] = {Program::Num, a1};
        args[2] = {Program::Text, a2};
    } else if (root == Program::ReplaceChar) {
        args[0] = {Program::Text, receiver};
        args[1] = {Program::Num, a1 & 0xffffu};
        args[2] = {Program::Num, a2 & 0xffffu};
    } else {
        args[0] = {Program::Text, receiver};
        args[1] = {Program::Text, a1};
        args[2] = {Program::Text, a2};
    }
    const auto out = exec.run(root, args, depth, false);
    try {
        if (root == Program::CopyTo) {
            if (exec.copy_staged && !exec.copy_dest_data.empty())
                chars.copy(exec.copy_dest_id, exec.copy_dest_offset, exec.copy_dest_data);
            return 0;
        }
        if (out.bits == Program::Execution::pending_string_id) {
            if (!exec.pending_active) throw StorageError{3, "missing pending string"};
            return exec.pending.publish(strings);
        }
        if (exec.pending_active) throw StorageError{3, "abandoned pending string"};
        if (!out.bits && receiver) throw StorageError{3, "null string edit result"};
        return out.bits;
    } catch (const StorageError& error) {
        throw ir::Error{error.status, target().token, 0, error.reason, &image()};
    }
}
