    // Keep caller arguments on the scanned stack until the linked
    // System.Security.Cryptography HMACSHA256/HMACSHA512 IL completes. Supports
    // both heap-backed and stackalloc ByteSpan / ReadOnlyByteSpan operands safely.
    void linked_hmac_hash_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                               const LinkedHmacHash& graph) {
        const auto& target = graph.target();
        const auto& sig = bound.signature;
        const auto arity = sig.parameters.size();
        const auto size = frame.stack.size();
        if (ins.op != 0x28 || ins.constraint || ins.tail || bound.method != ins.operand ||
            sig.instance || bound.owner != Type{} || arity != target.parameter_count || size < arity)
            site.error(3, "invalid linked hmac hash dispatch");
        const auto first = size - arity;
        const bool try_hash = !sig.parameters.empty() && sig.parameters.back().kind == Kind::ByRef;
        std::vector<LinkedHmacHash::Input> inputs;
        inputs.reserve(arity);
        for (size_t i = 0; i < arity; ++i) {
            const auto& value = frame.stack[first + i];
            const auto expected = sig.parameters[i].kind;
            if (expected == Kind::ByRef) {
                inputs.push_back({Kind::ByRef, 0, 0, true, {}, {}});
                continue;
            }
            if (expected == Kind::ByteArray) {
                if (value.kind != Kind::ByteArray && (value.kind != Kind::Null || value.bits))
                    site.error(3, "invalid linked hmac hash byte array operand");
                inputs.push_back({Kind::ByteArray, value.bits, 0, false, {}, {}});
            } else if (expected == Kind::ReadOnlyByteSpan || expected == Kind::ByteSpan) {
                if (value.kind != expected) site.error(3, "invalid linked hmac hash byte span operand");
                if (expected == Kind::ByteSpan && value.read_only)
                    site.error(3, "readonly linked hmac hash destination span");
                const auto view = borrowed_view(value, site);
                LinkedHmacHash::Input item{};
                item.kind = expected;
                item.count = view.length;
                item.writable = (expected == Kind::ByteSpan);
                item.read_bytes = [view](uint32_t offset, uint8_t* dst, uint32_t len) {
                    for (uint32_t k = 0; k < len; ++k) {
                        dst[k] = static_cast<uint8_t>(view.get(offset + k));
                    }
                };
                if (expected == Kind::ByteSpan) {
                    item.write_bytes = [view](uint32_t offset, const uint8_t* src, uint32_t len) {
                        for (uint32_t k = 0; k < len; ++k) {
                            view.set(offset + k, static_cast<int32_t>(src[k]));
                        }
                    };
                }
                inputs.push_back(std::move(item));
            } else {
                site.error(3, "unsupported linked hmac hash operand kind");
            }
        }
        if (frames_.size() >= depth_ || !remaining_) site.error(7, "linked hmac hash depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());
        LinkedHmacHash::Trace trace;
#ifdef NOVACLR_BCL_AUDIT
        trace = [&](const Image& target_image, const Method& caller, const Instruction& edge,
                    const Method& callee, const char* event) {
            const auto offset = edge.il + (edge.constraint ? 6u : 0u);
            if (!event) {
                priority_trace(caller.type.c_str(), caller.name.c_str(), caller.token, offset, edge.op, edge.operand);
                return;
            }
            const auto* caller_hash = graph.image().sha256.data();
            const auto* callee_hash = target_image.sha256.data();
            priority_linked(caller_hash, caller.token, offset, edge.operand, callee_hash, callee.token,
                            callee.type.c_str(), callee.name.c_str(), event);
        };
        const auto leave = [&](bool failed) {
            linked_event(frame, ins, graph.image(), target, failed ? "unwind" : "return");
            priority_trace(target.type.c_str(), target.name.c_str(), frame.function->method->token,
                           ins.il, failed ? 0x20001u : 0x20000u, target.token);
        };
        linked_event(frame, ins, graph.image(), target, "enter");
#endif
        LinkedHmacHash::Output output{};
        try {
            output = graph.execute(inputs, bytes_, strings_, remaining_, available, trace);
        } catch (const LinkedHmacHash::Failure& failure) {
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
        if (try_hash) {
            write(frame.stack[first + arity - 1], Value::number(output.bytes_written), site);
            frame.stack.resize(first);
            frame.stack.push_back(Value::number(output.value != 0));
            return;
        }
        frame.stack.resize(first);
        if (sig.result.kind == Kind::ByteArray) {
            frame.stack.push_back({output.value, Kind::ByteArray});
        } else {
            frame.stack.push_back(Value::number(static_cast<int32_t>(output.value)));
        }
    }
