#include "call_driver.h"
#include "core_activation.h"
#include "host_values.h"
#include "tracing_session.h"

#include "base/kernel.h"
#include "bcl/net10/assembly_query.h"
#include "bcl/net10/arg_iterator.h"
#include "bcl/net10/atomic_view.h"
#include "bcl/net10/bit_cast.h"
#include "bcl/net10/bitconverter_write.h"
#include "bcl/net10/class_constructor.h"
#include "bcl/net10/clone_view.h"
#include "bcl/net10/core_bootstrap.h"
#include "bcl/net10/field_span.h"
#include "bcl/net10/lifetime_services.h"
#include "bcl/net10/managed_services.h"
#include "bcl/net10/matrix_views.h"
#include "bcl/net10/object_hash.h"
#include "bcl/net10/platform_sync_services.h"
#include "bcl/net10/resource_services.h"
#include "bcl/net10/service_catalog.h"
#include "bcl/net10/simd_views.h"
#include "bcl/net10/span_address_ops.h"
#include "bcl/net10/array_assignment.h"
#include "bcl/net10/span_return.h"
#include "bcl/net10/read_view.h"
#include "bcl/net10/readonly_bytes.h"
#include "bcl/net10/stack_span.h"
#include "bcl/net10/string_constructor.h"
#include "bcl/net10/tracing_services.h"
#include "bcl/net10/windows_locale_service.h"
#include "bcl/net10/windows_locale_site.h"
#include "bcl/net10/zero_window_service.h"
#include "interp/slot_machine.h"
#include "prepare/call_plan.h"
#include "prepare/local_alloc.h"
#include "prepare/managed_calli.h"
#include "prepare/managed_plan.h"
#include "prepare/obligations.h"
#include "prepare/pinned_string.h"
#include "prepare/stack_struct_view.h"
#include "prepare/runtime_type.h"
#include "types/assignability.h"
#include "types/dispatch_map.h"
#include "types/signature_modifiers.h"
#include "vm/call_stack.h"
#include "vm/delegate_object.h"
#include "bcl/net10/delegate_service.h"
#include "bcl/net10/delegate_view.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/object_ops.h"
#include "vm/static_state.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <new>
#include <optional>
#include <set>

