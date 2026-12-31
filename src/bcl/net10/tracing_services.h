#ifndef NOVACLR_BCL_NET10_TRACING_SERVICES_H
#define NOVACLR_BCL_NET10_TRACING_SERVICES_H

#include "bcl/net10/lifetime_services.h"
#include "ir/checked.h"
#include "types/instantiation.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace novaclr::types {
class LayoutTable;
}

namespace novaclr::bcl::net10 {

// High-bit namespace reserved for opt-in controlled PlatformEventTracing
// services (ADR-0032 Accepted Option C, Phase C2). Carries
// lifetime_service_flag (0x80000000u) while remaining disjoint from ordinary
// Service::* (< 0x80000000u), legacy LifetimeOp (0x80000001u..03u), and
// LifetimeService (0x80000101u..1bu). Default public hosts, Phase C1-only
// lifetime domains, and R6 static AOT reject every tag in this range.
inline constexpr std::uint32_t tracing_service_tag_base = 0x80000200u;

enum class TracingService : std::uint32_t {
    None = 0,
    TryGetTracingSwitch = 1,             // 0x80000201u: AppContext::TryGetSwitch (0x06000c0e) in EventSource static init
    ValidateEventSourceSettings = 2,     // 0x80000202u: EventSource::ValidateSettings (0x06009b56)
    EventSourceGuidFromName = 3,         // 0x80000203u: EventSource::GenerateGuidFromName (0x06009b34) in projected 0x06009b5d
    ValidateEventSourceInitArgs = 4,     // 0x80000204u: projected init-arg guard & InitScope open in 0x06009b32@0x0b
    InitializeProviderMetadata = 5,      // 0x80000205u: EventSource::InitializeProviderMetadata (0x06009b6a) in 0x06009b32@0x7b
    IsProviderKindEnabled = 6,           // 0x80000206u: provider_mask check in projected 0x06009b32@0x90,@0xf1
    IsWindows8OrAbove = 7,               // 0x80000207u: Environment::get_IsWindows8OrAbove (0x06000570) in 0x06009b32@0xb9
    NewProviderWeakRef = 8,              // 0x80000208u: non-COM WeakReference<EventProvider> in projected 0x06009ad6/0x06009aa8@0x08
    EtwRegister = 9,                     // 0x80000209u: Interop+Advapi32::EventRegister (0x06000177) in projected 0x06009ada@0x34
    FormatTracingError = 10,             // 0x8000020au: Interop+Kernel32::GetMessage (0x060000e9) in 0x06009ada@0x49
    EtwUnregister = 11,                  // 0x8000020bu: Interop+Advapi32::EventUnregister (0x0600017a) in 0x06009adb@0x0e
    EventProviderSetInformationSpan = 12,// 0x8000020cu: EventProvider::SetInformation (0x06009ad5) span copy in projected 0x06009b32@0xe1
    EventPipeCreateProvider = 13,        // 0x8000020du: EventPipeInternal::CreateProvider (0x06009a87) in projected 0x06009aab@0x1f
    EventPipeDeleteProvider = 14,        // 0x8000020eu: EventPipeInternal::DeleteProvider (0x06009a8a) in 0x06009aac@0x0e
    RegisterEventSource = 15,            // 0x8000020fu: EventListener::AddEventSource (0x06009ba6) in 0x06009b32@0x109
    ReportOutOfBandMessage = 16,         // 0x80000210u: EventSource::ReportOutOfBandMessage (0x06009b55) + EarlyInitRollback in projected 0x06009b32@0x151
    GetEventListenersLock = 17,          // 0x80000211u: EventListener::get_EventListenersLock (0x06009baa) + InitScope commit in 0x06009b32@0x158, 0x06009ac8@0x14
    DoEventCommand = 18,                 // 0x80000212u: EventSource::DoCommand (0x06009b44) in 0x06009b32@0x178
    EventSourceSendManifest = 19,        // 0x80000213u: EventSource::SendManifest (0x06009b49) in 0x06009b2d@0x1c
    EventSourceIsEnabled = 20,           // 0x80000214u: EventSource::IsEnabled() (0x06009afd)
    WriteEventScalars = 21,              // 0x80000215u: EventSource::WriteEvent i32/i64 overloads (0x06009b15..9b1b) & ArrayPoolEventSource::Buffer{Rented,Allocated,Dropped} (0x060039e0/39e1/39e5)
    WriteEventString = 22,               // 0x80000216u: EventSource::WriteEvent(int32, string) (0x06009b1c)
    EnterEventListenersLock = 23,        // 0x80000217u: Monitor::Enter(object, ref bool) (0x06003e36) at 0x06009b32@0x166, 0x06009ac8@0x1f
    ExitEventListenersLock = 24          // 0x80000218u: Monitor::Exit(object) (0x06003e3b) at 0x06009b32@0x1a1, 0x06009ac8@0x3b
};

constexpr std::uint32_t tracing_service_tag(TracingService service) noexcept {
    const auto raw = static_cast<std::uint32_t>(service);
    if (raw == 0u || raw > static_cast<std::uint32_t>(TracingService::ExitEventListenersLock)) {
        return 0u;
    }
    return tracing_service_tag_base | raw;
}

constexpr TracingService tracing_service_from_tag(std::uint32_t tag) noexcept {
    if ((tag & ~0xffu) != tracing_service_tag_base) {
        return TracingService::None;
    }
    const auto raw = tag & 0xffu;
    if (raw == 0u || raw > static_cast<std::uint32_t>(TracingService::ExitEventListenersLock)) {
        return TracingService::None;
    }
    return static_cast<TracingService>(raw);
}

constexpr bool is_tracing_service_tag(std::uint32_t tag) noexcept {
    return tracing_service_from_tag(tag) != TracingService::None;
}

struct TracingServiceDescriptor {
    TracingService service = TracingService::None;
    LifetimeBoundary boundary = LifetimeBoundary::None;
    bool caller_restricted = true;
    bool wrapper_projected = false;
    bool writes_last_argument = false;
    bool non_null_result = false;
    bool may_invoke_host_provider = false;
    // Always false: default R0..R8 hosts, Phase C1-only hosts, and R6 AOT refuse.
    bool default_authorized = false;
};

struct TracingWrapperBinding {
    ir::ManagedOp op = ir::ManagedOp::Call;
    std::uint32_t offset = UINT32_MAX;
    std::uint32_t token = 0;
    ir::ManagedBinding binding{};
};

// Verified byte-offset-preserving IL projection for the six CoreLib tracing
// wrappers whose raw IL contains unmanaged callback function pointers, raw
// pointer / pinned locals, ComAwareWeakReference construction, or SR message
// formatting:
//   - 0x06009b5d EventSource::.ctor(string, EventSourceSettings, string[])
//   - 0x06009ad6 EtwEventProvider::.ctor(EventProvider)
//   - 0x06009aa8 EventPipeEventProvider::.ctor(EventProvider)
//   - 0x06009ada EtwEventProvider::Register(Guid, string)
//   - 0x06009aab EventPipeEventProvider::Register(Guid, string)
//   - 0x06009b32 EventSource::Initialize(Guid, string, string[])
// Every original IL offset, branch target, and EH clause boundary is preserved.
struct TracingWrapperProof {
    std::vector<std::uint8_t> code;
    std::vector<TracingWrapperBinding> bindings;
    // Populated only for 0x06009b32 (EventSource::Initialize), replacing dead
    // locals [5] (uint8*) and [6] (uint8& pinned) with System.Int32.
    std::vector<types::TypeId> locals;

