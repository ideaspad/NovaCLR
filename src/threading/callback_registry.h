#ifndef NOVACLR_THREADING_CALLBACK_REGISTRY_H
#define NOVACLR_THREADING_CALLBACK_REGISTRY_H

#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace novaclr::threading {

struct CallbackToken {
    std::uint64_t epoch;
    std::uint64_t serial;
    std::uint32_t slot;
};

enum class CallbackOwnership { Borrowed, Owned };

struct CallbackBinding {
    std::uint64_t root_id;
    std::uint64_t resource_id;
    CallbackOwnership ownership;
    bool can_confirm_quiescence;
    void (*notify)(void* data, std::uint64_t event);
    void* data;
};

enum class CallbackAction { Revoke, ReleaseOwned, RetireRoot };

struct CallbackWork {
    CallbackToken token;
    CallbackAction action;
    std::uint64_t root_id;
    std::uint64_t resource_id;
};

struct CallbackProgress {
    bool closing;
    std::uint32_t registrations;
    std::uint32_t awaiting_registration;
    std::uint32_t awaiting_revocation;
    std::uint32_t awaiting_release;
    std::uint32_t awaiting_retirement;
    std::uint64_t in_flight;

    bool drained() const { return closing && registrations == 0; }
};

// The creating thread must outlive its registry. The host routes by value,
// never through a slot address, and keeps this registry alive through drain
// and the return of all callers. Each context gets a fresh routing epoch.
class CallbackRegistry {
public:
    CallbackRegistry(std::uint64_t epoch, std::uint32_t capacity);

    // Reserve before publishing to the platform. Binding IDs denote independent
    // leases. The caller retains data through revocation and the last bridge
    // exit. Notifications start only after successful activation. Report false
    // only when registration failed with no outstanding external access.
    CallbackToken reserve(CallbackBinding binding);
    bool finish_registration(CallbackToken token, bool active);
    bool request_stop(CallbackToken token);
    void request_close();

    // Internal C++ notification only. Before touching the heap the caller must
    // obtain VM admission. A callback may request close but cannot run the pump.
    // A platform adapter must contain all exceptions before returning to C.
    bool dispatch(CallbackToken token, std::uint64_t event);

    // The owner claims each action once, performs it outside this lock, and
    // acknowledges completion. Unknown outcomes retain the original claim.
    // Revocation must cover queued events. Retirement requires GC permission.
    std::optional<CallbackWork> claim_work();
    bool confirm_revoked(CallbackToken token);
    bool confirm_released(CallbackToken token);
    bool confirm_retired(CallbackToken token);
    CallbackProgress progress() const;

private:
    enum class Phase { Free, Registering, Active, Revoking, Quiet, Releasing, Released, Retiring };
    struct Slot {
        CallbackBinding binding{};
        std::uint64_t serial = 0;
        std::uint32_t in_flight = 0;
        Phase phase = Phase::Free;
        bool stopping = false;
    };

    Slot* find(CallbackToken token);
    void require_owner() const;
    bool transition(CallbackToken token, Phase from, Phase to);
    struct Bridge;

    const std::uint64_t epoch_;
    const std::thread::id owner_;
    mutable std::mutex mutex_;
    std::vector<Slot> slots_;
    bool closing_ = false;
};

}  // namespace novaclr::threading

#endif
