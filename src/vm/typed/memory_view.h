#ifndef NOVACLR_VM_TYPED_MEMORY_VIEW_H
#define NOVACLR_VM_TYPED_MEMORY_VIEW_H

#include <cstdint>

namespace novaclr::vm::typed {

struct BindingRequest;
struct Call;
struct Module;

// The supported Memory values refer to arrays or immutable string storage,
// never a frame address. Only get_Span exposes a borrowed, stack-only view.
enum class MemoryOp : uint32_t {
    Construct = 1, Empty, Length, IsEmpty, Span, Slice, Convert, CopyTo,
    TryCopyTo, ToArray, Equals, AsMemory, Trim, TrimStart, TrimEnd,
    Text, Hash, EqualsNull, Pin, HandleConstruct, HandlePointer, Dispose, TryGetArray, TryGetString, FromPinnedArray
};

bool bind_memory_view(const BindingRequest& request, Call& result);
bool bind_constrained_memory(const Module& module, uint32_t token, uint32_t constraint, Call& result);

}  // namespace novaclr::vm::typed

#endif
