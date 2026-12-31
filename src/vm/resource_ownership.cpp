#include "resource_ownership.h"

namespace novaclr::vm {
namespace {

using Clock = std::chrono::steady_clock;

Clock::time_point make_deadline(std::chrono::milliseconds timeout) {
    if (timeout.count() < 0) {
        throw Failure{Error::BadArgument, "Drain timeout cannot be negative"};
    }
    const auto now = Clock::now();
    const auto max_tp = Clock::time_point::max();
    if (now.time_since_epoch() >= Clock::duration::zero()) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(max_tp - now);
        if (timeout >= remaining) {
            return max_tp;
        }
    }
    return now + timeout;
}

bool valid_ownership(OwnershipKind kind) noexcept {
    return kind == OwnershipKind::Owned || kind == OwnershipKind::Borrowed;
}

bool valid_quiescence(QuiescenceMode mode) noexcept {
    return mode == QuiescenceMode::LocalOnly ||
           mode == QuiescenceMode::RequiresExternalConfirmation;
}

}  // namespace

// --- RegistrationGuard ---

RegistrationGuard::RegistrationGuard(ResourceOwnershipTable& table, ResourceToken token) noexcept
    : table_(&table), token_(token) {}

RegistrationGuard::RegistrationGuard(RegistrationGuard&& other) noexcept
    : table_(other.table_), token_(other.token_), attached_(other.attached_) {
    other.table_ = nullptr;
    other.token_ = {};
    other.attached_ = false;
}

RegistrationGuard& RegistrationGuard::operator=(RegistrationGuard&& other) noexcept {
    if (this != &other) {
        if (table_) {
            rollback();
        }
        table_ = other.table_;
        token_ = other.token_;
        attached_ = other.attached_;
        other.table_ = nullptr;
        other.token_ = {};
        other.attached_ = false;
    }
    return *this;
}

RegistrationGuard::~RegistrationGuard() noexcept {
    if (table_) {
        try {
            table_->abort_registration(token_, std::chrono::milliseconds{0});
        } catch (...) {
        }
        table_ = nullptr;
        token_ = {};
        attached_ = false;
    }
}

void RegistrationGuard::attach(void* resource) {
    if (!table_) {
        throw Failure{Error::WrongState, "Registration guard is no longer active"};
    }
    table_->attach_resource(token_, resource);
    attached_ = true;
}

CommitStatus RegistrationGuard::commit() {
    if (!table_) {
        throw Failure{Error::WrongState, "Registration guard is no longer active"};
    }
    auto* owner_table = table_;
    const auto tok = token_;
    const auto status = owner_table->commit_registration(tok);
    table_ = nullptr;
    token_ = {};
    attached_ = false;
    return status;
}

CommitStatus RegistrationGuard::commit(void* resource) {
    if (!table_) {
        throw Failure{Error::WrongState, "Registration guard is no longer active"};
    }
    auto* owner_table = table_;
    const auto tok = token_;
    const auto status = owner_table->commit_registration(tok, resource);
    table_ = nullptr;
    token_ = {};
    attached_ = false;
    return status;
}

DrainStatus RegistrationGuard::rollback(std::chrono::milliseconds timeout) {
    if (!table_) {
        return DrainStatus::StaleToken;
    }
    auto* owner_table = table_;
    const auto tok = token_;
    table_ = nullptr;
    token_ = {};
    attached_ = false;
    return owner_table->abort_registration(tok, timeout);
}

// --- BorrowGuard ---

BorrowGuard::BorrowGuard(ResourceOwnershipTable& table, ResourceToken token, ResourceOwner owner,
                         void* resource, std::thread::id holder) noexcept
    : table_(&table), token_(token), owner_(owner), resource_(resource), holder_(holder) {}

BorrowGuard::BorrowGuard(BorrowGuard&& other) noexcept
    : table_(other.table_), token_(other.token_), owner_(other.owner_),
      resource_(other.resource_), holder_(other.holder_) {
    other.table_ = nullptr;
    other.token_ = {};
    other.owner_ = {};
    other.resource_ = nullptr;
    other.holder_ = {};
}

BorrowGuard& BorrowGuard::operator=(BorrowGuard&& other) noexcept {
    if (this != &other) {
        release();
        table_ = other.table_;
        token_ = other.token_;
        owner_ = other.owner_;
        resource_ = other.resource_;
        holder_ = other.holder_;
        other.table_ = nullptr;
        other.token_ = {};
        other.owner_ = {};
        other.resource_ = nullptr;
        other.holder_ = {};
    }
    return *this;
}

BorrowGuard::~BorrowGuard() noexcept {
    release();
}

void BorrowGuard::release() noexcept {
    if (!table_) {
        return;
    }
    auto* owner_table = table_;
    const auto tok = token_;
    const auto tid = holder_;
    table_ = nullptr;
    token_ = {};
    owner_ = {};
    resource_ = nullptr;
    holder_ = {};
    owner_table->exit_use(tok, tid, false);
}

// --- CallbackGuard ---

CallbackGuard::CallbackGuard(ResourceOwnershipTable& table, ResourceToken token, ResourceOwner owner,
                             void* resource, std::thread::id holder) noexcept
    : table_(&table), token_(token), owner_(owner), resource_(resource), holder_(holder) {}

CallbackGuard::CallbackGuard(CallbackGuard&& other) noexcept
    : table_(other.table_), token_(other.token_), owner_(other.owner_),
      resource_(other.resource_), holder_(other.holder_) {
    other.table_ = nullptr;
    other.token_ = {};
    other.owner_ = {};
    other.resource_ = nullptr;
    other.holder_ = {};
}

CallbackGuard& CallbackGuard::operator=(CallbackGuard&& other) noexcept {
    if (this != &other) {
        release();
        table_ = other.table_;
        token_ = other.token_;
        owner_ = other.owner_;
        resource_ = other.resource_;
        holder_ = other.holder_;
        other.table_ = nullptr;
        other.token_ = {};
        other.owner_ = {};
        other.resource_ = nullptr;
        other.holder_ = {};
    }
    return *this;
}

CallbackGuard::~CallbackGuard() noexcept {
    release();
}

