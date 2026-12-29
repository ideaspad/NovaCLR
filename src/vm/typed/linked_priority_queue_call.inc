// Included inside class Execution in src/vm/typed/execute.cpp.

    LinkedPriorityQueueState pq_state_;

    struct PqFrame {
        const LinkedPriorityQueue::Body* body = nullptr;
        std::vector<PqVal> args;
        std::vector<PqVal> locals;
        std::vector<PqVal> stack;
    };
    std::vector<const PqFrame*> active_pq_frames_;

    struct PqRunCtx {
        const LinkedPriorityQueue& graph;
        const LinkedPriorityQueueSite& site_info;
        Frame& outer_frame;
        const Instruction& outer_ins;
        Location loc;
        uint32_t call_token = 0; // original caller MemberRef token (for plan_.overrides lookup)
        PqVal out_slots[2]{};
        std::vector<PqFrame*> frames;
    };

    void retain_pq_cell_roots(const LinkedPriorityQueueState::Cell& c,
                              std::vector<gc::Ref>& roots,
                              std::set<uint32_t>& value_delegates) const {
        if (!c.bits) return;
        if (c.kind == 1) heap_.string_roots.append(static_cast<uint32_t>(c.bits), roots);
        else if (c.kind == 2) roots.push_back(static_cast<uint32_t>(c.bits));
        else if (c.kind == 4 && c.aux) value_delegates.insert(c.aux);
    }

    void retain_pq_array(uint32_t array_id, std::set<uint32_t>& seen_arrays,
                         std::vector<gc::Ref>& roots, std::set<uint32_t>& value_delegates) const {
        if (!array_id || array_id > pq_state_.arrays.size() || !seen_arrays.insert(array_id).second) return;
        const auto& arr = pq_state_.arrays[array_id - 1];
        for (const auto& pair : arr.items) {
            retain_pq_cell_roots(pair.elem, roots, value_delegates);
            retain_pq_cell_roots(pair.prio, roots, value_delegates);
        }
    }

    void retain_priority_queue(uint32_t handle, std::set<uint32_t>& seen_queues,
                               std::set<uint32_t>& seen_arrays,
                               std::vector<gc::Ref>& roots,
                               std::set<uint32_t>& value_delegates) const {
        if (!handle) return;
        // High bit 0x80000000u distinguishes UnorderedItemsCollection from PriorityQueue.
        uint32_t qid = handle;
        if (handle & 0x80000000u) {
            const uint32_t vid = handle & 0x7fffffffu;
            if (!vid || vid > pq_state_.unordered_views.size()) return;
            qid = pq_state_.unordered_views[vid - 1].queue_id;
        }
        if (!qid || qid > pq_state_.queues.size() || !seen_queues.insert(qid).second) return;
        const auto& q = pq_state_.queues[qid - 1];
        retain_pq_cell_roots(q.comparer, roots, value_delegates);
        retain_pq_array(q.nodes_id, seen_arrays, roots, value_delegates);
    }

    void retain_pq_val(const PqVal& v, std::set<uint32_t>& seen_queues,
                       std::set<uint32_t>& seen_arrays,
                       std::vector<gc::Ref>& roots,
                       std::set<uint32_t>& value_delegates) const {
        switch (v.k) {
        case PqVal::K::String:
            if (v.u) heap_.string_roots.append(static_cast<uint32_t>(v.u), roots);
            break;
        case PqVal::K::Object:
            if (v.u) roots.push_back(static_cast<uint32_t>(v.u));
            break;
        case PqVal::K::Queue:
            retain_priority_queue(static_cast<uint32_t>(v.u), seen_queues, seen_arrays, roots, value_delegates);
            break;
        case PqVal::K::Unordered:
            if (v.u) retain_priority_queue(0x80000000u | static_cast<uint32_t>(v.u), seen_queues, seen_arrays, roots, value_delegates);
            break;
        case PqVal::K::NodeArray:
            retain_pq_array(static_cast<uint32_t>(v.u), seen_arrays, roots, value_delegates);
            break;
        case PqVal::K::NodeTuple:
            retain_pq_cell_roots(v.pair.elem, roots, value_delegates);
            retain_pq_cell_roots(v.pair.prio, roots, value_delegates);
            break;
        case PqVal::K::ComparisonComparer:
            if (v.aux) value_delegates.insert(v.aux);
            break;
        default:
            break;
        }
    }

    void retain_active_pq_frames(std::set<uint32_t>& seen_queues,
                                 std::set<uint32_t>& seen_arrays,
                                 std::vector<gc::Ref>& roots,
                                 std::set<uint32_t>& value_delegates) const {
        for (const auto* f : active_pq_frames_) {
            for (const auto& v : f->args) retain_pq_val(v, seen_queues, seen_arrays, roots, value_delegates);
            for (const auto& v : f->locals) retain_pq_val(v, seen_queues, seen_arrays, roots, value_delegates);
            for (const auto& v : f->stack) retain_pq_val(v, seen_queues, seen_arrays, roots, value_delegates);
        }
    }

    const Image& pq_image_of(const LinkedPriorityQueue& g, LinkedPriorityQueue::Img img) const noexcept {
        return img == LinkedPriorityQueue::Img::Collections ? g.collections->image : g.core->image;
    }

    const Method& pq_method_of(const LinkedPriorityQueue& g, LinkedPriorityQueue::Img img, uint32_t token) const {
        const auto& im = pq_image_of(g, img);
        return im.methods.at((token & 0xffffffu) - 1);
    }

    int32_t pq_string_compare(uint32_t a, uint32_t b, uint32_t mode) {
        if (!a || !b || a == b) return a == b ? 0 : (a ? 1 : -1);
        if (mode < 4) {
            return static_cast<int32_t>(strings_.culture(StringOp::Compare, 0, {a, b, mode & 1u}));
        }
        return static_cast<int32_t>(strings_.invoke(Builtin::StringCompare, 0, {a, b, mode}));
    }

    PqVal pq_read_byref(PqRunCtx& ctx, const PqVal& ref) {
        switch (ref.k) {
        case PqVal::K::ByRefArg:
            return ctx.frames.at(ref.aux)->args.at(static_cast<size_t>(ref.u));
        case PqVal::K::ByRefLocal:
            return ctx.frames.at(ref.aux)->locals.at(static_cast<size_t>(ref.u));
        case PqVal::K::ByRefQueueField: {
            const auto& q = pq_state_.queues.at(static_cast<size_t>(ref.u) - 1);
            if (static_cast<LinkedPriorityQueue::FieldId>(ref.aux) == LinkedPriorityQueue::FieldId::PqNodes) {
                PqVal v; v.k = PqVal::K::NodeArray; v.u = q.nodes_id; return v;
            }
            ctx.loc.error(3, "unsupported PriorityQueue byref field read");
        }
        case PqVal::K::ByRefArrayElem: {
            const auto& arr = pq_state_.arrays.at(static_cast<size_t>(ref.u) - 1);
            const size_t idx = ref.aux / 16u;
            if (idx >= arr.items.size()) throw PqFault{"System.IndexOutOfRangeException"};
            PqVal v; v.k = PqVal::K::NodeTuple; v.pair = arr.items[idx]; return v;
        }
        case PqVal::K::ByRefOutSlot:
            return ctx.out_slots[ref.u & 1u];
        default:
            ctx.loc.error(3, "invalid PriorityQueue byref read");
        }
    }

    void pq_write_byref(PqRunCtx& ctx, const PqVal& ref, const PqVal& val) {
        switch (ref.k) {
        case PqVal::K::ByRefArg:
            ctx.frames.at(ref.aux)->args.at(static_cast<size_t>(ref.u)) = val;
            return;
        case PqVal::K::ByRefLocal:
            ctx.frames.at(ref.aux)->locals.at(static_cast<size_t>(ref.u)) = val;
            return;
        case PqVal::K::ByRefQueueField: {
            auto& q = pq_state_.queues.at(static_cast<size_t>(ref.u) - 1);
            if (static_cast<LinkedPriorityQueue::FieldId>(ref.aux) == LinkedPriorityQueue::FieldId::PqNodes) {
                q.nodes_id = static_cast<uint32_t>(val.u);
                return;
            }
            ctx.loc.error(3, "unsupported PriorityQueue byref field write");
        }
        case PqVal::K::ByRefArrayElem: {
            auto& arr = pq_state_.arrays.at(static_cast<size_t>(ref.u) - 1);
            const size_t idx = ref.aux / 16u;
            if (idx >= arr.items.size()) throw PqFault{"System.IndexOutOfRangeException"};
            arr.items[idx] = val.pair;
            return;
        }
        case PqVal::K::ByRefOutSlot:
            ctx.out_slots[ref.u & 1u] = val;
            return;
        default:
            ctx.loc.error(3, "invalid PriorityQueue byref write");
        }
    }

    Value pq_val_to_vm(const PqVal& v, PqElemTag tag) const noexcept {
        switch (tag) {
        case PqElemTag::I32:
        case PqElemTag::U32: return Value{static_cast<uint32_t>(v.u), Kind::I32};
        case PqElemTag::I64:
        case PqElemTag::U64: return Value::from({Kind::I64, v.u});
        case PqElemTag::F32: return Value{static_cast<uint32_t>(v.u), Kind::F32};
        case PqElemTag::F64: return Value::from({Kind::F64, v.u});
        case PqElemTag::String: return Value{static_cast<uint32_t>(v.u), Kind::String};
        case PqElemTag::Object: return Value{static_cast<uint32_t>(v.u), Kind::Object};
        default: return {};
        }
    }

    PqVal pq_vm_to_val(const Value& v, PqElemTag tag) const noexcept {
        switch (tag) {
        case PqElemTag::I32:
        case PqElemTag::U32: return PqVal::u32(v.bits);
        case PqElemTag::I64:
        case PqElemTag::U64: return PqVal::i64(static_cast<int64_t>(v.numeric().bits));
        case PqElemTag::F32: return PqVal::f32_bits(v.bits);
        case PqElemTag::F64: return PqVal::f64_bits(v.numeric().bits);
        case PqElemTag::String: return PqVal::str(v.bits);
        case PqElemTag::Object: return PqVal::obj(v.bits);
        default: return {};
        }
    }

    PqVal pq_run_body(PqRunCtx& ctx, const LinkedPriorityQueue::Body& body, std::vector<PqVal> args) {
        if (frames_.size() + ctx.frames.size() >= depth_) ctx.loc.error(7, "PriorityQueue call depth");
        PqFrame f;
        f.body = &body;
        f.args = std::move(args);
        f.locals.resize(body.local_count);
        const uint32_t my_frame_idx = static_cast<uint32_t>(ctx.frames.size());
        ctx.frames.push_back(&f);
        active_pq_frames_.push_back(&f);
        struct FramePop {
            std::vector<PqFrame*>& frames;
            std::vector<const PqFrame*>& roots;
            ~FramePop() { frames.pop_back(); roots.pop_back(); }
        } pop_guard{ctx.frames, active_pq_frames_};

        const auto& g = ctx.graph;
        const auto& my_img = pq_image_of(g, body.img);
        const auto elem_tag = ctx.site_info.elem;
        const auto prio_tag = ctx.site_info.prio;
        const auto push = [&](PqVal v) { f.stack.push_back(std::move(v)); };
        const auto pop = [&]() -> PqVal {
            if (f.stack.empty()) ctx.loc.error(3, "PriorityQueue stack underflow");
            auto v = std::move(f.stack.back());
            f.stack.pop_back();
            return v;
        };

#ifdef NOVACLR_BCL_AUDIT
        const auto emit_edge = [&](const Instruction& ins, uint32_t operand, const Image& target_img,
                                   const Method& target_m, const char* kind) {
            priority_linked(my_img.sha256.data(), body.method->token, ins.il, operand,
                            target_img.sha256.data(), target_m.token,
                            target_m.type.c_str(), target_m.name.c_str(), kind);
        };
#endif

        const auto call_il = [&]([[maybe_unused]] const Instruction& ins, [[maybe_unused]] uint32_t operand,
                                 LinkedPriorityQueue::Img target_img,
                                 uint32_t target_tok, std::vector<PqVal> call_args) -> PqVal {
            const auto* callee = g.find_body(target_img, target_tok);
            if (!callee) ctx.loc.error(3, "missing verified PriorityQueue callee");
#ifdef NOVACLR_BCL_AUDIT
            const auto& tim = pq_image_of(g, target_img);
            emit_edge(ins, operand, tim, *callee->method, "enter");
            try {
#endif
                auto res = pq_run_body(ctx, *callee, std::move(call_args));
#ifdef NOVACLR_BCL_AUDIT
                emit_edge(ins, operand, tim, *callee->method, "return");
#endif
                return res;
#ifdef NOVACLR_BCL_AUDIT
            } catch (...) {
                emit_edge(ins, operand, tim, *callee->method, "unwind");
                throw;
            }
#endif
        };

        auto ensure_col_sr_cctor = [&](const Instruction& ins) {
            if (pq_state_.collections_sr_cctor_done) return;
            pq_state_.collections_sr_cctor_done = true;
            (void)call_il(ins, ins.operand, LinkedPriorityQueue::Img::Collections, g.collections_sr_cctor, {});
        };

        auto invoke_service = [&](const Instruction& ins, const LinkedPriorityQueue::CallTarget& ct,
                                  std::vector<PqVal>& call_args) -> PqVal {
            using S = LinkedPriorityQueue::ServiceId;
#ifdef NOVACLR_BCL_AUDIT
            const auto& svc_m = pq_method_of(g, ct.target_img, ct.target_token);
            emit_edge(ins, ins.operand, pq_image_of(g, ct.target_img), svc_m, "service");
#endif
            switch (ct.service) {
            case S::AppContextTryGetSwitch: {
                pq_write_byref(ctx, call_args.at(1), PqVal::i32(0));
                return PqVal::i32(0);
            }
            case S::ResourceManagerCtor: {
                PqVal v; v.k = PqVal::K::ResourceMgr; v.u = 1; return v;
            }
            case S::ResourceManagerGetString: {
                const uint32_t key_id = static_cast<uint32_t>(call_args.at(1).u);
                const auto& key = key_id ? strings_.text(key_id) : std::u16string{};
                const auto text = linked_resource(*g.collections, g.collections_sr_resource_td, key);
                return PqVal::str(text.empty() ? key_id : strings_.create(text));
            }
            case S::CoreSrGetResourceString: {
                const uint32_t key_id = static_cast<uint32_t>(call_args.at(0).u);
                const auto& key = key_id ? strings_.text(key_id) : std::u16string{};
                const auto text = linked_resource(*g.core, 0, key);
                return PqVal::str(text.empty() ? key_id : strings_.create(text));
            }
            case S::TypeGetTypeFromHandle: {
                PqVal v; v.k = PqVal::K::RuntimeType; v.u = call_args.at(0).u; return v;
            }
            case S::RuntimeTypeGetNativeTypeHandle: {
                PqVal v; v.k = PqVal::K::TypeHandleVal; v.u = call_args.at(0).u; return v;
            }
            case S::TypeIsSubclassOf: {
                const uint32_t tag = static_cast<uint32_t>(call_args.at(0).u);
                const bool is_vt = (tag == 1) ? !pq_is_reference(elem_tag)
                                 : (tag == 2) ? !pq_is_reference(prio_tag)
                                 : (tag == 7);
                return PqVal::i32(is_vt ? 1 : 0);
            }
            case S::GcKeepAlive:
                return {};
            case S::RuntimeHelpersIsRefOrContainsRefs: {
                const bool has_ref = pq_is_reference(elem_tag) || pq_is_reference(prio_tag);
                return PqVal::i32(has_ref ? 1 : 0);
            }
            case S::MemoryMarshalGetArrayDataRef: {
                const auto& arr_val = call_args.at(0);
                if (arr_val.k != PqVal::K::NodeArray || !arr_val.u) throw PqFault{"System.NullReferenceException"};
                PqVal ref; ref.k = PqVal::K::ByRefArrayElem; ref.u = arr_val.u; ref.aux = 0; return ref;
            }
            case S::BufferMemmove: {
                const auto& dst_ref = call_args.at(0);
                const auto& src_ref = call_args.at(1);
                const uint64_t count = call_args.at(2).u;
                if (count == 0) return {};
                if (dst_ref.k != PqVal::K::ByRefArrayElem || src_ref.k != PqVal::K::ByRefArrayElem)
                    ctx.loc.error(3, "invalid PriorityQueue Buffer.Memmove ref");
                auto& dst_arr = pq_state_.arrays.at(static_cast<size_t>(dst_ref.u) - 1);
                const auto& src_arr = pq_state_.arrays.at(static_cast<size_t>(src_ref.u) - 1);
                const size_t dst_idx = dst_ref.aux / 16u;
                const size_t src_idx = src_ref.aux / 16u;
                if (count > dst_arr.items.size() || dst_idx + count > dst_arr.items.size() ||
                    count > src_arr.items.size() || src_idx + count > src_arr.items.size())
                    throw PqFault{"System.IndexOutOfRangeException"};
                if (dst_ref.u == src_ref.u && dst_idx > src_idx) {
                    for (size_t i = static_cast<size_t>(count); i > 0; --i)
                        dst_arr.items[dst_idx + i - 1] = src_arr.items[src_idx + i - 1];
                } else {
                    for (size_t i = 0; i < static_cast<size_t>(count); ++i)
                        dst_arr.items[dst_idx + i] = src_arr.items[src_idx + i];
                }
                return {};
            }
            case S::RuntimeHelpersGetMethodTable: {
                const bool has_gc = pq_is_reference(elem_tag) || pq_is_reference(prio_tag);
                PqVal mt;
                mt.k = PqVal::K::MethodTablePtr;
                mt.u = (has_gc ? 0x01000000ull : 0ull); // Flags (ContainsGCPointers)
                mt.aux = 24u;  // BaseSize (3 * 8 => IsSzArray == true)
                mt.aux2 = 16u; // ComponentSize
                return mt;
            }
            case S::UnsafeAs:
                return call_args.at(0);
            case S::UnsafeAddByteOffset: {
                PqVal ref = call_args.at(0);
                ref.aux += static_cast<uint32_t>(call_args.at(1).u);
                return ref;
            }
            case S::UnsafeAdd: {
                PqVal ref = call_args.at(0);
                ref.aux += static_cast<uint32_t>(call_args.at(1).u);
                return ref;
            }
            case S::MethodTableMultiDimRank:
                return PqVal::i32(1);
            case S::SpanHelpersClearWithRefs: {
                const auto& ref = call_args.at(0);
                const uint64_t ptr_count = call_args.at(1).u; // byte_len / 8
                const size_t elem_count = static_cast<size_t>(ptr_count / 2u);
                if (elem_count == 0) return {};
                if (ref.k != PqVal::K::ByRefArrayElem) ctx.loc.error(3, "invalid ClearWithReferences ref");
                auto& arr = pq_state_.arrays.at(static_cast<size_t>(ref.u) - 1);
                const size_t start = ref.aux / 16u;
                if (start + elem_count > arr.items.size()) throw PqFault{"System.IndexOutOfRangeException"};
                for (size_t i = 0; i < elem_count; ++i) arr.items[start + i] = {};
                return {};
            }
            case S::SpanHelpersClearWithoutRefs: {
                const auto& ref = call_args.at(0);
                const uint64_t byte_count = call_args.at(1).u;
                const size_t elem_count = static_cast<size_t>(byte_count / 16u);
                if (elem_count == 0) return {};
                if (ref.k != PqVal::K::ByRefArrayElem) ctx.loc.error(3, "invalid ClearWithoutReferences ref");
                auto& arr = pq_state_.arrays.at(static_cast<size_t>(ref.u) - 1);
                const size_t start = ref.aux / 16u;
                if (start + elem_count > arr.items.size()) throw PqFault{"System.IndexOutOfRangeException"};
                for (size_t i = 0; i < elem_count; ++i) arr.items[start + i] = {};
                return {};
            }
            case S::StringFormat2: {
                const auto fmt_id = static_cast<uint32_t>(call_args.at(0).u);
                const auto& fmt = fmt_id ? strings_.text(fmt_id) : std::u16string{};
                const auto to_text = [&](const PqVal& v) -> std::u16string {
                    if (v.k == PqVal::K::String) return v.u ? strings_.text(static_cast<uint32_t>(v.u)) : std::u16string{};
                    if (v.k == PqVal::K::BoxedI32 || v.k == PqVal::K::I32) return pq_i32_to_u16(v.as_i32());
                    return {};
                };
                return PqVal::str(strings_.create(pq_format_2(fmt, to_text(call_args.at(1)), to_text(call_args.at(2)))));
            }
            case S::StringCompare3: {
                const uint32_t a = static_cast<uint32_t>(call_args.at(0).u);
                const uint32_t b = static_cast<uint32_t>(call_args.at(1).u);
                const uint32_t cmp_mode = static_cast<uint32_t>(call_args.at(2).u);
                return PqVal::i32(pq_string_compare(a, b, cmp_mode));
            }
            case S::InvalidOpCtorMsg: {
                PqVal ex;
                ex.k = PqVal::K::ExceptionObj;
                ex.ex_reason = "System.InvalidOperationException";
                ex.ex_msg = static_cast<uint32_t>(call_args.at(0).u);
                return ex;
            }
            case S::ArgOutOfRangeCtorParamValMsg: {
                PqVal ex;
                ex.k = PqVal::K::ExceptionObj;
                ex.ex_reason = "System.ArgumentOutOfRangeException";
                ex.ex_param = static_cast<uint32_t>(call_args.at(0).u);
                if (call_args.at(1).k == PqVal::K::BoxedI32 || call_args.at(1).k == PqVal::K::I32) {
                    ex.ex_has_actual = true;
                    ex.ex_actual_i32 = call_args.at(1).as_i32();
                }
                ex.ex_msg = static_cast<uint32_t>(call_args.at(2).u);
                return ex;
            }
            case S::ArgNullCtorParam: {
                PqVal ex;
                ex.k = PqVal::K::ExceptionObj;
                ex.ex_reason = "System.ArgumentNullException";
                ex.ex_param = static_cast<uint32_t>(call_args.at(0).u);
                return ex;
            }
            case S::ArgExceptionCtorMsg: {
                PqVal ex;
                ex.k = PqVal::K::ExceptionObj;
                ex.ex_reason = "System.ArgumentException";
                ex.ex_msg = static_cast<uint32_t>(call_args.at(0).u);
                return ex;
            }
            case S::ThrowHelperArgNull:
                throw PqFault{"System.ArgumentNullException"};
            case S::ThrowHelperArgOutOfRange:
                throw PqFault{"System.ArgumentOutOfRangeException"};
            case S::ThrowHelperIndexOutOfRange:
                throw PqFault{"System.IndexOutOfRangeException"};
            case S::ComparisonInvoke: {
                // call_args[0] = delegate handle (in ComparisonComparer._comparison), [1] = x, [2] = y
                const uint32_t del_handle = static_cast<uint32_t>(call_args.at(0).u);
                if (!del_handle) throw PqFault{"System.NullReferenceException"};
                const SequenceServiceSite svc{&my_img, body.method, &ins};
                const auto vx = pq_val_to_vm(call_args.at(1), prio_tag);
                const auto vy = pq_val_to_vm(call_args.at(2), prio_tag);
                try {
                    const auto res = invoke_delegate({del_handle, Kind::Delegate}, {vx, vy},
                                                     ctx.loc, &svc, &ctx.outer_frame);
                    return PqVal::i32(res.integer());
                } catch (const Raised& r) {
                    PqFault flt;
                    flt.reason = r.error.reason ? r.error.reason : "System.Exception";
                    flt.existing_raised_id = r.id;
                    throw flt;
                }
            }
            default:
                ctx.loc.error(3, "unreachable PriorityQueue service");
            }
        };

        uint32_t pc = 0;
        const size_t n = body.code.size();
        while (pc < n) {
            if (!remaining_) ctx.loc.error(7, "instruction budget exceeded");
            --remaining_;
            const auto& ins = body.code[pc];
            try {
                switch (ins.op) {
                case 0x00: ++pc; break; // nop
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0xfe09:
                    push(f.args.at(ins.operand)); ++pc; break;
                case 0x0f: case 0xfe0a: { // ldarga
                    PqVal ref; ref.k = PqVal::K::ByRefArg; ref.u = ins.operand; ref.aux = my_frame_idx;
                    push(ref); ++pc; break;
                }
                case 0x10: case 0xfe0b:
                    f.args.at(ins.operand) = pop(); ++pc; break;
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0xfe0c:
                    push(f.locals.at(ins.operand)); ++pc; break;
                case 0x12: case 0xfe0d: { // ldloca
                    PqVal ref; ref.k = PqVal::K::ByRefLocal; ref.u = ins.operand; ref.aux = my_frame_idx;
                    push(ref); ++pc; break;
                }
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: case 0xfe0e:
                    f.locals.at(ins.operand) = pop(); ++pc; break;
                case 0x14: push(PqVal{}); ++pc; break; // ldnull
                case 0x15: push(PqVal::i32(-1)); ++pc; break;
                case 0x16: push(PqVal::i32(0)); ++pc; break;
                case 0x17: push(PqVal::i32(1)); ++pc; break;
                case 0x18: push(PqVal::i32(2)); ++pc; break;
                case 0x19: push(PqVal::i32(3)); ++pc; break;
                case 0x1a: push(PqVal::i32(4)); ++pc; break;
                case 0x1b: push(PqVal::i32(5)); ++pc; break;
                case 0x1c: push(PqVal::i32(6)); ++pc; break;
                case 0x1d: push(PqVal::i32(7)); ++pc; break;
                case 0x1e: push(PqVal::i32(8)); ++pc; break;
                case 0x1f: case 0x20: push(PqVal::i32(static_cast<int32_t>(ins.operand))); ++pc; break;
                case 0x21: push(PqVal::i64(static_cast<int64_t>(ins.wide))); ++pc; break;
                case 0x22: push(PqVal::f32_bits(ins.operand)); ++pc; break;
                case 0x23: push(PqVal::f64_bits(ins.wide)); ++pc; break;
                case 0x25: { auto v = pop(); push(v); push(std::move(v)); ++pc; break; }
                case 0x26: (void)pop(); ++pc; break;
                case 0x72: { // ldstr
                    const auto& s = body.strings.at(pc);
                    push(PqVal::str(strings_.create(s)));
                    ++pc; break;
                }
                case 0xd0: { // ldtoken
                    PqVal v; v.k = PqVal::K::RuntimeTypeHandle; v.u = body.token_tags.at(pc);
                    push(v); ++pc; break;
                }
                case 0x2a: // ret
                    return body.has_return ? pop() : PqVal{};
                case 0x2b: case 0x38: // br.s, br
                    pc = ins.target; break;
                case 0xdd: case 0xde: // leave, leave.s
                    f.stack.clear(); pc = ins.target; break;
                case 0x2c: case 0x39: { // brfalse
                    const auto v = pop();
                    pc = !v.truthy() ? ins.target : (pc + 1);
                    break;
                }
                case 0x2d: case 0x3a: { // brtrue
                    const auto v = pop();
                    pc = v.truthy() ? ins.target : (pc + 1);
                    break;
                }
                case 0x2e: case 0x3b: { // beq
                    const auto b = pop(); const auto a = pop();
                    pc = pq_vals_equal(a, b) ? ins.target : (pc + 1);
                    break;
                }
                case 0x33: case 0x40: { // bne.un
                    const auto b = pop(); const auto a = pop();
                    bool take = false;
                    if (a.k == PqVal::K::F64 || b.k == PqVal::K::F64) take = !(a.as_f64() == b.as_f64());
                    else if (a.k == PqVal::K::F32 || b.k == PqVal::K::F32) take = !(a.as_f32() == b.as_f32());
                    else take = !pq_vals_equal(a, b);
                    pc = take ? ins.target : (pc + 1);
                    break;
                }
                case 0x2f: case 0x3c: { // bge (signed)
                    const auto b = pop(); const auto a = pop();
                    bool take = false;
                    if (a.k == PqVal::K::F64 || b.k == PqVal::K::F64) take = (a.as_f64() >= b.as_f64());
                    else if (a.k == PqVal::K::F32 || b.k == PqVal::K::F32) take = (a.as_f32() >= b.as_f32());
                    else if (a.k == PqVal::K::I64 || b.k == PqVal::K::I64) take = (a.as_i64() >= b.as_i64());
                    else take = (a.as_i32() >= b.as_i32());
                    pc = take ? ins.target : (pc + 1);
                    break;
                }
                case 0x30: case 0x3d: { // bgt (signed)
                    const auto b = pop(); const auto a = pop();
                    bool take = false;
                    if (a.k == PqVal::K::F64 || b.k == PqVal::K::F64) take = (a.as_f64() > b.as_f64());
                    else if (a.k == PqVal::K::F32 || b.k == PqVal::K::F32) take = (a.as_f32() > b.as_f32());
                    else if (a.k == PqVal::K::I64 || b.k == PqVal::K::I64) take = (a.as_i64() > b.as_i64());
                    else take = (a.as_i32() > b.as_i32());
                    pc = take ? ins.target : (pc + 1);
                    break;
                }
                case 0x31: case 0x3e: { // ble (signed)
                    const auto b = pop(); const auto a = pop();
                    bool take = false;
                    if (a.k == PqVal::K::F64 || b.k == PqVal::K::F64) take = (a.as_f64() <= b.as_f64());
                    else if (a.k == PqVal::K::F32 || b.k == PqVal::K::F32) take = (a.as_f32() <= b.as_f32());
                    else if (a.k == PqVal::K::I64 || b.k == PqVal::K::I64) take = (a.as_i64() <= b.as_i64());
                    else take = (a.as_i32() <= b.as_i32());
                    pc = take ? ins.target : (pc + 1);
                    break;
                }
                case 0x32: case 0x3f: { // blt (signed)
                    const auto b = pop(); const auto a = pop();
                    bool take = false;
                    if (a.k == PqVal::K::F64 || b.k == PqVal::K::F64) take = (a.as_f64() < b.as_f64());
                    else if (a.k == PqVal::K::F32 || b.k == PqVal::K::F32) take = (a.as_f32() < b.as_f32());
                    else if (a.k == PqVal::K::I64 || b.k == PqVal::K::I64) take = (a.as_i64() < b.as_i64());
                    else take = (a.as_i32() < b.as_i32());
                    pc = take ? ins.target : (pc + 1);
                    break;
                }
                case 0x34: case 0x41: { // bge.un
                    const auto b = pop(); const auto a = pop();
                    bool take = false;
                    if (a.k == PqVal::K::F64 || b.k == PqVal::K::F64) take = !(a.as_f64() < b.as_f64());
                    else if (a.k == PqVal::K::F32 || b.k == PqVal::K::F32) take = !(a.as_f32() < b.as_f32());
                    else if (a.k == PqVal::K::I64 || b.k == PqVal::K::I64) take = (a.as_u64() >= b.as_u64());
                    else take = (a.as_u32() >= b.as_u32());
                    pc = take ? ins.target : (pc + 1);
                    break;
                }
                case 0x35: case 0x42: { // bgt.un
                    const auto b = pop(); const auto a = pop();
                    bool take = false;
                    if (a.k == PqVal::K::F64 || b.k == PqVal::K::F64) take = !(a.as_f64() <= b.as_f64());
                    else if (a.k == PqVal::K::F32 || b.k == PqVal::K::F32) take = !(a.as_f32() <= b.as_f32());
                    else if (a.k == PqVal::K::I64 || b.k == PqVal::K::I64) take = (a.as_u64() > b.as_u64());
                    else take = (a.as_u32() > b.as_u32());
                    pc = take ? ins.target : (pc + 1);
                    break;
                }
                case 0x36: case 0x43: { // ble.un
                    const auto b = pop(); const auto a = pop();
                    bool take = false;
                    if (a.k == PqVal::K::F64 || b.k == PqVal::K::F64) take = !(a.as_f64() > b.as_f64());
                    else if (a.k == PqVal::K::F32 || b.k == PqVal::K::F32) take = !(a.as_f32() > b.as_f32());
                    else if (a.k == PqVal::K::I64 || b.k == PqVal::K::I64) take = (a.as_u64() <= b.as_u64());
                    else take = (a.as_u32() <= b.as_u32());
                    pc = take ? ins.target : (pc + 1);
                    break;
                }
                case 0x37: case 0x44: { // blt.un
                    const auto b = pop(); const auto a = pop();
                    bool take = false;
                    if (a.k == PqVal::K::F64 || b.k == PqVal::K::F64) take = !(a.as_f64() >= b.as_f64());
                    else if (a.k == PqVal::K::F32 || b.k == PqVal::K::F32) take = !(a.as_f32() >= b.as_f32());
                    else if (a.k == PqVal::K::I64 || b.k == PqVal::K::I64) take = (a.as_u64() < b.as_u64());
                    else take = (a.as_u32() < b.as_u32());
                    pc = take ? ins.target : (pc + 1);
                    break;
                }
                case 0xfe01: { // ceq
                    const auto b = pop(); const auto a = pop();
                    push(PqVal::i32(pq_vals_equal(a, b) ? 1 : 0)); ++pc; break;
                }
                case 0xfe02: { // cgt
                    const auto b = pop(); const auto a = pop();
                    const bool gt = (a.k == PqVal::K::F64 || b.k == PqVal::K::F64) ? (a.as_f64() > b.as_f64())
                                  : (a.k == PqVal::K::F32 || b.k == PqVal::K::F32) ? (a.as_f32() > b.as_f32())
                                  : (a.k == PqVal::K::I64 || b.k == PqVal::K::I64) ? (a.as_i64() > b.as_i64())
                                  : (a.as_i32() > b.as_i32());
                    push(PqVal::i32(gt ? 1 : 0)); ++pc; break;
                }
                case 0xfe03: { // cgt.un
                    const auto b = pop(); const auto a = pop();
                    const bool gt = (a.k == PqVal::K::F64 || b.k == PqVal::K::F64) ? !(a.as_f64() <= b.as_f64())
                                  : (a.k == PqVal::K::F32 || b.k == PqVal::K::F32) ? !(a.as_f32() <= b.as_f32())
                                  : (a.k == PqVal::K::I64 || b.k == PqVal::K::I64) ? (a.as_u64() > b.as_u64())
                                  : (a.as_u32() > b.as_u32());
                    push(PqVal::i32(gt ? 1 : 0)); ++pc; break;
                }
                case 0xfe04: { // clt
                    const auto b = pop(); const auto a = pop();
                    const bool lt = (a.k == PqVal::K::F64 || b.k == PqVal::K::F64) ? (a.as_f64() < b.as_f64())
                                  : (a.k == PqVal::K::F32 || b.k == PqVal::K::F32) ? (a.as_f32() < b.as_f32())
                                  : (a.k == PqVal::K::I64 || b.k == PqVal::K::I64) ? (a.as_i64() < b.as_i64())
                                  : (a.as_i32() < b.as_i32());
                    push(PqVal::i32(lt ? 1 : 0)); ++pc; break;
                }
                case 0xfe05: { // clt.un
                    const auto b = pop(); const auto a = pop();
                    const bool lt = (a.k == PqVal::K::F64 || b.k == PqVal::K::F64) ? !(a.as_f64() >= b.as_f64())
                                  : (a.k == PqVal::K::F32 || b.k == PqVal::K::F32) ? !(a.as_f32() >= b.as_f32())
                                  : (a.k == PqVal::K::I64 || b.k == PqVal::K::I64) ? (a.as_u64() < b.as_u64())
                                  : (a.as_u32() < b.as_u32());
                    push(PqVal::i32(lt ? 1 : 0)); ++pc; break;
                }
                case 0x58: { // add
                    const auto b = pop(); const auto a = pop();
                    if (a.k == PqVal::K::I64 || b.k == PqVal::K::I64)
                        push(PqVal::i64(static_cast<int64_t>(a.u + b.u)));
                    else
                        push(PqVal::u32(static_cast<uint32_t>(a.u + b.u)));
                    ++pc; break;
                }
                case 0xd6: { // add.ovf
                    const auto b = pop(); const auto a = pop();
                    const int64_t sum = static_cast<int64_t>(a.as_i32()) + static_cast<int64_t>(b.as_i32());
                    if (sum < INT32_MIN || sum > INT32_MAX) throw PqFault{"System.OverflowException"};
                    push(PqVal::i32(static_cast<int32_t>(sum)));
                    ++pc; break;
                }
                case 0x59: { // sub
                    const auto b = pop(); const auto a = pop();
                    if (a.k == PqVal::K::I64 || b.k == PqVal::K::I64)
                        push(PqVal::i64(static_cast<int64_t>(a.u - b.u)));
                    else
                        push(PqVal::u32(static_cast<uint32_t>(a.u - b.u)));
                    ++pc; break;
                }
                case 0x5a: { // mul
                    const auto b = pop(); const auto a = pop();
                    if (a.k == PqVal::K::F64 || b.k == PqVal::K::F64) {
                        const double prod = a.as_f64() * b.as_f64();
                        uint64_t bits = 0; std::memcpy(&bits, &prod, sizeof(bits));
                        push(PqVal::f64_bits(bits));
                    } else if (a.k == PqVal::K::I64 || b.k == PqVal::K::I64) {
                        push(PqVal::i64(static_cast<int64_t>(a.u * b.u)));
                    } else {
                        push(PqVal::u32(static_cast<uint32_t>(a.u * b.u)));
                    }
                    ++pc; break;
                }
                case 0x5c: { // div.un
                    const auto b = pop(); const auto a = pop();
                    if (a.k == PqVal::K::I64 || b.k == PqVal::K::I64) {
                        if (!b.u) throw PqFault{"System.DivideByZeroException"};
                        push(PqVal::i64(static_cast<int64_t>(a.u / b.u)));
                    } else {
                        if (!b.as_u32()) throw PqFault{"System.DivideByZeroException"};
                        push(PqVal::u32(a.as_u32() / b.as_u32()));
                    }
                    ++pc; break;
                }
                case 0x5f: { // and
                    const auto b = pop(); const auto a = pop();
                    if (a.k == PqVal::K::I64 || b.k == PqVal::K::I64)
                        push(PqVal::i64(static_cast<int64_t>(a.u & b.u)));
                    else
                        push(PqVal::u32(static_cast<uint32_t>(a.u & b.u)));
                    ++pc; break;
                }
                case 0x60: { // or
                    const auto b = pop(); const auto a = pop();
                    push(a.k == PqVal::K::I64 || b.k == PqVal::K::I64
                         ? PqVal::i64(static_cast<int64_t>(a.u | b.u))
                         : PqVal::u32(static_cast<uint32_t>(a.u | b.u)));
                    ++pc; break;
                }
                case 0x62: { // shl
                    const auto s = pop(); const auto a = pop();
                    push(PqVal::u32(a.as_u32() << (s.as_u32() & 31u)));
                    ++pc; break;
                }
                case 0x63: { // shr (arithmetic)
                    const auto s = pop(); const auto a = pop();
                    push(PqVal::i32(a.as_i32() >> (s.as_u32() & 31u)));
                    ++pc; break;
                }
                case 0x64: { // shr.un
                    const auto s = pop(); const auto a = pop();
                    push(PqVal::u32(a.as_u32() >> (s.as_u32() & 31u)));
                    ++pc; break;
                }
                case 0x69: { // conv.i4
                    const auto a = pop();
                    int32_t out = 0;
                    if (a.k == PqVal::K::F64) out = static_cast<int32_t>(a.as_f64());
                    else if (a.k == PqVal::K::F32) out = static_cast<int32_t>(a.as_f32());
                    else out = static_cast<int32_t>(a.u);
                    push(PqVal::i32(out)); ++pc; break;
                }
                case 0x6a: case 0xd3: { // conv.i8, conv.i
                    const auto a = pop();
                    int64_t out = (a.k == PqVal::K::I32) ? static_cast<int64_t>(a.as_i32()) : a.as_i64();
                    push(PqVal::i64(out)); ++pc; break;
                }
                case 0x6e: case 0xe0: { // conv.u8, conv.u
                    const auto a = pop();
                    uint64_t out = (a.k == PqVal::K::I32) ? static_cast<uint64_t>(a.as_u32()) : a.u;
                    push(PqVal::i64(static_cast<int64_t>(out))); ++pc; break;
                }
                case 0x6c: { // conv.r8
                    const auto a = pop();
                    const double d = (a.k == PqVal::K::I64) ? static_cast<double>(a.as_i64())
                                   : static_cast<double>(a.as_i32());
                    uint64_t bits = 0; std::memcpy(&bits, &d, sizeof(bits));
                    push(PqVal::f64_bits(bits)); ++pc; break;
                }
                case 0x8d: { // newarr (ValueTuple<TElement, TPriority>[])
                    const int32_t len = pop().as_i32();
                    if (len < 0) throw PqFault{"System.OverflowException"};
                    const uint32_t id = pq_state_.alloc_array(elem_tag, prio_tag, static_cast<uint32_t>(len));
                    if (!id) ctx.loc.error(7, "PriorityQueue array allocation limit");
                    PqVal v; v.k = PqVal::K::NodeArray; v.u = id;
                    push(v); ++pc; break;
                }
                case 0x8e: { // ldlen
                    const auto arr_val = pop();
                    if (arr_val.k != PqVal::K::NodeArray || !arr_val.u) throw PqFault{"System.NullReferenceException"};
                    const auto& arr = pq_state_.arrays.at(static_cast<size_t>(arr_val.u) - 1);
                    push(PqVal::i64(static_cast<int64_t>(arr.items.size())));
                    ++pc; break;
                }
                case 0xa3: { // ldelem
                    const int32_t idx = pop().as_i32();
                    const auto arr_val = pop();
                    if (arr_val.k != PqVal::K::NodeArray || !arr_val.u) throw PqFault{"System.NullReferenceException"};
                    const auto& arr = pq_state_.arrays.at(static_cast<size_t>(arr_val.u) - 1);
                    if (idx < 0 || static_cast<size_t>(idx) >= arr.items.size())
                        throw PqFault{"System.IndexOutOfRangeException"};
                    PqVal v; v.k = PqVal::K::NodeTuple; v.pair = arr.items[static_cast<size_t>(idx)];
                    push(v); ++pc; break;
                }
                case 0x8f: { // ldelema
                    const int32_t idx = pop().as_i32();
                    const auto arr_val = pop();
                    if (arr_val.k != PqVal::K::NodeArray || !arr_val.u) throw PqFault{"System.NullReferenceException"};
                    const auto& arr = pq_state_.arrays.at(static_cast<size_t>(arr_val.u) - 1);
                    if (idx < 0 || static_cast<size_t>(idx) >= arr.items.size())
                        throw PqFault{"System.IndexOutOfRangeException"};
                    PqVal ref; ref.k = PqVal::K::ByRefArrayElem; ref.u = arr_val.u;
                    ref.aux = static_cast<uint32_t>(idx) * 16u;
                    push(ref); ++pc; break;
                }
                case 0xa4: { // stelem
                    const auto val = pop();
                    const int32_t idx = pop().as_i32();
                    const auto arr_val = pop();
                    if (arr_val.k != PqVal::K::NodeArray || !arr_val.u) throw PqFault{"System.NullReferenceException"};
                    auto& arr = pq_state_.arrays.at(static_cast<size_t>(arr_val.u) - 1);
                    if (idx < 0 || static_cast<size_t>(idx) >= arr.items.size())
                        throw PqFault{"System.IndexOutOfRangeException"};
                    arr.items[static_cast<size_t>(idx)] = val.pair;
                    ++pc; break;
                }
                case 0x4a: case 0x4b: case 0x4c: case 0x4e: case 0x4f: case 0x50: case 0x71: { // ldind.*, ldobj
                    const auto ref = pop();
                    push(pq_read_byref(ctx, ref));
                    ++pc; break;
                }
                case 0x51: case 0x81: { // stind.ref, stobj
                    const auto val = pop();
                    const auto ref = pop();
                    pq_write_byref(ctx, ref, val);
                    ++pc; break;
                }
                case 0xfe15: { // initobj
                    const auto ref = pop();
                    const uint8_t tag = body.token_tags.at(pc);
                    if (tag == 1) pq_write_byref(ctx, ref, pq_default_val(elem_tag));
                    else if (tag == 2) pq_write_byref(ctx, ref, pq_default_val(prio_tag));
                    else if (tag == 3) {
                        PqVal z; z.k = PqVal::K::NodeTuple; z.pair = {};
                        pq_write_byref(ctx, ref, z);
                    } else {
                        pq_write_byref(ctx, ref, PqVal{});
                    }
                    ++pc; break;
                }
                case 0x8c: { // box
                    const auto val = pop();
                    const uint8_t tag = body.token_tags.at(pc);
                    if (tag == 7 || tag == 8) { // Int32 or !!0 in ThrowNegative<int>
                        PqVal b; b.k = PqVal::K::BoxedI32; b.u = static_cast<uint32_t>(val.u);
                        push(b);
                    } else if (tag == 1) { // !0 inside GenericComparer<TPriority>::Compare (where !0 == TPriority!)
                        // Note: inside GenericComparer`1, !0 is TPriority!
                        if (pq_is_reference(prio_tag)) {
                            push(val.truthy() ? val : PqVal{});
                        } else {
                            PqVal b; b.k = PqVal::K::BoxedGeneric; b.u = val.u;
                            push(b);
                        }
                    } else {
                        push(val.truthy() ? val : PqVal{});
                    }
                    ++pc; break;
                }
                case 0x7b: { // ldfld
                    const auto obj = pop();
                    const auto fid = body.fields.at(pc);
                    using F = LinkedPriorityQueue::FieldId;
                    switch (fid) {
                    case F::PqNodes: {
                        if (!obj.u) throw PqFault{"System.NullReferenceException"};
                        PqVal v; v.k = PqVal::K::NodeArray;
                        v.u = pq_state_.queues.at(static_cast<size_t>(obj.u) - 1).nodes_id;
                        push(v); break;
                    }
                    case F::PqComparer: {
                        if (!obj.u) throw PqFault{"System.NullReferenceException"};
                        push(pq_comparer_cell_to_val(pq_state_.queues.at(static_cast<size_t>(obj.u) - 1).comparer, prio_tag));
                        break;
                    }
                    case F::PqSize: {
                        if (!obj.u) throw PqFault{"System.NullReferenceException"};
                        push(PqVal::i32(pq_state_.queues.at(static_cast<size_t>(obj.u) - 1).size));
                        break;
                    }
                    case F::PqVersion: {
                        if (!obj.u) throw PqFault{"System.NullReferenceException"};
                        push(PqVal::i32(pq_state_.queues.at(static_cast<size_t>(obj.u) - 1).version));
                        break;
                    }
                    case F::PqUnorderedItems: {
                        if (!obj.u) throw PqFault{"System.NullReferenceException"};
                        const uint32_t uid = pq_state_.queues.at(static_cast<size_t>(obj.u) - 1).unordered_id;
                        PqVal v; v.k = uid ? PqVal::K::Unordered : PqVal::K::Null; v.u = uid;
                        push(v); break;
                    }
                    case F::UnorderedQueue: {
                        if (!obj.u) throw PqFault{"System.NullReferenceException"};
                        PqVal v; v.k = PqVal::K::Queue;
                        v.u = pq_state_.unordered_views.at(static_cast<size_t>(obj.u) - 1).queue_id;
                        push(v); break;
                    }
                    case F::TupleItem1: {
                        const auto tup = (obj.k == PqVal::K::ByRefArrayElem || obj.k == PqVal::K::ByRefLocal ||
                                          obj.k == PqVal::K::ByRefArg) ? pq_read_byref(ctx, obj) : obj;
                        push(pq_cell_to_val(tup.pair.elem, elem_tag));
                        break;
                    }
                    case F::TupleItem2: {
                        const auto tup = (obj.k == PqVal::K::ByRefArrayElem || obj.k == PqVal::K::ByRefLocal ||
                                          obj.k == PqVal::K::ByRefArg) ? pq_read_byref(ctx, obj) : obj;
                        push(pq_cell_to_val(tup.pair.prio, prio_tag));
                        break;
                    }
                    case F::CoreComparisonDelegate: {
                        if (obj.k != PqVal::K::ComparisonComparer) ctx.loc.error(3, "invalid ComparisonComparer receiver");
                        push(PqVal::u32(obj.aux));
                        break;
                    }
                    case F::CoreRawArrayLength: {
                        if (obj.k != PqVal::K::NodeArray || !obj.u) throw PqFault{"System.NullReferenceException"};
                        push(PqVal::u32(static_cast<uint32_t>(pq_state_.arrays.at(static_cast<size_t>(obj.u) - 1).items.size())));
                        break;
                    }
                    case F::CoreMtComponentSize:
                        push(PqVal::u32(obj.aux2)); break;
                    case F::CoreMtBaseSize:
                        push(PqVal::u32(obj.aux)); break;
                    case F::CoreMtFlags:
                        push(PqVal::u32(static_cast<uint32_t>(obj.u))); break;
                    case F::CoreTypeHandleAddr: {
                        // obj is ByRefLocal pointing to TypeHandleVal (whose .u is token_tag)
                        const auto th = (obj.k == PqVal::K::ByRefLocal || obj.k == PqVal::K::ByRefArg)
                            ? pq_read_byref(ctx, obj) : obj;
                        const uint32_t tag = static_cast<uint32_t>(th.u);
                        const bool is_vt = (tag == 1) ? !pq_is_reference(elem_tag)
                                         : (tag == 2) ? !pq_is_reference(prio_tag)
                                         : (tag == 7);
                        // In TypeHandle::get_IsTypeDesc, checks (m_asTAddr & 2) != 0 -> keep bit 1 = 0!
                        // In MethodTable::get_IsValueType, checks (Flags & 786432) == 262144!
                        PqVal mt;
                        mt.k = PqVal::K::MethodTablePtr;
                        mt.u = is_vt ? 262144ull : 0ull; // bit 1 is 0 AND Flags has value-type bit if is_vt!
                        mt.aux = 0; mt.aux2 = 0;
                        push(mt);
                        break;
                    }
                    default:
                        ctx.loc.error(3, "unsupported PriorityQueue ldfld");
                    }
                    ++pc; break;
                }
                case 0x7c: { // ldflda
                    const auto obj = pop();
                    const auto fid = body.fields.at(pc);
                    using F = LinkedPriorityQueue::FieldId;
                    if (fid == F::PqNodes) {
                        if (!obj.u) throw PqFault{"System.NullReferenceException"};
                        PqVal ref; ref.k = PqVal::K::ByRefQueueField; ref.u = obj.u;
                        ref.aux = static_cast<uint32_t>(F::PqNodes);
                        push(ref);
                    } else if (fid == F::CoreRawArrayData) {
                        if (obj.k != PqVal::K::NodeArray || !obj.u) throw PqFault{"System.NullReferenceException"};
                        PqVal ref; ref.k = PqVal::K::ByRefArrayElem; ref.u = obj.u; ref.aux = 0;
                        push(ref);
                    } else {
                        ctx.loc.error(3, "unsupported PriorityQueue ldflda");
                    }
                    ++pc; break;
                }
                case 0x7d: { // stfld
                    const auto val = pop();
                    const auto obj = pop();
                    const auto fid = body.fields.at(pc);
                    using F = LinkedPriorityQueue::FieldId;
                    switch (fid) {
                    case F::PqNodes:
                        if (!obj.u) throw PqFault{"System.NullReferenceException"};
                        pq_state_.queues.at(static_cast<size_t>(obj.u) - 1).nodes_id = static_cast<uint32_t>(val.u);
                        break;
                    case F::PqComparer:
                        if (!obj.u) throw PqFault{"System.NullReferenceException"};
                        pq_state_.queues.at(static_cast<size_t>(obj.u) - 1).comparer = pq_val_to_comparer_cell(val);
                        break;
                    case F::PqSize:
                        if (!obj.u) throw PqFault{"System.NullReferenceException"};
                        pq_state_.queues.at(static_cast<size_t>(obj.u) - 1).size = val.as_i32();
                        break;
                    case F::PqVersion:
                        if (!obj.u) throw PqFault{"System.NullReferenceException"};
                        pq_state_.queues.at(static_cast<size_t>(obj.u) - 1).version = val.as_i32();
                        break;
                    case F::PqUnorderedItems:
                        if (!obj.u) throw PqFault{"System.NullReferenceException"};
                        pq_state_.queues.at(static_cast<size_t>(obj.u) - 1).unordered_id = static_cast<uint32_t>(val.u);
                        break;
                    case F::UnorderedQueue:
                        if (!obj.u) throw PqFault{"System.NullReferenceException"};
                        pq_state_.unordered_views.at(static_cast<size_t>(obj.u) - 1).queue_id = static_cast<uint32_t>(val.u);
                        break;
                    case F::TupleItem1: {
                        // obj is ByRefLocal / ByRefArg (ValueTuple..ctor this)
                        auto tup = pq_read_byref(ctx, obj);
                        tup.k = PqVal::K::NodeTuple;
                        tup.pair.elem = pq_val_to_cell(val, elem_tag);
                        pq_write_byref(ctx, obj, tup);
                        break;
                    }
                    case F::TupleItem2: {
                        auto tup = pq_read_byref(ctx, obj);
                        tup.k = PqVal::K::NodeTuple;
                        tup.pair.prio = pq_val_to_cell(val, prio_tag);
                        pq_write_byref(ctx, obj, tup);
                        break;
                    }
                    default:
                        ctx.loc.error(3, "unsupported PriorityQueue stfld");
                    }
                    ++pc; break;
                }
                case 0x7e: { // ldsfld
                    const auto fid = body.fields.at(pc);
                    using F = LinkedPriorityQueue::FieldId;
                    switch (fid) {
                    case F::SrUsingResourceKeys:
                        ensure_col_sr_cctor(ins);
                        push(PqVal::i32(pq_state_.collections_sr_using_keys ? 1 : 0));
                        break;
                    case F::SrResourceManager: {
                        PqVal v;
                        v.k = pq_state_.collections_sr_rm ? PqVal::K::ResourceMgr : PqVal::K::Null;
                        v.u = pq_state_.collections_sr_rm;
                        push(v); break;
                    }
                    case F::CoreSrUsingResourceKeys:
                        push(PqVal::i32(pq_state_.core_sr_using_keys ? 1 : 0));
                        break;
                    case F::CoreEmptyArrayValue: {
                        const uint32_t id = pq_state_.empty_array(elem_tag, prio_tag);
                        if (!id) ctx.loc.error(7, "PriorityQueue empty array limit");
                        PqVal v; v.k = PqVal::K::NodeArray; v.u = id;
                        push(v); break;
                    }
                    case F::CoreComparerDefault: {
                        PqVal v; v.k = PqVal::K::DefaultComparer; v.u = static_cast<uint64_t>(prio_tag);
                        push(v); break;
                    }
                    default:
                        ctx.loc.error(3, "unsupported PriorityQueue ldsfld");
                    }
                    ++pc; break;
                }
                case 0x80: { // stsfld
                    const auto val = pop();
                    const auto fid = body.fields.at(pc);
                    using F = LinkedPriorityQueue::FieldId;
                    if (fid == F::SrUsingResourceKeys) pq_state_.collections_sr_using_keys = val.truthy();
                    else if (fid == F::SrResourceManager) pq_state_.collections_sr_rm = static_cast<uint32_t>(val.u);
                    else if (fid == F::CoreSrUsingResourceKeys) pq_state_.core_sr_using_keys = val.truthy();
                    else ctx.loc.error(3, "unsupported PriorityQueue stsfld");
                    ++pc; break;
                }
                case 0x7a: { // throw
                    const auto ex = pop();
                    if (ex.k != PqVal::K::ExceptionObj) throw PqFault{"System.NullReferenceException"};
#ifdef NOVACLR_BCL_AUDIT
                    emit_edge(ins, 0u, my_img, *body.method, "throw");
#endif
                    throw PqFault{ex.ex_reason, ex.ex_msg, ex.ex_param, ex.ex_has_actual, ex.ex_actual_i32, 0};
                }
                case 0x28: case 0x6f: case 0x73: { // call, callvirt, newobj
                    const auto& ct = body.calls.at(pc);
                    std::vector<PqVal> call_args(ct.arg_count);
                    for (uint32_t k = ct.arg_count; k > 0; --k) call_args[k - 1] = pop();

                    if (ins.op == 0x73) {
                        if (ct.service != LinkedPriorityQueue::ServiceId::None) {
                            push(invoke_service(ins, ct, call_args));
                        } else if (ct.target_img == LinkedPriorityQueue::Img::Core) {
                            // ValueTuple<TElement, TPriority>..ctor
                            PqVal tup_slot; tup_slot.k = PqVal::K::NodeTuple; tup_slot.pair = {};
                            // Allocate temporary slot in f.locals? Better: pass ByRefArg of a temp frame slot
                            // Store in a local vector on our stack: push tup_slot as a temp, pass ByRef?
                            // Simplest: push a temporary PqVal into a 1-element synthetic slot on f.locals?
                            // No — even cleaner: extend f.locals temporarily and pop_back after call!
                            const uint32_t temp_idx = static_cast<uint32_t>(f.locals.size());
                            f.locals.push_back(tup_slot);
                            struct TempPop { std::vector<PqVal>& ls; ~TempPop() { ls.pop_back(); } } tp{f.locals};
                            PqVal ref; ref.k = PqVal::K::ByRefLocal; ref.u = temp_idx; ref.aux = my_frame_idx;
                            call_args.insert(call_args.begin(), ref);
                            (void)call_il(ins, ins.operand, ct.target_img, ct.target_token, std::move(call_args));
                            push(f.locals[temp_idx]);
                        } else {
                            // UnorderedItemsCollection..ctor(PriorityQueue)
                            const uint32_t uid = pq_state_.alloc_unordered(0);
                            if (!uid) ctx.loc.error(7, "PriorityQueue unordered view limit");
                            PqVal view; view.k = PqVal::K::Unordered; view.u = uid;
                            call_args.insert(call_args.begin(), view);
                            (void)call_il(ins, ins.operand, ct.target_img, ct.target_token, std::move(call_args));
                            push(view);
                        }
                        ++pc; break;
                    }

                    // Non-newobj call / callvirt
                    if (ct.is_default_comparer) {
                        // Comparer<TPriority>.Default.Compare(x, y) -> GenericComparer<TPriority>.Compare
                        if (ins.op == 0x6f && !call_args.at(0).truthy()) throw PqFault{"System.NullReferenceException"};
                        auto res = call_il(ins, ins.operand, LinkedPriorityQueue::Img::Core,
                                           g.core_generic_comparer_compare, std::move(call_args));
                        push(std::move(res));
                        ++pc; break;
                    }
                    if (ct.is_virtual_comparer) {
                        // IComparer<TPriority>::Compare(x, y)
                        const auto& recv = call_args.at(0);
                        if (!recv.truthy()) throw PqFault{"System.NullReferenceException"};
                        if (recv.k == PqVal::K::DefaultComparer) {
                            auto res = call_il(ins, ins.operand, LinkedPriorityQueue::Img::Core,
                                               g.core_generic_comparer_compare, std::move(call_args));
                            push(std::move(res));
                        } else if (recv.k == PqVal::K::ComparisonComparer) {
                            auto res = call_il(ins, ins.operand, LinkedPriorityQueue::Img::Core,
                                               g.core_comparison_comparer_compare, std::move(call_args));
                            push(std::move(res));
                        } else if (recv.k == PqVal::K::StringComparer) {
#ifdef NOVACLR_BCL_AUDIT
                            const auto& svc_m = pq_method_of(g, LinkedPriorityQueue::Img::Core, g.core_icomparer_compare);
                            emit_edge(ins, ins.operand, pq_image_of(g, LinkedPriorityQueue::Img::Core), svc_m, "service");
#endif
                            const uint32_t mode = (static_cast<uint32_t>(recv.u) & 7u) - 1u;
                            push(PqVal::i32(pq_string_compare(static_cast<uint32_t>(call_args.at(1).u),
                                                              static_cast<uint32_t>(call_args.at(2).u), mode)));
                        } else if (recv.k == PqVal::K::Object) {
                            // User class implementing IComparer<TPriority>
                            const uint32_t obj_id = static_cast<uint32_t>(recv.u);
                            const auto slots = plan_.overrides.find(ctx.call_token);
                            if (slots == plan_.overrides.end()) ctx.loc.error(3, "missing PriorityQueue comparer override map");
                            const auto found = slots->second.find(storage_.type(obj_id));
                            if (found == slots->second.end()) ctx.loc.error(3, "invalid PriorityQueue comparer receiver");
#ifdef NOVACLR_BCL_AUDIT
                            const auto& svc_m = pq_method_of(g, LinkedPriorityQueue::Img::Core, g.core_icomparer_compare);
                            emit_edge(ins, ins.operand, pq_image_of(g, LinkedPriorityQueue::Img::Core), svc_m, "service");
#endif
                            const SequenceServiceSite svc{&my_img, body.method, &ins};
                            const std::vector<Value> cb_args{
                                Value{obj_id, Kind::Object},
                                pq_val_to_vm(call_args.at(1), prio_tag),
                                pq_val_to_vm(call_args.at(2), prio_tag)
                            };
                            try {
                                const auto res = sequence_callback(found->second, cb_args, ctx.loc, &svc);
                                push(PqVal::i32(res.integer()));
                            } catch (const Raised& r) {
                                PqFault flt;
                                flt.reason = r.error.reason ? r.error.reason : "System.Exception";
                                flt.existing_raised_id = r.id;
                                throw flt;
                            }
                        } else {
                            ctx.loc.error(3, "unsupported PriorityQueue IComparer receiver");
                        }
                        ++pc; break;
                    }
                    if (ct.is_constrained_compare_to) {
                        const uint32_t cmp_tok = g.core_compare_to[static_cast<size_t>(prio_tag)];
                        if (!cmp_tok) ctx.loc.error(3, "missing CompareTo for priority type");
                        if (pq_is_reference(prio_tag)) {
                            // Constrained call on reference type dereferences the ByRefArg receiver!
                            call_args[0] = pq_read_byref(ctx, call_args[0]);
                            if (!call_args[0].truthy()) throw PqFault{"System.NullReferenceException"};
                        }
                        auto res = call_il(ins, ins.operand, LinkedPriorityQueue::Img::Core, cmp_tok, std::move(call_args));
                        push(std::move(res));
                        ++pc; break;
                    }
                    if (ct.is_constrained_is_negative) {
                        auto res = call_il(ins, ins.operand, LinkedPriorityQueue::Img::Core,
                                           g.core_int32_is_negative, std::move(call_args));
                        push(std::move(res));
                        ++pc; break;
                    }
                    if (ct.is_type_is_value_type_impl) {
                        if (!call_args.at(0).truthy()) throw PqFault{"System.NullReferenceException"};
                        auto res = call_il(ins, ins.operand, LinkedPriorityQueue::Img::Core,
                                           g.core_runtime_type_is_value_type_impl, std::move(call_args));
                        push(std::move(res));
                        ++pc; break;
                    }
                    if (ct.service != LinkedPriorityQueue::ServiceId::None) {
                        auto res = invoke_service(ins, ct, call_args);
                        if (ct.has_return) push(std::move(res));
                        ++pc; break;
                    }
                    if (ins.op == 0x6f && ct.is_instance && !call_args.at(0).truthy())
                        throw PqFault{"System.NullReferenceException"};
                    auto res = call_il(ins, ins.operand, ct.target_img, ct.target_token, std::move(call_args));
                    if (ct.has_return) push(std::move(res));
                    ++pc; break;
                }
                default:
                    ctx.loc.error(3, "unsupported PriorityQueue runtime opcode");
                }
            } catch (const PqFault& fault) {
                bool caught = false;
                for (const auto& eh : body.handlers) {
                    if (pc >= eh.try_begin && pc < eh.try_end && eh.kind == 0 &&
                        exception_assignable(eh.catch_type, fault.reason)) {
                        f.stack.clear();
                        PqVal ex;
                        ex.k = PqVal::K::ExceptionObj;
                        ex.ex_reason = fault.reason;
                        ex.ex_msg = fault.msg;
                        ex.ex_param = fault.param;
                        ex.ex_has_actual = fault.has_actual;
                        ex.ex_actual_i32 = fault.actual_i32;
                        push(std::move(ex));
                        pc = eh.handler_begin;
                        caught = true;
                        break;
                    }
                }
                if (!caught) throw;
            }
        }
        ctx.loc.error(3, "PriorityQueue method fell through");
    }

    Value priority_queue_call(Frame& frame, const Instruction& ins, Location site,
                              const Call& bound, Value receiver, const std::vector<Value>& args) {
        const auto* info = plan_.dependencies
            ? plan_.dependencies->priority_queue_site(*plan_.image, ins.operand) : nullptr;
        if (!info || !info->graph || bound.method != ins.operand || bound.id != info->id ||
            bound.owner != info->owner || ins.constraint || ins.tail)
            site.error(3, "invalid PriorityQueue call site");
        const auto& g = *info->graph;
        const auto* entry_body = g.find_body(LinkedPriorityQueue::Img::Collections, info->entry_method);
        if (!entry_body) site.error(3, "missing PriorityQueue entry body");

        PqRunCtx ctx{g, *info, frame, ins, site, ins.operand, {}, {}};
        std::vector<PqVal> call_args;
        uint32_t new_qid = 0;

        const auto convert_cmp_arg = [&](const Value& v) -> PqVal {
            if (!v.bits) return PqVal{};
            if (v.kind == Kind::IntComparer) {
                if (v.bits & 0x80000000u) {
                    PqVal c; c.k = PqVal::K::ComparisonComparer;
                    c.u = v.bits; c.aux = v.index; c.aux2 = v.high;
                    return c;
                }
                PqVal c; c.k = PqVal::K::DefaultComparer; c.u = static_cast<uint64_t>(info->prio);
                return c;
            }
            if (v.kind == Kind::StringComparer) {
                PqVal c; c.k = PqVal::K::StringComparer; c.u = v.bits;
                return c;
            }
            if (v.kind == Kind::Object) {
                return PqVal::obj(v.bits);
            }
            site.error(3, "invalid PriorityQueue comparer argument");
        };

        if (info->is_ctor) {
            new_qid = pq_state_.alloc_queue(info->elem, info->prio);
            if (!new_qid) site.error(7, "PriorityQueue instance limit");
            PqVal self; self.k = PqVal::K::Queue; self.u = new_qid;
            call_args.push_back(self);
            if (info->op == PqOp::CtorCap) {
                call_args.push_back(PqVal::i32(args.at(0).integer()));
            } else if (info->op == PqOp::CtorCmp) {
                call_args.push_back(convert_cmp_arg(args.at(0)));
            } else if (info->op == PqOp::CtorCapCmp) {
                call_args.push_back(PqVal::i32(args.at(0).integer()));
                call_args.push_back(convert_cmp_arg(args.at(1)));
            }
        } else {
            site.nonnull(receiver);
            if (info->op == PqOp::UnorderedGetCount) {
                if (!(receiver.bits & 0x80000000u)) site.error(3, "invalid PriorityQueue unordered view handle");
                PqVal self; self.k = PqVal::K::Unordered; self.u = receiver.bits & 0x7fffffffu;
                call_args.push_back(self);
            } else {
                if (receiver.bits & 0x80000000u) site.error(3, "invalid PriorityQueue handle");
                PqVal self; self.k = PqVal::K::Queue; self.u = receiver.bits;
                call_args.push_back(self);
                if (info->op == PqOp::Enqueue) {
                    call_args.push_back(pq_vm_to_val(args.at(0), info->elem));
                    call_args.push_back(pq_vm_to_val(args.at(1), info->prio));
                } else if (info->op == PqOp::DequeueEnqueue || info->op == PqOp::EnqueueDequeue) {
                    call_args.push_back(pq_vm_to_val(args.at(0), info->elem));
                    call_args.push_back(pq_vm_to_val(args.at(1), info->prio));
                } else if (info->op == PqOp::TryDequeue || info->op == PqOp::TryPeek) {
                    PqVal r0; r0.k = PqVal::K::ByRefOutSlot; r0.u = 0;
                    PqVal r1; r1.k = PqVal::K::ByRefOutSlot; r1.u = 1;
                    call_args.push_back(r0);
                    call_args.push_back(r1);
                } else if (info->op == PqOp::EnsureCapacity) {
                    call_args.push_back(PqVal::i32(args.at(0).integer()));
                }
            }
        }

        PqVal result;
#ifdef NOVACLR_BCL_AUDIT
        linked_event(frame, ins, g.collections->image, *entry_body->method, "enter");
#endif
        try {
            result = pq_run_body(ctx, *entry_body, std::move(call_args));
        } catch (const PqFault& fault) {
#ifdef NOVACLR_BCL_AUDIT
            linked_event(frame, ins, g.collections->image, *entry_body->method, "unwind");
#endif
            if (fault.existing_raised_id) {
                const char* reason = exception_reason(fault.reason);
                if (!reason) reason = "System.Exception";
                throw Raised{{6, site.token, site.il, reason, site.image}, fault.existing_raised_id};
            }
            const char* reason = exception_reason(fault.reason);
            if (!reason) reason = "System.Exception";
            const auto id = exception_id(reason, site);
            auto& record = exception_types_.at(id - 1);
            record.parameter = fault.param;
            record.original = fault.msg;
            uint32_t suffix = 0;
            if (fault.has_actual) {
                record.actual = Value{storage_.box(fault.actual_i32, Kind::I32), Kind::Object};
                suffix = integer_text(strings_, static_cast<uint32_t>(fault.actual_i32));
            }
            record.message = exception_text(strings_, reason, fault.msg, fault.param, suffix);
            throw Raised{{6, site.token, site.il, reason, site.image}, id};
        } catch (...) {
#ifdef NOVACLR_BCL_AUDIT
            linked_event(frame, ins, g.collections->image, *entry_body->method, "unwind");
#endif
            throw;
        }
#ifdef NOVACLR_BCL_AUDIT
        linked_event(frame, ins, g.collections->image, *entry_body->method, "return");
        priority_trace(entry_body->method->type.c_str(), entry_body->method->name.c_str(),
                       frame.function->method->token, ins.il, 0x20000u, entry_body->method->token);
#endif

        if (info->is_ctor) {
            return Value{new_qid, Kind::LinkedPriorityQueue};
        }
        if (info->has_out_params) {
            write(args.at(0), pq_val_to_vm(ctx.out_slots[0], info->elem), site);
            write(args.at(1), pq_val_to_vm(ctx.out_slots[1], info->prio), site);
            return Value::number(result.as_i32() != 0 ? 1 : 0);
        }
        switch (info->op) {
        case PqOp::GetCount:
        case PqOp::GetCapacity:
        case PqOp::EnsureCapacity:
        case PqOp::UnorderedGetCount:
            return Value::number(result.as_i32());
        case PqOp::Peek:
        case PqOp::Dequeue:
        case PqOp::DequeueEnqueue:
        case PqOp::EnqueueDequeue:
            return pq_val_to_vm(result, info->elem);
        case PqOp::GetUnorderedItems:
            return Value{0x80000000u | static_cast<uint32_t>(result.u), Kind::LinkedPriorityQueue};
        case PqOp::GetComparer: {
            if (result.k == PqVal::K::DefaultComparer) {
                const uint8_t cli = pq_cli_from_tag(info->prio);
                if (cli >= 4 && cli <= 11) {
                    const auto base = integer_order_type(cli);
                    return Value{base.token + 1u, Kind::IntComparer};
                }
                return Value{1u, Kind::IntComparer};
            }
            if (result.k == PqVal::K::ComparisonComparer) {
                Value r{static_cast<uint32_t>(result.u), Kind::IntComparer, result.aux};
                r.high = result.aux2;
                return r;
            }
            if (result.k == PqVal::K::StringComparer) {
                return Value{static_cast<uint32_t>(result.u), Kind::StringComparer};
            }
            if (result.k == PqVal::K::Object) {
                return Value{static_cast<uint32_t>(result.u), Kind::Object};
            }
            return Value{0, Kind::Null};
        }
        default:
            return {};
        }
    }
