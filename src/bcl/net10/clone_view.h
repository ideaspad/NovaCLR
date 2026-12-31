#ifndef NOVACLR_BCL_NET10_CLONE_VIEW_H
#define NOVACLR_BCL_NET10_CLONE_VIEW_H

#include "service_catalog.h"
#include "ir/checked.h"
#include "types/instantiation.h"

#include <optional>

namespace novaclr::bcl::net10 {

// The only preserved identities are a rooted local address and a managed
// object. No managed program is handed a native handle or descriptor.
struct CloneView {
    bool size_query = false;
    ir::ValueType object, byte, flag, u32, u16;

    std::optional<ir::ManagedBinding> binding(types::InstantiationTable& table, types::MethodId caller,
        ir::ManagedOp op, std::uint32_t token, std::uint32_t offset) const;
    void lower(ir::CheckedMethod& code) const;
};

std::optional<CloneView> prove_clone(types::InstantiationTable& table, types::MethodId caller);
bool clone_service(Service service) noexcept;
bool clone_site(const types::InstantiationTable& table, types::MethodId caller, const ir::ManagedSite& site);

}  // namespace novaclr::bcl::net10

#endif
