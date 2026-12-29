    // Keep caller arguments on the scanned stack until linked System.String.Format /
    // System.Text.CompositeFormat CoreLib IL completes so GC roots remain valid.
    void linked_string_format_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                                   const LinkedStringFormat& graph) {
        const auto& target = graph.target();
        const auto& sig = bound.signature;
        const auto arity = sig.parameters.size();
        const auto total = arity + (sig.instance ? 1u : 0u);
        const auto size = frame.stack.size();
        if ((ins.op != 0x28 && ins.op != 0x6f) || ins.constraint || ins.tail || bound.method != ins.operand ||
            arity != target.parameter_count || size < total)
            site.error(3, "invalid linked string format dispatch");

        const auto unpack_obj = [&](const Value& v) -> LinkedStringFormat::ObjVal {
            using K = LinkedStringFormat::ObjKind;
            if (v.kind == Kind::Null || !v.bits) return {K::Null, 0};
            if (v.kind == Kind::String) return {K::String, v.bits};
            if (v.kind == Kind::Object) {
                if (boxed_enums_.count(v.bits)) site.error(5, "unsupported boxed enum in String.Format");
                if (storage_.boxed(v.bits, Kind::I32))
                    return {K::I32, static_cast<uint32_t>(storage_.unbox(v.bits, Kind::I32))};
                if (storage_.boxed(v.bits, Kind::U32))
                    return {K::U32, static_cast<uint32_t>(storage_.unbox(v.bits, Kind::U32))};
                if (storage_.boxed(v.bits, Kind::Boolean))
                    return {K::Bool, static_cast<uint32_t>(storage_.unbox(v.bits, Kind::Boolean)) ? 1ull : 0ull};
                if (storage_.boxed(v.bits, Kind::Character))
                    return {K::Char, static_cast<uint32_t>(storage_.unbox(v.bits, Kind::Character)) & 0xffffu};
                if (storage_.boxed(v.bits, Kind::I8))
                    return {K::I8, static_cast<uint32_t>(storage_.unbox(v.bits, Kind::I8)) & 0xffu};
                if (storage_.boxed(v.bits, Kind::U8))
                    return {K::U8, static_cast<uint32_t>(storage_.unbox(v.bits, Kind::U8)) & 0xffu};
                if (storage_.boxed(v.bits, Kind::I16))
                    return {K::I16, static_cast<uint32_t>(storage_.unbox(v.bits, Kind::I16)) & 0xffffu};
                if (storage_.boxed(v.bits, Kind::U16))
                    return {K::U16, static_cast<uint32_t>(storage_.unbox(v.bits, Kind::U16)) & 0xffffu};
                if (storage_.boxed(v.bits, Kind::I64))
                    return {K::I64, storage_.unbox_i64(v.bits, Kind::I64)};
                if (storage_.boxed(v.bits, Kind::U64))
                    return {K::U64, storage_.unbox_i64(v.bits, Kind::U64)};
                return {K::OpaqueObj, v.bits};
            }
            site.error(5, "unsupported object argument in String.Format");
        };

        const auto unpack_arg = [&](const Value& v, Type expected, uint8_t tag) -> LinkedStringFormat::Arg {
            LinkedStringFormat::Arg a{};
            a.elem_tag = tag;
            if (expected.kind == Kind::String) {
                if (v.kind != Kind::String && (v.kind != Kind::Null || v.bits))
                    site.error(3, "invalid linked format string operand");
                a.kind = Kind::String;
                a.bits = v.bits;
                return a;
            }
            if (expected.kind == Kind::Object) {
                a.kind = Kind::Object;
                a.obj = unpack_obj(v);
                return a;
            }
            if (expected.kind == Kind::InvariantCulture) {
                if (v.kind == Kind::Null && !v.bits) {
                    a.kind = Kind::InvariantCulture;
                    a.bits = 0;
                    return a;
                }
                if (v.kind != Kind::InvariantCulture)
                    site.error(3, "invalid linked format provider operand");
                if (v.bits && !strings_.number_provider_handle(v.bits))
                    site.error(5, "unsupported linked format provider");
                a.kind = Kind::InvariantCulture;
                a.bits = v.bits;
                return a;
            }
            if (expected.kind == Kind::CompositeFormat) {
                if (v.kind == Kind::Null && !v.bits) {
                    a.kind = Kind::CompositeFormat;
                    a.bits = 0;
                    return a;
                }
                if (v.kind != Kind::CompositeFormat)
                    site.error(3, "invalid CompositeFormat operand");
                a.kind = Kind::CompositeFormat;
                a.bits = v.bits;
                return a;
            }
            if (expected.kind == Kind::ObjectArray) {
                a.kind = Kind::ObjectArray;
                if ((v.kind == Kind::Null && !v.bits) || (v.kind == Kind::ObjectArray && !v.bits)) {
                    a.is_null_array = true;
                    return a;
                }
                if (v.kind == Kind::StringArray) {
                    if (!v.bits) { a.is_null_array = true; return a; }
                    const auto len = strings_.array_length(v.bits);
                    a.span_objs.reserve(static_cast<size_t>(len));
                    for (int32_t i = 0; i < len; ++i) {
                        const uint32_t sid = strings_.element(v.bits, i);
                        a.span_objs.push_back(sid ? LinkedStringFormat::ObjVal{LinkedStringFormat::ObjKind::String, sid}
                                                  : LinkedStringFormat::ObjVal{LinkedStringFormat::ObjKind::Null, 0});
                    }
                    return a;
                }
                if (v.kind != Kind::ObjectArray) site.error(3, "invalid linked format object[] operand");
                const auto len = storage_.length(v.bits);
                a.span_objs.reserve(static_cast<size_t>(len));
                for (int32_t i = 0; i < len; ++i) {
                    const auto item = storage_.object_element(v.bits, i);
                    a.span_objs.push_back(unpack_obj(Value{item.bits, item.kind}));
                }
                return a;
            }
            if (expected.kind == Kind::ReadOnlyObjectSpan) {
                if (v.kind != Kind::ReadOnlyObjectSpan)
                    site.error(3, "invalid linked format ReadOnlySpan<object> operand");
                a.kind = Kind::ReadOnlyObjectSpan;
                a.span_objs.reserve(v.count);
                for (uint32_t i = 0; i < v.count; ++i) {
                    const uint32_t pos = v.index + i;
                    if (v.high) {
                        const uint32_t sid = strings_.element(v.bits, static_cast<int32_t>(pos));
                        a.span_objs.push_back(sid ? LinkedStringFormat::ObjVal{LinkedStringFormat::ObjKind::String, sid}
                                                  : LinkedStringFormat::ObjVal{LinkedStringFormat::ObjKind::Null, 0});
                    } else {
                        const auto item = storage_.object_element(v.bits, static_cast<int32_t>(pos));
                        a.span_objs.push_back(unpack_obj(Value{item.bits, item.kind}));
                    }
                }
                return a;
            }
            if (expected.kind == Kind::I64 || expected.kind == Kind::U64) {
                a.kind = expected.kind;
                a.bits = v.bits | (uint64_t{v.high} << 32);
                return a;
            }
            if (expected.kind == Kind::I32 || expected.kind == Kind::U32 ||
                expected.kind == Kind::Boolean || expected.kind == Kind::Character ||
                expected.kind == Kind::I8 || expected.kind == Kind::U8 ||
                expected.kind == Kind::I16 || expected.kind == Kind::U16) {
                a.kind = expected.kind;
                a.bits = v.bits;
                return a;
            }
            site.error(5, "unsupported linked string format operand kind");
        };

        const auto first = size - total;
        LinkedStringFormat::Arg recv_arg{};
        if (sig.instance) {
            const auto& rv = frame.stack[first];
            if (ins.op == 0x6f && !rv.bits) site.error(6, "System.NullReferenceException");
            recv_arg = unpack_arg(rv, bound.owner, 0);
        }
        std::vector<LinkedStringFormat::Arg> call_args;
        call_args.reserve(arity);
        const auto& targs = graph.type_args();
        for (size_t i = 0; i < arity; ++i) {
            const uint8_t tag = (i >= 2 && i - 2 < targs.size()) ? targs[i - 2] : 0u;
            call_args.push_back(unpack_arg(frame.stack[first + (sig.instance ? 1u : 0u) + i], sig.parameters[i], tag));
        }

        if (frames_.size() >= depth_ || !remaining_) site.error(7, "linked string format depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());
        LinkedManifest::Trace trace;
        const auto resource = [&](const Module& source, uint32_t key) {
            return linked_resource_id(source, graph.image(), key, site);
        };
#ifdef NOVACLR_BCL_AUDIT
        trace = [&](const Method& caller, const Instruction& edge, const Method& callee, const char* event) {
            const auto offset = edge.il + (edge.constraint ? 6u : 0u);
            if (!event) {
                priority_trace(caller.type.c_str(), caller.name.c_str(), caller.token, offset, edge.op, edge.operand);
                return;
            }
            const auto* hash = graph.image().sha256.data();
            priority_linked(hash, caller.token, offset, edge.operand, hash, callee.token,
                            callee.type.c_str(), callee.name.c_str(), event);
        };
        const auto leave = [&](bool failed) {
            linked_event(frame, ins, graph.image(), target, failed ? "unwind" : "return");
            priority_trace(target.type.c_str(), target.name.c_str(), frame.function->method->token,
                           ins.il, failed ? 0x20001u : 0x20000u, target.token);
        };
        linked_event(frame, ins, graph.image(), target, "enter");
#endif
        LinkedStringFormat::Result output{};
        try {
            output = graph.execute(strings_, chars_, interpolation_statics_, linked_composites_,
                                   recv_arg, call_args, remaining_, available, trace, resource);
        } catch (const LinkedStringFormat::Failure& failure) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            auto fault = static_cast<const ir::Error&>(failure);
            fault.caller_image = plan_.image;
            fault.caller_token = frame.function->method->token;
            fault.caller_il = ins.il;
            const auto id = exception_id(fault.reason, site);
            auto& error = exception_types_.at(id - 1);
            error.parameter = failure.parameter;
            error.original = failure.message;
            error.message = exception_text(strings_, fault.reason, error.original, error.parameter);
            if (failure.hresult) error.hresult = failure.hresult;
            throw Raised{fault, id};
        } catch (const ir::Error& error) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            if (error.image != &graph.image() || error.caller_image) throw;
            throw ir::Error{error.status, error.token, error.il_offset, error.reason, error.image,
                            plan_.image, frame.function->method->token, ins.il};
        }
