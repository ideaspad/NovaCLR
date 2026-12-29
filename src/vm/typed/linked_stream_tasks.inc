// Included by linked_scalar.cpp. The only closed method argument admitted by
// these stream bodies is Int32. Keep the original MethodSpec at the call site.
namespace stream_async {
bool helper(const Module& m, const Method& method, LinkedSignature& slots, Type& receiver,
            std::vector<Type>& vars) {
    if (!linked_core_module(m) || !method.il_size || method.has_sections) return false;
    const auto owner = m.owners.at(method.token);
    const auto& t = m.tables;
    const auto& name = method.name;
    const auto& type = method.type;
    Shape sig(m, t.blob(t.get(6, method.token & 0xffffffu, 4)));
    const bool cached = type == "System.Threading.Tasks.CachedCompletedInt32Task";
    if (method.impl_flags != (cached ? 0x100u : 0u)) return false;
    if (type == "System.Threading.CancellationToken") {
        if (!named(m, owner, threading, "CancellationToken", 0x100109)) return false;
        if (name == "get_None" && method.flags == 0x896 && sig.take({0, 0}) &&
            token_type(sig) && sig.end()) {
            slots = {{cancel, {}, false}, 0x11, {}};
            vars = {cancel};
        } else if (name == "get_IsCancellationRequested" && method.flags == 0x886 &&
                   sig.end({0x20, 0, 2})) {
            receiver = {Kind::CancelAddress};
            slots = {{integer, {}, true}, 2, {}};
        } else return false;
    } else if (type == "System.Threading.CancellationTokenSource") {
        if (!named(m, owner, threading, "CancellationTokenSource", 0x100001) ||
            name != "get_IsCancellationRequested" || method.flags != 0x886 ||
            !sig.end({0x20, 0, 2})) return false;
        receiver = {Kind::CancelSource};
        slots = {{integer, {}, true}, 2, {}};
    } else if (type == "System.OperationCanceledException") {
        if (!named(m, owner, "System", "OperationCanceledException", 0x102001) ||
            name != "get_CancellationToken" || method.flags != 0x886 ||
            !sig.take({0x20, 0}) || !token_type(sig) || !sig.end()) return false;
        receiver = {Kind::Exception, owner};
        slots = {{cancel, {}, true}, 0x11, {}};
    } else if (cached) {
        if (!named(m, owner, tasks, "CachedCompletedInt32Task", 0x100108) ||
            name != "GetTask" || method.flags != 0x86 || !sig.take({0x20, 1}) ||
            !task_type(sig, true) || !sig.end({8})) return false;
        receiver = linked_task_cache;
        slots = {{task_int, {integer}, true}, 0x15, {8}};
        vars = {task_int, task_int};
    } else if (type == "System.Threading.Tasks.ValueTask" && named(m, owner, tasks, "ValueTask", 0x100101)) {
        const bool read = method.calling_convention == 0x10;
        if (method.flags != 0x96 || !(read ? sig.take({0x10, 1, 1}) : sig.take({0, 1})) ||
            !value_type(sig, read, read)) return false;
        const uint8_t result = read ? 0x15 : 0x11;
        const auto output = read ? value_int : value_void;
        if (name == "FromCanceled") {
            if (!token_type(sig) || !sig.end()) return false;
            slots = {{output, {cancel}, false}, result, {0x11}};
        } else {
            uint32_t exception = 0;
            if (name != "FromException" || !sig.take({0x12}) || !sig.type_def(exception) || !sig.end() ||
                !named(m, exception, "System", "Exception", 0x102001)) return false;
            slots = {{output, {{Kind::Exception, exception}}, false}, result, {0x12}};
        }
    } else if (type == "System.Threading.Tasks.Task" && named(m, owner, tasks, "Task", 0x100001)) {
        if (name == "get_CompletedTask") {
            if (method.flags != 0x896 || !sig.take({0, 0}) || !task_type(sig, false) || !sig.end())
                return false;
            slots = {{task, {}, false}, 0x12, {}};
        } else {
            const bool canceled = name == "FromCanceled";
            const bool read = method.calling_convention == 0x10;
            if ((!canceled && name != "FromException") ||
                !(read ? sig.take({0x10, 1, 1}) : sig.take({0, 1})) || !task_type(sig, read, read))
                return false;
            const uint8_t result = read ? 0x15 : 0x12;
            const auto output = read ? task_int : task;
            if (canceled && token_type(sig)) {
                if (method.flags != 0x96 || !sig.end()) return false;
                slots = {{output, {cancel}, false}, result, {0x11}};
                if (read) vars = {integer};
            } else {
                uint32_t exception = 0;
                if (method.flags != (canceled ? 0x93u : 0x96u) || !sig.take({0x12}) ||
                    !sig.type_def(exception) || !sig.end() ||
                    !named(m, exception, "System", canceled ? "OperationCanceledException" : "Exception",
                           0x102001u)) return false;
                slots = {{output, {{Kind::Exception, exception}}, false}, result, {0x12}};
            }
        }
    } else return false;
    if (method.local_count != vars.size() || method.parameter_count != slots.parameters.size()) return false;
    if (vars.empty()) return !method.local_signature;
    const auto row = method.local_signature & 0xffffffu;
    if (method.local_signature >> 24 != 17 || !row || row > t.count(17)) return false;
    Shape local(m, t.blob(t.get(17, row, 0)));
    if (cached) return local.take({7, 2}) && task_type(local, true) && task_type(local, true) && local.end();
    if (vars.front() == cancel) return local.take({7, 1}) && token_type(local) && local.end();
    return local.end({7, 1, 0x1e, 0});
}

const Method* method_definition(const Module& m, uint32_t token, bool& generic, bool forward = false) {
    const auto row = token & 0xffffffu;
    if (token >> 24 == 43) {
        if (!row || row > m.tables.count(43) ||
            blob(m, 43, row, 1) != (forward ? Bytes{0x0a, 1, 0x1e, 0} : Bytes{0x0a, 1, 8})) return nullptr;
        const auto coded = m.tables.get(43, row, 0);
        if ((coded & 1u) || !(coded >> 1) || coded >> 1 > 0xffffffu) return nullptr;
        token = 0x06000000u | (coded >> 1);
        generic = true;
    }
    if (token >> 24 != 6 || !(token & 0xffffffu) || (token & 0xffffffu) > m.image.methods.size()) return nullptr;
    const auto& target = definition(m.image, token);
    if (generic != (target.calling_convention == 0x10)) return nullptr;
    return &target;
}

const Method* child(const LinkedFunction& body, const Instruction& ins) {
    if (ins.op != 0x28 && ins.op != 0x6f) return nullptr;
    const auto& module = *body.module;
    bool generic = false;
    const auto* target = method_definition(module, ins.operand, generic, body.value_factory());
    if (!target) return nullptr;
    const auto& caller = *body.function.method;
    const auto& type = target->type;
    const auto& name = target->name;
    if (type == "System.Threading.CancellationToken") {
        if (ins.op != 0x28) return nullptr;
        if (name == "get_None") return body.task_stream() && !body.task_override() &&
            (!body.async_copy() || body.slots.parameters == Bytes{0x12, 8}) ? target : nullptr;
        return name == "get_IsCancellationRequested" &&
            (body.task_override() || (body.task_helper() && caller.name == "FromCanceled")) ? target : nullptr;
    }
    if (type == "System.Threading.CancellationTokenSource" && name == "get_IsCancellationRequested")
        return ins.op == 0x6f && body.receiver == Type{Kind::CancelAddress} ? target : nullptr;
    if (type == "System.OperationCanceledException" && name == "get_CancellationToken")
        return ins.op == 0x6f && caller.name == "FromCanceled" &&
               body.function.signature.parameters.size() == 1 &&
               body.function.signature.parameters.front().kind == Kind::Exception ? target : nullptr;
    if (ins.op != 0x28) return nullptr;
    if (body.value_factory())
        return type == "System.Threading.Tasks.Task" && name == caller.name &&
               generic == (body.function.signature.result == value_int) ? target : nullptr;
    if (!body.task_override()) return nullptr;
    const bool read = caller.name == "ReadAsync";
    if (body.async_memory()) {
        if (read != generic) return nullptr;
        if (type == "System.Threading.Tasks.ValueTask")
            return name == "FromCanceled" || name == "FromException" ? target : nullptr;
        return type == "System.Threading.Tasks.Task" && name == "FromCanceled" ? target : nullptr;
    }
    if (type == "System.Threading.Tasks.CachedCompletedInt32Task")
        return read && name == "GetTask" ? target : nullptr;
    if (type != "System.Threading.Tasks.Task" || read != generic) return nullptr;
    return name == "FromCanceled" || name == "FromException" ||
           (!read && name == "get_CompletedTask") ? target : nullptr;
}
}  // namespace stream_async
