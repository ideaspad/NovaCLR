// Included inside Execution. One invocation owns these delegates. Only
// blocking joins and the invocation's final drain pump the cooperative queue;
// a zero-time poll never runs code. Each job may enter the queue once.
enum class WorkPhase : uint8_t { Created = 0, Waiting = 1, Queued = 2, Running = 3 };
struct TaskWork {
    Value callback;
    uint32_t parent = 0;
    uint32_t token = 0;
    uint32_t options = 0;
    bool stateful = false;
    WorkPhase phase = WorkPhase::Created;
    uint64_t ticket = 0;
    uint64_t join_ticket = 0;
    uint32_t snapshot = 0;
    bool winner = false;
    bool yield_resume = false;
    bool flatten = false;
    bool apm = false;
    bool observer = false;
    uint32_t scheduler = 2;
    uint32_t context = 0;
};
std::map<uint32_t, TaskWork> task_work_;
std::vector<uint32_t> task_queue_;
size_t task_cursor_ = 0;
uint32_t current_task_ = 0;
#include "vm/typed/task_pair.inc"
#include "vm/typed/task_attach.inc"

uint32_t queue_resume(uint32_t scheduler, Location site) {
    const auto parent = task_values_.pending();
    auto& work = task_work_[parent];
    work.phase = WorkPhase::Queued;
    work.yield_resume = true;
    work.scheduler = scheduler;
    if (!reserve_scheduler(parent, work, site)) site.error(5, "unavailable continuation scheduler");
    task_queue_.push_back(parent);
    return parent;
}

// Factory joins own an internal WhenAll/WhenAny. Canceling a continuation
// must release the private parent's subscriptions without disturbing any
// sibling registrations on those input tasks.
void abandon_task_work(uint32_t child, Location site) {
    const auto job = task_work_.find(child);
    if (job == task_work_.end()) return;
    const auto& work = job->second;
    if (work.join_ticket && task_values_.get(work.parent).pending) {
        for (const auto input : task_values_.join_inputs(work.parent)) {
            if (!task_values_.get(input).pending) continue;
            const auto found = async_waiters_.find(input);
            if (found == async_waiters_.end()) continue;
            async_pending_ -= found->second.erase(work.join_ticket);
            if (found->second.empty()) async_waiters_.erase(found);
        }
        // An input may already be in a notification batch. Its stale ticket
        // must see a terminal private parent, never a released open join.
        task_values_.complete(work.parent, 0, 0, true, work.token);
        task_values_.release_join(work.parent);
    }
    if (work.phase == WorkPhase::Queued) release_scheduler(work.scheduler, false, site);
    task_work_.erase(job);
}

void detach_task_token(const TaskWork& work) {
    if (!work.ticket || work.token <= 1) return;
    const auto found = cancellation_waiters_.find(work.token);
    if (found == cancellation_waiters_.end()) return;
    found->second.erase(work.ticket);
    if (found->second.empty()) cancellation_waiters_.erase(found);
}

