#ifndef NOVACLR_THREADING_TIMER_PRODUCER_H
#define NOVACLR_THREADING_TIMER_PRODUCER_H

#include "callback_registry.h"
#include "completion_queue.h"
#include "execution_gate.h"
#include "pal/windows_timer.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>

namespace novaclr::threading {

inline constexpr bool timer_supported = NOVACLR_HAS_WINDOWS_TIMER != 0;

struct TimerOptions {
    // Optional native result supplier runs on the delivery thread. Its data
    // must stay alive through drain. No managed access or self-destruction.
    std::int64_t (*result)(void*) = nullptr;
    void* data = nullptr;
    _TP_POOL* delivery_pool = nullptr;
    // An ABI caller supplies only a scalar. Copy it into producer-owned
    // storage before activation so no host argument address survives.
    std::int32_t value = 1;
};

// Owns one producer for one completion ticket. Use a dedicated, initially
// empty registry. The host keeps the registry, ticket, gate and published
// root storage alive through pump() == true. Every control call is owner-only.
class TimerProducer final {
public:
    TimerProducer(CallbackRegistry& registry, CompletionQueue& queue, ExecutionGate& gate,
                  TimerOptions options = {});
    // Pass a fresh ticket from the same context. Setup failure cancels the
    // accepted ticket and confirms no outstanding producer. A wrong caller
    // or an already active producer cannot take ownership of another ticket.
    void prepare(CompletionTicket ticket, RootBatch independent_producer_roots);
    void arm(std::uint32_t delay_ms);
    void request_stop();
    bool pump();
    bool submitted() const;
    bool delivered() const noexcept { return delivered_.load(std::memory_order_acquire); }
    CallbackToken token() const noexcept { return token_; }

private:
    enum class Phase { Empty, Prepared, Armed, Stopping, Draining, Quiet, Released, Retiring, Done };
    static void fired(void* data) noexcept;
    static void notify(void* data, std::uint64_t event);
    void check_owner() const;

    CallbackRegistry& registry_;
    CompletionQueue& queue_;
    ExecutionGate& gate_;
    const TimerOptions options_;
    const std::thread::id owner_;
    Phase phase_ = Phase::Empty;
    CompletionTicket ticket_{};
    CallbackToken token_{};
    Lease lease_{};
    std::atomic<bool> delivered_{false};
    std::unique_ptr<pal::WindowsTimer> timer_;
};

}  // namespace novaclr::threading

#endif