namespace novaclr::runtime {
namespace {

using Method = CallProgram::Method;
using Index = std::uint32_t;
using ir::CallTransfer;
using ir::ManagedOp;
using ir::Kind;
using bcl::net10::Service;

enum class Collection { Explicit, Stress, Pressure };

Index host_kind(const types::InstantiationTable& table, types::TypeId type) {
    switch (table.type(type).element) {
    case 0x08: return 1;
    case 0x0a: return 2;
    case 0x0c: return 3;
    case 0x0d: return 4;
    case 0x1c: return 5;
    default: throw Failure{Error::Unsupported, "unsupported host value type"};
    }
}

HostValue scalar_result(Index kind, std::uint64_t bits) {
    if (kind < 1 || kind > 4) {
        throw Failure{Error::InternalError, "scalar return lost its host value shape"};
    }
    return {kind, kind == 1 || kind == 3 ? static_cast<Index>(bits) : bits, {}};
}

bool is_lifetime_op(std::uint32_t service) noexcept {
    return service == static_cast<std::uint32_t>(LifetimeOp::WaitForPendingFinalizers) ||
           service == static_cast<std::uint32_t>(LifetimeOp::SuppressFinalize) ||
           service == static_cast<std::uint32_t>(LifetimeOp::ReRegisterForFinalize);
}

bool allows_lifetime_finalizer_hierarchy(const types::InstantiationTable& table,
                                         types::TypeId type, bool& uses_framework,
                                         bool allow_tracing = false) {
    uses_framework = false;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto object_def = core ? scope.find_type(*core, "System", "Object") : types::Definition{};
    auto cur = table.type(type).definition;
    for (unsigned depth = 0; depth < 64u && cur.token; ++depth) {
        if (cur == object_def) {
            return true;
        }
        if (scope.is_framework(cur.image)) {
            const auto boundary = bcl::net10::classify_lifetime_boundary(scope, cur);
            if (boundary != bcl::net10::LifetimeBoundary::RuntimeLifetime &&
                !(allow_tracing &&
                  boundary == bcl::net10::LifetimeBoundary::PlatformEventTracing)) {
                return false;
            }
            uses_framework = true;
        }
        const auto& tables = scope.image(cur.image).tables();
        const auto coded = tables.column(cur.token, 3);
        if (!coded) {
            return false;
        }
        const auto tag = coded & 3u;
        if (tag == 0u || tag == 1u) {
            cur = scope.type(cur.image, (tag ? 0x01000000u : 0x02000000u) | (coded >> 2));
        } else if (tag == 2u) {
            const auto blob = tables.blob(tables.column(0x1b000000u | (coded >> 2), 0));
            if (blob.size < 3 || blob.data[0] != 0x15u || blob.data[1] != 0x12u) {
                return false;
            }
            std::uint32_t raw = 0;
            const auto b0 = blob.data[2];
            if ((b0 & 0x80u) == 0u) {
                raw = b0;
            } else if ((b0 & 0xc0u) == 0x80u && blob.size >= 4) {
                raw = (static_cast<std::uint32_t>(b0 & 0x3fu) << 8) | blob.data[3];
            } else if ((b0 & 0xe0u) == 0xc0u && blob.size >= 6) {
                raw = (static_cast<std::uint32_t>(b0 & 0x1fu) << 24) |
                      (static_cast<std::uint32_t>(blob.data[3]) << 16) |
                      (static_cast<std::uint32_t>(blob.data[4]) << 8) | blob.data[5];
            } else {
                return false;
            }
            const auto gtag = raw & 3u;
            if (gtag > 1u) {
                return false;
            }
            cur = scope.type(cur.image, (gtag ? 0x01000000u : 0x02000000u) | (raw >> 2));
        } else {
            return false;
        }
    }
    return false;
}

bool valid_lifetime_site(const ir::ManagedSite& site) noexcept {
    const auto op = static_cast<LifetimeOp>(site.binding.service);
    if (site.op != ManagedOp::Call || site.result.kind != Kind::Void ||
        site.binding.owner.kind != Kind::Void || site.binding.constructor ||
        site.binding.function || site.binding.delegate || site.binding.host_callback ||
        site.binding.constrained_type || site.binding.transfer != CallTransfer::Normal ||
        site.binding.vararg_start != UINT32_MAX) {
        return false;
    }
    if (op == LifetimeOp::WaitForPendingFinalizers) {
        return site.count == 0 && site.binding.parameters.empty();
    }
    if (op == LifetimeOp::SuppressFinalize || op == LifetimeOp::ReRegisterForFinalize) {
        return site.count == 1 && site.binding.parameters.size() == 1 &&
               site.binding.parameters.front().kind == Kind::Ref;
    }
    return false;
}

bool service_available(Service id, const ir::ManagedSite& site, const prepare::CallPlan& plan,
                       const prepare::PlannedMethod& caller) {
    const auto table = plan.instances;
    if (table) {
        bcl::net10::validate_restricted_site(*table, caller.id, site, &caller.checked);
    } else if (id == Service::MoveBytes || id == Service::MoveReferences || id == Service::PollGc ||
               id == Service::SameAddress || id == Service::ByteDistance ||
               id == Service::NullLocation || id == Service::IsNullLocation ||
               id == Service::RvaFieldData || id == Service::ClearBytes ||
               id == Service::AddBytesNativeUInt || id == Service::AddBytesNativeInt ||
               id == Service::ArrayByteSlice || id == Service::ReadonlyByteWiden ||
               id == Service::BoxedPrimitiveData || id == Service::BoxedPrimitiveView ||
               id == Service::ArrayElementReinterpret || id == Service::ArrayAssignmentQuery ||
               id == Service::ArrayPrimitiveAssignmentQuery || id == Service::ReinterpretByRef ||
               id == Service::ArrayGetValueQuery || id == Service::BoxArrayElement ||
               id == Service::MathIntrinsic ||
               id == Service::ReinterpretValue || id == Service::IdentityByRef ||
               id == Service::VolatileBorrow || id == Service::VolatileView ||
               id == Service::VolatileResult ||
               id == Service::SkipInit ||
               id == Service::SubtractByRefInt32 ||
               id == Service::SubtractByRefNativeInt ||
               id == Service::SubtractByRefNativeUInt ||
               id == Service::AddressLessThan ||
               id == Service::AddressGreaterThan ||
               id == Service::WriteUnaligned ||
               id == Service::MathSinCos ||
               id == Service::FloatToIntegerNative ||
               bcl::net10::is_simd_service(id) ||
               bcl::net10::is_matrix_view_service(id) ||
               bcl::net10::is_guid_view_service(id) ||
               id == Service::SameRootByteOffset ||
               id == Service::ReadonlySpanGetReference ||
               id == Service::ArrayRawDataReference) {
        return false;
    }
    if (bcl::net10::delegate_service(id)) {
        return table && table->method(caller.id).definition == caller.definition;
    }
    if (id == Service::ReadonlyBytes && table && bcl::net10::span_cast_caller(*table, caller.id, true)) {
        return bcl::net10::supports_service(id) &&
               caller.definition == table->method(caller.id).definition &&
               bcl::net10::valid_span_cast_site(*table, caller.id, site, &caller.checked);
    }
    if (id == Service::ReinterpretByRef && table && bcl::net10::span_cast_caller(*table, caller.id, false)) {
        return bcl::net10::supports_service(id) &&
               caller.definition == table->method(caller.id).definition &&
               bcl::net10::valid_span_cast_site(*table, caller.id, site, &caller.checked);
    }
    if (id == Service::IdentityByRef) {
        return table && bcl::net10::supports_service(id) &&
               caller.definition == table->method(caller.id).definition &&
               !bcl::net10::span_cast_caller(*table, caller.id, false) &&
               !bcl::net10::span_cast_caller(*table, caller.id, true) &&
               bcl::net10::valid_identity_byref_view(*table, caller.id, site);
    }
    if (id == Service::MetadataView || id == Service::MetadataFlags || id == Service::TypeEquivalent ||
        id == Service::ReadonlyBytes ||
        id == Service::ReinterpretValue ||
        id == Service::BitwiseEquatable ||
        id == Service::ExactArrayIdentity) {
        return table && bcl::net10::supports_service(id) && caller.definition == table->method(caller.id).definition;
    }
    if (id == Service::AtomicReferenceView || id == Service::AtomicIntegerView) {
        if (!table || !bcl::net10::supports_service(id) ||
            caller.definition != table->method(caller.id).definition) {
            return false;
        }
        try {
            bcl::net10::validate_atomic_views(*table, caller.id, caller.checked);
            return true;
        } catch (const Failure&) {
            return false;
        }
    }
    if (id == Service::StageZeroWindow) {
        return table && bcl::net10::valid_zero_window_site(*table, caller.id, site, &caller.checked);
    }
    if (bcl::net10::clone_service(id)) {
        return table && bcl::net10::clone_site(*table, caller.id, site);
    }
    if (bcl::net10::factory_service(id)) {
        const auto proof = plan.dispatch.factory(caller.id);
        const bool activation = id == Service::ActivateGeneric;
        if (!table || !proof || !site.binding.symbol || proof->targets.empty() ||
            proof->service(*table, site.binding.symbol, site.op, site.il_offset) != id) {
            return false;
        }
        const auto& target = table->method(site.binding.symbol);
        if (site.binding.parameters.size() != target.parameters.size()) return false;
        for (std::size_t i = 0; i < target.parameters.size(); ++i) {
            if (!(site.binding.parameters[i] == ir::ValueType{Kind::Ref, target.parameters[i]})) return false;
        }
        return table->method(caller.id).definition == caller.definition &&
               site.count == 2 && site.source == site.destination &&
               site.binding.owner == (activation ? ir::ValueType{} : ir::ValueType{Kind::Ref, target.owner}) &&
               !site.binding.function && !site.binding.constructor && !site.binding.delegate &&
               site.result.kind == (id == Service::TypeAssignable ? Kind::I32 : Kind::Ref) &&
               site.result.type == target.result && site.binding.value == site.result &&
               !site.binding.constrained_type;
    }
    if (id == Service::StringTerminatedView || id == Service::PinnedArrayView) {
        return table && prepare::valid_pinned_string_site(*table, caller.id, site);
    }
    if (id == Service::StructFieldTailView) {
        return table && prepare::valid_stack_struct_view_site(
            *table, caller.id, caller.definition, caller.checked, site);
    }
    if (bcl::net10::is_guid_view_service(id)) {
        return table && bcl::net10::valid_guid_equals_site(
            *table, caller.id, caller.definition, site, &caller.checked);
    }
    if (id == Service::StringFill) {
        if (site.op == ManagedOp::Call) {
            return table && prepare::valid_pinned_string_site(*table, caller.id, site);
        }
        if (site.op == ManagedOp::FieldAddress) {
            return site.count == 1 && site.result.kind == Kind::ByRef &&
                   site.binding.owner.kind == Kind::Ref && table &&
                   bcl::net10::is_string_fill(*table, caller.id, site.binding.symbol, site.il_offset);
        }
        return site.op == ManagedOp::StoreField && site.count == 2 &&
               site.result.kind == Kind::Void && site.binding.owner.kind == Kind::Ref &&
               site.binding.value.kind == Kind::I32 && site.binding.value.type && table &&
               table->type(site.binding.value.type).element == 0x03 && !site.binding.unaligned &&
               bcl::net10::is_string_store(*table, caller.id, site.binding.symbol, site.il_offset);
    }
    if (id == Service::ArrayByteSlice) {
        return table && bcl::net10::valid_array_byte_slice(*table, caller.id, site, &caller.checked);
    }
    if (id == Service::ReadonlyByteWiden) {
        return table && bcl::net10::supports_service(id) &&
               caller.definition == table->method(caller.id).definition &&
               bcl::net10::readonly_bytes::valid_readonly_byte_widen(
                   *table, caller.id, site, &caller.checked);
    }
    if (id == Service::BoxedPrimitiveData || id == Service::BoxedPrimitiveView) {
        return table && bcl::net10::supports_service(id) &&
               caller.definition == table->method(caller.id).definition &&
               bcl::net10::valid_boxed_primitive_site(*table, caller.id, site, &caller.checked);
    }
    if (id == Service::ArrayElementReinterpret) {
        return table && bcl::net10::supports_service(id) &&
               caller.definition == table->method(caller.id).definition &&
               bcl::net10::valid_array_element_reinterpret_site(*table, caller.id, site, &caller.checked);
    }
    if (id == Service::ArrayAssignmentQuery) {
        return table && bcl::net10::supports_service(id) &&
               caller.definition == table->method(caller.id).definition &&
               bcl::net10::valid_assignment_site(*table, caller.id, site, &caller.checked);
    }
    if (id == Service::ArrayPrimitiveAssignmentQuery) {
        return table && bcl::net10::supports_service(id) &&
               caller.definition == table->method(caller.id).definition &&
               bcl::net10::valid_primitive_assignment_site(*table, caller.id, site);
    }
    if (id == Service::ArrayGetValueQuery) {
        return table && bcl::net10::supports_service(id) &&
               caller.definition == table->method(caller.id).definition &&
               bcl::net10::valid_array_get_value_site(*table, caller.id, site, &caller.checked);
    }
    if (id == Service::BoxArrayElement) {
        return table && caller.definition == table->method(caller.id).definition &&
               bcl::net10::valid_array_get_value_site(*table, caller.id, site, &caller.checked);
    }
    if (id == Service::ArrayElementCorType) {
        return table && prepare::valid_array_element_cor_type_site(*table, caller.id, site);
    }
    if (id == Service::BoxValue) {
        return table && bcl::net10::readonly_bytes::valid_box_value_site(*table, caller.id, site);
    }
    if (site.op != ManagedOp::Call) {
        return false;
    }
    if (id == Service::ProbabilisticCharSearch) {
        return table && bcl::net10::supports_service(id) &&
               bcl::net10::readonly_bytes::valid_probabilistic_char_search_site(*table, caller.id, site);
    }
    if (id == Service::TypeReceiver || id == Service::ResolveRuntimeType) {
        const auto& binding = site.binding;
        if (!table || !binding.symbol || binding.owner.kind != Kind::Void ||
            binding.constrained_type || binding.constructor || site.count != 1 ||
            binding.parameters.size() != 1 || !(binding.value == site.result)) {
            return false;
        }
        const auto& source = table->method(caller.id);
        const auto& target = table->method(binding.symbol);
        const ir::ValueType receiver{Kind::Ref, source.owner};
        const ir::ValueType result{Kind::Ref, target.result};
        // The pinned wrapper has no locals. Its one stack operand aliases
        // neither the original this argument nor a raw native slot.
        const auto rooted = [&](Index slot) {
            return std::find(site.roots.begin(), site.roots.end(), ir::Root{slot, receiver}) != site.roots.end();
        };
        return site.source == 1 && site.destination == site.source && rooted(0) && rooted(site.source) &&
               source.definition == caller.definition && binding.parameters.front() == receiver &&
               binding.value == (id == Service::TypeReceiver ? receiver : result) &&
               bcl::net10::object_type_operation(table->scope(), source.definition,
                                                 target.definition, site.il_offset) == id;
    }
    if (id == Service::GetAssemblyIfExists) {
        return table && bcl::net10::assembly_site(*table, caller.id, site);
    }
    if (prepare::is_runtime_type_service(id)) {
        return table && prepare::valid_runtime_type_site(*table, caller.id, site);
    }
    if (id == Service::TryIdentityHash || id == Service::IdentityHashBorrow || id == Service::IdentityHash) {
        return table && bcl::net10::valid_hash_site(*table, caller.id, site);
    }
    if (id == Service::SpanCovariance) {
        return table && site.count == 1 && site.destination == site.source &&
               site.result == site.binding.value &&
               bcl::net10::span_covariance_site(*table, caller.id, site.binding, site.il_offset);
    }
    if (id == Service::WindowsLocaleName || id == Service::WindowsLocaleInt ||
        id == Service::WindowsLocaleString ||
        id == Service::WindowsLanguageSize || id == Service::WindowsLanguageData) {
        return table && bcl::net10::windows_locale_site(*table, caller.id, site);
    }
    if (id == Service::ArgIteratorInit || id == Service::ArgIteratorNext ||
        id == Service::ArgIteratorNextType) {
        return table && bcl::net10::valid_arg_iterator_site(*table, caller.id, site);
    }
    switch (id) {
    case Service::WindowsTickCount64:
    case Service::WindowsThreadId:
        return table && bcl::net10::supports_service(id) && site.binding.symbol &&
               caller.definition == table->method(caller.id).definition &&
               !site.count && !site.binding.constrained_type && site.binding.owner.kind == Kind::Void &&
               site.binding.transfer == ir::CallTransfer::Normal &&
               site.result.kind == (id == Service::WindowsTickCount64 ? Kind::I64 : Kind::I32) &&
               site.result.type == table->method(site.binding.symbol).result &&
               site.result == site.binding.value && site.binding.parameters.empty() &&
               bcl::net10::classify_service_at(table->scope(), caller.definition,
                   table->method(site.binding.symbol).definition) == id;
    case Service::AtomicExchange:
    case Service::AtomicCompareExchange:
    case Service::AtomicExchangeAdd:
    case Service::ExchangeObject:
    case Service::CompareExchangeObject: {
        if (!table || !site.binding.symbol || site.binding.owner.kind != Kind::Void ||
            site.binding.constrained_type || site.binding.transfer != ir::CallTransfer::Normal ||
            site.result.readonly_byref || !(site.result == site.binding.value)) {
            return false;
        }
        const bool ref = id == Service::ExchangeObject || id == Service::CompareExchangeObject;
        const bool cas = id == Service::AtomicCompareExchange || id == Service::CompareExchangeObject;
        const auto& target = table->method(site.binding.symbol);
        const auto expected_type = target.result;
        if (!expected_type || site.count != (cas ? 3u : 2u) ||
            site.binding.parameters.size() != site.count ||
            site.result.type != expected_type ||
            !(site.binding.parameters[0] == ir::ValueType{Kind::ByRef, expected_type}) ||
            !(site.binding.parameters[1] == site.result) ||
            (cas && !(site.binding.parameters[2] == site.result))) {
            return false;
        }
        const auto elem = table->type(expected_type).element;
        const bool atomic_read_cas = id == Service::AtomicCompareExchange &&
            bcl::net10::atomic_read_cas_target(table->scope(), caller.definition, target.definition);
        const bool valid_shape = ref
            ? (site.result.kind == Kind::Ref && elem == 0x1cu)
            : (((elem == 0x0au || (atomic_read_cas && elem == 0x0bu)) && site.result.kind == Kind::I64) ||
               (site.result.kind == Kind::I32 &&
                (elem == 0x08u || (id != Service::AtomicExchangeAdd && (elem == 0x05u || elem == 0x07u)))));
        return valid_shape &&
               (atomic_read_cas ||
                bcl::net10::classify_service_at(table->scope(), caller.definition, target.definition) == id);
    }
    case Service::AtomicBarrier:
        return table && site.binding.symbol && site.binding.owner.kind == Kind::Void &&
               !site.binding.constrained_type && site.binding.transfer == ir::CallTransfer::Normal &&
               !site.count && site.binding.parameters.empty() &&
               site.result.kind == Kind::Void && site.binding.value.kind == Kind::Void &&
               caller.definition == table->method(caller.id).definition &&
               bcl::net10::classify_service_at(table->scope(), caller.definition,
                   table->method(site.binding.symbol).definition) == id;
    case Service::IsNullLocation:
        return table && site.binding.owner.kind == Kind::Void &&
               site.count == site.binding.parameters.size() &&
               bcl::net10::classify_service_at(table->scope(), caller.definition,
                   table->method(site.binding.symbol).definition) == id;
    case Service::VolatileBorrow:
    case Service::VolatileView:
    case Service::VolatileResult:
        return table && bcl::net10::supports_service(id) &&
               caller.definition == table->method(caller.id).definition &&
               bcl::net10::valid_volatile_site(*table, caller.id, site, &caller.checked);
    default:
        break;
    }
    if (id == Service::BitCastIdentityView || id == Service::BitCastIdentity) {
        return table && bcl::net10::supports_service(id) &&
               bcl::net10::valid_bit_cast_identity_site(*table, caller.id, site, &caller.checked);
    }
    if (bcl::net10::is_matrix_view_service(id)) {
        return table && bcl::net10::supports_service(id) &&
               bcl::net10::valid_matrix_view_site(*table, caller.id, caller.definition, site,
                                                  &caller.checked);
    }
    if (table && bcl::net10::bit_cast_body(*table, caller.id)) {
        return site.count == 1 && site.source == site.destination && site.result == site.binding.value &&
               bcl::net10::bit_cast_service(*table, caller.id, site.binding, site.il_offset) == id;
    }
    if (id == Service::X86IsSupported) {
        if (!table || site.count || !site.binding.parameters.empty() || site.binding.owner.kind != Kind::Void ||
            site.result.kind != Kind::I32 || !(site.result == site.binding.value)) {
            return false;
        }
        const auto& target = table->method(site.binding.symbol);
        return target.parameters.empty() && target.arguments.empty() && target.result == site.result.type &&
               bcl::net10::classify_service_at(table->scope(), caller.definition, target.definition) == id;
    }
    if (id == Service::MathIntrinsic) {
        if (!table || !bcl::net10::intrinsic_call::static_call(site.binding) ||
            caller.definition != table->method(caller.id).definition ||
            !site.count || site.count > 3 || site.count != site.binding.parameters.size() ||
            !site.result.type || !(site.result == site.binding.value)) {
            return false;
        }
        const auto& target = table->method(site.binding.symbol);
        if (!target.arguments.empty() || target.parameters.size() != site.count ||
            target.result != site.result.type ||
            bcl::net10::classify_service_at(table->scope(), caller.definition, target.definition) != id) {
            return false;
        }
        const auto elem = table->type(site.result.type).element;
        const ir::ValueType expected{elem == 0x0c ? Kind::F32 : Kind::F64, site.result.type};
        if ((elem != 0x0c && elem != 0x0d) || !(site.result == expected)) {
            return false;
        }
        for (std::size_t i = 0; i < site.count; ++i) {
            if (target.parameters[i] != expected.type || !(site.binding.parameters[i] == expected)) {
                return false;
            }
        }
        return true;
    }
    if (id == Service::SkipInit) {
        if (!table || !bcl::net10::supports_service(id) ||
            caller.definition != table->method(caller.id).definition ||
            site.count != 1 || site.result.kind != Kind::Void ||
            site.binding.value.kind != Kind::Void || !site.binding.writes_last_argument ||
            site.binding.parameters.size() != 1 ||
            site.binding.parameters.front().kind != Kind::ByRef ||
            site.binding.parameters.front().readonly_byref) {
            return false;
        }
        auto plain = site.binding;
        plain.writes_last_argument = false;
        if (!bcl::net10::intrinsic_call::static_call(plain)) {
            return false;
        }
        const auto& target = table->method(site.binding.symbol);
        const auto target_type = site.binding.parameters.front().type;
        if (!target_type || target.arguments.size() != 1 || target.arguments.front() != target_type ||
            target.parameters.size() != 1 || types::is_byref_like(*table, target_type) ||
            bcl::net10::classify_service_at(table->scope(), caller.definition, target.definition) != id) {
            return false;
        }
        bool matched = false;
        for (const auto& root : site.roots) {
            if (root.slot != site.source) continue;
            if (matched || !(root.value == site.binding.parameters.front())) return false;
            matched = true;
        }
        return matched;
    }
    if (id == Service::SubtractByRefInt32 || id == Service::SubtractByRefNativeInt ||
        id == Service::SubtractByRefNativeUInt || id == Service::AddressLessThan ||
        id == Service::AddressGreaterThan) {
        return table && bcl::net10::supports_service(id) &&
               caller.definition == table->method(caller.id).definition;
    }
    if (id == Service::SameRootByteOffset) {
        return table && bcl::net10::supports_service(id) &&
               caller.definition == table->method(caller.id).definition &&
               bcl::net10::valid_same_root_byte_offset_site(*table, caller.id, site);
    }
    if (id == Service::ReadonlySpanGetReference) {
        return table && bcl::net10::supports_service(id) &&
               caller.definition == table->method(caller.id).definition &&
               bcl::net10::valid_readonly_span_ref_site(*table, caller.id, site, &caller.checked);
    }
    if (id == Service::ArrayRawDataReference) {
        return table && bcl::net10::supports_service(id) &&
               caller.definition == table->method(caller.id).definition &&
               bcl::net10::valid_array_raw_data_ref_site(*table, caller.id, site, &caller.checked);
    }
    if (bcl::net10::is_simd_service(id)) {
        return table && bcl::net10::supports_service(id) &&
               bcl::net10::valid_simd_service_site(*table, caller.id, caller.definition, site);
    }
    if (id == Service::WriteUnaligned && table &&
        bcl::net10::is_bitconverter_write_caller(table->scope(), caller.definition)) {
        return bcl::net10::supports_service(id) &&
               bcl::net10::valid_bitconverter_write_site(*table, caller.id, caller.definition,
                                                         site, &caller.checked);
    }
    if (id == Service::MathSinCos) {
        return table && bcl::net10::supports_service(id) &&
               bcl::net10::valid_math_sincos_site(*table, caller.id, caller.definition, site);
    }
    if (id == Service::FloatToIntegerNative) {
        return table && bcl::net10::supports_service(id) &&
               bcl::net10::valid_float_to_int_native_site(*table, caller.id, caller.definition, site);
    }
    if (id == Service::RefuseFailFast) {
        const auto& parameters = site.binding.parameters;
        return site.count == 4 && site.result.kind == Kind::Void && table &&
               parameters.size() == 4 && parameters[0].kind == Kind::ByRef &&
               parameters[1].kind == Kind::Ref && parameters[2].kind == Kind::Ref &&
               parameters[3].kind == Kind::Ref &&
               bcl::net10::classify_service_at(table->scope(), caller.definition,
                   table->method(site.binding.symbol).definition) == id;
    }
    if (id == Service::FastAllocateString) {
        return site.count == 1 && site.result.kind == Kind::Ref &&
               site.binding.parameters.size() == 1 &&
               site.binding.parameters.front().kind == Kind::NativeInt && table &&
               bcl::net10::classify_service_at(table->scope(), caller.definition,
                   table->method(site.binding.symbol).definition) == id;
    }
    if (id == Service::Collect || id == Service::PollGc) {
        return site.result.kind == Kind::Void && site.count == (id == Service::Collect ? 3u : 0u);
    }
    if (id == Service::FieldSpanData || id == Service::FieldSpanCast ||
        id == Service::InitializeArrayData) {
        return table && bcl::net10::field_span_service(*table, caller.id, site);
    }
    if (id == Service::RvaFieldAddress) {
        return table && bcl::net10::valid_rva_span_site(*table, caller.id, caller.checked, site);
    }
    if (id == Service::CopyBlockUnaligned) {
        return table && prepare::valid_pinned_string_site(*table, caller.id, site);
    }
    if (id == Service::RunClassConstructor) {
        return site.binding.owner.kind == Kind::Void && site.result.kind == Kind::Void &&
               site.count == 1 && site.binding.parameters.size() == 1 &&
               site.binding.parameters.front().kind == Kind::I32 && table &&
               bcl::net10::is_class_constructor_qcall_site(*table, caller.id,
                                                          site.binding.symbol, site.il_offset) &&
               std::any_of(plan.types.begin(), plan.types.end(),
                           [](const auto& type) { return type.explicit_run; });
    }
    return bcl::net10::supports_service(id);
}

std::int32_t signed_bits(Index bits) noexcept {
    return bits <= INT32_MAX ? static_cast<std::int32_t>(bits)
                             : -1 - static_cast<std::int32_t>(~bits);
}

template<class Record>
const Record& lookup(const std::vector<Record>& table, Index id) {
    const auto found = std::lower_bound(table.begin(), table.end(), id,
        [](const Record& row, Index key) { return row.id < key; });
    if (found == table.end() || found->id != id) {
        throw Failure{Error::InternalError, "unbound call plan target"};
    }
    return *found;
}

template<class Record>
void index_records(std::vector<Record>& table) {
    std::sort(table.begin(), table.end(), [](const Record& a, const Record& b) {
        return a.id < b.id;
    });
    Index previous = 0;
    for (const auto& record : table) {
        if (record.id == previous) {
            throw Failure{Error::InternalError, "missing or duplicate call plan identity"};
        }
        previous = record.id;
    }
}

// The verifier also models operations that are legal only inside a proven
// projection. Authorize the final physical inputs and result after rewriting.
// New IR operations stay unavailable until their execution contract is listed.
void validate_site(const ir::ManagedSite& site, bool entry, bool returns_value) {
    const auto shape = [&](Index inputs, bool output) {
        if (site.count != inputs || (site.result.kind != Kind::Void) != output) {
            throw Failure{Error::InternalError, "invalid managed operation shape"};
        }
    };
    switch (site.op) {
    case ManagedOp::ResourceScale:
    case ManagedOp::ResourceAdd:
        break;
    case ManagedOp::AddressNull:
    case ManagedOp::AddressCast:
        if (site.result.kind != Kind::ByRef || !site.result.type) {
            throw Failure{Error::InternalError, "invalid checked address conversion"};
        }
        return shape(1, true);
    case ManagedOp::AddressScale:
        if (site.result.kind != Kind::NativeInt) {
            throw Failure{Error::InternalError, "invalid checked address scale"};
        }
        return shape(2, true);
    case ManagedOp::AddressAdd:
    case ManagedOp::AddressSub:
        if (site.result.kind != Kind::ByRef || !site.result.type ||
            (site.binding.value.kind != Kind::I32 && site.binding.value.kind != Kind::NativeInt)) {
            throw Failure{Error::InternalError, "invalid checked address offset"};
        }
        return shape(2, true);
    case ManagedOp::AddressLoad: {
        if ((site.result.kind != Kind::I32 && site.result.kind != Kind::I64) ||
            !site.result.type || site.result.readonly_byref ||
            site.binding.owner.kind != Kind::ByRef || !site.binding.owner.type ||
            !site.binding.owner.readonly_byref ||
            site.binding.value.type != site.binding.owner.type) {
            throw Failure{Error::InternalError, "invalid checked address load"};
        }
        bool rooted = false;
        for (const auto& root : site.roots) {
            if (root.slot == site.source) {
                if (rooted || !(root.value == site.binding.owner)) {
                    throw Failure{Error::InternalError, "invalid checked address load root"};
                }
                rooted = true;
            }
        }
        if (!rooted) {
            throw Failure{Error::InternalError, "missing checked address load root"};
        }
        return shape(1, true);
    }
    case ManagedOp::Unbox:
        if (site.result.kind != Kind::ByRef || !site.result.type ||
            site.result.type != site.binding.value.type ||
            site.result.type != site.binding.symbol) {
            throw Failure{Error::InternalError, "Invalid managed address result"};
        }
        return shape(1, true);
    case ManagedOp::LoadFunction:
    case ManagedOp::Null:
    case ManagedOp::LoadString:
    case ManagedOp::LoadStatic:
    case ManagedOp::SizeOf:
    case ManagedOp::Arglist:
        return shape(0, true);
    case ManagedOp::MkRefAny:
    case ManagedOp::RefAnyVal:
    case ManagedOp::RefAnyType:
        return shape(1, true);
    case ManagedOp::Numeric: {
        const auto op = site.binding.numeric;
        const auto type = ir::numeric_result(op, site.binding.value.kind);
        if (type == Kind::Void || type != site.result.kind) {
            throw Failure{Error::InternalError, "invalid numeric operation signature"};
        }
        return shape(ir::numeric_inputs(op), true);
    }
    case ManagedOp::LocalAlloc:
        if (site.source != site.destination || site.result.kind != Kind::ByRef || !site.result.type) {
            throw Failure{Error::InternalError, "invalid local allocation result"};
        }
        return shape(1, true);
    case ManagedOp::LoadVirtualFunction:
    case ManagedOp::Copy:
    case ManagedOp::Address:
    case ManagedOp::NewArray:
    case ManagedOp::ArrayLength:
    case ManagedOp::LoadField:
    case ManagedOp::FieldAddress:
    case ManagedOp::LoadIndirect:
    case ManagedOp::IsInstance:
    case ManagedOp::CastClass:
    case ManagedOp::Box:
    case ManagedOp::UnboxAny:
        return shape(1, true);
    case ManagedOp::NewDelegate:
    case ManagedOp::LoadElement:
    case ManagedOp::ElementAddress:
    case ManagedOp::AddOvf:
    case ManagedOp::SubOvf:
    case ManagedOp::MulOvf:
        return shape(2, true);
    case ManagedOp::Break:
    case ManagedOp::Rethrow:
    case ManagedOp::Leave:
    case ManagedOp::EndFinally:
        return shape(0, false);
    case ManagedOp::Return:
        if (entry || !returns_value) {
            throw Failure{Error::Unsupported, "managed return requires a typed caller"};
        }
        return shape(1, false);
    case ManagedOp::StoreStatic:
    case ManagedOp::InitObject:
    case ManagedOp::Throw:
    case ManagedOp::EndFilter:
    case ManagedOp::Switch:
        return shape(1, false);
    case ManagedOp::StoreField:
    case ManagedOp::StoreIndirect:
    case ManagedOp::CopyObject:
        return shape(2, false);
    case ManagedOp::StoreElement:
    case ManagedOp::CopyBlock:
    case ManagedOp::InitBlock:
        return shape(3, false);
    case ManagedOp::NewObject:
        if (site.result.kind != Kind::Value && site.result.kind != Kind::Ref &&
            site.result.kind != Kind::NativeInt) {
            throw Failure{Error::Unsupported, "unsupported constructor receiver"};
        }
        if (site.result.kind == Kind::NativeInt && site.source != site.destination) {
            throw Failure{Error::InternalError, "invalid native-int constructor destination"};
        }
        return;
    case ManagedOp::InvokeDelegate:
    case ManagedOp::CallIndirect:
        return shape(static_cast<Index>(site.binding.parameters.size()) + 1,
                     site.binding.value.kind != Kind::Void);
    case ManagedOp::Call:
    case ManagedOp::CallVirt:
        return; // Checked against the bound service or callee below.
    case ManagedOp::TypeToken:
        return; // Checked against the exact prepared binding in validate_edges.
    case ManagedOp::StaticAddress:
        if (site.result.kind != Kind::ByRef || !site.result.type ||
            site.result.type != site.binding.value.type) {
            throw Failure{Error::InternalError, "Invalid static address result"};
        }
        return shape(0, true);
    }
    throw Failure{Error::Unsupported, "managed operation has no executable lowering"};
}

void validate_target(const CallProgram& program, const ir::ManagedSite& site, Index id) {
    const auto& target = program.method(id).code;
    const bool ctor = site.op == ManagedOp::NewObject;
    const auto count = site.binding.vararg_start == UINT32_MAX ? site.count : site.binding.vararg_start;
    if (target.argument_count != count + (ctor ? 1u : 0u) ||
        target.returns_value != (!ctor && site.result.kind != Kind::Void)) {
        throw Failure{Error::InternalError, "invalid managed call shape"};
    }
}

void validate_virtual(const CallProgram& program, const types::InstantiationTable* table,
                      Index caller, const ir::ManagedSite& site, bool allow_lifetime) {
    if (!table || !site.count || site.binding.owner.kind == Kind::Void) {
        throw Failure{Error::InternalError, "missing managed receiver"};
    }
    const auto declaration = site.binding.symbol;
    if (!allow_lifetime && table->scope().core_library().has_value() &&
        types::is_finalizer_method(*table, declaration)) {
        throw Failure{Error::Unsupported, "Finalizer invocation requires lifetime runtime"};
    }
    if (!(table->method(declaration).flags & 0x40)) {
        return validate_target(program, site, declaration);
    }
    // A proven null, including one stored in a typed local, always raises
    // at this instruction after argument evaluation.
    if (!site.binding.constrained_type && site.input_facts.size() == site.count &&
        site.input_facts.front().kind == ir::FactKind::Null) {
        return;
    }
    const auto& targets = program.dispatch().targets();
    bool matched = false;
    for (auto it = targets.lower_bound({caller, site.il_offset, declaration, 0}); it != targets.end(); ++it) {
        const auto& [owner, il, slot, receiver] = it->first;
        if (owner != caller || il != site.il_offset || slot != declaration) {
            break;
        }
        if (!allow_lifetime && table->scope().core_library().has_value() &&
            types::is_finalizer_method(*table, it->second.method)) {
            throw Failure{Error::Unsupported, "Finalizer dispatch requires lifetime runtime"};
        }
        validate_target(program, site, it->second.method);
        matched = true;
    }
    if (!matched) {
        throw Failure{Error::Unsupported, "unbound virtual call"};
    }
}

// Encoding validates individual slot positions. Only the completed graph can
// check the relation to the callee's actual frame and result shape.
bool replaceable(const ir::CheckedMethod& source) {
    return source.regions.empty() &&
           std::none_of(source.locals.begin(), source.locals.end(), [](const auto& local) {
               return local.kind == Kind::ByRef || local.kind == Kind::Value;
           }) &&
           std::none_of(source.sites.begin(), source.sites.end(), [](const auto& item) {
               return item.op == ManagedOp::Address || item.op == ManagedOp::LocalAlloc;
           });
}

void validate_transfer(const CallProgram& program, const prepare::PlannedMethod& method,
                       const ir::ManagedSite& site, const types::InstantiationTable* table,
                       bool can_replace) {
    const auto& binding = site.binding;
    const auto& source = method.checked;
    const auto jump = binding.transfer == CallTransfer::Jump;
    if (!table || (!jump && binding.transfer != CallTransfer::Tail) ||
        site.op != ManagedOp::Call || binding.owner.kind != Kind::Void ||
        binding.service || binding.constructor || binding.constrained_type ||
        !can_replace || site.source > source.slot_count ||
        site.count > source.slot_count - site.source ||
        std::any_of(site.roots.begin(), site.roots.end(), [&](const auto& root) {
            return root.value.kind != Kind::Ref || root.slot < source.argument_count ||
                   root.slot >= source.argument_count + source.local_count;
        })) {
        throw Failure{Error::Unsupported, "unsafe frame transfer"};
    }
    const auto& from = table->method(method.id);
    const auto& to = table->method(binding.symbol);
    const auto& target = program.method(binding.symbol).code;
    const auto returns = table->type(to.result).element == 8;
    if (from.definition.image != to.definition.image ||
        !prepare::ordinary_transfer_method(*table, from) || !prepare::ordinary_transfer_method(*table, to) ||
        from.result != to.result || source.returns_value != returns || target.returns_value != returns ||
        source.argument_count != from.parameters.size() || site.count != to.parameters.size() ||
        site.count != target.argument_count || site.count != binding.parameters.size() ||
        !std::equal(binding.parameters.begin(), binding.parameters.end(), to.parameters.begin(),
                    [](const auto& param, Index id) { return param == ir::ValueType{Kind::I32, id}; }) ||
        binding.value.kind != (returns ? Kind::I32 : Kind::Void) ||
        (returns && binding.value.type != to.result) ||
        site.result.kind != (!jump && returns ? Kind::I32 : Kind::Void) ||
        (!jump && returns && (!(site.result == binding.value) || site.destination != site.source)) ||
        (jump && (site.source != 0 || from.parameters != to.parameters ||
                  !types::same_modifiers(table->scope(), from.definition, to.definition))) ||
        (!jump && site.count && site.source != source.argument_count + source.local_count)) {
        throw Failure{Error::Unsupported, "incompatible frame transfer signature"};
    }
}

void validate_native_static(const prepare::CallPlan& plan, const prepare::PlannedMethod& method,
                            const ir::ManagedSite& site, Index owner) {
    const bool native_kind = site.binding.value.kind == Kind::NativeInt;
    const bool function_kind = site.binding.value.kind == Kind::Function;
    const bool native = native_kind || function_kind;
    if (!plan.instances) {
        if (native) {
            throw Failure{Error::Unsupported, "Native static field requires a closed type table"};
        }
        return;
    }
    const auto& field = plan.instances->field(site.binding.symbol);
    const auto code = plan.instances->type(field.value).element;
    if (native_kind != (code == 0x18 || code == 0x19) || function_kind != (code == 0x1b)) {
        throw Failure{Error::Unsupported, "Static native integer type mismatch"};
    }
    if (!native) return;
    const bool readonly_write = site.op == ManagedOp::StoreStatic && (field.flags & 0x20);
    if (field.owner != owner || field.value != site.binding.value.type ||
        (field.flags & 0x3150) != 0x10 || site.binding.value.readonly_byref ||
        (site.op == ManagedOp::LoadStatic && !(site.result == site.binding.value)) ||
        (readonly_write && !std::any_of(plan.types.begin(), plan.types.end(), [&](const auto& type) {
            return type.id == owner && type.initializer == method.id;
        })) ||
        !std::any_of(plan.fields.begin(), plan.fields.end(), [&](const auto& item) {
            return item.id == site.binding.symbol && item.owner == owner && !item.reference && !item.immutable_null;
        })) {
        throw Failure{Error::Unsupported, "Invalid native static binding"};
    }
}

bool verify_promoted_function_producer_body(const prepare::PlannedMethod& pm,
                                            Index& target_fn,
                                            ir::ValueType& result_type) {
    const auto& c = pm.checked;
    if (c.argument_count != 0 || c.local_count != 0 || !c.returns_value ||
        !c.regions.empty() || c.blocks.size() != 1 || c.sites.size() != 2) {
        return false;
    }
    const auto& load = c.sites[0];
    const auto& ret = c.sites[1];
    if (load.op != ManagedOp::LoadFunction || load.count != 0 || load.binding.service ||
        !load.binding.symbol || !(load.result == load.binding.value) ||
        load.result.kind != Kind::Function || !load.result.type || load.result.readonly_byref ||
        load.destination >= c.slot_count) {
        return false;
    }
    if (ret.op != ManagedOp::Return || ret.count != 1 || ret.binding.service ||
        ret.source != load.destination || ret.result.kind != Kind::Void) {
        return false;
    }
    int stage = 0;
    for (const auto& ins : c.instructions) {
        if (ins.op == ir::Op::Nop) continue;
        if (ins.op != ir::Op::Managed) return false;
        if (stage == 0 && ins.y == 0) {
            stage = 1;
        } else if (stage == 1 && ins.y == 1) {
            stage = 2;
        } else {
            return false;
        }
    }
    if (stage != 2) {
        return false;
    }
    target_fn = load.binding.symbol;
    result_type = load.result;
    return true;
}

void validate_edges(const CallProgram& program, const prepare::PlannedMethod& method,
                    const prepare::CallPlan& plan, bool allow_lifetime, bool allow_tracing,
                    bool allow_resources, bool allow_platform_sync,
                    const std::map<Index, ir::ValueType>& promoted_producers) {
    const bool entry = method.id == program.entry().id;
    const bool can_replace = replaceable(method.checked);
    for (const auto& ins : method.checked.instructions) {
        try {
            if (ins.op == ir::Op::Managed) {
                const auto& site = method.checked.sites[ins.y];
                validate_site(site, entry && !plan.host_entry &&
                              program.purpose() == CallProgram::Purpose::Ordinary,
                              method.checked.returns_value);
                if (site.binding.host_callback) {
                    if (!plan.host_entry || site.binding.transfer != CallTransfer::Normal ||
                        site.op != ManagedOp::Call || site.binding.service ||
                        site.binding.vararg_start != UINT32_MAX || site.binding.returns_typed_reference ||
                        site.binding.argument_frame || site.binding.nonzero_result ||
                        site.count != 1 || site.result.kind != Kind::I32 ||
                        !prepare::valid_host_callback(plan, site)) {
                        throw Failure{Error::Unsupported, "unverified host callback"};
                    }
                    continue;
                }
                if (site.binding.returns_typed_reference &&
                    (site.op != ManagedOp::Call || !plan.instances ||
                     !bcl::net10::returns_typed_reference(plan.instances->scope(),
                         plan.instances->method(site.binding.symbol).definition))) {
                    throw Failure{Error::Unsupported, "unverified typed reference producer"};
                }
                if (site.binding.vararg_start != UINT32_MAX || site.op == ManagedOp::Arglist) {
#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
                    const auto table = plan.instances;
                    if (!table || site.binding.service) {
                        throw Failure{Error::Unsupported, "missing variable argument metadata"};
                    }
                    if (site.op == ManagedOp::Arglist) {
                        if (!table->method(method.id).vararg || site.binding.vararg_start != UINT32_MAX) {
                            throw Failure{Error::Unsupported, "argument handle outside a variable argument method"};
                        }
                    } else {
                        const auto il = table->scope().image(method.definition.image).body(method.definition.token).il;
                        const auto fixed = site.binding.vararg_start;
                        if (site.op != ManagedOp::Call || fixed > site.count || site.il_offset >= il.size ||
                            il.size - site.il_offset < 5 || il.data[site.il_offset] != 0x28) {
                            throw Failure{Error::Unsupported, "invalid variable argument call"};
                        }
                        const auto p = il.data + site.il_offset + 1;
                        const auto token = Index{p[0]} | Index{p[1]} << 8 | Index{p[2]} << 16 | Index{p[3]} << 24;
                        if (table->vararg_count(method.id, token, site.binding.symbol) != site.count - fixed) {
                            throw Failure{Error::Unsupported, "unverified optional argument count"};
                        }
                    }
#else
                    throw Failure{Error::Unsupported, "managed variable arguments require Windows x64"};
#endif
                }
                if (site.binding.transfer != CallTransfer::Normal) {
                    validate_transfer(program, method, site, plan.instances, can_replace);
                    continue;
                }
                if (site.op == ManagedOp::TypeToken) {
                    prepare::validate_type_token(plan, method.id, site);
                }
                if (site.op == ManagedOp::LocalAlloc) {
                    const std::uint8_t element = plan.instances
                        ? plan.instances->type(site.result.type).element : 0;
                    if (!plan.instances ||
                        (!bcl::net10::is_stack_span_site(*plan.instances, method.id, site.il_offset, element) &&
                         !bcl::net10::valid_stack_window(*plan.instances, method.id, method.checked, site) &&
                         !prepare::valid_local_alloc_site(*plan.instances, method.id, method.checked, site) &&
                         !(element == 3 && bcl::net10::windows_locale_allocation(
                             *plan.instances, method.id, site.il_offset)))) {
                        throw Failure{Error::Unsupported, "unverified stack allocation site"};
                    }
                }
                if (site.op == ManagedOp::AddressNull || site.op == ManagedOp::AddressCast ||
                    site.op == ManagedOp::AddressScale || site.op == ManagedOp::AddressAdd ||
                    site.op == ManagedOp::AddressSub || site.op == ManagedOp::AddressLoad) {
                    if (!plan.instances) {
                        throw Failure{Error::Unsupported, "Checked address operation requires a closed type table"};
                    }
                    if (site.op == ManagedOp::AddressCast &&
                        !prepare::valid_address_cast_site(
                            *plan.instances, method.id, method.definition, method.checked, site, entry)) {
                        throw Failure{Error::Unsupported, "Checked address cast site is not verified"};
                    }
                }
                if (site.binding.readonly_field &&
                    (site.op != ManagedOp::FieldAddress || site.binding.service ||
                     !site.result.readonly_byref)) {
                    throw Failure{Error::Unsupported, "invalid read-only field binding"};
                }
                if (site.binding.readonly_receiver) {
                    const bool base_ok = plan.instances && site.binding.symbol && !site.binding.service &&
                        !site.binding.constructor && !site.binding.delegate && !site.binding.function &&
                        !site.binding.host_callback && !site.binding.argument_frame &&
                        !site.binding.returns_typed_reference && !site.binding.writes_last_argument &&
                        !site.binding.writes_receiver &&
                        site.binding.transfer == CallTransfer::Normal &&
                        site.binding.vararg_start == UINT32_MAX;
                    const auto k = site.binding.owner.kind;
                    const bool value_owner = k == Kind::Value || k == Kind::I32 || k == Kind::I64 ||
                                             k == Kind::NativeInt || k == Kind::F32 || k == Kind::F64;
                    const bool direct_value = base_ok && site.op == ManagedOp::Call &&
                                              !site.binding.constrained_type && value_owner;
                    bool constrained_virtual = false;
                    if (base_ok && site.op == ManagedOp::CallVirt && site.binding.constrained_type != 0 &&
                        site.binding.owner.kind != Kind::Void &&
                        site.count == site.binding.parameters.size() + 1) {
                        const auto& table = *plan.instances;
                        const auto constraint = site.binding.constrained_type;
                        const auto& slot = table.method(site.binding.symbol);
                        const auto& ctype = table.type(constraint);
                        const bool is_val = table.is_value_type(constraint);
                        const bool closed_ref = is_val || ctype.element == 0x0eu ||
                                                ctype.element == 0x1cu || ctype.element == 0x1du ||
                                                (!ctype.element && ctype.definition.token != 0u);
                        const bool accessible = ctype.element != 0x01u && ctype.element != 0x0fu &&
                                                ctype.element != 0x10u && ctype.element != 0x16u &&
                                                ctype.element != 0x1bu;
                        if ((slot.flags & 0x50u) == 0x40u &&
                            slot.parameters.size() == site.binding.parameters.size() &&
                            !ctype.open_definition && accessible && closed_ref) {
                            const auto& targets = program.dispatch().targets();
                            Index count = 0;
                            bool all_ok = true;
                            for (auto it = targets.lower_bound(
                                     {method.id, site.il_offset, site.binding.symbol, 0});
                                 it != targets.end(); ++it) {
                                const auto& [owner, il, decl, actual] = it->first;
                                if (owner != method.id || il != site.il_offset ||
                                    decl != site.binding.symbol) {
                                    break;
                                }
                                ++count;
                                if (is_val) {
                                    if (actual != constraint) {
                                        all_ok = false;
                                        break;
                                    }
                                    if (it->second.receiver == types::ReceiverAction::Box) {
                                        if (types::is_byref_like(table, constraint)) {
                                            all_ok = false;
                                            break;
                                        }
                                    } else if (it->second.receiver == types::ReceiverAction::BorrowValue) {
                                        const auto& resolved = table.method(it->second.method);
                                        if (resolved.owner != constraint || (resolved.flags & 0x10u)) {
                                            all_ok = false;
                                            break;
                                        }
                                    } else {
                                        all_ok = false;
                                        break;
                                    }
                                } else if (it->second.receiver != types::ReceiverAction::Dereference &&
                                           it->second.receiver != types::ReceiverAction::Unbox) {
                                    all_ok = false;
                                    break;
                                }
                            }
                            constrained_virtual = all_ok && (is_val ? count == 1 : count >= 1);
                        }
                    }
                    if (!direct_value && !constrained_virtual) {
                        throw Failure{Error::Unsupported, "invalid read-only receiver binding"};
                    }
                }
                if (site.binding.service) {
                    if ((site.binding.service & bcl::net10::lifetime_service_flag) != 0) {
                        if (!allow_lifetime) {
                            throw Failure{Error::Unsupported, "unavailable managed service"};
                        }
                        if (is_lifetime_op(site.binding.service)) {
                            if (plan.host_entry || !valid_lifetime_site(site)) {
                                throw Failure{Error::Unsupported, "unavailable managed service"};
                            }
                            continue;
                        }
                        if (bcl::net10::is_platform_sync_service_tag(site.binding.service)) {
                            if (!allow_platform_sync || !plan.instances || !plan.lifetime_enabled ||
                                !plan.platform_sync_enabled ||
                                !bcl::net10::valid_platform_sync_service_site(*plan.instances, method.id, site)) {
                                throw Failure{Error::Unsupported, "unavailable managed service"};
                            }
                            continue;
                        }
                        if (bcl::net10::is_resource_service_tag(site.binding.service)) {
                            if (!allow_resources || !plan.instances || !plan.lifetime_enabled ||
                                !plan.resources_enabled ||
                                !bcl::net10::valid_resource_service_site(*plan.instances, method.id, site)) {
                                throw Failure{Error::Unsupported, "unavailable managed service"};
                            }
                            continue;
                        }
                        if (bcl::net10::is_tracing_service_tag(site.binding.service)) {
                            if (!allow_tracing || !plan.instances || !plan.lifetime_enabled ||
                                !plan.tracing_enabled ||
                                !bcl::net10::valid_tracing_service_site(*plan.instances, method.id, site)) {
                                throw Failure{Error::Unsupported, "unavailable managed service"};
                            }
                            continue;
                        }
                        if (!plan.instances || !plan.lifetime_enabled ||
                            !bcl::net10::is_lifetime_service_tag(site.binding.service) ||
                            !bcl::net10::valid_lifetime_service_site(
                                *plan.instances, method.id, site,
                                {plan.resource_key_experiment, plan.com_absent_experiment})) {
                            throw Failure{Error::Unsupported, "unavailable managed service"};
                        }
                        continue;
                    }
                    const auto id = static_cast<bcl::net10::Service>(site.binding.service);
                    if (!service_available(id, site, plan, method)) {
                        throw Failure{Error::Unsupported, "unavailable managed service"};
                    }
                    if (id == Service::ActivateGeneric) {
                        const auto* proof = plan.dispatch.factory(method.id);
                        bool has_active = false;
                        for (const auto& item : proof->targets) {
                            if (!proof->site_matches_constructor(*plan.instances, site.il_offset, item.constructor)) {
                                continue;
                            }
                            has_active = true;
                            const auto& ctor = program.method(item.constructor);
                            const auto& expected = plan.instances->method(item.constructor);
                            if (plan.instances->scope().core_library().has_value() &&
                                types::has_finalizer_override(*plan.instances, expected.owner)) {
                                throw Failure{Error::Unsupported,
                                              "Finalizable generic activation is not supported"};
                            }
                            if (ctor.owner != expected.owner || ctor.image != expected.definition.image ||
                                ctor.token != expected.definition.token || ctor.code.argument_count != 1 ||
                                ctor.code.returns_value) {
                                throw Failure{Error::Unsupported, "invalid generic constructor edge"};
                            }
                        }
                        if (!has_active) {
                            throw Failure{Error::Unsupported, "generic activation has no valid constructor"};
                        }
                    }
                } else if (site.op == ManagedOp::NewObject || site.op == ManagedOp::Call) {
                    if (site.op == ManagedOp::NewObject) {
                        if (site.source != site.destination ||
                            site.source + site.count >= method.checked.slot_count) {
                            throw Failure{Error::InternalError, "missing constructor receiver slot"};
                        }
                        if (site.result.kind == Kind::NativeInt) {
                            if (!plan.instances || site.result.readonly_byref ||
                                !(site.binding.owner == site.result) ||
                                !plan.instances->is_value_type(site.result.type)) {
                                throw Failure{Error::Unsupported, "invalid native-int constructor binding"};
                            }
                            const auto elem = plan.instances->type(site.result.type).element;
                            if (elem != 0x18u && elem != 0x19u) {
                                throw Failure{Error::Unsupported, "unsupported native-int constructor type"};
                            }
                        } else if (!allow_lifetime && site.result.kind == Kind::Ref &&
                                   plan.instances && plan.instances->scope().core_library().has_value() &&
                                   types::has_finalizer_override(*plan.instances, site.result.type)) {
                            throw Failure{Error::Unsupported,
                                          "Finalizable object allocation requires lifetime runtime"};
                        }
                    } else if (!allow_lifetime && plan.instances &&
                               plan.instances->scope().core_library().has_value() &&
                               types::is_finalizer_method(*plan.instances, site.binding.symbol)) {
                        throw Failure{Error::Unsupported, "Finalizer invocation requires lifetime runtime"};
                    }
                    if (const auto pit = promoted_producers.find(site.binding.symbol);
                        pit != promoted_producers.end()) {
                        if (site.op != ManagedOp::Call || site.binding.service ||
                            !(site.result == pit->second) || !(site.binding.value == pit->second)) {
                            throw Failure{Error::BadImage,
                                          "Promoted function producer called with non-function return type"};
                        }
                    }
                    if (site.op == ManagedOp::Call && site.result.kind == Kind::Function) {
                        if (!plan.instances) {
                            throw Failure{Error::Unsupported,
                                          "Function-returning call requires a closed type table"};
                        }
                        const auto res_type = plan.instances->method(site.binding.symbol).result;
                        const auto res_elem = plan.instances->type(res_type).element;
                        if (res_elem == 0x1bu) {
                            if (res_type != site.result.type) {
                                throw Failure{Error::BadImage, "Mismatched function return signature"};
                            }
                        } else if (res_elem == 0x18u) {
                            const auto pit = promoted_producers.find(site.binding.symbol);
                            if (pit == promoted_producers.end() || !(site.result == pit->second)) {
                                throw Failure{Error::BadImage,
                                              "Unproven native-int function producer"};
                            }
                        } else {
                            throw Failure{Error::BadImage, "Invalid function return declaration"};
                        }
                    }
                    validate_target(program, site, site.binding.symbol);
                } else if (site.op == ManagedOp::CallIndirect) {
                    if (site.binding.owner.kind == Kind::Function && site.binding.owner.type != 0) {
                        if (site.binding.symbol != 0) {
                            throw Failure{Error::InternalError, "Ambiguous indirect call binding"};
                        }
                        const auto sig = site.binding.owner.type;
                        if (plan.instances && plan.instances->type(sig).element != 0x1bu) {
                            throw Failure{Error::InternalError, "Indirect call requires function signature type"};
                        }
                        const auto& known = program.dispatch().function_targets();
                        const auto group = known.find(sig);
                        if (group != known.end()) {
                            for (const auto target_id : group->second) {
                                if (!allow_lifetime && plan.instances &&
                                    plan.instances->scope().core_library().has_value() &&
                                    types::is_finalizer_method(*plan.instances, target_id)) {
                                    throw Failure{Error::Unsupported,
                                                  "Finalizer indirect call requires lifetime runtime"};
                                }
                                const auto& target = program.method(target_id).code;
                                if (target.argument_count + 1 != site.count ||
                                    target.returns_value != (site.result.kind != Kind::Void)) {
                                    throw Failure{Error::InternalError, "Invalid indirect call shape"};
                                }
                            }
                        }
                    } else {
                        if (promoted_producers.count(site.binding.symbol) ||
                            (plan.instances && prepare::is_function_producer_candidate(
                                                   *plan.instances, site.binding.symbol))) {
                            throw Failure{Error::BadImage,
                                          "Promoted function producer cannot be an indirect target"};
                        }
                        const auto& target = program.method(site.binding.symbol).code;
                        if (target.argument_count + 1 != site.count ||
                            target.returns_value != (site.result.kind != Kind::Void)) {
                            throw Failure{Error::InternalError, "Invalid indirect call shape"};
                        }
                    }
                } else if (site.op == ManagedOp::CallVirt) {
                    validate_virtual(program, plan.instances, method.id, site, allow_lifetime);
                } else if (site.op == ManagedOp::LoadFunction ||
                           site.op == ManagedOp::LoadVirtualFunction) {
                    if (promoted_producers.count(site.binding.symbol) ||
                        (plan.instances && prepare::is_function_producer_candidate(
                                               *plan.instances, site.binding.symbol))) {
                        throw Failure{Error::BadImage,
                                      "Function producer cannot be captured as a function pointer"};
                    }
                    if (!allow_lifetime && plan.instances &&
                        plan.instances->scope().core_library().has_value() &&
                        types::is_finalizer_method(*plan.instances, site.binding.symbol)) {
                        throw Failure{Error::Unsupported, "Finalizer function pointer requires lifetime runtime"};
                    }
                } else if (site.op == ManagedOp::NewDelegate) {
                    if (promoted_producers.count(site.binding.function) ||
                        (plan.instances && prepare::is_function_producer_candidate(
                                               *plan.instances, site.binding.function))) {
                        throw Failure{Error::BadImage,
                                      "Function producer cannot be captured as a delegate"};
                    }
                } else if (site.op == ManagedOp::LoadStatic || site.op == ManagedOp::StoreStatic ||
                           site.op == ManagedOp::StaticAddress) {
                    const auto owner = program.field_owner(site.binding.symbol);
                    validate_native_static(plan, method, site, owner);
                    if (site.op == ManagedOp::StaticAddress) {
                        if (!plan.instances) {
                            throw Failure{Error::Unsupported, "Static address requires a closed type table"};
                        }
                        const auto& field = plan.instances->field(site.binding.symbol);
                        if (field.owner != owner || field.value != site.result.type ||
                            (field.flags & 0x3170) != 0x10 ||
                            !std::any_of(plan.fields.begin(), plan.fields.end(), [&](const auto& item) {
                                return item.id == site.binding.symbol && item.owner == owner &&
                                       !item.thread_static && !item.immutable_null;
                            })) {
                            throw Failure{Error::Unsupported, "Static field is not addressable"};
                        }
                    }
                } else if (site.op == ManagedOp::FieldAddress && plan.instances) {
                    const auto& field = plan.instances->field(site.binding.symbol);
                    if ((field.flags & 0x20u) && plan.instances->type(field.owner).element != 0x0e) {
                        const auto& caller_method = plan.instances->method(method.id);
                        const auto name = plan.instances->scope().image(caller_method.definition.image)
                                              .method(caller_method.definition.token).name;
                        const bool writable = caller_method.owner == field.owner &&
                                              (caller_method.flags & 0x1810u) == 0x1800u &&
                                              name == ".ctor";
                        if (!writable && (!site.binding.readonly_field || !site.result.readonly_byref)) {
                            throw Failure{Error::Unsupported,
                                          "read-only field address requires read-only borrow"};
                        }
                    }
                }
            } else if (ins.op == ir::Op::Call) {
                if (promoted_producers.count(ins.y)) {
                    throw Failure{Error::BadImage, "Promoted function producer cannot be called as scalar"};
                }
                const auto& target = program.method(ins.y).code;
                if (target.argument_count != ins.z ||
                    (target.returns_value && ins.x >= method.checked.slot_count)) {
                    throw Failure{Error::InternalError, "invalid call plan shape"};
                }
            } else if (ins.op == ir::Op::LoadStatic || ins.op == ir::Op::StoreStatic) {
                program.field_owner(ins.y);
            }
        } catch (Failure& failure) {
            failure.il_offset = ins.il_offset;
            failure.image_index = method.definition.image;
            failure.token = method.definition.token;
            throw;
        }
    }
}

vm::FrameSpec frame_spec(const Method& method) noexcept {
    return {method.id, method.token, method.code.slot_count, method.code.argument_count};
}

struct Activation {
    const Method* method;
    Index initializing;
    // A caller suspended for module/type initialization has already charged
    // this instruction. Preserve it across any number of initializer frames.
    std::optional<interp::SlotInstruction> pending;
    Index filter_parent = vm::no_slot;
    bool entered = false;
    // Identity check only. The ordinary typed slots and borrows root the
    // private result between the authorized field address and the return.
    gc::ObjectRef filling_string{};
    gc::ObjectRef allocated_string{};
    std::optional<vm::ManagedAddress> writer{};
    bool writer_lent = false;
    // Nonzero while an intermediate target owns execution. The caller
    // retains the charged Invoke and its original typed operands.
    Index delegate_next = 0;
    // An initializer can suspend a charged virtual call after its receiver
    // has been unboxed, boxed or loaded from an alias. Keep the selected
    // body and its transformed, rooted slot until that same call resumes.
    Index selected = 0;
};

class Invocation {
public:
    Invocation(const CallProgram& program, vm::StaticState& state, interp::Execution& execution,
               CallLimits limits, CallStatus& status, ManagedServices* services)
        : program_(program), state_(state), execution_(execution), status_(status),
          stack_(limits.max_depth, limits.max_slots, program.max_frame_slots()),
          services_(services), limits_(limits) {
        active_.reserve(limits.max_depth);
        if (program.needs_managed()) {
            if (!services || !program.matches(services->types) ||
                &services->types != &services->heap.instances() ||
                &services->layouts != &services->heap.layouts()) {
                throw Failure{Error::WrongState, "missing or inconsistent managed services"};
            }
            values_.emplace(stack_, services->heap.heap());
            eh_.emplace(services->types, services->layouts, services->heap, limits.max_depth);
        }
        if (limits_.attach_stack) {
            if (program.needs_managed()) {
                throw Failure{Error::Unsupported, "scalar stack observer cannot enumerate managed frames"};
            }
            limits_.attach_stack(limits_.stack_context, &stack_);
        }
    }

