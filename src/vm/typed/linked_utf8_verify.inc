    // Publication of both writable outputs follows successful return only.
    // SkipInit never writes, and As aliases the first signed destination.
    void parser_edge(const Instruction& ins, const LinkedEdge& edge) {
        linked_operand(ins, 0x28);
        if (!valid_linked_internal_call(*linked_, ins, edge)) reject("invalid parser invocation");
        if (edge.kind == LinkedKind::SkipInitialization || edge.kind == LinkedKind::ReinterpretUnsigned) {
            const auto origin = take_integer_address(edge.signature.parameters.at(0), true, true);
            if (!linked_->utf8_input() || !linked_out_parameter(origin - 1) ||
                (origin != 2 && !(origin == 3 && linked_->utf8_helper())))
                reject("invalid parser output alias");
            if (edge.kind == LinkedKind::ReinterpretUnsigned)
                push({edge.signature.result, Lifetime::Frame, Access::Writable, false, origin});
            return;
        }
        const auto* target = edge.target;
        if (!target) reject("missing parser target");
        if (target->borrowed_span_receiver()) {
            if (target->borrowed_span_item()) take(integer);
            const auto source = take({Kind::ByteSpanAddress});
            const auto origin = linked_->json_parse_integer() ? 2u : 1u;
            if (!source.slot_address || source.access != Access::ReadOnly || source.origin != origin ||
                source.lifetime != Lifetime::Frame || source.current_this ||
                target->borrow->view != Type{Kind::ReadOnlyByteSpan}) reject("invalid parser source");
            if (target->borrowed_span_item()) push({{Kind::ByteAddress}, Lifetime::Frame, Access::ReadOnly, false, 1});
            else if (target->function.method->name == "get_Length" ||
                     (linked_->utf8_tag() == 11 && target->function.method->name == "get_IsEmpty")) push({integer});
            else reject("invalid parser span operation");
            return;
        }
        if (target->utf8_input()) {
            if (target->function.signature.parameters.size() == 4) take(integer);
            const auto consumed = take_integer_address({Kind::ByRef}, true, true);
            size_t value = 0;
            const auto output = target->function.signature.parameters.at(1);
            if (target->utf8_hex() && linked_->utf8_tag() != target->utf8_tag()) {
                // Only Unsafe.As<TSigned,TUnsigned> can have produced this
                // writable alias. Keep the original signed assignment slot.
                const auto address = output == linked_u4_address ? take(output, true) : take_declared(output, true);
                if (address.slot_address || address.lifetime != Lifetime::Frame || address.current_this ||
                    address.access != Access::Writable || address.origin != 2 || !linked_out_parameter(1))
                    reject("missing reinterpreted parser output");
                value = address.origin;
            } else value = take_integer_address(output, true, true);
            const auto source = take({Kind::ReadOnlyByteSpan});
            const auto first = linked_->json_parse_integer() ? 2u : 1u;
            if (source.origin != first || source.lifetime != Lifetime::Frame || source.access != Access::ReadOnly ||
                source.slot_address || !value || !consumed) reject("invalid parser input borrow");
            assign_integer_origin(value);
            assign_integer_origin(consumed);
            push({integer});
            return;
        }
        if (target->utf8_helper() || target->utf8_formats()) {
            for (auto it = edge.signature.parameters.rbegin(); it != edge.signature.parameters.rend(); ++it) take(*it);
            if (edge.signature.result == integer) push({integer});
            return;
        }
        if (!linked_->utf8_hex()) reject("unexpected parser target");
        if (target->function.signature.result == linked_byte_span) {
            push(linked_span_slot(linked_byte_span));
            return;
        }
        if (!edge.signature.instance || edge.signature.result != Type{Kind::LinkedU32Reference})
            reject("invalid parser lookup");
        take(integer);
        linked_read(linked_byte_span_address);
        push(linked_span_slot(linked_byte_reference));
    }