void CallbackGuard::release() noexcept {
    if (!table_) {
        return;
    }
    auto* owner_table = table_;
    const auto tok = token_;
    const auto tid = holder_;
    table_ = nullptr;
    token_ = {};
    owner_ = {};
    resource_ = nullptr;
    holder_ = {};
    owner_table->exit_use(tok, tid, true);
}

// --- ResourceOwnershipTable ---

ResourceOwnershipTable::ResourceOwnershipTable(OwnershipConfig config)
    : domain_id_(config.domain_id), finalizer_opt_in_(config.allow_finalizer_cleanup) {
    if (!config.domain_id || !config.capacity) {
        throw Failure{Error::BadArgument, "Invalid resource ownership domain or capacity"};
    }
    slots_.resize(config.capacity);
}

ResourceOwnershipTable::ResourceOwnershipTable(std::uint64_t domain_id, std::uint32_t capacity,
                                               bool allow_finalizer_cleanup)
    : ResourceOwnershipTable(OwnershipConfig{domain_id, capacity, allow_finalizer_cleanup}) {}

ResourceOwnershipTable::~ResourceOwnershipTable() noexcept {
    try {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (phase_ == DomainPhase::Closed) {
                return;
            }
            drain_canceled_ = false;
            if (phase_ == DomainPhase::Open) {
                phase_ = DomainPhase::Closing;
            }
        }
        (void)drain_domain(std::chrono::milliseconds{0});
    } catch (...) {
    }
}

ResourceOwnershipTable::Slot* ResourceOwnershipTable::find_live_locked(ResourceToken token) noexcept {
    if (token.domain_id != domain_id_ || token.generation == 0 || token.slot >= slots_.size()) {
        return nullptr;
    }
    auto& slot = slots_[token.slot];
    if (slot.state == ResourceState::Free || slot.generation != token.generation) {
        return nullptr;
    }
    return &slot;
}

const ResourceOwnershipTable::Slot* ResourceOwnershipTable::find_live_locked(
    ResourceToken token) const noexcept {
    if (token.domain_id != domain_id_ || token.generation == 0 || token.slot >= slots_.size()) {
        return nullptr;
    }
    const auto& slot = slots_[token.slot];
    if (slot.state == ResourceState::Free || slot.generation != token.generation) {
        return nullptr;
    }
    return &slot;
}

bool ResourceOwnershipTable::slot_matches_locked(std::uint32_t index,
                                                 std::uint64_t generation) const noexcept {
    if (index >= slots_.size() || generation == 0) {
        return false;
    }
    const auto& slot = slots_[index];
    return slot.state != ResourceState::Free && slot.generation == generation;
}

bool ResourceOwnershipTable::has_callback_on_thread_locked(std::thread::id tid) const noexcept {
    for (const auto& slot : slots_) {
        if (slot.state == ResourceState::Free) {
            continue;
        }
        for (const auto& holder : slot.holders) {
            if (holder.thread == tid && holder.callbacks > 0) {
                return true;
            }
        }
    }
    return false;
}

bool ResourceOwnershipTable::is_reentrant_for_slot_locked(const Slot& slot,
                                                          std::thread::id tid) const noexcept {
    if (slot.state == ResourceState::Reserved && slot.initializer_thread == tid) {
        return true;
    }
    if (slot.revoke_thread == tid || slot.release_thread == tid) {
        return true;
    }
    for (const auto& holder : slot.holders) {
        if (holder.thread == tid && (holder.borrows > 0 || holder.callbacks > 0)) {
            return true;
        }
    }
    return false;
}

bool ResourceOwnershipTable::is_reentrant_for_domain_locked(std::thread::id tid) const noexcept {
    for (const auto& slot : slots_) {
        if (slot.state != ResourceState::Free && is_reentrant_for_slot_locked(slot, tid)) {
            return true;
        }
    }
    return false;
}

void ResourceOwnershipTable::add_holder_locked(Slot& slot, std::thread::id tid, bool is_callback) {
    for (auto& holder : slot.holders) {
        if (holder.thread == tid) {
            if (is_callback) {
                ++holder.callbacks;
            } else {
                ++holder.borrows;
            }
            return;
        }
    }
    ActiveHolder entry{};
    entry.thread = tid;
    if (is_callback) {
        entry.callbacks = 1;
    } else {
        entry.borrows = 1;
    }
    slot.holders.push_back(entry);
}

void ResourceOwnershipTable::remove_holder_locked(Slot& slot, std::thread::id tid,
                                                  bool is_callback) noexcept {
    for (std::size_t i = 0; i < slot.holders.size(); ++i) {
        auto& holder = slot.holders[i];
        if (holder.thread != tid) {
            continue;
        }
        if (is_callback && holder.callbacks > 0) {
            --holder.callbacks;
        } else if (!is_callback && holder.borrows > 0) {
            --holder.borrows;
        }
        if (holder.borrows == 0 && holder.callbacks == 0) {
            if (i + 1 < slot.holders.size()) {
                holder = slot.holders.back();
            }
            slot.holders.pop_back();
        }
        return;
    }
}

void ResourceOwnershipTable::advance_to_drained_if_ready_locked(Slot& slot) noexcept {
    if (slot.state == ResourceState::Revoking && slot.revoke_hook_done && slot.quiescent &&
        slot.in_flight_borrows == 0 && slot.in_flight_callbacks == 0) {
        slot.state = ResourceState::Drained;
        cv_.notify_all();
    }
}

void ResourceOwnershipTable::retire_slot_locked(Slot& slot, bool counted_release) noexcept {
    if (counted_release) {
        ++total_released_;
    }
    ++total_retired_;
    slot.generation = 0;
    slot.spec = {};
    slot.resource = nullptr;
    slot.has_resource = false;
    slot.state = ResourceState::Free;
    slot.reason = ReleaseReason::ExplicitClose;
    slot.release_outcome = ReleaseOutcome::Completed;
    slot.revoke_requested = false;
    slot.requested_reason = ReleaseReason::ExplicitClose;
    slot.revoke_hook_claimed = false;
    slot.revoke_hook_done = false;
    slot.quiescent = false;
    slot.release_claimed = false;
    slot.release_completed_call = false;
    slot.in_flight_borrows = 0;
    slot.in_flight_callbacks = 0;
    slot.initializer_thread = {};
    slot.revoke_thread = {};
    slot.release_thread = {};
    slot.holders.clear();
    cv_.notify_all();
}

