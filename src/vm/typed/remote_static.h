#ifndef NOVACLR_VM_TYPED_REMOTE_STATIC_H
#define NOVACLR_VM_TYPED_REMOTE_STATIC_H

#include "metadata/generic_constraints.h"
#include "vm/typed/plan.h"

namespace novaclr::vm::typed {

// A local MethodSpec may name application interfaces in its constraints.
// Only definitions from this plan's explicitly loaded images can supply them.
metadata::ClosedMethodSpec scoped_method_spec(const Module& module, uint32_t token,
                                              const std::vector<metadata::TypeNode>& types,
                                              const std::vector<metadata::TypeNode>& methods,
                                              ManagedCalls& images);

struct ClosedMethod;
ClosedMethod scoped_method(const Module& module, uint32_t token, const Function& caller, ManagedCalls& images);

// A closed value type can identify a static implementation without ever
// occupying an argument slot or requiring an instance layout.
bool closed_static_receiver(Type type) noexcept;
Type static_receiver_type(const Module& module, uint32_t token, const Function& caller);
ClosedMethod close_static_body(const Module& module, Type receiver, uint32_t method);
void check_static_body(const Module& module, const Plan& plan, const Instruction& ins,
                       const Call& target, Type receiver, uint32_t method);

// A default retains the external definition and the caller's exact TypeRef,
// InterfaceImpl parent and closed arguments. None is a plan-global metadata RID.
struct RemoteDefault {
    const Module* source = nullptr;
    const Method* method = nullptr;
    uint32_t owner = 0;
    uint32_t parent = 0;
    std::vector<Type> arguments;
    Type receiver() const { return arguments.front(); }
};

inline bool remote_default_key(uint32_t key) { return key >> 24 == 0xe6; }
inline bool remote_default_frame(const Function& fn) {
    return fn.origin && (fn.owner >> 24) == 1 && !fn.declaring_arguments.empty() &&
           fn.declaring_arguments.front().kind == Kind::Struct;
}

// Return a local MethodDef, fill the foreign default, or leave both empty
// for the existing local and framework dispatchers.
uint32_t remote_static_target(const Module& module, uint32_t token, uint32_t constraint,
                              const Function& caller, ManagedCalls* images, RemoteDefault& fallback);
struct StaticCallback {
    Instruction* site;
    Type receiver;
    uint32_t method;
};
std::vector<StaticCallback> prepare_remote_default(const Module& module, Plan& plan, Instruction& ins,
                                                   const RemoteDefault& fallback, size_t& remaining_il);
void check_remote_default(const Module& module, const Plan& plan, const Instruction& ins,
                          const Call& target, const RemoteDefault& fallback);
// A caller can inspect the return declaration before the foreign frame is
// verified. Revalidate its image and MethodDef before reading any offsets.
const Module& remote_default_source(const Module& module, const Plan& plan, const Function& frame);
const Class& check_remote_frame(const Module& module, const Plan& plan, const Function& frame);

}  // namespace novaclr::vm::typed

#endif