    Bytes il() const noexcept {
        return {code.data(), static_cast<std::uint32_t>(code.size())};
    }

    bool has_locals() const noexcept {
        return !locals.empty();
    }

    std::optional<ir::ManagedBinding> binding(ir::ManagedOp op, std::uint32_t token,
                                              std::uint32_t offset) const;
};

// Closed CoreLib 10.0.14 tracing type layouts, finalizers, and key field
// offsets verified against the authenticated implementation image.
struct TracingLayouts {
    types::TypeId event_source = 0;
    types::MethodId event_source_finalizer = 0;
    types::TypeId array_pool_event_source = 0;
    types::TypeId event_provider = 0;
    types::MethodId event_provider_finalizer = 0;
    types::TypeId override_event_provider = 0;
    types::TypeId etw_event_provider = 0;
    types::TypeId eventpipe_event_provider = 0;
    types::TypeId event_provider_impl = 0;
    types::TypeId weak_ref_event_provider = 0;
    types::MethodId weak_ref_event_provider_finalizer = 0;
    types::TypeId guid_type = 0;
    std::uint32_t guid_size = 0;
};

// Match a pinned .NET 10.0.14 win-x64 CoreLib tracing target MethodDef by
// MVID, owner, name, flags, impl_flags, signature, and ImplMap. Pure metadata
// classification never authorizes execution on its own. Wrapper-projected-only
// helper slots (ValidateEventSourceInitArgs, IsProviderKindEnabled,
// NewProviderWeakRef) return None here and are bound only through
// prove_tracing_wrapper / classify_tracing_service_at.
TracingService classify_tracing_service(const types::BindingScope& scope,
                                        types::Definition method);

// Context-sensitive classification enforcing exact CoreLib caller allowlists
// for all caller-restricted services (0x80000201u..0x80000213u) while allowing
// authenticated CoreLib OR user-assembly callers for the three public-callable
// services (EventSourceIsEnabled, WriteEventScalars, WriteEventString).
TracingService classify_tracing_service_at(const types::BindingScope& scope,
                                           types::Definition caller,
                                           types::Definition method);

// Immutable descriptor for any TracingService enumerator.
const TracingServiceDescriptor& describe_tracing_service(TracingService service) noexcept;

// Returns a verified IL projection for the six CoreLib tracing wrappers.
// Callers must gate use behind allow_lifetime && allow_tracing.
std::optional<TracingWrapperProof> prove_tracing_wrapper(types::InstantiationTable& table,
                                                         types::MethodId caller);

// Pure-const re-verification of any planned ManagedSite carrying a
// TracingService tag (0x80000201u..0x80000218u). Enforces authenticated
// CoreLib MVID, caller/offset allowlists, exact wrapper bytes, non-virtual
// target assertion !(flags & 0x0040u) on 0x80000214u..0x80000216u, exact
// ManagedBinding cleanliness, writes_last_argument exactness, ValueTypes, and
// complete GC site.roots. Call ONLY when allow_lifetime && allow_tracing.
bool valid_tracing_service_site(const types::InstantiationTable& table,
                                types::MethodId caller,
                                const ir::ManagedSite& site);

// True iff `type` is an authenticated CoreLib PlatformEventTracing base class
// permitted in the finalizable hierarchy when allow_tracing == true.
bool is_tracing_finalizable_base(const types::BindingScope& scope,
                                 types::Definition type);

// Verify closed layouts and finalizer slots for all CoreLib 10.0.14 tracing
// types (EventSource, ArrayPoolEventSource, EventProvider,
// OverrideEventProvider, EtwEventProvider, EventPipeEventProvider,
// EventProviderImpl, WeakReference<EventProvider>, and System.Guid).
TracingLayouts verify_tracing_layouts(types::InstantiationTable& table,
                                      types::LayoutTable& layouts);

// Exact CoreLib 10.0.14 EventSource::GenerateGuidFromName (0x06009b34)
// computation: SHA-1 over CoreLib I_00245B58 namespace bytes
// (482C2DB2-C390-47C8-87F8-1A15BFC130FB) || UTF-16BE(ToUpperInvariant(name)),
// setting version-5 nibble digest[7] = (digest[7] & 0x0fu) | 0x50u and
// returning the first 16 bytes in System.Guid binary layout.
std::array<std::uint8_t, 16> event_source_guid_from_name(const char16_t* chars,
                                                         std::size_t length) noexcept;

// Encode authentic TraceLogging provider metadata matching CoreLib 10.0.14
// Statics::MetadataForString: uint16_le(total_size) + UTF-8(name) + '\0'.
// Returns false if name is invalid (unpaired surrogate) or exceeds max_bytes / 65535.
bool build_provider_metadata(const char16_t* name, std::size_t name_len,
                             std::vector<std::uint8_t>& out,
                             std::size_t max_bytes = 65535u);

// Implicit EventId and EventLevel for ArrayPoolEventSource::Buffer{Rented,
// Allocated,Dropped} (0x060039e0/0x060039e1/0x060039e5); returns 0 otherwise.
std::uint32_t array_pool_implicit_event_id(std::uint32_t method_token) noexcept;
std::uint8_t array_pool_implicit_level(std::uint32_t method_token) noexcept;

}  // namespace novaclr::bcl::net10

#endif
