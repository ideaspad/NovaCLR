#ifndef NOVACLR_TYPES_PINNED_LOCAL_H
#define NOVACLR_TYPES_PINNED_LOCAL_H

#include "instantiation.h"

namespace novaclr::types {

// Inspect the declaration before deciding whether its uses are supported.
// parameters[i] is the original IL local i. VAR/MVAR, wrappers, PINNED and
// custom modifiers retain their positions in the defining method's scope.
// This does not close storage, mark a value pinned or grant execution.
inline metadata::SignatureTree declared_locals(const InstantiationTable& table, MethodId method) {
    const auto definition = table.method(method).definition;
    const auto& image = table.scope().image(definition.image);
    const auto token = image.body(definition.token).local_signature;
    if (!token) {
        metadata::SignatureTree empty;
        empty.kind = metadata::SignatureKind::Local;
        return empty;
    }
    const auto& tables = image.tables();
    return metadata::parse_signature(tables.blob(tables.column(token, 0)), metadata::SignatureKind::Local);
}

}  // namespace novaclr::types

#endif
