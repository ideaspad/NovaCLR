    // Keep caller arguments on the scanned stack until the linked System.IO.Path
    // CoreLib IL completes. Returned ReadOnlySpan<char> slices stay rooted in
    // the caller's original owner without exposing temporary buffers.
    void linked_path_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                          const LinkedPath& graph) {
        const auto& target = graph.target();
        const auto& sig = bound.signature;
        const auto arity = sig.parameters.size();
        const auto size = frame.stack.size();
        if (ins.op != 0x28 || ins.constraint || ins.tail || bound.method != ins.operand ||
            sig.instance || bound.owner != Type{} || arity != target.parameter_count || size < arity)
            site.error(3, "invalid linked path dispatch");
        const auto first = size - arity;
        const bool try_join = !sig.parameters.empty() && sig.parameters.back().kind == Kind::ByRef;
        std::vector<LinkedPath::Input> inputs;
        inputs.reserve(arity);
        for (size_t i = 0; i < arity; ++i) {
            const auto& value = frame.stack[first + i];
            const auto expected = sig.parameters[i].kind;
            if (expected == Kind::ByRef) {
                inputs.push_back({Kind::ByRef, 0, 0, 0});
                continue;
            }
            if (expected == Kind::String) {
                if (value.kind != Kind::String && (value.kind != Kind::Null || value.bits))
                    site.error(3, "invalid linked path string operand");
                inputs.push_back({Kind::String, value.bits, 0, 0});
            } else if (expected == Kind::StringArray) {
                if (value.kind != Kind::StringArray && (value.kind != Kind::Null || value.bits))
                    site.error(3, "invalid linked path string array operand");
                inputs.push_back({Kind::StringArray, value.bits, 0, 0});
            } else if (expected == Kind::ReadOnlyCharSpan || expected == Kind::CharSpan) {
                if (value.kind != expected) site.error(3, "invalid linked path char span operand");
                if (expected == Kind::CharSpan && value.read_only)
                    site.error(3, "readonly linked path destination span");
                if (expected == Kind::CharSpan) {
                    if (value.bits) {
                        const auto length = chars_.size(value.bits);
                        if (value.index > length || value.count > length - value.index)
                            site.error(3, "invalid linked path destination span bounds");
                    } else if (value.index || value.count) {
                        site.error(3, "invalid empty linked path destination span");
                    }
                } else {
                    chars_.view(value.bits, value.index, value.count, strings_);
                }
                inputs.push_back({expected, value.bits, value.index, value.count});
            } else if (expected == Kind::ReadOnlyStringSpan) {
                if (value.kind != Kind::ReadOnlyStringSpan)
                    site.error(3, "invalid linked path string span operand");
                const auto length = value.bits ? static_cast<uint32_t>(strings_.array_length(value.bits)) : 0u;
                if (value.index > length || value.count > length - value.index)
                    site.error(3, "invalid linked path string span bounds");
                inputs.push_back({Kind::ReadOnlyStringSpan, value.bits, value.index, value.count});
            } else {
                site.error(3, "unsupported linked path operand kind");
            }
        }
        if (frames_.size() >= depth_ || !remaining_) site.error(7, "linked path depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());
        LinkedPath::Trace trace;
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
        LinkedPath::Output output{};
        try {
            output = graph.execute(inputs, strings_, chars_, interpolation_statics_,
                                   remaining_, available, trace, resource);
        } catch (const LinkedPath::Failure& failure) {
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
        if (try_join) {
            write(frame.stack[first + arity - 1], Value::number(output.chars_written), site);
            frame.stack.resize(first);
            frame.stack.push_back(Value::number(output.value != 0));
            return;
        }
        if (sig.result.kind == Kind::ReadOnlyCharSpan) {
            Value view{};
            view.kind = Kind::ReadOnlyCharSpan;
            if (!output.empty_span) {
                if (output.value >= arity) site.error(3, "invalid linked path span result");
                view = frame.stack[first + output.value];
                if (output.offset > view.count || output.count > view.count - output.offset)
                    site.error(3, "linked path span slice out of range");
                view.index += output.offset;
                view.count = output.count;
            }
            frame.stack.resize(first);
            frame.stack.push_back(view);
            return;
        }
        frame.stack.resize(first);
        frame.stack.push_back({output.value, sig.result.kind});
    }
