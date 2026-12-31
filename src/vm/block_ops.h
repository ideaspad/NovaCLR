#ifndef NOVACLR_VM_BLOCK_OPS_H
#define NOVACLR_VM_BLOCK_OPS_H

#include "managed_values.h"

namespace novaclr::vm {

// Each operation is one bounded, non-interruptible step. The caller keeps
// both borrowed addresses rooted across the stop preceding that step.
void copy_block(const ManagedAddress& destination, const ManagedAddress& source,
                std::uint64_t count, std::uint8_t unaligned);
void init_block(const ManagedAddress& destination, std::uint8_t value,
                std::uint64_t count, std::uint8_t unaligned);
// Preflight the non-null operand before reporting a managed null fault.
void check_copy_peer(const ManagedAddress& address, const types::ManagedLayout& layout, bool writing);
void copy_object(const ManagedAddress& destination, const ManagedAddress& source,
                 const types::ManagedLayout& layout);
void check_alignment(const ManagedAddress& address, std::uint32_t alignment);

}  // namespace novaclr::vm

#endif
