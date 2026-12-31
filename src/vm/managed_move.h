#ifndef NOVACLR_VM_MANAGED_MOVE_H
#define NOVACLR_VM_MANAGED_MOVE_H

#include <cstdint>

namespace novaclr::vm {

class ManagedAddress;

// Internal service boundary only. The caller proves nominal compatibility,
// roots both owners for the full call, and retains pinned borrows for the
// raw QCall. This operation cannot suspend or create a new root.
// with_barrier=true consumes one batch chosen by CoreLib (at most 16 KiB).
// The false case rejects all object slots and managed addresses.
void buffer_move(const ManagedAddress& destination, const ManagedAddress& source,
                 std::uint64_t byte_count, bool with_barrier);

// Non-suspending, reference-free clear for a verified buffer service.
// The caller owns the same root and pin obligations as for a raw move.
void buffer_clear(const ManagedAddress& destination, std::uint64_t byte_count);

}  // namespace novaclr::vm

#endif
