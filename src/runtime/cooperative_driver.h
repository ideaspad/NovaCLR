#ifndef NOVACLR_RUNTIME_COOPERATIVE_DRIVER_H
#define NOVACLR_RUNTIME_COOPERATIVE_DRIVER_H

#include "call_driver.h"
#include "threading/completion_queue.h"
#include "threading/execution_gate.h"
#include "vm/static_state.h"

#include <optional>
#include <unordered_map>
#include <vector>

namespace novaclr::vm {
class MonitorState;
}

namespace novaclr::runtime {

// Scalar positions precede charging. Managed stops identify a charged
// operation with a verified live map, before its effects are committed.
struct SuspendedCall {
    const vm::CallStack* stack = nullptr;
    std::uint32_t method = 0;
    std::uint32_t pc = 0;
    std::uint32_t il_offset = unknown_offset;
    const ManagedStop* managed = nullptr;
};

struct Delivery {
    threading::CompletionTicket ticket{};
    threading::CompletionAction action{};
    bool canceled = false;
    std::optional<std::int32_t> result;
    std::optional<Failure> failure;
    std::uint64_t steps = 0;
    CallStatus status{};
};

class FinalizerExecutor;

// One owner executes checked i32(i32) continuations on one StaticState.
// Worker threads may deliver native values, report failures or request a
// full stop. The embedding runtime must retain each program, the scope and
// immutable roots through its Release notification. Each producer registers
// any independent roots and confirms quiescence with the queue separately.
class CooperativeDriver {
public:
    CooperativeDriver(std::uint64_t context, std::uint32_t capacity, vm::StaticState& state,
                      ManagedServices* services = nullptr, std::uint32_t extra_gate_slots = 0);

    // Owner-thread-only RAII scope for synchronous invoke_i32 / invoke_values
    // on a unified CooperativeDriver + FinalizerExecutor domain. Acquires a
    // transient ExecutionGate lease (released on exit) and installs unified
    // safepoint / managed_stop callbacks without requiring a timer claim.
    class SyncScope {
    public:
        SyncScope(CooperativeDriver& driver, bool managed);
        ~SyncScope();
        SyncScope(const SyncScope&) = delete;
        SyncScope& operator=(const SyncScope&) = delete;

        void bind(interp::Execution& execution, CallLimits& limits) noexcept;

    private:
        CooperativeDriver& driver_;
        threading::Lease lease_{};
        threading::Lease* prev_lease_ = nullptr;
        threading::RootBatch prev_roots_{};
        bool prev_managed_ = false;
        std::uint64_t prev_request_ = 0;
        bool active_ = false;
    };

    threading::CompletionTicket submit(std::uint64_t request, const CallProgram& program,
                                       std::uint64_t budget, threading::RootBatch roots = {});
    // Deadline bounds admission to one pump action. Running code is charged
    // against its instruction budget, never killed by a wall clock timeout.
    threading::PumpResult advance(threading::CompletionQueue::Deadline deadline,
                                  Delivery& output, threading::CompletionReport* final = nullptr,
                                  std::size_t capacity_bytes = 0);
    void request_close();

    // The single internal scan adapter also receives roots of suspended
    // reservations and independent producers. An idle owner has no stack.
    using Scan = void (*)(const SuspendedCall&, const threading::RootBatch*, std::size_t, void*);
    bool pause_for(std::chrono::milliseconds timeout, Scan scan, void* state);
    // With managed services installed all published spans, including
    // producer roots, must consist of gc::ObjectRef from this heap.
    bool collect_for(std::chrono::milliseconds timeout, gc::CollectionStats& result);
    // Reserve scratch on the private heap before activation. Between Begin
    // and Finish each mapped VM stop attempts a bounded marking slice.
    // A full stop (including explicit GC.Collect) preempts a pending cycle.
    // Invalid phase transitions and timeouts leave output unchanged.
    bool collect_for(std::chrono::milliseconds timeout, gc::CollectionStats& result,
                     gc::CollectionPhase phase, std::uint32_t slice_budget = 1);

    // Only internal bridges may use these endpoints. Queue submission,
    // claiming and finalization are reserved to this driver.
    threading::ExecutionGate& gate() noexcept { return gate_; }
    threading::CompletionQueue& completions() noexcept { return queue_; }

