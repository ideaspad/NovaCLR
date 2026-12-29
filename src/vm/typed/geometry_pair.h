#ifndef NOVACLR_VM_TYPED_GEOMETRY_PAIR_H
#define NOVACLR_VM_TYPED_GEOMETRY_PAIR_H

#include "vm/typed/geometry.h"

namespace novaclr::vm::typed::geometry_pair {

// NativePair already stores two Numbers. Keep the vector dimension in
// its verifier identity, disjoint from CLI primitive tags.
inline Type element(const Module& module, uint32_t ref) {
    if ((ref >> 24) != 1) return {};
    const auto row = ref & 0xffffffu;
    const auto type = geometry_type(module, row);
    if (type.kind != Kind::GeometryValue) return {};
    const auto name = module.tables.string(module.tables.get(1, row, 1));
    return name == "Vector2" || name == "Vector3" || name == "Vector4" ? type : Type{};
}

inline Type pair(Type type) { return {Kind::NativePair, 0x47000000u | type.token}; }

inline Type signature(Shape& sig) {
    uint32_t first = 0;
    uint32_t second = 0;
    if (!sig.take({0x15, 0x11}) || !sig.runtime("ValueTuple`2") || !sig.take({2, 0x11}) ||
        !sig.type_ref(first) || !sig.take({0x11}) || !sig.type_ref(second)) return {};
    const auto type = element(sig.module(), first);
    return element(sig.module(), second) == type ? type : Type{};
}

}  // namespace novaclr::vm::typed::geometry_pair
#endif
