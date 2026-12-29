// Int32 or Int64 closes the single parameter of ArgumentOutOfRangeException's
// comparison helpers. Check the constraint and the concrete interface slot in
// their originating module before permitting a constrained callvirt.
constexpr std::string_view range_type = "System.ArgumentOutOfRangeException";

bool timeout_class(const Module& module, uint32_t token, std::string_view space,
                   std::string_view name, uint32_t flags) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    return token >> 24 == 2 && row && row <= t.count(2) && t.get(2, row, 0) == flags &&
        t.string(t.get(2, row, 1)) == name && t.string(t.get(2, row, 2)) == space &&
        !module.classes.at(token).enclosing;
}

bool timeout_declaration(const Module& module, const Method& method, uint32_t flags, uint8_t convention,
                         uint16_t impl = 0) {
    const auto& t = module.tables;
    const auto row = method.token & 0xffffffu;
    if (!linked_core_module(module) || &definition(module.image, method.token) != &method ||
        method.has_sections || !method.il_size || !t.get(6, row, 0) || method.local_count ||
        method.local_signature || method.impl_flags != impl || t.get(6, row, 1) != impl || method.flags != flags ||
        t.get(6, row, 2) != flags || method.calling_convention != convention ||
        t.string(t.get(6, row, 3)) != method.name) return false;
    const auto range = t.blob(t.get(6, row, 4));
    return range.offset == method.signature_offset && range.size == method.signature_size;
}

bool timeout_conversion(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.type != "System.Threading.WaitHandle" || method.name != "ToTimeoutMilliseconds" ||
        !timeout_declaration(module, method, 0x93, 0) || method.parameter_count != 1) return false;
    const auto owner = module.owners.at(method.token);
    const auto& cls = module.classes.at(owner);
    if (!timeout_class(module, owner, "System.Threading", "WaitHandle", 0x100081) || cls.generic ||
        !linked_time::named(module, cls.base, "MarshalByRefObject")) return false;
    Shape sig(module, module.tables.blob(module.tables.get(6, method.token & 0xffffffu, 4)));
    uint32_t duration = 0;
    if (!sig.take({0, 1, 8, 0x11}) || !sig.type_def(duration) || !sig.end() ||
        !linked_time::storage(module, duration, *linked_time::layout("System.TimeSpan"))) return false;
    result = {{{Kind::I32}, {{Kind::TimeSpan}}, false}, 8, {0x11}};
    return true;
}

bool timeout_slot(const Module& module, uint32_t spec, uint8_t argument, uint32_t& iface) {
    if (!spec || spec > module.tables.count(27)) return false;
    Shape type(module, module.tables.blob(module.tables.get(27, spec, 0)));
    return type.take({0x15, 0x12}) && type.type_def(iface) &&
        (argument ? type.end({1, argument}) : type.end({1, 0x1e, 0})) &&
        timeout_class(module, iface, "System", "IComparable`1", 0x1000a1);
}

bool timeout_generic(const Module& module, const Method& method, uint32_t& constraint, uint32_t flags = 0) {
    const auto& t = module.tables;
    uint32_t parameter = 0;
    const auto owner = ((method.token & 0xffffffu) << 1) | 1u;
    for (uint32_t i = 1; i <= t.count(42); ++i) {
        if (t.get(42, i, 2) != owner) continue;
        if (parameter || t.get(42, i, 0) || t.get(42, i, 1) != flags) return false;
        parameter = i;
    }
    if (!parameter) return false;
    constraint = 0;
    for (uint32_t i = 1; i <= t.count(44); ++i) {
        if (t.get(44, i, 0) != parameter) continue;
        const auto bound = t.get(44, i, 1);
        if (constraint || (bound & 3u) != 2 || !(bound >> 2)) return false;
        constraint = bound >> 2;
    }
    return true;
}

// Public checks have one optional final string. The private throw helpers
// have the same raw signature but all their parameters are required.
bool range_parameters(const Module& module, const Method& method, bool entry) {
    const auto& tables = module.tables;
    const auto row = method.token & 0xffffffu;
    const auto first = tables.get(6, row, 5);
    const auto end = row == tables.count(6) ? tables.count(8) + 1u : tables.get(6, row + 1, 5);
    if (!first || end != first + method.parameter_count || end > tables.count(8) + 1u) return false;
    for (auto i = first; i < end; ++i) {
        if (tables.get(8, i, 1) != i - first + 1 || tables.get(8, i, 0) != (entry && i + 1 == end ? 0x1010u : 0u))
            return false;
    }
    return true;
}

