#ifndef NOVACLR_IL_EH_VERIFY_H
#define NOVACLR_IL_EH_VERIFY_H

#include "il/decode.h"
#include "ir/checked.h"

#include <vector>

namespace novaclr::il {

// Requires the whole result of decode() and bound catch types. Validates
// lexical nesting and all explicit and fall-through edges, including dead IL.
// The typed verifier supplies the implicit entry stacks separately.
void verify_regions(const std::vector<Decoded>& code, const std::vector<ir::ExceptionRegion>& regions);

}  // namespace novaclr::il

#endif
