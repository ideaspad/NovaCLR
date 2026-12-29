Type apm_delegate(const Module& module, Type output, const std::vector<Type>& parameters) {
    for (uint32_t row = 1; row <= module.tables.count(27); ++row) {
        const auto token = 0x1b000000u | row;
        Signature listener{};
        if (apm_listener(module, token, listener) && listener.result == output &&
            listener.parameters == parameters) return {Kind::Delegate, token};
    }
    return {Kind::Null};
}

bool bind_apm_call(const BindingRequest& request, Type owner, Call& result) {
    auto sig = request.shape;
    const auto bind = [&](TaskOp op, Type output, std::vector<Type> parameters = {}, bool instance = true) {
        result = {{output, std::move(parameters), instance}, owner, request.token,
                  Builtin::TaskValue, static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = request.name;
    const auto arity = request.method_arity;
    if (arity > 4 || request.instantiated != (arity != 0)) return false;
    if (!arity && owner == apm_result) {
        if (name == "get_AsyncState") return sig.end({0x20, 0, 0x1c}) && bind(TaskOp::State, {Kind::Object});
        if (!sig.end({0x20, 0, 2})) return false;
        if (name == "get_IsCompleted") return bind(TaskOp::IsCompleted, integer);
        return name == "get_CompletedSynchronously" && bind(TaskOp::ApmSynchronous, integer);
    }
    if (!arity && owner == apm_callback)
        return name == "Invoke" && sig.take({0x20, 1, 1, 0x12}) && sig.runtime("IAsyncResult") &&
               sig.end() && bind(TaskOp::ApmComplete, {}, {apm_result});
    if (name == "Run" && owner == task && arity <= 1) {
        if (arity ? !sig.take({0x10, 1}) : !sig.take({0})) return false;
        const bool cancel = sig.take({2});
        if (!cancel && !sig.take({1})) return false;
        if (arity ? !task_parameter(sig) : !task_reference(sig)) return false;
        if (!sig.take({0x15, 0x12}) || !sig.runtime("Func`1") || !sig.take({1})) return false;
        if (arity ? !task_parameter(sig) : !task_reference(sig)) return false;
        const Type output = arity ? task_int : task;
        std::vector<Type> parameters{apm_delegate(request.module, output, {})};
        if (cancel) {
            if (!sig.take({0x11}) || !sig.runtime("CancellationToken", "System.Threading")) return false;
            parameters.push_back({Kind::CancelToken});
        }
        return sig.end() && bind(TaskOp::RunAsync, output, std::move(parameters), false);
    }

    if (name != "FromAsync" || (owner != factory && owner != int_factory)) return false;
    if (arity ? !sig.take({0x30, static_cast<uint8_t>(arity)}) : !sig.take({0x20})) return false;
    uint8_t count = 2;
    while (count <= 7 && !sig.take({count})) ++count;
    if (count > 7) return false;
    const bool plain = task_reference(sig);
    const bool typed = owner == int_factory;
    if (plain && typed) return false;
    const auto data = static_cast<uint8_t>(arity - (!plain && !typed ? 1u : 0u));
    const auto return_arg = [&](Shape& shape) {
        return typed ? shape.take({0x13, 0}) : shape.take({0x1e, data});
    };
    if (data > 3 || (!plain && (!generic_task(sig) || !return_arg(sig)))) return false;
    const bool existing = sig.take({0x12});
    std::vector<Type> parameters;
    if (existing) {
        if (data || count > 4 || !sig.runtime("IAsyncResult")) return false;
        parameters.push_back(apm_result);
    } else {
        const auto args = static_cast<uint8_t>(data + 3);
        if (count < args || count > args + 1 || !sig.take({0x15, 0x12}) ||
            !sig.runtime("Func`" + std::to_string(args)) || !sig.take({args})) return false;
        for (uint8_t i = 0; i < data; ++i) if (!sig.take({0x1e, i})) return false;
        if (!sig.take({0x12}) || !sig.runtime("AsyncCallback") ||
            !sig.take({0x1c, 0x12}) || !sig.runtime("IAsyncResult")) return false;
        std::vector<Type> begin(data, integer);
        begin.push_back(apm_callback);
        begin.push_back({Kind::Object});
        parameters.push_back(apm_delegate(request.module, apm_result, begin));
    }
    if (!sig.take({0x15, 0x12}) || !sig.runtime(plain ? "Action`1" : "Func`2") ||
        !sig.take({static_cast<uint8_t>(plain ? 1 : 2), 0x12}) || !sig.runtime("IAsyncResult") ||
        (!plain && !return_arg(sig))) return false;
    parameters.push_back(apm_delegate(request.module, plain ? Type{} : integer, {apm_result}));
    if (!existing) {
        for (uint8_t i = 0; i < data; ++i) {
            if (!sig.take({0x1e, i})) return false;
            parameters.push_back(integer);
        }
        if (!sig.take({0x1c})) return false;
        parameters.push_back({Kind::Object});
    }
    if (parameters.size() < count) {
        if (!sig.take({0x11}) || !sig.runtime("TaskCreationOptions", tasks)) return false;
        parameters.push_back(integer);
    }
    if (parameters.size() < count) {
        if (!sig.take({0x12}) || !sig.runtime("TaskScheduler", tasks)) return false;
        parameters.push_back(scheduler);
    }
    return parameters.size() == count && sig.end() &&
           bind(existing ? TaskOp::EndAsync : TaskOp::BeginAsync, plain ? task : task_int, std::move(parameters));
}
