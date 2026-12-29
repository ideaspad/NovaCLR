#ifndef NOVACLR_VM_TYPED_MEMBER_BASE_H
#define NOVACLR_VM_TYPED_MEMBER_BASE_H

#include "vm/typed/plan.h"

namespace novaclr::vm::typed::member_query {

// A local class may inherit a closed base through ordinary TypeDef edges.
// Only the metadata handle is supported when there is no object layout.
inline uint32_t inherited_spec(const std::map<uint32_t, Class>& classes, uint32_t owner) {
    for (uint32_t depth = 0; depth <= 512 && (owner >> 24) == 2; ++depth) {
        const auto current = classes.find(owner);
        if (current == classes.end() || current->second.generic || current->second.instance_supported ||
            current->second.is_interface) return 0;
        owner = current->second.base;
        if ((owner >> 24) == 0x1b) return owner;
    }
    return 0;
}

}  // namespace novaclr::vm::typed::member_query
#endif
