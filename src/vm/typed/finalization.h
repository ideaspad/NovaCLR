#ifndef NOVACLR_VM_TYPED_FINALIZATION_H
#define NOVACLR_VM_TYPED_FINALIZATION_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

// The existing Collect builtin owns GC operations requiring safepoints.
// Preserve id zero for the original parameterless and generation overloads.
enum class GCOperation : uint32_t {
    Collect, TotalAllocated, ThreadAllocated, TotalMemory, AddPressure, RemovePressure,
    StartRegion, StartRegionWithLoh, EndRegion,
    HandleAlloc, HandleFree, HandleAllocated, HandleGet, HandleSet, HandlePinnedAddress,
    HandleEqual, HandleNotEqual, HandleEquals, HandleHash,
    HandleToIntPtr, HandleFromIntPtr,
    RegisterNotification, CancelNotification, WaitApproach, WaitComplete,
    TotalPauseDuration, ServerGC, LatencyMode, CompactionMode
};

Call bind_gc_operation(uint32_t token, std::string_view name, Shape shape);
Call bind_gc_handle(uint32_t token, std::string_view name, Shape shape);
uint32_t new_gc_handle_id();

}  // namespace novaclr::vm::typed
#endif
