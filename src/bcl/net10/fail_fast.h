#ifndef NOVACLR_BCL_NET10_FAIL_FAST_H
#define NOVACLR_BCL_NET10_FAIL_FAST_H

#include "ir/checked.h"
#include "types/instantiation.h"

namespace novaclr::bcl::net10 {

// These two trusted, non-escaping wrappers can only reach a refusal.
// No native pointer or external call is produced.
bool terminal_wrapper(const types::InstantiationTable& table, types::MethodId caller);
ir::CheckedMethod verify_terminal_wrapper(types::InstantiationTable& table,
                                           types::MethodId caller, types::MethodId& next);

}  // namespace novaclr::bcl::net10

#endif
