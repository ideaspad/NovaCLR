#ifndef NOVACLR_BCL_NET10_ATOMIC_VIEW_H
#define NOVACLR_BCL_NET10_ATOMIC_VIEW_H

#include "ir/checked.h"
#include "types/instantiation.h"

namespace novaclr::bcl::net10 {

// Candidate only. Publication requires validation of every actual consumer.
bool atomic_reference_view(types::InstantiationTable& table, const ir::ManagedBinding& binding);
bool atomic_integer_view(const types::InstantiationTable& table, const ir::ManagedBinding& binding);
void validate_atomic_views(const types::InstantiationTable& table, types::MethodId caller,
                           const ir::CheckedMethod& checked);

}  // namespace novaclr::bcl::net10

#endif
