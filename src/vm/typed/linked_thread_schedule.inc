// The public Thread wrappers execute their original IL. Only their private
// QCall imports have an OS implementation. TimeSpan conversion and argument
// checks stay in the same managed graph as the Monitor timeout helpers.
bool thread_schedule_signature(const Module& module, const Method& method, LinkedSignature& result) {
    const bool spin = method.name == "SpinWait";
    const bool long_spin = method.name == "LongSpinWait";
    if (method.type != "System.Threading.Thread" ||
        (method.name != "Yield" && method.name != "Sleep" && !spin && !long_spin)) return false;
    const auto owner = module.owners.at(method.token);
    if (!timeout_class(module, owner, "System.Threading", "Thread", 0x100101) ||
        module.classes.at(owner).generic) return false;
    const auto sig = signature(module.image, method);
    if (method.name == "Yield") {
        if (method.parameter_count || sig != Bytes{0, 0, 2} ||
            !timeout_declaration(module, method, 0x96, 0)) return false;
        result = {{{Kind::I32}, {}, false}, 2, {}};
    } else if (method.parameter_count != 1) {
        return false;
    } else if (spin || long_spin) {
        if (sig != Bytes{0, 1, 1, 8} ||
            !timeout_declaration(module, method, long_spin ? 0x91 : 0x96, 0, long_spin ? 8 : 0))
            return false;
        result = {{{}, {{Kind::I32}}, false}, 1, {8}};
    } else if (sig == Bytes{0, 1, 1, 8}) {
        if (!timeout_declaration(module, method, 0x96, 0, 8)) return false;
        result = {{{}, {{Kind::I32}}, false}, 1, {8}};
    } else {
        const auto duration = linked_value_parameter(sig, 1);
        if (duration >> 24 != 2 || !timeout_declaration(module, method, 0x96, 0) ||
            !linked_time::storage(module, duration, *linked_time::layout("System.TimeSpan"))) return false;
        result = {{{}, {{Kind::TimeSpan}}, false}, 1, {0x11}};
    }
    return true;
}

// YieldInternal returns Interop.BOOL, a nested Int32 enum. The public IL
// converts its evaluation-stack value to System.Boolean with cgt.un.
bool thread_yield_result(const Module& module, const Method& method) {
    Shape sig(module, {method.signature_offset, method.signature_size});
    uint32_t token = 0;
    if (!sig.take({0, 0, 0x11}) || !sig.type_def(token) || !sig.end()) return false;
    const auto& type = module.classes.at(token);
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if (type.generic || type.attributes != 0x105 || !linked_time::named(module, type.base, "Enum") ||
        !timeout_class(module, type.enclosing, "", "Interop", 0x100180) ||
        t.string(t.get(2, row, 1)) != "BOOL" || !t.string(t.get(2, row, 2)).empty()) return false;
    const auto field = t.get(2, row, 4);
    const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
    return field && field + 3 == end && end <= t.count(4) + 1 &&
           t.get(4, field, 0) == 0x606 && t.string(t.get(4, field, 1)) == "value__" &&
           blob(module, 4, field, 2) == Bytes{6, 8};
}

bool thread_schedule_service(const LinkedFunction& body, const Instruction& ins,
                             const Method& method, LinkedEdge& edge) {
    if (!body.thread_schedule() || ins.op != 0x28 || ins.constraint || ins.tail ||
        ins.operand != method.token || method.type != body.function.method->type ||
        method.rva || method.body_size || method.has_sections || method.local_signature || method.local_count)
        return false;
    const auto& module = *body.module;
    if (module.owners.at(method.token) != body.function.owner) return false;
    if (body.function.method->name == "Yield") {
        if (method.name != "YieldInternal" || method.parameter_count ||
            !monitor_import(module, method, "ThreadNative_YieldThread") ||
            !thread_yield_result(module, method)) return false;
        edge.kind = LinkedKind::ThreadYield;
        edge.signature.result = {Kind::I32};
    } else {
        if (body.slots.parameters != Bytes{8} || method.parameter_count != 1 ||
            signature(module.image, method) != Bytes{0, 1, 1, 8}) return false;
        const auto& caller = body.function.method->name;
        if (caller == "Sleep") {
            if (method.name != "SleepInternal" || !monitor_import(module, method, "ThreadNative_Sleep"))
                return false;
            edge.kind = LinkedKind::ThreadSleep;
        } else {
            // The two imports share a QCall name, but their private tokens
            // belong to separate IL callers. They are not interchangeable.
            if ((caller != "SpinWait" && caller != "LongSpinWait") ||
                method.name != (caller == "SpinWait" ? "SpinWaitInternal" : "LongSpinWaitInternal") ||
                !monitor_import(module, method, "ThreadNative_SpinWait")) return false;
            edge.kind = LinkedKind::ThreadSpin;
        }
        edge.signature.parameters = {{Kind::I32}};
    }
    edge.service = &method;
    return true;
}
