#ifndef NOVACLR_RUNTIME_CORE_ACTIVATION_H
#define NOVACLR_RUNTIME_CORE_ACTIVATION_H

#include "gc/precise_heap.h"

namespace novaclr::vm {
class ManagedHeap;
class StaticState;
}

namespace novaclr::runtime {

// Only after the plan has authorized this field and its normal module/type
// triggers have succeeded. Sets wrote_statics only on the first VM commit.
gc::ObjectRef load_static_reference(vm::ManagedHeap& heap, vm::StaticState& state,
                                    std::uint32_t field_id, bool* wrote_statics = nullptr);

}  // namespace novaclr::runtime

#endif
