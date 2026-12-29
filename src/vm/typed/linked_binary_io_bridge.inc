// Included by execute.cpp. Bridges verified LinkedBinaryIO sites and
// IDisposable::Dispose on BinaryReader/BinaryWriter to original CoreLib IL.
    void binary_io_call(const LinkedBinaryIO& graph, Frame& frame, const Instruction& ins,
                        const Call& bound, Value receiver, const std::vector<Value>& args,
                        Location site, bool interface_dispose = false) {
        if (frames_.size() >= depth_) site.error(7, "binary I/O call depth");
        const bool construct = graph.constructs();
        if (!interface_dispose) {
            if (!graph.matches(bound, ins.operand) || args.size() != bound.signature.parameters.size())
                site.error(3, "invalid linked binary I/O call");
            if (construct ? ins.op != 0x73u : (ins.op != 0x28u && ins.op != 0x6fu))
                site.error(3, "invalid linked binary I/O opcode");
            if (construct && args.at(0).bits && !io_record::MemoryStreams::is_stream(args[0].bits))
                site.error(5, "binary I/O requires a memory-backed stream");
        }
        if (!construct) {
            site.nonnull(receiver);
            if (receiver.kind != Kind::IoRecord || !io_record::BinaryStreams::is_binary(receiver.bits) ||
                binary_streams_.is_writer(receiver.bits) != graph.writer())
                site.error(3, "wrong binary I/O receiver");
        }

        // Materialize stack-backed caller spans safely without exposing raw pointers across IL.
        std::vector<std::vector<uint8_t>> stack_copies;
        std::vector<size_t> stack_arg_indices;
        std::vector<LinkedBinaryIO::Arg> inputs;
        inputs.reserve(args.size());
        for (size_t i = 0; i < args.size(); ++i) {
            const auto& v = args[i];
            const auto expected = interface_dispose ? Kind::Void : bound.signature.parameters[i].kind;
            LinkedBinaryIO::Arg a;
            a.kind = expected;
            if (expected == Kind::ByteSpan || expected == Kind::ReadOnlyByteSpan) {
                if (v.frame || v.field || v.list_span || v.high || v.sql_present ||
                    (v.kind != Kind::ByteSpan && v.kind != Kind::ReadOnlyByteSpan) ||
                    (expected == Kind::ByteSpan && (v.read_only || v.kind != Kind::ByteSpan)))
                    site.error(3, "invalid binary I/O byte span");
                a.span_length = v.count;
                a.span_readonly = (expected == Kind::ReadOnlyByteSpan) || v.read_only;
                if (v.stack_backed) {
                    const auto limit = blocks_.size(v.bits);
                    if (v.index > limit || v.count > limit - v.index)
                        site.error(3, "invalid stack byte span bounds");
                    stack_copies.emplace_back(v.count);
                    auto& buf = stack_copies.back();
                    for (uint32_t j = 0; j < v.count; ++j)
                        buf[j] = static_cast<uint8_t>(blocks_.read(v.bits, v.index + j, 1));
                    a.span_stack = true;
                    stack_arg_indices.push_back(i);
                } else {
                    const auto limit = v.bits ? bytes_.size(v.bits) : 0u;
                    if (v.index > limit || v.count > limit - v.index)
                        site.error(3, "invalid array byte span bounds");
                    a.bits = v.bits;
                    a.span_offset = v.index;
                }
            } else {
                a.bits = v.numeric().bits;
            }
            inputs.push_back(a);
        }
        for (size_t k = 0; k < stack_arg_indices.size(); ++k)
            inputs[stack_arg_indices[k]].span_storage = &stack_copies[k];

        LinkedBinaryIO::Observer observer;
#ifdef NOVACLR_BCL_AUDIT
        observer = [](const Image& image, const Method& caller, const Instruction& call,
                      const Method& callee, const char* event) {
            const auto* hash = image.sha256.data();
            priority_linked(hash, caller.token, call.il, call.operand, hash, callee.token,
                            callee.type.c_str(), callee.name.c_str(), event);
        };
        linked_event(frame, ins, graph.image(), graph.target(), "enter");
        const auto leave = [&](bool failed) {
            const auto& method = graph.target();
            linked_event(frame, ins, graph.image(), method, failed ? "unwind" : "return");
            priority_trace(method.type.c_str(), method.name.c_str(), frame.function->method->token,
                           ins.il, failed ? 0x20001u : 0x20000u, method.token);
        };
#endif
        const auto writeback_stack_spans = [&]() {
            for (size_t k = 0; k < stack_arg_indices.size(); ++k) {
                const size_t idx = stack_arg_indices[k];
                if (inputs[idx].span_readonly) continue;
                const auto& v = args[idx];
                const auto& buf = stack_copies[k];
                for (uint32_t j = 0; j < v.count; ++j)
                    blocks_.write(v.bits, v.index + j, 1, buf[j]);
            }
        };

        LinkedBinaryIO::Host host{
            binary_streams_, memory_streams_, bytes_, chars_, strings_,
            [this]() { return empty_stream_buffer(); },
            observer
        };

        try {
            const auto result = graph.execute(host, construct ? 0u : receiver.bits, inputs,
                                              remaining_, depth_ - static_cast<uint32_t>(frames_.size()));
            writeback_stack_spans();
            if (!interface_dispose && (construct || bound.signature.result.kind != Kind::Void)) {
                frame.stack.push_back(Value::from(result));
            }
        } catch (const LinkedBinaryIO::Failure& failure) {
            writeback_stack_spans();
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            auto fault = static_cast<const ir::Error&>(failure);
            fault.caller_image = plan_.image;
            fault.caller_token = frame.function->method->token;
            fault.caller_il = ins.il;
            const auto id = exception_id(fault.reason, site);
            auto& record = exception_types_.at(id - 1);
            if (failure.hresult) record.hresult = failure.hresult;
            const uint32_t msg_id = failure.has_message ? strings_.create(failure.message) : 0u;
            const uint32_t param_id = !failure.parameter.empty() ? strings_.create(failure.parameter) : 0u;
            const uint32_t actual_id = failure.has_actual ? strings_.create(failure.actual) : 0u;
            record.original = msg_id;
            record.parameter = param_id;
            record.arity = actual_id ? 3 : param_id ? 2 : msg_id ? 1 : 0;
            record.message = exception_text(strings_, fault.reason, msg_id, param_id, actual_id);
            throw Raised{fault, id};
        } catch (const CodecFault& fault) {
            writeback_stack_spans();
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            if (fault.encode) codec_fault(true, fault.index, fault.invalid[0], fault.invalid[1], site);
            const auto invalid = bytes_.create(static_cast<int32_t>(fault.count));
            for (uint32_t i = 0; i < fault.count; ++i)
                bytes_.write(invalid, i, static_cast<uint8_t>(fault.invalid[i]));
            codec_fault(false, fault.index, invalid, 0, site);
        } catch (const io_record::BadArgument& e) {
            writeback_stack_spans();
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            const auto id = exception_id(e.type, site);
            if (!e.name.empty()) exception_types_.at(id - 1).parameter = strings_.create(e.name);
            throw Raised{{6, site.token, site.il, e.type}, id};
        }
#ifdef NOVACLR_BCL_AUDIT
        catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif
    }
