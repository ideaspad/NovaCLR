#include "cooperative_driver.h"

#include "bcl/net10/lifetime_services.h"
#include "interp/slot_machine.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstring>
#include <new>

namespace novaclr::runtime {
namespace {

bool allows_lifetime_finalizer_hierarchy(const types::InstantiationTable& table,
                                         types::TypeId type, bool& uses_framework,
                                         bool allow_tracing = false) {
    uses_framework = false;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto object_def = core ? scope.find_type(*core, "System", "Object") : types::Definition{};
    auto cur = table.type(type).definition;
    for (unsigned depth = 0; depth < 64u && cur.token; ++depth) {
        if (cur == object_def) {
            return true;
        }
        if (scope.is_framework(cur.image)) {
            const auto boundary = bcl::net10::classify_lifetime_boundary(scope, cur);
            if (boundary != bcl::net10::LifetimeBoundary::RuntimeLifetime &&
                !(allow_tracing && boundary == bcl::net10::LifetimeBoundary::PlatformEventTracing)) {
                return false;
            }
            uses_framework = true;
        }
        const auto& tables = scope.image(cur.image).tables();
        const auto coded = tables.column(cur.token, 3);
        if (!coded) {
            return false;
        }
        const auto tag = coded & 3u;
        if (tag == 0u || tag == 1u) {
            cur = scope.type(cur.image, (tag ? 0x01000000u : 0x02000000u) | (coded >> 2));
        } else if (tag == 2u) {
            const auto blob = tables.blob(tables.column(0x1b000000u | (coded >> 2), 0));
            if (blob.size < 3 || blob.data[0] != 0x15u || blob.data[1] != 0x12u) {
                return false;
            }
            std::uint32_t raw = 0;
            const auto b0 = blob.data[2];
            if ((b0 & 0x80u) == 0u) {
                raw = b0;
            } else if ((b0 & 0xc0u) == 0x80u && blob.size >= 4) {
                raw = (static_cast<std::uint32_t>(b0 & 0x3fu) << 8) | blob.data[3];
            } else if ((b0 & 0xe0u) == 0xc0u && blob.size >= 6) {
                raw = (static_cast<std::uint32_t>(b0 & 0x1fu) << 24) |
                      (static_cast<std::uint32_t>(blob.data[3]) << 16) |
                      (static_cast<std::uint32_t>(blob.data[4]) << 8) | blob.data[5];
            } else {
                return false;
            }
            const auto gtag = raw & 3u;
            if (gtag > 1u) {
                return false;
            }
            cur = scope.type(cur.image, (gtag ? 0x01000000u : 0x02000000u) | (raw >> 2));
        } else {
            return false;
        }
    }
    return false;
}

std::uint32_t gate_capacity(std::uint32_t count, std::uint32_t extra) {
    if (!count || count > UINT32_MAX / 2 || extra > UINT32_MAX - count * 2) {
        throw Failure{Error::BadArgument, "invalid cooperative capacity"};
    }
    // One continuation and one independently retired producer per job,
    // plus any caller-requested slots (e.g. synchronous execution alongside full timers).
    return count * 2 + extra;
}

}  // namespace

CooperativeDriver::CooperativeDriver(std::uint64_t context, std::uint32_t capacity,
                                     vm::StaticState& state, ManagedServices* services,
                                     std::uint32_t extra_gate_slots)
    : owner_(std::this_thread::get_id()), state_(state), static_roots_(state.root_source()),
      services_(services),
      gate_(context, gate_capacity(capacity, extra_gate_slots)),
      queue_(context, capacity), jobs_(capacity) {
    if (services_ && (services_->finalizers || services_->heap.has_lifetime_state())) {
        throw Failure{Error::Unsupported,
                      "CooperativeDriver cannot share ManagedServices with standalone finalizer or lifetime state"};
    }
}

CooperativeDriver::SyncScope::SyncScope(CooperativeDriver& driver, bool managed)
    : driver_(driver) {
    driver_.check_owner();
    driver_.sync_fault();
    driver_.check_finalizer_attachment(true);
    if (driver_.gate_.progress().closing || driver_.queue_.progress().closed) {
        throw Failure{Error::WrongState, "cooperative domain closing"};
    }
    if (driver_.active_lease_ != nullptr) {
        throw Failure{Error::WrongState, "cooperative execution already active"};
    }
    if (!driver_.gate_.enter_when_idle(lease_)) {
        throw Failure{Error::WrongState, "unable to acquire synchronous execution lease"};
    }
    prev_lease_ = driver_.active_lease_;
    prev_roots_ = driver_.active_roots_;
    prev_managed_ = driver_.active_managed_;
    prev_request_ = driver_.active_request_;
    driver_.active_lease_ = &lease_;
    driver_.active_roots_ = {};
    driver_.active_managed_ = managed;
    driver_.active_request_ = 0;
    driver_.running_ = true;
    active_ = true;
}

void CooperativeDriver::SyncScope::bind(interp::Execution& execution, CallLimits& limits) noexcept {
    execution.safepoint = CooperativeDriver::poll;
    execution.safepoint_context = &driver_;
    if (driver_.active_managed_) {
        limits.managed_stop = CooperativeDriver::managed_stop;
    } else {
        limits.attach_stack = CooperativeDriver::attach;
    }
    limits.stack_context = &driver_;
}

CooperativeDriver::SyncScope::~SyncScope() {
    if (!active_) {
        return;
    }
    driver_.active_ = {};
    driver_.running_ = false;
    driver_.active_lease_ = prev_lease_;
    driver_.active_roots_ = prev_roots_;
    driver_.active_managed_ = prev_managed_;
    driver_.active_request_ = prev_request_;
    try {
        driver_.gate_.leave(lease_);
    } catch (...) {
        try {
            driver_.gate_.fault();
        } catch (...) {
        }
    }
}

void CooperativeDriver::check_owner() const {
    if (owner_ != std::this_thread::get_id() || running_) {
        throw Failure{Error::WrongState, "cooperative driver requires the outer owner"};
    }
}

void CooperativeDriver::check_finalizer_attachment(bool allow_attached_finalizer,
                                                   bool allow_closing_detached) const {
    if (!services_) {
        return;
    }
    if (services_->finalizers != nullptr &&
        (!allow_attached_finalizer || services_->finalizers != finalizers_)) {
        throw Failure{Error::Unsupported,
                      "CooperativeDriver cannot combine with an unattached finalizer executor"};
    }
    if (!finalizers_ && services_->heap.has_lifetime_state()) {
        if (!(allow_closing_detached && had_attached_finalizer_)) {
            throw Failure{Error::Unsupported,
                          "CooperativeDriver cannot combine with detached lifetime state"};
        }
    }
}

void CooperativeDriver::attach_finalizer(FinalizerExecutor* executor) {
    check_owner();
    if (!executor || !services_ || finalizers_ != nullptr) {
        throw Failure{Error::WrongState, "cooperative driver cannot attach finalizer executor"};
    }
    finalizers_ = executor;
    had_attached_finalizer_ = true;
}

void CooperativeDriver::detach_finalizer(FinalizerExecutor* executor) noexcept {
    if (finalizers_ == executor) {
        finalizers_ = nullptr;
    }
}

void CooperativeDriver::record_finalizer_fault(std::uint64_t request, Error error,
                                               std::uint32_t il_offset) {
    queue_.owner_fault(request, error, il_offset);
    gate_.fault();
}

void CooperativeDriver::observe(Observe observer, void* state) {
    check_owner();
    observer_ = observer;
    observer_state_ = state;
}

void CooperativeDriver::sync_fault() {
    // The queue is the one first-cause ledger for workers and the VM. A
    // scanner may instead have aborted the gate while the owner was parked.
    if (gate_.progress().faulted) {
        queue_.owner_fault(claim_ ? claim_->continuation.request : active_request_,
                           Error::InternalError, active_.il_offset);
    }
    const auto cause = queue_.report();
    if (cause.faulted) {
        gate_.fault();
        state_.abort({cause.error, "cooperative context faulted", unknown_offset, cause.il_offset});
    }
}

threading::CompletionTicket CooperativeDriver::submit(std::uint64_t request,
                                                     const CallProgram& program,
                                                     std::uint64_t budget,
                                                     threading::RootBatch roots) {
    check_owner();
    sync_fault();
    if (gate_.progress().closing) {
        throw Failure{Error::WrongState, "cooperative admission closing"};
    }
    if (!program.belongs_to(state_)) {
        throw Failure{Error::WrongState, "foreign cooperative program"};
    }
    check_finalizer_attachment(true);
    if (program.needs_finalizers() && !finalizers_) {
        throw Failure{Error::Unsupported,
                      "CooperativeDriver cannot combine with finalizer or lifetime state"};
    }
    if (program.needs_managed() && (!services_ || !program.matches(services_->types) ||
        &services_->types != &services_->heap.instances() ||
        &services_->layouts != &services_->heap.layouts())) {
        throw Failure{Error::WrongState, "cooperative program requires matching managed services"};
    }
    if (program.entry().code.argument_count != 1 || (roots.count && !roots.data)) {
        throw Failure{Error::BadArgument, "invalid completion shape"};
    }
    const auto ticket = queue_.submit({request, request, program.entry().id, 0, 0, budget});
    threading::Lease lease;
    try {
        if (!gate_.try_reserve(roots, lease)) {
            throw Failure{Error::WrongState, "cooperative admission sealed"};
        }
    } catch (...) {
        queue_.withdraw_unpublished(ticket);
        throw;
    }
    jobs_[ticket.slot] = {&program, lease, roots};
    return ticket;
}

void CooperativeDriver::attach(void* context, const vm::CallStack* stack) noexcept {
    static_cast<CooperativeDriver*>(context)->active_ = {stack};
}

void CooperativeDriver::poll(void* context, std::uint32_t method, std::uint32_t pc,
                             std::uint32_t il) {
    auto& driver = *static_cast<CooperativeDriver*>(context);
    if (driver.active_managed_) {
        // Scalar runs inside a managed method may lack a current root map.
        // Observe faults here, but only park at a verified managed stop.
        if (driver.queue_.report().faulted || driver.gate_.progress().faulted) {
            throw Failure{Error::WrongState, "managed continuation revoked"};
        }
        return;
    }
    driver.active_ = {driver.active_.stack, method, pc, il};
    if (driver.observer_) {
        driver.observer_(driver.active_, driver.observer_state_);
    }
    // Scalar-only frames have no object roots at any PC.
    const auto result = driver.gate_.poll(*driver.active_lease_, driver.active_roots_);
    if (result != threading::PollResult::Continue || driver.queue_.report().faulted) {
        throw Failure{Error::WrongState, "cooperative continuation revoked"};
    }
}

gc::CollectionStats CooperativeDriver::trace(const threading::RootBatch* roots, std::size_t count,
                                             gc::CollectionPhase phase) {
    // Snapshot finalizer stops BEFORE acquiring ExecutionGate::Access so the
    // lock hierarchy stays a strict DAG (PausePhase::Scanning -> mutex_).
    FinalizerExecutor::StopSnapshot fin{};
    if (finalizers_) {
        fin = finalizers_->snapshot_stops();
    }
    threading::ExecutionGate::Access access(gate_);
    if (!access) {
        throw Failure{Error::InternalError, "heap access still active at full stop"};
    }
    auto& heap = services_->heap;
    auto& raw = heap.heap();
    const auto validate_stop = [&](const ManagedStop& stop) {
        if (!stop.values.belongs_to(raw) ||
            !stop.stack.at_stop(stop.method, stop.pc, stop.il_offset) ||
            (stop.temporary != gc::ObjectRef{} && !raw.alive(stop.temporary))) {
            throw Failure{Error::InternalError, "foreign stopped values"};
        }
    };
    const ManagedStop* const parent_stop = active_.managed ? active_.managed : fin.active;
    const ManagedStop* const saved_stop =
        (fin.saved && fin.saved != parent_stop) ? fin.saved : nullptr;
    const ManagedStop* const worker_stop = fin.worker;
    if (parent_stop) {
        validate_stop(*parent_stop);
    }
    if (saved_stop) {
        validate_stop(*saved_stop);
    }
    if (worker_stop) {
        if (!raw.owns_finalizer(fin.work)) {
            throw Failure{Error::InternalError, "missing active finalizer stop"};
        }
        const ManagedStop* const waiter = fin.saved ? fin.saved : parent_stop;
        if (waiter && (&worker_stop->stack == &waiter->stack ||
                       &worker_stop->exceptions == &waiter->exceptions)) {
            throw Failure{Error::InternalError, "finalizer shares suspended waiter stack"};
        }
        validate_stop(*worker_stop);
    }
    return heap.collect_from([&](auto visit) {
        const auto add = [&](std::uintptr_t address, std::uint64_t generation) {
            visit(gc::ObjectRef{address, generation});
        };
        const auto include = [&](const ManagedStop& stop) {
            stop.values.visit_roots(add);
            stop.exceptions.visit_roots(add);
            if (stop.temporary.address) {
                visit(stop.temporary);
            }
        };
        if (parent_stop) {
            include(*parent_stop);
        }
        if (saved_stop) {
            include(*saved_stop);
        }
        if (worker_stop) {
            include(*worker_stop);
        }
        static_roots_.scan(add);
        for (std::size_t i = 0; i < count; ++i) {
            const auto* batch = static_cast<const gc::ObjectRef*>(roots[i].data);
            for (std::size_t j = 0; j < roots[i].count; ++j) {
                visit(batch[j]);
            }
        }
    }, phase);
}

bool CooperativeDriver::collect_for(std::chrono::milliseconds timeout, gc::CollectionStats& result) {
    return collect_for(timeout, result, gc::CollectionPhase::Full);
}

bool CooperativeDriver::collect_for(std::chrono::milliseconds timeout, gc::CollectionStats& result,
                                    gc::CollectionPhase phase, std::uint32_t slice_budget) {
    if (!services_) {
        throw Failure{Error::WrongState, "no cooperative managed heap"};
    }
    check_finalizer_attachment(true);
    using Phase = gc::CollectionPhase;
    if ((phase != Phase::Full && phase != Phase::Begin && phase != Phase::Finish) ||
        (phase == Phase::Begin && !slice_budget)) {
        throw Failure{Error::BadArgument, "invalid marking request"};
    }
    struct Request {
        CooperativeDriver& driver;
        gc::CollectionStats& result;
        Phase phase;
        std::uint32_t budget;
        bool accepted = false;
    } request{*this, result, phase, slice_budget};
    const auto stopped = gate_.pause_for(timeout, [](const threading::RootBatch* roots,
                                                     std::size_t count, void* data) {
        auto& current = *static_cast<Request*>(data);
        // Check only after obtaining the stop. A racing explicit collection
        // may have consumed the pending cycle since the request was issued.
        const auto active = current.driver.services_->heap.heap().incremental_active();
        if ((current.phase == Phase::Begin && active) || (current.phase == Phase::Finish && !active)) {
            return;
        }
        current.result = current.driver.trace(roots, count, current.phase);
        current.driver.slice_budget_ = current.budget;
        current.accepted = true;
    }, &request);
    return stopped && request.accepted;
}

void CooperativeDriver::managed_stop(void* context, const ManagedStop& stop,
                                     gc::CollectionStats* result) {
    auto& driver = *static_cast<CooperativeDriver*>(context);
    driver.active_ = {&stop.stack, stop.method, stop.pc, stop.il_offset, &stop};
    struct Clear {
        SuspendedCall& call;
        ~Clear() { call = {}; }
    } clear{driver.active_};
    if (result) {
        if (driver.finalizers_ && driver.finalizers_->is_closing()) {
            driver.services_->heap.heap().close_finalizers();
        }
        struct Request {
            CooperativeDriver& driver;
            gc::CollectionStats& result;
        } request{driver, *result};
        try {
            driver.gate_.scan_owned(*driver.active_lease_, driver.active_roots_,
                [](const threading::RootBatch* roots, std::size_t count, void* data) {
                    auto& current = *static_cast<Request*>(data);
                    current.result = current.driver.trace(roots, count);
                }, &request);
        } catch (const Failure& failure) {
            if (driver.finalizers_) {
                driver.finalizers_->record_scan_fault(failure);
            }
            throw;
        } catch (const std::bad_alloc&) {
            if (driver.finalizers_) {
                driver.finalizers_->record_scan_fault(
                    Failure{Error::OutOfMemory, "collection scan out of memory"});
            }
            throw;
        } catch (...) {
            if (driver.finalizers_) {
                driver.finalizers_->record_scan_fault(
                    Failure{Error::InternalError, "collection scan failed"});
            }
            throw;
        }
    } else {
        if (driver.observer_) {
            driver.observer_(driver.active_, driver.observer_state_);
        }
        if (driver.gate_.poll(*driver.active_lease_, driver.active_roots_) != threading::PollResult::Continue ||
            driver.queue_.report().faulted) {
            throw Failure{Error::WrongState, "managed stop revoked"};
        }
        auto& heap = driver.services_->heap.heap();
        if (heap.incremental_active() && !heap.needs_full()) {
            // Optional work. On contention skip a slice, never wait under
            // the access lock. Finish drains all outstanding work anyway.
            threading::ExecutionGate::Access access(driver.gate_, *driver.active_lease_);
            if (access) {
                heap.mark_slice(driver.slice_budget_);
            }
        }
    }
}

void CooperativeDriver::run(const threading::CompletionItem& item, Job& job, Delivery& delivery) {
    if (item.value < INT32_MIN || item.value > INT32_MAX) {
        delivery.failure = Failure{Error::BadArgument, "completion value exceeds i32"};
        return;
    }
    const auto argument = static_cast<std::int32_t>(item.value);
    interp::Execution execution{item.continuation.budget};
    execution.safepoint = poll;
    execution.safepoint_context = this;
    CallLimits limits;
    if (job.program->needs_managed()) {
        limits.managed_stop = managed_stop;
    } else {
        limits.attach_stack = attach;
    }
    limits.stack_context = this;
    active_lease_ = &job.lease;
    active_roots_ = job.roots;
    active_managed_ = job.program->needs_managed();
    active_request_ = item.continuation.request;
    running_ = true;
    struct Reset {
        CooperativeDriver& driver;
        ~Reset() {
            driver.running_ = false;
            driver.active_ = {};
            driver.active_lease_ = nullptr;
            driver.active_roots_ = {};
            driver.active_managed_ = false;
            driver.active_request_ = 0;
        }
    } reset{*this};
    try {
        delivery.result = invoke_calls(*job.program, state_, &argument, 1, execution,
                                       limits, &delivery.status, services_);
    } catch (const Failure& failure) {
        delivery.failure = failure;
    } catch (const std::bad_alloc&) {
        delivery.failure = Failure{Error::OutOfMemory, "cooperative allocation failed"};
        delivery.status.faulted = delivery.status.started_initializer || delivery.status.wrote_statics ||
                                  delivery.status.wrote_heap || delivery.status.managed_sites;
    } catch (...) {
        delivery.failure = Failure{Error::InternalError, "unexpected cooperative failure"};
        delivery.status.faulted = true;
    }
    delivery.steps = execution.executed;
    if (finalizers_ && (finalizers_->fault().has_value() ||
                        finalizers_->phase() == FinalizerExecutor::Phase::Unwinding)) {
        delivery.status.faulted = true;
        delivery.result.reset();
        if (!delivery.failure) {
            delivery.failure = finalizers_->fault().value_or(
                Failure{Error::CallbackFailed, "finalizer executor faulted"});
        }
    }
    if (delivery.status.faulted) {
        const auto failure = delivery.failure.value_or(
            Failure{Error::InternalError, "cooperative execution faulted"});
        queue_.owner_fault(item.continuation.request, failure.code, failure.il_offset);
    }
    sync_fault();
}

threading::PumpResult CooperativeDriver::advance(threading::CompletionQueue::Deadline deadline,
                                               Delivery& output, threading::CompletionReport* final,
                                               std::size_t capacity_bytes) {
    using namespace threading;
    check_owner();
    if (std::chrono::steady_clock::now() >= deadline) {
        return PumpResult::TimedOut;
    }
    sync_fault();
    const auto queue_state = queue_.progress();
    if (queue_state.closed) {
        throw Failure{Error::WrongState, "cooperative context already closed"};
    }
    const bool closing = gate_.progress().closing;
    check_finalizer_attachment(true, closing && queue_state.live == 0);
    if (closing && !queue_state.closing) {
        queue_.request_close();
    }
    if (queue_state.live == 0 && closing) {
        if (!final || capacity_bytes < sizeof(*final)) {
            return PumpResult::NeedSpace;
        }
        if (!gate_.try_finish_close()) {
            return PumpResult::Pending;
        }
        // Once the gate retires no new scan can introduce a fault. Do not
        // expire the deadline halfway through this final commit.
        sync_fault();
        if (services_) {
            // The gate is permanently closed and the last producer is gone.
            // Keep lock roots until this point even after a quota failure.
            services_->heap.monitors().retire_domain();
        }
        CompletionItem unused{};
        return queue_.advance(CompletionQueue::Deadline::max(), unused, final, capacity_bytes);
    }
    if (!claim_) {
        CompletionItem next{};
        const auto result = queue_.advance(deadline, next);
        if (result != PumpResult::Work) {
            return result;
        }
        claim_ = next;
    }

    const auto& item = *claim_;
    auto& job = jobs_[item.ticket.slot];
    const bool release = item.action == CompletionAction::Release;
    const auto mode = release || item.canceled || queue_.report().faulted
                    ? ReturnMode::Cleanup : ReturnMode::Continue;
    // Keep the same claim across a stop. Re-queuing it could duplicate a
    // callback or allow a later producer to overtake this continuation.
    if (job.lease.serial && !gate_.try_resume(job.lease, mode)) {
        return PumpResult::Pending;
    }
    Delivery delivery;
    delivery.ticket = item.ticket;
    delivery.action = item.action;
    delivery.canceled = item.canceled;
    if (!release) {
        if (queue_.begin_resume(item.ticket) && !item.canceled) {
            run(item, job, delivery);
        } else {
            sync_fault();
        }
        const auto cause = queue_.report();
        if (cause.faulted) {
            delivery.status.faulted = true;
            delivery.result.reset();
            if (!delivery.failure) {
                delivery.failure = Failure{cause.error, "continuation revoked", unknown_offset,
                                           cause.il_offset};
            }
        }
    }
    // No managed continuation can use this registration after Resume.
    // On revocation without Resume, Release itself consumes the reservation.
    // Producer roots and buffers remain independently protected.
    if (job.lease.serial) {
        gate_.leave(job.lease);
        job = {};
    }
    queue_.finish(item);
    claim_.reset();
    output = delivery;
    return PumpResult::Work;
}

void CooperativeDriver::request_close() {
    check_owner();
    gate_.request_close();
    queue_.request_close();
}

bool CooperativeDriver::pause_for(std::chrono::milliseconds timeout, Scan scan, void* state) {
    if (!scan) {
        throw Failure{Error::BadArgument, "missing cooperative scan"};
    }
    struct Request {
        CooperativeDriver& driver;
        Scan scan;
        void* state;
    } request{*this, scan, state};
    return gate_.pause_for(timeout, [](const threading::RootBatch* roots, std::size_t count,
                                      void* data) {
        auto& current = *static_cast<Request*>(data);
        current.scan(current.driver.active_, roots, count, current.state);
    }, &request);
}

struct FinalizerExecutor::ScanContext {
    FinalizerExecutor& owner;
    const ManagedStop* active = nullptr;
    const ManagedStop* saved = nullptr;
    gc::FinalizerWork work{};
    bool is_running = false;
    gc::CollectionStats stats{};
};

FinalizerExecutor::FinalizerExecutor(ManagedServices& services, vm::StaticState& statics,
                                     FinalizerLimits limits)
    : services_(services), managed_(services.heap), heap_(services.heap.heap()),
      locks_(services.heap.monitors()), statics_(statics), static_roots_(statics.root_source()),
      limits_(limits), parent_identity_(vm::StaticState::current_owner_identity()),
      coordinator_(nullptr), owned_gate_(std::in_place, limits.domain_id, 1u),
      gate_(*owned_gate_) {
    start_worker();
}

FinalizerExecutor::FinalizerExecutor(CooperativeDriver& coordinator, ManagedServices& services,
                                     vm::StaticState& statics, FinalizerLimits limits)
    : services_(services), managed_(services.heap), heap_(services.heap.heap()),
      locks_(services.heap.monitors()), statics_(statics), static_roots_(statics.root_source()),
      limits_(limits), parent_identity_(vm::StaticState::current_owner_identity()),
      coordinator_(&coordinator), owned_gate_(std::nullopt), gate_(coordinator.gate()) {
    start_worker();
}

void FinalizerExecutor::start_worker() {
    if (!limits_.domain_id || !limits_.max_tickets_per_wait || !limits_.max_worker_steps) {
        throw Failure{Error::BadArgument, "Invalid finalizer executor limits"};
    }
    if (&services_.types != &managed_.instances() || &services_.layouts != &managed_.layouts()) {
        throw Failure{Error::WrongState, "Inconsistent managed services for finalizer executor"};
    }
    if (services_.finalizers != nullptr) {
        throw Failure{Error::WrongState, "ManagedServices already has a finalizer executor"};
    }
    if (coordinator_) {
        coordinator_->check_owner();
        if (coordinator_->services_ != &services_ || &coordinator_->state_ != &statics_ ||
            coordinator_->finalizers_ != nullptr) {
            throw Failure{Error::WrongState, "Inconsistent cooperative driver for finalizer executor"};
        }
        const auto progress = gate_.progress();
        if (progress.closing || progress.faulted || progress.closed) {
            throw Failure{Error::WrongState, "Cooperative gate cannot attach finalizer executor"};
        }
    } else if (!gate_.try_enter(owned_lease_)) {
        throw Failure{Error::WrongState, "Missing initial execution lease"};
    }
    report_.parent_identity = parent_identity_;
    services_.finalizers = this;
    if (coordinator_) {
        coordinator_->attach_finalizer(this);
    }
    try {
        worker_ = std::thread([this] { serve(); });
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait(lock, [&] { return worker_ready_ || fault_.has_value(); });
        if (fault_) {
            const auto startup_error = *fault_;
            lock.unlock();
            join_worker();
            if (coordinator_) {
                coordinator_->detach_finalizer(this);
            }
            if (services_.finalizers == this) {
                services_.finalizers = nullptr;
            }
            if (!coordinator_ && owned_lease_.serial) {
                gate_.leave(owned_lease_);
                owned_lease_ = {};
            }
            throw startup_error;
        }
        report_.worker_identity = worker_identity_;
    } catch (...) {
        if (worker_.joinable()) {
            join_worker();
        }
        if (coordinator_) {
            coordinator_->detach_finalizer(this);
        }
        if (services_.finalizers == this) {
            services_.finalizers = nullptr;
        }
        if (!coordinator_ && owned_lease_.serial) {
            try {
                gate_.request_close();
                gate_.leave(owned_lease_);
                gate_.try_finish_close();
            } catch (...) {
            }
            owned_lease_ = {};
        }
        throw;
    }
}

FinalizerExecutor::~FinalizerExecutor() {
    try {
        if (vm::StaticState::current_owner_identity() == parent_identity_) {
            close();
            return;
        }
    } catch (...) {
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        closing_ = true;
        stopping_ = true;
    }
    if (!coordinator_) {
        gate_.request_close();
    }
    cv_.notify_one();
    if (worker_.joinable()) {
        worker_.join();
    }
    if (coordinator_) {
        coordinator_->detach_finalizer(this);
    }
    if (services_.finalizers == this) {
        services_.finalizers = nullptr;
    }
}

FinalizerExecutor::StopSnapshot FinalizerExecutor::snapshot_stops() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return {phase_, saved_stop_, active_stop_, worker_stop_, active_work_};
}

