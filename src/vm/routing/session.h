#ifndef NOVACLR_VM_ROUTING_SESSION_H
#define NOVACLR_VM_ROUTING_SESSION_H

#include "aot/bridge.h"

#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

namespace novaclr::dhe { class Analyzer; }

namespace novaclr::vm::routing {

enum class Reason { Reuse, Changed, Direct, Inline, Devirtualized, Folded };

struct Decision {
    Reason reason = Reason::Reuse;
    uint32_t trigger = 0;  // Baseline MethodDef token on the first causal path.
    uint32_t il_offset = 0;
};

struct Route {
    uint32_t baseline_token;
    uint32_t candidate_token;
    bool patchable;
    Decision decision;
};

// Only a trusted, same-process analysis can construct this descriptor.
// Keep both original images for full comparisons even on hash collisions.
class Plan {
public:
    const std::vector<Route>& routes() const noexcept { return routes_; }

private:
    friend class novaclr::dhe::Analyzer;
    friend class Session;
    Plan() = default;
    std::vector<uint8_t> baseline_;
    std::vector<uint8_t> candidate_;
    std::vector<Route> routes_;
    bool stable_calls_ = false;
};

struct Failure {
    const char* reason;
    uint32_t token = 0;
};

struct Event {
    uint32_t candidate_token;
    uint32_t baseline_token;  // Zero until observed inside the actual AOT entry.
};

struct Observation {
    Event* events;
    size_t capacity;
    size_t count = 0;
    bool incomplete = false;
};

// Internal startup experiment. One owner thread, one immutable publication,
// one selected business entry. Expiration cannot revive on address reuse.
class Session {
    struct State;
public:
    using Handle = std::weak_ptr<const State>;
    Session() = default;
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Failures throw Failure, metadata::ParseError or ir::Error before commit.
    void publish(const Plan& plan, const aot::Package& linked,
                 const metadata::Image& candidate, uint32_t entry_token);
    Handle handle() const;
    interp::Result invoke(const Handle& handle, const int32_t* args, uint32_t count,
                          Observation& observation) const;
    interp::Result invoke(const Handle& handle, const int32_t* args, uint32_t count) const;
    void close();

private:
    void check_owner() const;
    interp::Result execute(const Handle& handle, const int32_t* args, uint32_t count,
                           Observation* observation) const;
    const std::thread::id owner_ = std::this_thread::get_id();
    bool closed_ = false;
    std::shared_ptr<const State> active_;
};

}  // namespace novaclr::vm::routing

#endif