bool number_guard_signature(const Module& module, const Method& method, uint8_t tag, LinkedSignature& result) {
    uint32_t spec = 0;
    const bool entry = method.flags == 0x96;
    if (!linked_range_integer(tag) || !range_guard(module, method) ||
        !timeout_declaration(module, method, entry ? 0x96 : 0x91, 0x10) ||
        !timeout_class(module, module.owners.at(method.token), "System", "ArgumentOutOfRangeException", 0x102001) ||
        !range_parameters(module, method, entry) || !timeout_generic(module, method, spec)) return false;
    if (entry) {
        if (!spec || spec > module.tables.count(27)) return false;
        Shape shape(module, module.tables.blob(module.tables.get(27, spec, 0)));
        uint32_t owner = 0;
        if (!shape.take({0x15, 0x12}) || !shape.type_def(owner) || !shape.end({1, 0x1e, 0}) ||
            !timeout_class(module, owner, "System.Numerics", "INumberBase`1", 0x1000a1)) return false;
    } else if (spec) return false;
    return linked_signature(signature(module.image, method), tag, true, result);
}

bool timeout_candidate(const Method& method) {
    if (method.type != range_type) return false;
    const auto& name = method.name;
    return name == "ThrowIfEqual" || name == "ThrowEqual" ||
           name == "ThrowIfNotEqual" || name == "ThrowNotEqual" ||
           name == "ThrowIfLessThan" || name == "ThrowLess" ||
           name == "ThrowIfGreaterThan" || name == "ThrowGreater" ||
           name == "ThrowIfLessThanOrEqual" || name == "ThrowLessEqual" ||
           name == "ThrowIfGreaterThanOrEqual" || name == "ThrowGreaterEqual";
}

bool timeout_guard(const Module& module, const Method& method, uint8_t argument, LinkedSignature& result) {
    const bool check = !linked_range_helper(method.name).empty();
    const bool ordered = check && method.name != "ThrowIfEqual" && method.name != "ThrowIfNotEqual";
    uint32_t bound = 0, iface = 0;
    if (!linked_range_integer(argument) || !timeout_candidate(method) ||
        method.parameter_count != 3 || !range_parameters(module, method, check) ||
        !timeout_declaration(module, method, check ? 0x96 : 0x91, 0x10) ||
        !timeout_class(module, module.owners.at(method.token), "System", "ArgumentOutOfRangeException", 0x102001) ||
        signature(module.image, method) != Bytes{0x10, 1, 3, 1, 0x1e, 0, 0x1e, 0, 14} ||
        !timeout_generic(module, method, bound) ||
        (ordered ? !timeout_slot(module, bound, 0, iface) : bound != 0)) return false;
    const Type integer{argument >= 10 ? Kind::I64 : Kind::I32};
    result = {{{}, {integer, integer, {Kind::String}}, false}, 1, {argument, argument, 14}};
    return true;
}

uint8_t timeout_closure(const LinkedFunction& body, const Method& callee, const Bytes& args) {
    if (callee.type != range_type) return 0;
    const auto& caller = *body.function.method;
    if ((caller.type == monitor_type && caller.name == "TryEnter_Slowpath") || body.monitor_wait_wrapper() ||
        (body.thread_schedule() && caller.name == "Sleep" && body.slots.parameters == Bytes{8}))
        return callee.name == "ThrowIfLessThan" && args == Bytes{10, 1, 8} ? 8 : 0;
    // Decimal's public parts constructor promotes the byte scale to Int32.
    if (caller.type == "System.Decimal" && body.slots.parameters == Bytes{8, 8, 8, 2, 5} &&
        linked_value_ctor(body))
        return callee.name == "ThrowIfGreaterThan" && args == Bytes{10, 1, 8} ? 8 : 0;
    if (caller.type == "System.Threading.WaitHandle" && caller.name == "ToTimeoutMilliseconds")
        return (callee.name == "ThrowIfLessThan" || callee.name == "ThrowIfGreaterThan") &&
               args == Bytes{10, 1, 10} ? 10 : 0;
    if ((!body.comparison_guard() && !body.equality_guard()) || args != Bytes{10, 1, 0x1e, 0}) return 0;
    if (callee.name != linked_range_helper(caller.name)) return 0;
    return body.slots.parameters.front();
}

