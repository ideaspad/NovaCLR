#include "vm/routing/session.h"

#include <utility>

namespace novaclr::vm::routing {
namespace {

struct Invocation : aot::Trace {
    const std::vector<interp::Entry>& entries;
    Observation& log;

    Invocation(const std::vector<interp::Entry>& table, Observation& output)
        : entries(table), log(output) {
        on_aot = [](aot::Trace* trace, uint32_t token) noexcept {
            auto& record = static_cast<Invocation*>(trace)->log;
            if (!record.incomplete && record.count != 0) {
                record.events[record.count - 1].baseline_token = token;
            }
        };
    }

    static Invocation& get(void* data) noexcept {
        return *static_cast<Invocation*>(static_cast<aot::Trace*>(data));
    }
};

}  // namespace

struct Session::State {
    metadata::Image image;
    ir::Program program;
    std::vector<interp::Entry> entries;
};

void Session::check_owner() const {
    if (std::this_thread::get_id() != owner_) {
        throw Failure{"wrong owner"};
    }
}

void Session::publish(const Plan& plan, const aot::Package& linked,
                      const metadata::Image& candidate, uint32_t entry_token) {
    check_owner();
    if (active_ || closed_) {
        throw Failure{"publication closed"};
    }
    if (candidate.bytes != plan.candidate_) {
        throw Failure{"wrong candidate"};
    }
    const auto baseline = metadata::parse_image(plan.baseline_.data(), plan.baseline_.size());
    const auto& original = aot::generated();
    const size_t count = plan.routes_.size();
    if (!aot::compatible(linked, baseline) || !aot::compatible(original, baseline) ||
        linked.stable_calls != plan.stable_calls_ || original.stable_calls != plan.stable_calls_ ||
        linked.methods.size() != count || original.methods.size() != count) {
        throw Failure{"linked protocol"};
    }
    auto next = std::make_shared<State>();
    next->image = metadata::parse_image(candidate.bytes.data(), candidate.bytes.size());
    std::vector<const metadata::Method*> roots;
    for (const auto& method : next->image.methods) {
        roots.push_back(&method);
        if (method.token == entry_token) {
            std::swap(roots.front(), roots.back());
        }
    }
    if (roots.size() != count || roots.empty() || roots.front()->token != entry_token) {
        throw Failure{"missing entry", entry_token};
    }
    next->program = ir::compile(next->image, roots);
    std::vector<const metadata::Method*> old_roots;
    for (const auto& method : baseline.methods) {
        old_roots.push_back(&method);
    }
    const auto old = ir::compile(baseline, old_roots);
    constexpr uint32_t first = 0x06000001;
    std::vector<interp::Entry> bindings(count);
    std::vector<bool> seen(count);
    for (size_t i = 0; i < count; ++i) {
        const auto& bridge = linked.methods[i];
        const auto& generated = original.methods[i];
        const size_t index = bridge.token - first;
        if (index >= count || seen[index] || !bridge.entry || bridge.entry != generated.entry ||
            !aot::matches(bridge, old.functions[index]) ||
            !aot::matches(generated, old.functions[index])) {
            throw Failure{"linked bridge", bridge.token};
        }
        seen[index] = true;
        const auto& slot = plan.routes_[index];
        if (slot.decision.reason == Reason::Reuse) {
            bindings[slot.candidate_token - first] = bridge.entry;
        }
    }
    for (const auto& function : next->program.functions) {
        next->entries.push_back(bindings[function.method->token - first]);
    }
    // No fallible operations after this point. The owner cannot observe a prefix.
    active_ = std::move(next);
}

Session::Handle Session::handle() const {
    check_owner();
    return active_;
}

interp::Result Session::invoke(const Handle& handle, const int32_t* args, uint32_t count,
                               Observation& observation) const {
    return execute(handle, args, count, &observation);
}

interp::Result Session::invoke(const Handle& handle, const int32_t* args, uint32_t count) const {
    return execute(handle, args, count, nullptr);
}

interp::Result Session::execute(const Handle& handle, const int32_t* args, uint32_t count,
                                Observation* observation) const {
    check_owner();
    if (!active_ || handle.lock() != active_) {
        throw Failure{"stale handle"};
    }
    Observation unused{};
    auto& output = observation ? *observation : unused;
    output.count = 0;
    output.incomplete = false;
    Invocation invocation(active_->entries, output);
    interp::Options options;
    options.user = static_cast<aot::Trace*>(&invocation);
    options.select = [](void* user, const ir::Program&, uint32_t index) {
        return Invocation::get(user).entries[index];
    };
    if (!observation) {
        invocation.on_aot = nullptr;
        return interp::execute(active_->program, args, count, options);
    }
    options.on_enter = [](void* user, const metadata::Method& method, uint32_t) noexcept {
        auto& log = Invocation::get(user).log;
        if (log.count < log.capacity && log.events) {
            log.events[log.count++] = {method.token, 0};
        } else {
            log.incomplete = true;
        }
    };
    return interp::execute(active_->program, args, count, options);
}

void Session::close() {
    check_owner();
    closed_ = true;
    active_.reset();
}

}  // namespace novaclr::vm::routing
