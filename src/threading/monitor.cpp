#include "monitor.h"

#include <chrono>
#include <utility>

namespace novaclr::threading {
namespace {

template <typename Predicate>
bool await_condition(std::condition_variable& condition, std::unique_lock<std::mutex>& lock,
                     std::int32_t timeout_ms, Predicate ready) {
    if (timeout_ms == -1) {
        condition.wait(lock, ready);
        return true;
    }
    return condition.wait_for(lock, std::chrono::milliseconds(timeout_ms), ready);
}

}  // namespace

const std::shared_ptr<Monitor::Identity>& Monitor::current() {
    // A recycled OS thread ID must not inherit an abandoned lock. The owner
    // reference keeps the token unique even after the thread has exited.
    thread_local const auto identity = std::make_shared<Identity>();
    return identity;
}

Monitor::InterruptTarget Monitor::interrupt_target() {
    return InterruptTarget(current());
}

bool Monitor::InterruptTarget::interrupt() const {
    const auto thread = thread_.lock();
    if (!thread) {
        return false;
    }
    std::shared_ptr<WaitPoint> point;
    {
        std::lock_guard lock(thread->registration);
        thread->pending = true;
        point = thread->blocked.lock();
    }
    if (point) {
        // The waiter takes the monitor lock before registration. Never
        // reverse that order. Synchronize notification with its predicate
        // check so an interrupt cannot be lost just before it blocks.
        std::lock_guard lock(point->mutex);
        thread->wake.notify_one();
        point->available.notify_all();
    }
    return true;
}

void Monitor::Identity::begin_wait(const std::shared_ptr<WaitPoint>& point) {
    std::lock_guard lock(registration);
    blocked = point;
}

bool Monitor::Identity::is_interrupted() {
    std::lock_guard lock(registration);
    return pending;
}

bool Monitor::Identity::end_wait() {
    std::lock_guard lock(registration);
    blocked.reset();
    return std::exchange(pending, false);
}

MonitorResult Monitor::try_enter(std::int32_t timeout_ms) {
    if (timeout_ms < -1) {
        return MonitorResult::InvalidTimeout;
    }
    const auto& self = current();
    std::unique_lock lock(point_->mutex);
    if (owner_ == self) {
        if (depth_ == UINT32_MAX) {
            return MonitorResult::RecursionLimit;
        }
        ++depth_;
        return MonitorResult::Ok;
    }
    if (owner_) {
        if (timeout_ms == 0) {
            return MonitorResult::Timeout;
        }
        self->begin_wait(point_);
        const bool ready = await_condition(point_->available, lock, timeout_ms, [&] {
            return !owner_ || self->is_interrupted();
        });
        if (self->end_wait()) {
            return MonitorResult::Interrupted;
        }
        if (!ready) {
            return MonitorResult::Timeout;
        }
    }
    owner_ = self;
    depth_ = 1;
    return MonitorResult::Ok;
}

bool Monitor::is_entered() const {
    std::lock_guard lock(point_->mutex);
    return owner_ == current();
}

void Monitor::release() {
    depth_ = 0;
    owner_.reset();
    point_->available.notify_one();
}

MonitorResult Monitor::exit() {
    std::lock_guard lock(point_->mutex);
    if (owner_ != current()) {
        return MonitorResult::NotOwner;
    }
    if (--depth_ == 0) {
        release();
    }
    return MonitorResult::Ok;
}

MonitorResult Monitor::wait(std::int32_t timeout_ms) {
    if (timeout_ms < -1) {
        return MonitorResult::InvalidTimeout;
    }
    const auto& self = current();
    std::unique_lock lock(point_->mutex);
    if (owner_ != self) {
        return MonitorResult::NotOwner;
    }
    // Allocate and enqueue before release. The same mutex serializes pulse,
    // timeout and removal, including for a zero-duration wait.
    const auto waiter = queue_.insert(queue_.end(), Waiter{self});
    self->begin_wait(point_);
    const std::uint32_t saved_depth = depth_;
    release();
    const bool signaled = await_condition(self->wake, lock, timeout_ms, [&] {
        return waiter->signaled || self->is_interrupted();
    });
    queue_.erase(waiter);
    // Timeout limits only the condition wait. Either result requires us to
    // own the monitor again at the original recursion depth before return.
    point_->available.wait(lock, [this] { return !owner_; });
    owner_ = self;
    depth_ = saved_depth;
    if (self->end_wait()) {
        return MonitorResult::Interrupted;
    }
    return signaled ? MonitorResult::Ok : MonitorResult::Timeout;
}

MonitorResult Monitor::signal(bool all) {
    std::lock_guard lock(point_->mutex);
    if (owner_ != current()) {
        return MonitorResult::NotOwner;
    }
    for (auto& waiter : queue_) {
        if (waiter.signaled || waiter.thread->is_interrupted()) {
            continue;
        }
        waiter.signaled = true;
        waiter.thread->wake.notify_one();
        if (!all) {
            break;
        }
    }
    return MonitorResult::Ok;
}

MonitorResult Monitor::pulse() {
    return signal(false);
}

MonitorResult Monitor::pulse_all() {
    return signal(true);
}

}  // namespace novaclr::threading
