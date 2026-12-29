#ifndef NOVACLR_THREADING_TASK_H
#define NOVACLR_THREADING_TASK_H

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace novaclr::threading {

class SynchronizationContext;
namespace task_detail {
void dispatch(std::function<void()> work);
}

// An immutable snapshot of the logical locals, independent of thread identity.
// A suppressed flow has no capture, which differs from capturing an empty map.
class ExecutionContext {
    using Value = std::shared_ptr<const void>;
    struct Slot {
        std::function<void(const Value&, const Value&, bool)> notify;
    };
    struct Values;
    struct Suppression;
    using Key = std::shared_ptr<const Slot>;
    using Marker = std::shared_ptr<const Suppression>;

public:
    class FlowControl {
    public:
        FlowControl(const FlowControl&) = delete;
        FlowControl& operator=(const FlowControl&) = delete;
        ~FlowControl();
        void undo();

    private:
        friend class ExecutionContext;
        explicit FlowControl(Marker owner) : owner_(std::move(owner)) {}
        Marker owner_;
    };

    static std::optional<ExecutionContext> capture();
    [[nodiscard]] static FlowControl suppress_flow();
    static void restore_flow();
    static bool is_flow_suppressed() noexcept;

    template <typename F>
    auto run(F&& callback) const {
        using Result = std::decay_t<std::invoke_result_t<F>>;
        if constexpr (std::is_void_v<Result>) {
            run_core([&] { std::invoke(std::forward<F>(callback)); });
        } else {
            std::optional<Result> result;
            run_core([&] { result.emplace(std::invoke(std::forward<F>(callback))); });
            return std::move(*result);
        }
    }

private:
    template <typename T> friend class AsyncLocal;
    friend void task_detail::dispatch(std::function<void()> work);
    static Value read(const Key& key);
    static void write(Key key, Value value);
    static void notify_switch(std::shared_ptr<const Values> from,
                              std::shared_ptr<const Values> to);

    void run_core(const std::function<void()>& callback) const;
    void run_core(const std::function<void()>& callback, Marker suppression,
                  std::shared_ptr<SynchronizationContext> synchronization) const;
    std::shared_ptr<const Values> values_;
    static thread_local std::shared_ptr<const Values> current_;
    static thread_local Marker suppressed_;
};

template <typename T>
class AsyncLocal {
public:
    struct Change {
        T previous;
        T current;
        bool context_changed;
    };

    AsyncLocal() = default;
    explicit AsyncLocal(std::function<void(const Change&)> callback) {
        if (!callback) {
            throw std::invalid_argument("missing local change callback");
        }
        key_->notify = [callback = std::move(callback)](const auto& old_value,
                                                       const auto& new_value, bool changed) {
            const Change args{unbox(old_value), unbox(new_value), changed};
            if (!same_reference(args.previous, args.current)) {
                callback(args);
            }
        };
    }

    [[nodiscard]] T get() const { return unbox(ExecutionContext::read(key_)); }

    void set(T value) const {
        assign(std::move(value));
    }

    void clear() const { ExecutionContext::write(key_, {}); }

private:
    template <typename U>
    static bool same_reference(const U&, const U&) { return false; }

    template <typename U>
    static bool same_reference(const std::shared_ptr<U>& left, const std::shared_ptr<U>& right) {
        return left == right;
    }

    static T unbox(const ExecutionContext::Value& value) {
        return value ? *std::static_pointer_cast<const T>(value) : T{};
    }

    // Value types get a fresh box on each assignment, even for equal values.
    template <typename U>
    void assign(U value) const {
        ExecutionContext::write(key_, std::make_shared<const T>(std::move(value)));
    }

    template <typename U>
    void assign(std::shared_ptr<U> value) const {
        if (!value) {
            clear();
        } else if (get() != value) {
            ExecutionContext::write(key_, std::make_shared<const T>(std::move(value)));
        }
    }

    // Only this typed handle can write the slot. A snapshot keeps its key
    // alive so a new local can never alias it via address reuse.
    const std::shared_ptr<ExecutionContext::Slot> key_ = std::make_shared<ExecutionContext::Slot>();
};

namespace task_detail {
struct CancellationState;
struct Callback;
}  // namespace task_detail

// Like the managed value type, copies refer to a single registration.
// Dropping a copy does not remove the callback. Dispose explicitly to
// wait for an already-running callback on another thread.
class CancellationRegistration {
public:
    CancellationRegistration() = default;
    [[nodiscard]] bool unregister() const;
    void dispose() const;

private:
    friend class CancellationToken;
    CancellationRegistration(const std::shared_ptr<task_detail::CancellationState>& state,
                             const std::shared_ptr<task_detail::Callback>& callback)
        : state_(state), callback_(callback) {}
    bool remove(bool wait) const;
    std::weak_ptr<task_detail::CancellationState> state_;
    std::weak_ptr<task_detail::Callback> callback_;
};

class CancellationToken {
public:
    CancellationToken() = default;
    [[nodiscard]] bool can_be_canceled() const noexcept { return state_ != nullptr; }
    [[nodiscard]] bool is_cancellation_requested() const;
    void throw_if_cancellation_requested() const;
    CancellationRegistration register_callback(std::function<void()> callback) const;
    // Mirrors UnsafeRegister: run directly in the canceling thread's current
    // context. Changes to its logical locals remain visible to the caller.
    CancellationRegistration unsafe_register(std::function<void()> callback) const;
    bool operator==(const CancellationToken& other) const noexcept { return state_ == other.state_; }

private:
    friend class CancellationTokenSource;
    template <typename T> friend class TaskSource;
    template <typename T> friend class Task;
    CancellationRegistration register_core(std::function<void()> callback, bool capture) const;
    explicit CancellationToken(std::shared_ptr<task_detail::CancellationState> state)
        : state_(std::move(state)) {}
    std::shared_ptr<task_detail::CancellationState> state_;
};

class OperationCanceled : public std::runtime_error {
public:
    explicit OperationCanceled(CancellationToken token)
        : std::runtime_error("operation canceled"), token_(std::move(token)) {}
    const CancellationToken& token() const noexcept { return token_; }

private:
    CancellationToken token_;
};

class CancellationErrors : public std::exception {
public:
    explicit CancellationErrors(std::vector<std::exception_ptr> errors)
        : errors_(std::move(errors)) {}
    const char* what() const noexcept override { return "cancellation callback failure"; }
    const std::vector<std::exception_ptr>& errors() const noexcept { return errors_; }

private:
    std::vector<std::exception_ptr> errors_;
};

class CancellationSourceDisposed : public std::logic_error {
public:
    CancellationSourceDisposed() : std::logic_error("cancellation source disposed") {}
};

class CancellationTokenSource {
public:
    CancellationTokenSource();
    ~CancellationTokenSource();
    CancellationTokenSource(const CancellationTokenSource&) = delete;
    CancellationTokenSource& operator=(const CancellationTokenSource&) = delete;

    static CancellationTokenSource linked(const std::vector<CancellationToken>& parents);
    [[nodiscard]] CancellationToken token() const;
    [[nodiscard]] bool is_cancellation_requested() const;
    void cancel(bool throw_on_first = false) const;
    void dispose();

private:
    explicit CancellationTokenSource(const std::vector<CancellationToken>& parents);
    std::shared_ptr<task_detail::CancellationState> state_;
    std::vector<CancellationRegistration> links_;
};

enum class TaskStatus { Pending, Succeeded, Faulted, Canceled };

struct ContinuationOptions {
    CancellationToken token{};
    bool lazy_cancellation = false;
    bool not_on_success = false;
    bool not_on_fault = false;
    bool not_on_cancel = false;

    bool excludes(TaskStatus status) const noexcept {
        return (not_on_success && status == TaskStatus::Succeeded) ||
               (not_on_fault && status == TaskStatus::Faulted) ||
               (not_on_cancel && status == TaskStatus::Canceled);
    }
};

class TaskCanceled : public OperationCanceled {
public:
    explicit TaskCanceled(CancellationToken token = {}) : OperationCanceled(std::move(token)) {}
    const char* what() const noexcept override { return "task canceled"; }
};

// Multiple producers, one host-controlled consumer. Drain before shutdown.
class TaskQueue {
public:
    void post(std::function<void()> work);
    [[nodiscard]] bool run_one();

private:
    std::mutex mutex_;
    std::deque<std::function<void()>> work_;
};

// The host installs a context on a physical thread and pumps its queue.
// Posting does not install that context on the consumer's behalf.
class SynchronizationContext {
public:
    static std::shared_ptr<SynchronizationContext> current() noexcept;
    static void set_current(std::shared_ptr<SynchronizationContext> context) noexcept;
    void post(std::function<void()> work) { queue_.post(std::move(work)); }
    [[nodiscard]] bool run_one() { return queue_.run_one(); }

private:
    TaskQueue queue_;
};

namespace task_detail {
// Eager token cancellation and dispatch compete only while the parent is
// pending. After dispatch the host's queue cannot remove an individual item.
struct ContinuationGate {
    std::atomic<bool> claimed{false};
    CancellationRegistration registration;
};
}

template <typename T> class TaskSource;
template <typename T> class Task;

// A non-generic join observes only completion, not the type or lifetime of
// the payload. A single input list can include tasks with different results.
struct Completion {};

class TaskView {
public:
    template <typename T>
    TaskView(const Task<T>& task);

private:
    friend Task<Completion> when_all_completed(const std::vector<TaskView>& tasks);
    using Observer = std::function<void(TaskStatus, const std::vector<std::exception_ptr>&,
                                        const CancellationToken&, const std::exception_ptr&)>;
    std::function<void(Observer)> observe_;
};

Task<Completion> when_all_completed(const std::vector<TaskView>& tasks);

// Read-only handle. Results are immutable after publication, and get()
// never blocks a worker that may be needed to finish the task.
template <typename T>
class Task {
public:
    [[nodiscard]] TaskStatus status() const {
        const auto result = snapshot();
        return result ? result->status : TaskStatus::Pending;
    }

    [[nodiscard]] T get() const {
        const auto result = snapshot();
        if (!result) {
            throw std::logic_error("task is pending");
        }
        if (result->status == TaskStatus::Canceled) {
            if (result->cancellation_cause) {
                std::rethrow_exception(result->cancellation_cause);
            }
            throw TaskCanceled(result->token);
        }
        if (result->status == TaskStatus::Faulted) {
            std::rethrow_exception(result->errors.front());
        }
        return *result->value;
    }

    [[nodiscard]] std::vector<std::exception_ptr> errors() const {
        const auto result = snapshot();
        return result ? result->errors : std::vector<std::exception_ptr>{};
    }

    bool operator==(const Task& other) const noexcept { return state_ == other.state_; }

    // Cancel this wait without canceling the producer or its other waiters.
    [[nodiscard]] Task wait_async(const CancellationToken& token) const;

    // A null queue requests inline dispatch. The host owns any explicit
    // queue and must keep pumping it until all dependent tasks complete.
    template <typename F>
    auto continue_with(F callback, std::shared_ptr<TaskQueue> queue = {},
                       ContinuationOptions options = {}) const;

    template <typename F>
    auto continue_on_current(F callback, bool execute_synchronously = false,
                             ContinuationOptions options = {}) const;

private:
    template <typename F>
    auto continue_core(F callback, std::shared_ptr<TaskQueue> queue,
                       std::shared_ptr<SynchronizationContext> target, bool synchronous,
                       ContinuationOptions options) const;

    friend class TaskSource<T>;
    friend class TaskView;
    template <typename U> friend Task<std::vector<U>> when_all(const std::vector<Task<U>>&);
    template <typename U> friend Task<Task<U>> when_any(const std::vector<Task<U>>&);
    template <typename U> friend Task<U> unwrap(const Task<Task<U>>&);

    struct Result {
        TaskStatus status;
        std::optional<T> value;
        std::vector<std::exception_ptr> errors;
        CancellationToken token{};
        std::exception_ptr cancellation_cause{};
    };
    struct State;
    using Callback = std::function<void(const Task&)>;
    struct Observer {
        Callback notify;
        // notify retains the wait proxy or continuation gate for this entry.
        const void* identity;
        bool post_first;
    };
    struct State {
        std::mutex mutex;
        std::shared_ptr<const Result> result;
        std::vector<Observer> observers;
    };
    Task() : state_(std::make_shared<State>()) {}

    std::shared_ptr<const Result> snapshot() const {
        std::lock_guard lock(state_->mutex);
        return state_->result;
    }

    void observe(Callback callback, const void* identity = nullptr, bool post_first = false) const {
        {
            std::lock_guard lock(state_->mutex);
            if (!state_->result) {
                state_->observers.push_back({std::move(callback), identity, post_first});
                return;
            }
        }
        callback(*this);
    }

    static void detach(const std::weak_ptr<State>& original, const void* identity) {
        if (const auto parent = original.lock()) {
            Callback removed; // release the callable after unlocking the parent
            std::lock_guard lock(parent->mutex);
            auto& entries = parent->observers;
            const auto it = std::find_if(entries.begin(), entries.end(), [&](const Observer& item) {
                return item.identity == identity;
            });
            if (it != entries.end()) {
                removed.swap(it->notify);
                entries.erase(it);
            }
        }
    }

    std::shared_ptr<State> state_;
};

template <typename T>
TaskView::TaskView(const Task<T>& task)
    : observe_([task](Observer observe) {
        task.observe([observe = std::move(observe)](const Task<T>& done) {
            const auto result = done.snapshot();
            observe(result->status, result->errors, result->token, result->cancellation_cause);
        });
    }) {}

template <typename T>
class TaskSource {
public:
    [[nodiscard]] Task<T> task() const { return task_; }

    [[nodiscard]] bool try_set_result(T value) const {
        return publish({TaskStatus::Succeeded, std::move(value), {}});
    }

    [[nodiscard]] bool try_set_canceled(CancellationToken token = {}) const {
        return publish({TaskStatus::Canceled, std::nullopt, {}, std::move(token)});
    }

    // Forward the original immutable snapshot, including every fault and
    // the cancellation identity. Never read or copy a pending value.
    [[nodiscard]] bool try_set_from_task(const Task<T>& completed) const {
        auto result = completed.snapshot();
        if (!result) {
            throw std::invalid_argument("source task is pending");
        }
        return commit(std::move(result));
    }

    // The caller owns this registration and can release it after a competing
    // completion wins. The ordinary publication lock arbitrates that race.
    [[nodiscard]] CancellationRegistration cancel_on(const CancellationToken& token) const {
        return token.register_core([source = *this, token] { (void)source.try_set_canceled(token); }, false);
    }

    [[nodiscard]] bool try_set_errors(std::vector<std::exception_ptr> errors) const {
        if (errors.empty()) {
            throw std::invalid_argument("missing task exception");
        }
        for (const auto& error : errors) {
            if (!error) {
                throw std::invalid_argument("null task exception");
            }
        }
        return publish({TaskStatus::Faulted, std::nullopt, std::move(errors)});
    }

private:
    friend class TaskExecutor;
    friend Task<Completion> when_all_completed(const std::vector<TaskView>& tasks);
    template <typename U> friend class Task;
    template <typename U> friend Task<std::vector<U>> when_all(const std::vector<Task<U>>&);
    template <typename U> friend Task<U> unwrap(const Task<Task<U>>&);

    // A running delegate's matching cancellation exception is rethrown by
    // an awaiter. Skipping a queued delegate has no exception to preserve.
    bool cancel_with(CancellationToken token, std::exception_ptr cause) const {
        return publish({TaskStatus::Canceled, std::nullopt, {}, std::move(token), std::move(cause)});
    }

    template <typename F>
    void run_delegate(const CancellationToken& token, F&& invoke) const {
        if (token.is_cancellation_requested()) {
            (void)try_set_canceled(token);
            return;
        }
        try {
            (void)try_set_result(std::invoke(std::forward<F>(invoke)));
        } catch (const OperationCanceled& error) {
            if (error.token() == token && token.is_cancellation_requested()) {
                (void)cancel_with(token, std::current_exception());
            } else {
                (void)try_set_errors({std::current_exception()});
            }
        } catch (...) {
            (void)try_set_errors({std::current_exception()});
        }
    }

    bool publish(typename Task<T>::Result result) const {
        return commit(std::make_shared<const typename Task<T>::Result>(std::move(result)));
    }

    bool commit(std::shared_ptr<const typename Task<T>::Result> snapshot) const {
        // Retain the handle before calling any observer. An inline observer
        // may drop the source or register another callback on this task.
        const auto completed = task_;
        std::vector<typename Task<T>::Observer> callbacks;
        {
            std::lock_guard lock(completed.state_->mutex);
            if (completed.state_->result) {
                return false;
            }
            completed.state_->result = std::move(snapshot);
            callbacks.swap(completed.state_->observers);
        }
        // An inline continuation may immediately pump the queue. Post all
        // explicitly asynchronous continuations before entering user code,
        // preserving registration order within each pass.
        if (!callbacks.empty()) {
            // Sibling observers must see the same completion context, even
            // when the stack guard defers the whole notification.
            task_detail::dispatch([completed, pending = std::move(callbacks)] {
                for (const bool post_first : {true, false}) {
                    for (const auto& callback : pending) {
                        if (callback.post_first == post_first) {
                            callback.notify(completed);
                        }
                    }
                }
            });
        }
        return true;
    }

    Task<T> task_;
};

// Host-owned fixed worker set. Submit and close are thread-safe. The owner
// must finish external producers and join/destroy on the creating thread.
// A worker may signal close but must not wait for its own pool to drain.
class TaskExecutor {
public:
    TaskExecutor(std::size_t workers, std::size_t queue_capacity);
    ~TaskExecutor();
    TaskExecutor(const TaskExecutor&) = delete;
    TaskExecutor& operator=(const TaskExecutor&) = delete;

    template <typename F>
    [[nodiscard]] auto submit(F body, CancellationToken token = {}) {
        using T = std::decay_t<std::invoke_result_t<F&, const CancellationToken&>>;
        TaskSource<T> output;
        enqueue([body = std::move(body), token = std::move(token), output,
                 context = ExecutionContext::capture()](const std::exception_ptr& failure) mutable {
            // With StartNew on a dedicated scheduler the task stays queued
            // until a worker checks cancellation, even for a canceled token.
            output.run_delegate(token, [&] {
                if (failure) {
                    std::rethrow_exception(failure);
                }
                auto invoke = [&] { return std::invoke(body, std::as_const(token)); };
                // No capture means using the worker's ambient context. An
                // explicitly captured empty context must still be restored.
                return context ? context->run(invoke) : invoke();
            });
        });
        return output.task();
    }

    void close();
    // Reports the first invalid throwing worker boundary notification after
    // all threads have drained. Ordinary delegate errors belong to their tasks.
    void join();

private:
    struct Pool;
    using Work = std::function<void(const std::exception_ptr&)>;
    void enqueue(Work work);
    void join_workers();
    std::unique_ptr<Pool> pool_;
};

template <typename T>
Task<T> Task<T>::wait_async(const CancellationToken& token) const {
    if (!token.can_be_canceled() || status() != TaskStatus::Pending) {
        return *this;
    }
    TaskSource<T> proxy;
    const auto wait = proxy.task();
    if (token.is_cancellation_requested()) {
        (void)proxy.try_set_canceled(token);
        return wait;
    }
    observe([proxy](const Task& completed) { (void)proxy.try_set_from_task(completed); },
            wait.state_.get());
    const auto registration = proxy.cancel_on(token);
    // Register cleanup last. observe also handles a winner that finished
    // before we obtained its registration. Neither lock spans the other.
    wait.observe([registration, original = std::weak_ptr<State>(state_)](const Task& done) {
        (void)registration.unregister();
        detach(original, done.state_.get());
    });
    return wait;
}

template <typename T>
Task<T> unwrap(const Task<Task<T>>& outer) {
    if (outer.status() == TaskStatus::Succeeded) {
        return outer.get();
    }
    TaskSource<T> output;
    outer.observe([output](const Task<Task<T>>& completed) {
        const auto result = completed.snapshot();
        if (result->status == TaskStatus::Canceled) {
            (void)output.cancel_with(result->token, result->cancellation_cause);
        } else if (result->status == TaskStatus::Faulted) {
            (void)output.try_set_errors(result->errors);
        } else {
            result->value->observe([output](const Task<T>& inner) {
                (void)output.try_set_from_task(inner);
            });
        }
    });
    return output.task();
}

template <typename T>
template <typename F>
auto Task<T>::continue_with(F callback, std::shared_ptr<TaskQueue> queue, ContinuationOptions options) const {
    return continue_core(std::move(callback), std::move(queue), {}, false, std::move(options));
}

template <typename T>
template <typename F>
auto Task<T>::continue_on_current(F callback, bool execute_synchronously, ContinuationOptions options) const {
    auto target = SynchronizationContext::current();
    if (!target) {
        throw std::logic_error("no current synchronization context");
    }
    return continue_core(std::move(callback), {}, std::move(target), execute_synchronously, std::move(options));
}

template <typename T>
template <typename F>
auto Task<T>::continue_core(F callback, std::shared_ptr<TaskQueue> queue,
                            std::shared_ptr<SynchronizationContext> target, bool synchronous,
                            ContinuationOptions options) const {
    using U = std::decay_t<std::invoke_result_t<F&, const Task<T>&>>;
    if (options.not_on_success && options.not_on_fault && options.not_on_cancel) {
        throw std::invalid_argument("continuation excludes every terminal state");
    }
    TaskSource<U> child;
    const auto original = std::weak_ptr{state_};
    const bool post_first = queue || (target && !synchronous);
    std::shared_ptr<task_detail::ContinuationGate> gate;
    if (!options.lazy_cancellation && options.token.can_be_canceled()) {
        gate = std::make_shared<task_detail::ContinuationGate>();
    }
    Callback observer = [child, callback = std::move(callback), queue, target, synchronous, gate, options,
                         context = ExecutionContext::capture()](const Task& parent) mutable {
        if (gate) {
            if (gate->claimed.exchange(true)) {
                return;
            }
            (void)gate->registration.unregister();
        }
        if (options.excludes(parent.status())) {
            (void)child.try_set_canceled(options.token);
            return;
        }
        auto run = [parent, child, fn = std::move(callback), context, token = options.token]() mutable {
            child.run_delegate(token, [&] {
                auto invoke = [&] { return std::invoke(fn, parent); };
                return context ? context->run(invoke) : invoke();
            });
        };
        if (target && (!synchronous || target != SynchronizationContext::current())) {
            target->post(std::move(run));
        } else if (queue) {
            queue->post(std::move(run));
        } else {
            task_detail::dispatch(std::move(run));
        }
    };
    if (!gate) {
        observe(std::move(observer), nullptr, post_first);
        return child.task();
    }
    // The token must still be able to complete the child when every parent
    // handle has been dropped. The registration itself contains weak links.
    gate->registration = options.token.register_core(
        [gate, original, child, token = options.token] {
            if (!gate->claimed.exchange(true)) {
                detach(original, gate.get());
                (void)child.try_set_canceled(token);
            }
        }, false);
    try {
        observe(std::move(observer), gate.get(), post_first);
    } catch (...) {
        (void)gate->registration.unregister();
        throw;
    }
    // An already canceled token invokes registration inline, before observe.
    if (gate->claimed.load()) {
        detach(original, gate.get());
    }
    return child.task();
}

template <typename T>
Task<std::vector<T>> when_all(const std::vector<Task<T>>& tasks) {
    TaskSource<std::vector<T>> output;
    if (tasks.empty()) {
        (void)output.try_set_result({});
        return output.task();
    }
    struct Join {
        explicit Join(std::size_t count) : slots(count), remaining(count) {}
        std::vector<std::shared_ptr<const typename Task<T>::Result>> slots;
        std::atomic<std::size_t> remaining;
    };
    auto join = std::make_shared<Join>(tasks.size());
    for (std::size_t i = 0; i < tasks.size(); ++i) {
        tasks[i].observe([join, i, output](const Task<T>& completed) {
            // Exactly one writer per input position. The final decrement
            // acquires every earlier publication, even for duplicate tasks.
            join->slots[i] = completed.snapshot();
            if (join->remaining.fetch_sub(1, std::memory_order_acq_rel) != 1) {
                return;
            }
            try {
                std::vector<std::exception_ptr> errors;
                const typename Task<T>::Result* canceled = nullptr;
                for (const auto& item : join->slots) {
                    if (!canceled && item->status == TaskStatus::Canceled) {
                        canceled = item.get();
                    }
                    errors.insert(errors.end(), item->errors.begin(), item->errors.end());
                }
                if (!errors.empty()) {
                    (void)output.try_set_errors(std::move(errors));
                } else if (canceled) {
                    (void)output.cancel_with(canceled->token, canceled->cancellation_cause);
                } else {
                    std::vector<T> values;
                    values.reserve(join->slots.size());
                    for (const auto& item : join->slots) {
                        values.push_back(*item->value);
                    }
                    (void)output.try_set_result(std::move(values));
                }
            } catch (...) {
                (void)output.try_set_errors({std::current_exception()});
            }
        });
    }
    return output.task();
}

template <typename T>
Task<Task<T>> when_any(const std::vector<Task<T>>& tasks) {
    if (tasks.empty()) {
        throw std::invalid_argument("when_any requires at least one task");
    }
    struct Race {
        std::atomic<bool> won{false};
        std::optional<TaskSource<Task<T>>> output{std::in_place};
        std::vector<std::weak_ptr<typename Task<T>::State>> parents;
    };
    auto race = std::make_shared<Race>();
    // Register at most once per identity. Prepare all weak cleanup handles
    // before a producer can win, including one completing during observe().
    std::unordered_set<const void*> seen;
    for (const auto& task : tasks) {
        if (seen.insert(task.state_.get()).second) {
            race->parents.emplace_back(task.state_);
        }
    }
    const auto result = race->output->task();
    for (const auto& task : tasks) {
        if (race->won.load()) {
            break;
        }
        if (!seen.erase(task.state_.get())) {
            continue;
        }
        task.observe([race](const Task<T>& winner) {
            if (!race->won.exchange(true)) {
                for (const auto& parent : race->parents) {
                    Task<T>::detach(parent, race.get());
                }
                (void)race->output->try_set_result(winner);
                race->output.reset();
            }
        }, race.get());
        if (race->won.load()) {
            // Winner cleanup may have preceded this last insertion.
            Task<T>::detach(task.state_, race.get());
            break;
        }
    }
    return result;
}

}  // namespace novaclr::threading

#endif
