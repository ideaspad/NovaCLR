    // Linked state constructors are straight-line and have no locals. A
    // borrowed address for initobj is permitted only for this BitStack.
    uint32_t json_assigned_ = 0;

    void json_write_field(const Instruction& ins, const LinkedEdge& edge) {
        if (!valid_linked_value_edge(*linked_, ins, edge)) reject("invalid JSON state field");
        const auto index = json_part_index(edge.field);
        if (index >= json_part_count || (json_assigned_ & (1u << index)) || !state_.needs_ctor)
            reject("duplicate or invalid JSON state field");
        const auto& sig = edge.signature;
        if (ins.op == 0xfe15) {
            const auto address = take(sig.parameters.at(0));
            if (address.type.kind != Kind::LinkedJsonStackAddress || address.origin != 1 ||
                address.access != Access::Writable || address.lifetime != Lifetime::Frame ||
                address.slot_address || edge.field != LinkedField::JsonStack)
                reject("invalid JSON stack initialization");
        } else {
            if (ins.op == 0x7d) take(sig.parameters.at(1));
            const auto self = pop(Use::ConstructorReceiver);
            if (self.type != Type{Kind::JsonStateAddress} || !self.current_this || self.origin != 1 ||
                self.lifetime != Lifetime::Frame || self.access != Access::Writable || !self.uninitialized_this)
                reject("invalid JSON state destination");
            if (ins.op == 0x7c) {
                push({sig.result, Lifetime::Frame, Access::Writable, false, 1});
                return;
            }
        }
        json_assigned_ |= 1u << index;
        state_.needs_ctor = json_assigned_ != ((1u << json_part_count) - 1);
    }

    void json_snapshot_call(const Instruction& ins, const LinkedEdge& edge) {
        if (!valid_linked_internal_call(*linked_, ins, edge)) reject("invalid JSON snapshot call");
        const auto& sig = edge.signature;
        if (edge.kind == LinkedKind::ValueCtor) {
            linked_operand(ins, 0x73);
            if (!valid_value_ctor(*edge.target)) reject("invalid JSON state constructor");
            for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) take(*it);
        } else {
            linked_operand(ins, 0x28);
            linked_read(linked_->receiver);
        }
        push({sig.result});
    }
