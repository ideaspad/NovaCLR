// Private to linked_conversion.cpp. A named value is never identified by
// this storage tag alone. The plan also retains the exact local TypeDef and
// checks it on each signature, field, box and helper-local projection.
constexpr auto value_tag = static_cast<uint8_t>(E::ValueType);

struct ConversionUnary {
    LinkedFunction linked;
    std::array<uint8_t, local_limit> locals{};
    uint8_t input = 0, second = 0, third = 0, output = 0;
    uint32_t bit_cast = 0;
    bool constructor = false;
    bool math = false;
    bool complete = false;
};

struct ConversionOperators {
    uint32_t half = 0, field = 0;
    std::map<uint32_t, ConversionUnary> methods;
    std::map<uint32_t, std::shared_ptr<const LinkedGraph>> scalar_calls;

    void layout(const Module& core, uint32_t type) {
        const auto& t = core.tables;
        const auto row = type & rid_mask;
        require(system_type(core, type, "Half") && core.classes.at(type).attributes == 0x100109 &&
                system_type(core, core.classes.at(type).base, "ValueType"), "unexpected Half layout");
        const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
        for (auto i = t.get(2, row, 4); i < end; ++i) {
            const auto flags = t.get(4, i, 0);
            if (flags & 0x10) continue;
            const auto token = 0x04000000u | i;
            require(!field && flags == 0x23 && t.string(t.get(4, i, 1)) == "_value" &&
                    core.owners.at(token) == type &&
                    MethodSignatureReader(core.pe, t).read_field(token).type.kind == E::U2,
                    "unexpected Half field");
            field = token;
        }
        require(field, "missing Half storage");
        for (uint32_t i = 1; i <= t.count(15); ++i) {
            if (t.get(15, i, 2) == row) {
                const auto size = t.get(15, i, 1);
                require(!size || size == sizeof(uint16_t), "unexpected Half storage size");
            }
        }
        for (uint32_t i = 1; i <= t.count(16); ++i)
            require(t.get(16, i, 1) != (field & rid_mask), "explicit Half field offset");
        half = type;
    }

    // The existing linked Unsafe.BitCast service accepts same-width
    // primitives. Here both actuals must also match the enclosing managed
    // BitConverter signature, including direction and signedness.
    static void bit_cast(const Module& core, ConversionUnary& body, uint32_t token) {
        const auto spec = metadata::read_method_spec(core.pe, core.tables, token, {});
        const auto& m = definition(core, spec.method_token);
        const auto& args = spec.arguments;
        constexpr uint8_t signature[] = {0x10, 2, 1, 0x1e, 1, 0x1e, 0};
        const auto u4 = static_cast<uint8_t>(E::U4), r4 = static_cast<uint8_t>(E::R4);
        require(!body.bit_cast && m.type == "System.Runtime.CompilerServices.Unsafe" && m.name == "BitCast" &&
                !core.classes.at(core.owners.at(m.token)).enclosing && m.flags == 0x96 && m.impl_flags == 0x100 &&
                m.il_size && m.signature_size == sizeof(signature) &&
                !std::memcmp(core.image.bytes.data() + m.signature_offset, signature, sizeof(signature)) &&
                args.size() == 2 && static_cast<uint8_t>(args[0].kind) == body.input &&
                static_cast<uint8_t>(args[1].kind) == body.output &&
                ((body.input == u4 && body.output == r4) || (body.input == r4 && body.output == u4)),
                "wrong conversion BitCast");
        metadata::validate_generic_method_constraints(core.pe, core.tables, m.token, {}, args);
        body.bit_cast = token;
    }