bool ResourceOwnershipTable::prepare_revoke_locked(std::uint32_t index, ReleaseReason reason,
                                                   bool allow_hook_now, std::thread::id tid,
                                                   std::optional<RevokeCall>& hook_out) {
    hook_out.reset();
    auto& slot = slots_[index];
    bool transitioned = false;
    if (slot.state == ResourceState::Active) {
        slot.state = ResourceState::Revoking;
        slot.reason = reason;
        slot.revoke_requested = true;
        slot.requested_reason = reason;
        if (!slot.spec.callbacks.on_revoke || !slot.has_resource) {
            slot.revoke_hook_claimed = true;
            slot.revoke_hook_done = true;
        }
        transitioned = true;
    } else if (slot.state == ResourceState::Reserved) {
        if (!slot.revoke_requested) {
            slot.revoke_requested = true;
            slot.requested_reason = reason;
            transitioned = true;
        }
        return transitioned;
    }
    if (slot.state == ResourceState::Revoking && allow_hook_now &&
        !slot.revoke_hook_claimed && slot.spec.callbacks.on_revoke && slot.has_resource) {
        slot.revoke_hook_claimed = true;
        slot.revoke_thread = tid;
        hook_out = RevokeCall{index, slot.generation, slot.spec.callbacks.on_revoke,
                              slot.resource, slot.spec.callbacks.context, slot.reason};
        return transitioned;
    }
    advance_to_drained_if_ready_locked(slot);
    return transitioned;
}

void ResourceOwnershipTable::run_revoke_hook(std::unique_lock<std::mutex>& lock,
                                             const RevokeCall& call) noexcept {
    lock.unlock();
    call.fn(call.resource, call.context, call.reason);
    lock.lock();
    if (slot_matches_locked(call.slot_index, call.generation)) {
        auto& slot = slots_[call.slot_index];
        slot.revoke_thread = {};
        slot.revoke_hook_done = true;
        advance_to_drained_if_ready_locked(slot);
        cv_.notify_all();
    }
}

bool ResourceOwnershipTable::claim_release_locked(std::uint32_t index, std::thread::id tid,
                                                  std::optional<ReleaseCall>& call_out) noexcept {
    call_out.reset();
    auto& slot = slots_[index];
    if (slot.state != ResourceState::Drained) {
        return false;
    }
    if (!slot.has_resource || slot.spec.ownership == OwnershipKind::Borrowed) {
        retire_slot_locked(slot, false);
        return true;
    }
    slot.state = ResourceState::Releasing;
    slot.release_claimed = true;
    slot.release_completed_call = false;
    slot.release_thread = tid;
    call_out = ReleaseCall{index, slot.generation, slot.spec.callbacks.on_release,
                           slot.resource, slot.spec.callbacks.context, slot.reason};
    return true;
}

ReleaseOutcome ResourceOwnershipTable::run_release_hook(std::unique_lock<std::mutex>& lock,
                                                        const ReleaseCall& call) noexcept {
    lock.unlock();
    const auto outcome = call.fn(call.resource, call.context, call.reason);
    lock.lock();
    if (slot_matches_locked(call.slot_index, call.generation)) {
        auto& slot = slots_[call.slot_index];
        slot.release_thread = {};
        slot.release_outcome = outcome;
        slot.release_completed_call = true;
        if (outcome == ReleaseOutcome::Completed) {
            retire_slot_locked(slot, true);
        } else {
            cv_.notify_all();
        }
    }
    return outcome;
}

DrainStatus ResourceOwnershipTable::drain_live_slot_locked(
    std::unique_lock<std::mutex>& lock, std::uint32_t index, std::uint64_t generation,
    Clock::time_point deadline) noexcept {
    const auto tid = std::this_thread::get_id();
    for (;;) {
        if (!slot_matches_locked(index, generation)) {
            return DrainStatus::Released;
        }
        auto& slot = slots_[index];
        if (is_reentrant_for_slot_locked(slot, tid) || has_callback_on_thread_locked(tid)) {
            return DrainStatus::Reentrant;
        }
        if (slot.state == ResourceState::Revoking && !slot.revoke_hook_claimed &&
            slot.spec.callbacks.on_revoke && slot.has_resource) {
            std::optional<RevokeCall> revoke_call;
            prepare_revoke_locked(index, slot.reason, true, tid, revoke_call);
            if (revoke_call) {
                run_revoke_hook(lock, *revoke_call);
                continue;
            }
        }
        advance_to_drained_if_ready_locked(slot);
        if (drain_canceled_) {
            return DrainStatus::Canceled;
        }
        if (slot.state == ResourceState::Drained) {
            std::optional<ReleaseCall> release_call;
            claim_release_locked(index, tid, release_call);
            if (!release_call) {
                return DrainStatus::Released;
            }
            const auto outcome = run_release_hook(lock, *release_call);
            return outcome == ReleaseOutcome::Completed ? DrainStatus::Released
                                                        : DrainStatus::ReleaseUnknown;
        }
        if (slot.state == ResourceState::Releasing && slot.release_completed_call) {
            return DrainStatus::ReleaseUnknown;
        }
        const auto now = Clock::now();
        if (now >= deadline) {
            return DrainStatus::TimedOut;
        }
        const auto woken = cv_.wait_until(lock, deadline, [&] {
            if (drain_canceled_ || !slot_matches_locked(index, generation)) {
                return true;
            }
            const auto& current = slots_[index];
            if (current.state == ResourceState::Drained) {
                return true;
            }
            if (current.state == ResourceState::Revoking && !current.revoke_hook_claimed &&
                current.spec.callbacks.on_revoke && current.has_resource) {
                return true;
            }
            if (current.state == ResourceState::Releasing && current.release_completed_call) {
                return true;
            }
            return false;
        });
        if (!woken && Clock::now() >= deadline) {
            if (!slot_matches_locked(index, generation)) {
                return DrainStatus::Released;
            }
            if (drain_canceled_) {
                return DrainStatus::Canceled;
            }
            return DrainStatus::TimedOut;
        }
    }
}

