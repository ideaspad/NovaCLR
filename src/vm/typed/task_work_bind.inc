// Included inside task_value.cpp's anonymous namespace. Match the MemberRef
// (open !0 and !!0) separately from the concrete delegate TypeSpec. A type
// parameter is only accepted after validating its containing owner/MethodSpec.
bool work_listener(Shape& shape, Type parent, bool func, bool stateful,
                   uint8_t result_tag, uint32_t& action) {
    const bool continuation = parent.kind != Kind::Void;
    if (!func && !stateful && !continuation)
        return shape.take({0x12}) && shape.runtime("Action", "System", &action);
    const auto arity = static_cast<uint8_t>(continuation + stateful + func);
    const auto name = func ? (arity == 1 ? "Func`1" : arity == 2 ? "Func`2" : "Func`3")
                           : (arity == 1 ? "Action`1" : "Action`2");
    if (!shape.take({0x15, 0x12}) || !shape.runtime(name) || !shape.take({arity})) return false;
    if (parent == task && !task_reference(shape)) return false;
    if (parent == task_int) {
        if (!generic_task(shape)) return false;
        if (result_tag == 8 ? !shape.take({8}) : !shape.take({0x13, 0})) return false;
    }
    if (stateful && !shape.take({0x1c})) return false;
    if (!func) return true;
    return result_tag == 8 ? shape.take({8}) : shape.take({result_tag, 0});
}

bool bind_task_work(const BindingRequest& request, Type owner, Call& result) {
    const bool create = request.name == ".ctor";
    const bool run = request.name == "Run";
    const bool continuation = request.name == "ContinueWith";
    const bool method = request.instantiated;
    const bool typed = (create && owner == task_int) || owner == int_factory;
    const bool func = method || typed;
    if ((run && owner != task) || (method && (create || typed))) return false;
    if (method ? request.method_arity != 1 || request.method_argument_tag != 8 : request.method_arity != 0)
        return false;
    auto shape = request.shape;
    const uint8_t convention = static_cast<uint8_t>((run ? 0 : 0x20) | (method ? 0x10 : 0));
    if (!shape.take({convention}) || (method && !shape.take({1}))) return false;
    uint8_t count = 1;
    while (count <= 5 && !shape.take({count})) ++count;
    if (count > 5) return false;
    const uint8_t tag = typed ? 0x13 : 0x1e;
    if (create) {
        if (!shape.take({1})) return false;
    } else if (func) {
        if (!generic_task(shape) || !shape.take({tag, 0})) return false;
    } else if (!task_reference(shape)) return false;

    const Type parent = continuation ? owner : Type{};
    uint32_t listener = 0;
    auto single = shape;
    const bool stateful = !work_listener(single, parent, func, false, tag, listener);
    if (stateful) {
        if (run || count < 2 || !work_listener(shape, parent, func, true, tag, listener) ||
            !shape.take({0x1c})) return false;
    } else {
        shape.commit(single);
    }
    const auto extra = count - (stateful ? 2 : 1);
    if (!listener) {
        const auto& tables = request.module.tables;
        for (uint32_t row = 1; row <= tables.count(27); ++row) {
            Shape spec(request.module, tables.blob(tables.get(27, row, 0)));
            uint32_t ignored = 0;
            if (work_listener(spec, parent, func, stateful, 8, ignored) && spec.end()) {
                listener = 0x1b000000u | row;
                break;
            }
        }
        if (!listener) return false;
    }
    std::vector<Type> parameters{{Kind::Delegate, listener}};
    if (stateful) parameters.push_back({Kind::Object});
    auto token = [&] {
        if (!shape.take({0x11}) || !shape.runtime("CancellationToken", "System.Threading")) return false;
        parameters.push_back({Kind::CancelToken});
        return true;
    };
    auto options = [&] {
        if (!shape.take({0x11}) ||
            !shape.runtime(continuation ? "TaskContinuationOptions" : "TaskCreationOptions", tasks)) return false;
        parameters.push_back(integer);
        return true;
    };
    auto scheduling = [&] {
        if (!shape.take({0x12}) || !shape.runtime("TaskScheduler", tasks)) return false;
        parameters.push_back(scheduler);
        return true;
    };
    if (extra == 1) {
        // Probe token without consuming an options type on a miss.
        auto probe = shape;
        if (probe.take({0x11}) && probe.runtime("CancellationToken", "System.Threading")) {
            if (!token()) return false;
        } else if (run) return false;
        else if (continuation && probe.remaining() == shape.remaining()) {
            if (!scheduling()) return false;
        } else if (!options()) return false;
    } else if (extra == 2 && create) {
        if (!token() || !options()) return false;
    } else if (extra == 3 && !create && !run) {
        if (!token() || !options() || !scheduling()) return false;
    } else if (extra != 0) return false;
    if (!shape.end()) return false;
    const auto op = create ? TaskOp::WorkCtor : run ? TaskOp::Run :
        continuation ? TaskOp::Continue : TaskOp::StartNew;
    const auto output = create ? Type{} : func ? task_int : task;
    result = {{output, std::move(parameters), !run}, owner, request.token, Builtin::TaskValue,
              static_cast<uint32_t>(op)};
    return true;
}

