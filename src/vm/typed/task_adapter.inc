// TaskToAsyncResult creates an identity distinct from the wrapped Task.
// The adapter's task record is also the wait target for FromAsync callers.
struct TaskAdapter {
    uint32_t original;
    bool synchronous;
};

std::map<uint32_t, TaskAdapter> task_adapters_;
std::set<uint32_t> integer_tasks_;

void finish_adapter(uint32_t id, Value callback, bool deferred, Location site) {
    const auto parent = task_adapters_.at(id).original;
    if (!task_values_.transfer(id, parent, false)) site.error(3, "duplicate adapter completion");
    resume_tasks(id, site);
    if (!callback.bits) return;
    const Value result{id, Kind::AsyncResult};
    if (callback.kind == Kind::TaskService) {
        apm_call(TaskOp::ApmComplete, callback, {result}, site);
    } else if (!deferred) {
        invoke_delegate(callback, {result}, site);
    } else {
        const auto child = task_values_.pending();
        auto& work = task_work_[child];
        work.callback = callback;
        work.parent = id;
        work.observer = true;
        work.phase = WorkPhase::Waiting;
        activate_task(child, false, site, true);
    }
}

Value task_adapter(TaskOp op, const Call& call, const std::vector<Value>& args, Location site) {
    const auto source = args.at(0).bits;
    if (op == TaskOp::AdapterBegin) {
        if (!source) null_serialization_argument("task", site);
        const bool ready = !task_values_.get(source).pending;
        const auto id = task_values_.pending();
        task_adapters_.emplace(id, TaskAdapter{source, ready});
        source_options_[id] = {args.at(2), 0};
        const Value result{id, Kind::AsyncResult};
        if (ready) finish_adapter(id, args.at(1), false, site);
        else register_async_wait(source, {result, args.at(1), id}, site);
        return result;
    }

    if (!source) null_serialization_argument("asyncResult", site);
    const auto found = task_adapters_.find(source);
    const bool typed = call.signature.result == Type{Kind::TaskValue, 1} ||
                       call.signature.result == Type{Kind::I32};
    if (found == task_adapters_.end() || (typed && !integer_tasks_.count(found->second.original))) {
        constexpr auto reason = "System.ArgumentException";
        const auto error = exception_id(reason, site);
        auto& record = exception_types_.at(error - 1);
        record.parameter = strings_.create(u"asyncResult");
        record.message = exception_text(strings_, reason, 0, record.parameter);
        throw Raised{{6, site.token, site.il, reason}, error};
    }
    const auto original = found->second.original;
    if (op == TaskOp::AdapterUnwrap) return {original, Kind::TaskValue};
    return task_result(original, call.signature.result.kind, true, site);
}