std::optional<ResourceSnapshot> ResourceOwnershipTable::inspect(ResourceToken token) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto* slot = find_live_locked(token);
    if (!slot) {
        return std::nullopt;
    }
    ResourceSnapshot snap{};
    snap.token = token;
    snap.owner = slot->spec.owner;
    snap.ownership = slot->spec.ownership;
    snap.quiescence = slot->spec.quiescence;
    snap.state = slot->state;
    snap.reason = slot->reason;
    snap.release_outcome = slot->release_outcome;
    snap.kind_tag = slot->spec.kind_tag;
    snap.in_flight_borrows = slot->in_flight_borrows;
    snap.in_flight_callbacks = slot->in_flight_callbacks;
    snap.has_resource = slot->has_resource;
    snap.allows_finalizer_cleanup = slot->spec.allows_finalizer_cleanup;
    snap.revoke_invoked = slot->revoke_hook_claimed && slot->spec.callbacks.on_revoke != nullptr &&
                          slot->has_resource;
    snap.quiescent = slot->quiescent;
    snap.release_claimed = slot->release_claimed;
    return snap;
}

DomainProgress ResourceOwnershipTable::progress() const {
    std::lock_guard<std::mutex> lock(mutex_);
    DomainProgress out{};
    out.domain_id = domain_id_;
    out.phase = phase_;
    out.faulted = faulted_;
    out.drain_canceled = drain_canceled_;
    out.finalizer_opt_in = finalizer_opt_in_;
    out.capacity = static_cast<std::uint32_t>(slots_.size());
    out.total_registered = total_registered_;
    out.total_rolled_back = total_rolled_back_;
    out.total_released = total_released_;
    out.total_retired = total_retired_;
    for (const auto& slot : slots_) {
        if (slot.state == ResourceState::Free) {
            continue;
        }
        out.in_flight_borrows += slot.in_flight_borrows;
        out.in_flight_callbacks += slot.in_flight_callbacks;
        switch (slot.state) {
        case ResourceState::Reserved: ++out.reserved; break;
        case ResourceState::Active: ++out.active; break;
        case ResourceState::Revoking: ++out.revoking; break;
        case ResourceState::Drained: ++out.drained; break;
        case ResourceState::Releasing:
            ++out.releasing;
            if (slot.release_completed_call && slot.release_outcome != ReleaseOutcome::Completed) {
                ++out.release_unknown;
            }
            break;
        default: break;
        }
    }
    return out;
}

