#include "bcl/net10/service_catalog.h"
#if defined(NOVA_PROFILE_R9_C2)
#include "bcl/net10/resource_services.h"
#include "bcl/net10/tracing_services.h"
#include "runtime/cooperative_driver.h"
#include "runtime/tracing_session.h"
#endif
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <charconv>
#include <cstdio>
#include <fstream>
#if defined(NOVA_PROFILE_R9_C2)
#include <memory>
#include <set>
#include <unordered_map>
#include <utility>
#endif
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using Id = std::uint32_t;
using bcl::net10::Service;

void require(bool test, const char* message) {
    if (!test) {
        throw std::runtime_error(message);
    }
}

struct File {
    std::vector<std::uint8_t> contents;
    explicit File(const char* name) {
        std::ifstream input(name, std::ios::binary | std::ios::ate);
        const auto size = static_cast<std::streamoff>(input.tellg());
        require(size > 0 && size <= UINT32_MAX, "invalid image length");
        contents.resize(static_cast<std::size_t>(size));
        input.seekg(0);
        input.read(reinterpret_cast<char*>(contents.data()), size);
        require(input.good(), "short read");
    }
    Bytes bytes() const { return {contents.data(), static_cast<Id>(contents.size())}; }
};

struct Event { Id method, pc, il; };

struct Trace {
    std::vector<Event> events;
    std::size_t count = 0;
    bool overflowed = false;
    Trace() : events(100000) {}

    static void observe(void* user, Id method, Id pc, Id il) noexcept {
        auto& self = *static_cast<Trace*>(user);
        if (self.count < self.events.size()) {
            self.events[self.count++] = {method, pc, il};
        } else {
            self.overflowed = true;
        }
    }
};

// These method tokens and IL offsets describe the pinned win-x64 10.0.14 CoreLib only.
void inspect(const runtime::CallProgram& program, const Trace& trace,
             const types::BindingScope& scope, std::string_view name,
             const runtime::CallStatus& report) {
    const auto core = scope.core_library();
    require(core.has_value(), "missing authenticated core library");
    unsigned calls = 0, spans = 0, helpers = 0, user = 0, stores = 0, attempts = 0;
    unsigned start = 0, count = 0, data = 0, add = 0, catches = 0;
    for (std::size_t i = 0; i != trace.count; ++i) {
        const auto e = trace.events[i];
        const auto& method = program.method(e.method);
        const auto& code = method.code;
        const auto token = method.token;
        const bool framework = method.image == *core;
        require(code.il_offsets.at(e.pc) == e.il, "trace position mismatch");
        if (!e.pc) {
            std::fprintf(stderr, "enter image=%u method=%08x id=%u\n", method.image, token, e.method);
            if (framework) {
                calls += token == 0x060002bf;
                spans += token == 0x06001e85;
                helpers += token == 0x06001ebc;
            } else if (scope.image(method.image).method(token).name == "Fill") {
                ++user;
                require(bcl::net10::classify_service(scope, {method.image, token}) == Service::Managed,
                        "framework privilege granted to a user method");
            }
        }
        if (e.method == program.entry().id) {
            for (const auto& clause : method.exceptions.clauses) {
                if (clause.kind == vm::ClauseKind::Catch && clause.handler_offset == e.il) {
                    ++catches;
                }
            }
        }
        const auto ins = interp::decode(code, e.pc);
        if (ins.op != ir::Op::Managed) {
            continue;
        }
        const auto& site = code.sites.at(ins.y);
        const bool r9_service = (site.binding.service & 0x80000000u) != 0u;
        const auto service = r9_service ? Service::Managed : static_cast<Service>(site.binding.service);
        if (name == "Shadow") {
            require(site.binding.service == 0u, "privileged operation in ordinary user code");
        }
        if (!framework || (token != 0x060002bf && token != 0x06001e85 && token != 0x06001ebc)) {
            continue;
        }
        std::fprintf(stderr, "site token=%08x IL=%04x op=%u service=%u\n", token, e.il,
                     static_cast<Id>(site.op), site.binding.service);
        if (token == 0x060002bf) {
            start += e.il == 0x0f && !r9_service && service == Service::Managed;
            count += e.il == 0x1c && !r9_service && service == Service::Managed;
            data += e.il == 0x61 && !r9_service && service == Service::ArrayData;
            add += e.il == 0x68 && !r9_service && service == Service::AddNativeInt;
            attempts += e.il == 0x50 && site.op == ir::ManagedOp::StoreElement;
        }
        if (token == 0x06001ebc && site.op == ir::ManagedOp::StoreIndirect) {
            ++stores;
        }
    }
    std::fprintf(stderr, "calls=%u spans=%u helpers=%u user=%u stobj=%u stelem=%u "
                 "badStart=%u badCount=%u steps=%zu handlers=%llu stress=%llu\n",
                 calls, spans, helpers, user, stores, attempts, start, count, trace.count,
                 static_cast<unsigned long long>(report.handlers),
                 static_cast<unsigned long long>(report.stress_collections));
    const bool shadow = name == "Shadow";
    const unsigned expected = shadow ? 0u : name == "Zero" ? 2u : 1u;
    require(user == static_cast<unsigned>(shadow) && calls == expected, "wrong Fill identity or call count");
    require(start == unsigned(name == "BadStart") && count == unsigned(name == "BadCount"), "wrong range edge");
    const bool caught = start || count || name == "Mismatch";
    require(catches == static_cast<unsigned>(caught) && report.handlers >= catches,
            "wrong entry exception handler count");
    const unsigned path = name == "Nested" || name == "AtEnd" || name == "Empty" || name == "Zero" || name == "Exact"
                        ? expected : 0u;
    require(spans == path && helpers == path && data == path && add == path, "wrong span or primitive path");
    require(stores == (name == "Nested" ? 3u : name == "Exact" ? 2u : 0u), "wrong span store count");
    require(attempts == (name == "Covariant" ? 2u : name == "Mismatch" ? 1u : 0u),
            "wrong checked array store count");
}

