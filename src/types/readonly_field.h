#ifndef NOVACLR_TYPES_READONLY_FIELD_H
#define NOVACLR_TYPES_READONLY_FIELD_H

#include "assignability.h"

namespace novaclr::types {

// An initonly bit limits replacement of the stored reference. It does
// not constrain access through its target. C# marks that target separately.
inline bool is_read_only_referent(InstantiationTable& table, FieldId field) {
    const auto& member = table.field(field);
    if (table.type(member.value).element != 0x10) {
        return false;
    }
    const auto attrs = core_field_attributes(table, field, "System.Runtime.CompilerServices",
                                             "IsReadOnlyAttribute");
    if (attrs.empty()) {
        return false;
    }
    const auto& scope = table.scope();
    const auto image = member.definition.image;
    const auto& rows = scope.image(image).tables();
    const auto token = attrs.front();
    const auto coded = rows.column(token, 1);
    const auto ctor = scope.method(image, ((coded & 7) == 2 ? 0x06000000u : 0x0a000000u) | (coded >> 3));
    const auto sig = scope.image(ctor.image).method(ctor.token).signature;
    const auto blob = rows.blob(rows.column(token, 2));
    if (attrs.size() != 1 || sig.size != 3 || sig.data[0] != 0x20 || sig.data[1] || sig.data[2] != 1 ||
        blob.size != 4 || blob.data[0] != 1 || blob.data[1] || blob.data[2] || blob.data[3]) {
        throw Failure{Error::BadImage, "Invalid reference field readonly marker", unknown_offset,
                      unknown_offset, token, 0, image};
    }
    return true;
}

}  // namespace novaclr::types

#endif
