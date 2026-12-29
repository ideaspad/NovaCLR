#ifndef NOVACLR_VM_TYPED_GENERIC_MATRIX_H
#define NOVACLR_VM_TYPED_GENERIC_MATRIX_H

#include "vm/typed/array_identity.h"
#include "vm/typed/generic.h"

namespace novaclr::vm::typed {

// A scalar's stack width does not identify an array element. In particular,
// Boolean, UInt32 and Int32 all have I32 evaluation slots.
inline Type matrix_projection(const Module& module, const metadata::TypeNode& element, uint32_t rank) {
    using E = metadata::ElementType;
    if (!rank || rank > 32 || !element.children.empty()) return {};
    if (element.kind == E::Object) return object_matrix_type(rank);
    if (element.kind == E::Class && local_reference_vector(module.classes, element.type_token) != Type{})
        return reference_matrix_type(element.type_token, rank);
    if (element.kind == E::ValueType && rank > 1 && element.type_token >> 24 == 2 &&
        module.type(element.type_token).kind == Kind::Struct) {
        return struct_matrix_type(element.type_token, rank);
    }
    for (const auto& item : array_identities) {
        if (item.element != static_cast<uint8_t>(element.kind)) continue;
        if (rank > 1 && (item.element_kind == Kind::I32 || item.element_kind == Kind::I64 ||
                         item.element_kind == Kind::U64)) return matrix_type(item.element_kind, rank);
        return {Kind::TypeHandle, matrix_id(item.element, rank)};
    }
    return {};
}

// Re-read the original TypeSpec in the enclosing two scopes. A single
// metadata row may appear in many specializations of one generic body.
inline Type scoped_matrix(const Module& module, uint32_t token, const std::vector<Type>& methods,
                          const std::vector<Type>& owners) {
    using E = metadata::ElementType;
    if (token >> 24 != 27) return {};
    const auto& tables = module.tables;
    Shape head(module, tables.blob(tables.get(27, token & 0xffffffu, 0)));
    const auto array = head.take({0x14});
    if (!head.take({0x13}) && !head.take({0x1e})) return {};
    const auto spec = metadata::read_type_spec(module.pe, tables, token,
        {static_cast<uint32_t>(owners.size()), static_cast<uint32_t>(methods.size())});
    const auto& node = array ? spec.type.children.at(0) : spec.type;
    const auto argument = (node.kind == E::Var ? owners : methods).at(node.variable);
    if (!array) return rectangular_type(argument) || struct_matrix_rank(argument) ? argument : Type{};
    if (spec.type.rank > 32) throw metadata::ParseError{5, spec.type.file_offset, "unsupported generic array rank"};
    const auto result = matrix_projection(module, generic_argument_node(module, argument), spec.type.rank);
    if (result == Type{}) throw metadata::ParseError{5, node.file_offset, "unsupported generic array element"};
    return result;
}

inline Type matrix_cast_spec(const Module& module, uint32_t token, const std::vector<Type>& methods,
                             const std::vector<Type>& owners) {
    const auto scoped = scoped_matrix(module, token, methods, owners);
    if (scoped != Type{}) return scoped;
    if ((token >> 24) != 27) return {};
    const auto& tables = module.tables;
    Shape head(module, tables.blob(tables.get(27, token & 0xffffffu, 0)));
    if (!head.take({0x14})) return {};
    const auto type = array_type_spec(module, token);
    if (struct_matrix_rank(type) || rectangular_type(type)) return type;
    if (type.kind == Kind::TypeHandle && variable_rank(type.token) && array_identity(type.token)) return type;
    return {};
}

}  // namespace novaclr::vm::typed

#endif
