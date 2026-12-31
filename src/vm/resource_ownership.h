#ifndef NOVACLR_VM_RESOURCE_OWNERSHIP_H
#define NOVACLR_VM_RESOURCE_OWNERSHIP_H

#include "base/kernel.h"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace novaclr::vm {

// Internal off-heap owned-resource lifecycle state machine (DESIGN-024 §6.5,
// DESIGN-036 §6, ADR-0032 Proposed, TEST-080 #4).
//
// Strictly VM-internal: never exposes a public C ABI, never authorizes OS
// tracing/ETW/EventPipe/environment-variable resources, and keeps finalizer
// cleanup strictly opt-in while ADR-0032 remains Proposed.

// Opaque value identity binding a native/external resource to its owner
// (e.g. a managed allocation identity or host root lease) without storing a
// raw heap pointer or encoding an address as a handle.
struct ResourceOwner {
    std::uint64_t owner_id = 0;
    std::uint64_t owner_generation = 0;

    bool is_valid() const noexcept {
        return owner_id != 0 && owner_generation != 0;
    }
};

inline bool operator==(ResourceOwner left, ResourceOwner right) noexcept {
    return left.owner_id == right.owner_id && left.owner_generation == right.owner_generation;
}

inline bool operator!=(ResourceOwner left, ResourceOwner right) noexcept {
    return !(left == right);
}

// Opaque capability token scoped to one domain and monotone generation.
// Reusing a slot always mints a strictly greater generation so stale tokens
// cannot observe or revoke a later occupant.
struct ResourceToken {
    std::uint64_t domain_id = 0;
    std::uint64_t generation = 0;
    std::uint32_t slot = 0;

    bool is_valid() const noexcept {
        return domain_id != 0 && generation != 0;
    }
};

inline bool operator==(ResourceToken left, ResourceToken right) noexcept {
    return left.domain_id == right.domain_id && left.generation == right.generation &&
           left.slot == right.slot;
}

inline bool operator!=(ResourceToken left, ResourceToken right) noexcept {
    return !(left == right);
}

enum class OwnershipKind : std::uint8_t {
    Owned = 0,     // Requires deterministic native release after quiescence and drain.
    Borrowed = 1,  // Lease only; revocation drains uses and retires without destroying resource.
};

enum class QuiescenceMode : std::uint8_t {
    // No external asynchronous producer; revocation immediately seals admission
    // and waits only for in-flight borrows and callbacks to exit.
    LocalOnly = 0,
    // External producer may hold queued events; release requires BOTH
    // confirm_quiescent(token) AND zero in-flight borrows/callbacks.
    RequiresExternalConfirmation = 1,
};

enum class ResourceState : std::uint8_t {
    Free = 0,
    Reserved = 1,
    Active = 2,
    Revoking = 3,
    Drained = 4,
    Releasing = 5,
    Released = 6,
};

enum class ReleaseReason : std::uint8_t {
    ExplicitClose = 0,
    EarlyInitRollback = 1,
    OwnerFinalized = 2,
    DomainClose = 3,
    DomainFault = 4,
};

enum class ReleaseOutcome : std::uint8_t {
    Completed = 0,  // Underlying resource confirmed released; slot may retire.
    Unknown = 1,    // Outcome indeterminate; stay in Releasing and never blindly re-release.
    Failed = 2,     // Release reported failure; stay in Releasing until explicitly reconciled.
};

enum class DomainPhase : std::uint8_t {
    Open = 0,
    Closing = 1,
    Closed = 2,
};

enum class CommitStatus : std::uint8_t {
    Committed = 0,
    RevokedAndReleased = 1,
    RevokedPendingDrain = 2,
    RevokedReleaseUnknown = 3,
};

enum class RevokeStatus : std::uint8_t {
    Revoked = 0,
    AlreadyRevoking = 1,
    WrongDomain = 2,
    StaleToken = 3,
};

