// Included in comparer_init::Binder. Keep both substitutions distinct.
// The outer comparer receives Nullable<U>, its implementation stores U.
    void nullable_queries() {
        using Entry = LinkedTypeQuery::Entry;
        auto& nullable = *program.nullable;
        const auto bind = [&](const char* name, const Pattern& signature, Entry entry) {
            const auto& declaration = unique(program.type, name,
                [&](metadata::FileRange range) { return matches(range, signature); });
            auto query = std::make_unique<LinkedTypeQuery>(core, declaration.token, entry);
            const auto& target = query->target();
            require(target.type == runtime_type && target.name == name && target.il_size,
                    "invalid nullable type query override");
            program.add(declaration, true, Action::Virtual).dispatch = target.token;
            program.add(target, true, Action::Query);
            program.bytes += query->bytes();
            nullable.queries.emplace(target.token, std::move(query));
        };
        bind("get_IsGenericType", {0x20, 0, 2}, Entry::IsGeneric);
        bind("GetGenericTypeDefinition", {0x20, 0, 0x12, TypeClass}, Entry::Definition);
        bind("GetGenericArguments", {0x20, 0, 0x1d, 0x12, TypeClass}, Entry::Arguments);
        program.literals.emplace(program.target.element, program.target.element);
        // No InterfaceImpl exists on System.Nullable<U>. The checked closed
        // IComparable<Nullable<U>> still has a distinct reflection handle.
        program.closed_face = 0xc0000000u | program.target.constraint;
    }

    void nullable_operation(const TimeComparerRequest& request) {
        auto& nullable = *program.nullable;
        const auto& target = program.target;
        const auto& t = core.tables;
        const auto& method = *target.method;
        require(!method.local_signature && !method.local_count && !method.has_sections,
                "invalid nullable comparator locals");
        program.operation = &program.add(method, true);
        const auto& code = program.operation->fn.code;
        constexpr uint16_t ops[] = {0x0f,0x28,0x2c,0x0f,0x28,0x2c,0x28,3,0x7b,4,0x7b,
                                    0x6f,0x2a,0x17,0x2a,0x0f,0x28,0x2c,0x15,0x2a,0x16,0x2a};
        require(code.size() == std::size(ops) &&
                std::equal(code.begin(), code.end(), ops, [](const Instruction& ins, uint16_t op) {
                    return ins.op == op;
                }) && code[0].operand == 1 && code[3].operand == 2 && code[15].operand == 2 &&
                code[2].target == 15 && code[5].target == 13 && code[17].target == 20 &&
                code[1].operand == code[4].operand && code[1].operand == code[16].operand &&
                code[8].operand == code[10].operand, "invalid nullable comparer control flow");

        const auto& present = unique(target.element, "get_HasValue", [&](metadata::FileRange range) {
            return matches(range, {0x20, 0, 2});
        });
        require(present.flags == 0x886 && !present.impl_flags && !present.local_signature &&
                !present.local_count && !present.has_sections, "invalid nullable presence getter");
        const auto& has = program.add(present, true).fn.code;
        require(has.size() == 3 && has[0].op == 2 && has[1].op == 0x7b && has[2].op == 0x2a,
                "invalid nullable presence body");
        const auto parent = [&](uint32_t member, uint32_t owner, const char* name) {
            const auto row = member & mask;
            require(member >> 24 == 10 && row && row <= t.count(10) && t.string(t.get(10, row, 1)) == name,
                    "invalid nullable comparer MemberRef");
            const auto spec = t.get(10, row, 0);
            require((spec & 7) == 4 && (spec >> 3) && (spec >> 3) <= t.count(27),
                    "invalid nullable comparer TypeSpec");
            Shape sig(core, t.blob(t.get(27, spec >> 3, 0)));
            uint32_t actual = 0;
            const uint8_t kind = owner == target.element ? 0x11 : 0x12;
            require(sig.take({0x15, kind}) && sig.type_def(actual) && actual == owner && sig.end({1, 0x13, 0}),
                    "invalid nullable comparer substitution");
            return Shape(core, t.blob(t.get(10, row, 2)));
        };
        const auto row = target.element & mask;
        const auto field = t.get(2, row, 4);
        require(row < t.count(2) && field + 2 == t.get(2, row + 1, 4) &&
                t.get(4, field, 0) == 0x21 && t.string(t.get(4, field, 1)) == "hasValue" &&
                matches(t.blob(t.get(4, field, 2)), {6, 2}) && t.get(4, field + 1, 0) == 3 &&
                t.string(t.get(4, field + 1, 1)) == "value" && matches(t.blob(t.get(4, field + 1, 2)), {6, 0x13, 0}) &&
                parent(has[1].operand, target.element, "hasValue").end({6, 2}) &&
                parent(code[8].operand, target.element, "value").end({6, 0x13, 0}) &&
                parent(code[1].operand, target.element, "get_HasValue").end({0x20, 0, 2}),
                "invalid nullable comparer fields");
        program.fields.emplace(has[1].operand, Member::Present);
        program.fields.emplace(code[8].operand, Member::Payload);
        program.aliases.emplace(code[1].operand, present.token);

        auto getter = parent(code[6].operand, target.owner, "get_Default");
        uint32_t closed = 0;
        require(getter.take({0, 0, 0x15, 0x12}) && getter.type_def(closed) && closed == target.owner &&
                getter.end({1, 0x13, 0}) &&
                parent(code[11].operand, target.owner, "Compare").end({0x20, 2, 8, 0x13, 0, 0x13, 0}),
                "invalid nullable payload comparer slot");
        const auto dependency = [&](uint32_t member, std::string_view name, Action action) {
            TimeComparerRequest child;
            child.receiver = integer_order_type(request.nullable_tag());
            child.name = name;
            const auto selected = time_comparer_target(core, child, target.owner, 0);
            require(selected.element == nullable.payload, "invalid nullable payload type");
            auto entry = std::make_unique<LinkedTimeDefault>(core, child, selected);
            program.add(entry->getter(), true, action);
            program.aliases.emplace(member, entry->getter().token);
            program.bytes += entry->bytes();
            return entry;
        };
        nullable.getter = dependency(code[6].operand, "get_Default", Action::InnerDefault);
        nullable.compare = dependency(code[11].operand, "Compare", Action::InnerCompare);
    }
