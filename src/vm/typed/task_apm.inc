// A Task itself always reports CompletedSynchronously=false. The distinct
// TaskToAsyncResult adapter records completion at the moment of Begin.
Value apm_call(TaskOp op, Value receiver, const std::vector<Value>& args, Location site) {
    site.nonnull(receiver);
    if (op == TaskOp::ApmSynchronous) {
        const auto found = task_adapters_.find(receiver.bits);
        return Value::number(found != task_adapters_.end() && found->second.synchronous);
    }
    if (op == TaskOp::IsCompleted) return Value::number(!task_values_.get(receiver.bits).pending);
    CallbackFrame operation(callbacks_, receiver, args);
    if (op == TaskOp::ApmComplete) {
        if (receiver.kind == Kind::Delegate) return invoke_delegate(receiver, args, site);
        const auto child = receiver.bits;
        auto it = task_work_.find(child);
        if (it == task_work_.end() || !it->second.apm || it->second.parent)
            site.error(6, "System.InvalidOperationException");
        if (!args.at(0).bits) null_serialization_argument("asyncResult", site);
        const auto adapter = task_adapters_.find(args[0].bits);
        // For synchronous APM completion FromAsync calls End only after
        // Begin returns, so the producer can finish initializing its state.
        if (adapter != task_adapters_.end() && adapter->second.synchronous) return {};
        it->second.parent = args[0].bits;
        execute_task_work(child, site);
        return {};
    }

    const bool begin = op == TaskOp::BeginAsync;
    if (!args[0].bits) null_serialization_argument(begin ? "beginMethod" : "asyncResult", site);
    if (!args[1].bits) null_serialization_argument("endMethod", site);
    auto count = args.size();
    if (args.back().kind == Kind::TaskService || args.back().kind == Kind::Null) {
        if (!begin && count == 4) {
            if (!args.back().bits) null_serialization_argument("scheduler", site);
            --count;
        }
    }
    auto options = static_cast<uint32_t>(task_values_.factory(receiver.bits).creation);
    if (count > 2 && args[count - 1].kind == Kind::I32) options = args[--count].bits;
    if ((options & ~7u) || (begin && (options & 3u))) {
        constexpr auto reason = "System.ArgumentOutOfRangeException";
        const auto id = exception_id(reason, site);
        auto& record = exception_types_.at(id - 1);
        record.parameter = strings_.create(u"creationOptions");
        record.message = exception_text(strings_, reason, 0, record.parameter);
        throw Raised{{6, site.token, site.il, reason}, id};
    }
    if ((options & 2u) || ((options & 4u) && current_task_))
        site.error(5, "APM dedicated worker or attached child");
    TaskWork work{args[1]};
    work.apm = true;
    work.phase = WorkPhase::Waiting;
    work.options = 0x80000u;
    work.ticket = ++next_ticket_;
    const auto child = task_values_.pending();
    if (begin) {
        const auto state = args[count - 1];
        source_options_[child] = {state, static_cast<int32_t>(options)};
        task_work_.emplace(child, work);
        std::vector<Value> parameters(args.begin() + 2, args.begin() + count - 1);
        parameters.push_back({child, Kind::TaskService});
        parameters.push_back(state);
        // Begin faults propagate at the call site. End faults are stored
        // on the task, for either completion path.
        try {
            const auto returned = invoke_delegate(args[0], parameters, site);
            site.nonnull(returned);
            const auto adapter = task_adapters_.find(returned.bits);
            if (adapter != task_adapters_.end() && adapter->second.synchronous) {
                const auto pending = task_work_.find(child);
                if (pending == task_work_.end() || pending->second.parent)
                    site.error(5, "conflicting APM completion notifications");
                pending->second.parent = returned.bits;
                execute_task_work(child, site);
            }
        } catch (...) {
            task_work_.erase(child);
            source_options_.erase(child);
            throw;
        }
    } else {
        if (options) source_options_[child] = {{0, Kind::Object}, static_cast<int32_t>(options)};
        const auto scheduler = args.size() == 4 ? args.back().bits : task_values_.factory(receiver.bits).scheduler;
        work.scheduler = scheduler ? scheduler : visible_scheduler();
        work.parent = args[0].bits;
        task_work_.emplace(child, work);
        if (task_values_.get(work.parent).pending)
            register_async_wait(work.parent, {{}, work.callback, child}, site, work.ticket);
        else
            activate_task(child, true, site);
    }
    return {child, Kind::TaskValue};
}
