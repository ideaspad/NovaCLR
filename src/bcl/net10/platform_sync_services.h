#ifndef NOVACLR_BCL_NET10_PLATFORM_SYNC_SERVICES_H
#define NOVACLR_BCL_NET10_PLATFORM_SYNC_SERVICES_H

#include "bcl/net10/lifetime_services.h"
#include "ir/checked.h"
#include "types/instantiation.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace novaclr::types {
class LayoutTable;
}

namespace novaclr::vm {
class ManagedHeap;
class ManagedValues;
}

namespace novaclr::bcl::net10 {

// High-bit namespace reserved for opt-in Win-x64 R9 deterministic platform,
// non-blocking synchronization, and zero-leakage empty environment services
// (ADR-0035 / DESIGN-037). Carries lifetime_service_flag (0x80000000u) while
// remaining strictly disjoint from ordinary Service::* (< 0x80000000u),
// legacy LifetimeOp (0x80000001u..03u), LifetimeService (0x80000101u..1bu),
// TracingService (0x80000201u..18u), and ResourceService (0x80000301u..0cu).
// Default R0..R8 hosts, R6 static AOT (Option B-1), and Wasm32 reject every
// tag in this range.
inline constexpr std::uint32_t platform_sync_service_tag_base = 0x80000400u;

enum class PlatformSyncService : std::uint32_t {
    None = 0,
    // Pillar 1: Deterministic single-owner processor topology, logical thread
    // identity, and domain-only heap memory statistics (ADR-0035 §2).
    ProcessorNumberEx = 1,          // 0x80000401u: Interop+Kernel32::GetCurrentProcessorNumberEx (0x060000de)
    ProcessorSpeedCheck = 2,        // 0x80000402u: ProcessorIdCache::ProcessorNumberSpeedCheck (0x0600417d)
    ProcessorCount = 3,             // 0x80000403u: Environment::GetProcessorCount (0x06000553)
    CurrentManagedThreadId = 4,     // 0x80000404u: Environment::get_CurrentManagedThreadId (0x06000548)
    GcGetMemoryInfo = 5,            // 0x80000405u: GC::GetMemoryInfo (0x060005c6)
    // Pillar 2: Non-blocking System.Threading.Lock slow path & fail-closed
    // contention boundary (ADR-0035 §3).
    FailContendedLockWait = 6,      // 0x80000406u: Lock::TryEnterSlow (0x0600402e) & SignalWaiterIfNecessary (0x06004033)
    // Pillar 3: Zero-leakage read-only empty environment (ADR-0035 §4).
    EmptyEnvironmentVariable = 7,   // 0x80000407u: GetEnvironmentVariableCore (0x0600058a) & _NoArrayPool (0x0600058b)
    // Caller-pinned cold exception-throw guards inside Pillars 1-3 CoreLib
    // methods (ADR-0034 0x8000030au..0bu precedent; zero SR.UsingResourceKeys()
    // bypass; raise authentic .NET 10.0.14 managed exceptions without pulling
    // unapproved SR::GetResourceString / ICU / TextInfo pinned locals).
    ThrowLockRecursion = 8,         // 0x80000408u: cold LockRecursionException in 0x0600402e@0x44
    ThrowLockExitUnowned = 9,       // 0x80000409u: cold SynchronizationLockException in 0x0600402a@0x2c & 0x0600402b@0x0f
    ThrowIfNullPlatformArg = 10,    // 0x8000040au: cold ArgumentNullException guard in 0x06000559@0x06
    ThrowArrayPoolNull = 11,        // 0x8000040bu: cold ArgumentNullException in 0x06003a17@0x04
    ThrowArrayPoolNotFromPool = 12, // 0x8000040cu: cold ArgumentException in 0x06003a17@0x42
    ThrowIfNegativeInt32 = 13,      // 0x8000040du: cold ArgumentOutOfRangeException guard in 0x06003a16@0xc0
    ThrowIfLessThanInt32 = 14,      // 0x8000040eu: cold ArgumentOutOfRangeException guard in 0x06004026@0x07
    ThrowIfLessThanInt64 = 15,      // 0x8000040fu: cold ArgumentOutOfRangeException guard in 0x06003f19@0x10
    ThrowIfGreaterThanInt64 = 16,   // 0x80000410u: cold ArgumentOutOfRangeException guard in 0x06003f19@0x21
    ThrowGcKindOutOfRange = 17,     // 0x80000411u: cold ArgumentOutOfRangeException in 0x060005c8@0x0d
    ClearArrayPoolBuffer = 18,      // 0x80000412u: Array.Clear in SharedArrayPool<T>::Return 0x06003a17@0x32 & Trim 0x06003a18@0x80
    ThrowMathMinMaxUInt32 = 19,     // 0x80000413u: cold ArgumentException in Math::Clamp(uint,uint,uint) 0x0600065c@0x06
    ThrowDestinationTooShort = 20,  // 0x80000414u: cold ArgumentException in String/ReadOnlySpan/Span::CopyTo @0x29
    ThrowNeedSingleChar = 21,       // 0x80000415u: cold FormatException in Convert::ToChar(string,IFormatProvider) 0x06000f20@0x14
    ThrowArgumentOutOfRangeArg = 22,// 0x80000416u: cold ArgumentOutOfRangeException in MemoryExtensions::AsSpan 0x06001951@0x0b,0x2a
    ThrowArgumentResource = 23,     // 0x80000417u: cold ArgumentException in Monitor::Enter 0x06003e36@0x04 & CWT::Add 0x06008231@0x34
    ThrowInvalidOperation = 24,     // 0x80000418u: cold InvalidOperationException in CWT Enumerator::get_Current & Container::VerifyIntegrity
    ThrowOverflow = 25,             // 0x80000419u: cold OverflowException in Decimal::ToInt32 0x060003c8@0x37 & Convert::Throw*Overflow 0x06000ef8..0f00
    ThrowIndexOutOfRange = 26,      // 0x8000041au: cold IndexOutOfRangeException in ThrowHelper::ThrowIndexOutOfRangeException 0x06002449
    FailCustomFormatter = 27        // 0x8000041bu: fail-closed DefaultInterpolatedStringHandler::AppendCustomFormatter<T> 0x060082c7
};

constexpr std::uint32_t platform_sync_service_tag(PlatformSyncService service) noexcept {
    const auto raw = static_cast<std::uint32_t>(service);
    if (raw == 0u || raw > static_cast<std::uint32_t>(PlatformSyncService::FailCustomFormatter)) {
        return 0u;
    }
    return platform_sync_service_tag_base | raw;
}

constexpr PlatformSyncService platform_sync_service_from_tag(std::uint32_t tag) noexcept {
    if ((tag & ~0xffu) != platform_sync_service_tag_base) {
        return PlatformSyncService::None;
    }
    const auto raw = tag & 0xffu;
    if (raw == 0u || raw > static_cast<std::uint32_t>(PlatformSyncService::FailCustomFormatter)) {
        return PlatformSyncService::None;
    }
    return static_cast<PlatformSyncService>(raw);
}

constexpr bool is_platform_sync_service_tag(std::uint32_t tag) noexcept {
    return platform_sync_service_from_tag(tag) != PlatformSyncService::None;
}

struct PlatformSyncServiceDescriptor {
    PlatformSyncService service = PlatformSyncService::None;
    bool caller_restricted = true;
    bool wrapper_projected = true;
    bool null_result = false;
    // Always false: default R0..R8 hosts, R6 static AOT, and Wasm32 refuse.
    bool default_authorized = false;
};

struct PlatformSyncWrapperBinding {
    ir::ManagedOp op = ir::ManagedOp::Call;
    std::uint32_t offset = UINT32_MAX;
    std::uint32_t token = 0;
    ir::ManagedBinding binding{};
};

// Verified IL projection for pinned CoreLib 10.0.14 platform, synchronization,
// and empty-environment wrappers. Eliminates pinned P/Invoke locals,
// Stopwatch speed-check loops, ThreadBlockingInfo raw pointers, WaitHandle
// waits, Kernel32 environment reads, and cold SR::GetResourceString throw
// chains without exposing native addresses or altering SR.UsingResourceKeys().
struct PlatformSyncWrapperProof {
    std::vector<std::uint8_t> code;
    std::vector<PlatformSyncWrapperBinding> bindings;
    std::vector<types::TypeId> locals;
    bool replace_locals = false;
    bool strip_regions = false;
    std::uint32_t min_max_stack = 0;

