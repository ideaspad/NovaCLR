#ifndef NOVACLR_VM_TYPED_THREAD_STATIC_SLOTS_H
#define NOVACLR_VM_TYPED_THREAD_STATIC_SLOTS_H

#include "vm/typed/plan.h"

#include <cstdint>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {

// Keep an index per image for scalar and managed reference slots so that
// thread teardown never needs to find or mutate a VM, even if it is gone.
class ThreadStaticSlots {
    using Key = std::vector<uint64_t>;
    struct Lifetime {};
    struct Owner {
        std::weak_ptr<const Lifetime> lifetime;
        std::vector<Key> keys;
        uint32_t current_object = 0;
    };

    static const std::shared_ptr<const Lifetime>& current_lifetime() {
        static thread_local const auto live = std::make_shared<const Lifetime>();
        return live;
    }

public:
    // Thread objects carry a non-recycled managed ID. Only this image-local
    // weak token is needed to tell a still-running owner from an exited one.
    // A managed reference to a Thread must not keep its owner running.
    bool observe(uint32_t thread) {
        if (!thread || (owners_.size() >= 65536 && !owners_.count(thread))) return false;
        owners_[thread].lifetime = current_lifetime();
        return true;
    }

    // t_currentThread is published by stsfld, separately from observing
    // liveness. Unrelated [ThreadStatic] fields may already own this key.
    uint32_t current_object(uint32_t thread) const {
        const auto owner = owners_.find(thread);
        return owner != owners_.end() && owner->second.lifetime.lock() == current_lifetime()
            ? owner->second.current_object : 0;
    }

    bool publish_object(uint32_t thread, uint32_t object) {
        const auto owner = owners_.find(thread);
        if (!object || owner == owners_.end() || owner->second.lifetime.lock() != current_lifetime() ||
            owner->second.current_object) return false;
        owner->second.current_object = object;
        return true;
    }

    bool alive(uint32_t thread) const {
        const auto found = owners_.find(thread);
        return found != owners_.end() && !found->second.lifetime.expired();
    }

    // All persistent keys share the same ID space. After releasing a hole,
    // even an ordinary field or a new .cctor must consume a free ID first.
    uint32_t insert(StaticState& state, Key key, uint32_t thread) {
        const auto id = free_.empty() ? 0xff000000u + static_cast<uint32_t>(state.closed_keys.size())
                                      : free_.back();
        const auto entry = state.closed_keys.emplace(std::move(key), id);
        if (!entry.second) return entry.first->second;
        if (thread) {
            try {
                // This token observes native thread lifetime only. The key's
                // identity comes from AppDomainState::managed_thread_id().
                auto& owner = owners_[thread];
                owner.lifetime = current_lifetime();
                owner.keys.push_back(entry.first->first);
            } catch (...) {
                state.closed_keys.erase(entry.first);
                throw;
            }
        }
        if (!free_.empty()) free_.pop_back();
        return id;
    }

    // Called with exclusive execution rights, before the next invocation.
    // Look up only the exiting owner's keys, never scan unrelated statics.
    template<class Value, class Values>
    void reclaim(StaticState& state, std::map<uint32_t, Value>& references, Values& values,
                 std::map<uint32_t, uint32_t>* thread_owners = nullptr) {
        for (auto it = owners_.begin(); it != owners_.end();) {
            if (!it->second.lifetime.expired()) {
                ++it;
                continue;
            }
            const auto& keys = it->second.keys;
            free_.reserve(free_.size() + keys.size());
            for (const auto& key : keys) {
                const auto slot = state.closed_keys.find(key);
                if (slot == state.closed_keys.end()) continue;
                const auto id = slot->second;
                state.integers.erase(id);
                state.wide_bits.erase(id);
                // Drop only this root. Other live threads and shared fields
                // can still point at the object. GC decides its lifetime.
                references.erase(id);
                if (thread_owners) thread_owners->erase(id);
                values.erase(id);
                state.closed_keys.erase(slot);
                free_.push_back(id);
            }
            it = owners_.erase(it);
        }
    }

private:
    std::map<uint32_t, Owner> owners_;
    std::vector<uint32_t> free_;
};

}  // namespace novaclr::vm::typed
#endif
