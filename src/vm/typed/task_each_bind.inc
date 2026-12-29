// TaskService tokens 7/8 are IAsyncEnumerable<Task[/<int>]> and 9/10
// their respective enumerators. Only actual task arrays and checked spans
// project to the input collection, never an arbitrary user iterator.
bool bind_task_each(const BindingRequest& request, Call& result) {
    const auto name = request.name;
    auto sig = request.shape;
    constexpr auto ns = "System.Collections.Generic";
    const auto bind = [&](TaskOp op, Type owner, Type output, std::vector<Type> args = {}) {
        result = {{output, std::move(args), op != TaskOp::WhenEach}, owner, request.token, Builtin::TaskValue,
                  static_cast<uint32_t>(op)};
        return true;
    };
    if (name == "WhenEach" && request.runtime_owner("Task", tasks)) {
        const bool typed = request.instantiated;
        if (typed ? request.method_arity != 1 || request.method_argument_tag != 8 || !sig.take({0x10, 1, 1})
                  : request.method_arity || !sig.take({0, 1})) return false;
        if (!sig.take({0x15, 0x12}) || !sig.runtime("IAsyncEnumerable`1", ns) || !sig.take({1}) ||
            !(typed ? task_parameter(sig) : task_reference(sig))) return false;
        const Type output{Kind::TaskService, typed ? 8u : 7u};
        const uint32_t tag = typed ? 0u : 1u;
        if (task_collection(sig, !typed))
            return bind(TaskOp::WhenEach, task, output, {{Kind::TaskArray, tag}});
        return sig.take({0x15, 0x11}) && sig.runtime("ReadOnlySpan`1") && sig.take({1}) &&
               (typed ? task_parameter(sig) : task_reference(sig)) && sig.end() &&
               bind(TaskOp::WhenEach, task, output, {{Kind::TaskSpan, tag}});
    }
    if (request.method_arity || request.instantiated) return false;
    if (name == "DisposeAsync" && request.runtime_owner("IAsyncDisposable"))
        return sig.take({0x20, 0, 0x11}) && sig.runtime("ValueTask", tasks) && sig.end() &&
               bind(TaskOp::EachDispose, {Kind::TaskService, 9}, plain_value);
    const bool open = name == "GetAsyncEnumerator";
    if (!open && name != "MoveNextAsync" && name != "get_Current") return false;
    const auto row = request.parent >> 3;
    const auto& tables = request.module.tables;
    if ((request.parent & 7u) != 4 || !row || row > tables.count(27)) return false;
    Shape owner(request.module, tables.blob(tables.get(27, row, 0)));
    if (!owner.take({0x15, 0x12}) || !owner.runtime(open ? "IAsyncEnumerable`1" : "IAsyncEnumerator`1", ns) ||
        !owner.take({1})) return false;
    auto element = owner;
    const bool typed = generic_task(element);
    if (typed ? !element.end({8}) : !task_reference(owner) || !owner.end()) return false;
    const Type cursor{Kind::TaskService, typed ? 10u : 9u};
    if (open)
        return sig.take({0x20, 1, 0x15, 0x12}) && sig.runtime("IAsyncEnumerator`1", ns) &&
               sig.take({1, 0x13, 0, 0x11}) && sig.runtime("CancellationToken", "System.Threading") &&
               sig.end() && bind(TaskOp::EachOpen, {Kind::TaskService, cursor.token - 2}, cursor, {{Kind::CancelToken}});
    if (name == "get_Current")
        return sig.end({0x20, 0, 0x13, 0}) && bind(TaskOp::EachCurrent, cursor, typed ? task_int : task);
    return sig.take({0x20, 0, 0x15, 0x11}) && sig.runtime("ValueTask`1", tasks) && sig.end({1, 2}) &&
           bind(TaskOp::EachMove, cursor, {Kind::ValueTaskInt, 2});
}
