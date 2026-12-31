#include "static_dispatch.h"

#include "assignability.h"
#include "dispatch_map.h"

namespace novaclr::types {

MethodId resolve_static_interface(InstantiationTable& table, TypeId receiver, MethodId declaration) {
    const auto& slot = table.method(declaration);
    if (!table.scope().core_library()) {
        throw Failure{Error::ResolutionFailed, "Static interface calls require a verified core library",
                      unknown_offset, unknown_offset, slot.definition.token};
    }
    validate_constraints(table, receiver);
    validate_method_constraints(table, declaration);
    const auto target = resolve_dispatch(table, declaration, receiver, DispatchKind::StaticInterface);
    validate_method_constraints(table, target.method);
    return target.method;
}

}  // namespace novaclr::types
