#include "execution_gate.h"

#include "base/kernel.h"

namespace novaclr::threading {
namespace {

// Check before locking, including calls into another gate on this thread.
thread_local bool inside_access = false;

void require_outside_access() {
    if (inside_access) {
        throw Failure{Error::WrongState, "managed access must finish before admission"};
    }
}

void validate(RootBatch roots) {
    if (roots.count && !roots.data) {
        throw Failure{Error::BadArgument, "missing published root storage"};
    }
}

}  // namespace

ExecutionGate::ExecutionGate(std::uint64_t context, std::uint32_t capacity)
    : context_(context) {
    if (!context || !capacity) {
        throw Failure{Error::BadArgument, "invalid execution gate configuration"};
    }
    slots_.resize(capacity);
    roots_.resize(capacity);
}

bool ExecutionGate::has_execution() const {
    const auto caller = std::this_thread::get_id();
    for (const auto& slot : slots_) {
        if (slot.owner == caller) {
            return true;
        }
    }
    return false;
}

bool ExecutionGate::matches(Lease ticket, State state) const {
    return ticket.context == context_ && ticket.slot < slots_.size() &&
           slots_[ticket.slot].serial == ticket.serial && slots_[ticket.slot].state == state;
}

ExecutionGate::Slot& ExecutionGate::executing(Lease ticket) {
    if (!matches(ticket, State::Executing)) {
        throw Failure{Error::StaleHandle, "execution ticket is not active"};
    }
    auto& slot = slots_[ticket.slot];
    if (slot.owner != std::this_thread::get_id()) {
        throw Failure{Error::WrongState, "execution belongs to another thread"};
    }
    return slot;
}

std::uint64_t ExecutionGate::issue_serial() {
    if (last_serial_ == UINT64_MAX) {
        throw Failure{Error::LimitExceeded, "execution ticket space exhausted"};
    }
    return ++last_serial_;
}

bool ExecutionGate::admit(RootBatch roots, bool execute, Lease& out) {
    require_outside_access();
    validate(roots);
    std::lock_guard<std::mutex> lock(admission_);
    if (status_.phase != PausePhase::Idle || status_.closing || status_.faulted ||
        (execute && has_execution())) {
        return false;
    }
    for (std::uint32_t i = 0; i < slots_.size(); ++i) {
        auto& slot = slots_[i];
        if (slot.state != State::Free) {
            continue;
        }
        slot.serial = issue_serial();
        roots_[i] = roots;
        if (execute) {
            slot.state = State::Executing;
            slot.owner = std::this_thread::get_id();
            ++status_.executing;
        } else {
            slot.state = State::Blocked;
            ++status_.blocked;
        }
        out = {context_, slot.serial, i};
        return true;
    }
    return false;
}

bool ExecutionGate::try_enter(Lease& out) {
    return admit({}, true, out);
}

bool ExecutionGate::enter_when_idle(Lease& out) {
    require_outside_access();
    std::unique_lock<std::mutex> lock(admission_);
    changed_.wait(lock, [this] {
        return status_.phase == PausePhase::Idle || status_.closing || status_.faulted;
    });
    if (status_.phase != PausePhase::Idle || status_.closing || status_.faulted ||
        status_.executing != 0 || has_execution()) {
        return false;
    }
    for (std::uint32_t i = 0; i < slots_.size(); ++i) {
        auto& slot = slots_[i];
        if (slot.state != State::Free) {
            continue;
        }
        slot.serial = issue_serial();
        roots_[i] = {};
        slot.state = State::Executing;
        slot.owner = std::this_thread::get_id();
        ++status_.executing;
        out = {context_, slot.serial, i};
        return true;
    }
    return false;
}

bool ExecutionGate::try_reserve(RootBatch roots, Lease& out) {
    return admit(roots, false, out);
}

Lease ExecutionGate::block(Lease current, RootBatch roots) {
    require_outside_access();
    validate(roots);
    std::lock_guard<std::mutex> lock(admission_);
    auto& slot = executing(current);
    slot.serial = issue_serial();
    roots_[current.slot] = roots;
    slot.state = State::Blocked;
    slot.owner = {};
    --status_.executing;
    ++status_.blocked;
    changed_.notify_all();
    return {context_, slot.serial, current.slot};
}

bool ExecutionGate::try_resume(Lease blocked, ReturnMode mode) {
    require_outside_access();
    std::lock_guard<std::mutex> lock(admission_);
    if (status_.phase != PausePhase::Idle || !matches(blocked, State::Blocked) ||
        has_execution()) {
        return false;
    }
    auto& slot = slots_[blocked.slot];
    if (mode != ReturnMode::Cleanup &&
        (mode != ReturnMode::Continue || slot.cleanup || status_.faulted)) {
        return false;
    }
    slot.cleanup = mode == ReturnMode::Cleanup;
    slot.owner = std::this_thread::get_id();
    slot.state = State::Executing;
    roots_[blocked.slot] = {};
    --status_.blocked;
    ++status_.executing;
    return true;
}

bool ExecutionGate::resume_when_idle(Lease blocked, ReturnMode mode) {
    require_outside_access();
    std::unique_lock<std::mutex> lock(admission_);
    changed_.wait(lock, [this, blocked] {
        return status_.phase == PausePhase::Idle || !matches(blocked, State::Blocked);
    });
    if (!matches(blocked, State::Blocked) || status_.executing != 0 || has_execution()) {
        return false;
    }
    auto& slot = slots_[blocked.slot];
    if (mode != ReturnMode::Cleanup &&
        (mode != ReturnMode::Continue || slot.cleanup || status_.faulted)) {
        return false;
    }
    slot.cleanup = mode == ReturnMode::Cleanup;
    slot.owner = std::this_thread::get_id();
    slot.state = State::Executing;
    roots_[blocked.slot] = {};
    --status_.blocked;
    ++status_.executing;
    return true;
}

void ExecutionGate::leave(Lease current) {
    require_outside_access();
    std::lock_guard<std::mutex> lock(admission_);
    executing(current) = {};
    roots_[current.slot] = {};
    --status_.executing;
    changed_.notify_all();
}

PollResult ExecutionGate::poll(Lease current, RootBatch roots, std::uint64_t expected_epoch) {
    require_outside_access();
    validate(roots);
    std::unique_lock<std::mutex> lock(admission_);
    auto& slot = executing(current);
    if (expected_epoch && (status_.phase != PausePhase::Gathering ||
                           expected_epoch != status_.epoch)) {
        return PollResult::StaleEpoch;
    }
    if (status_.phase == PausePhase::Gathering) {
        park(current, roots);
        changed_.wait(lock, [this] { return status_.phase == PausePhase::Idle; });
        // The next cycle cannot start until all these transitions commit.
        unpark(current);
    }
    slot.cleanup = slot.cleanup || status_.faulted;
    return slot.cleanup ? PollResult::Cleanup : PollResult::Continue;
}

void ExecutionGate::park(Lease current, RootBatch roots) {
    roots_[current.slot] = roots;
    slots_[current.slot].state = State::Parked;
    --status_.executing;
    ++status_.parked;
    changed_.notify_all();
}

void ExecutionGate::unpark(Lease current) {
    slots_[current.slot].state = State::Executing;
    roots_[current.slot] = {};
    --status_.parked;
    ++status_.executing;
}

void ExecutionGate::scan_owned(Lease current, RootBatch roots, Scan scan, void* state) {
    require_outside_access();
    validate(roots);
    if (!scan) {
        throw Failure{Error::BadArgument, "missing owner scan"};
    }
    std::unique_lock<std::mutex> lock(admission_);
    const auto& slot = executing(current);
    if (status_.phase == PausePhase::Gathering) {
        park(current, roots);
        changed_.wait(lock, [this] { return status_.phase == PausePhase::Idle; });
        unpark(current);
    }
    if (status_.executing != 1 || status_.parked || slot.cleanup || status_.faulted) {
        throw Failure{Error::WrongState, "owner scan requires one healthy execution"};
    }
    if (status_.epoch == UINT64_MAX) {
        throw Failure{Error::LimitExceeded, "pause epoch space exhausted"};
    }
    ++status_.epoch;
    park(current, roots);
    status_.phase = PausePhase::Scanning;
    scanner_ = std::this_thread::get_id();
    lock.unlock();
    try {
        scan(roots_.data(), roots_.size(), state);
    } catch (...) {
        lock.lock();
        unpark(current);
        status_.faulted = true;
        end_pause();
        throw;
    }
    lock.lock();
    unpark(current);
    end_pause();
}

void ExecutionGate::end_pause() {
    scanner_ = {};
    status_.phase = PausePhase::Idle;
    changed_.notify_all();
}

bool ExecutionGate::pause_for(std::chrono::milliseconds timeout, Scan scan, void* state) {
    require_outside_access();
    if (!scan || timeout.count() < 0) {
        throw Failure{Error::BadArgument, "invalid pause request"};
    }
    std::unique_lock<std::mutex> lock(admission_);
    if (status_.phase != PausePhase::Idle || status_.parked || status_.closed ||
        status_.faulted || has_execution()) {
        return false;
    }
    if (status_.epoch == UINT64_MAX) {
        throw Failure{Error::LimitExceeded, "pause epoch space exhausted"};
    }
    ++status_.epoch;
    status_.phase = PausePhase::Gathering;
    try {
        const bool ready = changed_.wait_for(lock, timeout, [this] {
            return !status_.executing || status_.faulted;
        });
        if (!ready || status_.faulted) {
            end_pause();
            return false;
        }
    } catch (...) {
        end_pause();
        throw;
    }
    // No executing slots remain. Admission, resumption and root mutation
    // stay sealed until the synchronous collector returns even on close.
    status_.phase = PausePhase::Scanning;
    scanner_ = std::this_thread::get_id();
    lock.unlock();
    try {
        scan(roots_.data(), roots_.size(), state);
    } catch (...) {
        lock.lock();
        status_.faulted = true;
        end_pause();
        throw;
    }
    lock.lock();
    end_pause();
    return true;
}

void ExecutionGate::request_close() {
    require_outside_access();
    std::lock_guard<std::mutex> lock(admission_);
    status_.closing = true;
    changed_.notify_all();
}

void ExecutionGate::fault() {
    require_outside_access();
    std::lock_guard<std::mutex> lock(admission_);
    if (!status_.closed) {
        status_.faulted = true;
        changed_.notify_all();
    }
}

bool ExecutionGate::try_finish_close() {
    require_outside_access();
    std::lock_guard<std::mutex> lock(admission_);
    if (!status_.closing || status_.closed || status_.phase != PausePhase::Idle ||
        status_.executing || status_.blocked || status_.parked) {
        return false;
    }
    status_.closed = true;
    return true;
}

GateProgress ExecutionGate::progress() const {
    require_outside_access();
    std::lock_guard<std::mutex> lock(admission_);
    return status_;
}

ExecutionGate::Access::Access(ExecutionGate& gate, Lease current)
    : lock_(gate.access_, std::defer_lock) {
    require_outside_access();
    {
        std::lock_guard<std::mutex> lock(gate.admission_);
        gate.executing(current);
    }
    // This thread cannot park, leave or transfer its slot while it runs
    // this bounded attempt. A later GC must still wait for it to poll.
    inside_access = lock_.try_lock();
}

ExecutionGate::Access::Access(ExecutionGate& gate)
    : lock_(gate.access_, std::defer_lock) {
    require_outside_access();
    {
        std::lock_guard<std::mutex> lock(gate.admission_);
        if (gate.scanner_ != std::this_thread::get_id()) {
            throw Failure{Error::WrongState, "collector does not own a full stop"};
        }
    }
    inside_access = lock_.try_lock();
}

ExecutionGate::Access::~Access() {
    if (lock_.owns_lock()) {
        inside_access = false;
    }
}

}  // namespace novaclr::threading
