    // Keep all caller object/array/string arguments live on the scanned stack
    // for the full duration of the CoreLib UTF-32 / GetEncoding IL execution.
    bool encoding_utf32_il_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                                const LinkedEncodingUtf32& graph) {
        const auto arity = bound.signature.parameters.size();
        const auto size = frame.stack.size();
        const bool is_inst = bound.signature.instance;
        const size_t total = arity + (is_inst ? 1u : 0u);
        if ((ins.op != 0x28 && ins.op != 0x6f) || ins.constraint || ins.tail ||
            bound.method != ins.operand || size < total || arity > 5)
            site.error(3, "invalid utf32 encoding linked dispatch");
        const auto first = size - total;
        uint32_t receiver_bits = 0;
        if (is_inst) {
            const auto& recv = frame.stack[first];
            if (recv.kind == Kind::Object) return false;  // derived user Encoding base.* call
            if (ins.op == 0x6f) site.nonnull(recv);
            if (recv.kind == Kind::Null) site.error(6, "System.NullReferenceException");
            if (recv.kind != Kind::Encoding) site.error(3, "invalid utf32 encoding receiver");
            if (!LinkedEncodingUtf32::handles_receiver(recv.bits)) return false;
            receiver_bits = recv.bits;
        }
        if (frames_.size() >= depth_ || !remaining_) site.error(7, "utf32 encoding depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());

        LinkedEncodingUtf32::Operand operands[5]{};
        const size_t arg_base = first + (is_inst ? 1u : 0u);
        for (size_t i = 0; i < arity; ++i) {
            const auto& v = frame.stack[arg_base + i];
            const auto pk = bound.signature.parameters[i].kind;
            if (pk == Kind::ByRef) {
                operands[i] = {0, 0, 0, Kind::ByRef, false};
            } else if (v.kind == Kind::Null && (pk == Kind::String || pk == Kind::ByteArray ||
                                                pk == Kind::CharArray)) {
                operands[i] = {0, 0, 0, pk, false};
            } else {
                operands[i] = {v.bits, v.index, v.count, pk, v.stack_backed};
            }
        }

        const bool virt = is_inst && ins.op == 0x6f;
        LinkedManifest::Trace trace;
        const auto resource = [&](const Module& source, uint32_t key) {
            return linked_resource_id(source, graph.image(), key, site);
        };
#ifdef NOVACLR_BCL_AUDIT
        const auto& target = graph.dispatch_target(receiver_bits, virt);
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
        LinkedEncodingUtf32::Result res{};
        try {
            res = graph.execute(receiver_bits, virt, operands, arity, bytes_, chars_, strings_,
                                &blocks_, remaining_, available, trace, resource);
        } catch (const LinkedEncodingUtf32::Failure& failure) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            auto fault = static_cast<const ir::Error&>(failure);
            fault.caller_image = plan_.image;
            fault.caller_token = frame.function->method->token;
            fault.caller_il = ins.il;
            const auto id = exception_id(fault.reason, site);
            auto& error = exception_types_.at(id - 1);
            if (failure.has_fallback) {
                error.fallback_index = failure.fallback_index;
                error.unknown_bytes = failure.unknown_bytes;
                error.unknown_unit = failure.unknown_unit;
                error.unknown_low = failure.unknown_low;
                error.original = failure.message;
                error.arity = failure.message ? 1 : 0;
                error.message = failure.message ? failure.message
                                                : exception_text(strings_, fault.reason, 0, 0, 0);
            } else {
                error.arity = failure.has_actual ? 3 : failure.message && failure.parameter ? 2 :
                              (failure.message || failure.parameter) ? 1 : 0;
                error.parameter = failure.parameter;
                error.original = failure.message;
                uint32_t suffix = 0;
                if (failure.has_actual) {
                    error.actual = {storage_.box(static_cast<int32_t>(failure.actual)), Kind::Object};
                    suffix = integer_text(strings_, failure.actual);
                }
                error.message = exception_text(strings_, fault.reason, error.original, error.parameter, suffix);
            }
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
        if (res.has_out && arity > 0 && bound.signature.parameters.back().kind == Kind::ByRef) {
            write(frame.stack[arg_base + arity - 1], {res.out_value}, site);
        }
        frame.stack.resize(first);
        if (bound.signature.result.kind != Kind::Void) {
            Value out{res.value, bound.signature.result.kind};
            if (out.kind == Kind::ReadOnlyByteSpan) out.count = res.count;
            frame.stack.push_back(out);
        }
        return true;
    }
