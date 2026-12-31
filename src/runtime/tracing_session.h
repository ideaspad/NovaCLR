#ifndef NOVACLR_RUNTIME_TRACING_SESSION_H
#define NOVACLR_RUNTIME_TRACING_SESSION_H

#include "base/kernel.h"
#include "gc/precise_heap.h"
#include "runtime/lifecycle.h"
#include "vm/resource_ownership.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <vector>

namespace novaclr::ir {
struct ManagedSite;
}

namespace novaclr::types {
class LayoutTable;
}

namespace novaclr::threading {
class CompletionQueue;
class ExecutionGate;
}

namespace novaclr::vm {
class ManagedHeap;
class ManagedValues;
}

namespace novaclr::runtime {

class FinalizerRuntime;

// Call-site context passed from call_driver.cpp into TracingRuntime when
// dispatching an authenticated PlatformEventTracing service (0x80000201u..16u).
struct TracingCallContext {
    const ir::ManagedSite& site;
    vm::ManagedValues& values;
    vm::ManagedHeap& heap;
    types::LayoutTable& layouts;
    FinalizerRuntime* finalizers = nullptr;
    const gc::FinalizerWork* active_finalizer = nullptr;
    std::uint32_t caller_token = 0;
    std::uint32_t frame_depth = 0;
    bool is_finalizer_program = false;
    bool wrote_heap = false;
    // Non-null when the tracing service raises an authentic managed CLR
    // exception (e.g. ArgumentException / ArgumentNullException) that the
    // caller's managed EH handler (such as EventSource::Initialize IL_0122)
    // must catch and observe.
    gc::ObjectRef thrown_exception{};
};

// Internal opt-in execution contract for controlled PlatformEventTracing
// (ADR-0032 Accepted Option C, Phase C2). Attached on ManagedServices only for
// R9 domains sealed with NCR_CAP_PLATFORM_EVENT_TRACING; null keeps strict
// default refusal across R0..R8 and Phase C1.
class TracingRuntime {
public:
    virtual ~TracingRuntime() = default;
    // Executes one pre-verified TracingService site (0x80000201u..0x80000216u).
    virtual void execute_service(TracingCallContext& call) = 0;
    // Rolls back and pops any uncommitted EventSource::Initialize InitScope at
    // scope.frame_depth >= frame_depth. Must be invoked BEFORE popping frame
    // roots and performs zero heap allocations or collections.
    virtual void unwind_init_scopes(std::uint32_t frame_depth) noexcept = 0;
    // True once any tracing resource or registration state has been created in
    // this domain (checked by R6 B-1 static AOT guards alongside heap lifetime).
    virtual bool has_tracing_state() const noexcept = 0;
};

// Per-domain controlled tracing runtime bridging authenticated CoreLib
// EventSource / EventProvider services into vm::ResourceOwnershipTable and a
// host-supplied TracingHostBridge without exposing <novaclr/api.h> or OS ETW
// calls inside novaclr.lib.
//
// Strict lock hierarchy DAG (zero cycles across owner, finalizer worker, GC
// scanner, timer producer, and foreign OS callback threads):
//   - gate_mutex_ and table_'s internal mutex are STRICTLY DISJOINT leaf locks
//     and are NEVER nested in either direction.
//   - Foreign OS threads (TracingGateSink) never touch ExecutionGate,
//     FinalizerExecutor, ManagedHeap, StaticState, or host diagnostics.
//   - Host TracingHostBridge hooks always execute outside both gate_mutex_ and
//     table_'s internal mutex.
class TracingSession final : public TracingRuntime, public TracingGateSink {
public:
    TracingSession(std::uint64_t domain_id, std::uint32_t max_resources,
                   const TracingProviderConfig& config,
                   std::unique_ptr<TracingHostBridge> bridge,
                   vm::ManagedHeap& heap, types::LayoutTable& layouts,
                   threading::CompletionQueue* completions = nullptr,
                   threading::ExecutionGate* gate = nullptr);
    TracingSession(const TracingSession&) = delete;
    TracingSession& operator=(const TracingSession&) = delete;
    ~TracingSession() noexcept override;

    // TracingRuntime (owner / finalizer worker thread under ExecutionGate).
    void execute_service(TracingCallContext& call) override;
    void unwind_init_scopes(std::uint32_t frame_depth) noexcept override;
    bool has_tracing_state() const noexcept override;

