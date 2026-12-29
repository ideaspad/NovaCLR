// The object Monitor wrappers share a real IL graph. These contracts only
// project the public signature and authenticate the private VM boundary.
constexpr std::string_view monitor_type = "System.Threading.Monitor";
constexpr std::string_view null_argument = "System.ArgumentNullException";

bool monitor_request(std::string_view name, const Bytes& signature) {
    if (name == "Exit" || name == "Pulse" || name == "PulseAll") return signature == Bytes{0, 1, 1, 28};
    if (name == "Wait") return signature == Bytes{0, 1, 2, 28} || signature == Bytes{0, 2, 2, 28, 8} ||
                               signature == Bytes{0, 3, 2, 28, 8, 2};
    if (name == "Enter") return signature == Bytes{0, 1, 1, 28} || signature == Bytes{0, 2, 1, 28, 16, 2};
    if (name == "TryEnter" && (signature == Bytes{0, 2, 1, 28, 16, 2} ||
        signature == Bytes{0, 2, 2, 28, 8} || signature == Bytes{0, 3, 1, 28, 8, 16, 2})) return true;
    return (name == "IsEntered" || name == "TryEnter") && signature == Bytes{0, 1, 2, 28};
}

// A facade spells the duration as a TypeRef. CoreLib must declare the
// corresponding value type locally. Bind and check the two identities
// independently rather than comparing metadata tokens from separate images.
bool monitor_duration(const Bytes& sig, bool external, uint32_t& token, bool wait) {
    if (sig.size() < 6 || sig[0] || sig[3] != 28 || sig[4] != 0x11 ||
        !((sig[1] == 2 && sig[2] == 2) || (sig[1] == 3 && sig[2] == (wait ? 2 : 1)))) return false;
    size_t pos = 5;
    const auto coded = metadata::accessor::compressed(metadata::ByteReader(sig), pos);
    if ((coded & 3u) != (external ? 1u : 0u) || !(coded >> 2) || (coded >> 2) > 0xffffffu) return false;
    token = (external ? 0x01000000u : 0x02000000u) | (coded >> 2);
    if (sig[1] == 2) return pos == sig.size();
    if (wait) return pos + 1 == sig.size() && sig[pos] == 2;
    return pos + 2 == sig.size() && sig[pos] == 16 && sig[pos + 1] == 2;
}

bool monitor_forward(const LinkedFunction& body, const Method& method) {
    if (body.sync_stream_receiver()) {
        if (method.type != monitor_type || method.flags != 0x96 || method.impl_flags ||
            !method.il_size || !valid_linked_internal(body)) return false;
        const auto sig = signature(body.module->image, method);
        return (method.name == "Enter" && sig == Bytes{0, 2, 1, 28, 16, 2}) ||
               (method.name == "Exit" && sig == Bytes{0, 1, 1, 28});
    }
    if (!body.monitor() || method.type != monitor_type || method.name != body.function.method->name ||
        method.flags != 0x96 || body.function.method->flags != 0x96 ||
        body.module->owners.at(method.token) != body.function.owner) return false;
    const auto sig = signature(body.module->image, method);
    if (method.name == "Wait") return !body.monitor_wait_wrapper() && sig == Bytes{0, 2, 2, 28, 8};
    if (method.name != "TryEnter") return false;
    return (body.slots.parameters == Bytes{28, 0x11} && sig == Bytes{0, 2, 2, 28, 8}) ||
           (body.slots.parameters == Bytes{28, 0x11, 16} && sig == Bytes{0, 3, 1, 28, 8, 16, 2});
}

bool monitor_class(const Module& module, uint32_t owner) {
    const auto rid = owner & 0xffffffu;
    const auto& tables = module.tables;
    if ((owner >> 24) != 2 || !rid || rid > tables.count(2) || tables.get(2, rid, 0) != 0x100181u ||
        tables.string(tables.get(2, rid, 1)) != "Monitor" ||
        tables.string(tables.get(2, rid, 2)) != "System.Threading") return false;
    const auto& cls = module.classes.at(owner);
    const auto base = tables.get(2, rid, 3);
    return !cls.generic && !cls.enclosing && !(base & 3u) && base && (base >> 2) <= tables.count(2) &&
        tables.string(tables.get(2, base >> 2, 1)) == "Object" &&
        tables.string(tables.get(2, base >> 2, 2)) == "System";
}

