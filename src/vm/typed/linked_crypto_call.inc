    // Executes CryptographicOperations and RandomNumberGenerator through original
    // System.Security.Cryptography + System.Private.CoreLib IL, supporting both
    // managed byte[] and frame-backed stackalloc spans via checked accessors.
    void crypto_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                     const LinkedCrypto& graph) {
        const auto& target = graph.target();
        const auto entry = graph.entry();
        const auto expected = graph.signature();
        const auto arity = bound.signature.parameters.size();
        const auto size = frame.stack.size();
        if (ins.op != 0x28 || ins.constraint || ins.tail || bound.method != ins.operand ||
            bound.signature.instance || bound.owner != Type{} ||
            bound.signature.result != expected.result ||
            bound.signature.parameters != expected.parameters ||
            arity != target.parameter_count || size < arity)
            site.error(3, "invalid crypto dispatch");
        const auto first = size - arity;
        const auto make_view = [&](Value span, bool need_writable) {
            if (need_writable) {
                if (span.kind != Kind::ByteSpan || span.read_only)
                    site.error(3, "invalid writable crypto byte span");
            } else if (span.kind != Kind::ReadOnlyByteSpan && span.kind != Kind::ByteSpan) {
                site.error(3, "invalid readonly crypto byte span");
            }
            if (span.bits) {
                const auto total = span.stack_backed ? blocks_.size(span.bits) : bytes_.size(span.bits);
                if (span.index > total || span.count > total - span.index)
                    site.error(3, "crypto byte span exceeds backing storage");
            } else if (span.index || span.count) {
                site.error(3, "invalid empty crypto byte span");
            }
            LinkedCrypto::View view;
            view.count = span.count;
            view.writable = need_writable;
            if (span.bits) {
                const auto bits = span.bits;
                const auto base = span.index;
                const auto stack_backed = span.stack_backed;
                view.read = [this, bits, base, stack_backed](uint32_t offset) -> uint8_t {
                    if (stack_backed) return static_cast<uint8_t>(blocks_.read(bits, base + offset, 1));
                    return bytes_.read(bits, base + offset);
                };
                if (need_writable) {
                    view.write = [this, bits, base, stack_backed](uint32_t offset, uint8_t value) {
                        if (stack_backed) blocks_.write(bits, base + offset, 1, value);
                        else bytes_.write(bits, base + offset, value);
                    };
                }
            }
            return view;
        };

        LinkedCrypto::View views[2]{};
        uint32_t arg0 = 0;
        uint32_t arg1 = 0;
        switch (entry) {
        case LinkedCrypto::Entry::FixedTimeEquals:
            views[0] = make_view(frame.stack[first], false);
            views[1] = make_view(frame.stack[first + 1], false);
            break;
        case LinkedCrypto::Entry::ZeroMemory:
        case LinkedCrypto::Entry::Fill:
            views[0] = make_view(frame.stack[first], true);
            break;
        case LinkedCrypto::Entry::GetInt32One:
            if (frame.stack[first].kind != Kind::I32) site.error(3, "invalid crypto int32 operand");
            arg0 = frame.stack[first].bits;
            break;
        case LinkedCrypto::Entry::GetInt32Two:
            if (frame.stack[first].kind != Kind::I32 || frame.stack[first + 1].kind != Kind::I32)
                site.error(3, "invalid crypto int32 range operands");
            arg0 = frame.stack[first].bits;
            arg1 = frame.stack[first + 1].bits;
            break;
        }

        if (frames_.size() >= depth_ || !remaining_) site.error(7, "crypto depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());
        LinkedCrypto::Trace trace;
        const auto resource = [&](const Module& source, const Image& img, uint32_t key) {
            return linked_resource_id(source, img, key, site);
        };
#ifdef NOVACLR_BCL_AUDIT
        trace = [&](const Image& caller_img, const Method& caller, const Instruction& edge,
                    const Image& callee_img, const Method& callee, const char* event) {
            const auto offset = edge.il + (edge.constraint ? 6u : 0u);
            if (!event) {
                priority_trace(caller.type.c_str(), caller.name.c_str(), caller.token, offset, edge.op, edge.operand);
                return;
            }
            priority_linked(caller_img.sha256.data(), caller.token, offset, edge.operand,
                            callee_img.sha256.data(), callee.token, callee.type.c_str(), callee.name.c_str(), event);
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
            result = graph.execute(views, arg0, arg1, strings_, remaining_, available, trace, resource);
        } catch (const LinkedCrypto::Failure& failure) {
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
                error.actual = {storage_.box(static_cast<int32_t>(failure.actual)), Kind::Object};
                suffix = integer_text(strings_, failure.actual);
            }
            error.message = exception_text(strings_, fault.reason, error.original, error.parameter, suffix);
            throw Raised{fault, id};
        } catch (const ir::Error& error) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            if ((error.image != &graph.image() && error.image != &graph.core_image()) || error.caller_image) throw;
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
        if (expected.result != Type{}) frame.stack.push_back({result, expected.result.kind});
    }
