#ifndef NOVACLR_AOT_MANAGED_IR_H
#define NOVACLR_AOT_MANAGED_IR_H

#include "ir/checked.h"

#include <cstdint>
#include <vector>

namespace novaclr::aot {

// Physical frame slots match IR positions. External entries are restricted to
// fresh activation, completed VM transfers, and validated EH destinations.
std::vector<bool> managed_resume_points(const ir::CheckedMethod& method);

// Canonical in-process comparison data, never a portable method identity.
// The enclosing package binds the corresponding image and closed type IDs.
std::vector<std::uint32_t> describe_managed_ir(const ir::CheckedMethod& method);

}  // namespace novaclr::aot

#endif
