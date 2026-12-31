#ifndef NOVACLR_BCL_NET10_MANAGED_SERVICES_H
#define NOVACLR_BCL_NET10_MANAGED_SERVICES_H

#include "service_catalog.h"

namespace novaclr::ir {
struct ManagedSite;
}

namespace novaclr::vm {
class ManagedValues;
class ManagedHeap;
}

namespace novaclr::types {
class LayoutTable;
}

namespace novaclr::bcl::net10 {

// Verified static service call only. No collection, blocking or callbacks.
// The VM retains the active frame and handles explicit collection separately.
void execute_service(const ir::ManagedSite& site, vm::ManagedValues& values,
                     vm::ManagedHeap& heap, types::LayoutTable& layouts, bool* atomic_store = nullptr,
                     std::uint32_t caller = 0);

}  // namespace novaclr::bcl::net10

#endif
