#ifndef NOVACLR_VM_NUMERICS_WIDE_H
#define NOVACLR_VM_NUMERICS_WIDE_H

#include "ir/program.h"

#include <cstdint>

namespace novaclr::vm::numerics {

enum class Width : uint8_t { I32 = 32, I64 = 64 };
enum class Fault : uint8_t { None, Overflow, DivideByZero, Unsupported };

struct Integer {
    Width width;
    uint64_t bits;  // Upper 32 bits must be clear for I32, even for negative values.
};

// Evaluate a verified wide integer instruction, preserving out on any fault.
// Comparisons and conditional branch predicates produce I32 (0 or 1).
// Checked uses the original CLI opcode. For conversions use convert_integer.
[[nodiscard]] Fault evaluate_wide(ir::Op op, uint64_t left, uint64_t right,
                                  uint32_t immediate, Integer& out) noexcept;

// CLI conversion from an I4/I8 stack slot. Source signedness is selected by
// the opcode, not the slot. Native integer width belongs to the target.
[[nodiscard]] Fault convert_integer(uint32_t opcode, Integer source, Width native_width,
                                    Integer& out) noexcept;

}  // namespace novaclr::vm::numerics
#endif
