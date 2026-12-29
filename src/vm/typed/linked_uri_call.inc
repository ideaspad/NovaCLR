    void linked_uri_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                         const LinkedUriSite& usite, bool static_equals_override = false) {
        const auto& graph = *usite.graph;
        const auto& target = graph.method_at(usite.method_token);
        const auto arity = bound.signature.parameters.size();
        const bool has_recv = bound.signature.instance && !usite.is_ctor;
        const size_t total_pop = arity + (has_recv ? 1u : 0u);
        if (frame.stack.size() < total_pop) site.error(3, "invalid linked URI stack");
        const size_t first = frame.stack.size() - total_pop;
        if (has_recv && ins.op == 0x6f) site.nonnull(frame.stack[first]);
        if (frames_.size() >= depth_ || !remaining_) site.error(7, "linked URI depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());

        // For static Object.Equals(object a, object b): short-circuit identity & null before Uri.Equals(object).
        if (static_equals_override) {
            const auto& lhs = frame.stack[first];
            const auto& rhs = frame.stack[first + 1];
            if (lhs.bits == rhs.bits && lhs.kind == rhs.kind) {
                frame.stack.resize(first);
                frame.stack.push_back(Value::number(1));
                return;
            }
            if (!lhs.bits || !rhs.bits) {
                frame.stack.resize(first);
                frame.stack.push_back(Value::number(0));
                return;
            }
        }

        auto convert_arg = [&](const Value& v) -> UriCell {
            if (v.kind == Kind::UriAddress) {
                UriCell c;
                c.tag = UriCellTag::ByRef;
                c.ref.kind = UriRefKind::OutUriSlot;
                return c;
            }
            if (v.kind == Kind::Null ||
                (!v.bits && (v.kind == Kind::Uri || v.kind == Kind::String || v.kind == Kind::Object))) {
                return UriCell::null_ref();
            }
            if (v.kind == Kind::Uri) {
                if (!LinkedUriState::owns(v.bits)) site.error(5, "mixed legacy and linked URI handle");
                return UriCell::obj(LinkedUriState::decode(v.bits));
            }
            if (v.kind == Kind::String) return UriCell::str(v.bits);
            if (v.kind == Kind::I32) return UriCell::i32(v.bits);
            // Non-Uri, non-String reference passed to Object.Equals(object): allocate opaque marker
            // so isinst System.Uri and isinst System.String both return null inside System.Private.Uri.
            heap_.linked_uris.bind_image(&graph.uri_image());
            if (heap_.linked_uris.objects.size() >= 131072u) site.error(7, "URI object limit");
            UriObj foreign;
            foreign.kind = UriObjKind::Class;
            foreign.type_def = 0;
            heap_.linked_uris.objects.push_back(std::move(foreign));
            return UriCell::obj(static_cast<uint32_t>(heap_.linked_uris.objects.size()));
        };

        std::vector<UriCell> call_args;
        call_args.reserve(total_pop);
        for (size_t i = first; i < frame.stack.size(); ++i) {
            call_args.push_back(convert_arg(frame.stack[i]));
        }

        LinkedUri::TraceFn trace;
#ifdef NOVACLR_BCL_AUDIT
        trace = [&](const LinkedUri::AuditEvent& ev) {
            priority_linked(ev.source_image->sha256.data(), ev.caller_token, ev.caller_il, ev.operand,
                            ev.target_image->sha256.data(), ev.callee_token, ev.callee_type, ev.callee_name, ev.event);
        };
        const auto leave = [&](bool failed) {
            linked_event(frame, ins, graph.uri_image(), target, failed ? "unwind" : "return");
            priority_trace(target.type.c_str(), target.name.c_str(), frame.function->method->token,
                           ins.il, failed ? 0x20001u : 0x20000u, target.token);
        };
        linked_event(frame, ins, graph.uri_image(), target, "enter");
#endif
        auto resource = [&](const Module& mod, uint32_t res_type, const std::u16string& key) -> uint32_t {
            try {
                return strings_.create(linked_resource(mod, res_type, key));
            } catch (const StorageError&) {
                return 0;
            }
        };

        LinkedUri::Result out;
        try {
            out = graph.execute(usite.method_token, usite.is_ctor, call_args,
                                heap_.linked_uris, strings_, remaining_, available, trace, resource);
        } catch (const LinkedUri::Fault& fault) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            const char* reason = exception_reason(fault.type);
            if (!reason) reason = "System.Exception";
            const auto id = exception_id(reason, site);
            auto& record = exception_types_.at(id - 1);
            if (fault.parameter) record.parameter = fault.parameter;
            if (fault.message) record.original = fault.message;
            if (fault.parameter || fault.message) {
                record.arity = (fault.parameter && fault.message) ? 2 : 1;
                record.message = exception_text(strings_, reason, record.original, record.parameter, 0);
            }
            throw Raised{{6, fault.token ? fault.token : target.token, fault.il, reason,
                          fault.image ? fault.image : &graph.uri_image(),
                          plan_.image, frame.function->method->token, ins.il}, id};
        } catch (const ir::Error& error) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            if (error.caller_image) throw;
            throw ir::Error{error.status, error.token, error.il_offset, error.reason,
                            error.image ? error.image : &graph.uri_image(),
                            plan_.image, frame.function->method->token, ins.il};
        }
#ifdef NOVACLR_BCL_AUDIT
        catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif

        if (usite.has_out_uri) {
            const auto& address = frame.stack.back();
            if (address.kind != Kind::UriAddress || !address.frame || address.field ||
                address.stack_backed || address.read_only)
                site.error(3, "invalid linked URI destination");
            write(address, {out.out_uri_handle, Kind::Uri}, site);
        }
        frame.stack.resize(first);
        if (usite.is_ctor || usite.returns_uri) {
            const uint32_t handle = out.value.tag == UriCellTag::Obj ? LinkedUriState::encode(out.value.u32()) : 0u;
            frame.stack.push_back({handle, Kind::Uri});
        } else if (usite.returns_string) {
            const uint32_t sid = out.value.tag == UriCellTag::String ? out.value.u32() : 0u;
            frame.stack.push_back({sid, Kind::String});
        } else if (!usite.returns_void) {
            frame.stack.push_back(Value::number(out.value.s32()));
        }
    }