bool FinalizerExecutor::is_closing() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return closing_;
}

void FinalizerExecutor::record_scan_fault(const Failure& failure) {
    std::lock_guard<std::mutex> lock(mutex_);
    record_fault_locked(failure);
    closing_ = true;
    gate_.fault();
    if (!coordinator_) {
        gate_.request_close();
    }
}

bool FinalizerExecutor::allow_tracing() const noexcept {
    return limits_.allow_tracing && services_.tracing != nullptr;
}

bool FinalizerExecutor::has_stale_program_locked() const {
    const auto& known = managed_.delegate_targets();
    const auto& functions = managed_.function_targets();
    const auto& receivers = managed_.known_receivers();
    for (const auto& entry : programs_) {
        if (!entry.second.dispatch().supports_delegates(known) ||
            !entry.second.dispatch().supports_functions(functions) ||
            !entry.second.dispatch().supports_receivers(services_.types, receivers)) {
            return true;
        }
    }
    return false;
}

threading::Lease* FinalizerExecutor::active_lease_ptr() noexcept {
    return coordinator_ ? coordinator_->active_lease_ : &owned_lease_;
}

threading::RootBatch FinalizerExecutor::active_roots_batch() const noexcept {
    return coordinator_ ? coordinator_->active_roots_ : threading::RootBatch{};
}

