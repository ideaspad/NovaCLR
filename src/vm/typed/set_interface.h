#ifndef NOVACLR_VM_TYPED_SET_INTERFACE_H
#define NOVACLR_VM_TYPED_SET_INTERFACE_H

#include "interp/arithmetic.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/list_value.h"

#include <functional>

namespace novaclr::vm::typed {
namespace set_interface {
inline constexpr Type concrete{Kind::IntHashSet};
inline constexpr Type writable{Kind::IntHashSet, 1};
inline constexpr Type readable{Kind::IntHashSet, 2};
inline constexpr Type collection{Kind::IntHashSet, 3};
inline constexpr Type counted{Kind::IntHashSet, 4};

inline bool view(Type t) {
    return t == writable || t == readable || t == collection || t == counted;
}

inline Type contract(const Module& module, uint32_t token) {
    if ((token >> 24) != 1) return {};
    const auto rid = token & 0xffffffu;
    constexpr auto ns = "System.Collections.Generic";
    if (runtime_type(module, rid, "ISet`1", ns)) return writable;
    if (runtime_type(module, rid, "IReadOnlySet`1", ns)) return readable;
    if (runtime_type(module, rid, "ICollection`1", ns)) return collection;
    if (runtime_type(module, rid, "IReadOnlyCollection`1", ns)) return counted;
    return {};
}

inline bool accepts(Type expected, Type actual) {
    return view(expected) && (actual == concrete || actual == expected || actual == Type{Kind::Null} ||
           (expected == collection && actual == writable) || (expected == counted && actual == readable));
}
}  // namespace set_interface

// Interface and implementation identities remain separate. The public and
// explicit wrappers execute their original instructions. Only the resolved
// private lookup or insertion helper can reach the existing compact storage.
struct SetSlot {
    static constexpr uint32_t id = 0x53540001u;
    enum class Operation { Count, IsReadOnly, Add, Contains };
    using Service = std::function<void(const Instruction&, const Method&)>;

    Type contract;
    Operation operation;
    Signature signature;
    const Method* method = nullptr;
    const Image* image = nullptr;
    Function body;
    const Method* helper = nullptr;
    uint32_t used_field = 0;
    uint32_t free_field = 0;

    bool shared() const {
        return contract == set_interface::counted || contract == set_interface::collection;
    }
    int32_t execute(IntLists& lists, uint32_t receiver, int32_t argument, const Service& service) const;
};
}  // namespace novaclr::vm::typed

#endif
