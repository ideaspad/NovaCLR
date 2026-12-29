// Verified abstract checker (verify = true) and synchronous CoreLib IL interpreter
// (verify = false) for LinkedStringCasing. Included inside namespace novaclr::vm::typed.

struct LinkedStringCasing::Program::Execution {
    enum Space : uint8_t {
        NoSpace, StringSource, PendingString, StackChar,
        UniLevel1, UniLevel2, UniLevel3, UniUpper, UniLower,
    };

    static constexpr uint32_t kPtrBase = 0x10000000u;
    static constexpr uint32_t kPtrMin = 0x0fff0000u;
    static constexpr uint32_t kPtrMax = 0x70000000u;

    struct Slot {
        Tag tag = Nil;
        uint32_t bits = 0;
        uint32_t high = 0;
        Space space = NoSpace;
    };

    struct SpanData {
        Space space = NoSpace;
        uint32_t owner = 0;
        uint32_t byte_offset = 0;
        uint32_t length = 0;
    };

    struct TupleData {
        uint32_t item1 = 0;
        uint32_t item2 = 0;
    };

    struct ExcData {
        const char* type = nullptr;
        uint32_t parameter = 0;
        uint32_t message = 0;
        uint32_t actual = 0;
        bool has_actual = false;
    };

    struct Frame {
        bool reached = false;
        size_t count = 0;
        std::array<Slot, 16> stack{};
        std::array<Slot, 12> locals{};
        std::array<uint32_t, 12> local_cells{};
    };

    const Program& plan;
    StringPool* strings = nullptr;
    uint64_t* budget = nullptr;
    const Trace* trace = nullptr;
    const Resource* resource = nullptr;
    bool verify = false;

    LinkedStringConstruction pending{};
    bool has_pending = false;
    std::vector<SpanData> spans{};
    std::vector<TupleData> tuples{};
    std::vector<uint16_t> char_cells{};
    std::vector<uint32_t> handle_slots{};
    std::vector<uint32_t> native_handle_slots{};
    std::vector<ExcData> exceptions{};

    static uint64_t wide_of(const Slot& s) {
        return (static_cast<uint64_t>(s.high) << 32) | s.bits;
    }

    static Slot make_wide(Tag tag, uint64_t value) {
        return {tag, static_cast<uint32_t>(value), static_cast<uint32_t>(value >> 32), NoSpace};
    }

    static std::u16string int32_decimal(int32_t value) {
        std::u16string out;
        uint64_t mag = 0;
        if (value < 0) {
            out.push_back(u'-');
            mag = static_cast<uint64_t>(-(static_cast<int64_t>(value)));
        } else {
            mag = static_cast<uint64_t>(value);
        }
        std::u16string rev;
        do {
            rev.push_back(static_cast<char16_t>(u'0' + (mag % 10)));
            mag /= 10;
        } while (mag);
        out.append(rev.rbegin(), rev.rend());
        return out;
    }

    [[noreturn]] void fail_at(const Method& m, uint32_t il, int32_t status, const char* why) const {
        if (verify) throw metadata::ParseError{status, il, why};
        throw ir::Error{status, m.token, il, why, &plan.core.image};
    }

    [[noreturn]] void throw_null_ref(const Method& m, uint32_t il) const {
        Failure f{};
        static_cast<ir::Error&>(f) = ir::Error{6, m.token, il, "System.NullReferenceException", &plan.core.image};
        throw f;
    }

    uint8_t read_u8(const Method& m, uint32_t il, Space space, uint32_t owner, uint32_t off, bool allow_nul) const {
        switch (space) {
        case StringSource: {
            if (!owner) throw_null_ref(m, il);
            const auto& text = strings->text(owner);
            const size_t limit = (text.size() + (allow_nul ? 1u : 0u)) * 2u;
            if (off >= limit) fail_at(m, il, 3, "string read out of range");
            const size_t ci = off >> 1;
            const uint16_t ch = ci < text.size() ? static_cast<uint16_t>(text[ci]) : 0u;
            return static_cast<uint8_t>((off & 1u) ? (ch >> 8) : (ch & 0xffu));
        }
        case StackChar: {
            if (owner >= char_cells.size() || off >= 2u) fail_at(m, il, 3, "stack char read out of range");
            const uint16_t ch = char_cells[owner];
            return static_cast<uint8_t>((off & 1u) ? (ch >> 8) : (ch & 0xffu));
        }
        case UniLevel1: case UniLevel2: case UniLevel3: case UniUpper: case UniLower: {
            const auto& tbl = plan.uni_tables[static_cast<size_t>(space - UniLevel1)];
            if (off >= tbl.size()) fail_at(m, il, 3, "CharUnicodeInfo table read out of range");
            return tbl[off];
        }
        default:
            fail_at(m, il, 3, "invalid memory space read");
        }
    }

    uint16_t read_u16(const Method& m, uint32_t il, Space space, uint32_t owner, uint32_t off, bool allow_nul) const {
        const uint16_t lo = read_u8(m, il, space, owner, off, allow_nul);
        const uint16_t hi = read_u8(m, il, space, owner, off + 1u, allow_nul);
        return static_cast<uint16_t>(lo | (hi << 8));
    }

    uint32_t read_u32(const Method& m, uint32_t il, Space space, uint32_t owner, uint32_t off, bool allow_nul) const {
        const uint32_t lo = read_u16(m, il, space, owner, off, allow_nul);
        const uint32_t hi = read_u16(m, il, space, owner, off + 2u, allow_nul);
        return lo | (hi << 16);
    }

    uint64_t read_u64(const Method& m, uint32_t il, Space space, uint32_t owner, uint32_t off, bool allow_nul) const {
        const uint64_t lo = read_u32(m, il, space, owner, off, allow_nul);
        const uint64_t hi = read_u32(m, il, space, owner, off + 4u, allow_nul);
        return lo | (hi << 32);
    }

    static bool is_ref_tag(Tag t) {
        return t == CharRef || t == ByteRef || t == ShortRef || t == UShortRef;
    }

    Slot advance_ref(const Method& m, uint32_t il, const Slot& ref, int64_t delta_bytes) const {
        if (verify) return {ref.tag, 0, 0, NoSpace};
        const int64_t next = static_cast<int64_t>(ref.high) + delta_bytes;
        if (next < 0 || next > 0x7fffffffLL) fail_at(m, il, 3, "reference offset out of range");
        return {ref.tag, ref.bits, static_cast<uint32_t>(next), ref.space};
    }

    Slot advance_ptr(const Method& m, uint32_t il, const Slot& ptr, int64_t delta_bytes) const {
        if (verify) return {CharPtr, 0, kPtrBase, NoSpace};
        const int64_t next = static_cast<int64_t>(ptr.high) + delta_bytes;
        if (next < static_cast<int64_t>(kPtrMin) || next > static_cast<int64_t>(kPtrMax))
            fail_at(m, il, 3, "char pointer out of range");
        return {CharPtr, ptr.bits, static_cast<uint32_t>(next), ptr.space};
    }