void FinalizerExecutor::worker_poll(void* context, std::uint32_t, std::uint32_t, std::uint32_t) {
    auto& self = *static_cast<FinalizerExecutor*>(context);
    if (self.gate_.progress().faulted ||
        (self.coordinator_ && self.coordinator_->queue_.report().faulted)) {
        throw Failure{Error::WrongState, "finalizer execution revoked"};
    }
}

void FinalizerExecutor::worker_managed_stop(void* context, const ManagedStop& stop,
                                            gc::CollectionStats* result) {
    auto& self = *static_cast<FinalizerExecutor*>(context);
    threading::Lease lease{};
    threading::RootBatch roots{};
    bool closing = false;
    {
        std::lock_guard<std::mutex> lock(self.mutex_);
        self.check_active_locked();
        self.validate_stop(stop);
        auto* active = self.active_lease_ptr();
        if (!active || !active->serial) {
            throw Failure{Error::InternalError, "missing active finalizer lease"};
        }
        lease = *active;
        roots = self.active_roots_batch();
        closing = self.closing_;
        self.worker_stop_ = &stop;
    }
    struct Clear {
        FinalizerExecutor& self;
        ~Clear() {
            std::lock_guard<std::mutex> lock(self.mutex_);
            self.worker_stop_ = nullptr;
        }
    } clear{self};
    if (result) {
        if (closing) {
            self.heap_.close_finalizers();
        }
        struct Request {
            CooperativeDriver& driver;
            gc::CollectionStats& result;
        } request{*self.coordinator_, *result};
        try {
            self.gate_.scan_owned(lease, roots,
                [](const threading::RootBatch* batches, std::size_t count, void* data) {
                    auto& current = *static_cast<Request*>(data);
                    current.result = current.driver.trace(batches, count);
                }, &request);
        } catch (const Failure& failure) {
            self.record_scan_fault(failure);
            throw;
        } catch (const std::bad_alloc&) {
            self.record_scan_fault(Failure{Error::OutOfMemory, "finalizer scan out of memory"});
            throw;
        } catch (...) {
            self.record_scan_fault(Failure{Error::InternalError, "finalizer scan failed"});
            throw;
        }
    } else {
        const auto poll_result = self.gate_.poll(lease, roots);
        if (poll_result != threading::PollResult::Continue ||
            (self.coordinator_ && self.coordinator_->queue_.report().faulted)) {
            throw Failure{Error::WrongState, "finalizer stop revoked"};
        }
        auto& raw = self.heap_;
        if (raw.incremental_active() && !raw.needs_full()) {
            threading::ExecutionGate::Access access(self.gate_, lease);
            if (access) {
                raw.mark_slice(self.coordinator_->slice_budget_);
            }
        }
    }
}