    ~Invocation() {
        if (program_.needs_tracing() && services_ && services_->tracing) {
            services_->tracing->unwind_init_scopes(0);
        }
        if (limits_.attach_stack) {
            limits_.attach_stack(limits_.stack_context, nullptr);
        }
    }

    std::int32_t run(const std::int32_t* args, Index count, HostCall* host = nullptr,
                     gc::ObjectRef receiver = {}) {
        const auto& entry = program_.entry();
        host_ = host;
        if (receiver.address) {
            // Root this synchronously before any initialization check or stop.
            stack_.enter_typed(frame_spec(entry));
            activate(entry, 0);
            values_->set_reference(0, receiver);
        } else if (host_) {
            stack_.enter_typed(frame_spec(entry));
            activate(entry, 0);
            for (Index i = 0; i < count; ++i) {
                const auto& value = host_->args[i];
                if (value.kind == 5) {
                    values_->set_reference(i, value.object);
                } else {
                    values_->set_bits(i, value.bits);
                }
            }
        } else {
            stack_.enter_i32(frame_spec(entry), args, count);
            activate(entry, 0);
        }
        bool check_entry = true;
        for (;;) {
            auto& current = active_.back();
            auto& frame = stack_.top();
            execution_.method = frame.spec.method;
            execution_.il_offset = frame.il_offset;
            if (check_entry && stack_.depth() == 1) {
                if (initializing(entry.owner, vm::StaticTrigger::Method)) {
                    continue;
                }
                check_entry = false;
            }
            if (!current.pending) {
                const auto& method = *current.method;
                if (!current.entered) {
                    current.entered = true;
                    if (method.compiled) {
                        ++status_.compiled_entries;
                    } else {
                        ++status_.interpreted_entries;
                    }
                }
                current.pending = method.compiled
                    ? method.compiled->resume(method.code, frame.slots, frame.pc, execution_)
                    : interp::resume(method.code, frame.slots, frame.pc, execution_);
                frame.il_offset = execution_.il_offset;
                if (eh_) {
                    eh_->site(frame.il_offset);
                }
                if (current.pending->op == ir::Op::Managed) {
                    ++status_.managed_sites;
                }
            }
            const auto [op, x, y, z, next] = *current.pending;
            switch (op) {
            case ir::Op::Managed:
                if (!values_ || y >= current.method->code.sites.size()) {
                    throw Failure{Error::InternalError, "invalid managed continuation"};
                }
                try {
                    managed(current.method->code.sites[y], next);
                    if (host_ && host_->result.kind) {
                        return 0;
                    }
                } catch (const vm::ObjectFault& fault) {
                    const bcl::CoreBootstrap core(services_->types);
                    before_allocation(core.implicit_exception_type(fault.type_name()));
                    raise(eh_->exception_object(fault.type_name()));
                }
                break;
            case ir::Op::Call: {
                const auto& target = program_.method(y);
                if (initializing(target.owner, vm::StaticTrigger::Method)) {
                    continue;
                }
                call(target, x, next, target.code.returns_value ? x : vm::no_slot);
                break;
            }
            case ir::Op::LoadStatic:
            case ir::Op::StoreStatic: {
                const auto owner = program_.field_owner(y);
                if (initializing(owner, vm::StaticTrigger::Field)) {
                    continue;
                }
                if (op == ir::Op::LoadStatic) {
                    frame.slots[x] = state_.load(owner, y);
                } else {
                    state_.store(owner, y, static_cast<Index>(frame.slots[x]));
                    status_.wrote_statics = true;
                }
                current.pending.reset();
                frame.pc = next;
                break;
            }
            case ir::Op::RetVoid:
            case ir::Op::Ret:
                if (current.filling_string.address ||
                    (op == ir::Op::Ret) != current.method->code.returns_value ||
                    (op == ir::Op::Ret && x >= frame.spec.slot_count)) {
                    throw Failure{Error::InternalError, "invalid backend return shape"};
                }
                if (stack_.depth() == 1) {
                    if (program_.needs_tracing() && services_ && services_->tracing) {
                        services_->tracing->unwind_init_scopes(stack_.depth());
                    }
                    if (op == ir::Op::RetVoid) {
                        if (!receiver.address) {
                            throw Failure{Error::InternalError, "unexpected void root return"};
                        }
                        return 0;
                    }
                    if (host_) {
                        host_->result = scalar_result(program_.host_result(), frame.slots[x]);
                        return 0;
                    }
                    return signed_bits(static_cast<Index>(frame.slots[x]));
                }
                if (values_ && op == ir::Op::Ret) {
                    values_->clear(x);
                }
                returned(op == ir::Op::Ret ? x : vm::no_slot);
                break;
            default:
                throw Failure{Error::InternalError, "unexpected interpreter handoff"};
            }
        }
    }

    void failed(Failure& failure) {
        if (program_.needs_tracing() && services_ && services_->tracing) {
            services_->tracing->unwind_init_scopes(0);
        }
        if (failure.image_index == unknown_offset && !active_.empty()) {
            failure.image_index = active_.back().method->image;
        }
        if (failure.token == 0 && !active_.empty()) {
            failure.token = active_.back().method->token;
        }
        if (failure.il_offset == unknown_offset) {
            failure.il_offset = execution_.il_offset;
        }
        if (failure.steps == 0) {
            failure.steps = execution_.executed;
        }
        if (failure.code == Error::ManagedException) {
            // R2 supports no user handlers. A cached initialization exception
            // crossing another initializer also terminates that initializer.
            for (auto it = active_.rbegin(); it != active_.rend(); ++it) {
                if (it->initializing) {
                    state_.fail(it->initializing, failure);
                }
            }
        } else if (failure.code == Error::InternalError || status_.fail_fast || status_.started_initializer ||
                   status_.wrote_statics || status_.wrote_heap || status_.managed_sites) {
            state_.abort(failure);
            status_.faulted = true;
        }
    }

private:
    void activate(const Method& method, Index initializing_owner, Index first = 0,
                  Index parent = vm::no_slot, bool replaced = false) {
        // A filter is a continuation of its parent, not a method entry.
        active_.push_back({&method, initializing_owner, std::nullopt, parent,
                           parent != vm::no_slot});
        status_.peak_depth = std::max(status_.peak_depth, stack_.depth());
        status_.peak_slots = std::max(status_.peak_slots, stack_.used_slots());
        if (!values_) {
            return;
        }
        if (parent != vm::no_slot) {
            values_->filter(parent, method.code.argument_count + method.code.local_count);
            eh_->enter(stack_.depth() - 1, filter_plan_, false, method.token, method.id);
            return;
        }
        if (stack_.depth() == 1 || replaced) {
            values_->push();
        } else {
            values_->enter(first, method.code.argument_count);
        }
        eh_->enter(stack_.depth() - 1, method.exceptions, initializing_owner != 0, method.token, method.id);
        for (Index i = 0; i < method.code.locals.size(); ++i) {
            const auto type = method.code.locals[i];
            const auto slot = method.code.argument_count + i;
            if (type.kind == Kind::Ref) {
                values_->set_reference(slot, {});
            } else if (type.kind == Kind::Value || type.kind == Kind::TypedRef) {
                values_->set_value(slot, services_->layouts.stack(type.type));
            }
        }
    }

    bool initializing(Index owner, vm::StaticTrigger trigger) {
        vm::InitCall init;
        try {
            init = state_.begin(owner, trigger);
        } catch (const Failure& failure) {
            if (!eh_ || failure.code != Error::ManagedException) {
                throw;
            }
            const auto wrapper = state_.failure_root(owner);
            if (stack_.top().il_offset == unknown_offset) {
                if (host_) {
                    host_->exception = wrapper;
                }
                throw;
            }
            if (!wrapper.address) {
                throw;
            }
            raise(wrapper);
            return true;
        }
        if (!init.method) {
            return false;
        }
        // begin() has marked the owner Running. Even failure to reserve a
        // frame from this point must prevent the next invocation from entering.
        status_.started_initializer = true;
        const auto& method = program_.method(init.method);
        stack_.call(frame_spec(method), 0, 0, vm::no_slot);
        activate(method, init.owner);
        return true;
    }

    void call(const Method& target, Index first, Index next, Index destination, bool ctor = false,
              Index optional_count = UINT32_MAX);
    void replace(const Method& target, Index first, CallTransfer transfer);
    void returned(Index source);
    void managed(const ir::ManagedSite& site, Index next);
    void prepare_roots(const ir::ManagedSite& site);
    ManagedStop stop_position(gc::ObjectRef temporary = {}) {
        const auto& top = stack_.top();
        return {stack_, *values_, *eh_, top.spec.method, top.pc, top.il_offset, temporary};
    }
    void collect(Collection reason, gc::ObjectRef temporary = {});
    void before_allocation(Index type, Index length = 0);
    void before_allocation_batch(const bcl::net10::PlatformSyncCallContext::AllocItem* items,
                                 std::size_t count);
    void before_finalizable_allocation(Index type, Index method, bool allow_framework = false);
    void wait_for_finalizers();
    gc::ObjectRef runtime_type(Index represented);
    void clone_operation(Service service, Index input, Index output);
    void raise(gc::ObjectRef object);
    void transfer(vm::ExceptionAction action);
    void pop_filter();
    void resume_at(Index il_offset);

