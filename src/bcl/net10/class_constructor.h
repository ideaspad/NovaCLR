#ifndef NOVACLR_BCL_NET10_CLASS_CONSTRUCTOR_H
#define NOVACLR_BCL_NET10_CLASS_CONSTRUCTOR_H

#include "ir/checked.h"
#include "types/instantiation.h"

#include <vector>

namespace novaclr::bcl::net10 {

// The two overloads have different contracts. Only a verified, nonescaping
// token chain may call the public wrapper. The private QCall is confined
// to the wrapper's original IL_0023.
bool is_class_constructor_wrapper(const types::InstantiationTable& table, types::MethodId method);
bool is_class_constructor_qcall_site(const types::InstantiationTable& table, types::MethodId caller,
                                     types::MethodId target, std::uint32_t offset);

// Applicable only inside the approved wrapper, never a global method fact.
ir::Fact fold_class_constructor(const types::InstantiationTable& table, const ir::ManagedBinding& binding);

// Called after verification, before call graph expansion. All returned type
// IDs require explicit initializer preparation, even with BeforeFieldInit.
std::vector<types::TypeId> project_class_constructors(types::InstantiationTable& table,
                                                      types::MethodId caller,
                                                      ir::CheckedMethod& checked);

}  // namespace novaclr::bcl::net10

#endif

