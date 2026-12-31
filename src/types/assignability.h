#ifndef NOVACLR_TYPES_ASSIGNABILITY_H
#define NOVACLR_TYPES_ASSIGNABILITY_H

#include "instantiation.h"

namespace novaclr::types {

// Both IDs must belong to this table. No implicit boxing, stack-width
// normalization, numeric conversion or null sentinel is implied.
bool compatible(InstantiationTable& table, TypeId actual, TypeId expected);

// Fallback for two already-validated reference stack values after neither
// directed conversion holds. Returns zero when no nominal join is proven.
// No boxing or inference of a writable array element is permitted.
TypeId common_reference(InstantiationTable& table, TypeId left, TypeId right);

// For an object with the supplied runtime type, including boxed values.
bool can_cast(InstantiationTable& table, TypeId actual, TypeId expected);

// A constrained call may use a byref-like receiver directly. The resolved
// dispatch action must still reject any path that would box such a value.
bool constrained_receiver(InstantiationTable& table, TypeId actual, TypeId declaration);

// Closed InterfaceImpl declarations in metadata order, excluding inherited
// interfaces not mentioned on this exact declaration.
std::vector<TypeId> direct_interfaces(InstantiationTable& table, TypeId owner);

bool is_byref_like(const InstantiationTable& table, TypeId type);

// Underlying CLI primitive element (0x02..0x0d, 0x18, 0x19) if id is an enum
// declaration (closed or open, e.g. Outer<>.NestedEnum), or 0 otherwise
// (including System.Enum itself, primitives, structs, classes, arrays, interfaces).
std::uint8_t enum_underlying_element(const InstantiationTable& table, TypeId id);

// Pure-const finalizer queries matching LayoutTable::finalizer_slot semantics
// without mutating table or requiring LayoutTable.
bool has_finalizer_override(const InstantiationTable& table, TypeId type);
bool is_finalizer_method(const InstantiationTable& table, MethodId method);

// True iff type is one of the five closed single-argument CoreLib generic
// interfaces projected onto single-dimensional zero-based arrays (SZArray):
// IList<T>, ICollection<T>, IEnumerable<T>, IReadOnlyList<T>, IReadOnlyCollection<T>.
bool is_szarray_generic_interface(const InstantiationTable& table, TypeId type);
// Full CustomAttribute row tokens. The caller must validate the attribute's
// constructor signature and payload before consuming its arguments.
std::vector<std::uint32_t> core_type_attributes(const InstantiationTable& table, TypeId type,
                                                std::string_view name_space, std::string_view name);

std::vector<std::uint32_t> core_method_attributes(const InstantiationTable& table, MethodId method,
                                                  std::string_view name_space, std::string_view name);

std::vector<std::uint32_t> core_field_attributes(const InstantiationTable& table, FieldId field,
                                                 std::string_view name_space, std::string_view name);

// Verify a complete group before granting any caller execution rights.
// No query initializes a type or publishes its candidate relationships.
void validate_constraints(InstantiationTable& table, TypeId type);
void validate_method_constraints(InstantiationTable& table, MethodId method);

}  // namespace novaclr::types

#endif