    // Use the regular linked verifier for the primitive graph. Its
    // branches are independent of the generic type tests and its own
    // calls (including Unsafe.BitCast) retain their normal service edges.
    void scalar_call(const Module& core, const Method& method, const BindOperator& bind) {
        if (scalar_calls.count(method.token)) return;
        const auto owner = core.owners.at(method.token);
        const auto& name = method.name;
        const bool single = system_type(core, owner, "Single");
        const bool bits = system_type(core, owner, "BitConverter");
        const bool math_f = system_type(core, owner, "MathF");
        const bool round = math_f && name == "Round";
        const bool scale = math_f && name == "ScaleB";
        const bool unary = (single && (name == "IsNaN" || name == "Abs" ||
                                      name == "DegreesToRadians" || name == "RadiansToDegrees")) ||
                           (math_f && name == "Truncate");
        const bool widen = owner == half && name == "op_Explicit";
        const bool predicate = owner == half && linked_wrapped_result(method.type, name) == 2;
        const bool comparison = owner == half && !widen && name != "op_CheckedExplicit" &&
                                linked_half_operator(method.type, name);
        const bool binary = comparison || (single && (name == "Min" || name == "Max")) ||
            (math_f && (name == "MinMagnitude" || name == "MaxMagnitude" || name == "IEEERemainder"));
        const bool clamp = single && name == "Clamp";
        const bool encode = bits && name == "SingleToUInt32Bits";
        const bool encode64 = bits && name == "DoubleToUInt64Bits";
        const bool decode_bits = bits && name == "UInt32BitsToSingle";
        const bool supported = unary || binary || clamp || round || scale || encode || encode64 ||
                               decode_bits || widen || predicate;
        require(supported && bind && scalar_calls.size() < 9 && method.flags == (comparison || widen ? 0x896 : 0x96) &&
                linked_static_body(method), "unsupported conversion scalar dependency");
        auto graph = bind(method);
        require(graph && graph->root().module == &core && graph->root().function.method == &method,
                "wrong conversion scalar graph");
        const auto& slots = graph->root().slots;
        const auto param = comparison || widen || predicate ? value_tag :
            static_cast<uint8_t>(decode_bits ? E::U4 : encode64 ? E::R8 : E::R4);
        const auto result = encode64 ? E::U8 : encode ? E::U4 :
            (comparison || predicate || name == "IsNaN") ? E::Boolean : E::R4;
        const size_t arity = clamp ? 3 : binary ? 2 : 1;
        const bool parameters = (round || scale) ?
            (slots.parameters == std::vector<uint8_t>{param, static_cast<uint8_t>(E::I4)} ||
             (round && (slots.parameters == std::vector<uint8_t>{param} || graph->root().round_mode()))) :
            slots.parameters == std::vector<uint8_t>(arity, param);
        require(!slots.signature.instance && parameters && slots.result == static_cast<uint8_t>(result),
                "wrong conversion scalar signature");
        scalar_calls.emplace(method.token, std::move(graph));
    }

