#include "task.h"

#include "identity.h"

#include <condition_variable>
#include <list>
#include <thread>
#include <unordered_map>

namespace novaclr::threading {

namespace {
thread_local std::shared_ptr<SynchronizationContext> current_synchronization;
thread_local unsigned context_depth = 0;
}  // namespace

std::shared_ptr<SynchronizationContext> SynchronizationContext::current() noexcept {
    return current_synchronization;
}

void SynchronizationContext::set_current(std::shared_ptr<SynchronizationContext> context) noexcept {
    current_synchronization = std::move(context);
}

struct ExecutionContext::Values {
    std::unordered_map<Key, Value> entries;
    std::vector<Key> notifications;

    Value get(const Key& key) const {
        const auto item = entries.find(key);
        return item == entries.end() ? Value{} : item->second;
    }
};

struct ExecutionContext::Suppression {
    const std::uint32_t thread = require_thread_id();
};

thread_local std::shared_ptr<const ExecutionContext::Values> ExecutionContext::current_;
thread_local ExecutionContext::Marker ExecutionContext::suppressed_;

ExecutionContext::Value ExecutionContext::read(const Key& key) {
    return current_ ? current_->get(key) : Value{};
}

void ExecutionContext::write(Key key, Value value) {
    const auto previous = read(key);
    if (previous == value) {
        return;
    }
    auto next = current_ ? std::make_shared<Values>(*current_) : std::make_shared<Values>();
    if (key->notify && next->entries.find(key) == next->entries.end()) {
        next->notifications.push_back(key);
    }
    if (value || key->notify) {
        // Clearing a notifying slot keeps its place in the notification order.
        next->entries[key] = value;
    } else {
        next->entries.erase(key);
    }
    current_ = next->entries.empty() ? nullptr : std::move(next);
    if (key->notify) {
        key->notify(previous, value, false);
    }
}

void ExecutionContext::notify_switch(std::shared_ptr<const Values> from,
                                     std::shared_ptr<const Values> to) {
    if (from == to) {
        return;
    }
    // Hold both snapshots while a handler may write another local or run a
    // nested context. Equal boxes inherited from a common ancestor are silent.
    if (from) {
        for (const auto& key : from->notifications) {
            const auto before = from->get(key);
            const auto after = to ? to->get(key) : Value{};
            if (before != after) {
                key->notify(before, after, true);
            }
        }
    }
    if (to) {
        for (const auto& key : to->notifications) {
            if (!from || from->entries.find(key) == from->entries.end()) {
                if (const auto after = to->get(key)) {
                    key->notify({}, after, true);
                }
            }
        }
    }
}

std::optional<ExecutionContext> ExecutionContext::capture() {
    if (is_flow_suppressed()) {
        return std::nullopt;
    }
    ExecutionContext snapshot;
    snapshot.values_ = current_;
    return snapshot;
}

void ExecutionContext::run_core(const std::function<void()>& callback) const {
    run_core(callback, {}, current_synchronization);
}

void ExecutionContext::run_core(const std::function<void()>& callback, Marker suppression,
                                std::shared_ptr<SynchronizationContext> synchronization) const {
    auto previous = std::exchange(current_, values_);
    suppression.swap(suppressed_);
    synchronization.swap(current_synchronization);
    std::exception_ptr failure;
    try {
        struct Scope {
            Scope() { ++context_depth; }
            ~Scope() { --context_depth; }
        } scope;
        notify_switch(previous, current_);
        callback();
    } catch (...) {
        failure = std::current_exception();
    }
    // Restore all state before calling user code or releasing the old values.
    synchronization.swap(current_synchronization);
    previous.swap(current_);
    suppression.swap(suppressed_);
    try {
        notify_switch(previous, current_);
    } catch (...) {
        if (!failure) {
            throw;
        }
    }
    if (failure) {
        std::rethrow_exception(failure);
    }
}

bool ExecutionContext::is_flow_suppressed() noexcept {
    return suppressed_ != nullptr;
}

ExecutionContext::FlowControl ExecutionContext::suppress_flow() {
    if (suppressed_) {
        return FlowControl(nullptr);
    }
    suppressed_ = std::make_shared<Suppression>();
    return FlowControl(suppressed_);
}

void ExecutionContext::restore_flow() {
    if (!suppressed_) {
        throw std::logic_error("execution context flow is not suppressed");
    }
    suppressed_.reset();
}

void ExecutionContext::FlowControl::undo() {
    if (!owner_) {
        return;
    }
    // Explicit Undo checks thread identity and the current suppression
    // state. RestoreFlow followed by SuppressFlow on that thread is valid.
    if (!suppressed_ || owner_->thread != suppressed_->thread) {
        throw std::logic_error("flow control belongs to another thread or flow is enabled");
    }
    suppressed_.reset();
    owner_.reset();
}

ExecutionContext::FlowControl::~FlowControl() {
    if (owner_ && owner_ == suppressed_) {
        suppressed_.reset();
    }
}

namespace task_detail {

using CallbackList = std::list<std::shared_ptr<Callback>>;

struct Callback {
    explicit Callback(std::function<void()> value) : invoke(std::move(value)) {}
    std::function<void()> invoke;
    std::optional<ExecutionContext> context;
    CallbackList::iterator position;
    bool queued = false;
};

struct CancellationState {
    std::mutex mutex;
    std::condition_variable finished;
    CallbackList pending;
    bool requested = false;
    bool disposed = false;
    // Only the thread that published requested drains the queue. Late
    // registrations run synchronously and never get a pending node.
    Callback* running = nullptr;
    std::thread::id runner;

