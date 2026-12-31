#ifndef NOVACLR_BCL_NET10_ARGUMENT_FRAMES_H
#define NOVACLR_BCL_NET10_ARGUMENT_FRAMES_H

#include "ir/checked.h"
#include "types/instantiation.h"

namespace novaclr::bcl::net10 {

// min_optional is a lower bound across every admitted call of this method.
// Zero denotes no bound. An unsupported flow gives no additional facts.
void prove_argument_frames(types::InstantiationTable& table, types::MethodId current,
                           ir::CheckedMethod& checked, std::uint32_t min_optional);

bool argument_nonzero(types::InstantiationTable& table, types::MethodId current,
                      const std::vector<ir::Fact>& inputs, ir::ManagedOp op,
                      std::uint32_t token, std::uint32_t offset);

}  // namespace novaclr::bcl::net10

#endif