    // Read-only test/diagnostic instrumentation, on the owner immediately
    // before a valid poll. Must not mutate the stack or reenter the driver.
    using Observe = void (*)(const SuspendedCall&, void*) noexcept;
    void observe(Observe observer, void* state);

private:
    friend class FinalizerExecutor;
    struct Job {
        const CallProgram* program = nullptr;
        threading::Lease lease{};
        threading::RootBatch roots{};
    };
    void check_owner() const;
    void sync_fault();
    void check_finalizer_attachment(bool allow_attached_finalizer,
                                    bool allow_closing_detached = false) const;
    void attach_finalizer(FinalizerExecutor* executor);
    void detach_finalizer(FinalizerExecutor* executor) noexcept;
    void record_finalizer_fault(std::uint64_t request, Error error, std::uint32_t il_offset);
    void run(const threading::CompletionItem& item, Job& job, Delivery& delivery);
    static void poll(void* context, std::uint32_t method, std::uint32_t pc, std::uint32_t il);
    static void attach(void* context, const vm::CallStack* stack) noexcept;
    static void managed_stop(void* context, const ManagedStop&, gc::CollectionStats*);
    gc::CollectionStats trace(const threading::RootBatch* roots, std::size_t count,
                              gc::CollectionPhase phase = gc::CollectionPhase::Full);

    const std::thread::id owner_;
    vm::StaticState& state_;
    const vm::StaticState::RootSource static_roots_;
    ManagedServices* services_;
    std::uint32_t slice_budget_ = 1;
    threading::ExecutionGate gate_;
    threading::CompletionQueue queue_;
    std::vector<Job> jobs_;
    std::optional<threading::CompletionItem> claim_;
    SuspendedCall active_;
    threading::Lease* active_lease_ = nullptr;
    threading::RootBatch active_roots_{};
    bool active_managed_ = false;
    std::uint64_t active_request_ = 0;
    FinalizerExecutor* finalizers_ = nullptr;
    bool had_attached_finalizer_ = false;
    Observe observer_ = nullptr;
    void* observer_state_ = nullptr;
    bool running_ = false;
};

struct FinalizerLimits {
    std::uint64_t domain_id = 1;
    std::uint32_t max_tickets_per_wait = 64;
    std::uint64_t max_worker_steps = 1000000;
    bool allow_tracing = false;
};

struct FinalizerPassReport {
    std::uint64_t start_epoch = 0;
    std::uint64_t end_epoch = 0;
    std::uint64_t drained_epoch = 0;
    std::uint32_t ticket_limit = 0;
    std::uint32_t claimed = 0;
    std::uint32_t completed = 0;
    bool empty = false;
    bool capped = false;
};

struct FinalizerReport {
    FinalizerPassReport last{};
    std::uint64_t waits = 0;
    std::uint64_t self_waits = 0;
    std::uint64_t worker_steps = 0;
    std::uint64_t skipped = 0;
    std::uint64_t suppressions = 0;
    std::uint64_t renewals = 0;
    std::uint64_t worker_identity = 0;
    std::uint64_t parent_identity = 0;
    std::uint32_t canceled_queued = 0;
    std::uint32_t canceled_registered = 0;
    bool worker_wrote_statics = false;
    bool worker_wrote_heap = false;
    bool worker_started_initializer = false;
    std::uint64_t worker_handlers = 0;
    std::uint64_t worker_cleanups = 0;
    std::optional<Failure> fault;
    bool closed = false;
    bool joined = false;
};

// Explicit opt-in internal single-execution-owner finalizer executor
// (ADR-0032 / DESIGN-036 §6.1). Runs finalizer callbacks on a dedicated thread
// with distinct VM thread identity, isolated [ThreadStatic] slots, and separate
// Monitor ownership while preserving suspended waiter roots during collection.
class FinalizerExecutor final : public FinalizerRuntime {
public:
    enum class Phase { Parent, Offered, Running, Returned, Unwinding, Closed };

    FinalizerExecutor(ManagedServices& services, vm::StaticState& statics,
                      FinalizerLimits limits = {});
    // Unified constructor attaching to an existing CooperativeDriver's single
    // ExecutionGate (ADR-0032 Phase C1). Holds no idle execution lease.
    FinalizerExecutor(CooperativeDriver& coordinator, ManagedServices& services,
                      vm::StaticState& statics, FinalizerLimits limits = {});
    ~FinalizerExecutor() override;
    FinalizerExecutor(const FinalizerExecutor&) = delete;
    FinalizerExecutor& operator=(const FinalizerExecutor&) = delete;

    // Register a concrete finalizable class and its compiled Finalizer program.
    void register_finalizer(types::TypeId type, CallProgram program);
    // Register another concrete subclass sharing an already-compiled Finalize().
    void register_finalizer_alias(types::TypeId type, types::MethodId method);
    bool has_program(types::MethodId method) const noexcept;
    std::vector<types::MethodId> stale_finalizer_methods() const;
    // Replaces a compiled Finalize() program while parent is idle in Phase::Parent;
    // returns previous retained_bytes() for code-cache accounting.
    std::uint64_t replace_finalizer_program(types::MethodId method, CallProgram program);
    bool allow_tracing() const noexcept;

    // Optional parent-thread callback invoked (with mutex_ unlocked, while
    // Phase::Parent) before worker handoff if any registered finalizer program
    // became stale after delegate_targets / known_receivers grew mid-call.
    using RefreshPrograms = void (*)(void* state);
    void set_refresh_callback(RefreshPrograms callback, void* state);

