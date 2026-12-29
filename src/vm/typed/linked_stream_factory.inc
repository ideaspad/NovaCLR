// Stream.Synchronized and the private receiver's original constructor chain.
// Shape checks keep unpublished state inside this chain. The interpreter
// executes the null guard, type test, branch, allocation and field store.
bool sync_factory_signature(const Module& m, const Method& method, LinkedSignature& result) {
    if (method.impl_flags || !method.il_size || method.has_sections || method.local_count ||
        method.local_signature || !linked_core_module(m)) return false;
    const auto owner = m.owners.at(method.token);
    const auto& type = m.classes.at(owner);
    if (type.generic) return false;
    const bool factory = method.name == "Synchronized" && method.type == "System.IO.Stream";
    if (!factory && (method.name != ".ctor" || method.calling_convention != 0x20)) return false;
    const auto stream = io_record::stream_type;
    if (factory || method.type == "System.IO.Stream+SyncStream") {
        if (method.parameter_count != 1) return false;
        Shape sig(m, {method.signature_offset, method.signature_size});
        uint32_t parameter = 0, returned = 0;
        if (factory) {
            if (method.flags != 0x96 || method.calling_convention ||
                !stream_definition(m, owner, "Stream", 0x100081) ||
                !sig.take({0, 1, 0x12}) || !sig.type_def(returned) || returned != owner)
                return false;
        } else if (method.flags != 0x1883 || !nested_stream_type(m, owner, "SyncStream") ||
                   !sig.take({0x20, 1, 1})) return false;
        if (!sig.take({0x12}) || !sig.type_def(parameter) || !sig.end() ||
            parameter != (factory ? owner : type.base)) return false;
        result = {{factory ? stream : Type{}, {stream}, !factory}, static_cast<uint8_t>(factory ? 0x12 : 1), {0x12}};
        return true;
    }
    if (method.parameter_count || signature(m.image, method) != Bytes{0x20, 0, 1}) return false;
    if (method.type == "System.IO.Stream") {
        if (method.flags != 0x1884 || !stream_definition(m, owner, "Stream", 0x100081) ||
            !linked_time::named(m, type.base, "MarshalByRefObject")) return false;
    } else if (method.type == "System.MarshalByRefObject") {
        if (method.flags != 0x1884 || type.attributes != 0x100081 ||
            !linked_time::named(m, owner, "MarshalByRefObject") ||
            !linked_time::named(m, type.base, "Object")) return false;
    } else if (method.type != "System.Object" || method.flags != 0x1886 || type.base ||
               type.attributes != 0x102001 || !linked_time::named(m, owner, "Object")) return false;
    result = {{{}, {}, true}, 1, {}};
    return true;
}

bool sync_factory_body(const LinkedFunction& body) {
    const auto& fn = body.function;
    const auto& code = fn.code;
    const auto matches = [&](std::initializer_list<uint32_t> ops) {
        return code.size() == ops.size() &&
            std::equal(code.begin(), code.end(), ops.begin(),
                       [](const Instruction& ins, uint32_t op) { return ins.op == op; });
    };
    if (body.sync_factory()) {
        // ldarg.0; ldstr; call ThrowIfNull; ldarg.0; isinst; dup; brtrue.s ret;
        // pop; ldarg.0; newobj; ret. Tokens are resolved within this module.
        if (!matches({2, 0x72, 0x28, 2, 0x75, 0x25, 0x2d, 0x26, 2, 0x73, 0x2a}) ||
            code[6].target != 10 || body.edges.size() != 4) return false;
        const auto& ctor = body.edges.at(code[9].il);
        return body.edges.at(code[1].il).text == u"stream" &&
            body.edges.at(code[4].il).kind == LinkedKind::StreamInstance &&
            ctor.target && code[4].operand == ctor.target->function.owner &&
            code[4].operand == nested_stream_implementation(*body.module, fn.owner, "SyncStream");
    }
    if (fn.method->type == "System.Object") return matches({0x2a}) && body.edges.empty();
    if (fn.method->type == "System.IO.Stream+SyncStream")
        return matches({2, 0x28, 2, 3, 0x7d, 0x2a}) && body.edges.size() == 2;
    return matches({2, 0x28, 0x2a}) && body.edges.size() == 1;
}

// Only the checked direct base constructor is reachable via family access.
bool sync_factory_call(const LinkedFunction& body, const Instruction& ins, const Method& target) {
    const auto& m = *body.module;
    if (ins.operand != target.token || ins.constraint || !valid_linked_internal(body)) return false;
    LinkedSignature checked;
    if (body.sync_factory()) {
        if (ins.op == 0x28) return monitor_null_check(m, target, checked);
        return ins.op == 0x73 && target.type == "System.IO.Stream+SyncStream" &&
            sync_factory_signature(m, target, checked) &&
            m.classes.at(m.owners.at(target.token)).base == body.function.owner;
    }
    return body.sync_initializer() && ins.op == 0x28 && target.name == ".ctor" &&
        m.classes.at(body.function.owner).base == m.owners.at(target.token) &&
        sync_factory_signature(m, target, checked);
}
