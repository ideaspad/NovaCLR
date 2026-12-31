#ifndef NOVACLR_VM_ATOMIC_ACCESS_H
#define NOVACLR_VM_ATOMIC_ACCESS_H

#include <cstdint>

namespace novaclr::vm {

class ManagedValues;

enum class AtomicOp { Read, Write, Exchange, CompareExchange, ExchangeAdd };

// The entire operation runs under the VM's exclusive execution lease.
// No other heap access, callback, poll, collection or lease handoff may
// interleave. Slots are [byref, value?, comparand?]. The result is the
// previous value, except Write has no result. True denotes a committed store.
bool atomic_reference(AtomicOp op, ManagedValues& values, std::uint32_t source, std::uint32_t destination);
bool atomic_bits(AtomicOp op, ManagedValues& values, std::uint32_t source,
                 std::uint32_t destination, std::uint32_t width);
void atomic_barrier() noexcept;

}  // namespace novaclr::vm

#endif