    // Explicit host/test helpers operating under the active execution owner.
    gc::ObjectRef allocate_finalizable(types::TypeId type);
    gc::ObjectRef clone_finalizable(gc::ObjectRef source);
    gc::CollectionStats collect_idle();
    std::uint64_t wait_idle(std::uint64_t budget);

    // FinalizerRuntime overrides (invoked by CallDriver under opt-in services).
    bool supports_cooperative_stop() const noexcept override { return coordinator_ != nullptr; }
    types::MethodId approved_finalizer(types::TypeId type) const noexcept override;
    void suppress_finalize(gc::ObjectRef object) override;
    void reregister_finalize(gc::ObjectRef object) override;
    gc::CollectionStats collect(const ManagedStop& stop) override;
    void wait_for_pending_finalizers(const ManagedStop& stop,
                                     std::uint64_t caller_remaining,
                                     bool self_wait,
                                     std::uint64_t& debit_out) override;
    void check_active_finalizer(const gc::FinalizerWork& work) const override;

    // Optional test/diagnostic observer invoked on the worker immediately
    // before executing each claimed finalizer callback (with no mutex held).
    using WorkObserver = void (*)(void*, const gc::FinalizerWork&);
    void observe_work(WorkObserver observer, void* state);

    // Safe to call from any thread while a finalizer is in flight.
    void request_close();
    // Owner-only terminal shutdown: revokes unclaimed work without running
    // user finalizers, joins the dedicated worker thread, and seals the gate
    // in standalone mode (leaving shared-gate teardown to CooperativeDriver
    // in unified mode).
    void close();

    Phase phase() const;
    FinalizerReport report() const;
    std::optional<Failure> fault() const;

private:
    friend class CooperativeDriver;
    struct StopSnapshot {
        Phase phase = Phase::Parent;
        const ManagedStop* saved = nullptr;
        const ManagedStop* active = nullptr;
        const ManagedStop* worker = nullptr;
        gc::FinalizerWork work{};
    };
    struct ScanContext;
    static void scan_roots(const threading::RootBatch* batches, std::size_t count, void* data);
    static void worker_poll(void* context, std::uint32_t method, std::uint32_t pc, std::uint32_t il);
    static void worker_managed_stop(void* context, const ManagedStop& stop,
                                    gc::CollectionStats* result);

    void start_worker();
    StopSnapshot snapshot_stops() const;
    bool is_closing() const;
    void record_scan_fault(const Failure& failure);
    bool has_stale_program_locked() const;
    threading::Lease* active_lease_ptr() noexcept;
    threading::RootBatch active_roots_batch() const noexcept;

    void serve();
    void drain();
    void wait_impl(const ManagedStop* stop, std::uint64_t caller_remaining,
                   std::uint64_t& debit_out);
    void check_active_locked() const;
    void validate_stop(const ManagedStop& stop) const;
    void check_transfer_clean() const;
    void record_fault_locked(const Failure& failure);
    void sync_cancellations_locked() noexcept;
    const CallProgram* lookup_program_locked(const gc::FinalizerWork& work) const;
    void abort_worker(std::unique_lock<std::mutex>& lock, const Failure& failure);
    void join_worker();

    ManagedServices& services_;
    vm::ManagedHeap& managed_;
    gc::PreciseHeap& heap_;
    vm::MonitorState& locks_;
    vm::StaticState& statics_;
    const vm::StaticState::RootSource static_roots_;
    const FinalizerLimits limits_;
    const std::uint64_t parent_identity_;
    CooperativeDriver* coordinator_ = nullptr;
    std::optional<threading::ExecutionGate> owned_gate_;
    threading::ExecutionGate& gate_;
    threading::Lease owned_lease_{};

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::uint64_t worker_identity_ = 0;
    bool worker_ready_ = false;
    bool active_ = false;
    bool stopping_ = false;
    bool closing_ = false;
    bool joined_ = false;
    Phase phase_ = Phase::Parent;

    const ManagedStop* saved_stop_ = nullptr;
    const ManagedStop* active_stop_ = nullptr;
    const ManagedStop* worker_stop_ = nullptr;
    gc::FinalizerWork active_work_{};
    std::uint64_t caller_budget_ = 0;
    std::uint64_t worker_debit_ = 0;
    FinalizerPassReport pass_{};
    FinalizerReport report_{};
    std::uint32_t capped_unrun_ = 0;
    std::optional<Failure> fault_;

    std::unordered_map<types::TypeId, types::MethodId> approved_types_;
    std::unordered_map<types::MethodId, CallProgram> programs_;
    WorkObserver observer_ = nullptr;
    void* observer_state_ = nullptr;
    RefreshPrograms refresh_callback_ = nullptr;
    void* refresh_state_ = nullptr;
    std::thread worker_;
};

}  // namespace novaclr::runtime

#endif