std::uint32_t ResourceOwnershipTable::owner_resource_count(ResourceOwner owner) const {
    if (!owner.is_valid()) {
        return 0;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    std::uint32_t count = 0;
    for (const auto& slot : slots_) {
        if (slot.state != ResourceState::Free && slot.spec.owner == owner) {
            ++count;
        }
    }
    return count;
}

ResourceToken ResourceOwnershipTable::reserve(const ResourceSpec& spec) {
    if (!spec.owner.is_valid() || !valid_ownership(spec.ownership) ||
        !valid_quiescence(spec.quiescence)) {
        throw Failure{Error::BadArgument, "Invalid resource ownership specification"};
    }
    if (spec.ownership == OwnershipKind::Owned && !spec.callbacks.on_release) {
        throw Failure{Error::Unsupported, "Owned resource requires deterministic native release"};
    }
    if (spec.ownership == OwnershipKind::Borrowed && spec.callbacks.on_release) {
        throw Failure{Error::BadArgument, "Borrowed resource must not supply native release"};
    }
    if (spec.quiescence == QuiescenceMode::RequiresExternalConfirmation &&
        !spec.supports_quiescence_proof) {
        throw Failure{Error::Unsupported, "External resource provider cannot prove quiescence"};
    }
    if (spec.allows_finalizer_cleanup && !finalizer_opt_in_) {
        throw Failure{Error::Unsupported, "Finalizer resource cleanup is not authorized"};
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (phase_ != DomainPhase::Open || faulted_) {
        throw Failure{Error::WrongState, "Resource domain is closing or faulted"};
    }
    if (has_callback_on_thread_locked(std::this_thread::get_id())) {
        throw Failure{Error::WrongState, "Cannot register resource from inside callback"};
    }
    if (next_generation_ == UINT64_MAX) {
        throw Failure{Error::LimitExceeded, "Resource generation counter exhausted"};
    }
    std::uint32_t index = UINT32_MAX;
    for (std::uint32_t i = 0; i < slots_.size(); ++i) {
        if (slots_[i].state == ResourceState::Free) {
            index = i;
            break;
        }
    }
    if (index == UINT32_MAX) {
        throw Failure{Error::LimitExceeded, "Resource ownership table capacity exhausted"};
    }
    auto& slot = slots_[index];
    slot.generation = ++next_generation_;
    slot.spec = spec;
    slot.resource = nullptr;
    slot.has_resource = false;
    slot.state = ResourceState::Reserved;
    slot.reason = ReleaseReason::ExplicitClose;
    slot.release_outcome = ReleaseOutcome::Completed;
    slot.revoke_requested = false;
    slot.requested_reason = ReleaseReason::ExplicitClose;
    slot.revoke_hook_claimed = false;
    slot.revoke_hook_done = false;
    slot.quiescent = (spec.quiescence == QuiescenceMode::LocalOnly);
    slot.release_claimed = false;
    slot.release_completed_call = false;
    slot.in_flight_borrows = 0;
    slot.in_flight_callbacks = 0;
    slot.initializer_thread = std::this_thread::get_id();
    slot.revoke_thread = {};
    slot.release_thread = {};
    slot.holders.clear();
    ++total_registered_;
    return ResourceToken{domain_id_, slot.generation, index};
}

void ResourceOwnershipTable::attach_resource(ResourceToken token, void* resource) {
    if (!resource) {
        throw Failure{Error::BadArgument, "Attached native resource handle cannot be null"};
    }
    std::lock_guard<std::mutex> lock(mutex_);
    auto* slot = find_live_locked(token);
    if (!slot) {
        throw Failure{Error::StaleHandle, "Resource token is invalid or belongs to another domain"};
    }
    if (slot->state != ResourceState::Reserved) {
        throw Failure{Error::WrongState, "Resource can only be attached during reservation"};
    }
    if (slot->has_resource) {
        throw Failure{Error::WrongState, "Resource handle is already attached to reservation"};
    }
    slot->resource = resource;
    slot->has_resource = true;
}

CommitStatus ResourceOwnershipTable::commit_registration(ResourceToken token) {
    const auto tid = std::this_thread::get_id();
    std::unique_lock<std::mutex> lock(mutex_);
    auto* slot = find_live_locked(token);
    if (!slot) {
        throw Failure{Error::StaleHandle, "Resource token is invalid or belongs to another domain"};
    }
    if (slot->state != ResourceState::Reserved) {
        throw Failure{Error::WrongState, "Resource registration is not in Reserved state"};
    }
    if (slot->spec.ownership == OwnershipKind::Owned && !slot->has_resource) {
        throw Failure{Error::WrongState, "Owned resource must be attached before commit"};
    }
    slot->initializer_thread = {};
    const bool must_revoke = (phase_ != DomainPhase::Open) || faulted_ || slot->revoke_requested;
    if (!must_revoke) {
        slot->state = ResourceState::Active;
        cv_.notify_all();
        return CommitStatus::Committed;
    }

    ReleaseReason reason = ReleaseReason::DomainClose;
    if (slot->revoke_requested) {
        reason = slot->requested_reason;
    } else if (faulted_) {
        reason = ReleaseReason::DomainFault;
    }
    slot->state = ResourceState::Revoking;
    slot->reason = reason;
    slot->revoke_requested = true;
    slot->requested_reason = reason;
    if (!slot->spec.callbacks.on_revoke || !slot->has_resource) {
        slot->revoke_hook_claimed = true;
        slot->revoke_hook_done = true;
    }

    const bool in_callback = has_callback_on_thread_locked(tid);
    std::optional<RevokeCall> revoke_call;
    if (!in_callback && !slot->revoke_hook_claimed && slot->spec.callbacks.on_revoke &&
        slot->has_resource) {
        slot->revoke_hook_claimed = true;
        slot->revoke_thread = tid;
        revoke_call = RevokeCall{token.slot, token.generation, slot->spec.callbacks.on_revoke,
                                 slot->resource, slot->spec.callbacks.context, reason};
    }
    if (revoke_call) {
        run_revoke_hook(lock, *revoke_call);
    }
    if (!slot_matches_locked(token.slot, token.generation)) {
        return CommitStatus::RevokedAndReleased;
    }
    auto& updated = slots_[token.slot];
    advance_to_drained_if_ready_locked(updated);
    if (!in_callback && updated.state == ResourceState::Drained && !drain_canceled_) {
        std::optional<ReleaseCall> release_call;
        claim_release_locked(token.slot, tid, release_call);
        if (!release_call) {
            return CommitStatus::RevokedAndReleased;
        }
        const auto outcome = run_release_hook(lock, *release_call);
        return outcome == ReleaseOutcome::Completed ? CommitStatus::RevokedAndReleased
                                                    : CommitStatus::RevokedReleaseUnknown;
    }
    cv_.notify_all();
    return CommitStatus::RevokedPendingDrain;
}

CommitStatus ResourceOwnershipTable::commit_registration(ResourceToken token, void* resource) {
    attach_resource(token, resource);
    return commit_registration(token);
}

DrainStatus ResourceOwnershipTable::abort_registration(ResourceToken token,
                                                       std::chrono::milliseconds timeout) {
    const auto deadline = make_deadline(timeout);
    const auto tid = std::this_thread::get_id();
    std::unique_lock<std::mutex> lock(mutex_);
    if (token.domain_id != domain_id_) {
        return DrainStatus::WrongDomain;
    }
    auto* slot = find_live_locked(token);
    if (!slot) {
        return DrainStatus::StaleToken;
    }
    if (slot->state != ResourceState::Reserved) {
        throw Failure{Error::WrongState, "Cannot abort a registration that is no longer Reserved"};
    }
    slot->initializer_thread = {};
    ++total_rolled_back_;
    if (!slot->has_resource) {
        retire_slot_locked(*slot, false);
        return DrainStatus::Released;
    }

    slot->state = ResourceState::Revoking;
    slot->reason = ReleaseReason::EarlyInitRollback;
    slot->revoke_requested = true;
    slot->requested_reason = ReleaseReason::EarlyInitRollback;
    if (!slot->spec.callbacks.on_revoke) {
        slot->revoke_hook_claimed = true;
        slot->revoke_hook_done = true;
    }
    std::optional<RevokeCall> revoke_call;
    if (!has_callback_on_thread_locked(tid) && !slot->revoke_hook_claimed &&
        slot->spec.callbacks.on_revoke) {
        slot->revoke_hook_claimed = true;
        slot->revoke_thread = tid;
        revoke_call = RevokeCall{token.slot, token.generation, slot->spec.callbacks.on_revoke,
                                 slot->resource, slot->spec.callbacks.context,
                                 ReleaseReason::EarlyInitRollback};
    }
    if (revoke_call) {
        run_revoke_hook(lock, *revoke_call);
    }
    return drain_live_slot_locked(lock, token.slot, token.generation, deadline);
}

RegistrationGuard ResourceOwnershipTable::begin_registration(const ResourceSpec& spec) {
    return RegistrationGuard(*this, reserve(spec));
}

BorrowGuard ResourceOwnershipTable::acquire_borrow(ResourceToken token,
                                                   const ResourceOwner* expected_owner,
                                                   bool throw_on_reject) {
    const auto tid = std::this_thread::get_id();
    std::lock_guard<std::mutex> lock(mutex_);
    if (token.domain_id != domain_id_) {
        if (throw_on_reject) {
            throw Failure{Error::StaleHandle, "Resource token belongs to another domain"};
        }
        return {};
    }
    auto* slot = find_live_locked(token);
    if (!slot) {
        if (throw_on_reject) {
            throw Failure{Error::StaleHandle, "Resource token is stale or already released"};
        }
        return {};
    }
    if (expected_owner && slot->spec.owner != *expected_owner) {
        if (throw_on_reject) {
            throw Failure{Error::StaleHandle, "Resource owner or generation mismatch"};
        }
        return {};
    }
    if (slot->state == ResourceState::Reserved) {
        if (throw_on_reject) {
            throw Failure{Error::WrongState, "Resource registration has not committed"};
        }
        return {};
    }
    if (phase_ != DomainPhase::Open || faulted_ || slot->state != ResourceState::Active) {
        if (throw_on_reject) {
            throw Failure{Error::StaleHandle, "Resource has been revoked or domain is closing"};
        }
        return {};
    }
    if (slot->in_flight_borrows == UINT32_MAX) {
        throw Failure{Error::LimitExceeded, "Too many in-flight resource borrows"};
    }
    add_holder_locked(*slot, tid, false);
    ++slot->in_flight_borrows;
    return BorrowGuard(*this, token, slot->spec.owner, slot->resource, tid);
}

BorrowGuard ResourceOwnershipTable::try_borrow(ResourceToken token) {
    return acquire_borrow(token, nullptr, false);
}

BorrowGuard ResourceOwnershipTable::try_borrow(ResourceToken token, ResourceOwner expected_owner) {
    return acquire_borrow(token, &expected_owner, false);
}

BorrowGuard ResourceOwnershipTable::borrow(ResourceToken token) {
    return acquire_borrow(token, nullptr, true);
}

BorrowGuard ResourceOwnershipTable::borrow(ResourceToken token, ResourceOwner expected_owner) {
    return acquire_borrow(token, &expected_owner, true);
}

CallbackGuard ResourceOwnershipTable::acquire_callback(ResourceToken token,
                                                       const ResourceOwner* expected_owner) {
    const auto tid = std::this_thread::get_id();
    std::lock_guard<std::mutex> lock(mutex_);
    if (has_callback_on_thread_locked(tid)) {
        return {};
    }
    if (phase_ != DomainPhase::Open || faulted_) {
        return {};
    }
    auto* slot = find_live_locked(token);
    if (!slot || slot->state != ResourceState::Active) {
        return {};
    }
    if (expected_owner && slot->spec.owner != *expected_owner) {
        return {};
    }
    if (slot->in_flight_callbacks == UINT32_MAX) {
        throw Failure{Error::LimitExceeded, "Too many in-flight resource callbacks"};
    }
    add_holder_locked(*slot, tid, true);
    ++slot->in_flight_callbacks;
    return CallbackGuard(*this, token, slot->spec.owner, slot->resource, tid);
}

CallbackGuard ResourceOwnershipTable::try_enter_callback(ResourceToken token) {
    return acquire_callback(token, nullptr);
}

CallbackGuard ResourceOwnershipTable::try_enter_callback(ResourceToken token,
                                                         ResourceOwner expected_owner) {
    return acquire_callback(token, &expected_owner);
}

bool ResourceOwnershipTable::dispatch_callback(
    ResourceToken token, void (*callback)(void* resource, void* data, std::uint64_t event),
    void* data, std::uint64_t event) {
    if (!callback) {
        throw Failure{Error::BadArgument, "Missing resource callback target"};
    }
    auto guard = try_enter_callback(token);
    if (!guard) {
        return false;
    }
    callback(guard.resource(), data, event);
    return true;
}

void ResourceOwnershipTable::exit_use(ResourceToken token, std::thread::id holder,
                                      bool is_callback) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    auto* slot = find_live_locked(token);
    if (!slot) {
        return;
    }
    if (is_callback && slot->in_flight_callbacks > 0) {
        --slot->in_flight_callbacks;
    } else if (!is_callback && slot->in_flight_borrows > 0) {
        --slot->in_flight_borrows;
    }
    remove_holder_locked(*slot, holder, is_callback);
    advance_to_drained_if_ready_locked(*slot);
    if (slot->in_flight_borrows == 0 && slot->in_flight_callbacks == 0) {
        cv_.notify_all();
    }
}

RevokeStatus ResourceOwnershipTable::request_revoke(ResourceToken token, ReleaseReason reason) {
    const auto tid = std::this_thread::get_id();
    std::unique_lock<std::mutex> lock(mutex_);
    if (token.domain_id != domain_id_) {
        return RevokeStatus::WrongDomain;
    }
    auto* slot = find_live_locked(token);
    if (!slot) {
        return RevokeStatus::StaleToken;
    }
    const bool allow_hook_now = !has_callback_on_thread_locked(tid) &&
                                !is_reentrant_for_slot_locked(*slot, tid);
    std::optional<RevokeCall> revoke_call;
    const bool transitioned = prepare_revoke_locked(token.slot, reason, allow_hook_now,
                                                    tid, revoke_call);
    if (revoke_call) {
        run_revoke_hook(lock, *revoke_call);
    }
    return transitioned ? RevokeStatus::Revoked : RevokeStatus::AlreadyRevoking;
}

bool ResourceOwnershipTable::confirm_quiescent(ResourceToken token) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto* slot = find_live_locked(token);
    if (!slot || slot->state != ResourceState::Revoking || slot->quiescent) {
        return false;
    }
    slot->quiescent = true;
    advance_to_drained_if_ready_locked(*slot);
    cv_.notify_all();
    return true;
}