    void detach_pending(CallbackList& detached) {
        for (auto& item : pending) {
            item->queued = false;
        }
        detached.splice(detached.end(), pending);
    }
};

}  // namespace task_detail

namespace {

void cancel_state(std::shared_ptr<task_detail::CancellationState> state,
                  bool throw_on_first, bool from_parent) {
    std::vector<std::exception_ptr> errors;
    {
        std::lock_guard lock(state->mutex);
        if (state->disposed) {
            if (from_parent) {
                return;
            }
            throw CancellationSourceDisposed();
        }
        if (state->requested) {
            return;
        }
        if (!throw_on_first) {
            errors.reserve(state->pending.size());
        }
        state->requested = true;
        state->runner = std::this_thread::get_id();
    }

    // Take only one entry at a time. A callback may unregister another,
    // recursively cancel, or cause the last source handle to go away.
    for (;;) {
        std::shared_ptr<task_detail::Callback> item;
        {
            std::lock_guard lock(state->mutex);
            if (state->pending.empty()) {
                break;
            }
            item = std::move(state->pending.back());
            state->pending.pop_back();
            item->queued = false;
            state->running = item.get();
        }
        std::exception_ptr failure;
        try {
            if (item->context) {
                item->context->run(item->invoke);
            } else {
                item->invoke();
            }
        } catch (...) {
            failure = std::current_exception();
        }
        {
            std::lock_guard lock(state->mutex);
            state->running = nullptr;
        }
        state->finished.notify_all();
        if (failure && throw_on_first) {
            task_detail::CallbackList skipped;
            {
                std::lock_guard lock(state->mutex);
                state->detach_pending(skipped);
            }
            std::rethrow_exception(failure);
        }
        if (failure) {
            errors.push_back(std::move(failure));
        }
    }
    if (!errors.empty()) {
        throw CancellationErrors(std::move(errors));
    }
}

}  // namespace

bool CancellationRegistration::remove(bool wait) const {
    const auto state = state_.lock();
    const auto item = callback_.lock();
    if (!state || !item) {
        return false;
    }
    std::unique_lock lock(state->mutex);
    if (item->queued) {
        state->pending.erase(item->position);
        item->queued = false;
        return true;
    }
    if (wait && state->runner != std::this_thread::get_id()) {
        state->finished.wait(lock, [&] { return state->running != item.get(); });
    }
    return false;
}

bool CancellationRegistration::unregister() const {
    return remove(false);
}

void CancellationRegistration::dispose() const {
    (void)remove(true);
}

bool CancellationToken::is_cancellation_requested() const {
    if (!state_) {
        return false;
    }
    std::lock_guard lock(state_->mutex);
    return state_->requested;
}

void CancellationToken::throw_if_cancellation_requested() const {
    if (is_cancellation_requested()) {
        throw OperationCanceled(*this);
    }
}

CancellationRegistration CancellationToken::register_callback(std::function<void()> callback) const {
    return register_core(std::move(callback), true);
}

CancellationRegistration CancellationToken::unsafe_register(std::function<void()> callback) const {
    return register_core(std::move(callback), false);
}

CancellationRegistration CancellationToken::register_core(std::function<void()> callback, bool capture) const {
    if (!callback) {
        throw std::invalid_argument("missing cancellation callback");
    }
    if (!state_) {
        return {};
    }
    auto item = std::make_shared<task_detail::Callback>(std::move(callback));
    if (capture) {
        item->context = ExecutionContext::capture();
    }
    {
        std::lock_guard lock(state_->mutex);
        if (!state_->requested) {
            if (state_->disposed) {
                return {};
            }
            item->position = state_->pending.insert(state_->pending.end(), item);
            item->queued = true;
            return CancellationRegistration(state_, item);
        }
    }
    // Register after cancellation propagates exceptions directly, including
    // when the source has since been disposed.
    item->invoke();
    return {};
}

CancellationTokenSource::CancellationTokenSource()
    : state_(std::make_shared<task_detail::CancellationState>()) {}

CancellationTokenSource::CancellationTokenSource(const std::vector<CancellationToken>& parents)
    : CancellationTokenSource() {
    if (parents.empty()) {
        throw std::invalid_argument("missing parent tokens");
    }
    links_.reserve(parents.size());
    for (const auto& parent : parents) {
        links_.push_back(parent.register_core([weak = std::weak_ptr{state_}] {
            if (const auto child = weak.lock()) {
                cancel_state(child, false, true);
            }
        }, false));
    }
}

CancellationTokenSource CancellationTokenSource::linked(const std::vector<CancellationToken>& parents) {
    return CancellationTokenSource(parents);
}

CancellationTokenSource::~CancellationTokenSource() {
    dispose();
}

CancellationToken CancellationTokenSource::token() const {
    std::lock_guard lock(state_->mutex);
    if (state_->disposed) {
        throw CancellationSourceDisposed();
    }
    return CancellationToken(state_);
}

bool CancellationTokenSource::is_cancellation_requested() const {
    return CancellationToken(state_).is_cancellation_requested();
}

void CancellationTokenSource::cancel(bool throw_on_first) const {
    cancel_state(state_, throw_on_first, false);
}

void CancellationTokenSource::dispose() {
    task_detail::CallbackList detached;
    {
        std::lock_guard lock(state_->mutex);
        if (state_->disposed) {
            return;
        }
        state_->disposed = true;
        if (!state_->requested) {
            state_->detach_pending(detached);
        }
    }
    // Never lock a parent while holding the child lock. A callback already
    // selected by a parent sees the disposed flag and cannot cancel us anew.
    for (const auto& link : links_) {
        (void)link.unregister();
    }
    links_.clear();
}

struct TaskExecutor::Pool {
    explicit Pool(std::size_t capacity) : limit(capacity) {}