    const CallProgram& program_;
    vm::StaticState& state_;
    interp::Execution& execution_;
    CallStatus& status_;
    vm::CallStack stack_;
    ManagedServices* services_;
    HostCall* host_ = nullptr;  // Borrowed by this invocation only.
    CallLimits limits_;
    std::optional<vm::ManagedValues> values_;
    std::optional<vm::ExceptionDriver> eh_;
    vm::ExceptionPlan filter_plan_;
    std::vector<gc::ObjectRef> extra_roots_;
    std::vector<Activation> active_;
};

void Invocation::call(const Method& target, Index first, Index next, Index destination, bool ctor,
                      Index optional_count) {
    active_.back().pending.reset();
    stack_.call(frame_spec(target), first, next, destination);
    activate(target, 0, first);
    if (values_) {
        if (optional_count != UINT32_MAX) {
            values_->capture_arguments(first + target.code.argument_count, optional_count);
        }
        // The new frame now owns every input. A constructor receiver is also
        // the caller's protected result, unavailable to IL until normal return.
        for (Index i = ctor ? 1u : 0u; i < target.code.argument_count; ++i) {
            values_->clear_at(stack_.depth() - 2, first + i);
        }
    }
}

void Invocation::replace(const Method& target, Index first, CallTransfer transfer) {
    const auto& current = active_.back();
    if (current.initializing || current.filter_parent != vm::no_slot || current.filling_string.address) {
        throw Failure{Error::Unsupported, "special activation cannot transfer its continuation"};
    }
    // All arguments are scalars. No collection or callback may observe
    // a new stack record with the previous frame's roots or EH origin.
    for (Index i = 0; i < target.code.argument_count; ++i) {
        values_->load_bits(first + i);
    }
    if (program_.needs_tracing() && services_ && services_->tracing) {
        services_->tracing->unwind_init_scopes(stack_.depth());
    }
    stack_.replace_i32(frame_spec(target), first);
    values_->discard();
    eh_->leave_frame();
    active_.pop_back();
    activate(target, 0, 0, vm::no_slot, true);
    if (transfer == CallTransfer::Jump) {
        ++status_.jumps;
    } else {
        ++status_.tail_calls;
    }
}

void Invocation::returned(Index source) {
    if (program_.needs_tracing() && services_ && services_->tracing) {
        services_->tracing->unwind_init_scopes(stack_.depth());
    }
    const auto& current = active_.back();
    if (current.initializing) {
        if (source != vm::no_slot) {
            throw Failure{Error::InternalError, "initializer returned a value"};
        }
        state_.complete(current.initializing);
        if (values_) {
            values_->discard();
        }
        stack_.discard();
    } else if (active_.size() > 1 && active_[active_.size() - 2].delegate_next) {
        // The parent is still stopped at Invoke. Only the final child owns
        // its result slot. A tail replacement inherits this same contract.
        if ((source != vm::no_slot) != current.method->code.returns_value) {
            throw Failure{Error::InternalError, "invalid intermediate delegate result"};
        }
        values_->discard();
        stack_.discard();
    } else if (values_) {
        // A failed lifetime check must leave the callee and its exception
        // record in place. The continuation owns the only return position.
        const auto fresh = current.allocated_string;
        if (fresh.address && (active_.size() < 2 || source == vm::no_slot ||
            values_->reference(source) != fresh || active_[active_.size() - 2].filling_string.address)) {
            throw Failure{Error::Unsupported, "Invalid string allocation transfer"};
        }
        if (source == vm::no_slot && services_ && current.method->code.argument_count >= 1u &&
            bcl::net10::read_only_span(services_->types, current.method->owner)) {
            const auto& img = services_->types.scope().image(current.method->image);
            const auto info = img.method(current.method->token);
            if ((info.flags & 0x1810u) == 0x1800u && info.name == ".ctor" &&
                !values_->is_null_byref(0)) {
                const auto self = values_->address(0);
                const auto& stack_layout = services_->layouts.stack(current.method->owner);
                if (self.writable_storage() && self.size_bytes() == stack_layout.layout.size_bytes()) {
                    const auto ptr_bytes = stack_layout.layout.target().pointer_bytes;
                    for (const auto offset : stack_layout.borrow_offsets) {
                        const auto field = self.slice(offset, ptr_bytes);
                        const auto stored = field.load_address_or_null();
                        if (!stored.is_null() && stored.writable_storage()) {
                            field.store_address(stored.read_only());
                        }
                    }
                }
            }
        }
        if (current.method->returns_read_only_address) {
            // Narrow only the outgoing copy, leaving caller aliases intact.
            values_->set_address(source, values_->address(source).read_only());
        }
        stack_.ret(source, *values_, current.method->returns_read_only_span);
        if (fresh.address) {
            // The caller now owns the rooted return slot. Bind the one-shot
            // window to its epoch, never to the retired allocator frame.
            auto& parent = active_[active_.size() - 2];
            parent.writer = values_->view(vm::ManagedAccess::string_constructor(services_->heap.heap(), fresh));
            parent.filling_string = fresh;
            parent.writer_lent = false;
        }
    } else {
        stack_.ret(source);
    }
    if (eh_) {
        eh_->leave_frame();
    }
    active_.pop_back();
}

void Invocation::collect(Collection reason, gc::ObjectRef temporary) {
    gc::CollectionStats result;
    if (limits_.managed_stop) {
        limits_.managed_stop(limits_.stack_context, stop_position(temporary), &result);
    } else if (services_->finalizers) {
        result = services_->finalizers->collect(stop_position(temporary));
    } else {
        extra_roots_.clear();
        if (temporary.address) {
            extra_roots_.push_back(temporary);
        }
        eh_->visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
            extra_roots_.push_back({address, generation});
        });
        result = services_->heap.collect(state_, *values_, extra_roots_.data(), extra_roots_.size());
    }
    if (result.fell_back) {
        ++status_.incremental_fallbacks;
    }
    if (reason == Collection::Stress) {
        ++status_.stress_collections;
    } else if (reason == Collection::Pressure) {
        ++status_.pressure_collections;
        status_.pressure_freed += result.objects_freed;
    } else {
        ++status_.collection_calls;
        status_.last_roots = result.roots;
        status_.last_marked = result.objects_marked;
        status_.last_freed = result.objects_freed;
    }
}

void Invocation::before_allocation(Index type, Index length) {
    // One stop at most, while all operands still occupy their verified slots.
    // If the allocation still cannot fit, propagate the original failure.
    auto& heap = services_->heap;
    if (!services_->collect_at_stops && heap.heap().should_collect(heap.descriptor(type), length)) {
        collect(Collection::Pressure);
    }
}

void Invocation::before_allocation_batch(const bcl::net10::PlatformSyncCallContext::AllocItem* items,
                                         std::size_t count) {
    auto& heap = services_->heap;
    if (services_->collect_at_stops || !items || !count) {
        return;
    }
    std::vector<gc::PreciseHeap::AllocationRequest> reqs;
    reqs.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        reqs.push_back({&heap.descriptor(items[i].type), items[i].length});
    }
    if (heap.heap().should_collect_batch(reqs.data(), reqs.size())) {
        collect(Collection::Pressure);
    }
}

void Invocation::before_finalizable_allocation(Index type, Index method, bool allow_framework) {
    auto& heap = services_->heap;
    if (!services_->collect_at_stops && heap.finalizable_pressure(type, method, allow_framework)) {
        collect(Collection::Pressure);
    }
}

void Invocation::wait_for_finalizers() {
    if (std::any_of(active_.begin(), active_.end(), [](const Activation& active) {
            return active.initializing || active.filter_parent != vm::no_slot;
        })) {
        throw Failure{Error::WrongState, "cannot park this managed continuation"};
    }
    auto& frame = stack_.top();
    const bool self_wait = program_.purpose() == CallProgram::Purpose::Finalizer;
    const auto stop = stop_position();
    const auto before = execution_;
    std::uint64_t debit = 0;
    struct Debit {
        interp::Execution& exec;
        std::uint64_t before;
        std::uint64_t& spent;
        ~Debit() {
            if (spent <= before) {
                exec.remaining = before - spent;
            }
        }
    } apply_debit{execution_, before.remaining, debit};
    services_->finalizers->wait_for_pending_finalizers(stop, before.remaining, self_wait, debit);
    if (stack_.depth() != active_.size() || frame.pc != stop.pc ||
        frame.spec.method != stop.method || frame.il_offset != stop.il_offset ||
        execution_.remaining != before.remaining || execution_.executed != before.executed ||
        execution_.method != before.method || execution_.il_offset != before.il_offset) {
        throw Failure{Error::InternalError, "parked continuation changed during finalizer wait"};
    }
    if (debit > before.remaining) {
        throw Failure{Error::InternalError, "Invalid finalizer step debit"};
    }
}

gc::ObjectRef Invocation::runtime_type(Index represented) {
    auto& heap = services_->heap;
    if (!heap.has_runtime_type(represented)) {
        const auto image = heap.type_image(represented);
        if (!heap.has_runtime_assembly(image)) {
            before_allocation(heap.runtime_assembly_type());
            heap.runtime_assembly(image);
        }
        before_allocation(services_->types.core_type("RuntimeType"));
    }
    return heap.runtime_type(represented);
}

void Invocation::clone_operation(Service service, Index input, Index output) {
    auto& values = *values_;
    auto& heap = services_->heap;
    auto& raw = heap.heap();
    if (service == Service::CloneHandle || service == Service::AllocateClone) {
        // The proof names exactly local zero, immediately following this.
        // A different managed slot is not an authorized write-back cell.
        const auto object = services_->types.primitive(0x1c);
        const auto slot = values.local(1, services_->layouts.storage(object));
        if (!slot.are_same(values.address(input)) || slot.load_reference() != values.reference(0)) {
            throw Failure{Error::InternalError, "clone handle does not name the source local"};
        }
        if (service == Service::CloneHandle) {
            values.set_address(output, slot);
            return;
        }
    }
    const auto source = service == Service::AllocateClone
        ? values.address(input).load_reference() : values.reference(input);
    if (!source.address) {
        throw vm::ObjectFault{vm::FaultKind::NullReference};
    }
    const auto type = heap.type_id(source);
    const auto& descriptor = raw.type(source);
    const bool array = descriptor.shape == gc::HeapShape::Array;
    const auto& layout = descriptor.layout;
    const auto length = array ? raw.length(source) : 0u;
    const auto size = layout.size_bytes();
    if (descriptor.shape == gc::HeapShape::String || (array && size > UINT16_MAX)) {
        throw Failure{Error::Unsupported, "object has no ordinary clone projection"};
    }
    switch (service) {
    case Service::AllocateClone: {
        if (services_->finalizers && descriptor.requires_finalization) {
            const auto approved = services_->finalizers->approved_finalizer(type);
            if (!approved) {
                throw Failure{Error::Unsupported, "Unapproved finalizable clone target"};
            }
            heap.require_finalizable_clone_source(source);
            before_finalizable_allocation(type, approved);
            const auto result = heap.allocate_finalizable_clone_shell(source, approved);
            values.address(input).store_reference(result);
            status_.wrote_heap = true;
            break;
        }
        heap.require_clone_source(source);
        // The original this and the local still root the source during
        // pressure collection. Only the caller-provided local is replaced.
        before_allocation(type, length);
        const auto result = heap.allocate_clone_shell(source);
        values.address(input).store_reference(result);
        break;
    }
    case Service::CloneDescriptor:
        values.set_reference(output, source);
        break;
    case Service::ContainsGcPointers:
        values.set_bits(output, layout.reference_offsets().empty() ? 0u : 1u);
        break;
    case Service::CloneData: {
        const bool original = stack_.top().il_offset == 0x16;
        if (source != values.reference(original ? 0 : 1) ||
            values.reference(0) == values.reference(1) ||
            heap.type_id(values.reference(0)) != heap.type_id(values.reference(1))) {
            throw Failure{Error::InternalError, "inconsistent clone pair"};
        }
        heap.require_clone_pair(values.reference(0), values.reference(1),
                                services_->finalizers != nullptr);
        const auto payload = array
            ? vm::ManagedAccess::clone_array(raw, values.reference(0), values.reference(1), original)
            : vm::ManagedAccess::payload(raw, source);
        values.set_address(output, original ? payload.read_only() : payload);
        break;
    }
    case Service::CloneBaseSize:
        // CoreLib subtracts two header words. On arrays, its move still
        // counts the initialized length prefix (plus any alignment padding).
        // The clone projection checks that prefix without exposing its bytes to an ordinary store.
        values.set_bits(output, 2u * sizeof(std::uintptr_t) +
                                    (array ? gc::PreciseHeap::array_prefix(layout) : size));
        break;
    case Service::CloneArray:
        values.set_bits(output, array ? 1u : 0u);
        break;
    case Service::CloneLength:
    case Service::CloneStride:
        if (!array) {
            throw Failure{Error::InternalError, "non-array in variable clone extent"};
        }
        values.set_bits(output, service == Service::CloneLength ? length : size);
        break;
    default:
        throw Failure{Error::InternalError, "missing clone service"};
    }
}

void Invocation::prepare_roots(const ir::ManagedSite& site) {
    // Scalar execution can reuse a dead reference's slot between stops.
    // Forget its side metadata without touching the current scalar bits.
    const auto end = site.roots.end();
    auto live = site.roots.begin();
    const auto slots = stack_.top().spec.slot_count;
    for (Index slot = 0; slot < slots; ++slot) {
        if (live != end && live->slot == slot) {
            ++live;
        } else {
            values_->clear(slot);
        }
    }
    if (live != end || site.il_offset != stack_.top().il_offset) {
        throw Failure{Error::InternalError, "invalid frame stop map"};
    }
    if (limits_.managed_stop) {
        limits_.managed_stop(limits_.stack_context, stop_position(), nullptr);
    }
    if (services_->collect_at_stops) {
        collect(Collection::Stress);
    }
}

