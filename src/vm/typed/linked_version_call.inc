    void linked_version_call(Frame& frame, const Instruction& ins, const Call& bound,
                             bool construct, Value receiver, const std::vector<Value>& args,
                             Location site) {
        const auto* ver = plan_.dependencies ? plan_.dependencies->version(*plan_.image, ins.operand) : nullptr;
        const bool is_override = ver && ver->receiver() == Type{Kind::Object};
        if (!ver || bound.method != ins.operand || (!is_override && ver->receiver() != bound.owner) ||
            (is_override && ins.op != 0x6f) ||
            construct != ver->constructs() || args.size() != bound.signature.parameters.size())
            site.error(3, "invalid linked version call");
        if (bound.signature.instance && !construct) {
            if (ins.op == 0x6f) site.nonnull(receiver);
            if (receiver.kind != Kind::AppDomain || !heap_.domain.version_handle(receiver.bits))
                site.error(3, "wrong linked version receiver");
        }
        if (frames_.size() >= depth_ || !remaining_) site.error(7, "version call depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());

        const auto pack = [&](const Value& v, const Type& expected) -> LinkedVersion::Arg {
            LinkedVersion::Arg a{};
            if (expected.kind == Kind::Object) {
                if (!v.bits) { a.kind = Kind::Null; return a; }
                const bool is_ver = (v.kind == Kind::AppDomain && heap_.domain.version_handle(v.bits));
                a.kind = Kind::Object;
                a.bits = v.bits;
                a.is_version = is_ver;
                return a;
            }
            if (expected.kind == Kind::ByRef || expected.kind == Kind::ReferenceAddress) {
                a.kind = expected.kind;
                return a;
            }
            a.kind = expected.kind;
            a.bits = v.bits;
            a.index = v.index;
            a.count = v.count;
            if (expected.kind == Kind::AppDomain && v.bits && !heap_.domain.version_handle(v.bits))
                site.error(3, "wrong linked version argument");
            return a;
        };

        LinkedVersion::Arg recv_arg{};
        if (bound.signature.instance && !construct) {
            recv_arg = pack(receiver, is_override ? Type{Kind::AppDomain} : bound.owner);
        }
        std::vector<LinkedVersion::Arg> packed;
        packed.reserve(args.size());
        for (size_t i = 0; i < args.size(); ++i) {
            packed.push_back(pack(args[i], bound.signature.parameters[i]));
        }

        const auto resource = [&](const Module& source, uint32_t key) {
            return linked_resource_id(source, ver->image(), key, site);
        };
        LinkedManifest::Trace trace;
#ifdef NOVACLR_BCL_AUDIT
        const auto& target = ver->target();
        trace = [&](const Method& caller, const Instruction& edge, const Method& callee, const char* event) {
            const auto offset = edge.il + (edge.constraint ? 6u : 0u);
            if (!event) {
                priority_trace(caller.type.c_str(), caller.name.c_str(), caller.token, offset, edge.op, edge.operand);
                return;
            }
            const auto* hash = ver->image().sha256.data();
            if (std::string_view(event) == "throw") {
                priority_linked(hash, caller.token, offset, 0u, hash, callee.token,
                                callee.type.c_str(), callee.name.c_str(), "throw");
                return;
            }
            priority_linked(hash, caller.token, offset, edge.operand, hash, callee.token,
                            callee.type.c_str(), callee.name.c_str(), event);
        };
        const auto leave = [&](bool failed) {
            linked_event(frame, ins, ver->image(), target, failed ? "unwind" : "return");
            priority_trace(target.type.c_str(), target.name.c_str(), frame.function->method->token,
                           ins.il, failed ? 0x20001u : 0x20000u, target.token);
        };
        linked_event(frame, ins, ver->image(), target, "enter");
#endif
        LinkedVersion::Result res{};
        try {
            res = ver->execute(heap_.domain, strings_, chars_, bytes_, recv_arg, packed,
                               remaining_, available, trace, resource);
        } catch (const LinkedVersion::Failure& failure) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            auto fault = static_cast<const ir::Error&>(failure);
            fault.caller_image = plan_.image;
            fault.caller_token = frame.function->method->token;
            fault.caller_il = ins.il;
            const auto id = exception_id(fault.reason, site);
            auto& error = exception_types_.at(id - 1);
            error.arity = failure.arity;
            error.parameter = failure.parameter;
            error.original = failure.message;
            uint32_t suffix = 0;
            if (failure.has_actual) {
                error.actual = {storage_.box(static_cast<int32_t>(failure.actual)), Kind::Object};
                suffix = integer_text(strings_, failure.actual);
            }
            error.message = exception_text(strings_, fault.reason, error.original, error.parameter, suffix);
            throw Raised{fault, id};
        } catch (const ir::Error& error) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            if (error.image != &ver->image() || error.caller_image) throw;
            throw ir::Error{error.status, error.token, error.il_offset, error.reason, error.image,
                            plan_.image, frame.function->method->token, ins.il};
        } catch (const metadata::ParseError& error) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            site.error(error.status, error.reason);
        }
#ifdef NOVACLR_BCL_AUDIT
        catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif
        if (res.has_out_int) {
            write(args.back(), {res.out_int}, site);
        }
        if (res.has_out_version) {
            slot(args.back(), site) = {res.out_version, Kind::AppDomain};
        }
        if (construct || bound.signature.result.kind != Kind::Void) {
            frame.stack.push_back({res.bits, res.kind});
        }
    }
