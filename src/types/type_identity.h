#ifndef NOVACLR_TYPES_TYPE_IDENTITY_H
#define NOVACLR_TYPES_TYPE_IDENTITY_H

#include "instantiation.h"

namespace novaclr::types {

// Borrowed only for the lifetime of the table. Interning preserves the
// declaring image, ordered arguments, structural constructors and distinct
// ldtoken definitions. A match grants no storage or execution rights.
class TypeIdentity {
public:
    TypeIdentity(const InstantiationTable& table, TypeId id) : table_(&table), id_(id) {
        if (table.type(id).element == 0x1e) {
            throw Failure{Error::Unsupported, "Formal parameter has no runtime identity"};
        }
    }

    friend bool operator==(TypeIdentity a, TypeIdentity b) noexcept {
        return a.table_ == b.table_ && a.id_ == b.id_;
    }

    friend bool operator!=(TypeIdentity a, TypeIdentity b) noexcept { return !(a == b); }

private:
    const InstantiationTable* table_;
    TypeId id_;
};

// Check before admitting an open receiver. No equivalence source in the
// sealed directory means none can propagate through bases, interfaces,
// closed arguments or arrays. Each image was scanned once at validation.
inline void require_ordinary_equivalence_scope(const BindingScope& scope) {
    for (std::uint32_t i = 0; i < scope.image_count(); ++i) {
        const auto token = scope.image(i).equivalence_candidate();
        if (token) {
            throw Failure{Error::Unsupported, "Interop type equivalence is not established",
                          scope.image(i).tables().file_offset(token), unknown_offset, token, 0, i};
        }
    }
}

inline TypeIdentity method_table_identity(const InstantiationTable& table, TypeId type) {
    const auto& item = table.type(type);
    if (item.open_definition || item.element == 0x0f || item.element == 0x10 ||
        item.element == 0x01 || item.element == 0x16 || (!item.definition.token && item.element != 0x1d)) {
        throw Failure{Error::Unsupported, "Expected a closed method table identity"};
    }
    return TypeIdentity(table, type);
}

inline bool has_type_equivalence(const InstantiationTable& table, TypeId type) {
    require_ordinary_equivalence_scope(table.scope());
    (void)method_table_identity(table, type);
    return false;
}

inline bool are_types_equivalent(const InstantiationTable& table, TypeId first, TypeId second) {
    require_ordinary_equivalence_scope(table.scope());
    return method_table_identity(table, first) == method_table_identity(table, second);
}

}  // namespace novaclr::types

#endif
