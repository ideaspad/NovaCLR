#ifndef NOVACLR_BCL_NET10_PINNED_MOVE_H
#define NOVACLR_BCL_NET10_PINNED_MOVE_H

#include "base/kernel.h"
#include "ir/checked.h"
#include "types/instantiation.h"

#include <optional>
#include <vector>

namespace novaclr::bcl::net10 {

// The original offsets and instruction charges survive projection. Only
// managed borrows reach the single verified QCall. No pointer escapes.
class PinnedMoveProof {
public:
    Bytes il() const noexcept {
        return {il_.data(), static_cast<std::uint32_t>(il_.size())};
    }
    ir::ManagedBinding binding(ir::ManagedOp op, std::uint32_t token, std::uint32_t offset) const;
    void validate(const ir::CheckedMethod& checked) const;

private:
    PinnedMoveProof() = default;
    friend std::optional<PinnedMoveProof> prove_pinned_move(types::InstantiationTable&,
                                                            types::MethodId);
    std::vector<std::uint8_t> il_;
    ir::ManagedBinding target_;
    std::uint32_t token_ = 0;
    std::uint32_t offset_ = 0;
};

std::optional<PinnedMoveProof> prove_pinned_move(types::InstantiationTable& table,
                                                 types::MethodId caller);

}  // namespace novaclr::bcl::net10

#endif
