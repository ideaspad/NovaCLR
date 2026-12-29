#ifndef NOVACLR_VM_TYPED_LIST_INTERFACE_H
#define NOVACLR_VM_TYPED_LIST_INTERFACE_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::list_interface {

// Only locals can carry these static views. Every non-null value entering
// one must originate in a verified List<Int32> slot. No implicit downcasts.
inline constexpr Type writable{Kind::IntList, 1};
inline constexpr Type readable{Kind::IntList, 2};
inline constexpr Type counted{Kind::IntList, 3};
inline constexpr Type collection{Kind::IntList, 4};

// Resolve an already checked MemberRef to a closed Int32 collection
// implementation. Direct calls and LINQ's interface dispatch share the
// same InterfaceImpl, MethodImpl, owner and signature checks.
uint32_t resolve_slot(const Module& source, uint32_t member, const Module& core,
                      uint32_t interface_rid, uint32_t list_rid, bool set_collection = false);

inline bool view(Type type) {
    return type == writable || type == readable || type == counted || type == collection;
}

inline bool collection_ref(const Module& module, uint32_t token) {
    return (token >> 24) == 1 &&
           runtime_type(module, token & 0xffffffu, "ICollection`1", "System.Collections.Generic");
}

inline Type contract(const Module& module, uint32_t token) {
    if ((token >> 24) != 1) return {};
    const auto rid = token & 0xffffffu;
    constexpr auto ns = "System.Collections.Generic";
    if (runtime_type(module, rid, "IList`1", ns)) return writable;
    if (runtime_type(module, rid, "IReadOnlyList`1", ns)) return readable;
    if (runtime_type(module, rid, "IReadOnlyCollection`1", ns)) return counted;
    return {};
}

// Inspect the original MemberRef. A concrete List.Add or indexer and the
// corresponding interface slot can share a MethodDef but differ as callers.
inline Type receiver(const Module& module, uint32_t member) {
    const auto& t = module.tables;
    const auto rid = member & 0xffffffu;
    if ((member >> 24) != 10 || !rid || rid > t.count(10)) return {Kind::IntList};
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return {Kind::IntList};
    Shape type(module, t.blob(t.get(27, parent >> 3, 0)));
    uint32_t owner = 0;
    if (type.take({0x15, 0x12}) && type.type_ref(owner) && type.end({1, 8})) {
        if (collection_ref(module, owner)) return collection;
        const auto iface = contract(module, owner);
        if (view(iface)) return iface;
    }
    return {Kind::IntList};
}
}  // namespace novaclr::vm::typed::list_interface

#endif