void FinalizerExecutor::join_worker() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    cv_.notify_one();
    if (worker_.joinable()) {
        worker_.join();
    }
    std::lock_guard<std::mutex> lock(mutex_);
    joined_ = true;
    report_.joined = true;
}

void FinalizerExecutor::record_fault_locked(const Failure& failure) {
    if (!fault_) {
        fault_ = failure;
        report_.fault = failure;
    }
}

void FinalizerExecutor::sync_cancellations_locked() noexcept {
    const auto canceled = heap_.canceled_finalizers();
    report_.canceled_queued = canceled.queued + capped_unrun_;
    report_.canceled_registered = canceled.registered;
}

void FinalizerExecutor::abort_worker(std::unique_lock<std::mutex>& lock, const Failure& failure) {
    record_fault_locked(failure);
    closing_ = true;
    gate_.fault();
    if (!coordinator_) {
        gate_.request_close();
    }
    if (phase_ == Phase::Returned) {
        active_ = false;
        cv_.notify_one();
        return;
    }
    if (phase_ == Phase::Offered) {
        if (auto* active = active_lease_ptr(); active && active->serial) {
            const auto lease = *active;
            lock.unlock();
            const bool resumed = gate_.resume_when_idle(lease, threading::ReturnMode::Cleanup);
            lock.lock();
            if (resumed && phase_ == Phase::Offered) {
                statics_.resume_owner(worker_identity_, true);
                phase_ = Phase::Running;
            }
        }
    }
    if (phase_ == Phase::Running) {
        if (heap_.owns_finalizer(active_work_)) {
            heap_.complete_finalizer(active_work_, false);
            ++pass_.completed;
        }
        active_work_ = {};
        heap_.close_finalizers();
        sync_cancellations_locked();
        statics_.abort(*fault_);
        pass_.end_epoch = heap_.collection_epoch();
        pass_.drained_epoch = heap_.finalizer_drain_epoch();
        report_.last = pass_;
        if (auto* active = active_lease_ptr(); active && active->serial) {
            *active = gate_.block(*active, active_roots_batch());
        }
        statics_.suspend_owner();
        phase_ = Phase::Returned;
    }
    active_ = false;
    cv_.notify_one();
}

