#ifndef NOVACLR_BCL_NET10_ATOMIC_VIEW_H
#define NOVACLR_BCL_NET10_ATOMIC_VIEW_H

#include "ir/checked.h"
#include "types/instantiation.h"

namespace novaclr::bcl::net10 {

// Candidate only. Publication requires validation of every actual consumer.
bool atomic_reference_view(types::InstantiationTable& table, const ir::ManagedBinding& binding);
bool atomic_integer_view(const types::InstantiationTable& table, types::MethodId caller,
                         const ir::ManagedBinding& binding,
                         std::uint32_t pointer_bytes = sizeof(std::uintptr_t));
bool atomic_read_caller(const types::BindingScope& scope, types::Definition caller);
bool atomic_read_cas_target(const types::BindingScope& scope, types::Definition caller,
                            types::Definition target);
void validate_atomic_views(const types::InstantiationTable& table, types::MethodId caller,
                           const ir::CheckedMethod& checked);
void validate_atomic_views(const types::InstantiationTable& table, types::MethodId caller,
                           const ir::CheckedMethod& checked, std::uint32_t pointer_bytes);

}  // namespace novaclr::bcl::net10

#endif