enum class DrainStatus : std::uint8_t {
    Released = 0,
    TimedOut = 1,
    Canceled = 2,
    ReleaseUnknown = 3,
    WrongDomain = 4,
    StaleToken = 5,
    Reentrant = 6,
};

// Deterministic native lifecycle hooks. Always invoked outside the table's
// internal mutex and never while executing an active callback bridge.
// Hooks must not execute arbitrary managed user code or synchronously re-enter
// blocking drain on the same table.
struct ResourceCallbacks {
    void (*on_revoke)(void* resource, void* context, ReleaseReason reason) noexcept = nullptr;
    ReleaseOutcome (*on_release)(void* resource, void* context, ReleaseReason reason) noexcept = nullptr;
    void* context = nullptr;
};

struct ResourceSpec {
    ResourceOwner owner{};
    OwnershipKind ownership = OwnershipKind::Owned;
    QuiescenceMode quiescence = QuiescenceMode::LocalOnly;
    // Platform registrations requiring external quiescence must prove they can
    // confirm quiescence up front (DESIGN-024 §6.5.2); false is rejected.
    bool supports_quiescence_proof = true;
    // Opts this resource into the internal finalizer cleanup seam. Rejected at
    // reserve() unless the domain was explicitly configured with opt-in enabled.
    bool allows_finalizer_cleanup = false;
    std::uint32_t kind_tag = 0;
    ResourceCallbacks callbacks{};
};

struct OwnershipConfig {
    std::uint64_t domain_id = 0;
    std::uint32_t capacity = 0;
    // Strictly false by default (ADR-0032 remains Proposed).
    bool allow_finalizer_cleanup = false;
};

// Explicit internal opt-in seam linking a finalized owner ticket to native
// resource revocation and drain without running user finalizers during close.
struct FinalizerCleanupTicket {
    std::uint64_t domain_id = 0;
    std::uint64_t ticket_id = 0;
    ResourceOwner owner{};
};

struct OwnerDrainResult {
    DrainStatus status = DrainStatus::Released;
    std::uint32_t matched = 0;
    std::uint32_t revoked = 0;
    std::uint32_t released = 0;
    std::uint32_t pending = 0;
    std::uint32_t unknown = 0;
};

struct ResourceSnapshot {
    ResourceToken token{};
    ResourceOwner owner{};
    OwnershipKind ownership = OwnershipKind::Owned;
    QuiescenceMode quiescence = QuiescenceMode::LocalOnly;
    ResourceState state = ResourceState::Free;
    ReleaseReason reason = ReleaseReason::ExplicitClose;
    ReleaseOutcome release_outcome = ReleaseOutcome::Completed;
    std::uint32_t kind_tag = 0;
    std::uint32_t in_flight_borrows = 0;
    std::uint32_t in_flight_callbacks = 0;
    bool has_resource = false;
    bool allows_finalizer_cleanup = false;
    bool revoke_invoked = false;
    bool quiescent = false;
    bool release_claimed = false;
};

struct DomainProgress {
    std::uint64_t domain_id = 0;
    DomainPhase phase = DomainPhase::Open;
    bool faulted = false;
    bool drain_canceled = false;
    bool finalizer_opt_in = false;
    std::uint32_t capacity = 0;
    std::uint32_t reserved = 0;
    std::uint32_t active = 0;
    std::uint32_t revoking = 0;
    std::uint32_t drained = 0;
    std::uint32_t releasing = 0;
    std::uint32_t release_unknown = 0;
    std::uint64_t in_flight_borrows = 0;
    std::uint64_t in_flight_callbacks = 0;
    std::uint64_t total_registered = 0;
    std::uint64_t total_rolled_back = 0;
    std::uint64_t total_released = 0;
    std::uint64_t total_retired = 0;

    std::uint32_t live_count() const noexcept {
        return reserved + active + revoking + drained + releasing;
    }

