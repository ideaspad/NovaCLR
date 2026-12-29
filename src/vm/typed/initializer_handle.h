#ifndef NOVACLR_VM_TYPED_INITIALIZER_HANDLE_H
#define NOVACLR_VM_TYPED_INITIALIZER_HANDLE_H

#include "vm/typed/plan.h"

#include <cstdint>
#include <vector>

namespace novaclr::vm::typed {

// This tag is valid only inside a plan. StaticState stores the full closed
// identity, never a RuntimeTypeHandle or a plan-local index.
constexpr uint32_t closed_handle_tag = 0xfa000000u;

struct InitializerHandle {
    uint32_t owner = 0;
    std::vector<Type> arguments;
    uint32_t projection = 0;
    uint32_t array_rank = 0;

    // The compact representation is shared with Type.GetElementType. Use
    // disjoint plan-local identities only outside that reflection profile.
    uint32_t runtime_id(uint32_t instance) const {
        return projection ? projection : closed_handle_tag | instance;
    }

    uint32_t token_id(uint32_t instance) const {
        return runtime_id(instance) + (array_rank << 24);
    }
};

// Returns an empty binding for TypeSpecs outside the local generic profile.
InitializerHandle initializer_handle(const Module& module, uint32_t token, uint32_t caller,
                                     const std::vector<Type>& method_arguments,
                                     const std::vector<Type>& declaring_arguments,
                                     ManagedCalls* dependencies = nullptr);

}  // namespace novaclr::vm::typed

#endif
