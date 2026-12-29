#ifndef NOVACLR_VM_TYPED_GENERIC_VIRTUAL_H
#define NOVACLR_VM_TYPED_GENERIC_VIRTUAL_H

#include "metadata/generic_constraints.h"
#include "vm/typed/generic.h"

namespace novaclr::vm::typed {

// A local MethodSpec may name a MethodDef or a MemberRef on an instantiated
// interface. Preserve the resolved metadata trees until receiver selection.
// Method and declaring arguments must remain separate even when both are I4.
ClosedMethod close_virtual_method(const Module& module, uint32_t spec,
                                  const std::vector<Type>& method_arguments,
                                  const std::vector<Type>& type_arguments,
                                  metadata::ClosedMethodSpec* binding = nullptr);

// A constrained call keeps its original prefix and source token. The
// executable method may use the receiver's type arguments or those of a
// projected default interface. The box, when needed, belongs to the executor.
struct ValueDispatch {
    Type receiver{};
    ClosedMethod declaration{};
    ClosedMethod body{};
};

ClosedMethod constrained_declaration(const Module& module, uint32_t token, const Function& caller,
                                     metadata::ClosedMethodSpec& binding);
ClosedMethod constrained_body(const Module& module, const Method& method,
                             const std::vector<Type>& types, const std::vector<Type>& arguments);
Type constrained_value_type(const Module& module, uint32_t owner, const std::vector<Type>& types);
ValueDispatch constrained_value_slot(const Module& module, uint32_t token, uint32_t constraint,
                                     const Function& caller);
// Only direct calls on the default body's own or inherited contract can reuse
// its boxed receiver. Other virtual calls still need ordinary dispatch.
ValueDispatch boxed_default_slot(const Module& module, uint32_t token, Type receiver,
                                 const Function& caller);
bool valid_value_dispatch(const Module& module, const Plan& plan, const Function& caller,
                          const Instruction& ins, const Call& call);

// The result contains MethodDefs or receiver-specific dispatch faults.
using VirtualScopes = std::map<uint32_t, std::vector<Type>>;
std::map<uint32_t, uint32_t> generic_virtual_targets(const Module& module, uint32_t method,
                                                     const metadata::ClosedMethodSpec* binding = nullptr,
                                                     VirtualScopes* scopes = nullptr, uint32_t receiver = 0);

// Validate the receiver map and each specialized body against the original
// MethodSpec in the calling function's generic context.
bool valid_virtual_instantiation(const Module& module, const Plan& plan, const Function& caller,
                                 const Instruction& ins, const Call& call, uint32_t receiver = 0);
bool valid_virtual_instantiation(const Module& module, const Plan& plan, const Function& caller,
                                 const Instruction& ins, const Call& call, uint32_t receiver,
                                 bool interface_self);

}  // namespace novaclr::vm::typed

#endif
