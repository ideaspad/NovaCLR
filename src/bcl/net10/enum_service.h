#ifndef NOVACLR_BCL_NET10_ENUM_SERVICE_H
#define NOVACLR_BCL_NET10_ENUM_SERVICE_H

#include "raw_data.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/object_ops.h"

namespace novaclr::bcl::net10 {

// A nominal integral leaf is an enum only after the loader has checked
// its parent and its exact underlying field. A box supplies the real root
// and extent. Neither the method table bits nor any raw address escape.
inline std::uint8_t boxed_enum_element(vm::ManagedHeap& heap, gc::ObjectRef owner) {
    if (!owner.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
    const auto id = heap.type_id(owner);
    auto& table = heap.instances();
    auto& layouts = heap.layouts();
    const auto& type = table.type(id);
    if (heap.heap().type(owner).shape != gc::HeapShape::Box || !id || type.element ||
        type.open_definition || !table.is_value_type(id) || table.base_type(id) != table.core_type("Enum")) {
        throw Failure{Error::Unsupported, "Expected a closed enum box"};
    }
    const auto code = layouts.integer_element(id);
    const auto& item = layouts.storage(id);
    const auto& actual = heap.heap().layout(owner);
    if (code < 4 || code > 11 || item.target().pointer_bytes != 8 ||
        item.size_bytes() != (1u << ((code - 4) / 2)) || item.kind() != actual.kind() ||
        item.size_bytes() != actual.size_bytes() || item.alignment_bytes() != actual.alignment_bytes() ||
        !item.reference_offsets().empty() || !actual.reference_offsets().empty() ||
        !layouts.stack(id).borrow_offsets.empty()) {
        throw Failure{Error::Unsupported, "Unverified enum payload layout"};
    }
    return code;
}

inline std::uint8_t boxed_primitive_element(vm::ManagedHeap& heap, gc::ObjectRef owner,
                                            std::uint32_t& out_size) {
    if (!owner.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
    const auto id = heap.type_id(owner);
    auto& table = heap.instances();
    auto& layouts = heap.layouts();
    const auto& type = table.type(id);
    if (heap.heap().type(owner).shape != gc::HeapShape::Box || !id ||
        type.open_definition || !table.is_value_type(id)) {
        throw Failure{Error::Unsupported, "Expected a closed primitive or enum box"};
    }
    std::uint8_t code = 0;
    if (type.element != 0) {
        if (!(((type.element >= 0x02u && type.element <= 0x0du) ||
               type.element == 0x18u || type.element == 0x19u) &&
              table.primitive(type.element) == id)) {
            throw Failure{Error::Unsupported, "Expected a fixed-width primitive box"};
        }
        code = type.element;
    } else {
        code = boxed_enum_element(heap, owner);
    }
    const auto& item = layouts.storage(id);
    const auto& actual = heap.heap().layout(owner);
    if (item.kind() != actual.kind() || item.size_bytes() == 0 ||
        item.size_bytes() != actual.size_bytes() ||
        item.alignment_bytes() != actual.alignment_bytes() ||
        !item.reference_offsets().empty() || !actual.reference_offsets().empty() ||
        !layouts.stack(id).borrow_offsets.empty()) {
        throw Failure{Error::Unsupported, "Unverified primitive box payload layout"};
    }
    out_size = item.size_bytes();
    return code;
}

inline void execute_enum_service(const ir::ManagedSite& site, vm::ManagedValues& values,
                                 vm::ManagedHeap& heap, types::LayoutTable& layouts) {
    auto& table = heap.instances();
    const auto& b = site.binding;
    const auto service = static_cast<Service>(b.service);
    if (!layouts.belongs_to(table) || !values.belongs_to(heap.heap()) || &heap.layouts() != &layouts ||
        site.op != ir::ManagedOp::Call || site.count != 1 || site.source != site.destination ||
        b.parameters.size() != 1 || !(site.result == b.value) || !intrinsic_call::static_call(b)) {
        throw Failure{Error::InternalError, "Invalid enum view service"};
    }
    const auto object = ir::ValueType{ir::Kind::Ref, table.primitive(0x1c)};
    const auto byte = ir::ValueType{ir::Kind::ByRef, table.primitive(5)};
    const auto input = b.parameters.front();
    if (service == Service::BoxedPrimitiveView && input == byte && b.value.kind == ir::Kind::ByRef) {
        const auto address = values.address(site.source);
        if (address.writable_storage() || address.contains_reference() ||
            address.only_zero() || address.staged_zero_window()) {
            throw Failure{Error::Unsupported, "Invalid boxed primitive view address"};
        }
        const auto owner = address.owner();
        std::uint32_t actual_size = 0;
        const auto code = boxed_primitive_element(heap, owner, actual_size);
        const auto view = values.view(vm::ManagedAccess::payload(heap.heap(), owner).read_only());
        if (!address.are_same(view) || address.size_bytes() != view.size_bytes()) {
            throw Failure{Error::Unsupported, "Mismatched boxed primitive payload"};
        }
        std::uint8_t target_code = 0;
        if (!raw_data::closed_fixed_primitive(table, b.value.type, target_code) ||
            table.primitive(target_code) != b.value.type ||
            layouts.storage(b.value.type).size_bytes() != actual_size ||
            (code == 0x0cu) != (target_code == 0x0cu) ||
            (code == 0x0du) != (target_code == 0x0du) ||
            (target_code == 0x02u && code != 0x02u)) {
            throw Failure{Error::Unsupported, "Mismatched boxed primitive read type"};
        }
        values.set_address(site.destination, view);
        return;
    }
    if (service == Service::EnumIntegerView && input == byte && b.value.kind == ir::Kind::ByRef) {
        const auto address = values.address(site.source);
        const auto owner = address.owner();
        const auto code = boxed_enum_element(heap, owner);
        const auto view = values.view(vm::ManagedAccess::payload(heap.heap(), owner).read_only());
        const auto target = b.value.type ? table.type(b.value.type).element : 0u;
        if (code < 0x04u || code > 0x0bu || (target != code && target != (code | 1u)) ||
            layouts.storage(b.value.type).size_bytes() != address.size_bytes() ||
            address.writable_storage() || address.size_bytes() != view.size_bytes() ||
            !address.are_same(view) || address.contains_reference()) {
            throw Failure{Error::Unsupported, "Mismatched enum read width or owner"};
        }
        values.set_address(site.destination, view);
        return;
    }
    if (!(input == object)) throw Failure{Error::InternalError, "Unexpected enum receiver"};
    const auto owner = values.reference(site.source);
    if (service == Service::RawObjectView && b.value == object) {
        values.set_reference(site.destination, owner);
        return;
    }
    if (service == Service::BoxedPrimitiveData && b.value == byte) {
        std::uint32_t size = 0;
        (void)boxed_primitive_element(heap, owner, size);
        values.set_address(site.destination, vm::ManagedAccess::payload(heap.heap(), owner).read_only());
        return;
    }
    const auto code = boxed_enum_element(heap, owner);
    if (service == Service::RawObjectData && b.value == byte) {
        values.set_address(site.destination, vm::ManagedAccess::payload(heap.heap(), owner).read_only());
    } else if (service == Service::PrimitiveElement && b.value.kind == ir::Kind::I32) {
        values.set_bits(site.destination, code);
    } else {
        throw Failure{Error::InternalError, "Unexpected enum result"};
    }
}

}  // namespace novaclr::bcl::net10

#endif

