#ifndef NOVACLR_BCL_NET10_CONFIGURATION_FACTS_H
#define NOVACLR_BCL_NET10_CONFIGURATION_FACTS_H

#include "types/instantiation.h"

namespace novaclr::bcl::net10 {

// Only for the closed, unconfigured profile. Every matching live field
// must be prepared as immutable_null. Reject every store and writable
// address, including those reached by other plans sharing this state.
bool configuration_null(types::InstantiationTable& table, types::FieldId field);

// The pinned ordinary CoreLib defaults to true without a switch. A runtime
// that only executes existing IL cannot advertise dynamic code by default.
void validate_feature_probe(types::InstantiationTable& table, types::MethodId method);

}  // namespace novaclr::bcl::net10

#endif