    Slot invoke_service(const Method& caller, uint32_t il, Role target,
                        const std::array<Slot, 8>& args) {
        const auto& spec = rule(target);
        if (verify) {
            if (target >= ArgExCtor && target <= IndexRangeCtor) return {ExceptionObj};
            return {spec.result};
        }
        if (is_zero_intrinsic(target)) return {Num, 0};
        if (is_one_intrinsic(target)) return {Num, 1};
        switch (target) {
        case FastAllocateNative: {
            if (args[0].bits != plan.string_type_token)
                fail_at(caller, il, 3, "invalid FastAllocateString type handle");
            const int64_t len = static_cast<int64_t>(wide_of(args[1]));
            if (len < 0 || len > 0x3fffffffLL)
                fail_at(caller, il, 3, "invalid FastAllocateString length");
            try {
                pending.allocate(*strings, static_cast<uint32_t>(len));
            } catch (const StorageError& err) {
                fail_at(caller, il, err.status, err.reason);
            }
            has_pending = true;
            return {Text, UINT32_MAX};
        }
        case MmGetRefChar: {
            if (args[0].bits >= spans.size()) fail_at(caller, il, 3, "invalid char span");
            const auto& sp = spans[args[0].bits];
            return {CharRef, sp.owner, sp.byte_offset, sp.space};
        }
        case MmGetRefByte: {
            if (args[0].bits >= spans.size()) fail_at(caller, il, 3, "invalid byte span");
            const auto& sp = spans[args[0].bits];
            return {ByteRef, sp.owner, sp.byte_offset, sp.space};
        }
        case UnsafeAsCharByte:
            return {ByteRef, args[0].bits, args[0].high, args[0].space};
        case UnsafeAsCharShort:
        case UnsafeAsByteShort:
            return {ShortRef, args[0].bits, args[0].high, args[0].space};
        case UnsafeAsByteUShort:
            return {UShortRef, args[0].bits, args[0].high, args[0].space};
        case UnsafeAsCharIdentity:
            return {CharRef, args[0].bits, args[0].high, args[0].space};
        case UnsafeAsRefChar:
            if (args[0].bits >= char_cells.size()) fail_at(caller, il, 3, "invalid char cell");
            return {CharRef, args[0].bits, 0, StackChar};
        case UnsafeAreSameChar:
            return {Num, (args[0].space == args[1].space &&
                          args[0].bits == args[1].bits &&
                          args[0].high == args[1].high) ? 1u : 0u};
        case UnsafeAddCharInt:
            return advance_ref(caller, il, args[0], static_cast<int64_t>(static_cast<int32_t>(args[1].bits)) * 2LL);
        case UnsafeAddCharNint:
            return advance_ref(caller, il, args[0], static_cast<int64_t>(wide_of(args[1])) * 2LL);
        case UnsafeAddCharNuint:
            return advance_ref(caller, il, args[0], static_cast<int64_t>(wide_of(args[1])) * 2LL);
        case UnsafeAddShortInt:
            return advance_ref(caller, il, args[0], static_cast<int64_t>(static_cast<int32_t>(args[1].bits)) * 2LL);
        case UnsafeAddShortNint:
        case UnsafeAddShortNuint:
        case UnsafeAddUShortNint:
            return advance_ref(caller, il, args[0], static_cast<int64_t>(wide_of(args[1])) * 2LL);
        case UnsafeAddByteOffCharNint:
        case UnsafeAddByteOffByteNuint:
            return advance_ref(caller, il, args[0], static_cast<int64_t>(wide_of(args[1])));
        case UnsafeReadU16:
            return {Num, read_u16(caller, il, args[0].space, args[0].bits, args[0].high, false)};
        case UnsafeReadI32:
        case UnsafeReadU32:
            return {Num, read_u32(caller, il, args[0].space, args[0].bits, args[0].high, false)};
        case UnsafeReadU64:
            return make_wide(Wide, read_u64(caller, il, args[0].space, args[0].bits, args[0].high, false));
        case UnsafeReadNuint:
            return make_wide(NativeCount, read_u64(caller, il, args[0].space, args[0].bits, args[0].high, false));
        case SrGetResource: {
            if (!resource) fail_at(caller, il, 5, "missing CoreLib resource loader");
            return {Text, (*resource)(plan.core, args[0].bits)};
        }
        case SrFormat3: {
            const uint32_t num_id = strings->create(int32_decimal(static_cast<int32_t>(args[2].bits)));
            const uint32_t ids[2]{args[1].bits, num_id};
            return {Text, strings->format(strings->text(args[0].bits), ids, 2)};
        }
        case ArgExCtor: {
            const auto idx = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentException", args[1].bits, args[0].bits, 0, false});
            return {ExceptionObj, idx};
        }
        case ArgNullCtor: {
            const auto idx = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentNullException", args[0].bits, 0, 0, false});
            return {ExceptionObj, idx};
        }
        case ArgRange0Ctor: {
            const auto idx = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentOutOfRangeException", 0, 0, 0, false});
            return {ExceptionObj, idx};
        }
        case ArgRange1Ctor: {
            const auto idx = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentOutOfRangeException", args[0].bits, 0, 0, false});
            return {ExceptionObj, idx};
        }
        case ArgRange2Ctor: {
            const auto idx = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentOutOfRangeException", args[0].bits, args[1].bits, 0, false});
            return {ExceptionObj, idx};
        }
        case ArgRange3Ctor: {
            const auto idx = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentOutOfRangeException", args[0].bits, args[2].bits, args[1].bits, true});
            return {ExceptionObj, idx};
        }
        case IndexRangeCtor: {
            const auto idx = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.IndexOutOfRangeException", 0, 0, 0, false});
            return {ExceptionObj, idx};
        }
        default:
            fail_at(caller, il, 5, "unsupported string casing service");
        }
    }

    Slot invoke_memmove(const Method& caller, uint32_t il, const std::array<Slot, 8>& args, uint32_t depth) {
        if (verify) return {Nil};
        if (!plan.move) fail_at(caller, il, 5, "missing SpanHelpers.Memmove graph");
        if (args[0].space != PendingString || args[1].space != StringSource)
            fail_at(caller, il, 3, "invalid Memmove storage spaces");
        const uint64_t byte_count = wide_of(args[2]);
        if ((args[0].high & 1u) || (args[1].high & 1u) || (byte_count & 1u) || byte_count > 0x7ffffffeu)
            fail_at(caller, il, 3, "unaligned char Memmove");
        const uint32_t dst_char = args[0].high >> 1;
        const uint32_t src_char = args[1].high >> 1;
        const uint32_t char_count = static_cast<uint32_t>(byte_count >> 1);
        const auto& src_text = strings->text(args[1].bits);
        if (src_char > src_text.size() || char_count > src_text.size() - src_char)
            fail_at(caller, il, 3, "Memmove source out of range");
        unsigned char* dst_ptr = nullptr;
        try {
            dst_ptr = pending.region(dst_char, char_count);
        } catch (const StorageError& err) {
            fail_at(caller, il, err.status, err.reason);
        }
        const auto* src_ptr = reinterpret_cast<const unsigned char*>(src_text.data() + src_char);
        const LinkedByteMove::Trace child_trace = trace && *trace
            ? LinkedByteMove::Trace(*trace) : LinkedByteMove::Trace{};
        plan.move->run(src_ptr, dst_ptr, static_cast<size_t>(byte_count), *budget, depth, child_trace);
        return {Nil};
    }

    Slot invoke_seq_equal(const Method& caller, uint32_t il, const std::array<Slot, 8>& args, uint32_t depth) {
        if (verify) return {Num};
        if (!plan.equal) fail_at(caller, il, 5, "missing SpanHelpers.SequenceEqual graph");
        const uint64_t byte_count = wide_of(args[2]);
        if (!byte_count || byte_count > 0x7fffffffu)
            fail_at(caller, il, 3, "invalid SequenceEqual byte count");
        std::array<SpanOrderRegion, 2> views{};
        for (uint32_t i = 0; i < 2; ++i) {
            const auto& ref = args[i];
            if (ref.space != StringSource || !ref.bits)
                fail_at(caller, il, 3, "invalid SequenceEqual operand");
            const auto& text = strings->text(ref.bits);
            const size_t total = text.size() * 2u;
            if (ref.high > total || byte_count > total - ref.high)
                fail_at(caller, il, 3, "SequenceEqual range out of bounds");
            views[i].storage = (uint64_t{1} << 32) | ref.bits;
            views[i].start = ref.high;
            views[i].count = static_cast<uint32_t>(byte_count);
            views[i].read = [this, &caller, il, ref](uint32_t index) -> uint64_t {
                return read_u8(caller, il, ref.space, ref.bits, ref.high + index, false);
            };
        }
        const LinkedSpanOrder::NestedAudit audit = trace && *trace
            ? LinkedSpanOrder::NestedAudit(*trace) : LinkedSpanOrder::NestedAudit{};
        const int32_t eq = plan.equal->equal_bytes(views, *budget, depth, audit);
        return {Num, static_cast<uint32_t>(eq)};
    }

