#ifndef NOVACLR_RUNTIME_CONTEXT_SLOT_H
#define NOVACLR_RUNTIME_CONTEXT_SLOT_H

#include "lifecycle.h"

#include <cstdint>

namespace novaclr::runtime {

// Slot transitions are serialized by the registry. The caller supplies the
// current thread's token, never a system thread id that could be recycled.
class ContextSlot final {
public:
    static constexpr std::uint64_t max_generation = (UINT64_C(1) << 56) - 1;
    explicit constexpr ContextSlot(std::uint64_t last_generation = 0) noexcept
        : generation_(last_generation) {}

    SlotStatus create(std::uint64_t& owner, std::uint64_t& result) noexcept;
    SlotStatus validate(std::uint64_t owner, std::uint64_t handle) const noexcept;
    SlotStatus close(std::uint64_t& owner, std::uint64_t handle) noexcept;

private:
    static constexpr std::uint64_t context_tag = UINT64_C(1) << 56;
    std::uint64_t generation_;
    bool active_ = false;
};

}  // namespace novaclr::runtime

#endif