void execute_task_work(uint32_t child, Location site) {
    if (!remaining_) site.error(7, "instruction limit");
    --remaining_;
    auto& stored = task_work_.at(child);
    if (!task_values_.get(child).pending || stored.phase == WorkPhase::Running)
        site.error(3, "invalid task execution transition");
    const bool posted = stored.phase == WorkPhase::Queued;
    stored.phase = WorkPhase::Running;
    const auto work = stored;
    if (pair_scheduler(work.scheduler)) {
        auto& pair = scheduler_pairs_.at((work.scheduler - 3) / 2);
        if (work.scheduler & 1u) pair.writing = true;
        else ++pair.readers;
    }
    if (work.yield_resume) {
        task_work_.erase(child);
        if (!task_values_.complete(child, 0, 0)) site.error(3, "duplicate yield resume");
        resume_tasks(child, site);
        release_scheduler(work.scheduler, true, site);
        return;
    }
    // Registration is for pre-execution cancellation only. While the delegate
    // runs, cancellation is cooperative, based on the thrown token.
    detach_task_token(work);
    std::vector<Value> args;
    if (work.snapshot) args.push_back({work.snapshot, Kind::TaskArray});
    else if (work.winner) args.push_back({task_values_.get(work.parent).value, Kind::TaskValue});
    else if (work.parent) args.push_back({work.parent, Kind::TaskValue});
    if (work.stateful) args.push_back(source_options_.at(child).state);
    uint32_t value = 0, fault = 0;
    {
        struct Scope {
            uint32_t& current;
            size_t& floor;
            size_t& visible;
            uint32_t prior;
            size_t old_floor;
            size_t old_visible;
            ~Scope() { current = prior; floor = old_floor; visible = old_visible; }
        } scope{current_task_, search_floor_, comparison_floor_, current_task_, search_floor_, comparison_floor_};
        struct SchedulerScope {
            uint32_t& current;
            uint32_t prior;
            ~SchedulerScope() { current = prior; }
        } scheduler_scope{active_scheduler_, active_scheduler_};
        // Uncaptured inline callbacks execute directly in the completing
        // thread's context. Their writes remain visible to that caller.
        std::optional<TaskAmbientScope> context;
        if (work.context || posted) context.emplace(*this, work.context, posted);
        active_scheduler_ = work.scheduler;
        current_task_ = work.observer ? 0 : child;
        // Keep the caller's handlers outside this task's exception search.
        // CallbackFrame retains all popped operands for collection. A hidden
        // outer filter or unmanaged boundary still prevents collection.
        if (search_floor_ == comparison_floor_) comparison_floor_ = frames_.size();
        search_floor_ = frames_.size();
        try {
            if (work.callback.kind == Kind::TaskService && work.callback.index == stream_work_slot::action.token)
                invoke_stream_action(work.callback, args, site);
            else if (work.callback.kind == Kind::TaskService &&
                     (work.callback.index == stream_apm_slot::work_fn.token ||
                      work.callback.index == stream_apm_slot::ready_fn.token))
                value = invoke_stream_apm_delegate(work.callback, args, site).bits;
            else value = invoke_delegate(work.callback, args, site).bits;
        } catch (const Raised& error) {
            fault = error.id;
        }
    }
    release_scheduler(work.scheduler, true, site);
    const bool canceled = fault && is_cancellation_error(fault) && (work.apm || work.flatten ||
        (cancellation_token(fault) == work.token && cancellation_requested(work.token)));
    task_work_.erase(child);
    if (work.observer && fault) site.error(5, "unhandled await continuation exception");
    if (work.flatten && !fault) {
        if (!value) {
            if (!task_values_.complete(child, 0, 0, true)) site.error(3, "duplicate empty task completion");
        } else if (task_values_.get(value).pending) {
            register_async_wait(value, {{}, {}, child, false, false, 0, true}, site);
            return;
        } else if (!task_values_.transfer(child, value, true)) {
            site.error(3, "duplicate asynchronous delegate result");
        }
        resume_tasks(child, site);
        return;
    }
    const auto attached = attached_groups_.find(child);
    if (attached != attached_groups_.end()) {
        auto& group = attached->second;
        group.value = value;
        group.fault = fault;
        group.canceled = canceled;
        group.returned = true;
        if (group.pending) return;
        finish_attached(child, site);
    } else if (!task_values_.complete(child, value, fault, canceled, canceled ? cancellation_token(fault) : 0))
        site.error(3, "duplicate delegate task completion");
    resume_tasks(child, site);
}

