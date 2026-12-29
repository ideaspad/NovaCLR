#ifndef NOVACLR_VM_TYPED_INTERPOLATION_SCOPE_H
#define NOVACLR_VM_TYPED_INTERPOLATION_SCOPE_H

#include "metadata/generic_constraints.h"
#include "vm/typed/generic.h"
#include "vm/typed/interpolated.h"

namespace novaclr::vm::typed {

// The handler's MethodSpec and the constrained interface's TypeSpec both
// resolve variables in the original declaring type and method scopes.
inline metadata::GenericScope interpolation_scope(const Module& source, const Function& caller) {
    using metadata::ParseError;
    const auto& tables = source.tables;
    const auto row = caller.method ? caller.method->token & 0xffffffu : 0;
    if (caller.origin || !row || row > source.image.methods.size() || &source.image.methods[row - 1] != caller.method)
        throw ParseError{3, 0, "invalid interpolation caller"};
    const auto owner = caller.method->token;
    const auto scope = metadata::method_definition_scope(tables, owner);
    if (caller.declaring_arguments.size() != scope.type_arity || caller.method_arguments.size() != scope.method_arity)
        throw ParseError{5, caller.method->signature_offset, "invalid interpolation caller scope"};
    if (scope.type_arity > 64 || scope.method_arity > 64)
        throw ParseError{7, caller.method->signature_offset, "interpolation caller arity limit"};
    return scope;
}

inline metadata::TypeNode interpolation_argument(const Module& source, const Function& caller,
                                                  const metadata::TypeNode& variable) {
    using metadata::ParseError;
    using E = metadata::ElementType;
    const auto nodes = [&](const std::vector<Type>& arguments) {
        std::vector<metadata::TypeNode> projected;
        projected.reserve(arguments.size());
        for (const auto type : arguments) {
            auto node = generic_argument_node(source, type);
            if (generic_argument_type(source, node) != type)
                throw ParseError{5, variable.file_offset, "inconsistent interpolation type argument"};
            projected.push_back(std::move(node));
        }
        return projected;
    };
    const auto types = nodes(caller.declaring_arguments);
    const auto methods = nodes(caller.method_arguments);
    metadata::validate_generic_method_constraints(source.pe, source.tables, caller.method->token, types, methods);
    return (variable.kind == E::Var ? types : methods).at(variable.variable);
}

// Recover the exact MemberRef and operation from the physical MethodSpec.
// The planner and verifier each close it in the caller's original scope.
inline uint32_t interpolation_member(const Module& source, uint32_t token, const Function& caller, Call& result) {
    using E = metadata::ElementType;
    const auto scope = interpolation_scope(source, caller);
    const auto& tables = source.tables;
    const auto owner = caller.method->token;
    const auto spec = metadata::read_method_spec(source.pe, tables, token, scope);
    if (spec.method_token >> 24 != 10 || spec.arguments.size() != 1) return 0;
    const auto& variable = spec.arguments.front();
    if (variable.kind != E::Var && variable.kind != E::MethodVar) return 0;
    const auto member = spec.method_token & 0xffffffu;
    const auto name = tables.string(tables.get(10, member, 1));
    if (name != "AppendFormatted") return 0;
    const auto argument = interpolation_argument(source, caller, variable);
    if (argument.type_token || !argument.children.empty() ||
        ((argument.kind < E::Boolean || argument.kind > E::U8) && argument.kind != E::String)) return 0;
    const auto tag = static_cast<uint8_t>(argument.kind);
    const auto signature = tables.blob(tables.get(10, member, 2));
    const BindingRequest request{source, token, owner, tables.get(10, member, 0), name,
                                 Shape(source, signature), true, false, 1, tag};
    if (!bind_interpolated(request, result) ||
        (result.owner.kind != Kind::Interpolated && result.owner.kind != Kind::WriteHandler)) return 0;
    return spec.method_token;
}

}  // namespace novaclr::vm::typed

#endif