bool ResourceOwnershipTable::confirm_release_completed(ResourceToken token) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto* slot = find_live_locked(token);
    if (!slot || slot->state != ResourceState::Releasing || !slot->release_completed_call) {
        return false;
    }
    retire_slot_locked(*slot, true);
    return true;
}

DrainStatus ResourceOwnershipTable::drain_resource(ResourceToken token,
                                                   std::chrono::milliseconds timeout) {
    const auto deadline = make_deadline(timeout);
    std::unique_lock<std::mutex> lock(mutex_);
    if (token.domain_id != domain_id_) {
        return DrainStatus::WrongDomain;
    }
    auto* slot = find_live_locked(token);
    if (!slot) {
        return DrainStatus::StaleToken;
    }
    if (slot->state == ResourceState::Active ||
        (slot->state == ResourceState::Reserved && !slot->revoke_requested)) {
        throw Failure{Error::WrongState, "Cannot drain a resource before revocation is requested"};
    }
    return drain_live_slot_locked(lock, token.slot, token.generation, deadline);
}

DrainStatus ResourceOwnershipTable::close_resource(ResourceToken token,
                                                   std::chrono::milliseconds timeout,
                                                   ReleaseReason reason) {
    const auto deadline = make_deadline(timeout);
    const auto tid = std::this_thread::get_id();
    std::unique_lock<std::mutex> lock(mutex_);
    if (token.domain_id != domain_id_) {
        return DrainStatus::WrongDomain;
    }
    auto* slot = find_live_locked(token);
    if (!slot) {
        return DrainStatus::StaleToken;
    }
    if (is_reentrant_for_slot_locked(*slot, tid) || has_callback_on_thread_locked(tid)) {
        // Still seal future admission if Active, but never deadlock or execute
        // teardown hooks from inside an active borrow or callback.
        std::optional<RevokeCall> unused;
        prepare_revoke_locked(token.slot, reason, false, tid, unused);
        return DrainStatus::Reentrant;
    }
    std::optional<RevokeCall> revoke_call;
    prepare_revoke_locked(token.slot, reason, true, tid, revoke_call);
    if (revoke_call) {
        run_revoke_hook(lock, *revoke_call);
    }
    return drain_live_slot_locked(lock, token.slot, token.generation, deadline);
}

