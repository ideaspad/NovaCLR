    // The getter runs on the same instruction allowance and static scope
    // as its caller. Publish the closed singleton only after successful IL.
    Word default_comparer(const Method& caller, const Instruction& site, uint32_t depth) {
        const auto& getter = *plan.comparer;
        if (!stores || !stores->caller || !stores->statics) {
            fail(3, caller, site.il, "missing comparer context");
            return {};
        }
        const auto identity = getter.type().token + 1u;
        auto& field = stores->statics->field(getter.image(), getter.field_key());
        if (field.id && (field.kind != Kind::IntComparer || field.id != identity)) {
            fail(3, caller, site.il, "invalid array comparer identity");
            return {};
        }
        uint64_t budget = options.budget - result.steps;
        LinkedTimeDefault::Trace nested;
        if (options.on_enter) options.on_enter(options.user, getter.getter(), depth + 1);
        try {
            getter.invoke(*stores->caller, field.id != 0, budget, options.max_depth - depth,
                          trace ? &nested : nullptr);
        } catch (const metadata::ParseError& error) {
            result.steps = options.budget - budget;
            fail(error.status, getter.getter(), 0, error.reason);
            return {};
        }
        result.steps = options.budget - budget;
        for (const auto& entry : nested) event(*entry.caller, *entry.site, *entry.callee, entry.kind);
        field.id = identity;
        field.kind = Kind::IntComparer;
        return {K::Comparer, identity};
    }

    bool float_compare(uint32_t op, Frame& frame) {
        const auto right = frame.pop(K::Floating);
        const auto left = frame.pop(K::Floating);
        const auto kind = plan.floating_kind();
        return !binder && numeric_binary(op, {kind, left.value}, {kind, right.value}).bits != 0;
    }

    // Only a branch can consume a box in this closed value-type graph.
    // It cannot escape the frame or be confused with a caller object ID.
    Word comparer_operand(const Method& method, const Instruction& ins, Frame& frame) {
        if (binder) {
            const auto type = metadata::read_type_spec(binder->core.pe, binder->t, ins.operand, {1, 0}).type;
            require(variable(type), "wrong comparer element variable");
        }
        if (ins.op == 0x8c) {
            (void)frame.pop(K::Floating);
            return {K::Box, 1, true};
        }
        const auto index = bits(frame.pop(K::Integer));
        (void)frame.pop(K::Array);
        if (!binder && index >= extent) {
            fail(3, method, ins.il, "invalid comparer index");
            return {};
        }
        if (ins.op == 0x8f) return {K::Byref, index};
        return {K::Floating, binder ? 0 : load(index)};
    }
