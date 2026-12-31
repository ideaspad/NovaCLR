#ifndef NOVACLR_RUNTIME_LIFECYCLE_H
#define NOVACLR_RUNTIME_LIFECYCLE_H

#include "base/kernel.h"

#include <cstdint>
#include <memory>

namespace novaclr::runtime {

enum class SlotStatus { Ok, Invalid, Stale, Busy, NotOwner, Exhausted };

enum class Action {
    Load, Seal, SealProfile, Resolve, Invoke, LoadFramework, StartTimer, CancelTimer, AdvanceTimer, RequestClose,
    ResolveValues, InvokeValues, ReleaseRef
};
enum class Phase { Request, Prepare, Execute };
enum class AsyncEvent : std::uint32_t { Pending, Completed, Canceled, Released, Closed, Failed };

// Internal mirrors of R9 profile and tracing constants (checked against
// <novaclr/api.h> in src/host/api.cpp so runtime headers never include api.h).
inline constexpr std::uint32_t profile_cap_runtime_lifetime = 1u;
inline constexpr std::uint32_t profile_cap_platform_event_tracing = 2u;
inline constexpr std::uint32_t profile_known_caps =
    profile_cap_runtime_lifetime | profile_cap_platform_event_tracing;

inline constexpr std::uint32_t default_max_tickets_per_wait = 64u;
inline constexpr std::uint32_t limit_max_tickets_per_wait = 65536u;
inline constexpr std::uint64_t default_max_worker_steps = 1000000ull;
inline constexpr std::uint64_t limit_max_worker_steps = 100000000ull;
inline constexpr std::uint32_t default_max_resources = 64u;
inline constexpr std::uint32_t limit_max_resources = 1024u;
inline constexpr std::uint32_t default_max_transfer_bytes = 4096u;
inline constexpr std::uint32_t limit_max_transfer_bytes = 65536u;

inline constexpr std::uint32_t trace_provider_etw = 1u;
inline constexpr std::uint32_t trace_provider_eventpipe = 2u;
inline constexpr std::uint32_t trace_provider_mask_all =
    trace_provider_etw | trace_provider_eventpipe;

inline constexpr std::uint32_t trace_quiescence_local = 0u;
inline constexpr std::uint32_t trace_quiescence_external = 1u;

inline constexpr std::uint32_t trace_release_explicit = 0u;
inline constexpr std::uint32_t trace_release_early_init = 1u;
inline constexpr std::uint32_t trace_release_finalized = 2u;
inline constexpr std::uint32_t trace_release_domain_close = 3u;
inline constexpr std::uint32_t trace_release_domain_fault = 4u;

inline constexpr std::uint32_t trace_outcome_completed = 0u;
inline constexpr std::uint32_t trace_outcome_unknown = 1u;
inline constexpr std::uint32_t trace_outcome_failed = 2u;

inline constexpr std::uint32_t trace_info_set_traits = 2u;
inline constexpr std::uint32_t trace_event_max_args = 8u;

inline constexpr std::uint32_t trace_arg_none = 0u;
inline constexpr std::uint32_t trace_arg_i32 = 1u;
inline constexpr std::uint32_t trace_arg_i64 = 2u;
inline constexpr std::uint32_t trace_arg_utf8 = 3u;

inline constexpr std::int32_t host_status_ok = 0;
inline constexpr std::int32_t host_status_bad_argument = 2;
inline constexpr std::int32_t host_status_stale_handle = 3;
inline constexpr std::int32_t host_status_wrong_state = 4;
inline constexpr std::int32_t host_status_callback_failed = 13;

struct ProfileConfig {
    std::uint32_t capabilities = 0;
    std::uint32_t max_tickets_per_wait = 0;
    std::uint64_t max_worker_steps = 0;
    std::uint32_t max_resources = 0;
};

struct TraceEventView {
    std::uint32_t event_id = 0;
    std::uint32_t level = 0;
    std::uint64_t keywords = 0;
    std::uint32_t arg_count = 0;
    std::uint32_t reserved = 0;
    std::uint64_t scalar_args[8]{};
    std::uint8_t arg_kinds[8]{};
};

// Pure-native callback sink implemented by TracingSession. Safe from arbitrary
// OS tracing threads; must never touch ExecutionGate, ManagedHeap, StaticState
// or host diagnostic thread-locals.
struct TracingGateSink {
    virtual ~TracingGateSink() = default;
    virtual std::int32_t try_enter_callback(std::uint64_t registration_id,
                                            std::uint64_t* callback_lease) noexcept = 0;
    virtual std::int32_t update_enable_state(std::uint64_t registration_id,
                                             std::uint64_t callback_lease,
                                             std::uint32_t enabled, std::uint32_t level,
                                             std::uint64_t match_any_keyword,
                                             std::uint64_t match_all_keyword) noexcept = 0;
    virtual void exit_callback(std::uint64_t registration_id,
                               std::uint64_t callback_lease) noexcept = 0;
    virtual std::int32_t confirm_quiescent(std::uint64_t registration_id) noexcept = 0;
};

// Domain-owned bridge wrapping the host's NCR_TracingProvider and the
// runtime's NCR_TracingHostGate without exposing <novaclr/api.h> inside src/runtime/.
struct TracingHostBridge {
    virtual ~TracingHostBridge() = default;
    virtual void bind_gate(TracingGateSink* sink) noexcept = 0;
    virtual std::int32_t register_source(std::uint32_t provider_kind,
                                         const std::uint8_t* guid,
                                         const std::uint8_t* name,
                                         std::uint32_t name_size,
                                         std::uint64_t registration_id,
                                         std::uint64_t* native_handle) noexcept = 0;
    virtual bool has_set_metadata() const noexcept = 0;
    virtual std::int32_t set_metadata(std::uint64_t native_handle,
                                      std::uint32_t info_class,
                                      const std::uint8_t* data,
                                      std::uint32_t data_size) noexcept = 0;
    virtual void revoke_source(std::uint64_t native_handle,
                               std::uint32_t release_reason) noexcept = 0;
    virtual bool has_poll_quiescent() const noexcept = 0;
    virtual std::int32_t poll_quiescent(std::uint64_t native_handle,
                                        std::uint32_t* quiescent) noexcept = 0;
    virtual std::int32_t release_source(std::uint64_t native_handle,
                                        std::uint32_t release_reason,
                                        std::uint32_t* outcome) noexcept = 0;
    virtual bool has_write_event() const noexcept = 0;
    virtual std::int32_t write_event(std::uint64_t native_handle,
                                     const TraceEventView& event,
                                     const std::uint8_t* payload,
                                     std::uint32_t payload_size) noexcept = 0;
};

struct TracingProviderConfig {
    bool present = false;
    std::uint32_t quiescence_mode = trace_quiescence_local;
    std::uint32_t max_transfer_bytes = 0;
    std::uint32_t provider_mask = 0;
    const void* opaque_provider = nullptr;
    std::unique_ptr<TracingHostBridge> (*create_bridge)(const void*) = nullptr;
};

struct ValueBits {
    std::uint32_t kind;
    std::uint32_t reserved;
    std::uint64_t bits;
};

struct ValueRequest {
    std::uint64_t callback_image = 0;
    std::uint32_t callback_token = 0;
    bool (*callback)(void*, std::int32_t, std::int32_t*) = nullptr;
    void* user = nullptr;
    bool want_exception = false;
    std::uint64_t exception = 0;
    ValueBits result{};
};

// A request is private to one call. The host commits outputs only after
// perform() returns. No caller's string, arguments or output buffers escape.
struct Operation {
    Action action;
    std::uint64_t context;
    std::uint64_t image = 0;
    std::uint64_t method = 0;
    Bytes input{};
    Bytes name{};
    Bytes signature{};
    const std::int32_t* args = nullptr;
    std::uint32_t count = 0;
    std::int32_t result = 0;
    std::uint32_t token = 0;
    Phase phase = Phase::Request;
    bool admitted = false;
    bool faulted = false;
    bool wrote = false;
    std::uint32_t package_id = 0;  // Nonzero only for explicit seal_static.
    ProfileConfig profile{};
    TracingProviderConfig tracing{};
    std::uint64_t request = 0;
    std::uint32_t delay_ms = 0;
    std::int32_t value = 0;
    AsyncEvent event = AsyncEvent::Pending;
    std::uint32_t live = 0;
    std::uint32_t producers = 0;
    std::uint32_t ready = 0;
    std::uint64_t steps = 0;
    Error event_error = Error::InternalError;
    std::uint32_t report_capacity = 0;
    std::uint64_t fault_request = 0;
    Error fault_error = Error::InternalError;
    std::uint32_t fault_il = unknown_offset;
    bool has_fault = false;
    bool need_space = false;
    ValueRequest* values = nullptr;
    std::uint64_t reference = 0;
};

void perform(Operation& operation);

// Callers receive an opaque value only after the owner has been registered.
SlotStatus create_context(std::uint64_t& result);
SlotStatus close_context(std::uint64_t handle);

}  // namespace novaclr::runtime

#endif