bool monitor_method(const Module& module, const Method& method, uint16_t flags, uint16_t impl) {
    const auto& tables = module.tables;
    const auto row = method.token & 0xffffffu;
    if (method.type != monitor_type || !linked_core_module(module) || (method.token >> 24) != 6 ||
        !row || row > module.image.methods.size() || &module.image.methods[row - 1] != &method ||
        !monitor_class(module, module.owners.at(method.token)) || method.calling_convention ||
        method.flags != flags || method.impl_flags != impl || tables.get(6, row, 2) != flags ||
        tables.get(6, row, 1) != impl || tables.string(tables.get(6, row, 3)) != method.name ||
        method.has_sections || (impl == 0x1000 ? (method.il_size || tables.get(6, row, 0)) :
                               (!method.il_size || !tables.get(6, row, 0)))) return false;
    const auto range = tables.blob(tables.get(6, row, 4));
    if (range.offset != method.signature_offset || range.size != method.signature_size) return false;
    auto param = tables.get(6, row, 5);
    const auto end = row == tables.count(6) ? tables.count(8) + 1 : tables.get(6, row + 1, 5);
    if (!param || end < param || end > tables.count(8) + 1) return false;
    if (flags == 0x91 && method.name == "Wait") {
        // The generated managed overload carries [return: MarshalAs(Bool)].
        // Authenticate that return row separately from the two arguments.
        if (param == end || tables.get(8, param, 0) != 0x2000 || tables.get(8, param, 1)) return false;
        bool found = false;
        for (uint32_t i = 1; i <= tables.count(13); ++i) {
            if (tables.get(13, i, 0) != ((param << 1) | 1u)) continue;
            if (found || blob(module, 13, i, 1) != Bytes{2}) return false;
            found = true;
        }
        if (!found) return false;
        ++param;
    }
    if (end - param != method.parameter_count) return false;
    for (uint32_t i = param; i < end; ++i) {
        if (tables.get(8, i, 0) || tables.get(8, i, 1) != i - param + 1) return false;
    }
    return true;
}

// The fast paths have distinct private nested enums. Authenticate their
// owners and literal values before interpreting either as an I4.
bool monitor_result(const Module& module, uint32_t owner, uint32_t token, bool leave) {
    const auto row = token & 0xffffffu;
    const auto& tables = module.tables;
    if ((token >> 24) != 2 || !row || row > tables.count(2) || tables.get(2, row, 0) != 0x103 ||
        module.classes.at(token).generic || module.classes.at(token).enclosing != owner ||
        tables.string(tables.get(2, row, 1)) != (leave ? "LeaveHelperAction" : "EnterHelperResult") ||
        tables.get(2, row, 2)) return false;
    const auto base = tables.get(2, row, 3);
    if ((base & 3u) || !base || (base >> 2) > tables.count(2) ||
        tables.string(tables.get(2, base >> 2, 1)) != "Enum" ||
        tables.string(tables.get(2, base >> 2, 2)) != "System") return false;
    const auto first = tables.get(2, row, 4);
    const auto end = row == tables.count(2) ? tables.count(4) + 1 : tables.get(2, row + 1, 4);
    const uint32_t count = leave ? 5 : 3;
    if (!first || end != first + count + 1 || end > tables.count(4) + 1 || tables.get(4, first, 0) != 0x606 ||
        tables.string(tables.get(4, first, 1)) != "value__" || blob(module, 4, first, 2) != Bytes{6, 8}) return false;
    constexpr const char* acquire[] = {"Contention", "Entered", "UseSlowPath"};
    constexpr const char* release[] = {"None", "Signal", "Yield", "Contention", "Error"};
    const auto* names = leave ? release : acquire;
    for (uint32_t i = 0; i < count; ++i) {
        const auto field = first + i + 1;
        Shape type(module, tables.blob(tables.get(4, field, 2)));
        uint32_t actual = 0;
        if (tables.get(4, field, 0) != 0x8056 || tables.string(tables.get(4, field, 1)) != names[i] ||
            !type.take({6, 0x11}) || !type.type_def(actual) || actual != token || !type.end()) return false;
        const auto parent = field << 2;
        uint32_t low = 1, high = tables.count(11) + 1;
        while (low < high) {
            const auto mid = low + (high - low) / 2;
            if (tables.get(11, mid, 1) < parent) low = mid + 1;
            else high = mid;
        }
        if (low > tables.count(11) || tables.get(11, low, 1) != parent || tables.get(11, low, 0) != 8 ||
            blob(module, 11, low, 2) != Bytes{static_cast<uint8_t>(i), 0, 0, 0}) return false;
    }
    return true;
}