#if defined(NOVA_PROFILE_R9_C2)
class LocalTracingBridge final : public runtime::TracingHostBridge {
public:
    void bind_gate(runtime::TracingGateSink*) noexcept override {}
    std::int32_t register_source(std::uint32_t, const std::uint8_t*, const std::uint8_t*,
                                 std::uint32_t, std::uint64_t,
                                 std::uint64_t* native_handle) noexcept override {
        *native_handle = ++next_handle_;
        return runtime::host_status_ok;
    }
    bool has_set_metadata() const noexcept override { return true; }
    std::int32_t set_metadata(std::uint64_t, std::uint32_t, const std::uint8_t*,
                              std::uint32_t) noexcept override {
        return runtime::host_status_ok;
    }
    void revoke_source(std::uint64_t, std::uint32_t) noexcept override {}
    bool has_poll_quiescent() const noexcept override { return true; }
    std::int32_t poll_quiescent(std::uint64_t, std::uint32_t* quiescent) noexcept override {
        *quiescent = 1u;
        return runtime::host_status_ok;
    }
    std::int32_t release_source(std::uint64_t, std::uint32_t, std::uint32_t* outcome) noexcept override {
        *outcome = runtime::trace_outcome_completed;
        return runtime::host_status_ok;
    }
    bool has_write_event() const noexcept override { return true; }
    std::int32_t write_event(std::uint64_t, const runtime::TraceEventView&, const std::uint8_t*,
                             std::uint32_t) noexcept override {
        return runtime::host_status_ok;
    }

private:
    std::uint64_t next_handle_ = 0;
};

