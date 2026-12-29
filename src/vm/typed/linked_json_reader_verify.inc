    // Each basic block carries its initialized field mask. A branch may skip
    // an options mutation, but may not skip initializing any reader field.
    void reader_mark(uint32_t index) {
        static_assert(json_reader_count < 32);
        if (index >= json_reader_count || !state_.needs_ctor ||
            (state_.initialized_fields & (1u << index))) reject("invalid reader field assignment");
        state_.initialized_fields |= 1u << index;
        state_.needs_ctor = state_.initialized_fields != (1u << json_reader_count) - 1;
    }

    void reader_self() {
        const auto self = pop(Use::ConstructorReceiver);
        if (self.type != Type{Kind::JsonReaderAddress} || !self.current_this || self.origin != 1 ||
            self.lifetime != Lifetime::Frame || self.access != Access::Writable || !self.uninitialized_this)
            reject("invalid reader destination");
    }

    void reader_edge(const Instruction& ins, const LinkedEdge& edge) {
        const auto& sig = edge.signature;
        if (edge.kind == LinkedKind::Box) {
            linked_operand(ins, 0x8c);
            if (!linked_->json_token_error() || !valid_linked_value_edge(*linked_, ins, edge))
                reject("invalid JSON enum box");
            take(sig.parameters.front());
            Slot box{sig.result};
            box.linked_box = ins.operand;
            push(box);
            return;
        }
        if (edge.target || edge.service) {
            linked_operand(ins, ins.op == 0x73 ? 0x73 : 0x28);
            if (!valid_linked_internal_call(*linked_, ins, edge)) reject("invalid JSON reader invocation");
            if (edge.kind == LinkedKind::Format) {
                if (!linked_->json_token_error() || !edge.service) reject("invalid JSON token format");
                if (sig.parameters.size() == 3) take({Kind::String});
                if (!take({Kind::Object}).linked_box) reject("missing JSON token box");
                take({Kind::String});
            } else {
                for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
            }
            if (sig.instance) {
                if (!edge.target) reject("invalid reader target");
                const auto& callee = *edge.target;
                if (callee.reader_ctor()) {
                    reader_self();
                    if (!valid_value_ctor(callee) || state_.initialized_fields)
                        reject("invalid reader constructor chain");
                    state_.needs_ctor = false;
                } else if (callee.reader_writer()) {
                    reader_self();
                    if (callee.edges.size() != 1 || callee.edges.begin()->second.kind != LinkedKind::StoreField)
                        reject("invalid reader assignment");
                    reader_mark(json_part_index(callee.edges.begin()->second.field));
                } else {
                    const auto options = take({Kind::JsonReadSettingsAddress});
                    if (options.lifetime != Lifetime::Frame || options.access != Access::Writable ||
                        options.origin != 1 || options.slot_address) reject("invalid reader options");
                }
            }
        } else {
            if (!valid_linked_value_edge(*linked_, ins, edge)) reject("invalid reader field");
            if (linked_->json_span_empty()) {
                if (ins.op == 0x12) {
                    push({sig.result, Lifetime::Frame, Access::Writable, false, 1});
                    return;
                }
                if (ins.op == 0xfe15) {
                    const auto local = take(sig.parameters.at(0));
                    if (local.origin != 1 || local.access != Access::Writable ||
                        local.lifetime != Lifetime::Frame) reject("invalid empty span local");
                    state_.initialized_fields = 1;
                } else if (!state_.initialized_fields) reject("uninitialized empty span");
            } else if (ins.op == 0xfe15) {
                const auto dest = take(sig.parameters.at(0));
                if (dest.origin != 1 || !dest.address_element || dest.address_element > json_reader_count ||
                    dest.access != Access::Writable ||
                    dest.lifetime != Lifetime::Frame || dest.slot_address) reject("invalid reader initobj");
                reader_mark(dest.address_element - 1u);
            } else if (!sig.parameters.empty()) {
                if (ins.op == 0x7d) take(sig.parameters.at(1));
                if (sig.parameters.front() == Type{Kind::JsonState} || linked_->reader_writer()) {
                    take(sig.parameters.front());
                } else {
                    reader_self();
                    const auto index = json_part_index(edge.field);
                    if (index >= json_reader_count) reject("invalid reader field index");
                    if (ins.op == 0x7d) reader_mark(index);
                    else if (ins.op == 0x7c && sig.result.kind == Kind::LinkedJsonFieldAddress) {
                        Slot field{sig.result, Lifetime::Frame, Access::Writable, false, 1};
                        field.address_element = static_cast<uint8_t>(index + 1);
                        push(field);
                        return;
                    } else if (!(state_.initialized_fields & (1u << index))) {
                        reject("uninitialized reader field");
                    } else if (ins.op == 0x7c) {
                        push({sig.result, Lifetime::Frame, Access::Writable, false, 1});
                        return;
                    }
                }
            }
        }
        if (edge.kind == LinkedKind::Construct) {
            if (linked_->json_format_error()) {
                if (!edge.service || edge.service->type != "System.FormatException" ||
                    sig.result != Type{Kind::Exception}) reject("invalid JSON format exception");
                push({exception_element()});
                return;
            }
            if (!linked_->json_error_helper() || function_.signature.result.kind != Kind::Exception ||
                sig.result.kind != Kind::Exception) reject("invalid reader exception construction");
            push({function_.signature.result});
        } else if (sig.result != Type{}) push({sig.result});
    }