    Slot run_body(const Body& body, Role role, const std::array<Slot, 8>& initial_args, uint32_t depth) {
        const auto& method = *body.fn.method;
        const auto& code = body.fn.code;
        const auto& spec = rule(role);
        uint32_t il = 0;

        const auto check = [&](bool ok, const char* msg = "invalid string casing IL state") {
            if (!ok) fail_at(method, il, 3, msg);
        };

        if (!verify) {
            if (!depth) fail_at(method, 0, 7, "string casing call depth limit");
        }

        std::array<Slot, 8> args = initial_args;
        Frame frame{};
        frame.reached = true;
        frame.local_cells.fill(UINT32_MAX);

        std::vector<uint32_t> pending_pcs;
        std::vector<Frame> incoming;
        if (verify) {
            incoming.resize(code.size());
            incoming[0] = frame;
            pending_pcs.push_back(0);
        }

        const auto merge = [&](uint32_t target_pc) {
            check(target_pc < code.size(), "branch target out of range");
            if (!body.reachable[target_pc]) return;
            auto& dest = incoming[target_pc];
            if (!dest.reached) {
                dest = frame;
                pending_pcs.push_back(target_pc);
                return;
            }
            check(frame.count == dest.count, "stack height mismatch at join");
            for (size_t i = 0; i < frame.count; ++i)
                check(frame.stack[i].tag == dest.stack[i].tag, "stack tag mismatch at join");
            bool changed = false;
            for (size_t i = 0; i < frame.locals.size(); ++i) {
                if (dest.locals[i].tag == Nil || frame.locals[i].tag == dest.locals[i].tag) continue;
                dest.locals[i] = {};
                changed = true;
            }
            if (changed) pending_pcs.push_back(target_pc);
        };

        const auto push = [&](const Slot& s) {
            check(s.tag != Nil && frame.count < frame.stack.size() && frame.count < method.max_stack,
                  "evaluation stack overflow");
            frame.stack[frame.count++] = s;
        };

        const auto pop_any = [&]() -> Slot {
            check(frame.count > 0, "evaluation stack underflow");
            return frame.stack[--frame.count];
        };

        const auto pop = [&](Tag expected) -> Slot {
            const auto s = pop_any();
            check(s.tag == expected, "unexpected evaluation stack tag");
            return s;
        };

        const auto is_char_cell_owner = [&]() -> bool {
            return role == InvToLowerStr || role == InvToUpperStr ||
                   role == InvToUpperSpan || role == InvToLowerSpan || role == SurrEqual;
        };

        auto exec_one = [&](uint32_t& pc, bool& returned, Slot& ret_val) {
            const auto& ins = code[pc];
            const auto& edge = body.edges[pc];
            il = ins.il;
            if (!verify) {
                if (!*budget) fail_at(method, il, 7, "string casing instruction budget");
                --(*budget);
            }
            const auto op = ins.op;
            const auto arg = ins.operand;
            ++pc;

            switch (op) {
            case 0x00: break;  // nop
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0xfe09: {
                check(arg < args.size() && args[arg].tag != Nil, "invalid ldarg");
                push(args[arg]);
                break;
            }
            case 0x0f: case 0xfe0a: {  // ldarga
                check(arg < args.size() && args[arg].tag != Nil, "invalid ldarga");
                const auto& a = args[arg];
                if (a.tag == ReadCharSpan) {
                    push({ReadCharSpanAddr, a.bits});
                } else if (a.tag == WriteCharSpan) {
                    push({WriteCharSpanAddr, a.bits});
                } else if (a.tag == HandleVal) {
                    uint32_t idx = 0;
                    if (!verify) {
                        idx = static_cast<uint32_t>(handle_slots.size());
                        handle_slots.push_back(a.bits);
                    }
                    push({HandleAddr, idx});
                } else if (a.tag == Num && role == StringIndexOfCharFold && arg == 1) {
                    uint32_t idx = 0;
                    if (!verify) {
                        idx = static_cast<uint32_t>(char_cells.size());
                        char_cells.push_back(static_cast<uint16_t>(a.bits & 0xffffu));
                    }
                    push({CharCellRef, idx});
                } else {
                    fail_at(method, il, 5, "unsupported ldarga target");
                }
                break;
            }
            case 0x10: case 0xfe0b: {  // starg
                check(arg < args.size() && args[arg].tag != Nil, "invalid starg");
                const auto v = pop(args[arg].tag);
                if (!verify) args[arg] = v;
                break;
            }
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0xfe0c: {  // ldloc
                check(arg < frame.locals.size() && frame.locals[arg].tag != Nil, "invalid ldloc");
                if (!verify && frame.local_cells[arg] != UINT32_MAX) {
                    push({Num, char_cells[frame.local_cells[arg]]});
                } else {
                    push(frame.locals[arg]);
                }
                break;
            }
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: case 0xfe0e: {  // stloc
                check(arg < frame.locals.size(), "invalid stloc");
                const auto v = pop_any();
                frame.locals[arg] = verify ? Slot{v.tag} : v;
                if (!verify && frame.local_cells[arg] != UINT32_MAX) {
                    check(v.tag == Num, "invalid char cell local store");
                    char_cells[frame.local_cells[arg]] = static_cast<uint16_t>(v.bits & 0xffffu);
                }
                break;
            }
            case 0x12: case 0xfe0d: {  // ldloca
                check(arg < frame.locals.size(), "invalid ldloca");
                const auto cur = frame.locals[arg];
                if (cur.tag == ReadCharSpan) {
                    push({ReadCharSpanAddr, cur.bits});
                } else if (cur.tag == WriteCharSpan) {
                    push({WriteCharSpanAddr, cur.bits});
                } else if (cur.tag == NativeHandleVal) {
                    uint32_t idx = 0;
                    if (!verify) {
                        idx = static_cast<uint32_t>(native_handle_slots.size());
                        native_handle_slots.push_back(cur.bits);
                    }
                    push({NativeHandleAddr, idx});
                } else if ((cur.tag == Nil || cur.tag == Num) && is_char_cell_owner()) {
                    uint32_t idx = 0;
                    if (!verify) {
                        if (frame.local_cells[arg] == UINT32_MAX) {
                            frame.local_cells[arg] = static_cast<uint32_t>(char_cells.size());
                            char_cells.push_back(static_cast<uint16_t>(cur.bits & 0xffffu));
                        }
                        idx = frame.local_cells[arg];
                    }
                    frame.locals[arg] = {Num, cur.bits};
                    push({CharCellRef, idx});
                } else if (cur.tag == Nil &&
                           (role == MemAsSpan1 || role == MemAsSpan2 ||
                            role == OrdIndexOf || role == CmpInfoLastIndexOf5)) {
                    uint32_t idx = 0;
                    if (!verify) {
                        idx = static_cast<uint32_t>(spans.size());
                        spans.push_back({});
                    }
                    frame.locals[arg] = {ReadCharSpan, idx};
                    push({ReadCharSpanAddr, idx});
                } else {
                    fail_at(method, il, 5, "unsupported ldloca target");
                }
                break;
            }
            case 0x14: push({Text, 0}); break;  // ldnull
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
            case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                push({Num, arg}); break;
            case 0x21: push(make_wide(Wide, ins.wide)); break;  // ldc.i8
            case 0x25: check(frame.count > 0); push(frame.stack[frame.count - 1]); break;  // dup
            case 0x26: (void)pop_any(); break;  // pop

            case 0x28: case 0x6f: case 0x73: {  // call / callvirt / newobj
                const auto target = edge.target;
                check(target < Count, "unbound call target");
                if (target == SrGetterCall) {
                    check(edge.sr_index < plan.sr_bodies.size(), "invalid SR getter index");
                    const auto& sr_body = plan.sr_bodies[edge.sr_index];
                    const auto& callee = *sr_body.fn.method;
                    if (verify) {
                        push({Text});
                    } else {
                        if (trace && *trace) {
                            (*trace)(method, ins, callee, nullptr);
                            (*trace)(method, ins, callee, "enter");
                        }
                        Slot res{};
                        try {
                            res = run_body(sr_body, SrGetterCall, {}, depth - 1);
                        } catch (...) {
                            if (trace && *trace) (*trace)(method, ins, callee, "unwind");
                            throw;
                        }
                        if (trace && *trace) (*trace)(method, ins, callee, "return");
                        push(res);
                    }
                    break;
                }
                const auto& cspec = rule(target);
                const auto& cbody = plan.bodies[target];
                check(plan.active[target] && cbody.fn.method, "inactive callee");
                const auto& callee = *cbody.fn.method;
                const bool is_new = (op == 0x73);
                const bool managed_ctor = is_new && cspec.managed;

                std::array<Slot, 8> cargs{};
                const size_t total = cspec.args.size();
                check(total <= cargs.size(), "callee arity limit");
                const size_t pop_start = managed_ctor ? 1u : 0u;
                for (size_t i = total; i > pop_start; --i) {
                    cargs[i - 1] = pop(*(cspec.args.begin() + (i - 1)));
                }

                // Allocate new value-type container for managed ctors.
                Tag new_val_tag = Nil;
                uint32_t new_slot_idx = 0;
                if (managed_ctor) {
                    const Tag addr_tag = *cspec.args.begin();
                    if (addr_tag == ReadCharSpanAddr) {
                        new_val_tag = ReadCharSpan;
                        if (!verify) { new_slot_idx = static_cast<uint32_t>(spans.size()); spans.push_back({}); }
                    } else if (addr_tag == WriteCharSpanAddr) {
                        new_val_tag = WriteCharSpan;
                        if (!verify) { new_slot_idx = static_cast<uint32_t>(spans.size()); spans.push_back({}); }
                    } else if (addr_tag == ReadByteSpanAddr) {
                        new_val_tag = ReadByteSpan;
                        if (!verify) { new_slot_idx = static_cast<uint32_t>(spans.size()); spans.push_back({}); }
                    } else if (addr_tag == TupleAddr) {
                        new_val_tag = TupleU32I32;
                        if (!verify) { new_slot_idx = static_cast<uint32_t>(tuples.size()); tuples.push_back({}); }
                    } else if (addr_tag == HandleAddr) {
                        new_val_tag = HandleVal;
                        if (!verify) { new_slot_idx = static_cast<uint32_t>(handle_slots.size()); handle_slots.push_back(0); }
                    } else if (addr_tag == NativeHandleAddr) {
                        new_val_tag = NativeHandleVal;
                        if (!verify) { new_slot_idx = static_cast<uint32_t>(native_handle_slots.size()); native_handle_slots.push_back(0); }
                    } else {
                        fail_at(method, il, 5, "unsupported managed newobj");
                    }
                    cargs[0] = {addr_tag, new_slot_idx};
                }

                if (cspec.stub) {
                    if (verify) {
                        if (cspec.result != Nil) push({cspec.result});
                    } else {
                        fail_at(method, il, 5, "only Ordinal and OrdinalIgnoreCase are supported");
                    }
                    break;
                }

                if (cspec.service) {
                    const auto res = invoke_service(method, il, target, cargs);
                    if (!verify && trace && *trace) {
                        (*trace)(method, ins, callee, nullptr);
                        (*trace)(method, ins, callee, "service");
                    }
                    if (res.tag != Nil) push(res);
                    break;
                }

                // callvirt null receiver check on managed reference types.
                if (!verify && op == 0x6f && total > 0 && cargs[0].tag == Text && !cargs[0].bits) {
                    throw_null_ref(method, il);
                }

                if (target == SpanHelpersMemmove) {
                    if (!verify) {
                        if (trace && *trace) {
                            (*trace)(method, ins, callee, nullptr);
                            (*trace)(method, ins, callee, "enter");
                        }
                        try {
                            (void)invoke_memmove(method, il, cargs, depth - 1);
                        } catch (...) {
                            if (trace && *trace) (*trace)(method, ins, callee, "unwind");
                            throw;
                        }
                        if (trace && *trace) (*trace)(method, ins, callee, "return");
                    }
                    break;
                }
                if (target == SpanHelpersSeqEq) {
                    if (verify) {
                        push({Num});
                    } else {
                        if (trace && *trace) {
                            (*trace)(method, ins, callee, nullptr);
                            (*trace)(method, ins, callee, "enter");
                        }
                        Slot res{};
                        try {
                            res = invoke_seq_equal(method, il, cargs, depth - 1);
                        } catch (...) {
                            if (trace && *trace) (*trace)(method, ins, callee, "unwind");
                            throw;
                        }
                        if (trace && *trace) (*trace)(method, ins, callee, "return");
                        push(res);
                    }
                    break;
                }

                // Ordinary managed CoreLib body call.
                if (verify) {
                    if (managed_ctor) push({new_val_tag});
                    else if (cspec.result != Nil) push({cspec.result});
                } else {
                    if (trace && *trace) {
                        (*trace)(method, ins, callee, nullptr);
                        (*trace)(method, ins, callee, "enter");
                    }
                    Slot res{};
                    try {
                        res = run_body(cbody, target, cargs, depth - 1);
                    } catch (...) {
                        if (trace && *trace) (*trace)(method, ins, callee, "unwind");
                        throw;
                    }
                    if (trace && *trace) (*trace)(method, ins, callee, "return");
                    if (managed_ctor) {
                        if (new_val_tag == HandleVal) push({HandleVal, handle_slots[new_slot_idx]});
                        else if (new_val_tag == NativeHandleVal) push({NativeHandleVal, native_handle_slots[new_slot_idx]});
                        else push({new_val_tag, new_slot_idx});
                    } else if (cspec.result != Nil) {
                        check(res.tag == cspec.result, "callee returned unexpected tag");
                        push(res);
                    }
                }
                break;
            }

            case 0x2a: {  // ret
                if (spec.result == Nil) {
                    check(frame.count == 0, "non-empty stack on void ret");
                    ret_val = {Nil};
                } else {
                    check(frame.count == 1, "expected single return value");
                    ret_val = pop(spec.result);
                }
                returned = true;
                break;
            }
            case 0x7a: {  // throw
                const auto exc = pop(ExceptionObj);
                if (verify) {
                    returned = true;
                    break;
                }
                check(exc.bits < exceptions.size(), "invalid exception object");
                const auto& info = exceptions[exc.bits];
                Failure f{};
                static_cast<ir::Error&>(f) = ir::Error{6, method.token, il, info.type, &plan.core.image};
                f.parameter = info.parameter;
                f.message = info.message;
                f.actual = info.actual;
                f.has_actual = info.has_actual;
                throw f;
            }

            case 0x2b: case 0x38: {  // br
                if (verify) { merge(ins.target); returned = true; }
                else pc = ins.target;
                break;
            }
            case 0x2c: case 0x2d: case 0x39: case 0x3a: {  // brfalse / brtrue
                const auto v = pop_any();
                check(v.tag == Num || v.tag == Wide || v.tag == NativeCount ||
                      v.tag == Text || v.tag == TypeObj, "invalid brfalse/brtrue operand");
                if (verify) {
                    merge(ins.target);
                    merge(pc);
                    returned = true;
                } else {
                    const bool nz = (v.tag == Wide || v.tag == NativeCount) ? (wide_of(v) != 0) : (v.bits != 0);
                    const bool br_true = (op == 0x2d || op == 0x3a);
                    if (nz == br_true) pc = ins.target;
                }
                break;
            }
            case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32:
            case 0x33: case 0x34: case 0x35: case 0x36: case 0x37:
            case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f:
            case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: {
                const auto b = pop_any();
                const auto a = pop_any();
                const uint32_t base = (op >= 0x3b) ? (op - 0x0du) : op;  // 0x2e..0x37
                check(a.tag == b.tag && (a.tag == Num || a.tag == Wide || a.tag == NativeCount ||
                                         a.tag == CharPtr || a.tag == Text || a.tag == TypeObj),
                      "mismatched conditional branch operands");
                if (a.tag == Text || a.tag == TypeObj)
                    check(base == 0x2e || base == 0x33, "ordered comparison on object reference");
                if (verify) {
                    merge(ins.target);
                    merge(pc);
                    returned = true;
                } else {
                    bool take = false;
                    if (a.tag == Num) {
                        const auto sa = static_cast<int32_t>(a.bits);
                        const auto sb = static_cast<int32_t>(b.bits);
                        const auto ua = a.bits;
                        const auto ub = b.bits;
                        switch (base) {
                        case 0x2e: take = ua == ub; break;
                        case 0x2f: take = sa >= sb; break;
                        case 0x30: take = sa > sb; break;
                        case 0x31: take = sa <= sb; break;
                        case 0x32: take = sa < sb; break;
                        case 0x33: take = ua != ub; break;
                        case 0x34: take = ua >= ub; break;
                        case 0x35: take = ua > ub; break;
                        case 0x36: take = ua <= ub; break;
                        case 0x37: take = ua < ub; break;
                        default: break;
                        }
                    } else if (a.tag == Wide || a.tag == NativeCount) {
                        const auto ua = wide_of(a);
                        const auto ub = wide_of(b);
                        const auto sa = static_cast<int64_t>(ua);
                        const auto sb = static_cast<int64_t>(ub);
                        switch (base) {
                        case 0x2e: take = ua == ub; break;
                        case 0x2f: take = sa >= sb; break;
                        case 0x30: take = sa > sb; break;
                        case 0x31: take = sa <= sb; break;
                        case 0x32: take = sa < sb; break;
                        case 0x33: take = ua != ub; break;
                        case 0x34: take = ua >= ub; break;
                        case 0x35: take = ua > ub; break;
                        case 0x36: take = ua <= ub; break;
                        case 0x37: take = ua < ub; break;
                        default: break;
                        }
                    } else if (a.tag == CharPtr) {
                        check(a.space == b.space && a.bits == b.bits, "cross-object CharPtr compare");
                        const auto ua = a.high;
                        const auto ub = b.high;
                        switch (base) {
                        case 0x2e: take = ua == ub; break;
                        case 0x33: take = ua != ub; break;
                        case 0x34: take = ua >= ub; break;
                        case 0x35: take = ua > ub; break;
                        case 0x36: take = ua <= ub; break;
                        case 0x37: take = ua < ub; break;
                        default: fail_at(method, il, 3, "signed CharPtr compare");
                        }
                    } else {  // Text / TypeObj
                        take = (base == 0x2e) ? (a.bits == b.bits) : (a.bits != b.bits);
                    }
                    if (take) pc = ins.target;
                }
                break;
            }
            case 0x45: {  // switch
                const auto v = pop(Num);
                if (verify) {
                    for (const auto tgt : ins.targets) merge(tgt);
                    merge(pc);
                    returned = true;
                } else {
                    if (v.bits < ins.targets.size()) pc = ins.targets[v.bits];
                }
                break;
            }

            case 0x47: {  // ldind.u1
                const auto addr = pop(ByteRef);
                push({Num, verify ? 0u : static_cast<uint32_t>(read_u8(method, il, addr.space, addr.bits, addr.high, false))});
                break;
            }
            case 0x48: {  // ldind.i2
                const auto addr = pop(ShortRef);
                uint32_t v = 0;
                if (!verify) {
                    const auto raw = static_cast<int16_t>(read_u16(method, il, addr.space, addr.bits, addr.high, false));
                    v = static_cast<uint32_t>(static_cast<int32_t>(raw));
                }
                push({Num, v});
                break;
            }
            case 0x49: {  // ldind.u2
                const auto addr = pop_any();
                check(addr.tag == CharRef || addr.tag == CharPtr || addr.tag == UShortRef, "invalid ldind.u2 operand");
                uint32_t v = 0;
                if (!verify) {
                    if (addr.tag == CharPtr) {
                        check(addr.high >= kPtrBase, "CharPtr underflow on ldind.u2");
                        v = read_u16(method, il, addr.space, addr.bits, addr.high - kPtrBase, true);
                    } else {
                        v = read_u16(method, il, addr.space, addr.bits, addr.high, false);
                    }
                }
                push({Num, v});
                break;
            }
            case 0x4a: {  // ldind.i4
                const auto addr = pop(CharPtr);
                uint32_t v = 0;
                if (!verify) {
                    check(addr.high >= kPtrBase, "CharPtr underflow on ldind.i4");
                    v = read_u32(method, il, addr.space, addr.bits, addr.high - kPtrBase, true);
                }
                push({Num, v});
                break;
            }
            case 0x4c: {  // ldind.i8
                const auto addr = pop(CharPtr);
                uint64_t v = 0;
                if (!verify) {
                    check(addr.high >= kPtrBase, "CharPtr underflow on ldind.i8");
                    v = read_u64(method, il, addr.space, addr.bits, addr.high - kPtrBase, true);
                }
                push(make_wide(Wide, v));
                break;
            }
            case 0x53: {  // stind.i2
                const auto val = pop(Num);
                const auto addr = pop_any();
                check(addr.tag == CharCellRef || addr.tag == CharRef, "invalid stind.i2 address");
                if (!verify) {
                    const uint16_t ch = static_cast<uint16_t>(val.bits & 0xffffu);
                    if (addr.tag == CharCellRef) {
                        check(addr.bits < char_cells.size(), "char cell store out of range");
                        char_cells[addr.bits] = ch;
                    } else {
                        check(addr.space == PendingString && (addr.high & 1u) == 0, "write to non-pending string");
                        unsigned char* dst = nullptr;
                        try {
                            dst = pending.region(addr.high >> 1, 1);
                        } catch (const StorageError& err) {
                            fail_at(method, il, err.status, err.reason);
                        }
                        dst[0] = static_cast<unsigned char>(ch & 0xffu);
                        dst[1] = static_cast<unsigned char>(ch >> 8);
                    }
                }
                break;
            }

            case 0x58: {  // add
                const auto b = pop_any();
                const auto a = pop_any();
                if (a.tag == Num && b.tag == Num) {
                    push({Num, a.bits + b.bits});
                } else if (a.tag == Wide && b.tag == Wide) {
                    push(make_wide(Wide, wide_of(a) + wide_of(b)));
                } else if (a.tag == NativeCount && b.tag == NativeCount) {
                    push(make_wide(NativeCount, wide_of(a) + wide_of(b)));
                } else if (a.tag == NativeCount && b.tag == Num) {
                    push(make_wide(NativeCount, wide_of(a) + static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(b.bits)))));
                } else if (a.tag == CharPtr && (b.tag == Num || b.tag == NativeCount)) {
                    const int64_t delta = b.tag == Num ? static_cast<int64_t>(static_cast<int32_t>(b.bits))
                                                       : static_cast<int64_t>(wide_of(b));
                    push(advance_ptr(method, il, a, delta));
                } else {
                    fail_at(method, il, 3, "invalid add operands");
                }
                break;
            }
            case 0x59: {  // sub
                const auto b = pop_any();
                const auto a = pop_any();
                if (a.tag == Num && b.tag == Num) {
                    push({Num, a.bits - b.bits});
                } else if (a.tag == Wide && b.tag == Wide) {
                    push(make_wide(Wide, wide_of(a) - wide_of(b)));
                } else if (a.tag == NativeCount && b.tag == NativeCount) {
                    push(make_wide(NativeCount, wide_of(a) - wide_of(b)));
                } else if (a.tag == NativeCount && b.tag == Num) {
                    push(make_wide(NativeCount, wide_of(a) - static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(b.bits)))));
                } else if (a.tag == CharPtr && (b.tag == Num || b.tag == NativeCount)) {
                    const int64_t delta = b.tag == Num ? static_cast<int64_t>(static_cast<int32_t>(b.bits))
                                                       : static_cast<int64_t>(wide_of(b));
                    push(advance_ptr(method, il, a, -delta));
                } else if (a.tag == CharPtr && b.tag == CharPtr) {
                    if (!verify) check(a.space == b.space && a.bits == b.bits, "cross-object CharPtr sub");
                    const int64_t diff = static_cast<int64_t>(a.high) - static_cast<int64_t>(b.high);
                    push(make_wide(NativeCount, static_cast<uint64_t>(diff)));
                } else {
                    fail_at(method, il, 3, "invalid sub operands");
                }
                break;
            }
            case 0x5a: {  // mul
                const auto b = pop_any();
                const auto a = pop_any();
                if (a.tag == Num && b.tag == Num) {
                    push({Num, a.bits * b.bits});
                } else if (a.tag == NativeCount && b.tag == NativeCount) {
                    push(make_wide(NativeCount, wide_of(a) * wide_of(b)));
                } else if (a.tag == NativeCount && b.tag == Num) {
                    push(make_wide(NativeCount, wide_of(a) * static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(b.bits)))));
                } else if (a.tag == Num && b.tag == NativeCount) {
                    push(make_wide(NativeCount, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(a.bits))) * wide_of(b)));
                } else {
                    fail_at(method, il, 3, "invalid mul operands");
                }
                break;
            }
            case 0x5b: {  // div
                const auto b = pop_any();
                const auto a = pop_any();
                if (a.tag == Num && b.tag == Num) {
                    uint32_t q = 0;
                    if (!verify) {
                        const auto sa = static_cast<int32_t>(a.bits);
                        const auto sb = static_cast<int32_t>(b.bits);
                        check(sb != 0 && !(sa == INT32_MIN && sb == -1), "invalid int32 div");
                        q = static_cast<uint32_t>(sa / sb);
                    }
                    push({Num, q});
                } else if (a.tag == NativeCount && (b.tag == Num || b.tag == NativeCount)) {
                    uint64_t q = 0;
                    if (!verify) {
                        const auto sa = static_cast<int64_t>(wide_of(a));
                        const auto sb = b.tag == Num ? static_cast<int64_t>(static_cast<int32_t>(b.bits))
                                                     : static_cast<int64_t>(wide_of(b));
                        check(sb != 0 && !(sa == INT64_MIN && sb == -1), "invalid nint div");
                        q = static_cast<uint64_t>(sa / sb);
                    }
                    push(make_wide(NativeCount, q));
                } else {
                    fail_at(method, il, 3, "invalid div operands");
                }
                break;
            }
            case 0x5c: {  // div.un
                const auto b = pop(Num);
                const auto a = pop(Num);
                uint32_t q = 0;
                if (!verify) { check(b.bits != 0, "div.un by zero"); q = a.bits / b.bits; }
                push({Num, q});
                break;
            }
            case 0x5f: case 0x60: case 0x61: {  // and / or / xor
                const auto b = pop_any();
                const auto a = pop_any();
                check(a.tag == b.tag && (a.tag == Num || a.tag == Wide || a.tag == NativeCount),
                      "invalid bitwise operands");
                if (a.tag == Num) {
                    const uint32_t r = (op == 0x5f) ? (a.bits & b.bits)
                                     : (op == 0x60) ? (a.bits | b.bits)
                                                    : (a.bits ^ b.bits);
                    push({Num, r});
                } else {
                    const uint64_t ua = wide_of(a), ub = wide_of(b);
                    const uint64_t r = (op == 0x5f) ? (ua & ub) : (op == 0x60) ? (ua | ub) : (ua ^ ub);
                    push(make_wide(a.tag, r));
                }
                break;
            }
            case 0x62: case 0x63: case 0x64: {  // shl / shr / shr.un
                const auto b = pop(Num);
                const auto a = pop_any();
                check(a.tag == Num || a.tag == Wide, "invalid shift operand");
                if (a.tag == Num) {
                    const uint32_t sh = b.bits & 31u;
                    const uint32_t r = (op == 0x62) ? (a.bits << sh)
                                     : (op == 0x63) ? static_cast<uint32_t>(static_cast<int32_t>(a.bits) >> sh)
                                                    : (a.bits >> sh);
                    push({Num, r});
                } else {
                    const uint32_t sh = b.bits & 63u;
                    const uint64_t ua = wide_of(a);
                    const uint64_t r = (op == 0x62) ? (ua << sh)
                                     : (op == 0x63) ? static_cast<uint64_t>(static_cast<int64_t>(ua) >> sh)
                                                    : (ua >> sh);
                    push(make_wide(Wide, r));
                }
                break;
            }
            case 0x65: {  // neg
                const auto a = pop_any();
                if (a.tag == Num) push({Num, 0u - a.bits});
                else if (a.tag == Wide || a.tag == NativeCount) push(make_wide(a.tag, 0ull - wide_of(a)));
                else fail_at(method, il, 3, "invalid neg operand");
                break;
            }
            case 0x66: {  // not
                const auto a = pop_any();
                if (a.tag == Num) push({Num, ~a.bits});
                else if (a.tag == Wide || a.tag == NativeCount) push(make_wide(a.tag, ~wide_of(a)));
                else fail_at(method, il, 3, "invalid not operand");
                break;
            }
            case 0x67: {  // conv.i1
                const auto a = pop(Num);
                push({Num, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(a.bits & 0xffu)))});
                break;
            }
            case 0x68: {  // conv.i2
                const auto a = pop(Num);
                push({Num, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(a.bits & 0xffffu)))});
                break;
            }
            case 0x69: case 0x6d: {  // conv.i4 / conv.u4
                const auto a = pop_any();
                check(a.tag == Num || a.tag == Wide || a.tag == NativeCount, "invalid conv.i4/u4 operand");
                push({Num, a.bits});
                break;
            }
            case 0x6a: {  // conv.i8
                const auto a = pop_any();
                if (a.tag == Num) push(make_wide(Wide, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(a.bits)))));
                else if (a.tag == Wide || a.tag == NativeCount) push(make_wide(Wide, wide_of(a)));
                else fail_at(method, il, 3, "invalid conv.i8 operand");
                break;
            }
            case 0x6e: {  // conv.u8
                const auto a = pop_any();
                if (a.tag == Num) push(make_wide(Wide, static_cast<uint64_t>(a.bits)));
                else if (a.tag == Wide || a.tag == NativeCount) push(make_wide(Wide, wide_of(a)));
                else fail_at(method, il, 3, "invalid conv.u8 operand");
                break;
            }
            case 0xd1: {  // conv.u2
                const auto a = pop(Num);
                push({Num, a.bits & 0xffffu});
                break;
            }
            case 0xd2: {  // conv.u1
                const auto a = pop(Num);
                push({Num, a.bits & 0xffu});
                break;
            }
            case 0xd3: case 0xe0: {  // conv.i / conv.u
                const auto a = pop_any();
                if (a.tag == CharRef) {
                    push({CharPtr, a.bits, kPtrBase + a.high, a.space});
                } else if (a.tag == Num) {
                    if (op == 0xd3 && role == RuntimeHandleVal) {
                        push({NativeType, 0});
                    } else {
                        const uint64_t v = (op == 0xd3)
                            ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(a.bits)))
                            : static_cast<uint64_t>(a.bits);
                        push(make_wide(NativeCount, v));
                    }
                } else if (a.tag == Wide || a.tag == NativeCount) {
                    push(make_wide(NativeCount, wide_of(a)));
                } else {
                    fail_at(method, il, 3, "invalid conv.i/u operand");
                }
                break;
            }

            case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: {  // ceq/cgt/cgt.un/clt/clt.un
                const auto b = pop_any();
                const auto a = pop_any();
                check(a.tag == b.tag && (a.tag == Num || a.tag == Wide || a.tag == NativeCount),
                      "invalid comparison operands");
                bool res = false;
                if (a.tag == Num) {
                    const auto sa = static_cast<int32_t>(a.bits), sb = static_cast<int32_t>(b.bits);
                    const auto ua = a.bits, ub = b.bits;
                    res = (op == 0xfe01) ? (ua == ub) : (op == 0xfe02) ? (sa > sb)
                        : (op == 0xfe03) ? (ua > ub) : (op == 0xfe04) ? (sa < sb) : (ua < ub);
                } else {
                    const auto ua = wide_of(a), ub = wide_of(b);
                    const auto sa = static_cast<int64_t>(ua), sb = static_cast<int64_t>(ub);
                    res = (op == 0xfe01) ? (ua == ub) : (op == 0xfe02) ? (sa > sb)
                        : (op == 0xfe03) ? (ua > ub) : (op == 0xfe04) ? (sa < sb) : (ua < ub);
                }
                push({Num, res ? 1u : 0u});
                break;
            }

            case 0x71: {  // ldobj T (Int16 in SpanHelpers generic search)
                const auto addr = pop(ShortRef);
                uint32_t v = 0;
                if (!verify) {
                    const auto raw = static_cast<int16_t>(read_u16(method, il, addr.space, addr.bits, addr.high, false));
                    v = static_cast<uint32_t>(static_cast<int32_t>(raw));
                }
                push({Num, v});
                break;
            }
            case 0x72: {  // ldstr
                push({Text, verify ? 0u : strings->symbol(edge.literal)});
                break;
            }
            case 0x75: {  // isinst RuntimeType
                const auto obj = pop(TypeObj);
                push({TypeObj, obj.bits});
                break;
            }
            case 0x7b: {  // ldfld
                switch (edge.field) {
                case StringLengthField: {
                    const auto s = pop(Text);
                    if (!verify) {
                        if (!s.bits) throw_null_ref(method, il);
                        if (s.bits == UINT32_MAX) {
                            check(has_pending, "missing pending string");
                            push({Num, pending.length()});
                        } else {
                            push({Num, static_cast<uint32_t>(strings->text(s.bits).size())});
                        }
                    } else {
                        push({Num});
                    }
                    break;
                }
                case StringFirstChar: {
                    const auto s = pop(Text);
                    if (!verify) {
                        if (!s.bits) throw_null_ref(method, il);
                        const auto& text = strings->text(s.bits);
                        push({Num, text.empty() ? 0u : static_cast<uint32_t>(text[0])});
                    } else {
                        push({Num});
                    }
                    break;
                }
                case RoSpanRefField: {
                    const auto a = pop(ReadCharSpanAddr);
                    if (verify) push({CharRef});
                    else {
                        check(a.bits < spans.size());
                        const auto& sp = spans[a.bits];
                        push({CharRef, sp.owner, sp.byte_offset, sp.space});
                    }
                    break;
                }
                case RoSpanLenField: {
                    const auto a = pop(ReadCharSpanAddr);
                    if (verify) push({Num});
                    else { check(a.bits < spans.size()); push({Num, spans[a.bits].length}); }
                    break;
                }
                case SpanRefField: {
                    const auto a = pop(WriteCharSpanAddr);
                    if (verify) push({CharRef});
                    else {
                        check(a.bits < spans.size());
                        const auto& sp = spans[a.bits];
                        push({CharRef, sp.owner, sp.byte_offset, sp.space});
                    }
                    break;
                }
                case SpanLenField: {
                    const auto a = pop(WriteCharSpanAddr);
                    if (verify) push({Num});
                    else { check(a.bits < spans.size()); push({Num, spans[a.bits].length}); }
                    break;
                }
                case TupleItem1Field: {
                    const auto tp = pop(TupleU32I32);
                    if (verify) push({Num});
                    else { check(tp.bits < tuples.size()); push({Num, tuples[tp.bits].item1}); }
                    break;
                }
                case TupleItem2Field: {
                    const auto tp = pop(TupleU32I32);
                    if (verify) push({Num});
                    else { check(tp.bits < tuples.size()); push({Num, tuples[tp.bits].item2}); }
                    break;
                }
                case RuntimeHandleTypeField: {
                    const auto a = pop(HandleAddr);
                    if (verify) push({TypeObj});
                    else { check(a.bits < handle_slots.size()); push({TypeObj, handle_slots[a.bits]}); }
                    break;
                }
                case RuntimeTypeHandleField: {
                    const auto t = pop(TypeObj);
                    push({NativeType, t.bits});
                    break;
                }
                case TypeHandleAddrField: {
                    const auto a = pop(NativeHandleAddr);
                    if (verify) push({NativeType});
                    else { check(a.bits < native_handle_slots.size()); push({NativeType, native_handle_slots[a.bits]}); }
                    break;
                }
                default: fail_at(method, il, 5, "unsupported ldfld in string casing");
                }
                break;
            }
            case 0x7c: {  // ldflda
                check(edge.field == StringFirstChar, "unsupported ldflda");
                const auto s = pop(Text);
                if (verify) {
                    push({CharRef});
                } else {
                    if (!s.bits) throw_null_ref(method, il);
                    if (s.bits == UINT32_MAX) {
                        check(has_pending, "missing pending string");
                        push({CharRef, 0, 0, PendingString});
                    } else {
                        push({CharRef, s.bits, 0, StringSource});
                    }
                }
                break;
            }
            case 0x7d: {  // stfld
                const auto val = pop_any();
                const auto obj = pop_any();
                switch (edge.field) {
                case RoSpanRefField: {
                    if (obj.tag == ReadCharSpanAddr) {
                        check(val.tag == CharRef, "invalid RoSpan<char>._reference");
                    } else {
                        check(obj.tag == ReadByteSpanAddr && val.tag == ByteRef, "invalid RoSpan<byte>._reference");
                    }
                    if (!verify) {
                        check(obj.bits < spans.size());
                        spans[obj.bits].space = val.space;
                        spans[obj.bits].owner = val.bits;
                        spans[obj.bits].byte_offset = val.high;
                    }
                    break;
                }
                case RoSpanLenField: {
                    check((obj.tag == ReadCharSpanAddr || obj.tag == ReadByteSpanAddr) && val.tag == Num,
                          "invalid RoSpan._length");
                    if (!verify) { check(obj.bits < spans.size()); spans[obj.bits].length = val.bits; }
                    break;
                }
                case SpanRefField: {
                    check(obj.tag == WriteCharSpanAddr && val.tag == CharRef, "invalid Span._reference");
                    if (!verify) {
                        check(obj.bits < spans.size());
                        spans[obj.bits].space = val.space;
                        spans[obj.bits].owner = val.bits;
                        spans[obj.bits].byte_offset = val.high;
                    }
                    break;
                }
                case SpanLenField: {
                    check(obj.tag == WriteCharSpanAddr && val.tag == Num, "invalid Span._length");
                    if (!verify) { check(obj.bits < spans.size()); spans[obj.bits].length = val.bits; }
                    break;
                }
                case TupleItem1Field: {
                    check(obj.tag == TupleAddr && val.tag == Num, "invalid Tuple.Item1");
                    if (!verify) { check(obj.bits < tuples.size()); tuples[obj.bits].item1 = val.bits; }
                    break;
                }
                case TupleItem2Field: {
                    check(obj.tag == TupleAddr && val.tag == Num, "invalid Tuple.Item2");
                    if (!verify) { check(obj.bits < tuples.size()); tuples[obj.bits].item2 = val.bits; }
                    break;
                }
                case RuntimeHandleTypeField: {
                    check(obj.tag == HandleAddr && val.tag == TypeObj, "invalid RuntimeTypeHandle.m_type");
                    if (!verify) { check(obj.bits < handle_slots.size()); handle_slots[obj.bits] = val.bits; }
                    break;
                }
                case TypeHandleAddrField: {
                    check(obj.tag == NativeHandleAddr && val.tag == NativeType, "invalid TypeHandle.m_asTAddr");
                    if (!verify) { check(obj.bits < native_handle_slots.size()); native_handle_slots[obj.bits] = val.bits; }
                    break;
                }
                default: fail_at(method, il, 5, "unsupported stfld in string casing");
                }
                break;
            }
            case 0x7e: {  // ldsfld
                switch (edge.field) {
                case StringEmptyField: push({Text, verify ? 0u : strings->symbol(u"")}); break;
                case BitConverterEndianField: push({Num, 1}); break;
                case IntPtrZeroField: push(make_wide(NativeCount, 0)); break;
                case TextInfoInvField: push({TextInfoObj, 1}); break;
                case CompareInfoInvField: push({CompareInfoObj, 1}); break;
                case GlobSettingsInvField: push({Num, 1}); break;
                default: fail_at(method, il, 5, "unsupported ldsfld in string casing");
                }
                break;
            }
            case 0x7f: {  // ldsflda (CharUnicodeInfo FieldRVA byte tables)
                check(edge.field >= UniLevel1Field && edge.field <= UniLowerField, "unsupported ldsflda");
                const auto sp = static_cast<Space>(UniLevel1 + (edge.field - UniLevel1Field));
                push({ByteRef, 0, 0, sp});
                break;
            }
            case 0x81: {  // stobj ReadOnlySpan<char>
                const auto src = pop(ReadCharSpan);
                const auto dst = pop(ReadCharSpanAddr);
                if (!verify) {
                    check(dst.bits < spans.size() && src.bits < spans.size());
                    spans[dst.bits] = spans[src.bits];
                }
                break;
            }
            case 0x8c: {  // box T (Int32 in ArgumentOutOfRangeException::ThrowNegative)
                const auto v = pop(Num);
                push({BoxedInt, v.bits});
                break;
            }
            case 0xd0: {  // ldtoken
                check(edge.token != 0, "unresolved ldtoken");
                push({HandleVal, edge.token});
                break;
            }
            case 0xfe15: {  // initobj ReadOnlySpan<char>
                const auto dst = pop(ReadCharSpanAddr);
                if (!verify) { check(dst.bits < spans.size()); spans[dst.bits] = {}; }
                break;
            }
            case 0xfe1c: {  // sizeof T (char = 2)
                check(edge.token == 2, "invalid sizeof");
                push({Num, 2});
                break;
            }
            default:
                fail_at(method, il, 5, "unsupported IL opcode in string casing");
            }
        };

        if (verify) {
            while (!pending_pcs.empty()) {
                uint32_t pc = pending_pcs.back();
                pending_pcs.pop_back();
                frame = incoming[pc];
                bool stop = false;
                Slot dummy{};
                while (!stop && pc < code.size()) {
                    check(body.reachable[pc], "verification entered pruned arm");
                    exec_one(pc, stop, dummy);
                    if (!stop && pc < code.size()) {
                        if (incoming[pc].reached) {
                            merge(pc);
                            stop = true;
                        } else {
                            incoming[pc] = frame;
                        }
                    }
                }
                check(stop, "fallthrough past end of CoreLib body");
            }
            return {spec.result};
        }

        uint32_t pc = 0;
        bool returned = false;
        Slot ret_val{};
        while (!returned && pc < code.size()) {
            check(body.reachable[pc], "execution entered pruned arm");
            exec_one(pc, returned, ret_val);
        }
        check(returned, "unterminated CoreLib body");
        return ret_val;
    }

    void verify_all() {
        verify = true;
        for (unsigned i = 0; i < Count; ++i) {
            const auto r = static_cast<Role>(i);
            if (!plan.active[r] || !is_managed(r) || r == SrGetterCall) continue;
            std::array<Slot, 8> init{};
            size_t idx = 0;
            for (const auto tag : rule(r).args) init[idx++] = {tag};
            (void)run_body(plan.bodies[r], r, init, 1);
        }
        for (const auto& sr : plan.sr_bodies) {
            (void)run_body(sr, SrGetterCall, {}, 1);
        }
    }
};

