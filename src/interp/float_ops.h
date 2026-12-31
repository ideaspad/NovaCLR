#ifndef NOVACLR_INTERP_FLOAT_OPS_H
#define NOVACLR_INTERP_FLOAT_OPS_H

#include <cstdint>

namespace novaclr::interp {

struct SlotInstruction;

// Called only by the slot machine after the original instruction was charged.
// Returns the next slot PC. Floating values never leave the raw word frame.
std::uint32_t execute_floating(const SlotInstruction& instruction, std::uint64_t* slots);

}  // namespace novaclr::interp

#endif
