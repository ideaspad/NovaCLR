#include "timer_producer.h"

#include "base/kernel.h"

namespace novaclr::threading {
namespace {

void require_transition(bool ok) {
    if (!ok) {
        throw Failure{Error::InternalError, "Inconsistent timer registration transition"};
    }
}

}  // namespace

TimerProducer::TimerProducer(CallbackRegistry& registry, CompletionQueue& queue, ExecutionGate& gate,
                             TimerOptions options)
    : registry_(registry), queue_(queue), gate_(gate), options_(options), owner_(std::this_thread::get_id()) {}

void TimerProducer::check_owner() const {
    if (std::this_thread::get_id() != owner_) {
        throw Failure{Error::WrongState, "Timer control requires the owner thread"};
    }
}

void TimerProducer::prepare(CompletionTicket ticket, RootBatch roots) {
    check_owner();
    if (phase_ != Phase::Empty) {
        throw Failure{Error::WrongState, "Duplicate timer preparation"};
    }
    auto visit = queue_.enter(ticket);
    if (!visit) {
        throw Failure{Error::StaleHandle, "Invalid timer completion ticket"};
    }
    ticket_ = ticket;
    try {
        const auto status = queue_.progress();
        if (status.closing || status.faulted || registry_.progress().registrations) {
            throw Failure{Error::WrongState, "Timer admission unavailable"};
        }
        if (ticket.context != gate_.context()) {
            throw Failure{Error::BadArgument, "Timer execution context mismatch"};
        }
        token_ = registry_.reserve({ticket.serial, ticket.serial, CallbackOwnership::Owned, true, notify, this});
        if (token_.epoch != ticket.context) {
            throw Failure{Error::BadArgument, "Timer callback context mismatch"};
        }
        timer_ = std::make_unique<pal::WindowsTimer>(fired, this, options_.delivery_pool);
        // Last fallible step. The platform is still disarmed on refusal,
        // so rollback has neither outstanding callbacks nor published roots.
        if (!gate_.try_reserve(roots, lease_)) {
            throw Failure{Error::WrongState, "Timer execution lease unavailable"};
        }
    } catch (...) {
        queue_.cancel(ticket_);
        queue_.confirm_stopped(ticket_);
        if (token_.serial) {
            require_transition(registry_.finish_registration(token_, false));
            const auto release = registry_.claim_work();
            require_transition(release && release->action == CallbackAction::ReleaseOwned);
            timer_.reset();
            require_transition(registry_.confirm_released(token_));
            const auto retire = registry_.claim_work();
            require_transition(retire && retire->action == CallbackAction::RetireRoot);
            require_transition(registry_.confirm_retired(token_));
        }
        phase_ = Phase::Done;
        throw;
    }
    require_transition(registry_.finish_registration(token_, true));
    phase_ = Phase::Prepared;
}

void TimerProducer::arm(std::uint32_t delay_ms) {
    check_owner();
    const auto queue = queue_.progress();
    const auto gate = gate_.progress();
    if (phase_ != Phase::Prepared || registry_.progress().closing || queue.closing || queue.faulted ||
        gate.closing || gate.faulted) {
        throw Failure{Error::WrongState, "Timer not ready for delivery"};
    }
    timer_->arm(delay_ms);
    phase_ = Phase::Armed;
}

void TimerProducer::notify(void* data, std::uint64_t) {
    auto& self = *static_cast<TimerProducer*>(data);
    auto visit = self.queue_.enter(self.ticket_);
    require_transition(static_cast<bool>(visit));
    const auto& options = self.options_;
    try {
        const auto value = options.result ? options.result(options.data) : options.value;
        visit.complete(value); // Cancellation may already own delivery.
    } catch (...) {
        visit.fault(Error::InternalError, unknown_offset);
    }
    self.delivered_.store(true, std::memory_order_release);
}

void TimerProducer::fired(void* data) noexcept {
    auto& self = *static_cast<TimerProducer*>(data);
    try {
        self.registry_.dispatch(self.token_, 0);
    } catch (...) {
        // Never unwind through a Windows callback. The owner's pump also
        // observes a gate fault and cancels the outstanding delivery.
        self.gate_.fault();
    }
}

void TimerProducer::request_stop() {
    check_owner();
    if (phase_ == Phase::Empty) {
        throw Failure{Error::WrongState, "Missing timer registration"};
    }
    if (phase_ == Phase::Prepared || phase_ == Phase::Armed) {
        require_transition(registry_.request_stop(token_));
        queue_.cancel(ticket_);
        phase_ = Phase::Stopping;
    }
}

bool TimerProducer::pump() {
    check_owner();
    if (phase_ == Phase::Done) {
        return true;
    }
    if (phase_ == Phase::Empty) {
        throw Failure{Error::WrongState, "Missing timer registration"};
    }
    if (phase_ == Phase::Prepared || phase_ == Phase::Armed) {
        const auto queue = queue_.progress();
        const auto gate = gate_.progress();
        if (!delivered() && !registry_.progress().closing && !gate.faulted && !gate.closing &&
            !queue.faulted && !queue.closing) {
            return false;
        }
        request_stop();
    }
    if (phase_ == Phase::Draining) {
        if (!timer_->stopped()) {
            return false;
        }
        require_transition(registry_.confirm_revoked(token_));
        require_transition(queue_.confirm_stopped(ticket_));
        phase_ = Phase::Quiet;
        return false;
    }
    if (phase_ == Phase::Retiring) {
        if (!gate_.try_resume(lease_, ReturnMode::Cleanup)) {
            return false;
        }
        require_transition(registry_.confirm_retired(token_));
        gate_.leave(lease_);
        phase_ = Phase::Done;
        return true;
    }
    const auto work = registry_.claim_work();
    if (!work) {
        return false;
    }
    require_transition(work->token.serial == token_.serial && work->token.slot == token_.slot);
    switch (work->action) {
    case CallbackAction::Revoke:
        timer_->stop();
        phase_ = Phase::Draining;
        break;
    case CallbackAction::ReleaseOwned:
        timer_.reset();
        require_transition(registry_.confirm_released(token_));
        phase_ = Phase::Released;
        break;
    case CallbackAction::RetireRoot:
        phase_ = Phase::Retiring;
        break;
    }
    return false;
}

bool TimerProducer::submitted() const {
    check_owner();
    return timer_ && timer_->submitted();
}

}  // namespace novaclr::threading