    // TracingGateSink (pure-native; safe from foreign OS callback threads).
    std::int32_t try_enter_callback(std::uint64_t registration_id,
                                    std::uint64_t* callback_lease) noexcept override;
    std::int32_t update_enable_state(std::uint64_t registration_id,
                                     std::uint64_t callback_lease,
                                     std::uint32_t enabled, std::uint32_t level,
                                     std::uint64_t match_any_keyword,
                                     std::uint64_t match_all_keyword) noexcept override;
    void exit_callback(std::uint64_t registration_id,
                       std::uint64_t callback_lease) noexcept override;
    std::int32_t confirm_quiescent(std::uint64_t registration_id) noexcept override;

    // Domain retirement & async external-quiescence polling (owner thread).
    void request_domain_close();
    void poll_pending();
    std::uint32_t pending_external() const;
    bool faulted() const noexcept { return faulted_; }
    const std::optional<Failure>& fault() const noexcept { return fault_; }
    vm::DomainProgress table_progress() const;

private:
    struct ObjectRefHash {
        std::size_t operator()(gc::ObjectRef ref) const noexcept {
            const auto a = static_cast<std::uint64_t>(ref.address);
            const auto g = ref.generation;
            return static_cast<std::size_t>(a ^ (g * 0x9e3779b97f4a7c15ull) ^ (a >> 29));
        }
    };

    struct EnableSnapshot {
        std::uint8_t enabled = 0;
        std::uint8_t level = 0;
        std::uint64_t match_any = 0;
        std::uint64_t match_all = 0;
        std::uint64_t epoch = 0;
    };

    struct NativeRegRecord {
        vm::ResourceToken token{};
        std::uint32_t provider_kind = 0;
        std::uint64_t native_handle = 0;
        EnableSnapshot enable{};
        bool in_register_source = false;
        std::thread::id register_thread{};
    };

    struct ActiveCallbackRecord {
        std::uint64_t reg_id = 0;
        std::thread::id tid{};
        vm::CallbackGuard guard{};
    };

    struct ProviderBinding {
        vm::ResourceOwner owner{};
        gc::WeakHandle owner_weak{};
        std::uint64_t reg_id = 0;
        vm::ResourceToken token{};
        std::uint64_t native_handle = 0;
        std::uint32_t provider_kind = 0;
    };

    struct InitRegEntry {
        std::uint64_t reg_id = 0;
        vm::ResourceToken token{};
        std::uint64_t native_handle = 0;
        std::uint32_t provider_kind = 0;
        gc::ObjectRef provider_obj{};
        gc::ObjectRef impl_obj{};
    };

    struct InitScope {
        gc::ObjectRef event_source{};
        std::uint32_t frame_depth = 0;
        std::thread::id owner_thread{};
        std::vector<InitRegEntry> registrations;
    };

    struct PendingRevocation {
        std::uint64_t reg_id = 0;
        vm::ResourceToken token{};
        std::uint64_t native_handle = 0;
    };

    struct HookResource {
        TracingSession* session = nullptr;
        std::uint64_t reg_id = 0;
        std::uint64_t native_handle = 0;
    };

    struct CachedOffsets {
        bool resolved = false;
        std::uint32_t ref_bytes = 0;

        std::uint32_t es_name = 0;
        std::uint32_t es_id = 0;
        std::uint32_t es_guid = 0;
        std::uint32_t es_disposed = 0;
        std::uint32_t es_enabled = 0;
        std::uint32_t es_level = 0;
        std::uint32_t es_match_any = 0;
        std::uint32_t es_etw_provider = 0;
        std::uint32_t es_eventpipe_provider = 0;
        std::uint32_t es_construction_ex = 0;
        std::uint32_t es_oob_count = 0;
        std::uint32_t es_traits = 0;
        std::uint32_t es_provider_metadata = 0;

        std::uint32_t ep_impl = 0;
        std::uint32_t ep_disposed = 0;

        std::uint32_t impl_any_kw = 0;
        std::uint32_t impl_all_kw = 0;
        std::uint32_t impl_level = 0;
        std::uint32_t impl_enabled = 0;

        std::uint32_t etw_weak_provider = 0;
        std::uint32_t etw_reg_handle = 0;
        std::uint32_t etw_gc_handle = 0;

        std::uint32_t pipe_weak_provider = 0;
        std::uint32_t pipe_prov_handle = 0;
        std::uint32_t pipe_gc_handle = 0;