void ResourceOwnershipTable::cancel_drain() {
    std::lock_guard<std::mutex> lock(mutex_);
    drain_canceled_ = true;
    cv_.notify_all();
}

void ResourceOwnershipTable::reset_drain_cancel() {
    std::lock_guard<std::mutex> lock(mutex_);
    drain_canceled_ = false;
}

bool ResourceOwnershipTable::drain_canceled() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return drain_canceled_;
}

OwnerDrainResult ResourceOwnershipTable::drain_owner_impl(ResourceOwner owner,
                                                          bool only_finalizer_opted_in,
                                                          ReleaseReason reason,
                                                          std::chrono::milliseconds timeout) {
    const auto deadline = make_deadline(timeout);
    if (!owner.is_valid()) {
        throw Failure{Error::BadArgument, "Invalid resource owner"};
    }
    const auto tid = std::this_thread::get_id();
    std::unique_lock<std::mutex> lock(mutex_);
    if (only_finalizer_opted_in && (phase_ != DomainPhase::Open || faulted_)) {
        throw Failure{Error::WrongState,
                      "Finalizer cleanup is forbidden while domain is closing or faulted"};
    }

    struct Tracked {
        std::uint32_t slot = 0;
        std::uint64_t generation = 0;
    };
    std::vector<Tracked> tracked;
    for (std::uint32_t i = 0; i < slots_.size(); ++i) {
        const auto& slot = slots_[i];
        if (slot.state == ResourceState::Free || slot.spec.owner != owner) {
            continue;
        }
        if (only_finalizer_opted_in && !slot.spec.allows_finalizer_cleanup) {
            continue;
        }
        tracked.push_back(Tracked{i, slot.generation});
    }

    OwnerDrainResult result{};
    result.matched = static_cast<std::uint32_t>(tracked.size());
    if (tracked.empty()) {
        result.status = DrainStatus::Released;
        return result;
    }

    const auto tally = [&] {
        result.released = 0;
        result.pending = 0;
        result.unknown = 0;
        for (const auto& item : tracked) {
            if (!slot_matches_locked(item.slot, item.generation)) {
                ++result.released;
                continue;
            }
            const auto& slot = slots_[item.slot];
            if (slot.state == ResourceState::Releasing && slot.release_completed_call) {
                ++result.unknown;
            } else {
                ++result.pending;
            }
        }
    };

    bool reentrant = has_callback_on_thread_locked(tid);
    if (!reentrant) {
        for (const auto& item : tracked) {
            if (slot_matches_locked(item.slot, item.generation) &&
                is_reentrant_for_slot_locked(slots_[item.slot], tid)) {
                reentrant = true;
                break;
            }
        }
    }
    if (reentrant) {
        for (const auto& item : tracked) {
            if (slot_matches_locked(item.slot, item.generation)) {
                std::optional<RevokeCall> unused;
                if (prepare_revoke_locked(item.slot, reason, false, tid, unused)) {
                    ++result.revoked;
                }
            }
        }
        tally();
        result.status = DrainStatus::Reentrant;
        return result;
    }

    for (;;) {
        bool did_work = false;
        for (const auto& item : tracked) {
            if (!slot_matches_locked(item.slot, item.generation)) {
                continue;
            }
            auto& slot = slots_[item.slot];
            if (slot.state == ResourceState::Active ||
                (slot.state == ResourceState::Reserved && !slot.revoke_requested) ||
                (slot.state == ResourceState::Revoking && !slot.revoke_hook_claimed &&
                 slot.spec.callbacks.on_revoke && slot.has_resource)) {
                std::optional<RevokeCall> revoke_call;
                if (prepare_revoke_locked(item.slot, reason, true, tid, revoke_call)) {
                    ++result.revoked;
                }
                if (revoke_call) {
                    run_revoke_hook(lock, *revoke_call);
                    did_work = true;
                    break;
                }
                if (slot_matches_locked(item.slot, item.generation) &&
                    slots_[item.slot].state == ResourceState::Drained) {
                    did_work = true;
                }
            }
        }
        if (did_work) {
            continue;
        }

        tally();
        if (result.pending == 0 && result.unknown == 0) {
            result.status = DrainStatus::Released;
            return result;
        }
        if (drain_canceled_) {
            result.status = DrainStatus::Canceled;
            return result;
        }

        bool claimed_release = false;
        for (const auto& item : tracked) {
            if (!slot_matches_locked(item.slot, item.generation)) {
                continue;
            }
            auto& slot = slots_[item.slot];
            advance_to_drained_if_ready_locked(slot);
            if (slot.state == ResourceState::Drained) {
                std::optional<ReleaseCall> release_call;
                claim_release_locked(item.slot, tid, release_call);
                if (release_call) {
                    run_release_hook(lock, *release_call);
                }
                claimed_release = true;
                break;
            }
        }
        if (claimed_release) {
            continue;
        }

        tally();
        if (result.pending == 0) {
            result.status = result.unknown > 0 ? DrainStatus::ReleaseUnknown : DrainStatus::Released;
            return result;
        }
        if (Clock::now() >= deadline) {
            result.status = DrainStatus::TimedOut;
            return result;
        }

        const auto pending_before_wait = result.pending;
        cv_.wait_until(lock, deadline, [&] {
            if (drain_canceled_) {
                return true;
            }
            std::uint32_t cur_pending = 0;
            for (const auto& item : tracked) {
                if (!slot_matches_locked(item.slot, item.generation)) {
                    continue;
                }
                const auto& slot = slots_[item.slot];
                if (slot.state == ResourceState::Active || slot.state == ResourceState::Drained) {
                    return true;
                }
                if (slot.state == ResourceState::Revoking && !slot.revoke_hook_claimed &&
                    slot.spec.callbacks.on_revoke && slot.has_resource) {
                    return true;
                }
                if (!(slot.state == ResourceState::Releasing && slot.release_completed_call)) {
                    ++cur_pending;
                }
            }
            return cur_pending < pending_before_wait;
        });
    }
}

