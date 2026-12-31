#ifndef NOVACLR_BCL_NET10_ASSEMBLY_QUERY_H
#define NOVACLR_BCL_NET10_ASSEMBLY_QUERY_H

#include "ir/checked.h"
#include "types/instantiation.h"

namespace novaclr::bcl::net10 {

ir::Fact fold_assembly(const types::InstantiationTable& table, types::MethodId caller,
                       const ir::ManagedBinding& binding, std::uint32_t count);
bool assembly_site(const types::InstantiationTable& table, types::MethodId caller,
                   const ir::ManagedSite& site);

}  // namespace novaclr::bcl::net10

#endif