void stage_r9_finalizers(types::InstantiationTable& table, types::LayoutTable& layouts,
                         vm::ManagedHeap& heap, vm::StaticState& state,
                         runtime::FinalizerExecutor& finalizers,
                         const bcl::net10::TracingLayouts& tl,
                         const prepare::CallPlan* plan) {
    std::vector<types::TypeId> pending_types;
    std::set<types::TypeId> seen_types;
    std::set<types::TypeId> staged_receivers = heap.known_receivers();
    auto enqueue_type = [&](types::TypeId type) {
        if (!type) return;
        const auto fin = layouts.finalizable_object_data(type).finalizer;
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
                } else if (bcl::net10::is_tracing_service_tag(site.binding.service)) {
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
        if (saw_tracing_site) {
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
    auto plan_and_compile = [&](types::MethodId fin) {
#if defined(NOVACLR_HAS_PLATFORM_SYNC)
        const auto fplan = prepare::plan_managed_lifetime(
            table, fin, {}, heap.delegate_targets(), staged_receivers,
            prepare::LifetimePlanOptions{false, false}, true, heap.function_targets(), true, true);
        auto fprog = runtime::compile_finalizer(fplan, state, true, true, true);
#else
        const auto fplan = prepare::plan_managed_lifetime(
            table, fin, {}, heap.delegate_targets(), staged_receivers,
            prepare::LifetimePlanOptions{false, false}, true, heap.function_targets(), true);
        auto fprog = runtime::compile_finalizer(fplan, state, true, true);
#endif
        return std::pair{std::move(fplan), std::move(fprog)};
    };
    std::unordered_map<types::MethodId, runtime::CallProgram> staged_new;
    std::vector<std::pair<types::TypeId, types::MethodId>> staged_bindings;
    std::vector<std::pair<types::MethodId, runtime::CallProgram>> staged_refreshes;
    std::set<types::MethodId> refreshing(stale_methods.begin(), stale_methods.end());
    for (const auto stale_method : stale_methods) {
        auto [fplan, fprog] = plan_and_compile(stale_method);
        collect_from_plan(fplan);
        staged_refreshes.emplace_back(stale_method, std::move(fprog));
    }
    for (std::size_t i = 0; i < pending_types.size(); ++i) {
        const auto type = pending_types[i];
        const auto fin = layouts.finalizable_object_data(type).finalizer;
        if (!fin) continue;
        if (finalizers.approved_finalizer(type) == 0) {
            staged_bindings.emplace_back(type, fin);
        }
        if (!finalizers.has_program(fin) && !staged_new.count(fin) && !refreshing.count(fin)) {
            auto [fplan, fprog] = plan_and_compile(fin);
            collect_from_plan(fplan);
            staged_new.emplace(fin, std::move(fprog));
        }
    }
    for (auto& [fin, prog] : staged_new) {
        if (!prog.dispatch().supports_receivers(table, staged_receivers)) {
            auto [fplan, fprog] = plan_and_compile(fin);
            (void)fplan;
            prog = std::move(fprog);
        }
    }
    for (auto& [fin, prog] : staged_refreshes) {
        if (!prog.dispatch().supports_receivers(table, staged_receivers)) {
            auto [fplan, fprog] = plan_and_compile(fin);
            (void)fplan;
            prog = std::move(fprog);
        }
    }
    for (auto& [fin, prog] : staged_refreshes) {
        (void)finalizers.replace_finalizer_program(fin, std::move(prog));
    }
    for (const auto& [type, fin] : staged_bindings) {
        const auto it = staged_new.find(fin);
        if (it != staged_new.end()) {
            finalizers.register_finalizer(type, std::move(it->second));
            staged_new.erase(it);
        } else {
            finalizers.register_finalizer_alias(type, fin);
        }
    }
}
#endif

void run(std::string_view name, bool stress, int argc, char** argv) {
    const metadata::CliImage cases(File("FillCases.dll").bytes());
    const loader::FrameworkInput core(File("System.Private.CoreLib.dll").bytes(), "win-x64");
    const loader::FrameworkInput rt(File("System.Runtime.dll").bytes(), "win-x64");
    const loader::FrameworkInput cols(File("System.Collections.dll").bytes(), "win-x64");
    const types::BindingScope scope({&cases, &core.image(), &rt.image(), &cols.image()}, {&core, &rt, &cols});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, stress};
    const auto token = cases.resolve_i32("K09.Inputs", name, "i32(i32)");
#if defined(NOVA_PROFILE_R9_C2)
    (void)bcl::net10::verify_resource_layouts(table, layouts);
    const auto tracing_layouts = bcl::net10::verify_tracing_layouts(table, layouts);
    runtime::CooperativeDriver driver(1u, 1u, state, &services, 1u);
    runtime::FinalizerLimits limits_fin{};
    limits_fin.domain_id = 1u;
    limits_fin.max_tickets_per_wait = 64u;
    limits_fin.max_worker_steps = 1000000u;
    limits_fin.allow_tracing = true;
    runtime::FinalizerExecutor finalizers(driver, services, state, limits_fin);
    struct RefreshState {
        types::InstantiationTable& table;
        types::LayoutTable& layouts;
        vm::ManagedHeap& heap;
        vm::StaticState& state;
        runtime::FinalizerExecutor& finalizers;
        const bcl::net10::TracingLayouts& tracing_layouts;
    } refresh_state{table, layouts, heap, state, finalizers, tracing_layouts};
    finalizers.set_refresh_callback(
        [](void* ctx) {
            auto& s = *static_cast<RefreshState*>(ctx);
            stage_r9_finalizers(s.table, s.layouts, s.heap, s.state, s.finalizers,
                                s.tracing_layouts, nullptr);
        },
        &refresh_state);
    runtime::TracingProviderConfig tcfg{};
    tcfg.present = true;
    tcfg.quiescence_mode = runtime::trace_quiescence_local;
    tcfg.max_transfer_bytes = 65536u;
    tcfg.provider_mask = runtime::trace_provider_mask_all;
    runtime::TracingSession tracing(1u, 64u, tcfg, std::make_unique<LocalTracingBridge>(),
                                    heap, layouts, &driver.completions(), &driver.gate());
    services.tracing = &tracing;
    struct R9Teardown {
        runtime::ManagedServices& svc;
        runtime::TracingSession& trc;
        runtime::FinalizerExecutor& fin;
        runtime::CooperativeDriver& drv;
        bool closed = false;
        void close_checked() {
            if (closed) return;
            closed = true;
            try {
                trc.request_domain_close();
                trc.poll_pending();
                fin.set_refresh_callback(nullptr, nullptr);
                fin.request_close();
                fin.close();
                drv.request_close();
                svc.tracing = nullptr;
            } catch (...) {
                try { fin.set_refresh_callback(nullptr, nullptr); fin.request_close(); fin.close(); } catch (...) {}
                try { drv.request_close(); } catch (...) {}
                svc.tracing = nullptr;
                throw;
            }
            require(!trc.faulted() && !trc.fault().has_value() && trc.pending_external() == 0u,
                    "r9 tracing close faulted or pending");
            require(!fin.fault().has_value(), "r9 finalizer close faulted");
            require(!drv.gate().progress().faulted, "r9 execution gate faulted on close");
        }
        ~R9Teardown() noexcept {
            if (closed) return;
            try { trc.request_domain_close(); trc.poll_pending(); } catch (...) {}
            try { fin.set_refresh_callback(nullptr, nullptr); fin.request_close(); fin.close(); } catch (...) {}
            try { drv.request_close(); } catch (...) {}
            svc.tracing = nullptr;
        }
    } teardown{services, tracing, finalizers, driver};
#if defined(NOVACLR_HAS_PLATFORM_SYNC)
    const auto plan = prepare::plan_managed_lifetime(
        table, table.entry({0, token}), {}, {}, {},
        prepare::LifetimePlanOptions{false, false}, true, {}, true, true);
    const auto program = runtime::compile_lifetime(plan, state, true, true, true);
#else
    const auto plan = prepare::plan_managed_lifetime(
        table, table.entry({0, token}), {}, {}, {},
        prepare::LifetimePlanOptions{false, false}, true, {}, true);
    const auto program = runtime::compile_lifetime(plan, state, true, true);
#endif
    stage_r9_finalizers(table, layouts, heap, state, finalizers, tracing_layouts, &plan);
#else
    const auto plan = prepare::plan_managed(table, table.entry({0, token}));
    const auto program = runtime::compile_calls(plan, state);
#endif
    std::puts("method,input,result");
    for (int i = 3; i < argc; ++i) {
        std::int32_t x = 0;
        const std::string_view text(argv[i]);
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), x);
        require(parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size(), "invalid argument");
        std::fprintf(stderr, "begin %s(%d) stress=%u\n", argv[1], x, static_cast<unsigned>(stress));
        Trace trace;
        interp::Execution execution{trace.events.size()};
        execution.user = &trace;
        execution.method_trace = Trace::observe;
        runtime::CallLimits limits{};
        runtime::CallStatus report;
#if defined(NOVA_PROFILE_R9_C2)
        runtime::CooperativeDriver::SyncScope sync(driver, true);
        sync.bind(execution, limits);
#endif
        const auto value = runtime::invoke_calls(program, state, &x, 1, execution, limits, &report, &services);
#if defined(NOVA_PROFILE_R9_C2)
        require(!report.faulted && !trace.overflowed && execution.executed >= trace.count,
                "faulted or incomplete trace");
#else
        require(!report.faulted && !trace.overflowed && execution.executed == trace.count,
                "faulted or incomplete trace");
#endif
#if defined(NOVA_PROFILE_R9_C2)
        require(!finalizers.fault().has_value() && !tracing.faulted() && !tracing.fault().has_value() &&
                !driver.gate().progress().faulted, "r9 domain faulted or not reusable");
#endif
        require((report.stress_collections != 0) == stress, "missing or unexpected stress collection");
        inspect(program, trace, scope, name, report);
        std::printf("%s,%d,%d\n", argv[1], x, value);
    }
#if defined(NOVA_PROFILE_R9_C2)
    teardown.close_checked();
#endif
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc >= 4, "trace METHOD normal|stress INPUT...");
        const std::string_view mode(argv[2]);
        require(mode == "normal" || mode == "stress", "invalid collection mode");
        run(argv[1], mode == "stress", argc, argv);
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "%s (token %08x IL %04x)\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
