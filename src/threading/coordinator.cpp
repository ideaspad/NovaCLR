#include "coordinator.h"

#include "identity.h"

#include <algorithm>
#include <atomic>
#include <exception>
#include <stdexcept>

namespace novaclr::threading {
namespace {

// Tickets identify individual attachments. Reattaching the same thread or
// reconstructing a coordinator at the same address must issue a fresh ticket.
Ticket new_ticket() {
    static std::atomic<std::uint64_t> next{1};
    auto id = next.load(std::memory_order_relaxed);
    while (id != 0) {
        if (next.compare_exchange_weak(id, id + 1, std::memory_order_relaxed)) {
            return id;
        }
    }
    throw std::overflow_error("attachment ticket exhausted");
}

}  // namespace

Coordinator::Coordinator() : owner_(require_thread_id()) {}

ScopedAttachment::ScopedAttachment(Coordinator& group)
    : group_(group), exceptions_(std::uncaught_exceptions()), status_(group.attach(ticket_)) {}

ScopedAttachment::~ScopedAttachment() {
    if (status_ == Status::Ok) {
        group_.finish_attachment(ticket_, std::uncaught_exceptions() > exceptions_);
    }
}

void Coordinator::finish_attachment(Ticket ticket, bool unwinding) {
    std::lock_guard lock(mutex_);
    const auto* record = find_current(ticket);
    if (!record) {
        return;
    }
    if (unwinding || record->state != State::Idle) {
        exit_ = {exit_.count + 1, ticket, record->state, record->roots.size(), unwinding};
        draining_ = true;
    }
    // Only the worker's outermost scope may abandon an invocation. By now
    // all nested frames have unwound, so there are no live worker roots.
    records_.erase(ticket);
    changed_.notify_all();
}

ExitDiagnostic Coordinator::last_abnormal_exit() const {
    std::lock_guard lock(mutex_);
    return exit_;
}

Coordinator::Record* Coordinator::find_current(Ticket ticket) {
    const auto it = records_.find(ticket);
    if (it == records_.end() || it->second.thread != managed_thread_id()) {
        return nullptr;
    }
    return &it->second;
}

Status Coordinator::attach(Ticket& out) {
    std::lock_guard lock(mutex_);
    if (draining_) {
        return Status::Closing;
    }
    const auto thread = require_thread_id();
    for (const auto& item : records_) {
        if (item.second.thread == thread) {
            return Status::Invalid;
        }
    }
    const Ticket ticket = new_ticket();
    records_.emplace(ticket, Record{thread});
    out = ticket;
    return Status::Ok;
}

Status Coordinator::detach(Ticket ticket) {
    std::lock_guard lock(mutex_);
    const auto* record = find_current(ticket);
    if (!record || record->state != State::Idle) {
        return Status::Invalid;
    }
    records_.erase(ticket);
    return Status::Ok;
}

Status Coordinator::acquire(Ticket ticket, State expected, Access access) {
    auto* record = find_current(ticket);
    if (!record || record->state != expected) {
        return Status::Invalid;
    }
    if (expected == State::Waiting) {
        access = record->access;  // A continuation cannot upgrade its mode.
    } else if (draining_) {
        return Status::Closing;
    }
    if (pausing_) {
        return Status::Conflict;
    }
    for (const auto& item : records_) {
        const Record& active = item.second;
        // A parked invocation retains its grant until the wakeup completes.
        if ((active.state == State::Running || active.state == State::Parked) &&
            (access == Access::Write || active.access == Access::Write)) {
            return Status::Conflict;
        }
    }
    record->roots.clear();
    record->state = State::Running;
    record->access = access;
    return Status::Ok;
}

Status Coordinator::enter(Ticket ticket, Access access) {
    std::lock_guard lock(mutex_);
    if (access != Access::Read && access != Access::Write) {
        return Status::Invalid;
    }
    return acquire(ticket, State::Idle, access);
}

Status Coordinator::resume(Ticket ticket) {
    std::lock_guard lock(mutex_);
    return acquire(ticket, State::Waiting, Access::Read);
}

bool Coordinator::has_access(Ticket ticket, Access access) const {
    std::lock_guard lock(mutex_);
    const auto it = records_.find(ticket);
    return it != records_.end() && it->second.thread == managed_thread_id() &&
           it->second.state == State::Running &&
           (access == Access::Read || (access == Access::Write && it->second.access == access));
}

Status Coordinator::leave(Ticket ticket) {
    std::lock_guard lock(mutex_);
    auto* record = find_current(ticket);
    if (!record || record->state != State::Running) {
        return Status::Invalid;
    }
    record->state = State::Idle;
    changed_.notify_all();
    return Status::Ok;
}

Status Coordinator::yield(Ticket ticket, const Roots& roots) {
    std::lock_guard lock(mutex_);
    auto* record = find_current(ticket);
    if (!record || record->state != State::Running) {
        return Status::Invalid;
    }
    record->roots = roots;
    record->state = State::Waiting;
    changed_.notify_all();
    return Status::Ok;
}

Status Coordinator::safepoint(Ticket ticket, const Roots& roots) {
    std::unique_lock lock(mutex_);
    auto* record = find_current(ticket);
    if (!record || record->state != State::Running) {
        return Status::Invalid;
    }
    if (pausing_) {
        record->roots = roots;
        record->state = State::Parked;
        changed_.notify_all();
        changed_.wait(lock, [this] { return !pausing_; });
        record->state = State::Running;
        record->roots.clear();
    }
    return Status::Ok;
}

void Coordinator::end_pause() {
    pausing_ = false;
    changed_.notify_all();
}

Status Coordinator::collect(std::chrono::milliseconds timeout,
                            const std::function<bool(const Roots&)>& visit) {
    std::unique_lock lock(mutex_);
    if (managed_thread_id() != owner_ || closed_ || pausing_ || !visit) {
        return Status::Invalid;
    }
    for (const auto& item : records_) {
        if (item.second.thread == owner_ && item.second.state == State::Running) {
            return Status::Invalid;  // The caller cannot stop itself.
        }
    }
    pausing_ = true;
    try {
        if (!changed_.wait_for(lock, timeout, [this] {
                return std::none_of(records_.begin(), records_.end(), [](const auto& item) {
                    return item.second.state == State::Running;
                });
            })) {
            end_pause();
            return Status::Timeout;
        }
        Roots snapshot;
        for (const auto& item : records_) {
            const auto& roots = item.second.roots;
            snapshot.insert(snapshot.end(), roots.begin(), roots.end());
        }
        lock.unlock();
        const bool ok = visit(snapshot);
        lock.lock();
        end_pause();
        return ok ? Status::Ok : Status::CollectionFailed;
    } catch (...) {
        if (!lock.owns_lock()) {
            lock.lock();
        }
        end_pause();
        throw;
    }
}

Status Coordinator::close() {
    std::lock_guard lock(mutex_);
    if (managed_thread_id() != owner_ || closed_ || pausing_) {
        return Status::Invalid;
    }
    draining_ = true;
    if (!records_.empty()) {
        return Status::Conflict;
    }
    closed_ = true;
    return Status::Ok;
}

}  // namespace novaclr::threading
