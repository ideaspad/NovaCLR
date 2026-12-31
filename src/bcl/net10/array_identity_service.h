#ifndef NOVACLR_BCL_NET10_ARRAY_IDENTITY_SERVICE_H
#define NOVACLR_BCL_NET10_ARRAY_IDENTITY_SERVICE_H

#include "array_identity.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"

namespace novaclr::bcl::net10 {

// No conversion, payload copy, allocation, callback or poll. A System.Array
// producer can erase the element type. Recover only the same live vector, or a
// reference-covariant vector solely inside CoreLib System.SZArrayHelper.
inline void execute_array_identity(const ir::ManagedSite& site, vm::ManagedValues& values,
                                   vm::ManagedHeap& heap, types::LayoutTable& layouts,
                                   types::MethodId caller = 0) {
    auto& table = heap.instances();
    if (!values.belongs_to(heap.heap()) || &heap.layouts() != &layouts ||
        !layouts.belongs_to(table) || !array_identity_detail::source(table, site, caller)) {
        throw Failure{Error::InternalError, "Invalid checked array identity site"};
    }
    const auto value = values.reference(site.source);
    if (value.address) {
        const auto expected = site.result.type;
        const auto actual = heap.type_id(value);
        const auto& record = heap.heap().type(value);
        const auto element = table.type(expected).arguments.front();
        // A resident descriptor borrows the exact immutable element layout.
        // Its identity covers alignment, stride and every GC slot.
        if (site.input_facts.front().kind == ir::FactKind::Null || record.shape != gc::HeapShape::Array) {
            throw Failure{Error::Unsupported, "Array identity does not match the live vector"};
        }
        if (actual == expected) {
            if (&record.layout != &layouts.storage(element)) {
                throw Failure{Error::Unsupported, "Array identity does not match the live vector"};
            }
        } else {
            const auto& actual_type = table.type(actual);
            const bool covariant_ok = site.il_offset == 1 &&
                array_identity_detail::is_szarray_helper_caller(table, caller) &&
                actual_type.element == 0x1du && actual_type.arguments.size() == 1 &&
                !table.is_value_type(actual_type.arguments.front()) &&
                !table.is_value_type(element) &&
                types::can_cast(table, actual_type.arguments.front(), element) &&
                &record.layout == &layouts.storage(actual_type.arguments.front());
            if (!covariant_ok) {
                throw Failure{Error::Unsupported, "Array identity does not match the live vector"};
            }
        }
    }
    values.set_reference(site.destination, value);
}

}  // namespace novaclr::bcl::net10

#endif
