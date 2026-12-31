#ifndef NOVACLR_BCL_NET10_ARRAY_TYPE_QUERY_H
#define NOVACLR_BCL_NET10_ARRAY_TYPE_QUERY_H

#include "ir/checked.h"
#include "types/instantiation.h"

namespace novaclr::bcl::net10 {

// Only a same-block, unaliased GetType/ldtoken/GetTypeFromHandle/inequality
// use may consume a rooted vector directly. All four IL positions remain.
void project_array_type_queries(types::InstantiationTable& table, types::MethodId caller,
                                ir::CheckedMethod& method);

}  // namespace novaclr::bcl::net10

#endif
