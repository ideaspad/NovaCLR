    // Keep the original receiver on the scanned caller stack. A byref
    // produced by ldflda is meaningful only within this nested execution.
    void string_slice_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                           const LinkedStringSlice& graph) {
        const auto& target = graph.target();
        const auto arity = bound.signature.parameters.size();
        const auto size = frame.stack.size();
        const bool pad = bound.builtin == Builtin::StringPadLeft || bound.builtin == Builtin::StringPadRight;
        const bool matched =
            (target.name == "Substring" && bound.builtin == Builtin::StringSubstring) ||
            (target.name == "Remove" && bound.builtin == Builtin::StringRemove) ||
            (target.name == "PadLeft" && bound.builtin == Builtin::StringPadLeft) ||
            (target.name == "PadRight" && bound.builtin == Builtin::StringPadRight);
        if ((ins.op != 0x28 && ins.op != 0x6f) || ins.constraint || ins.tail || bound.method != ins.operand ||
            !bound.signature.instance || bound.owner != Type{Kind::String} ||
            bound.signature.result != Type{Kind::String} || arity != target.parameter_count ||
            (arity != 1 && arity != 2) || size <= arity || !matched)
            site.error(3, "invalid string slice dispatch");
        const auto first = size - arity - 1;
        const auto receiver = frame.stack[first];
        // Only callvirt checks the receiver before the method body runs.
        if (ins.op == 0x6f) site.nonnull(receiver);
        if ((receiver.kind != Kind::String && (receiver.kind != Kind::Null || receiver.bits)) ||
            frame.stack[first + 1].kind != Kind::I32 ||
            (arity == 2 && frame.stack[first + 2].kind != Kind::I32))
            site.error(3, "invalid string slice operands");
        if (frames_.size() >= depth_ || !remaining_) site.error(7, "string slice depth or fuel limit");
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
        uint32_t result = 0;
        try {
            const auto second = arity == 2 ? (pad ? frame.stack[first + 2].bits & 0xffffu
                                                  : frame.stack[first + 2].bits) : 0u;
            result = graph.execute(receiver.bits, frame.stack[first + 1].bits,
                                   second, strings_, chars_,
                                   remaining_, available, trace, resource);
        } catch (const LinkedStringSlice::Failure& failure) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            auto fault = static_cast<const ir::Error&>(failure);
            fault.caller_image = plan_.image;
            fault.caller_token = frame.function->method->token;
            fault.caller_il = ins.il;
            const auto id = exception_id(fault.reason, site);
            auto& error = exception_types_.at(id - 1);
            error.arity = failure.has_actual ? 3 : 2;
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
        frame.stack.push_back({result, Kind::String});
    }
