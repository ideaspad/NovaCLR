// Included inside Execution. One cooperative turn executes at most one job.
// A nested wait may pump other work, but never overlap an exclusive turn or
// exceed an explicit reader limit. The default scheduler retains identity 2.
struct SchedulerPair {
    uint32_t completion;
    int32_t limit;
    uint32_t outstanding = 0;
    uint32_t readers = 0;
    bool writing = false;
    bool closed = false;
};
std::vector<SchedulerPair> scheduler_pairs_;

// Scheduler pairs occupy ids 3 through 2 + 2 * 65536. A scheduler bound
// to a base synchronization context has its own identity, even when the
// same synchronization context is used to construct another scheduler.
static constexpr uint32_t context_scheduler_base = 1u << 18;
std::vector<uint32_t> scheduler_contexts_;

static bool pair_scheduler(uint32_t scheduler) {
    return scheduler > 2 && scheduler < context_scheduler_base;
}

bool scheduler_inline(uint32_t scheduler) const {
    if (scheduler >= context_scheduler_base) {
        return ambient_sync_ == scheduler_contexts_.at(scheduler - context_scheduler_base);
    }
    return scheduler == 2 || active_scheduler_ == scheduler;
}
struct Observation {
    uint32_t exception;
    bool observed;
};
std::vector<Observation> task_observations_;
uint32_t active_scheduler_ = 2;

uint32_t visible_scheduler() const {
    if (current_task_) {
        const auto job = task_work_.find(current_task_);
        if (job != task_work_.end() && (job->second.options & 16u)) return 2;
    }
    return active_scheduler_;
}

bool scheduler_ready(uint32_t scheduler) const {
    if (!pair_scheduler(scheduler)) return true;
    const auto& pair = scheduler_pairs_.at((scheduler - 3) / 2);
    if (pair.writing) return false;
    if (scheduler & 1u) return !pair.readers;
    // The host does not advertise a processor count. Serialize nested
    // readers for the implicit limit rather than guess a machine topology.
    return pair.readers < static_cast<uint32_t>(pair.limit ? pair.limit : 1);
}

void finish_pair(const SchedulerPair& pair) {
    if (!pair.closed || pair.outstanding) return;
    auto& done = task_work_[pair.completion];
    done.phase = WorkPhase::Queued;
    done.yield_resume = true;
    task_queue_.push_back(pair.completion);
}

void release_scheduler(uint32_t scheduler, bool running, Location site) {
    if (!pair_scheduler(scheduler)) return;
    auto& pair = scheduler_pairs_.at((scheduler - 3) / 2);
    if (!pair.outstanding) site.error(3, "scheduler accounting underflow");
    --pair.outstanding;
    if (running) {
        if (scheduler & 1u) pair.writing = false;
        else --pair.readers;
    }
    finish_pair(pair);
}

bool reserve_scheduler(uint32_t child, const TaskWork& work, Location site) {
    if (!pair_scheduler(work.scheduler)) return true;
    auto& pair = scheduler_pairs_.at((work.scheduler - 3) / 2);
    if (!pair.closed) {
        ++pair.outstanding;
        return true;
    }
    constexpr auto reason = "System.Threading.Tasks.TaskSchedulerException";
    const auto inner = exception_id("System.InvalidOperationException", site);
    exception_types_.at(inner - 1).message = strings_.create(
        u"System.Threading.Tasks.ConcurrentExclusiveSchedulerPair+ConcurrentExclusiveTaskScheduler");
    const auto id = exception_id(reason, site);
    exception_types_.at(id - 1).inner = inner;
    const bool continuation = work.parent != 0;
    detach_task_token(work);
    task_work_.erase(child);
    task_values_.complete(child, 0, id);
    resume_tasks(child, site);
    if (!continuation) throw Raised{{6, site.token, site.il, reason}, id};
    return false;
}

Value scheduler_pair_operation(TaskOp op, Value receiver, const std::vector<Value>& args, Location site) {
    if (op == TaskOp::PairCtor) {
        if (!args.empty() && !args[0].bits) null_serialization_argument("taskScheduler", site);
        for (size_t i = 1; i < args.size(); ++i) {
            if (args[i].integer() > 0 || args[i].integer() == -1) continue;
            constexpr auto reason = "System.ArgumentOutOfRangeException";
            const auto id = exception_id(reason, site);
            auto& record = exception_types_.at(id - 1);
            record.parameter = strings_.create(i == 1 ? u"maxConcurrencyLevel" : u"maxItemsPerTask");
            record.message = exception_text(strings_, reason, 0, record.parameter);
            throw Raised{{6, site.token, site.il, reason}, id};
        }
        if (!args.empty() && args[0].bits != 2) site.error(5, "nested scheduler pairs");
        if (scheduler_pairs_.size() >= 65536) site.error(7, "scheduler pair limit");
        const auto limit = args.size() < 2 ? 0 : args[1].integer();
        scheduler_pairs_.push_back({task_values_.pending(), limit == -1 ? INT32_MAX : limit});
        return {static_cast<uint32_t>(scheduler_pairs_.size()), Kind::TaskService, 11};
    }
    site.nonnull(receiver);
    auto& pair = scheduler_pairs_.at(receiver.bits - 1);
    if (op == TaskOp::PairComplete) {
        if (!pair.closed) {
            pair.closed = true;
            finish_pair(pair);
        }
        return {};
    }
    if (op == TaskOp::PairCompletion) return {pair.completion, Kind::TaskValue};
    const auto id = receiver.bits * 2 + (op == TaskOp::PairExclusive ? 1u : 2u);
    return {id, Kind::TaskService, 2};
}
