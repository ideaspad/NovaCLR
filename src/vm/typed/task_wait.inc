// Factory settings are immutable. Neither construction nor reading a setting
// queues work. A null factory scheduler inherits the caller's visible scheduler.
if (op >= TaskOp::PairCtor && op <= TaskOp::PairCompletion)
    return scheduler_pair_operation(op, receiver, args, site);
if (op == TaskOp::SchedulerCurrent) return {visible_scheduler(), Kind::TaskService, 2};
if (op == TaskOp::EventCtor) {
    if (task_observations_.size() >= 65536) site.error(7, "task observation limit");
    task_observations_.push_back({args.at(0).bits, false});
    return {static_cast<uint32_t>(task_observations_.size()), Kind::TaskService, 12};
}
if (op == TaskOp::EventException || op == TaskOp::EventObserved || op == TaskOp::EventObserve) {
    site.nonnull(receiver);
    auto& event = task_observations_.at(receiver.bits - 1);
    if (op == TaskOp::EventException) return {event.exception, Kind::Exception};
    if (op == TaskOp::EventObserved) return Value::number(event.observed);
    event.observed = true;
    return {};
}
if (op == TaskOp::Service) return {call.signature.result.token, Kind::TaskService};
const auto invalid_task_operation = [&](const char16_t* message) {
    constexpr auto reason = "System.InvalidOperationException";
    const auto id = exception_id(reason, site);
    exception_types_.at(id - 1).message = strings_.create(message);
    throw Raised{{6, site.token, site.il, reason}, id};
};
if (op == TaskOp::SchedulerContext) {
    if (!ambient_sync_) {
        invalid_task_operation(u"The current SynchronizationContext may not be used as a TaskScheduler.");
    }
    if (scheduler_contexts_.size() >= 65536) site.error(7, "synchronization context scheduler limit");
    const auto scheduler = context_scheduler_base + static_cast<uint32_t>(scheduler_contexts_.size());
    scheduler_contexts_.push_back(ambient_sync_);
    return {scheduler, Kind::TaskService, 2};
}
if (op == TaskOp::SchedulerLimit || op == TaskOp::SchedulerId) {
    site.nonnull(receiver);
    if (op == TaskOp::SchedulerId) return Value::number(static_cast<int32_t>(receiver.bits - 1));
    if (receiver.bits == 2) return Value::number(INT32_MAX);
    if (receiver.bits >= context_scheduler_base || (receiver.bits & 1u)) return Value::number(1);
    const auto limit = scheduler_pairs_.at((receiver.bits - 3) / 2).limit;
    if (!limit) site.error(5, "host processor count unavailable");
    return Value::number(limit);
}
if (op == TaskOp::FactoryCtor) {
    TaskValues::Factory value;
    if (args.size() == 1) {
        if (call.signature.parameters[0].kind == Kind::CancelToken) value.token = args[0].bits;
        else value.scheduler = args[0].bits;
    } else if (args.size() >= 2) {
        const bool full = args.size() == 4;
        if (full) {
            value.token = args[0].bits;
            value.scheduler = args[3].bits;
        }
        value.creation = args[full ? 1 : 0].bits;
        value.continuation = args[full ? 2 : 1].bits;
        constexpr uint32_t conflict = 0x80000u | 2u; // ExecuteSynchronously | LongRunning
        const bool invalid = (value.continuation & ~0x8003fu) || (value.continuation & conflict) == conflict;
        if (invalid || (value.creation & ~0x5fu)) {
            constexpr auto reason = "System.ArgumentOutOfRangeException";
            const auto id = exception_id(reason, site);
            auto& record = exception_types_.at(id - 1);
            record.parameter = strings_.create(invalid ? u"continuationOptions" : u"creationOptions");
            record.message = exception_text(strings_, reason, 0, record.parameter);
            if ((value.continuation & conflict) == conflict) {
                record.message = strings_.create(
                    u"The specified TaskContinuationOptions combined LongRunning and ExecuteSynchronously.  "
                    u"Synchronous continuations should not be long running. (Parameter 'continuationOptions')");
            }
            throw Raised{{6, site.token, site.il, reason}, id};
        }
    }
    return {task_values_.create_factory(value), Kind::TaskService};
}
if (op == TaskOp::FactoryToken || op == TaskOp::FactoryCreation ||
    op == TaskOp::FactoryContinuation || op == TaskOp::FactoryScheduler) {
    site.nonnull(receiver);
    const auto value = task_values_.factory(receiver.bits);
    if (op == TaskOp::FactoryToken) return {value.token, Kind::CancelToken};
    if (op == TaskOp::FactoryScheduler) return {value.scheduler, Kind::TaskService};
    return Value::number(op == TaskOp::FactoryCreation ? value.creation : value.continuation);
}

