    void binary_primitive_call(Frame& frame, const Instruction& ins, Location site, const Call& bound,
                               const std::vector<Value>& args) {
        const auto* graph = plan_.dependencies
            ? plan_.dependencies->binary_primitive(*plan_.image, ins.operand) : nullptr;
        if (!graph || ins.op != 0x28 || bound.method != ins.operand ||
            args.size() != bound.signature.parameters.size())
            site.error(3, "invalid linked binary primitive site");
        const auto& request = graph->request();
        using Op = BinaryPrimitiveRequest::Op;
        LinkedBinaryPrimitives::Span view;
        uint64_t input_low = 0, input_high = 0;
        if (request.op == Op::Reverse) {
            const auto& val = args.at(0);
            input_low = val.numeric().bits;
            input_high = uint64_t{val.index} | (uint64_t{val.count} << 32);
        } else {
            const auto& first = args.at(0);
            const bool write_op = request.op == Op::Write || request.op == Op::TryWrite;
            if (write_op ? (first.kind != Kind::ByteSpan || first.read_only)
                         : (first.kind != Kind::ReadOnlyByteSpan))
                site.error(3, "invalid binary primitive span");
            const auto available = first.stack_backed ? blocks_.size(first.bits)
                                                      : first.bits ? bytes_.size(first.bits) : 0u;
            if (first.index > available || first.count > available - first.index)
                site.error(3, "invalid byte span");
            view.length = first.count;
            view.read_byte = [this, first, site](uint32_t offset) -> uint8_t {
                if (offset >= first.count) site.error(3, "byte span read out of bounds");
                return first.stack_backed
                    ? static_cast<uint8_t>(blocks_.read(first.bits, first.index + offset, 1))
                    : bytes_.read(first.bits, first.index + offset);
            };
            if (write_op) {
                view.write_byte = [this, first, site](uint32_t offset, uint8_t b) {
                    if (offset >= first.count) site.error(3, "byte span write out of bounds");
                    if (first.stack_backed) blocks_.write(first.bits, first.index + offset, 1, b);
                    else bytes_.write(first.bits, first.index + offset, b);
                };
                const auto& data = args.at(1);
                input_low = data.numeric().bits;
                input_high = uint64_t{data.index} | (uint64_t{data.count} << 32);
            }
        }
        if (frames_.size() >= depth_) site.error(7, "binary primitive call depth");
        LinkedBinaryPrimitives::Observer observer = nullptr;
#ifdef NOVACLR_BCL_AUDIT
        observer = [](const Image& image, const Method& caller, const Instruction& call,
                      const Method& callee, const char* event) {
            const auto* hash = image.sha256.data();
            priority_linked(hash, caller.token, call.il, call.operand, hash, callee.token,
                            callee.type.c_str(), callee.name.c_str(), event);
        };
        linked_event(frame, ins, graph->image(), graph->target(), "enter");
        const auto leave = [&](bool failed) {
            const auto& method = graph->target();
            linked_event(frame, ins, graph->image(), method, failed ? "unwind" : "return");
            priority_trace(method.type.c_str(), method.name.c_str(), frame.function->method->token,
                           ins.il, failed ? 0x20001u : 0x20000u, method.token);
        };
#endif
        try {
            const auto result = graph->run(view, input_low, input_high, remaining_,
                                           depth_ - static_cast<uint32_t>(frames_.size()), observer);
            if (request.op == Op::TryRead) {
                auto value = Value::from({request.scalar_kind(), result.out_low});
                value.index = static_cast<uint32_t>(result.out_high);
                value.count = static_cast<uint32_t>(result.out_high >> 32);
                const auto output = args.at(1);
                if (value.kind == Kind::I32) {
                    write(output, value, site);
                } else {
                    if (!output.frame || output.kind != Kind::NativeAddress || output.read_only)
                        site.error(3, "invalid binary output slot");
                    slot(output, site) = value;
                }
                frame.stack.push_back(Value::number(static_cast<int32_t>(result.low)));
            } else if (request.op == Op::TryWrite) {
                frame.stack.push_back(Value::number(static_cast<int32_t>(result.low)));
            } else if (request.op == Op::Read || request.op == Op::Reverse) {
                auto value = Value::from({bound.signature.result.kind, result.low});
                value.index = static_cast<uint32_t>(result.high);
                value.count = static_cast<uint32_t>(result.high >> 32);
                frame.stack.push_back(value);
            }
        } catch (const LinkedBinaryPrimitives::Failure& failure) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            auto fault = static_cast<const ir::Error&>(failure);
            fault.caller_image = plan_.image;
            fault.caller_token = frame.function->method->token;
            fault.caller_il = ins.il;
            const auto id = exception_id(fault.reason, site);
            if (!failure.parameter.empty()) {
                auto& record = exception_types_.at(id - 1);
                record.arity = 1;
                record.parameter = strings_.create(failure.parameter);
                record.original = 0u;
                record.message = exception_text(strings_, fault.reason, 0u, record.parameter);
            }
            throw Raised{fault, id};
        }
#ifdef NOVACLR_BCL_AUDIT
        catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif
    }
