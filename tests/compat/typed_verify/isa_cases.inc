// Included inside verify_test.cpp's anonymous namespace.
// Future ordinals are transport tests only: they do not make arbitrary kinds
// valid operands of box, unbox, reflection or any particular builtin.
void projected_kind_cases() {
    static_assert(sizeof(Kind) == 2 && sizeof(Builtin) == 2);
    static_assert(static_cast<uint32_t>(Kind::RvaBytes) == 255);
    static_assert(static_cast<uint32_t>(Builtin::RvaSpanCtor) == 247);
    for (const auto id : {255u, 256u, 257u, 65535u}) {
        Type type{static_cast<Kind>(id)};
        Call call;
        call.builtin = static_cast<Builtin>(id);
        check(static_cast<uint32_t>(call.builtin) == id);
        check(static_cast<uint32_t>(type.kind) == id && projected_kind_id(id));
        const auto tag = boxed_kind_tag(type.kind);
        check(tag == (0xff000000u | id) && is_boxed_kind_tag(tag));
        check(boxed_kind(tag) == type.kind && !projected_kind_id(tag));
    }
    check(!projected_kind_id(65536u));
    check(boxed_kind(0xff000101u) != Kind::I32);
    check(boxed_kind(0xff010001u) == Kind::Void);
    check(!is_boxed_kind_tag(0xff010001u));
    const Plan empty;
    const auto integer = static_cast<uint32_t>(Kind::I32);
    check(properties::type_code(empty, integer) == 9);
    // Same low byte as Int32, distinct projected kind or metadata identity.
    for (const auto id : {0x100u | integer, 0x01000000u | integer,
                          0x02000000u | integer, 0x1b000000u | integer}) {
        check(properties::identity(empty, id) == id);
        check(properties::type_code(empty, id) == 1);
        check(properties::relation(empty, properties::Id::Equals, id, integer) != 1);
        check(!is_boxed_kind_tag(id) && boxed_kind(id) == Kind::Void);
    }
}

// Equal size or equal element type does not make a different closed vector
// assignment-compatible. Tuple arity is part of the slot identity too.
void isa_slot_cases(const Module& module, const Plan& plan) {
    projected_kind_cases();
    auto fn = plan.methods.at(plan.entry);
    auto method = *fn.method;
    fn.method = &method;
    method.init_locals = true;
    method.max_stack = 2;
    fn.handlers.clear();
    fn.signature = {{Kind::I32}, {}, false};
    fn.code = {instruction(0, 0x06), instruction(1, 0x0b, 1), instruction(2, 0x07, 1),
               instruction(3, 0x26), instruction(4, 0x16), instruction(5, 0x2a)};
    constexpr Type signed64{Kind::IsaValue, 1};
    constexpr Type unsigned64{Kind::IsaValue, 2};
    constexpr Type signed128{Kind::IsaValue, 13};
    constexpr Type pair64{Kind::IsaValue, 61};
    constexpr Type lastTuple{Kind::IsaValue, 240};
    constexpr Type shapes[] = {signed64, unsigned64, signed128, pair64, lastTuple};
    for (const auto src : shapes) {
        for (const auto dst : shapes) {
            fn.locals = {src, dst};
            if (src == dst) {
                verify(module, plan, fn);
            } else {
                negative(module, plan, fn, 1);
            }
        }
    }
    for (const auto invalid : {0u, 241u, 0xffffffffu}) {
        fn.locals = {{Kind::IsaValue, invalid}, {Kind::IsaValue, invalid}};
        negative(module, plan, fn, 0);
    }
    fn.locals = {{Kind::IsaAddress, 1}, {Kind::IsaAddress, 1}};
    negative(module, plan, fn, 0, 5);
    fn.locals = {signed64, signed64};
    fn.signature.parameters = {signed64};
    negative(module, plan, fn, 0, 5);
    fn.signature.parameters.clear();
    fn.signature.result = signed64;
    negative(module, plan, fn, 0, 5);
    fn.signature.result = {Kind::I32};
    method.init_locals = false;
    fn.code = {instruction(0, 0x12), instruction(2, 0x26), instruction(3, 0x06),
               instruction(4, 0x26), instruction(5, 0x16), instruction(6, 0x2a)};
    negative(module, plan, fn, 3); // ldloca does not initialize a slot.
}

// Start with the actual TypeSpec and MemberRef of a compiled intrinsic.
// Change just one aspect of the decoded plan for each rejection.
void isa_call_cases(const Module& module, Plan plan) {
    auto& fn = plan.methods.at(plan.entry);
    verify(module, plan, fn);
    bool tested_init = false;
    bool tested_call = false;
    for (auto& ins : fn.code) {
        if (ins.op == 0xfe15) {
            auto& shape = plan.types.at(ins.operand);
            if (shape.kind != Kind::IsaValue) continue;
            const Type saved = shape;
            shape.token = saved.token == 1 ? 2u : 1u;
            negative(module, plan, fn, ins.il);
            // Even when both the destination and plan agree on the wrong
            // shape, the underlying TypeSpec must still reject the rewrite.
            const auto locals = fn.locals;
            std::replace(fn.locals.begin(), fn.locals.end(), saved, shape);
            negative(module, plan, fn, ins.il);
            fn.locals = locals;
            shape = saved;
            ins.op = 0x71;
            negative(module, plan, fn, ins.il, 5);
            ins.op = 0xfe15;
            tested_init = true;
        }
        if (ins.op != 0x28) continue;
        auto& call = plan.calls.at(ins.operand);
        if (call.builtin != Builtin::IsaUnsupported) continue;
        const auto saved = call;
        auto& parameters = call.signature.parameters;
        const auto arg = std::find_if(parameters.begin(), parameters.end(), [](Type type) {
            return type.kind == Kind::IsaValue;
        });
        if (arg == parameters.end()) continue;
        arg->token = arg->token == 1 ? 2u : 1u;
        negative(module, plan, fn, ins.il);
        call = saved;
        call.id ^= 1u;
        negative(module, plan, fn, ins.il);
        call = saved;
        call.signature.instance = true;
        negative(module, plan, fn, ins.il);
        call = saved;
        call.signature.result = saved.signature.result == Type{} ? Type{Kind::I32} : Type{};
        negative(module, plan, fn, ins.il);
        call = saved;
        call.builtin = Builtin::None;
        negative(module, plan, fn, ins.il, 5);
        call = saved;
        ins.op = 0x6f;
        negative(module, plan, fn, ins.il);
        ins.op = 0x28;
        tested_call = true;
    }
    check(tested_init && tested_call);
    verify(module, plan, fn);
}

void isa_assembly(const char* path) {
    const auto image = read_image(path);
    const Module module(image);
    for (const auto& method : image.methods) {
        if (method.type != "IsaCases" || (method.flags & 0x17) != 0x16 ||
            method.parameter_count != 1 || !method.supported) continue;
        const auto plan = compile(image, method);
        const auto& entry = plan.methods.at(plan.entry);
        if (std::none_of(entry.locals.begin(), entry.locals.end(), [](Type type) {
            return type.kind == Kind::IsaValue;
        })) continue;
        isa_call_cases(module, plan);
        std::cout << "ISA slot initialization and direct call mutations rejected\n";
        return;
    }
    throw std::runtime_error("missing direct ISA call fixture");
}