// Keep same-signature private throws and resource getters tied to their guard.
bool range_dependency(const LinkedFunction& body, const Instruction& ins, const Method& target) {
    const auto& caller = *body.function.method;
    if (body.range_check())
        return ins.op == 0x28 && ins.operand >> 24 == 43 && target.type == range_type &&
               target.name == linked_range_helper(caller.name);
    if (ins.operand >> 24 != 6 || ins.constraint) return false;
    const auto sig = signature(body.module->image, target);
    if (ins.op == 0x73)
        return body.module->owners.at(target.token) == body.function.owner && target.name == ".ctor" &&
               target.flags == 0x1886 && sig == Bytes{0x20, 3, 1, 14, 28, 14};
    if (ins.op != 0x28 || target.type != "System.SR") return false;
    if (target.name == "Format")
        return target.flags == 0x93 && (caller.parameter_count == 2 ? sig == Bytes{0, 3, 14, 14, 28, 28}
                                                                  : sig == Bytes{0, 4, 14, 14, 28, 28, 28});
    if (target.flags != 0x893 || sig != Bytes{0, 0, 14}) return false;
    const auto& name = caller.name;
    if (name == "ThrowEqual") return target.name == "get_ArgumentOutOfRange_Generic_MustBeNotEqual";
    if (name == "ThrowNotEqual") return target.name == "get_ArgumentOutOfRange_Generic_MustBeEqual";
    if (name == "ThrowZero") return target.name == "get_ArgumentOutOfRange_Generic_MustBeNonZero";
    if (name == "ThrowNegative") return target.name == "get_ArgumentOutOfRange_Generic_MustBeNonNegative";
    if (name == "ThrowNegativeOrZero")
        return target.name == "get_ArgumentOutOfRange_Generic_MustBeNonNegativeNonZero";
    if (name == "ThrowGreater") return target.name == "get_ArgumentOutOfRange_Generic_MustBeLessOrEqual";
    if (name == "ThrowGreaterEqual") return target.name == "get_ArgumentOutOfRange_Generic_MustBeLess";
    if (name == "ThrowLess") return target.name == "get_ArgumentOutOfRange_Generic_MustBeGreaterOrEqual";
    return name == "ThrowLessEqual" && target.name == "get_ArgumentOutOfRange_Generic_MustBeGreater";
}

// EqualityComparer<!!0> belongs to the guard's method scope. The getter
// returns EqualityComparer<!0> in the declaring type's own scope.
bool range_comparer_edge(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    if (!body.equality_guard() || !body.module || !linked_core_module(*body.module) ||
        body.function.origin != &body.module->image || body.scope.image != body.function.origin ||
        (ins.op != 0x28 && ins.op != 0x6f) || ins.constraint || ins.tail || ins.operand >> 24 != 10 ||
        body.slots.parameters.size() != 3) return false;
    const auto tag = body.slots.parameters.front();
    const auto receiver = TimeComparerRequest::integer_equality(tag);
    if (receiver == Type{} || body.slots.parameters != Bytes{tag, tag, 14}) return false;
    const auto& module = *body.module;
    const auto& tables = module.tables;
    const auto row = ins.operand & 0xffffffu;
    if (!row || row > tables.count(10)) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || parent >> 3 > tables.count(27)) return false;
    Shape owner(module, tables.blob(tables.get(27, parent >> 3, 0)));
    uint32_t comparer = 0;
    if (!owner.take({0x15, 0x12}) || !owner.type_def(comparer) || !owner.end({1, 0x1e, 0}) ||
        !timeout_class(module, comparer, "System.Collections.Generic", "EqualityComparer`1", 0x102081))
        return false;
    Shape signature_shape(module, tables.blob(tables.get(10, row, 2)));
    const auto name = tables.string(tables.get(10, row, 1));
    if (ins.op == 0x28) {
        uint32_t result = 0;
        if (name != "get_Default" || !signature_shape.take({0, 0, 0x15, 0x12}) ||
            !signature_shape.type_def(result) || result != comparer || !signature_shape.end({1, 0x13, 0}))
            return false;
        edge.signature = {receiver, {}, false};
    } else {
        if (name != "Equals" || !signature_shape.end({0x20, 2, 2, 0x13, 0, 0x13, 0})) return false;
        const Type integer{tag >= 10 ? Kind::I64 : Kind::I32};
        edge.signature = {{Kind::I32}, {integer, integer}, true};
    }
    edge.kind = LinkedKind::RangeComparer;
    edge.element = tag;
    edge.data = {comparer};
    return true;
}

