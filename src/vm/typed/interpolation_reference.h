#ifndef NOVACLR_VM_TYPED_INTERPOLATION_REFERENCE_H
#define NOVACLR_VM_TYPED_INTERPOLATION_REFERENCE_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

inline bool interpolation_reference(Type type) {
    return type == Type{Kind::InterpolatedAddress} || type == Type{Kind::WriteHandlerAddress};
}

// The compiler has already lowered these argument names to loads and a
// constructor call. Check the exact attribute and its serialized shape, but
// never use names from an attribute to select a receiver or grant access.
inline bool interpolation_argument(const Module& module, uint32_t attribute) {
    const auto& tables = module.tables;
    const auto target = tables.get(12, attribute, 1);
    const auto member = target >> 3;
    if ((target & 7u) != 3 || !member || member > tables.count(10)) return false;
    const auto owner = tables.get(10, member, 0);
    if ((owner & 7u) != 1 || !runtime_type(module, owner >> 3, "InterpolatedStringHandlerArgumentAttribute",
                                           "System.Runtime.CompilerServices") ||
        tables.string(tables.get(10, member, 1)) != ".ctor") return false;
    Shape ctor(module, tables.blob(tables.get(10, member, 2)));
    if (!ctor.take({0x20, 1, 1})) return false;
    const bool array = ctor.take({0x1d});
    if (!ctor.end({0x0e})) return false;

    // One SerString or a counted array of SerStrings, with no named values.
    const auto value = tables.blob(tables.get(12, attribute, 2));
    const metadata::ByteReader data(module.image.bytes, value);
    if (value.size < (array ? 8u : 5u) || data.read16(value.offset) != 1) return false;
    const auto end = value.offset + value.size - 2;
    if (data.read16(end)) return false;
    size_t at = value.offset + 2;
    const uint32_t count = array ? data.read32(at) : 1;
    if (array) at += 4;
    if (count > end - at) return false;
    for (uint32_t i = 0; i < count; ++i) {
        if (at >= end) return false;
        const auto first = data.read8(at++);
        const size_t extra = first < 0x80 ? 0 : first < 0xc0 ? 1 : 3;
        if (first >= 0xe0 || extra > end - at) return false;
        uint32_t length = first & (!extra ? 0x7fu : extra == 1 ? 0x3fu : 0x1fu);
        for (size_t j = 0; j < extra; ++j) length = (length << 8) | data.read8(at++);
        if ((extra == 1 && length < 0x80) || (extra == 3 && length < 0x4000) || length > end - at) return false;
        at += length;
    }
    return at == end;
}

}  // namespace novaclr::vm::typed
#endif
