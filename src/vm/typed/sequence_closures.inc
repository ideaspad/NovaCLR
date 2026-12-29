    // The original CombinePredicates / CombineSelectors bodies allocate and
    // initialize a fresh display class. Only the two bound Func values and
    // the method found by ldftn outlive that activation.
    void new_closure(SequenceFrame& f, const Edge& edge, uint32_t depth) {
        f.require(projection && edge.local && !building.program);
        building = {};
        building.program = projection->program;
        building.predicate = projection->program->predicate;
        const auto result = run(*edge.local, {{{Tag::Closure}}}, depth - 1);
        f.require(result.kind == Tag::Empty);
        f.push({Tag::Closure});
    }

    const SequenceProjection::Closure& closure(SequenceFrame& f, uint64_t handle) const {
        f.require(projection && handle >= SequenceProjection::combined);
        const auto index = handle - SequenceProjection::combined;
        f.require(index < projection->closures.size());
        return projection->closures[static_cast<size_t>(index)];
    }

    void capture_field(SequenceFrame& f, uint32_t op, Operation field) {
        const bool first = field == Operation::CaptureFirst;
        if (op == 0x7d) {
            auto& slot = first ? building.first : building.second;
            f.require(building.program && !slot);
            slot = f.pop(building.predicate ? Tag::Predicate : Tag::Selector).bits;
            f.require(slot && !f.pop(Tag::Closure).bits);
            return;
        }
        f.require(op == 0x7b);
        const auto& value = closure(f, f.pop(Tag::Closure).bits);
        f.require(value.target && value.target->fn.method == &f.method);
        f.push({value.predicate ? Tag::Predicate : Tag::Selector, first ? value.first : value.second});
    }

    void bind_closure(SequenceFrame& f) {
        f.require(projection && building.program && building.target && building.first && building.second);
        f.require(f.pop(Tag::Function).bits == building.target->fn.method->token && !f.pop(Tag::Closure).bits);
        const auto handle = SequenceProjection::combined + projection->closures.size();
        const auto kind = building.predicate ? Tag::Predicate : Tag::Selector;
        projection->closures.push_back(std::move(building));
        f.push({kind, handle});
    }

    bool invoke_closure(SequenceFrame& f, const Instruction& ins, uint32_t depth) {
        if (!projection || f.stack.size() < 2) return false;
        const auto receiver = f.stack[f.stack.size() - 2];
        if ((receiver.kind != Tag::Selector && receiver.kind != Tag::Predicate) ||
            receiver.bits < SequenceProjection::combined) return false;
        const auto& value = closure(f, receiver.bits);
        f.require(value.program && value.target && value.predicate == (receiver.kind == Tag::Predicate));
        const auto argument = f.pop(Tag::Integer);
        f.pop(receiver.kind);
        const auto& fn = value.target->fn;
        f.require(fn.origin == &graph.linq.image);
        const auto record = [&](const char* event) {
            if (audit) audit(f.image, f.method, ins.il, ins.operand, *fn.origin, *fn.method, event);
        };
        if (depth < 2) f.fail(7, "sequence call depth limit");
        record("enter");
        try {
            const auto result = run(*value.target, {{{Tag::Closure, receiver.bits}, argument}}, depth - 1);
            f.require(result.kind != Tag::Empty);
            f.push(result);
            record("return");
        } catch (...) {
            record("unwind");
            throw;
        }
        return true;
    }
