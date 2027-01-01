#include "managed_services.h"
#include "bit_cast.h"
#include "bitconverter_write.h"
#include "enum_service.h"
#include "math_eval.h"
#include "matrix_views.h"
#include "simd_views.h"
#include "span_address_ops.h"

#include "field_span.h"

#include "array_assignment.h"
#include "span_return.h"
#include "array_identity_service.h"
#include "atomic_view.h"
#include "pal/windows_thread_id.h"
#include "zero_window_service.h"
#include "type_queries.h"
#include "base/floating.h"
#include "base/kernel.h"
#include "ir/checked.h"
#include "types/assignability.h"
#include "types/layout_table.h"
#include "types/type_identity.h"
#include "vm/atomic_access.h"
#include "vm/managed_heap.h"
#include "vm/managed_move.h"
#include "vm/managed_values.h"
#include "vm/object_ops.h"

#include <cerrno>
#include <cmath>

namespace novaclr::bcl::net10 {
namespace {

// Raw double -> double, under the caller's already charged call instruction.
// Keep NaN payload and sign, quieting only the signaling bit. As in the x64
// CoreCLR InternalCall, finite inputs use the target's C math library.
std::uint64_t tanh_bits(std::uint64_t bits) noexcept {
    constexpr std::uint64_t magnitude = 0x7fffffffffffffffull;
    if ((bits & magnitude) > 0x7ff0000000000000ull) {
        return bits | 0x0008000000000000ull;
    }
#if defined(_M_X64) || defined(__x86_64__)
    const floating::FloatingEnvironment environment;
#endif
    const int saved_errno = errno;
    const auto result = floating::pack(std::tanh(floating::unpack<double>(bits)));
    errno = saved_errno;
    return result;
}

// Raw double -> double for System.Math.Sqrt. Preserve NaN payload and sign
// (quieting signaling NaNs); finite and infinite inputs follow IEEE 754 sqrt
// under the deterministic floating environment (including -0.0 -> -0.0).
std::uint64_t sqrt_bits(std::uint64_t bits) noexcept {
    constexpr std::uint64_t magnitude = 0x7fffffffffffffffull;
    if ((bits & magnitude) > 0x7ff0000000000000ull) {
        return bits | 0x0008000000000000ull;
    }
#if defined(_M_X64) || defined(__x86_64__)
    const floating::FloatingEnvironment environment;
#endif
    const int saved_errno = errno;
    const auto result = floating::pack(std::sqrt(floating::unpack<double>(bits)));
    errno = saved_errno;
    return result;
}

void require(bool valid) {
    if (!valid) {
        throw Failure{Error::InternalError, "Invalid checked service site"};
    }
}

// Preserve the sign of CLI int32 and native int, including their minimum
// values. Reject before multiplication if the result cannot denote any
// position in a single bounded managed range.
std::int64_t displacement(Service operation, std::uint64_t bits, std::uint32_t stride) {
    const bool subtract = operation == Service::SubtractByRefInt32 ||
                          operation == Service::SubtractByRefNativeInt ||
                          operation == Service::SubtractByRefNativeUInt;
    const bool narrow = operation == Service::AddInt32 || operation == Service::SubtractByRefInt32;
    const bool unsigned_offset = operation == Service::AddNativeUInt ||
                                 operation == Service::AddBytesNativeUInt ||
                                 operation == Service::SubtractByRefNativeUInt;
    const std::uint64_t mask = narrow ? UINT32_MAX : UINT64_MAX;
    const bool negative = !unsigned_offset &&
                          (bits & (std::uint64_t{1} << (narrow ? 31 : 63))) != 0;
    const auto magnitude = (negative ? std::uint64_t{0} - bits : bits) & mask;
    if (!stride || magnitude > UINT32_MAX / stride) {
        throw Failure{Error::Unsupported, "Managed address displacement exceeds range"};
    }
    const auto bytes = static_cast<std::int64_t>(magnitude * stride);
    return (negative != subtract) ? -bytes : bytes;
}

gc::ObjectRef require_array(vm::ManagedHeap& heap, const vm::ManagedValues& values, std::uint32_t slot) {
    const auto object = values.reference(slot);
    if (!object.address) {
        throw vm::ObjectFault{vm::FaultKind::NullReference};
    }
    const auto& actual = heap.instances().type(heap.type_id(object));
    if (actual.element != 0x1d || actual.arguments.size() != 1) {
        throw Failure{Error::Unsupported, "Array projection requires an SZ array"};
    }
    return object;
}

void project_array(Service service, const ir::ManagedSite& site, vm::ManagedValues& values,
                   vm::ManagedHeap& heap) {
    const bool pair = service == Service::ArraySameType || service == Service::ArrayDifferentType;
    require(site.count == (pair ? 2u : 1u) && site.binding.parameters[0].kind == ir::Kind::Ref &&
            (!pair || site.binding.parameters[1].kind == ir::Kind::Ref));
    const auto dst = site.destination;
    if (service == Service::ArrayRawView && !values.reference(site.source).address) {
        // Unsafe.As preserves the receiver. Only a later field access faults.
        require(site.result.kind == ir::Kind::Ref);
        values.set_reference(dst, {});
        return;
    }
    const auto array = require_array(heap, values, site.source);
    switch (service) {
    case Service::ArrayTypeView:
    case Service::ArrayRawView:
        // A restricted original owner, never a native object or type pointer.
        require(site.result.kind == ir::Kind::Ref);
        values.set_reference(dst, array);
        return;
    case Service::ArrayPayload:
        require(site.result.kind == ir::Kind::ByRef);
        values.set_address(dst, vm::ManagedAccess::elements(heap.heap(), array, 0, heap.heap().length(array)));
        return;
    default:
        require(site.result.kind == ir::Kind::I32);
        break;
    }
    switch (service) {
    case Service::ArrayTypeMismatch: {
        const auto expected = site.binding.symbol;
        require(heap.instances().type(expected).element == 0x1d);
        values.set_bits(dst, heap.type_id(array) != expected ? 1 : 0);
        return;
    }
    case Service::ArraySameType:
    case Service::ArrayDifferentType: {
        const auto other = require_array(heap, values, site.source + 1);
        const bool equal = heap.type_id(array) == heap.type_id(other);
        values.set_bits(dst, equal == (service == Service::ArraySameType) ? 1 : 0);
        return;
    }
    case Service::ArrayLength:
        values.set_bits(dst, heap.heap().length(array));
        return;
    case Service::ArrayIsVector:
        values.set_bits(dst, 1);
        return;
    case Service::ArrayMultiDimensionalRank:
        // This private property returns 0 for an SZ array. The managed
        // System.Array.Rank wrapper converts it to the public value 1.
        values.set_bits(dst, 0);
        return;
    case Service::ArrayContainsReferences: {
        const auto& layout = heap.heap().layout(array);
        values.set_bits(dst, (!layout.reference_offsets().empty() || layout.contains_functions()) ? 1 : 0);
        return;
    }
    case Service::ArrayComponentSize: {
        const auto size = heap.heap().layout(array).size_bytes();
        if (!size || size > UINT16_MAX) {
            throw Failure{Error::Unsupported, "Array element exceeds the component size field"};
        }
        values.set_bits(dst, size);
        return;
    }
    default:
        throw Failure{Error::InternalError, "Unknown array projection"};
    }
}

std::uint32_t initialize_array_element_size(types::InstantiationTable& types,
                                            types::LayoutTable& layouts, types::TypeId element) {
    const auto code = types.type(element).element;
    const auto primitive_width = [](std::uint8_t value) -> std::uint32_t {
        switch (value) {
        case 2: case 4: case 5: return 1;
        case 3: case 6: case 7: return 2;
        case 8: case 9: case 12: return 4;
        case 10: case 11: case 13: return 8;
        default: return 0;
        }
    };
    if (code) {
        if (const auto bytes = primitive_width(code)) return bytes;
        if (code == 0x18 || code == 0x19) return layouts.storage(element).size_bytes();
        throw Failure{Error::Unsupported, "InitializeArray requires a primitive array"};
    }
    if (!types.is_value_type(element) || types.base_type(element) != types.core_type("Enum")) {
        throw Failure{Error::Unsupported, "InitializeArray requires a primitive array"};
    }
    const auto bytes = primitive_width(layouts.integer_element(element));
    if (!bytes) {
        throw Failure{Error::Unsupported, "InitializeArray requires a primitive array"};
    }
    return bytes;
}

void unaligned(Service service, const ir::ManagedSite& site, vm::ManagedValues& values,
               types::LayoutTable& layouts, types::TypeId element) {
    const bool read = service == Service::ReadUnaligned;
    require(site.count == (read ? 1u : 2u) && site.binding.parameters[0].kind == ir::Kind::ByRef);
    const auto& layout = layouts.storage(element);
    const auto width = layout.size_bytes();
    const auto raw = values.address(site.source);
    if (raw.only_zero() || raw.staged_zero_window()) {
        throw Failure{Error::Unsupported, "Unaligned operation cannot access a restricted zero window"};
    }
    if (raw.is_null()) {
        throw vm::ObjectFault{vm::FaultKind::NullReference};
    }
    if (!read && (raw.is_read_only_plain() || site.binding.parameters[0].readonly_byref)) {
        throw Failure{Error::Unsupported, "Unaligned write requires writable storage"};
    }
    if (!layouts.stack(element).borrow_offsets.empty()) {
        throw Failure{Error::Unsupported, "Unaligned operation cannot transfer byref-like storage"};
    }
    const auto address = raw.slice(0, width);
    if (address.contains_reference() || !layout.reference_offsets().empty() ||
        address.contains_function() || layout.contains_functions()) {
        throw Failure{Error::Unsupported, "Unaligned operation overlaps a managed reference or function pointer"};
    }
    const auto kind = read ? site.result.kind : site.binding.parameters[1].kind;
    if (kind == ir::Kind::Value) {
        require(layout.kind() == types::StorageKind::Value && width > 0);
        if (read) {
            values.load_value(site.destination, layout, address);
        } else {
            address.copy_from(values.local(site.source + 1, layout).slice(0, width));
        }
        return;
    }
    // Floating transfers preserve the exact bit payload, including signalling NaN bits.
    require(kind == ir::Kind::I32 || kind == ir::Kind::I64 || kind == ir::Kind::NativeInt ||
            (kind == ir::Kind::F32 && width == 4) || (kind == ir::Kind::F64 && width == 8));
    if (!read) {
        address.store_bits(values.load_bits(site.source + 1));
        return;
    }
    auto result = address.load_bits();
    const auto code = kind == ir::Kind::I32 ? layouts.integer_element(element) : 0;
    if (code == 4 && (result & 0x80)) {
        result |= 0xffffff00u;
    } else if (code == 6 && (result & 0x8000)) {
        result |= 0xffff0000u;
    }
    values.set_bits(site.destination, result);
}

}  // namespace

void execute_service(const ir::ManagedSite& site, vm::ManagedValues& values,
                     vm::ManagedHeap& heap, types::LayoutTable& layouts, bool* atomic_store,
                     std::uint32_t caller) {
    const auto service = static_cast<Service>(site.binding.service);
    if (!supports_service(service)) {
        throw Failure{Error::Unsupported, "No non-collecting service handler"};
    }
    require(site.op == ir::ManagedOp::Call && site.binding.owner.kind == ir::Kind::Void &&
            site.count == site.binding.parameters.size() && site.source <= UINT32_MAX - site.count &&
            values.belongs_to(heap.heap()) && &heap.layouts() == &layouts);
    switch (service) {
    case Service::RawObjectView:
    case Service::RawObjectData:
    case Service::EnumIntegerView:
    case Service::PrimitiveElement:
    case Service::BoxedPrimitiveData:
    case Service::BoxedPrimitiveView:
        return execute_enum_service(site, values, heap, layouts);
    case Service::SimdLaneGet:
    case Service::SimdLaneSet:
    case Service::SimdHalfSet:
    case Service::SimdBitwise64:
    case Service::SimdVectorCast:
        return execute_simd_service(site, values, heap, layouts);
    case Service::MathSinCos:
        return execute_math_sincos(site, values, heap, layouts);
    case Service::FloatToIntegerNative:
        return execute_float_to_int_native(site, values, heap, layouts, caller);
    case Service::MetadataView:
    case Service::MetadataFlags:
    case Service::TypeEquivalent: {
        auto& table = heap.instances();
        require(layouts.belongs_to(table) && site.count == (service == Service::TypeEquivalent ? 2u : 1u));
        const auto source = values.reference(site.source);
        require(site.binding.parameters.front().kind == ir::Kind::Ref);
        if (!source.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
        const auto first = heap.type_id(source);
        if (service == Service::MetadataView) {
            require(site.result == site.binding.parameters.front());
            values.set_reference(site.destination, source);
        } else if (service == Service::MetadataFlags) {
            require(site.result.kind == ir::Kind::I32);
            values.set_bits(site.destination, types::has_type_equivalence(table, first) ? 0x02000000u : 0u);
        } else {
            require(site.result.kind == ir::Kind::I32 &&
                    site.binding.parameters.front() == site.binding.parameters.back());
            const auto other = values.reference(site.source + 1);
            require(other.address);
            values.set_bits(site.destination, types::are_types_equivalent(table, first, heap.type_id(other)) ? 1u : 0u);
        }
        return;
    }
    case Service::ExactArrayIdentity:
        return execute_array_identity(site, values, heap, layouts, caller);
    case Service::StageZeroWindow:
        return stage_zero_window(site, values, heap, layouts);
    case Service::WindowsTickCount64:
        require(!site.count && site.result == site.binding.value &&
                site.result == ir::ValueType{ir::Kind::I64, heap.instances().primitive(0x0b)});
        values.set_bits(site.destination, pal::windows_tick_count64());
        return;
    case Service::WindowsThreadId:
        require(!site.count && site.result == site.binding.value &&
                site.result == ir::ValueType{ir::Kind::I32, heap.instances().primitive(8)});
        values.set_bits(site.destination, pal::windows_thread_id());
        return;
    case Service::AtomicIntegerView: {
        auto& types = heap.instances();
        require(site.source == site.destination && site.count == 1 && site.result == site.binding.value &&
                atomic_integer_view(types, caller, site.binding,
                                    layouts.storage(types.primitive(0x18)).size_bytes()));
        if (caller != 0 && atomic_read_caller(types.scope(), types.method(caller).definition)) {
            const auto location = values.address(site.source);
            if (location.only_zero() || location.staged_zero_window()) {
                throw Failure{Error::Unsupported, "Atomic operation requires ordinary storage"};
            }
            if (!location.is_null()) {
                values.set_address(site.destination, location.read_only());
            }
        }
        return;
    }
    case Service::AtomicReferenceView:
        require(site.source == site.destination && site.count == 1 && site.result == site.binding.value &&
                atomic_reference_view(heap.instances(), site.binding));
        return; // Keep the original address, owner and access rights in this slot.
    case Service::MathTanh:
        require(site.count == 1 && site.result.kind == ir::Kind::F64 &&
                site.binding.value.kind == ir::Kind::F64 &&
                site.binding.parameters[0].kind == ir::Kind::F64);
        values.set_bits(site.destination, tanh_bits(values.load_bits(site.source)));
        return;
    case Service::MathSqrt:
        require(site.count == 1 && site.result.kind == ir::Kind::F64 &&
                site.binding.value.kind == ir::Kind::F64 &&
                site.binding.parameters[0].kind == ir::Kind::F64);
        values.set_bits(site.destination, sqrt_bits(values.load_bits(site.source)));
        return;
    case Service::MathIntrinsic: {
        auto& types = heap.instances();
        require(site.binding.symbol != 0);
        const auto desc = classify_math_intrinsic(types.scope(), types.method(site.binding.symbol).definition);
        require(desc.op != MathOp::None && desc.arity >= 1 && desc.arity <= 3);
        const auto expected_type = types.primitive(desc.single ? 0x0c : 0x0d);
        const ir::ValueType expected{desc.single ? ir::Kind::F32 : ir::Kind::F64, expected_type};
        require(site.count == desc.arity && site.binding.parameters.size() == desc.arity &&
                site.result == expected && site.binding.value == expected);
        std::uint64_t args[3]{};
        for (std::uint8_t i = 0; i < desc.arity; ++i) {
            require(site.binding.parameters[i] == expected);
            args[i] = values.load_bits(site.source + i);
        }
        values.set_bits(site.destination, execute_math_intrinsic(desc, args));
        return;
    }
    case Service::AtomicBarrier:
        require(!site.count && site.result.kind == ir::Kind::Void);
        vm::atomic_barrier();
        return;
    case Service::VolatileResult: {
        auto& types = heap.instances();
        require(site.binding.symbol != 0 && site.count == 1 && site.source == site.destination &&
                site.binding.parameters.size() == 1 && site.result == site.binding.value);
        const auto& target = types.method(site.binding.symbol);
        require(target.arguments.size() == 1 && target.parameters.size() == 1 &&
                target.result != 0 && target.result == target.arguments[0] &&
                !types.is_value_type(target.result) && !types.type(target.result).open_definition &&
                target.parameters[0] != 0 && types.type(target.parameters[0]).element == 0x1cu &&
                site.binding.parameters[0] == ir::ValueType{ir::Kind::Ref, target.parameters[0]} &&
                site.result == ir::ValueType{ir::Kind::Ref, target.result});
        values.set_reference(site.destination, values.reference(site.source));
        return;
    }
    case Service::VolatileBorrow:
    case Service::VolatileView: {
        auto& types = heap.instances();
        require(site.binding.symbol != 0 && site.count == 1 && site.source == site.destination &&
                site.binding.parameters.size() == 1 && site.result == site.binding.value &&
                site.binding.parameters.front().kind == ir::Kind::ByRef &&
                site.result.kind == ir::Kind::ByRef && !site.result.readonly_byref);
        const auto& target = types.method(site.binding.symbol);
        const auto source = site.binding.parameters.front().type;
        const auto dest = site.result.type;
        if (service == Service::VolatileBorrow) {
            require(target.arguments.size() == 1 && source != 0 &&
                    target.arguments[0] == source && source == dest);
        } else {
            require(target.arguments.size() == 2 && source != 0 && dest != 0 &&
                    target.arguments[0] == source && target.arguments[1] == dest &&
                    !site.binding.parameters.front().readonly_byref);
        }
        const auto& original = layouts.storage(source);
        const auto& view = layouts.storage(dest);
        const auto width = original.size_bytes();
        require((width == 1 || width == 2 || width == 4 || width == 8) &&
                view.size_bytes() == width &&
                original.reference_offsets() == view.reference_offsets() &&
                original.function_offsets() == view.function_offsets());
        const auto raw_address = values.address(site.source);
        if (raw_address.only_zero() || raw_address.staged_zero_window()) {
            throw Failure{Error::Unsupported, "Volatile view requires ordinary storage"};
        }
        if (raw_address.is_null()) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const auto address = raw_address.slice(0, width);
        if (address.contains_reference() != !original.reference_offsets().empty() ||
            address.contains_function() != original.contains_functions() ||
            (address.alignment_bits() & (width - 1))) {
            throw Failure{Error::Unsupported, "Invalid volatile view"};
        }
        // Unsafe.AsRef is only available in the read wrapper. As preserves
        // the access rights and does not give access to any adjacent field.
        values.set_address(site.destination, service == Service::VolatileBorrow ? address.read_only() : address);
        return;
    }
    case Service::NullLocation:
        require(!site.count && site.result.kind == ir::Kind::ByRef && site.result == site.binding.value);
        values.set_address(site.destination, values.null_address());
        return;
    case Service::IsNullLocation:
        require(site.count == 1 && site.binding.parameters.front().kind == ir::Kind::ByRef &&
                site.result.kind == ir::Kind::I32);
        values.set_bits(site.destination, values.address(site.source).is_null() ? 1 : 0);
        return;
    case Service::AtomicExchange:
    case Service::AtomicExchangeAdd:
    case Service::AtomicCompareExchange:
    case Service::ExchangeObject:
    case Service::CompareExchangeObject: {
        const bool ref = service == Service::ExchangeObject || service == Service::CompareExchangeObject;
        const bool cas = service == Service::AtomicCompareExchange || service == Service::CompareExchangeObject;
        const auto kind = site.result.kind;
        require(site.binding.symbol != 0 && site.count == (cas ? 3u : 2u) &&
                site.result == site.binding.value && !site.result.readonly_byref);
        const auto& target = heap.instances().method(site.binding.symbol);
        const auto expected_type = target.result;
        require(expected_type != 0 && site.result.type == expected_type &&
                site.binding.parameters[0] == ir::ValueType{ir::Kind::ByRef, expected_type} &&
                site.binding.parameters[1] == site.result &&
                (!cas || site.binding.parameters[2] == site.result));
        const auto width = ref ? static_cast<std::uint32_t>(sizeof(std::uintptr_t))
                               : layouts.storage(expected_type).size_bytes();
        require(ref ? (kind == ir::Kind::Ref && heap.instances().type(expected_type).element == 0x1cu)
                    : ((width == 1 || width == 2 || width == 4 || width == 8) &&
                       (service != Service::AtomicExchangeAdd || width == 4 || width == 8) &&
                       kind == (width == 8 ? ir::Kind::I64 : ir::Kind::I32)));
        const auto location = values.address(site.source);
        if (location.only_zero() || location.staged_zero_window()) {
            throw Failure{Error::Unsupported, "Atomic operation requires ordinary storage"};
        }
        if (location.is_null()) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        if (service == Service::AtomicCompareExchange && caller != 0 &&
            atomic_read_caller(heap.instances().scope(), heap.instances().method(caller).definition)) {
            const auto elem = heap.instances().type(expected_type).element;
            require((elem == 0x0au || elem == 0x0bu) && width == 8u &&
                    values.load_bits(site.source + 1) == 0u &&
                    values.load_bits(site.source + 2) == 0u);
            vm::atomic_barrier();
            (void)vm::atomic_bits(vm::AtomicOp::Read, values, site.source, site.destination, width);
            vm::atomic_barrier();
            return;
        }
        const auto op = cas ? vm::AtomicOp::CompareExchange : service == Service::AtomicExchangeAdd
            ? vm::AtomicOp::ExchangeAdd : vm::AtomicOp::Exchange;
        const bool committed = ref ? vm::atomic_reference(op, values, site.source, site.destination)
            : vm::atomic_bits(op, values, site.source, site.destination, width);
        if (atomic_store) *atomic_store = committed;
        return;
    }
    case Service::TryIdentityHash:
        require(site.count == 1 && site.result.kind == ir::Kind::I32 &&
                site.binding.parameters[0].kind == ir::Kind::Ref);
        values.set_bits(site.destination, heap.heap().try_identity_hash(values.reference(site.source)));
        return;
    case Service::IdentityHashBorrow:
        // Already an owner-tracked address of the wrapper argument. It
        // remains in place until the immediately following private QCall.
        require(site.count == 1 && site.source == site.destination && site.result.kind == ir::Kind::ByRef &&
                site.binding.parameters[0] == site.result);
        return;
    case Service::IdentityHash:
        require(site.count == 1 && site.result.kind == ir::Kind::I32 &&
                site.binding.parameters[0].kind == ir::Kind::ByRef);
        values.set_bits(site.destination, heap.heap().identity_hash(values.address(site.source).load_reference()));
        return;
    case Service::ArrayAssignmentQuery:
    case Service::ArrayPrimitiveAssignmentQuery:
    case Service::ArrayGetValueQuery:
        execute_assignment_query(site, values, heap, layouts, atomic_store);
        return;
    case Service::ArrayTypeMismatch:
    case Service::ArrayDifferentType:
    case Service::ArrayTypeView:
    case Service::ArraySameType:
    case Service::ArrayIsVector:
    case Service::ArrayContainsReferences:
    case Service::ArrayComponentSize:
    case Service::ArrayRawView:
    case Service::ArrayLength:
    case Service::ArrayPayload:
    case Service::ArrayMultiDimensionalRank:
        project_array(service, site, values, heap);
        return;
    case Service::MonitorEnter:
    case Service::MonitorExit: {
        require(site.count == 1 && site.result.kind == ir::Kind::I32 &&
                site.binding.parameters[0].kind == ir::Kind::Ref);
        // The verified wrappers implement null and lockTaken checks. A
        // failure below cannot be folded into a successful normal return.
        const auto object = values.reference(site.source);
        if (service == Service::MonitorEnter) {
            heap.monitors().enter(object);
            values.set_bits(site.destination, 1);
        } else {
            heap.monitors().exit(object);
            values.set_bits(site.destination, 0);
        }
        return;
    }
    case Service::MoveBytes:
    case Service::MoveReferences: {
        require(site.count == 3 && site.result.kind == ir::Kind::Void &&
                site.binding.parameters[0].kind == ir::Kind::ByRef &&
                site.binding.parameters[1].kind == ir::Kind::ByRef &&
                site.binding.parameters[2].kind == ir::Kind::NativeInt);
        const auto count = values.load_bits(site.source + 2);
        if (count) {
            const auto destination = values.address(site.source);
            const auto source = values.address(site.source + 1);
            vm::buffer_move(destination, source, count, service == Service::MoveReferences);
        }
        return;
    }
    case Service::ClearBytes:
        require(site.count == 2 && site.result.kind == ir::Kind::Void &&
                site.binding.parameters[0] == ir::ValueType{ir::Kind::ByRef, heap.instances().primitive(5)} &&
                site.binding.parameters[1] == ir::ValueType{ir::Kind::NativeInt, heap.instances().primitive(0x19)});
        vm::buffer_clear(values.address(site.source), values.load_bits(site.source + 1));
        return;
    case Service::ByteDistance:
    case Service::SameAddress: {
        require(site.count == 2 && site.binding.parameters[0].kind == ir::Kind::ByRef &&
                site.binding.parameters[1].kind == ir::Kind::ByRef &&
                site.result.kind == (service == Service::ByteDistance ? ir::Kind::NativeInt : ir::Kind::I32));
        const auto first = values.address(site.source);
        const auto second = values.address(site.source + 1);
        values.set_bits(site.destination, service == Service::ByteDistance
            ? first.byte_distance(second) : (first.are_same(second) ? 1u : 0u));
        return;
    }
    case Service::AddressLessThan:
    case Service::AddressGreaterThan: {
        auto& types = heap.instances();
        require(site.binding.symbol != 0 && site.count == 2 && site.binding.parameters.size() == 2 &&
                site.result == site.binding.value);
        const auto& target = types.method(site.binding.symbol);
        require(target.arguments.size() == 1 && target.parameters.size() == 2);
        const auto element = target.arguments.front();
        require(element != 0);
        const auto& elem = types.type(element);
        require(!elem.open_definition && elem.element != 0x01 && elem.element != 0x16);
        const auto core = types.scope().core_library();
        if (!elem.element && core && elem.definition.image == *core &&
            types.scope().is_framework(*core)) {
            require(elem.definition != types.scope().find_type(*core, "System", "RuntimeArgumentHandle") &&
                    elem.definition != types.scope().find_type(*core, "System", "ArgIterator"));
        }
        const ir::ValueType expected_ref{ir::Kind::ByRef, element};
        require(site.binding.parameters[0] == expected_ref &&
                site.binding.parameters[1] == expected_ref &&
                target.result != 0 && types.type(target.result).element == 0x02 &&
                site.result == ir::ValueType{ir::Kind::I32, target.result});
        const auto first = values.address(site.source);
        const auto second = values.address(site.source + 1);
        if (first.staged_zero_window() || second.staged_zero_window()) {
            throw Failure{Error::Unsupported, "Managed address ordering requires ordinary addresses"};
        }
        // byte_distance delegates to ManagedAddress::same_root_distance(second, delta),
        // rejecting zero_only_, null, and expired borrows, and returning (1ULL << 63) iff
        // the two addresses do not share a common root. Never expose raw host pointer order.
        const auto raw = first.byte_distance(second);
        if (raw == (std::uint64_t{1} << 63)) {
            throw Failure{Error::Unsupported, "Managed address ordering requires a common root"};
        }
        const bool negative = (raw & (std::uint64_t{1} << 63)) != 0;
        const bool ordered = service == Service::AddressLessThan ? (!negative && raw != 0) : negative;
        values.set_bits(site.destination, ordered ? 1u : 0u);
        return;
    }
    case Service::SameRootByteOffset: {
        auto& types = heap.instances();
        require(site.binding.symbol != 0 && site.count == 2 && site.binding.parameters.size() == 2 &&
                site.result == site.binding.value);
        const auto& target = types.method(site.binding.symbol);
        require(target.arguments.size() == 1 && target.parameters.size() == 2 && target.result != 0);
        const auto element = target.arguments.front();
        require(element != 0);
        const auto& elem = types.type(element);
        require(!elem.open_definition && elem.element != 0x01 && elem.element != 0x16);
        const auto core = types.scope().core_library();
        if (!elem.element && core && elem.definition.image == *core &&
            types.scope().is_framework(*core)) {
            require(elem.definition != types.scope().find_type(*core, "System", "RuntimeArgumentHandle") &&
                    elem.definition != types.scope().find_type(*core, "System", "ArgIterator"));
        }
        const ir::ValueType expected_ref{ir::Kind::ByRef, element, true};
        require(site.binding.parameters[0] == expected_ref &&
                site.binding.parameters[1] == expected_ref &&
                types.type(target.result).element == 0x18 &&
                site.result == ir::ValueType{ir::Kind::NativeInt, target.result});
        const auto first = values.address(site.source);
        const auto second = values.address(site.source + 1);
        if (first.only_zero() || second.only_zero() ||
            first.staged_zero_window() || second.staged_zero_window()) {
            throw Failure{Error::Unsupported, "Managed byte offset requires ordinary addresses"};
        }
        if (first.is_null() || second.is_null()) {
            throw Failure{Error::Unsupported, "Managed byte offset requires non-null addresses"};
        }
        const auto raw = first.byte_distance(second);
        if (raw == (std::uint64_t{1} << 63)) {
            throw Failure{Error::Unsupported, "Managed byte offset requires a common root"};
        }
        const auto ptr_bytes = layouts.storage(target.result).size_bytes();
        if (ptr_bytes == 4u) {
            const bool neg = (raw & (std::uint64_t{1} << 63)) != 0;
            const std::int64_t delta = neg
                ? -1 - static_cast<std::int64_t>(~raw)
                : static_cast<std::int64_t>(raw);
            if (delta < INT32_MIN || delta > INT32_MAX) {
                throw Failure{Error::Unsupported, "Managed byte offset exceeds 32-bit pointer range"};
            }
        }
        values.set_bits(site.destination, raw);
        return;
    }
    case Service::GuidReadonlyIntView:
    case Service::GuidReadonlyAddInt: {
        auto& types = heap.instances();
        const bool add = service == Service::GuidReadonlyAddInt;
        require(site.binding.symbol != 0 && site.source == site.destination &&
                site.count == (add ? 2u : 1u) && site.binding.parameters.size() == site.count &&
                site.result == site.binding.value &&
                site.result.kind == ir::Kind::ByRef && site.result.readonly_byref &&
                site.result.type != 0 && types.type(site.result.type).element == 0x08u &&
                site.binding.parameters[0] == site.result);
        if (add) {
            require(site.binding.parameters[1] == ir::ValueType{ir::Kind::I32, site.result.type});
        }
        if (caller != 0) {
            require(is_guid_equals_core(types, caller));
        }
        const auto address = values.address(site.source);
        if (address.only_zero() || address.staged_zero_window()) {
            throw Failure{Error::Unsupported, "Guid view requires ordinary storage"};
        }
        if (address.is_null()) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        if (address.size_bytes() != 16u || address.contains_reference() || address.contains_function()) {
            throw Failure{Error::Unsupported, "Guid view requires plain 16-byte storage"};
        }
        if (!add) {
            values.set_address(site.destination, address.read_only());
            return;
        }
        const auto delta = values.load_bits(site.source + 1);
        if (delta < 1u || delta > 3u) {
            throw Failure{Error::Unsupported, "Guid view element offset out of range"};
        }
        values.set_address(site.destination,
                           address.advance(static_cast<std::int64_t>(delta * 4u)).read_only());
        return;
    }
    case Service::ReadonlySpanGetReference: {
        auto& types = heap.instances();
        require(site.binding.symbol != 0 && site.count == 1 && site.source == site.destination &&
                site.binding.parameters.size() == 1 && site.result == site.binding.value &&
                site.binding.parameters[0].kind == ir::Kind::Value &&
                site.binding.parameters[0].type != 0 &&
                site.result.kind == ir::Kind::ByRef && site.result.readonly_byref &&
                site.result.type != 0);
        const auto& target = types.method(site.binding.symbol);
        require(is_readonly_span_get_reference(types.scope(), target.definition) &&
                target.arguments.size() == 1 && target.parameters.size() == 1);
        const auto span_type = site.binding.parameters[0].type;
        const auto elem_type = site.result.type;
        require(read_only_span(types, span_type) &&
                types.type(span_type).arguments.size() == 1 &&
                types.type(span_type).arguments[0] == elem_type &&
                target.arguments[0] == elem_type);
        const auto& stack = layouts.stack(span_type);
        require(stack.borrow_offsets.size() == 1u);
        const auto ptr_bytes = stack.layout.target().pointer_bytes;
        const auto span_cell = values.local(site.source, stack.layout);
        const auto ref_addr = span_cell.slice(stack.borrow_offsets[0], ptr_bytes).load_address_or_null();
        if (ref_addr.only_zero() || ref_addr.staged_zero_window()) {
            throw Failure{Error::Unsupported, "ReadOnlySpan reference requires ordinary storage"};
        }
        if (ref_addr.is_null()) {
            values.set_address(site.destination, values.null_address());
            return;
        }
        if (ref_addr.size_bytes() == 0u && types.type(elem_type).element == 0x03u) {
            const auto owner = ref_addr.owner();
            if (owner.address && heap.heap().type(owner).shape == gc::HeapShape::String &&
                !heap.heap().building_string(owner)) {
                const auto byte_len = heap.heap().string_length(owner) * 2u;
                const auto end_ref = values.view(
                    vm::ManagedAccess::string_units(heap.heap(), owner)).slice(byte_len, 0u);
                if (ref_addr.are_same(end_ref)) {
                    const auto nul = values.view(
                        vm::ManagedAccess::string_terminated_units(heap.heap(), owner)
                            .slice(byte_len, 2u));
                    values.set_address(site.destination, nul.read_only());
                    return;
                }
            }
        }
        values.set_address(site.destination, ref_addr.read_only());
        return;
    }
    case Service::ArrayRawDataReference: {
        auto& types = heap.instances();
        require(site.binding.symbol != 0 && site.count == 1 && site.source == site.destination &&
                site.binding.parameters.size() == 1 && site.result == site.binding.value &&
                site.binding.parameters[0].kind == ir::Kind::Ref &&
                site.result.kind == ir::Kind::ByRef && site.result.readonly_byref &&
                site.result.type != 0 && types.type(site.result.type).element == 0x05u);
        const auto& target = types.method(site.binding.symbol);
        require(is_array_raw_data_reference(types.scope(), target.definition));
        const auto array = values.reference(site.source);
        if (!array.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        if (heap.heap().type(array).shape != gc::HeapShape::Array) {
            throw Failure{Error::Unsupported, "Array raw data reference requires an SZ array"};
        }
        const auto& arr_type = types.type(heap.type_id(array));
        if (arr_type.element != 0x1du || arr_type.arguments.size() != 1u || arr_type.open_definition) {
            throw Failure{Error::Unsupported, "Array raw data reference requires a closed SZ array"};
        }
        const auto elem_id = arr_type.arguments[0];
        const auto& elem_type = types.type(elem_id);
        if (elem_type.open_definition || types::is_byref_like(types, elem_id)) {
            throw Failure{Error::Unsupported, "Array raw data reference requires a plain unmanaged element"};
        }
        const auto& elem_storage = layouts.storage(elem_id);
        const auto& elem_stack = layouts.stack(elem_id);
        const auto& heap_layout = heap.heap().layout(array);
        if (!elem_storage.reference_offsets().empty() || elem_storage.contains_functions() ||
            !elem_storage.fully_covered() || !elem_stack.borrow_offsets.empty() ||
            !heap_layout.reference_offsets().empty() || heap_layout.contains_functions()) {
            throw Failure{Error::Unsupported, "Array raw data reference requires plain non-reference storage"};
        }
        const auto payload = values.view(vm::ManagedAccess::elements(
            heap.heap(), array, 0, heap.heap().length(array)));
        if (payload.contains_reference() || payload.contains_function()) {
            throw Failure{Error::Unsupported, "Array raw data reference overlaps a reference or function pointer"};
        }
        values.set_address(site.destination, payload.read_only());
        return;
    }
    case Service::AddressAlignment: {
        require(site.count == 1 && site.result.kind == ir::Kind::NativeInt &&
                site.binding.parameters[0].kind == ir::Kind::ByRef);
        // Approved use inside the generic alignment helper: its second
        // argument is the mask width. Leave subtraction and AND to the IL.
        const auto alignment = values.load_bits(1);
        if (alignment != 16 && alignment != 32 && alignment != 64) {
            throw Failure{Error::Unsupported, "Unexpected alignment probe width"};
        }
        values.set_bits(site.destination, values.address(site.source).alignment_bits());
        return;
    }
    case Service::ProbabilisticCharSearch: {
        auto& types = heap.instances();
        const auto core = types.scope().core_library();
        require(core && types.scope().is_framework(*core) && site.binding.symbol != 0 &&
                site.count == 4 && site.source == site.destination &&
                site.result == site.binding.value &&
                site.result == ir::ValueType{ir::Kind::I32, types.primitive(8)});
        const auto def = types.method(site.binding.symbol).definition;
        require(def.image == *core && (def.token == 0x06003b45u || def.token == 0x06003b47u));
        const ir::ValueType char_ref{ir::Kind::ByRef, types.primitive(3)};
        const ir::ValueType i32_val{ir::Kind::I32, types.primitive(8)};
        require(site.binding.parameters[0] == char_ref && site.binding.parameters[1] == i32_val &&
                site.binding.parameters[2] == char_ref && site.binding.parameters[3] == i32_val);
        const auto raw_search_len =
            static_cast<std::int32_t>(static_cast<std::uint32_t>(values.load_bits(site.source + 1)));
        const auto raw_values_len =
            static_cast<std::int32_t>(static_cast<std::uint32_t>(values.load_bits(site.source + 3)));
        if (raw_search_len < 0 || raw_values_len < 0) {
            throw Failure{Error::BadArgument, "Negative char search length"};
        }
        if (raw_search_len == 0 || raw_values_len == 0) {
            values.set_bits(site.destination, 0xffffffffu);
            return;
        }
        const auto search_len = static_cast<std::uint32_t>(raw_search_len);
        const auto values_len = static_cast<std::uint32_t>(raw_values_len);
        if (search_len > static_cast<std::uint32_t>(INT32_MAX / 2) ||
            values_len > static_cast<std::uint32_t>(INT32_MAX / 2)) {
            throw Failure{Error::BadArgument, "Char search span exceeds byte range"};
        }
        if (values.is_null(site.source) || values.is_null_byref(site.source) ||
            values.is_null(site.source + 2) || values.is_null_byref(site.source + 2)) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const auto search = values.address(site.source).slice(0, search_len * 2u);
        const auto needles = values.address(site.source + 2).slice(0, values_len * 2u);
        if (search.contains_reference() || needles.contains_reference() ||
            search.contains_function() || needles.contains_function()) {
            throw Failure{Error::Unsupported, "Char search span overlaps a managed reference"};
        }
        constexpr std::uint32_t max_steps = 1u << 24;
        std::uint32_t budget = max_steps;
        const auto spend = [&](std::uint32_t amount) {
            if (amount > budget) {
                throw Failure{Error::LimitExceeded, "Probabilistic char search budget exceeded"};
            }
            budget -= amount;
        };
        std::uint32_t map[8]{};
        bool has_ascii = false;
        spend(values_len);
        for (std::uint32_t j = 0; j < values_len; ++j) {
            const auto ch = static_cast<std::uint16_t>(needles.slice(j * 2u, 2u).load_bits());
            const auto lo = static_cast<std::uint8_t>(ch & 0xffu);
            const auto hi = static_cast<std::uint8_t>(ch >> 8);
            map[lo & 7u] |= std::uint32_t{1} << (lo >> 3);
            if (hi == 0) {
                has_ascii = true;
            } else {
                map[hi & 7u] |= std::uint32_t{1} << (hi >> 3);
            }
        }
        if (has_ascii) {
            map[0] |= 1u;
        }
        const auto bit_set = [&](std::uint8_t b) noexcept {
            return (map[b & 7u] & (std::uint32_t{1} << (b >> 3))) != 0;
        };
        const bool reverse = def.token == 0x06003b47u;
        std::uint32_t found = 0xffffffffu;
        for (std::uint32_t step = 0; step < search_len; ++step) {
            spend(1);
            const auto idx = reverse ? (search_len - 1u - step) : step;
            const auto ch = static_cast<std::uint16_t>(search.slice(idx * 2u, 2u).load_bits());
            if (!bit_set(static_cast<std::uint8_t>(ch & 0xffu)) ||
                !bit_set(static_cast<std::uint8_t>(ch >> 8))) {
                continue;
            }
            spend(values_len);
            for (std::uint32_t j = 0; j < values_len; ++j) {
                if (static_cast<std::uint16_t>(needles.slice(j * 2u, 2u).load_bits()) == ch) {
                    found = idx;
                    break;
                }
            }
            if (found != 0xffffffffu) {
                break;
            }
        }
        values.set_bits(site.destination, found);
        return;
    }
    default:
        break;
    }
    auto& types = heap.instances();
    const auto dst = site.destination;
    if (service == Service::BitwiseEquatable) {
        require(site.count == 0 && site.result == ir::ValueType{ir::Kind::I32, types.primitive(2)});
        values.set_bits(dst, bitwise_equatable(types, site.binding.symbol) ? 1 : 0);
        return;
    }
    if (service == Service::FieldSpanData) {
        require(site.count == 3 && site.result.kind == ir::Kind::ByRef);
        const auto field = static_cast<std::uint32_t>(values.load_bits(site.source));
        const auto element = static_cast<std::uint32_t>(values.load_bits(site.source + 1));
        const auto data = field_span_data(types, field, element);
        values.address(site.source + 2).store_bits(data.count);
        values.set_address(dst, values.image_data(data.bytes));
        return;
    }
    if (service == Service::InitializeArrayData) {
        require(site.count == 3 && site.source == site.destination &&
                site.result == ir::ValueType{ir::Kind::ByRef, types.primitive(5)} &&
                site.binding.parameters[0].kind == ir::Kind::Ref &&
                site.binding.parameters[1].kind == ir::Kind::I32 &&
                site.binding.parameters[2] == ir::ValueType{ir::Kind::ByRef, types.primitive(0x19)});
        const auto array = values.reference(site.source);
        if (!array.address) {
            throw Failure{Error::Unsupported, "InitializeArray requires a non-null array"};
        }
        const auto& actual = types.type(heap.type_id(array));
        if (actual.element != 0x1d || actual.arguments.size() != 1) {
            throw Failure{Error::Unsupported, "InitializeArray requires a single-dimensional array"};
        }
        const auto elem_size = initialize_array_element_size(types, layouts, actual.arguments.front());
        const auto total = static_cast<std::uint64_t>(heap.heap().length(array)) * elem_size;
        const auto field = static_cast<std::uint32_t>(values.load_bits(site.source + 1));
        const auto bytes = field_rva_bytes(types, field);
        if (total > bytes.size) {
            throw Failure{Error::Unsupported, "InitializeArray field data shorter than array"};
        }
        values.address(site.source + 2).store_bits(total);
        values.set_address(dst, values.image_data(bytes));
        return;
    }
    if (service == Service::RvaFieldAddress) {
        require(!site.count && site.source == site.destination &&
                site.result.kind == ir::Kind::ByRef && site.result == site.binding.value);
        const auto data = field_span_data(types, site.binding.symbol, site.result.type);
        values.set_address(dst, values.image_data(data.bytes));
        return;
    }
    if (is_matrix_view_service(service)) {
        const auto info = validate_matrix_view_runtime(types, layouts, service, site);
        require(info.valid);
        if (values.is_null(site.source) || values.is_null_byref(site.source)) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const auto address = values.address(site.source);
        if (address.only_zero() || address.staged_zero_window()) {
            throw Failure{Error::Unsupported, "Matrix view requires ordinary storage"};
        }
        if (address.is_null()) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        if (!info.readonly && !address.writable_storage()) {
            throw Failure{Error::Unsupported, "Mutable matrix view requires writable storage"};
        }
        if (address.size_bytes() < info.expected_size) {
            throw Failure{Error::Unsupported, "Matrix view storage shorter than matrix layout"};
        }
        const auto window = address.slice(0, info.expected_size);
        if (window.contains_reference() || window.contains_function()) {
            throw Failure{Error::Unsupported, "Matrix view overlaps a managed reference or function pointer"};
        }
        values.set_address(dst, info.readonly ? window.read_only() : window);
        return;
    }
    const auto& method = types.method(site.binding.symbol);
    if (service == Service::FieldSpanCast) {
        require(site.count == 1 && method.arguments.size() == 2 &&
                types.type(method.arguments.front()).element == 5 &&
                site.result == ir::ValueType{ir::Kind::ByRef, method.arguments.back()});
        values.copy(dst, site.source);
        return;
    }
    if (service == Service::InlineBorrow) {
        // AsRef(in T) is a placeholder in this CoreLib. Retain the original
        // borrow and its permissions, including a typed null for a zero span.
        require(method.arguments.size() == 1 && site.count == 1 &&
                site.binding.parameters[0] == ir::ValueType{ir::Kind::ByRef, method.arguments[0]} &&
                site.result == site.binding.parameters[0]);
        values.copy(dst, site.source);
        return;
    }
    if (service == Service::InlineElement) {
        require(method.arguments.size() == 2 && site.count == 1 &&
                site.binding.parameters[0] == ir::ValueType{ir::Kind::ByRef, method.arguments[0]} &&
                site.result == ir::ValueType{ir::Kind::ByRef, method.arguments[1]});
        const auto buffer = method.arguments[0];
        const auto element = method.arguments[1];
        const auto count = layouts.inline_count(buffer, element);
        const auto size = layouts.storage(buffer).size_bytes();
        require(size == static_cast<std::uint64_t>(count) * layouts.storage(element).size_bytes());
        // Keep the full inline buffer for the following Unsafe.Add. Do not
        // allow traversal into another field even if the outer borrow could.
        values.set_address(dst, values.address(site.source).slice(0, size));
        return;
    }
    if (service == Service::IdentityByRef) {
        require(method.arguments.size() == 2 && method.arguments[0] == method.arguments[1] &&
                site.count == 1 && site.source == dst && site.binding.parameters.size() == 1);
        const auto element = method.arguments.front();
        const auto& elem = types.type(element);
        const auto core = types.scope().core_library();
        require(!elem.open_definition && elem.element != 0x01 && elem.element != 0x16 &&
                site.binding.parameters[0] == ir::ValueType{ir::Kind::ByRef, element} &&
                site.result == site.binding.parameters[0] &&
                site.result == site.binding.value);
        if (!elem.element && core && elem.definition.image == *core &&
            types.scope().is_framework(*core)) {
            require(elem.definition != types.scope().find_type(*core, "System", "RuntimeArgumentHandle") &&
                    elem.definition != types.scope().find_type(*core, "System", "ArgIterator"));
        }
        // Verify slot holds a real managed address (valid or null_address());
        // rejects scalar, object-ref, or cleared slots while retaining exact rights.
        (void)values.address(site.source);
        return;
    }
    if (service == Service::SpanCovariance || service == Service::ReadonlyBytes) {
        require(method.arguments.size() == 2 && site.count == 1 && site.binding.parameters.size() == 1);
        const auto source = method.arguments.front(), target = method.arguments.back();
        require(site.binding.parameters[0] == ir::ValueType{ir::Kind::ByRef, source} &&
                site.result == ir::ValueType{ir::Kind::ByRef, target});
        if (service == Service::ReadonlyBytes) {
            if (caller && span_cast_caller(types, caller, true)) {
                require(valid_span_cast_layouts(types, layouts, source, target));
                if (values.is_null(site.source) || values.is_null_byref(site.source)) {
                    values.copy(dst, site.source);
                } else {
                    const auto address = values.address(site.source);
                    if (address.contains_reference() || address.contains_function() ||
                        address.only_zero() || address.staged_zero_window()) {
                        throw Failure{Error::Unsupported, "Readonly span cast requires plain non-reference storage"};
                    }
                    values.set_address(dst, address.read_only());
                }
                return;
            }
            if (!intrinsic_call::readonly_byref_view_types(types, source, target)) {
                const auto& src_type = types.type(source);
                const auto core = types.scope().core_library();
                const auto dst_width = intrinsic_call::readonly_primitive_width(types, target);
                require(core && !src_type.element && !src_type.open_definition &&
                        src_type.arguments.empty() && src_type.definition.image == *core &&
                        types.scope().is_framework(*core) && types.is_value_type(source) &&
                        !types::is_byref_like(types, source) &&
                        dst_width != 0 && types.type(target).element != 2);
                const auto& storage = layouts.storage(source);
                const auto& stack = layouts.stack(source);
                require(storage.kind() == types::StorageKind::Value &&
                        storage.rule() == types::LayoutRule::Sequential &&
                        storage.size_bytes() >= dst_width &&
                        (storage.size_bytes() % dst_width) == 0 &&
                        storage.fully_covered() && storage.reference_offsets().empty() &&
                        !storage.contains_functions() && stack.borrow_offsets.empty());
                if (values.is_null(site.source) || values.is_null_byref(site.source)) {
                    values.copy(dst, site.source);
                } else {
                    const auto window = values.address(site.source).slice(0, storage.size_bytes());
                    if (window.contains_reference() || window.contains_function()) {
                        throw Failure{Error::Unsupported, "Readonly struct view overlaps a managed reference"};
                    }
                    values.set_address(dst, window.read_only());
                }
                return;
            }
        } else {
            require(!types.is_value_type(source) && !types.is_value_type(target) &&
                    types::compatible(types, source, target));
        }
        // Keep a typed null for an empty input. All non-null views preserve
        // their physical slot map and owner and can only lose write rights.
        if (values.is_null(site.source)) {
            values.copy(dst, site.source);
        } else {
            values.set_address(dst, values.address(site.source).read_only());
        }
        return;
    }
    if (service == Service::ReadonlyByteWiden) {
        require(method.arguments.size() == 2 && site.count == 1 && site.binding.parameters.size() == 1);
        const auto source = method.arguments.front(), target = method.arguments.back();
        require(site.binding.parameters[0] == ir::ValueType{ir::Kind::ByRef, source} &&
                site.result == ir::ValueType{ir::Kind::ByRef, target} &&
                intrinsic_call::readonly_widen_from_byte_types(types, source, target));
        if (values.is_null(site.source) || values.is_null_byref(site.source)) {
            values.copy(dst, site.source);
        } else {
            const auto address = values.address(site.source);
            if (address.contains_reference() || address.contains_function() ||
                address.only_zero() || address.staged_zero_window()) {
                throw Failure{Error::Unsupported, "Readonly byte widen requires plain non-reference storage"};
            }
            values.set_address(dst, address.read_only());
        }
        return;
    }
    if (service == Service::ArrayElementReinterpret) {
        require(method.arguments.size() == 2 && site.count == 1 && site.source == dst &&
                site.binding.parameters.size() == 1);
        const auto from = method.arguments.front();
        const auto to = method.arguments.back();
        const auto& to_type = types.type(to);
        const auto to_code = to_type.element;
        const bool fixed_prim = !to_type.open_definition && to_type.arguments.empty() &&
            ((to_code >= 0x02u && to_code <= 0x0du) || to_code == 0x18u || to_code == 0x19u) &&
            types.primitive(to_code) == to;
        require(types.type(from).element == 5u && fixed_prim &&
                site.binding.parameters[0] == ir::ValueType{ir::Kind::ByRef, from} &&
                site.result == ir::ValueType{ir::Kind::ByRef, to});
        const auto address = values.address(site.source);
        if (address.is_null() || address.only_zero() || address.staged_zero_window() ||
            address.contains_reference() || address.contains_function()) {
            throw Failure{Error::Unsupported, "Array element reinterpret requires plain non-null array payload"};
        }
        const auto owner = address.owner();
        if (!owner.address || heap.heap().type(owner).shape != gc::HeapShape::Array) {
            throw Failure{Error::Unsupported, "Array element reinterpret requires an array owner"};
        }
        const auto& arr_type = types.type(heap.type_id(owner));
        if (arr_type.element != 0x1du || arr_type.arguments.size() != 1 || arr_type.open_definition) {
            throw Failure{Error::Unsupported, "Array element reinterpret requires a closed SZ array"};
        }
        const auto actual_elem = arr_type.arguments.front();
        const auto& actual_type = types.type(actual_elem);
        std::uint8_t actual_code = 0;
        if (actual_type.element) {
            if (actual_type.open_definition || !actual_type.arguments.empty() ||
                !((actual_type.element >= 0x02u && actual_type.element <= 0x0du) ||
                  actual_type.element == 0x18u || actual_type.element == 0x19u) ||
                types.primitive(actual_type.element) != actual_elem) {
                throw Failure{Error::Unsupported, "Unsupported source array element type"};
            }
            actual_code = actual_type.element;
        } else {
            if (actual_type.open_definition || !types.is_value_type(actual_elem) ||
                types.base_type(actual_elem) != types.core_type("Enum")) {
                throw Failure{Error::Unsupported, "Unsupported source array element type"};
            }
            actual_code = layouts.integer_element(actual_elem);
            if (actual_code < 0x04u || actual_code > 0x0bu) {
                throw Failure{Error::Unsupported, "Unsupported source enum array element type"};
            }
        }
        if ((to_code == 0x02u && actual_code != 0x02u) ||
            (actual_code == 0x0cu) != (to_code == 0x0cu) ||
            (actual_code == 0x0du) != (to_code == 0x0du)) {
            throw Failure{Error::Unsupported, "Incompatible array element reinterpretation category"};
        }
        const auto& actual_storage = layouts.storage(actual_elem);
        const auto& target_storage = layouts.storage(to);
        if (actual_storage.size_bytes() != target_storage.size_bytes() ||
            !actual_storage.reference_offsets().empty() ||
            !heap.heap().layout(owner).reference_offsets().empty() ||
            !layouts.stack(actual_elem).borrow_offsets.empty()) {
            throw Failure{Error::Unsupported, "Incompatible array element layout"};
        }
        const auto full = values.view(vm::ManagedAccess::elements(
            heap.heap(), owner, 0, heap.heap().length(owner)));
        if (!address.are_same(full) || address.size_bytes() != full.size_bytes()) {
            throw Failure{Error::Unsupported, "Array element reinterpret requires full array payload"};
        }
        values.set_address(dst, actual_elem == to ? address : address.read_only());
        return;
    }
    if (service == Service::ReinterpretByRef) {
        // Buffer.Memmove<T>, String.GetRawStringDataAsUInt{8,16}, and
        // MemoryMarshal.Cast<TFrom, TTo>(Span<TFrom>) preserve owner, rights and GC map.
        require(method.arguments.size() == 2 && site.count == 1 &&
                site.binding.parameters[0] == ir::ValueType{ir::Kind::ByRef, method.arguments[0]} &&
                site.result == ir::ValueType{ir::Kind::ByRef, method.arguments[1]});
        if (caller && span_cast_caller(types, caller, false)) {
            require(valid_span_cast_layouts(types, layouts, method.arguments[0], method.arguments[1]));
            if (values.is_null(site.source) || values.is_null_byref(site.source)) {
                values.copy(dst, site.source);
            } else {
                const auto address = values.address(site.source);
                if (address.contains_reference() || address.contains_function() ||
                    address.only_zero() || address.staged_zero_window()) {
                    throw Failure{Error::Unsupported, "Span cast requires plain non-reference storage"};
                }
                values.copy(dst, site.source);
            }
            return;
        }
        require(types.type(method.arguments[1]).element == 5 ||
                (types.type(method.arguments[0]).element == 3 &&
                 types.type(method.arguments[1]).element == 7));
        values.copy(dst, site.source);
        return;
    }
    if (service == Service::BitCastIdentityView) {
        require(method.arguments.size() == 2 && site.count == 1 && site.binding.parameters.size() == 1 &&
                site.binding.parameters[0] == ir::ValueType{ir::Kind::ByRef, method.arguments[0]} &&
                site.result == ir::ValueType{ir::Kind::ByRef, method.arguments[1]} &&
                types.type(method.arguments[1]).element == 5 &&
                bit_cast_identity_type(types, method.arguments[0]));
        const auto& layout = layouts.stack(method.arguments[0]).layout;
        const auto address = values.address(site.source);
        require(address.size_bytes() == layout.size_bytes() &&
                values.local(0, layout).are_same(address));
        values.copy(dst, site.source);
        return;
    }
    if (service == Service::BitCastIdentity) {
        require(method.arguments.size() == 1 && site.count == 1 && site.binding.parameters.size() == 1);
        const auto element = method.arguments[0];
        require(site.binding.parameters[0].kind == ir::Kind::ByRef &&
                !site.binding.parameters[0].readonly_byref &&
                site.binding.parameters[0].type &&
                types.type(site.binding.parameters[0].type).element == 5 &&
                site.result.type == element && !site.result.readonly_byref &&
                site.result == site.binding.value &&
                bit_cast_identity_type(types, element));
        const auto& stack = layouts.stack(element);
        const auto address = values.address(site.source);
        require(address.size_bytes() == stack.layout.size_bytes() &&
                values.local(0, stack.layout).are_same(address));
        if (stack.layout.kind() == types::StorageKind::Value) {
            require(site.result.kind == ir::Kind::Value);
            values.load_value(dst, stack, address);
        } else {
            const auto code = types.type(element).element;
            if (code == 0x0c) {
                require(site.result.kind == ir::Kind::F32 && stack.layout.size_bytes() == 4);
            } else if (code == 0x0d) {
                require(site.result.kind == ir::Kind::F64 && stack.layout.size_bytes() == 8);
            } else if (stack.layout.kind() == types::StorageKind::NativeInt) {
                require(site.result.kind == ir::Kind::NativeInt);
            } else if (stack.layout.kind() == types::StorageKind::Int64) {
                require(site.result.kind == ir::Kind::I64);
            } else {
                require(site.result.kind == ir::Kind::I32);
            }
            values.copy(dst, 0);
        }
        return;
    }
    if (service == Service::ReinterpretValue) {
        require(method.arguments.size() == 2 && site.count == 1 && site.binding.parameters.size() == 1);
        const auto from = method.arguments[0];
        const auto to = method.arguments[1];
        require(site.binding.parameters[0] == ir::ValueType{ir::Kind::ByRef, from} &&
                site.result == ir::ValueType{ir::Kind::ByRef, to});
        const auto check_layout = [&](types::TypeId id) -> const types::ManagedLayout* {
            const auto& type = types.type(id);
            if (type.element || type.open_definition || !type.definition.token ||
                !types.is_value_type(id) || types::is_byref_like(types, id)) {
                return nullptr;
            }
            const auto flags = types.scope().image(type.definition.image).tables().column(
                type.definition.token, 0) & 0x18u;
            if (flags != 0x08u && flags != 0x10u) return nullptr;
            const auto& stack = layouts.stack(id);
            const auto& storage = layouts.storage(id);
            if (storage.target().pointer_bytes != 8 || storage.target().align64_bytes != 8 ||
                storage.kind() != types::StorageKind::Value ||
                storage.rule() == types::LayoutRule::Auto ||
                !storage.size_bytes() || storage.size_bytes() != stack.layout.size_bytes() ||
                !storage.reference_offsets().empty() || storage.contains_functions() ||
                !stack.borrow_offsets.empty() || !storage.fully_covered()) {
                return nullptr;
            }
            return &storage;
        };
        const auto* src_layout = check_layout(from);
        const auto* dst_layout = check_layout(to);
        require(src_layout && dst_layout &&
                src_layout->size_bytes() == dst_layout->size_bytes() &&
                src_layout->alignment_bytes() == dst_layout->alignment_bytes());
        if (values.is_null(site.source) || values.is_null_byref(site.source)) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const auto window = values.address(site.source).slice(0, dst_layout->size_bytes());
        require(!window.contains_reference() && !window.contains_function());
        values.set_address(dst, window);
        return;
    }
    if (service == Service::SkipInit) {
        require(method.arguments.size() == 1 && site.count == 1 && site.binding.parameters.size() == 1 &&
                site.result.kind == ir::Kind::Void);
        const auto target = method.arguments.front();
        require(!types::is_byref_like(types, target) &&
                site.binding.parameters[0] == ir::ValueType{ir::Kind::ByRef, target});
        if (values.is_null(site.source) || values.is_null_byref(site.source)) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        values.address(site.source).slice(0, layouts.storage(target).size_bytes()).clear();
        return;
    }
    if (service == Service::X86IsSupported) {
        require(method.arguments.empty() && !site.count && site.result == site.binding.value &&
                site.result == ir::ValueType{ir::Kind::I32, types.primitive(2)} &&
                classify_service(types.scope(), method.definition) == service);
        values.set_bits(dst, x86_intrinsics_supported ? 1 : 0);
        return;
    }
    if (service == Service::VectorAcceleration) {
        require(method.arguments.empty() && !site.count && site.result.kind == ir::Kind::I32);
        values.set_bits(dst, vector_accelerated ? 1 : 0);
        return;
    }
    require(method.arguments.size() == 1);
    const auto element = method.arguments.front();
    if (service == Service::ReadUnaligned || service == Service::WriteUnaligned) {
        unaligned(service, site, values, layouts, element);
        return;
    }
    if (service == Service::ContainsReferences) {
        require(!site.count && site.result.kind == ir::Kind::I32);
        const bool guarded = caller != 0 &&
            contains_function_guarded_caller(types.scope(), types.method(caller).definition);
        const bool has_slots = query_layout(types, layouts, element).contains_references ||
            (guarded && layouts.storage(element).contains_functions());
        values.set_bits(dst, has_slots ? 1 : 0);
        return;
    }
    require(site.result.kind == ir::Kind::ByRef && site.result.type == element);
    if (service == Service::ArrayData) {
        require(site.count == 1 && site.binding.parameters.front().kind == ir::Kind::Ref);
        const auto array = values.reference(site.source);
        if (!array.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const auto& actual = types.type(heap.type_id(array));
        // Covariance alone cannot justify handing out a writable T&.
        if (actual.element != 0x1d || actual.arguments.size() != 1 || actual.arguments[0] != element) {
            throw Failure{Error::Unsupported, "Array data requires exact element identity"};
        }
        const auto length = heap.heap().length(array);
        const auto address = vm::ManagedAccess::elements(heap.heap(), array, 0, length);
        values.set_address(dst, address);
        return;
    }
    const bool is_bytes_offset = service == Service::AddBytesNativeUInt ||
                                 service == Service::AddBytesNativeInt;
    const bool is_int32_offset = service == Service::AddInt32 || service == Service::SubtractByRefInt32;
    const bool is_subtract = service == Service::SubtractByRefInt32 ||
                             service == Service::SubtractByRefNativeInt ||
                             service == Service::SubtractByRefNativeUInt;
    require(site.count == 2 && site.result == site.binding.value &&
            site.binding.parameters[0] == site.result &&
            site.binding.parameters[1].kind == (is_int32_offset ? ir::Kind::I32 : ir::Kind::NativeInt) &&
            !site.binding.parameters[1].readonly_byref);
    if (!is_bytes_offset) {
        const auto& elem = types.type(element);
        const auto core = types.scope().core_library();
        require(!elem.open_definition && elem.element != 0x01 && elem.element != 0x16 &&
                !types::is_byref_like(types, element));
        if (!elem.element && core && elem.definition.image == *core &&
            types.scope().is_framework(*core)) {
            require(elem.definition != types.scope().find_type(*core, "System", "RuntimeArgumentHandle") &&
                    elem.definition != types.scope().find_type(*core, "System", "ArgIterator"));
        }
        if (is_subtract) {
            const std::uint8_t expected = service == Service::SubtractByRefInt32 ? 0x08
                : (service == Service::SubtractByRefNativeInt ? 0x18 : 0x19);
            require(site.binding.parameters[1].type != 0 &&
                    types.type(site.binding.parameters[1].type).element == expected);
        }
    }
    const auto source = values.address(site.source);
    const auto bits = values.load_bits(site.source + 1);
    if (is_bytes_offset) {
        const std::uint8_t expected = service == Service::AddBytesNativeUInt ? 0x19 : 0x18;
        require(types.type(element).element == 5 &&
                site.binding.parameters[1].type != 0 &&
                types.type(site.binding.parameters[1].type).element == expected);
    }
    const auto stride = is_bytes_offset ? 1u : query_layout(types, layouts, element).size_bytes;
    const auto offset = displacement(service, bits, stride);
    // The full borrow, including its owner and read-only status, survives.
    // Exactly one past the end is a valid position, not a readable element.
    values.set_address(dst, source.advance(offset));
}

}  // namespace novaclr::bcl::net10