bool monitor_local(const Module& module, const Method& method, uint32_t& token) {
    const auto row = method.local_signature & 0xffffffu;
    if (method.local_count != 1 || (method.local_signature >> 24) != 17 || !row ||
        row > module.tables.count(17)) return false;
    Shape local(module, module.tables.blob(module.tables.get(17, row, 0)));
    return local.take({7, 1, 0x11}) && local.type_def(token) && local.end() &&
        monitor_result(module, module.owners.at(method.token), token, method.name == "Exit");
}

bool monitor_leave_type(const Module& module, const Method& method, uint32_t& type) {
    Shape shape(module, module.tables.blob(module.tables.get(6, method.token & 0xffffffu, 4)));
    return shape.take({0, 2, 1, 0x11}) && shape.type_def(type) && shape.end({28}) &&
        monitor_result(module, module.owners.at(method.token), type, true);
}

// A projected I4 does not authorize arbitrary callers to pass a leave action.
bool monitor_slow_call(const LinkedFunction& body, const Method& callee) {
    if (!body.monitor() || callee.type != monitor_type || callee.impl_flags != 8 ||
        body.function.owner != body.module->owners.at(callee.token)) return false;
    const auto& module = *body.module;
    const auto& caller = *body.function.method;
    if (callee.name == "Exit_Slowpath") {
        uint32_t local = 0, parameter = 0;
        return caller.name == "Exit" && monitor_local(module, caller, local) &&
               monitor_leave_type(module, callee, parameter) && local == parameter;
    }
    if (callee.name == "Enter_Slowpath") return caller.name == "Enter";
    if (callee.name != "TryEnter_Slowpath") return false;
    if (callee.parameter_count == 1) return caller.name == "TryEnter" && caller.parameter_count == 1;
    return caller.name == "TryEnter_Timeout_WithLockTaken" ||
           (caller.name == "TryEnter" && body.slots.parameters == Bytes{28, 8});
}

bool monitor_wait_signature(const Module& module, const Method& method, LinkedSignature& result);

