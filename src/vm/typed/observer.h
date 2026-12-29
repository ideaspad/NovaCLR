#ifndef NOVACLR_VM_TYPED_OBSERVER_H
#define NOVACLR_VM_TYPED_OBSERVER_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

// Internal contract identities in the Object type domain. No metadata token
// can supply these tags directly. A value remains its real heap identity.
inline constexpr Type observer_int{Kind::Object, 0xfd000001u};
inline constexpr Type observable_int{Kind::Object, 0xfd000002u};
inline constexpr Type subscription{Kind::Object, 0xfd000003u};
inline constexpr Type async_disposable{Kind::Object, 0xfd000004u};

inline bool observer_type(Type type) {
    return type == observer_int || type == observable_int || type == subscription || type == async_disposable;
}

inline bool observer_contract(const Class& cls, Type type) {
    return observer_type(type) && (cls.observer_contracts & (1u << (type.token - observer_int.token))) != 0;
}

// The disposal MemberRef alone cannot tell whether application IL is
// reachable. The verifier requests the class map only for a heap receiver.
// Outside speculative compilation a missing map remains a verifier error.
struct AsyncDisposeTargetsRequired : ir::Error {
    AsyncDisposeTargetsRequired(uint32_t method, uint32_t il)
        : Error{3, method, il, "missing async disposal dispatch table"} {}
};

void index_observer_contracts(Module& module);
bool async_dispose_slot(const Call& call);
bool bind_observer(const BindingRequest& request, Call& result);
std::map<uint32_t, uint32_t> observer_targets(const Module& module, const Call& bound);

}  // namespace novaclr::vm::typed
#endif