bool dispatch_task(Location site) {
    if (deliver_task_timer(site)) return true;
    for (size_t i = task_cursor_; i < task_queue_.size(); ++i) {
        if (!remaining_) site.error(7, "instruction limit");
        --remaining_;
        const auto child = task_queue_[i];
        if (!child || !task_values_.get(child).pending) {
            if (i == task_cursor_) ++task_cursor_;
            continue; // canceled after enqueue or already pumped by a nested wait
        }
        const auto& job = task_work_.at(child);
        if (job.phase != WorkPhase::Queued) site.error(3, "invalid ready task");
        if (!scheduler_ready(job.scheduler)) continue;
        task_queue_[i] = 0;
        if (i == task_cursor_) ++task_cursor_;
        execute_task_work(child, site);
        return true;
    }
    return false;
}

void pump_task(uint32_t id, Location site) {
    while (task_values_.get(id).pending && wait_task_progress(TaskTime::max(), site)) {}
}

// The continuation and its cancellation registration use a common ticket.
// A cancellation racing a completed parent's callback batch may have already
// retired the job. Do not execute it a second time.
void activate_task(uint32_t child, bool synchronous, Location site, bool deferred = false) {
    if (!task_values_.get(child).pending) return;
    auto& work = task_work_.at(child);
    if (work.phase != WorkPhase::Created && work.phase != WorkPhase::Waiting)
        site.error(3, "duplicate task activation");
    bool excluded = false;
    if (work.parent) {
        const auto parent = task_values_.get(work.parent);
        if (parent.pending) site.error(3, "continuation antecedent not complete");
        const auto mask = parent.canceled ? 0x40000u : parent.fault ? 0x20000u : 0x10000u;
        excluded = (work.options & mask) != 0;
        synchronous = !deferred && (work.options & 0x80000u) != 0;
    }
    if (excluded || cancellation_requested(work.token)) {
        detach_task_token(work);
        task_values_.complete(child, 0, 0, true, work.token);
        task_work_.erase(child);
        resume_tasks(child, site);
    } else if (!reserve_scheduler(child, work, site)) {
        return;
    } else if (synchronous && scheduler_ready(work.scheduler) && scheduler_inline(work.scheduler) &&
               (!work.observer || visible_scheduler() == work.scheduler)) {
        execute_task_work(child, site);
    } else {
        work.phase = WorkPhase::Queued;
        task_queue_.push_back(child);
    }
}

Value schedule_task_work(TaskOp op, const Call& call, Value receiver,
                         const std::vector<Value>& args, Location site) {
    const bool group = op == TaskOp::ContinueAll || op == TaskOp::ContinueAny;
    const bool continuation = op == TaskOp::Continue || group;
    const bool constructor = op == TaskOp::WorkCtor;
    if (continuation || op == TaskOp::StartNew) site.nonnull(receiver);
    const auto result = constructor ? call.owner : call.signature.result;
    const size_t callback = group ? 1 : 0;
    if (!args.at(callback).bits) {
        const auto name = continuation ? (result.token ? "continuationFunction" : "continuationAction")
                                       : (result.token ? "function" : "action");
        null_serialization_argument(name, site);
    }
    TaskWork work{args[callback]};
    work.context = capture_task_context();
    work.flatten = op == TaskOp::RunAsync;
    if (op == TaskOp::Continue) {
        work.parent = receiver.bits;
        work.scheduler = visible_scheduler();
    }
    if (op == TaskOp::StartNew || group) {
        const auto config = task_values_.factory(receiver.bits);
        work.token = config.token;
        work.scheduler = config.scheduler ? config.scheduler : visible_scheduler();
        work.options = group ? config.continuation : config.creation;
    } else if (op == TaskOp::Run) {
        work.options = 8; // DenyChildAttach
    }
    Value state{0, Kind::Object};
    for (size_t index = callback + 1; index < args.size(); ++index) {
        const auto argument = args[index];
        switch (call.signature.parameters.at(index).kind) {
        case Kind::CancelToken: work.token = argument.bits; break;
        case Kind::I32: work.options = argument.bits; break;
        case Kind::Object: work.stateful = true; state = argument; break;
        case Kind::TaskService:
            if (!argument.bits) null_serialization_argument("scheduler", site);
            work.scheduler = argument.bits;
            break;
        default: site.error(3, "invalid delegate task argument");
        }
    }
    return register_task_work(op, work, state, args, site);
}

