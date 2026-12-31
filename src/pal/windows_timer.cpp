#include "windows_timer.h"

#include "base/kernel.h"

#include <atomic>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace novaclr::pal {

struct WindowsTimer::State {
    Notify notify = nullptr;
    void* data = nullptr;
    PTP_TIMER timer = nullptr;
    PTP_WORK delivery = nullptr;
    PTP_WORK drain = nullptr;
    HANDLE quiet = nullptr;
    std::atomic<bool> submitted{false};
    bool armed = false;
    bool stopping = false;

    static void CALLBACK enqueue(PTP_CALLBACK_INSTANCE, void* context, PTP_TIMER) noexcept {
        auto& self = *static_cast<State*>(context);
        SubmitThreadpoolWork(self.delivery);
        self.submitted.store(true, std::memory_order_release);
    }

    static void CALLBACK deliver(PTP_CALLBACK_INSTANCE, void* context, PTP_WORK) noexcept {
        auto& self = *static_cast<State*>(context);
        self.notify(self.data);
    }

    void wait_until_quiet() const noexcept {
        // Each timer call may enqueue a delivery. Seal this edge before
        // canceling pending deliveries and waiting for running ones.
        WaitForThreadpoolTimerCallbacks(timer, TRUE);
        WaitForThreadpoolWorkCallbacks(delivery, TRUE);
    }

    static void CALLBACK revoke(PTP_CALLBACK_INSTANCE instance, void* context, PTP_WORK) noexcept {
        auto& self = *static_cast<State*>(context);
        CallbackMayRunLong(instance);
        self.wait_until_quiet();
        SetEventWhenCallbackReturns(instance, self.quiet);
    }

    ~State() {
        // Normally the owner has already seen the completion event. A direct
        // destruction after arming must still retain the callback storage.
        if (stopping) {
            if (WaitForSingleObject(quiet, 0) != WAIT_OBJECT_0) {
                // Exceptional owner teardown. Cancel a queued drain rather
                // than requiring Windows to start a new worker for cleanup.
                // A drain already running must return before we touch its
                // state. Repeat the two waits in case it never ran.
                WaitForThreadpoolWorkCallbacks(drain, TRUE);
                wait_until_quiet();
            }
        } else if (armed) {
            SetThreadpoolTimer(timer, nullptr, 0, 0);
            wait_until_quiet();
        }
        if (timer) {
            CloseThreadpoolTimer(timer);
        }
        if (delivery) {
            CloseThreadpoolWork(delivery);
        }
        if (drain) {
            CloseThreadpoolWork(drain);
        }
        if (quiet) {
            CloseHandle(quiet);
        }
    }
};

WindowsTimer::WindowsTimer(Notify notify, void* data, PTP_POOL pool) : state_(std::make_unique<State>()) {
    if (!notify) {
        throw Failure{Error::BadArgument, "Missing timer notification"};
    }
    auto& s = *state_;
    s.notify = notify;
    s.data = data;
    s.quiet = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    s.timer = CreateThreadpoolTimer(State::enqueue, &s, nullptr);
    s.drain = CreateThreadpoolWork(State::revoke, &s, nullptr);
    TP_CALLBACK_ENVIRON environment;
    InitializeThreadpoolEnvironment(&environment);
    if (pool) {
        SetThreadpoolCallbackPool(&environment, pool);
    }
    s.delivery = CreateThreadpoolWork(State::deliver, &s, &environment);
    DestroyThreadpoolEnvironment(&environment);
    if (!s.quiet || !s.timer || !s.delivery || !s.drain) {
        throw Failure{Error::OutOfMemory, "Windows timer resources unavailable"};
    }
}

WindowsTimer::~WindowsTimer() = default;

void WindowsTimer::arm(std::uint32_t delay_ms) {
    auto& s = *state_;
    if (s.armed || s.stopping) {
        throw Failure{Error::WrongState, "Timer already armed or stopping"};
    }
    LARGE_INTEGER relative;
    relative.QuadPart = delay_ms ? -10000LL * delay_ms : -1;
    FILETIME due{relative.LowPart, static_cast<DWORD>(relative.HighPart)};
    s.armed = true;
    SetThreadpoolTimer(s.timer, &due, 0, 0);
}

void WindowsTimer::stop() {
    auto& s = *state_;
    if (!s.stopping) {
        s.stopping = true;
        SetThreadpoolTimer(s.timer, nullptr, 0, 0);
        SubmitThreadpoolWork(s.drain);
    }
}

bool WindowsTimer::stopped() const {
    const auto result = WaitForSingleObject(state_->quiet, 0);
    if (result == WAIT_FAILED) {
        throw Failure{Error::InternalError, "Unable to query timer revocation"};
    }
    return result == WAIT_OBJECT_0;
}

bool WindowsTimer::submitted() const noexcept {
    return state_->submitted.load(std::memory_order_acquire);
}

}  // namespace novaclr::pal