LinkedStringCasing::Program::Program(const Module& module, uint32_t declaration) : core(module) {
    Binder{*this, module, module.tables}.build(declaration);
    Execution{*this}.verify_all();
}

uint32_t LinkedStringCasing::execute(const std::array<uint32_t, 6>& raw_args, StringPool& strings,
                                     uint64_t& budget, uint32_t depth,
                                     const Trace& trace, const Resource& resource) const {
    Program::Execution run{*program_, &strings, &budget, &trace, &resource, false};
    const auto& spec = Program::rule(program_->root);
    std::array<Program::Execution::Slot, 8> init{};
    size_t idx = 0;
    for (const auto tag : spec.args) {
        init[idx] = {tag, raw_args[idx]};
        ++idx;
    }
    const auto result = run.run_body(program_->bodies[program_->root], program_->root, init, depth);
    if (returns_string()) {
        if (result.tag != Program::Text)
            throw ir::Error{3, target().token, 0, "invalid string casing result", &image()};
        if (result.bits == UINT32_MAX) {
            try {
                return run.pending.publish(strings);
            } catch (const StorageError& err) {
                throw ir::Error{err.status, target().token, 0, err.reason, &image()};
            }
        }
        if (run.has_pending)
            throw ir::Error{3, target().token, 0, "abandoned pending string construction", &image()};
        return result.bits;
    }
    if (result.tag != Program::Num)
        throw ir::Error{3, target().token, 0, "invalid string comparison result", &image()};
    return result.bits;
}