void FinalizerExecutor::serve() {
    try {
        std::unique_lock<std::mutex> lock(mutex_);
        const auto id = vm::StaticState::current_owner_identity();
        if (!id || id == parent_identity_) {
            record_fault_locked(Failure{Error::InternalError, "Finalizer worker lacks distinct thread identity"});
            cv_.notify_one();
            return;
        }
        worker_identity_ = id;
        worker_ready_ = true;
        cv_.notify_one();
        for (;;) {
            cv_.wait(lock, [&] { return active_ || stopping_; });
            if (stopping_) {
                return;
            }
            lock.unlock();
            drain();
            lock.lock();
        }
    } catch (const Failure& failure) {
        std::unique_lock<std::mutex> lock(mutex_);
        abort_worker(lock, failure);
    } catch (...) {
        std::unique_lock<std::mutex> lock(mutex_);
        abort_worker(lock, Failure{Error::InternalError, "Finalizer worker rendezvous failed"});
    }
}

const CallProgram* FinalizerExecutor::lookup_program_locked(const gc::FinalizerWork& work) const {
    const auto found = programs_.find(work.method);
    if (found == programs_.end()) {
        return nullptr;
    }
    return &found->second;
}

void FinalizerExecutor::drain() {
    std::uint64_t available = 0;
    threading::Lease resume_lease{};
    bool want_cleanup = false;
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (phase_ != Phase::Offered) {
            abort_worker(lock, Failure{Error::WrongState, "Finalizer worker activated outside Offered phase"});
            return;
        }
        auto* active = active_lease_ptr();
        if (!active || !active->serial) {
            abort_worker(lock, Failure{Error::WrongState, "Missing suspended finalizer lease"});
            return;
        }
        resume_lease = *active;
        want_cleanup = closing_ || fault_.has_value();
        available = caller_budget_;
    }

    // Unlock mutex_ across blocking gate_.resume_when_idle to keep the lock DAG cycle-free.
    bool resumed = gate_.resume_when_idle(
        resume_lease, want_cleanup ? threading::ReturnMode::Cleanup : threading::ReturnMode::Continue);
    if (!resumed && !want_cleanup) {
        want_cleanup = true;
        resumed = gate_.resume_when_idle(resume_lease, threading::ReturnMode::Cleanup);
    }
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (!resumed) {
            abort_worker(lock, Failure{Error::WrongState, "Missing suspended finalizer lease"});
            return;
        }
        if (want_cleanup) {
            closing_ = true;
        }
        statics_.resume_owner(worker_identity_, true);
        phase_ = Phase::Running;
    }

    for (;;) {
        gc::FinalizerWork work{};
        const CallProgram* program = nullptr;
        std::uint64_t grant = 0;
        WorkObserver observer = nullptr;
        void* observer_state = nullptr;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (closing_) {
                heap_.close_finalizers();
                break;
            }
            bool taken = false;
            try {
                taken = heap_.take_finalizer(work);
            } catch (const Failure& failure) {
                record_fault_locked(failure);
                break;
            }
            if (!taken) {
                pass_.empty = true;
                break;
            }
            if (pass_.claimed == pass_.ticket_limit) {
                pass_.capped = true;
                ++capped_unrun_;
                heap_.complete_finalizer(work, false);
                sync_cancellations_locked();
                record_fault_locked(Failure{Error::LimitExceeded, "Finalizer ticket budget exhausted"});
                break;
            }
            ++pass_.claimed;
            active_work_ = work;
            program = lookup_program_locked(work);
            const auto balance = report_.worker_steps <= limits_.max_worker_steps
                ? limits_.max_worker_steps - report_.worker_steps : 0;
            grant = available < balance ? available : balance;
            observer = observer_;
            observer_state = observer_state_;
        }

        if (observer) {
            observer(observer_state, work);
        }

        std::optional<Failure> error;
        interp::Execution worker_exec{grant};
        if (coordinator_) {
            worker_exec.safepoint = worker_poll;
            worker_exec.safepoint_context = this;
        }
        CallStatus worker_status{};
        bool skipped = false;
        if (!program) {
            error = Failure{Error::StaleHandle, "No registered finalizer program for ticket"};
        } else if (!program->dispatch().supports_delegates(managed_.delegate_targets()) ||
                   !program->dispatch().supports_functions(managed_.function_targets()) ||
                   !program->dispatch().supports_receivers(services_.types, managed_.known_receivers())) {
            error = Failure{Error::Unsupported,
                            "Finalizer dispatch target set changed during finalization"};
        } else {
            try {
                if (managed_.skip_failed_initializer(work, statics_)) {
                    skipped = true;
                } else {
                    CallLimits limits{};
                    limits.finalizer_work = &work;
                    if (coordinator_) {
                        limits.managed_stop = worker_managed_stop;
                        limits.stack_context = this;
                    }
                    invoke_finalizer(*program, statics_, work.object, worker_exec,
                                     limits, &worker_status, &services_);
                    // WeakReference<T>::Finalize (0x06002b2b) has a 10-byte empty IL body
                    // in CoreLib 10.0.14; release its non-COM _taggedHandle natively.
                    const auto obj_type = managed_.type_id(work.object);
                    if (bcl::net10::is_weak_reference_generic(services_.types, obj_type)) {
                        const auto fields = services_.types.instance_fields(obj_type);
                        if (fields.size() != 1) {
                            throw Failure{Error::InternalError,
                                          "Unexpected WeakReference<T> field layout"};
                        }
                        const auto field = fields.front();
                        const auto offset = services_.layouts.finalizable_field_offset(field);
                        const auto width = services_.layouts.storage(
                            services_.types.field(field).value).size_bytes();
                        const auto raw = heap_.data(work.object);
                        if ((width != sizeof(std::uint32_t) && width != sizeof(std::uint64_t)) ||
                            offset > raw.size || raw.size - offset < width) {
                            throw Failure{Error::InternalError,
                                          "WeakReference<T> handle field out of bounds"};
                        }
                        std::uint64_t tagged = 0;
                        if (width == sizeof(std::uint32_t)) {
                            std::uint32_t tagged32 = 0;
                            std::memcpy(&tagged32, raw.data + offset, sizeof(tagged32));
                            tagged = tagged32;
                        } else {
                            std::memcpy(&tagged, raw.data + offset, sizeof(tagged));
                        }
                        if (tagged != 0) {
                            const std::uint64_t zero = 0;
                            heap_.write_bytes(work.object, offset, &zero, width);
                            worker_status.wrote_heap = true;
                            if ((tagged & UINT64_C(2)) != 0) {
                                throw Failure{Error::Unsupported,
                                              "COM-tagged WeakReference<T> handle is not supported"};
                            }
                            if (const auto handle = tagged & ~UINT64_C(3); handle != 0) {
                                managed_.free_gc_handle(handle);
                            }
                        }
                    }
                }
            } catch (const Failure& failure) {
                error = failure;
            } catch (const std::bad_alloc&) {
                error = Failure{Error::OutOfMemory, "Finalizer memory exhausted"};
            } catch (...) {
                error = Failure{Error::InternalError, "Unexpected finalizer failure"};
            }
        }
        if (!error) {
            if (statics_.has_active_initializer()) {
                error = Failure{Error::InternalError, "Finalizer left an active type initializer"};
            } else if (!locks_.empty()) {
                error = Failure{Error::Unsupported, "Finalizer returned while holding a monitor"};
            }
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (skipped) {
                ++report_.skipped;
            }
            available -= worker_exec.executed;
            worker_debit_ += worker_exec.executed;
            report_.worker_steps += worker_exec.executed;
            report_.worker_wrote_statics |= worker_status.wrote_statics;
            report_.worker_wrote_heap |= worker_status.wrote_heap;
            report_.worker_started_initializer |= worker_status.started_initializer;
            report_.worker_handlers += worker_status.handlers;
            report_.worker_cleanups += worker_status.cleanups;

            // Commit this receipt and release its working root before taking
            // the next item (DESIGN-036 §6.1).
            if (closing_) {
                heap_.close_finalizers();
            }
            heap_.complete_finalizer(work, !error && !fault_);
            ++pass_.completed;
            active_work_ = {};
            if (error || fault_ || closing_) {
                if (error) {
                    record_fault_locked(*error);
                }
                break;
            }
        }
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (fault_) {
        statics_.abort(*fault_);
        closing_ = true;
        gate_.fault();
        if (!coordinator_) {
            gate_.request_close();
        }
    }
    if (closing_) {
        heap_.close_finalizers();
        sync_cancellations_locked();
    }
    pass_.end_epoch = heap_.collection_epoch();
    pass_.drained_epoch = heap_.finalizer_drain_epoch();
    report_.last = pass_;
    auto* active = active_lease_ptr();
    if (!active || !active->serial) {
        throw Failure{Error::InternalError, "Missing active finalizer lease on return"};
    }
    *active = gate_.block(*active, active_roots_batch());
    statics_.suspend_owner();
    phase_ = Phase::Returned;
    active_ = false;
    cv_.notify_one();
}

