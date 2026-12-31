#ifndef NOVACLR_BCL_NET10_LIFETIME_SERVICES_H
#define NOVACLR_BCL_NET10_LIFETIME_SERVICES_H

#include "ir/checked.h"
#include "types/instantiation.h"

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace novaclr::types {
class LayoutTable;
}

namespace novaclr::bcl::net10 {

// Separates pure runtime lifetime semantics (GC finalization, weak/dependent
// handles) from pinning, COM interop, and platform tracing boundaries
// (ADR-0031 / ADR-0032).
enum class LifetimeBoundary : std::uint8_t {
    None,
    RuntimeLifetime,
    PinningRequired,
    ComInteropRequired,
    PlatformEventTracing
};

// Pure metadata classification for .NET 10.0.14 win-x64 CoreLib lifetime
// primitives (1..22) plus strictly contextual/experiment opt-in operations
// (23..27). Classifying a declaration never grants default execution rights.
enum class LifetimeService : std::uint32_t {
    None,
    HasFinalizer,
    SuppressFinalize,
    ReRegisterForFinalize,
    WaitForPendingFinalizers,
    GetNextFinalizableObject,
    DependentAlloc,
    DependentAllocWithGcTransition,
    DependentGetTarget,
    DependentGetDependent,
    DependentGetTargetAndDependent,
    DependentSetDependent,
    DependentSetTargetToNull,
    DependentFree,
    DependentFreeWithGcTransition,
    GcHandleAlloc,
    GcHandleAllocWithGcTransition,
    GcHandleFree,
    GcHandleFreeWithGcTransition,
    GcHandleGet,
    GcHandleCheckUninitialized,
    GcHandleSet,
    GcHandleCompareExchange,
    // Strictly contextual opt-in operations (never returned by standalone
    // classify_lifetime_service):
    LifetimeCheckedCast,
    LifetimeTryIdentityHash,
    // Separate DESIGN-035 §6.3 experiment operations (never returned unless
    // explicitly enabled in LifetimeSiteOptions):
    ExperimentResourceKeysTrue,
    ExperimentComInfoAbsent,
    ExperimentComRefusal
};

// High-bit namespace reserved for internal opt-in lifetime services.
// Disjoint from ordinary Service::* (< 0x80000000u) and legacy synthetic
// LifetimeOp (0x80000001u..0x80000003u). Default public hosts and AOT
// reject any service with (service & lifetime_service_flag) != 0.
inline constexpr std::uint32_t lifetime_service_flag = 0x80000000u;
inline constexpr std::uint32_t lifetime_service_tag_base = 0x80000100u;

constexpr std::uint32_t lifetime_service_tag(LifetimeService service) noexcept {
    const auto raw = static_cast<std::uint32_t>(service);
    if (raw == 0u || raw > static_cast<std::uint32_t>(LifetimeService::ExperimentComRefusal)) {
        return 0u;
    }
    return lifetime_service_tag_base | raw;
}

constexpr LifetimeService lifetime_service_from_tag(std::uint32_t tag) noexcept {
    if ((tag & ~0xffu) != lifetime_service_tag_base) {
        return LifetimeService::None;
    }
    const auto raw = tag & 0xffu;
    if (raw == 0u || raw > static_cast<std::uint32_t>(LifetimeService::ExperimentComRefusal)) {
        return LifetimeService::None;
    }
    return static_cast<LifetimeService>(raw);
}

constexpr bool is_lifetime_service_tag(std::uint32_t tag) noexcept {
    return lifetime_service_from_tag(tag) != LifetimeService::None;
}

struct LifetimeServiceDescriptor {
    LifetimeService service = LifetimeService::None;
    LifetimeBoundary boundary = LifetimeBoundary::None;
    bool is_internal_call = false;
    bool is_qcall = false;
    // True when CoreLib's IL body dereferences a native-int handle via ldind.ref
    // (CoreCLR handle-table pointer). NovaCLR uses opaque handle serials and must
    // intercept these sites rather than executing raw pointer dereferences.
    bool raw_handle_deref_il = false;
    // True when the operation may collect or suspend to drain finalizers.
    bool may_trigger_gc_or_wait = false;
    // True when the declaration accepts ObjectHandleOnStack rather than object.
    bool uses_object_handle_on_stack = false;
    // False for VM-internal loops such as GC::GetNextFinalizeableObject.
    bool managed_callable = false;
    // Always false while ADR-0032 remains Proposed: default paths refuse.
    bool default_authorized = false;
    // True only for separate DESIGN-035 §6.3 experiment sites that remain
    // refused even in plain opt-in lifetime plans unless explicitly enabled.
    bool experiment_only = false;
    // Zero-based index of an [out] object& written by the service, or 0xff.
    std::uint8_t out_parameter_index = 0xff;
    // Low tag bits used by CoreLib wrappers (bit 0 = pinned/trackResurrection,
    // bit 1 = ComAware on WeakReference). Encoded handle words keep these zero.
    std::uint8_t reserved_low_tag_bits = 0;
    std::string_view qcall_entrypoint{};
};

// Separate opt-in experiment controls per DESIGN-035 §6.3.
// Both flags must remain false on default public hosts, plan_managed,
// plan_host, compile_calls, and ncr_aot.
struct LifetimeSiteOptions {
    bool resource_key_experiment = false;
    bool com_absent_experiment = false;
};

// Verified IL projection for the four CoreLib lifetime wrappers whose raw IL
// constructs transient MethodTable* or ObjectHandleOnStack values:
//   - 0x060005e8 System.GC::SuppressFinalize(object)
//   - 0x060005ea System.GC::ReRegisterForFinalize(object)
//   - 0x06004d1c System.Runtime.DependentHandle::InternalAllocWithGCTransition(object, object)
//   - 0x06007aa4 System.Runtime.InteropServices.GCHandle::InternalAllocWithGCTransition(object, GCHandleType)
// Preserves all original IL offsets so raw pointers and ObjectHandleOnStack
// never enter il::verify or runtime slots.
struct LifetimeWrapperProof {
    std::vector<std::uint8_t> code;
    std::uint32_t primary_offset = UINT32_MAX;
    std::uint32_t primary_token = 0;
    ir::ManagedBinding primary{};
    std::uint32_t secondary_offset = UINT32_MAX;
    std::uint32_t secondary_token = 0;
    ir::ManagedBinding secondary{};