    Bytes il() const noexcept {
        return {code.data(), static_cast<std::uint32_t>(code.size())};
    }

    std::optional<ir::ManagedBinding> binding(ir::ManagedOp op, std::uint32_t token,
                                              std::uint32_t offset) const;
};

// Closed CoreLib 10.0.14 layouts and field offsets verified against the
// authenticated implementation image for Pillars 1-3.
struct PlatformSyncLayouts {
    types::TypeId processor_number = 0;
    types::TypeId gc_memory_info_data = 0;
    types::TypeId string_type = 0;
    types::TypeId int32_type = 0;
    types::TypeId int64_type = 0;

    types::TypeId null_reference_ex = 0;
    types::TypeId argument_ex = 0;
    types::TypeId argument_null_ex = 0;
    types::TypeId argument_out_of_range_ex = 0;
    types::TypeId lock_recursion_ex = 0;
    types::TypeId synchronization_lock_ex = 0;
    types::TypeId format_ex = 0;
    types::TypeId invalid_operation_ex = 0;
    types::TypeId overflow_ex = 0;
    types::TypeId index_out_of_range_ex = 0;

    std::uint32_t ref_bytes = 0;

    std::uint32_t proc_num_size = 0;
    std::uint32_t proc_group_off = 0;
    std::uint32_t proc_number_off = 0;
    std::uint32_t proc_reserved_off = 0;

