// Execution-local cooperative timers. A clock observation, a blocking join,
// or the ordinary ready queue may deliver an elapsed deadline. No thread
// can enter a managed frame from outside the interpreter.
using TaskClock = std::chrono::steady_clock;
using TaskTime = TaskClock::time_point;
struct TaskTimer {
    uint64_t ticket;
    uint32_t child;
    uint32_t parent;
    uint32_t token;
};
std::multimap<TaskTime, TaskTimer> task_timers_;
std::map<uint32_t, uint64_t> cancellation_timers_;
TaskClock::duration sleep_remaining_ = std::chrono::milliseconds(250);

static TaskTime task_deadline(int64_t milliseconds) {
    return milliseconds < 0 ? TaskTime::max() : TaskClock::now() + std::chrono::milliseconds(milliseconds);
}

void add_task_timer(int64_t milliseconds, TaskTimer item, Location site) {
    if (task_timers_.size() >= 65536) site.error(7, "pending task timer limit");
    task_timers_.emplace(task_deadline(milliseconds), item);
}

void schedule_cancellation(uint32_t token, int64_t milliseconds, Location site) {
    cancellation_timers_.erase(token);
    if (milliseconds < 0) return;
    const auto ticket = ++next_ticket_;
    add_task_timer(milliseconds, {ticket, 0, 0, token}, site);
    cancellation_timers_[token] = ticket;
}

Value schedule_task_timer(uint32_t parent, uint32_t token, int64_t milliseconds, Location site) {
    const auto child = task_values_.pending();
    const auto ticket = ++next_ticket_;
    if (parent) register_async_wait(parent, {{}, {}, child, false, false, token, true}, site, ticket);
    if (token > 1 && !cancel_sources_.at(token - 2).disposed)
        cancellation_waiters_[token].emplace(ticket, CancellationWaiter{parent, child});
    add_task_timer(milliseconds, {ticket, child, parent, token}, site);
    return {child, Kind::TaskValue};
}

// Canceled or superseded tickets must never cause a sleeping join. Only
// the winning source may complete the child and run its continuations.
bool active_task_timer(const TaskTimer& item) const {
    if (item.child) return task_values_.get(item.child).pending &&
                           (!item.parent || task_values_.get(item.parent).pending);
    const auto active = cancellation_timers_.find(item.token);
    return active != cancellation_timers_.end() && active->second == item.ticket &&
           !cancel_sources_.at(item.token - 2).disposed && !cancellation_requested(item.token);
}

bool deliver_task_timer(Location site) {
    while (!task_timers_.empty()) {
        const auto first = task_timers_.begin();
        const auto item = first->second;
        const bool active = active_task_timer(item);
        if (active && TaskClock::now() < first->first) return false;
        if (!remaining_) site.error(7, "instruction limit");
        --remaining_;
        task_timers_.erase(first);
        if (!active) continue;
        if (!item.child) {
            cancellation_timers_.erase(item.token);
            cancel_source(item.token, site);
            return true;
        }
        if (item.token) {
            const auto found = cancellation_waiters_.find(item.token);
            if (found != cancellation_waiters_.end()) {
                found->second.erase(item.ticket);
                if (found->second.empty()) cancellation_waiters_.erase(found);
            }
        }
        if (item.parent) {
            const auto found = async_waiters_.find(item.parent);
            if (found == async_waiters_.end() || !found->second.erase(item.ticket))
                site.error(3, "missing timed wait registration");
            --async_pending_;
            if (found->second.empty()) async_waiters_.erase(found);
        }
        const auto fault = item.parent ? exception_id("System.TimeoutException", site) : 0u;
        if (!task_values_.complete(item.child, 0, fault)) site.error(3, "duplicate timed completion");
        resume_tasks(item.child, site);
        return true;
    }
    return false;
}

bool wait_task_progress(TaskTime limit, Location site) {
    if (limit != TaskTime::max() && TaskClock::now() >= limit) return false;
    if (dispatch_task(site)) return true;
    const auto wake = task_timers_.empty() ? limit : std::min(limit, task_timers_.begin()->first);
    if (wake == TaskTime::max()) return false;
    const auto now = TaskClock::now();
    if (now < wake) {
#if defined(__wasm__) || defined(__EMSCRIPTEN__)
        // A Web event-loop thread cannot block or spin awaiting an alarm.
        site.error(5, "synchronous timed task waits are unsupported on Web");
#else
        // Separate from the instruction budget. Charge requested sleep
        // across all nested joins and cap it for the entire invocation.
        const auto sleep = wake - now;
        if (sleep > sleep_remaining_) site.error(7, "task wait budget");
        sleep_remaining_ -= sleep;
        std::this_thread::sleep_until(wake);
#endif
    }
    return wake != limit && deliver_task_timer(site);
}
