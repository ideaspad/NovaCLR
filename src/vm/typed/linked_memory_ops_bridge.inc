// Included inside Interpreter in execute.cpp. Connects Memory<T>, ReadOnlyMemory<T>,
// MemoryExtensions.AsMemory/CopyTo, and Span<object> to verified CoreLib IL graphs.
    static bool is_memory_kind(Kind kind) {
        return kind == Kind::Memory || kind == Kind::ReadOnlyMemory ||
               kind == Kind::ByteMemory || kind == Kind::ReadOnlyByteMemory ||
               kind == Kind::CharMemory || kind == Kind::ReadOnlyCharMemory ||
               kind == Kind::ObjectMemory || kind == Kind::ReadOnlyObjectMemory;
    }

    static uint8_t memory_element_tag(Kind kind) {
        if (kind == Kind::CharMemory || kind == Kind::ReadOnlyCharMemory) return 3;
        if (kind == Kind::ByteMemory || kind == Kind::ReadOnlyByteMemory) return 5;
        if (kind == Kind::Memory || kind == Kind::ReadOnlyMemory) return 8;
        if (kind == Kind::ObjectMemory || kind == Kind::ReadOnlyObjectMemory) return 0x1c;
        return 0;
    }

    static bool memory_is_readonly(Kind kind) {
        return kind == Kind::ReadOnlyMemory || kind == Kind::ReadOnlyByteMemory ||
               kind == Kind::ReadOnlyCharMemory || kind == Kind::ReadOnlyObjectMemory;
    }

    uint32_t backing_domain(const Value& val, uint8_t tag) const {
        if (!val.bits) return 0;
        if (tag == 5) return 1; // byte[]
        if (tag == 3) return val.high ? 3u : 2u; // 3=string, 2=char[]
        if (tag == 0x1c) return (val.kind == Kind::StringArray || val.high) ? 4u : 0u; // 4=string[], 0=object[]
        return 0; // int[] / MemoryManager
    }

    uint32_t backing_id(const Value& val, uint8_t tag) const {
        if (!val.bits) return 0;
        if (tag == 3 && val.high) return val.high; // canonical string id
        return val.bits;
    }

    uint32_t identity_hash_for(uint64_t key, uint8_t element) const {
        const auto domain = static_cast<uint32_t>(key >> 32);
        const auto kind = domain == 1 ? Kind::ByteArray : domain == 2 ? Kind::CharArray :
                          domain == 3 ? Kind::String : domain == 4 ? Kind::StringArray :
                          element == 8 ? Kind::Array : Kind::ObjectArray;
        const auto hash = hash_code_identity({static_cast<uint32_t>(key), kind});
        return hash ? hash : 1u;
    }

    void fill_memory_backing(const Value& val, uint8_t tag, bool is_span, LinkedMemoryOps::Backing& out,
                             Value& managed_out, Location site) {
        out = {};
        if (!val.bits) return;
        out.start = val.index;
        out.count = val.count;
        if (!is_span && managed_memory(val)) {
            out.id = val.bits;
            out.domain = 0;
            out.is_manager = true;
            out.exact_array = false;
            out.manager_span = [this, val, &managed_out, site]() {
                managed_out = manager_override(val.bits, "GetSpan", {}, site);
                return managed_out.count;
            };
            return;
        }
        if (tag == 3 && (val.kind == Kind::String || val.high)) {
            const uint32_t sid = val.kind == Kind::String ? val.bits : val.high;
            out.id = sid;
            out.domain = 3;
            out.is_string = true;
            out.exact_array = false;
            out.length = static_cast<uint32_t>(strings_.text(sid).size());
            return;
        }
        if (tag == 3) {
            out.id = val.bits;
            out.domain = 2;
            out.length = chars_.size(val.bits);
            return;
        }
        if (tag == 5) {
            out.id = val.bits;
            out.domain = 1;
            out.length = bytes_.size(val.bits);
            return;
        }
        if (tag == 8) {
            out.id = val.bits;
            out.domain = 0;
            out.length = static_cast<uint32_t>(storage_.length(val.bits));
            return;
        }
        // Object element (0x1c): either exact object[], covariant string[], or typed Derived[]
        if (val.kind == Kind::StringArray || (!is_span && val.high) || (is_span && val.high)) {
            out.id = val.bits;
            out.domain = 4;
            out.exact_array = false;
            out.length = static_cast<uint32_t>(strings_.array_length(val.bits));
            return;
        }
        out.id = val.bits;
        out.domain = 0;
        out.exact_array = storage_.type(val.bits) == 0;
        out.length = static_cast<uint32_t>(storage_.length(val.bits));
    }

    void memory_ops_call(Frame& frame, const Instruction& ins, Location site, const Call& bound,
                         Value receiver, const std::vector<Value>& args) {
        const auto* graph = plan_.dependencies
            ? plan_.dependencies->memory_ops(*plan_.image, bound.method, bound.id) : nullptr;
        using Op = MemoryOpsRequest::Operation;
        if (!graph || args.size() != bound.signature.parameters.size())
            site.error(3, "invalid linked memory ops site");
        const auto& req = graph->request();
        const auto op = req.operation;
        if (ins.op != 0x28 && !(ins.op == 0x73 && req.constructs()) &&
            !(ins.op == 0x6f && req.constrained))
            site.error(3, "invalid linked memory ops opcode");

        LinkedMemoryOps::Context ctx{};
        if (req.uses_hash()) {
            if (!state_.arrays || !graph->seed_field() || !graph->hash_owner())
                site.error(3, "missing memory hash static scope");
            // HashCode.Combine and Memory<T>.GetHashCode share the same CoreLib static.
            auto& fields = state_.arrays->framework().wide_fields(graph->image(), graph->hash_owner());
            const auto field = graph->seed_field();
            ctx.load_hash_seed = [&fields, field](uint32_t& seed) {
                const auto found = fields.values.find(field);
                if (found == fields.values.end()) return false;
                seed = found->second[0];
                return true;
            };
            ctx.store_hash_seed = [&fields, field](uint32_t seed) {
                fields.values[field] = {seed, 0u, 0u, 0u};
            };
            ctx.random_seed = [site]() -> uint32_t {
                try {
                    return std::random_device{}();
                } catch (const std::exception&) {
                    site.error(5, "HashCode entropy source unavailable");
                }
            };
        }
        Value src_val{}, dst_val{}, src_mgr_span{}, dst_mgr_span{};
        uint32_t alloc_arr = 0;

        const bool takes_recv_slot = bound.signature.instance && !req.constructs();
        if (takes_recv_slot) {
            if (receiver.kind != address_kind(bound.owner.kind) || !receiver.frame ||
                receiver.bits != 1 || receiver.field || receiver.stack_backed || receiver.list_span)
                site.error(3, "invalid memory ops receiver");
            src_val = slot(receiver, site);
            if (src_val.kind != bound.owner.kind) site.error(3, "invalid memory ops receiver kind");
        }

        if (req.string_extension()) {
            src_val = args.at(0);
            if (src_val.bits && src_val.kind != Kind::String) site.error(3, "invalid string memory arg");
            fill_memory_backing(src_val, 3, false, ctx.source, src_mgr_span, site);
            if (args.size() > 1) ctx.arg0 = args[1].bits;
            if (op == Op::ExtAsMemoryStringRange) ctx.arg1 = args[1].high;
            else if (args.size() > 2) ctx.arg1 = args[2].bits;
        } else if (req.array_extension()) {
            src_val = args.at(0);
            fill_memory_backing(src_val, req.element, false, ctx.source, src_mgr_span, site);
            if (args.size() > 1) ctx.arg0 = args[1].bits;
            if (op == Op::ExtAsMemoryArrayRange) ctx.arg1 = args[1].high;
            else if (args.size() > 2) ctx.arg1 = args[2].bits;
        } else if (op == Op::ExtCopyToMemory) {
            src_val = args.at(0);
            dst_val = args.at(1);
            fill_memory_backing(src_val, req.element, false, ctx.source, src_mgr_span, site);
            fill_memory_backing(dst_val, req.element, false, ctx.destination, dst_mgr_span, site);
        } else if (req.object_span()) {
            if (op == Op::ObjectSpanCtor || op == Op::ObjectSpanImplicitArray) {
                src_val = args.at(0);
                fill_memory_backing(src_val, 0x1c, true, ctx.source, src_mgr_span, site);
                if (req.arity == 3) {
                    ctx.arg0 = args[1].bits;
                    ctx.arg1 = args[2].bits;
                }
            } else if (op == Op::ObjectSpanToReadOnly) {
                src_val = args.at(0);
                fill_memory_backing(src_val, 0x1c, true, ctx.source, src_mgr_span, site);
            } else if (op != Op::ObjectSpanEmpty) {
                fill_memory_backing(src_val, 0x1c, true, ctx.source, src_mgr_span, site);
                if (op == Op::ObjectSpanItem || op == Op::ObjectSpanSlice) {
                    ctx.arg0 = args[0].bits;
                    if (req.arity == 2) ctx.arg1 = args[1].bits;
                } else if (op == Op::ObjectSpanCopyTo || op == Op::ObjectSpanTryCopyTo) {
                    dst_val = args.at(0);
                    fill_memory_backing(dst_val, 0x1c, true, ctx.destination, dst_mgr_span, site);
                }
            }
        } else {
            if (op == Op::MemoryCtor || op == Op::MemoryArray) {
                src_val = args.at(0);
                fill_memory_backing(src_val, req.element, false, ctx.source, src_mgr_span, site);
                if (req.arity == 3) {
                    ctx.arg0 = args[1].bits;
                    ctx.arg1 = args[2].bits;
                }
            } else if (op == Op::MemoryReadOnly) {
                src_val = args.at(0);
                fill_memory_backing(src_val, req.element, false, ctx.source, src_mgr_span, site);
            } else if (op != Op::MemoryEmpty) {
                fill_memory_backing(src_val, req.element, false, ctx.source, src_mgr_span, site);
                if (op == Op::MemorySlice) {
                    ctx.arg0 = args[0].bits;
                    if (req.arity == 2) ctx.arg1 = args[1].bits;
                } else if (op == Op::MemoryCopyTo || op == Op::MemoryTryCopyTo || op == Op::MemoryEquals) {
                    dst_val = args.at(0);
                    fill_memory_backing(dst_val, req.element, false, ctx.destination, dst_mgr_span, site);
                } else if (op == Op::MemoryEqualsObject) {
                    const auto obj = args.at(0);
                    if (obj.bits && obj.kind == Kind::Object) {
                        const auto it = boxed_memories_.find(obj.bits);
                        if (it != boxed_memories_.end()) {
                            const auto& bm = it->second;
                            const uint8_t btag = memory_element_tag(bm.kind);
                            ctx.boxed.valid = btag != 0;
                            ctx.boxed.readonly = memory_is_readonly(bm.kind);
                            ctx.boxed.element = btag;
                            ctx.boxed.id = backing_id(bm, btag);
                            ctx.boxed.domain = backing_domain(bm, btag);
                            ctx.boxed.start = bm.index;
                            ctx.boxed.count = bm.count;
                        }
                    }
                }
            }
        }

        // Keep backing arrays alive across any reentrant MemoryManager.GetSpan calls.
        struct RestoreCopyRoots {
            std::vector<uint32_t>& roots;
            size_t size;
            ~RestoreCopyRoots() { roots.resize(size); }
        } restore_roots{manager_copy_roots_, manager_copy_roots_.size()};
        if (src_val.bits && !ctx.source.is_string && ctx.source.domain == 0)
            manager_copy_roots_.push_back(src_val.bits);
        if (dst_val.bits && !ctx.destination.is_string && ctx.destination.domain == 0)
            manager_copy_roots_.push_back(dst_val.bits);

        ctx.identity_hash = [this, &req](uint64_t key) { return identity_hash_for(key, req.element); };

        ctx.allocate_array = [this, &req, &alloc_arr](uint32_t len) -> uint32_t {
            const int32_t n = static_cast<int32_t>(len);
            if (req.element == 5) alloc_arr = bytes_.create(n);
            else if (req.element == 3) alloc_arr = chars_.create(n);
            else if (req.element == 8) alloc_arr = storage_.array(n);
            else alloc_arr = storage_.object_array(n);
            return alloc_arr;
        };

        ctx.empty_array = [this, &req, &alloc_arr, site](const LinkedArrayEmpty& factory) -> uint32_t {
            const auto arr = run_array_factory(factory, site);
            if (!arr.bits || arr.kind != req.array_kind()) site.error(3, "invalid empty array");
            alloc_arr = arr.bits;
            return alloc_arr;
        };

        ctx.borrow_scalar = [this, &req, &ctx, &src_mgr_span, &dst_mgr_span, &alloc_arr, site](
            uint32_t slot_id, uint32_t off, uint32_t len, bool writable) -> LinkedMemoryOps::Region {
            LinkedMemoryOps::Region reg{};
            const uint32_t w = req.width();
            reg.length = len;
            Value view{};
            if (slot_id == 2) {
                view = {alloc_arr, req.span_type(false).kind, off, 0, false, len};
            } else {
                const auto& bk = slot_id == 0 ? ctx.source : ctx.destination;
                if (bk.is_manager) {
                    const auto& ms = slot_id == 0 ? src_mgr_span : dst_mgr_span;
                    view = slice(ms, off, len, site);
                } else if (bk.is_string) {
                    view = {chars_.from_string(bk.id), Kind::ReadOnlyCharSpan, off, 0, true, len};
                } else {
                    view = {bk.id, req.span_type(!writable).kind, off, 0, !writable, len};
                }
            }
            reg.storage = view.bits | (uint64_t{view.stack_backed} << 32);
            reg.offset = view.stack_backed ? view.index : uint64_t{view.index} * w;
            if (req.element == 8 || req.element == 5) {
                auto bv = borrowed_view(view, site);
                reg.read = [bv](uint32_t i) { return static_cast<uint32_t>(bv.get(i)); };
                if (writable) {
                    reg.write = [bv](uint32_t i, uint64_t raw) {
                        bv.set(i, interp::signed_bits(static_cast<uint32_t>(raw)));
                    };
                }
            } else {
                // Char (tag == 3)
                const uint32_t stride = view.stack_backed ? 2u : 1u;
                if (!view.stack_backed) {
                    if (writable && view.bits) {
                        const auto total = chars_.size(view.bits);
                        if (view.index > total || view.count > total - view.index)
                            site.error(3, "invalid writable char span extent");
                    } else {
                        (void)chars_.view(view.bits, view.index, view.count, strings_);
                    }
                }
                reg.read = [this, view, stride](uint32_t i) -> uint64_t {
                    const auto at = view.index + i * stride;
                    return view.stack_backed ? blocks_.read(view.bits, at, 2) : chars_.read(view.bits, at, &strings_);
                };
                if (writable) {
                    reg.write = [this, view, stride](uint32_t i, uint64_t raw) {
                        const auto at = view.index + i * stride;
                        if (view.stack_backed) blocks_.write(view.bits, at, 2, raw);
                        else chars_.write(view.bits, at, static_cast<uint16_t>(raw));
                    };
                }
            }
            return reg;
        };

        ctx.copy_objects = [this, &ctx, &alloc_arr, site](uint32_t dst_slot, uint32_t dst_off,
                                                          uint32_t src_slot, uint32_t src_off, uint32_t count) {
            const uint32_t dst_id = dst_slot == 2 ? alloc_arr : (dst_slot == 0 ? ctx.source.id : ctx.destination.id);
            const auto& src_bk = src_slot == 0 ? ctx.source : ctx.destination;
            const uint32_t src_id = src_slot == 2 ? alloc_arr : src_bk.id;
            const bool src_is_str_arr = src_slot != 2 && src_bk.domain == 4;
            if (!dst_id || !src_id) site.error(3, "null object bulk move target");
            if (src_is_str_arr) {
                for (uint32_t i = 0; i < count; ++i) {
                    const uint32_t sid = strings_.element(src_id, static_cast<int32_t>(src_off + i));
                    storage_.set_object_element(dst_id, static_cast<int32_t>(dst_off + i),
                                                {sid, sid ? Kind::String : Kind::Null});
                }
            } else {
                storage_.copy_object_slots(dst_id, dst_off, src_id, src_off, count);
            }
        };

        if (frames_.size() >= depth_) site.error(7, "memory operation call depth");
        LinkedMemoryOps::Observer observer = nullptr;
#ifdef NOVACLR_BCL_AUDIT
        observer = [](const Image& img, const Method& caller, const Instruction& call_ins,
                      const Method& callee, const char* ev) {
            const auto* hash = img.sha256.data();
            priority_linked(hash, caller.token, call_ins.il, call_ins.operand, hash, callee.token,
                            callee.type.c_str(), callee.name.c_str(), ev);
        };
        auto original = ins;
        original.operand = bound.method;
        linked_event(frame, original, graph->image(), graph->target(), "enter");
        const auto leave = [&](bool failed) {
            const auto& m = graph->target();
            linked_event(frame, original, graph->image(), m, failed ? "unwind" : "return");
            priority_trace(m.type.c_str(), m.name.c_str(), frame.function->method->token,
                           ins.il, failed ? 0x20001u : 0x20000u, m.token);
        };
#endif
        try {
            const auto res = graph->run(ctx, remaining_, depth_ - static_cast<uint32_t>(frames_.size()), observer);
            if (req.returns_memory()) {
                const Kind out_kind = op == Op::MemoryCtor ? bound.owner.kind : bound.signature.result.kind;
                Value view{};
                view.kind = out_kind;
                view.index = res.start;
                view.count = res.length;
                if (res.backing) {
                    if (ctx.source.is_string) {
                        view.bits = chars_.from_string(res.backing);
                        view.high = res.backing;
                    } else if (ctx.source.domain == 4) {
                        view.bits = res.backing;
                        view.high = 1; // covariant string[] inside ReadOnlyMemory<object>
                    } else {
                        view.bits = res.backing;
                    }
                }
                if (op == Op::MemoryCtor && ins.op == 0x28) slot(receiver, site) = view;
                else frame.stack.push_back(view);
            } else if (op == Op::MemorySpan || op == Op::ObjectSpanCtor || op == Op::ObjectSpanImplicitArray ||
                       op == Op::ObjectSpanToReadOnly || op == Op::ObjectSpanEmpty || op == Op::ObjectSpanSlice) {
                const Kind out_kind = op == Op::ObjectSpanCtor ? bound.owner.kind : bound.signature.result.kind;
                Value view{};
                if (ctx.source.is_manager && op == Op::MemorySpan) {
                    view = slice(src_mgr_span, res.start, res.length, site);
                    view.kind = out_kind;
                    view.read_only = view.read_only || req.readonly;
                } else {
                    view.kind = out_kind;
                    view.index = res.start;
                    view.count = res.length;
                    view.read_only = req.readonly || op == Op::ObjectSpanToReadOnly;
                    if (res.backing) {
                        if (ctx.source.is_string) {
                            view.bits = chars_.from_string(res.backing);
                        } else if (ctx.source.domain == 4) {
                            view.bits = res.backing;
                            view.high = 1;
                        } else {
                            view.bits = res.backing;
                        }
                    }
                }
                if (op == Op::ObjectSpanCtor && ins.op == 0x28) slot(receiver, site) = view;
                else frame.stack.push_back(view);
            } else if (op == Op::ObjectSpanItem) {
                frame.stack.push_back({res.backing, Kind::ObjectElementAddress, res.start, 0, false});
            } else if (op == Op::MemoryToArray || op == Op::ObjectSpanToArray) {
                frame.stack.push_back({res.scalar, req.array_kind()});
            } else if (bound.signature.result.kind != Kind::Void) {
                frame.stack.push_back({res.scalar, Kind::I32});
            }
        } catch (const LinkedMemoryOps::Failure& failure) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            auto fault = static_cast<const ir::Error&>(failure);
            fault.caller_image = plan_.image;
            fault.caller_token = frame.function->method->token;
            fault.caller_il = ins.il;
            const auto id = exception_id(fault.reason, site);
            if (!failure.parameter.empty() || !failure.message.empty()) {
                auto& record = exception_types_.at(id - 1);
                record.arity = failure.named_param ? 1 : 2;
                record.parameter = strings_.create(failure.parameter);
                record.original = failure.named_param ? 0u : strings_.create(failure.message);
                record.message = exception_text(strings_, fault.reason, record.original, record.parameter);
            }
            throw Raised{fault, id};
        }
#ifdef NOVACLR_BCL_AUDIT
        catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif
    }
