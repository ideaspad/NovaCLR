// Int128 and UInt128 have the same two fields, but carry distinct TypeDefs
// and distinct evaluation-stack kinds. Bind field tokens in the loaded image.
struct WideConversions : LinkedWideLayout {
    uint32_t constructor = 0, overflow = 0;
    const Method* exception = nullptr;
    std::map<uint32_t, ConversionUnary> methods;

    static bool signature(const Module& core, const Method& method, std::initializer_list<uint8_t> bytes) {
        return method.signature_size == bytes.size() &&
               std::equal(bytes.begin(), bytes.end(), core.image.bytes.data() + method.signature_offset);
    }

    void bind_constructor(const Module& core, const Method& method) {
        require((!constructor || constructor == method.token) && core.owners.at(method.token) == owner &&
                method.name == ".ctor" && !method.local_count && !method.impl_flags &&
                signature(core, method, {0x20, 2, 1, 11, 11}), "invalid wide constructor");
        if (constructor) return;
        constructor = method.token;
        auto& body = methods[constructor];
        bind_body(core, body.linked.function, method, 0x1886, 2);
        body.output = value_tag;
    }

    // The throw helper is managed IL. Its exception allocation uses the
    // interpreter's exception representation and is traced as a service.
    void bind_overflow(const Module& core, const Method& method) {
        require((!overflow || overflow == method.token) &&
                system_type(core, core.owners.at(method.token), "ThrowHelper") &&
                method.name == "ThrowOverflowException" && !method.local_count &&
                signature(core, method, {0, 0, 1}), "invalid conversion overflow helper");
        if (overflow) return;
        overflow = method.token;
        auto& body = methods[overflow];
        bind_body(core, body.linked.function, method, 0x93, 0);
        for (const auto& ins : body.linked.function.code) {
            if (ins.op != 0x73) continue;
            const auto& ctor = definition(core, ins.operand);
            const auto type = core.owners.at(ctor.token);
            require(!exception && system_type(core, type, "OverflowException") &&
                    system_type(core, core.classes.at(type).base, "ArithmeticException") &&
                    ctor.name == ".ctor" && ctor.flags == 0x1886 && !ctor.impl_flags &&
                    ctor.il_size && signature(core, ctor, {0x20, 0, 1}),
                    "invalid overflow exception constructor");
            exception = &ctor;
        }
        require(exception, "missing overflow exception allocation");
    }

    void bind(const Module& core, const Function& helper, uint8_t input) {
        const MethodSignatureReader reader(core.pe, core.tables);
        for (const auto& ins : helper.code) {
            if (ins.op != 0x28 || ins.operand >> 24 != 6 || core.owners.at(ins.operand) != owner ||
                methods.count(ins.operand)) continue;
            const auto& m = definition(core, ins.operand);
            const bool limit = m.name == "get_MinValue";
            if (!limit && m.name != "op_Implicit" && m.name != "op_Explicit" &&
                m.name != "op_CheckedExplicit") continue;
            const auto tree = reader.read(m.token);
            const auto& slots = tree.signature.children;
            if (tree.generic_arity || slots.size() != (limit ? 1u : 2u) ||
                slots.front().kind != E::ValueType || slots.front().type_token != owner ||
                (!limit && static_cast<uint8_t>(slots.back().kind) != input)) continue;
            require(methods.size() < 8 && m.local_count <= 1, "wide conversion operator limit");
            auto& body = methods[m.token];
            body.input = limit ? 0 : input;
            body.output = value_tag;
            bind_body(core, body.linked.function, m, 0x896, limit ? 0 : 1);
            if (m.local_count) {
                require(body.linked.function.locals.size() == 1 && body.linked.function.locals.front() == Type{Kind::I64},
                        "wrong wide conversion local");
                body.locals[0] = static_cast<uint8_t>(E::I8);
            }
            for (const auto& nested : body.linked.function.code) {
                if (nested.op == 0x73) bind_constructor(core, definition(core, nested.operand));
                if (nested.op == 0x28) bind_overflow(core, definition(core, nested.operand));
            }
        }
    }

    const ConversionUnary* find(uint32_t token) const {
        const auto it = methods.find(token);
        return it == methods.end() ? nullptr : &it->second;
    }
};