    void prepare(const Module& core, const Method& method, const BindOperator& bind_result = {}) {
        auto [it, added] = methods.try_emplace(method.token);
        auto& body = it->second;
        if (!added) {
            require(body.complete, "recursive conversion operator");
            return;
        }
        require(methods.size() <= 12, "conversion operator count");
        const auto owner = core.owners.at(method.token);
        const bool op = owner == half;
        body.constructor = op && bind_result && method.name == ".ctor";
        body.linked.module = &core;
        auto& fn = body.linked.function;
        const auto& t = core.tables;
        const auto sig = MethodSignatureReader(core.pe, t).read(method.token);
        const auto& slots = sig.signature.children;
        require(!sig.generic_arity && !slots.empty() && slots.size() <= 4, "conversion operator arity");
        const auto count = static_cast<uint32_t>(slots.size() - 1);
        body.output = static_cast<uint8_t>(slots.front().kind);
        if (count >= 1) body.input = static_cast<uint8_t>(slots[1].kind);
        if (count >= 2) body.second = static_cast<uint8_t>(slots[2].kind);
        if (count >= 3) body.third = static_cast<uint8_t>(slots[3].kind);

        // The signed CoreLib declaration determines the argument count and
        // storage for every call. Only Half's own TypeDef can occupy a named slot.
        const auto matches = [&](std::initializer_list<E> kinds) {
            return slots.size() == kinds.size() && std::equal(slots.begin(), slots.end(), kinds.begin(),
                [&](const metadata::TypeNode& node, E kind) {
                    return node.kind == kind && (kind != E::ValueType || node.type_token == half);
                });
        };
        uint16_t flags = op ? 0x896 : 0x96;
        const auto& name = method.name;
        if (!op) require(system_type(core, owner, "BitConverter"), "invalid conversion operator owner");
        if (bind_result) {
            if (!op) {
                require(name == "UInt16BitsToHalf" && matches({E::ValueType, E::U2}), "invalid Half bit conversion");
            } else if (body.constructor) {
                require(matches({E::Void, E::U2}) || matches({E::Void, E::Boolean, E::U2, E::U2}),
                        "wrong Half constructor signature");
                flags = count == 1 ? 0x1883 : 0x1881;
            } else if (name == "ScaleB") {
                require(matches({E::ValueType, E::ValueType, E::I4}), "wrong Half scaling signature");
                body.math = true;
                flags = 0x96;
            } else if (name == "Round" && count > 1) {
                const bool mode = slots.back().kind == E::ValueType;
                require(slots[0].kind == E::ValueType && slots[0].type_token == half &&
                        slots[1].kind == E::ValueType && slots[1].type_token == half &&
                        (count == 2 || (mode && slots[2].kind == E::I4)) &&
                        (mode ? system_type(core, slots.back().type_token, "MidpointRounding") &&
                                linked_enum_tag(core, slots.back().type_token) == 8 :
                                slots.back().kind == E::I4), "wrong Half rounding signature");
                // Both the digit count and verified enum are Int32 on the
                // evaluation stack. Their original CLI tags stay on the edge.
                body.second = static_cast<uint8_t>(E::I4);
                if (count == 3) body.third = static_cast<uint8_t>(E::I4);
                body.math = true;
                flags = 0x96;
            } else if (const auto arity = linked_half_math_arity(name)) {
                require(count == arity && std::all_of(slots.begin(), slots.end(), [&](const auto& node) {
                    return node.kind == E::ValueType && node.type_token == half && node.children.empty();
                }), "wrong Half math signature");
                body.math = true;
                flags = 0x96;
            } else if (name == "get_PositiveInfinity" || name == "get_NegativeInfinity" || name == "get_Zero" ||
                       name == "get_MinValue" || name == "get_MaxValue" || name == "get_Epsilon") {
                require(matches({E::ValueType}), "wrong Half constant signature");
            } else if (name == "op_Addition" || name == "op_Subtraction" || name == "op_Multiply" ||
                       name == "op_Division" || name == "op_Modulus") {
                require(matches({E::ValueType, E::ValueType, E::ValueType}), "wrong binary Half operator");
            } else if (name == "op_UnaryPlus" || name == "op_UnaryNegation" ||
                       name == "op_Increment" || name == "op_Decrement") {
                require(matches({E::ValueType, E::ValueType}), "wrong unary Half operator");
            } else if (name == "CreateHalfNaN") {
                require(matches({E::ValueType, E::Boolean, E::U8}), "wrong Half NaN signature");
                flags = 0x91;
            } else if (name == "ShiftRightJam") {
                require(matches({E::U4, E::U4, E::I4}) || matches({E::U8, E::U8, E::I4}),
                        "wrong Half rounding shift signature");
                flags = 0x91;
            } else if (name == "RoundPackToHalf") {
                require(matches({E::U2, E::Boolean, E::I2, E::U2}), "wrong Half rounding signature");
                flags = 0x91;
            } else {
                require(count == 1 && slots[0].kind == E::ValueType && slots[0].type_token == half &&
                        scalar_tag(body.input) && (name == "op_Implicit" || name == "op_Explicit"),
                        "wrong Half-producing operator");
            }
        } else {
            require(count == 1 && (!op || name == "op_Explicit" || name == "op_CheckedExplicit") &&
                    scalar_tag(body.output) &&
                    ((body.input == value_tag && slots[1].type_token == half) || (!op && scalar_tag(body.input))),
                    "conversion operator signature");
        }
        bind_body(core, fn, method, flags, count, {}, true);
        if (method.local_count) {
            require(method.local_signature >> 24 == 17, "expected conversion operator locals");
            const auto blob = t.blob(t.get(17, method.local_signature & rid_mask, 0));
            const auto locals = metadata::decode_local_signature_tree(core.image.bytes.data() + blob.offset,
                blob.size, blob.offset, {t.count(2), t.count(1), 0, 0});
            require(locals.size() == method.local_count, "conversion operator local count");
            for (size_t i = 0; i < locals.size(); ++i) {
                body.locals[i] = static_cast<uint8_t>(locals[i].kind);
                const bool half_local = body.math && locals[i].kind == E::ValueType &&
                    locals[i].type_token == half && locals[i].children.empty();
                require(scalar_tag(body.locals[i]) || (bind_result && locals[i].kind == E::Boolean) || half_local,
                        "conversion operator local type");
            }
        }
        for (const auto& ins : fn.code) {
            if (ins.op != 0x28 && ins.op != 0x73) continue;
            if (!bind_result) {
                require(ins.op == 0x28, "unexpected newobj in Half source operator");
                if (ins.operand >> 24 == 43 && !op) bit_cast(core, body, ins.operand);
                else prepare(core, definition(core, ins.operand));
                continue;
            }
            const auto& dep = definition(core, ins.operand);
            require(!body.constructor && (ins.op == 0x73) == (dep.name == ".ctor"),
                    "wrong Half construction opcode");
            // The two op_Explicit directions have distinct signatures.
            // Half -> Single is already a verified scalar graph. Single ->
            // Half uses the original narrowing tree and value constructor.
            const bool local = core.owners.at(dep.token) == half;
            const bool widen = local && dep.name == "op_Explicit" &&
                MethodSignatureReader(core.pe, t).read(dep.token).signature.children.at(0).kind == E::R4;
            const bool predicate = local && (linked_wrapped_result(dep.type, dep.name) == 2 ||
                (dep.name != "op_Explicit" && linked_half_operator(dep.type, dep.name)));
            if ((local && !widen && !predicate) || dep.name == "UInt16BitsToHalf") prepare(core, dep, bind_result);
            else scalar_call(core, dep, bind_result);
        }
        body.complete = true;
    }

