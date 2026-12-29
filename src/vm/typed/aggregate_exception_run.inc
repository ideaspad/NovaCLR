// Included inside Interpreter (vm/typed/execute.cpp).

    bool is_aggregate_instance(uint32_t id) const {
        if (!id) return false;
        const auto& error = exception_types_.at(id - 1);
        if (std::string_view(error.reason) == "System.AggregateException") return true;
        if (!error.type) return false;
        const auto base = plan_.exception_bases.find(error.type);
        if (base == plan_.exception_bases.end()) return false;
        const auto name = plan_.exceptions.find(base->second);
        return name != plan_.exceptions.end() && name->second == "System.AggregateException";
    }

    uint32_t exception_message_override(uint32_t id) const {
        if (!id) return 0;
        const auto& error = exception_types_.at(id - 1);
        if (!error.type) return 0;
        const auto slot = plan_.overrides.find(exception_message_slot);
        if (slot == plan_.overrides.end()) return 0;
        const auto target = slot->second.find(error.type);
        return target == slot->second.end() ? 0u : target->second;
    }

    uint32_t ensure_exception_array(uint32_t id, Location site) {
        auto& error = exception_types_.at(id - 1);
        if (error.inner_array) return error.inner_array;
        if (error.children.empty()) {
            if (!empty_exception_array_) {
                if (exception_arrays_.size() >= 65536) site.error(7, "exception array limit");
                exception_arrays_.emplace_back();
                empty_exception_array_ = static_cast<uint32_t>(exception_arrays_.size());
            }
            error.inner_array = empty_exception_array_;
            return error.inner_array;
        }
        if (exception_arrays_.size() >= 65536) site.error(7, "exception array limit");
        if (error.children.size() > exception_elements_) site.error(7, "exception array element limit");
        exception_elements_ -= static_cast<uint32_t>(error.children.size());
        exception_arrays_.push_back(error.children);
        error.inner_array = static_cast<uint32_t>(exception_arrays_.size());
        return error.inner_array;
    }

    const AggregateProgram* aggregate_program(Location site) {
        if (aggregate_program_) return aggregate_program_.get();
        if (aggregate_checked_) return nullptr;
        const Image* facade = nullptr;
        bool framework = false;
        const Image* core = nullptr;
        try {
            core = resolve_aggregate_core(plan_.dependencies.get(), *plan_.image, facade, framework);
            if (!core) {
                aggregate_checked_ = true;
                return nullptr;
            }
            aggregate_program_ = bind_aggregate_program(*core, facade);
        } catch (const metadata::ParseError& error) {
            site.error(error.status, error.reason);
        } catch (const StorageError& error) {
            site.error(error.status, error.reason);
        }
        aggregate_checked_ = true;
        return aggregate_program_.get();
    }

    // Walk a verified local exception constructor forwarding chain to locate the
    // real call 0Axxxxxx instruction targeting [System.Runtime]System.AggregateException::.ctor.
    struct ForwardingSite {
        const Image* image = nullptr;
        const Method* method = nullptr;
        uint32_t il = 0;
        uint32_t member_ref = 0;
    };

    ForwardingSite aggregate_forwarding_site(const Frame& caller_frame, const Instruction& ins,
                                             const Call& bound) const {
        if ((ins.operand >> 24) != 0x06u) {
            return {caller_frame.function->origin ? caller_frame.function->origin : plan_.image,
                    caller_frame.function->method, ins.il, ins.operand};
        }
        const Image& img = *plan_.image;
        uint32_t token = bound.method;
        for (uint32_t step = 0; step < 64; ++step) {
            if ((token >> 24) != 0x06u) break;
            const auto rid = token & 0xffffffu;
            if (!rid || rid > img.methods.size()) break;
            const auto& ctor = img.methods[rid - 1];
            const auto arity = ctor.parameter_count;
            if (ctor.il_size != 7 + arity || ctor.il_offset + ctor.il_size > img.bytes.size()) break;
            const auto* p = img.bytes.data() + ctor.il_offset;
            const uint32_t call_il = arity + 1;
            if (p[call_il] != 0x28u) break;
            const uint32_t target = uint32_t{p[call_il + 1]} | (uint32_t{p[call_il + 2]} << 8) |
                                    (uint32_t{p[call_il + 3]} << 16) | (uint32_t{p[call_il + 4]} << 24);
            if ((target >> 24) == 0x0au) {
                return {&img, &ctor, call_il, target};
            }
            token = target;
        }
        return {caller_frame.function->origin ? caller_frame.function->origin : plan_.image,
                caller_frame.function->method, ins.il, ins.operand};
    }

    struct AggSlot {
        enum class Tag : uint8_t {
            Null,
            I32,
            String,
            Exception,
            ExceptionArray,
            RocView,
            Delegate,
            ExList,
            RuntimeType,
            TypeHandle,
            CharBuf,
            CharSpan,
            CharSpanAddr,
            CharRef,
            VsbAddr,
            ArrayPool
        };
        Tag tag = Tag::Null;
        uint32_t a = 0;
        uint32_t b = 0;
        uint32_t c = 0;

        static AggSlot i32(uint32_t v) { return {Tag::I32, v, 0, 0}; }
        static AggSlot str(uint32_t id) { return id ? AggSlot{Tag::String, id, 0, 0} : AggSlot{}; }
        static AggSlot ex(uint32_t id) { return id ? AggSlot{Tag::Exception, id, 0, 0} : AggSlot{}; }
        static AggSlot arr(uint32_t id) { return id ? AggSlot{Tag::ExceptionArray, id, 0, 0} : AggSlot{}; }
        static AggSlot roc(uint32_t id) { return id ? AggSlot{Tag::RocView, id, 0, 0} : AggSlot{}; }
    };

    struct AggVsbState {
        uint32_t array_buf = 0;
        uint32_t span_buf = 0;
        uint32_t span_off = 0;
        uint32_t span_len = 0;
        uint32_t pos = 0;
    };

    struct AggFrameState {
        std::vector<AggSlot> args;
        std::vector<AggSlot> locals;
        std::vector<AggSlot> stack;
    };

    struct AggSession {
        const AggregateProgram& program;
        Location call_site;
        std::vector<AggFrameState*> active_frames;
        std::vector<std::vector<uint32_t>> temp_lists;
        std::vector<std::vector<char16_t>> char_bufs;
        std::vector<AggVsbState> vsb_states;
        size_t char_budget = 1048576;
    };

    void agg_collect_roots(const AggSession& session, std::vector<Value>& roots) const {
        const auto add_slot = [&](const AggSlot& s) {
            if (!s.a) return;
            switch (s.tag) {
            case AggSlot::Tag::Exception: roots.push_back({s.a, Kind::Exception}); break;
            case AggSlot::Tag::ExceptionArray: roots.push_back({s.a, Kind::ExceptionArray}); break;
            case AggSlot::Tag::RocView: roots.push_back({s.a, Kind::ExceptionList, 1}); break;
            case AggSlot::Tag::Delegate: roots.push_back({s.a, Kind::Delegate}); break;
            default: break;
            }
        };
        for (const auto* f : session.active_frames) {
            for (const auto& v : f->args) add_slot(v);
            for (const auto& v : f->locals) add_slot(v);
            for (const auto& v : f->stack) add_slot(v);
        }
        for (const auto& list : session.temp_lists) {
            for (const auto id : list) {
                if (id) roots.push_back({id, Kind::Exception});
            }
        }
    }

    uint32_t agg_alloc_chars(AggSession& session, uint32_t count, Location here) {
        if (count > session.char_budget || session.char_bufs.size() >= 4096)
            here.error(7, "aggregate message character buffer limit");
        session.char_budget -= count;
        session.char_bufs.emplace_back(count, u'\0');
        return static_cast<uint32_t>(session.char_bufs.size());
    }

    void agg_read_span(const AggSession& session, const AggSlot& addr, Location here,
                       uint32_t& buf, uint32_t& off, uint32_t& len) const {
        if (addr.tag != AggSlot::Tag::CharSpanAddr) here.error(3, "invalid CharSpan address");
        if (addr.b == UINT32_MAX) {
            const auto& vsb = session.vsb_states.at(addr.a - 1);
            buf = vsb.span_buf;
            off = vsb.span_off;
            len = vsb.span_len;
        } else {
            const auto& slot = session.active_frames.at(addr.a)->locals.at(addr.b);
            if (slot.tag != AggSlot::Tag::CharSpan) here.error(3, "invalid local CharSpan");
            buf = slot.a;
            off = slot.b;
            len = slot.c;
        }
    }

    void agg_sync_children(uint32_t ex_id) {
        auto& error = exception_types_.at(ex_id - 1);
        if (error.inner_array) {
            error.children = exception_arrays_.at(error.inner_array - 1);
        }
    }

    AggSlot run_aggregate_method(AggSession& session, AggregateProgram::MethodId id,
                                 std::vector<AggSlot> args, const Method* audit_caller,
                                 const Instruction* audit_ins) {
        using MethodId = AggregateProgram::MethodId;
        using FieldId = AggregateProgram::FieldId;
        using ServiceId = AggregateProgram::ServiceId;
        using TypeRole = AggregateProgram::TypeRole;
        using EdgeKind = AggregateProgram::EdgeKind;

        const auto& program = session.program;
        const auto& body = program.body(id);
        const auto& method = *body.fn.method;
        const auto& core = *program.image;

        if (frames_.size() + session.active_frames.size() >= depth_)
            Location{method.token, 0, &core}.error(7, "aggregate call depth limit");

        AggFrameState state;
        state.args = std::move(args);
        state.locals.resize(body.local_count);

        const uint32_t frame_index = static_cast<uint32_t>(session.active_frames.size());
        session.active_frames.push_back(&state);
        const size_t seq_slot = sequence_activations_.size();
        sequence_activations_.push_back({frames_.size(), &body.fn});
        sequence_il_offsets_[seq_slot] = 0;

#ifdef NOVACLR_BCL_AUDIT
        const auto* core_hash = core.sha256.data();
        if (audit_caller && audit_ins) {
            priority_linked(core_hash, audit_caller->token, audit_ins->il, audit_ins->operand,
                            core_hash, method.token, method.type.c_str(), method.name.c_str(), "enter");
        }
#else
        (void)audit_caller;
        (void)audit_ins;
#endif
        bool succeeded = false;
        struct FrameGuard {
            AggSession& session;
            std::vector<SequenceActivation>& activations;
            std::map<size_t, uint32_t>& il_offsets;
            size_t seq_slot;
            bool& ok;
#ifdef NOVACLR_BCL_AUDIT
            const uint8_t* hash;
            const Method* caller;
            const Instruction* ins;
            const Method* callee;
#endif
            ~FrameGuard() {
                il_offsets.erase(seq_slot);
                activations.pop_back();
                session.active_frames.pop_back();
#ifdef NOVACLR_BCL_AUDIT
                if (caller && ins) {
                    priority_linked(hash, caller->token, ins->il, ins->operand, hash, callee->token,
                                    callee->type.c_str(), callee->name.c_str(), ok ? "return" : "unwind");
                }
#endif
            }
        } guard{session, sequence_activations_, sequence_il_offsets_, seq_slot, succeeded
#ifdef NOVACLR_BCL_AUDIT
                , core_hash, audit_caller, audit_ins, &method
#endif
        };

        auto& stack = state.stack;
        const auto pop = [&](Location here) -> AggSlot {
            if (stack.empty()) here.error(3, "aggregate IL stack underflow");
            auto v = stack.back();
            stack.pop_back();
            return v;
        };

        const auto& code = body.fn.code;
        for (size_t pc = 0; pc < code.size();) {
            const auto& ins = code[pc++];
            sequence_il_offsets_[seq_slot] = ins.il;
            const Location here{method.token, ins.il, &core};
            if (!remaining_) here.error(7, "typed instruction budget");
            --remaining_;

            const auto op = ins.op;
            switch (op) {
            case 0x00: break;
            case 0x02: case 0x03: case 0x04: case 0x05:
                stack.push_back(state.args.at(op - 0x02u));
                break;
            case 0x0e:
                stack.push_back(state.args.at(ins.operand));
                break;
            case 0x06: case 0x07: case 0x08: case 0x09:
                stack.push_back(state.locals.at(op - 0x06u));
                break;
            case 0x11:
                stack.push_back(state.locals.at(ins.operand));
                break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d:
                state.locals.at(op - 0x0au) = pop(here);
                break;
            case 0x13:
                state.locals.at(ins.operand) = pop(here);
                break;
            case 0x12: { // ldloca.s
                const auto idx = ins.operand;
                auto& loc = state.locals.at(idx);
                if (id == MethodId::AggGetMessage && idx == 0) {
                    if (loc.tag == AggSlot::Tag::Null) {
                        if (session.vsb_states.size() >= 4096) here.error(7, "aggregate builder limit");
                        session.vsb_states.emplace_back();
                        loc = {AggSlot::Tag::VsbAddr, static_cast<uint32_t>(session.vsb_states.size()), 0, 0};
                    }
                    stack.push_back(loc);
                } else {
                    stack.push_back({AggSlot::Tag::CharSpanAddr, frame_index, idx, 0});
                }
                break;
            }
            case 0x14:
                stack.push_back({});
                break;
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
            case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
                stack.push_back(AggSlot::i32(static_cast<uint32_t>(static_cast<int32_t>(op) - 0x16)));
                break;
            case 0x1f: case 0x20:
                stack.push_back(AggSlot::i32(ins.operand));
                break;
            case 0x25:
                if (stack.empty()) here.error(3, "aggregate IL dup underflow");
                stack.push_back(stack.back());
                break;
            case 0x26:
                (void)pop(here);
                break;
            case 0x2a: { // ret
                if (id == MethodId::CtorCore || id == MethodId::CtorSingle || id == MethodId::CtorMsg) {
                    if (!state.args.empty() && state.args[0].tag == AggSlot::Tag::Exception && state.args[0].a) {
                        agg_sync_children(state.args[0].a);
                    }
                }
                AggSlot result{};
                if (body.fn.signature.result.kind != Kind::Void) {
                    result = pop(here);
                }
                if (!stack.empty()) here.error(3, "aggregate IL non-empty return stack");
                succeeded = true;
                return result;
            }
            case 0x2b: case 0x38: // br.s, br
                pc = ins.target;
                break;
            case 0x2c: case 0x39: { // brfalse
                const auto v = pop(here);
                if (v.tag == AggSlot::Tag::Null || !v.a) pc = ins.target;
                break;
            }
            case 0x2d: case 0x3a: { // brtrue
                const auto v = pop(here);
                if (v.tag != AggSlot::Tag::Null && v.a) pc = ins.target;
                break;
            }
            case 0x2e: case 0x3b: case 0x33: case 0x40: { // beq, bne.un
                const auto rhs = pop(here);
                const auto lhs = pop(here);
                const bool eq = lhs.a == rhs.a && (lhs.tag == rhs.tag || (!lhs.a && !rhs.a));
                const bool want_eq = op == 0x2e || op == 0x3b;
                if (eq == want_eq) pc = ins.target;
                break;
            }
            case 0x2f: case 0x3c: { // bge
                const int32_t rhs = static_cast<int32_t>(pop(here).a);
                const int32_t lhs = static_cast<int32_t>(pop(here).a);
                if (lhs >= rhs) pc = ins.target;
                break;
            }
            case 0x30: case 0x3d: { // bgt
                const int32_t rhs = static_cast<int32_t>(pop(here).a);
                const int32_t lhs = static_cast<int32_t>(pop(here).a);
                if (lhs > rhs) pc = ins.target;
                break;
            }
            case 0x31: case 0x3e: { // ble
                const int32_t rhs = static_cast<int32_t>(pop(here).a);
                const int32_t lhs = static_cast<int32_t>(pop(here).a);
                if (lhs <= rhs) pc = ins.target;
                break;
            }
            case 0x32: case 0x3f: { // blt
                const int32_t rhs = static_cast<int32_t>(pop(here).a);
                const int32_t lhs = static_cast<int32_t>(pop(here).a);
                if (lhs < rhs) pc = ins.target;
                break;
            }
            case 0x34: case 0x41: { // bge.un
                const uint32_t rhs = pop(here).a;
                const uint32_t lhs = pop(here).a;
                if (lhs >= rhs) pc = ins.target;
                break;
            }
            case 0x35: case 0x42: { // bgt.un
                const uint32_t rhs = pop(here).a;
                const uint32_t lhs = pop(here).a;
                if (lhs > rhs) pc = ins.target;
                break;
            }
            case 0x36: case 0x43: { // ble.un
                const uint32_t rhs = pop(here).a;
                const uint32_t lhs = pop(here).a;
                if (lhs <= rhs) pc = ins.target;
                break;
            }
            case 0x37: case 0x44: { // blt.un
                const uint32_t rhs = pop(here).a;
                const uint32_t lhs = pop(here).a;
                if (lhs < rhs) pc = ins.target;
                break;
            }
            case 0x58: { // add
                const uint32_t rhs = pop(here).a;
                const uint32_t lhs = pop(here).a;
                stack.push_back(AggSlot::i32(lhs + rhs));
                break;
            }
            case 0x59: { // sub
                const uint32_t rhs = pop(here).a;
                const uint32_t lhs = pop(here).a;
                stack.push_back(AggSlot::i32(lhs - rhs));
                break;
            }
            case 0x5a: { // mul
                const uint32_t rhs = pop(here).a;
                const uint32_t lhs = pop(here).a;
                stack.push_back(AggSlot::i32(lhs * rhs));
                break;
            }
            case 0x69: case 0xe0: // conv.i4, conv.u
                break;
            case 0x53: { // stind.i2
                const auto val = pop(here);
                const auto ref = pop(here);
                if (ref.tag != AggSlot::Tag::CharRef || !ref.a) here.error(3, "invalid Char reference");
                session.char_bufs.at(ref.a - 1).at(ref.b) = static_cast<char16_t>(val.a & 0xffffu);
                break;
            }
            case 0xfe0f: { // localloc
                const uint32_t bytes = pop(here).a;
                if (bytes & 1u) here.error(5, "odd localloc byte count");
                const uint32_t chars = bytes / 2;
                const uint32_t buf = agg_alloc_chars(session, chars, here);
                stack.push_back({AggSlot::Tag::CharBuf, buf, 0, chars});
                break;
            }
            case 0xfe15: { // initobj
                const auto& edge = body.edges.at(ins.il);
                const auto addr = pop(here);
                if (edge.type_role != TypeRole::ValueStringBuilder || addr.tag != AggSlot::Tag::VsbAddr)
                    here.error(3, "invalid initobj in aggregate IL");
                session.vsb_states.at(addr.a - 1) = {};
                break;
            }
            case 0x72: { // ldstr
                const auto& literal = body.literals.at(ins.il);
                stack.push_back(AggSlot::str(strings_.create(literal)));
                break;
            }
            case 0xd0: { // ldtoken
                const auto& edge = body.edges.at(ins.il);
                if (edge.type_role != TypeRole::AggregateException) here.error(5, "unsupported ldtoken");
                stack.push_back({AggSlot::Tag::TypeHandle,
                                 framework_exception_identity("System.AggregateException"), 0, 0});
                break;
            }
            case 0x75: { // isinst
                const auto& edge = body.edges.at(ins.il);
                const auto obj = pop(here);
                if (edge.type_role != TypeRole::AggregateException) here.error(5, "unsupported isinst");
                if (obj.tag == AggSlot::Tag::Exception && obj.a && is_aggregate_instance(obj.a)) {
                    stack.push_back(obj);
                } else {
                    stack.push_back({});
                }
                break;
            }
            case 0x8d: { // newarr
                const auto& edge = body.edges.at(ins.il);
                if (edge.type_role != TypeRole::Exception) here.error(5, "unsupported newarr");
                const int32_t count = static_cast<int32_t>(pop(here).a);
                const auto arr = new_exception_array(count, here);
                stack.push_back(AggSlot::arr(arr.bits));
                break;
            }
            case 0x8e: { // ldlen
                const auto arr = pop(here);
                if (arr.tag != AggSlot::Tag::ExceptionArray || !arr.a)
                    here.error(6, "System.NullReferenceException");
                stack.push_back(AggSlot::i32(static_cast<uint32_t>(exception_arrays_.at(arr.a - 1).size())));
                break;
            }
            case 0x9a: case 0xa3: { // ldelem.ref, ldelem !!0
                const int32_t idx = static_cast<int32_t>(pop(here).a);
                const auto arr = pop(here);
                if (arr.tag != AggSlot::Tag::ExceptionArray || !arr.a)
                    here.error(6, "System.NullReferenceException");
                const auto elem = read_exception_array({arr.a, Kind::ExceptionArray}, idx, here);
                stack.push_back(AggSlot::ex(elem.bits));
                break;
            }
            case 0xa2: { // stelem.ref
                const auto val = pop(here);
                const int32_t idx = static_cast<int32_t>(pop(here).a);
                const auto arr = pop(here);
                if (arr.tag != AggSlot::Tag::ExceptionArray || !arr.a)
                    here.error(6, "System.NullReferenceException");
                write_exception_array({arr.a, Kind::ExceptionArray}, idx,
                                      val.a ? Value{val.a, Kind::Exception} : Value{0, Kind::Null}, here);
                break;
            }
            case 0x7b: case 0x7c: case 0x7d: { // ldfld, ldflda, stfld
                const auto fid = body.edges.at(ins.il).field;
                if (op == 0x7c) { // ldflda
                    const auto obj = pop(here);
                    if (fid != FieldId::VsbChars || obj.tag != AggSlot::Tag::VsbAddr)
                        here.error(3, "invalid ldflda in aggregate IL");
                    stack.push_back({AggSlot::Tag::CharSpanAddr, obj.a, UINT32_MAX, 0});
                } else if (op == 0x7b) { // ldfld
                    const auto obj = pop(here);
                    switch (fid) {
                    case FieldId::AggInnerExceptions:
                        if (obj.tag != AggSlot::Tag::Exception || !obj.a) here.error(6, "System.NullReferenceException");
                        stack.push_back(AggSlot::arr(ensure_exception_array(obj.a, here)));
                        break;
                    case FieldId::AggRocView:
                        if (obj.tag != AggSlot::Tag::Exception || !obj.a) here.error(6, "System.NullReferenceException");
                        stack.push_back(AggSlot::roc(exception_types_.at(obj.a - 1).roc_view));
                        break;
                    case FieldId::ExMessage: {
                        if (obj.tag != AggSlot::Tag::Exception || !obj.a) here.error(6, "System.NullReferenceException");
                        const auto& err = exception_types_.at(obj.a - 1);
                        const uint32_t raw = err.original ? err.original
                            : (is_aggregate_instance(obj.a) ? 0u : err.message);
                        stack.push_back(AggSlot::str(raw));
                        break;
                    }
                    case FieldId::ExInnerException:
                        if (obj.tag != AggSlot::Tag::Exception || !obj.a) here.error(6, "System.NullReferenceException");
                        stack.push_back(AggSlot::ex(exception_types_.at(obj.a - 1).inner));
                        break;
                    case FieldId::RocList:
                        if (obj.tag != AggSlot::Tag::RocView || !obj.a) here.error(6, "System.NullReferenceException");
                        stack.push_back(AggSlot::arr(roc_views_.at(obj.a - 1)));
                        break;
                    case FieldId::VsbArray: {
                        if (obj.tag != AggSlot::Tag::VsbAddr) here.error(3, "invalid VSB receiver");
                        const auto buf = session.vsb_states.at(obj.a - 1).array_buf;
                        if (buf) {
                            stack.push_back({AggSlot::Tag::CharBuf, buf, 0,
                                             static_cast<uint32_t>(session.char_bufs.at(buf - 1).size())});
                        } else {
                            stack.push_back({});
                        }
                        break;
                    }
                    case FieldId::VsbChars: {
                        if (obj.tag != AggSlot::Tag::VsbAddr) here.error(3, "invalid VSB receiver");
                        const auto& vsb = session.vsb_states.at(obj.a - 1);
                        stack.push_back({AggSlot::Tag::CharSpan, vsb.span_buf, vsb.span_off, vsb.span_len});
                        break;
                    }
                    case FieldId::VsbPos:
                        if (obj.tag != AggSlot::Tag::VsbAddr) here.error(3, "invalid VSB receiver");
                        stack.push_back(AggSlot::i32(session.vsb_states.at(obj.a - 1).pos));
                        break;
                    default: here.error(5, "unsupported aggregate ldfld");
                    }
                } else { // stfld
                    const auto val = pop(here);
                    const auto obj = pop(here);
                    switch (fid) {
                    case FieldId::AggInnerExceptions: {
                        if (obj.tag != AggSlot::Tag::Exception || !obj.a) here.error(6, "System.NullReferenceException");
                        auto& err = exception_types_.at(obj.a - 1);
                        err.inner_array = val.a;
                        if (val.a) err.children = exception_arrays_.at(val.a - 1);
                        else err.children.clear();
                        break;
                    }
                    case FieldId::AggRocView:
                        if (obj.tag != AggSlot::Tag::Exception || !obj.a) here.error(6, "System.NullReferenceException");
                        exception_types_.at(obj.a - 1).roc_view = val.a;
                        break;
                    case FieldId::ExMessage: {
                        if (obj.tag != AggSlot::Tag::Exception || !obj.a) here.error(6, "System.NullReferenceException");
                        auto& err = exception_types_.at(obj.a - 1);
                        err.original = val.a;
                        err.message = val.a;
                        break;
                    }
                    case FieldId::ExInnerException:
                        if (obj.tag != AggSlot::Tag::Exception || !obj.a) here.error(6, "System.NullReferenceException");
                        exception_types_.at(obj.a - 1).inner = val.a;
                        break;
                    case FieldId::ExXcode:
                        if (obj.tag != AggSlot::Tag::Exception || !obj.a) here.error(6, "System.NullReferenceException");
                        exception_types_.at(obj.a - 1).xcode = val.a;
                        break;
                    case FieldId::ExHResult:
                        if (obj.tag != AggSlot::Tag::Exception || !obj.a) here.error(6, "System.NullReferenceException");
                        exception_types_.at(obj.a - 1).hresult = val.a;
                        break;
                    case FieldId::ArgParamName: {
                        if (obj.tag != AggSlot::Tag::Exception || !obj.a) here.error(6, "System.NullReferenceException");
                        auto& err = exception_types_.at(obj.a - 1);
                        err.parameter = val.a;
                        err.message = exception_text(strings_, err.reason, err.original, err.parameter);
                        break;
                    }
                    case FieldId::RocList:
                        if (obj.tag != AggSlot::Tag::RocView || !obj.a) here.error(6, "System.NullReferenceException");
                        roc_views_.at(obj.a - 1) = val.a;
                        break;
                    case FieldId::VsbArray:
                        if (obj.tag != AggSlot::Tag::VsbAddr) here.error(3, "invalid VSB receiver");
                        session.vsb_states.at(obj.a - 1).array_buf = val.a;
                        break;
                    case FieldId::VsbChars: {
                        if (obj.tag != AggSlot::Tag::VsbAddr) here.error(3, "invalid VSB receiver");
                        auto& vsb = session.vsb_states.at(obj.a - 1);
                        vsb.span_buf = val.a;
                        vsb.span_off = val.b;
                        vsb.span_len = val.c;
                        break;
                    }
                    case FieldId::VsbPos:
                        if (obj.tag != AggSlot::Tag::VsbAddr) here.error(3, "invalid VSB receiver");
                        session.vsb_states.at(obj.a - 1).pos = val.a;
                        break;
                    default: here.error(5, "unsupported aggregate stfld");
                    }
                }
                break;
            }
            case 0x7a: { // throw
                const auto thrown = pop(here);
                if (thrown.tag != AggSlot::Tag::Exception || !thrown.a)
                    here.error(6, "System.NullReferenceException");
                const auto& err = exception_types_.at(thrown.a - 1);
                ir::Error info{6, method.token, ins.il, err.reason, &core,
                               session.call_site.image ? session.call_site.image : plan_.image,
                               session.call_site.token, session.call_site.il};
                Raised fault{info, thrown.a};
#ifdef NOVACLR_BCL_AUDIT
                priority_linked(core_hash, method.token, ins.il, 0, core_hash, method.token,
                                method.type.c_str(), method.name.c_str(), "throw");
                priority_linked(core_hash, method.token, ins.il, 0, core_hash, method.token,
                                method.type.c_str(), method.name.c_str(), "suspend");
                try {
                    fault = select(fault);
                } catch (...) {
                    priority_linked(core_hash, method.token, ins.il, 0, core_hash, method.token,
                                    method.type.c_str(), method.name.c_str(), "resume");
                    throw;
                }
                priority_linked(core_hash, method.token, ins.il, 0, core_hash, method.token,
                                method.type.c_str(), method.name.c_str(), "resume");
#else
                fault = select(fault);
#endif
                throw fault;
            }
            case 0x28: case 0x6f: case 0x73: { // call, callvirt, newobj
                const auto& edge = body.edges.at(ins.il);
                if (edge.kind == EdgeKind::NewObjMethod) {
                    const auto target = edge.target;
                    const auto& tsig = program.body(target).fn.signature;
                    const size_t n = tsig.parameters.size();
                    std::vector<AggSlot> cargs(n + 1);
                    for (size_t i = n; i > 0; --i) cargs[i] = pop(here);
                    AggSlot created{};
                    if (target == MethodId::CtorCore) {
                        created = AggSlot::ex(exception_id("System.AggregateException", here));
                    } else if (target == MethodId::ArgNullCtor) {
                        created = AggSlot::ex(exception_id("System.ArgumentNullException", here));
                    } else if (target == MethodId::ArgCtorMsg) {
                        created = AggSlot::ex(exception_id("System.ArgumentException", here));
                    } else if (target == MethodId::RocCtor) {
                        if (roc_views_.size() >= 65536) here.error(7, "readonly collection limit");
                        roc_views_.push_back(0);
                        created = AggSlot::roc(static_cast<uint32_t>(roc_views_.size()));
                    } else {
                        here.error(5, "unsupported aggregate newobj target");
                    }
                    cargs[0] = created;
                    (void)run_aggregate_method(session, target, std::move(cargs), &method, &ins);
                    stack.push_back(created);
                } else if (edge.kind == EdgeKind::CallMethod) {
                    auto target = edge.target;
                    const auto& tsig = program.body(target).fn.signature;
                    const size_t total = tsig.parameters.size() + (tsig.instance ? 1u : 0u);
                    std::vector<AggSlot> cargs(total);
                    for (size_t i = total; i > 0; --i) cargs[i - 1] = pop(here);
                    if (edge.virtual_dispatch && tsig.instance) {
                        if (cargs[0].tag == AggSlot::Tag::Null || !cargs[0].a)
                            here.error(6, "System.NullReferenceException");
                    }
                    // Virtual dispatch for Exception.get_Message() inside CoreLib IL
                    if (edge.virtual_dispatch && target == MethodId::ExGetMessage) {
                        const uint32_t ex_id = cargs[0].a;
                        const auto& err = exception_types_.at(ex_id - 1);
                        const uint32_t custom_msg = exception_message_override(ex_id);
                        if (custom_msg) {
#ifdef NOVACLR_BCL_AUDIT
                            const auto& ex_get = *program.body(MethodId::ExGetMessage).fn.method;
                            priority_linked(core_hash, method.token, ins.il, ins.operand, core_hash,
                                            ex_get.token, ex_get.type.c_str(), ex_get.name.c_str(), "service");
#endif
                            std::vector<Value> roots;
                            agg_collect_roots(session, roots);
                            CallbackFrame root_guard(callbacks_, {ex_id, Kind::Exception}, roots);
                            const SequenceServiceSite svc{&core, &method, &ins};
                            const auto res = sequence_callback(custom_msg, {{ex_id, Kind::Exception}}, here, &svc);
                            stack.push_back(AggSlot::str(res.bits));
                            break;
                        }
                        if (is_aggregate_instance(ex_id)) {
                            target = MethodId::AggGetMessage;
                        } else if (std::string_view(err.reason) != "System.Exception" || err.type) {
#ifdef NOVACLR_BCL_AUDIT
                            const auto& ex_get = *program.body(MethodId::ExGetMessage).fn.method;
                            priority_linked(core_hash, method.token, ins.il, ins.operand, core_hash,
                                            ex_get.token, ex_get.type.c_str(), ex_get.name.c_str(), "service");
#endif
                            Call getter{};
                            getter.builtin = Builtin::ExceptionMessage;
                            const auto res = builtin(getter, {ex_id, Kind::Exception}, {}, here);
                            stack.push_back(AggSlot::str(res.bits));
                            break;
                        }
                    }
                    const auto res = run_aggregate_method(session, target, std::move(cargs), &method, &ins);
                    if (program.body(target).fn.signature.result.kind != Kind::Void) {
                        stack.push_back(res);
                    }
                } else {
                    // EdgeKind::Service
                    const auto svc = edge.service;
#ifdef NOVACLR_BCL_AUDIT
                    if (edge.service_method) {
                        priority_linked(core_hash, method.token, ins.il, ins.operand, core_hash,
                                        edge.service_method->token, edge.service_method->type.c_str(),
                                        edge.service_method->name.c_str(), "service");
                    }
#endif
                    switch (svc) {
                    case ServiceId::ArrayEmptyException:
                        if (!empty_exception_array_) {
                            if (exception_arrays_.size() >= 65536) here.error(7, "exception array limit");
                            exception_arrays_.emplace_back();
                            empty_exception_array_ = static_cast<uint32_t>(exception_arrays_.size());
                        }
                        stack.push_back(AggSlot::arr(empty_exception_array_));
                        break;
                    case ServiceId::SrGetResourceString: {
                        const auto key = pop(here);
                        if (!key.a) {
                            stack.push_back({});
                        } else {
                            stack.push_back(AggSlot::str(strings_.create(linked_resource(core, strings_.text(key.a)))));
                        }
                        break;
                    }
                    case ServiceId::SrExceptionWasThrown:
                        stack.push_back(AggSlot::str(strings_.create(
                            linked_resource(core, u"Exception_WasThrown"))));
                        break;
                    case ServiceId::SrFormat1: {
                        const auto arg0 = pop(here);
                        const auto fmt = pop(here);
                        const uint32_t ids[1] = {arg0.a};
                        stack.push_back(AggSlot::str(strings_.format(strings_.text(fmt.a), ids, 1)));
                        break;
                    }
                    case ServiceId::ExGetClassName: {
                        const auto self = pop(here);
                        const auto& err = exception_types_.at(self.a - 1);
                        const std::string_view name(err.reason);
                        stack.push_back(AggSlot::str(strings_.create(std::u16string(name.begin(), name.end()))));
                        break;
                    }
                    case ServiceId::ObjectGetType: {
                        const auto self = pop(here);
                        const auto rt = exception_runtime_type({self.a, Kind::Exception}, here);
                        stack.push_back({AggSlot::Tag::RuntimeType, rt.bits, 0, 0});
                        break;
                    }
                    case ServiceId::TypeGetTypeFromHandle: {
                        const auto handle = pop(here);
                        stack.push_back({AggSlot::Tag::RuntimeType, handle.a, 0, 0});
                        break;
                    }
                    case ServiceId::TypeOpEquality: {
                        const auto rhs = pop(here);
                        const auto lhs = pop(here);
                        stack.push_back(AggSlot::i32(lhs.a == rhs.a ? 1u : 0u));
                        break;
                    }
                    case ServiceId::Func2Invoke: {
                        const auto item = pop(here);
                        const auto pred = pop(here);
                        if (pred.tag != AggSlot::Tag::Delegate || !pred.a)
                            here.error(6, "System.NullReferenceException");
                        std::vector<Value> roots;
                        agg_collect_roots(session, roots);
                        roots.push_back({pred.a, Kind::Delegate});
                        if (item.a) roots.push_back({item.a, Kind::Exception});
                        CallbackFrame root_guard(callbacks_, {pred.a, Kind::Delegate}, roots);
                        const SequenceServiceSite site_info{&core, &method, &ins};
                        const Value arg = item.a ? Value{item.a, Kind::Exception} : Value{0, Kind::Null};
                        const auto res = invoke_delegate({pred.a, Kind::Delegate}, {arg}, here, &site_info);
                        stack.push_back(AggSlot::i32(res.bits ? 1u : 0u));
                        break;
                    }
                    case ServiceId::ListExCtorEmpty:
                    case ServiceId::ListAggCtorEmpty:
                        if (session.temp_lists.size() >= 4096) here.error(7, "aggregate list limit");
                        session.temp_lists.emplace_back();
                        stack.push_back({AggSlot::Tag::ExList,
                                         static_cast<uint32_t>(session.temp_lists.size()), 0, 0});
                        break;
                    case ServiceId::ListExCtorEnum: {
                        const auto src = pop(here);
                        if (session.temp_lists.size() >= 4096) here.error(7, "aggregate list limit");
                        std::vector<uint32_t> items;
                        if (src.tag == AggSlot::Tag::ExceptionArray && src.a) {
                            items = exception_arrays_.at(src.a - 1);
                        } else if (src.tag == AggSlot::Tag::RocView && src.a) {
                            const auto backing = roc_views_.at(src.a - 1);
                            if (backing) items = exception_arrays_.at(backing - 1);
                        } else {
                            here.error(6, "System.ArgumentNullException");
                        }
                        if (items.size() > exception_elements_) here.error(7, "aggregate list element limit");
                        exception_elements_ -= static_cast<uint32_t>(items.size());
                        session.temp_lists.push_back(std::move(items));
                        stack.push_back({AggSlot::Tag::ExList,
                                         static_cast<uint32_t>(session.temp_lists.size()), 0, 0});
                        break;
                    }
                    case ServiceId::ListExAdd:
                    case ServiceId::ListAggAdd: {
                        const auto item = pop(here);
                        const auto list = pop(here);
                        if (list.tag != AggSlot::Tag::ExList || !list.a)
                            here.error(6, "System.NullReferenceException");
                        if (!exception_elements_) here.error(7, "aggregate list element limit");
                        --exception_elements_;
                        session.temp_lists.at(list.a - 1).push_back(item.a);
                        break;
                    }
                    case ServiceId::ListExToArray: {
                        const auto list = pop(here);
                        if (list.tag != AggSlot::Tag::ExList || !list.a)
                            here.error(6, "System.NullReferenceException");
                        const auto& items = session.temp_lists.at(list.a - 1);
                        const auto arr = new_exception_array(static_cast<int32_t>(items.size()), here);
                        exception_arrays_.at(arr.bits - 1) = items;
                        stack.push_back(AggSlot::arr(arr.bits));
                        break;
                    }
                    case ServiceId::ListAggGetItem: {
                        const uint32_t idx = pop(here).a;
                        const auto list = pop(here);
                        if (list.tag != AggSlot::Tag::ExList || !list.a)
                            here.error(6, "System.NullReferenceException");
                        const auto& items = session.temp_lists.at(list.a - 1);
                        if (idx >= items.size()) here.error(6, "System.ArgumentOutOfRangeException");
                        stack.push_back(AggSlot::ex(items[idx]));
                        break;
                    }
                    case ServiceId::ListAggGetCount: {
                        const auto list = pop(here);
                        if (list.tag != AggSlot::Tag::ExList || !list.a)
                            here.error(6, "System.NullReferenceException");
                        stack.push_back(AggSlot::i32(static_cast<uint32_t>(session.temp_lists.at(list.a - 1).size())));
                        break;
                    }
                    case ServiceId::UnsafeAsArray: {
                        const auto obj = pop(here);
                        stack.push_back(obj);
                        break;
                    }
                    case ServiceId::ThrowGetOor: {
                        const int32_t res_id = static_cast<int32_t>(pop(here).a);
                        const int32_t arg_id = static_cast<int32_t>(pop(here).a);
                        const auto ex_id = exception_id("System.ArgumentOutOfRangeException", here);
                        auto& err = exception_types_.at(ex_id - 1);
                        const auto a_it = program.arg_names.find(arg_id);
                        const auto r_it = program.resource_names.find(res_id);
                        err.parameter = a_it != program.arg_names.end() ? strings_.create(a_it->second) : 0u;
                        err.original = r_it != program.resource_names.end()
                            ? strings_.create(linked_resource(core, r_it->second)) : 0u;
                        err.message = exception_text(strings_, err.reason, err.original, err.parameter);
                        stack.push_back(AggSlot::ex(ex_id));
                        break;
                    }
                    case ServiceId::ThrowGetArgName: {
                        const int32_t arg_id = static_cast<int32_t>(pop(here).a);
                        const auto a_it = program.arg_names.find(arg_id);
                        stack.push_back(a_it != program.arg_names.end()
                            ? AggSlot::str(strings_.create(a_it->second)) : AggSlot{});
                        break;
                    }
                    case ServiceId::SpanCtorPtr: {
                        const uint32_t len = pop(here).a;
                        const auto ptr = pop(here);
                        if (ptr.tag != AggSlot::Tag::CharBuf || len > ptr.c)
                            here.error(3, "invalid Span<char> constructor");
                        stack.push_back({AggSlot::Tag::CharSpan, ptr.a, 0, len});
                        break;
                    }
                    case ServiceId::SpanOpImplicit: {
                        const auto buf = pop(here);
                        if (buf.tag == AggSlot::Tag::Null || !buf.a) {
                            stack.push_back({AggSlot::Tag::CharSpan, 0, 0, 0});
                        } else if (buf.tag == AggSlot::Tag::CharBuf) {
                            stack.push_back({AggSlot::Tag::CharSpan, buf.a, 0, buf.c});
                        } else {
                            here.error(3, "invalid Span<char> implicit conversion");
                        }
                        break;
                    }
                    case ServiceId::SpanGetLength: {
                        const auto addr = pop(here);
                        uint32_t buf = 0, off = 0, len = 0;
                        agg_read_span(session, addr, here, buf, off, len);
                        stack.push_back(AggSlot::i32(len));
                        break;
                    }
                    case ServiceId::SpanGetItem: {
                        const uint32_t idx = pop(here).a;
                        const auto addr = pop(here);
                        uint32_t buf = 0, off = 0, len = 0;
                        agg_read_span(session, addr, here, buf, off, len);
                        if (idx >= len || !buf) here.error(6, "System.IndexOutOfRangeException");
                        stack.push_back({AggSlot::Tag::CharRef, buf, off + idx, 0});
                        break;
                    }
                    case ServiceId::SpanSlice1: {
                        const uint32_t start = pop(here).a;
                        const auto addr = pop(here);
                        uint32_t buf = 0, off = 0, len = 0;
                        agg_read_span(session, addr, here, buf, off, len);
                        if (start > len) here.error(6, "System.ArgumentOutOfRangeException");
                        stack.push_back({AggSlot::Tag::CharSpan, buf, off + start, len - start});
                        break;
                    }
                    case ServiceId::SpanSlice2: {
                        const uint32_t count = pop(here).a;
                        const uint32_t start = pop(here).a;
                        const auto addr = pop(here);
                        uint32_t buf = 0, off = 0, len = 0;
                        agg_read_span(session, addr, here, buf, off, len);
                        if (start > len || count > len - start) here.error(6, "System.ArgumentOutOfRangeException");
                        stack.push_back({AggSlot::Tag::CharSpan, buf, off + start, count});
                        break;
                    }
                    case ServiceId::SpanCopyTo: {
                        const auto dst = pop(here);
                        const auto src_addr = pop(here);
                        uint32_t sbuf = 0, soff = 0, slen = 0;
                        agg_read_span(session, src_addr, here, sbuf, soff, slen);
                        if (dst.tag != AggSlot::Tag::CharSpan || slen > dst.c)
                            here.error(6, "System.ArgumentException");
                        if (slen) {
                            const auto& svec = session.char_bufs.at(sbuf - 1);
                            auto& dvec = session.char_bufs.at(dst.a - 1);
                            std::copy_n(svec.begin() + soff, slen, dvec.begin() + dst.b);
                        }
                        break;
                    }
                    case ServiceId::SpanToString: {
                        const auto addr = pop(here);
                        uint32_t buf = 0, off = 0, len = 0;
                        agg_read_span(session, addr, here, buf, off, len);
                        if (!len) {
                            stack.push_back(AggSlot::str(strings_.create(u"")));
                        } else {
                            const auto& vec = session.char_bufs.at(buf - 1);
                            stack.push_back(AggSlot::str(strings_.create(
                                std::u16string_view(vec.data() + off, len))));
                        }
                        break;
                    }
                    case ServiceId::StringGetLength: {
                        const auto s = pop(here);
                        if (!s.a) here.error(6, "System.NullReferenceException");
                        stack.push_back(AggSlot::i32(static_cast<uint32_t>(strings_.text(s.a).size())));
                        break;
                    }
                    case ServiceId::StringGetChars: {
                        const uint32_t idx = pop(here).a;
                        const auto s = pop(here);
                        if (!s.a) here.error(6, "System.NullReferenceException");
                        const auto& txt = strings_.text(s.a);
                        if (idx >= txt.size()) here.error(6, "System.IndexOutOfRangeException");
                        stack.push_back(AggSlot::i32(static_cast<uint32_t>(txt[idx])));
                        break;
                    }
                    case ServiceId::StringCopyToSpan: {
                        const auto dst = pop(here);
                        const auto s = pop(here);
                        if (!s.a) here.error(6, "System.NullReferenceException");
                        const auto& txt = strings_.text(s.a);
                        if (dst.tag != AggSlot::Tag::CharSpan || txt.size() > dst.c)
                            here.error(6, "System.ArgumentException");
                        if (!txt.empty()) {
                            auto& dvec = session.char_bufs.at(dst.a - 1);
                            std::copy(txt.begin(), txt.end(), dvec.begin() + dst.b);
                        }
                        break;
                    }
                    case ServiceId::MathMinU32: {
                        const uint32_t rhs = pop(here).a;
                        const uint32_t lhs = pop(here).a;
                        stack.push_back(AggSlot::i32(lhs < rhs ? lhs : rhs));
                        break;
                    }
                    case ServiceId::MathMaxU32: {
                        const uint32_t rhs = pop(here).a;
                        const uint32_t lhs = pop(here).a;
                        stack.push_back(AggSlot::i32(lhs > rhs ? lhs : rhs));
                        break;
                    }
                    case ServiceId::ArrayPoolShared:
                        stack.push_back({AggSlot::Tag::ArrayPool, 1, 0, 0});
                        break;
                    case ServiceId::ArrayPoolRent: {
                        const int32_t req = static_cast<int32_t>(pop(here).a);
                        (void)pop(here); // pool
                        if (req < 0) here.error(6, "System.ArgumentOutOfRangeException");
                        uint32_t size = 16;
                        const uint32_t target_len = static_cast<uint32_t>(req);
                        while (size < target_len && size < 1048576u) size <<= 1;
                        if (size < target_len) size = target_len;
                        const uint32_t buf = agg_alloc_chars(session, size, here);
                        stack.push_back({AggSlot::Tag::CharBuf, buf, 0, size});
                        break;
                    }
                    case ServiceId::ArrayPoolReturn:
                        (void)pop(here); // clearArray
                        (void)pop(here); // array
                        (void)pop(here); // pool
                        break;
                    default:
                        here.error(5, "unsupported aggregate service");
                    }
                }
                break;
            }
            default:
                here.error(5, "unsupported aggregate IL opcode");
            }
        }
        Location{method.token, 0, &core}.error(3, "aggregate IL falls through");
    }

    // Entry point from dispatch_call() BEFORE legacy 100xx native dispatch.
    // Returns true if handled (publishing result into frame.stack), false to fall through to
    // legacy handling (non-AggregateException calls or bare single-image tests without CoreLib).
    bool try_aggregate_call(Frame& frame, const Instruction& ins, Location site, const Call& bound,
                            Value receiver, const std::vector<Value>& args, bool construct, Value& out) {
        using MethodId = AggregateProgram::MethodId;
        const bool is_ctor = construct && bound.builtin == Builtin::ExceptionCtor;
        const bool is_extra = bound.builtin == Builtin::ExceptionExtra;
        const bool is_msg_builtin = bound.builtin == Builtin::ExceptionMessage;
        const bool is_base_builtin = bound.builtin == Builtin::ExceptionBase;
        const bool is_inner_builtin = bound.builtin == Builtin::ExceptionInner;
        if (!is_ctor && !is_extra && !is_msg_builtin && !is_base_builtin && !is_inner_builtin) return false;

        // First handle virtual get_Message() overrides on local exception subclasses
        // (for both AggregateException subclasses and any other local exception subclass).
        if (ins.op == 0x6f &&
            (is_msg_builtin || (is_extra && static_cast<ExceptionOp>(bound.id) == ExceptionOp::Message))) {
            if (receiver.bits && receiver.kind == Kind::Exception) {
                const uint32_t override_fn = exception_message_override(receiver.bits);
                if (override_fn) {
                    out = enter(override_fn, {receiver}, site);
                    return true;
                }
            }
        }

        // Determine if this call targets AggregateException or ReadOnlyCollection<Exception>.
        MethodId entry = MethodId::Count;
        bool check_receiver_aggregate = false;
        if (is_ctor) {
            if (!is_aggregate_call(bound, plan_.exceptions, plan_.exception_bases)) return false;
            const auto op = static_cast<ExceptionOp>(bound.id);
            if (op == ExceptionOp::Aggregate) {
                entry = MethodId::CtorSingle;
            } else if (op == ExceptionOp::AggregateMany) {
                const bool is_enum = bound.signature.parameters.back().kind == Kind::ExceptionList;
                if (args.size() == 1) entry = is_enum ? MethodId::CtorEnum : MethodId::CtorArray;
                else entry = is_enum ? MethodId::CtorMsgEnum : MethodId::CtorMsgArray;
            } else {
                entry = args.empty() ? MethodId::Ctor0 :
                        args.size() == 1 ? MethodId::CtorMsg : MethodId::CtorSingle;
            }
        } else if (is_extra) {
            const auto op = static_cast<ExceptionOp>(bound.id);
            switch (op) {
            case ExceptionOp::InnerList: entry = MethodId::GetInnerExceptions; break;
            case ExceptionOp::ListCount: entry = MethodId::RocCount; break;
            case ExceptionOp::ListItem: entry = MethodId::RocItem; break;
            case ExceptionOp::Handle: entry = MethodId::Handle; break;
            case ExceptionOp::Flatten: entry = MethodId::Flatten; break;
            case ExceptionOp::Base:
                if (is_aggregate_call(bound, plan_.exceptions, plan_.exception_bases)) entry = MethodId::GetBase;
                else check_receiver_aggregate = true;
                break;
            case ExceptionOp::Message:
                if (is_aggregate_call(bound, plan_.exceptions, plan_.exception_bases)) entry = MethodId::AggGetMessage;
                else check_receiver_aggregate = true;
                break;
            default: return false;
            }
        } else {
            // Exception.get_Message() / Exception.GetBaseException() / Exception.get_InnerException()
            check_receiver_aggregate = true;
        }

        if (check_receiver_aggregate) {
            if ((!is_inner_builtin && ins.op != 0x6f) || !receiver.bits || receiver.kind != Kind::Exception) return false;
            if (!is_aggregate_instance(receiver.bits)) return false;
            entry = is_inner_builtin ? MethodId::ExGetInner
                  : (is_msg_builtin || (is_extra && static_cast<ExceptionOp>(bound.id) == ExceptionOp::Message))
                      ? MethodId::AggGetMessage : MethodId::GetBase;
        }

        const auto* program = aggregate_program(site);
        if (!program) return false; // bare single-image mode (no framework assemblies loaded)

#ifdef NOVACLR_BCL_AUDIT
        const auto& target_method = *program->body(entry).fn.method;
#else
        (void)frame;
#endif
        AggSession session{*program, site, {}, {}, {}, {}, 1048576};

        std::vector<AggSlot> cargs;
        uint32_t created_id = 0;
        if (is_ctor) {
            const bool local = (bound.owner.token >> 24) == 2;
            const auto* reason = local ? plan_.image->methods.at((bound.method & 0xffffffu) - 1).type.c_str()
                                       : "System.AggregateException";
            created_id = exception_id(reason, site, local ? bound.owner.token : 0u);
            cargs.push_back(AggSlot::ex(created_id));
            for (size_t i = 0; i < args.size(); ++i) {
                const auto& arg = args[i];
                const auto pkind = bound.signature.parameters.at(i).kind;
                if (!arg.bits) {
                    cargs.push_back({});
                } else if (pkind == Kind::String) {
                    cargs.push_back(AggSlot::str(arg.bits));
                } else if (pkind == Kind::Exception) {
                    cargs.push_back(AggSlot::ex(arg.bits));
                } else if (pkind == Kind::ExceptionArray) {
                    cargs.push_back(AggSlot::arr(arg.bits));
                } else if (pkind == Kind::ExceptionList) {
                    if (arg.kind == Kind::ExceptionArray) cargs.push_back(AggSlot::arr(arg.bits));
                    else if (arg.kind == Kind::ExceptionList && arg.index) cargs.push_back(AggSlot::roc(arg.bits));
                    else if (arg.kind == Kind::ExceptionList)
                        cargs.push_back(AggSlot::arr(ensure_exception_array(arg.bits, site)));
                    else site.error(3, "invalid IEnumerable<Exception> argument");
                } else {
                    site.error(3, "invalid aggregate constructor argument");
                }
            }
        } else {
            site.nonnull(receiver);
            if (entry == MethodId::RocCount || entry == MethodId::RocItem) {
                if (receiver.kind != Kind::ExceptionList) site.error(3, "invalid ReadOnlyCollection receiver");
                uint32_t roc_id = receiver.bits;
                if (!receiver.index) {
                    auto& err = exception_types_.at(receiver.bits - 1);
                    if (!err.roc_view) {
                        if (roc_views_.size() >= 65536) site.error(7, "readonly collection limit");
                        roc_views_.push_back(ensure_exception_array(receiver.bits, site));
                        err.roc_view = static_cast<uint32_t>(roc_views_.size());
                    }
                    roc_id = err.roc_view;
                }
                cargs.push_back(AggSlot::roc(roc_id));
                if (entry == MethodId::RocItem) cargs.push_back(AggSlot::i32(args.at(0).bits));
            } else {
                cargs.push_back(AggSlot::ex(receiver.bits));
                if (entry == MethodId::Handle) {
                    const auto pred = args.at(0);
                    cargs.push_back(pred.bits ? AggSlot{AggSlot::Tag::Delegate, pred.bits, 0, 0} : AggSlot{});
                }
            }
        }

#ifdef NOVACLR_BCL_AUDIT
        const auto fwd = is_ctor ? aggregate_forwarding_site(frame, ins, bound)
                                 : ForwardingSite{frame.function->origin ? frame.function->origin : plan_.image,
                                                  frame.function->method, ins.il, ins.operand};
        const auto* core_hash = program->image->sha256.data();
        const auto emit_root = [&](const char* stage) {
            priority_linked(fwd.image->sha256.data(), fwd.method->token, fwd.il, fwd.member_ref,
                            core_hash, target_method.token, target_method.type.c_str(),
                            target_method.name.c_str(), stage);
        };
        emit_root("enter");
#endif
        try {
            const auto res = run_aggregate_method(session, entry, std::move(cargs), nullptr, nullptr);
#ifdef NOVACLR_BCL_AUDIT
            emit_root("return");
            priority_trace(target_method.type.c_str(), target_method.name.c_str(),
                           frame.function->method->token, ins.il, 0x20000u, target_method.token);
#endif
            if (is_ctor) {
                out = {created_id, Kind::Exception};
            } else if (entry == MethodId::GetInnerExceptions) {
                out = res.a ? Value{res.a, Kind::ExceptionList, 1} : Value{0, Kind::Null};
            } else if (entry == MethodId::RocCount) {
                out = Value::number(static_cast<int32_t>(res.a));
            } else if (entry == MethodId::RocItem || entry == MethodId::GetBase ||
                       entry == MethodId::Flatten || entry == MethodId::ExGetInner) {
                out = res.a ? Value{res.a, Kind::Exception} : Value{0, Kind::Null};
            } else if (entry == MethodId::AggGetMessage) {
                out = res.a ? Value{res.a, Kind::String} : Value{0, Kind::Null};
            } else {
                out = {};
            }
            return true;
        } catch (...) {
#ifdef NOVACLR_BCL_AUDIT
            emit_root("unwind");
            priority_trace(target_method.type.c_str(), target_method.name.c_str(),
                           frame.function->method->token, ins.il, 0x20001u, target_method.token);
#endif
            throw;
        }
    }
