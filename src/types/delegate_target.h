#ifndef NOVACLR_TYPES_DELEGATE_TARGET_H
#define NOVACLR_TYPES_DELEGATE_TARGET_H

#include "instantiation.h"

namespace novaclr::types {

class LayoutTable;

struct DelegateShape {
    TypeId owner;
    MethodId constructor;
    MethodId invoke;
};

// Scope-local closed IDs only. Recognition establishes exact base identity.
// Constructors and Invoke require the separately validated runtime shape.
bool is_delegate_type(InstantiationTable& table, TypeId owner);
DelegateShape delegate_shape(InstantiationTable& table, TypeId owner);

struct DelegateLayout {
    DelegateShape shape;
    std::uint32_t receiver_offset;
    std::uint32_t method_offset;
    std::uint32_t auxiliary_offset;
    std::uint32_t list_offset;
    std::uint32_t count_offset;
};

bool is_delegate_storage_owner(InstantiationTable& table, TypeId owner);
// A positive result describes a private read only. Ordinary CLI access
// checks still apply. This does not authorize stores, addresses or calls.
bool reads_invocation_storage(InstantiationTable& table, LayoutTable& layouts,
                              MethodId caller, FieldId field);
DelegateLayout delegate_layout(InstantiationTable& table, LayoutTable& layouts, TypeId owner);
void validate_delegate_layout(InstantiationTable& table, LayoutTable& layouts, TypeId owner);

enum class DelegateBinding { OpenStatic, ClosedInstance, ClosedStatic, OpenInstance };

// A zero receiver is a literal null. Target arity determines whether a
// null is a bound static argument or no argument. A virtual method load
// resolves its actual target at ldvirtftn, never at Invoke.
DelegateBinding delegate_binding(InstantiationTable& table, const DelegateShape& shape,
                                 MethodId declaration, TypeId receiver, bool virtual_lookup);

void validate_delegate_target(InstantiationTable& table, const DelegateShape& shape,
                              MethodId declaration, TypeId receiver, bool virtual_lookup);

}  // namespace novaclr::types

#endif
