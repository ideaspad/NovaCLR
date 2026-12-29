    // Keep all caller arguments on the scanned stack throughout the nested
    // CoreLib Hex execution. Unpublished strings are discarded on any fault.
    void convert_hex_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                          const LinkedConvertHex& graph) {
        const auto& target = graph.target();
        const auto arity = bound.signature.parameters.size();
        const auto size = frame.stack.size();
        if (ins.op != 0x28 || ins.constraint || ins.tail || bound.method != ins.operand ||
            !graph.matches_call(bound) || arity != target.parameter_count || size < arity)
            site.error(3, "invalid convert hex dispatch");
        if (frames_.size() >= depth_ || !remaining_) site.error(7, "convert hex depth or fuel limit");
        const auto first = size - arity;
        LinkedConvertHex::Input input{};
        std::array<Value, 2> out_args{};
        uint32_t out_count = 0;

        const auto bind_byte_view = [&](const Value& val, bool dest) -> LinkedConvertHex::ByteView {
            if (val.frame || val.field || val.list_span || val.high || val.sql_present ||
                (dest ? (val.kind != Kind::ByteSpan || val.read_only)
                      : (val.kind != Kind::ReadOnlyByteSpan && val.kind != Kind::ByteSpan)))
                site.error(3, "invalid convert hex byte span");
            const auto limit = val.stack_backed ? blocks_.size(val.bits) :
                               val.bits ? bytes_.size(val.bits) : 0u;
            if (val.index > limit || val.count > limit - val.index)
                site.error(3, "invalid convert hex byte span bounds");
            const auto view = borrowed_view(val, site);
            LinkedConvertHex::ByteView bv{};
            bv.length = view.length;
            bv.read = [get = view.get](uint32_t i) { return static_cast<uint8_t>(get(i)); };
            if (dest) {
                bv.write = [set = view.set](uint32_t i, uint8_t v) { set(i, v); };
            }
            return bv;
        };

        const auto bind_char_view = [&](const Value& val, bool dest) -> LinkedConvertHex::CharView {
            if (val.frame || val.field || val.list_span || val.high || val.sql_present ||
                val.stack_backed ||
                (dest ? (val.kind != Kind::CharSpan || val.read_only)
                      : (val.kind != Kind::ReadOnlyCharSpan && val.kind != Kind::CharSpan)))
                site.error(3, "invalid convert hex char span");
            if (dest) {
                const auto limit = val.bits ? chars_.size(val.bits) : 0u;
                if (val.index > limit || val.count > limit - val.index)
                    site.error(3, "invalid convert hex char span bounds");
            } else {
                (void)chars_.view(val.bits, val.index, val.count, strings_);
            }
            return {val.bits, val.index, val.count, !dest};
        };

        for (size_t i = 0; i < arity; ++i) {
            const auto& val = frame.stack[first + i];
            const auto expected = bound.signature.parameters[i].kind;
            switch (expected) {
            case Kind::ByteArray:
                if (val.kind != Kind::ByteArray && (val.kind != Kind::Null || val.bits))
                    site.error(3, "invalid convert hex byte array");
                input.handle = val.bits;
                break;
            case Kind::String:
                if (val.kind != Kind::String && (val.kind != Kind::Null || val.bits))
                    site.error(3, "invalid convert hex string");
                input.handle = val.bits;
                break;
            case Kind::I32:
                if (val.kind != Kind::I32) site.error(3, "invalid convert hex integer");
                if (i == 1) input.first = val.bits;
                else input.second = val.bits;
                break;
            case Kind::ReadOnlyByteSpan:
                input.source_bytes = bind_byte_view(val, false);
                break;
            case Kind::ByteSpan:
                input.dest_bytes = bind_byte_view(val, true);
                break;
            case Kind::ReadOnlyCharSpan:
                input.source_chars = bind_char_view(val, false);
                break;
            case Kind::CharSpan:
                input.dest_chars = bind_char_view(val, true);
                break;
            case Kind::ByRef:
                if (val.kind != Kind::ByRef || val.read_only || out_count >= out_args.size())
                    site.error(3, "invalid convert hex output reference");
                out_args[out_count++] = val;
                break;
            default:
                site.error(3, "unsupported convert hex operand");
            }
        }

        const auto available = depth_ - static_cast<uint32_t>(frames_.size());
        LinkedConvertHex::Host host{strings_, bytes_, chars_, remaining_, available};
        host.resource = [&](const Module& source, uint32_t key) {
            return linked_resource_id(source, graph.image(), key, site);
        };
        host.array_empty = [&](const LinkedArrayEmpty& empty_graph) {
            return run_array_factory(empty_graph, site).bits;
        };
        host.allocate_bytes = [&](uint32_t length) {
            return bytes_.create(static_cast<int32_t>(length));
        };
        host.read_out = [&](uint32_t idx) -> int32_t {
            if (idx >= out_count) site.error(3, "invalid convert hex out read");
            return slot(out_args[idx], site).integer();
        };
        host.write_out = [&](uint32_t idx, int32_t value) {
            if (idx >= out_count) site.error(3, "invalid convert hex out write");
            write(out_args[idx], Value::number(value), site);
        };
        if (state_.arrays) {
            host.closure_slot = [&](uint32_t owner_tok, uint32_t field_tok) -> uint32_t& {
                return state_.arrays->framework().wide_fields(graph.image(), owner_tok).values[field_tok][0];
            };
        }
#ifdef NOVACLR_BCL_AUDIT
        host.trace = [&](const Method& caller, const Instruction& edge, const Method& callee, const char* event) {
            const auto offset = edge.il + (edge.constraint ? 6u : 0u);
            if (!event) {
                priority_trace(caller.type.c_str(), caller.name.c_str(), caller.token, offset, edge.op, edge.operand);
                return;
            }
            const auto* hash = graph.image().sha256.data();
            priority_linked(hash, caller.token, offset, edge.operand, hash, callee.token,
                            callee.type.c_str(), callee.name.c_str(), event);
        };
        host.trace_throw = [&](const Method& caller, uint32_t il_offset) {
            const auto* hash = graph.image().sha256.data();
            priority_linked(hash, caller.token, il_offset, 0u, hash, caller.token,
                            caller.type.c_str(), caller.name.c_str(), "throw");
        };
        host.trace_field = [&](const Method& caller, uint32_t il_offset, uint32_t field_tok,
                               const Method& cctor, const char* event) {
            const auto* hash = graph.image().sha256.data();
            priority_linked(hash, caller.token, il_offset, field_tok, hash, cctor.token,
                            cctor.type.c_str(), cctor.name.c_str(), event);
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
            result = graph.execute(input, host);
        } catch (const LinkedConvertHex::Failure& failure) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            auto fault = static_cast<const ir::Error&>(failure);
            fault.caller_image = plan_.image;
            fault.caller_token = frame.function->method->token;
            fault.caller_il = ins.il;
            const auto id = exception_id(fault.reason, site);
            auto& error = exception_types_.at(id - 1);
            const std::string_view type = fault.reason;
            if (type == "System.FormatException") {
                error.arity = failure.message ? 1 : 0;
                error.original = failure.message;
                error.message = exception_text(strings_, fault.reason, error.original, 0, 0);
            } else if (type == "System.ArgumentNullException") {
                error.arity = failure.parameter ? 1 : 0;
                error.parameter = failure.parameter;
                error.message = exception_text(strings_, fault.reason, 0, error.parameter, 0);
            } else if (type == "System.ArgumentOutOfRangeException") {
                error.arity = failure.has_actual ? 3 : failure.message ? 2 : failure.parameter ? 1 : 0;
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
        frame.stack.resize(first);
        switch (graph.result_kind()) {
        case LinkedConvertHex::ResultKind::String:
            frame.stack.push_back({result, Kind::String});
            break;
        case LinkedConvertHex::ResultKind::ByteArray:
            frame.stack.push_back({result, Kind::ByteArray});
            break;
        case LinkedConvertHex::ResultKind::Boolean:
            frame.stack.push_back(Value::number(result != 0));
            break;
        case LinkedConvertHex::ResultKind::OperationStatus:
            frame.stack.push_back(Value::number(static_cast<int32_t>(result)));
            break;
        }
    }
