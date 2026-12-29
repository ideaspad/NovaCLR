    // Keep caller operands rooted on the scanned frame stack across CoreLib IL.
    void string_ops_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                         const LinkedStringOps& graph) {
        const auto arity = bound.signature.parameters.size();
        const auto total = arity + (bound.signature.instance ? 1u : 0u);
        const auto size = frame.stack.size();
        if ((ins.op != 0x28 && ins.op != 0x6f) || ins.constraint || ins.tail || bound.method != ins.operand ||
            bound.signature.instance != graph.is_instance() || arity != graph.parameter_count() ||
            size < total ||
            bound.signature.result != Type{graph.returns_array() ? Kind::StringArray : Kind::String})
            site.error(3, "invalid linked string op dispatch");
        const auto first = size - total;
        if (bound.signature.instance) {
            const auto receiver = frame.stack[first];
            if (ins.op == 0x6f) site.nonnull(receiver);
            if (receiver.kind != Kind::String && (receiver.kind != Kind::Null || receiver.bits))
                site.error(3, "invalid linked string op receiver");
        }
        if (frames_.size() >= depth_ || !remaining_) site.error(7, "string op depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());

        std::vector<LinkedStringOps::Input> inputs;
        inputs.reserve(total);
        if (bound.signature.instance) {
            LinkedStringOps::Input in{};
            in.kind = LinkedStringOps::Input::Kind::String;
            in.id = frame.stack[first].bits;
            inputs.push_back(in);
        }
        for (size_t i = 0; i < arity; ++i) {
            const auto value = frame.stack[first + (bound.signature.instance ? 1u : 0u) + i];
            const auto expected = bound.signature.parameters[i].kind;
            LinkedStringOps::Input in{};
            if (expected == Kind::I32) {
                if (value.kind != Kind::I32) site.error(3, "invalid linked string int operand");
                in.kind = LinkedStringOps::Input::Kind::Int;
                in.id = value.bits;
            } else if (expected == Kind::String) {
                if (value.kind != Kind::String && (value.kind != Kind::Null || value.bits))
                    site.error(3, "invalid linked string operand");
                in.kind = LinkedStringOps::Input::Kind::String;
                in.id = value.bits;
            } else if (expected == Kind::CharArray) {
                if (value.kind != Kind::CharArray && (value.kind != Kind::Null || value.bits))
                    site.error(3, "invalid linked char array operand");
                in.kind = LinkedStringOps::Input::Kind::CharArray;
                in.id = value.bits;
            } else if (expected == Kind::StringArray) {
                if (value.kind != Kind::StringArray && (value.kind != Kind::Null || value.bits))
                    site.error(3, "invalid linked string array operand");
                in.kind = LinkedStringOps::Input::Kind::StringArray;
                in.id = value.bits;
            } else if (expected == Kind::ReadOnlyCharSpan) {
                if (value.kind != Kind::ReadOnlyCharSpan) site.error(3, "invalid linked char span operand");
                in.kind = LinkedStringOps::Input::Kind::CharSpan;
                in.chars = chars_.view(value.bits, value.index, value.count, strings_);
            } else if (expected == Kind::ReadOnlyStringSpan) {
                if (value.kind != Kind::ReadOnlyStringSpan) site.error(3, "invalid linked string span operand");
                const auto len = value.bits ? static_cast<uint32_t>(strings_.array_length(value.bits)) : 0u;
                if (value.index > len || value.count > len - value.index)
                    site.error(3, "invalid linked string span range");
                in.kind = LinkedStringOps::Input::Kind::StringSpan;
                in.id = value.bits;
                in.offset = value.index;
                in.length = value.count;
            } else {
                site.error(3, "unsupported linked string op operand");
            }
            inputs.push_back(in);
        }

        LinkedStringOps::Trace trace;
        const auto resource = [&](const Module& source, uint32_t key) {
            return linked_resource_id(source, graph.image(), key, site);
        };
#ifdef NOVACLR_BCL_AUDIT
        const auto& target = graph.target();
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
            result = graph.execute(inputs, strings_, chars_, remaining_, available, trace, resource);
        } catch (const LinkedStringOps::Failure& failure) {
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
            uint32_t suffix = 0;
            if (failure.has_actual) {
                error.arity = 3;
                error.actual = {storage_.box(static_cast<int32_t>(failure.actual)), Kind::Object};
                suffix = integer_text(strings_, failure.actual);
            } else if (failure.parameter && failure.message) {
                error.arity = 2;
            } else if (failure.parameter || failure.message) {
                error.arity = 1;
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
        frame.stack.push_back({result, graph.returns_array() ? Kind::StringArray : Kind::String});
    }