#ifdef NOVACLR_BCL_AUDIT
        catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif
        frame.stack.resize(first);
        if (output.has_composite) {
            // Keep the managed parse for all consumers, including StringBuilder
            // and span writers. Never retry parsing or bypass the pattern budget.
            const auto& value = output.composite;
            CompositePattern pattern;
            pattern.source = value.format_str;
            pattern.minimum = static_cast<uint32_t>(value.args_required);
            pattern.literal_length = static_cast<uint32_t>(value.literal_length);
            if (value.segments.size() > 65536) site.error(7, "composite segment limit");
            pattern.items.reserve(value.segments.size());
            for (const auto& segment : value.segments) {
                CompositeItem item;
                if (segment.literal) {
                    item.text = strings_.text(segment.literal);
                    if (item.text.empty()) continue;
                } else {
                    if (segment.arg_index < 0) site.error(5, "unsupported composite argument index");
                    item.index = static_cast<uint32_t>(segment.arg_index);
                    item.alignment = segment.alignment;
                    if (segment.format) item.text = strings_.text(segment.format);
                }
                pattern.items.push_back(std::move(item));
            }
            const auto handle = composites_.store(std::move(pattern), strings_);
            linked_composites_[handle] = std::move(output.composite);
            frame.stack.push_back({handle, Kind::CompositeFormat});
            return;
        }
        frame.stack.push_back({output.bits, sig.result.kind});
    }
