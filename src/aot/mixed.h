#ifndef NOVACLR_AOT_MIXED_H
#define NOVACLR_AOT_MIXED_H

#include <cstdint>

namespace novaclr::aot {

// The generated body returns to the VM for all transfers. The operation
// is already charged except for Budget or Invalid. Resumption uses IR indices.
enum class Stop { Call, LoadStatic, StoreStatic, Ret, RetVoid, Budget, Invalid, Managed };
struct Action {
    Stop stop;
    std::uint32_t x, y, z, index, il_offset;
};

using Charge = bool (*)(void* user, std::uint32_t index, std::uint32_t il_offset) noexcept;
using MixedEntry = Action (*)(std::uint64_t* slots, std::uint32_t slot_count,
                              std::uint32_t resume_index, void* user, Charge charge) noexcept;

}  // namespace novaclr::aot

#endif
