// Test-only observer. Link the exact installed library, never a rebuilt VM.
#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include <novaclr/api.h>
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#if defined(NOVA_PROFILE_R9_C2)
#include "bcl/net10/resource_services.h"
#include "bcl/net10/tracing_services.h"
#include "runtime/cooperative_driver.h"
#include "runtime/tracing_session.h"
#include <set>
#include <unordered_map>
#include <utility>
#endif

#include <memory>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr;
using Id = std::uint32_t;
using Count = std::uint64_t;
using Code = il::Code;

void check(bool ok, const char* detail) {
    if (!ok) throw std::runtime_error(detail);
}

struct Image {
    std::vector<std::uint8_t> data;

    explicit Image(const std::filesystem::path& path) {
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        const auto size = static_cast<std::streamoff>(input.tellg());
        check(size > 0 && size <= UINT32_MAX, "invalid image size");
        data.resize(static_cast<std::size_t>(size));
        input.seekg(0);
        input.read(reinterpret_cast<char*>(data.data()), size);
        check(input.good(), "short read");
    }

    Bytes bytes() const { return {data.data(), static_cast<Id>(data.size())}; }
};

struct Event {
    Id method, pc, il;
    Count interpreted, compiled, filters, collections, polls;
};

struct Trace {
    runtime::CallStatus status;
    std::vector<Event> events;
    bool overflowed = false;
    explicit Trace(std::size_t limit) { events.reserve(limit); }

    static void capture(void* user, Id method, Id pc, Id il) noexcept {
        auto& self = *static_cast<Trace*>(user);
        const auto& s = self.status;
        if (self.events.size() < self.events.capacity()) {
            self.events.push_back({method, pc, il, s.interpreted_entries, s.compiled_entries,
                                   s.filters, s.collection_calls, s.gc_polls});
        } else {
            self.overflowed = true;
        }
    }
};

bool is_call(Code op) {
    return op == Code::Call || op == Code::Callvirt || op == Code::Newobj;
}

#if defined(NOVA_PROFILE_R9_C2)
bool is_call_site(ir::ManagedOp op) noexcept {
    return op == ir::ManagedOp::Call || op == ir::ManagedOp::CallVirt ||
           op == ir::ManagedOp::NewObject || op == ir::ManagedOp::NewDelegate ||
           op == ir::ManagedOp::InvokeDelegate;
}

bool is_field_site(ir::ManagedOp op) noexcept {
    return op == ir::ManagedOp::LoadField || op == ir::ManagedOp::FieldAddress;
}
#endif

// Retain closed shapes in the raw evidence. IDs alone have no meaning outside
// one preparation. Physical image indices are resolved to pinned hashes offline.
std::string type_key(const types::InstantiationTable& table, Id id) {
    const auto& type = table.type(id);
    std::string key = std::to_string(type.definition.image) + ":" + std::to_string(type.definition.token)
                    + ":" + std::to_string(type.element) + "[";
    for (auto arg : type.arguments) key += type_key(table, arg) + ";";
    return key + "]";
}

std::string method_key(const types::InstantiationTable& table, Id id) {
    const auto& method = table.method(id);
    std::string key = type_key(table, method.owner) + "<";
    for (auto arg : method.arguments) key += type_key(table, arg) + ";";
    return key + ">";
}

