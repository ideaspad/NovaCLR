#ifndef NOVACLR_INTERP_SLOT_CODE_H
#define NOVACLR_INTERP_SLOT_CODE_H

#include "ir/checked.h"

#include <cstdint>
#include <vector>

namespace novaclr::interp {

// Owned by the prepared method, immutable after publication. PCs count
// 8-byte units. A wide instruction's second unit has no IL position.
struct SlotCode {
    std::uint32_t argument_count = 0;
    std::uint32_t local_count = 0;
    std::uint32_t slot_count = 0;
    bool init_locals = false;
    std::vector<std::uint64_t> units;
    std::vector<std::uint32_t> il_offsets;
    std::vector<std::uint32_t> constants;
    bool returns_value = true;
    // Checked before publication. Only Op::Managed uses y as a site index.
    std::vector<ir::ManagedSite> sites;
    // Empty for methods without switches. Otherwise a site-indexed directory
    // followed by switch destinations in selector order, in 8-byte units.
    std::vector<std::uint32_t> switch_pcs;
    std::vector<ir::ExceptionRegion> regions;
    std::vector<ir::ValueType> locals;
    // The selected branch is a Br or Nop. Preserve its original predicate,
    // facts and both IL successors even when the other block has no slot PC.
    std::vector<ir::BranchProof> proofs;
};

struct SlotInstruction {
    ir::Op op;
    std::uint32_t x, y, z, next;
};

// Encode only verified IR. Nothing escapes until the reverse check passes.
SlotCode encode(const ir::CheckedMethod& method);
void verify_encoding(const ir::CheckedMethod& method, const SlotCode& code);

// Restore raw constant bits and absolute branch PCs. next is the first
// unit after this instruction, including when it has no fallthrough.
SlotInstruction decode(const SlotCode& code, std::uint32_t pc);

// Exact lookup for validated EH targets. Fails on missing IL boundaries.
std::uint32_t pc_for_il(const SlotCode& code, std::uint32_t il_offset);

// For an already charged, decoded switch. Out-of-range selectors, including
// negative i32 bit patterns, fall through to the physical continuation.
std::uint32_t switch_target(const SlotCode& code, const SlotInstruction& ins,
                            std::uint32_t selector);

// Retained auxiliary storage, excluding sizeof(SlotCode) and units.
std::uint64_t side_table_bytes(const SlotCode& code) noexcept;

}  // namespace novaclr::interp

#endif
