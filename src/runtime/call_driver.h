#ifndef NOVACLR_RUNTIME_CALL_DRIVER_H
#define NOVACLR_RUNTIME_CALL_DRIVER_H

#include "interp/slot_code.h"
#include "prepare/dispatch_plan.h"
#include "vm/exception_driver.h"

#include <cstdint>
#include <memory>
#include <vector>

#define NOVACLR_HAS_PLATFORM_SYNC 1

namespace novaclr::interp {
struct Execution;
}

namespace novaclr::prepare {
struct CallPlan;
}

namespace novaclr::vm {
class StaticState;
class CallStack;
class ManagedHeap;
class ManagedValues;
}

namespace novaclr::types {
class InstantiationTable;
class LayoutTable;
}

namespace novaclr::runtime {

struct HostCall;
struct ManagedStop;
class TracingRuntime;

// Explicit opt-in internal lifetime tags for compile_lifetime /
// compile_constructor / compile_finalizer. Ordinary compile_calls and public
// host paths always reject these values (ADR-0032 / DESIGN-036).
enum class LifetimeOp : std::uint32_t {
    None = 0,
    WaitForPendingFinalizers = 0x80000001u,
    SuppressFinalize = 0x80000002u,
    ReRegisterForFinalize = 0x80000003u,
};

// Internal opt-in execution contract for deferred finalization. Attached only
// explicitly on ManagedServices; null preserves strict default refusal.
class FinalizerRuntime {
public:
    virtual ~FinalizerRuntime() = default;
    // Returns the approved closed finalizer MethodId for type, or zero if
    // ordinary or unapproved. Never authorizes framework platform finalizers.
    virtual types::MethodId approved_finalizer(types::TypeId type) const noexcept = 0;
    virtual void suppress_finalize(gc::ObjectRef object) = 0;
    virtual void reregister_finalize(gc::ObjectRef object) = 0;
    virtual gc::CollectionStats collect(const ManagedStop& stop) = 0;
    // Updates debit_out with worker steps consumed before returning or throwing.
    // Self-wait inside a finalizer callback leaves debit_out at zero without draining.
    virtual void wait_for_pending_finalizers(const ManagedStop& stop,
                                             std::uint64_t caller_remaining,
                                             bool self_wait,
                                             std::uint64_t& debit_out) = 0;
    virtual void check_active_finalizer(const gc::FinalizerWork& work) const = 0;
    // True only when this finalizer runtime shares a unified ExecutionGate
    // with CooperativeDriver (never true for standalone FinalizerExecutor).
    virtual bool supports_cooperative_stop() const noexcept { return false; }
};

struct ManagedServices {
    types::InstantiationTable& types;
    types::LayoutTable& layouts;
    vm::ManagedHeap& heap;
    bool collect_at_stops = false;  // Diagnostic stress mode, never a service replacement.
    FinalizerRuntime* finalizers = nullptr;  // Explicit opt-in internal executor; null keeps default refusal.
    TracingRuntime* tracing = nullptr;  // Explicit opt-in Phase C2 tracing runtime; null keeps default/C1 refusal.
};

struct ManagedStop {
    const vm::CallStack& stack;
    const vm::ManagedValues& values;
    const vm::ExceptionDriver& exceptions;
    std::uint32_t method;
    std::uint32_t pc;
    std::uint32_t il_offset;
    gc::ObjectRef temporary;  // E.g. inner exception between pop and wrapper allocation.
};

struct CallLimits {
    std::uint32_t max_depth = 1024;
    std::uint32_t max_slots = 65536;  // Across all active frames.
    // Borrowed for scalar-only polling. Managed enumeration also requires
    // the typed side storage and all active exception records.
    void (*attach_stack)(void*, const vm::CallStack*) noexcept = nullptr;
    void* stack_context = nullptr;
    std::uint32_t max_localloc_bytes = 1u << 20; // Shared by all live logical frames.
    // Only after applying the exact site map. Non-null collection requests
    // include every registered producer and continuation in the same trace.
    void (*managed_stop)(void*, const ManagedStop&, gc::CollectionStats*) = nullptr;
    // Borrowed only for the duration of invoke_finalizer. The executor retains
    // exclusive ownership of the matching completion receipt.
    const gc::FinalizerWork* finalizer_work = nullptr;
};

struct CallStatus {
    bool faulted = false;
    bool wrote_statics = false;
    bool started_initializer = false;
    bool wrote_heap = false;
    std::uint32_t peak_depth = 0;
    std::uint32_t peak_slots = 0;
    std::uint64_t managed_sites = 0;
    std::uint64_t collection_calls = 0;
    std::uint64_t stress_collections = 0;
    std::uint64_t last_roots = 0;
    std::uint64_t last_marked = 0;
    std::uint64_t last_freed = 0;
    std::uint64_t filters = 0;
    std::uint64_t cleanups = 0;
    std::uint64_t handlers = 0;
    std::uint64_t interpreted_entries = 0;
    std::uint64_t compiled_entries = 0;
    std::uint64_t pressure_collections = 0;
    std::uint64_t pressure_freed = 0;
    std::uint64_t incremental_fallbacks = 0;
    std::uint64_t gc_polls = 0;
    std::uint64_t local_allocations = 0;
    std::uint32_t peak_localloc_bytes = 0;
    bool fail_fast = false;
    std::uint64_t tail_calls = 0;
    std::uint64_t jumps = 0;
    std::uint64_t breaks = 0;
    bool called_host = false;
};

// A selected body is pinned through every suspended continuation. It yields
// already charged VM operations and never switches backend mid-invocation.
class CompiledBody {
public:
    virtual ~CompiledBody() = default;
    virtual interp::SlotInstruction resume(const interp::SlotCode& code, std::uint64_t* slots,
        std::uint32_t& pc, interp::Execution& execution) const = 0;
    virtual std::uint64_t retained_bytes() const noexcept = 0;
};

// A fixed direct-call closure. The sealed scope and its static state must
// outlive this program. No IR or pointers to plan storage are retained.
class CallProgram {
public:
    enum class Purpose { Ordinary, Constructor, Finalizer };
    Purpose purpose() const noexcept { return purpose_; }
    struct Method {
        std::uint32_t id;
        std::uint32_t owner;
        std::uint32_t image;  // Defining image, not necessarily the entry image.
        std::uint32_t token;
        interp::SlotCode code;
        vm::ExceptionPlan exceptions;
        std::shared_ptr<const CompiledBody> compiled;
        bool returns_read_only_span = false;
        bool returns_read_only_address = false;
        bool initialize_receiver = false;
    };

