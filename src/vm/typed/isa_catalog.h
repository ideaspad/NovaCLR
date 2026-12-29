#ifndef NOVACLR_VM_TYPED_ISA_CATALOG_H
#define NOVACLR_VM_TYPED_ISA_CATALOG_H

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string_view>

namespace novaclr::vm::typed {
namespace isa_catalog {

struct Signature {
    uint8_t count;
    uint8_t result;
    uint8_t parameters[5];
};

struct Declaration {
    uint16_t owner;
    uint16_t name;
    uint16_t signature;
};

#include "vm/typed/isa_catalog.inc"

namespace pointer {
#include "vm/typed/isa_pointer_catalog.inc"
}  // namespace pointer

// Compare the complete ECMA signature in the inventory's canonical spelling.
// Visiting the interned pieces keeps the comparison allocation-free even for
// long vector tuples, without trusting a hash or accepting a partial match.
inline int compare_signature(std::string_view value, const Signature& signature,
                             const std::string_view* slots) noexcept {
    const auto take = [&value](std::string_view part) {
        const int order = value.compare(0, part.size(), part);
        if (order == 0) {
            value.remove_prefix(part.size());
        }
        return order;
    };
    if (const int order = take(prefixes[signature.count])) {
        return order;
    }
    for (size_t i = 0; i < signature.count; ++i) {
        if (i != 0) {
            if (const int order = take(",")) {
                return order;
            }
        }
        if (const int order = take(slots[signature.parameters[i]])) {
            return order;
        }
    }
    if (const int order = take(")->")) {
        return order;
    }
    return value.compare(slots[signature.result]);
}

}  // namespace isa_catalog

// The caller validates the declaring assembly and all signature TypeRefs.
// Keep the original non-pointer inventory independently reproducible.
inline bool isa_declared(std::string_view owner, std::string_view name,
                         std::string_view signature) noexcept {
    namespace table = isa_catalog;
    const bool pointer = signature.find('*') != std::string_view::npos;
    const auto* owners = pointer ? table::pointer::owners : table::owners;
    const auto* names = pointer ? table::pointer::names : table::names;
    const auto* slots = pointer ? table::pointer::types : table::types;
    const auto* signatures = pointer ? table::pointer::signatures : table::signatures;
    const auto* declarations = pointer ? table::pointer::declarations : table::declarations;
    size_t first = 0;
    size_t last = pointer ? std::size(table::pointer::declarations) : std::size(table::declarations);
    while (first < last) {
        const size_t middle = first + (last - first) / 2;
        const auto& entry = declarations[middle];
        int order = owner.compare(owners[entry.owner]);
        if (!order) {
            order = name.compare(names[entry.name]);
        }
        if (!order) {
            order = isa_catalog::compare_signature(signature, signatures[entry.signature], slots);
        }
        if (!order) {
            return true;
        }
        if (order < 0) {
            last = middle;
        } else {
            first = middle + 1;
        }
    }
    return false;
}

}  // namespace novaclr::vm::typed

#endif
