#ifndef NOVACLR_VM_TYPED_LINKED_WEAK_REF_H
#define NOVACLR_VM_TYPED_LINKED_WEAK_REF_H

#include "vm/typed/plan.h"
#include "vm/typed/root_bind.h"

#include <cstdint>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

// Verified original .NET 10 System.Private.CoreLib IL graph for
// System.WeakReference and System.WeakReference<T>. Only genuine GC weak-handle
// InternalCalls, JIT intrinsics, and resource/exception boundaries cross into
// VM services; all wrapper logic executes the decoded CoreLib IL directly.
struct LinkedWeakReference final {
    enum class Edge : uint8_t {
        None,
        CallBody,
        FieldTaggedHandle,
        FieldComCallback,
        IsInstComObject,
        ServiceAlloc,
        ServiceGetRef,
        ServiceSet,
        ServiceUnsafeAs,
        ServiceResource,
        ServiceExceptionCtor,
        BoxTarget,
        StoreTarget,
        InitTarget,
        ResourceKey,
        UnsupportedBranch,
    };

    struct Body {
        Function fn;
        std::vector<Edge> edges;
        std::vector<uint32_t> targets;
        uint32_t local_count = 0;
        bool returns_value = false;
        bool returns_intptr = false;
    };

    const Module* core = nullptr;
    Call binding{};
    std::vector<Body> bodies;
    std::vector<const Method*> services;
    std::u16string resource_key;
    size_t bytes = 0;
    bool generic_owner = false;

    const Function& entry() const { return bodies.front().fn; }

    bool matches(const Call& call) const {
        return call.builtin == Builtin::RootOperation &&
               root_bind::weak_ref_op(call) &&
               call.method == binding.method &&
               call.owner == binding.owner &&
               call.id == binding.id &&
               call.specialization == 0 &&
               call.signature.instance == binding.signature.instance &&
               call.signature.result == binding.signature.result &&
               call.signature.parameters == binding.signature.parameters;
    }
};

}  // namespace novaclr::vm::typed

#endif
