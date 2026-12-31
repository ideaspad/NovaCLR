#include "callback_registry.h"

#include "base/kernel.h"

namespace novaclr::threading {
namespace {

thread_local const CallbackRegistry* current_bridge = nullptr;

}  // namespace

// Slots never move. Quiet cannot advance to cleanup while this guard exists.
struct CallbackRegistry::Bridge {
    CallbackRegistry& registry;
    Slot& slot;

    Bridge(CallbackRegistry& owner, Slot& admitted) : registry(owner), slot(admitted) {
        current_bridge = &owner;
    }

    ~Bridge() {
        current_bridge = nullptr;
        std::lock_guard<std::mutex> lock(registry.mutex_);
        --slot.in_flight;
    }

    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;
};

CallbackRegistry::CallbackRegistry(std::uint64_t epoch, std::uint32_t capacity)
    : epoch_(epoch), owner_(std::this_thread::get_id()) {
    if (!epoch || !capacity) {
        throw Failure{Error::BadArgument, "Invalid callback context or capacity"};
    }
    slots_.resize(capacity);
}

void CallbackRegistry::require_owner() const {
    if (current_bridge || owner_ != std::this_thread::get_id()) {
        throw Failure{Error::WrongState, "Callback operation requires the outer owner thread"};
    }
}

CallbackRegistry::Slot* CallbackRegistry::find(CallbackToken token) {
    if (token.epoch != epoch_ || token.slot >= slots_.size()) {
        return nullptr;
    }
    auto& slot = slots_[token.slot];
    return slot.phase != Phase::Free && slot.serial == token.serial ? &slot : nullptr;
}

CallbackToken CallbackRegistry::reserve(CallbackBinding binding) {
    require_owner();
    if (!binding.root_id || !binding.resource_id || !binding.notify ||
        (binding.ownership != CallbackOwnership::Owned && binding.ownership != CallbackOwnership::Borrowed)) {
        throw Failure{Error::BadArgument, "Invalid callback binding"};
    }
    if (!binding.can_confirm_quiescence) {
        throw Failure{Error::Unsupported, "Callback provider cannot confirm queued event quiescence"};
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (closing_) {
        throw Failure{Error::WrongState, "Callback admission closed"};
    }
    std::uint32_t index = UINT32_MAX;
    for (std::uint32_t i = 0; i < slots_.size(); ++i) {
        const auto& slot = slots_[i];
        if (slot.phase == Phase::Free) {
            if (index == UINT32_MAX && slot.serial != UINT64_MAX) {
                index = i;
            }
        } else if (binding.root_id == slot.binding.root_id || binding.resource_id == slot.binding.resource_id) {
            throw Failure{Error::BadArgument, "Callback lease already registered"};
        }
    }
    if (index == UINT32_MAX) {
        throw Failure{Error::LimitExceeded, "Callback registration capacity exhausted"};
    }
    auto& slot = slots_[index];
    slot.binding = binding;
    slot.phase = Phase::Registering;
    return {epoch_, ++slot.serial, index};
}

bool CallbackRegistry::transition(CallbackToken token, Phase from, Phase to) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto* slot = find(token);
    if (!slot || slot->phase != from) {
        return false;
    }
    slot->phase = to;
    return true;
}

bool CallbackRegistry::finish_registration(CallbackToken token, bool active) {
    return transition(token, Phase::Registering, active ? Phase::Active : Phase::Quiet);
}

bool CallbackRegistry::request_stop(CallbackToken token) {
    require_owner();
    std::lock_guard<std::mutex> lock(mutex_);
    auto* slot = find(token);
    if (!slot) {
        return false;
    }
    slot->stopping = true;
    return true;
}

void CallbackRegistry::request_close() {
    if (current_bridge != this) {
        require_owner();
    }
    std::lock_guard<std::mutex> lock(mutex_);
    closing_ = true;
}

bool CallbackRegistry::dispatch(CallbackToken token, std::uint64_t event) {
    if (current_bridge) {
        return false;
    }
    Slot* slot;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        slot = find(token);
        if (!slot || closing_ || slot->stopping || slot->phase != Phase::Active) {
            return false;
        }
        if (slot->in_flight == UINT32_MAX) {
            throw Failure{Error::LimitExceeded, "Too many in-flight callbacks"};
        }
        ++slot->in_flight;
    }
    Bridge guard(*this, *slot);
    slot->binding.notify(slot->binding.data, event);
    return true;
}

std::optional<CallbackWork> CallbackRegistry::claim_work() {
    require_owner();
    std::lock_guard<std::mutex> lock(mutex_);
    for (std::uint32_t i = 0; i < slots_.size(); ++i) {
        auto& slot = slots_[i];
        CallbackAction action;
        if (slot.phase == Phase::Active && (slot.stopping || closing_)) {
            action = CallbackAction::Revoke;
            slot.phase = Phase::Revoking;
        } else if (slot.phase == Phase::Quiet && !slot.in_flight &&
                   slot.binding.ownership == CallbackOwnership::Owned) {
            action = CallbackAction::ReleaseOwned;
            slot.phase = Phase::Releasing;
        } else if ((slot.phase == Phase::Quiet && !slot.in_flight) || slot.phase == Phase::Released) {
            action = CallbackAction::RetireRoot;
            slot.phase = Phase::Retiring;
        } else {
            continue;
        }
        return CallbackWork{{epoch_, slot.serial, i}, action, slot.binding.root_id, slot.binding.resource_id};
    }
    return std::nullopt;
}

bool CallbackRegistry::confirm_revoked(CallbackToken token) {
    return transition(token, Phase::Revoking, Phase::Quiet);
}

bool CallbackRegistry::confirm_released(CallbackToken token) {
    return transition(token, Phase::Releasing, Phase::Released);
}

bool CallbackRegistry::confirm_retired(CallbackToken token) {
    require_owner();
    std::lock_guard<std::mutex> lock(mutex_);
    auto* slot = find(token);
    if (!slot || slot->phase != Phase::Retiring) {
        return false;
    }
    slot->binding = {};
    slot->stopping = false;
    slot->phase = Phase::Free;
    return true;
}

CallbackProgress CallbackRegistry::progress() const {
    std::lock_guard<std::mutex> lock(mutex_);
    CallbackProgress result{};
    result.closing = closing_;
    for (const auto& slot : slots_) {
        if (slot.phase == Phase::Free) {
            continue;
        }
        ++result.registrations;
        result.in_flight += slot.in_flight;
        switch (slot.phase) {
        case Phase::Registering: ++result.awaiting_registration; break;
        case Phase::Revoking: ++result.awaiting_revocation; break;
        case Phase::Releasing: ++result.awaiting_release; break;
        case Phase::Retiring: ++result.awaiting_retirement; break;
        default: break;
        }
    }
    return result;
}

}  // namespace novaclr::threading
