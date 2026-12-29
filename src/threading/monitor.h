#ifndef NOVACLR_THREADING_MONITOR_H
#define NOVACLR_THREADING_MONITOR_H

#include <condition_variable>
#include <cstdint>
#include <list>
#include <memory>
#include <mutex>

namespace novaclr::threading {

enum class MonitorResult { Ok, Timeout, NotOwner, InvalidTimeout, RecursionLimit, Interrupted };

// One monitor per synchronization identity. The VM must keep this object
// alive until all owners and waiters have left. Blocking callers must yield
// managed execution rights separately and keep their roots registered.
class Monitor {
    struct Identity;

public:
    Monitor() = default;
    Monitor(const Monitor&) = delete;
    Monitor& operator=(const Monitor&) = delete;

    // Share the target with a notifying thread. An interrupt affects only
    // this thread's current or next interruptible Monitor operation.
    class InterruptTarget {
    public:
        [[nodiscard]] bool interrupt() const;

    private:
        friend class Monitor;
        explicit InterruptTarget(const std::shared_ptr<Identity>& thread) : thread_(thread) {}
        std::weak_ptr<Identity> thread_;
    };
    [[nodiscard]] static InterruptTarget interrupt_target();

    // Milliseconds, -1 for infinite, 0 for an immediate attempt.
    [[nodiscard]] MonitorResult try_enter(std::int32_t timeout_ms = -1);
    [[nodiscard]] bool is_entered() const;
    [[nodiscard]] MonitorResult exit();
    [[nodiscard]] MonitorResult wait(std::int32_t timeout_ms = -1);
    [[nodiscard]] MonitorResult pulse();
    [[nodiscard]] MonitorResult pulse_all();

private:
    // A notifier may still be on its way after a timeout. Retain just the
    // lock and entry condition until that last notification has returned.
    struct WaitPoint {
        std::mutex mutex;
        std::condition_variable available;
    };
    struct Identity {
        void begin_wait(const std::shared_ptr<WaitPoint>& point);
        bool is_interrupted();
        bool end_wait();

        std::condition_variable wake;
        std::mutex registration;
        std::weak_ptr<WaitPoint> blocked;
        bool pending = false;
    };
    struct Waiter {
        std::shared_ptr<Identity> thread;
        bool signaled = false;
    };

    static const std::shared_ptr<Identity>& current();
    MonitorResult signal(bool all);
    void release();

    // All state below is protected by point_->mutex. The entry condition is
    // distinct from Pulse so a contender cannot consume a waiter's signal.
    const std::shared_ptr<WaitPoint> point_ = std::make_shared<WaitPoint>();
    std::shared_ptr<Identity> owner_;
    std::uint32_t depth_ = 0;
    std::list<Waiter> queue_;
};

}  // namespace novaclr::threading

#endif