// An already completed WhenAny outer task
// unwraps directly to the winning inner task, preserving its identity.
if (op == TaskOp::Unwrap) {
    const auto outer = args.at(0).bits;
    if (!outer) null_serialization_argument("task", site);
    const auto& task = task_values_.get(outer);
    if (task.pending) {
        const auto child = task_values_.pending();
        register_async_wait(outer, {{}, {}, child, false, true}, site);
        return {child, Kind::TaskValue};
    }
    if (task.fault || task.canceled) {
        const auto child = task_values_.pending();
        task_values_.transfer(child, outer, true);
        return {child, Kind::TaskValue};
    }
    if (!task.nested_result || !task.value) site.error(5, "unsupported nested task payload");
    return {task.value, Kind::TaskValue};
}
if (op == TaskOp::Id) {
    site.nonnull(receiver);
    return Value::number(task_values_.identity(receiver.bits));
}
if (op == TaskOp::CancelAsync) {
    site.nonnull(receiver);
    const auto& source = cancel_sources_.at(receiver.bits - 2);
    if (source.disposed) {
        const auto error = exception_id("System.ObjectDisposedException", site);
        return {task_values_.create(0, error), Kind::TaskValue};
    }
    // No user callbacks have been registered in this execution subset.
    // Linked sources share the existing cancellation propagation graph.
    cancel_source(receiver.bits, site);
    return {task_values_.completed(), Kind::TaskValue};
}

// Only cold delegate tasks can start. Check completion and scheduler
// argument precedence before changing the job's state.
if (op == TaskOp::Dispose || op == TaskOp::Start || op == TaskOp::RunSynchronously ||
    op == TaskOp::State || op == TaskOp::CreationOptions) {
    site.nonnull(receiver);
    const bool pending = task_values_.get(receiver.bits).pending;
    if (!args.empty() && !args[0].bits && (op == TaskOp::RunSynchronously || pending))
        null_serialization_argument("scheduler", site);
    if ((op == TaskOp::RunSynchronously || op == TaskOp::Start) && pending) {
        const auto job = task_work_.find(receiver.bits);
        if (job != task_work_.end() && job->second.phase == WorkPhase::Created) {
            job->second.scheduler = args.empty() ? visible_scheduler() : args[0].bits;
            activate_task(receiver.bits, op == TaskOp::RunSynchronously, site);
            if (op == TaskOp::RunSynchronously && task_values_.get(receiver.bits).pending) {
                pump_task(receiver.bits, site);
                if (task_values_.get(receiver.bits).pending) site.error(5, "blocked synchronous scheduler");
            }
            return {};
        }
    }
    const auto source = source_options_.find(receiver.bits);
    if (op == TaskOp::State) {
        return source == source_options_.end() ? Value{0, Kind::Object} : source->second.state;
    }
    if (op == TaskOp::CreationOptions) {
        return Value::number(source == source_options_.end() ? 0 : source->second.options);
    }
    if (op == TaskOp::Start) {
        invalid_task_operation(pending ? u"Start may not be called on a promise-style task."
                                       : u"Start may not be called on a task that has completed.");
    }
    if (op == TaskOp::RunSynchronously) {
        invalid_task_operation(pending
            ? u"RunSynchronously may not be called on a task not bound to a delegate, "
              u"such as the task returned from an asynchronous method."
            : u"RunSynchronously may not be called on a task that has already completed.");
    }
    if (pending) invalid_task_operation(
        u"A task may only be disposed if it is in a completion state (RanToCompletion, Faulted or Canceled).");
    return {};
}

