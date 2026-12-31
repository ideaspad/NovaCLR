#ifndef NOVACLR_BCL_NET10_ALIGNMENT_PROJECTION_H
#define NOVACLR_BCL_NET10_ALIGNMENT_PROJECTION_H

#include "ir/checked.h"
#include "types/instantiation.h"

#include <cstdint>
#include <vector>

namespace novaclr::bcl::net10 {

// Only this verified use of AsPointer can be represented as a native integer.
// Its value is the low six address bits. The original mask and return remain
// independently charged IL operations. A general pointer is never produced.
bool alignment_projection(types::InstantiationTable& table, types::MethodId caller,
                          types::MethodId target, std::uint32_t il_offset,
                          const std::vector<ir::Fact>& arguments);

}  // namespace novaclr::bcl::net10

#endif
