#ifndef NOVACLR_VM_DELEGATE_OBJECT_H
#define NOVACLR_VM_DELEGATE_OBJECT_H

#include "managed_heap.h"

namespace novaclr::vm {

struct BoundDelegate {
    gc::ObjectRef receiver;
    types::MethodId target;
    types::DelegateBinding kind;

    bool has_bound_argument() const noexcept {
        return kind == types::DelegateBinding::ClosedInstance || kind == types::DelegateBinding::ClosedStatic;
    }
    bool static_target() const noexcept {
        return kind == types::DelegateBinding::OpenStatic || kind == types::DelegateBinding::ClosedStatic;
    }
};

// A fresh unpublished object and its receiver remain rooted by the caller.
// No poll occurs between initializing the reference and the numeric ID.
void initialize_delegate(ManagedHeap& heap, gc::ObjectRef object, gc::ObjectRef receiver,
                         types::MethodId target);
BoundDelegate read_delegate(ManagedHeap& heap, gc::ObjectRef object, types::TypeId expected);

// These are private identifiers, never function addresses. The caller has
// already proved the source of the type view and must retain the source
// root across any collection, including one before allocating the result.
struct DelegateEntries {
    std::uint32_t multicast;
    types::MethodId invoke;
};
DelegateEntries delegate_entries(ManagedHeap& heap, gc::ObjectRef source);
gc::ObjectRef allocate_delegate_like(ManagedHeap& heap, gc::ObjectRef source);

// Only the runtime may publish this list. The initialized prefix is immutable.
// A caller must retain the original delegate root for the entire invocation.
void initialize_multicast(ManagedHeap& heap, gc::ObjectRef object, gc::ObjectRef list,
                          std::uint32_t count);
std::uint32_t delegate_count(ManagedHeap& heap, gc::ObjectRef object, types::TypeId expected);
BoundDelegate delegate_at(ManagedHeap& heap, gc::ObjectRef object, types::TypeId expected,
                          std::uint32_t index);

}  // namespace novaclr::vm

#endif
