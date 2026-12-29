#ifndef NOVACLR_VM_TYPED_NULLABLE_ENUM_H
#define NOVACLR_VM_TYPED_NULLABLE_ENUM_H

#include "vm/typed/enum_bind.h"
#include "vm/typed/numeric_query.h"

namespace novaclr::vm::typed {

// Keep the local enum TypeDef in each value, array and borrowed address.
// Numeric queries identify primitive payloads by their short element tags.
inline bool local_nullable_enum(Type type) {
    return (type.token >> 24) == 2 &&
           (type.kind == Kind::NullableNumeric || type.kind == Kind::NullableIntegerArray ||
            type.kind == Kind::NullableNumericAddress);
}

// Local enum boxes share the primitive payload storage, but the TypeDef
// remains the authority for casts, nullable unboxing and equality.
inline Kind enum_box_storage(const Plan& plan, Type type) {
    if ((type.token >> 24) != 2) return Kind::Void;
    const auto found = plan.enum_underlying.find(type.token);
    if (found == plan.enum_underlying.end()) return Kind::Void;
    return type.kind == Kind::NullableNumeric || type.kind == found->second ? found->second : Kind::Void;
}

inline Type nullable_integer_array(Type type) {
    if (type.kind == Kind::NullableNumeric && local_nullable_enum(type))
        return {Kind::NullableIntegerArray, type.token};
    return numeric_query::nullable_array(type);
}

}  // namespace novaclr::vm::typed

#endif
