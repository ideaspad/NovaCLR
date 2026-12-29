#ifndef NOVACLR_VM_TYPED_DISPATCH_DEBUG_H
#define NOVACLR_VM_TYPED_DISPATCH_DEBUG_H

#include "vm/typed/diagnostic_metadata.h"

namespace novaclr::vm::typed {

// For a failed static interface dispatch, the .NET 10 importer keeps
// intermediate calls when both tracking and unoptimized debugging are
// active. Neither MethodImpl.NoOptimization nor a PDB establishes this.
inline bool materialize_debug_calls(const Module& module) {
    const auto& t = module.tables;
    constexpr uint32_t assembly = (1u << 5) | 14u; // HasCustomAttribute.Assembly
    constexpr uint32_t tracking = 1u, disable_optimizations = 0x100u;
    bool found = false;
    bool materialize = false;
    for (uint32_t i = 1; i <= t.count(12); ++i) {
        if (t.get(12, i, 0) != assembly) continue;
        const auto ctor = t.get(12, i, 1);
        if ((ctor & 7u) != 3u) continue; // MemberRef
        const auto member = ctor >> 3;
        const auto parent = t.get(10, member, 0);
        if ((parent & 7u) != 1u ||
            !runtime_type(module, parent >> 3, "DebuggableAttribute", "System.Diagnostics")) continue;
        const auto signature = t.blob(t.get(10, member, 2));
        Shape shape(module, signature);
        const bool legacy = shape.end({0x20, 2, 1, 2, 2});
        if (t.string(t.get(10, member, 1)) != ".ctor" ||
            (!legacy && !(shape.take({0x20, 1, 1}) && diagnostics::attributes::modes(module, shape))))
            throw metadata::ParseError{3, signature.offset, "invalid DebuggableAttribute constructor"};
        const auto blob = t.blob(t.get(12, i, 2));
        const metadata::ByteReader reader(module.image.bytes, blob);
        if (found || blob.size != (legacy ? 6u : 8u) || reader.read16(blob.offset) != 1 ||
            reader.read16(blob.offset + blob.size - 2) != 0)
            throw metadata::ParseError{3, blob.offset, "invalid assembly DebuggableAttribute"};
        found = true;
        if (legacy) {
            const auto track = reader.read8(blob.offset + 2);
            const auto disable = reader.read8(blob.offset + 3);
            if (track > 1 || disable > 1)
                throw metadata::ParseError{3, blob.offset, "invalid debug flags"};
            materialize = track && disable;
        } else {
            const auto flags = reader.read32(blob.offset + 2);
            materialize = (flags & tracking) && (flags & disable_optimizations);
        }
    }
    return materialize;
}

}  // namespace novaclr::vm::typed

#endif
