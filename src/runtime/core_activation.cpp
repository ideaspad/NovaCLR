#include "core_activation.h"

#include "bcl/net10/core_bootstrap.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

namespace novaclr::runtime {

gc::ObjectRef load_static_reference(vm::ManagedHeap& heap, vm::StaticState& state,
                                    std::uint32_t field_id, bool* wrote_statics) {
    const auto& instances = heap.instances();
    const auto& field = instances.field(field_id);
    const auto current = state.load_reference(field.owner, field_id);
    if (current.address || !bcl::CoreBootstrap::is_empty_string_field(instances, field_id)) {
        return current;
    }

    // The sealed owner thread is the only writer. Allocation and interning
    // may fail, but no static value is published until a rooted string exists.
    // No further allocation or callback occurs between the pool and the slot.
    const auto object = heap.empty_string();
    if (!object.address || heap.type_id(object) != field.owner) {
        throw Failure{Error::InternalError, "Invalid empty string pool entry"};
    }
    state.store_reference(field.owner, field_id, object);
    if (wrote_statics) *wrote_statics = true;
    return object;
}

}  // namespace novaclr::runtime