void Invocation::managed(const ir::ManagedSite& site, Index next) {
    if (!active_.back().selected) prepare_roots(site);
    auto& frame = stack_.top();
    auto& values = *values_;
    auto& heap = services_->heap;
    const Index first = site.source;
    const Index symbol = site.binding.symbol;
    const Index result = site.result.kind == Kind::Void ? vm::no_slot : site.destination;
    // All field aliases share this conservative ordering while this profile
    // has a single execution owner. Ordinary read and write remain separate.
    if (site.op == ManagedOp::StoreField || site.op == ManagedOp::StoreStatic) {
        std::atomic_thread_fence(std::memory_order_release);
    }
    const auto ensure_type = [&](Index type) {
        if (type && !heap.has_runtime_type(type)) {
            const auto image = heap.type_image(type);
            if (!heap.has_runtime_assembly(image)) {
                before_allocation(heap.runtime_assembly_type());
                heap.runtime_assembly(image);
            }
            before_allocation(services_->types.core_type("RuntimeType"));
        }
    };
    const auto type_handle = [&](Index type) {
        ensure_type(type);
        const auto& layout = services_->layouts.storage(site.result.type);
        values.set_value(result, layout);
        if (type) {
            values.local(result, layout).store_reference(heap.runtime_type(type));
        }
    };
    switch (site.op) {
    case ManagedOp::Break:
        ++status_.breaks;
        break;
    case ManagedOp::Arglist:
        values.argument_list(result, services_->layouts.stack(site.result.type));
        break;
    case ManagedOp::MkRefAny: {
        const auto source = values.address(first);
        const auto& layout = services_->layouts.stack(site.result.type);
        values.set_value(result, layout);
        values.write_typed(values.local(result, layout.layout), source, symbol);
        break;
    }
    case ManagedOp::RefAnyVal: {
        const auto& layout = services_->layouts.stack(site.binding.owner.type);
        if (values.typed_type(first, layout) != symbol) {
            throw vm::ObjectFault{vm::FaultKind::InvalidCast};
        }
        values.set_address(result, values.typed_address(first, layout));
        break;
    }
    case ManagedOp::RefAnyType:
        type_handle(values.typed_type(first, services_->layouts.stack(site.binding.owner.type)));
        break;
    case ManagedOp::LocalAlloc: {
        const auto bytes = values.load_bits(first);
        const auto block = values.allocate_local(bytes, limits_.max_localloc_bytes);
        values.set_address(result, block);
        ++status_.local_allocations;
        status_.peak_localloc_bytes = std::max(status_.peak_localloc_bytes, values.local_bytes());
        break;
    }
    case ManagedOp::FieldAddress:
        if (site.binding.service == static_cast<Index>(Service::StructFieldTailView)) {
            if (values.is_null(first) || values.is_null_byref(first)) {
                throw vm::ObjectFault{vm::FaultKind::NullReference};
            }
            const auto addr = values.address(first);
            if (addr.is_null() || addr.only_zero() || addr.staged_zero_window() ||
                addr.contains_reference() || addr.contains_function()) {
                throw Failure{Error::Unsupported, "Struct tail view requires plain storage"};
            }
            const auto& field = services_->types.field(site.binding.symbol);
            if (site.binding.owner.kind != Kind::Value || field.owner != site.binding.owner.type) {
                throw Failure{Error::InternalError, "Invalid struct tail view owner"};
            }
            const auto& owner_stack = services_->layouts.stack(field.owner);
            if (owner_stack.layout.kind() != types::StorageKind::Value ||
                !owner_stack.layout.reference_offsets().empty() ||
                owner_stack.layout.contains_functions() || !owner_stack.borrow_offsets.empty()) {
                throw Failure{Error::Unsupported, "Struct tail view requires plain value layout"};
            }
            const auto owner_active = prepare::plain_unmanaged_active_span(
                services_->types, services_->layouts, field.owner);
            if (!owner_active) {
                throw Failure{Error::Unsupported, "Struct tail view requires plain active layout"};
            }
            const auto owner_size = owner_stack.layout.size_bytes();
            const auto offset = services_->layouts.field_offset(site.binding.symbol);
            const auto size = services_->layouts.stack(field.value).layout.size_bytes();
            const auto limit = (owner_active < owner_size && addr.size_bytes() <= owner_size)
                ? std::min(addr.size_bytes(), owner_active)
                : addr.size_bytes();
            if (offset > limit || size > limit - offset) {
                throw Failure{Error::BadArgument, "Struct tail view range exceeded"};
            }
            const auto tail = addr.slice(offset, limit - offset);
            values.set_address(result, site.result.readonly_byref ? tail.read_only() : tail);
            break;
        }
        if (site.binding.service == static_cast<Index>(Service::GuidReadonlyView)) {
            const auto addr = values.address(first);
            if (addr.only_zero() || addr.staged_zero_window()) {
                throw Failure{Error::Unsupported, "Guid view requires ordinary storage"};
            }
            if (addr.is_null()) {
                throw vm::ObjectFault{vm::FaultKind::NullReference};
            }
            if (addr.size_bytes() < 16u || addr.contains_reference() || addr.contains_function()) {
                throw Failure{Error::Unsupported, "Guid view requires plain 16-byte storage"};
            }
            const auto window = addr.slice(0, 16u);
            if (window.contains_reference() || window.contains_function()) {
                throw Failure{Error::Unsupported, "Guid view overlaps a managed reference or function pointer"};
            }
            values.set_address(result, window.read_only());
            break;
        }
        if (site.binding.service == static_cast<Index>(Service::StringTerminatedView)) {
            const auto owner = values.reference(first);
            if (!owner.address) {
                throw vm::ObjectFault{vm::FaultKind::NullReference};
            }
            values.set_address(result, vm::ManagedAccess::string_terminated_units(heap.heap(), owner));
            break;
        }
        if (site.binding.owner.kind == Kind::Ref && site.binding.owner.type &&
            services_->types.type(site.binding.owner.type).element == 0x0e &&
            bcl::CoreBootstrap::string_field(services_->types, site.binding.symbol) == bcl::StringField::FirstChar) {
            const auto owner = values.reference(first);
            if (owner.address && heap.heap().building_string(owner)) {
                // The graph proof admits only synchronous use of a fresh
                // reference. A matching live frame must still own it here.
                auto& current = active_.back();
                auto& writer = current.filling_string == owner || active_.size() == 1
                    ? current : active_[active_.size() - 2];
                if (current.initializing || current.filter_parent != vm::no_slot ||
                    writer.initializing || writer.filter_parent != vm::no_slot ||
                    writer.filling_string != owner || !writer.writer) {
                    throw Failure{Error::Unsupported, "No active string construction authority"};
                }
                writer.writer_lent = true;
                values.set_address(result, *writer.writer);
                break;
            }
        }
        if (site.binding.service == static_cast<Index>(Service::StringFill)) {
            throw Failure{Error::Unsupported, "String destination is not under construction"};
        }
        vm::execute_object(site, values, heap, services_->layouts,
                           services_->finalizers != nullptr && !program_.has_compiled());
        break;
    case ManagedOp::StoreField:
        if (site.binding.service == static_cast<Index>(Service::StringFill)) {
            const auto owner = values.reference(first);
            if (!owner.address || !heap.heap().building_string(owner)) {
                throw Failure{Error::Unsupported, "String destination is not under construction"};
            }
            auto& current = active_.back();
            auto& writer = current.filling_string == owner || active_.size() == 1
                ? current : active_[active_.size() - 2];
            if (current.initializing || current.filter_parent != vm::no_slot ||
                writer.initializing || writer.filter_parent != vm::no_slot ||
                writer.filling_string != owner || !writer.writer ||
                writer.writer->size_bytes() < 2) {
                throw Failure{Error::Unsupported, "No active string construction authority"};
            }
            writer.writer_lent = true;
            writer.writer->slice(0, 2).store_bits(values.load_bits(first + 1) & 0xffffu);
            status_.wrote_heap = true;
            break;
        }
        vm::execute_object(site, values, heap, services_->layouts,
                           services_->finalizers != nullptr && !program_.has_compiled());
        status_.wrote_heap = true;
        break;
    case ManagedOp::ElementAddress: {
        const bool is_byte_slice = site.binding.service == static_cast<Index>(Service::ArrayByteSlice);
        const bool is_pinned_view = site.binding.service == static_cast<Index>(Service::PinnedArrayView);
        if (is_byte_slice || is_pinned_view) {
            const auto array = values.reference(first);
            if (!array.address) {
                throw vm::ObjectFault{vm::FaultKind::NullReference};
            }
            const auto index = values.load_bits(first + 1);
            const auto length = heap.heap().length(array);
            if (index >= length) {
                throw vm::ObjectFault{vm::FaultKind::IndexOutOfRange};
            }
            auto& table = heap.instances();
            const auto& actual = table.type(heap.type_id(array));
            const std::uint8_t expected_elem = is_byte_slice ? 5u : 3u;
            if (actual.element != 0x1d || actual.arguments.size() != 1 ||
                actual.arguments.front() != site.result.type ||
                table.type(site.result.type).element != expected_elem) {
                throw vm::ObjectFault{vm::FaultKind::ArrayTypeMismatch};
            }
            const auto slice = vm::ManagedAccess::elements(
                heap.heap(), array, static_cast<Index>(index),
                length - static_cast<Index>(index));
            values.set_address(result, values.view(slice).read_only());
            break;
        }
        vm::execute_object(site, values, heap, services_->layouts,
                           services_->finalizers != nullptr && !program_.has_compiled());
        break;
    }
    case ManagedOp::TypeToken:
        type_handle(symbol);
        break;
    case ManagedOp::LoadString: {
        const auto image = active_.back().method->image;
        if (!services_->collect_at_stops && heap.literal_pressure(image, symbol)) {
            collect(Collection::Pressure);
        }
        values.set_reference(result, heap.literal(image, symbol));
        break;
    }
    case ManagedOp::LoadFunction:
        if (site.result.kind == Kind::Function && site.result.type != 0 &&
            program_.dispatch().has_function(site.result.type, symbol)) {
            heap.record_function(site.result.type, symbol);
        }
        values.set_bits(result, symbol);
        break;
    case ManagedOp::LoadVirtualFunction: {
        const auto receiver = values.reference(first);
        if (!receiver.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const auto target = program_.dispatch().select(frame.spec.method, site.il_offset, symbol,
                                                       heap.type_id(receiver));
        if (target.receiver != types::ReceiverAction::Object ||
            types::is_szarray_helper_dispatch(services_->types, symbol, target.method)) {
            throw Failure{Error::Unsupported, "Virtual method load requires an object receiver"};
        }
        values.set_bits(result, target.method);
        break;
    }
    case ManagedOp::NewDelegate: {
        const auto owner = site.result.type;
        if (initializing(owner, vm::StaticTrigger::Method)) {
            return;
        }
        const auto target = static_cast<Index>(values.load_bits(first + 1));
        if (!program_.dispatch().has_delegate(owner, target)) {
            throw Failure{Error::BadImage, "Delegate target was not captured by this plan"};
        }
        before_allocation(owner);
        const auto object = heap.allocate(owner);
        vm::initialize_delegate(heap, object, values.reference(first), target);
        values.set_reference(result, object);
        status_.wrote_heap = true;
        break;
    }
    case ManagedOp::InvokeDelegate: {
        const auto object = values.reference(first);
        if (!object.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const auto owner = site.binding.owner.type;
        auto& caller = active_.back();
        const auto count = vm::delegate_count(heap, object, owner);
        const auto index = caller.delegate_next;
        if (index >= count) {
            throw Failure{Error::BadImage, "invalid delegate continuation"};
        }
        const auto bound = vm::delegate_at(heap, object, owner, index);
        if (!program_.dispatch().has_delegate(owner, bound.target)) {
            throw Failure{Error::BadImage, "delegate target outside prepared closure"};
        }
        const auto& target = program_.method(bound.target);
        const bool closed = bound.has_bound_argument();
        if (target.code.argument_count + (closed ? 0u : 1u) != site.count ||
            target.code.returns_value != (result != vm::no_slot)) {
            throw Failure{Error::InternalError, "Delegate target shape changed"};
        }
        if ((bound.static_target() || target.initialize_receiver) &&
            initializing(target.owner, vm::StaticTrigger::Method)) {
            return;
        }
        // Copy by-value arguments afresh and preserve aliases for byrefs.
        // Only the child receives the bound first argument. In particular,
        // no temporary raw pointer replaces the caller's invocation list.
        const auto start = closed ? first : first + 1;
        const bool last = index + 1 == count;
        stack_.call(frame_spec(target), start, next, last ? result : vm::no_slot);
        activate(target, 0, start);
        if (closed) {
            values.set_reference(0, bound.receiver);
        }
        if (last) {
            caller.pending.reset();
            caller.delegate_next = 0;
            for (Index i = 1; i < site.count; ++i) {
                values.clear_at(stack_.depth() - 2, first + i);
            }
        } else {
            caller.delegate_next = index + 1;
        }
        return;
    }
    case ManagedOp::CallIndirect: {
        const auto raw_target = values.load_bits(first + site.count - 1);
        Index target_id = 0;
        if (site.binding.owner.kind == Kind::Function && site.binding.owner.type != 0) {
            if (raw_target == 0) {
                throw vm::ObjectFault{vm::FaultKind::NullReference};
            }
            if (raw_target > UINT32_MAX ||
                !program_.dispatch().has_function(site.binding.owner.type,
                                                  static_cast<Index>(raw_target))) {
                throw Failure{Error::BadImage, "Invalid managed function pointer"};
            }
            target_id = static_cast<Index>(raw_target);
        } else {
            if (raw_target != symbol) {
                throw Failure{Error::BadImage, "Invalid managed function pointer"};
            }
            target_id = symbol;
        }
        const auto& target = program_.method(target_id);
        if (target.code.argument_count + 1 != site.count ||
            target.code.returns_value != (result != vm::no_slot)) {
            throw Failure{Error::InternalError, "Invalid indirect call shape"};
        }
        if (initializing(target.owner, vm::StaticTrigger::Method)) {
            return;
        }
        call(target, first, next, result);
        return;
    }
    case ManagedOp::NewObject: {
        const auto& target = program_.method(symbol);
        if (initializing(target.owner, vm::StaticTrigger::Method)) {
            return;
        }
        types::MethodId finalizer = 0;
        bool finalizer_framework = false;
        if (site.result.kind == Kind::Ref) {
            if (services_->finalizers) {
                finalizer = services_->finalizers->approved_finalizer(site.result.type);
            }
            if (finalizer) {
                if (!allows_lifetime_finalizer_hierarchy(services_->types, site.result.type,
                                                         finalizer_framework,
                                                         services_->tracing != nullptr)) {
                    throw Failure{Error::Unsupported, "Unauthorized framework finalizer hierarchy"};
                }
                before_finalizable_allocation(site.result.type, finalizer, finalizer_framework);
            } else {
                before_allocation(site.result.type);
            }
        }
        if (site.result.kind == Kind::Value && site.count == 2 && !site.binding.service &&
            site.binding.parameters.size() == 2 && site.binding.parameters[0].kind == Kind::ByRef) {
            types::TypeId span_elem = 0;
            const auto span_kind = prepare::classify_span_pointer_ctor(services_->types, symbol, &span_elem);
            if (span_kind != prepare::SpanPtrCtorKind::None) {
                std::uint32_t elem_size = 0;
                if (!prepare::is_admissible_local_alloc_layout(services_->types, services_->layouts,
                                                               span_elem, elem_size)) {
                    throw Failure{Error::Unsupported, "unverified span pointer element"};
                }
                const auto len = signed_bits(static_cast<Index>(values.load_bits(first + 1)));
                if (len >= 0) {
                    const auto ulen = static_cast<std::uint64_t>(len);
                    if (ulen > UINT32_MAX / elem_size) {
                        throw Failure{Error::BadArgument, "span pointer length overflow"};
                    }
                    if (values.is_null_byref(first)) {
                        if (ulen != 0) {
                            throw Failure{Error::BadArgument, "null span pointer requires zero length"};
                        }
                        if (span_kind == prepare::SpanPtrCtorKind::ReadOnly) {
                            values.set_address(first, values.address(first).read_only());
                        }
                    } else {
                        auto addr = values.address(first).slice(0, static_cast<Index>(ulen * elem_size));
                        if (span_kind == prepare::SpanPtrCtorKind::Mutable && !addr.writable_storage()) {
                            throw Failure{Error::Unsupported, "mutable span requires writable storage"};
                        }
                        if (span_kind == prepare::SpanPtrCtorKind::ReadOnly) {
                            addr = addr.read_only();
                        }
                        values.set_address(first, addr);
                    }
                }
            }
        }
        // IR reserves a spare slot for this. Preserve explicit arguments even
        // when the allocator writes its result over their first input slot.
        for (Index i = site.count; i != 0; --i) {
            values.copy(first + i, first + i - 1);
        }
        if (finalizer) {
            // Register before entering .ctor so constructor throws still finalize.
            values.set_reference(site.destination,
                                 heap.allocate_finalizable(site.result.type, finalizer,
                                                           finalizer_framework));
            status_.wrote_heap = true;
        } else {
            vm::execute_object(site, values, heap, services_->layouts,
                           services_->finalizers != nullptr && !program_.has_compiled());
        }
        if (site.result.kind == Kind::Value || site.result.kind == Kind::NativeInt) {
            const auto receiver = values.local(first, services_->layouts.stack(site.result.type).layout);
            call(target, first, next, vm::no_slot, true);
            values.set_address(0, receiver);
        } else {
            call(target, first, next, vm::no_slot, true);
        }
        return;
    }
    case ManagedOp::Call:
    case ManagedOp::CallVirt: {
        if (site.binding.host_callback) {
            if (!host_ || !host_->callback) {
                throw Failure{Error::InternalError, "missing authorized host callback"};
            }
            if (initializing(services_->types.method(symbol).owner, vm::StaticTrigger::Method)) {
                return;
            }
            const auto input = signed_bits(static_cast<Index>(values.load_bits(first)));
            std::int32_t output = 0;
            status_.called_host = true;
            bool success = false;
            try {
                success = host_->callback(host_->user, input, &output);
            } catch (...) {
                throw Failure{Error::CallbackFailed, "host callback unwound"};
            }
            if (!success) {
                throw Failure{Error::CallbackFailed, "host callback failed"};
            }
            values.set_bits(result, static_cast<Index>(output));
            break;
        }
        if (site.binding.service) {
            if ((site.binding.service & bcl::net10::lifetime_service_flag) != 0) {
                if (!services_->finalizers || !program_.needs_finalizers()) {
                    throw Failure{Error::WrongState, "Missing opt-in finalizer executor"};
                }
                if (is_lifetime_op(site.binding.service)) {
                    const auto lifetime_op = static_cast<LifetimeOp>(site.binding.service);
                    if (lifetime_op == LifetimeOp::SuppressFinalize ||
                        lifetime_op == LifetimeOp::ReRegisterForFinalize) {
                        const auto object = values.reference(first);
                        if (!object.address) {
                            throw vm::ObjectFault{vm::FaultKind::NullReference};
                        }
                        if (lifetime_op == LifetimeOp::SuppressFinalize) {
                            services_->finalizers->suppress_finalize(object);
                        } else {
                            services_->finalizers->reregister_finalize(object);
                        }
                        status_.wrote_heap = true;
                    } else {
                        wait_for_finalizers();
                    }
                    break;
                }
                if (bcl::net10::is_platform_sync_service_tag(site.binding.service)) {
                    if (!program_.needs_platform_sync() || !services_->finalizers) {
                        throw Failure{Error::WrongState, "Missing opt-in R9 platform/sync runtime"};
                    }
                    bcl::net10::PlatformSyncCallContext call{
                        site,
                        values,
                        heap,
                        services_->layouts,
                        program_.purpose() == CallProgram::Purpose::Finalizer ? 2u : 1u,
                        [](void* ctx, types::TypeId type, std::uint32_t length) {
                            static_cast<Invocation*>(ctx)->before_allocation(type, length);
                        },
                        this,
                        [](void* ctx, const bcl::net10::PlatformSyncCallContext::AllocItem* items,
                           std::size_t count) {
                            static_cast<Invocation*>(ctx)->before_allocation_batch(items, count);
                        },
                        [](void* ctx, std::uint64_t steps) {
                            auto& exec = static_cast<Invocation*>(ctx)->execution_;
                            if (exec.remaining < steps) {
                                exec.executed += exec.remaining;
                                exec.remaining = 0;
                                throw Failure{Error::LimitExceeded,
                                              "Platform/sync operation exceeded step budget"};
                            }
                            exec.remaining -= steps;
                            exec.executed += steps;
                        },
                        this};
                    bcl::net10::execute_platform_sync_service(call);
                    status_.wrote_heap |= call.wrote_heap;
                    if (call.thrown_address) {
                        raise({call.thrown_address, call.thrown_generation});
                        return;
                    }
                    break;
                }
                if (bcl::net10::is_resource_service_tag(site.binding.service)) {
                    if (!program_.needs_resources() || !services_->finalizers) {
                        throw Failure{Error::WrongState, "Missing opt-in R9 resource runtime"};
                    }
                    bcl::net10::ResourceCallContext call{
                        site,
                        values,
                        heap,
                        services_->layouts,
                        [](void* ctx, types::TypeId type, std::uint32_t length) {
                            static_cast<Invocation*>(ctx)->before_allocation(type, length);
                        },
                        this,
                        [](void* ctx, std::uint64_t steps) {
                            auto& exec = static_cast<Invocation*>(ctx)->execution_;
                            if (exec.remaining < steps) {
                                exec.executed += exec.remaining;
                                exec.remaining = 0;
                                throw Failure{Error::LimitExceeded,
                                              "Resource stream read exceeded step budget"};
                            }
                            exec.remaining -= steps;
                            exec.executed += steps;
                        },
                        this};
                    bcl::net10::execute_resource_service(call);
                    status_.wrote_heap |= call.wrote_heap;
                    if (call.thrown_address) {
                        raise({call.thrown_address, call.thrown_generation});
                        return;
                    }
                    break;
                }
                if (bcl::net10::is_tracing_service_tag(site.binding.service)) {
                    if (!services_->tracing || !program_.needs_tracing()) {
                        throw Failure{Error::WrongState, "Missing opt-in platform tracing runtime"};
                    }
                    if (site.op == ManagedOp::CallVirt && !values.reference(first).address) {
                        throw vm::ObjectFault{vm::FaultKind::NullReference};
                    }
                    if (bcl::net10::tracing_service_from_tag(site.binding.service) ==
                        bcl::net10::TracingService::NewProviderWeakRef) {
                        const auto approved = services_->finalizers->approved_finalizer(site.result.type);
                        if (!approved) {
                            throw Failure{Error::Unsupported,
                                          "Unapproved tracing weak-reference finalizer"};
                        }
                        before_finalizable_allocation(site.result.type, approved, true);
                    }
                    TracingCallContext call{
                        site,
                        values,
                        heap,
                        services_->layouts,
                        services_->finalizers,
                        limits_.finalizer_work,
                        active_.back().method->token,
                        stack_.depth(),
                        program_.purpose() == CallProgram::Purpose::Finalizer};
                    services_->tracing->execute_service(call);
                    status_.wrote_heap |= call.wrote_heap;
                    if (call.thrown_exception.address) {
                        raise(call.thrown_exception);
                        return;
                    }
                    break;
                }
                using bcl::net10::LifetimeService;
                switch (bcl::net10::lifetime_service_from_tag(site.binding.service)) {
                case LifetimeService::HasFinalizer: {
                    const auto object = values.reference(first);
                    if (!object.address) {
                        throw vm::ObjectFault{vm::FaultKind::NullReference};
                    }
                    values.set_bits(result, heap.heap().has_finalizer(object) ? 1u : 0u);
                    break;
                }
                case LifetimeService::SuppressFinalize: {
                    const auto object = values.reference(first);
                    if (!object.address) {
                        throw vm::ObjectFault{vm::FaultKind::NullReference};
                    }
                    services_->finalizers->suppress_finalize(object);
                    status_.wrote_heap = true;
                    break;
                }
                case LifetimeService::ReRegisterForFinalize: {
                    const auto object = values.reference(first);
                    if (!object.address) {
                        throw vm::ObjectFault{vm::FaultKind::NullReference};
                    }
                    services_->finalizers->reregister_finalize(object);
                    status_.wrote_heap = true;
                    break;
                }
                case LifetimeService::WaitForPendingFinalizers:
                    wait_for_finalizers();
                    break;
                case LifetimeService::DependentAlloc:
                case LifetimeService::DependentAllocWithGcTransition:
                    values.set_bits(result, heap.alloc_dependent_handle(
                        values.reference(first), values.reference(first + 1)));
                    status_.wrote_heap = true;
                    break;
                case LifetimeService::DependentGetTarget: {
                    const auto handle = values.load_bits(first);
                    if (!handle) {
                        throw vm::ObjectFault{vm::FaultKind::NullReference};
                    }
                    values.set_reference(result, heap.dependent_handle_target(handle));
                    break;
                }
                case LifetimeService::DependentGetDependent:
                    values.set_reference(result, heap.dependent_handle_value(values.load_bits(first)));
                    break;
                case LifetimeService::DependentGetTargetAndDependent: {
                    const auto ref_size = services_->layouts.storage(
                        services_->types.primitive(0x1c)).size_bytes();
                    const auto out = values.address(first + 1);
                    if (out.is_null() || !out.writable_storage() || out.size_bytes() != ref_size) {
                        throw Failure{Error::InternalError, "Invalid dependent output borrow"};
                    }
                    const auto pair = heap.dependent_handle_targets(values.load_bits(first));
                    out.store_reference(pair.secondary);
                    if (out.owner().address) {
                        status_.wrote_heap = true;
                    }
                    values.set_reference(result, pair.primary);
                    break;
                }
                case LifetimeService::DependentSetDependent:
                    heap.set_dependent_handle_value(values.load_bits(first), values.reference(first + 1));
                    status_.wrote_heap = true;
                    break;
                case LifetimeService::DependentSetTargetToNull:
                    heap.clear_dependent_handle_target(values.load_bits(first));
                    status_.wrote_heap = true;
                    break;
                case LifetimeService::DependentFree:
                    heap.free_dependent_handle(values.load_bits(first));
                    status_.wrote_heap = true;
                    values.set_bits(result, 1u);
                    break;
                case LifetimeService::DependentFreeWithGcTransition:
                    heap.free_dependent_handle(values.load_bits(first));
                    status_.wrote_heap = true;
                    break;
                case LifetimeService::GcHandleAlloc:
                case LifetimeService::GcHandleAllocWithGcTransition: {
                    const auto kind = static_cast<vm::GcHandleKind>(
                        signed_bits(static_cast<Index>(values.load_bits(first + 1))));
                    values.set_bits(result, heap.alloc_gc_handle(values.reference(first), kind));
                    status_.wrote_heap = true;
                    break;
                }
                case LifetimeService::GcHandleFree:
                    heap.free_gc_handle(values.load_bits(first));
                    status_.wrote_heap = true;
                    values.set_bits(result, 1u);
                    break;
                case LifetimeService::GcHandleFreeWithGcTransition:
                    heap.free_gc_handle(values.load_bits(first));
                    status_.wrote_heap = true;
                    break;
                case LifetimeService::GcHandleGet: {
                    const auto handle = values.load_bits(first);
                    if (!handle) {
                        throw vm::ObjectFault{vm::FaultKind::NullReference};
                    }
                    values.set_reference(result, heap.gc_handle_target(handle));
                    break;
                }
                case LifetimeService::GcHandleCheckUninitialized: {
                    const auto handle = values.load_bits(first);
                    if (!handle) {
                        throw vm::ObjectFault{vm::FaultKind::NullReference};
                    }
                    heap.check_gc_handle(handle);
                    break;
                }
                case LifetimeService::GcHandleSet:
                    heap.set_gc_handle_target(values.load_bits(first), values.reference(first + 1));
                    status_.wrote_heap = true;
                    break;
                case LifetimeService::GcHandleCompareExchange:
                    values.set_reference(result, heap.compare_exchange_gc_handle_target(
                        values.load_bits(first), values.reference(first + 1),
                        values.reference(first + 2)));
                    status_.wrote_heap = true;
                    break;
                case LifetimeService::LifetimeCheckedCast: {
                    const auto object = values.reference(first);
                    if (object.address &&
                        !types::can_cast(services_->types, heap.type_id(object), site.result.type)) {
                        throw vm::ObjectFault{vm::FaultKind::InvalidCast};
                    }
                    values.set_reference(result, object);
                    break;
                }
                case LifetimeService::LifetimeTryIdentityHash:
                    values.set_bits(result, heap.heap().try_identity_hash(values.reference(first)));
                    break;
                case LifetimeService::ExperimentResourceKeysTrue:
                    values.set_bits(result, 1u);
                    break;
                case LifetimeService::ExperimentComInfoAbsent:
                    values.set_reference(result, {});
                    break;
                case LifetimeService::ExperimentComRefusal:
                    throw Failure{Error::Unsupported, "COM interop weak reference is not supported"};
                default:
                    throw Failure{Error::Unsupported, "Unsupported lifetime service"};
                }
                break;
            }
            const auto service = static_cast<Service>(site.binding.service);
            if (bcl::net10::factory_service(service)) {
                const auto proof = program_.dispatch().factory(frame.spec.method);
                if (!proof) throw Failure{Error::InternalError, "Missing factory proof"};
                const auto select = [&](gc::ObjectRef actual) -> const bcl::net10::GenericFactory::Activation& {
                    for (const auto& candidate : proof->targets) {
                        if (heap.has_runtime_type(candidate.argument) &&
                            heap.runtime_type(candidate.argument) == actual) {
                            return candidate;
                        }
                    }
                    throw Failure{Error::Unsupported, "Unprepared generic argument"};
                };
                const auto require_type = [&](gc::ObjectRef actual, Index expected) {
                    if (!heap.has_runtime_type(expected) || heap.runtime_type(expected) != actual) {
                        throw Failure{Error::Unsupported, "Generic activation type mismatch"};
                    }
                };
                if (service == Service::MakeUnaryType) {
                    require_type(values.reference(first), proof->definition);
                    const auto array = values.reference(first + 1);
                    if (!array.address || heap.type_id(array) != site.binding.parameters.front().type ||
                        heap.heap().length(array) != 1) {
                        throw Failure{Error::Unsupported, "Expected one generic argument"};
                    }
                    const auto args = vm::ManagedAccess::elements(heap.heap(), array, 0, 1);
                    const auto& selected = select(args.load_reference());
                    ensure_type(selected.interface_type);
                    values.set_reference(result, heap.runtime_type(selected.interface_type));
                } else if (service == Service::TypeAssignable) {
                    const auto& selected = select(values.reference(proof->reverse ? first : first + 1));
                    require_type(values.reference(proof->reverse ? first + 1 : first), selected.interface_type);
                    values.set_bits(result, proof->is_primary_constructor(services_->types, selected.constructor) ? 1 : 0);
                } else {
                    require_type(values.reference(first), proof->expected_prototype(services_->types, site.il_offset));
                    const auto& selected = select(values.reference(first + 1));
                    if (!proof->site_matches_constructor(services_->types, site.il_offset, selected.constructor)) {
                        throw Failure{Error::Unsupported, "Unprepared generic constructor"};
                    }
                    const auto& target = program_.method(selected.constructor);
                    if (initializing(target.owner, vm::StaticTrigger::Method)) return;
                    before_allocation(target.owner);
                    values.set_reference(first, heap.allocate(target.owner));
                    values.clear(first + 1);
                    call(target, first, next, vm::no_slot, true);
                    return;
                }
            } else if (service == Service::ArgIteratorInit || service == Service::ArgIteratorNext ||
                service == Service::ArgIteratorNextType) {
                const auto fields = bcl::net10::arg_iterator_fields(services_->types);
                const vm::ManagedValues::IteratorFields offsets{
                    services_->layouts.field_offset(fields.cookie), services_->layouts.field_offset(fields.remaining)};
                const auto iterator = values.address(first);
                if (service == Service::ArgIteratorInit) {
                    values.iterator_init(iterator, offsets, values.load_bits(first + 1));
                } else {
                    const auto type = services_->types.primitive(0x08);
                    const bool advance = service == Service::ArgIteratorNext;
                    const auto argument = values.iterator_next(iterator, offsets, advance);
                    if (advance) {
                        values.write_typed(values.address(first + 1), argument, type);
                    } else {
                        type_handle(type);
                    }
                }
            } else if (bcl::net10::clone_service(service)) {
                clone_operation(service, first, result);
            } else if (service == Service::Collect) {
                bcl::net10::validate_collection(signed_bits(static_cast<Index>(values.load_bits(first))),
                                               signed_bits(static_cast<Index>(values.load_bits(first + 1))),
                                               static_cast<Index>(values.load_bits(first + 2)));
                collect(Collection::Explicit);
            } else if (service == Service::WindowsLanguageSize || service == Service::WindowsLanguageData) {
                const bool sizing = service == Service::WindowsLanguageSize;
                const bool ok = bcl::net10::windows_preferred_languages(values, first, sizing);
                if (ok && !sizing && values.address(first + 2).owner().address) {
                    status_.wrote_heap = true;
                }
                values.set_bits(result, ok ? 1 : 0);
            } else if (service == Service::WindowsLocaleName) {
                values.set_bits(result, bcl::net10::windows_locale_name(values, heap, first));
            } else if (service == Service::WindowsLocaleInt) {
                values.set_bits(result, bcl::net10::windows_locale_int(values, heap, first));
            } else if (service == Service::WindowsLocaleString) {
                const auto name = bcl::net10::windows_locale_string(values, first);
                const auto units = static_cast<Index>(name.size());
                if (!services_->collect_at_stops &&
                    (units ? heap.string_pressure(units) : heap.literal_pressure(0, 0))) {
                    collect(Collection::Pressure);
                }
                const Bytes data{reinterpret_cast<const std::uint8_t*>(name.data()), units * 2};
                values.set_reference(result, units ? heap.allocate_string(site.result.type, data)
                                                   : heap.empty_string());
            } else if (bcl::net10::delegate_service(service)) {
                if (service == Service::InternalAllocFast) {
                    before_allocation(heap.type_id(values.reference(first)));
                }
                bcl::net10::execute_delegate(site, values, heap);
            } else if (service == Service::TypeReceiver || service == Service::ResolveRuntimeType) {
                const auto owner = values.reference(first);
                if (!owner.address) {
                    throw vm::ObjectFault{vm::FaultKind::NullReference};
                }
                // Keep the verified source slot live through both possible
                // pressure stops. ldtoken shares the same scoped identity.
                const auto object = service == Service::TypeReceiver
                    ? owner : runtime_type(heap.type_id(owner));
                values.set_reference(result, object);
            } else if (service == Service::GetAssemblyIfExists) {
                const auto image = heap.represented_image(values.reference(first));
                if (!heap.has_runtime_assembly(image)) {
                    throw Failure{Error::StaleHandle, "Missing runtime assembly root"};
                }
                values.set_reference(result, heap.runtime_assembly(image));
            } else if (service == Service::RuntimeTypeCachePresent) {
                const auto rt = values.reference(first);
                if (!rt.address) {
                    throw vm::ObjectFault{vm::FaultKind::NullReference};
                }
                (void)heap.represented_type(rt);
                values.set_bits(result, 1);
            } else if (service == Service::RuntimeTypeCacheView) {
                const auto rt = values.reference(first);
                if (!rt.address) {
                    throw vm::ObjectFault{vm::FaultKind::NullReference};
                }
                (void)heap.represented_type(rt);
                values.set_reference(result, rt);
            } else if (service == Service::RuntimeTypeCacheResolve) {
                auto rt = values.reference(first);
                if (!rt.address) {
                    throw vm::ObjectFault{vm::FaultKind::NullReference};
                }
                const auto rep = heap.represented_type(rt);
                const auto cache_id = prepare::prepare_type_cache_identity(services_->types, services_->layouts);
                if (!heap.has_runtime_type_cache(rep)) {
                    before_allocation(cache_id.cache);
                }
                rt = values.reference(first);
                values.set_reference(result, heap.runtime_type_cache(rt, cache_id.cache,
                                                                     cache_id.runtime_type,
                                                                     cache_id.is_global));
            } else if (service == Service::RuntimeTypeCacheCast) {
                const auto obj = values.reference(first);
                if (!obj.address || heap.type_id(obj) != site.result.type) {
                    throw Failure{Error::InternalError, "Invalid RuntimeTypeCache instance"};
                }
                values.set_reference(result, obj);
            } else if (service == Service::TypeHandleBorrow) {
                const auto addr = values.address(first);
                if (addr.is_null() || addr.size_bytes() != 8) {
                    throw Failure{Error::InternalError, "Invalid RuntimeTypeHandle borrow"};
                }
            } else if (service == Service::StringSlotBorrow) {
                const auto addr = values.address(first);
                if (addr.is_null() || !addr.writable_storage() || addr.size_bytes() != 8) {
                    throw Failure{Error::InternalError, "Invalid string output borrow"};
                }
            } else if (service == Service::ConstructTypeName) {
                const auto handle = values.address(first);
                if (handle.is_null() || handle.size_bytes() != 8) {
                    throw Failure{Error::InternalError, "Invalid RuntimeTypeHandle borrow"};
                }
                const auto rt = handle.load_reference();
                if (!rt.address) {
                    throw vm::ObjectFault{vm::FaultKind::NullReference};
                }
                const auto rep = heap.represented_type(rt);
                const auto flags = static_cast<Index>(values.load_bits(first + 1));
                const auto out = values.address(first + 2);
                if (out.is_null() || !out.writable_storage() || out.size_bytes() != 8) {
                    throw Failure{Error::InternalError, "Invalid string output borrow"};
                }
                const auto utf16 = prepare::format_runtime_type_name(services_->types, rep, flags);
                const auto units = static_cast<Index>(utf16.size());
                if (!services_->collect_at_stops &&
                    (units ? heap.string_pressure(units) : heap.literal_pressure(0, 0))) {
                    collect(Collection::Pressure);
                }
                const Bytes data{reinterpret_cast<const std::uint8_t*>(utf16.data()), units * 2};
                const auto str = units ? heap.allocate_string(services_->types.primitive(0x0e), data)
                                       : heap.empty_string();
                values.address(first + 2).store_reference(str);
            } else if (service == Service::AssemblyHandleBorrow) {
                const auto addr = values.address(first);
                if (addr.is_null() || addr.size_bytes() != 8) {
                    throw Failure{Error::InternalError, "Invalid RuntimeAssembly borrow"};
                }
            } else if (service == Service::AssemblyFullName) {
                const auto handle = values.address(first);
                if (handle.is_null() || handle.size_bytes() != 8) {
                    throw Failure{Error::InternalError, "Invalid RuntimeAssembly borrow"};
                }
                const auto assembly = handle.load_reference();
                if (!assembly.address) {
                    throw vm::ObjectFault{vm::FaultKind::NullReference};
                }
                const auto image = heap.assembly_image(assembly);
                const auto out = values.address(first + 1);
                if (out.is_null() || !out.writable_storage() || out.size_bytes() != 8) {
                    throw Failure{Error::InternalError, "Invalid string output borrow"};
                }
                const auto utf16 = prepare::format_runtime_assembly_full_name(services_->types, image);
                const auto units = static_cast<Index>(utf16.size());
                if (!services_->collect_at_stops &&
                    (units ? heap.string_pressure(units) : heap.literal_pressure(0, 0))) {
                    collect(Collection::Pressure);
                }
                const Bytes data{reinterpret_cast<const std::uint8_t*>(utf16.data()), units * 2};
                const auto str = units ? heap.allocate_string(services_->types.primitive(0x0e), data)
                                       : heap.empty_string();
                const auto target_out = values.address(first + 1);
                target_out.store_reference(str);
                if (target_out.owner().address) {
                    status_.wrote_heap = true;
                }
            } else if (service == Service::ArrayTypeHandleView) {
                const auto rt = values.local(first, services_->layouts.storage(site.result.type)).load_reference();
                if (!rt.address) {
                    throw vm::ObjectFault{vm::FaultKind::NullReference};
                }
                (void)heap.represented_type(rt);
            } else if (service == Service::ArraySlotBorrow) {
                const auto addr = values.address(first);
                if (addr.is_null() || !addr.writable_storage() || addr.size_bytes() != 8) {
                    throw Failure{Error::InternalError, "Invalid array output borrow"};
                }
            } else if (service == Service::AllocateNewArray) {
                const auto rt = values.local(
                    first, services_->layouts.storage(site.binding.parameters[0].type)).load_reference();
                if (!rt.address) {
                    throw vm::ObjectFault{vm::FaultKind::NullReference};
                }
                const auto rep = heap.represented_type(rt);
                if (rep != site.binding.parameters[3].type) {
                    throw Failure{Error::InternalError, "Array allocation type mismatch"};
                }
                const auto& arr_type = services_->types.type(rep);
                if (arr_type.element != 0x1d || arr_type.arguments.size() != 1 || arr_type.open_definition) {
                    throw Failure{Error::Unsupported, "AllocateNewArray requires a closed single-dimensional array"};
                }
                const auto elem = arr_type.arguments.front();
                const auto& elem_type = services_->types.type(elem);
                if (elem_type.open_definition || elem_type.element == 0x01 || elem_type.element == 0x0f ||
                    elem_type.element == 0x10 || elem_type.element == 0x16 || elem_type.element == 0x1b ||
                    types::is_byref_like(services_->types, elem)) {
                    throw Failure{Error::Unsupported, "Unsupported array element type"};
                }
                const auto tok = active_.back().method->token;
                const auto flags = static_cast<Index>(values.load_bits(first + 2));
                if ((tok != 0x06000615u && tok != 0x06000607u) ||
                    flags != (tok == 0x06000615u ? 16u : 0u)) {
                    throw Failure{Error::Unsupported, "Unsupported array allocation flags"};
                }
                const auto out = values.address(first + 3);
                if (out.is_null() || !out.writable_storage() || out.size_bytes() != 8 ||
                    !values.local(3, services_->layouts.storage(rep)).are_same(out)) {
                    throw Failure{Error::InternalError, "Invalid array output borrow"};
                }
                const auto raw_length = values.load_bits(first + 1);
                if (raw_length > INT32_MAX) {
                    throw vm::ObjectFault{vm::FaultKind::Overflow};
                }
                const auto& desc = heap.descriptor(rep);
                if (desc.shape != gc::HeapShape::Array || desc.requires_finalization) {
                    throw Failure{Error::Unsupported, "Unsupported array allocation descriptor"};
                }
                before_allocation(rep, static_cast<Index>(raw_length));
                const auto arr = heap.allocate(rep, static_cast<Index>(raw_length));
                const auto target_out = values.address(first + 3);
                target_out.store_reference(arr);
                if (target_out.owner().address) {
                    status_.wrote_heap = true;
                }
            } else if (service == Service::ExceptionNativeMessage) {
                const auto str_type = services_->types.primitive(0x0e);
                const auto out = values.address(first + 1);
                if (out.is_null() || !out.writable_storage() || out.size_bytes() != 8 ||
                    !values.local(1, services_->layouts.storage(str_type)).are_same(out)) {
                    throw Failure{Error::InternalError, "Invalid string output borrow"};
                }
                const auto utf16 = prepare::format_exception_native_message(
                    static_cast<Index>(values.load_bits(first)));
                const auto units = static_cast<Index>(utf16.size());
                if (!services_->collect_at_stops &&
                    (units ? heap.string_pressure(units) : heap.literal_pressure(0, 0))) {
                    collect(Collection::Pressure);
                }
                const Bytes data{reinterpret_cast<const std::uint8_t*>(utf16.data()), units * 2};
                const auto str = units ? heap.allocate_string(str_type, data) : heap.empty_string();
                const auto target_out = values.address(first + 1);
                target_out.store_reference(str);
                if (target_out.owner().address) {
                    status_.wrote_heap = true;
                }
            } else if (service == Service::RuntimeTypeNativeHandle) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                (void)heap.represented_type(rt);
                values.set_reference(result, rt);
            } else if (service == Service::RuntimeTypeIsTypeDesc) {
                const auto rt_type = services_->types.core_type("RuntimeType");
                const auto& rt_storage = services_->layouts.storage(rt_type);
                const auto addr = values.address(first);
                const Index local_slot = site.il_offset == 0x0fu ? 2u : 1u;
                if (addr.is_null() || addr.size_bytes() != rt_storage.target().pointer_bytes ||
                    !values.local(local_slot, rt_storage).are_same(addr)) {
                    throw Failure{Error::InternalError, "Invalid TypeHandle borrow"};
                }
                const auto rt = addr.load_reference();
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_is_type_desc(
                    services_->types, heap.represented_type(rt)) ? 1u : 0u);
            } else if (service == Service::RuntimeTypeAsTable) {
                const auto rt_type = services_->types.core_type("RuntimeType");
                const auto addr = values.address(first);
                if (addr.is_null() || addr.size_bytes() != 8 ||
                    !values.local(1, services_->layouts.storage(rt_type)).are_same(addr)) {
                    throw Failure{Error::InternalError, "Invalid TypeHandle borrow"};
                }
                const auto rt = addr.load_reference();
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                if (prepare::runtime_type_is_type_desc(services_->types, heap.represented_type(rt))) {
                    throw Failure{Error::InternalError, "TypeDesc has no MethodTable"};
                }
                values.set_reference(result, rt);
            } else if (service == Service::RuntimeTypeParentEnumTag) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_parent_is_enum(
                    services_->types, heap.represented_type(rt)) ? 1u : 0u);
            } else if (service == Service::RuntimeTypeEnumHandle) {
                values.set_bits(result, 1u);
            } else if (service == Service::RuntimeTypeEnumTable) {
                const auto i32_type = services_->types.primitive(0x08);
                const auto addr = values.address(first);
                if (addr.is_null() || addr.size_bytes() != 4 ||
                    !values.local(2, services_->layouts.storage(i32_type)).are_same(addr) ||
                    addr.load_bits() != 1u) {
                    throw Failure{Error::InternalError, "Invalid Enum TypeHandle borrow"};
                }
                values.set_bits(result, 1u);
            } else if (service == Service::RuntimeTypeHasInstantiation) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_has_instantiation(
                    services_->types, heap.represented_type(rt)) ? 1u : 0u);
            } else if (service == Service::RuntimeTypeIsGenericTypeDefinition) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_is_generic_type_definition(
                    services_->types, heap.represented_type(rt)) ? 1u : 0u);
            } else if (service == Service::RuntimeTypeFullNameRoundtripCompatible) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_is_full_name_roundtrip_compatible(
                    services_->types, heap.represented_type(rt)) ? 1u : 0u);
            } else if (service == Service::RuntimeTypeRootView) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                (void)heap.represented_type(rt);
                values.set_reference(result, rt);
            } else if (service == Service::RuntimeTypeIsFunctionPointer) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                const auto root = prepare::runtime_type_root_element(services_->types, heap.represented_type(rt));
                values.set_bits(result, prepare::runtime_type_is_function_pointer(
                    services_->types, root) ? 1u : 0u);
            } else if (service == Service::RuntimeTypeNamespaceSkipNested) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                (void)heap.represented_type(rt);
                values.set_bits(result, 0u);
            } else if (service == Service::RuntimeTypeMetadataToken) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_outer_metadata_token(
                    services_->types, heap.represented_type(rt)));
            } else if (service == Service::RuntimeTypeNamespace) {
                const auto rt_type = services_->types.core_type("RuntimeType");
                const auto addr = values.address(first);
                if (addr.is_null() || addr.size_bytes() != 8 ||
                    !values.local(3, services_->layouts.storage(rt_type)).are_same(addr)) {
                    throw Failure{Error::InternalError, "Invalid MetadataImport borrow"};
                }
                const auto rt = addr.load_reference();
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                const auto rep = heap.represented_type(rt);
                const auto ns = prepare::format_runtime_type_namespace(services_->types, rep);
                const auto units = ns ? static_cast<Index>(ns->size()) : 0u;
                if (!services_->collect_at_stops &&
                    (units ? heap.string_pressure(units) : heap.literal_pressure(0, 0))) {
                    collect(Collection::Pressure);
                }
                const auto str_type = services_->types.primitive(0x0e);
                const auto str = units
                    ? heap.allocate_string(str_type, Bytes{reinterpret_cast<const std::uint8_t*>(ns->data()), units * 2u})
                    : heap.empty_string();
                values.set_reference(result, str);
            } else if (service == Service::RuntimeTypeNamespaceString) {
                const auto str_type = services_->types.primitive(0x0e);
                const auto addr = values.address(first);
                if (addr.is_null() || addr.size_bytes() != 8 ||
                    !values.local(4, services_->layouts.storage(str_type)).are_same(addr)) {
                    throw Failure{Error::InternalError, "Invalid MdUtf8String borrow"};
                }
                const auto str = addr.load_reference();
                if (str.address && heap.type_id(str) != str_type) {
                    throw Failure{Error::InternalError, "Invalid cached namespace string"};
                }
                values.set_reference(result, str);
            } else if (service == Service::RuntimeTypeHandleChecked) {
                const auto addr = values.address(first);
                if (addr.is_null() || addr.size_bytes() != 8 ||
                    !values.address(0).are_same(addr)) {
                    throw Failure{Error::InternalError, "Invalid RuntimeTypeHandle borrow"};
                }
                const auto rt = addr.load_reference();
                if (!rt.address) {
                    throw Failure{Error::Unsupported, "Invalid null RuntimeTypeHandle"};
                }
                (void)heap.represented_type(rt);
                const auto& layout = services_->layouts.storage(site.result.type);
                values.set_value(result, layout);
                values.local(result, layout).store_reference(rt);
            } else if (service == Service::RuntimeTypeIsInterface) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_is_interface(
                    services_->types, heap.represented_type(rt)) ? 1u : 0u);
            } else if (service == Service::RuntimeTypeCorElementType) {
                const auto rt_type = services_->types.core_type("RuntimeType");
                const auto& rt_storage = services_->layouts.storage(rt_type);
                const auto addr = values.address(first);
                const Index local_slot = site.il_offset == 0x18u ? 2u : 1u;
                if (addr.is_null() || addr.size_bytes() != rt_storage.target().pointer_bytes ||
                    !values.local(local_slot, rt_storage).are_same(addr)) {
                    throw Failure{Error::InternalError, "Invalid TypeHandle borrow"};
                }
                const auto rt = addr.load_reference();
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_cor_element_type(
                    services_->types, heap.represented_type(rt)));
            } else if (service == Service::RuntimeTypePrimitiveCorElementType) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_primitive_cor_element_type(
                    services_->types, heap.represented_type(rt)));
            } else if (service == Service::RuntimeTypeIsSubclassOf) {
                const auto sub = values.reference(first);
                if (!sub.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                const auto base = values.reference(first + 1);
                if (!base.address) {
                    values.set_bits(result, 0u);
                } else {
                    if (heap.type_id(base) != services_->types.core_type("RuntimeType")) {
                        throw Failure{Error::Unsupported, "Expected RuntimeType for IsSubclassOf"};
                    }
                    values.set_bits(result, prepare::runtime_type_is_subclass_of(
                        services_->types, heap.represented_type(sub), heap.represented_type(base)) ? 1u : 0u);
                }
            } else if (service == Service::RuntimeTypeAttributes) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_attributes(
                    services_->types, heap.represented_type(rt)));
            } else if (service == Service::RuntimeTypeIsValueType) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_is_value_type(
                    services_->types, heap.represented_type(rt)) ? 1u : 0u);
            } else if (service == Service::RuntimeTypeIsGenericVariable) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_is_generic_variable(
                    services_->types, heap.represented_type(rt)) ? 1u : 0u);
            } else if (service == Service::RuntimeTypeCanCastTo) {
                const auto from = values.reference(first);
                const auto to = values.reference(first + 1);
                if (!from.address || !to.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_can_cast_to(
                    services_->types, heap.represented_type(from), heap.represented_type(to)) ? 1u : 0u);
            } else if (service == Service::RuntimeTypeRefBorrow) {
                const auto rt_type = services_->types.core_type("RuntimeType");
                const auto addr = values.address(first);
                const Index arg_slot = site.il_offset == 0x02u ? 0u : 1u;
                if (addr.is_null() || addr.size_bytes() != 8 ||
                    !values.local(arg_slot, services_->layouts.storage(rt_type)).are_same(addr)) {
                    throw Failure{Error::InternalError, "Invalid RuntimeType QCall borrow"};
                }
            } else if (service == Service::RuntimeTypeIsEquivalentTo) {
                const auto rt_type = services_->types.core_type("RuntimeType");
                const auto& rt_storage = services_->layouts.storage(rt_type);
                const auto addr0 = values.address(first);
                const auto addr1 = values.address(first + 1);
                if (addr0.is_null() || addr0.size_bytes() != 8 ||
                    !values.local(0, rt_storage).are_same(addr0) ||
                    addr1.is_null() || addr1.size_bytes() != 8 ||
                    !values.local(1, rt_storage).are_same(addr1)) {
                    throw Failure{Error::InternalError, "Invalid RuntimeType equivalence borrow"};
                }
                const auto rt0 = addr0.load_reference();
                const auto rt1 = addr1.load_reference();
                if (!rt0.address || !rt1.address) {
                    values.set_bits(result, 0u);
                } else {
                    values.set_bits(result, heap.represented_type(rt0) == heap.represented_type(rt1) ? 1u : 0u);
                }
            } else if (service == Service::RuntimeTypeIsConstructedGenericType) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_is_constructed_generic_type(
                    services_->types, heap.represented_type(rt)) ? 1u : 0u);
            } else if (service == Service::RuntimeTypeIsByRefLike) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_is_byref_like(
                    services_->types, heap.represented_type(rt)) ? 1u : 0u);
            } else if (service == Service::RuntimeTypeParentTypeId) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_parent_type_id(
                    services_->types, heap.represented_type(rt)));
            } else if (service == Service::RuntimeTypeFromParentId) {
                const auto raw_pid = values.load_bits(first);
                const auto self_rt = values.reference(0);
                if (!self_rt.address || !raw_pid || raw_pid > UINT32_MAX ||
                    prepare::runtime_type_parent_type_id(services_->types, heap.represented_type(self_rt)) !=
                        static_cast<Index>(raw_pid)) {
                    throw Failure{Error::InternalError, "Invalid parent RuntimeType id"};
                }
                values.set_reference(result, runtime_type(static_cast<Index>(raw_pid)));
            } else if (service == Service::RuntimeTypeIsUnmanagedFunctionPointer) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_is_unmanaged_function_pointer(
                    services_->types, heap.represented_type(rt)) ? 1u : 0u);
            } else if (service == Service::RuntimeTypeHandleToType) {
                const auto addr = values.address(first);
                if (addr.is_null() || addr.size_bytes() != 8 ||
                    !values.address(0).are_same(addr)) {
                    throw Failure{Error::InternalError, "Invalid RuntimeTypeHandle borrow"};
                }
                const auto rt = addr.load_reference();
                if (!rt.address) {
                    throw Failure{Error::Unsupported, "Invalid null RuntimeTypeHandle"};
                }
                (void)heap.represented_type(rt);
                values.set_reference(result, rt);
            } else if (service == Service::RuntimeTypeContainsGenericVariables) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_contains_generic_parameters(
                    services_->types, heap.represented_type(rt)) ? 1u : 0u);
            } else if (service == Service::RuntimeTypeElementTypeId) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_element_type_id(
                    services_->types, heap.represented_type(rt)));
            } else if (service == Service::RuntimeTypeFromElementId) {
                const auto raw_eid = values.load_bits(first);
                const auto self_rt = values.reference(0);
                if (!self_rt.address || !raw_eid || raw_eid > UINT32_MAX ||
                    prepare::runtime_type_element_type_id(services_->types, heap.represented_type(self_rt)) !=
                        static_cast<Index>(raw_eid)) {
                    throw Failure{Error::InternalError, "Invalid element RuntimeType id"};
                }
                values.set_reference(result, runtime_type(static_cast<Index>(raw_eid)));
            } else if (service == Service::RuntimeTypeArraySlotBorrow) {
                const auto type_arr = services_->types.szarray(services_->types.core_type("Type"));
                const auto& arr_storage = services_->layouts.storage(type_arr);
                const auto addr = values.address(first);
                if (addr.is_null() || !addr.writable_storage() ||
                    addr.size_bytes() != arr_storage.target().pointer_bytes ||
                    !values.local(1, arr_storage).are_same(addr)) {
                    throw Failure{Error::InternalError, "Invalid Type[] output borrow"};
                }
            } else if (service == Service::RuntimeTypeGetInstantiation) {
                const auto handle_type = services_->types.core_type("RuntimeTypeHandle");
                const auto type_arr = services_->types.szarray(services_->types.core_type("Type"));
                const auto& handle_storage = services_->layouts.storage(handle_type);
                const auto& arr_storage = services_->layouts.storage(type_arr);
                const auto word = handle_storage.target().pointer_bytes;
                const auto handle = values.address(first);
                const auto out_slot = values.address(first + 1);
                if (handle.is_null() || handle.size_bytes() != word ||
                    !values.local(2, handle_storage).are_same(handle) ||
                    out_slot.is_null() || !out_slot.writable_storage() || out_slot.size_bytes() != word ||
                    !values.local(1, arr_storage).are_same(out_slot)) {
                    throw Failure{Error::InternalError, "Invalid RuntimeTypeHandle instantiation borrow"};
                }
                if (values.load_bits(first + 2) != 0u) {
                    throw Failure{Error::InternalError, "Unexpected internal instantiation array flag"};
                }
                const auto rt = handle.load_reference();
                if (!rt.address) {
                    throw Failure{Error::Unsupported, "Invalid null RuntimeTypeHandle"};
                }
                const auto rep = heap.represented_type(rt);
                const auto& info = services_->types.type(rep);
                if (info.open_definition ||
                    prepare::runtime_type_contains_generic_parameters(services_->types, rep)) {
                    throw Failure{Error::Unsupported, "Open generic type definition arguments are unsupported"};
                }
                if (info.element != 0u || info.arguments.empty()) {
                    out_slot.store_reference({});
                } else {
                    const auto args = info.arguments;
                    const auto count = static_cast<Index>(args.size());
                    before_allocation(type_arr, count);
                    const auto arr = heap.allocate(type_arr, count);
                    status_.wrote_heap = true;
                    values.address(first + 1).store_reference(arr);
                    for (Index i = 0; i < count; ++i) {
                        const auto elem_rt = runtime_type(args[i]);
                        const auto live_arr = values.address(first + 1).load_reference();
                        vm::ManagedAccess::elements(heap.heap(), live_arr, i, 1).store_reference(elem_rt);
                    }
                }
            } else if (service == Service::RuntimeTypeIsVisible) {
                const auto rt_type = services_->types.core_type("RuntimeType");
                const auto& rt_storage = services_->layouts.storage(rt_type);
                const auto addr = values.address(first);
                if (addr.is_null() || addr.size_bytes() != rt_storage.target().pointer_bytes ||
                    !values.local(0, rt_storage).are_same(addr)) {
                    throw Failure{Error::InternalError, "Invalid RuntimeType visibility borrow"};
                }
                const auto rt = addr.load_reference();
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_is_visible(
                    services_->types, heap.represented_type(rt)) ? 1u : 0u);
            } else if (service == Service::RuntimeTypeDeclaringTypeId) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, prepare::runtime_type_declaring_type_id(
                    services_->types, heap.represented_type(rt)));
            } else if (service == Service::RuntimeTypeFromDeclaringId) {
                const auto raw_did = values.load_bits(first);
                const auto self_rt = values.reference(0);
                if (!self_rt.address || !raw_did || raw_did > UINT32_MAX ||
                    prepare::runtime_type_declaring_type_id(services_->types, heap.represented_type(self_rt)) !=
                        static_cast<Index>(raw_did)) {
                    throw Failure{Error::InternalError, "Invalid declaring RuntimeType id"};
                }
                values.set_reference(result, runtime_type(static_cast<Index>(raw_did)));
            } else if (service == Service::RuntimeTypeHandlePointerView) {
                const auto rt_type = services_->types.core_type("RuntimeType");
                const auto& rt_storage = services_->layouts.storage(rt_type);
                const auto addr = values.address(first);
                if (addr.is_null() || addr.size_bytes() != rt_storage.target().pointer_bytes ||
                    !values.local(2, rt_storage).are_same(addr)) {
                    throw Failure{Error::InternalError, "Invalid RuntimeType handle pointer borrow"};
                }
                const auto rt = addr.load_reference();
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                (void)heap.represented_type(rt);
                values.set_reference(result, rt);
            } else if (service == Service::RuntimeTypeIsInstanceOf) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                const auto obj = values.reference(first + 1);
                if (!obj.address) {
                    values.set_reference(result, {});
                } else {
                    const bool ok = prepare::runtime_type_can_cast_to(
                        services_->types, heap.type_id(obj), heap.represented_type(rt));
                    values.set_reference(result, ok ? obj : gc::ObjectRef{});
                }
            } else if (service == Service::ObjectTableView) {
                const auto obj = values.reference(first);
                if (!obj.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_reference(result, obj);
            } else if (service == Service::ObjectIsValueType) {
                const auto obj = values.reference(first);
                if (!obj.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                const bool is_vt = heap.heap().type(obj).shape == gc::HeapShape::Box &&
                                   services_->types.is_value_type(heap.type_id(obj));
                values.set_bits(result, is_vt ? 1u : 0u);
            } else if (service == Service::ObjectIsPrimitive) {
                const auto obj = values.reference(first);
                if (!obj.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                const bool is_prim = heap.heap().type(obj).shape == gc::HeapShape::Box &&
                                     prepare::runtime_object_is_true_primitive(services_->types, heap.type_id(obj));
                values.set_bits(result, is_prim ? 1u : 0u);
            } else if (service == Service::TypeIdIsValueType) {
                const auto raw_tid = values.load_bits(first);
                const auto o1 = values.reference(0);
                if (!o1.address || !raw_tid || raw_tid > UINT32_MAX ||
                    heap.type_id(o1) != static_cast<Index>(raw_tid)) {
                    throw Failure{Error::InternalError, "Invalid object TypeId"};
                }
                const bool is_vt = heap.heap().type(o1).shape == gc::HeapShape::Box &&
                                   services_->types.is_value_type(static_cast<Index>(raw_tid));
                values.set_bits(result, is_vt ? 1u : 0u);
            } else if (service == Service::RuntimeHelpersContentEquals) {
                const auto o1 = values.reference(first);
                const auto o2 = values.reference(first + 1);
                if (!o1.address || !o2.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                if (o1 == o2) {
                    values.set_bits(result, 1u);
                } else {
                    const auto t1 = heap.type_id(o1);
                    const auto t2 = heap.type_id(o2);
                    const auto& raw = heap.heap();
                    if (t1 != t2 || raw.type(o1).shape != gc::HeapShape::Box ||
                        raw.type(o2).shape != gc::HeapShape::Box ||
                        !services_->types.is_value_type(t1)) {
                        throw Failure{Error::InternalError, "ContentEquals requires matching boxed value types"};
                    }
                    const auto& layout = raw.layout(o1);
                    const auto d1 = raw.data(o1);
                    const auto d2 = raw.data(o2);
                    if (d1.size != d2.size || d1.size != layout.size_bytes()) {
                        throw Failure{Error::InternalError, "Inconsistent boxed value payload size"};
                    }
                    const auto word = layout.target().pointer_bytes;
                    bool equal = true;
                    Index cursor = 0;
                    for (const Index ref_off : layout.reference_offsets()) {
                        if (ref_off < cursor || word > d1.size || ref_off > d1.size - word) {
                            throw Failure{Error::InternalError, "Invalid boxed reference offset"};
                        }
                        if (ref_off > cursor &&
                            std::memcmp(d1.data + cursor, d2.data + cursor, ref_off - cursor) != 0) {
                            equal = false;
                            break;
                        }
                        if (raw.read_reference(o1, ref_off) != raw.read_reference(o2, ref_off)) {
                            equal = false;
                            break;
                        }
                        cursor = ref_off + word;
                    }
                    if (equal && cursor < d1.size &&
                        std::memcmp(d1.data + cursor, d2.data + cursor, d1.size - cursor) != 0) {
                        equal = false;
                    }
                    values.set_bits(result, equal ? 1u : 0u);
                }
            } else if (service == Service::ArrayElementCorType) {
                const auto arr = values.reference(first);
                if (!arr.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                const auto arr_id = heap.type_id(arr);
                const auto& arr_type = services_->types.type(arr_id);
                if (heap.heap().type(arr).shape != gc::HeapShape::Array ||
                    arr_type.element != 0x1du || arr_type.arguments.size() != 1 || arr_type.open_definition) {
                    throw Failure{Error::Unsupported, "Expected a closed single-dimensional array"};
                }
                values.set_bits(result, prepare::array_element_cor_type(
                    services_->types, services_->layouts, arr_type.arguments.front()));
            } else if (service == Service::ArrayElementTableView) {
                const auto arr = values.reference(first);
                if (!arr.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                const auto& arr_type = services_->types.type(heap.type_id(arr));
                if (heap.heap().type(arr).shape != gc::HeapShape::Array ||
                    arr_type.element != 0x1du || arr_type.arguments.size() != 1 || arr_type.open_definition) {
                    throw Failure{Error::Unsupported, "Expected a closed single-dimensional array"};
                }
                values.set_reference(result, arr);
            } else if (service == Service::ArrayElementTypeId) {
                const auto arr = values.reference(first);
                if (!arr.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                const auto& arr_type = services_->types.type(heap.type_id(arr));
                if (heap.heap().type(arr).shape != gc::HeapShape::Array ||
                    arr_type.element != 0x1du || arr_type.arguments.size() != 1 || arr_type.open_definition) {
                    throw Failure{Error::Unsupported, "Expected a closed single-dimensional array"};
                }
                values.set_bits(result, arr_type.arguments.front());
            } else if (service == Service::ObjectTypeId) {
                const auto obj = values.reference(first);
                if (!obj.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                values.set_bits(result, heap.type_id(obj));
            } else if (service == Service::BoxValue) {
                const auto rt = values.reference(first);
                if (!rt.address) throw vm::ObjectFault{vm::FaultKind::NullReference};
                const auto rep = heap.represented_type(rt);
                const auto& rep_type = services_->types.type(rep);
                if (rep_type.open_definition || !services_->types.is_value_type(rep) ||
                    rep_type.element == 0x01u || rep_type.element == 0x0fu ||
                    rep_type.element == 0x10u || rep_type.element == 0x16u ||
                    rep_type.element == 0x1bu ||
                    types::is_byref_like(services_->types, rep) ||
                    services_->layouts.nullable(rep).has_value()) {
                    throw Failure{Error::Unsupported, "BoxValue requires a closed non-nullable value type"};
                }
                const auto& layout = services_->layouts.storage(rep);
                const auto size = layout.size_bytes();
                if (!size || !layout.reference_offsets().empty() || layout.contains_functions() || !layout.fully_covered() ||
                    !services_->layouts.stack(rep).borrow_offsets.empty()) {
                    throw Failure{Error::Unsupported, "BoxValue requires a fully-covered unmanaged value type"};
                }
                const auto& desc = heap.descriptor(rep);
                if (desc.shape != gc::HeapShape::Box || desc.requires_finalization) {
                    throw Failure{Error::Unsupported, "Unsupported box allocation descriptor"};
                }
                if (values.is_null(first + 1) || values.is_null_byref(first + 1)) {
                    throw vm::ObjectFault{vm::FaultKind::NullReference};
                }
                const auto preview = values.address(first + 1).slice(0, size);
                if (preview.contains_reference() || preview.contains_function()) {
                    throw Failure{Error::Unsupported, "BoxValue source overlaps a managed reference"};
                }
                before_allocation(rep);
                const auto boxed = heap.allocate(rep);
                const auto src_after = values.address(first + 1).slice(0, size);
                values.view(vm::ManagedAccess::payload(heap.heap(), boxed)).copy_from(src_after);
                values.set_reference(result, boxed);
                status_.wrote_heap = true;
            } else if (service == Service::BoxArrayElement) {
                const auto arr = values.reference(first);
                if (!arr.address) {
                    throw vm::ObjectFault{vm::FaultKind::NullReference};
                }
                const auto& arr_type = services_->types.type(heap.type_id(arr));
                if (heap.heap().type(arr).shape != gc::HeapShape::Array ||
                    arr_type.element != 0x1du || arr_type.arguments.size() != 1 || arr_type.open_definition) {
                    throw Failure{Error::Unsupported, "BoxArrayElement requires a closed SZ array"};
                }
                const auto elem = arr_type.arguments.front();
                const auto& elem_type = services_->types.type(elem);
                if (site.il_offset == 0x3du) {
                    const auto dst_arr = values.reference(2);
                    if (!dst_arr.address || heap.heap().type(dst_arr).shape != gc::HeapShape::Array) {
                        throw Failure{Error::Unsupported, "BoxArrayElement copy target must be an array"};
                    }
                    const auto& dst_type = services_->types.type(heap.type_id(dst_arr));
                    if (dst_type.element != 0x1du || dst_type.arguments.size() != 1u || dst_type.open_definition) {
                        throw Failure{Error::Unsupported, "BoxArrayElement copy target must be a closed SZ array"};
                    }
                    const auto dst_elem = dst_type.arguments.front();
                    if (services_->types.is_value_type(dst_elem) ||
                        !bcl::net10::array_element_can_cast(services_->types, elem, dst_elem)) {
                        throw Failure{Error::Unsupported, "BoxArrayElement copy target is not assignable"};
                    }
                }
                if (elem_type.open_definition || !services_->types.is_value_type(elem) ||
                    elem_type.element == 0x01u || elem_type.element == 0x0fu ||
                    elem_type.element == 0x10u || elem_type.element == 0x16u ||
                    elem_type.element == 0x1bu ||
                    types::is_byref_like(services_->types, elem)) {
                    throw Failure{Error::Unsupported, "BoxArrayElement requires a closed value-type element"};
                }
                const auto elem_size = services_->layouts.storage(elem).size_bytes();
                if (!elem_size || elem_size > UINT16_MAX) {
                    throw Failure{Error::Unsupported, "BoxArrayElement element size out of range"};
                }
                if (values.is_null(first + 1) || values.is_null_byref(first + 1)) {
                    throw vm::ObjectFault{vm::FaultKind::NullReference};
                }
                const auto elem_addr = values.address(first + 1);
                const auto arr_len = heap.heap().length(arr);
                if (elem_addr.owner() != arr || arr_len == 0 || elem_addr.size_bytes() < elem_size) {
                    throw Failure{Error::Unsupported, "BoxArrayElement address must denote a live element"};
                }
                const auto base = values.view(vm::ManagedAccess::elements(heap.heap(), arr, 0, arr_len));
                const auto dist = static_cast<std::int64_t>(base.byte_distance(elem_addr));
                if (dist < 0 ||
                    static_cast<std::uint64_t>(dist) >= static_cast<std::uint64_t>(arr_len) * elem_size ||
                    (static_cast<std::uint64_t>(dist) % elem_size) != 0) {
                    throw Failure{Error::Unsupported, "BoxArrayElement address is misaligned or out of bounds"};
                }
                const auto elem_index = static_cast<Index>(static_cast<std::uint64_t>(dist) / elem_size);
                Index box_type = elem;
                Index payload_offset = 0;
                Index payload_size = elem_size;
                bool empty_nullable = false;
                if (const auto shape = services_->layouts.nullable(elem)) {
                    box_type = shape->underlying;
                    const auto& inner_type = services_->types.type(box_type);
                    if (inner_type.open_definition || !services_->types.is_value_type(box_type) ||
                        types::is_byref_like(services_->types, box_type) ||
                        services_->layouts.nullable(box_type).has_value()) {
                        throw Failure{Error::Unsupported,
                                      "BoxArrayElement requires a closed non-nested nullable underlying type"};
                    }
                    const auto has_value = elem_addr.slice(shape->has_value_offset, 1).load_bits();
                    if (!has_value) {
                        values.set_reference(result, {});
                        empty_nullable = true;
                    } else {
                        payload_offset = shape->value_offset;
                        payload_size = services_->layouts.storage(box_type).size_bytes();
                    }
                }
                if (!empty_nullable) {
                    if (!payload_size || !services_->layouts.stack(box_type).borrow_offsets.empty()) {
                        throw Failure{Error::Unsupported,
                                      "BoxArrayElement payload exceeds supported box layout"};
                    }
                    if (payload_size > vm::ManagedAccess::max_batch_bytes) {
                        throw Failure{Error::LimitExceeded,
                                      "BoxArrayElement payload exceeds transfer batch limit"};
                    }
                    const auto& desc = heap.descriptor(box_type);
                    if (desc.shape != gc::HeapShape::Box || desc.requires_finalization) {
                        throw Failure{Error::Unsupported, "Unsupported box allocation descriptor"};
                    }
                    before_allocation(box_type);
                    const auto boxed = heap.allocate(box_type);
                    const auto arr_after = values.reference(first);
                    const auto cell_after =
                        values.view(vm::ManagedAccess::elements(heap.heap(), arr_after, elem_index, 1))
                              .slice(payload_offset, payload_size);
                    values.view(vm::ManagedAccess::payload(heap.heap(), boxed)).copy_from(cell_after);
                    values.set_reference(result, boxed);
                    status_.wrote_heap = true;
                }
            } else if (service == Service::StringTerminatedView) {
                const auto owner = values.reference(first);
                if (!owner.address) {
                    throw vm::ObjectFault{vm::FaultKind::NullReference};
                }
                values.set_address(result, vm::ManagedAccess::string_terminated_units(heap.heap(), owner));
            } else if (service == Service::StringFill) {
                const auto owner = values.reference(first);
                if (!owner.address || !heap.heap().building_string(owner)) {
                    throw Failure{Error::Unsupported, "String destination is not under construction"};
                }
                auto& current = active_.back();
                if (current.initializing || current.filter_parent != vm::no_slot ||
                    current.filling_string != owner || !current.writer) {
                    throw Failure{Error::Unsupported, "No active string construction authority"};
                }
                current.writer_lent = true;
                values.set_address(result, *current.writer);
            } else if (service == Service::CopyBlockUnaligned) {
                const auto dst = values.address(first);
                const auto src = values.address(first + 1);
                const auto count = static_cast<Index>(values.load_bits(first + 2));
                if (count) {
                    const auto dst_slice = dst.slice(0, count);
                    const auto src_slice = src.slice(0, count);
                    if (dst_slice.contains_reference() || src_slice.contains_reference() ||
                        dst_slice.contains_function() || src_slice.contains_function()) {
                        throw Failure{Error::Unsupported, "Unaligned block copy cannot span references"};
                    }
                    dst_slice.copy_from(src_slice);
                    if (dst.owner().address) {
                        status_.wrote_heap = true;
                    }
                } else {
                    dst.slice(0, 0).copy_from(src.slice(0, 0));
                }
            } else if (service == Service::RefuseFailFast) {
                // This terminal request never enters host code or managed
                // dispatch. The caller closes the aborted scope.
                status_.fail_fast = true;
                throw Failure{Error::Unsupported, "process termination is unavailable to managed code"};
            } else if (service == Service::PollGc) {
                ++status_.gc_polls;
                if (!services_->collect_at_stops && heap.heap().should_collect()) {
                    collect(Collection::Pressure);
                }
            } else if (service == Service::FieldSpanData || service == Service::InitializeArrayData) {
                const auto owner = program_.field_owner(symbol);
                if (initializing(owner, vm::StaticTrigger::Field)) return;
                if (!state_.load(owner, symbol)) {
                    throw Failure{Error::Unsupported, "Field data requires a little-endian target"};
                }
                bcl::net10::execute_service(site, values, heap, services_->layouts, nullptr,
                                            active_.back().method->id);
            } else if (service == Service::RunClassConstructor) {
                // Only the trusted leaf consumes this non-escaping closed id.
                // An explicit request also forces BeforeFieldInit types.
                const auto type = static_cast<Index>(values.load_bits(first));
                if (!program_.allows_explicit_initializer(type)) {
                    throw Failure{Error::InternalError, "unverified explicit initializer target"};
                }
                if (initializing(type, vm::StaticTrigger::Field)) {
                    return;
                }
            } else if (service == Service::FastAllocateString) {
                const auto length = values.load_bits(first);
                if (!length || length > INT32_MAX) {
                    throw Failure{Error::LimitExceeded, "invalid variable string length"};
                }
                const auto units = static_cast<Index>(length);
                if (!services_->collect_at_stops && heap.string_pressure(units)) {
                    collect(Collection::Pressure);
                }
                if (active_.back().allocated_string.address || active_.back().filling_string.address) {
                    throw Failure{Error::Unsupported, "Duplicate string allocation grant"};
                }
                const auto fresh = heap.begin_string(units);
                values.set_reference(result, fresh);
                active_.back().allocated_string = fresh;
            } else {
                const bool move = service == Service::MoveBytes || service == Service::MoveReferences;
                const bool writes = service == Service::WriteUnaligned ||
                                    service == Service::MonitorEnter || service == Service::MonitorExit ||
                                    service == Service::SkipInit ||
                                    (service == Service::ClearBytes && site.count == 2 &&
                                     values.load_bits(first + 1) != 0) ||
                                    (move && site.count == 3 && values.load_bits(first + 2) != 0);
                bool atomic_store = false;
                if ((service == Service::ReinterpretByRef || service == Service::ReadUnaligned) &&
                    bcl::net10::bit_cast_body(services_->types, active_.back().method->id)) {
                    bcl::net10::require_bit_cast_layout(services_->types, services_->layouts,
                                                        active_.back().method->id);
                }
                bcl::net10::execute_service(site, values, heap, services_->layouts, &atomic_store,
                                            active_.back().method->id);
                status_.wrote_heap |= writes || atomic_store;
            }
            break;
        }
        auto& selected = active_.back().selected;
        Index method = selected ? selected : symbol;
        if (!selected && site.op == ManagedOp::CallVirt) {
            const auto constraint = site.binding.constrained_type;
            const bool value = constraint && services_->types.is_value_type(constraint);
            const auto receiver = value ? gc::ObjectRef{} : constraint
                ? values.address(first).load_reference() : values.reference(first);
            if (!value && !receiver.address) {
                throw vm::ObjectFault{vm::FaultKind::NullReference};
            }
            if (services_->types.method(method).flags & 0x40) {
                const auto actual = value ? constraint : heap.type_id(receiver);
                const auto dispatch = program_.dispatch().select(frame.spec.method, site.il_offset,
                                                                 method, actual);
                if (site.binding.readonly_receiver) {
                    if (!constraint ||
                        !types::constrained_receiver(services_->types, constraint,
                                                     services_->types.method(method).owner)) {
                        throw Failure{Error::Unsupported,
                                      "invalid read-only constrained receiver target"};
                    }
                    if (value) {
                        if (dispatch.receiver != types::ReceiverAction::BorrowValue &&
                            dispatch.receiver != types::ReceiverAction::Box) {
                            throw Failure{Error::Unsupported,
                                          "invalid read-only constrained receiver action"};
                        }
                    } else if (dispatch.receiver != types::ReceiverAction::Dereference &&
                               dispatch.receiver != types::ReceiverAction::Unbox) {
                        throw Failure{Error::Unsupported,
                                      "invalid read-only constrained receiver action"};
                    }
                }
                method = dispatch.method;
                if (dispatch.receiver == types::ReceiverAction::Unbox) {
                    values.set_address(first, vm::ManagedAccess::payload(heap.heap(), receiver));
                } else if (dispatch.receiver == types::ReceiverAction::Dereference) {
                    values.set_reference(first, receiver);
                } else if (dispatch.receiver == types::ReceiverAction::Box) {
                    before_allocation(actual);
                    const auto box = heap.allocate(actual);
                    const auto payload = values.view(vm::ManagedAccess::payload(heap.heap(), box));
                    payload.copy_from(values.address(first).slice(0, payload.size_bytes()));
                    values.set_reference(first, box);
                } else if (dispatch.receiver == types::ReceiverAction::BorrowValue) {
                    if (site.binding.readonly_receiver) {
                        values.set_address(first, values.address(first).read_only());
                    }
                } else if (dispatch.receiver != types::ReceiverAction::Object) {
                    throw Failure{Error::Unsupported, "unavailable receiver transform"};
                }
            } else if (site.binding.readonly_receiver) {
                throw Failure{Error::Unsupported, "read-only constrained call requires virtual slot"};
            }
        }
        const auto& target = program_.method(method);
        if (site.binding.transfer != CallTransfer::Normal) {
            if (!initializing(target.owner, vm::StaticTrigger::Method)) {
                replace(target, first, site.binding.transfer);
            }
            return;
        }
        const auto fixed = site.binding.vararg_start == UINT32_MAX ? site.count : site.binding.vararg_start;
        if (target.code.argument_count != fixed || fixed > site.count ||
            target.code.returns_value != (result != vm::no_slot)) {
            throw Failure{Error::InternalError, "managed call target shape changed"};
        }
        if (site.binding.owner.kind == Kind::Void || target.initialize_receiver) {
            if (site.op == ManagedOp::CallVirt) selected = method;
            if (initializing(target.owner, vm::StaticTrigger::Method)) return;
            selected = 0;
        }
        if (site.binding.constructor && site.binding.owner.kind == Kind::Value && site.count == 3 &&
            !site.binding.service && site.binding.parameters.size() == 2 &&
            site.binding.parameters[0].kind == Kind::ByRef) {
            types::TypeId span_elem = 0;
            const auto span_kind = prepare::classify_span_pointer_ctor(services_->types, method, &span_elem);
            if (span_kind != prepare::SpanPtrCtorKind::None) {
                std::uint32_t elem_size = 0;
                if (!prepare::is_admissible_local_alloc_layout(services_->types, services_->layouts,
                                                               span_elem, elem_size)) {
                    throw Failure{Error::Unsupported, "unverified span pointer element"};
                }
                const auto len = signed_bits(static_cast<Index>(values.load_bits(first + 2)));
                if (len >= 0) {
                    const auto ulen = static_cast<std::uint64_t>(len);
                    if (ulen > UINT32_MAX / elem_size) {
                        throw Failure{Error::BadArgument, "span pointer length overflow"};
                    }
                    if (values.is_null_byref(first + 1)) {
                        if (ulen != 0) {
                            throw Failure{Error::BadArgument, "null span pointer requires zero length"};
                        }
                        if (span_kind == prepare::SpanPtrCtorKind::ReadOnly) {
                            values.set_address(first + 1, values.address(first + 1).read_only());
                        }
                    } else {
                        auto addr = values.address(first + 1).slice(0, static_cast<Index>(ulen * elem_size));
                        if (span_kind == prepare::SpanPtrCtorKind::Mutable && !addr.writable_storage()) {
                            throw Failure{Error::Unsupported, "mutable span requires writable storage"};
                        }
                        if (span_kind == prepare::SpanPtrCtorKind::ReadOnly) {
                            addr = addr.read_only();
                        }
                        values.set_address(first + 1, addr);
                    }
                }
            }
        }
        bcl::net10::materialize_zero_window(site, values);
        call(target, first, next, result, false,
             site.binding.vararg_start == UINT32_MAX ? UINT32_MAX : site.count - fixed);
        return;
    }
    case ManagedOp::StaticAddress:
    case ManagedOp::LoadStatic:
    case ManagedOp::StoreStatic: {
        const auto owner = program_.field_owner(symbol);
        if (initializing(owner, vm::StaticTrigger::Field)) {
            return;
        }
        const auto kind = site.binding.value.kind;
        const bool raw_scalar = kind == Kind::I64 || kind == Kind::F32 || kind == Kind::F64 ||
                                kind == Kind::NativeInt || kind == Kind::Function;
        if (site.op == ManagedOp::StaticAddress || kind == Kind::Value) {
            if (!raw_scalar && kind != Kind::Ref && kind != Kind::I32 && kind != Kind::Value) {
                throw Failure{Error::Unsupported, "Unsupported static storage type"};
            }
            const auto type = site.binding.value.type;
            const auto array = services_->types.szarray(type);
            if (!state_.has_storage(owner, symbol, kind == Kind::Ref)) {
                before_allocation(array, 1);
            }
            const auto cell = state_.storage(heap, owner, symbol, array, kind == Kind::Ref, kind == Kind::Value);
            if (site.op == ManagedOp::StaticAddress) {
                values.set_address(result, cell);
            } else if (site.op == ManagedOp::LoadStatic) {
                values.load_value(result, services_->layouts.stack(type), values.view(cell));
            } else {
                values.view(cell).copy_from(values.borrow(first, 0, cell.size_bytes()));
                status_.wrote_statics = true;
            }
        } else if (raw_scalar) {
            // Use the target width, independent of the size of the host register.
            const auto mask = (kind == Kind::NativeInt || kind == Kind::Function)
                ? vm::StaticState::native_mask(services_->layouts.storage(site.binding.value.type))
                : kind == Kind::F32 ? static_cast<std::uint64_t>(UINT32_MAX) : UINT64_MAX;
            if (site.op == ManagedOp::LoadStatic) {
                values.set_bits(result, state_.load_bits(owner, symbol) & mask);
            } else {
                state_.store_bits(owner, symbol, values.load_bits(first) & mask);
                status_.wrote_statics = true;
            }
        } else if (site.op == ManagedOp::LoadStatic) {
            if (site.result.kind == Kind::Ref) {
                if (!services_->collect_at_stops && !state_.load_reference(owner, symbol).address &&
                    bcl::CoreBootstrap::is_empty_string_field(services_->types, symbol) &&
                    heap.literal_pressure(0, 0)) {
                    collect(Collection::Pressure);
                }
                values.set_reference(result, load_static_reference(heap, state_, symbol, &status_.wrote_statics));
            } else {
                const auto bits = state_.load(owner, symbol);
                values.set_bits(result, vm::static_bits(heap, site.binding.value.type, bits));
            }
        } else {
            if (site.binding.value.kind == Kind::Ref) {
                const auto object = values.reference(first);
                if (object.address && heap.heap().building_string(object)) {
                    throw Failure{Error::Unsupported, "unpublished string escaped to a static field"};
                }
                state_.store_reference(owner, symbol, object);
            } else {
                const auto bits = static_cast<Index>(values.load_bits(first));
                state_.store(owner, symbol, vm::static_bits(heap, site.binding.value.type, bits));
            }
            status_.wrote_statics = true;
        }
        break;
    }
    case ManagedOp::Return: {
        const auto pending = active_.back().filling_string;
        if (pending.address) {
            if (values.reference(first) != pending) {
                throw Failure{Error::InternalError, "string constructor result changed"};
            }
            if (active_.back().writer_lent) {
                heap.finish_string(pending);
            } else {
                heap.finish_zero_string(pending);
            }
            active_.back().writer.reset();
            active_.back().writer_lent = false;
        }
        // A small integer return crosses the storage boundary even when the
        // callee left a full-width i32 on its evaluation stack.
        if (site.binding.value.kind == Kind::I32) {
            const auto bits = static_cast<Index>(values.load_bits(first));
            values.set_bits(first, vm::static_bits(heap, site.binding.value.type, bits));
        }
        if (host_ && stack_.depth() == 1) {
            const auto kind = program_.host_result();
            host_->result = kind == 5 ? HostValue{kind, 0, values.reference(first)}
                                      : scalar_result(kind, values.load_bits(first));
            return;
        }
        returned(first);
        return;
    }
    case ManagedOp::Switch: {
        const auto& current = active_.back();
        next = interp::switch_target(current.method->code, *current.pending,
                                     static_cast<Index>(values.load_bits(first)));
        break;
    }
    case ManagedOp::Throw:
        raise(values.reference(first));
        return;
    case ManagedOp::Rethrow:
        transfer(eh_->rethrow(site.il_offset));
        return;
    case ManagedOp::Leave:
        transfer(eh_->leave(site.il_offset, symbol));
        return;
    case ManagedOp::EndFilter: {
        const auto accepted = values.load_bits(first) != 0;
        pop_filter();
        eh_->leave_frame();
        transfer(eh_->end_filter(accepted));
        return;
    }
    case ManagedOp::EndFinally:
        transfer(eh_->end_cleanup());
        return;
    case ManagedOp::Numeric: {
        const auto left = values.load_bits(first);
        const auto right = site.count == 2 ? values.load_bits(first + 1) : 0;
        const auto value = interp::numeric(site.binding.numeric, site.binding.value.kind, left, right);
        switch (value.fault) {
        case interp::NumericFault::Overflow:
            throw vm::ObjectFault{vm::FaultKind::Overflow};
        case interp::NumericFault::DivideByZero:
            throw vm::ObjectFault{vm::FaultKind::DivideByZero};
        case interp::NumericFault::None:
            values.set_bits(result, value.bits);
            break;
        default:
            throw Failure{Error::InternalError, "unknown numeric fault"};
        }
        break;
    }
    case ManagedOp::AddOvf:
    case ManagedOp::SubOvf:
    case ManagedOp::MulOvf: {
        const auto value = interp::checked_integer(site.op, site.result.kind,
                                                   values.load_bits(first), values.load_bits(first + 1));
        if (value.overflow) {
            throw vm::ObjectFault{vm::FaultKind::Overflow};
        }
        values.set_bits(result, value.bits);
        break;
    }
    default:
        if (site.op == ManagedOp::NewArray) {
            const auto length = values.load_bits(first);
            if (length <= INT32_MAX) {
                before_allocation(site.result.type, static_cast<Index>(length));
            }
        } else if (site.op == ManagedOp::Unbox) {
            if (const auto shape = heap.layouts().nullable(symbol)) {
                // A type mismatch cannot allocate the detached nullable value.
                const auto object = values.reference(first);
                if (!object.address || heap.type_id(object) == shape->underlying) {
                    before_allocation(services_->types.szarray(symbol), 1);
                }
            }
        } else if (site.op == ManagedOp::Box && services_->types.is_value_type(symbol)) {
            const auto actual = vm::boxing_type(heap, values, symbol, first);
            if (actual) {
                before_allocation(actual);
            }
        }
        vm::execute_object(site, values, heap, services_->layouts,
                           services_->finalizers != nullptr && !program_.has_compiled());
        if (site.op == ManagedOp::CopyObject || site.op == ManagedOp::CopyBlock ||
            site.op == ManagedOp::InitBlock) {
            const bool nonempty = site.op == ManagedOp::CopyObject || values.load_bits(first + 2) != 0;
            if (nonempty && values.address(first).owner().address) {
                status_.wrote_heap = true;
            }
        } else if (site.op == ManagedOp::StoreField || site.op == ManagedOp::StoreElement ||
            site.op == ManagedOp::StoreIndirect || site.op == ManagedOp::InitObject) {
            status_.wrote_heap = true;
        }
        break;
    }
    if (site.op == ManagedOp::LoadField || site.op == ManagedOp::LoadStatic) {
        std::atomic_thread_fence(std::memory_order_acquire);
    }
    active_.back().pending.reset();
    frame.pc = next;
}

void Invocation::raise(gc::ObjectRef object) {
    if (!object.address) {
        before_allocation(services_->types.core_type("NullReferenceException"));
    }
    transfer(eh_->raise(object, stack_.top().il_offset));
}

void Invocation::pop_filter() {
    const auto& current = active_.back();
    if (current.filter_parent == vm::no_slot) {
        throw Failure{Error::InternalError, "missing active filter"};
    }
    const auto& code = current.method->code;
    values_->finish_filter(current.filter_parent, code.argument_count + code.local_count);
    stack_.discard();
    active_.pop_back();
}

void Invocation::resume_at(Index il_offset) {
    const auto& code = active_.back().method->code;
    auto& frame = stack_.top();
    active_.back().pending.reset();
    active_.back().delegate_next = 0;
    active_.back().selected = 0;
    frame.pc = interp::pc_for_il(code, il_offset);
    frame.il_offset = il_offset;
    // EH transfers never carry a prior evaluation stack. A catch/filter
    // explicitly installs its exception after the stack has been cleared.
    for (Index i = code.argument_count + code.local_count; i < code.slot_count; ++i) {
        values_->clear(i);
    }
}

void Invocation::transfer(vm::ExceptionAction action) {
    using vm::ExceptionStep;
    while (action.step == ExceptionStep::Pop) {
        if (action.frame_index + 1 != stack_.depth()) {
            throw Failure{Error::InternalError, "unwind frame order changed"};
        }
        if (program_.needs_tracing() && services_ && services_->tracing) {
            services_->tracing->unwind_init_scopes(stack_.depth());
        }
        const auto owner = active_.back().initializing;
        if (active_.back().filter_parent != vm::no_slot) {
            pop_filter();
        } else {
            values_->discard();
            stack_.discard();
            active_.pop_back();
        }
        action = eh_->popped();
        if (owner) {
            // A .cctor forms an exception boundary. Preserve the original
            // diagnostic and publish the wrapper before any further stop.
            if (action.step != ExceptionStep::Unhandled || active_.empty()) {
                throw Failure{Error::InternalError, "missing initializer exception boundary"};
            }
            auto failure = eh_->unhandled();
            failure.image_index = program_.method(eh_->unhandled_method()).image;
            const auto inner = services_->heap.heap().checked_ref(static_cast<std::uintptr_t>(action.root));
            struct Stop {
                Invocation& invocation;
                gc::ObjectRef inner;
            } stop{*this, inner};
            const auto wrapper = eh_->wrap_initializer(owner, inner, [](void* context) {
                const auto& pending = *static_cast<Stop*>(context);
                pending.invocation.collect(Collection::Pressure, pending.inner);
            }, &stop);
            state_.fail(owner, failure, wrapper);
            // At host entry the root method has not started. Its handlers
            // cannot catch the failure. Otherwise search from the trigger.
            if (stack_.top().il_offset != unknown_offset) {
                action = eh_->raise(wrapper, stack_.top().il_offset);
            } else if (host_) {
                host_->exception = wrapper;
            }
        }
    }
    if (action.step == ExceptionStep::Unhandled) {
        if (host_ && !host_->exception.address) {
            host_->exception = services_->heap.heap().checked_ref(static_cast<std::uintptr_t>(action.root));
        }
        auto failure = eh_->unhandled();
        execution_.method = eh_->unhandled_method();
        execution_.il_offset = failure.il_offset;
        failure.image_index = program_.method(execution_.method).image;
        throw failure;
    }
    if (action.step == ExceptionStep::Filter) {
        if (action.frame_index >= stack_.depth()) {
            throw Failure{Error::InternalError, "missing filter owner"};
        }
        const auto& method = *active_[action.frame_index].method;
        auto spec = frame_spec(method);
        spec.argument_count = 0;
        stack_.call(spec, 0, 0, vm::no_slot);
        activate(method, 0, 0, action.frame_index);
        ++status_.filters;
    } else if (action.frame_index + 1 != stack_.depth()) {
        throw Failure{Error::InternalError, "invalid handler destination"};
    } else if (action.step == ExceptionStep::Cleanup) {
        ++status_.cleanups;
    } else if (action.step == ExceptionStep::Catch) {
        ++status_.handlers;
    }
    resume_at(action.il_offset);
    if (action.step == ExceptionStep::Catch || action.step == ExceptionStep::Filter) {
        const auto& code = active_.back().method->code;
        values_->set_reference(code.argument_count + code.local_count,
                               services_->heap.heap().checked_ref(static_cast<std::uintptr_t>(action.root)));
    }
}

}  // namespace

const CallProgram::Method& CallProgram::entry() const {
    return method(entry_);
}

const CallProgram::Method& CallProgram::method(Index id) const {
    return lookup(methods_, id);
}

Index CallProgram::field_owner(Index id) const {
    return lookup(fields_, id).owner;
}

bool CallProgram::allows_explicit_initializer(Index type) const noexcept {
    return std::binary_search(explicit_initializers_.begin(), explicit_initializers_.end(), type);
}

CallProgram compile_calls(const prepare::CallPlan& plan, vm::StaticState& state) {
    return CallProgram::compile(plan, state, CallProgram::Purpose::Ordinary, false, false, false, false);
}

CallProgram compile_lifetime(const prepare::CallPlan& plan, vm::StaticState& state,
                             bool allow_tracing, bool allow_resources, bool allow_platform_sync) {
    return CallProgram::compile(plan, state, CallProgram::Purpose::Ordinary, true,
                                allow_tracing, allow_resources, allow_platform_sync);
}

CallProgram compile_constructor(const prepare::CallPlan& plan, vm::StaticState& state) {
    return CallProgram::compile(plan, state, CallProgram::Purpose::Constructor, true, false, false, false);
}

CallProgram compile_finalizer(const prepare::CallPlan& plan, vm::StaticState& state,
                              bool allow_tracing, bool allow_resources, bool allow_platform_sync) {
    return CallProgram::compile(plan, state, CallProgram::Purpose::Finalizer, true,
                                allow_tracing, allow_resources, allow_platform_sync);
}

CallProgram CallProgram::compile(const prepare::CallPlan& plan, vm::StaticState& state,
                                 Purpose purpose, bool allow_lifetime, bool allow_tracing,
                                 bool allow_resources, bool allow_platform_sync) {
    if ((allow_tracing || allow_resources || allow_platform_sync) && !allow_lifetime) {
        throw Failure{Error::Unsupported, "Tracing, resource, or platform/sync compilation requires lifetime compilation"};
    }
    if (plan.tracing_enabled && (!allow_tracing || !allow_lifetime || !plan.lifetime_enabled)) {
        throw Failure{Error::Unsupported, "Tracing plan requires opt-in tracing compilation"};
    }
    if (plan.resources_enabled && (!allow_resources || !allow_lifetime || !plan.lifetime_enabled)) {
        throw Failure{Error::Unsupported, "Resource plan requires opt-in resource compilation"};
    }
    if (plan.platform_sync_enabled && (!allow_platform_sync || !allow_lifetime || !plan.lifetime_enabled)) {
        throw Failure{Error::Unsupported, "Platform/sync plan requires opt-in platform/sync compilation"};
    }
    if (((plan.lifetime_enabled || plan.resource_key_experiment || plan.com_absent_experiment) &&
         !allow_lifetime) ||
        ((plan.resource_key_experiment || plan.com_absent_experiment) &&
         (!plan.lifetime_enabled || plan.host_entry))) {
        throw Failure{Error::Unsupported, "Lifetime plan requires opt-in compilation"};
    }
    if (plan.instances) {
        std::vector<bcl::net10::StringMethod> methods;
        std::vector<bcl::net10::readonly_bytes::CheckedEntry> ro_methods;
        methods.reserve(plan.methods.size());
        ro_methods.reserve(plan.methods.size());
        for (const auto& method : plan.methods) {
            methods.push_back({method.id, &method.checked});
            ro_methods.push_back({method.id, &method.checked});
        }
        std::uint32_t remaining = 1u << 24;
        bcl::net10::readonly_bytes::verify_plan(
            *plan.instances, ro_methods,
            [&](std::uint32_t caller, std::uint32_t il_offset,
                std::uint32_t slot, std::uint32_t receiver, std::uint32_t) -> std::uint32_t {
                const auto d = plan.dispatch.select(caller, il_offset, slot, receiver);
                return d.receiver == types::ReceiverAction::BorrowValue ? d.method : 0u;
            },
            &remaining);
        bcl::net10::validate_string_construction(*plan.instances, methods);
        prepare::validate_null_borrows(*plan.instances, plan, remaining);
    }
    CallProgram program(plan.entry, state);
    program.purpose_ = purpose;
    program.needs_finalizers_ = purpose != Purpose::Ordinary || plan.lifetime_enabled ||
                                plan.tracing_enabled || plan.resources_enabled ||
                                plan.platform_sync_enabled;
    program.needs_tracing_ = plan.tracing_enabled;
    program.needs_resources_ = plan.resources_enabled;
    program.needs_platform_sync_ = plan.platform_sync_enabled;
    program.instances_ = plan.instances;
    program.dispatch_ = plan.dispatch;
    std::set<Index> types;
    for (const auto& type : plan.types) {
        if (!type.id || (type.module && !types.count(type.module)) || !types.insert(type.id).second) {
            throw Failure{Error::InternalError, "invalid call plan type dependency"};
        }
        if (type.explicit_run) {
            program.explicit_initializers_.push_back(type.id);
        }
    }
    std::sort(program.explicit_initializers_.begin(), program.explicit_initializers_.end());
    program.methods_.reserve(plan.methods.size());
    for (const auto& method : plan.methods) {
        try {
            if (!types.count(method.owner)) {
                throw Failure{Error::InternalError, "unbound method owner"};
            }
            if (!allow_lifetime && plan.instances &&
                plan.instances->scope().core_library().has_value() &&
                types::is_finalizer_method(*plan.instances, method.id)) {
                throw Failure{Error::Unsupported, "Finalizer method requires lifetime runtime"};
            }
            prepare::validate_type_consumers(plan, method);
            if (plan.instances) {
                bcl::net10::validate_restricted_method(
                    *plan.instances, method.id, method.definition, method.checked);
            }
            const bool read_only = plan.instances && bcl::net10::read_only_span(
                *plan.instances, plan.instances->method(method.id).result);
            program.methods_.push_back({method.id, method.owner, method.definition.image,
                                        method.definition.token, interp::encode(method.checked),
                                        vm::make_exception_plan(method.checked), {}, read_only,
                                        plan.instances && plan.instances->method(method.id).read_only_index,
                                        plan.instances && plan.instances->requires_instance_init(method.id)});
            // A filter reuses its owner's slot count. Initializers, delegates,
            // replacement frames and mixed bodies all use this same closure.
            program.max_frame_slots_ = std::max(program.max_frame_slots_, method.checked.slot_count);
            program.managed_ |= !method.checked.sites.empty() || !method.checked.regions.empty();
            for (const auto& site : method.checked.sites) {
                program.needs_callback_ |= site.binding.host_callback;
                if ((site.binding.service & 0x80000000u) != 0) {
                    if (!allow_lifetime) {
                        throw Failure{Error::Unsupported, "unavailable managed service",
                                      unknown_offset, site.il_offset};
                    }
                    if (bcl::net10::is_platform_sync_service_tag(site.binding.service)) {
                        if (!allow_platform_sync) {
                            throw Failure{Error::Unsupported, "unavailable managed service",
                                          unknown_offset, site.il_offset};
                        }
                        program.needs_platform_sync_ = true;
                    }
                    if (bcl::net10::is_resource_service_tag(site.binding.service)) {
                        if (!allow_resources) {
                            throw Failure{Error::Unsupported, "unavailable managed service",
                                          unknown_offset, site.il_offset};
                        }
                        program.needs_resources_ = true;
                    }
                    if (bcl::net10::is_tracing_service_tag(site.binding.service)) {
                        if (!allow_tracing) {
                            throw Failure{Error::Unsupported, "unavailable managed service",
                                          unknown_offset, site.il_offset};
                        }
                        program.needs_tracing_ = true;
                    }
                    program.needs_finalizers_ = true;
                }
            }
        } catch (Failure& failure) {
            failure.image_index = method.definition.image;
            failure.token = method.definition.token;
            throw;
        }
    }
    index_records(program.methods_);
    if (purpose == Purpose::Ordinary && !program.entry().code.returns_value) {
        throw Failure{Error::BadArgument, "entry must return a scalar"};
    }
    // A legal nested method can require a receiver or a borrowed address.
    // Neither public entry family can supply one of those.
    if (purpose != Purpose::Ordinary) {
        const auto& code = program.entry();
        if (!plan.instances || plan.host_entry || program.needs_callback_ ||
            code.code.argument_count != 1 || code.code.returns_value) {
            throw Failure{Error::Unsupported, "expected a void instance lifecycle entry"};
        }
        const auto& entry = plan.instances->method(code.id);
        const auto def = entry.definition;
        const auto& scope = plan.instances->scope();
        const bool constructor = purpose == Purpose::Constructor;
        bool uses_framework = false;
        const bool framework_ok = !constructor &&
            allows_lifetime_finalizer_hierarchy(*plan.instances, entry.owner, uses_framework,
                                                allow_tracing) &&
            (!scope.is_framework(def.image) || uses_framework) &&
            (!scope.core_library().has_value() || types::is_finalizer_method(*plan.instances, code.id));
        if (framework_ok && allow_tracing) {
            bool non_tracing_fw = false;
            if (!allows_lifetime_finalizer_hierarchy(*plan.instances, entry.owner, non_tracing_fw, false)) {
                program.needs_tracing_ = true;
            }
        }
        if (entry.owner != code.owner || def.image != code.image || def.token != code.token ||
            (constructor ? scope.is_framework(def.image) : !framework_ok) ||
            entry.vararg || !entry.parameters.empty() ||
            !entry.arguments.empty() || plan.instances->type(entry.result).element != 1 ||
            (entry.flags & (0x10u | 0x400u | 0x2000u)) ||
            (constructor ? ((entry.flags & 0x1840u) != 0x1800u ||
                            scope.image(def.image).method(def.token).name != ".ctor")
                         : !(entry.flags & 0x40u))) {
            throw Failure{Error::Unsupported, "invalid lifecycle entry", unknown_offset,
                          unknown_offset, def.token, 0, def.image};
        }
        program.managed_ = true;
    } else if (plan.host_entry) {
        if (!plan.instances) {
            throw Failure{Error::BadArgument, "typed entry requires a bound directory"};
        }
        const auto& entry = plan.instances->method(plan.entry);
        if (!(entry.flags & 0x10) || entry.parameters.size() != program.entry().code.argument_count) {
            throw Failure{Error::Unsupported, "typed entry must be static with an exact signature"};
        }
        program.host_result_ = host_kind(*plan.instances, entry.result);
        for (const auto type : entry.parameters) {
            host_kind(*plan.instances, type);
        }
        program.managed_ = true;
    } else if (plan.instances) {
        const auto& entry = plan.instances->method(plan.entry);
        const auto i32 = [&](types::TypeId type) { return plan.instances->type(type).element == 0x08; };
        if (entry.vararg || !(entry.flags & 0x10) || !i32(entry.result) ||
            !std::all_of(entry.parameters.begin(), entry.parameters.end(), i32)) {
            throw Failure{Error::Unsupported, "host entry requires a static i32 signature",
                          unknown_offset, unknown_offset, entry.definition.token, 0, entry.definition.image};
        }
    }
    std::set<Index> field_owners;
    program.fields_.reserve(plan.fields.size());
    for (const auto& field : plan.fields) {
        if (field.immutable_null && field.thread_static) {
            throw Failure{Error::Unsupported, "immutable configuration cannot be thread static"};
        }
        if (!types.count(field.owner) || (field.immutable_null && !field.reference)) {
            throw Failure{Error::InternalError, "invalid static field declaration"};
        }
        field_owners.insert(field.owner);
        program.fields_.push_back({field.id, field.owner});
    }
    index_records(program.fields_);
    std::map<Index, ir::ValueType> promoted_producers;
    if (plan.instances) {
        std::set<Index> candidate_producers;
        for (const auto& pm : plan.methods) {
            const auto res_type = plan.instances->method(pm.id).result;
            if (plan.instances->type(res_type).element == 0x18u) {
                Index dummy_fn = 0;
                ir::ValueType dummy_res{};
                if (prepare::is_function_producer_candidate(*plan.instances, pm.id) ||
                    verify_promoted_function_producer_body(pm, dummy_fn, dummy_res)) {
                    candidate_producers.insert(pm.id);
                }
            }
            for (const auto& s : pm.checked.sites) {
                if (s.op == ManagedOp::Call && s.result.kind == Kind::Function) {
                    const auto call_res = plan.instances->method(s.binding.symbol).result;
                    if (plan.instances->type(call_res).element == 0x18u) {
                        candidate_producers.insert(s.binding.symbol);
                    }
                }
            }
        }
        for (const auto prod_id : candidate_producers) {
            if (prod_id == plan.entry) {
                throw Failure{Error::BadImage, "Entry method cannot be a promoted function producer"};
            }
            const prepare::PlannedMethod* pm_ptr = nullptr;
            for (const auto& pm : plan.methods) {
                if (pm.id == prod_id) {
                    pm_ptr = &pm;
                    break;
                }
            }
            Index target_fn = 0;
            ir::ValueType result_type{};
            if (!pm_ptr ||
                !verify_promoted_function_producer_body(*pm_ptr, target_fn, result_type) ||
                !prepare::valid_function_producer(*plan.instances, prod_id, target_fn, result_type.type)) {
                throw Failure{Error::BadImage, "Unproven native-int function producer"};
            }
            promoted_producers.emplace(prod_id, result_type);
        }
        for (const auto& [sig, targets] : program.dispatch().function_targets()) {
            (void)sig;
            for (const auto tid : targets) {
                if (promoted_producers.count(tid) ||
                    prepare::is_function_producer_candidate(*plan.instances, tid)) {
                    throw Failure{Error::BadImage,
                                  "Promoted function producer cannot be an indirect target"};
                }
            }
        }
        for (const auto& [del_type, targets] : program.dispatch().delegate_targets()) {
            (void)del_type;
            for (const auto tid : targets) {
                if (promoted_producers.count(tid) ||
                    prepare::is_function_producer_candidate(*plan.instances, tid)) {
                    throw Failure{Error::BadImage,
                                  "Promoted function producer cannot be a delegate target"};
                }
            }
        }
    }
    for (const auto& method : plan.methods) {
        try {
            if (plan.instances) {
                bcl::net10::validate_atomic_views(*plan.instances, method.id, method.checked);
                bcl::net10::validate_delegate_views(*plan.instances, method.id, method.checked);
                if (allow_platform_sync && plan.platform_sync_enabled) {
                    bcl::net10::validate_platform_sync_wrapper(
                        *plan.instances, method.id, method.checked);
                }
            }
            validate_edges(program, method, plan, allow_lifetime, allow_tracing, allow_resources,
                           allow_platform_sync, promoted_producers);
        } catch (Failure& failure) {
            if (failure.image_index == unknown_offset) failure.image_index = method.definition.image;
            if (!failure.token) failure.token = method.definition.token;
            throw;
        }
    }
    if (plan.instances) {
        // Preserve encoding and edge diagnostics, then recheck the closed
        // obligations before publishing static storage or initialization state.
        Index review = 1u << 24;
        auto allow_lt = +[](const types::InstantiationTable& t, types::MethodId caller,
                            const ir::ManagedSite& site, const ir::CheckedMethod* checked) {
            if ((site.binding.service & 0x80000000u) != 0) return;
            bcl::net10::validate_restricted_site(t, caller, site, checked);
        };
        prepare::validate_obligations(
            *plan.instances, plan, review,
            allow_lifetime ? allow_lt : bcl::net10::validate_restricted_site);
    }
    for (const auto& type : plan.types) {
        // A BeforeFieldInit declaration can be known without its body in a
        // method-only closure. A field access or explicit request needs its body.
        if (type.initializer && (!type.before_field_init || type.explicit_run || field_owners.count(type.id))) {
            const auto& init = program.method(type.initializer);
            if (init.owner != type.id || init.code.returns_value || init.code.argument_count) {
                throw Failure{Error::InternalError, "invalid initializer call shape"};
            }
        }
    }
    for (const auto& type : plan.types) {
        state.prepare_type(type.id, type.module, type.initializer, type.before_field_init);
    }
    for (const auto& field : plan.fields) {
        if (field.reference) {
            state.prepare_reference(field.id, field.owner, field.immutable_null, field.thread_static);
        } else {
            state.prepare_field(field.id, field.owner, field.thread_static);
        }
    }
    return program;
}

std::uint64_t retained_bytes(const CallProgram& program) noexcept {
    std::uint64_t bytes = program.methods_.capacity() * sizeof(CallProgram::Method) +
                          program.fields_.capacity() * sizeof(CallProgram::Field) +
                          program.explicit_initializers_.capacity() * sizeof(Index) +
                          program.dispatch_.retained_bytes();
    for (const auto& method : program.methods_) {
        const auto& code = method.code;
        if (method.compiled) {
            bytes += method.compiled->retained_bytes();
        }
        bytes += code.units.capacity() * sizeof(std::uint64_t) + interp::side_table_bytes(code)
               + method.exceptions.clauses.capacity() * sizeof(vm::ExceptionClause);
    }
    return bytes;
}

static std::int32_t invoke(const CallProgram& program, vm::StaticState& state,
                           const std::int32_t* args, Index count, interp::Execution& execution,
                           CallLimits limits, CallStatus* status, ManagedServices* services,
                           HostCall* host, CallProgram::Purpose purpose = CallProgram::Purpose::Ordinary,
                           gc::ObjectRef receiver = {}) {
    CallStatus local;
    CallStatus& report = status ? *status : local;
    report = {};
    if (!program.belongs_to(state)) {
        throw Failure{Error::WrongState, "call program belongs to another scope"};
    }
    const auto& entry = program.entry();
    const bool instance = purpose != CallProgram::Purpose::Ordinary;
    if (program.purpose() != purpose ||
        (purpose == CallProgram::Purpose::Finalizer) != (limits.finalizer_work != nullptr)) {
        throw Failure{Error::WrongState, "wrong invocation or missing finalizer work"};
    }
    if (program.has_compiled() &&
        (program.needs_finalizers() || program.needs_tracing() || program.needs_resources() ||
         program.needs_platform_sync() ||
         (services && (services->finalizers || services->tracing ||
                       services->heap.has_lifetime_state())))) {
        throw Failure{Error::Unsupported,
                      "Compiled static/mixed program cannot run with finalizer or tracing runtime"};
    }
    if (program.needs_finalizers() && (!services || !services->finalizers)) {
        throw Failure{Error::WrongState, "Missing opt-in finalizer executor"};
    }
    if (program.needs_resources() && (!services || !services->finalizers)) {
        throw Failure{Error::WrongState, "Missing opt-in R9 resource runtime"};
    }
    if (program.needs_platform_sync() && (!services || !services->finalizers)) {
        throw Failure{Error::WrongState, "Missing opt-in R9 platform/sync runtime"};
    }
    if (program.needs_tracing() && (!services || !services->finalizers || !services->tracing)) {
        throw Failure{Error::WrongState, "Missing opt-in platform tracing runtime"};
    }
    if (services && services->tracing && !services->finalizers) {
        throw Failure{Error::WrongState, "Platform tracing runtime requires opt-in finalizer executor"};
    }
    if (services && !services->finalizers && services->heap.has_lifetime_state()) {
        throw Failure{Error::Unsupported,
                      "Detached call cannot run on a lifetime-tainted heap"};
    }
    if (limits.managed_stop &&
        (!services || !services->finalizers || !services->finalizers->supports_cooperative_stop()) &&
        (program.needs_finalizers() || program.needs_tracing() || program.needs_resources() ||
         program.needs_platform_sync() ||
         (services && (services->finalizers || services->tracing ||
                       services->heap.has_lifetime_state())))) {
        throw Failure{Error::Unsupported,
                      "Cooperative stop observer cannot combine with unattached finalizer or lifetime state"};
    }
    if (instance) {
        if (!services || !services->finalizers || !program.matches(services->types) ||
            &services->heap.instances() != &services->types ||
            &services->heap.layouts() != &services->layouts || !receiver.address ||
            !services->heap.heap().has_finalizer(receiver)) {
            throw Failure{Error::WrongState, "lifecycle receiver is not registered in this scope"};
        }
        const auto type = services->heap.type_id(receiver);
        if (purpose == CallProgram::Purpose::Finalizer) {
            const auto work = *limits.finalizer_work;
            bool uses_framework = false;
            if (work.object != receiver || work.method != entry.id ||
                !services->heap.heap().owns_finalizer(work) ||
                !allows_lifetime_finalizer_hierarchy(services->types, type, uses_framework,
                                                     services->tracing != nullptr) ||
                services->heap.finalizer_method(type, uses_framework) != entry.id) {
                throw Failure{Error::StaleHandle, "finalizer work does not match active receiver"};
            }
            services->finalizers->check_active_finalizer(work);
        } else if (type != entry.owner) {
            throw Failure{Error::WrongState, "constructor and receiver differ"};
        }
    }
    if (entry.code.argument_count != count ||
        (count && !instance && !(host ? host->args != nullptr : args != nullptr)) ||
        (program.host_result() != 0) != (host != nullptr)) {
        throw Failure{Error::BadArgument, "invalid invocation arguments"};
    }
    if (host) {
        if (!services || !program.matches(services->types)) {
            throw Failure{Error::WrongState, "typed call belongs to another directory"};
        }
        if (program.needs_callback() && !host->callback) {
            throw Failure{Error::Unsupported, "missing host callback"};
        }
        const auto& parameters = services->types.method(entry.id).parameters;
        for (Index i = 0; i < count; ++i) {
            const auto& value = host->args[i];
            if (host_kind(services->types, parameters[i]) != value.kind ||
                ((value.kind == 1 || value.kind == 3) && value.bits > UINT32_MAX) ||
                (value.kind == 5 && value.bits) ||
                (value.kind != 5 && value.object.address) ||
                (!value.object.address != !value.object.generation)) {
                throw Failure{Error::BadArgument, "invalid typed host argument"};
            }
            if (value.object.address) {
                services->heap.type_id(value.object);
            }
        }
    }
    // Establish the shared counter before an initializer can move from
    // unstarted to Running. Both backends also check each resumed frame.
    if (execution.executed > UINT64_MAX - execution.remaining) {
        throw Failure{Error::InternalError, "invalid invocation step counter", unknown_offset,
                      unknown_offset, entry.token, execution.executed, entry.image};
    }
    if (execution.remaining == 0) {
        throw Failure{Error::LimitExceeded, "empty invocation budget", unknown_offset,
                      unknown_offset, entry.token, execution.executed, entry.image};
    }
    if (services && !program.dispatch().supports_delegates(services->heap.delegate_targets())) {
        throw Failure{Error::Unsupported, "Delegate target set changed since preparation"};
    }
    if (services && !program.dispatch().supports_functions(services->heap.function_targets())) {
        throw Failure{Error::Unsupported, "Function pointer target set changed since preparation"};
    }
    if (services && !program.dispatch().supports_receivers(services->types, services->heap.known_receivers())) {
        throw Failure{Error::Unsupported, "Virtual receiver set changed since preparation"};
    }
    Invocation invocation(program, state, execution, limits, report, services);
    try {
        return invocation.run(args, count, host, receiver);
    } catch (Failure& failure) {
        invocation.failed(failure);
        throw;
    } catch (const std::bad_alloc&) {
        Failure failure{Error::OutOfMemory, "managed execution storage exhausted"};
        invocation.failed(failure);
        throw failure;
    }
}

std::int32_t invoke_calls(const CallProgram& program, vm::StaticState& state,
                          const std::int32_t* args, Index count, interp::Execution& execution,
                          CallLimits limits, CallStatus* status, ManagedServices* services) {
    return invoke(program, state, args, count, execution, limits, status, services, nullptr);
}

void invoke_constructor(const CallProgram& program, vm::StaticState& state, gc::ObjectRef receiver,
                        interp::Execution& execution, CallLimits limits,
                        CallStatus* status, ManagedServices* services) {
    (void)invoke(program, state, nullptr, 1, execution, limits, status, services, nullptr,
                 CallProgram::Purpose::Constructor, receiver);
}

void invoke_finalizer(const CallProgram& program, vm::StaticState& state, gc::ObjectRef receiver,
                      interp::Execution& execution, CallLimits limits,
                      CallStatus* status, ManagedServices* services) {
    (void)invoke(program, state, nullptr, 1, execution, limits, status, services, nullptr,
                 CallProgram::Purpose::Finalizer, receiver);
}

void invoke_values(const CallProgram& program, vm::StaticState& state, HostCall& call,
                   interp::Execution& execution, CallLimits limits,
                   CallStatus* status, ManagedServices* services) {
    call.result = {};
    call.exception = {};
    invoke(program, state, nullptr, call.count, execution, limits, status, services, &call);
}

}  // namespace novaclr::runtime
