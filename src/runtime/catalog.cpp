#include "catalog.h"

#include "bcl/net10/resource_services.h"
#include "bcl/net10/tracing_services.h"
#include "call_driver.h"
#include "cooperative_driver.h"
#include "host_values.h"
#include "interp/slot_machine.h"
#include "lifecycle.h"
#include "loader/catalog_image.h"
#include "metadata/cli_image.h"
#include "prepare/call_plan.h"
#include "prepare/managed_plan.h"
#include "scalar_backend.h"
#include "static_binding.h"
#include "threading/timer_producer.h"
#include "tracing_session.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <set>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace novaclr::runtime {
namespace {

constexpr std::uint64_t image_tag = UINT64_C(2) << 56;
constexpr std::uint64_t method_tag = UINT64_C(3) << 56;
constexpr std::uint64_t value_method_tag = UINT64_C(6) << 56;
constexpr std::uint64_t serial_mask = (UINT64_C(1) << 56) - 1;
constexpr std::uint32_t mib = 1024 * 1024;
constexpr std::uint32_t max_image_bytes = 64 * mib;
constexpr std::uint32_t max_input_bytes = 256 * mib;
constexpr std::uint32_t max_ordinary_images = 64;
constexpr std::uint32_t max_code_bytes = 64 * mib;
constexpr std::uint64_t step_limit = 1000000;

#define NOVACLR_HAS_PROFILED_RUNTIME NOVACLR_HAS_WINDOWS_TIMER

#if NOVACLR_HAS_WINDOWS_TIMER
constexpr std::uint64_t request_tag = UINT64_C(4) << 56;
std::uint64_t last_request = 0;

// Unified cooperative runtime session (R7 timers + R9 Phase C1/C2 lifetime &
// controlled platform tracing). Declaration order is strictly load-bearing so
// reverse C++ destruction tears down tracing -> producer -> finalizers ->
// registry -> driver before Domain::statics and Domain::managed.
struct RuntimeSession {
    RuntimeSession(std::uint64_t epoch, vm::StaticState& statics, ManagedServices* services,
                   std::uint32_t extra_gate_slots = 0)
        : driver(epoch, 1, statics, services, extra_gate_slots), registry(epoch, 1) {}

    CooperativeDriver driver;
    threading::CallbackRegistry registry;
    std::unique_ptr<FinalizerExecutor> finalizers;
    std::unique_ptr<threading::TimerProducer> producer;
    std::unique_ptr<TracingSession> tracing;
    threading::CompletionTicket ticket{};
    std::uint64_t request = 0;
    bool timer_started = false;
    bool closing = false;
};
#endif

// Decode only enough to check well-formedness. Metadata identifiers compare
// by original bytes, without normalization or locale-dependent case folding.
std::string_view identifier(Bytes text, std::uint32_t max_bytes) {
    if (!text.data || !text.size || text.size > max_bytes) {
        throw Failure{Error::BadArgument, "Invalid identifier length"};
    }
    for (std::uint32_t i = 0; i < text.size;) {
        const auto a = text.data[i++];
        if (a > 0 && a < 128) {
            continue;
        }
        if (a < 0xc2 || a > 0xf4) {
            throw Failure{Error::BadArgument, "Invalid identifier byte"};
        }
        const unsigned extra = a < 0xe0 ? 1 : a < 0xf0 ? 2 : 3;
        if (extra > text.size - i) {
            throw Failure{Error::BadArgument, "Truncated UTF-8"};
        }
        const auto b = text.data[i];
        if ((a == 0xe0 && b < 0xa0) || (a == 0xed && b > 0x9f) ||
            (a == 0xf0 && b < 0x90) || (a == 0xf4 && b > 0x8f)) {
            throw Failure{Error::BadArgument, "Invalid UTF-8 scalar"};
        }
        for (unsigned j = 0; j < extra; ++j) {
            if ((text.data[i++] & 0xc0) != 0x80) {
                throw Failure{Error::BadArgument, "Invalid UTF-8 continuation"};
            }
        }
    }
    return {reinterpret_cast<const char*>(text.data), text.size};
}

struct ManagedDomain {
    explicit ManagedDomain(types::InstantiationTable& types)
        : layouts(types), heap(types, layouts), services{types, layouts, heap} {}

    types::LayoutTable layouts;
    vm::ManagedHeap heap;
    ManagedServices services;
};

using Program = std::variant<ScalarProgram, CallProgram>;

struct Domain {
    Domain(std::vector<const metadata::CliImage*> images,
           const std::vector<const loader::FrameworkInput*>& grants)
        : scope(std::move(images), grants), types(scope) {
        if (!grants.empty()) {
            if (!scope.core_library()) {
                throw Failure{Error::ResolutionFailed, "An authenticated CoreLib is required"};
            }
            managed = std::make_unique<ManagedDomain>(types);
        }
    }