void emit(const runtime::CallProgram& program, types::InstantiationTable& table, const Trace& trace) {
    std::map<Id, std::map<Id, il::Decoded>> bodies;

    Count entries = 0;
    for (std::size_t i = 0; i < trace.events.size(); ++i) {
        const auto& e = trace.events[i];
        const auto& method = program.method(e.method);
        check(method.code.il_offsets.at(e.pc) == e.il, "reverse IL mismatch");
        const auto& def = table.method(e.method).definition;
        check(def.image == method.image && def.token == method.token, "wrong closed method");
        auto& body = bodies[e.method];
        if (body.empty()) {
            const auto source = table.scope().image(method.image).body(method.token);
            for (const auto& ins : il::decode(source.il)) body.emplace(ins.il_offset, ins);
        }
        const auto ins = interp::decode(method.code, e.pc);
        const auto count = e.interpreted + e.compiled;
        check(count == entries || count == entries + 1, "missing frame event");
        const bool entry = count != entries;
        entries = count;
        Id service = 0, symbol = 0;
        types::Definition target{};
        std::string closure = "-";
        const char* op = "slot";
        const ir::ManagedSite* site_ptr = nullptr;
        if (ins.op == ir::Op::Managed) {
            site_ptr = &method.code.sites.at(ins.y);
            check(site_ptr->il_offset == e.il, "site mismatch");
            service = site_ptr->binding.service;
            symbol = site_ptr->binding.symbol;
            op = "managed";
        } else if (ins.op == ir::Op::Nop) {
            op = "nop";
        } else if (ins.op == ir::Op::ConstI32) {
            op = "const";
        }
#if defined(NOVA_PROFILE_R9_C2)
        const auto raw_it = body.find(e.il);
        const bool has_raw = raw_it != body.end();
        Code raw_code = has_raw ? raw_it->second.code : Code::Nop;
        Id raw_operand = has_raw ? raw_it->second.operand : 0;
        if (method.image == 0) {
            // User-image code is never projected: always verify exact raw IL
            // and bind identity, even when targeting a high-bit R9 service.
            check(has_raw, "synthetic IL offset in user method");
            if (is_call(raw_code)) {
                const auto id = table.bind_method(e.method, raw_operand);
                target = table.method(id).definition;
                closure = method_key(table, id);
                if (service) {
                    if ((service & 0x80000000u) != 0) {
                        check(symbol == id, "service identity mismatch");
                    } else {
                        const auto kind = static_cast<bcl::net10::Service>(service);
                        if (kind == bcl::net10::Service::FieldSpanData ||
                            kind == bcl::net10::Service::InitializeArrayData) {
                            check(program.field_owner(symbol) == table.field(symbol).owner,
                                  "service field identity mismatch");
                        } else {
                            check(symbol == id, "service identity mismatch");
                        }
                    }
                }
            } else if (service && (raw_code == Code::Ldfld || raw_code == Code::Ldflda)) {
                check((service & 0x80000000u) == 0, "unexpected high-bit field service in user method");
                const auto id = table.bind_field(e.method, raw_operand);
                check(symbol == id, "projection identity mismatch");
                target = table.field(id).definition;
                closure = type_key(table, table.field(id).owner);
            }
        } else {
            // Framework-image code may execute projected R9 wrappers whose
            // synthetic offsets collide with unexecuted raw IL. Never attribute
            // call/field targets or phantom CIL call opcodes to non-call sites.
            const bool call_site = site_ptr && is_call_site(site_ptr->op);
            const bool field_site = site_ptr && is_field_site(site_ptr->op);
            if ((service & 0x80000000u) != 0) {
                if (!has_raw || !is_call(raw_code) || !call_site) {
                    raw_code = Code::Nop;
                    raw_operand = 0;
                }
                if (symbol) {
                    target = table.method(symbol).definition;
                    closure = method_key(table, symbol);
                }
            } else if (call_site && has_raw && is_call(raw_code)) {
                const auto id = table.bind_method(e.method, raw_operand);
                target = table.method(id).definition;
                closure = method_key(table, id);
                if (service) {
                    const auto kind = static_cast<bcl::net10::Service>(service);
                    if (kind == bcl::net10::Service::FieldSpanData ||
                        kind == bcl::net10::Service::InitializeArrayData) {
                        check(program.field_owner(symbol) == table.field(symbol).owner,
                              "service field identity mismatch");
                    } else {
                        check(symbol == id, "service identity mismatch");
                    }
                }
            } else if (field_site && has_raw && service &&
                       (raw_code == Code::Ldfld || raw_code == Code::Ldflda)) {
                const auto id = table.bind_field(e.method, raw_operand);
                check(symbol == id, "projection identity mismatch");
                target = table.field(id).definition;
                closure = type_key(table, table.field(id).owner);
            } else if (has_raw && is_call(raw_code)) {
                raw_code = Code::Nop;
                raw_operand = 0;
            }
        }
        std::cout << i + 1 << ',' << e.method << ',' << method.image << ',' << method.token << ','
                  << e.pc << ',' << e.il << ',' << entry << ',' << (method.compiled ? "aot" : "interp")
                  << ',' << static_cast<Id>(raw_code) << ',' << raw_operand << ',' << op << ',' << ins.next
                  << ',' << symbol << ',' << service << ',' << target.image << ',' << target.token
                  << ',' << method_key(table, e.method) << ',' << closure << ',' << e.interpreted
                  << ',' << e.compiled << ',' << e.filters << ',' << e.collections << ',' << e.polls << '\n';
#else
        (void)site_ptr;
        const auto& raw = body.at(e.il);
        // Resolve the original use after execution. Projections can carry a
        // FieldId, and type-query folding can remove a call site altogether.
        if (is_call(raw.code)) {
            const auto id = table.bind_method(e.method, raw.operand);
            target = table.method(id).definition;
            closure = method_key(table, id);
            if (service) {
                const auto kind = static_cast<bcl::net10::Service>(service);
                if (kind == bcl::net10::Service::FieldSpanData ||
                    kind == bcl::net10::Service::InitializeArrayData) {
                    check(program.field_owner(symbol) == table.field(symbol).owner,
                          "service field identity mismatch");
                } else {
                    check(symbol == id, "service identity mismatch");
                }
            }
        } else if (service && (raw.code == Code::Ldfld || raw.code == Code::Ldflda)) {
            const auto id = table.bind_field(e.method, raw.operand);
            check(symbol == id, "projection identity mismatch");
            target = table.field(id).definition;
            closure = type_key(table, table.field(id).owner);
        }
        std::cout << i + 1 << ',' << e.method << ',' << method.image << ',' << method.token << ','
                  << e.pc << ',' << e.il << ',' << entry << ',' << (method.compiled ? "aot" : "interp")
                  << ',' << static_cast<Id>(raw.code) << ',' << raw.operand << ',' << op << ',' << ins.next
                  << ',' << symbol << ',' << service << ',' << target.image << ',' << target.token
                  << ',' << method_key(table, e.method) << ',' << closure << ',' << e.interpreted
                  << ',' << e.compiled << ',' << e.filters << ',' << e.collections << ',' << e.polls << '\n';
#endif
    }
    check(entries == trace.status.interpreted_entries + trace.status.compiled_entries, "frame count mismatch");
}

