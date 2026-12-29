    // All memory, segment and ValueTask addresses are frame-local. Only the
    // typed results may leave the edge. The buffer borrow tracks argument 1.
    void linked_stream_memory(const Instruction& ins, const LinkedEdge& edge) {
        using Op = StreamMemoryOp;
        if (!valid_stream_memory_edge(*linked_, ins, edge)) reject("invalid stream memory binding");
        linked_operand(ins, ins.op);
        const auto op = static_cast<Op>(edge.data.front());
        const auto& sig = edge.signature;
        const auto slot = [&](Type type, size_t position, bool write, bool readonly = false) {
            const auto value = take(type, write);
            if (value.type != type || !value.slot_address || value.lifetime != Lifetime::Frame ||
                value.origin != position + 1 || value.current_this ||
                value.access != (readonly ? Access::ReadOnly : Access::Writable))
                reject("invalid stream memory address");
            if (write) state_.variables.at(position) = {declared_.at(position)};
        };
        const auto memory = [&](Type type) {
            const auto value = take(type);
            if (value.type != type || value.slot_address || value.lifetime != Lifetime::Frame ||
                value.origin != 2 || value.current_this || value.access != Access::ReadOnly)
                reject("invalid stream memory input");
        };
        const auto access = linked_->readonly_array() ? Access::ReadOnly : Access::Writable;
        switch (op) {
        case Op::Initialize:
            slot(sig.parameters.front(), arguments_ + 1, true);
            return;
        case Op::Construct:
            if (take(sig.parameters.front()).type != sig.parameters.front()) reject("invalid ValueTask payload");
            push({sig.result});
            return;
        case Op::Convert:
            memory(sig.parameters.front());
            push({sig.result, Lifetime::Frame, Access::ReadOnly, false, 2});
            return;
        case Op::Span:
            slot(sig.parameters.front(), 1, false, true);
            push({sig.result, Lifetime::Frame, access, false, 2});
            return;
        case Op::Extract:
            slot(sig.parameters.back(), arguments_, true);
            memory(sig.parameters.front());
            push({integer});
            return;
        case Op::Array: case Op::Offset: case Op::Count:
            slot(sig.parameters.front(), arguments_, false);
            if (op == Op::Array) push({sig.result, Lifetime::Frame, access, false, 2});
            else push({integer});
            return;
        }
        reject("invalid stream memory operation");
    }
