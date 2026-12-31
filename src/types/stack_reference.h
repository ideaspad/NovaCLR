#ifndef NOVACLR_TYPES_STACK_REFERENCE_H
#define NOVACLR_TYPES_STACK_REFERENCE_H

#include "assignability.h"

namespace novaclr::types {

// Called only for two verified Kind::Ref stack operands, after both
// directional assignment checks failed. A value TypeId in that position
// describes a box, not an unboxed stack primitive. The verifier must
// still check each original operand against the resulting class.
inline TypeId common_stack_reference(InstantiationTable& table, TypeId left, TypeId right) {
    const auto core = table.scope().core_library();
    if (!left || !right || !core) return 0;
    const auto anchor = [&](TypeId id) -> TypeId {
        const auto& type = table.type(id);
        if (type.open_definition) return 0;
        if (!table.is_value_type(id)) return id;
        if (!type.definition.token || type.element == 1 || is_byref_like(table, id)) return 0;
        // box Nullable<T> already becomes null or a box of T. A type test
        // mentioning Nullable<T> is not proof of a distinct boxed carrier.
        if (type.arguments.size() == 1 &&
            type.definition == table.scope().find_type(*core, "System", "Nullable`1")) return 0;
        const auto base = table.base_type(id);
        if (base != table.core_type("ValueType") && base != table.core_type("Enum")) return 0;
        return base;
    };
    const auto a = anchor(left);
    const auto b = anchor(right);
    return a && b ? common_reference(table, a, b) : 0;
}

}  // namespace novaclr::types

#endif