    const Method& entry() const;
    const Method& method(std::uint32_t id) const;
    std::uint32_t field_owner(std::uint32_t id) const;
    bool allows_explicit_initializer(std::uint32_t type) const noexcept;
    bool belongs_to(const vm::StaticState& state) const noexcept { return state_ == &state; }
    bool needs_managed() const noexcept { return managed_; }
    std::uint32_t host_result() const noexcept { return host_result_; }
    bool needs_callback() const noexcept { return needs_callback_; }
    bool needs_finalizers() const noexcept { return needs_finalizers_; }
    bool needs_tracing() const noexcept { return needs_tracing_; }
    bool needs_resources() const noexcept { return needs_resources_; }
    bool needs_platform_sync() const noexcept { return needs_platform_sync_; }
    bool has_compiled() const noexcept { return has_compiled_; }
    std::uint32_t max_frame_slots() const noexcept { return max_frame_slots_; }
    bool matches(const types::InstantiationTable& table) const noexcept {
        return !instances_ || instances_ == &table;
    }
    const prepare::DispatchPlan& dispatch() const noexcept { return dispatch_; }

private:
    struct Field {
        std::uint32_t id;
        std::uint32_t owner;
    };

    CallProgram(std::uint32_t id, vm::StaticState& state) : entry_(id), state_(&state) {}

