#ifndef NOVACLR_PREPARE_MANAGED_PLAN_H
#define NOVACLR_PREPARE_MANAGED_PLAN_H

#include "prepare/call_plan.h"
#include "types/delegate_targets.h"

#include <set>

#define NOVACLR_HAS_PLATFORM_SYNC 1

namespace novaclr::prepare {

// Stack kinds determined by the element code alone. Void means the
// caller must check the signature (including nominal types) separately.
ir::Kind simple_element_kind(std::uint8_t element) noexcept;

// Requires a sealed, authenticated implementation directory. The plan owns
// checked IR. Symbol IDs remain scoped to the live instantiation table.
CallPlan plan_managed(types::InstantiationTable& table, types::MethodId entry,
                      PlanLimits limits = {}, const types::DelegateTargets& known = {},
                      const std::set<types::TypeId>& receivers = {},
                      const types::DelegateTargets& known_functions = {});

// One invocation, one sealed scope, and at most one authorized import.
// The binding stores method identity only. Callback code stays in the host.
CallPlan plan_host(types::InstantiationTable& table, types::MethodId entry,
                   types::Definition callback, const types::DelegateTargets& known = {},
                   PlanLimits limits = {}, const std::set<types::TypeId>& receivers = {},
                   const types::DelegateTargets& known_functions = {});

// Explicit opt-in options for internal lifetime planning (ADR-0032 Accepted).
// Default public hosts (plan_managed, plan_host, compile_calls, ncr_aot, ncr_query)
// never call plan_managed_lifetime or plan_host_lifetime and keep all lifetime,
// tracing, and experiment flags false.
struct LifetimePlanOptions {
    bool resource_key_experiment = false;
    bool com_absent_experiment = false;
};

// Opt-in planner for GC finalization, weak/dependent handles,
// ConditionalWeakTable, controlled PlatformEventTracing, R9 embedded manifest
// resources, and R9 deterministic platform/sync/empty-env execution.
CallPlan plan_managed_lifetime(types::InstantiationTable& table, types::MethodId entry,
                               PlanLimits limits = {}, const types::DelegateTargets& known = {},
                               const std::set<types::TypeId>& receivers = {},
                               LifetimePlanOptions options = {},
                               bool allow_tracing = false,
                               const types::DelegateTargets& known_functions = {},
                               bool allow_resources = false,
                               bool allow_platform_sync = false);

// Public R9 seal_profile typed-value entry planner. Always hard-codes
// LifetimePlanOptions{false, false}; experiment flags are never accepted.
CallPlan plan_host_lifetime(types::InstantiationTable& table, types::MethodId entry,
                            types::Definition callback, const types::DelegateTargets& known = {},
                            PlanLimits limits = {}, const std::set<types::TypeId>& receivers = {},
                            bool allow_tracing = false,
                            const types::DelegateTargets& known_functions = {},
                            bool allow_resources = false,
                            bool allow_platform_sync = false);

bool valid_host_callback(const CallPlan& plan, const ir::ManagedSite& site);

}  // namespace novaclr::prepare

#endif