        std::uint32_t wr_tagged_handle = 0;
        std::uint32_t span_ref_offset = 0;
        std::uint32_t span_len_offset = 0;

        std::uint32_t ex_hresult = 0;
        std::uint32_t ex_xcode = 0;
        std::uint32_t ex_message = 0;
        std::uint32_t arg_ex_type = 0;
        std::uint32_t arg_null_ex_type = 0;
        std::uint32_t byte_array_type = 0;
    };

    static void on_table_revoke(void* resource, void* context, vm::ReleaseReason reason) noexcept;
    static vm::ReleaseOutcome on_table_release(void* resource, void* context,
                                               vm::ReleaseReason reason) noexcept;

    void ensure_offsets();
    void latch_fault(Error code, const char* message, std::uint32_t il_offset = unknown_offset);
    gc::ObjectRef make_managed_exception(std::uint32_t type_id, std::uint32_t hresult,
                                         const char* message);
    void reclaim_swept_owners();
    void retire_native_record(std::uint64_t reg_id) noexcept;
    InitScope* find_current_thread_init_scope() noexcept;
    void rollback_init_scope(InitScope& scope, FinalizerRuntime* finalizers) noexcept;
    void unwind_all_init_scopes() noexcept;
    void queue_pending_revocation(std::uint64_t reg_id, vm::ResourceToken token,
                                  std::uint64_t native_handle);
    void poll_one_pending(std::size_t index);
    bool sync_event_source_enabled(gc::ObjectRef event_source, bool& wrote_heap);
    void emit_to_active_providers(gc::ObjectRef event_source, const TraceEventView& event,
                                  const std::uint8_t* payload, std::uint32_t payload_size,
                                  std::uint32_t il_offset);
    std::uint64_t register_provider_common(TracingCallContext& call, std::uint32_t provider_kind,
                                           gc::ObjectRef impl_obj, const std::uint8_t guid[16],
                                           gc::ObjectRef name_obj, std::uint32_t& win32_err_out);
    void unregister_provider_common(TracingCallContext& call, std::uint64_t reg_id);

    const std::uint64_t domain_id_;
    const std::uint32_t max_resources_;
    const std::uint32_t quiescence_mode_;
    const std::uint32_t max_transfer_bytes_;
    const std::uint32_t provider_mask_;
    const std::uint32_t max_active_callbacks_;

    std::unique_ptr<TracingHostBridge> bridge_;
    // Declared BEFORE table_ so reverse destruction strictly destroys
    // active_callbacks_ -> table_ (~ResourceOwnershipTable drain_domain) ->
    // hook_resources_ -> bridge_ with zero HookResource* UAF (#734 #1).
    std::unordered_map<std::uint64_t, std::unique_ptr<HookResource>> hook_resources_;
    vm::ManagedHeap& heap_;
    types::LayoutTable& layouts_;
    threading::CompletionQueue* completions_ = nullptr;
    threading::ExecutionGate* gate_ = nullptr;
    vm::ResourceOwnershipTable table_;

    // Leaf mutex protecting ONLY pure-native registration & callback-lease maps.
    // Strictly disjoint from table_'s internal mutex (never nested either way).
    mutable std::mutex gate_mutex_;
    std::unordered_map<std::uint64_t, NativeRegRecord> regs_;
    std::unordered_map<std::uint64_t, ActiveCallbackRecord> active_callbacks_;
    std::uint64_t next_reg_id_ = 1;
    std::uint64_t next_lease_id_ = 1;

    // Owner/finalizer-thread-only managed binding & scope state.
    CachedOffsets offsets_{};
    std::uint64_t listeners_lock_handle_ = 0;  // Pre-allocated GcNormal System.Object
    std::uint64_t next_owner_id_ = 1;
    std::uint64_t next_ticket_id_ = 1;
    std::uint32_t next_event_source_id_ = 0;
    bool has_state_ = false;
    bool closing_ = false;
    bool faulted_ = false;
    std::optional<Failure> fault_;

    std::unordered_map<gc::ObjectRef, ProviderBinding, ObjectRefHash> provider_bindings_;
    std::unordered_map<std::uint64_t, gc::ObjectRef> reg_to_provider_;
    std::vector<gc::WeakHandle> event_source_weaks_;
    std::vector<InitScope> init_scopes_;
    std::vector<PendingRevocation> pending_revocations_;
};

}  // namespace novaclr::runtime

#endif