    bool is_drained() const noexcept {
        return phase == DomainPhase::Closed && live_count() == 0;
    }
};

class ResourceOwnershipTable;

// Scoped two-phase registration guard. Rolls back partial initialization on
// scope exit (never leaking an attached resource and never double-releasing).
class RegistrationGuard final {
public:
    RegistrationGuard() noexcept = default;
    RegistrationGuard(const RegistrationGuard&) = delete;
    RegistrationGuard& operator=(const RegistrationGuard&) = delete;
    RegistrationGuard(RegistrationGuard&& other) noexcept;
    RegistrationGuard& operator=(RegistrationGuard&& other) noexcept;
    ~RegistrationGuard() noexcept;

    explicit operator bool() const noexcept { return table_ != nullptr; }
    ResourceToken token() const noexcept { return token_; }
    bool has_attached_resource() const noexcept { return attached_; }

    void attach(void* resource);
    CommitStatus commit();
    CommitStatus commit(void* resource);
    DrainStatus rollback(std::chrono::milliseconds timeout = std::chrono::milliseconds{0});

private:
    friend class ResourceOwnershipTable;
    RegistrationGuard(ResourceOwnershipTable& table, ResourceToken token) noexcept;

    ResourceOwnershipTable* table_ = nullptr;
    ResourceToken token_{};
    bool attached_ = false;
};

// Scoped in-flight borrow guard. Guarantees the underlying resource cannot
// transition to Drained/Releasing while this guard remains live.
class BorrowGuard final {
public:
    BorrowGuard() noexcept = default;
    BorrowGuard(const BorrowGuard&) = delete;
    BorrowGuard& operator=(const BorrowGuard&) = delete;
    BorrowGuard(BorrowGuard&& other) noexcept;
    BorrowGuard& operator=(BorrowGuard&& other) noexcept;
    ~BorrowGuard() noexcept;

    explicit operator bool() const noexcept { return table_ != nullptr; }
    void* resource() const noexcept { return resource_; }
    ResourceToken token() const noexcept { return token_; }
    ResourceOwner owner() const noexcept { return owner_; }
    void release() noexcept;

private:
    friend class ResourceOwnershipTable;
    BorrowGuard(ResourceOwnershipTable& table, ResourceToken token, ResourceOwner owner,
                void* resource, std::thread::id holder) noexcept;

    ResourceOwnershipTable* table_ = nullptr;
    ResourceToken token_{};
    ResourceOwner owner_{};
    void* resource_ = nullptr;
    std::thread::id holder_{};
};

// Scoped in-flight callback guard. Blocks reclamation until exit and prevents
// recursive callback dispatch or synchronous drain deadlock on the same thread.
class CallbackGuard final {
public:
    CallbackGuard() noexcept = default;
    CallbackGuard(const CallbackGuard&) = delete;
    CallbackGuard& operator=(const CallbackGuard&) = delete;
    CallbackGuard(CallbackGuard&& other) noexcept;
    CallbackGuard& operator=(CallbackGuard&& other) noexcept;
    ~CallbackGuard() noexcept;

    explicit operator bool() const noexcept { return table_ != nullptr; }
    void* resource() const noexcept { return resource_; }
    ResourceToken token() const noexcept { return token_; }
    ResourceOwner owner() const noexcept { return owner_; }
    void release() noexcept;

private:
    friend class ResourceOwnershipTable;
    CallbackGuard(ResourceOwnershipTable& table, ResourceToken token, ResourceOwner owner,
                  void* resource, std::thread::id holder) noexcept;

    ResourceOwnershipTable* table_ = nullptr;
    ResourceToken token_{};
    ResourceOwner owner_{};
    void* resource_ = nullptr;
    std::thread::id holder_{};
};