if (op == TaskOp::WaitAll || op == TaskOp::WaitAny || op == TaskOp::Delay || op == TaskOp::CancelAfter ||
    op == TaskOp::WaitAsync || op == TaskOp::Wait) {
    const bool multi = op == TaskOp::WaitAll || op == TaskOp::WaitAny;
    const bool delay = op == TaskOp::Delay || op == TaskOp::CancelAfter;
    const bool asynchronous = delay || op == TaskOp::WaitAsync;
    const size_t first = multi ? 1 : 0;
    const auto parameter_error = [&](const char* reason, const char16_t* parameter,
                                     const char16_t* message = nullptr) {
        const auto id = exception_id(reason, site);
        auto& record = exception_types_.at(id - 1);
        record.parameter = strings_.create(parameter);
        record.message = message ? strings_.create(message) : exception_text(strings_, reason, 0, record.parameter);
        throw Raised{{6, site.token, site.il, reason}, id};
    };
    int64_t timeout = -1;
    const bool span = args.size() > first && args[first].kind == Kind::TimeSpan;
    if (call.signature.instance) site.nonnull(receiver);
    if (asynchronous && args.size() >= 2 && call.signature.parameters[1].kind == Kind::TaskService &&
        !args[1].bits) null_serialization_argument("timeProvider", site);
    // The TimeSpan overloads perform conversion and validation before
    // delegating to the Int32 overloads. Truncate fractional milliseconds.
    if (span) {
        const auto raw = args[first].numeric().bits;
        const auto magnitude = raw >> 63 ? 0ull - raw : raw;
        timeout = static_cast<int64_t>(magnitude / 10000);
        if (raw >> 63) timeout = -timeout;
        if (timeout < -1 || timeout > (asynchronous ? 4294967294LL : INT32_MAX)) {
            const auto message = op == TaskOp::Delay
                ? u"The value needs to translate in milliseconds to -1 (signifying an infinite timeout), 0, "
                  u"or a positive integer less than or equal to the maximum allowed timer duration. (Parameter 'delay')"
                : op == TaskOp::WaitAsync
                ? u"The value needs to translate in milliseconds to -1 (signifying an infinite timeout), 0, "
                  u"or a positive integer less than or equal to the maximum allowed timer duration. (Parameter 'timeout')"
                : nullptr;
            parameter_error("System.ArgumentOutOfRangeException", delay ? u"delay" : u"timeout", message);
        }
    }
    if (multi && call.signature.parameters.front().kind == Kind::TaskArray && !args[0].bits) {
        null_serialization_argument("tasks", site);
    }
    if (args.size() > first && args[first].kind == Kind::I32) {
        timeout = args[first].integer();
        if (timeout < -1) {
            parameter_error("System.ArgumentOutOfRangeException",
                            delay ? u"millisecondsDelay" : u"millisecondsTimeout",
                            op == TaskOp::Delay
                                ? u"The value needs to be either -1 (signifying an infinite timeout), "
                                  u"0 or a positive integer. (Parameter 'millisecondsDelay')" : nullptr);
        }
    }
    if (op == TaskOp::CancelAfter) {
        const auto& state = cancel_sources_.at(receiver.bits - 2);
        if (state.disposed) {
            constexpr auto reason = "System.ObjectDisposedException";
            const auto id = exception_id(reason, site);
            exception_types_.at(id - 1).message = strings_.create(u"The CancellationTokenSource has been disposed.");
            throw Raised{{6, site.token, site.il, reason}, id};
        }
        if (!state.requested) schedule_cancellation(receiver.bits, timeout, site);
        return {};
    }
    const auto token = !args.empty() && args.back().kind == Kind::CancelToken ? args.back().bits : 0u;
    const bool canceled = cancellation_requested(token);
    const auto cancel_wait = [&]() {
        constexpr auto reason = "System.OperationCanceledException";
        const auto id = exception_id(reason, site);
        exception_types_.at(id - 1).cancellation = token;
        throw Raised{{6, site.token, site.il, reason}, id};
    };
    if (asynchronous) {
        if (!delay && (!task_values_.get(receiver.bits).pending || (timeout == -1 && !token))) {
            return receiver;
        }
        if (canceled) {
            const auto child = task_values_.pending();
            task_values_.complete(child, 0, 0, true, token);
            return {child, Kind::TaskValue};
        }
        if (!timeout) {
            if (delay) return {task_values_.completed(), Kind::TaskValue};
            const auto error = exception_id("System.TimeoutException", site);
            return {task_values_.create(0, error), Kind::TaskValue};
        }
        if (delay && timeout == -1 && !token) return {task_values_.pending(), Kind::TaskValue};
        if (timeout == -1 && token > 1) {
            return wait_with_cancellation(delay ? 0u : receiver.bits, token, site);
        }
        return schedule_task_timer(delay ? 0u : receiver.bits, token, timeout, site);
    }
    const auto deadline = task_deadline(timeout);
    if (!multi) {
        const auto state = task_values_.get(receiver.bits);
        // Wait(TimeSpan, token) checks cancellation before Wait(Int32,
        // token) can take its synchronous or zero-timeout fast path.
        if (span && canceled) cancel_wait();
        if (state.pending && !timeout) return Value::number(0);
        if (canceled && (state.canceled || state.pending)) cancel_wait();
        if (state.pending && (timeout >= 0 || token)) {
            while (task_values_.get(receiver.bits).pending) {
                if (!wait_task_progress(deadline, site)) {
                    if (timeout >= 0) return Value::number(0);
                    site.error(5, "pending task has no scheduled work");
                }
                if (cancellation_requested(token)) cancel_wait();
            }
        }
        task_result(receiver.bits, Kind::Void, false, site);
        return Value::number(1);
    }
    if (canceled) cancel_wait();
    const auto& input = args[0];
    const auto items = input.kind == Kind::TaskSpan
        ? task_values_.snapshot(input.bits, input.index, input.count)
        : task_values_.array(input.bits);
    int32_t winner = -1;
    bool pending = false;
    for (size_t i = 0; i < items.size(); ++i) {
        if (!items[i]) parameter_error("System.ArgumentException", u"tasks",
            u"The tasks array included at least one null element. (Parameter 'tasks')");
        if (task_values_.get(items[i]).pending) pending = true;
        else if (winner < 0) winner = static_cast<int32_t>(i);
    }
    if (op == TaskOp::WaitAny) {
        if (winner >= 0 || items.empty() || !timeout) return Value::number(winner);
        while (wait_task_progress(deadline, site)) {
            if (cancellation_requested(token)) cancel_wait();
            if (items.size() > remaining_) site.error(7, "wait scan limit");
            remaining_ -= static_cast<uint32_t>(items.size());
            for (size_t i = 0; i < items.size(); ++i)
                if (!task_values_.get(items[i]).pending) return Value::number(static_cast<int32_t>(i));
        }
        if (timeout >= 0) return Value::number(-1);
    }
    if (pending) {
        if (!timeout) return Value::number(0);
        for (const auto item : items) {
            while (task_values_.get(item).pending) {
                if (!wait_task_progress(deadline, site)) {
                    if (timeout >= 0) return Value::number(0);
                    site.error(5, "pending tasks cannot block the current invocation");
                }
                if (cancellation_requested(token)) cancel_wait();
            }
        }
    }
    // WaitAll observes every error, including cancellations and duplicate
    // entries. Unlike WhenAll it does not discard cancellations on a fault.
    std::vector<uint32_t> errors;
    for (const auto item : items) {
        const auto state = task_values_.get(item);
        if (!state.fault && !state.canceled) continue;
        observe_child(item);
        const auto causes = state.canceled ? std::vector<uint32_t>{task_canceled_error(item, site).bits}
                                           : task_values_.errors(item);
        if (causes.size() > exception_elements_ - errors.size()) site.error(7, "aggregate member limit");
        errors.insert(errors.end(), causes.begin(), causes.end());
    }
    if (!errors.empty()) {
        const auto wrapper = aggregate(0, errors, site);
        throw Raised{{6, site.token, site.il, "System.AggregateException"}, wrapper.bits};
    }
    return Value::number(1);
}