NCR_Status code(Error error) {
    switch (error) {
        case Error::BadArgument: return NCR_BAD_ARGUMENT;
        case Error::StaleHandle: return NCR_STALE_HANDLE;
        case Error::WrongState: return NCR_WRONG_STATE;
        case Error::BadImage: return NCR_BAD_IMAGE;
        case Error::ResolutionFailed: return NCR_RESOLUTION_FAILED;
        case Error::Unsupported: return NCR_UNSUPPORTED;
        case Error::LimitExceeded: return NCR_LIMIT_EXCEEDED;
        case Error::OutOfMemory: return NCR_OUT_OF_MEMORY;
        case Error::ManagedException: return NCR_MANAGED_EXCEPTION;
        case Error::InternalError: return NCR_INTERNAL_ERROR;
        case Error::CallbackFailed: return NCR_CALLBACK_FAILED;
    }
    throw std::runtime_error("unknown error");
}

#if defined(NOVA_PROFILE_R9_C2)
class LocalTraceBridge final : public runtime::TracingHostBridge {
public:
    void bind_gate(runtime::TracingGateSink*) noexcept override {}

    std::int32_t register_source(std::uint32_t, const std::uint8_t*, const std::uint8_t*,
                                 std::uint32_t, std::uint64_t,
                                 std::uint64_t* native_handle) noexcept override {
        if (!native_handle) return runtime::host_status_bad_argument;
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
        if (!quiescent) return runtime::host_status_bad_argument;
        *quiescent = 1u;
        return runtime::host_status_ok;
    }

    std::int32_t release_source(std::uint64_t, std::uint32_t,
                                std::uint32_t* outcome) noexcept override {
        if (!outcome) return runtime::host_status_bad_argument;
        *outcome = runtime::trace_outcome_completed;
        return runtime::host_status_ok;
    }

    bool has_write_event() const noexcept override { return true; }

    std::int32_t write_event(std::uint64_t, const runtime::TraceEventView&,
                             const std::uint8_t*, std::uint32_t) noexcept override {
        return runtime::host_status_ok;
    }

private:
    std::uint64_t next_handle_ = 0;
};
#endif

