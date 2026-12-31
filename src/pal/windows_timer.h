#ifndef NOVACLR_PAL_WINDOWS_TIMER_H
#define NOVACLR_PAL_WINDOWS_TIMER_H

#include <cstdint>
#include <memory>

// This adapter has only been validated against Windows x64 threadpool APIs.
// The Wasm host may support signing callbacks without providing a timer.
#if defined(_WIN32) && !defined(__EMSCRIPTEN__) && (defined(_M_X64) || defined(__x86_64__))
#define NOVACLR_HAS_WINDOWS_TIMER 1
#else
#define NOVACLR_HAS_WINDOWS_TIMER 0
#endif

struct _TP_POOL;

namespace novaclr::pal {

// Internal one-shot source. The optional, borrowed delivery pool must
// outlive this timer. The stop worker always uses the Windows default pool.
class WindowsTimer final {
public:
    using Notify = void (*)(void*) noexcept;
    WindowsTimer(Notify notify, void* data, _TP_POOL* delivery_pool);
    ~WindowsTimer();
    WindowsTimer(const WindowsTimer&) = delete;
    WindowsTimer& operator=(const WindowsTimer&) = delete;

    void arm(std::uint32_t delay_ms);
    void stop();
    bool stopped() const;
    bool submitted() const noexcept;

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace novaclr::pal

#endif
