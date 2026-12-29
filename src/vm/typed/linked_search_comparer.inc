    // The caller is Array.<...><!!0>. The closed getter and the virtual
    // declaration both name EqualityComparer<!!0>. The implementation then
    // uses a different generic scope, IEquatable<!0> on the numeric value.
    TimeComparerTarget comparer_target{};

    void implicit_slot(uint32_t owner, std::string_view name) const {
        for (uint32_t i = 1; i <= t.count(25); ++i) {
            if (t.get(25, i, 0) != (owner & mask)) continue;
            const auto decl = t.get(25, i, 2);
            const auto row = decl >> 1;
            const auto actual = decl & 1 ? t.string(t.get(10, row, 1)) : t.string(t.get(6, row, 3));
            require(actual != name, "unexpected explicit array comparer override");
        }
    }

    Edge comparer_member(Part id, const Instruction& ins) {
        require(plan.floating() && (id == ArraySlice || id == ComparerIndex), "unexpected array comparer");
        const auto type = parent(ins.operand, id == ArraySlice ? metadata::GenericScope{0, 1}
                                                              : metadata::GenericScope{1, 0});
        const auto& args = type.children;
        const auto owner = args[0].type_token;
        const auto row = ins.operand & mask;
        const auto name = t.string(t.get(10, row, 1));
        const auto blob = t.blob(t.get(10, row, 2));
        require(args.size() == 2, "invalid comparer type arity");
        const auto tag = static_cast<uint8_t>(plan.element);
        if (id == ComparerIndex) {
            const auto slot = metadata::read_type_spec(core.pe, t, ins.constraint, {1, 0}).type;
            const Types signature{0x20, 1, 2, 0x13, 0};
            require(owner == comparer_target.constraint && variable(args[1]) && variable(slot) &&
                    name == "Equals" && matches(blob, signature), "invalid constrained IEquatable slot");
            const auto& declaration = find(owner, name, signature);
            require(declaration.flags == 0x5c6 && !declaration.impl_flags && !declaration.il_size,
                    "invalid IEquatable declaration");
            implicit_slot(comparer_target.element, name);
            return {FloatEquals, &find(comparer_target.element, name, {0x20, 1, 2, tag})};
        }
        require(mvar(args[1]) && !ins.constraint, "wrong array comparer type argument");
        if (name == "get_Default") {
            TimeComparerRequest site;
            site.receiver = TimeComparerRequest::floating_equality(tag);
            site.name = name;
            uint32_t primitive_owner = 0;
            for (uint32_t i = 1; i <= t.count(2); ++i) {
                const auto token = 0x02000000u | i;
                if (!named(token, plan.element == E::R4 ? "Single" : "Double", "System")) continue;
                require(!primitive_owner, "ambiguous floating type");
                primitive_owner = token;
            }
            uint32_t result = 0;
            Shape sig(core, blob);
            require(primitive_owner && !plan.comparer && sig.take({0, 0, 0x15, 0x12}) && sig.type_def(result) &&
                    owner == result && sig.end({1, 0x13, 0}), "wrong default comparer signature");
            comparer_target = time_comparer_target(core, site, owner, primitive_owner);
            Tree value;
            value.kind = plan.element;
            for (auto type_token : {owner, comparer_target.implementation, comparer_target.constraint})
                metadata::validate_generic_constraints(core.pe, t, type_token, {value});
            plan.comparer = std::make_unique<LinkedTimeDefault>(core, site, comparer_target);
            return {DefaultComparer, comparer_target.declaration};
        }
        const Types signature{0x20, 4, 8, 0x1d, 0x13, 0, 0x13, 0, 8, 8};
        require(plan.comparer && owner == comparer_target.owner && name == plan.index_name() && matches(blob, signature),
                "wrong virtual comparer member");
        const auto& declaration = find(owner, name, signature);
        require(declaration.flags == 0x3c3 && !declaration.impl_flags && declaration.il_size,
                "wrong virtual comparer declaration");
        implicit_slot(comparer_target.implementation, name);
        return {ComparerIndex, &find(comparer_target.implementation, name, signature)};
    }

    void check_comparer(Part part, const Method& method) const {
        require(plan.floating() && plan.comparer && !method.has_sections && method.il_size,
                "invalid comparer body");
        const auto owner = core.owners.at(method.token);
        if (part == DefaultComparer) {
            require(&method == comparer_target.declaration && owner == comparer_target.owner, "foreign default comparer");
        } else if (part == ComparerIndex) {
            require(owner == comparer_target.implementation && method.flags == 0x2c3 && !method.impl_flags &&
                    method.parameter_count == 4, "invalid comparer override");
        } else if (part == FloatEquals) {
            require(owner == comparer_target.element && method.flags == 0x1e6 && !method.impl_flags &&
                    method.parameter_count == 1, "invalid floating Equals");
        } else {
            const auto tag = static_cast<uint8_t>(plan.element);
            require(part == IsNaN && owner == comparer_target.element && method.name == "IsNaN" &&
                    method.flags == 0x96 && method.impl_flags == 0x100 && method.parameter_count == 1 &&
                    matches(t.blob(t.get(6, method.token & mask, 4)), {0, 1, 2, tag}), "invalid floating IsNaN");
        }
    }
