#ifndef NOVACLR_VM_TYPED_LINKED_COMPOSITE_H
#define NOVACLR_VM_TYPED_LINKED_COMPOSITE_H

#include "vm/typed/array_identity.h"

#include <cstdint>

namespace novaclr::vm::typed {

// A checked argument that has a closed identity but no scalar storage.
// The companion entry in LinkedArguments belongs to the call registry.
// It may be substituted into a later MethodSpec, never used as a scalar.
inline constexpr uint8_t linked_composite = 0xb0;
inline constexpr uint32_t linked_shape_scope = 0xfa000000u;

// Only vectors with native, unambiguous element storage can cross a
// linked frame. The CLI element, including signedness, survives the trip.
inline constexpr uint8_t linked_vector_base = 0x90;

inline constexpr uint8_t linked_vector_tag(uint8_t element) {
    for (const auto& item : array_identities) {
        if (element == item.element && element <= 0x0d && item.kind != Kind::TypeHandle)
            return static_cast<uint8_t>(linked_vector_base + element);
    }
    return 0;
}

inline constexpr Kind linked_vector_kind(uint8_t tag) {
    if (tag > linked_vector_base && tag <= linked_vector_base + 0x0d) {
        for (const auto& item : array_identities) {
            if (tag == linked_vector_base + item.element && item.kind != Kind::TypeHandle) return item.kind;
        }
    }
    return Kind::Void;
}

inline bool linked_vector_type(Type type) {
    for (const auto& item : array_identities) {
        if (type == Type{item.kind} && linked_vector_tag(item.element)) return true;
    }
    return false;
}

}  // namespace novaclr::vm::typed
#endif
