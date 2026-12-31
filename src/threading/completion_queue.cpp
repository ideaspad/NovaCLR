#include "completion_queue.h"

namespace novaclr::threading {

CompletionQueue::CompletionQueue(std::uint64_t context, std::uint32_t capacity)
    : owner_(std::this_thread::get_id()),
      report_{context, false, 0, Error::InternalError, unknown_offset} {
    if (context == 0 || capacity == 0) {
        throw Failure{Error::BadArgument, "Invalid completion queue configuration"};
    }
    slots_.resize(capacity);
    ready_.resize(capacity);
}

void CompletionQueue::check_owner() const {
    if (owner_ != std::this_thread::get_id()) {
        throw Failure{Error::WrongState, "Completion pump requires the owner thread"};
    }
}

CompletionQueue::Slot* CompletionQueue::lookup(CompletionTicket ticket) {
    if (ticket.context != report_.context || ticket.slot >= slots_.size()) {
        return nullptr;
    }
    auto& slot = slots_[ticket.slot];
    return slot.phase != Phase::Free && slot.item.ticket.serial == ticket.serial ? &slot : nullptr;
}

CompletionTicket CompletionQueue::submit(Continuation continuation, CompletionTicket parent) {
    check_owner();
    if (!continuation.request || !continuation.root || !continuation.target || !continuation.budget) {
        throw Failure{Error::BadArgument, "Incomplete continuation registration"};
    }
    std::lock_guard lock(mutex_);
    if (report_.faulted || closed_) {
        throw Failure{Error::WrongState, "Continuation registration disabled"};
    }
    Slot* predecessor = nullptr;
    if (parent.context || parent.slot || parent.serial) {
        predecessor = lookup(parent);
        if (!predecessor || predecessor->phase != Phase::Running || predecessor->handed_off ||
            predecessor->item.continuation.request != continuation.request ||
            predecessor->item.continuation.budget <= continuation.budget) {
            throw Failure{Error::WrongState, "Invalid continuation handoff"};
        }
    } else if (closing_ || busy_) {
        throw Failure{Error::WrongState, "Cannot start independent work during close or dispatch"};
    }
    if (serial_ == UINT64_MAX || live_ == slots_.size()) {
        throw Failure{Error::LimitExceeded, "Completion registrations exhausted"};
    }
    for (std::uint32_t i = 0; i < slots_.size(); ++i) {
        auto& slot = slots_[i];
        if (slot.phase == Phase::Free) {
            slot.item.ticket = {report_.context, ++serial_, i};
            slot.item.continuation = continuation;
            slot.independent = predecessor == nullptr;
            slot.phase = Phase::Waiting;
            ++live_;
            if (predecessor) {
                predecessor->handed_off = true;
            }
            return slot.item.ticket;
        }
    }
    throw Failure{Error::InternalError, "Completion slot count inconsistent"};
}

void CompletionQueue::withdraw_unpublished(CompletionTicket ticket) {
    check_owner();
    std::lock_guard lock(mutex_);
    auto* slot = lookup(ticket);
    if (!slot || !slot->independent || slot->observed || slot->stopped ||
        (slot->phase != Phase::Waiting && !(report_.faulted && slot->phase == Phase::Finished))) {
        throw Failure{Error::WrongState, "Cannot roll back a published completion"};
    }
    *slot = {};
    --live_;
}

CompletionQueue::Visit CompletionQueue::enter(CompletionTicket ticket) {
    std::lock_guard lock(mutex_);
    auto* slot = lookup(ticket);
    if (!slot || slot->stopped) {
        return Visit(nullptr, ticket);
    }
    if (slot->visits == UINT32_MAX) {
        throw Failure{Error::LimitExceeded, "Completion visit count exhausted"};
    }
    ++slot->visits;
    slot->observed = true;
    return Visit(this, ticket);
}

CompletionQueue::Visit::~Visit() {
    if (queue_) {
        queue_->leave(ticket_);
    }
}

void CompletionQueue::leave(CompletionTicket ticket) {
    std::lock_guard lock(mutex_);
    // A live Visit prevents recycling of this slot even after cancellation.
    auto& slot = slots_[ticket.slot];
    --slot.visits;
    try_release(slot);
}

bool CompletionQueue::confirm_stopped(CompletionTicket ticket) {
    std::lock_guard lock(mutex_);
    auto* slot = lookup(ticket);
    if (!slot || slot->stopped) {
        return false;
    }
    slot->stopped = true;
    try_release(*slot);
    return true;
}

// One ready index per live slot at most. Even the fault path reuses this
// storage, so posting and acknowledging an accepted operation never allocate.
void CompletionQueue::enqueue(Slot& slot, CompletionAction action) {
    slot.item.action = action;
    slot.phase = Phase::Ready;
    ready_[(head_ + count_) % ready_.size()] = slot.item.ticket.slot;
    ++count_;
}

void CompletionQueue::try_release(Slot& slot) {
    if (slot.phase == Phase::Finished && slot.stopped && slot.visits == 0) {
        enqueue(slot, CompletionAction::Release);
    }
}

bool CompletionQueue::post(CompletionTicket ticket, bool canceled, std::int64_t value) {
    std::lock_guard lock(mutex_);
    auto* slot = lookup(ticket);
    if (!slot || slot->phase != Phase::Waiting || report_.faulted) {
        return false;
    }
    slot->item.canceled = canceled;
    slot->observed = true;
    slot->item.value = value;
    enqueue(*slot, CompletionAction::Resume);
    return true;
}

bool CompletionQueue::Visit::complete(std::int64_t value) {
    return queue_ && queue_->post(ticket_, false, value);
}

bool CompletionQueue::cancel(CompletionTicket ticket) {
    return post(ticket, true, 0);
}

bool CompletionQueue::Visit::fault(Error error, std::uint32_t il_offset) {
    return queue_ && queue_->record_fault(ticket_, error, il_offset);
}

bool CompletionQueue::record_fault(CompletionTicket ticket, Error error, std::uint32_t il_offset) {
    std::lock_guard lock(mutex_);
    return set_fault(slots_[ticket.slot].item.continuation.request, error, il_offset);
}

CompletionReport CompletionQueue::report() const {
    std::lock_guard lock(mutex_);
    return report_;
}

bool CompletionQueue::owner_fault(std::uint64_t request, Error error, std::uint32_t il_offset) {
    check_owner();
    std::lock_guard lock(mutex_);
    return set_fault(request, error, il_offset);
}

bool CompletionQueue::set_fault(std::uint64_t request, Error error, std::uint32_t il_offset) {
    if (report_.faulted || closed_) {
        return false;
    }
    report_ = {report_.context, true, request, error, il_offset};
    // Rebuild the ready list as cleanup only. A previously claimed action
    // keeps its lease until the caller has safely unwound and called finish.
    head_ = 0;
    count_ = 0;
    for (auto& slot : slots_) {
        if (slot.phase == Phase::Ready || slot.phase == Phase::Waiting) {
            slot.phase = Phase::Finished;
            try_release(slot);
        }
    }
    return true;
}

void CompletionQueue::request_close() {
    check_owner();
    std::lock_guard lock(mutex_);
    if (closed_) {
        throw Failure{Error::WrongState, "Completion queue already closed"};
    }
    closing_ = true;
}

CompletionProgress CompletionQueue::progress() const {
    std::lock_guard lock(mutex_);
    std::uint32_t producers = 0;
    for (const auto& slot : slots_) {
        if (slot.phase != Phase::Free && (!slot.stopped || slot.visits)) {
            ++producers;
        }
    }
    return {live_, producers, count_, closing_, report_.faulted, closed_};
}

PumpResult CompletionQueue::advance(Deadline deadline, CompletionItem& item,
                                    CompletionReport* report, std::size_t capacity_bytes) {
    check_owner();
    std::lock_guard lock(mutex_);
    if (closed_ || busy_) {
        throw Failure{Error::WrongState, "Completion pump closed or reentered"};
    }
    if (std::chrono::steady_clock::now() >= deadline) {
        return PumpResult::TimedOut;
    }
    if (count_ != 0) {
        auto& slot = slots_[ready_[head_]];
        head_ = (head_ + 1) % ready_.size();
        --count_;
        busy_ = true;
        slot.phase = slot.item.action == CompletionAction::Resume ? Phase::Claimed : Phase::Releasing;
        item = slot.item;
        return PumpResult::Work;
    }
    if (!closing_ || live_) {
        return PumpResult::Pending;
    }
    if (!report || capacity_bytes < sizeof(CompletionReport)) {
        return PumpResult::NeedSpace;
    }
    *report = report_;
    closed_ = true;
    return PumpResult::Closed;
}

bool CompletionQueue::begin_resume(CompletionTicket ticket) {
    check_owner();
    std::lock_guard lock(mutex_);
    auto* slot = lookup(ticket);
    if (!slot || slot->phase != Phase::Claimed) {
        throw Failure{Error::WrongState, "No claimed continuation"};
    }
    if (report_.faulted) {
        return false;
    }
    slot->phase = Phase::Running;
    return true;
}

void CompletionQueue::finish(const CompletionItem& item) {
    check_owner();
    std::lock_guard lock(mutex_);
    auto* slot = lookup(item.ticket);
    if (!busy_ || !slot || slot->item.action != item.action ||
        (slot->phase != Phase::Running && slot->phase != Phase::Releasing &&
         !(slot->phase == Phase::Claimed && report_.faulted))) {
        throw Failure{Error::WrongState, "No matching completion action"};
    }
    busy_ = false;
    if (slot->phase != Phase::Releasing) {
        slot->phase = Phase::Finished;
        try_release(*slot);
    } else {
        *slot = {};
        --live_;
    }
}

}  // namespace novaclr::threading
