bool string_guard_signature(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.type != "System.ArgumentException" || method.impl_flags || !method.il_size ||
        method.has_sections || method.local_count || method.local_signature || method.calling_convention ||
        method.parameter_count != 2 || !linked_core_module(module)) return false;
    const bool entry = method.name == "ThrowIfNullOrEmpty" || method.name == "ThrowIfNullOrWhiteSpace";
    if ((!entry && method.name != "ThrowNullOrEmptyException" && method.name != "ThrowNullOrWhiteSpaceException") ||
        method.flags != (entry ? 0x96u : 0x91u) ||
        signature(module.image, method) != Bytes{0, 2, 1, 14, 14}) return false;
    const auto owner = module.owners.at(method.token);
    const auto& type = module.classes.at(owner);
    if (!local_system_type(module, owner, "ArgumentException") || type.attributes != 0x102001u ||
        !local_system_type(module, type.base, "SystemException")) return false;
    const auto& tables = module.tables;
    const auto row = method.token & 0xffffffu;
    const auto first = tables.get(6, row, 5);
    const auto end = row == tables.count(6) ? tables.count(8) + 1u : tables.get(6, row + 1, 5);
    if (!first || end != first + 2 || end > tables.count(8) + 1u ||
        tables.get(8, first, 0) || tables.get(8, first, 1) != 1 ||
        tables.get(8, first + 1, 0) != (entry ? 0x1010u : 0u) || tables.get(8, first + 1, 1) != 2)
        return false;
    result = {{{}, {{Kind::String}, {Kind::String}}, false}, 1, {14, 14}};
    return true;
}

// The two guards have identical signatures. Keep each predicate, private throw
// helper and resource getter paired with its own declaration.
bool string_guard_edge(const LinkedFunction& body, const Instruction& ins, const Method& target) {
    const auto& module = *body.module;
    const auto& caller = *body.function.method;
    if (ins.operand != target.token || ins.constraint || target.impl_flags || !target.il_size) return false;
    const auto sig = signature(module.image, target);
    if (caller.flags == 0x96) {
        const bool empty = caller.name == "ThrowIfNullOrEmpty";
        if (ins.op != 0x28) return false;
        if (target.type == "System.String")
            return target.name == (empty ? "IsNullOrEmpty" : "IsNullOrWhiteSpace") &&
                   target.flags == 0x96 && sig == Bytes{0, 1, 2, 14};
        LinkedSignature helper;
        return module.owners.at(target.token) == body.function.owner &&
               target.name == (empty ? "ThrowNullOrEmptyException" : "ThrowNullOrWhiteSpaceException") &&
               string_guard_signature(module, target, helper);
    }
    if (ins.op == 0x73)
        return module.owners.at(target.token) == body.function.owner && target.name == ".ctor" &&
               target.flags == 0x1886 && sig == Bytes{0x20, 2, 1, 14, 14};
    if (ins.op != 0x28) return false;
    if (target.type == "System.SR")
        return target.name == (caller.name == "ThrowNullOrEmptyException" ?
                   "get_Argument_EmptyString" : "get_Argument_EmptyOrWhiteSpaceString") &&
               target.flags == 0x893 && sig == Bytes{0, 0, 14};
    LinkedSignature guard;
    return monitor_null_check(module, target, guard);
}
