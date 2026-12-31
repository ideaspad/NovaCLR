#ifndef NOVACLR_PREPARE_DISPATCH_PLAN_H
#define NOVACLR_PREPARE_DISPATCH_PLAN_H

#include "bcl/net10/generic_factory.h"
#include "ir/checked.h"
#include "types/delegate_targets.h"
#include "types/dispatch_map.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace novaclr::prepare {

struct VirtualEdge {
    types::MethodId caller;
    std::uint32_t il_offset;
    types::MethodId declaration;
    types::TypeId receiver;
    types::DispatchTarget target;
    std::vector<ir::Fact> inputs;
    bool added; // False on a weaker observation of an existing edge.
    types::TypeId delegate_owner = 0; // ldvirtftn binds, Invoke consumes.
    std::uint32_t token = 0; // Symbolic call token in the original caller's image.
};

// Scoped to the owning call plan. No metadata lookup, fallback or preparation
// in the VM. The caller has already evaluated arguments and checked for null.
class DispatchPlan {
public:
    types::DispatchTarget select(types::MethodId caller, std::uint32_t il_offset,
                                 types::MethodId declaration, types::TypeId receiver) const;
    bool empty() const noexcept { return targets_.empty(); }
    // For offline enumeration only. Remap local IDs to stable symbols before serialization.
    const auto& targets() const noexcept { return targets_; }
    // A load binds an identity. Only an Invoke of the corresponding closed
    // delegate can require its body, always without creation-site facts.
    const auto& invoked_delegates() const noexcept { return delegate_invocations_; }
    const auto& delegate_targets() const noexcept { return delegate_targets_; }
    bool has_delegate(types::TypeId owner, types::MethodId target) const noexcept;
    void include_delegate(types::TypeId owner, types::MethodId target);
    bool supports_delegates(const types::DelegateTargets& known) const noexcept;
    // Closed static managed function-pointer targets keyed by interned 0x1b signature TypeId.
    const auto& invoked_functions() const noexcept { return function_invocations_; }
    const auto& function_targets() const noexcept { return function_targets_; }
    bool has_function(types::TypeId signature, types::MethodId target) const noexcept;
    void include_function(types::TypeId signature, types::MethodId target);
    void invoke_function(types::TypeId signature);
    bool supports_functions(const types::DelegateTargets& known) const noexcept;
    // False if a newly instantiated type in this scope can enter through an
    // external storage or parameter bound and reach an open virtual site
    // without a prepared target. Returns true immediately when no open
    // external site exists.
    bool supports_receivers(types::InstantiationTable& table,
                            const std::set<types::TypeId>& known) const;
    std::uint64_t retained_bytes() const noexcept;
    bool bind_factory(types::InstantiationTable& table, types::MethodId caller,
                      const std::vector<ir::Fact>& inputs);
    const bcl::net10::GenericFactory* factory(types::MethodId caller) const noexcept {
        if (!caller) return nullptr;
        const auto it = factories_.find(caller);
        return it == factories_.end() ? nullptr : &it->second;
    }

private:
    friend class DispatchClosure;
    struct OpenSite {
        types::MethodId caller;
        std::uint32_t il_offset;
        types::MethodId declaration;
        types::TypeId constraint;
        types::TypeId bound;
    };
    std::map<types::MethodId, bcl::net10::GenericFactory> factories_;
    using Key = std::tuple<types::MethodId, std::uint32_t, types::MethodId, types::TypeId>;
    std::map<Key, types::DispatchTarget> targets_;
    std::map<types::MethodId, types::Definition> callers_;
    types::DelegateTargets delegate_targets_;
    std::set<types::TypeId> delegate_invocations_;
    types::DelegateTargets function_targets_;
    std::set<types::TypeId> function_invocations_;
    std::set<types::TypeId> external_bounds_;
    std::vector<OpenSite> open_sites_;
    std::set<types::TypeId> observed_known_;
    bool pending_initializer_exception_ = false;
};

// One builder for a whole finite managed plan. After every successful
// verification enqueue the returned implementations, including those for
// earlier callers newly matched by this method's allocations. On failure
// discard the builder and its destination plan as one preparation attempt.
class DispatchClosure {
public:
    explicit DispatchClosure(const std::set<types::TypeId>* known = nullptr,
                             types::MethodId entry = 0) noexcept
        : known_(known), entry_(entry) {}
    struct Budget {
        std::uint32_t pairs;
        std::size_t facts;
    };
    Budget remaining() const noexcept { return {remaining_pairs_, remaining_facts_}; }
    // Rebuilding a proof must not refill work consumed by an earlier pass.
    void restrict_budget(Budget budget) noexcept {
        if (budget.pairs < remaining_pairs_) remaining_pairs_ = budget.pairs;
        if (budget.facts < remaining_facts_) remaining_facts_ = budget.facts;
    }
    using CallToken = std::uint32_t (*)(void* context, std::uint32_t il_offset);
    std::vector<VirtualEdge> observe(types::InstantiationTable& table, types::MethodId caller,
                                     const ir::CheckedMethod& checked, DispatchPlan& plan,
                                     void* context = nullptr, CallToken token = nullptr);
    void finish() const;
    void finish(DispatchPlan& plan) const;

private:
    struct Site {
        types::MethodId caller;
        std::uint32_t il_offset;
        types::MethodId declaration;
        types::TypeId constraint;
        types::TypeId bound;
        types::TypeId exact; // Conditional on a non-null receiver at this call.
        std::uint32_t token;
        types::Definition source;
        std::vector<ir::Fact> inputs;
        bool direct;
        bool function_load;
        types::TypeId delegate_owner;
        bool matched;
    };

    const std::set<types::TypeId>* known_ = nullptr;
    types::MethodId entry_ = 0;
    bool entry_observed_ = false;
    bool external_active_ = false;
    bool pending_initializer_exception_ = false;
    std::set<types::TypeId> external_bounds_;
    std::set<types::TypeId> indirect_bounds_;
    std::set<types::TypeId> receivers_;
    using Location = std::pair<types::MethodId, std::uint32_t>;
    std::map<Location, std::size_t> seen_;
    std::vector<Site> sites_;
    std::uint32_t remaining_pairs_ = 262144;
    std::size_t remaining_facts_ = 1u << 20;
};

}  // namespace novaclr::prepare

#endif
