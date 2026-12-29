bool bind_task_adapter(const BindingRequest& request, Call& result) {
    if (!request.runtime_owner("TaskToAsyncResult", tasks)) return false;
    auto sig = request.shape;
    const auto bind = [&](TaskOp op, Type output, std::vector<Type> parameters) {
        result = {{output, std::move(parameters), false}, task, request.token, Builtin::TaskValue,
                  static_cast<uint32_t>(op)};
        return true;
    };
    if (request.name == "Begin")
        return !request.instantiated && !request.method_arity && sig.take({0, 3, 0x12}) &&
               sig.runtime("IAsyncResult") && task_reference(sig) &&
               sig.take({0x12}) && sig.runtime("AsyncCallback") && sig.end({0x1c}) &&
               bind(TaskOp::AdapterBegin, apm_result, {task, apm_callback, {Kind::Object}});
    const bool unwrap = request.name == "Unwrap";
    if (!unwrap && request.name != "End") return false;
    const bool typed = request.instantiated;
    if (typed ? request.method_arity != 1 || request.method_argument_tag != 8 || !sig.take({0x10, 1, 1})
              : request.method_arity || !sig.take({0, 1})) return false;
    if (unwrap ? !(typed ? task_parameter(sig) : task_reference(sig))
               : !(typed ? sig.take({0x1e, 0}) : sig.take({1}))) return false;
    if (!sig.take({0x12}) || !sig.runtime("IAsyncResult") || !sig.end()) return false;
    return unwrap ? bind(TaskOp::AdapterUnwrap, typed ? task_int : task, {apm_result})
                  : bind(TaskOp::AdapterEnd, typed ? integer : Type{}, {apm_result});
}
