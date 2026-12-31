#ifndef NOVACLR_TOOLS_AOT_KERNEL_EMIT_H
#define NOVACLR_TOOLS_AOT_KERNEL_EMIT_H

#include "ir/checked.h"

#include <cstdint>
#include <string>

namespace novaclr::aot {

// Borrows the verified scalar IR. The ordinal only names the generated symbol.
// Its identity and calling protocol must be checked separately before binding.
std::string emit_cpp(const ir::CheckedMethod& method, std::uint32_t index);

// Emits ncr_mixed_<index> with the ABI from aot/mixed.h. The VM owns the
// physical frame, managed values, initialization, budget and EH search.
// Every reference-bearing action returns to that driver via Stop::Managed.
std::string emit_mixed_cpp(const ir::CheckedMethod& method, std::uint32_t index,
                           bool internal_linkage = false);

}  // namespace novaclr::aot

#endif
