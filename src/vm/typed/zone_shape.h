#ifndef NOVACLR_VM_TYPED_ZONE_SHAPE_H
#define NOVACLR_VM_TYPED_ZONE_SHAPE_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {
inline Kind nested_zone_type(const Module& module, uint32_t row) {
    const auto& t = module.tables;
    if (!row || row > t.count(1)) return Kind::Void;
    const auto parent = t.get(1, row, 0);
    if ((parent & 3) != 3 || !runtime_type(module, parent >> 2, "TimeZoneInfo") ||
        !t.string(t.get(1, row, 2)).empty()) return Kind::Void;
    const auto name = t.string(t.get(1, row, 1));
    if (name == "TransitionTime") return Kind::ZoneTransition;
    if (name == "AdjustmentRule") return Kind::ZoneRule;
    return Kind::Void;
}
}  // namespace novaclr::vm::typed
#endif