    types::BindingScope scope;
    types::InstantiationTable types;
    std::unique_ptr<ManagedDomain> managed;
    vm::StaticState statics;
    // This program is immutable until retirement, including across ordinary
    // cache eviction. Its methods use the same type and static storage.
    std::unique_ptr<Program> pinned;
    std::uint64_t pinned_bytes = 0;
    std::uint64_t finalizer_bytes = 0;
    std::uint64_t finalizer_entries = 0;
    std::uint32_t profile_caps = 0;
    ProfileConfig profile_config{};
    std::optional<bcl::net10::TracingLayouts> tracing_layouts;
#if NOVACLR_HAS_WINDOWS_TIMER
    std::unique_ptr<RuntimeSession> session;
#endif
};

struct Method {
    std::uint32_t image_index;
    std::uint32_t token;
    std::uint32_t arity;
    std::unique_ptr<Program> program;
    std::vector<std::uint32_t> kinds;
};

struct Catalog {
    bool sealed = false;
    std::uint32_t input_bytes = 0;
    std::uint32_t framework_images = 0;
    CacheState cache;
    std::vector<loader::CatalogImage> images;
    std::unique_ptr<Domain> domain;
    std::vector<Method> methods;
    std::unordered_map<std::uint64_t, std::uint32_t> entries;
};

// Only one generation can own either range. Never recycle a number after
// close, even if a later catalog is populated in exactly the same order.
Catalog catalog;
std::uint64_t first_image = 1;
std::uint64_t first_method = 1;

std::uint32_t check_handle(std::uint64_t value, std::uint64_t tag, std::uint64_t first,
                           std::size_t count) {
    const auto serial = value & serial_mask;
    if ((value & ~serial_mask) != tag || serial == 0) {
        throw Failure{Error::BadArgument, "Invalid handle class or generation"};
    }
    if (serial < first || serial - first >= count) {
        throw Failure{Error::StaleHandle, "Handle outside the active catalog"};
    }
    return static_cast<std::uint32_t>(serial - first);
}

void load(Operation& op) {
    if (catalog.sealed) {
        throw Failure{Error::WrongState, "Catalog already sealed"};
    }
    const bool framework = op.action == Action::LoadFramework;
    const bool full = framework ? catalog.framework_images >= loader::FrameworkInput::package_count
                                : catalog.images.size() - catalog.framework_images >= max_ordinary_images;
    if (full || op.input.size > max_image_bytes ||
        op.input.size > max_input_bytes - catalog.input_bytes ||
        first_image + catalog.images.size() > serial_mask) {
        throw Failure{Error::LimitExceeded, "Image capacity exceeded"};
    }
    loader::CatalogImage image(op.input, framework);
    for (const auto& item : catalog.images) {
        if (item->assembly_name() == image->assembly_name()) {
            throw Failure{Error::ResolutionFailed, "Duplicate assembly name"};
        }
    }
    catalog.images.push_back(std::move(image));
    if (framework) {
        ++catalog.framework_images;
    }
    catalog.input_bytes += op.input.size;
    op.image = image_tag | (first_image + catalog.images.size() - 1);
}

void seal(Operation& op) {
    if (catalog.sealed || catalog.images.empty()) {
        throw Failure{Error::WrongState, "Expected a populated open catalog"};
    }
    for (std::size_t i = 0; i < catalog.images.size(); ++i) {
        op.image = image_tag | (first_image + i);
#if defined(__wasm32__)
        catalog.images[i]->check_target_wasm32();
#elif defined(_M_X64) || defined(__x86_64__)
        catalog.images[i]->check_target_x64();
#else
        throw Failure{Error::Unsupported, "Target has no published scalar profile"};
#endif
    }
    std::vector<const metadata::CliImage*> inputs;
    std::vector<const loader::FrameworkInput*> grants;
    inputs.reserve(catalog.images.size());
    for (const auto& image : catalog.images) {
        inputs.push_back(image.get());
        if (image.grant()) {
            grants.push_back(image.grant());
        }
    }
    auto candidate = std::make_unique<Domain>(std::move(inputs), grants);
    if (op.package_id) {
        op.image = 0;
#if (defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__)) && !defined(_M_ARM64EC)) || \
    (defined(__EMSCRIPTEN__) && defined(__wasm32__))
        try {
            auto program = bind_static(candidate->types, candidate->statics, op.package_id);
            candidate->pinned_bytes = sizeof(Program) + retained_bytes(program);
            if (candidate->pinned_bytes > max_code_bytes) {
                throw Failure{Error::LimitExceeded, "Static package exceeds cache limit"};
            }
            candidate->pinned = std::make_unique<Program>(std::move(program));
        } catch (const Failure& error) {
            if (error.image_index < catalog.images.size()) {
                op.image = image_tag | (first_image + error.image_index);
            }
            throw;
        }
        ++catalog.cache.publications;
        ++catalog.cache.entries;
        catalog.cache.retained_bytes = candidate->pinned_bytes;
#else
        throw Failure{Error::Unsupported, "Target has no static package profile"};
#endif
    }
    catalog.domain = std::move(candidate);
    catalog.sealed = true;
}

#if NOVACLR_HAS_PROFILED_RUNTIME
void stage_finalizers_impl(Domain& domain, const prepare::CallPlan* plan,
                           std::uint64_t remaining_budget) {
    if (!domain.profile_caps || !domain.session || !domain.session->finalizers || !domain.managed) {
        return;
    }
    auto& finalizers = *domain.session->finalizers;
    auto& managed = *domain.managed;
    const bool allow_tracing = (domain.profile_caps & profile_cap_platform_event_tracing) != 0;

    std::vector<types::TypeId> pending_types;
    std::set<types::TypeId> seen_types;
    std::set<types::TypeId> staged_receivers = managed.heap.known_receivers();
    auto enqueue_type = [&](types::TypeId type) {
        if (!type) return;
        const auto fin = managed.layouts.finalizable_object_data(type).finalizer;
        if (fin && seen_types.insert(type).second) {
            pending_types.push_back(type);
        }
    };
    auto collect_from_plan = [&](const prepare::CallPlan& p) {
        bool saw_tracing_site = false;
        for (const auto& method : p.methods) {
            for (const auto& site : method.checked.sites) {
                if (site.op == ir::ManagedOp::NewObject &&
                    site.binding.owner.kind == ir::Kind::Ref && site.binding.owner.type) {
                    staged_receivers.insert(site.binding.owner.type);
                    enqueue_type(site.binding.owner.type);
                } else if (allow_tracing && bcl::net10::is_tracing_service_tag(site.binding.service)) {
                    saw_tracing_site = true;
                    if (bcl::net10::tracing_service_from_tag(site.binding.service) ==
                            bcl::net10::TracingService::NewProviderWeakRef &&
                        site.result.kind == ir::Kind::Ref && site.result.type) {
                        staged_receivers.insert(site.result.type);
                        enqueue_type(site.result.type);
                    }
                }
            }
        }
        if (allow_tracing && saw_tracing_site && domain.tracing_layouts) {
            const auto& tl = *domain.tracing_layouts;
            if (tl.override_event_provider) staged_receivers.insert(tl.override_event_provider);
            if (tl.etw_event_provider) staged_receivers.insert(tl.etw_event_provider);
            if (tl.eventpipe_event_provider) staged_receivers.insert(tl.eventpipe_event_provider);
            if (tl.weak_ref_event_provider) staged_receivers.insert(tl.weak_ref_event_provider);
            enqueue_type(tl.override_event_provider);
            enqueue_type(tl.weak_ref_event_provider);
        }
    };

    if (plan) {
        collect_from_plan(*plan);
    }

    const auto stale_methods = finalizers.stale_finalizer_methods();
    if (pending_types.empty() && stale_methods.empty()) {
        return;
    }

    std::unordered_map<types::MethodId, CallProgram> staged_new;
    std::vector<std::pair<types::TypeId, types::MethodId>> staged_bindings;
    std::vector<std::pair<types::MethodId, CallProgram>> staged_refreshes;
    std::set<types::MethodId> refreshing(stale_methods.begin(), stale_methods.end());
    std::uint64_t staged_bytes = 0;

    auto charge_bytes = [&](std::uint64_t bytes) {
        if (bytes > remaining_budget || staged_bytes > remaining_budget - bytes) {
            throw Failure{Error::LimitExceeded, "Finalizer program exceeds code storage limit"};
        }
        staged_bytes += bytes;
    };

    for (const auto stale_method : stale_methods) {
        const auto fplan = prepare::plan_managed_lifetime(
            domain.types, stale_method, {},
            managed.heap.delegate_targets(), staged_receivers,
            prepare::LifetimePlanOptions{false, false}, allow_tracing,
            managed.heap.function_targets(), true, true);
        auto fprog = compile_finalizer(fplan, domain.statics, allow_tracing, true, true);
        charge_bytes(retained_bytes(fprog));
        collect_from_plan(fplan);
        staged_refreshes.emplace_back(stale_method, std::move(fprog));
    }

    constexpr std::size_t max_finalizable_types = 256;
    for (std::size_t i = 0; i < pending_types.size(); ++i) {
        if (i >= max_finalizable_types) {
            throw Failure{Error::LimitExceeded, "Finalizable type discovery limit exceeded"};
        }
        const auto type = pending_types[i];
        const auto fin = managed.layouts.finalizable_object_data(type).finalizer;
        if (!fin) continue;
        if (finalizers.approved_finalizer(type) == 0) {
            staged_bindings.emplace_back(type, fin);
        }
        if (!finalizers.has_program(fin) && !staged_new.count(fin) && !refreshing.count(fin)) {
            const auto fplan = prepare::plan_managed_lifetime(
                domain.types, fin, {},
                managed.heap.delegate_targets(), staged_receivers,
                prepare::LifetimePlanOptions{false, false}, allow_tracing,
                managed.heap.function_targets(), true, true);
            auto fprog = compile_finalizer(fplan, domain.statics, allow_tracing, true, true);
            charge_bytes(retained_bytes(fprog));
            collect_from_plan(fplan);
            staged_new.emplace(fin, std::move(fprog));
        }
    }

    // Re-plan any staged finalizer if transitive discovery expanded staged_receivers
    // past its initial virtual dispatch closure.
    for (auto& [fin, prog] : staged_new) {
        if (!prog.dispatch().supports_receivers(domain.types, staged_receivers)) {
            const auto old_bytes = retained_bytes(prog);
            const auto fplan = prepare::plan_managed_lifetime(
                domain.types, fin, {},
                managed.heap.delegate_targets(), staged_receivers,
                prepare::LifetimePlanOptions{false, false}, allow_tracing,
                managed.heap.function_targets(), true, true);
            auto fprog = compile_finalizer(fplan, domain.statics, allow_tracing, true, true);
            const auto new_bytes = retained_bytes(fprog);
            if (new_bytes > old_bytes) {
                charge_bytes(new_bytes - old_bytes);
            } else {
                staged_bytes -= (old_bytes - new_bytes);
            }
            prog = std::move(fprog);
        }
    }
    for (auto& [fin, prog] : staged_refreshes) {
        if (!prog.dispatch().supports_receivers(domain.types, staged_receivers)) {
            const auto old_bytes = retained_bytes(prog);
            const auto fplan = prepare::plan_managed_lifetime(
                domain.types, fin, {},
                managed.heap.delegate_targets(), staged_receivers,
                prepare::LifetimePlanOptions{false, false}, allow_tracing,
                managed.heap.function_targets(), true, true);
            auto fprog = compile_finalizer(fplan, domain.statics, allow_tracing, true, true);
            const auto new_bytes = retained_bytes(fprog);
            if (new_bytes > old_bytes) {
                charge_bytes(new_bytes - old_bytes);
            } else {
                staged_bytes -= (old_bytes - new_bytes);
            }
            prog = std::move(fprog);
        }
    }

    // Commit staged programs and bindings only after all verification,
    // compilation, and code-cache limit checks have passed.
    for (auto& [fin, prog] : staged_refreshes) {
        const auto new_bytes = retained_bytes(prog);
        const auto old_bytes = finalizers.replace_finalizer_program(fin, std::move(prog));
        domain.finalizer_bytes = domain.finalizer_bytes - old_bytes + new_bytes;
        catalog.cache.retained_bytes = catalog.cache.retained_bytes - old_bytes + new_bytes;
        ++catalog.cache.publications;
    }
    for (const auto& [type, fin] : staged_bindings) {
        const auto it = staged_new.find(fin);
        if (it != staged_new.end()) {
            const auto bytes = retained_bytes(it->second);
            finalizers.register_finalizer(type, std::move(it->second));
            staged_new.erase(it);
            domain.finalizer_bytes += bytes;
            ++domain.finalizer_entries;
            catalog.cache.retained_bytes += bytes;
            ++catalog.cache.entries;
            ++catalog.cache.publications;
        } else {
            finalizers.register_finalizer_alias(type, fin);
        }
    }
}

void refresh_finalizers_callback(void* state) {
    auto& domain = *static_cast<Domain*>(state);
    const std::uint64_t remaining = catalog.cache.retained_bytes <= max_code_bytes
        ? max_code_bytes - catalog.cache.retained_bytes
        : 0;
    stage_finalizers_impl(domain, nullptr, remaining);
}

Error map_finalizer_fault(Error code) noexcept {
    return (code == Error::LimitExceeded || code == Error::OutOfMemory)
        ? code : Error::CallbackFailed;
}

void latch_session_fault(Domain& domain, Operation& op, Error fallback,
                         std::uint32_t il_offset = unknown_offset) noexcept {
    if (!domain.session) return;
    auto& session = *domain.session;
    const bool fin_fault = session.finalizers && session.finalizers->fault().has_value();
    const bool trc_fault = session.tracing && session.tracing->faulted();
    const bool gate_fault = session.driver.gate().progress().faulted;
    if (fin_fault || trc_fault || gate_fault) {
        op.faulted = true;
    }
    if (!op.faulted) return;
    if (domain.managed) {
        domain.managed->heap.resources().revoke();
    }
    if (fin_fault) {
        const auto& f = *session.finalizers->fault();
        session.driver.completions().owner_fault(0, map_finalizer_fault(f.code), f.il_offset);
    } else if (trc_fault) {
        const auto& f = session.tracing->fault();
        session.driver.completions().owner_fault(0, f ? f->code : Error::CallbackFailed,
                                                 f ? f->il_offset : il_offset);
    } else {
        session.driver.completions().owner_fault(0, fallback, il_offset);
    }
}
#endif

void seal_profile(Operation& op) {
    if (catalog.sealed || catalog.images.empty()) {
        throw Failure{Error::WrongState, "Expected a populated open catalog"};
    }
    if ((op.profile.capabilities & ~profile_known_caps) != 0) {
        throw Failure{Error::Unsupported, "Unsupported profile capability mask"};
    }
#if NOVACLR_HAS_PROFILED_RUNTIME
    for (std::size_t i = 0; i < catalog.images.size(); ++i) {
        op.image = image_tag | (first_image + i);
        catalog.images[i]->check_target_x64();
    }
    op.image = 0;
    std::vector<const metadata::CliImage*> inputs;
    std::vector<const loader::FrameworkInput*> grants;
    inputs.reserve(catalog.images.size());
    bool has_corelib = false;
    for (const auto& image : catalog.images) {
        inputs.push_back(image.get());
        if (image.grant()) {
            grants.push_back(image.grant());
            if (image.grant()->role() == loader::FrameworkRole::CoreLib) {
                has_corelib = true;
            }
        }
    }
    if (!has_corelib) {
        throw Failure{Error::Unsupported, "Profiled runtime requires an authenticated CoreLib"};
    }
    const bool want_tracing = (op.profile.capabilities & profile_cap_platform_event_tracing) != 0;
    auto candidate = std::make_unique<Domain>(std::move(inputs), grants);
    (void)bcl::net10::verify_resource_layouts(candidate->types, candidate->managed->layouts);
    if (want_tracing) {
        candidate->tracing_layouts = bcl::net10::verify_tracing_layouts(
            candidate->types, candidate->managed->layouts);
    }
    candidate->session = std::make_unique<RuntimeSession>(
        op.context, candidate->statics, &candidate->managed->services, 1u);
    FinalizerLimits fl{};
    fl.domain_id = op.context;
    fl.max_tickets_per_wait = op.profile.max_tickets_per_wait;
    fl.max_worker_steps = op.profile.max_worker_steps;
    fl.allow_tracing = want_tracing;
    candidate->session->finalizers = std::make_unique<FinalizerExecutor>(
        candidate->session->driver, candidate->managed->services, candidate->statics, fl);
    candidate->session->finalizers->set_refresh_callback(&refresh_finalizers_callback, candidate.get());
    if (want_tracing) {
        if (!op.tracing.present || !op.tracing.create_bridge || !op.tracing.opaque_provider) {
            throw Failure{Error::BadArgument, "Missing tracing provider bridge"};
        }
        auto bridge = op.tracing.create_bridge(op.tracing.opaque_provider);
        candidate->session->tracing = std::make_unique<TracingSession>(
            op.context, op.profile.max_resources, op.tracing, std::move(bridge),
            candidate->managed->heap, candidate->managed->layouts,
            &candidate->session->driver.completions(), &candidate->session->driver.gate());
        candidate->managed->services.tracing = candidate->session->tracing.get();
    }
    candidate->profile_caps = op.profile.capabilities;
    candidate->profile_config = op.profile;
    catalog.domain = std::move(candidate);
    catalog.sealed = true;
#else
    throw Failure{Error::Unsupported, "Profiled runtime is unsupported on this target"};
#endif
}

void resolve(Operation& op) {
    const auto index = check_handle(op.image, image_tag, first_image, catalog.images.size());
    if (!catalog.sealed) {
        throw Failure{Error::WrongState, "Resolve requires a sealed catalog"};
    }
    const auto type = identifier(op.input, 1024);
    const auto name = identifier(op.name, 1024);
    const bool typed = op.action == Action::ResolveValues;
    if (typed && (!catalog.domain->managed || catalog.domain->pinned)) {
        throw Failure{Error::Unsupported, "Value calls require ordinary seal and managed services"};
    }
    const auto signature = identifier(op.signature, typed ? 8192 : 4096);
    const auto& image = *catalog.images[index];
    std::vector<std::uint32_t> kinds;
    op.token = typed ? image.resolve_values(type, name, signature, &kinds)
                     : image.resolve_i32(type, name, signature);
    const auto tag = typed ? value_method_tag : method_tag;
    const auto key = tag | (static_cast<std::uint64_t>(index) << 32) | op.token;
    const auto existing = catalog.entries.find(key);
    if (existing != catalog.entries.end()) {
        op.method = tag | (first_method + existing->second);
        return;
    }
    if (catalog.methods.size() >= 65536 || first_method + catalog.methods.size() > serial_mask) {
        throw Failure{Error::LimitExceeded, "Method directory full"};
    }
    const auto slot = static_cast<std::uint32_t>(catalog.methods.size());
    const auto arity = image.method(op.token).parameter_count;
    catalog.methods.push_back({index, op.token, arity, nullptr, std::move(kinds)});
    try {
        catalog.entries.emplace(key, slot);
    } catch (...) {
        catalog.methods.pop_back();
        throw;
    }
    op.method = tag | (first_method + slot);
}

// Every code form is derived from the same checked closure. A one-method
// closure can still recurse or have an initialization obligation.
bool isolated_leaf(const prepare::CallPlan& plan) noexcept {
    if (plan.methods.size() != 1 || !plan.fields.empty()) {
        return false;
    }
    for (const auto& type : plan.types) {
        if (type.initializer && !type.before_field_init) {
            return false;
        }
    }
    for (const auto& inst : plan.methods.front().checked.instructions) {
        if (inst.op == ir::Op::Call || inst.op == ir::Op::LoadStatic ||
            inst.op == ir::Op::StoreStatic) {
            return false;
        }
    }
    return true;
}

Program prepare_program(Domain& domain, const Method& method, bool require_calls,
                        std::uint64_t replaced_bytes = 0) {
    const auto id = domain.types.entry({method.image_index, method.token});
#if NOVACLR_HAS_PROFILED_RUNTIME
    if (domain.profile_caps != 0 && domain.managed) {
        const auto& known = domain.managed->heap.delegate_targets();
        const auto& receivers = domain.managed->heap.known_receivers();
        const auto& functions = domain.managed->heap.function_targets();
        const bool allow_tracing = (domain.profile_caps & profile_cap_platform_event_tracing) != 0;
        const auto plan = prepare::plan_managed_lifetime(
            domain.types, id, {}, known, receivers,
            prepare::LifetimePlanOptions{false, false}, allow_tracing, functions, true, true);
        auto program = compile_lifetime(plan, domain.statics, allow_tracing, true, true);
        const auto entry_bytes = sizeof(Program) + retained_bytes(program);
        const auto base_retained = catalog.cache.retained_bytes - replaced_bytes;
        if (entry_bytes > max_code_bytes - base_retained) {
            throw Failure{Error::LimitExceeded, "Code cache limit exceeded"};
        }
        stage_finalizers_impl(domain, &plan, max_code_bytes - base_retained - entry_bytes);
        return program;
    }
#else
    (void)replaced_bytes;
#endif
    if (domain.managed) {
        const auto& known = domain.managed->heap.delegate_targets();
        const auto& receivers = domain.managed->heap.known_receivers();
        const auto& functions = domain.managed->heap.function_targets();
        return compile_calls(prepare::plan_managed(domain.types, id, {}, known, receivers, functions),
                             domain.statics);
    }
    const auto plan = prepare::plan_calls(domain.types, id);
    if (!require_calls && isolated_leaf(plan)) {
        return ScalarProgram{method.token, method.arity, interp::encode(plan.methods.front().checked)};
    }
    return compile_calls(plan, domain.statics);
}

const Program& lookup_program(Domain& domain, Method& method, bool require_calls = false) {
    auto& cache = catalog.cache;
    if (domain.pinned) {
        const auto& program = std::get<CallProgram>(*domain.pinned);
        const auto& root = program.entry();
        if (method.image_index == root.image && method.token == root.token) {
            // Another entry may have stored a delegate since seal_static.
            // Pinned code cannot grow its verified target set or fall back.
            if (domain.managed && !program.dispatch().supports_delegates(domain.managed->heap.delegate_targets())) {
                throw Failure{Error::Unsupported, "Static package lacks a live delegate target"};
            }
            if (domain.managed && !program.dispatch().supports_functions(domain.managed->heap.function_targets())) {
                throw Failure{Error::Unsupported, "Static package lacks a live function target"};
            }
            if (domain.managed && !program.dispatch().supports_receivers(
                    domain.types, domain.managed->heap.known_receivers())) {
                throw Failure{Error::Unsupported, "Static package lacks a live virtual receiver"};
            }
            ++cache.hits;
            return *domain.pinned;
        }
    }
    std::uint64_t replaced = 0;
    if (method.program) {
        const auto* program = std::get_if<CallProgram>(method.program.get());
        const bool reusable = program
            ? !domain.managed ||
              (program->dispatch().supports_delegates(domain.managed->heap.delegate_targets()) &&
               program->dispatch().supports_functions(domain.managed->heap.function_targets()) &&
               program->dispatch().supports_receivers(domain.types, domain.managed->heap.known_receivers()))
            : !require_calls;
        if (reusable) {
#if NOVACLR_HAS_PROFILED_RUNTIME
            if (domain.profile_caps != 0) {
                const std::uint64_t rem = cache.retained_bytes <= max_code_bytes
                    ? max_code_bytes - cache.retained_bytes : 0;
                stage_finalizers_impl(domain, nullptr, rem);
            }
#endif
            ++cache.hits;
            return *method.program;
        }
        // Rebuild before the first effect. Keep the previous artifact on build failure.
        replaced = sizeof(Program) +
            std::visit([](const auto& code) { return retained_bytes(code); }, *method.program);
    }
    ++cache.attempts;
    // A cached scalar leaf needs a verified call frame for suspension. Keep
    // the existing entry intact until the replacement has passed the cap.
    auto candidate = std::make_unique<Program>(prepare_program(domain, method, require_calls, replaced));
    const auto bytes = sizeof(Program) +
        std::visit([](const auto& code) { return retained_bytes(code); }, *candidate);
    if (bytes > max_code_bytes - (cache.retained_bytes - replaced)) {
        throw Failure{Error::LimitExceeded, "Code cache limit exceeded"};
    }
    method.program = std::move(candidate);
    cache.retained_bytes = cache.retained_bytes - replaced + bytes;
    ++cache.publications;
    if (!replaced) {
        ++cache.entries;
    }
    return *method.program;
}

void execute_program(Operation& op, Domain& domain, const Program& program) {
    if (const auto* scalar = std::get_if<ScalarProgram>(&program)) {
        op.result = invoke_scalar(*scalar, op.args, op.count, step_limit);
        return;
    }
    interp::Execution execution{step_limit};
    CallLimits limits{};
    CallStatus report;
    try {
#if NOVACLR_HAS_PROFILED_RUNTIME
        std::optional<CooperativeDriver::SyncScope> sync_scope;
        if (domain.profile_caps != 0 && domain.session) {
            sync_scope.emplace(domain.session->driver, true);
            sync_scope->bind(execution, limits);
        }
#endif
        op.result = invoke_calls(std::get<CallProgram>(program), domain.statics,
                                 op.args, op.count, execution, limits, &report,
                                 domain.managed ? &domain.managed->services : nullptr);
#if NOVACLR_HAS_PROFILED_RUNTIME
        if (domain.profile_caps != 0 && domain.session) {
            latch_session_fault(domain, op, Error::CallbackFailed);
        }
#endif
    } catch (const Failure& error) {
        op.faulted = report.faulted || error.code == Error::CallbackFailed;
        op.wrote = report.wrote_statics || report.wrote_heap;
#if NOVACLR_HAS_PROFILED_RUNTIME
        if (domain.profile_caps != 0 && domain.session) {
            latch_session_fault(domain, op, error.code, error.il_offset);
        }
#endif
        throw;
    } catch (...) {
        op.faulted = report.started_initializer || report.wrote_statics || report.wrote_heap ||
                     report.managed_sites != 0;
        op.wrote = report.wrote_statics || report.wrote_heap;
#if NOVACLR_HAS_PROFILED_RUNTIME
        if (domain.profile_caps != 0 && domain.session) {
            latch_session_fault(domain, op, Error::InternalError);
        }
#endif
        throw;
    }
}

void invoke(Operation& op) {
    auto& method = catalog.methods[check_handle(op.method, method_tag, first_method,
                                                catalog.methods.size())];
    op.image = image_tag | (first_image + method.image_index);
    op.token = method.token;
    if (!method.kinds.empty() || method.arity != op.count) {
        throw Failure{Error::BadArgument, "Argument count differs from the signature"};
    }
    try {
        op.phase = Phase::Prepare;
        const auto& program = lookup_program(*catalog.domain, method);
        op.phase = Phase::Execute;
        execute_program(op, *catalog.domain, program);
    } catch (const Failure& error) {
        if (error.image_index < catalog.images.size()) {
            op.image = image_tag | (first_image + error.image_index);
        }
        throw;
    }
}

void invoke_typed(Operation& op) {
    const auto& method = catalog.methods[check_handle(op.method, value_method_tag, first_method,
                                                      catalog.methods.size())];
    op.image = image_tag | (first_image + method.image_index);
    op.token = method.token;
    if (!op.values || op.count != method.arity || method.kinds.size() != op.count + 1 ||
        op.input.size != op.count * sizeof(ValueBits) || (op.count && !op.input.data)) {
        throw Failure{Error::BadArgument, "Argument shape differs from value entry"};
    }
    auto& request = *op.values;
    auto& domain = *catalog.domain;
    auto& services = domain.managed->services;
    auto& heap = services.heap;
    std::vector<HostValue> args(op.count);
    for (std::uint32_t i = 0; i < op.count; ++i) {
        ValueBits value{};
        std::memcpy(&value, op.input.data + i * sizeof(value), sizeof(value));
        if (value.reserved || value.kind != method.kinds[i + 1] ||
            ((value.kind == 1 || value.kind == 3) && value.bits > UINT32_MAX)) {
            throw Failure{Error::BadArgument, "Invalid value tag, reserved word or payload"};
        }
        args[i].kind = value.kind;
        if (value.kind == 5) {
            args[i].object = heap.host_read(value.bits);
        } else {
            args[i].bits = value.bits;
        }
    }
    types::Definition grant{};
    if (request.callback) {
        grant.image = check_handle(request.callback_image, image_tag, first_image, catalog.images.size());
        grant.token = request.callback_token;
    }
    HostCall call{};
    call.args = args.data();
    call.count = op.count;
    call.callback = request.callback;
    call.user = request.user;
    CallStatus report{};
    std::uint64_t reserved = 0;
    // Reserve before execution. Either a result or an exception can escape,
    // never both. Publication involves no stop, allocation or user code.
    const auto publish = [&](gc::ObjectRef object) -> std::uint64_t {
        if (!object.address) return 0;
        if (!reserved || !heap.host_publish(reserved, object)) {
            throw Failure{Error::InternalError, "Cannot publish a host reference"};
        }
        const auto handle = reserved;
        reserved = 0;
        return handle;
    };
    try {
        op.phase = Phase::Prepare;
        const auto entry = domain.types.entry_values({method.image_index, method.token});
        // Keep authorization and compiled host sites strictly request-local.
        const bool profiled = domain.profile_caps != 0;
        const bool allow_tracing = (domain.profile_caps & profile_cap_platform_event_tracing) != 0;
#if NOVACLR_HAS_PROFILED_RUNTIME
        const bool allow_resources = profiled;
        const bool allow_platform_sync = profiled;
#else
        const bool allow_resources = false;
        const bool allow_platform_sync = false;
#endif
        const auto plan = profiled
            ? prepare::plan_host_lifetime(domain.types, entry, grant, heap.delegate_targets(), {},
                                          heap.known_receivers(), allow_tracing, heap.function_targets(),
                                          allow_resources, allow_platform_sync)
            : prepare::plan_host(domain.types, entry, grant, heap.delegate_targets(), {},
                                 heap.known_receivers(), heap.function_targets());
        const auto program = profiled
            ? compile_lifetime(plan, domain.statics, allow_tracing, allow_resources,
                               allow_platform_sync)
            : compile_calls(plan, domain.statics);
        const auto entry_bytes = retained_bytes(program);
        if (entry_bytes > max_code_bytes - catalog.cache.retained_bytes) {
            throw Failure{Error::LimitExceeded, "Call program exceeds code storage limit"};
        }
#if NOVACLR_HAS_PROFILED_RUNTIME
        if (profiled) {
            stage_finalizers_impl(domain, &plan,
                                  max_code_bytes - catalog.cache.retained_bytes - entry_bytes);
        }
#endif
        if (method.kinds.front() == 5 || request.want_exception) reserved = heap.host_reserve();
        interp::Execution execution{step_limit};
        CallLimits limits{};
        op.phase = Phase::Execute;
        // Keep SyncScope alive across host_publish of both result and exception
        // so external GC cannot collect unrooted return values before publication.
#if NOVACLR_HAS_PROFILED_RUNTIME
        std::optional<CooperativeDriver::SyncScope> sync_scope;
        if (profiled && domain.session) {
            sync_scope.emplace(domain.session->driver, true);
            sync_scope->bind(execution, limits);
        }
#endif
        try {
            invoke_values(program, domain.statics, call, execution, limits, &report, &services);
        } catch (const Failure& error) {
            if (error.code == Error::ManagedException && request.want_exception) {
                if (!call.exception.address) {
                    throw Failure{Error::InternalError, "Missing managed exception object"};
                }
                request.exception = publish(call.exception);
            }
            throw;
        }
        if (call.result.kind != method.kinds.front()) {
            throw Failure{Error::InternalError, "Value result does not match the entry"};
        }
        const auto bits = call.result.kind == 5 ? publish(call.result.object) : call.result.bits;
        request.result = {call.result.kind, 0, bits};
#if NOVACLR_HAS_PROFILED_RUNTIME
        if (profiled && domain.session) {
            latch_session_fault(domain, op, Error::CallbackFailed);
        }
#endif
    } catch (const Failure& error) {
        if (reserved) heap.host_release(reserved);
        op.wrote = op.wrote || report.wrote_statics || report.wrote_heap;
        op.faulted = report.faulted || error.code == Error::CallbackFailed ||
                     (op.wrote && error.code != Error::ManagedException);
#if NOVACLR_HAS_PROFILED_RUNTIME
        if (domain.profile_caps != 0 && domain.session) {
            latch_session_fault(domain, op, error.code, error.il_offset);
        }
#endif
        if (error.image_index < catalog.images.size()) {
            op.image = image_tag | (first_image + error.image_index);
        }
        throw;
    } catch (...) {
        if (reserved) heap.host_release(reserved);
        op.wrote = op.wrote || report.wrote_statics || report.wrote_heap;
        op.faulted = report.started_initializer || op.wrote || report.managed_sites != 0;
#if NOVACLR_HAS_PROFILED_RUNTIME
        if (domain.profile_caps != 0 && domain.session) {
            latch_session_fault(domain, op, Error::InternalError);
        }
#endif
        throw;
    }
    if (reserved) heap.host_release(reserved);
}

#if NOVACLR_HAS_WINDOWS_TIMER
using threading::CompletionAction;
using threading::CompletionQueue;
using threading::PumpResult;

void start_timer(Operation& op) {
    if (catalog.domain && catalog.domain->managed && catalog.domain->managed->heap.host_count()) {
        throw Failure{Error::WrongState, "Release host references before starting a timer"};
    }
    if (catalog.domain && catalog.domain->session &&
        (catalog.domain->session->closing || catalog.domain->session->request)) {
        throw Failure{Error::WrongState, "Timer slot busy or closing"};
    }
    auto& method = catalog.methods[check_handle(op.method, method_tag, first_method,
                                                catalog.methods.size())];
    op.image = image_tag | (first_image + method.image_index);
    op.token = method.token;
    if (!method.kinds.empty() || method.arity != 1) {
        throw Failure{Error::BadArgument, "Timer continuation requires i32(i32)"};
    }
    if (last_request == serial_mask) {
        throw Failure{Error::LimitExceeded, "Timer request identities exhausted"};
    }
    op.phase = Phase::Prepare;
    auto& domain = *catalog.domain;
    const auto& program = std::get<CallProgram>(lookup_program(domain, method, true));
    std::unique_ptr<RuntimeSession> candidate;
    if (!domain.session) {
        candidate = std::make_unique<RuntimeSession>(op.context, domain.statics,
            domain.managed ? &domain.managed->services : nullptr);
    }
    auto& session = candidate ? *candidate : *domain.session;
    auto producer = std::make_unique<threading::TimerProducer>(
        session.registry, session.driver.completions(), session.driver.gate(),
        threading::TimerOptions{nullptr, nullptr, nullptr, op.value});
    const auto request = request_tag | (last_request + 1);
    const auto ticket = session.driver.submit(request, program, step_limit);
    try {
        // Only a copied integer crosses the platform boundary. Neither
        // registration holds a managed reference outside the mapped frames.
        producer->prepare(ticket, {});
    } catch (...) {
        // A failed prepare has already canceled and confirmed quiescence.
        // This ticket was never published. Drain both actions privately so
        // a subsequent start sees a free slot and no phantom event.
        Delivery ignored;
        const auto deadline = CompletionQueue::Deadline::max();
        if (session.driver.advance(deadline, ignored) != PumpResult::Work || !ignored.canceled ||
            session.driver.advance(deadline, ignored) != PumpResult::Work ||
            ignored.action != CompletionAction::Release) {
            throw Failure{Error::InternalError, "Timer registration rollback failed"};
        }
        throw;
    }
    // The sole owner cannot race close between prepare and the no-allocation
    // arm. The callback refers only to the producer's stable allocation.
    producer->arm(op.delay_ms);
    session.ticket = ticket;
    session.producer = std::move(producer);
    session.request = request;
    session.timer_started = true;
    if (candidate) {
        domain.session = std::move(candidate);
    }
    ++last_request;
    op.request = request;
}

void advance_session(RuntimeSession& session, Operation& op) {
    auto& queue = session.driver.completions();
    op.request = session.request;
    // Preserve first-cause terminal faults from finalizer or tracing before
    // falling back to a generic gate fault.
    if (session.finalizers && session.finalizers->fault()) {
        const auto& f = *session.finalizers->fault();
        queue.owner_fault(session.request, map_finalizer_fault(f.code), f.il_offset);
    }
    if (session.tracing && session.tracing->faulted()) {
        const auto& f = session.tracing->fault();
        queue.owner_fault(session.request, f ? f->code : Error::CallbackFailed,
                          f ? f->il_offset : unknown_offset);
    }
    if (op.faulted || session.driver.gate().progress().faulted) {
        queue.owner_fault(session.request, Error::InternalError, unknown_offset);
    }
    if (session.producer && session.producer->pump()) {
        session.producer.reset();
    }
    if (session.tracing) {
        session.tracing->poll_pending();
        if (session.tracing->faulted()) {
            const auto& f = session.tracing->fault();
            queue.owner_fault(session.request, f ? f->code : Error::CallbackFailed,
                              f ? f->il_offset : unknown_offset);
        }
    }
    const std::uint32_t pending_tracing = session.tracing ? session.tracing->pending_external() : 0u;
    const bool ready_to_close = session.closing && !session.producer &&
        queue.progress().live == 0 && pending_tracing == 0;
    if (ready_to_close) {
        constexpr std::uint32_t report_bytes = 32;
        if (op.report_capacity < report_bytes) {
            op.need_space = true;
            return;
        }
        if (session.finalizers) {
            session.finalizers->close();
        }
    }
    // confirm_stopped allows the queue to claim Release before independent
    // callback resources and the producer root have retired. Keep that
    // claim queued until a Released event really means the slot is reusable.
    const bool can_pump_driver = ready_to_close ||
        (queue.progress().live > 0 && (!session.producer || queue.progress().producers));
    if (can_pump_driver) {
        Delivery delivery;
        threading::CompletionReport report{};
        constexpr std::uint32_t report_bytes = 32;
        const auto capacity = op.report_capacity >= report_bytes ? sizeof(report) : 0;
        op.phase = Phase::Execute;
        const auto status = session.driver.advance(CompletionQueue::Deadline::max(), delivery,
                                                   &report, capacity);
        if (status == PumpResult::NeedSpace) {
            op.need_space = true;
            return;
        }
        if (status == PumpResult::Closed) {
            if (catalog.domain && catalog.domain->managed) {
                catalog.domain->managed->heap.resources().revoke();
            }
            op.event = AsyncEvent::Closed;
            op.has_fault = report.faulted;
            op.fault_request = report.request;
            op.fault_error = report.error;
            op.fault_il = report.il_offset;
            return;
        }
        if (status == PumpResult::Work) {
            op.steps = delivery.steps;
            op.wrote = delivery.status.wrote_heap || delivery.status.wrote_statics;
            if (delivery.action == CompletionAction::Release) {
                session.request = 0;
                op.event = AsyncEvent::Released;
            } else if (delivery.failure) {
                op.event = AsyncEvent::Failed;
                op.event_error = delivery.failure->code;
            } else if (delivery.canceled) {
                op.event = AsyncEvent::Canceled;
            } else {
                op.event = AsyncEvent::Completed;
                op.result = delivery.result.value();
            }
        }
    }
    const auto progress = queue.progress();
    op.live = progress.live;
    op.ready = progress.ready;
    op.producers = (session.producer ? 1u : 0u) + pending_tracing;
    op.faulted = op.faulted || progress.faulted ||
        (session.finalizers && session.finalizers->fault().has_value()) ||
        (session.tracing && session.tracing->faulted());
}

void control_session(Operation& op) {
    if (!needs_drain()) {
        throw Failure{Error::WrongState, "No staged timer context"};
    }
    auto& session = *catalog.domain->session;
    if (op.action == Action::AdvanceTimer) {
        return advance_session(session, op);
    }
    if (op.action == Action::CancelTimer) {
        if (!session.timer_started) {
            throw Failure{Error::WrongState, "No staged timer context"};
        }
        if ((op.request & ~serial_mask) != request_tag || !(op.request & serial_mask)) {
            throw Failure{Error::BadArgument, "Invalid request identity"};
        }
        if (op.request != session.request) {
            throw Failure{Error::StaleHandle, "Request already retired"};
        }
        if (session.closing || !session.producer || !session.driver.completions().cancel(session.ticket)) {
            throw Failure{Error::WrongState, "Timer already settled"};
        }
        session.producer->request_stop();
    } else if (!session.closing) {
        if (session.producer) {
            session.producer->request_stop();
        }
        if (session.tracing) {
            session.tracing->request_domain_close();
        }
        if (catalog.domain && catalog.domain->managed) {
            catalog.domain->managed->heap.resources().revoke();
        }
        if (session.finalizers) {
            session.finalizers->request_close();
        }
        session.registry.request_close();
        session.driver.request_close();
        session.closing = true;
    }
}
#endif

bool timer_mode_active() noexcept {
#if NOVACLR_HAS_WINDOWS_TIMER
    return catalog.domain && catalog.domain->session &&
           (catalog.domain->session->timer_started || catalog.domain->session->closing);
#else
    return false;
#endif
}

}  // namespace