bool timeout_compare(const Module& module, const Method& method, LinkedSignature& result) {
    const bool wide = method.type == "System.Int64";
    const uint8_t tag = wide ? 10 : 8;
    if ((!wide && method.type != "System.Int32") || method.name != "CompareTo" ||
        !timeout_declaration(module, method, 0x1e6, 0x20) ||
        !timeout_class(module, module.owners.at(method.token), "System", wide ? "Int64" : "Int32", 0x102109) ||
        signature(module.image, method) != Bytes{0x20, 1, 8, tag}) return false;
    result = {{{Kind::I32}, {{wide ? Kind::I64 : Kind::I32}}, true}, 8, {tag}};
    return true;
}

// Verify the declared interface slot as well as the concrete method. An
// explicit implementation would require MethodImpl dispatch, which this
// implicit IComparable<T> binding deliberately does not provide.
bool timeout_interface(const Module& module, uint32_t iface, uint32_t owner) {
    const auto& t = module.tables;
    const auto row = iface & 0xffffffu;
    const auto slot = t.get(2, row, 5);
    const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
    if (!slot || slot + 1 != end || slot > t.count(6)) return false;
    const auto& method = definition(module.image, 0x06000000u | slot);
    if (module.owners.at(method.token) != iface || method.name != "CompareTo" ||
        method.calling_convention != 0x20 || method.flags != 0x5c6 || method.impl_flags ||
        method.il_size || t.get(6, slot, 0) || t.get(6, slot, 1) || t.get(6, slot, 2) != 0x5c6 ||
        t.string(t.get(6, slot, 3)) != method.name ||
        signature(module.image, method) != Bytes{0x20, 1, 8, 0x13, 0}) return false;
    for (uint32_t i = 1; i <= t.count(25); ++i) {
        if (t.get(25, i, 0) != owner) continue;
        const auto declared = t.get(25, i, 2);
        if (!(declared & 1u)) {
            if ((declared >> 1) == slot) return false;
        } else {
            const auto ref = declared >> 1;
            if (!ref || ref > t.count(10) || t.string(t.get(10, ref, 1)) == "CompareTo") return false;
        }
    }
    return true;
}

bool integer_reader_signature(const Module& module, const Method& method, LinkedSignature& result);

const Method* timeout_target(const LinkedFunction& body, const Instruction& ins) {
    const auto& module = *body.module;
    const auto& t = module.tables;
    const auto& caller = *body.function.method;
    const auto row = ins.operand & 0xffffffu;
    if (!body.comparison_guard() || ins.op != 0x6f ||
        (ins.constraint >> 24) != 27 || blob(module, 27, ins.constraint & 0xffffffu, 0) != Bytes{0x1e, 0} ||
        (ins.operand >> 24) != 10 || !row || row > t.count(10) ||
        t.string(t.get(10, row, 1)) != "CompareTo" || blob(module, 10, row, 2) != Bytes{0x20, 1, 8, 0x13, 0})
        return nullptr;
    uint32_t bound = 0, iface = 0;
    if (!timeout_generic(module, caller, bound) || !timeout_slot(module, bound, 0, iface) ||
        t.get(10, row, 0) != ((bound << 3) | 4u)) return nullptr;
    // Require the exact IComparable<T> InterfaceImpl. Neither an unrelated
    // CompareTo(object) nor a method on a similarly named type is sufficient.
    const auto argument = body.slots.parameters.front();
    const auto name = std::string_view(TimeComparerRequest::integer_name(argument)).substr(7);
    const Method* target = nullptr;
    for (uint32_t i = 1; i <= t.count(9); ++i) {
        const auto owner = t.get(9, i, 0);
        const auto code = t.get(9, i, 1);
        uint32_t actual = 0;
        if ((code & 3u) != 2 || !timeout_class(module, 0x02000000u | owner, "System", name, 0x102109) ||
            !timeout_slot(module, code >> 2, argument, actual) || actual != iface) continue;
        if (!timeout_interface(module, iface, owner)) return nullptr;
        const auto end = owner == t.count(2) ? t.count(6) + 1 : t.get(2, owner + 1, 5);
        for (auto n = t.get(2, owner, 5); n < end; ++n) {
            const auto& method = definition(module.image, 0x06000000u | n);
            LinkedSignature slots;
            if (method.name != "CompareTo" || !integer_reader_signature(module, method, slots) ||
                slots.parameters != Bytes{argument}) continue;
            if (target || module.owners.at(method.token) != (0x02000000u | owner)) return nullptr;
            target = &method;
        }
    }
    return target;
}