    static CallProgram compile(const prepare::CallPlan& plan, vm::StaticState& state,
                               Purpose purpose, bool allow_lifetime, bool allow_tracing = false,
                               bool allow_resources = false, bool allow_platform_sync = false);

    Purpose purpose_ = Purpose::Ordinary;
    std::uint32_t entry_;
    std::uint32_t max_frame_slots_ = 0;
    vm::StaticState* state_;
    const types::InstantiationTable* instances_ = nullptr;
    bool managed_ = false;
    bool needs_callback_ = false;
    bool needs_finalizers_ = false;
    bool needs_tracing_ = false;
    bool needs_resources_ = false;
    bool needs_platform_sync_ = false;
    bool has_compiled_ = false;
    std::uint32_t host_result_ = 0;  // Zero preserves the scalar-only entry contract.
    prepare::DispatchPlan dispatch_;
    std::vector<Method> methods_;
    std::vector<Field> fields_;
    std::vector<std::uint32_t> explicit_initializers_;
    friend CallProgram compile_calls(const prepare::CallPlan&, vm::StaticState&);
    friend CallProgram compile_lifetime(const prepare::CallPlan&, vm::StaticState&, bool, bool, bool);
    friend CallProgram compile_constructor(const prepare::CallPlan&, vm::StaticState&);
    friend CallProgram compile_finalizer(const prepare::CallPlan&, vm::StaticState&, bool, bool, bool);
    friend class MixedBuilder;
    friend std::uint64_t retained_bytes(const CallProgram&) noexcept;
};

// Encode all checked methods before registering their static declarations.
// Preparation never runs managed code or resets initialized storage.
CallProgram compile_calls(const prepare::CallPlan& plan, vm::StaticState& state);
// Opt-in compilation for R9 profiled lifetime/tracing/resource/platform-sync
// hosts and internal tests. Default R0..R8 seal/seal_static paths never use these.
CallProgram compile_lifetime(const prepare::CallPlan& plan, vm::StaticState& state,
                             bool allow_tracing = false, bool allow_resources = false,
                             bool allow_platform_sync = false);
CallProgram compile_constructor(const prepare::CallPlan& plan, vm::StaticState& state);
CallProgram compile_finalizer(const prepare::CallPlan& plan, vm::StaticState& state,
                              bool allow_tracing = false, bool allow_resources = false,
                              bool allow_platform_sync = false);
std::uint64_t retained_bytes(const CallProgram& program) noexcept;

// One fresh ledger per host invocation, shared by direct calls and initializers.
// A failed invocation never returns a scalar. On fault the scope must be closed.
std::int32_t invoke_calls(const CallProgram& program, vm::StaticState& state,
                          const std::int32_t* args, std::uint32_t count,
                          interp::Execution& execution, CallLimits limits = {},
                          CallStatus* status = nullptr, ManagedServices* services = nullptr);

// Internal opt-in lifecycle invocations. Requires ManagedServices::finalizers.
void invoke_constructor(const CallProgram& program, vm::StaticState& state, gc::ObjectRef receiver,
                        interp::Execution& execution, CallLimits limits = {},
                        CallStatus* status = nullptr, ManagedServices* services = nullptr);
void invoke_finalizer(const CallProgram& program, vm::StaticState& state, gc::ObjectRef receiver,
                      interp::Execution& execution, CallLimits limits = {},
                      CallStatus* status = nullptr, ManagedServices* services = nullptr);

// Root ownership is handed to the caller synchronously. No stop may
// intervene before the catalog publishes the result or exception handle.
void invoke_values(const CallProgram& program, vm::StaticState& state, HostCall& call,
                   interp::Execution& execution, CallLimits limits,
                   CallStatus* status, ManagedServices* services);

}  // namespace novaclr::runtime

#endif