void FinalizerExecutor::register_finalizer(types::TypeId type, CallProgram program) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (phase_ != Phase::Parent || closing_ || fault_ ||
        vm::StaticState::current_owner_identity() != parent_identity_) {
        throw Failure{Error::WrongState, "Finalizer registration requires idle parent owner"};
    }
    if (program.purpose() != CallProgram::Purpose::Finalizer ||
        !program.belongs_to(statics_) || !program.matches(services_.types)) {
        throw Failure{Error::WrongState, "Invalid finalizer program for this domain"};
    }
    const bool tracing = allow_tracing();
    if (program.needs_tracing() && !tracing) {
        throw Failure{Error::Unsupported, "Finalizer program requires platform event tracing"};
    }
    bool uses_framework = false;
    if (!allows_lifetime_finalizer_hierarchy(services_.types, type, uses_framework, tracing)) {
        throw Failure{Error::Unsupported, "Unauthorized framework finalizer hierarchy"};
    }
    const auto method = managed_.finalizer_method(type, uses_framework);
    if (!method || program.entry().id != method) {
        throw Failure{Error::Unsupported, "Finalizer program does not match closed Finalize override"};
    }
    const auto existing = approved_types_.find(type);
    if (existing != approved_types_.end()) {
        if (existing->second != method) {
            throw Failure{Error::InternalError, "Conflicting finalizer registration"};
        }
        return;
    }
    programs_.try_emplace(method, std::move(program));
    approved_types_.emplace(type, method);
}

void FinalizerExecutor::register_finalizer_alias(types::TypeId type, types::MethodId method) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (phase_ != Phase::Parent || closing_ || fault_ ||
        vm::StaticState::current_owner_identity() != parent_identity_) {
        throw Failure{Error::WrongState, "Finalizer registration requires idle parent owner"};
    }
    if (!method || programs_.find(method) == programs_.end()) {
        throw Failure{Error::WrongState, "Finalizer alias requires an already-registered program"};
    }
    bool uses_framework = false;
    if (!allows_lifetime_finalizer_hierarchy(services_.types, type, uses_framework, allow_tracing())) {
        throw Failure{Error::Unsupported, "Unauthorized framework finalizer hierarchy"};
    }
    if (managed_.finalizer_method(type, uses_framework) != method) {
        throw Failure{Error::Unsupported, "Finalizer alias does not match closed Finalize override"};
    }
    const auto existing = approved_types_.find(type);
    if (existing != approved_types_.end()) {
        if (existing->second != method) {
            throw Failure{Error::InternalError, "Conflicting finalizer registration"};
        }
        return;
    }
    approved_types_.emplace(type, method);
}

bool FinalizerExecutor::has_program(types::MethodId method) const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return programs_.find(method) != programs_.end();
}

std::vector<types::MethodId> FinalizerExecutor::stale_finalizer_methods() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<types::MethodId> stale;
    const auto& known = managed_.delegate_targets();
    const auto& functions = managed_.function_targets();
    const auto& receivers = managed_.known_receivers();
    for (const auto& entry : programs_) {
        if (!entry.second.dispatch().supports_delegates(known) ||
            !entry.second.dispatch().supports_functions(functions) ||
            !entry.second.dispatch().supports_receivers(services_.types, receivers)) {
            stale.push_back(entry.first);
        }
    }
    return stale;
}

std::uint64_t FinalizerExecutor::replace_finalizer_program(types::MethodId method,
                                                           CallProgram program) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (phase_ != Phase::Parent || closing_ || fault_ ||
        vm::StaticState::current_owner_identity() != parent_identity_) {
        throw Failure{Error::WrongState, "Finalizer program replacement requires idle parent owner"};
    }
    if (program.purpose() != CallProgram::Purpose::Finalizer ||
        !program.belongs_to(statics_) || !program.matches(services_.types) ||
        program.entry().id != method) {
        throw Failure{Error::WrongState, "Invalid replacement finalizer program"};
    }
    if (program.needs_tracing() && !allow_tracing()) {
        throw Failure{Error::Unsupported, "Finalizer program requires platform event tracing"};
    }
    const auto it = programs_.find(method);
    if (it == programs_.end()) {
        throw Failure{Error::WrongState, "Cannot replace unregistered finalizer program"};
    }
    const auto previous_bytes = retained_bytes(it->second);
    it->second = std::move(program);
    return previous_bytes;
}

void FinalizerExecutor::set_refresh_callback(RefreshPrograms callback, void* state) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (phase_ != Phase::Parent || vm::StaticState::current_owner_identity() != parent_identity_) {
        throw Failure{Error::WrongState, "Refresh callback must be configured by idle parent"};
    }
    refresh_callback_ = callback;
    refresh_state_ = state;
}

types::MethodId FinalizerExecutor::approved_finalizer(types::TypeId type) const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = approved_types_.find(type);
    return found == approved_types_.end() ? 0 : found->second;
}

void FinalizerExecutor::check_active_locked() const {
    const auto id = vm::StaticState::current_owner_identity();
    if ((phase_ != Phase::Parent || id != parent_identity_) &&
        (phase_ != Phase::Running || id != worker_identity_)) {
        throw Failure{Error::WrongState, "Caller does not hold active execution ownership"};
    }
}

void FinalizerExecutor::validate_stop(const ManagedStop& stop) const {
    if (!stop.values.belongs_to(heap_) ||
        !stop.stack.at_stop(stop.method, stop.pc, stop.il_offset) ||
        (stop.temporary != gc::ObjectRef{} && !heap_.alive(stop.temporary))) {
        throw Failure{Error::InternalError, "Foreign or stale managed stop"};
    }
}

void FinalizerExecutor::check_transfer_clean() const {
    if (statics_.has_active_initializer()) {
        throw Failure{Error::Unsupported, "Active type initializer cannot be suspended across finalization"};
    }
    if (!locks_.empty()) {
        throw Failure{Error::Unsupported, "Cannot wait for finalizers while holding a monitor"};
    }
}

gc::ObjectRef FinalizerExecutor::allocate_finalizable(types::TypeId type) {
    types::MethodId method = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        check_active_locked();
        if (closing_ || fault_) {
            throw Failure{Error::WrongState, "finalization service closed"};
        }
        const auto found = approved_types_.find(type);
        if (found == approved_types_.end()) {
            throw Failure{Error::Unsupported, "Unregistered finalizable type"};
        }
        method = found->second;
    }
    bool uses_framework = false;
    if (!allows_lifetime_finalizer_hierarchy(services_.types, type, uses_framework, allow_tracing())) {
        throw Failure{Error::Unsupported, "Unauthorized framework finalizer hierarchy"};
    }
    return managed_.allocate_finalizable(type, method, uses_framework);
}