    const std::size_t limit;
    const std::uint32_t owner = require_thread_id();
    std::vector<std::thread> workers;
    std::mutex mutex;
    std::condition_variable ready;
    std::deque<Work> pending;
    std::exception_ptr boundary_failure;
    bool closing = false;

    void drain(const std::exception_ptr& failure) {
        for (;;) {
            Work work;
            {
                std::unique_lock lock(mutex);
                ready.wait(lock, [&] { return closing || !pending.empty(); });
                if (pending.empty()) {
                    return;
                }
                work.swap(pending.front());
                pending.pop_front();
            }
            // Invoking and destroying the delegate may run continuations
            // that post new work. Neither operation holds the queue lock.
            work(failure);
        }
    }

    void worker(const std::optional<ExecutionContext>& startup) {
        try {
            if (startup) {
                startup->run([&] { drain({}); });
            } else {
                drain({});
            }
        } catch (...) {
            // A native context-switch listener may throw at thread entry or
            // exit. Never unwind through std::thread or leave work pending.
            const auto failure = std::current_exception();
            {
                std::lock_guard lock(mutex);
                if (!boundary_failure) {
                    boundary_failure = failure;
                }
            }
            drain(failure);
        }
    }
};

TaskExecutor::TaskExecutor(std::size_t workers, std::size_t queue_capacity) {
    if (!workers || !queue_capacity) {
        throw std::invalid_argument("worker count and queue capacity must be positive");
    }
    pool_ = std::make_unique<Pool>(queue_capacity);
    pool_->workers.reserve(workers);
    // Dedicated workers inherit their creator's logical context at start.
    // Later submissions have their own independent optional captures.
    const auto startup = ExecutionContext::capture();
    try {
        for (std::size_t i = 0; i < workers; ++i) {
            pool_->workers.emplace_back([pool = pool_.get(), startup] { pool->worker(startup); });
        }
    } catch (...) {
        join_workers();  // Unwind even a partially started worker set.
        throw;
    }
}

TaskExecutor::~TaskExecutor() {
    join_workers();
}

void TaskExecutor::enqueue(Work work) {
    {
        std::lock_guard lock(pool_->mutex);
        if (pool_->closing) {
            throw std::logic_error("executor is closed");
        }
        if (pool_->pending.size() == pool_->limit) {
            throw std::overflow_error("executor queue is full");
        }
        pool_->pending.emplace_back();
        pool_->pending.back().swap(work);
    }
    pool_->ready.notify_one();
}

void TaskExecutor::close() {
    {
        std::lock_guard lock(pool_->mutex);
        pool_->closing = true;
    }
    pool_->ready.notify_all();
}

void TaskExecutor::join() {
    join_workers();
    if (pool_->boundary_failure) {
        std::rethrow_exception(std::exchange(pool_->boundary_failure, {}));
    }
}

void TaskExecutor::join_workers() {
    if (managed_thread_id() != pool_->owner) {
        throw std::logic_error("executor join requires its owner");
    }
    close();
    for (auto& worker : pool_->workers) {
        if (worker.joinable()) {
            worker.join();
        }
    }
}

Task<Completion> when_all_completed(const std::vector<TaskView>& tasks) {
    TaskSource<Completion> output;
    if (tasks.empty()) {
        (void)output.try_set_result({});
        return output.task();
    }
    struct Join {
        explicit Join(std::size_t count) : remaining(count) {}
        std::mutex mutex;
        std::size_t remaining;
        std::vector<std::exception_ptr> failures;
        std::optional<CancellationToken> canceled;
        std::exception_ptr cause;
    };
    auto join = std::make_shared<Join>(tasks.size());
    for (const auto& task : tasks) {
        task.observe_([join, output](TaskStatus status, const std::vector<std::exception_ptr>& errors,
                                     const CancellationToken& token, const std::exception_ptr& cause) {
            {
                // The non-generic overload aggregates by observation order,
                // unlike the input-order slots used by WhenAll<T>.
                std::lock_guard lock(join->mutex);
                if (status == TaskStatus::Faulted) {
                    join->failures.insert(join->failures.end(), errors.begin(), errors.end());
                } else if (status == TaskStatus::Canceled && !join->canceled) {
                    join->canceled = token;
                    join->cause = cause;
                }
                if (--join->remaining) {
                    return;
                }
            }
            // All observers have arrived. Publish outside the lock because
            // a synchronous continuation can reenter arbitrary task code.
            if (!join->failures.empty()) {
                (void)output.try_set_errors(std::move(join->failures));
            } else if (join->canceled) {
                (void)output.cancel_with(*join->canceled, join->cause);
            } else {
                (void)output.try_set_result({});
            }
        });
    }
    return output.task();
}

void TaskQueue::post(std::function<void()> work) {
    if (!work) {
        throw std::invalid_argument("missing queued operation");
    }
    std::lock_guard lock(mutex_);
    work_.push_back(std::move(work));
}

bool TaskQueue::run_one() {
    std::function<void()> work;
    {
        std::lock_guard lock(mutex_);
        if (work_.empty()) {
            return false;
        }
        work.swap(work_.front());
        work_.pop_front();
    }
    work();
    return true;
}

void task_detail::dispatch(std::function<void()> work) {
    // Bound native stack use for long synchronous chains. A nested dispatch
    // at the limit is drained by the outermost call before it returns.
    constexpr unsigned max_depth = 16;
    thread_local unsigned depth = 0;
    thread_local unsigned root_context = 0;
    thread_local std::deque<std::function<void()>> pending;
    if (depth == 0) {
        root_context = context_depth;
    }
    if (depth == max_depth) {
        // Delaying an inline call is an internal stack guard, not a fresh
        // user capture. Preserve the actual frame, even with flow suppressed.
        const auto marker = ExecutionContext::suppressed_;
        if (context_depth != root_context) {
            ExecutionContext active;
            active.values_ = ExecutionContext::current_;
            pending.push_back([active, marker, sync = current_synchronization, fn = std::move(work)] {
                active.run_core(fn, marker, sync);
            });
        } else {
            // The original frame is still live. Direct writes to its locals
            // and synchronization context must remain visible to its caller.
            pending.push_back([marker, fn = std::move(work)] {
                auto& slot = ExecutionContext::suppressed_;
                if (slot == marker) {
                    fn();
                    return;
                }
                struct Restore {
                    ExecutionContext::Marker& target;
                    ExecutionContext::Marker previous;
                    ~Restore() { target = std::move(previous); }
                } restore{slot, std::exchange(slot, marker)};
                fn();
            });
        }
        return;
    }
    struct Scope {
        Scope() { ++depth; }
        ~Scope() { --depth; }
    } scope;
    work();
    while (depth == 1 && !pending.empty()) {
        auto next = std::move(pending.front());
        pending.pop_front();
        next();
    }
}

}  // namespace novaclr::threading