    std::uint32_t gc_high_threshold = 0;
    std::uint32_t gc_total_available = 0;
    std::uint32_t gc_memory_load = 0;
    std::uint32_t gc_heap_size = 0;
    std::uint32_t gc_fragmented = 0;
    std::uint32_t gc_total_committed = 0;
    std::uint32_t gc_promoted = 0;
    std::uint32_t gc_pinned_count = 0;
    std::uint32_t gc_finalization_pending = 0;
    std::uint32_t gc_index = 0;
    std::uint32_t gc_generation = 0;
    std::uint32_t gc_pause_pct = 0;
    std::uint32_t gc_compacted = 0;
    std::uint32_t gc_concurrent = 0;
    std::uint32_t gc_gen_info[5] = {};
    std::uint32_t gc_gen_info_size = 0;
    std::uint32_t gc_pause_duration[2] = {};
    std::uint32_t gc_pause_duration_size = 0;

    std::uint32_t ex_hresult = 0;
    std::uint32_t ex_xcode = 0;
    std::uint32_t ex_message = 0;
    std::uint32_t arg_ex_param_name = 0;
    std::uint32_t arg_oor_actual_value = 0;
};

// Execution context passed from call_driver.cpp into
// execute_platform_sync_service when running an authenticated Win-x64 R9
// platform/sync service site.
struct PlatformSyncCallContext {
    struct AllocItem {
        types::TypeId type = 0;
        std::uint32_t length = 0;
    };

