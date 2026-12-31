#ifndef NOVACLR_BCL_NET10_ZERO_WINDOW_SERVICE_H
#define NOVACLR_BCL_NET10_ZERO_WINDOW_SERVICE_H

#include "zero_window.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"

namespace novaclr::bcl::net10 {

// No byte can be read or changed while the managed caller computes the
// number of bytes or native words. Keep the original owner, region and complete GC map.
inline void stage_zero_window(const ir::ManagedSite& site, vm::ManagedValues& values,
                              vm::ManagedHeap& heap, types::LayoutTable& layouts) {
    auto& table = heap.instances();
    if (!values.belongs_to(heap.heap()) || &heap.layouts() != &layouts ||
        !layouts.belongs_to(table) || !zero_window_detail::source(table, site)) {
        throw Failure{Error::InternalError, "Invalid checked zero window"};
    }
    if (values.is_null(site.source)) {
        throw Failure{Error::Unsupported, "Unverified null zero request"};
    }
    const auto from = site.binding.parameters[0].type;
    if (types::is_byref_like(table, from) || !layouts.stack(from).borrow_offsets.empty()) {
        throw Failure{Error::Unsupported, "Borrowed values cannot be cleared as raw storage"};
    }
    const auto& layout = layouts.storage(from);
    const auto address = values.address(site.source);
    const bool bytes = table.type(site.result.type).element == 5;
    values.set_address(site.destination, bytes ? address.stage_byte_window(layout)
                                               : address.stage_zero_window(layout));
}

// Called only immediately before an ordinary managed transition. All
// initialization checks have completed. An unrelated call remains unchanged.
inline void materialize_zero_window(const ir::ManagedSite& site, vm::ManagedValues& values) {
    const auto& b = site.binding;
    if (site.op != ir::ManagedOp::Call || b.service || b.owner.kind != ir::Kind::Void ||
        b.value.kind != ir::Kind::Void || site.count != 2 || b.parameters.size() != 2 ||
        b.parameters[0].kind != ir::Kind::ByRef || b.parameters[1].kind != ir::Kind::NativeInt) {
        return;
    }
    if (values.is_null(site.source)) return;
    const auto address = values.address(site.source);
    if (!address.staged_zero_window()) return;
    const auto count = values.load_bits(site.source + 1);
    values.set_address(site.source, address.materialize_zero_window(count));
}

}  // namespace novaclr::bcl::net10

#endif
