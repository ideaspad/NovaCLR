#include "service_catalog.h"
#include "raw_data.h"

#include "array_assignment.h"
#include "array_identity.h"
#include "atomic_view.h"
#include "bitconverter_write.h"
#include "delegate_view.h"
#include "byte_clear.h"
#include "inline_element.h"
#include "intrinsic_call.h"
#include "matrix_views.h"
#include "read_view.h"
#include "readonly_bytes.h"
#include "simd_views.h"
#include "span_address_ops.h"
#include "zero_window.h"
#include "il/decode.h"
#include "ir/checked.h"
#include "types/assignability.h"
#include "types/instantiation.h"

namespace novaclr::bcl::net10 {
namespace {

using Id = std::uint32_t;

bool borrow_query_site(const types::InstantiationTable& table, types::MethodId caller,
                       const ir::ManagedSite& site, Service operation) {
    const bool create = operation == Service::NullLocation;
    const bool advance = operation == Service::AddBytesNativeUInt || operation == Service::AddBytesNativeInt;
    const bool distance = operation == Service::ByteDistance;
    const auto count = create ? 0u : (operation == Service::SameAddress || distance || advance) ? 2u : 1u;
    const auto& binding = site.binding;
    if (site.op != ir::ManagedOp::Call || !intrinsic_call::static_call(binding) ||
        !(site.result == binding.value) || site.count != count || site.source != site.destination ||
        binding.parameters.size() != site.count) return false;
    const auto& method = table.method(binding.symbol);
    const auto& scope = table.scope();
    const auto& source = table.method(caller);
    const auto def = source.definition;
    if (method.arguments.size() != 1 ||
        classify_service_at(scope, def, method.definition) != operation) return false;
    const ir::ValueType address{ir::Kind::ByRef, method.arguments.front()};
    if (advance) {
        const auto offset = binding.parameters.back();
        const std::uint8_t expected_offset = operation == Service::AddBytesNativeInt ? 0x18 : 0x19;
        if (table.type(address.type).element != 5 || !(binding.parameters.front() == address) ||
            !(site.result == address) || offset.kind != ir::Kind::NativeInt || offset.readonly_byref ||
            !offset.type || table.type(offset.type).element != expected_offset) return false;
    } else if (create) {
        if (!(site.result == address)) return false;
    } else if (distance) {
        if (!(binding.parameters.front() == address) ||
            !(binding.parameters.back() == address) ||
            !method.result || table.type(method.result).element != 0x18 ||
            !(site.result == ir::ValueType{ir::Kind::NativeInt, method.result})) return false;
    } else if (!(binding.parameters.front() == address) ||
               !(binding.parameters.back() == address) ||
               !(site.result == ir::ValueType{ir::Kind::I32, method.result})) {
        return false;
    }
    // Authenticate the producer here. Its next instruction may evaluate a
    // store operand. Only the closed plan can identify every actual use.
    return intrinsic_call::call_operand(table, caller, site.il_offset, binding.symbol) != 0;
}

bool move_write_site(const types::InstantiationTable& table, types::MethodId caller,
                     const ir::ManagedSite& site) {
    const auto& b = site.binding;
    if (site.op != ir::ManagedOp::Call || !intrinsic_call::static_call(b) ||
        site.count != 2 || b.parameters.size() != 2 || !(site.result == ir::ValueType{}) ||
        !(site.result == b.value)) return false;
    const auto& target = table.method(b.symbol);
    const auto input = b.parameters.front();
    const auto def = table.method(caller).definition;
    if (target.arguments.size() != 1 || input.kind != ir::Kind::ByRef || !input.type ||
        input.readonly_byref || table.type(input.type).element != 5 ||
        classify_service_at(table.scope(), def, target.definition) != Service::WriteUnaligned ||
        !intrinsic_call::call_operand(table, caller, site.il_offset, b.symbol)) return false;
    const auto element = target.arguments.front();
    const auto code = table.type(element).element;
    const auto value = b.parameters.back();
    if (value.type != element || value.readonly_byref) return false;
    if (code == 0) {
        if (!table.is_value_type(element)) return false;
        return value.kind == ir::Kind::Value || value.kind == ir::Kind::I32 ||
               value.kind == ir::Kind::I64 || value.kind == ir::Kind::NativeInt;
    }
    const auto kind = (code >= 0x02 && code <= 0x09) ? ir::Kind::I32 :
                      (code == 0x0a || code == 0x0b) ? ir::Kind::I64 :
                      code == 0x0c ? ir::Kind::F32 :
                      code == 0x0d ? ir::Kind::F64 :
                      (code == 0x18 || code == 0x19) ? ir::Kind::NativeInt : ir::Kind::Void;
    return kind != ir::Kind::Void && value.kind == kind;
}

bool unsafe_address_op_site(const types::InstantiationTable& table, types::MethodId caller,
                            const ir::ManagedSite& site, Service operation) {
    const auto& binding = site.binding;
    if (site.op != ir::ManagedOp::Call || !intrinsic_call::static_call(binding) ||
        !(site.result == binding.value) || site.count != 2 || site.source != site.destination ||
        binding.parameters.size() != 2) {
        return false;
    }
    const auto& target = table.method(binding.symbol);
    const auto& scope = table.scope();
    const auto caller_def = table.method(caller).definition;
    if (target.arguments.size() != 1 || target.parameters.size() != 2 || !target.result) {
        return false;
    }
    const auto element = target.arguments.front();
    if (!element) {
        return false;
    }
    const auto& elem = table.type(element);
    if (elem.open_definition || elem.element == 0x01 || elem.element == 0x16) {
        return false;
    }
    const auto core = scope.core_library();
    if (!elem.element && core && elem.definition.image == *core && scope.is_framework(*core)) {
        if (elem.definition == scope.find_type(*core, "System", "RuntimeArgumentHandle") ||
            elem.definition == scope.find_type(*core, "System", "ArgIterator")) {
            return false;
        }
    }
    const auto& p0 = table.type(target.parameters[0]);
    if (p0.element != 0x10 || p0.arguments.size() != 1 || p0.arguments.front() != element) {
        return false;
    }
    const ir::ValueType expected_ref{ir::Kind::ByRef, element};
    if (classify_service_at(scope, caller_def, target.definition) != operation) {
        return false;
    }
    if (operation == Service::AddressLessThan || operation == Service::AddressGreaterThan) {
        if (target.parameters[1] != target.parameters[0] ||
            table.type(target.result).element != 0x02 ||
            !(binding.parameters[0] == expected_ref) ||
            !(binding.parameters[1] == expected_ref) ||
            !(site.result == ir::ValueType{ir::Kind::I32, target.result})) {
            return false;
        }
        bool matched_left = false;
        bool matched_right = false;
        for (const auto& root : site.roots) {
            if (root.slot == site.source) {
                if (matched_left || !(root.value == expected_ref)) return false;
                matched_left = true;
            } else if (root.slot == site.source + 1) {
                if (matched_right || !(root.value == expected_ref)) return false;
                matched_right = true;
            }
        }
        return matched_left && matched_right &&
               intrinsic_call::call_operand(table, caller, site.il_offset, binding.symbol) != 0;
    }
    if (types::is_byref_like(table, element)) {
        return false;
    }
    const std::uint8_t offset_elem = operation == Service::SubtractByRefInt32 ? 0x08
        : (operation == Service::SubtractByRefNativeInt ? 0x18 : 0x19);
    const ir::ValueType expected_offset{
        operation == Service::SubtractByRefInt32 ? ir::Kind::I32 : ir::Kind::NativeInt,
        target.parameters[1]};
    if (target.result != target.parameters[0] || !target.parameters[1] ||
        table.type(target.parameters[1]).element != offset_elem ||
        !(binding.parameters[0] == expected_ref) ||
        !(binding.parameters[1] == expected_offset) ||
        !(site.result == expected_ref)) {
        return false;
    }
    bool matched_ref = false;
    for (const auto& root : site.roots) {
        if (root.slot == site.source) {
            if (matched_ref || !(root.value == expected_ref)) return false;
            matched_ref = true;
        } else if (root.slot == site.source + 1) {
            return false;
        }
    }
    return matched_ref &&
           intrinsic_call::call_operand(table, caller, site.il_offset, binding.symbol) != 0;
}

bool direct_site(const types::InstantiationTable& table, types::MethodId caller,
               const ir::ManagedSite& site, Service operation) {
    const auto& scope = table.scope();
    const auto source = table.method(caller).definition;
    const bool poll = operation == Service::PollGc;
    const bool thread_id = operation == Service::WindowsThreadId;
    const bool ticks = operation == Service::WindowsTickCount64;
    const bool clear = operation == Service::ClearBytes;
    const auto count = (poll || thread_id || ticks) ? 0u : clear ? 2u : 3u;
    if (source.image != scope.core_library() || !scope.is_framework(source.image) ||
        site.op != ir::ManagedOp::Call || !site.binding.symbol ||
        !(site.result == site.binding.value) || site.count != count) {
        return false;
    }
    const auto& target = table.method(site.binding.symbol);
    if (source.image != target.definition.image || !target.arguments.empty() ||
        classify_service_at(scope, source, target.definition) != operation) {
        return false;
    }
    // The pinned pointer wrapper changes only its two managed borrows.
    // The byte and reference leaves are not interchangeable even though
    // both projections expose the same stack types.
    ir::ManagedBinding expected;
    expected.symbol = site.binding.symbol;
    expected.service = static_cast<Id>(operation);
    if (ticks) {
        expected.value = {ir::Kind::I64, target.result};
    } else if (thread_id) {
        expected.value = {ir::Kind::I32, target.result};
    } else if (!poll) {
        const auto& params = site.binding.parameters;
        if (params.size() != count || !params[0].type || !params.back().type ||
            table.type(params[0].type).element != 0x05 ||
            table.type(params.back().type).element != 0x19) {
            return false;
        }
        const ir::ValueType byte_ref{ir::Kind::ByRef, params[0].type};
        expected.parameters.assign(clear ? 1u : 2u, byte_ref);
        expected.parameters.push_back({ir::Kind::NativeInt, params.back().type});
    }
    if (!(site.binding == expected)) return false;

    // Require an actual instruction boundary, not a matching byte sequence
    // inside another operand. These leaf imports are local MethodDefs.
    const auto body = scope.image(source.image).body(source.token);
    for (const auto& ins : il::decode(body.il)) {
        if (ins.il_offset == site.il_offset) {
            return ins.prefixes.empty() && ins.code == il::Code::Call &&
                   ins.operand == target.definition.token;
        }
    }
    return false;
}

}  // namespace

bool null_location_source(const types::InstantiationTable& table, Id caller,
                          const ir::ManagedBinding& binding, Id offset, Id& remaining) {
    if (!caller || !intrinsic_call::static_call(binding) || !binding.parameters.empty() ||
        (binding.service && binding.service != static_cast<Id>(Service::NullLocation)) ||
        binding.value.kind != ir::Kind::ByRef || binding.value.readonly_byref ||
        !supports_service(Service::NullLocation)) return false;
    const auto& method = table.method(binding.symbol);
    const auto& scope = table.scope();
    if (method.definition.image != scope.core_library() || !scope.is_framework(method.definition.image) ||
        method.vararg || !(method.flags & 0x10) || !method.parameters.empty() ||
        method.arguments.size() != 1 || method.arguments.front() != binding.value.type) return false;
    const auto& result = table.type(method.result);
    if (result.element != 0x10 || result.arguments != method.arguments) return false;
    const auto def = table.method(caller).definition;
    if (classify_planned_service(scope, def, method.definition, offset, remaining) !=
        Service::NullLocation) return false;
    intrinsic_call::reserve_scans(def, offset, scope.image(def.image).body(def.token).il.size, remaining);
    return intrinsic_call::call_operand(table, caller, offset, binding.symbol) != 0;
}

void reserve_restricted_site(const types::InstantiationTable& table, Id caller,
                             const ir::ManagedSite& site, Id& remaining) {
    const auto service = static_cast<Service>(site.binding.service);
    // Both publication and execution preparation recheck the site. Each
    // reserve covers three passes, including variable-size operands.
    Id batches = 0;
    switch (service) {
    case Service::NullLocation: // location, consumer and original instruction
    case Service::InlineElement:
    case Service::InlineBorrow:
    case Service::IsNullLocation:
    case Service::SameAddress:
    case Service::ByteDistance:
    case Service::AddBytesNativeInt:
    case Service::AddBytesNativeUInt:
    case Service::SubtractByRefInt32:
    case Service::SubtractByRefNativeInt:
    case Service::SubtractByRefNativeUInt:
    case Service::AddressLessThan:
    case Service::AddressGreaterThan:
    case Service::ReinterpretByRef:
    case Service::ReinterpretValue:
    case Service::MatrixImplView:
    case Service::MatrixReadonlyBorrow:
    case Service::MatrixReadonlyImplView:
    case Service::GuidReadonlyView:
    case Service::GuidReadonlyIntView:
    case Service::GuidReadonlyAddInt:
    case Service::SameRootByteOffset:
    case Service::ReadonlySpanGetReference:
    case Service::ArrayRawDataReference:
    case Service::ArrayByteSlice:
    case Service::BitwiseEquatable:
    case Service::ReadonlyBytes:
    case Service::IdentityByRef:
    case Service::ReadonlyByteWiden:
    case Service::VolatileBorrow:
    case Service::VolatileView:
    case Service::VolatileResult:
        batches = 2;
        break;
    case Service::ReadUnaligned:
    case Service::WriteUnaligned:
        // Recheck the clear contract before the independent copy/read path.
        batches = 4;
        break;
    case Service::RawObjectView:
    case Service::EnumIntegerView:
    case Service::BoxedPrimitiveData:
    case Service::BoxedPrimitiveView:
    case Service::ArrayElementReinterpret:
    case Service::ArrayAssignmentQuery:
    case Service::ArrayPrimitiveAssignmentQuery:
    case Service::ArrayGetValueQuery:
    case Service::BoxArrayElement:
        batches = 2;
        break;
    case Service::RawObjectData:
    case Service::PrimitiveElement:
    case Service::MetadataView:
    case Service::MetadataFlags:
    case Service::TypeEquivalent:
    case Service::DelegateTypeView:
    case Service::DelegateCast:
    case Service::DelegateHandle:
    case Service::DelegateEqualHandles:
    case Service::InternalAllocFast:
    case Service::DelegateMulticastInvoke:
    case Service::DelegateMulticastSlow:
    case Service::DelegateInvokeMethod:
    case Service::WindowsTickCount64:
    case Service::WindowsThreadId:
    case Service::ClearBytes:
    case Service::MoveBytes:
    case Service::MoveReferences:
    case Service::PollGc:
    case Service::BoxValue:
    case Service::ProbabilisticCharSearch:
    case Service::SimdLaneGet:
    case Service::SimdLaneSet:
    case Service::SimdHalfSet:
    case Service::SimdBitwise64:
    case Service::SimdVectorCast:
    case Service::MathSinCos:
    case Service::FloatToIntegerNative:
        batches = 1;
        break;
    default:
        // Array identity and zero windows own their existing charges.
        return;
    }
    const auto def = table.method(caller).definition;
    const auto bytes = table.scope().image(def.image).body(def.token).il.size;
    for (Id i = 0; i < batches; ++i) {
        intrinsic_call::reserve_scans(def, site.il_offset, bytes, remaining);
    }
}

void validate_restricted_site(const types::InstantiationTable& table, types::MethodId caller,
                              const ir::ManagedSite& site, const ir::CheckedMethod* checked) {
    if ((site.binding.service & 0x80000000u) != 0) {
        const auto def = table.method(caller).definition;
        throw Failure{Error::Unsupported, "Lifetime service requires explicit lifetime validation",
                      unknown_offset, site.il_offset, def.token, 0, def.image};
    }
    const auto operation = static_cast<Service>(site.binding.service);
    switch (operation) {
    case Service::DelegateTypeView:
    case Service::DelegateCast:
    case Service::DelegateHandle:
    case Service::DelegateEqualHandles:
    case Service::InternalAllocFast:
    case Service::DelegateMulticastInvoke:
    case Service::DelegateMulticastSlow:
    case Service::DelegateInvokeMethod:
        if (DelegateView::available(table, caller, site)) return;
        break;
    case Service::RawObjectView:
    case Service::RawObjectData:
    case Service::EnumIntegerView:
        if (supports_service(operation) && raw_data_site(table, caller, site)) return;
        break;
    case Service::BoxedPrimitiveData:
    case Service::BoxedPrimitiveView:
        if (supports_service(operation) && valid_boxed_primitive_site(table, caller, site, checked)) return;
        break;
    case Service::ArrayElementReinterpret:
        if (supports_service(operation) &&
            valid_array_element_reinterpret_site(table, caller, site, checked)) return;
        break;
    case Service::ArrayAssignmentQuery:
        if (supports_service(operation) && valid_assignment_site(table, caller, site, checked)) return;
        break;
    case Service::ArrayPrimitiveAssignmentQuery:
        if (supports_service(operation) && valid_primitive_assignment_site(table, caller, site)) return;
        break;
    case Service::ArrayGetValueQuery:
        if (supports_service(operation) && valid_array_get_value_site(table, caller, site, checked)) return;
        break;
    case Service::BoxArrayElement:
        if (valid_array_get_value_site(table, caller, site, checked)) return;
        break;
    case Service::PrimitiveElement:
    case Service::MetadataView:
    case Service::MetadataFlags:
    case Service::TypeEquivalent:
        if (supports_service(operation) && metadata_site(table, caller, site)) return;
        break;
    case Service::InlineElement:
    case Service::InlineBorrow:
        if (supports_service(operation) && valid_inline_site(table, caller, site)) return;
        break;
    case Service::ReadUnaligned:
        if (supports_service(operation) && valid_byte_clear_site(table, caller, site)) return;
        [[fallthrough]];
    case Service::ReinterpretByRef:
        if (supports_service(operation) &&
            (valid_span_cast_site(table, caller, site, checked) ||
             (!span_cast_caller(table, caller, false) && !span_cast_caller(table, caller, true) &&
              valid_read_view(table, caller, site)))) return;
        break;
    case Service::ReinterpretValue:
        if (supports_service(operation) && valid_value_reinterpret_site(table, caller, site)) return;
        break;
    case Service::MatrixImplView:
    case Service::MatrixReadonlyBorrow:
    case Service::MatrixReadonlyImplView:
        if (supports_service(operation) &&
            valid_matrix_view_site(table, caller, table.method(caller).definition, site, checked)) return;
        break;
    case Service::GuidReadonlyView:
    case Service::GuidReadonlyIntView:
    case Service::GuidReadonlyAddInt:
        if (valid_guid_equals_site(table, caller, table.method(caller).definition, site, checked)) return;
        break;
    case Service::SameRootByteOffset:
        if (supports_service(operation) &&
            valid_same_root_byte_offset_site(table, caller, site)) return;
        break;
    case Service::ReadonlySpanGetReference:
        if (supports_service(operation) &&
            valid_readonly_span_ref_site(table, caller, site, checked)) return;
        break;
    case Service::ArrayRawDataReference:
        if (supports_service(operation) &&
            valid_array_raw_data_ref_site(table, caller, site, checked)) return;
        break;
    case Service::BitCastIdentityView:
    case Service::BitCastIdentity:
        if (supports_service(operation) &&
            valid_bit_cast_identity_site(table, caller, site, checked)) return;
        break;
    case Service::ArrayByteSlice:
        if (valid_array_byte_slice(table, caller, site, checked)) return;
        break;
    case Service::WriteUnaligned: {
        const auto caller_def = table.method(caller).definition;
        if (is_bitconverter_write_caller(table.scope(), caller_def)) {
            if (supports_service(operation) &&
                valid_bitconverter_write_site(table, caller, caller_def, site, checked)) return;
            break;
        }
        if (supports_service(operation) &&
            (valid_byte_clear_site(table, caller, site) || move_write_site(table, caller, site))) return;
        break;
    }
    case Service::BitwiseEquatable:
        if (supports_service(operation) && readonly_bytes::valid_site(table, caller, site)) return;
        break;
    case Service::BoxValue:
        if (readonly_bytes::valid_box_value_site(table, caller, site)) return;
        break;
    case Service::ProbabilisticCharSearch:
        if (supports_service(operation) &&
            readonly_bytes::valid_probabilistic_char_search_site(table, caller, site)) return;
        break;
    case Service::IdentityByRef:
        if (supports_service(operation) &&
            !span_cast_caller(table, caller, false) && !span_cast_caller(table, caller, true) &&
            valid_identity_byref_view(table, caller, site)) return;
        break;
    case Service::VolatileBorrow:
    case Service::VolatileView:
    case Service::VolatileResult:
        if (supports_service(operation) && valid_volatile_site(table, caller, site, checked)) return;
        break;
    case Service::ReadonlyBytes:
        if (supports_service(operation) &&
            (valid_span_cast_site(table, caller, site, checked) ||
             (!span_cast_caller(table, caller, true) &&
              (readonly_bytes::valid_site(table, caller, site) ||
               (!readonly_bytes::pair(table, caller) && !readonly_bytes::span_search(table, caller) &&
                !readonly_bytes::reader(table, caller) && !readonly_bytes::as_bytes(table, caller) &&
                valid_readonly_byref_view(table, caller, site)))))) return;
        break;
    case Service::ReadonlyByteWiden:
        if (supports_service(operation) &&
            readonly_bytes::valid_readonly_byte_widen(table, caller, site, checked)) return;
        break;
    case Service::AddBytesNativeInt:
    case Service::AddBytesNativeUInt:
    case Service::SameAddress:
    case Service::ByteDistance:
    case Service::NullLocation:
    case Service::IsNullLocation:
        if (supports_service(operation) && borrow_query_site(table, caller, site, operation)) return;
        break;
    case Service::SubtractByRefInt32:
    case Service::SubtractByRefNativeInt:
    case Service::SubtractByRefNativeUInt:
    case Service::AddressLessThan:
    case Service::AddressGreaterThan:
        if (supports_service(operation) && unsafe_address_op_site(table, caller, site, operation)) return;
        break;
    case Service::SimdLaneGet:
    case Service::SimdLaneSet:
    case Service::SimdHalfSet:
    case Service::SimdBitwise64:
    case Service::SimdVectorCast:
        if (supports_service(operation) &&
            valid_simd_service_site(table, caller, table.method(caller).definition, site)) return;
        break;
    case Service::MathSinCos:
        if (supports_service(operation) &&
            valid_math_sincos_site(table, caller, table.method(caller).definition, site)) return;
        break;
    case Service::FloatToIntegerNative:
        if (supports_service(operation) &&
            valid_float_to_int_native_site(table, caller, table.method(caller).definition, site)) return;
        break;
    case Service::ExactArrayIdentity:
        if (supports_service(operation) && valid_array_identity_site(table, caller, site)) return;
        break;
    case Service::AtomicIntegerView:
    case Service::AtomicReferenceView:
        if (supports_service(operation)) {
            if (checked) validate_atomic_views(table, caller, *checked);
            return;
        }
        break;
    case Service::StageZeroWindow:
        if (supports_service(operation) && valid_zero_window_site(table, caller, site, checked)) return;
        break;
    case Service::RvaFieldData:
        // Metadata alone does not authorize an executable field-data consumer.
        break;
    case Service::MoveBytes:
    case Service::WindowsTickCount64:
    case Service::WindowsThreadId:
    case Service::ClearBytes:
    case Service::MoveReferences:
    case Service::PollGc:
        // The frame driver owns polls. Only the copy leaves have local handlers.
        if ((operation == Service::PollGc || supports_service(operation)) &&
            direct_site(table, caller, site, operation)) return;
        break;
    default:
        return;
    }
    const auto def = table.method(caller).definition;
    throw Failure{Error::Unsupported, "Unproven restricted service consumer", unknown_offset,
                  site.il_offset, def.token, 0, def.image};
}

void validate_restricted_method(const types::InstantiationTable& table, types::MethodId caller,
                                types::Definition caller_definition,
                                const ir::CheckedMethod& checked) {
    if (!caller || table.method(caller).definition != caller_definition) {
        throw Failure{Error::Unsupported, "Restricted method definition mismatch", unknown_offset,
                      unknown_offset, caller_definition.token, 0, caller_definition.image};
    }
    const auto& scope = table.scope();
    if (is_guid_equals_core(scope, caller_definition) &&
        !valid_guid_equals_body(table, caller, caller_definition, checked)) {
        throw Failure{Error::Unsupported, "Unverified Guid::EqualsCore helper body", unknown_offset,
                      unknown_offset, caller_definition.token, 0, caller_definition.image};
    }
    if (is_volatile_wrapper(scope, caller_definition) &&
        !valid_volatile_body(table, caller, caller_definition, checked)) {
        throw Failure{Error::Unsupported, "Unverified Volatile wrapper body", unknown_offset,
                      unknown_offset, caller_definition.token, 0, caller_definition.image};
    }
    if (is_matrix_view_caller(table, caller) &&
        !valid_matrix_view_body(table, caller, caller_definition, checked)) {
        throw Failure{Error::Unsupported, "Unverified matrix view helper body", unknown_offset,
                      unknown_offset, caller_definition.token, 0, caller_definition.image};
    }
    if (is_bitconverter_write_caller(scope, caller_definition) &&
        !valid_bitconverter_write_body(table, caller, caller_definition, checked)) {
        throw Failure{Error::Unsupported, "Unverified BitConverter write helper body", unknown_offset,
                      unknown_offset, caller_definition.token, 0, caller_definition.image};
    }
    validate_atomic_views(table, caller, checked);
}

bool valid_boxed_primitive_site(const types::InstantiationTable& table, std::uint32_t caller,
                                const ir::ManagedSite& site, const ir::CheckedMethod* checked) {
    return raw_data::valid_boxed_primitive_site_impl(table, caller, site, checked);
}

}  // namespace novaclr::bcl::net10
