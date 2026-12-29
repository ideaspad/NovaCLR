#ifndef NOVACLR_VM_TYPED_TYPE_ATTRIBUTES_H
#define NOVACLR_VM_TYPED_TYPE_ATTRIBUTES_H

#include "bcl/net10/corelib.h"
#include "vm/typed/plan.h"

namespace novaclr::vm::typed {

template<class Consume>
bool byref_like_attribute(const Image& image, const metadata::Tables& data, uint32_t token, Consume consume) {
    const auto owner = ((token & 0xffffffu) << 5) | 3u; // HasCustomAttribute.TypeDef
    const metadata::ByteReader bytes(image.bytes);
    for (uint32_t row = 1; row <= data.count(12); ++row) {
        consume(1);
        if (data.get(12, row, 0) != owner) continue;
        const auto ctor = data.get(12, row, 1);
        if ((ctor & 7u) != 3 || !(ctor >> 3)) continue;
        const auto parent = data.get(10, ctor >> 3, 0);
        if ((parent & 7u) != 1 || !bcl::net10::is_runtime_ref(data, parent >> 3, image.bytes,
                "System.Runtime.CompilerServices", "IsByRefLikeAttribute")) continue;
        const auto signature = data.blob(data.get(10, ctor >> 3, 2));
        if (data.string(data.get(10, ctor >> 3, 1)) == ".ctor" && signature.size == 3 &&
            bytes.read8(signature.offset) == 0x20 && bytes.read8(signature.offset + 1) == 0 &&
            bytes.read8(signature.offset + 2) == 1) return true;
    }
    return false;
}

}  // namespace novaclr::vm::typed

#endif