    const ir::ManagedSite& site;
    vm::ManagedValues& values;
    vm::ManagedHeap& heap;
    types::LayoutTable& layouts;
    std::uint32_t logical_thread_id = 1;  // 1 = domain owner thread, 2 = FinalizerExecutor thread
    void (*before_alloc)(void* ctx, types::TypeId type, std::uint32_t length) = nullptr;
    void* alloc_ctx = nullptr;
    void (*before_alloc_batch)(void* ctx, const AllocItem* items, std::size_t count) = nullptr;
    void (*charge_steps)(void* ctx, std::uint64_t steps) = nullptr;
    void* steps_ctx = nullptr;
    bool wrote_heap = false;
    std::uintptr_t thrown_address = 0;
    std::uint64_t thrown_generation = 0;
};

// Immutable descriptor for any PlatformSyncService enumerator.
const PlatformSyncServiceDescriptor& describe_platform_sync_service(
    PlatformSyncService service) noexcept;

// True iff def is authenticated CoreLib 10.0.14 Environment::GetEnvironmentVariableCore
// (0x0600058a) or GetEnvironmentVariableCore_NoArrayPool (0x0600058b) with exact
// metadata, locals, and IL bytes. Callers must gate use behind R9 allow_platform_sync.
bool is_empty_environment_variable_method(const types::BindingScope& scope,
                                          types::Definition def);

// If target is authenticated CoreLib 10.0.14 Interop+Kernel32::GetCurrentProcessorNumberEx
// (0x060000de), returns the closed PROCESSOR_NUMBER referent TypeId for write analysis
// so callers passing `out PROCESSOR_NUMBER` do not need to parse its pinned local.
std::optional<types::TypeId> platform_sync_out_referent(const types::InstantiationTable& table,
                                                        types::MethodId target);

// Classify direct (non-projected-body) PlatformSyncService calls at a verified
// CoreLib or user call site. Call ONLY when allow_lifetime && allow_platform_sync.
PlatformSyncService classify_platform_sync_service_at(const types::BindingScope& scope,
                                                      types::Definition caller,
                                                      types::Definition target);

// Returns a verified IL projection for the pinned CoreLib 10.0.14 platform,
// Lock, ArrayPool, and environment wrappers. Call ONLY when
// allow_lifetime && allow_platform_sync.
std::optional<PlatformSyncWrapperProof> prove_platform_sync_wrapper(
    types::InstantiationTable& table, types::MethodId caller);

// Pure-const re-verification of any planned ManagedSite carrying a
// PlatformSyncService tag (0x80000401u..0x8000041bu, 27 tags). Enforces
// authenticated CoreLib MVID, exact caller/target/offset allowlists, exact raw
// CoreLib IL, locals and EH bytes, clean ManagedBinding flags, exact ValueTypes,
// and complete GC site.roots. Call ONLY when allow_lifetime && allow_platform_sync.
bool valid_platform_sync_service_site(const types::InstantiationTable& table,
                                      types::MethodId caller,
                                      const ir::ManagedSite& site);

// Re-verify the checked IR body of any planned method carrying a projected
// PlatformSyncService wrapper (0x80000401u..0x8000041bu) during compile_lifetime
// so tampered CallPlan instructions/sites cannot strip side effects (such as
// ProcessorNumberSpeedCheck's StoreStatic) or inject rogue allocations.
void validate_platform_sync_wrapper(const types::InstantiationTable& table,
                                    types::MethodId caller,
                                    const ir::CheckedMethod& checked);

// All concrete managed exception types that a PlatformSyncService call site
// can allocate and raise at runtime, used by managed_plan.cpp and
// DispatchClosure::observe to prepare layouts and virtual dispatch receivers.
std::vector<types::TypeId> platform_sync_service_exception_types(
    types::InstantiationTable& table, std::uint32_t service_tag);

// Verify closed layouts and field offsets for PROCESSOR_NUMBER,
// GCMemoryInfoData, and the CoreLib exception types used by R9 platform/sync
// services.
PlatformSyncLayouts verify_platform_sync_layouts(types::InstantiationTable& table,
                                                 types::LayoutTable& layouts);

// Execute one pre-verified PlatformSyncService site (0x80000401u..0x8000041bu).
// Callers must enforce allow_platform_sync && needs_platform_sync && R9 gate.
void execute_platform_sync_service(PlatformSyncCallContext& call);

}  // namespace novaclr::bcl::net10

#endif
