#ifndef NOVACLR_VM_TYPED_THREAD_STATIC_H
#define NOVACLR_VM_TYPED_THREAD_STATIC_H

#include "bcl/net10/corelib.h"
#include "metadata/tables.h"

#include <cstdint>
#include <set>
#include <vector>

namespace novaclr::vm::typed {

// ThreadStatic is a custom attribute, not a FieldAttributes flag. Keep the
// actual FieldDef tokens so that every closed instantiation uses one marker.
inline std::set<uint32_t> thread_static_fields(const metadata::Tables& tables,
                                               const std::vector<uint8_t>& bytes) {
    std::set<uint32_t> result;
    for (uint32_t i = 1; i <= tables.count(12); ++i) {
        const auto target = tables.get(12, i, 0);
        if ((target & 31u) != 1u) continue; // HasCustomAttribute: FieldDef
        const auto ctor = tables.get(12, i, 1);
        if ((ctor & 7u) != 3u) continue; // CustomAttributeType: MemberRef
        const auto member = ctor >> 3;
        const auto parent = tables.get(10, member, 0);
        if ((parent & 7u) != 1u || !bcl::net10::is_runtime_ref(tables, parent >> 3,
            bytes, "System", "ThreadStaticAttribute")) continue;
        const auto sig = tables.blob(tables.get(10, member, 2));
        if (tables.string(tables.get(10, member, 1)) != ".ctor" || sig.size != 3 ||
            bytes[sig.offset] != 0x20 || bytes[sig.offset + 1] != 0 || bytes[sig.offset + 2] != 1)
            throw metadata::ParseError{3, sig.offset, "invalid ThreadStatic constructor"};
        if (result.size() >= 65536)
            throw metadata::ParseError{7, sig.offset, "thread static field limit"};
        result.insert(0x04000000u | (target >> 5));
    }
    return result;
}

}  // namespace novaclr::vm::typed
#endif