bool monitor_signature(const Module& module, const Method& method, bool entry, LinkedSignature& result) {
    const auto& name = method.name;
    const auto sig = signature(module.image, method);
    const bool slow = name == "Enter_Slowpath" || name == "TryEnter_Slowpath" || name == "Exit_Slowpath";
    const bool local = (name == "TryEnter" && (sig == Bytes{0, 1, 2, 28} || sig == Bytes{0, 2, 2, 28, 8})) ||
                       name == "TryEnter_Timeout_WithLockTaken" || name == "Exit";
    uint32_t type = 0;
    if (!monitor_method(module, method, entry ? 0x96 : 0x91, slow ? 8 : 0) ||
        (local ? !monitor_local(module, method, type) : (method.local_count || method.local_signature))) return false;
    constexpr Type object{Kind::Object}, flag{Kind::ByRef, 2}, integer{Kind::I32};
    if (entry) {
        const bool wait = name == "Wait";
        if ((wait || name == "TryEnter") && monitor_duration(sig, false, type, wait)) {
            if (!linked_time::storage(module, type, *linked_time::layout("System.TimeSpan"))) return false;
            constexpr Type duration{Kind::TimeSpan};
            if (sig[1] == 3 && wait) result = {{integer, {object, duration, integer}, false}, 2, {28, 0x11, 2}};
            else if (sig[1] == 3) result = {{{}, {object, duration, flag}, false}, 1, {28, 0x11, 16}};
            else result = {{integer, {object, duration}, false}, 2, {28, 0x11}};
            return true;
        }
        if (!monitor_request(name, sig)) return false;
        if (sig[1] == 3 && wait) result = {{integer, {object, integer, integer}, false}, 2, {28, 8, 2}};
        else if (sig[1] == 3) result = {{{}, {object, integer, flag}, false}, 1, {28, 8, 16}};
        else if (sig[1] == 2 && sig[2] == 2) result = {{integer, {object, integer}, false}, 2, {28, 8}};
        else if (sig[1] == 2) result = {{{}, {object, flag}, false}, 1, {28, 16}};
        else result = {{sig[2] == 2 ? integer : Type{}, {object}, false}, sig[2], {28}};
    } else if (name == "Wait") {
        return monitor_wait_signature(module, method, result);
    } else if (name == "Exit_Slowpath") {
        if (!monitor_leave_type(module, method, type)) return false;
        result = {{{}, {integer, object}, false}, 1, {0x11, 28}};
    } else if (name == "Enter_Slowpath" && sig == Bytes{0, 1, 1, 28}) {
        result = {{{}, {object}, false}, 1, {28}};
    } else if (name == "TryEnter_Slowpath" && sig == Bytes{0, 1, 2, 28}) {
        result = {{integer, {object}, false}, 2, {28}};
    } else if (name == "TryEnter_Slowpath" && sig == Bytes{0, 2, 2, 28, 8}) {
        result = {{integer, {object, integer}, false}, 2, {28, 8}};
    } else if (name == "TryEnter_Timeout_WithLockTaken" && sig == Bytes{0, 3, 1, 28, 8, 16, 2}) {
        result = {{{}, {object, integer, flag}, false}, 1, {28, 8, 16}};
    } else if (name == "ThrowLockTakenException" && sig == Bytes{0, 0, 1}) {
        result = {{{}, {}, false}, 1, {}};
    } else return false;
    return true;
}

bool monitor_null_check(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.type != null_argument || method.name != "ThrowIfNull" || method.flags != 0x96 ||
        method.impl_flags || !method.il_size || method.has_sections || method.local_count ||
        !linked_core_module(module) || signature(module.image, method) != Bytes{0, 2, 1, 28, 14}) return false;
    result = {{{}, {{Kind::Object}, {Kind::String}}, false}, 1, {28, 14}};
    return true;
}

bool monitor_edge(const LinkedFunction& body, const Method& method, uint32_t op, LinkedEdge& edge) {
    const auto& module = *body.module;
    const auto& caller = *body.function.method;
    if (op != 0x28 || caller.type != monitor_type || method.type != monitor_type ||
        module.owners.at(method.token) != body.function.owner) return false;
    const auto& name = method.name;
    constexpr Type object{Kind::Object}, integer{Kind::I32};
    const auto sig = signature(module.image, method);
    if (!monitor_method(module, method, 0x91, 0x1000)) return false;
    if (name == "Exit_FastPath" && caller.name == "Exit") {
        Shape shape(module, module.tables.blob(module.tables.get(6, method.token & 0xffffffu, 4)));
        uint32_t type = 0, local = 0;
        if (!shape.take({0, 1, 0x11}) || !shape.type_def(type) || !shape.end({28}) ||
            !monitor_local(module, caller, local) || type != local) return false;
        edge.signature = {integer, {object}, false};
        edge.kind = LinkedKind::MonitorExit;
    } else if (name == "TryEnter_FastPath_WithTimeout" &&
        (caller.name == "TryEnter" || caller.name == "TryEnter_Timeout_WithLockTaken")) {
        Shape shape(module, module.tables.blob(module.tables.get(6, method.token & 0xffffffu, 4)));
        uint32_t type = 0, local = 0;
        if (!shape.take({0, 2, 0x11}) || !shape.type_def(type) || !shape.end({28, 8}) ||
            !monitor_local(module, caller, local) || type != local) return false;
        edge.signature = {integer, {object, integer}, false};
        edge.kind = LinkedKind::MonitorTry;
    } else if (sig == Bytes{0, 1, 2, 28}) {
        if (name == "TryEnter_FastPath" && caller.name == "Enter") edge.kind = LinkedKind::MonitorEnter;
        else if (name == "IsEnteredNative" && caller.name == "IsEntered") edge.kind = LinkedKind::MonitorOwned;
        else return false;
        edge.signature = {integer, {object}, false};
    } else return false;
    edge.service = &method;
    return true;
}
