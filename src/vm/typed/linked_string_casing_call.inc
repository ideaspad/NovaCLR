    // Execute original .NET 10 CoreLib IL for String invariant casing and
    // StringComparison operations. Pending string storage publishes only on
    // normal return. Keep original references on the scanned caller stack.
    void string_casing_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                            const LinkedStringCasing& graph) {
#ifdef NOVACLR_BCL_AUDIT
        const auto& target = graph.target();
#endif
        const bool is_inst = graph.is_instance();
        const bool returns_text = graph.returns_string();
        const auto arity = bound.signature.parameters.size();
        const auto total = arity + (is_inst ? 1u : 0u);
        const auto size = frame.stack.size();
        if ((ins.op != 0x28 && ins.op != 0x6f) || ins.constraint || ins.tail || bound.method != ins.operand ||
            bound.signature.instance != is_inst || bound.owner != Type{Kind::String} ||
            bound.signature.result != Type{returns_text ? Kind::String : Kind::I32} ||
            arity != graph.parameter_count() || total == 0 || total > 6 || size < total)
            site.error(3, "invalid string casing dispatch");

        const auto first = size - total;
        std::array<uint32_t, 6> raw_args{};
        if (is_inst) {
            const auto receiver = frame.stack[first];
            // Only callvirt checks the receiver before the method body runs.
            if (ins.op == 0x6f) site.nonnull(receiver);
            if (receiver.kind != Kind::String && (receiver.kind != Kind::Null || receiver.bits))
                site.error(3, "invalid string casing receiver");
            raw_args[0] = receiver.bits;
        }
        for (size_t i = 0; i < arity; ++i) {
            const auto& v = frame.stack[first + (is_inst ? 1u : 0u) + i];
            const auto expected = bound.signature.parameters[i];
            if (expected == Type{Kind::String}) {
                if (v.kind != Kind::String && (v.kind != Kind::Null || v.bits))
                    site.error(3, "invalid string casing text operand");
                raw_args[(is_inst ? 1u : 0u) + i] = v.bits;
            } else if (expected == Type{Kind::I32}) {
                if (v.kind != Kind::I32) site.error(3, "invalid string casing integer operand");
                const bool is_char =
                    (bound.builtin == Builtin::StringContainsCharOrdinal ||
                     bound.builtin == Builtin::StringIndexOfCharOrdinal) && i == 0;
                raw_args[(is_inst ? 1u : 0u) + i] = is_char ? (v.bits & 0xffffu) : v.bits;
            } else {
                site.error(3, "invalid string casing signature operand");
            }
        }

        if (frames_.size() >= depth_ || !remaining_) site.error(7, "string casing depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());
        LinkedStringCasing::Trace trace;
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
            result = graph.execute(raw_args, strings_, remaining_, available, trace, resource);
        } catch (const LinkedStringCasing::Failure& failure) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            auto fault = static_cast<const ir::Error&>(failure);
            fault.caller_image = plan_.image;
            fault.caller_token = frame.function->method->token;
            fault.caller_il = ins.il;
            const auto id = exception_id(fault.reason, site);
            auto& error = exception_types_.at(id - 1);
            error.arity = failure.has_actual ? 3 :
                ((failure.parameter && failure.message) ? 2 :
                 ((failure.parameter || failure.message) ? 1 : 0));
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
        frame.stack.push_back({result, returns_text ? Kind::String : Kind::I32});
    }