bool needs_drain() noexcept {
#if NOVACLR_HAS_WINDOWS_TIMER
    return catalog.domain && catalog.domain->session;
#else
    return false;
#endif
}

void run_operation(Operation& op) {
    switch (op.action) {
        case Action::StartTimer:
        case Action::CancelTimer:
        case Action::AdvanceTimer:
        case Action::RequestClose:
#if NOVACLR_HAS_WINDOWS_TIMER
            return op.action == Action::StartTimer ? start_timer(op) : control_session(op);
#else
            throw Failure{Error::Unsupported, "No native timer for this target"};
#endif
        default: break;
    }
    if (timer_mode_active()) {
        throw Failure{Error::WrongState, "Context is in cooperative mode"};
    }
    switch (op.action) {
        case Action::LoadFramework:
        case Action::Load: return load(op);
        case Action::Seal: return seal(op);
        case Action::SealProfile: return seal_profile(op);
        case Action::ResolveValues:
        case Action::Resolve: return resolve(op);
        case Action::Invoke: return invoke(op);
        case Action::InvokeValues: return invoke_typed(op);
        case Action::ReleaseRef:
            if (!catalog.domain || !catalog.domain->managed) {
                throw Failure{Error::WrongState, "Reference release requires a managed domain"};
            }
            return catalog.domain->managed->heap.host_release(op.reference);
        default: break;
    }
    throw Failure{Error::InternalError, "Invalid runtime action"};
}

CacheState cache_state() noexcept {
    return catalog.cache;
}

void evict_programs() noexcept {
    if (timer_mode_active()) {
        return;
    }
    for (auto& method : catalog.methods) {
        method.program.reset();
    }
    catalog.cache.retained_bytes = catalog.domain
        ? catalog.domain->pinned_bytes + catalog.domain->finalizer_bytes
        : 0;
    catalog.cache.entries = (catalog.domain && catalog.domain->pinned_bytes ? 1u : 0u) +
                            (catalog.domain ? catalog.domain->finalizer_entries : 0u);
}

void retire_catalog() noexcept {
    first_image += catalog.images.size();
    first_method += catalog.methods.size();
    // Move assignment resets members in declaration order. Release programs
    // and the domain while the images borrowed by its scope are still alive.
    catalog.methods.clear();
    catalog.domain.reset();
    catalog = Catalog{};
}

}  // namespace novaclr::runtime