struct Session {
    types::InstantiationTable table;
    types::LayoutTable layouts;
    vm::StaticState statics;
    vm::ManagedHeap heap;
    runtime::ManagedServices services;
    std::map<Id, runtime::CallProgram> programs;
#if defined(NOVA_PROFILE_R9_C2)
    bcl::net10::TracingLayouts tracing_layouts{};
    std::unique_ptr<runtime::CooperativeDriver> driver;
    std::unique_ptr<runtime::FinalizerExecutor> finalizers;
    std::unique_ptr<runtime::TracingSession> tracing;
#endif

    explicit Session(const types::BindingScope& scope)
        : table(scope), layouts(table), heap(table, layouts), services{table, layouts, heap} {
#if defined(NOVA_PROFILE_R9_C2)
        (void)bcl::net10::verify_resource_layouts(table, layouts);
        tracing_layouts = bcl::net10::verify_tracing_layouts(table, layouts);
        driver = std::make_unique<runtime::CooperativeDriver>(1u, 1u, statics, &services, 1u);
        runtime::FinalizerLimits fl{};
        fl.domain_id = 1u;
        fl.max_tickets_per_wait = 64u;
        fl.max_worker_steps = 1000000ull;
        fl.allow_tracing = true;
        finalizers = std::make_unique<runtime::FinalizerExecutor>(*driver, services, statics, fl);
        finalizers->set_refresh_callback(&Session::refresh_finalizers, this);
        runtime::TracingProviderConfig tcfg{};
        tcfg.present = true;
        tcfg.quiescence_mode = runtime::trace_quiescence_local;
        tcfg.max_transfer_bytes = 4096u;
        tcfg.provider_mask = runtime::trace_provider_mask_all;
        tracing = std::make_unique<runtime::TracingSession>(
            1u, 64u, tcfg, std::make_unique<LocalTraceBridge>(),
            heap, layouts, &driver->completions(), &driver->gate());
        services.tracing = tracing.get();
#endif
    }

#if defined(NOVA_PROFILE_R9_C2)
    ~Session() noexcept {
        try {
            if (tracing) tracing->request_domain_close();
            heap.resources().revoke();
            if (finalizers) {
                finalizers->request_close();
                finalizers->close();
            }
            if (driver) {
                driver->request_close();
                runtime::Delivery delivery{};
                (void)driver->advance(threading::CompletionQueue::Deadline::max(), delivery);
            }
        } catch (...) {
        }
        tracing.reset();
        finalizers.reset();
        driver.reset();
    }

    prepare::CallPlan plan_r9(types::MethodId method_id,
                              const std::set<types::TypeId>& receivers) {
#if defined(NOVACLR_HAS_PLATFORM_SYNC)
        return prepare::plan_managed_lifetime(
            table, method_id, {}, heap.delegate_targets(), receivers,
            prepare::LifetimePlanOptions{false, false}, true,
            heap.function_targets(), true, true);
#else
        return prepare::plan_managed_lifetime(
            table, method_id, {}, heap.delegate_targets(), receivers,
            prepare::LifetimePlanOptions{false, false}, true,
            heap.function_targets(), true);
#endif
    }

    runtime::CallProgram compile_r9(const prepare::CallPlan& plan) {
#if defined(NOVACLR_HAS_PLATFORM_SYNC)
        return runtime::compile_lifetime(plan, statics, true, true, true);
#else
        return runtime::compile_lifetime(plan, statics, true, true);
#endif
    }

    runtime::CallProgram compile_r9_finalizer(const prepare::CallPlan& plan) {
#if defined(NOVACLR_HAS_PLATFORM_SYNC)
        return runtime::compile_finalizer(plan, statics, true, true, true);
#else
        return runtime::compile_finalizer(plan, statics, true, true);
#endif
    }

    void stage_finalizers(const prepare::CallPlan* plan) {
        if (!finalizers) return;
        std::vector<types::TypeId> pending_types;
        std::set<types::TypeId> seen_types;
        std::set<types::TypeId> staged_receivers = heap.known_receivers();
        auto enqueue_type = [&](types::TypeId type) {
            if (!type) return;
            const auto fin = layouts.finalizable_object_data(type).finalizer;
            if (fin && seen_types.insert(type).second) pending_types.push_back(type);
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
                if (tracing_layouts.override_event_provider) {
                    staged_receivers.insert(tracing_layouts.override_event_provider);
                }
                if (tracing_layouts.etw_event_provider) {
                    staged_receivers.insert(tracing_layouts.etw_event_provider);
                }
                if (tracing_layouts.eventpipe_event_provider) {
                    staged_receivers.insert(tracing_layouts.eventpipe_event_provider);
                }
                if (tracing_layouts.weak_ref_event_provider) {
                    staged_receivers.insert(tracing_layouts.weak_ref_event_provider);
                }
                enqueue_type(tracing_layouts.override_event_provider);
                enqueue_type(tracing_layouts.weak_ref_event_provider);
            }
        };
        if (plan) collect_from_plan(*plan);
        const auto stale_methods = finalizers->stale_finalizer_methods();
        if (pending_types.empty() && stale_methods.empty()) return;

