    // Included in tuple_read::Binder. Every generic argument in the source
    // closes to Int32, but VAR and MVAR positions are still distinct here.
    uint32_t definition(const std::string& name, uint32_t flags, const char* base) const {
        const auto owner = catalog.resolve(core_identity, name);
        const auto parent = catalog.resolve(core_identity, base);
        require(owner.module == core.index && parent.module == core.index &&
                tables.get(2, owner.type_rid, 0) == flags &&
                tables.get(2, owner.type_rid, 3) == (parent.type_rid << 2), "invalid tuple factory owner");
        return 0x02000000u | owner.type_rid;
    }

    uint32_t value_type(uint32_t n) const {
        const auto name = std::string("System.ValueTuple`") + static_cast<char>('0' + n);
        const auto result = definition(name, n == 1 ? 0x102109u : 0x102101u, "System.ValueType");
        const auto rid = result & mask;
        const auto end = rid == tables.count(2) ? tables.count(4) + 1 : tables.get(2, rid + 1, 4);
        require(end == tables.get(2, rid, 4) + n && core.signatures().type_arity(result) == n,
                "invalid value tuple fields");
        return result;
    }

    static void variables(Pattern& shape, uint32_t tag, uint32_t n) {
        for (uint32_t i = 0; i < n; ++i) shape.insert(shape.end(), {tag, i});
    }

    Pattern flat_tuple(bool value, uint32_t n, uint32_t tag) const {
        Pattern shape{0x15, value ? 0x11u : 0x12u, value ? value_type(n) : tuple(n), n};
        variables(shape, tag, n);
        return shape;
    }

    size_t slot(uint32_t token, const Pattern& parent, uint32_t index, bool value) const {
        const auto name = std::string(value ? "Item" : "m_Item") + static_cast<char>('1' + index);
        const Pattern sig{6, 0x13, index};
        tuple_member(token, parent, name, sig);
        const auto owner = parent.at(2);
        const auto rid = field(owner, name, sig, value ? 6u : 0x21u);
        const auto first = tables.get(2, owner & mask, 4);
        require(rid == first + index && core.view().owners.at(0x04000000u | rid) == owner,
                "invalid tuple factory field layout");
        return rid - first;
    }

    static bool argument(const typed::Instruction& ins, uint32_t index) {
        return ((ins.op >= 2 && ins.op <= 5) || ins.op == 0x0e) && ins.operand == index;
    }

    void constructor(uint32_t token, bool value, uint32_t n, const Pattern& result) {
        auto& build = *graph.factory;
        auto& fn = build.ctor;
        Pattern sig{0x20, n, 1};
        variables(sig, 0x13, n);
        tuple_member(token, result, ".ctor", sig);
        fn.declaring_arguments.assign(n, Type{Kind::I32});
        fn.signature = {{}, fn.declaring_arguments, true};
        decode(fn, method(result.at(2), ".ctor", sig, 0x1886), 2);
        const auto& code = fn.code;
        require(code.size() == 3 * n + (value ? 1 : 3) && code.back().op == 0x2a,
                "invalid tuple constructor body");
        size_t pc = 0;
        if (!value) {
            const auto base = catalog.resolve(core_identity, "System.Object");
            require(base.module == core.index && tables.get(2, base.type_rid, 3) == 0, "invalid object base");
            auto& init = build.object_ctor;
            init.signature.instance = true;
            decode(init, method(0x02000000u | base.type_rid, ".ctor", {0x20, 0, 1}, 0x1886), 0);
            require(init.code.size() == 1 && init.code.front().op == 0x2a &&
                    argument(code[0], 0) && code[1].op == 0x28 && code[1].operand == init.method->token,
                    "invalid tuple base constructor");
            pc = 2;
        }
        const auto parent = flat_tuple(value, n, 0x13);
        uint32_t written = 0;
        for (; pc + 2 < code.size(); pc += 3) {
            const auto arg = code[pc + 1].operand;
            require(argument(code[pc], 0) && arg && arg <= n && argument(code[pc + 1], arg) &&
                    !(written & (1u << arg)) && code[pc + 2].op == 0x7d, "invalid tuple constructor store");
            written |= 1u << arg;
            build.fields.push_back(slot(code[pc + 2].operand, parent, arg - 1, value));
        }
    }

    void factory(uint32_t owner, const typed::Call& call) {
        const auto n = call.signature.result.token;
        require(n && n <= 7, "unsupported tuple construction arity");
        const bool value = call.signature.result.kind == Kind::ValueTuple;
        const auto create_owner = value ? definition("System.ValueTuple", 0x102109, "System.ValueType")
                                        : definition("System.Tuple", 0x100181, "System.Object");
        const auto result = flat_tuple(value, n, 0x1e);
        graph.factory = std::make_unique<Graph::Factory>();
        auto& build = *graph.factory;
        build.builtin = call.builtin;
        build.id = call.id;
        auto& create = build.create;
        create.method_arguments.assign(n, Type{Kind::I32});
        create.signature = {{value ? Kind::ValueTuple : Kind::Tuple, n}, create.method_arguments, false};
        Pattern sig{0x10, n, n};
        sig.insert(sig.end(), result.begin(), result.end());
        variables(sig, 0x1e, n);
        decode(create, method(create_owner, "Create", sig, 0x96), n);
        const auto& code = create.code;
        require(code.size() == n + 2 && code[n].op == 0x73 && code.back().op == 0x2a,
                "invalid tuple factory body");
        for (uint32_t i = 0; i < n; ++i) require(argument(code[i], i), "wrong tuple factory argument");
        constructor(code[n].operand, value, n, result);
        if (owner == create_owner) {
            require(value ? call.builtin == typed::Builtin::ValueTuple &&
                            call.id == static_cast<uint32_t>(typed::ValueTupleOp::Create)
                          : call.builtin == typed::Builtin::TupleCreate && call.id == n,
                    "wrong tuple factory binding");
            return;
        }

        require(owner == definition("System.TupleExtensions", 0x100181, "System.Object") &&
                call.builtin == typed::Builtin::ValueTuple &&
                call.id == static_cast<uint32_t>(value ? typed::ValueTupleOp::ToValueTuple
                                                       : typed::ValueTupleOp::ToTuple), "wrong tuple conversion");
        const auto input = flat_tuple(!value, n, 0x1e);
        sig = {0x10, n, 1};
        sig.insert(sig.end(), result.begin(), result.end());
        sig.insert(sig.end(), input.begin(), input.end());
        auto& fn = build.extension;
        fn.method_arguments = create.method_arguments;
        fn.signature = {create.signature.result, {{value ? Kind::Tuple : Kind::ValueTuple, n}}, false};
        decode(fn, method(owner, value ? "ToValueTuple" : "ToTuple", sig, 0x96), n);
        require(fn.code.size() == 2 * n + 2 && fn.code.back().op == 0x2a, "invalid tuple conversion body");
        for (uint32_t i = 0; i < n; ++i) {
            const auto& read = fn.code[2 * i + 1];
            require(argument(fn.code[2 * i], 0) && read.op == (value ? 0x6fu : 0x7bu) && read.operand,
                    "invalid tuple conversion load");
            graph.targets.push_back(value ? getter(n, i, read.operand) : slot(read.operand, input, i, true));
        }
        const auto& invoke = fn.code[2 * n];
        const auto rid = invoke.operand & mask;
        Pattern arguments{0x0a, n};
        variables(arguments, 0x1e, n);
        require(invoke.op == 0x28 && invoke.operand >> 24 == 43 && rid && rid <= tables.count(43) &&
                tables.get(43, rid, 0) == ((create.method->token & mask) << 1) &&
                match(tables.blob(tables.get(43, rid, 1)), arguments), "wrong tuple factory instantiation");
    }