gc::ObjectRef FinalizerExecutor::clone_finalizable(gc::ObjectRef source) {
    types::MethodId method = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        check_active_locked();
        if (closing_ || fault_) {
            throw Failure{Error::WrongState, "finalization service closed"};
        }
        const auto type = managed_.type_id(source);
        const auto found = approved_types_.find(type);
        if (found == approved_types_.end()) {
            throw Failure{Error::Unsupported, "Unregistered finalizable clone type"};
        }
        method = found->second;
    }
    return managed_.clone_finalizable(source, method);
}

void FinalizerExecutor::suppress_finalize(gc::ObjectRef object) {
    std::lock_guard<std::mutex> lock(mutex_);
    check_active_locked();
    if (closing_ || fault_) {
        throw Failure{Error::WrongState, "finalization service closed"};
    }
    heap_.suppress_finalize(object);
    ++report_.suppressions;
}

void FinalizerExecutor::reregister_finalize(gc::ObjectRef object) {
    std::lock_guard<std::mutex> lock(mutex_);
    check_active_locked();
    if (closing_ || fault_) {
        throw Failure{Error::WrongState, "finalization service closed"};
    }
    heap_.reregister_finalize(object);
    ++report_.renewals;
}

void FinalizerExecutor::check_active_finalizer(const gc::FinalizerWork& work) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (phase_ != Phase::Running || vm::StaticState::current_owner_identity() != worker_identity_ ||
        !heap_.owns_finalizer(work) || work.ticket != active_work_.ticket ||
        work.object != active_work_.object || work.method != active_work_.method) {
        throw Failure{Error::StaleHandle, "Finalizer invocation does not match active ticket"};
    }
}

void FinalizerExecutor::scan_roots(const threading::RootBatch* batches, std::size_t count, void* data) {
    auto& state = *static_cast<ScanContext*>(data);
    auto& owner = state.owner;
    threading::ExecutionGate::Access access(owner.gate_);
    if (!access || count != 1 || batches[0].count != 0) {
        throw Failure{Error::InternalError, "Incomplete stop publication"};
    }
    const auto* active = state.active;
    if (active) {
        owner.validate_stop(*active);
    }
    if (state.is_running) {
        if (!active || !owner.heap_.owns_finalizer(state.work)) {
            throw Failure{Error::InternalError, "Missing active finalizer stop"};
        }
        if (state.saved) {
            if (&active->stack == &state.saved->stack || &active->exceptions == &state.saved->exceptions) {
                throw Failure{Error::InternalError, "Finalizer shares suspended waiter stack"};
            }
            owner.validate_stop(*state.saved);
        }
    }
    state.stats = owner.managed_.collect_from([&](auto visit) {
        const auto add = [&](std::uintptr_t address, std::uint64_t generation) {
            visit(gc::ObjectRef{address, generation});
        };
        const auto include = [&](const ManagedStop& frame) {
            frame.values.visit_roots(add);
            frame.exceptions.visit_roots(add);
            if (frame.temporary.address) {
                visit(frame.temporary);
            }
        };
        if (active) {
            include(*active);
        }
        if (state.is_running && state.saved) {
            include(*state.saved);
        }
        owner.static_roots_.scan(add);
    }, gc::CollectionPhase::Full);
}

gc::CollectionStats FinalizerExecutor::collect(const ManagedStop& stop) {
    threading::Lease lease{};
    threading::RootBatch roots{};
    bool closing = false;
    bool running = false;
    ScanContext scan_state{*this};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        check_active_locked();
        validate_stop(stop);
        auto* active = active_lease_ptr();
        if (!active || !active->serial) {
            throw Failure{Error::WrongState, "Missing active execution lease for collection"};
        }
        lease = *active;
        roots = active_roots_batch();
        closing = closing_;
        running = (phase_ == Phase::Running);
        if (running) {
            worker_stop_ = &stop;
        } else {
            active_stop_ = &stop;
        }
        scan_state.active = &stop;
        scan_state.is_running = running;
        scan_state.saved = saved_stop_;
        scan_state.work = active_work_;
    }
    struct Clear {
        FinalizerExecutor& self;
        bool running;
        ~Clear() {
            std::lock_guard<std::mutex> lock(self.mutex_);
            if (running) {
                self.worker_stop_ = nullptr;
            } else {
                self.active_stop_ = nullptr;
            }
        }
    } clear{*this, running};
    if (closing) {
        heap_.close_finalizers();
    }
    if (coordinator_) {
        gc::CollectionStats stats{};
        struct Request {
            CooperativeDriver& driver;
            gc::CollectionStats& result;
        } request{*coordinator_, stats};
        try {
            gate_.scan_owned(lease, roots,
                [](const threading::RootBatch* batches, std::size_t count, void* data) {
                    auto& current = *static_cast<Request*>(data);
                    current.result = current.driver.trace(batches, count);
                }, &request);
        } catch (const Failure& failure) {
            record_scan_fault(failure);
            throw;
        } catch (const std::bad_alloc&) {
            record_scan_fault(Failure{Error::OutOfMemory, "collection scan out of memory"});
            throw;
        } catch (...) {
            record_scan_fault(Failure{Error::InternalError, "collection scan failed"});
            throw;
        }
        return stats;
    }
    try {
        gate_.scan_owned(lease, {nullptr, 0}, scan_roots, &scan_state);
    } catch (const Failure& failure) {
        record_scan_fault(failure);
        throw;
    }
    return scan_state.stats;
}

gc::CollectionStats FinalizerExecutor::collect_idle() {
    if (coordinator_) {
        bool closing = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (phase_ != Phase::Parent ||
                vm::StaticState::current_owner_identity() != parent_identity_) {
                throw Failure{Error::WrongState, "Idle collection requires active parent owner"};
            }
            closing = closing_;
        }
        CooperativeDriver::SyncScope scope(*coordinator_, false);
        if (closing) {
            heap_.close_finalizers();
        }
        gc::CollectionStats stats{};
        struct Request {
            CooperativeDriver& driver;
            gc::CollectionStats& result;
        } request{*coordinator_, stats};
        try {
            gate_.scan_owned(*coordinator_->active_lease_, {},
                [](const threading::RootBatch* batches, std::size_t count, void* data) {
                    auto& current = *static_cast<Request*>(data);
                    current.result = current.driver.trace(batches, count);
                }, &request);
        } catch (const Failure& failure) {
            record_scan_fault(failure);
            throw;
        } catch (const std::bad_alloc&) {
            record_scan_fault(Failure{Error::OutOfMemory, "collection scan out of memory"});
            throw;
        } catch (...) {
            record_scan_fault(Failure{Error::InternalError, "collection scan failed"});
            throw;
        }
        return stats;
    }
    threading::Lease lease{};
    ScanContext scan_state{*this};
    bool closing = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (phase_ != Phase::Parent || vm::StaticState::current_owner_identity() != parent_identity_) {
            throw Failure{Error::WrongState, "Idle collection requires active parent owner"};
        }
        lease = owned_lease_;
        closing = closing_;
    }
    if (closing) {
        heap_.close_finalizers();
    }
    try {
        gate_.scan_owned(lease, {nullptr, 0}, scan_roots, &scan_state);
    } catch (const Failure& failure) {
        record_scan_fault(failure);
        throw;
    }
    return scan_state.stats;
}