bool bind_factory_join(const BindingRequest& request, Type owner, Call& result) {
    const bool all = request.name == "ContinueWhenAll";
    const bool typed = owner == int_factory;
    if (request.method_arity > 2 || request.instantiated != (request.method_arity != 0) ||
        (request.instantiated && request.method_argument_tag != 8)) return false;
    auto shape = request.shape;
    if (!shape.take({static_cast<uint8_t>(request.instantiated ? 0x30 : 0x20)}) ||
        (request.instantiated && !shape.take({static_cast<uint8_t>(request.method_arity)}))) return false;
    const uint8_t count = shape.take({2}) ? 2 : shape.take({3}) ? 3 : shape.take({5}) ? 5 : 0;
    if (!count) return false;
    const bool func = !task_reference(shape);
    const uint8_t result_tag = typed ? 0x13 : 0x1e;
    const uint8_t index = request.method_arity == 2 ? 1 : 0;
    if (func ? !generic_task(shape) || !shape.take({result_tag, index}) : typed) return false;
    if (!shape.take({0x1d})) return false;
    const bool generic = !task_reference(shape);
    if (generic && !task_parameter(shape)) return false;
    const auto arity = static_cast<uint32_t>(generic) + static_cast<uint32_t>(func && !typed);
    if (request.method_arity != arity) return false;
    if (!shape.take({0x15, 0x12}) || !shape.runtime(func ? "Func`2" : "Action`1") ||
        !shape.take({static_cast<uint8_t>(func ? 2 : 1)})) return false;
    if (all && !shape.take({0x1d})) return false;
    if (generic ? !task_parameter(shape) : !task_reference(shape)) return false;
    if (func && !shape.take({result_tag, index})) return false;

    const Type input{Kind::TaskArray, generic ? 0u : 1u};
    const Type argument = all ? input : generic ? task_int : task;
    const auto& module = request.module;
    uint32_t listener = 0;
    for (uint32_t row = 1; row <= module.tables.count(27); ++row) {
        Signature sig;
        const auto token = 0x1b000000u | row;
        if (task_listener_signature(module, token, sig) && sig.parameters.size() == 1 &&
            sig.parameters.front() == argument && sig.result == (func ? integer : Type{})) {
            listener = token;
            break;
        }
    }
    if (!listener) return false;
    std::vector<Type> parameters{input, {Kind::Delegate, listener}};
    if (count > 2) {
        if (!shape.take({0x11})) return false;
        if (shape.runtime("CancellationToken", "System.Threading")) parameters.push_back({Kind::CancelToken});
        else if (count == 3 && shape.runtime("TaskContinuationOptions", tasks)) parameters.push_back(integer);
        else return false;
    }
    if (count == 5) {
        if (!shape.take({0x11}) || !shape.runtime("TaskContinuationOptions", tasks) ||
            !shape.take({0x12}) || !shape.runtime("TaskScheduler", tasks)) return false;
        parameters.push_back(integer);
        parameters.push_back(scheduler);
    }
    if (!shape.end()) return false;
    result = {{func ? task_int : task, std::move(parameters), true}, owner, request.token,
              Builtin::TaskValue, static_cast<uint32_t>(all ? TaskOp::ContinueAll : TaskOp::ContinueAny)};
    return true;
}
