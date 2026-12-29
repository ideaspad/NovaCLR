// Bound in linked_scalar.cpp so the VM transitions share the exact
// ObjectHandleOnStack, Unsafe.AsPointer and QCall checks used by Monitor.
DispatchCapture DispatchCapture::bind(const Module& core, uint32_t capture, uint32_t reject) {
    DispatchCapture result;
    result.image = &core.image;
    const auto& tables = core.tables;
    constexpr uint32_t mask = 0xffffffu;
    const auto require = [](bool valid, const char* reason) {
        if (!valid) unsupported(reason);
    };
    require(linked_core_module(core), "invalid capture CoreLib identity");

    const auto method = [&](uint32_t token, std::string_view name, uint32_t flags) -> const Method& {
        const auto& m = definition(core.image, token);
        const auto convention = (flags & 0x10u) ? 0u : 0x20u;
        require(m.name == name && m.flags == flags && m.calling_convention == convention &&
                !m.impl_flags && !m.has_sections && m.il_size && m.il_size <= 256,
                "invalid capture method");
        return m;
    };
    // The accepted straight-line stack effects are fixed. Only ThrowIfNull
    // can branch. Validate its target as an instruction index before entry.
    const auto body = [&](Body id, const Method& m, unsigned stack,
                          std::initializer_list<uint32_t> ops) -> const std::vector<Instruction>& {
        require(m.max_stack >= stack && (id == Freeze ? m.local_count == 2 :
                !m.local_count && !m.local_signature), "invalid capture stack or locals");
        Function fn;
        fn.method = &m;
        fn.origin = result.image;
        decode(core, fn);
        require(fn.code.size() == ops.size(), "unsupported capture IL length");
        size_t i = 0;
        for (const auto op : ops) {
            const auto& ins = fn.code[i++];
            require(ins.op == op && !ins.constraint && !ins.is_volatile && !ins.read_only &&
                    !ins.tail && !ins.alignment, "unsupported capture IL instruction");
        }
        result.code[id] = {&m, std::move(fn.code)};
        return result.code[id].instructions;
    };
    const auto field = [&](uint32_t token, uint32_t owner, std::string_view name, uint32_t flags) {
        const auto row = token & mask;
        const auto type = owner & mask;
        require(token >> 24 == 4 && row >= tables.get(2, type, 4) &&
                (type == tables.count(2) || row < tables.get(2, type + 1, 4)) &&
                tables.get(4, row, 0) == flags && tables.string(tables.get(4, row, 1)) == name,
                "invalid capture field");
        return Shape(core, tables.blob(tables.get(4, row, 2)));
    };
    const auto& root = method(capture, "Capture", 0x96);
    const auto edi = core.owners.at(capture);
    Shape entry(core, {root.signature_offset, root.signature_size});
    uint32_t owner = 0, error = 0;
    require(timeout_class(core, edi, "System.Runtime.ExceptionServices", "ExceptionDispatchInfo", 0x100101) &&
            entry.take({0, 1, 0x12}) && entry.type_def(owner) && owner == edi &&
            entry.take({0x12}) && entry.type_def(error) && entry.end() &&
            timeout_class(core, error, "System", "Exception", 0x102001), "invalid capture signature");
    const auto& calls = body(Capture, root, 2, {2, 0x72, 0x28, 2, 0x73, 0x2a});
    result.parameter = metadata::UserStringHeap(core.pe).read(calls[1].operand,
                                                             root.il_offset + calls[1].il + 1, 1024);
    const auto& guard = method(calls[2].operand, "ThrowIfNull", 0x96);
    const auto argument = core.owners.at(guard.token);
    require(timeout_class(core, argument, "System", "ArgumentNullException", 0x102001) &&
            signature(core.image, guard) == Bytes{0, 2, 1, 0x1c, 0xe}, "invalid capture argument guard");
    const auto& test = body(Guard, guard, 1, {2, 0x2d, 3, 0x28, 0x2a});
    const auto& fail = method(test[3].operand, "Throw", 0x93);
    require(test[1].target == 4 && fail.token == reject && core.owners.at(reject) == argument &&
            signature(core.image, fail) == Bytes{0, 1, 1, 0xe}, "invalid capture failure edge");
    const auto& throwing = body(Reject, fail, 1, {2, 0x73, 0x7a});
    const auto& null_ctor = method(throwing[1].operand, ".ctor", 0x1886);
    require(core.owners.at(null_ctor.token) == argument &&
            signature(core.image, null_ctor) == Bytes{0x20, 1, 1, 0xe}, "invalid argument exception constructor");

    const auto& ctor = method(calls[4].operand, ".ctor", 0x1881);
    Shape init(core, {ctor.signature_offset, ctor.signature_size});
    uint32_t type = 0;
    require(core.owners.at(ctor.token) == edi && init.take({0x20, 1, 1, 0x12}) &&
            init.type_def(type) && type == error && init.end(), "invalid capture constructor");
    const auto& assign = body(Constructor, ctor, 2, {2, 0x28, 2, 3, 0x7d, 2, 3, 0x6f, 0x7d, 0x2a});
    const auto& base = method(assign[1].operand, ".ctor", 0x1886);
    require(core.owners.at(base.token) == core.classes.at(edi).base &&
            timeout_class(core, core.owners.at(base.token), "System", "Object", 0x102001) &&
            signature(core.image, base) == Bytes{0x20, 0, 1}, "invalid capture base constructor");
    body(Base, base, 0, {0x2a});
    auto exception_field = field(assign[4].operand, edi, "_exception", 0x21);
    auto saved_field = field(assign[8].operand, edi, "_dispatchState", 0x21);
    uint32_t state = 0;
    require(exception_field.take({6, 0x12}) && exception_field.type_def(type) && type == error &&
            exception_field.end() && saved_field.take({6, 0x11}) && saved_field.type_def(state) &&
            saved_field.end() && core.classes.at(state).enclosing == error &&
            tables.get(2, state & mask, 0) == 0x10010d &&
            tables.string(tables.get(2, state & mask, 1)) == "DispatchState" &&
            tables.string(tables.get(2, state & mask, 2)).empty(), "invalid capture state layout");

    const auto& freeze = method(assign[7].operand, "CaptureDispatchState", 0x83);
    Shape returning(core, {freeze.signature_offset, freeze.signature_size});
    require(core.owners.at(freeze.token) == error && returning.take({0x20, 0, 0x11}) &&
            returning.type_def(type) && type == state && returning.end() &&
            freeze.local_signature >> 24 == 17, "invalid capture state signature");
    Shape locals(core, tables.blob(tables.get(17, freeze.local_signature & mask, 0)));
    require(locals.take({7, 2, 0x12}) && locals.type_def(type) && type == error &&
            locals.end({0x1c}), "invalid frozen stack locals");
    const auto& save = body(Freeze, freeze, 4,
        {2, 0x0a, 0x14, 0x0b, 0x12, 0x28, 0x12, 0x28, 0x28, 7, 2, 0x7b, 2, 0x7b, 2, 0x7b, 0x73, 0x2a});
    require(save[4].operand == 0 && save[6].operand == 1 && save[5].operand >> 24 == 43 &&
            save[7].operand >> 24 == 43, "invalid frozen stack handles");
    const auto first = save[5].operand & mask;
    const auto next = save[7].operand & mask;
    const auto coded = tables.get(43, first, 0);
    Shape exception_arg(core, tables.blob(tables.get(43, first, 1)));
    require(!(coded & 1) && coded == tables.get(43, next, 0) && exception_arg.take({10, 1, 0x12}) &&
            exception_arg.type_def(type) && type == error && exception_arg.end() &&
            blob(core, 43, next, 1) == Bytes{10, 1, 0x1c}, "invalid frozen stack handle instantiation");
    const auto& create = definition(core.image, 0x06000000u | (coded >> 1));
    Shape handle_sig(core, {create.signature_offset, create.signature_size});
    uint32_t bound = 0, handle = 0;
    require(create.name == "Create" && timeout_declaration(core, create, 0x93, 0x10) &&
            timeout_generic(core, create, bound, 4) && !bound && handle_sig.take({0x10, 1, 1, 0x11}) &&
            handle_sig.type_def(handle) && handle_sig.end({0x10, 0x1e, 0}) &&
            core.owners.at(create.token) == handle &&
            timeout_class(core, handle, "System.Runtime.CompilerServices", "ObjectHandleOnStack", 0x100108) &&
            monitor_handle(core, handle, create), "invalid frozen stack handle transition");
    const auto& qcall = definition(core.image, save[8].operand);
    Shape native(core, {qcall.signature_offset, qcall.signature_size});
    require(core.owners.at(qcall.token) == error && qcall.name == "GetFrozenStackTrace" &&
            monitor_import(core, qcall, "ExceptionNative_GetFrozenStackTrace") &&
            native.take({0, 2, 1, 0x11}) && native.type_def(type) && type == handle &&
            native.take({0x11}) && native.type_def(type) && type == handle && native.end(),
            "invalid frozen stack QCall");
    require(field(save[11].operand, error, "_remoteStackTraceString", 1).end({6, 0x0e}) &&
            field(save[13].operand, error, "_ipForWatsonBuckets", 1).end({6, 0x19}) &&
            field(save[15].operand, error, "_watsonBuckets", 1).end({6, 0x1d, 5}),
            "invalid frozen stack exception fields");
    const auto& state_ctor = method(save[16].operand, ".ctor", 0x1886);
    require(core.owners.at(state_ctor.token) == state &&
            signature(core.image, state_ctor) == Bytes{0x20, 4, 1, 0x1c, 0xe, 0x19, 0x1d, 5},
            "invalid frozen stack constructor");
    const auto& copy = body(State, state_ctor, 2, {2, 3, 0x7d, 2, 4, 0x7d, 2, 5, 0x7d, 2, 0xe, 0x7d, 0x2a});
    require(copy[10].operand == 4 && field(copy[2].operand, state, "StackTrace", 0x26).end({6, 0x1c}) &&
            field(copy[5].operand, state, "RemoteStackTrace", 0x26).end({6, 0x0e}) &&
            field(copy[8].operand, state, "IpForWatsonBuckets", 0x26).end({6, 0x19}) &&
            field(copy[11].operand, state, "WatsonBuckets", 0x26).end({6, 0x1d, 5}),
            "invalid frozen stack state fields");
    return result;
}