        std::unordered_map<types::MethodId, runtime::CallProgram> staged_new;
        std::vector<std::pair<types::TypeId, types::MethodId>> staged_bindings;
        std::vector<std::pair<types::MethodId, runtime::CallProgram>> staged_refreshes;
        std::set<types::MethodId> refreshing(stale_methods.begin(), stale_methods.end());

        for (const auto stale_method : stale_methods) {
            const auto fplan = plan_r9(stale_method, staged_receivers);
            auto fprog = compile_r9_finalizer(fplan);
            collect_from_plan(fplan);
            staged_refreshes.emplace_back(stale_method, std::move(fprog));
        }
        constexpr std::size_t max_finalizable_types = 256;
        for (std::size_t i = 0; i < pending_types.size(); ++i) {
            if (i >= max_finalizable_types) {
                throw Failure{Error::LimitExceeded, "Finalizable type discovery limit exceeded"};
            }
            const auto type = pending_types[i];
            const auto fin = layouts.finalizable_object_data(type).finalizer;
            if (!fin) continue;
            if (finalizers->approved_finalizer(type) == 0) {
                staged_bindings.emplace_back(type, fin);
            }
            if (!finalizers->has_program(fin) && !staged_new.count(fin) && !refreshing.count(fin)) {
                const auto fplan = plan_r9(fin, staged_receivers);
                auto fprog = compile_r9_finalizer(fplan);
                collect_from_plan(fplan);
                staged_new.emplace(fin, std::move(fprog));
            }
        }
        for (auto& [fin, prog] : staged_new) {
            if (!prog.dispatch().supports_receivers(table, staged_receivers)) {
                prog = compile_r9_finalizer(plan_r9(fin, staged_receivers));
            }
        }
        for (auto& [fin, prog] : staged_refreshes) {
            if (!prog.dispatch().supports_receivers(table, staged_receivers)) {
                prog = compile_r9_finalizer(plan_r9(fin, staged_receivers));
            }
        }
        for (auto& [fin, prog] : staged_refreshes) {
            (void)finalizers->replace_finalizer_program(fin, std::move(prog));
        }
        for (const auto& [type, fin] : staged_bindings) {
            const auto it = staged_new.find(fin);
            if (it != staged_new.end()) {
                finalizers->register_finalizer(type, std::move(it->second));
                staged_new.erase(it);
            } else {
                finalizers->register_finalizer_alias(type, fin);
            }
        }
    }

    static void refresh_finalizers(void* state) {
        static_cast<Session*>(state)->stage_finalizers(nullptr);
    }