// Per-domain off-heap ownership table. The domain owner must keep this table
// alive through drain_domain() == DrainStatus::Released and the exit of every
// active borrow, callback, and external producer.
class ResourceOwnershipTable final {
public:
    explicit ResourceOwnershipTable(OwnershipConfig config);
    ResourceOwnershipTable(std::uint64_t domain_id, std::uint32_t capacity,
                           bool allow_finalizer_cleanup = false);
    ResourceOwnershipTable(const ResourceOwnershipTable&) = delete;
    ResourceOwnershipTable& operator=(const ResourceOwnershipTable&) = delete;
    ~ResourceOwnershipTable() noexcept;

    std::uint64_t domain_id() const noexcept { return domain_id_; }
    bool finalizer_cleanup_enabled() const noexcept { return finalizer_opt_in_; }

    std::optional<ResourceSnapshot> inspect(ResourceToken token) const;
    DomainProgress progress() const;
    std::uint32_t owner_resource_count(ResourceOwner owner) const;

    // Two-phase registration and early-init-failure rollback.
    ResourceToken reserve(const ResourceSpec& spec);
    void attach_resource(ResourceToken token, void* resource);
    CommitStatus commit_registration(ResourceToken token);
    CommitStatus commit_registration(ResourceToken token, void* resource);
    DrainStatus abort_registration(ResourceToken token,
                                   std::chrono::milliseconds timeout = std::chrono::milliseconds{0});
    RegistrationGuard begin_registration(const ResourceSpec& spec);

    // Active borrow and callback tracking.
    BorrowGuard try_borrow(ResourceToken token);
    BorrowGuard try_borrow(ResourceToken token, ResourceOwner expected_owner);
    BorrowGuard borrow(ResourceToken token);
    BorrowGuard borrow(ResourceToken token, ResourceOwner expected_owner);

    CallbackGuard try_enter_callback(ResourceToken token);
    CallbackGuard try_enter_callback(ResourceToken token, ResourceOwner expected_owner);
    bool dispatch_callback(ResourceToken token,
                           void (*callback)(void* resource, void* data, std::uint64_t event),
                           void* data, std::uint64_t event);

    // Revocation, external quiescence confirmation, deterministic drain and close.
    RevokeStatus request_revoke(ResourceToken token,
                                ReleaseReason reason = ReleaseReason::ExplicitClose);
    bool confirm_quiescent(ResourceToken token);
    bool confirm_release_completed(ResourceToken token);
    DrainStatus drain_resource(ResourceToken token, std::chrono::milliseconds timeout);
    DrainStatus close_resource(ResourceToken token,
                               std::chrono::milliseconds timeout = std::chrono::milliseconds{0},
                               ReleaseReason reason = ReleaseReason::ExplicitClose);

    // Deterministic drain barrier cancellation control.
    void cancel_drain();
    void reset_drain_cancel();
    bool drain_canceled() const;

    // Owner-scoped and internal opt-in finalizer cleanup seams.
    OwnerDrainResult drain_owner(ResourceOwner owner, std::chrono::milliseconds timeout,
                                 ReleaseReason reason = ReleaseReason::ExplicitClose);
    OwnerDrainResult drain_owner_for_finalizer(const FinalizerCleanupTicket& ticket,
                                               std::chrono::milliseconds timeout);

    // Domain-wide shutdown and fault teardown (never runs managed finalizers).
    void request_close_domain();
    void fault_domain();
    DrainStatus drain_domain(std::chrono::milliseconds timeout);

private:
    friend class BorrowGuard;
    friend class CallbackGuard;

    struct ActiveHolder {
        std::thread::id thread{};
        std::uint32_t borrows = 0;
        std::uint32_t callbacks = 0;
    };

