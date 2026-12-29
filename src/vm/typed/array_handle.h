#ifndef NOVACLR_VM_TYPED_ARRAY_HANDLE_H
#define NOVACLR_VM_TYPED_ARRAY_HANDLE_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::array_handle {

// The existing non-generic GCHandle uses token zero. These closed types use
// the same slot layout but never accept each other's cookies or addresses.
constexpr Type strong{Kind::GCHandle, 1};
constexpr Type pinned{Kind::GCHandle, 2};
constexpr Type weak{Kind::GCHandle, 3};
constexpr std::string_view interop = "System.Runtime.InteropServices";

enum class Op : uint32_t {
    Construct, AllocateWeak, Dispose, Get, Set, TryGet, Allocated,
    Equals, ObjectEquals, Hash, ToPointer, FromPointer
};

bool bind(const BindingRequest& request, Call& result);
bool constrained(const Module& module, uint32_t token, uint32_t constraint, Call& result);

}  // namespace novaclr::vm::typed::array_handle

#endif