#endif

    // Execution uses the same 1M-step budget and one program per successful
    // preparation. Observe after returning, with no hooks into the C host.
    bool exercise(const metadata::CliImage& app, const std::string& name, std::int32_t arg, Trace& trace) {
        constexpr Id limit = 1000000;
        trace.events.clear();
        trace.status = {};
        trace.overflowed = false;
        interp::Execution execution{limit};
        execution.user = &trace;
        execution.method_trace = Trace::capture;
        Id token = 0;
        std::int32_t result = 0;
        const runtime::CallProgram* program = nullptr;
        try {
            token = app.resolve_i32("Surface.Batch", name, "i32(i32)");
            auto found = programs.find(token);
#if defined(NOVA_PROFILE_R9_C2)
            const bool reusable = found != programs.end() &&
                found->second.dispatch().supports_delegates(heap.delegate_targets()) &&
                found->second.dispatch().supports_functions(heap.function_targets()) &&
                found->second.dispatch().supports_receivers(table, heap.known_receivers());
            if (!reusable) {
                const auto plan = plan_r9(table.entry({0, token}), heap.known_receivers());
                auto compiled = compile_r9(plan);
                stage_finalizers(&plan);
                found = programs.insert_or_assign(token, std::move(compiled)).first;
            } else {
                stage_finalizers(nullptr);
            }
            program = &found->second;
            runtime::CallLimits limits{};
            runtime::CooperativeDriver::SyncScope sync_scope(*driver, true);
            sync_scope.bind(execution, limits);
            result = runtime::invoke_calls(*program, statics, &arg, 1, execution, limits, &trace.status, &services);
            if (finalizers && finalizers->fault()) throw *finalizers->fault();
            if (tracing && tracing->fault()) throw *tracing->fault();
            if (tracing && tracing->faulted()) {
                throw Failure{Error::CallbackFailed, "Tracing session faulted"};
            }
#else
            if (found == programs.end()) {
                const auto plan = prepare::plan_managed(table, table.entry({0, token}));
                found = programs.emplace(token, runtime::compile_calls(plan, statics)).first;
            }
            program = &found->second;
            result = runtime::invoke_calls(*program, statics, &arg, 1, execution, {}, &trace.status, &services);
#endif
        } catch (const Failure& failure) {
            // No rejected row supplies evidence of a successfully executed call.
            std::cout << "@\t" << name << '\t' << arg << '\t' << code(failure.code) << "\t0\t"
                      << token << '\t' << execution.executed << '\t' << failure.reason << '\n';
#if defined(NOVA_PROFILE_R9_C2)
            return !trace.status.faulted && failure.code != Error::InternalError &&
                   failure.code != Error::CallbackFailed &&
                   !(finalizers && finalizers->fault().has_value()) &&
                   !(tracing && tracing->faulted());
#else
            return !trace.status.faulted && failure.code != Error::InternalError;
#endif
        }
        const auto& status = trace.status;
#if defined(NOVA_PROFILE_R9_C2)
        check(!status.faulted && !trace.overflowed && execution.executed >= trace.events.size(),
              "trace not complete");
#else
        check(!status.faulted && !trace.overflowed && execution.executed == trace.events.size(),
              "trace not complete");
#endif
        emit(*program, table, trace);
        std::cout << "@\t" << name << '\t' << arg << "\t0\t" << result << '\t' << token << '\t'
                  << trace.events.size() << '\t' << status.interpreted_entries << '\t'
                  << status.compiled_entries << '\t' << status.filters << '\t'
                  << status.collection_calls << '\t' << status.gc_polls << '\n';
        return true;
    }
};

void batch(const char* input, const std::vector<std::string>& extra_fx) {
    const metadata::CliImage app(Image("Surface.dll").bytes());
    std::vector<std::string> names = {
        "System.Private.CoreLib.dll", "System.Runtime.dll", "System.Collections.dll"
    };
    names.insert(names.end(), extra_fx.begin(), extra_fx.end());
    std::vector<std::unique_ptr<loader::FrameworkInput>> owned;
    std::vector<const metadata::CliImage*> images = {&app};
    std::vector<const loader::FrameworkInput*> frameworks;
    owned.reserve(names.size());
    for (const auto& name : names) {
        owned.push_back(std::make_unique<loader::FrameworkInput>(Image(name).bytes(), "win-x64"));
        images.push_back(&owned.back()->image());
        frameworks.push_back(owned.back().get());
    }
    const types::BindingScope scope(images, frameworks);
    Trace trace(1000000);
    std::unique_ptr<Session> session;
    std::ifstream requests(input);
    check(requests.good(), "open requests");
    std::string name;
    std::int32_t arg;
    while (requests >> name >> arg) {
        if (!session) {
            session = std::make_unique<Session>(scope);
            std::cout << "open\n";
        }
        if (!session->exercise(app, name, arg, trace)) session.reset();
        std::cout.flush();
        check(std::cout.good(), "write trace");
    }
    check(requests.eof(), "read requests");
}
}  // namespace

int main(int argc, char** argv) {
    try {
        std::ios::sync_with_stdio(false);
        check(argc >= 2 && argc <= 10, "supply request file");
        std::vector<std::string> extra_fx;
        for (int i = 2; i < argc; ++i) extra_fx.emplace_back(argv[i]);
        batch(argv[1], extra_fx);
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::cerr << "observer error " << failure.reason << " token=" << failure.token << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
