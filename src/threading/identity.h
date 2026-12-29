#ifndef NOVACLR_THREADING_IDENTITY_H
#define NOVACLR_THREADING_IDENTITY_H

#include <atomic>
#include <cstdint>
#include <stdexcept>

namespace novaclr::threading {

namespace identity_detail {

// The counter only allocates numbers. Scheduling and heap access are
// synchronized separately. Keep the last-issued value on exhaustion.
inline std::uint32_t reserve(std::atomic<std::uint32_t>& issued) noexcept {
    auto last = issued.load(std::memory_order_relaxed);
    while (last < INT32_MAX) {
        if (issued.compare_exchange_weak(last, last + 1, std::memory_order_relaxed)) {
            return last + 1;
        }
    }
    return 0;
}

}  // namespace identity_detail

// Identity follows the executing thread across nested calls, context changes
// and reattachment. Never capture it as part of a logical ExecutionContext.
// Zero indicates exhaustion and must never be used as a key or owner.
[[nodiscard]] inline std::uint32_t managed_thread_id() noexcept {
    static std::atomic<std::uint32_t> issued{0};
    static thread_local const auto id = identity_detail::reserve(issued);
    return id;
}

[[nodiscard]] inline std::uint32_t require_thread_id() {
    const auto id = managed_thread_id();
    if (!id) {
        throw std::overflow_error("managed thread identity limit");
    }
    return id;
}

}  // namespace novaclr::threading

#endif