// The linked Task constructor has already decoded its private argument
// order. Keep context, cancellation, completion and queueing in one place.
Value register_task_work(TaskOp op, TaskWork work, Value state, const std::vector<Value>& args, Location site) {
    const bool group = op == TaskOp::ContinueAll || op == TaskOp::ContinueAny;
    const bool continuation = op == TaskOp::Continue || group;
    const bool constructor = op == TaskOp::WorkCtor;
    const auto flags = work.options;
    if (continuation ? (flags & ~(group ? 0x8003fu : 0xf007fu)) || (flags & 0x70000u) == 0x70000u ||
                       (flags & 0x80002u) == 0x80002u : (flags & ~0x5fu) != 0) {
        constexpr auto reason = "System.ArgumentOutOfRangeException";
        const auto id = exception_id(reason, site);
        auto& record = exception_types_.at(id - 1);
        record.parameter = strings_.create(continuation ? u"continuationOptions" : u"creationOptions");
        record.message = exception_text(strings_, reason, 0, record.parameter);
        throw Raised{{6, site.token, site.il, reason}, id};
    }
    if (flags & 2u) site.error(5, "dedicated worker required");
    if (group) {
        if (!args[0].bits) null_serialization_argument("tasks", site);
        const auto& inputs = task_values_.array(args[0].bits);
        if (inputs.empty() || std::find(inputs.begin(), inputs.end(), 0u) != inputs.end()) {
            constexpr auto reason = "System.ArgumentException";
            const auto id = exception_id(reason, site);
            auto& record = exception_types_.at(id - 1);
            record.parameter = strings_.create(u"tasks");
            record.message = strings_.create(inputs.empty()
                ? u"The tasks argument contains no tasks. (Parameter 'tasks')"
                : u"The tasks argument included a null value. (Parameter 'tasks')");
            throw Raised{{6, site.token, site.il, reason}, id};
        }
    }
    const auto child = task_values_.pending();
    if (work.stateful || (flags & 0x5fu)) source_options_[child] = {state, static_cast<int32_t>(flags & 0x5fu)};
    const bool lazy = continuation && (flags & 32u);
    if (!lazy && cancellation_requested(work.token)) {
        task_values_.complete(child, 0, 0, true, work.token);
        return {child, Kind::TaskValue};
    }
    attach_task(child, flags, site);
    if (group) {
        work.winner = op == TaskOp::ContinueAny;
        if (work.winner) {
            work.parent = task_values_.when_any_array(args[0].bits);
        } else {
            // The callback sees the input references as they were when
            // registered, even when the caller later reuses the array.
            const auto count = static_cast<int32_t>(task_values_.array(args[0].bits).size());
            work.snapshot = task_values_.new_array(count);
            for (int32_t i = 0; i < count; ++i)
                task_values_.write(work.snapshot, i, task_values_.read(args[0].bits, i));
            work.parent = task_values_.when_all(work.snapshot, storage_, false);
        }
        if (task_values_.get(work.parent).pending) {
            schedule_join(work.parent, site);
            work.join_ticket = next_ticket_;
        }
    }
    const bool pending = continuation && task_values_.get(work.parent).pending;
    if (continuation) work.phase = WorkPhase::Waiting;
    work.ticket = ++next_ticket_;
    task_work_.emplace(child, work);
    if (pending)
        register_async_wait(work.parent, {{}, work.callback, child}, site, work.ticket);
    if (!lazy && work.token > 1 && !cancel_sources_.at(work.token - 2).disposed) {
        cancellation_waiters_[work.token].emplace(work.ticket, CancellationWaiter{pending ? work.parent : 0u, child});
    }
    if (!pending && !constructor) activate_task(child, false, site);
    return {child, Kind::TaskValue};
}