    // Only candidate operators consuming the closed source can occur on a
    // selected arm. The execution probe checks the exact live argument stack.
    void bind(const Module& core, const Function& helper, uint8_t source, uint8_t destination,
              const BindOperator& bind_result) {
        const MethodSignatureReader reader(core.pe, core.tables);
        for (const auto& ins : helper.code) {
            if (ins.op != 0x28 || ins.operand >> 24 != 6) continue;
            const auto& m = definition(core, ins.operand);
            if (core.owners.at(ins.operand) != half) continue;
            if (m.name != "op_Explicit" && m.name != "op_CheckedExplicit" &&
                !(destination == value_tag && m.name == "op_Implicit")) continue;
            const auto sig = reader.read(m.token);
            const auto& slots = sig.signature.children;
            if (destination == value_tag) {
                if (slots.size() == 2 && static_cast<uint8_t>(slots[1].kind) == source &&
                    slots[0].kind == E::ValueType && slots[0].type_token == half) prepare(core, m, bind_result);
                continue;
            }
            if (slots.size() != 2 || slots[1].kind != E::ValueType || slots[1].type_token != half ||
                (slots[0].kind != E::R4 && static_cast<uint8_t>(slots[0].kind) != destination)) continue;
            prepare(core, m);
        }
    }

    // Narrow integer saturation compares two Half values. The loaded
    // limit can be a property, a bit conversion, or an integral operator.
    void bind_limits(const Module& core, const Function& helper, uint8_t destination, const BindOperator& bind) {
        for (const auto& ins : helper.code) {
            if (ins.op != 0x28 || ins.operand >> 24 != 6) continue;
            const auto& method = definition(core, ins.operand);
            const auto owner = core.owners.at(ins.operand);
            const auto& name = method.name;
            if (owner != half) {
                if (name == "UInt16BitsToHalf" && system_type(core, owner, "BitConverter"))
                    prepare(core, method, bind);
                continue;
            }
            if (name == "op_GreaterThanOrEqual" || name == "op_LessThanOrEqual" || name == "op_Equality") {
                scalar_call(core, method, bind);
            } else if (name == "get_PositiveInfinity" || name == "get_NegativeInfinity" || name == "get_Zero") {
                prepare(core, method, bind);
            } else if (name == "op_Implicit" || name == "op_Explicit") {
                const auto sig = MethodSignatureReader(core.pe, core.tables).read(method.token);
                const auto& slots = sig.signature.children;
                if (slots.size() == 2 && static_cast<uint8_t>(slots[1].kind) == destination &&
                    slots[0].kind == E::ValueType && slots[0].type_token == half) prepare(core, method, bind);
            }
        }
    }

    const ConversionUnary* find(uint32_t token) const {
        const auto it = methods.find(token);
        return it == methods.end() ? nullptr : &it->second;
    }
};