    Bytes il() const noexcept {
        return {code.data(), static_cast<std::uint32_t>(code.size())};
    }

    std::optional<ir::ManagedBinding> binding(ir::ManagedOp op, std::uint32_t token,
                                              std::uint32_t offset) const;
};

// Closed CoreLib wrapper storage and finalizer contracts verified against the
// authenticated implementation image.
struct LifetimeHandleLayouts {
    types::TypeId dependent_handle = 0;
    types::FieldId dependent_handle_field = 0;
    std::uint32_t dependent_handle_offset = 0;
    std::uint32_t dependent_handle_size = 0;

    types::TypeId gc_handle = 0;
    types::FieldId gc_handle_field = 0;
    std::uint32_t gc_handle_offset = 0;
    std::uint32_t gc_handle_size = 0;

    types::TypeId weak_reference = 0;
    types::FieldId weak_reference_field = 0;
    std::uint32_t weak_reference_offset = 0;
    std::uint32_t weak_reference_size = 0;
    types::MethodId weak_reference_finalizer = 0;

    types::TypeId weak_reference_generic = 0;
    types::FieldId weak_reference_generic_field = 0;
    std::uint32_t weak_reference_generic_offset = 0;
    std::uint32_t weak_reference_generic_size = 0;
    types::MethodId weak_reference_generic_finalizer = 0;
};

// Match a pinned .NET 10.0.14 CoreLib lifetime primitive MethodDef (1..22) by
// MVID, owner, name, flags, impl_flags, exact ECMA-335 signature, QCall
// ImplMap, and raw IL bytes. Non-CoreLib or spoofed assemblies return None.
LifetimeService classify_lifetime_service(const types::BindingScope& scope,
                                          types::Definition method);

// Additionally checks that `caller` is an authenticated CoreLib wrapper
// permitted to invoke `method` within the RuntimeLifetime boundary (including
// contextual LifetimeCheckedCast and LifetimeTryIdentityHash, excluding
// experiment-only sites).
LifetimeService classify_lifetime_service_at(const types::BindingScope& scope,
                                             types::Definition caller,
                                             types::Definition method);

// Matches explicit DESIGN-035 §6.3 experiment sites ONLY when the matching
// experiment flag in `options` is true and both caller and target match the
// authenticated CoreLib 10.0.14 contract.
LifetimeService classify_lifetime_experiment_at(const types::BindingScope& scope,
                                                types::Definition caller,
                                                types::Definition method,
                                                LifetimeSiteOptions options);

// Immutable descriptor for any LifetimeService enumerator.
const LifetimeServiceDescriptor& describe_lifetime_service(LifetimeService service) noexcept;

// Verify the exact IL shape of System.GC::SuppressFinalize, ReRegisterForFinalize,
// or WaitForPendingFinalizers so MethodTable* and ObjectHandleOnStack never escape.
LifetimeService verify_gc_finalization_wrapper(const types::BindingScope& scope,
                                               types::Definition wrapper);

// Classify a CoreLib TypeDef or MethodDef by its ADR-0031 / ADR-0032 boundary.
// Distinguishes pure runtime lifetime from pinning, COM interop, and platform
// event tracing (ArrayPoolEventSource / EventSource / ETW / EventPipe).
LifetimeBoundary classify_lifetime_boundary(const types::BindingScope& scope,
                                            types::Definition member);

// Returns a verified IL projection for the four pointer / ObjectHandleOnStack
// CoreLib lifetime wrappers. Callers must gate use behind opt-in lifetime mode.
std::optional<LifetimeWrapperProof> prove_lifetime_wrapper(types::InstantiationTable& table,
                                                           types::MethodId caller);

// Pure-const re-verification of any planned ManagedSite carrying a
// LifetimeService tag (0x80000101u..0x8000011bu). Callers must invoke this
// ONLY under explicit opt-in lifetime compilation (never public hosts / AOT).
bool valid_lifetime_service_site(const types::InstantiationTable& table,
                                 types::MethodId caller,
                                 const ir::ManagedSite& site,
                                 LifetimeSiteOptions options = {});

// Pure-const check identifying an authenticated CoreLib System.WeakReference<T>
// closed instantiation whose 10-byte empty Finalize() body relies on runtime
// handle reclamation of `_taggedHandle`.
bool is_weak_reference_generic(const types::InstantiationTable& table,
                               types::TypeId type);

// Verify closed layouts and finalizer slots for DependentHandle, GCHandle,
// WeakReference, and WeakReference<object> in the authenticated CoreLib scope.
LifetimeHandleLayouts verify_lifetime_layouts(types::InstantiationTable& table,
                                              types::LayoutTable& layouts);

}  // namespace novaclr::bcl::net10

#endif
