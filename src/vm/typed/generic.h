#ifndef NOVACLR_VM_TYPED_GENERIC_H
#define NOVACLR_VM_TYPED_GENERIC_H

#include "metadata/type_spec.h"
#include "vm/typed/plan.h"

#include <cstdint>
#include <vector>

namespace novaclr::metadata { struct ClosedMethodSpec; }

namespace novaclr::vm::typed {

// All tokens and previously closed arguments belong to this module.
// The method token alone does not identify an instantiation. Retain the
// two distinct scopes even when their ordinal indices or arguments match.
struct ClosedMethod {
    uint32_t method;
    std::vector<Type> arguments; // !!n
    std::vector<Type> declaring_arguments; // !n
    Signature signature;
    std::vector<Type> locals;
    // Empty if no narrowing is required. Otherwise the result followed by
    // each parameter, with an ECMA Boolean..U2 element tag or zero per slot.
    std::vector<uint8_t> storage{};
};

// A MethodSpec, or a MemberRef on a local constructed declaring type.
ClosedMethod close_method(const Module& module, uint32_t token,
                          const std::vector<Type>& caller_method_arguments = {},
                          const std::vector<Type>& caller_type_arguments = {});

// A callvirt MemberRef on a constructed local interface. A default body
// may belong to a more specific interface with a different !n projection.
ClosedMethod close_interface_slot(const Module& module, uint32_t member);
ClosedMethod close_interface_slot(const Module& module, uint32_t member,
                                  const std::vector<Type>& caller_method_arguments,
                                  const std::vector<Type>& caller_type_arguments,
                                  metadata::ClosedMethodSpec* binding = nullptr);

// Both newobj and a direct value .ctor call specialize the original IL body.
// The receiver carries the physical value or heap identity for this closure.
// Only a direct .ctor call on the verified base may supply a family owner.
ClosedMethod close_local_constructor(const Module& module, uint32_t token,
                                     const std::vector<Type>& method_arguments,
                                     const std::vector<Type>& declaring_arguments, ManagedCalls* images,
                                     uint32_t direct_base = 0);
ClosedMethod close_local_instance_method(const Module& module, uint32_t token,
                                         const std::vector<Type>& method_arguments,
                                         const std::vector<Type>& declaring_arguments,
                                         ManagedCalls* images = nullptr, uint32_t caller_owner = 0);
bool valid_local_instance_body(const Module& module, const Method& method,
                               const std::vector<Type>& declaring_arguments,
                               const std::vector<Type>& method_arguments,
                               const Signature& signature, const std::vector<Type>& locals,
                               const std::vector<uint8_t>& storage);
Type closed_constructor_type(const Module& module, uint32_t owner, const std::vector<Type>& types);

// The caller has already validated this declaring type's generic constraints.
ClosedMethod close_initializer(const Module& module, uint32_t method,
                               const std::vector<Type>& declaring_arguments);

// Preserve the caller TypeRef until the external conversion has been bound.
Type named_numeric_argument(const Module& module, uint32_t token);

// Conversions for validated, closed arguments of this module only.
metadata::TypeNode generic_argument_node(const Module& module, Type argument);
Type generic_argument_type(const Module& module, const metadata::TypeNode& node);

Type closed_type(const Module& module, uint32_t type_token, const std::vector<Type>& method_arguments,
                 const std::vector<Type>& type_arguments = {});

// For a MethodDef with validated arguments, including reflected methods
// for which no MethodSpec is present in this module.
std::vector<Type> closed_locals(const Module& module, const Method& method,
                                const std::vector<Type>& method_arguments,
                                const std::vector<Type>& type_arguments);

}  // namespace novaclr::vm::typed

#endif
