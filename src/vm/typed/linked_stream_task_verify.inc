    void linked_stream_task(const Instruction& ins, const LinkedEdge& edge) {
        if (!valid_stream_task_edge(*linked_, ins, edge)) reject("invalid stream task projection");
        if (ins.is_volatile) {
            const metadata::ByteReader reader(module_.image.bytes, {method_.il_offset, method_.il_size});
            const auto at = method_.il_offset + ins.il;
            if (ins.il > method_.il_size || method_.il_size - ins.il < 7 ||
                reader.read8(at) != 0xfe || reader.read8(at + 1) != 0x13 ||
                reader.read8(at + 2) != 0x7b || reader.read32(at + 3) != ins.operand)
                reject("invalid volatile cancellation state");
        } else linked_operand(ins, ins.op);
        const auto& sig = edge.signature;
        const auto op = static_cast<LinkedTaskOp>(edge.data.front());
        if (edge.kind == LinkedKind::TaskInitialize) {
            const auto dest = take(sig.parameters.front(), true);
            const auto index = arguments_;
            if (dest.origin != index + 1 || dest.lifetime != Lifetime::Frame ||
                dest.access != Access::Writable || !dest.slot_address ||
                declared_.at(index) != Type{op == LinkedTaskOp::InitToken ? Kind::CancelToken : Kind::I32})
                reject("invalid stream task initialization");
            state_.variables.at(index) = {declared_.at(index)};
            return;
        }
        for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it) {
            const auto input = take(*it);
            if (*it == linked_task_cache || it->kind == Kind::CancelAddress) {
                if (input.lifetime != Lifetime::Frame || input.origin != 1 || input.slot_address ||
                    input.access != (*it == linked_task_cache ? Access::Writable : Access::ReadOnly))
                    reject("invalid stream task field borrow");
            } else if (input.type != *it) reject("invalid stream task field type");
        }
        if (op == LinkedTaskOp::CacheAddress)
            push({linked_task_cache, Lifetime::Frame, Access::Writable, false, 1});
        else if (sig.result.kind != Kind::Void) push({sig.result});
    }

    void linked_task_call(const LinkedFunction& target) {
        const auto& sig = target.function.signature;
        for (auto it = sig.parameters.rbegin(); it != sig.parameters.rend(); ++it)
            if (take(*it).type != *it) reject("invalid stream task input");
        if (sig.instance) {
            const auto self = take(target.receiver);
            if (self.type != target.receiver) reject("invalid stream task receiver");
            if (target.receiver == linked_task_cache || target.receiver.kind == Kind::CancelAddress) {
                const bool cache = target.receiver == linked_task_cache;
                const auto origin = cache || !linked_->task_override() ? 1u :
                                    linked_->slots.parameters.size() + 1u;
                if (self.lifetime != Lifetime::Frame || self.origin != origin ||
                    self.access != (cache ? Access::Writable : Access::ReadOnly) || self.slot_address == cache)
                    reject("invalid stream task receiver borrow");
            }
        }
        push({sig.result});
    }
