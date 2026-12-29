    // Keep the original receiver and destination char[] on the caller stack.
    // Pending strings and CopyTo slices publish atomically only on return.
    void string_edit_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                          const LinkedStringEdit& graph) {
        const auto& target = graph.target();
        const auto arity = bound.signature.parameters.size();
        const auto size = frame.stack.size();
        const bool copy = graph.copy_to_array();
        const auto expected_result = copy ? Type{Kind::Void} : Type{Kind::String};
        if ((ins.op != 0x28 && ins.op != 0x6f) || ins.constraint || ins.tail || bound.method != ins.operand ||
            !bound.signature.instance || bound.owner != Type{Kind::String} ||
            bound.signature.result != expected_result || arity != target.parameter_count ||
            size <= arity)
            site.error(3, "invalid string edit dispatch");
        const auto first = size - arity - 1;
        const auto receiver = frame.stack[first];
        if (ins.op == 0x6f) site.nonnull(receiver);
        if (receiver.kind != Kind::String && (receiver.kind != Kind::Null || receiver.bits))
            site.error(3, "invalid string edit receiver");
        uint32_t a1 = 0, a2 = 0, a3 = 0, a4 = 0;
        if (copy) {
            if (arity != 4 || frame.stack[first + 1].kind != Kind::I32 ||
                (frame.stack[first + 2].kind != Kind::CharArray &&
                 (frame.stack[first + 2].kind != Kind::Null || frame.stack[first + 2].bits)) ||
                frame.stack[first + 3].kind != Kind::I32 ||
                frame.stack[first + 4].kind != Kind::I32)
                site.error(3, "invalid string CopyTo operands");
            a1 = frame.stack[first + 1].bits;
            a2 = frame.stack[first + 2].bits;
            a3 = frame.stack[first + 3].bits;
            a4 = frame.stack[first + 4].bits;
        } else if (bound.builtin == Builtin::StringReplaceChar) {
            if (arity != 2 || frame.stack[first + 1].kind != Kind::I32 ||
                frame.stack[first + 2].kind != Kind::I32)
                site.error(3, "invalid string Replace(char, char) operands");
            a1 = frame.stack[first + 1].bits & 0xffffu;
            a2 = frame.stack[first + 2].bits & 0xffffu;
        } else if (bound.builtin == Builtin::StringReplace) {
            if (arity != 2 ||
                (frame.stack[first + 1].kind != Kind::String &&
                 (frame.stack[first + 1].kind != Kind::Null || frame.stack[first + 1].bits)) ||
                (frame.stack[first + 2].kind != Kind::String &&
                 (frame.stack[first + 2].kind != Kind::Null || frame.stack[first + 2].bits)))
                site.error(3, "invalid string Replace(string, string) operands");
            a1 = frame.stack[first + 1].bits;
            a2 = frame.stack[first + 2].bits;
        } else if (bound.builtin == Builtin::StringInsert) {
            if (arity != 2 || frame.stack[first + 1].kind != Kind::I32 ||
                (frame.stack[first + 2].kind != Kind::String &&
                 (frame.stack[first + 2].kind != Kind::Null || frame.stack[first + 2].bits)))
                site.error(3, "invalid string Insert operands");
            a1 = frame.stack[first + 1].bits;
            a2 = frame.stack[first + 2].bits;
        } else {
            site.error(3, "invalid string edit builtin");
        }
        if (frames_.size() >= depth_ || !remaining_) site.error(7, "string edit depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());
        LinkedStringEdit::Trace trace;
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
            result = graph.execute(receiver.bits, a1, a2, a3, a4, strings_, chars_,
                                   remaining_, available, trace, resource);
        } catch (const LinkedStringEdit::Failure& failure) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            auto fault = static_cast<const ir::Error&>(failure);
            fault.caller_image = plan_.image;
            fault.caller_token = frame.function->method->token;
            fault.caller_il = ins.il;
            const auto id = exception_id(fault.reason, site);
            auto& error = exception_types_.at(id - 1);
            error.arity = failure.has_actual ? 3 : failure.parameter ? 2 : 1;
            error.parameter = failure.parameter;
            error.original = failure.message;
            uint32_t suffix = 0;
            if (failure.has_actual) {
                error.actual = {storage_.box(static_cast<int32_t>(failure.actual),
                                             failure.actual_unsigned ? Kind::U32 : Kind::I32),
                                Kind::Object};
                if (failure.actual_unsigned) {
                    const auto digits = std::to_string(failure.actual);
                    suffix = strings_.create(std::u16string(digits.begin(), digits.end()));
                } else {
                    suffix = integer_text(strings_, failure.actual);
                }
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
        if (!copy) frame.stack.push_back({result, Kind::String});
    }
