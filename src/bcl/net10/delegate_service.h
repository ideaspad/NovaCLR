#ifndef NOVACLR_BCL_NET10_DELEGATE_SERVICE_H
#define NOVACLR_BCL_NET10_DELEGATE_SERVICE_H

#include "service_catalog.h"
#include "ir/checked.h"
#include "vm/delegate_object.h"
#include "vm/managed_values.h"
#include "vm/object_ops.h"

namespace novaclr::bcl::net10 {

inline bool delegate_service(Service service) {
    return service == Service::DelegateTypeView || service == Service::DelegateCast ||
           service == Service::InternalAllocFast || service == Service::DelegateInvokeMethod ||
           service == Service::DelegateMulticastInvoke || service == Service::DelegateMulticastSlow ||
           service == Service::DelegateHandle || service == Service::DelegateEqualHandles;
}

// The driver performs the allocation poll before this point. Always reload
// the live source after that poll. Numeric results are scoped identities.
inline void execute_delegate(const ir::ManagedSite& site, vm::ManagedValues& values,
                             vm::ManagedHeap& heap) {
    const auto service = static_cast<Service>(site.binding.service);
    if (!delegate_service(service) || site.op != ir::ManagedOp::Call ||
        site.source != site.destination || !values.belongs_to(heap.heap())) {
        throw Failure{Error::BadArgument, "Invalid private delegate operation"};
    }
    if (service == Service::DelegateHandle) {
        if (site.count != 1 || site.binding.parameters.size() != 1 ||
            site.binding.parameters[0].kind != ir::Kind::ByRef ||
            !(site.result == site.binding.parameters[0])) {
            throw Failure{Error::BadArgument, "Invalid delegate handle borrow"};
        }
        const auto slot = values.address(site.source);
        if (slot.is_null() || !slot.writable_storage() ||
            slot.size_bytes() != sizeof(std::uintptr_t) || !slot.contains_reference()) {
            throw Failure{Error::Unsupported, "Delegate handle requires a writable reference slot"};
        }
        return;
    }
    if (service == Service::DelegateEqualHandles) {
        if (site.count != 2 || site.binding.parameters.size() != 2 ||
            site.binding.parameters[0].kind != ir::Kind::ByRef ||
            site.binding.parameters[1].kind != ir::Kind::ByRef ||
            site.result.kind != ir::Kind::I32) {
            throw Failure{Error::BadArgument, "Invalid delegate method handle comparison"};
        }
        const auto left = values.address(site.source).load_reference();
        const auto right = values.address(site.source + 1).load_reference();
        if (!left.address || !right.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const auto target = [&](gc::ObjectRef reference) {
            const auto owner = heap.type_id(reference);
            return vm::delegate_count(heap, reference, owner) == 1
                ? vm::read_delegate(heap, reference, owner).target
                : vm::delegate_entries(heap, reference).invoke;
        };
        values.set_bits(site.destination, target(left) == target(right) ? 1u : 0u);
        return;
    }
    if (site.count != 1 || site.binding.parameters.size() != 1 ||
        site.binding.parameters[0].kind != ir::Kind::Ref) {
        throw Failure{Error::BadArgument, "Invalid private delegate operation"};
    }
    const auto source = values.reference(site.source);
    if (!source.address && service == Service::DelegateCast) {
        values.set_reference(site.destination, {});
        return;
    }
    if (!source.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
    if (service == Service::DelegateTypeView || service == Service::DelegateCast) {
        heap.delegate_layout(heap.type_id(source));
        values.set_reference(site.destination, source);
    } else if (service == Service::InternalAllocFast) {
        const auto shell = vm::allocate_delegate_like(heap, source);
        values.set_reference(site.destination, shell);
    } else {
        const auto entries = vm::delegate_entries(heap, source);
        values.set_bits(site.destination, service == Service::DelegateInvokeMethod
            ? entries.invoke : entries.multicast);
    }
}

}  // namespace novaclr::bcl::net10

#endif