    struct Slot {
        std::uint64_t generation = 0;
        ResourceSpec spec{};
        void* resource = nullptr;
        bool has_resource = false;
        ResourceState state = ResourceState::Free;
        ReleaseReason reason = ReleaseReason::ExplicitClose;
        ReleaseOutcome release_outcome = ReleaseOutcome::Completed;
        bool revoke_requested = false;
        ReleaseReason requested_reason = ReleaseReason::ExplicitClose;
        bool revoke_hook_claimed = false;
        bool revoke_hook_done = false;
        bool quiescent = false;
        bool release_claimed = false;
        bool release_completed_call = false;
        std::uint32_t in_flight_borrows = 0;
        std::uint32_t in_flight_callbacks = 0;
        std::thread::id initializer_thread{};
        std::thread::id revoke_thread{};
        std::thread::id release_thread{};
        std::vector<ActiveHolder> holders{};
    };

    struct RevokeCall {
        std::uint32_t slot_index = 0;
        std::uint64_t generation = 0;
        void (*fn)(void*, void*, ReleaseReason) noexcept = nullptr;
        void* resource = nullptr;
        void* context = nullptr;
        ReleaseReason reason = ReleaseReason::ExplicitClose;
    };

    struct ReleaseCall {
        std::uint32_t slot_index = 0;
        std::uint64_t generation = 0;
        ReleaseOutcome (*fn)(void*, void*, ReleaseReason) noexcept = nullptr;
        void* resource = nullptr;
        void* context = nullptr;
        ReleaseReason reason = ReleaseReason::ExplicitClose;
    };

    Slot* find_live_locked(ResourceToken token) noexcept;
    const Slot* find_live_locked(ResourceToken token) const noexcept;
    bool slot_matches_locked(std::uint32_t index, std::uint64_t generation) const noexcept;
    bool has_callback_on_thread_locked(std::thread::id tid) const noexcept;
    bool is_reentrant_for_slot_locked(const Slot& slot, std::thread::id tid) const noexcept;
    bool is_reentrant_for_domain_locked(std::thread::id tid) const noexcept;
    void add_holder_locked(Slot& slot, std::thread::id tid, bool is_callback);
    void remove_holder_locked(Slot& slot, std::thread::id tid, bool is_callback) noexcept;
    void advance_to_drained_if_ready_locked(Slot& slot) noexcept;
    void retire_slot_locked(Slot& slot, bool counted_release) noexcept;
    bool prepare_revoke_locked(std::uint32_t index, ReleaseReason reason, bool allow_hook_now,
                               std::thread::id tid, std::optional<RevokeCall>& hook_out);
    void run_revoke_hook(std::unique_lock<std::mutex>& lock, const RevokeCall& call) noexcept;
    bool claim_release_locked(std::uint32_t index, std::thread::id tid,
                              std::optional<ReleaseCall>& call_out) noexcept;
    ReleaseOutcome run_release_hook(std::unique_lock<std::mutex>& lock, const ReleaseCall& call) noexcept;
    DrainStatus drain_live_slot_locked(std::unique_lock<std::mutex>& lock, std::uint32_t index,
                                       std::uint64_t generation,
                                       std::chrono::steady_clock::time_point deadline) noexcept;
    BorrowGuard acquire_borrow(ResourceToken token, const ResourceOwner* expected_owner,
                               bool throw_on_reject);
    CallbackGuard acquire_callback(ResourceToken token, const ResourceOwner* expected_owner);
    void exit_use(ResourceToken token, std::thread::id holder, bool is_callback) noexcept;
    OwnerDrainResult drain_owner_impl(ResourceOwner owner, bool only_finalizer_opted_in,
                                      ReleaseReason reason,
                                      std::chrono::milliseconds timeout);

    const std::uint64_t domain_id_;
    const bool finalizer_opt_in_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::vector<Slot> slots_;
    std::uint64_t next_generation_ = 0;
    DomainPhase phase_ = DomainPhase::Open;
    bool faulted_ = false;
    bool drain_canceled_ = false;
    std::uint64_t total_registered_ = 0;
    std::uint64_t total_rolled_back_ = 0;
    std::uint64_t total_released_ = 0;
    std::uint64_t total_retired_ = 0;
};

}  // namespace novaclr::vm

#endif