void FinalizerExecutor::wait_impl(const ManagedStop* stop, std::uint64_t caller_remaining,
                                  std::uint64_t& debit_out) {
    debit_out = 0;
    // Layer 2 dispatch freshness: check while idle in Phase::Parent and invoke
    // refresh_callback_ with mutex_ UNLOCKED so replace_finalizer_program cannot deadlock.
    RefreshPrograms refresh = nullptr;
    void* refresh_state = nullptr;
    const std::uint64_t request_id = coordinator_ ? coordinator_->active_request_ : 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (closing_ || fault_ || phase_ != Phase::Parent ||
            vm::StaticState::current_owner_identity() != parent_identity_ || !worker_ready_ || active_) {
            throw Failure{Error::WrongState, "Finalizer wait requires an active parent domain"};
        }
        if (refresh_callback_ && has_stale_program_locked()) {
            refresh = refresh_callback_;
            refresh_state = refresh_state_;
        }
    }
    if (refresh) {
        try {
            refresh(refresh_state);
        } catch (const Failure& failure) {
            const auto il = stop ? stop->il_offset : unknown_offset;
            const auto report_il = failure.il_offset != unknown_offset ? failure.il_offset : il;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                record_fault_locked(failure);
                closing_ = true;
                gate_.fault();
                if (!coordinator_) {
                    gate_.request_close();
                }
                heap_.close_finalizers();
                sync_cancellations_locked();
                statics_.abort(*fault_);
                phase_ = Phase::Unwinding;
            }
            if (coordinator_) {
                const auto mapped = (failure.code == Error::LimitExceeded ||
                                     failure.code == Error::OutOfMemory)
                    ? failure.code : Error::CallbackFailed;
                coordinator_->record_finalizer_fault(request_id, mapped, report_il);
            }
            throw;
        }
    }

    threading::Lease resume_lease{};
    bool want_cleanup = false;
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (closing_ || fault_ || phase_ != Phase::Parent ||
            vm::StaticState::current_owner_identity() != parent_identity_ || !worker_ready_ || active_) {
            throw Failure{Error::WrongState, "Finalizer wait requires an active parent domain"};
        }
        auto* active = active_lease_ptr();
        if (!active || !active->serial) {
            throw Failure{Error::WrongState, "Missing active execution lease for finalizer wait"};
        }
        if (stop) {
            if (stop->il_offset == unknown_offset) {
                throw Failure{Error::BadArgument, "Missing resumable stop offset"};
            }
            validate_stop(*stop);
        }
        check_transfer_clean();
        if (heap_.finalizer_running()) {
            throw Failure{Error::WrongState, "Finalization already running"};
        }
        if (active->serial >= UINT64_MAX - 1) {
            throw Failure{Error::LimitExceeded, "Execution gate receipt serial exhausted"};
        }

        const auto start_epoch = heap_.collection_epoch();
        pass_ = {start_epoch, start_epoch, heap_.finalizer_drain_epoch(), limits_.max_tickets_per_wait};
        saved_stop_ = stop;
        caller_budget_ = caller_remaining;
        worker_debit_ = 0;
        ++report_.waits;
        *active = gate_.block(*active, active_roots_batch());
        statics_.suspend_owner();
        phase_ = Phase::Offered;
        active_ = true;
        cv_.notify_one();
        cv_.wait(lock, [&] { return !active_; });

        if (phase_ != Phase::Returned) {
            throw Failure{Error::InternalError, "Finalizer worker returned in unexpected phase"};
        }
        resume_lease = *active;
        want_cleanup = closing_ || fault_.has_value() || gate_.progress().faulted;
    }

    // Unlock mutex_ across blocking gate_.resume_when_idle to keep the lock DAG cycle-free.
    bool resumed = gate_.resume_when_idle(
        resume_lease, want_cleanup ? threading::ReturnMode::Cleanup : threading::ReturnMode::Continue);
    if (!resumed && !want_cleanup) {
        want_cleanup = true;
        resumed = gate_.resume_when_idle(resume_lease, threading::ReturnMode::Cleanup);
    }
    if (!resumed) {
        throw Failure{Error::InternalError, "Unable to resume parent lease after finalization"};
    }

    bool was_closing = false;
    std::optional<Failure> saved_fault;
    FinalizerPassReport finished{};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        statics_.resume_owner(parent_identity_, true);
        debit_out = worker_debit_;
        if (want_cleanup) {
            closing_ = true;
        }
        was_closing = closing_;
        saved_fault = fault_;
        finished = pass_;
        saved_stop_ = nullptr;
        worker_debit_ = 0;
        phase_ = (was_closing || saved_fault) ? Phase::Unwinding : Phase::Parent;
    }

    if (was_closing || saved_fault) {
        const auto il = stop ? stop->il_offset : unknown_offset;
        const auto report_il = (saved_fault && saved_fault->il_offset != unknown_offset)
            ? saved_fault->il_offset : il;
        const auto mapped = (saved_fault && (saved_fault->code == Error::LimitExceeded ||
                                             saved_fault->code == Error::OutOfMemory))
            ? saved_fault->code : Error::CallbackFailed;
        if (coordinator_ && (saved_fault || gate_.progress().faulted)) {
            coordinator_->record_finalizer_fault(request_id, mapped, report_il);
        }
        if (saved_fault && saved_fault->code == Error::LimitExceeded) {
            throw Failure{Error::LimitExceeded, saved_fault->reason, unknown_offset, il};
        }
        if (saved_fault && saved_fault->code == Error::OutOfMemory) {
            throw Failure{Error::OutOfMemory, saved_fault->reason, unknown_offset, il};
        }
        throw Failure{Error::CallbackFailed,
                      saved_fault ? "Finalizer failed and sealed domain"
                                  : "Finalization domain closed during wait",
                      unknown_offset, il};
    }
    if (!finished.empty || finished.claimed != finished.completed ||
        !heap_.finalizers_drained(finished.start_epoch)) {
        throw Failure{Error::InternalError, "Incomplete finalization drain receipt"};
    }
}

void FinalizerExecutor::wait_for_pending_finalizers(const ManagedStop& stop,
                                                    std::uint64_t caller_remaining,
                                                    bool self_wait,
                                                    std::uint64_t& debit_out) {
    debit_out = 0;
    if (self_wait) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (phase_ != Phase::Running || vm::StaticState::current_owner_identity() != worker_identity_ ||
            !heap_.owns_finalizer(active_work_)) {
            throw Failure{Error::WrongState, "Self-wait requires the active finalizer worker"};
        }
        if (saved_stop_ && (&stop.stack == &saved_stop_->stack ||
                            &stop.exceptions == &saved_stop_->exceptions)) {
            throw Failure{Error::InternalError, "Finalizer self-wait shares parent stack"};
        }
        validate_stop(stop);
        ++report_.self_waits;
        return;
    }
    wait_impl(&stop, caller_remaining, debit_out);
}

std::uint64_t FinalizerExecutor::wait_idle(std::uint64_t budget) {
    std::uint64_t debit = 0;
    if (coordinator_) {
        CooperativeDriver::SyncScope scope(*coordinator_, false);
        wait_impl(nullptr, budget, debit);
        return debit;
    }
    wait_impl(nullptr, budget, debit);
    return debit;
}

void FinalizerExecutor::observe_work(WorkObserver observer, void* state) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (phase_ != Phase::Parent || vm::StaticState::current_owner_identity() != parent_identity_) {
        throw Failure{Error::WrongState, "Observer must be configured by idle parent"};
    }
    observer_ = observer;
    observer_state_ = state;
}

void FinalizerExecutor::request_close() {
    std::lock_guard<std::mutex> lock(mutex_);
    closing_ = true;
    if (!coordinator_) {
        gate_.request_close();
    }
}

void FinalizerExecutor::close() {
    if (vm::StaticState::current_owner_identity() != parent_identity_) {
        throw Failure{Error::WrongState, "Finalizer domain close requires parent owner"};
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (phase_ == Phase::Closed) {
            return;
        }
        if (phase_ != Phase::Parent && phase_ != Phase::Unwinding) {
            throw Failure{Error::WrongState, "Finalizer close requires a quiet domain"};
        }
        closing_ = true;
        heap_.close_finalizers();
        sync_cancellations_locked();
        if (coordinator_) {
            // Unified mode: CooperativeDriver::advance() owns gate_.try_finish_close()
            // and monitors().retire_domain(). Do not seal the shared gate here.
            coordinator_->detach_finalizer(this);
        } else {
            gate_.request_close();
            locks_.retire_domain();
            statics_.suspend_owner();
            gate_.leave(owned_lease_);
            owned_lease_ = {};
            if (!gate_.try_finish_close()) {
                throw Failure{Error::InternalError, "Live execution during finalizer domain close"};
            }
        }
        if (services_.finalizers == this) {
            services_.finalizers = nullptr;
        }
        phase_ = Phase::Closed;
        report_.closed = true;
    }
    join_worker();
}

FinalizerExecutor::Phase FinalizerExecutor::phase() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return phase_;
}

FinalizerReport FinalizerExecutor::report() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return report_;
}

std::optional<Failure> FinalizerExecutor::fault() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return fault_;
}

}  // namespace novaclr::runtime
