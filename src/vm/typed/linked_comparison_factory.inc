// Included in comparer_init::Binder. Resolve the closed generic factory,
// concrete override and delegate slot in the same implementation image.
    void comparison_factory() {
        const auto& target = program.target;
        const auto& t = core.tables;
        const auto declaration = [&](uint32_t owner, const char* name, uint16_t flags,
                                     auto signature, uint16_t impl = 0) -> const Method& {
            const auto& method = unique(owner, name, [&](metadata::FileRange range) {
                return signature(Shape(core, range));
            });
            require(method.flags == flags && method.impl_flags == impl && !method.local_count &&
                    !method.local_signature && !method.has_sections, "invalid comparison factory declaration");
            return method;
        };
        const auto instance = [](Shape& sig, uint32_t owner) {
            uint32_t definition = 0;
            return sig.take({0x15, 0x12}) && sig.type_def(definition) && definition == owner &&
                   sig.take({1, 0x13, 0});
        };
        const auto callback = [&](Shape& sig) { return instance(sig, target.constraint) && sig.end(); };
        const auto& create = declaration(target.owner, "Create", 0x96, [&](Shape sig) {
            return sig.take({0, 1}) && instance(sig, target.owner) && callback(sig);
        });
        const auto& ctor = declaration(target.implementation, ".ctor", 0x1886, [&](Shape sig) {
            return sig.take({0x20, 1, 1}) && callback(sig);
        });
        const auto& invoke = declaration(target.constraint, "Invoke", 0x1c6, [](Shape sig) {
            return sig.end({0x20, 2, 8, 0x13, 0, 0x13, 0});
        }, 3);
        require(!invoke.il_size && !invoke.rva && invoke.parameter_count == 2, "invalid comparison delegate Invoke");
        const auto& base = special(target.owner, false, 0x1884);
        const auto& object = special(type("System.Object"), false, 0x1886);
        const auto exception = type("System.ArgumentNullException");
        const auto& guard = declaration(exception, "ThrowIfNull", 0x96,
            [](Shape sig) { return sig.end({0, 2, 1, 0x1c, 0x0e}); });
        const auto& raise = declaration(exception, "Throw", 0x93,
            [](Shape sig) { return sig.end({0, 1, 1, 0x0e}); });
        const auto& error = declaration(exception, ".ctor", 0x1886,
            [](Shape sig) { return sig.end({0x20, 1, 1, 0x0e}); });
        require(error.il_size && error.rva, "invalid framework exception constructor");

        const auto field = t.get(2, target.implementation & mask, 4);
        Shape field_sig(core, t.blob(t.get(4, field, 2)));
        require(t.get(4, field, 0) == 0x21 && t.string(t.get(4, field, 1)) == "_comparison" &&
                field_sig.take({6}) && callback(field_sig), "invalid comparison delegate field");

        const auto body = [&](const Method& method, bool returns, std::initializer_list<uint16_t> shape) {
            const auto& entry = program.add(method, returns);
            require(entry.fn.code.size() == shape.size() && !method.local_signature && !method.local_count &&
                    std::equal(shape.begin(), shape.end(), entry.fn.code.begin(),
                        [](uint16_t op, const Instruction& ins) { return op == ins.op; }),
                    "unsupported comparison factory IL");
            return &entry;
        };
        program.getter = body(create, true, {2, 0x72, 0x28, 2, 0x73, 0x2a});
        program.constructor = body(ctor, false, {2, 0x28, 2, 3, 0x7d, 0x2a});
        program.comparison = body(*target.method, true, {2, 0x7b, 3, 4, 0x6f, 0x2a});
        const auto& parent = body(base, false, {2, 0x28, 0x2a})->fn.code;
        body(object, false, {0x2a});
        const auto& check = body(guard, false, {2, 0x2d, 3, 0x28, 0x2a})->fn.code;
        const auto& fail = body(raise, false, {2, 0x73, 0x7a})->fn.code;
        program.add(invoke, true, Action::Invoke);
        program.add(error, false, Action::Exception);
        const auto& factory_code = program.getter->fn.code;
        const auto& store = program.constructor->fn.code;
        const auto& call = program.comparison->fn.code;
        require(factory_code[2].operand == guard.token && check[1].target == 4 && check[3].operand == raise.token &&
                fail[1].operand == error.token && parent[1].operand == object.token &&
                call[1].operand == store[4].operand, "invalid comparison factory edge");
        metadata::UserStringHeap(core.pe).payload(factory_code[1].operand,
                                                  create.il_offset + factory_code[1].il + 1, 256);

        const auto member = [&](uint32_t token, uint32_t owner, uint32_t definition) {
            const auto rid = token & mask;
            require(token >> 24 == 10 && rid && rid <= t.count(10), "missing comparison MemberRef");
            const auto parent_ref = t.get(10, rid, 0);
            const auto spec = parent_ref >> 3;
            require((parent_ref & 7) == 4 && spec && spec <= t.count(27), "missing comparison TypeSpec");
            Shape sig(core, t.blob(t.get(27, spec, 0)));
            const auto table = definition >> 24;
            const auto row = definition & mask;
            const auto column = table == 4 ? 1u : 3u;
            const auto expected = t.blob(t.get(table, row, column + 1));
            const auto actual = t.blob(t.get(10, rid, 2));
            const auto& bytes = core.image.bytes;
            require(instance(sig, owner) && sig.end() &&
                    t.string(t.get(10, rid, 1)) == t.string(t.get(table, row, column)) &&
                    actual.size == expected.size &&
                    std::equal(bytes.begin() + actual.offset, bytes.begin() + actual.offset + actual.size,
                               bytes.begin() + expected.offset), "invalid comparison member binding");
            if (table == 4) program.fields.emplace(token, Member::Comparison);
            else program.aliases.emplace(token, definition);
        };
        member(factory_code[4].operand, target.implementation, ctor.token);
        member(store[1].operand, target.owner, base.token);
        member(store[4].operand, target.implementation, 0x04000000u | field);
        member(call[4].operand, target.constraint, invoke.token);
    }
