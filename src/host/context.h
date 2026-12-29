#ifndef NOVACLR_HOST_CONTEXT_H
#define NOVACLR_HOST_CONTEXT_H

#include <atomic>
#include <cstdint>

namespace novaclr::metadata {
struct Image;
struct Method;
}
namespace novaclr::vm {
class Registry;
}

namespace novaclr::host {

// Borrow only on the owner thread, until the context is destroyed. Call
// find_method before entering ExecutionScope, never from a nested invocation.
std::int32_t get_registry(std::uint64_t context, vm::Registry*& out) noexcept;
std::int32_t find_method(std::uint64_t context, std::uint64_t method,
                         const metadata::Image*& image_out,
                         const metadata::Method*& method_out) noexcept;

// A single slot serves the process. A smaller generation budget lets an
// isolated slot exercise retirement without recycling any public handle.
class ContextSlot {
public:
    explicit constexpr ContextSlot(std::uint64_t max_generations = UINT64_MAX / 2) noexcept
        : max_generations_(max_generations) {}

    std::int32_t create(std::uint64_t& out) noexcept;
    std::int32_t destroy(std::uint64_t handle) noexcept;

private:
    friend class ExecutionScope;
    friend std::int32_t get_registry(std::uint64_t, vm::Registry*&) noexcept;
    std::int32_t check_ready(std::uint64_t handle) const noexcept;

    // Even 2*n means closed after n lifetimes. Odd 2*n+1 is the next live
    // handle. Both transitions publish with a single atomic operation.
    std::atomic<std::uint64_t> state_{0};
    const std::uint64_t max_generations_;
    bool executing_ = false;  // Accessed only by the current owner.
};

// Stack-bound to the owner thread. Only successful entry restores Ready
// on scope exit, including when a future managed invocation unwinds.
class ExecutionScope {
public:
    explicit ExecutionScope(std::uint64_t handle) noexcept;
    ~ExecutionScope() noexcept;
    ExecutionScope(const ExecutionScope&) = delete;
    ExecutionScope& operator=(const ExecutionScope&) = delete;

    [[nodiscard]] std::int32_t status() const noexcept { return status_; }

private:
    const std::int32_t status_;
};

}  // namespace novaclr::host

#endif