OwnerDrainResult ResourceOwnershipTable::drain_owner(ResourceOwner owner,
                                                     std::chrono::milliseconds timeout,
                                                     ReleaseReason reason) {
    return drain_owner_impl(owner, false, reason, timeout);
}

OwnerDrainResult ResourceOwnershipTable::drain_owner_for_finalizer(
    const FinalizerCleanupTicket& ticket, std::chrono::milliseconds timeout) {
    if (!finalizer_opt_in_) {
        throw Failure{Error::Unsupported, "Finalizer resource cleanup is not authorized"};
    }
    if (ticket.domain_id != domain_id_) {
        throw Failure{Error::StaleHandle, "Finalizer cleanup ticket belongs to another domain"};
    }
    if (ticket.ticket_id == 0 || !ticket.owner.is_valid()) {
        throw Failure{Error::BadArgument, "Invalid finalizer cleanup ticket"};
    }
    return drain_owner_impl(ticket.owner, true, ReleaseReason::OwnerFinalized, timeout);
}

void ResourceOwnershipTable::request_close_domain() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (phase_ == DomainPhase::Open) {
        phase_ = DomainPhase::Closing;
    }
    cv_.notify_all();
}

void ResourceOwnershipTable::fault_domain() {
    std::lock_guard<std::mutex> lock(mutex_);
    faulted_ = true;
    if (phase_ == DomainPhase::Open) {
        phase_ = DomainPhase::Closing;
    }
    cv_.notify_all();
}

DrainStatus ResourceOwnershipTable::drain_domain(std::chrono::milliseconds timeout) {
    const auto deadline = make_deadline(timeout);
    const auto tid = std::this_thread::get_id();
    std::unique_lock<std::mutex> lock(mutex_);
    if (phase_ == DomainPhase::Closed) {
        return DrainStatus::Released;
    }
    if (phase_ == DomainPhase::Open) {
        phase_ = DomainPhase::Closing;
        cv_.notify_all();
    }
    if (is_reentrant_for_domain_locked(tid)) {
        return DrainStatus::Reentrant;
    }

    for (;;) {
        const auto close_reason = faulted_ ? ReleaseReason::DomainFault
                                           : ReleaseReason::DomainClose;
        bool did_revoke = false;
        for (std::uint32_t i = 0; i < slots_.size(); ++i) {
            auto& slot = slots_[i];
            if (slot.state == ResourceState::Active ||
                (slot.state == ResourceState::Revoking && !slot.revoke_hook_claimed &&
                 slot.spec.callbacks.on_revoke && slot.has_resource)) {
                std::optional<RevokeCall> revoke_call;
                prepare_revoke_locked(i, close_reason, true, tid, revoke_call);
                if (revoke_call) {
                    run_revoke_hook(lock, *revoke_call);
                    did_revoke = true;
                    break;
                }
            }
        }
        if (did_revoke) {
            continue;
        }

        if (drain_canceled_) {
            bool any_live = false;
            for (const auto& slot : slots_) {
                if (slot.state != ResourceState::Free) {
                    any_live = true;
                    break;
                }
            }
            if (!any_live) {
                phase_ = DomainPhase::Closed;
                cv_.notify_all();
                return DrainStatus::Released;
            }
            return DrainStatus::Canceled;
        }

        bool did_release = false;
        for (std::uint32_t i = 0; i < slots_.size(); ++i) {
            auto& slot = slots_[i];
            advance_to_drained_if_ready_locked(slot);
            if (slot.state == ResourceState::Drained) {
                std::optional<ReleaseCall> release_call;
                claim_release_locked(i, tid, release_call);
                if (release_call) {
                    run_release_hook(lock, *release_call);
                }
                did_release = true;
                break;
            }
        }
        if (did_release) {
            continue;
        }

        std::uint32_t live = 0;
        std::uint32_t unknown = 0;
        for (const auto& slot : slots_) {
            if (slot.state == ResourceState::Free) {
                continue;
            }
            ++live;
            if (slot.state == ResourceState::Releasing && slot.release_completed_call) {
                ++unknown;
            }
        }
        if (live == 0) {
            phase_ = DomainPhase::Closed;
            cv_.notify_all();
            return DrainStatus::Released;
        }
        if (live == unknown) {
            return DrainStatus::ReleaseUnknown;
        }
        if (Clock::now() >= deadline) {
            return DrainStatus::TimedOut;
        }

        cv_.wait_until(lock, deadline, [&] {
            if (drain_canceled_) {
                return true;
            }
            std::uint32_t cur_live = 0;
            std::uint32_t cur_unknown = 0;
            for (const auto& slot : slots_) {
                if (slot.state == ResourceState::Free) {
                    continue;
                }
                ++cur_live;
                if (slot.state == ResourceState::Active || slot.state == ResourceState::Drained) {
                    return true;
                }
                if (slot.state == ResourceState::Revoking && !slot.revoke_hook_claimed &&
                    slot.spec.callbacks.on_revoke && slot.has_resource) {
                    return true;
                }
                if (slot.state == ResourceState::Releasing && slot.release_completed_call) {
                    ++cur_unknown;
                }
            }
            return cur_live == 0 || cur_live == cur_unknown;
        });
    }
}

}  // namespace novaclr::vm
