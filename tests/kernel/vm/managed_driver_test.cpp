#include "runtime/call_driver.h"
#include "runtime/cooperative_driver.h"
#include "runtime/host_values.h"

#include "bcl/net10/lifetime_services.h"
#include "bcl/net10/service_catalog.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using namespace novaclr;

void check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

struct Input {
    std::vector<std::uint8_t> data;

    explicit Input(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const std::streamoff size = file.tellg();
        check(size > 0 && size <= UINT32_MAX, "invalid image size");
        data.resize(static_cast<std::size_t>(size));
        file.seekg(0);
        file.read(reinterpret_cast<char*>(data.data()), size);
        check(file.good(), "image read failed");
    }

    Bytes bytes() const { return {data.data(), static_cast<std::uint32_t>(data.size())}; }
};

struct Trace {
    std::array<std::uint32_t, 32> entries{};
    std::size_t count = 0;
    std::uint64_t steps = 0;
    std::uint64_t polls = 0;
    std::uint64_t cancel_at = 0;
    const gc::PreciseHeap* heap = nullptr;
    std::uint32_t live_after_array = 0;

    // Pre-charge cancellation only. A root map is not yet installed here.
    static void poll(void* user, std::uint32_t, std::uint32_t, std::uint32_t) {
        auto& self = *static_cast<Trace*>(user);
        if (++self.polls == self.cancel_at) {
            throw Failure{Error::LimitExceeded, "test poll cancellation"};
        }
    }

    static void observe(void* user, std::uint32_t id, std::uint32_t pc, std::uint32_t il) noexcept {
        auto& self = *static_cast<Trace*>(user);
        ++self.steps;
        if (self.heap && self.count == 1 && il == 6) {
            self.live_after_array = self.heap->live_objects();
        }
        if (pc == 0) {
            if (self.count < self.entries.size()) {
                self.entries[self.count] = id;
            }
            ++self.count;
        }
    }
};

void reject_unlowered(types::InstantiationTable& table, types::MethodId entry) {
    // Corrupt only the first managed site of an otherwise bound graph. The
    // publication gate must reject it before registering static declarations.
    auto plan = prepare::plan_managed(table, entry);
    check(plan.methods.front().id == entry, "missing planned entry");
    auto& site = plan.methods.front().checked.sites.at(0);
    vm::StaticState state;
    const auto before = state.retained_bytes();
    for (const auto op : {ir::ManagedOp::TypeToken, ir::ManagedOp::StaticAddress,
                          static_cast<ir::ManagedOp>(255), ir::ManagedOp::LocalAlloc,
                          ir::ManagedOp::Return}) {
        site.op = op;
        if (op == ir::ManagedOp::LocalAlloc) {
            site.result = {ir::Kind::ByRef, table.primitive(3)};
            site.binding = {};
        }
        if (op == ir::ManagedOp::Return) {
            site.destination = 0;
            site.result = {};
        }
        try {
            (void)runtime::compile_calls(plan, state);
            check(false, "unexecutable managed site published");
        } catch (const Failure& failure) {
            // A malformed binding of a supported address operation now
            // fails encoding before the driver's unsupported-site check.
            const auto expected = op == ir::ManagedOp::StaticAddress ? Error::InternalError : Error::Unsupported;
            check(failure.code == expected && failure.steps == 0 &&
                  failure.token == plan.methods.front().definition.token &&
                  failure.image_index == 0 && failure.il_offset == site.il_offset &&
                  state.retained_bytes() == before, "unlowered site changed static state or lost origin");
        }
    }
}

void pressure(types::InstantiationTable& table, types::LayoutTable& layouts, types::MethodId entry) {
    const auto plan = prepare::plan_managed(table, entry);
    const std::int32_t arg = 37;
    {
        vm::StaticState statics;
        const auto program = runtime::compile_calls(plan, statics);
        vm::ManagedHeap heap(table, layouts);
        runtime::ManagedServices services{table, layouts, heap};
        interp::Execution execution{10000};
        Trace trace;
        trace.cancel_at = 3;
        execution.safepoint = Trace::poll;
        execution.safepoint_context = &trace;
        execution.user = &trace;
        execution.method_trace = Trace::observe;
        runtime::CallStatus report;
        try {
            runtime::invoke_calls(program, statics, &arg, 1, execution, {}, &report, &services);
            check(false, "pre-charge cancellation ignored");
        } catch (const Failure& failure) {
            check(failure.code == Error::LimitExceeded && failure.steps == 2 && failure.il_offset == 6 &&
                  execution.executed == 2 && trace.steps == 2 && trace.polls == 3 &&
                  heap.heap().live_objects() == 1 && report.faulted && !report.handlers,
                  "cancelled instruction was charged, traced or replayed");
        }
    }
    for (const auto oversized : {true, false}) {
        vm::StaticState statics;
        const auto program = runtime::compile_calls(plan, statics);
        vm::ManagedHeap heap(table, layouts, oversized ? 1u : 4096u, 1);
        runtime::ManagedServices services{table, layouts, heap};
        interp::Execution execution{10000};
        runtime::CallStatus report;
        try {
            runtime::invoke_calls(program, statics, &arg, 1, execution, {}, &report, &services);
            check(false, "allocation limit ignored");
        } catch (const Failure& failure) {
            const auto steps = oversized ? 2u : 6u;
            check(failure.code == Error::LimitExceeded && failure.steps == steps &&
                  execution.executed == steps && failure.il_offset == (oversized ? 1u : 13u) &&
                  failure.token == program.entry().token && failure.image_index == 0 &&
                  report.faulted && !report.handlers && report.interpreted_entries == 1,
                  "allocation failure was replayed or lost its origin");
            check(report.pressure_collections == (oversized ? 0u : 1u) &&
                  report.pressure_freed == 0 && heap.heap().live_objects() == (oversized ? 0u : 1u),
                  "oversized allocation triggered a sweep or lost a live receiver");
        }
    }

    // At 75% occupancy the next allocation would still fit. Reclaim the
    // unrooted objects now, without waiting for an allocation to fail.
    {
        vm::StaticState statics;
        const auto program = runtime::compile_calls(plan, statics);
        vm::ManagedHeap heap(table, layouts, 4096, 4);
        runtime::ManagedServices services{table, layouts, heap};
        for (const auto& site : program.entry().code.sites) {
            if (site.op == ir::ManagedOp::NewObject) {
                for (int i = 0; i < 3; ++i) {
                    heap.allocate(site.result.type);
                }
                break;
            }
        }
        runtime::CallStatus report;
        interp::Execution execution{10000};
        Trace trace;
        trace.heap = &heap.heap();
        execution.user = &trace;
        execution.method_trace = Trace::observe;
        const auto result = runtime::invoke_calls(program, statics, &arg, 1, execution, {}, &report, &services);
        check(result == arg && trace.live_after_array == 1 &&
              report.pressure_collections == 1 && report.pressure_freed == 3 &&
              report.collection_calls == 1 && report.last_marked == 2 && !heap.heap().should_collect(),
              "soft pressure was not reset after a successful sweep");
    }

    // The explicit sweep kept both objects alive. At the next invocation
    // those frames have exited and the same heap can reclaim both objects.
    vm::StaticState statics;
    const auto program = runtime::compile_calls(plan, statics);
    vm::ManagedHeap heap(table, layouts, 4096, 2);
    runtime::ManagedServices services{table, layouts, heap};
    for (const auto expected : {0u, 1u, 1u}) {
        runtime::CallStatus report;
        interp::Execution execution{10000};
        const auto result = runtime::invoke_calls(program, statics, &arg, 1, execution, {}, &report, &services);
        check(result == arg && !report.faulted && execution.executed == 39 &&
              report.interpreted_entries == 6 && report.collection_calls == 1 &&
              report.pressure_collections == expected && report.pressure_freed == 2 * expected &&
              report.last_roots == 1 && report.last_marked == 2 && heap.heap().live_objects() == 2,
              "pressure collection did not preserve the instruction trace and roots");
    }
    std::puts("Allocation pressure OK");
}

void span_returns(const std::filesystem::path& path, const std::filesystem::path& framework) {
    using loader::FrameworkInput;
    const metadata::CliImage cases(Input(path).bytes());
    const FrameworkInput core(Input(framework / "System.Private.CoreLib.dll").bytes(), "win-x64");
    const FrameworkInput runtime(Input(framework / "System.Runtime.dll").bytes(), "win-x64");
    const FrameworkInput collections(Input(framework / "System.Collections.dll").bytes(), "win-x64");
    const types::BindingScope scope({&cases, &core.image(), &runtime.image(), &collections.image()},
                                    {&core, &runtime, &collections});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    const auto plan = [&](const char* name) {
        const auto token = cases.resolve_i32("Nova.Tests.SpanReturns", name, "i32(i32)");
        return prepare::plan_managed(table, table.entry({0, token}));
    };
    try {
        (void)plan("Untrusted");
        check(false, "missing lifetime proof accepted");
    } catch (const Failure& failure) {
        check(failure.code == Error::Unsupported && !failure.steps && failure.image_index == 0 &&
              cases.method(failure.token).name == "Identity", "untrusted return failed at the wrong method");
    }

    for (const auto name : {"Mutable", "Frozen", "Narrowed"}) {
        const auto prepared = plan(name);
        const std::string_view kind = name;
        for (const std::int32_t count : {0, 3, 5}) {
            vm::StaticState statics;
            vm::ManagedHeap heap(table, layouts);
            runtime::ManagedServices services{table, layouts, heap, true};
            const auto program = runtime::compile_calls(prepared, statics);
            Trace trace;
            interp::Execution execution{10000};
            execution.user = &trace;
            execution.method_trace = Trace::observe;
            runtime::CallStatus report;
            const auto value = runtime::invoke_calls(program, statics, &count, 1, execution, {}, &report, &services);
            check(!report.faulted && value == count && trace.count <= trace.entries.size() &&
                  trace.steps == execution.executed, "unexpected span result or progress");
            check(report.collection_calls == 1 && report.last_marked == 1 && report.last_roots == 1 &&
                  report.stress_collections > 0, "returned span did not keep its array alive by itself");
            unsigned conversions = 0;
            unsigned narrowed = 0;
            for (std::size_t i = 0; i < trace.count; ++i) {
                const auto& method = program.method(trace.entries[i]);
                if (method.image == 1 && core.image().method(method.token).name == "op_Implicit") {
                    ++conversions;
                    if (method.returns_read_only_span) {
                        ++narrowed;
                    }
                }
            }
            check(conversions == (kind == "Narrowed" ? 2u : 1u) &&
                  narrowed == (kind == "Mutable" ? 0u : 1u), "incomplete managed span conversion trace");
            std::printf("Span %s(%d) = %d, steps %llu, roots %llu\n", name, count, value,
                        static_cast<unsigned long long>(execution.executed),
                        static_cast<unsigned long long>(report.last_roots));
        }
    }
}

void test(const std::filesystem::path& path, const std::filesystem::path& framework) {
    using loader::FrameworkInput;
    const metadata::CliImage cases(Input(path).bytes());
    const FrameworkInput core(Input(framework / "System.Private.CoreLib.dll").bytes(), "win-x64");
    const FrameworkInput runtime(Input(framework / "System.Runtime.dll").bytes(), "win-x64");
    const FrameworkInput collections(Input(framework / "System.Collections.dll").bytes(), "win-x64");
    const types::BindingScope scope({&cases, &core.image(), &runtime.image(), &collections.image()},
                                    {&core, &runtime, &collections});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap};
    const auto compile = [&](const char* name) {
        const auto token = cases.resolve_i32("Nova.Tests.KernelCases", name, "i32(i32)");
        const auto plan = prepare::plan_managed(table, table.entry({0, token}));
        return runtime::compile_calls(plan, statics);
    };
    const auto interior = compile("Interior");
    reject_unlowered(table, interior.entry().id);
    {
        // ReadAfterCollection is valid as a nested call with a tracked byref.
        // No host argument word can supply its owner and lifetime.
        types::MethodId borrowed = 0;
        for (const auto& site : interior.entry().code.sites) {
            if (site.op == ir::ManagedOp::Call && !site.binding.parameters.empty() &&
                site.binding.parameters.front().kind == ir::Kind::ByRef) {
                borrowed = site.binding.symbol;
                break;
            }
        }
        check(borrowed != 0, "missing nested borrowed argument");
        const auto plan = prepare::plan_managed(table, borrowed);
        try {
            (void)runtime::compile_calls(plan, statics);
            check(false, "host entry accepted a borrowed argument");
        } catch (const Failure& failure) {
            check(failure.code == Error::Unsupported && !failure.steps &&
                  failure.token == table.method(borrowed).definition.token,
                  "borrowed host entry lost its origin");
        }
    }
    pressure(table, layouts, interior.entry().id);
    {
        // Reusing numeric type IDs from a second directory must never route
        // a frame into foreign heap or layout storage, even for identical IL.
        types::InstantiationTable other(scope);
        types::LayoutTable other_layouts(other);
        vm::ManagedHeap other_heap(other, other_layouts);
        runtime::ManagedServices other_services{other, other_layouts, other_heap};
        const std::int32_t arg = 37;
        interp::Execution execution{10000};
        try {
            runtime::invoke_calls(interior, statics, &arg, 1, execution, {}, nullptr, &other_services);
            check(false, "foreign directory accepted");
        } catch (const Failure& failure) {
            check(failure.code == Error::WrongState && execution.executed == 0 &&
                  other_heap.heap().live_objects() == 0, "foreign directory side effect");
        }
    }
    for (const auto arg : {37, -9}) {
        runtime::CallStatus report;
        interp::Execution execution{10000};
        Trace trace;
        execution.user = &trace;
        execution.method_trace = Trace::observe;
        services.collect_at_stops = arg < 0;
        const auto result = runtime::invoke_calls(interior, statics, &arg, 1, execution, {}, &report, &services);
        check(result == arg && !report.faulted, "interior read failed");
        check(trace.count == 6 && report.interpreted_entries == 6 &&
              report.compiled_entries == 0, "unexpected entry count");
        const char* expected[]{"Interior", ".ctor", ".ctor", "ReadAfterCollection", "Collect", "_Collect"};
        constexpr std::uint32_t origins[]{0, 0, 1, 0, 1, 1};
        for (std::size_t i = 0; i < trace.count; ++i) {
            const auto& method = interior.method(trace.entries[i]);
            check(method.image == origins[i] &&
                  scope.image(method.image).method(method.token).name == expected[i], "wrong managed entry");
        }
        check(report.collection_calls == 1 && report.last_roots == 1 && report.last_marked == 2,
              "the byref must be the only reported root");
        vm::CallStack inactive(1, 1);
        vm::ManagedValues empty(inactive, heap.heap());
        const auto swept = heap.collect(statics, empty);
        check(swept.roots == 0 && swept.objects_freed == 2 && heap.heap().live_objects() == 0,
              "objects remained reachable after the last frame exited");
        check((report.stress_collections != 0) == services.collect_at_stops, "stress collection mismatch");
        std::printf("Interior(%d) = %d, depth %u, steps %llu, collections %llu, stress %llu\n",
                    arg, result, report.peak_depth, static_cast<unsigned long long>(execution.executed),
                    static_cast<unsigned long long>(report.collection_calls),
                    static_cast<unsigned long long>(report.stress_collections));
    }
    const auto unwind = compile("Unwind");
    for (const auto arg : {1, INT32_MAX, 1}) {
        runtime::CallStatus report;
        interp::Execution execution{10000};
        Trace trace;
        execution.safepoint = Trace::poll;
        execution.safepoint_context = &trace;
        execution.user = &trace;
        execution.method_trace = Trace::observe;
        const auto result = runtime::invoke_calls(unwind, statics, &arg, 1, execution, {}, &report, &services);
        const bool overflow = arg == INT32_MAX;
        check(result == (overflow ? 51 : 13), "unwind result");
        check(trace.steps == execution.executed && trace.polls == trace.steps &&
              execution.executed == (overflow ? 34u : 23u), "callback lost EH instruction progress");
        check(report.cleanups == 1 && report.filters == (overflow ? 1u : 0u) &&
              report.handlers == report.filters && !report.faulted, "unwind path");
        std::printf("Unwind(%d) = %d, steps %llu, handlers %llu, cleanups %llu\n", arg, result,
                    static_cast<unsigned long long>(execution.executed),
                    static_cast<unsigned long long>(report.handlers),
                    static_cast<unsigned long long>(report.cleanups));
    }
    // Abort after a real allocation. Never retry or enter an IL handler on
    // budget exhaustion. The CLI host owns final teardown of the faulted scope.
    const std::int32_t arg = 37;
    interp::Execution budget{2};
    runtime::CallStatus report;
    try {
        runtime::invoke_calls(interior, statics, &arg, 1, budget, {}, &report, &services);
        check(false, "budget overrun");
    } catch (const Failure& failure) {
        check(failure.code == Error::LimitExceeded && failure.steps == 2 &&
              failure.token == interior.entry().token && failure.image_index == 0 &&
              failure.il_offset == 6 && report.faulted && !report.handlers,
              "late abort lost its origin");
    }
}

// --- TASK-080 Internal VM Finalizer & Weak-Lifetime Execution Suite ---

namespace finalizer_suite {

using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using Id = std::uint32_t;
using bcl::net10::Service;
using ir::Kind;
using ir::ManagedOp;
using ir::Op;
using runtime::CallLimits;
using runtime::CallProgram;
using runtime::CallStatus;
using runtime::FinalizerExecutor;
using runtime::FinalizerLimits;
using runtime::LifetimeOp;
using runtime::ManagedServices;

template<class F>
Failure expect_failure(Error expected, F action, const char* msg) {
    try {
        action();
    } catch (const Failure& f) {
        if (f.code == expected) {
            return f;
        }
        std::fprintf(stderr, "%s: expected error %d got %d (%s)\n",
                     msg, static_cast<int>(expected), static_cast<int>(f.code), f.reason);
        std::exit(1);
    }
    std::fprintf(stderr, "%s: expected failure %d but succeeded\n", msg, static_cast<int>(expected));
    std::exit(1);
}

// Self-contained minimal ECMA-335 PE32/CLI DLL builder for real user
// finalizable class hierarchies bound against the authenticated CoreLib.
struct FixtureAssembly {
    std::vector<U8> pe;

    struct TypeTokens {
        U32 def = 0;
        U32 ctor = 0;
        U32 finalizer = 0;
        U32 cctor = 0;
    };

    TypeTokens harness{};
    TypeTokens parent{};
    TypeTokens child{};
    TypeTokens derived_child{};
    TypeTokens grandchild{};
    TypeTokens throw_ctor{};
    TypeTokens clone_item{};
    TypeTokens precise_cctor{};
    TypeTokens bfi_cctor{};
    TypeTokens fault_fin{};
    TypeTokens loop_fin{};
    TypeTokens tls_worker{};
    TypeTokens resurrector{};
    TypeTokens plain_box{};

    U32 harness_entry = 0;
    U32 harness_f_mode = 0;
    U32 harness_f_parent = 0;
    U32 harness_f_child = 0;
    U32 harness_f_grandchild = 0;
    U32 harness_f_self_ret = 0;
    U32 harness_f_child_at_self = 0;
    U32 harness_f_main_tid = 0;
    U32 harness_f_worker_tid = 0;
    U32 harness_f_child_tid = 0;
    U32 harness_f_tag = 0;
    U32 harness_f_caught = 0;
    U32 harness_f_tls_int = 0;
    U32 harness_f_tls_obs1 = 0;
    U32 harness_f_tls_obs2 = 0;
    U32 harness_f_tls_after = 0;
    U32 harness_f_resurrect = 0;
    U32 harness_f_loop = 0;
    U32 harness_f_lock_caught = 0;
    U32 harness_f_saved = 0;
    U32 harness_f_tls_obj = 0;
    U32 harness_f_obs_peer = 0;
    U32 harness_f_worker_seed = 0;
    U32 harness_f_shared_lock = 0;

    U32 throw_ctor_tag = 0;
    U32 clone_tag = 0;
    U32 clone_peer = 0;
    U32 resurrector_child = 0;
    U32 plain_val = 0;
    U32 plain_peer = 0;

    explicit FixtureAssembly(const loader::FrameworkInput& runtime_fx) {
        std::vector<U8> strings(1, 0);
        auto add_str = [&](const char* s) -> U16 {
            const auto off = static_cast<U16>(strings.size());
            while (*s) strings.push_back(static_cast<U8>(*s++));
            strings.push_back(0);
            return off;
        };
        std::vector<U8> blobs(1, 0);
        auto add_blob = [&](const std::vector<U8>& data) -> U16 {
            const auto off = static_cast<U16>(blobs.size());
            check(data.size() < 128, "blob too large");
            blobs.push_back(static_cast<U8>(data.size()));
            blobs.insert(blobs.end(), data.begin(), data.end());
            return off;
        };

        const auto& rt_tables = runtime_fx.image().tables();
        const U16 rt_maj = static_cast<U16>(rt_tables.column(0x20000001u, 1));
        const U16 rt_min = static_cast<U16>(rt_tables.column(0x20000001u, 2));
        const U16 rt_bld = static_cast<U16>(rt_tables.column(0x20000001u, 3));
        const U16 rt_rev = static_cast<U16>(rt_tables.column(0x20000001u, 4));
        const auto rt_tok = runtime_fx.token();
        const U16 rt_pkt_blob = add_blob({rt_tok.begin(), rt_tok.end()});

        const U16 sig_ctor = add_blob({0x20, 0x00, 0x01});       // instance void()
        const U16 sig_cctor = add_blob({0x00, 0x00, 0x01});      // static void()
        const U16 sig_entry = add_blob({0x00, 0x01, 0x08, 0x08}); // static int32(int32)
        const U16 sig_f_i32 = add_blob({0x06, 0x08});            // int32 field
        const U16 sig_f_obj = add_blob({0x06, 0x1c});            // object field

        struct FieldRow { U16 flags; U16 name; U16 sig; };
        struct MethodRow { U32 rva; U16 impl; U16 flags; U16 name; U16 sig; U16 param; };
        struct TypeRow { U32 flags; U16 name; U16 ns; U16 extends; U16 field_list; U16 method_list; };

        std::vector<FieldRow> fields;
        std::vector<MethodRow> methods;
        std::vector<TypeRow> types;

        const U16 ns_test = add_str("Nova.FinalizerTests");
        const U16 name_ctor = add_str(".ctor");
        const U16 name_cctor = add_str(".cctor");
        const U16 name_fin = add_str("Finalize");
        const U16 name_entry = add_str("Entry");

        auto push_field = [&](U16 flags, const char* name, U16 sig) -> U32 {
            fields.push_back({flags, add_str(name), sig});
            return 0x04000000u | static_cast<U32>(fields.size());
        };
        auto push_method = [&](U16 flags, U16 name, U16 sig) -> U32 {
            methods.push_back({0x2080u, 0, flags, name, sig, 1});
            return 0x06000000u | static_cast<U32>(methods.size());
        };
        auto begin_type = [&](U32 flags, const char* name, U16 ns, U16 extends) -> U32 {
            const auto fl = static_cast<U16>(fields.size() + 1);
            const auto ml = static_cast<U16>(methods.size() + 1);
            types.push_back({flags, add_str(name), ns, extends, fl, ml});
            return 0x02000000u | static_cast<U32>(types.size());
        };

        // 1: <Module>
        begin_type(0, "<Module>", 0, 0);
        // TypeRef 1 = System.Object -> TypeDefOrRef coded = (1 << 2) | 1 = 5
        constexpr U16 obj_extends = 5;
        constexpr U32 pub_sealed_bfi = 0x00100101u;
        constexpr U32 pub_bfi = 0x00100001u;
        constexpr U32 pub_sealed_precise = 0x00000101u;
        constexpr U16 f_static = 0x0016u;  // Public | Static
        constexpr U16 f_inst = 0x0006u;    // Public
        constexpr U16 m_ctor = 0x1886u;    // Public | HideBySig | SpecialName | RTSpecialName
        constexpr U16 m_cctor = 0x1891u;   // Private | Static | HideBySig | SpecialName | RTSpecialName
        constexpr U16 m_fin = 0x00c4u;     // Family | Virtual | HideBySig (overrides Object::Finalize)
        constexpr U16 m_static = 0x0096u;  // Public | Static | HideBySig

        // 2: Harness
        harness.def = begin_type(pub_sealed_bfi, "Harness", ns_test, obj_extends);
        harness_f_mode = push_field(f_static, "Mode", sig_f_i32);
        harness_f_parent = push_field(f_static, "ParentCount", sig_f_i32);
        harness_f_child = push_field(f_static, "ChildCount", sig_f_i32);
        harness_f_grandchild = push_field(f_static, "GrandchildCount", sig_f_i32);
        harness_f_self_ret = push_field(f_static, "SelfReturned", sig_f_i32);
        harness_f_child_at_self = push_field(f_static, "ChildAtSelfReturn", sig_f_i32);
        harness_f_main_tid = push_field(f_static, "MainTid", sig_f_i32);
        harness_f_worker_tid = push_field(f_static, "WorkerTid", sig_f_i32);
        harness_f_child_tid = push_field(f_static, "ChildTid", sig_f_i32);
        harness_f_tag = push_field(f_static, "ObservedTag", sig_f_i32);
        harness_f_caught = push_field(f_static, "CaughtFlag", sig_f_i32);
        harness_f_tls_int = push_field(f_static, "TlsInt", sig_f_i32);
        harness_f_tls_obs1 = push_field(f_static, "TlsObs1", sig_f_i32);
        harness_f_tls_obs2 = push_field(f_static, "TlsObs2", sig_f_i32);
        harness_f_tls_after = push_field(f_static, "TlsAfter", sig_f_i32);
        harness_f_resurrect = push_field(f_static, "ResurrectCount", sig_f_i32);
        harness_f_loop = push_field(f_static, "LoopCount", sig_f_i32);
        harness_f_lock_caught = push_field(f_static, "LockCaught", sig_f_i32);
        harness_f_saved = push_field(f_static, "SavedObj", sig_f_obj);
        harness_f_tls_obj = push_field(f_static, "TlsObj", sig_f_obj);
        harness_f_obs_peer = push_field(f_static, "ObsPeer", sig_f_obj);
        harness_f_worker_seed = push_field(f_static, "WorkerSeed", sig_f_obj);
        harness_f_shared_lock = push_field(f_static, "SharedLock", sig_f_obj);
        harness_entry = push_method(m_static, name_entry, sig_entry);

        // 3: Parent
        parent.def = begin_type(pub_sealed_bfi, "Parent", ns_test, obj_extends);
        parent.ctor = push_method(m_ctor, name_ctor, sig_ctor);
        parent.finalizer = push_method(m_fin, name_fin, sig_ctor);

        // 4: Child (non-sealed so DerivedChild can inherit its Finalize)
        child.def = begin_type(pub_bfi, "Child", ns_test, obj_extends);
        child.ctor = push_method(m_ctor, name_ctor, sig_ctor);
        child.finalizer = push_method(m_fin, name_fin, sig_ctor);
        const U16 child_coded = static_cast<U16>((types.size() << 2) | 0u);

        // 5: DerivedChild : Child (inherits Child::Finalize without overriding)
        derived_child.def = begin_type(pub_sealed_bfi, "DerivedChild", ns_test, child_coded);
        derived_child.ctor = push_method(m_ctor, name_ctor, sig_ctor);

        // 6: Grandchild
        grandchild.def = begin_type(pub_sealed_bfi, "Grandchild", ns_test, obj_extends);
        grandchild.ctor = push_method(m_ctor, name_ctor, sig_ctor);
        grandchild.finalizer = push_method(m_fin, name_fin, sig_ctor);

        // 7: ThrowCtor
        throw_ctor.def = begin_type(pub_sealed_bfi, "ThrowCtor", ns_test, obj_extends);
        throw_ctor_tag = push_field(f_inst, "Tag", sig_f_i32);
        throw_ctor.ctor = push_method(m_ctor, name_ctor, sig_ctor);
        throw_ctor.finalizer = push_method(m_fin, name_fin, sig_ctor);

        // 8: CloneItem
        clone_item.def = begin_type(pub_sealed_bfi, "CloneItem", ns_test, obj_extends);
        clone_tag = push_field(f_inst, "Tag", sig_f_i32);
        clone_peer = push_field(f_inst, "Peer", sig_f_obj);
        clone_item.ctor = push_method(m_ctor, name_ctor, sig_ctor);
        clone_item.finalizer = push_method(m_fin, name_fin, sig_ctor);

        // 9: PreciseCctor (no BeforeFieldInit)
        precise_cctor.def = begin_type(pub_sealed_precise, "PreciseCctor", ns_test, obj_extends);
        precise_cctor.cctor = push_method(m_cctor, name_cctor, sig_cctor);
        precise_cctor.ctor = push_method(m_ctor, name_ctor, sig_ctor);
        precise_cctor.finalizer = push_method(m_fin, name_fin, sig_ctor);

        // 10: BfiCctor (with BeforeFieldInit)
        bfi_cctor.def = begin_type(pub_sealed_bfi, "BfiCctor", ns_test, obj_extends);
        bfi_cctor.cctor = push_method(m_cctor, name_cctor, sig_cctor);
        bfi_cctor.ctor = push_method(m_ctor, name_ctor, sig_ctor);
        bfi_cctor.finalizer = push_method(m_fin, name_fin, sig_ctor);

        // 11: FaultFinalizer
        fault_fin.def = begin_type(pub_sealed_bfi, "FaultFinalizer", ns_test, obj_extends);
        fault_fin.ctor = push_method(m_ctor, name_ctor, sig_ctor);
        fault_fin.finalizer = push_method(m_fin, name_fin, sig_ctor);

        // 12: LoopFinalizer
        loop_fin.def = begin_type(pub_sealed_bfi, "LoopFinalizer", ns_test, obj_extends);
        loop_fin.ctor = push_method(m_ctor, name_ctor, sig_ctor);
        loop_fin.finalizer = push_method(m_fin, name_fin, sig_ctor);

        // 13: TlsWorker
        tls_worker.def = begin_type(pub_sealed_bfi, "TlsWorker", ns_test, obj_extends);
        tls_worker.ctor = push_method(m_ctor, name_ctor, sig_ctor);
        tls_worker.finalizer = push_method(m_fin, name_fin, sig_ctor);

        // 14: Resurrector
        resurrector.def = begin_type(pub_sealed_bfi, "Resurrector", ns_test, obj_extends);
        resurrector_child = push_field(f_inst, "Child", sig_f_obj);
        resurrector.ctor = push_method(m_ctor, name_ctor, sig_ctor);
        resurrector.finalizer = push_method(m_fin, name_fin, sig_ctor);

        // 15: PlainBox (non-finalizable helper with int + object fields)
        plain_box.def = begin_type(pub_sealed_bfi, "PlainBox", ns_test, obj_extends);
        plain_val = push_field(f_inst, "Val", sig_f_i32);
        plain_peer = push_field(f_inst, "Peer", sig_f_obj);
        plain_box.ctor = push_method(m_ctor, name_ctor, sig_ctor);

        // Metadata strings for Module, TypeRef, Assembly, AssemblyRef
        const U16 s_mod = add_str("FinalizerFixture.dll");
        const U16 s_obj = add_str("Object");
        const U16 s_ts = add_str("ThreadStaticAttribute");
        const U16 s_sys = add_str("System");
        const U16 s_asm = add_str("FinalizerFixture");
        const U16 s_rt = add_str("System.Runtime");
        const U16 ca_empty = add_blob({1, 0, 0, 0});

        // Build BSJB metadata root
        std::vector<U8> md;
        auto put = [&](U32 pos, U32 val, U32 width = 4) {
            for (U32 i = 0; i < width; ++i) md[pos + i] = static_cast<U8>(val >> (8 * i));
        };
        auto app = [&](U32 val, U32 width = 4) {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + width);
            put(pos, val, width);
        };
        auto app64 = [&](U64 val) {
            app(static_cast<U32>(val), 4);
            app(static_cast<U32>(val >> 32), 4);
        };
        auto align4 = [&] { while (md.size() % 4) md.push_back(0); };

        md.resize(28, 0);
        put(0, 0x424a5342u);  // BSJB
        put(4, 1, 2);
        put(6, 1, 2);
        put(12, 8);           // version length (4-byte aligned, NUL-terminated)
        md[16] = 'v'; md[17] = '4'; md[18] = '.'; md[19] = '0';
        put(26, 5, 2);        // 5 streams

        auto add_stream_hdr = [&](const char* name) -> U32 {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + 8, 0);
            while (*name) md.push_back(static_cast<U8>(*name++));
            md.push_back(0);
            align4();
            return pos;
        };
        const U32 h_til = add_stream_hdr("#~");
        const U32 h_str = add_stream_hdr("#Strings");
        const U32 h_blb = add_stream_hdr("#Blob");
        const U32 h_gds = add_stream_hdr("#GUID");
        const U32 h_us = add_stream_hdr("#US");
        auto close_stream = [&](U32 hdr, U32 start) {
            align4();
            put(hdr, start);
            put(hdr + 4, static_cast<U32>(md.size()) - start);
        };

        // #~ stream
        const U32 til_start = static_cast<U32>(md.size());
        app(0, 4);       // Reserved
        app(0x01000002u, 4); // Major=2, Minor=0, HeapSizes=0, Reserved=1
        constexpr U64 valid_mask = (U64{1} << 0) | (U64{1} << 1) | (U64{1} << 2) |
                                   (U64{1} << 4) | (U64{1} << 6) | (U64{1} << 10) |
                                   (U64{1} << 12) | (U64{1} << 32) | (U64{1} << 35);
        app64(valid_mask);
        app64(0);
        // Row counts: Module(1), TypeRef(2), TypeDef(N), Field(F), MethodDef(M),
        // MemberRef(1), CustomAttribute(2), Assembly(1), AssemblyRef(1)
        app(1);
        app(2);
        app(static_cast<U32>(types.size()));
        app(static_cast<U32>(fields.size()));
        app(static_cast<U32>(methods.size()));
        app(1);
        app(2);
        app(1);
        app(1);

        // Table 0: Module
        app(0, 2); app(s_mod, 2); app(1, 2); app(0, 2); app(0, 2);
        // Table 1: TypeRef (AssemblyRef 1 -> ResolutionScope = (1 << 2) | 2 = 6)
        app(6, 2); app(s_obj, 2); app(s_sys, 2);
        app(6, 2); app(s_ts, 2); app(s_sys, 2);
        // Table 2: TypeDef
        for (const auto& t : types) {
            app(t.flags, 4); app(t.name, 2); app(t.ns, 2);
            app(t.extends, 2); app(t.field_list, 2); app(t.method_list, 2);
        }
        // Table 4: Field
        for (const auto& f : fields) {
            app(f.flags, 2); app(f.name, 2); app(f.sig, 2);
        }
        // Table 6: MethodDef
        for (const auto& m : methods) {
            app(m.rva, 4); app(m.impl, 2); app(m.flags, 2);
            app(m.name, 2); app(m.sig, 2); app(m.param, 2);
        }
        // Table 10: MemberRef (TypeRef 2 = System.ThreadStaticAttribute::.ctor -> parent = (2 << 3) | 1 = 17)
        app(17, 2); app(name_ctor, 2); app(sig_ctor, 2);
        // Table 12: CustomAttribute ([ThreadStatic] on TlsInt and TlsObj, sorted by HasCustomAttribute)
        const U16 ca_tls_int = static_cast<U16>(((harness_f_tls_int & 0x00ffffffu) << 5) | 1u);
        const U16 ca_tls_obj = static_cast<U16>(((harness_f_tls_obj & 0x00ffffffu) << 5) | 1u);
        app(ca_tls_int, 2); app(11, 2); app(ca_empty, 2);
        app(ca_tls_obj, 2); app(11, 2); app(ca_empty, 2);
        // Table 32: Assembly
        app(0x8004u, 4); app(1, 2); app(0, 2); app(0, 2); app(0, 2);
        app(0, 4); app(0, 2); app(s_asm, 2); app(0, 2);
        // Table 35: AssemblyRef (System.Runtime)
        app(rt_maj, 2); app(rt_min, 2); app(rt_bld, 2); app(rt_rev, 2);
        app(0, 4); app(rt_pkt_blob, 2); app(s_rt, 2); app(0, 2); app(0, 2);
        close_stream(h_til, til_start);

        const U32 str_start = static_cast<U32>(md.size());
        md.insert(md.end(), strings.begin(), strings.end());
        close_stream(h_str, str_start);

        const U32 blb_start = static_cast<U32>(md.size());
        md.insert(md.end(), blobs.begin(), blobs.end());
        close_stream(h_blb, blb_start);

        const U32 guid_start = static_cast<U32>(md.size());
        for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<U8>(0x50 + i));
        close_stream(h_gds, guid_start);

        const U32 us_start = static_cast<U32>(md.size());
        md.push_back(0);
        close_stream(h_us, us_start);

        // Wrap metadata into a valid 0x2200-byte PE32 image with 1 .text section.
        check(md.size() <= 0x1e00, "fixture metadata exceeds .text section");
        pe.assign(0x2200, 0);
        auto w = [&](U32 off, U32 val, U32 width = 4) {
            for (U32 i = 0; i < width; ++i) pe[off + i] = static_cast<U8>(val >> (8 * i));
        };
        // DOS header
        w(0, 0x5a4du, 2);
        w(60, 0x80u, 4);
        // PE + COFF header at 0x80
        w(0x80, 0x4550u, 4);
        w(0x84, 0x014cu, 2);  // Machine = I386
        w(0x86, 1, 2);        // NumberOfSections = 1
        w(0x94, 224, 2);      // SizeOfOptionalHeader (PE32)
        w(0x96, 0x2002u, 2);  // DLL | EXECUTABLE_IMAGE
        // Optional header at 0x98
        constexpr U32 opt = 0x98;
        w(opt + 0, 0x010bu, 2);    // PE32 magic
        w(opt + 32, 0x2000u, 4);   // SectionAlignment
        w(opt + 36, 0x0200u, 4);   // FileAlignment
        w(opt + 56, 0x4000u, 4);   // SizeOfImage
        w(opt + 60, 0x0200u, 4);   // SizeOfHeaders
        w(opt + 92, 16, 4);        // NumberOfRvaAndSizes
        // Data directory 14 (CLI header): RVA 0x2000, size 72
        w(opt + 96 + 14 * 8, 0x2000u, 4);
        w(opt + 96 + 14 * 8 + 4, 72, 4);
        // Section header 0 (.text) at opt + 224 = 0x178
        constexpr U32 sec = opt + 224;
        std::memcpy(pe.data() + sec, ".text", 5);
        w(sec + 8, 0x2000u, 4);    // VirtualSize
        w(sec + 12, 0x2000u, 4);   // VirtualAddress
        w(sec + 16, 0x2000u, 4);   // SizeOfRawData
        w(sec + 20, 0x0200u, 4);   // PointerToRawData
        w(sec + 36, 0x60000020u, 4);
        // CLI header at file offset 0x200 (RVA 0x2000)
        constexpr U32 cli = 0x200;
        w(cli + 0, 72, 4);
        w(cli + 4, 2, 2);
        w(cli + 6, 5, 2);
        w(cli + 8, 0x2100u, 4);    // MetaData RVA
        w(cli + 12, static_cast<U32>(md.size()), 4);
        w(cli + 16, 1, 4);         // COMIMAGE_FLAGS_ILONLY
        // Tiny method body at file offset 0x280 (RVA 0x2080): {0x06, 0x2a} = 1-byte IL `ret`
        pe[0x280] = 0x06;
        pe[0x281] = 0x2a;
        // Metadata root at file offset 0x300 (RVA 0x2100)
        std::memcpy(pe.data() + 0x300, md.data(), md.size());
    }

    Bytes bytes() const { return {pe.data(), static_cast<U32>(pe.size())}; }
};

struct SiteBuilder {
    prepare::PlannedMethod method;
    U32 next_il = 0;

    SiteBuilder(Id id, Id owner, U32 token, U32 args, U32 locals, U32 slots, bool returns_value)
        : method{id, owner, {0, token}, {}} {
        method.checked.argument_count = args;
        method.checked.local_count = locals;
        method.checked.slot_count = slots;
        method.checked.returns_value = returns_value;
    }

    U32 emit(Op op, U32 x = 0, U32 y = 0, U32 z = 0) {
        const auto idx = static_cast<U32>(method.checked.instructions.size());
        method.checked.instructions.push_back({op, x, y, z, next_il});
        next_il += 4;
        return idx;
    }

    U32 emit_site(ir::ManagedSite site) {
        const auto il = next_il;
        next_il += 4;
        site.il_offset = il;
        const auto site_idx = static_cast<U32>(method.checked.sites.size());
        method.checked.sites.push_back(std::move(site));
        const auto ins_idx = static_cast<U32>(method.checked.instructions.size());
        method.checked.instructions.push_back({Op::Managed, site.source, site_idx, site.count, il});
        return ins_idx;
    }

    static std::vector<ir::Root> with_root(std::vector<ir::Root> roots, U32 slot, ir::ValueType vt) {
        for (auto& r : roots) {
            if (r.slot == slot) {
                r.value = vt;
                return roots;
            }
        }
        roots.push_back({slot, vt});
        std::sort(roots.begin(), roots.end(), [](const ir::Root& a, const ir::Root& b) {
            return a.slot < b.slot;
        });
        return roots;
    }

    void emit_collect(U32 scratch, const std::vector<ir::Root>& roots, Id i32_type) {
        emit(Op::ConstI32, scratch, UINT32_MAX);
        emit(Op::ConstI32, scratch + 1, 2);
        emit(Op::ConstI32, scratch + 2, 0);
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = scratch;
        site.count = 3;
        site.destination = 0;
        site.binding.service = static_cast<U32>(Service::Collect);
        site.binding.parameters = {{Kind::I32, i32_type}, {Kind::I32, i32_type}, {Kind::I32, i32_type}};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_wait(U32 slot, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = slot;
        site.count = 0;
        site.destination = 0;
        site.binding.service = static_cast<U32>(LifetimeOp::WaitForPendingFinalizers);
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_reregister(U32 slot, Id obj_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = slot;
        site.count = 1;
        site.destination = 0;
        site.binding.service = static_cast<U32>(LifetimeOp::ReRegisterForFinalize);
        site.binding.parameters = {{Kind::Ref, obj_type}};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_suppress(U32 slot, Id obj_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = slot;
        site.count = 1;
        site.destination = 0;
        site.binding.service = static_cast<U32>(LifetimeOp::SuppressFinalize);
        site.binding.parameters = {{Kind::Ref, obj_type}};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_newobj(U32 slot, Id type, Id ctor_id, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::NewObject;
        site.source = slot;
        site.count = 0;
        site.destination = slot;
        site.result = {Kind::Ref, type};
        site.binding.symbol = ctor_id;
        site.binding.owner = {Kind::Ref, type};
        site.binding.value = {Kind::Ref, type};
        site.binding.constructor = true;
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_store_static_i32(U32 slot, Id field_id, Id i32_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::StoreStatic;
        site.source = slot;
        site.count = 1;
        site.destination = 0;
        site.binding.symbol = field_id;
        site.binding.value = {Kind::I32, i32_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_load_static_i32(U32 dst, Id field_id, Id i32_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::LoadStatic;
        site.source = dst;
        site.count = 0;
        site.destination = dst;
        site.result = {Kind::I32, i32_type};
        site.binding.symbol = field_id;
        site.binding.value = {Kind::I32, i32_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_store_static_ref(U32 slot, Id field_id, Id obj_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::StoreStatic;
        site.source = slot;
        site.count = 1;
        site.destination = 0;
        site.binding.symbol = field_id;
        site.binding.value = {Kind::Ref, obj_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_load_static_ref(U32 dst, Id field_id, Id obj_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::LoadStatic;
        site.source = dst;
        site.count = 0;
        site.destination = dst;
        site.result = {Kind::Ref, obj_type};
        site.binding.symbol = field_id;
        site.binding.value = {Kind::Ref, obj_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_inc_static(U32 tmp0, U32 tmp1, Id field_id, Id i32_type, const std::vector<ir::Root>& roots) {
        emit_load_static_i32(tmp0, field_id, i32_type, roots);
        emit(Op::ConstI32, tmp1, 1);
        emit(Op::Add, tmp0, tmp0, tmp1);
        emit_store_static_i32(tmp0, field_id, i32_type, roots);
    }

    void emit_call_tid(U32 dst, U32 local_slot, Id owner_type, bool owner_is_value,
                       Id target_id, Id tid_static_field, Id i32_type,
                       const std::vector<ir::Root>& roots) {
        if (owner_is_value) {
            ir::ManagedSite addr{};
            addr.op = ManagedOp::Address;
            addr.source = local_slot;
            addr.count = 1;
            addr.destination = dst;
            addr.result = {Kind::ByRef, owner_type};
            addr.roots = roots;
            emit_site(std::move(addr));
        } else {
            emit_null(dst, owner_type, roots);
        }
        const auto call_roots = with_root(
            roots, dst, {owner_is_value ? Kind::ByRef : Kind::Ref, owner_type});
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = dst;
        site.count = 1;
        site.destination = 0;
        site.binding.symbol = target_id;
        site.binding.owner = {owner_is_value ? Kind::Value : Kind::Ref, owner_type};
        site.roots = call_roots;
        emit_site(std::move(site));
        emit_load_static_i32(dst, tid_static_field, i32_type, roots);
    }

    void emit_null(U32 dst, Id obj_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Null;
        site.source = dst;
        site.count = 0;
        site.destination = dst;
        site.result = {Kind::Ref, obj_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_copy(U32 dst, U32 src, Kind kind, Id type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Copy;
        site.source = src;
        site.count = 1;
        site.destination = dst;
        site.result = {kind, type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_store_field_i32(U32 obj_slot, Id owner_type, Id field_id, Id i32_type,
                              const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::StoreField;
        site.source = obj_slot;
        site.count = 2;
        site.destination = 0;
        site.binding.symbol = field_id;
        site.binding.owner = {Kind::Ref, owner_type};
        site.binding.value = {Kind::I32, i32_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_load_field_i32(U32 obj_slot, U32 dst, Id owner_type, Id field_id, Id i32_type,
                             const std::vector<ir::Root>& roots) {
        auto r = roots;
        if (dst != obj_slot) {
            emit_copy(dst, obj_slot, Kind::Ref, owner_type, roots);
            r = with_root(r, dst, {Kind::Ref, owner_type});
        }
        ir::ManagedSite site{};
        site.op = ManagedOp::LoadField;
        site.source = dst;
        site.count = 1;
        site.destination = dst;
        site.result = {Kind::I32, i32_type};
        site.binding.symbol = field_id;
        site.binding.owner = {Kind::Ref, owner_type};
        site.binding.value = {Kind::I32, i32_type};
        site.roots = std::move(r);
        emit_site(std::move(site));
    }

    void emit_load_field_ref(U32 obj_slot, U32 dst, Id owner_type, Id field_id, Id ref_type,
                             const std::vector<ir::Root>& roots) {
        auto r = roots;
        if (dst != obj_slot) {
            emit_copy(dst, obj_slot, Kind::Ref, owner_type, roots);
            r = with_root(r, dst, {Kind::Ref, owner_type});
        }
        ir::ManagedSite site{};
        site.op = ManagedOp::LoadField;
        site.source = dst;
        site.count = 1;
        site.destination = dst;
        site.result = {Kind::Ref, ref_type};
        site.binding.symbol = field_id;
        site.binding.owner = {Kind::Ref, owner_type};
        site.binding.value = {Kind::Ref, ref_type};
        site.roots = std::move(r);
        emit_site(std::move(site));
    }

    void emit_store_field_ref(U32 obj_slot, Id owner_type, Id field_id, Id ref_type,
                              const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::StoreField;
        site.source = obj_slot;
        site.count = 2;
        site.destination = 0;
        site.binding.symbol = field_id;
        site.binding.owner = {Kind::Ref, owner_type};
        site.binding.value = {Kind::Ref, ref_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_field_address_ref(U32 obj_slot, Id owner_type, Id field_id, Id ref_type,
                                const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::FieldAddress;
        site.source = obj_slot;
        site.count = 1;
        site.destination = obj_slot;
        site.result = {Kind::ByRef, ref_type};
        site.binding.symbol = field_id;
        site.binding.owner = {Kind::Ref, owner_type};
        site.binding.value = {Kind::Ref, ref_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_load_indirect_ref(U32 addr_slot, U32 dst, Id ref_type, const std::vector<ir::Root>& roots) {
        auto r = roots;
        if (dst != addr_slot) {
            emit_copy(dst, addr_slot, Kind::ByRef, ref_type, roots);
            r = with_root(r, dst, {Kind::ByRef, ref_type});
        }
        ir::ManagedSite site{};
        site.op = ManagedOp::LoadIndirect;
        site.source = dst;
        site.count = 1;
        site.destination = dst;
        site.result = {Kind::Ref, ref_type};
        site.binding.value = {Kind::Ref, ref_type};
        site.roots = std::move(r);
        emit_site(std::move(site));
    }

    void emit_monitor_enter(U32 slot, Id obj_type, Id i32_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = slot;
        site.count = 1;
        site.destination = slot + 1;
        site.result = {Kind::I32, i32_type};
        site.binding.service = static_cast<U32>(Service::MonitorEnter);
        site.binding.parameters = {{Kind::Ref, obj_type}};
        site.binding.value = {Kind::I32, i32_type};
        site.roots = roots;
        emit_site(std::move(site));
    }

    void emit_monitor_exit(U32 slot, Id obj_type, Id i32_type, const std::vector<ir::Root>& roots) {
        ir::ManagedSite site{};
        site.op = ManagedOp::Call;
        site.source = slot;
        site.count = 1;
        site.destination = slot + 1;
        site.result = {Kind::I32, i32_type};
        site.binding.service = static_cast<U32>(Service::MonitorExit);
        site.binding.parameters = {{Kind::Ref, obj_type}};
        site.binding.value = {Kind::I32, i32_type};
        site.roots = roots;
        emit_site(std::move(site));
    }
};

prepare::PlannedMethod trivial_ctor(Id ctor_id, Id owner, U32 token) {
    SiteBuilder b(ctor_id, owner, token, 1, 0, 1, false);
    b.emit(Op::RetVoid);
    return std::move(b.method);
}

// Include the authenticated CoreLib 0x06004068 (WindowsThreadId + ThreadStatic cache)
// into a CallPlan so managed code observes real OS thread id + TLS isolation.
void merge_thread_id_plan(prepare::CallPlan& dest, const prepare::CallPlan& tid_plan) {
    for (const auto& t : tid_plan.types) {
        bool exists = false;
        for (const auto& e : dest.types) {
            if (e.id == t.id) { exists = true; break; }
        }
        if (!exists) dest.types.push_back(t);
    }
    for (const auto& f : tid_plan.fields) {
        dest.fields.push_back(f);
    }
    for (const auto& m : tid_plan.methods) {
        dest.methods.push_back(m);
    }
}

struct BoundFixture {
    const FixtureAssembly& asm_def;
    types::InstantiationTable table;
    types::LayoutTable layouts;

    Id mod = 0;
    Id i32_t = 0;
    Id obj_t = 0;
    Id exc_t = 0;
    Id sync_exc_t = 0;

    Id t_harness = 0, t_parent = 0, t_child = 0, t_derived_child = 0, t_grandchild = 0;
    Id t_throw_ctor = 0, t_clone = 0, t_precise = 0, t_bfi = 0, t_fault = 0;
    Id t_loop = 0, t_tls = 0, t_resurrect = 0, t_plain = 0;

    Id m_entry = 0;
    Id m_parent_ctor = 0, m_parent_fin = 0;
    Id m_child_ctor = 0, m_child_fin = 0;
    Id m_derived_ctor = 0;
    Id m_grandchild_ctor = 0, m_grandchild_fin = 0;
    Id m_throw_ctor = 0, m_throw_fin = 0;
    Id m_clone_ctor = 0, m_clone_fin = 0;
    Id m_precise_cctor = 0, m_precise_ctor = 0, m_precise_fin = 0;
    Id m_bfi_cctor = 0, m_bfi_ctor = 0, m_bfi_fin = 0;
    Id m_fault_ctor = 0, m_fault_fin = 0;
    Id m_loop_ctor = 0, m_loop_fin = 0;
    Id m_tls_ctor = 0, m_tls_fin = 0;
    Id m_resurrect_ctor = 0, m_resurrect_fin = 0;
    Id m_plain_ctor = 0;

    Id f_mode = 0, f_parent = 0, f_child = 0, f_grandchild = 0;
    Id f_self_ret = 0, f_child_at_self = 0;
    Id f_main_tid = 0, f_worker_tid = 0, f_child_tid = 0;
    Id f_tag = 0, f_caught = 0;
    Id f_tls_int = 0, f_tls_obs1 = 0, f_tls_obs2 = 0, f_tls_after = 0;
    Id f_resurrect = 0, f_loop = 0, f_lock_caught = 0;
    Id f_saved = 0, f_tls_obj = 0, f_obs_peer = 0, f_worker_seed = 0, f_shared_lock = 0;
    Id f_throw_tag = 0, f_clone_tag = 0, f_clone_peer = 0, f_resurrect_child = 0;
    Id f_plain_val = 0, f_plain_peer = 0;

    Id m_core_tid = 0;
    Id f_core_tid = 0;
    Id t_tid_owner = 0;
    bool tid_owner_value = false;
    prepare::CallPlan tid_plan{};

    BoundFixture(const types::BindingScope& scope, const FixtureAssembly& fa)
        : asm_def(fa), table(scope), layouts(table) {
        mod = table.module_type(0);
        i32_t = table.primitive(8);
        obj_t = table.primitive(0x1c);
        exc_t = table.core_type("Exception");
        sync_exc_t = table.bind_type_in(
            table.module_type(*scope.core_library()),
            scope.find_type(*scope.core_library(), "System.Threading", "SynchronizationLockException").token);

        auto bt = [&](U32 tok) { return table.bind_type_in(mod, tok); };
        auto bm = [&](Id owner, U32 tok) { return table.declared_method(owner, tok); };
        auto bf = [&](Id owner, U32 tok) {
            for (auto f : table.static_fields(owner)) {
                if (table.field(f).definition.token == tok) return f;
            }
            for (auto f : table.instance_fields(owner)) {
                if (table.field(f).definition.token == tok) return f;
            }
            check(false, "missing fixture field");
            return Id{0};
        };

        t_harness = bt(fa.harness.def);
        t_parent = bt(fa.parent.def);
        t_child = bt(fa.child.def);
        t_derived_child = bt(fa.derived_child.def);
        t_grandchild = bt(fa.grandchild.def);
        t_throw_ctor = bt(fa.throw_ctor.def);
        t_clone = bt(fa.clone_item.def);
        t_precise = bt(fa.precise_cctor.def);
        t_bfi = bt(fa.bfi_cctor.def);
        t_fault = bt(fa.fault_fin.def);
        t_loop = bt(fa.loop_fin.def);
        t_tls = bt(fa.tls_worker.def);
        t_resurrect = bt(fa.resurrector.def);
        t_plain = bt(fa.plain_box.def);

        m_entry = table.entry({0, fa.harness_entry});
        m_parent_ctor = bm(t_parent, fa.parent.ctor);
        m_parent_fin = bm(t_parent, fa.parent.finalizer);
        m_child_ctor = bm(t_child, fa.child.ctor);
        m_child_fin = bm(t_child, fa.child.finalizer);
        m_derived_ctor = bm(t_derived_child, fa.derived_child.ctor);
        m_grandchild_ctor = bm(t_grandchild, fa.grandchild.ctor);
        m_grandchild_fin = bm(t_grandchild, fa.grandchild.finalizer);
        m_throw_ctor = bm(t_throw_ctor, fa.throw_ctor.ctor);
        m_throw_fin = bm(t_throw_ctor, fa.throw_ctor.finalizer);
        m_clone_ctor = bm(t_clone, fa.clone_item.ctor);
        m_clone_fin = bm(t_clone, fa.clone_item.finalizer);
        m_precise_cctor = bm(t_precise, fa.precise_cctor.cctor);
        m_precise_ctor = bm(t_precise, fa.precise_cctor.ctor);
        m_precise_fin = bm(t_precise, fa.precise_cctor.finalizer);
        m_bfi_cctor = bm(t_bfi, fa.bfi_cctor.cctor);
        m_bfi_ctor = bm(t_bfi, fa.bfi_cctor.ctor);
        m_bfi_fin = bm(t_bfi, fa.bfi_cctor.finalizer);
        m_fault_ctor = bm(t_fault, fa.fault_fin.ctor);
        m_fault_fin = bm(t_fault, fa.fault_fin.finalizer);
        m_loop_ctor = bm(t_loop, fa.loop_fin.ctor);
        m_loop_fin = bm(t_loop, fa.loop_fin.finalizer);
        m_tls_ctor = bm(t_tls, fa.tls_worker.ctor);
        m_tls_fin = bm(t_tls, fa.tls_worker.finalizer);
        m_resurrect_ctor = bm(t_resurrect, fa.resurrector.ctor);
        m_resurrect_fin = bm(t_resurrect, fa.resurrector.finalizer);
        m_plain_ctor = bm(t_plain, fa.plain_box.ctor);

        f_mode = bf(t_harness, fa.harness_f_mode);
        f_parent = bf(t_harness, fa.harness_f_parent);
        f_child = bf(t_harness, fa.harness_f_child);
        f_grandchild = bf(t_harness, fa.harness_f_grandchild);
        f_self_ret = bf(t_harness, fa.harness_f_self_ret);
        f_child_at_self = bf(t_harness, fa.harness_f_child_at_self);
        f_main_tid = bf(t_harness, fa.harness_f_main_tid);
        f_worker_tid = bf(t_harness, fa.harness_f_worker_tid);
        f_child_tid = bf(t_harness, fa.harness_f_child_tid);
        f_tag = bf(t_harness, fa.harness_f_tag);
        f_caught = bf(t_harness, fa.harness_f_caught);
        f_tls_int = bf(t_harness, fa.harness_f_tls_int);
        f_tls_obs1 = bf(t_harness, fa.harness_f_tls_obs1);
        f_tls_obs2 = bf(t_harness, fa.harness_f_tls_obs2);
        f_tls_after = bf(t_harness, fa.harness_f_tls_after);
        f_resurrect = bf(t_harness, fa.harness_f_resurrect);
        f_loop = bf(t_harness, fa.harness_f_loop);
        f_lock_caught = bf(t_harness, fa.harness_f_lock_caught);
        f_saved = bf(t_harness, fa.harness_f_saved);
        f_tls_obj = bf(t_harness, fa.harness_f_tls_obj);
        f_obs_peer = bf(t_harness, fa.harness_f_obs_peer);
        f_worker_seed = bf(t_harness, fa.harness_f_worker_seed);
        f_shared_lock = bf(t_harness, fa.harness_f_shared_lock);

        f_throw_tag = bf(t_throw_ctor, fa.throw_ctor_tag);
        f_clone_tag = bf(t_clone, fa.clone_tag);
        f_clone_peer = bf(t_clone, fa.clone_peer);
        f_resurrect_child = bf(t_resurrect, fa.resurrector_child);
        f_plain_val = bf(t_plain, fa.plain_val);
        f_plain_peer = bf(t_plain, fa.plain_peer);

        // Scan relation index and initializer metadata so validate_obligations
        // verifies [ThreadStatic] and zero/nonzero initializers against metadata.
        (void)table.relations(0);
        for (Id t : {mod, t_harness, t_parent, t_child, t_derived_child, t_grandchild,
                     t_throw_ctor, t_clone, t_precise, t_bfi, t_fault, t_loop,
                     t_tls, t_resurrect, t_plain}) {
            (void)table.initializer(t);
        }

        // Prepare real CoreLib 0x06004068 (WindowsThreadId + ThreadStatic cache).
        m_core_tid = table.entry({*scope.core_library(), 0x06004068u});
        t_tid_owner = table.method(m_core_tid).owner;
        tid_owner_value = table.is_value_type(t_tid_owner);
        tid_plan = prepare::plan_managed(table, m_core_tid);
        check(!tid_plan.fields.empty(), "CoreLib 0x06004068 missing t_threadId static field");
        f_core_tid = tid_plan.fields.front().id;
    }

    prepare::CallPlan base_plan(Id entry_id) const {
        prepare::CallPlan plan{};
        plan.entry = entry_id;
        plan.instances = &table;
        plan.types = {
            {mod, 0, 0, false},
            {t_harness, mod, 0, true},
            {t_parent, mod, 0, true},
            {t_child, mod, 0, true},
            {t_derived_child, mod, 0, true},
            {t_grandchild, mod, 0, true},
            {t_throw_ctor, mod, 0, true},
            {t_clone, mod, 0, true},
            {t_fault, mod, 0, true},
            {t_loop, mod, 0, true},
            {t_tls, mod, 0, true},
            {t_resurrect, mod, 0, true},
            {t_plain, mod, 0, true},
        };
        plan.fields = {
            {f_mode, t_harness, false, false, false},
            {f_parent, t_harness, false, false, false},
            {f_child, t_harness, false, false, false},
            {f_grandchild, t_harness, false, false, false},
            {f_self_ret, t_harness, false, false, false},
            {f_child_at_self, t_harness, false, false, false},
            {f_main_tid, t_harness, false, false, false},
            {f_worker_tid, t_harness, false, false, false},
            {f_child_tid, t_harness, false, false, false},
            {f_tag, t_harness, false, false, false},
            {f_caught, t_harness, false, false, false},
            {f_tls_int, t_harness, false, false, true},      // [ThreadStatic] int
            {f_tls_obs1, t_harness, false, false, false},
            {f_tls_obs2, t_harness, false, false, false},
            {f_tls_after, t_harness, false, false, false},
            {f_resurrect, t_harness, false, false, false},
            {f_loop, t_harness, false, false, false},
            {f_lock_caught, t_harness, false, false, false},
            {f_saved, t_harness, true, false, false},
            {f_tls_obj, t_harness, true, false, true},       // [ThreadStatic] object
            {f_obs_peer, t_harness, true, false, false},
            {f_worker_seed, t_harness, true, false, false},
            {f_shared_lock, t_harness, true, false, false},
        };
        return plan;
    }
};

// 1. Strict default refusal (ADR-0032 Proposed).
void test_default_refusals(const types::BindingScope& scope, const FixtureAssembly& fa) {
    BoundFixture fx(scope, fa);
    vm::ManagedHeap heap(fx.table, fx.layouts);
    vm::StaticState statics;
    ManagedServices default_services{fx.table, fx.layouts, heap};

    // Default LayoutTable and ManagedHeap reject finalizable classes.
    expect_failure(Error::Unsupported, [&] { (void)fx.layouts.object_data(fx.t_parent); }, "default object_data");
    expect_failure(Error::Unsupported, [&] { (void)fx.layouts.object_data(fx.t_derived_child); }, "inherited object_data");
    expect_failure(Error::Unsupported, [&] { (void)fx.layouts.field_offset(fx.f_clone_tag); }, "default field_offset");
    expect_failure(Error::Unsupported, [&] { (void)heap.allocate(fx.t_parent); }, "default allocate");
    expect_failure(Error::Unsupported, [&] { (void)heap.descriptor(fx.t_parent); }, "default descriptor");

    // Inherited finalizer resolves to Child::Finalize; non-finalizable PlainBox returns 0.
    check(heap.finalizer_method(fx.t_parent) == fx.m_parent_fin, "Parent finalizer slot");
    check(heap.finalizer_method(fx.t_child) == fx.m_child_fin, "Child finalizer slot");
    check(heap.finalizer_method(fx.t_derived_child) == fx.m_child_fin, "DerivedChild inherited finalizer");
    check(heap.finalizer_method(fx.t_plain) == 0, "PlainBox should have no finalizer");

    // Framework finalizer (ArrayPoolEventSource -> EventSource::Finalize) must remain rejected.
    const auto core = *scope.core_library();
    const auto pool_es = fx.table.bind_type_in(
        fx.table.module_type(core),
        scope.find_type(core, "System.Buffers", "ArrayPoolEventSource").token);
    expect_failure(Error::Unsupported, [&] { (void)heap.finalizer_method(pool_es); }, "framework finalizer");

    // Ordinary compile_calls rejects LifetimeOp; host_entry rejects compile_lifetime.
    auto wait_plan = fx.base_plan(fx.m_entry);
    SiteBuilder entry(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 0, 2, true);
    entry.emit_wait(1, {});
    entry.emit(Op::Ret, 0);
    wait_plan.methods.push_back(std::move(entry.method));
    expect_failure(Error::Unsupported, [&] { (void)runtime::compile_calls(wait_plan, statics); },
                   "compile_calls accepted WaitForPendingFinalizers");
    auto host_wait = wait_plan;
    host_wait.host_entry = true;
    expect_failure(Error::Unsupported, [&] { (void)runtime::compile_lifetime(host_wait, statics); },
                   "host_entry accepted compile_lifetime");

    // compile_lifetime succeeds, but invoking without services.finalizers fails closed (0 steps).
    const auto prog = runtime::compile_lifetime(wait_plan, statics);
    check(prog.needs_finalizers(), "needs_finalizers missing");
    const std::int32_t arg = 0;
    interp::Execution exec{1000};
    expect_failure(Error::WrongState, [&] {
        (void)runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, nullptr, &default_services);
    }, "invoke_calls without finalizer executor");
    check(exec.executed == 0, "refused lifetime call executed instructions");

    // Even after opt-in allocate_finalizable caches the descriptor, ordinary
    // descriptor()/allocate()/clone_shell() must still refuse finalizable types.
    check(!heap.has_finalizable_descriptors() && !heap.has_lifetime_state(),
          "Fresh heap should have no lifetime state");
    const auto obj = heap.allocate_finalizable(fx.t_clone, fx.m_clone_fin);
    check(heap.has_finalizable_descriptors() && heap.has_lifetime_state(),
          "Finalizable allocation must mark heap lifetime state");
    expect_failure(Error::Unsupported, [&] { (void)heap.descriptor(fx.t_clone); }, "cached ordinary descriptor");
    expect_failure(Error::Unsupported, [&] { (void)heap.allocate(fx.t_clone); }, "cached ordinary allocate");
    expect_failure(Error::Unsupported, [&] { heap.require_clone_source(obj); }, "default clone source");
    expect_failure(Error::Unsupported, [&] { (void)heap.allocate_clone_shell(obj); }, "default clone shell");
    const auto obj2 = heap.allocate_finalizable(fx.t_clone, fx.m_clone_fin);
    expect_failure(Error::Unsupported, [&] { heap.require_clone_pair(obj, obj2); }, "default clone pair");
    heap.require_clone_pair(obj, obj2, true);

    // Post-detach field access on a finalizable object without an active
    // FinalizerExecutor must be refused even via ordinary execute_object.
    {
        vm::StaticState read_statics;
        auto read_plan = fx.base_plan(fx.m_entry);
        SiteBuilder sb(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 0, 4, true);
        sb.emit_load_static_ref(1, fx.f_saved, fx.obj_t, {});
        sb.emit_load_field_i32(1, 2, fx.t_clone, fx.f_clone_tag, fx.i32_t,
                               {{1, {Kind::Ref, fx.t_clone}}});
        sb.emit(Op::Ret, 2);
        read_plan.methods.push_back(std::move(sb.method));
        const auto read_prog = runtime::compile_calls(read_plan, read_statics);
        (void)read_statics.begin(fx.t_harness, vm::StaticTrigger::Field);
        read_statics.store_reference(fx.t_harness, fx.f_saved, obj);
        interp::Execution read_exec{1000};
        expect_failure(Error::Unsupported, [&] {
            (void)runtime::invoke_calls(read_prog, read_statics, &arg, 1, read_exec, {}, nullptr, &default_services);
        }, "Detached finalizable LoadField must reject");
    }

    // CooperativeDriver and FinalizerExecutor must remain mutually exclusive
    // (BUG-CD1: independent ExecutionGates over one ManagedHeap).
    {
        BoundFixture cfx(scope, fa);
        vm::ManagedHeap cheap(cfx.table, cfx.layouts);
        vm::StaticState cstat;
        ManagedServices cservices{cfx.table, cfx.layouts, cheap};

        auto noop_plan = cfx.base_plan(cfx.m_entry);
        SiteBuilder noop(cfx.m_entry, cfx.t_harness, fa.harness_entry, 1, 0, 2, true);
        noop.emit(Op::Ret, 0);
        noop_plan.methods.push_back(std::move(noop.method));
        const auto noop_prog = runtime::compile_calls(noop_plan, cstat);

        auto lw_plan = cfx.base_plan(cfx.m_entry);
        SiteBuilder lw(cfx.m_entry, cfx.t_harness, fa.harness_entry, 1, 0, 2, true);
        lw.emit_wait(1, {});
        lw.emit(Op::Ret, 0);
        lw_plan.methods.push_back(std::move(lw.method));
        const auto lw_prog = runtime::compile_lifetime(lw_plan, cstat);

        // Case 1: CooperativeDriver created first rejects needs_finalizers() submit
        // and rejects submit/collect_for/advance once FinalizerExecutor attaches.
        {
            runtime::CooperativeDriver coop(9901, 2, cstat, &cservices);
            expect_failure(Error::Unsupported, [&] {
                (void)coop.submit(1, lw_prog, 1000);
            }, "CooperativeDriver accepted lifetime program");

            FinalizerExecutor fin(cservices, cstat, {9902, 16, 10000});
            expect_failure(Error::Unsupported, [&] {
                (void)coop.submit(2, noop_prog, 1000);
            }, "CooperativeDriver submitted with active FinalizerExecutor");
            gc::CollectionStats cstats{};
            expect_failure(Error::Unsupported, [&] {
                (void)coop.collect_for(std::chrono::milliseconds(10), cstats);
            }, "CooperativeDriver collected with active FinalizerExecutor");
            runtime::Delivery del{};
            expect_failure(Error::Unsupported, [&] {
                (void)coop.advance(threading::CompletionQueue::Deadline::max(), del);
            }, "CooperativeDriver advanced with active FinalizerExecutor");

            // Case 2: invoke_calls rejects limits.managed_stop with finalizer runtime (0 steps).
            CallLimits bad_limits{};
            bad_limits.managed_stop = [](void*, const runtime::ManagedStop&, gc::CollectionStats*) {};
            interp::Execution bad_exec{1000};
            expect_failure(Error::Unsupported, [&] {
                (void)runtime::invoke_calls(noop_prog, cstat, &arg, 1, bad_exec, bad_limits, nullptr, &cservices);
            }, "invoke_calls accepted managed_stop with FinalizerExecutor");
            check(bad_exec.executed == 0, "Refused managed_stop call executed instructions");

            // Case 3: CooperativeDriver ctor rejects services that already have FinalizerExecutor.
            expect_failure(Error::Unsupported, [&] {
                runtime::CooperativeDriver bad_coop(9903, 2, cstat, &cservices);
                (void)bad_coop;
            }, "CooperativeDriver ctor accepted active FinalizerExecutor");
            fin.close();

            // Cleanly close coop now that fin is detached.
            coop.request_close();
            threading::CompletionReport final_rep{};
            check(coop.advance(threading::CompletionQueue::Deadline::max(), del, &final_rep,
                               sizeof(final_rep)) == threading::PumpResult::Closed,
                  "Coop close after FinalizerExecutor detach failed");
        }
    }

    heap.heap().close_finalizers();
    std::puts("Finalizer default refusal OK");
}

// 2. All 3 DESIGN-036 §6.1 / WaitCases.cs wait-reentry modes (normal + stress GC).
void test_wait_cases_matrix(const types::BindingScope& scope, const FixtureAssembly& fa) {
    for (const bool stress : {false, true}) {
        for (int mode = 0; mode <= 2; ++mode) {
            BoundFixture fx(scope, fa);
            vm::ManagedHeap heap(fx.table, fx.layouts);
            vm::StaticState statics;
            ManagedServices services{fx.table, fx.layouts, heap, stress};
            FinalizerExecutor executor(services, statics, {100u + static_cast<U64>(mode) + (stress ? 10u : 0u), 32, 200000});

            // ~Grandchild(): ++GrandchildCount
            {
                auto plan = fx.base_plan(fx.m_grandchild_fin);
                SiteBuilder fin(fx.m_grandchild_fin, fx.t_grandchild, fa.grandchild.finalizer, 1, 0, 3, false);
                const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_grandchild}}};
                fin.emit_inc_static(1, 2, fx.f_grandchild, fx.i32_t, r_this);
                fin.emit(Op::RetVoid);
                plan.methods.push_back(std::move(fin.method));
                executor.register_finalizer(fx.t_grandchild, runtime::compile_finalizer(plan, statics));
            }
            // ~Child(): ChildTid = GetTid(); ++ChildCount; if (Mode >= 2) { new Grandchild(); GC.Collect(); } KeepAlive(this)
            {
                auto plan = fx.base_plan(fx.m_child_fin);
                merge_thread_id_plan(plan, fx.tid_plan);
                SiteBuilder fin(fx.m_child_fin, fx.t_child, fa.child.finalizer, 1, 1, 6, false);
                fin.method.checked.locals = {{fx.tid_owner_value ? Kind::Value : Kind::Ref, fx.t_tid_owner}};
                const std::vector<ir::Root> r_this{
                    {0, {Kind::Ref, fx.t_child}},
                    {1, {fx.tid_owner_value ? Kind::Value : Kind::Ref, fx.t_tid_owner}}};
                fin.emit_call_tid(2, 1, fx.t_tid_owner, fx.tid_owner_value, fx.m_core_tid, fx.f_core_tid, fx.i32_t, r_this);
                fin.emit_store_static_i32(2, fx.f_child_tid, fx.i32_t, r_this);
                fin.emit_inc_static(2, 3, fx.f_child, fx.i32_t, r_this);
                fin.emit_load_static_i32(2, fx.f_mode, fx.i32_t, r_this);
                fin.emit(Op::ConstI32, 3, 2);
                const auto br_skip = fin.emit(Op::Blt, 2, 3, 0);
                fin.emit_newobj(2, fx.t_grandchild, fx.m_grandchild_ctor, r_this);
                fin.emit_null(2, fx.t_grandchild, r_this);
                fin.emit_collect(2, r_this, fx.i32_t);
                const auto end_idx = fin.emit(Op::RetVoid);
                fin.method.checked.instructions[br_skip].z = end_idx;
                plan.methods.push_back(std::move(fin.method));
                plan.methods.push_back(trivial_ctor(fx.m_grandchild_ctor, fx.t_grandchild, fa.grandchild.ctor));
                executor.register_finalizer(fx.t_child, runtime::compile_finalizer(plan, statics));
            }
            // ~Parent(): if (++ParentCount != 1) return; WorkerTid = GetTid(); ReRegister(this);
            //            if (Mode >= 1) new Child(); GC.Collect(); WaitForPendingFinalizers();
            //            ++SelfReturned; ChildAtSelfReturn = ChildCount; KeepAlive(this)
            {
                auto plan = fx.base_plan(fx.m_parent_fin);
                merge_thread_id_plan(plan, fx.tid_plan);
                SiteBuilder fin(fx.m_parent_fin, fx.t_parent, fa.parent.finalizer, 1, 1, 6, false);
                fin.method.checked.locals = {{fx.tid_owner_value ? Kind::Value : Kind::Ref, fx.t_tid_owner}};
                const std::vector<ir::Root> r_this{
                    {0, {Kind::Ref, fx.t_parent}},
                    {1, {fx.tid_owner_value ? Kind::Value : Kind::Ref, fx.t_tid_owner}}};
                fin.emit_inc_static(2, 3, fx.f_parent, fx.i32_t, r_this);
                fin.emit(Op::ConstI32, 3, 1);
                const auto br_ret = fin.emit(Op::BneUn, 2, 3, 0);
                fin.emit_call_tid(2, 1, fx.t_tid_owner, fx.tid_owner_value, fx.m_core_tid, fx.f_core_tid, fx.i32_t, r_this);
                fin.emit_store_static_i32(2, fx.f_worker_tid, fx.i32_t, r_this);
                fin.emit_reregister(0, fx.t_parent, r_this);
                fin.emit_load_static_i32(2, fx.f_mode, fx.i32_t, r_this);
                fin.emit(Op::ConstI32, 3, 1);
                const auto br_no_child = fin.emit(Op::Blt, 2, 3, 0);
                fin.emit_newobj(2, fx.t_child, fx.m_child_ctor, r_this);
                fin.emit_null(2, fx.t_child, r_this);
                const auto after_child = static_cast<U32>(fin.method.checked.instructions.size());
                fin.emit_collect(2, r_this, fx.i32_t);
                fin.emit_wait(2, r_this);  // Self-wait: must return immediately without running Child!
                fin.emit_inc_static(2, 3, fx.f_self_ret, fx.i32_t, r_this);
                fin.emit_load_static_i32(2, fx.f_child, fx.i32_t, r_this);
                fin.emit_store_static_i32(2, fx.f_child_at_self, fx.i32_t, r_this);
                const auto ret_idx = fin.emit(Op::RetVoid);
                fin.method.checked.instructions[br_ret].z = ret_idx;
                fin.method.checked.instructions[br_no_child].z = after_child;
                plan.methods.push_back(std::move(fin.method));
                plan.methods.push_back(trivial_ctor(fx.m_child_ctor, fx.t_child, fa.child.ctor));
                executor.register_finalizer(fx.t_parent, runtime::compile_finalizer(plan, statics));
            }

            // Outer entry(mode):
            //   Mode = mode; MainTid = GetTid(); new Parent(); drop;
            //   GC.Collect(); Wait(); -> snapshot round 1 (P1*10000 + C1*1000 + G1*100)
            //   Wait();               -> snapshot round 2 (P2 == P1, C2 == C1, G2 == G1)
            //   GC.Collect(); Wait(); -> snapshot round 3 (P3*10 + C3 + ...)
            // Return packed observation and also check every static field directly!
            auto entry_plan = fx.base_plan(fx.m_entry);
            merge_thread_id_plan(entry_plan, fx.tid_plan);
            SiteBuilder entry(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 3, 8, true);
            entry.method.checked.locals = {
                {Kind::I32, fx.i32_t},
                {Kind::I32, fx.i32_t},
                {fx.tid_owner_value ? Kind::Value : Kind::Ref, fx.t_tid_owner}};
            const std::vector<ir::Root> r_entry{
                {3, {fx.tid_owner_value ? Kind::Value : Kind::Ref, fx.t_tid_owner}}};
            entry.emit_store_static_i32(0, fx.f_mode, fx.i32_t, r_entry);
            entry.emit_call_tid(4, 3, fx.t_tid_owner, fx.tid_owner_value, fx.m_core_tid, fx.f_core_tid, fx.i32_t, r_entry);
            entry.emit_store_static_i32(4, fx.f_main_tid, fx.i32_t, r_entry);
            entry.emit_newobj(4, fx.t_parent, fx.m_parent_ctor, r_entry);
            entry.emit_null(4, fx.t_parent, r_entry);
            // Round 1: Collect + Wait
            entry.emit_collect(4, r_entry, fx.i32_t);
            entry.emit_wait(4, r_entry);
            // Pack first = parent*100 + child*10 + grandchild into local 1
            entry.emit_load_static_i32(1, fx.f_parent, fx.i32_t, r_entry);
            entry.emit(Op::ConstI32, 4, 100);
            entry.emit(Op::Mul, 1, 1, 4);
            entry.emit_load_static_i32(4, fx.f_child, fx.i32_t, r_entry);
            entry.emit(Op::ConstI32, 5, 10);
            entry.emit(Op::Mul, 4, 4, 5);
            entry.emit(Op::Add, 1, 1, 4);
            entry.emit_load_static_i32(4, fx.f_grandchild, fx.i32_t, r_entry);
            entry.emit(Op::Add, 1, 1, 4);
            // Round 2: Wait only (no GC)
            entry.emit_wait(4, r_entry);
            entry.emit_load_static_i32(2, fx.f_parent, fx.i32_t, r_entry);
            entry.emit(Op::ConstI32, 4, 100);
            entry.emit(Op::Mul, 2, 2, 4);
            entry.emit_load_static_i32(4, fx.f_child, fx.i32_t, r_entry);
            entry.emit(Op::ConstI32, 5, 10);
            entry.emit(Op::Mul, 4, 4, 5);
            entry.emit(Op::Add, 2, 2, 4);
            entry.emit_load_static_i32(4, fx.f_grandchild, fx.i32_t, r_entry);
            entry.emit(Op::Add, 2, 2, 4);
            // Round 3: Collect + Wait
            entry.emit_collect(4, r_entry, fx.i32_t);
            entry.emit_wait(4, r_entry);
            // Return first*1000 + empty
            entry.emit(Op::ConstI32, 4, 1000);
            entry.emit(Op::Mul, 1, 1, 4);
            entry.emit(Op::Add, 1, 1, 2);
            entry.emit(Op::Ret, 1);
            entry_plan.methods.push_back(std::move(entry.method));
            entry_plan.methods.push_back(trivial_ctor(fx.m_parent_ctor, fx.t_parent, fa.parent.ctor));

            const auto prog = runtime::compile_lifetime(entry_plan, statics);
            interp::Execution exec{200000};
            CallStatus status{};
            const std::int32_t arg = mode;
            const auto packed = runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
            const auto first = packed / 1000;
            const auto empty = packed % 1000;
            const auto p3 = statics.load(fx.t_harness, fx.f_parent);
            const auto c3 = statics.load(fx.t_harness, fx.f_child);
            const auto g3 = statics.load(fx.t_harness, fx.f_grandchild);
            const auto self_ret = statics.load(fx.t_harness, fx.f_self_ret);
            const auto child_at_self = statics.load(fx.t_harness, fx.f_child_at_self);
            const auto main_tid = statics.load(fx.t_harness, fx.f_main_tid);
            const auto worker_tid = statics.load(fx.t_harness, fx.f_worker_tid);
            const auto child_tid = statics.load(fx.t_harness, fx.f_child_tid);
            const auto rep = executor.report();

            // Under normal execution, match DESIGN-036 §6.1 / WaitCases.cs exactly:
            //   mode 0 -> (1,1,2)/(0,0), mode 1 -> (1,1,2)/(1,0), mode 2 -> (2,2,2)/(1,1).
            // Under collect_at_stops stress GC, additional collections run between
            // managed sites (re-promoting Parent before round 2 in mode 0 and
            // inside ~Child in mode 1), while final totals and self-wait invariants hold.
            const std::int32_t expected_first = !stress
                ? (mode == 0 ? 100 : mode == 1 ? 110 : 211)
                : (mode == 0 ? 100 : mode == 1 ? 210 : 211);
            const std::int32_t expected_empty = !stress
                ? expected_first
                : (mode == 0 ? 200 : mode == 1 ? 210 : 211);
            const U32 expected_c = mode == 0 ? 0u : 1u;
            const U32 expected_g = mode == 2 ? 1u : 0u;
            const bool ok = !status.faulted && first == expected_first && empty == expected_empty &&
                  p3 == 2 && c3 == expected_c && g3 == expected_g &&
                  self_ret == 1 && child_at_self == 0 &&
                  main_tid != 0 && worker_tid != 0 && worker_tid != main_tid &&
                  (mode == 0 || child_tid == worker_tid) &&
                  rep.waits == 3 && rep.self_waits == 1 && rep.worker_identity != rep.parent_identity &&
                  !rep.fault && heap.heap().finalizers_drained(rep.last.start_epoch);
            if (!ok) {
                std::fprintf(stderr,
                    "WaitCases mismatch stress=%d mode=%d first=%d(exp %d) empty=%d(exp %d) p3=%u c3=%u g3=%u "
                    "self=%u child_at_self=%u tids=(%u,%u,%u) waits=%llu self_waits=%llu drained=%d\n",
                    stress ? 1 : 0, mode, first, expected_first, empty, expected_empty, p3, c3, g3,
                    self_ret, child_at_self, main_tid, worker_tid, child_tid,
                    static_cast<unsigned long long>(rep.waits),
                    static_cast<unsigned long long>(rep.self_waits),
                    heap.heap().finalizers_drained(rep.last.start_epoch) ? 1 : 0);
            }
            check(ok, "WaitCases DESIGN-036 §6.1 matrix mismatch");
            check(exec.remaining + exec.executed + rep.worker_steps == 200000,
                  "Shared parent+worker budget accounting mismatch");
            // Final sweep must reclaim every object cleanly.
            (void)executor.collect_idle();
            check(heap.heap().live_objects() == 0 && !heap.heap().pending_finalizers(),
                  "WaitCases objects leaked after final drain");
            executor.close();
            check(executor.report().closed && executor.report().joined && !services.finalizers,
                  "WaitCases executor close state");
        }
    }
    std::puts("DESIGN-036 §6.1 WaitCases 3-mode matrix (normal + stress GC) OK");
}

// 3. Constructor-throw finalization vs precise .cctor failure vs BeforeFieldInit .cctor.
void test_constructor_throw_and_cctor_failure(const types::BindingScope& scope, const FixtureAssembly& fa) {
    // Part A: .ctor writes Tag = 77 then throws; caught by caller -> object still finalizes with Tag == 77!
    {
        BoundFixture fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap, true};
        FinalizerExecutor executor(services, statics, {201, 16, 50000});

        // ~ThrowCtor(): ObservedTag = this.Tag
        {
            auto plan = fx.base_plan(fx.m_throw_fin);
            SiteBuilder fin(fx.m_throw_fin, fx.t_throw_ctor, fa.throw_ctor.finalizer, 1, 0, 3, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_throw_ctor}}};
            fin.emit_load_field_i32(0, 1, fx.t_throw_ctor, fx.f_throw_tag, fx.i32_t, r_this);
            fin.emit_store_static_i32(1, fx.f_tag, fx.i32_t, r_this);
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_throw_ctor, runtime::compile_finalizer(plan, statics));
        }
        // Entry: try { new ThrowCtor(); } catch (Exception) { CaughtFlag = 1; } Collect(); Wait();
        auto plan = fx.base_plan(fx.m_entry);
        SiteBuilder ctor(fx.m_throw_ctor, fx.t_throw_ctor, fa.throw_ctor.ctor, 1, 0, 3, false);
        const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_throw_ctor}}};
        ctor.emit(Op::ConstI32, 1, 77);
        ctor.emit_store_field_i32(0, fx.t_throw_ctor, fx.f_throw_tag, fx.i32_t, r_this);
        // Throw null -> VM creates and raises NullReferenceException inside .ctor!
        ctor.emit_null(1, fx.exc_t, r_this);
        {
            ir::ManagedSite th{};
            th.op = ManagedOp::Throw;
            th.source = 1;
            th.count = 1;
            th.destination = 0;
            th.roots = {r_this[0], {1, {Kind::Ref, fx.exc_t}}};
            ctor.emit_site(std::move(th));
        }
        plan.methods.push_back(std::move(ctor.method));

        SiteBuilder entry(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 0, 5, true);
        const U32 try_start = entry.next_il;
        entry.emit_newobj(1, fx.t_throw_ctor, fx.m_throw_ctor, {});
        ir::ManagedSite lv1{};
        lv1.op = ManagedOp::Leave;
        const auto lv1_idx = entry.emit_site(std::move(lv1));
        const U32 try_end = entry.next_il;
        const U32 catch_start = entry.next_il;
        // Catch puts caught exception in slot 1 (arg_count + local_count = 1)
        const std::vector<ir::Root> r_ex{{1, {Kind::Ref, fx.exc_t}}};
        entry.emit(Op::ConstI32, 2, 1);
        entry.emit_store_static_i32(2, fx.f_caught, fx.i32_t, r_ex);
        ir::ManagedSite lv2{};
        lv2.op = ManagedOp::Leave;
        lv2.roots = r_ex;
        const auto lv2_idx = entry.emit_site(std::move(lv2));
        const U32 after_catch = entry.next_il;
        entry.method.checked.sites[entry.method.checked.instructions[lv1_idx].y].binding.symbol = after_catch;
        entry.method.checked.sites[entry.method.checked.instructions[lv2_idx].y].binding.symbol = after_catch;
        entry.method.checked.regions.push_back({0, try_start, try_end - try_start,
                                                catch_start, after_catch - catch_start, fx.exc_t});
        entry.emit_collect(1, {}, fx.i32_t);
        entry.emit_wait(1, {});
        entry.emit_load_static_i32(1, fx.f_tag, fx.i32_t, {});
        entry.emit(Op::Ret, 1);
        plan.methods.push_back(std::move(entry.method));

        const auto prog = runtime::compile_lifetime(plan, statics);
        interp::Execution exec{50000};
        CallStatus status{};
        const std::int32_t arg = 0;
        const auto observed = runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
        check(!status.faulted && status.handlers == 1 &&
              statics.load(fx.t_harness, fx.f_caught) == 1 && observed == 77 &&
              executor.report().last.completed == 1,
              "Constructor-throw object did not finalize with written field");
        executor.close();
    }

    // Part B: Precise .cctor failure skips finalizer; BeforeFieldInit .cctor does not.
    {
        BoundFixture fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {202, 16, 50000});

        // Register PreciseCctor and BfiCctor finalizers (each increments ObservedTag).
        auto reg_fin = [&](Id type, Id fin_id, U32 fin_tok, Id cctor_id, bool bfi) {
            auto plan = fx.base_plan(fin_id);
            plan.types.push_back({type, fx.mod, cctor_id, bfi});
            SiteBuilder fin(fin_id, type, fin_tok, 1, 0, 3, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, type}}};
            fin.emit_inc_static(1, 2, fx.f_tag, fx.i32_t, r_this);
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            if (!bfi) {
                SiteBuilder cc(cctor_id, type, fa.precise_cctor.cctor, 0, 0, 1, false);
                cc.emit(Op::RetVoid);
                plan.methods.push_back(std::move(cc.method));
            }
            executor.register_finalizer(type, runtime::compile_finalizer(plan, statics));
        };
        reg_fin(fx.t_precise, fx.m_precise_fin, fa.precise_cctor.finalizer, fx.m_precise_cctor, false);
        reg_fin(fx.t_bfi, fx.m_bfi_fin, fa.bfi_cctor.finalizer, fx.m_bfi_cctor, true);

        // Mark Harness initialized so direct C++ statics.load() checks work even when
        // the skipped PreciseCctor finalizer never runs.
        check(statics.begin(fx.t_harness, vm::StaticTrigger::Field).method == 0,
              "Harness should have no cctor");
        // Mark both types' cctors failed in StaticState (simulating an uninitialized object
        // created before/around cctor failure).
        check(statics.begin(fx.t_precise, vm::StaticTrigger::Method).method == fx.m_precise_cctor,
              "Expected precise cctor start");
        statics.fail(fx.t_precise, {Error::ManagedException, "Simulated precise cctor failure"});
        check(statics.begin(fx.t_bfi, vm::StaticTrigger::Field).method == fx.m_bfi_cctor,
              "Expected bfi cctor start");
        statics.fail(fx.t_bfi, {Error::ManagedException, "Simulated bfi cctor failure"});

        // PreciseCctor instance must be skipped (report.skipped == 1, ObservedTag stays 0).
        (void)executor.allocate_finalizable(fx.t_precise);
        (void)executor.collect_idle();
        (void)executor.wait_idle(50000);
        check(executor.report().skipped == 1 && statics.load(fx.t_harness, fx.f_tag) == 0,
              "Failed precise .cctor finalizer was not skipped");

        // BfiCctor instance is NOT skipped by failed_precise_initializer (DESIGN-036 §6).
        (void)executor.allocate_finalizable(fx.t_bfi);
        (void)executor.collect_idle();
        (void)executor.wait_idle(50000);
        check(executor.report().skipped == 1 && statics.load(fx.t_harness, fx.f_tag) == 1,
              "BeforeFieldInit type was wrongly treated as precise initializer failure");
        (void)executor.collect_idle();
        check(heap.heap().live_objects() == 0, "cctor test objects leaked");
        executor.close();
    }
    std::puts("Constructor-throw finalization & precise .cctor skip OK");
}

// 4. Clone independent registration (suppressed source -> active clone, fresh hash/monitor).
void test_clone_independent_registration(const types::BindingScope& scope, const FixtureAssembly& fa) {
    BoundFixture fx(scope, fa);
    vm::ManagedHeap heap(fx.table, fx.layouts);
    vm::StaticState statics;
    ManagedServices services{fx.table, fx.layouts, heap};
    FinalizerExecutor executor(services, statics, {301, 16, 50000});

    // ~CloneItem(): ++ParentCount; ObservedTag = this.Tag; ObsPeer = this.Peer;
    {
        auto plan = fx.base_plan(fx.m_clone_fin);
        SiteBuilder fin(fx.m_clone_fin, fx.t_clone, fa.clone_item.finalizer, 1, 0, 3, false);
        const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_clone}}};
        fin.emit_inc_static(1, 2, fx.f_parent, fx.i32_t, r_this);
        fin.emit_load_field_i32(0, 1, fx.t_clone, fx.f_clone_tag, fx.i32_t, r_this);
        fin.emit_store_static_i32(1, fx.f_tag, fx.i32_t, r_this);
        fin.emit_load_field_ref(0, 1, fx.t_clone, fx.f_clone_peer, fx.obj_t, r_this);
        fin.emit_store_static_ref(1, fx.f_obs_peer, fx.obj_t, {r_this[0], {1, {Kind::Ref, fx.obj_t}}});
        fin.emit(Op::RetVoid);
        plan.methods.push_back(std::move(fin.method));
        executor.register_finalizer(fx.t_clone, runtime::compile_finalizer(plan, statics));
    }

    const auto leaf = heap.allocate(fx.t_plain);
    const auto original = executor.allocate_finalizable(fx.t_clone);
    const auto tag_off = fx.layouts.finalizable_field_offset(fx.f_clone_tag);
    const auto peer_off = fx.layouts.finalizable_field_offset(fx.f_clone_peer);
    const U32 tag_val = 42;
    heap.heap().write_bytes(original, tag_off, &tag_val, sizeof(tag_val));
    heap.heap().write_reference(original, peer_off, leaf);
    const auto hash_orig = heap.heap().identity_hash(original);
    executor.suppress_finalize(original);

    // Clone gets copied fields, independent identity hash (0), and active registration!
    const auto clone = executor.clone_finalizable(original);
    check(clone != original && heap.heap().try_identity_hash(clone) == 0 && hash_orig != 0 &&
          heap.heap().read_reference(clone, peer_off) == leaf &&
          heap.heap().has_finalizer(clone) &&
          heap.heap().finalizer_method(clone) == fx.m_clone_fin,
          "Cloned finalizable object metadata mismatch");
    U32 cloned_tag = 0;
    std::memcpy(&cloned_tag, heap.heap().data(clone).data + tag_off, sizeof(cloned_tag));
    check(cloned_tag == 42, "Cloned scalar field mismatch");

    // Mutate original after clone; verify shallow copy isolation.
    const U32 mutated = 999;
    heap.heap().write_bytes(original, tag_off, &mutated, sizeof(mutated));

    // Drop both original (suppressed!) and clone (not suppressed!), collect and wait.
    (void)executor.collect_idle();
    (void)executor.wait_idle(50000);
    check(statics.load(fx.t_harness, fx.f_parent) == 1 &&
          statics.load(fx.t_harness, fx.f_tag) == 42 &&
          statics.load_reference(fx.t_harness, fx.f_obs_peer) == leaf &&
          !heap.heap().alive(original),
          "Clone finalizer registration was not independent of suppressed source");
    statics.store_reference(fx.t_harness, fx.f_obs_peer, {});
    (void)executor.collect_idle();
    check(heap.heap().live_objects() == 0, "Clone objects leaked");

    // Inherited finalizer: DerivedChild inherits Child::Finalize without overriding it.
    {
        auto plan = fx.base_plan(fx.m_child_fin);
        SiteBuilder fin(fx.m_child_fin, fx.t_child, fa.child.finalizer, 1, 0, 3, false);
        fin.emit_inc_static(1, 2, fx.f_child, fx.i32_t, {{0, {Kind::Ref, fx.t_child}}});
        fin.emit(Op::RetVoid);
        plan.methods.push_back(std::move(fin.method));
        executor.register_finalizer(fx.t_derived_child, runtime::compile_finalizer(plan, statics));
        const auto derived = executor.allocate_finalizable(fx.t_derived_child);
        const auto derived_clone = executor.clone_finalizable(derived);
        check(derived_clone != derived &&
              heap.heap().finalizer_method(derived) == fx.m_child_fin &&
              heap.heap().finalizer_method(derived_clone) == fx.m_child_fin,
              "DerivedChild inherited finalizer registration mismatch");
        (void)executor.collect_idle();
        (void)executor.wait_idle(50000);
        check(statics.load(fx.t_harness, fx.f_child) == 2,
              "DerivedChild + clone did not run inherited Child::Finalize twice");
        (void)executor.collect_idle();
        check(heap.heap().live_objects() == 0, "DerivedChild objects leaked");
    }
    executor.close();
    std::puts("Clone independent & inherited finalizer registration OK");
}

// 5. Suppress, multiple re-registrations, resurrection, and weak/dependent handle timing.
void test_suppress_reregister_and_resurrection(const types::BindingScope& scope, const FixtureAssembly& fa) {
    BoundFixture fx(scope, fa);
    vm::ManagedHeap heap(fx.table, fx.layouts);
    vm::StaticState statics;
    ManagedServices services{fx.table, fx.layouts, heap, true};
    FinalizerExecutor executor(services, statics, {401, 16, 100000});

    // ~Resurrector():
    //   if (++ResurrectCount == 1) { SavedObj = this; ReRegisterForFinalize(this); }
    {
        auto plan = fx.base_plan(fx.m_resurrect_fin);
        SiteBuilder fin(fx.m_resurrect_fin, fx.t_resurrect, fa.resurrector.finalizer, 1, 0, 4, false);
        const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_resurrect}}};
        fin.emit_inc_static(1, 2, fx.f_resurrect, fx.i32_t, r_this);
        fin.emit(Op::ConstI32, 2, 1);
        const auto br_done = fin.emit(Op::BneUn, 1, 2, 0);
        fin.emit_store_static_ref(0, fx.f_saved, fx.obj_t, r_this);
        fin.emit_reregister(0, fx.t_resurrect, r_this);
        const auto ret_idx = fin.emit(Op::RetVoid);
        fin.method.checked.instructions[br_done].z = ret_idx;
        plan.methods.push_back(std::move(fin.method));
        executor.register_finalizer(fx.t_resurrect, runtime::compile_finalizer(plan, statics));
    }

    const auto child = heap.allocate(fx.t_plain);
    const auto dep = heap.allocate(fx.t_plain);
    const auto obj = executor.allocate_finalizable(fx.t_resurrect);
    const auto child_off = fx.layouts.finalizable_field_offset(fx.f_resurrect_child);
    heap.heap().write_reference(obj, child_off, child);
    const auto w_short = heap.make_weak(gc::WeakKind::Short, obj);
    const auto w_long = heap.make_weak(gc::WeakKind::TrackResurrection, obj);
    const auto w_dep = heap.make_weak(gc::WeakKind::Dependent, obj, dep);

    // Multiple registrations + double suppression leaves 2 total: (1 + 2 - 1 = 2)
    // Test suppression bit idempotence: register twice (3), suppress twice (bit set -> 2),
    // then clear suppression via reregister (still 2? Wait: suppress sets bit, reregister clears bit -> 3!).
    // Actually verify the exact single-bit suppression sequence from DESIGN-036 §6:
    // default(1) -> suppress -> reregister (clears bit, stays 1).
    executor.suppress_finalize(obj);
    executor.suppress_finalize(obj);
    executor.reregister_finalize(obj);
    check(executor.report().suppressions == 2 && executor.report().renewals == 1, "reg counters");

    // Drop strong root -> collect promotes obj; short weak clears BEFORE finalizer,
    // while long weak and dependent handle survive!
    (void)executor.collect_idle();
    check(heap.weak_targets(w_short, gc::WeakKind::Short).primary == gc::ObjectRef{} &&
          heap.weak_targets(w_long, gc::WeakKind::TrackResurrection).primary == obj &&
          heap.weak_targets(w_dep, gc::WeakKind::Dependent).secondary == dep,
          "Short/long/dependent weak promotion mismatch");

    // Wait runs ~Resurrector (round 1): resurrects obj into SavedObj and re-registers!
    (void)executor.wait_idle(100000);
    check(statics.load(fx.t_harness, fx.f_resurrect) == 1 &&
          statics.load_reference(fx.t_harness, fx.f_saved) == obj,
          "Resurrection failed");
    // Collect while resurrected: short weak MUST NOT revive; long weak + dependent stay alive!
    (void)executor.collect_idle();
    check(heap.weak_targets(w_short).primary == gc::ObjectRef{} &&
          heap.weak_targets(w_long).primary == obj &&
          heap.weak_targets(w_dep).secondary == dep &&
          heap.heap().alive(child) && heap.heap().alive(dep),
          "Resurrection weak/dependent invariant broken");

    // Release SavedObj -> collect + wait runs ~Resurrector a 2nd time (no further reregister).
    statics.store_reference(fx.t_harness, fx.f_saved, {});
    (void)executor.collect_idle();
    (void)executor.wait_idle(100000);
    check(statics.load(fx.t_harness, fx.f_resurrect) == 2, "Second finalization after resurrection missed");
    // Final collect sweeps obj, child, dep and clears long weak + dependent handle.
    (void)executor.collect_idle();
    check(heap.heap().live_objects() == 0 &&
          heap.weak_targets(w_long).primary == gc::ObjectRef{} &&
          heap.weak_targets(w_dep).primary == gc::ObjectRef{} &&
          heap.weak_targets(w_dep).secondary == gc::ObjectRef{},
          "Post-resurrection sweep leaked objects or weak targets");
    heap.release_weak(w_short);
    heap.release_weak(w_long);
    heap.release_weak(w_dep);
    executor.close();
    std::puts("Suppress/reregister/resurrection & weak/dependent timing OK");
}

// 6. Separate thread identity, [ThreadStatic] TLS isolation, Monitor isolation, and waiter frame roots.
void test_tls_monitor_and_waiter_roots(const types::BindingScope& scope, const FixtureAssembly& fa) {
    // Part A: TLS isolation (both int and object roots), Monitor enter/exit + unowned exit fault,
    // waiter local + interior byref roots preserved across worker GC.
    {
        BoundFixture fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap, true};
        FinalizerExecutor executor(services, statics, {501, 16, 200000});

        // ~TlsWorker():
        //   if (++ParentCount == 1):
        //     TlsObs1 = TlsInt;               (must be 0, NOT waiter's 111!)
        //     TlsInt = 222;                   (worker's own TLS)
        //     TlsObj = WorkerSeed;            (worker's own TLS object root!)
        //     MonitorEnter(this);
        //     try { MonitorExit(SharedLock); } catch (SynchronizationLockException) { LockCaught = 1; }
        //     GC.Collect();                   (scans worker + waiter stack + BOTH TLS!)
        //     MonitorExit(this);
        //   else:
        //     TlsObs2 = TlsInt;               (must be 222 — same worker thread TLS persisted!)
        //     ObsPeer = TlsObj;               (must equal WorkerSeed — survived GC!)
        {
            auto plan = fx.base_plan(fx.m_tls_fin);
            SiteBuilder fin(fx.m_tls_fin, fx.t_tls, fa.tls_worker.finalizer, 1, 0, 6, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_tls}}};
            fin.emit_inc_static(1, 2, fx.f_parent, fx.i32_t, r_this);
            fin.emit(Op::ConstI32, 2, 1);
            const auto br_second = fin.emit(Op::BneUn, 1, 2, 0);

            // First worker callback
            fin.emit_load_static_i32(1, fx.f_tls_int, fx.i32_t, r_this);
            fin.emit_store_static_i32(1, fx.f_tls_obs1, fx.i32_t, r_this);
            fin.emit(Op::ConstI32, 1, 222);
            fin.emit_store_static_i32(1, fx.f_tls_int, fx.i32_t, r_this);
            fin.emit_load_static_ref(1, fx.f_worker_seed, fx.obj_t, r_this);
            fin.emit_store_static_ref(1, fx.f_tls_obj, fx.obj_t, {r_this[0], {1, {Kind::Ref, fx.obj_t}}});
            fin.emit_null(1, fx.obj_t, r_this);
            // Acquire monitor on this (worker thread identity)
            fin.emit_monitor_enter(0, fx.t_tls, fx.i32_t, r_this);
            // Try exiting an unowned monitor -> must throw catchable SynchronizationLockException!
            const U32 try_s = fin.next_il;
            fin.emit_load_static_ref(1, fx.f_shared_lock, fx.obj_t, r_this);
            fin.emit_monitor_exit(1, fx.obj_t, fx.i32_t, {r_this[0], {1, {Kind::Ref, fx.obj_t}}});
            ir::ManagedSite lv1{};
            lv1.op = ManagedOp::Leave;
            lv1.roots = r_this;
            const auto lv1_i = fin.emit_site(std::move(lv1));
            const U32 try_e = fin.next_il;
            const U32 cat_s = fin.next_il;
            const std::vector<ir::Root> r_cat{r_this[0], {1, {Kind::Ref, fx.sync_exc_t}}};
            fin.emit(Op::ConstI32, 2, 1);
            fin.emit_store_static_i32(2, fx.f_lock_caught, fx.i32_t, r_cat);
            ir::ManagedSite lv2{};
            lv2.op = ManagedOp::Leave;
            lv2.roots = r_cat;
            const auto lv2_i = fin.emit_site(std::move(lv2));
            const U32 after_cat = fin.next_il;
            fin.method.checked.sites[fin.method.checked.instructions[lv1_i].y].binding.symbol = after_cat;
            fin.method.checked.sites[fin.method.checked.instructions[lv2_i].y].binding.symbol = after_cat;
            fin.method.checked.regions.push_back({0, try_s, try_e - try_s,
                                                  cat_s, after_cat - cat_s, fx.sync_exc_t});
            // Collect while holding monitor + worker TLS + waiter's parked TLS + waiter's frame roots!
            fin.emit_collect(1, r_this, fx.i32_t);
            // Release monitor on this before returning
            fin.emit_monitor_exit(0, fx.t_tls, fx.i32_t, r_this);
            const auto br_end = fin.emit(Op::Br, 0, 0, 0);

            // Second worker callback
            const auto sec_idx = static_cast<U32>(fin.method.checked.instructions.size());
            fin.emit_load_static_i32(1, fx.f_tls_int, fx.i32_t, r_this);
            fin.emit_store_static_i32(1, fx.f_tls_obs2, fx.i32_t, r_this);
            fin.emit_load_static_ref(1, fx.f_tls_obj, fx.obj_t, r_this);
            fin.emit_store_static_ref(1, fx.f_obs_peer, fx.obj_t, {r_this[0], {1, {Kind::Ref, fx.obj_t}}});
            const auto end_idx = fin.emit(Op::RetVoid);
            fin.method.checked.instructions[br_second].z = sec_idx;
            fin.method.checked.instructions[br_end].z = end_idx;
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_tls, runtime::compile_finalizer(plan, statics));
        }

        // Waiter entry:
        //   slot 1 (local ref): waiterLocal (PlainBox with Val = 333)
        //   slot 2 (local byref): &holder.Peer (sole interior root to holder + nested PlainBox with Val = 444!)
        //   TlsInt = 111; TlsObj = waiterTlsBox (Val = 555);
        //   SharedLock = new PlainBox(); WorkerSeed = new PlainBox(Val = 666);
        //   new TlsWorker(); new TlsWorker(); drop;
        //   Collect(); WaitForPendingFinalizers();
        //   Verify waiterLocal.Val == 333, (*slot2).Val == 444, TlsInt == 111, TlsObj.Val == 555!
        auto plan = fx.base_plan(fx.m_entry);
        SiteBuilder entry(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 2, 7, true);
        entry.method.checked.locals = {{Kind::Ref, fx.t_plain}, {Kind::ByRef, fx.obj_t}};
        const std::vector<ir::Root> r_both{{1, {Kind::Ref, fx.t_plain}}, {2, {Kind::ByRef, fx.obj_t}}};
        const auto r_with3 = SiteBuilder::with_root(r_both, 3, {Kind::Ref, fx.t_plain});
        const auto r_with34 = SiteBuilder::with_root(r_with3, 4, {Kind::Ref, fx.t_plain});
        // Waiter TLS int = 111
        entry.emit(Op::ConstI32, 3, 111);
        entry.emit_store_static_i32(3, fx.f_tls_int, fx.i32_t, r_both);
        // Waiter TLS object = PlainBox(Val=555)
        entry.emit_newobj(3, fx.t_plain, fx.m_plain_ctor, r_both);
        entry.emit(Op::ConstI32, 4, 555);
        entry.emit_store_field_i32(3, fx.t_plain, fx.f_plain_val, fx.i32_t, r_with3);
        entry.emit_store_static_ref(3, fx.f_tls_obj, fx.obj_t, r_with3);
        entry.emit_null(3, fx.t_plain, r_both);
        // SharedLock & WorkerSeed
        entry.emit_newobj(3, fx.t_plain, fx.m_plain_ctor, r_both);
        entry.emit_store_static_ref(3, fx.f_shared_lock, fx.obj_t, r_with3);
        entry.emit_newobj(3, fx.t_plain, fx.m_plain_ctor, r_both);
        entry.emit(Op::ConstI32, 4, 666);
        entry.emit_store_field_i32(3, fx.t_plain, fx.f_plain_val, fx.i32_t, r_with3);
        entry.emit_store_static_ref(3, fx.f_worker_seed, fx.obj_t, r_with3);
        entry.emit_null(3, fx.t_plain, r_both);
        // Waiter local 1 = PlainBox(Val=333)
        entry.emit_newobj(1, fx.t_plain, fx.m_plain_ctor, r_both);
        entry.emit_copy(3, 1, Kind::Ref, fx.t_plain, r_both);
        entry.emit(Op::ConstI32, 4, 333);
        entry.emit_store_field_i32(3, fx.t_plain, fx.f_plain_val, fx.i32_t, r_with3);
        // Holder (slot 3) with Peer = nested PlainBox(Val=444), then take sole interior byref into local 2 and drop slot 3!
        entry.emit_newobj(3, fx.t_plain, fx.m_plain_ctor, r_both);
        entry.emit_newobj(4, fx.t_plain, fx.m_plain_ctor, r_with3);
        entry.emit(Op::ConstI32, 5, 444);
        entry.emit_store_field_i32(4, fx.t_plain, fx.f_plain_val, fx.i32_t, r_with34);
        entry.emit_store_field_ref(3, fx.t_plain, fx.f_plain_peer, fx.obj_t, r_with34);
        entry.emit_field_address_ref(3, fx.t_plain, fx.f_plain_peer, fx.obj_t, r_with3);
        entry.emit_copy(2, 3, Kind::ByRef, fx.obj_t,
                        SiteBuilder::with_root(r_both, 3, {Kind::ByRef, fx.obj_t}));
        // Clear direct refs in slots 3 & 4 — local 2 (byref) is now the SOLE root to holder and nested!
        entry.emit_null(3, fx.t_plain, r_both);
        entry.emit_null(4, fx.t_plain, r_both);
        // Allocate 2 TlsWorkers and drop them
        entry.emit_newobj(3, fx.t_tls, fx.m_tls_ctor, r_both);
        entry.emit_null(3, fx.t_tls, r_both);
        entry.emit_newobj(3, fx.t_tls, fx.m_tls_ctor, r_both);
        entry.emit_null(3, fx.t_tls, r_both);
        // Collect & Wait while holding local 1 (ref) + local 2 (sole interior byref) + waiter TLS!
        entry.emit_collect(3, r_both, fx.i32_t);
        entry.emit_wait(3, r_both);
        // Clear WorkerSeed static (keep ObsPeer) and verify waiter roots + waiter TLS survived!
        entry.emit_load_static_i32(3, fx.f_tls_int, fx.i32_t, r_both);
        entry.emit_store_static_i32(3, fx.f_tls_after, fx.i32_t, r_both);
        // Sum waiterLocal.Val (333) + (*slot2).Val (444) + TlsObj.Val (555) = 1332
        entry.emit_load_field_i32(1, 3, fx.t_plain, fx.f_plain_val, fx.i32_t, r_both);
        entry.emit_load_indirect_ref(2, 4, fx.obj_t, r_both);
        entry.emit_load_field_i32(4, 4, fx.t_plain, fx.f_plain_val, fx.i32_t,
                                  {r_both[0], r_both[1], {4, {Kind::Ref, fx.t_plain}}});
        entry.emit(Op::Add, 3, 3, 4);
        entry.emit_load_static_ref(4, fx.f_tls_obj, fx.obj_t, r_both);
        entry.emit_load_field_i32(4, 4, fx.t_plain, fx.f_plain_val, fx.i32_t,
                                  {r_both[0], r_both[1], {4, {Kind::Ref, fx.t_plain}}});
        entry.emit(Op::Add, 3, 3, 4);
        entry.emit(Op::Ret, 3);
        plan.methods.push_back(std::move(entry.method));
        plan.methods.push_back(trivial_ctor(fx.m_plain_ctor, fx.t_plain, fa.plain_box.ctor));
        plan.methods.push_back(trivial_ctor(fx.m_tls_ctor, fx.t_tls, fa.tls_worker.ctor));

        const auto prog = runtime::compile_lifetime(plan, statics);
        interp::Execution exec{200000};
        CallStatus status{};
        const std::int32_t arg = 0;
        const auto sum = runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
        check(!status.faulted && sum == 333 + 444 + 555 &&
              statics.load(fx.t_harness, fx.f_parent) == 2 &&
              statics.load(fx.t_harness, fx.f_tls_obs1) == 0 &&
              statics.load(fx.t_harness, fx.f_tls_obs2) == 222 &&
              statics.load(fx.t_harness, fx.f_tls_after) == 111 &&
              statics.load(fx.t_harness, fx.f_lock_caught) == 1 &&
              statics.load_reference(fx.t_harness, fx.f_obs_peer) ==
                  statics.load_reference(fx.t_harness, fx.f_worker_seed) &&
              executor.report().worker_handlers == 1,
              "TLS/Monitor isolation or waiter frame root preservation failed");
        executor.close();
    }

    // Part B: Negative monitor controls (waiter holding monitor rejected; finalizer leaking monitor faults domain).
    {
        BoundFixture fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {502, 16, 50000});

        // Finalizer acquires monitor on this and returns WITHOUT releasing it!
        {
            auto plan = fx.base_plan(fx.m_tls_fin);
            SiteBuilder fin(fx.m_tls_fin, fx.t_tls, fa.tls_worker.finalizer, 1, 0, 3, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_tls}}};
            fin.emit_monitor_enter(0, fx.t_tls, fx.i32_t, r_this);
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_tls, runtime::compile_finalizer(plan, statics));
        }

        // 1. Waiter holding a monitor is rejected before handoff.
        const auto lock_obj = heap.allocate(fx.t_plain);
        heap.monitors().enter(lock_obj);
        expect_failure(Error::Unsupported, [&] { (void)executor.wait_idle(10000); },
                       "Wait while holding monitor was allowed");
        heap.monitors().exit(lock_obj);

        // 2. Finalizer returning while holding a monitor seals the domain.
        (void)executor.allocate_finalizable(fx.t_tls);
        (void)executor.collect_idle();
        expect_failure(Error::CallbackFailed, [&] { (void)executor.wait_idle(50000); },
                       "Finalizer monitor leak did not seal domain");
        check(executor.fault() && executor.fault()->code == Error::Unsupported &&
              heap.heap().finalizers_closed(),
              "Monitor leak fault not preserved");
        executor.close();
        check(heap.monitors().empty(), "close() did not retire leaked monitor");
    }
    std::puts("Thread identity, [ThreadStatic] TLS, Monitor isolation & waiter roots OK");
}

// 7. Budget exhaustion (ticket cap + step cap) & unhandled finalizer exception sealing domain.
void test_budget_and_unhandled_exception(const types::BindingScope& scope, const FixtureAssembly& fa) {
    // Part A: Ticket cap (max_tickets_per_wait = 3) on self-re-registering LoopFinalizer.
    {
        BoundFixture fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {601, /*max_tickets_per_wait=*/3, 200000});

        // ~LoopFinalizer(): ++LoopCount; ReRegister(this); new LoopFinalizer(); GC.Collect();
        {
            auto plan = fx.base_plan(fx.m_loop_fin);
            SiteBuilder fin(fx.m_loop_fin, fx.t_loop, fa.loop_fin.finalizer, 1, 0, 5, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_loop}}};
            fin.emit_inc_static(1, 2, fx.f_loop, fx.i32_t, r_this);
            fin.emit_newobj(1, fx.t_loop, fx.m_loop_ctor, r_this);
            fin.emit_null(1, fx.t_loop, r_this);
            fin.emit_collect(1, r_this, fx.i32_t);
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            plan.methods.push_back(trivial_ctor(fx.m_loop_ctor, fx.t_loop, fa.loop_fin.ctor));
            executor.register_finalizer(fx.t_loop, runtime::compile_finalizer(plan, statics));
        }

        (void)executor.allocate_finalizable(fx.t_loop);
        (void)executor.collect_idle();
        expect_failure(Error::LimitExceeded, [&] { (void)executor.wait_idle(200000); },
                       "Infinite finalizer loop bypassed ticket cap");
        const auto rep = executor.report();
        check(rep.last.capped && rep.last.claimed == 3 && rep.last.completed == 3 &&
              !rep.last.empty && rep.fault && rep.fault->code == Error::LimitExceeded &&
              rep.canceled_queued == 1 && heap.heap().finalizers_closed(),
              "Ticket cap report mismatch");
        executor.close();
        check(executor.report().canceled_queued == 1,
              "Ticket cap canceled_queued lost on close");
    }

    // Part B: Tight caller step budget exhausted inside finalizer (never enters waiter catch!).
    {
        BoundFixture fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {602, 64, 200000});

        {
            auto plan = fx.base_plan(fx.m_loop_fin);
            SiteBuilder fin(fx.m_loop_fin, fx.t_loop, fa.loop_fin.finalizer, 1, 0, 5, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_loop}}};
            fin.emit_inc_static(1, 2, fx.f_loop, fx.i32_t, r_this);
            fin.emit_newobj(1, fx.t_loop, fx.m_loop_ctor, r_this);
            fin.emit_null(1, fx.t_loop, r_this);
            fin.emit_collect(1, r_this, fx.i32_t);
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            plan.methods.push_back(trivial_ctor(fx.m_loop_ctor, fx.t_loop, fa.loop_fin.ctor));
            executor.register_finalizer(fx.t_loop, runtime::compile_finalizer(plan, statics));
        }

        // Waiter wraps WaitForPendingFinalizers in try/catch(Exception) with tight budget = 35 steps!
        auto plan = fx.base_plan(fx.m_entry);
        SiteBuilder entry(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 0, 5, true);
        entry.emit_newobj(1, fx.t_loop, fx.m_loop_ctor, {});
        entry.emit_null(1, fx.t_loop, {});
        entry.emit_collect(1, {}, fx.i32_t);
        const U32 ts = entry.next_il;
        entry.emit_wait(1, {});
        ir::ManagedSite lv1{};
        lv1.op = ManagedOp::Leave;
        const auto lv1_i = entry.emit_site(std::move(lv1));
        const U32 te = entry.next_il;
        const U32 cs = entry.next_il;
        const std::vector<ir::Root> r_ex{{1, {Kind::Ref, fx.exc_t}}};
        entry.emit(Op::ConstI32, 2, 1);
        entry.emit_store_static_i32(2, fx.f_caught, fx.i32_t, r_ex);
        ir::ManagedSite lv2{};
        lv2.op = ManagedOp::Leave;
        lv2.roots = r_ex;
        const auto lv2_i = entry.emit_site(std::move(lv2));
        const U32 after = entry.next_il;
        entry.method.checked.sites[entry.method.checked.instructions[lv1_i].y].binding.symbol = after;
        entry.method.checked.sites[entry.method.checked.instructions[lv2_i].y].binding.symbol = after;
        entry.method.checked.regions.push_back({0, ts, te - ts, cs, after - cs, fx.exc_t});
        entry.emit(Op::Ret, 0);
        plan.methods.push_back(std::move(entry.method));
        plan.methods.push_back(trivial_ctor(fx.m_loop_ctor, fx.t_loop, fa.loop_fin.ctor));

        const auto prog = runtime::compile_lifetime(plan, statics);
        interp::Execution exec{35};
        CallStatus status{};
        const std::int32_t arg = 0;
        expect_failure(Error::LimitExceeded, [&] {
            (void)runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
        }, "Tight caller step budget not enforced on finalizer worker");
        check(status.faulted && status.handlers == 0 && exec.remaining == 0 &&
              executor.report().worker_steps > 0 && executor.fault() &&
              executor.fault()->code == Error::LimitExceeded,
              "Budget exhaustion entered catch or failed to debit worker steps");
        executor.close();
    }

    // Part C: Unhandled managed exception in FaultFinalizer seals domain without entering waiter's catch!
    {
        BoundFixture fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {603, 16, 100000});

        U32 fault_il = 0;
        {
            auto plan = fx.base_plan(fx.m_fault_fin);
            SiteBuilder fin(fx.m_fault_fin, fx.t_fault, fa.fault_fin.finalizer, 1, 0, 3, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_fault}}};
            fin.emit_null(1, fx.exc_t, r_this);
            fault_il = fin.next_il;
            ir::ManagedSite th{};
            th.op = ManagedOp::Throw; th.source = 1; th.count = 1; th.destination = 0;
            th.roots = {r_this[0], {1, {Kind::Ref, fx.exc_t}}};
            fin.emit_site(std::move(th));
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_fault, runtime::compile_finalizer(plan, statics));
        }

        auto plan = fx.base_plan(fx.m_entry);
        SiteBuilder entry(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 0, 5, true);
        entry.emit_newobj(1, fx.t_fault, fx.m_fault_ctor, {});
        entry.emit_null(1, fx.t_fault, {});
        entry.emit_collect(1, {}, fx.i32_t);
        const U32 ts = entry.next_il;
        entry.emit_wait(1, {});
        ir::ManagedSite lv1{};
        lv1.op = ManagedOp::Leave;
        const auto lv1_i = entry.emit_site(std::move(lv1));
        const U32 te = entry.next_il;
        const U32 cs = entry.next_il;
        const std::vector<ir::Root> r_ex{{1, {Kind::Ref, fx.exc_t}}};
        entry.emit(Op::ConstI32, 2, 1);
        entry.emit_store_static_i32(2, fx.f_caught, fx.i32_t, r_ex);
        ir::ManagedSite lv2{};
        lv2.op = ManagedOp::Leave;
        lv2.roots = r_ex;
        const auto lv2_i = entry.emit_site(std::move(lv2));
        const U32 after = entry.next_il;
        entry.method.checked.sites[entry.method.checked.instructions[lv1_i].y].binding.symbol = after;
        entry.method.checked.sites[entry.method.checked.instructions[lv2_i].y].binding.symbol = after;
        entry.method.checked.regions.push_back({0, ts, te - ts, cs, after - cs, fx.exc_t});
        entry.emit(Op::Ret, 0);
        plan.methods.push_back(std::move(entry.method));
        plan.methods.push_back(trivial_ctor(fx.m_fault_ctor, fx.t_fault, fa.fault_fin.ctor));

        const auto prog = runtime::compile_lifetime(plan, statics);
        interp::Execution exec{50000};
        CallStatus status{};
        const std::int32_t arg = 0;
        expect_failure(Error::CallbackFailed, [&] {
            (void)runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
        }, "Unhandled finalizer exception leaked or succeeded");
        const auto f = executor.fault();
        check(status.faulted && status.handlers == 0 && f &&
              f->code == Error::ManagedException && f->token == fa.fault_fin.finalizer &&
              f->il_offset == fault_il && heap.heap().finalizers_closed(),
              "Unhandled finalizer exception lost first-fault metadata or entered waiter catch");
        // Domain is permanently sealed: subsequent invocation fails with preserved first fault!
        interp::Execution again{1000};
        expect_failure(Error::WrongState, [&] { (void)executor.wait_idle(1000); }, "sealed wait");
        expect_failure(Error::ManagedException, [&] {
            (void)statics.load(fx.t_harness, fx.f_caught);
        }, "sealed statics did not preserve first fault");
        executor.close();
    }
    std::puts("Finalizer budget exhaustion & unhandled exception domain sealing OK");
}

// 8. Clean shutdown draining (idle close revocations + deterministic concurrent request_close during in-flight).
void test_shutdown_draining(const types::BindingScope& scope, const FixtureAssembly& fa) {
    // Part A: Idle close with 2 queued + 1 live unpromoted registered finalizer.
    {
        BoundFixture fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {701, 16, 50000});

        {
            auto plan = fx.base_plan(fx.m_grandchild_fin);
            SiteBuilder fin(fx.m_grandchild_fin, fx.t_grandchild, fa.grandchild.finalizer, 1, 0, 3, false);
            fin.emit_inc_static(1, 2, fx.f_grandchild, fx.i32_t, {{0, {Kind::Ref, fx.t_grandchild}}});
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_grandchild, runtime::compile_finalizer(plan, statics));
        }

        check(statics.begin(fx.t_harness, vm::StaticTrigger::Field).method == 0,
              "Harness init failed");
        (void)executor.allocate_finalizable(fx.t_grandchild);
        (void)executor.allocate_finalizable(fx.t_grandchild);
        const auto live = executor.allocate_finalizable(fx.t_grandchild);
        statics.store_reference(fx.t_harness, fx.f_saved, live);
        (void)executor.collect_idle();
        check(heap.heap().pending_finalizers() == 2, "Expected 2 queued finalizers before idle close");

        // Close must NOT run user finalizers; revokes 2 queued + 1 registered.
        executor.close();
        executor.close();  // Idempotent!
        const auto rep = executor.report();
        check(rep.closed && rep.joined && rep.last.completed == 0 &&
              rep.canceled_queued == 2 && rep.canceled_registered == 1 &&
              heap.heap().finalizers_closed() && !heap.heap().pending_finalizers() &&
              services.finalizers == nullptr,
              "Idle close cancellation counts or state mismatch");
        expect_failure(Error::WrongState, [&] { (void)executor.allocate_finalizable(fx.t_grandchild); },
                       "post-close allocate");
        expect_failure(Error::WrongState, [&] { (void)executor.wait_idle(1000); },
                       "post-close wait");
    }

    // Part B: Deterministic concurrent request_close() while ticket 1 of 3 is in flight.
    {
        BoundFixture fx(scope, fa);
        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};
        FinalizerExecutor executor(services, statics, {702, 16, 100000});

        // ~Grandchild(): ++GrandchildCount; GC.Collect(); (in-flight object must stay rooted during close!)
        {
            auto plan = fx.base_plan(fx.m_grandchild_fin);
            SiteBuilder fin(fx.m_grandchild_fin, fx.t_grandchild, fa.grandchild.finalizer, 1, 0, 5, false);
            const std::vector<ir::Root> r_this{{0, {Kind::Ref, fx.t_grandchild}}};
            fin.emit_inc_static(1, 2, fx.f_grandchild, fx.i32_t, r_this);
            fin.emit_collect(1, r_this, fx.i32_t);
            fin.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fin.method));
            executor.register_finalizer(fx.t_grandchild, runtime::compile_finalizer(plan, statics));
        }

        (void)executor.allocate_finalizable(fx.t_grandchild);
        (void)executor.allocate_finalizable(fx.t_grandchild);
        (void)executor.allocate_finalizable(fx.t_grandchild);
        (void)executor.collect_idle();
        check(heap.heap().pending_finalizers() == 3, "Expected 3 queued finalizers");

        struct CloseSync {
            std::promise<void> in_flight;
            std::promise<void> close_requested;
            std::shared_future<void> proceed;
            unsigned calls = 0;
        } sync;
        sync.proceed = sync.close_requested.get_future().share();

        executor.observe_work([](void* ptr, const gc::FinalizerWork&) {
            auto& s = *static_cast<CloseSync*>(ptr);
            ++s.calls;
            s.in_flight.set_value();
            s.proceed.wait();
        }, &sync);

        auto closer = std::async(std::launch::async, [&] {
            sync.in_flight.get_future().wait();
            executor.request_close();
            sync.close_requested.set_value();
        });

        expect_failure(Error::CallbackFailed, [&] { (void)executor.wait_idle(100000); },
                       "Wait did not fail after concurrent request_close");
        closer.get();
        check(sync.calls == 1 && statics.load(fx.t_harness, fx.f_grandchild) == 1 &&
              executor.report().last.completed == 1 && !heap.heap().finalizer_running() &&
              heap.heap().finalizers_closed(),
              "Concurrent close did not finish in-flight ticket and cancel remaining");
        executor.close();
        const auto rep = executor.report();
        check(rep.closed && rep.joined && rep.canceled_queued == 2 && rep.canceled_registered == 0,
              "Concurrent close cancellation totals mismatch");
    }
    std::puts("Finalizer shutdown draining (idle + concurrent in-flight) OK");
}

void test_wave4_driver_guards(const types::BindingScope& scope, const FixtureAssembly& fa) {
    using bcl::net10::Service;
    BoundFixture fx(scope, fa);
    vm::ManagedHeap heap(fx.table, fx.layouts);
    vm::StaticState statics;
    runtime::ManagedServices services{fx.table, fx.layouts, heap};
    const auto core = *scope.core_library();
    const auto& core_img = scope.image(core);
    const auto& core_tables = core_img.tables();
    const auto byte_t = fx.table.primitive(5);
    const auto byte_arr = fx.table.szarray(byte_t);
    const auto f32_t = fx.table.primitive(0x0c);
    const auto f64_t = fx.table.primitive(0x0d);
    const auto dt_t = fx.table.core_type("DateTime");
    const auto dt_fields = fx.table.instance_fields(dt_t);
    Id dt_initonly = 0;
    for (const auto fid : dt_fields) {
        if (fx.table.field(fid).flags & 0x20u) {
            dt_initonly = fid;
            break;
        }
    }
    check(dt_initonly != 0, "Expected initonly DateTime field");
    const auto dt_field_type = fx.table.field(dt_initonly).value;

    // 1. !plan.instances rejects restricted Wave 4, Wave 5 & Wave 6 services at CallProgram::compile.
    for (const auto svc : {Service::AddBytesNativeUInt, Service::AddBytesNativeInt,
                           Service::ByteDistance, Service::ArrayByteSlice, Service::PinnedArrayView,
                           Service::ReadonlyByteWiden, Service::BoxedPrimitiveData,
                           Service::BoxedPrimitiveView, Service::ArrayElementReinterpret,
                           Service::ArrayPrimitiveAssignmentQuery, Service::ArrayGetValueQuery,
                           Service::BoxArrayElement, Service::MathIntrinsic,
                           Service::ReinterpretValue, Service::SkipInit,
                           Service::WindowsLocaleInt, Service::ExceptionNativeMessage,
                           Service::RuntimeTypeNativeHandle, Service::RuntimeTypeIsTypeDesc,
                           Service::RuntimeTypeAsTable, Service::RuntimeTypeParentEnumTag,
                           Service::RuntimeTypeEnumHandle, Service::RuntimeTypeEnumTable,
                           Service::RuntimeTypeIsInterface, Service::RuntimeTypeCorElementType,
                           Service::RuntimeTypePrimitiveCorElementType,
                           Service::RuntimeTypeIsSubclassOf, Service::ArrayElementCorType,
                           Service::ArrayElementTableView, Service::ArrayElementTypeId,
                           Service::ObjectTypeId, Service::BoxValue,
                           Service::ProbabilisticCharSearch, Service::BitCastIdentityView,
                           Service::BitCastIdentity}) {
        prepare::CallPlan plan{};
        plan.entry = fx.m_entry;
        plan.instances = nullptr;
        plan.types = {{fx.t_harness, 0, 0, false}};
        SiteBuilder sb(fx.m_entry, fx.t_harness, fa.harness_entry, 0, 1, 4, true);
        sb.method.checked.locals = {{Kind::Ref, byte_arr}};
        sb.emit_null(0, byte_arr, {{0, {Kind::Ref, byte_arr}}});
        ir::ManagedSite site{};
        site.binding.service = static_cast<Id>(svc);
        site.roots = {{0, {Kind::Ref, byte_arr}}};
        if (svc == Service::ArrayByteSlice || svc == Service::PinnedArrayView) {
            sb.emit(Op::ConstI32, 1, 0);
            site.op = ManagedOp::ElementAddress;
            site.source = 0;
            site.count = 2;
            site.destination = 0;
            site.result = {Kind::ByRef, byte_t};
            site.binding.symbol = byte_t;
            site.binding.owner = {Kind::Ref, byte_arr};
            site.binding.value = {Kind::I32, byte_t};
        } else if (svc == Service::ArrayElementCorType || svc == Service::BoxValue) {
            site.op = ManagedOp::CallVirt;
            site.source = 0;
            site.count = 1;
            site.destination = 0;
            site.binding.symbol = fx.m_entry;
            site.binding.owner = {Kind::Ref, byte_arr};
            site.result = {Kind::I32, fx.i32_t};
            site.binding.value = {Kind::I32, fx.i32_t};
        } else {
            site.op = ManagedOp::Call;
            site.source = 1;
            site.count = 1;
            site.binding.symbol = fx.m_entry;
            site.binding.parameters = {{Kind::I32, fx.i32_t}};
            if (svc == Service::SkipInit) {
                site.destination = 0;
                site.result = {};
                site.binding.value = {};
                site.binding.writes_last_argument = true;
            } else {
                site.destination = 1;
                site.result = {Kind::I32, fx.i32_t};
                site.binding.value = {Kind::I32, fx.i32_t};
            }
            sb.emit(Op::ConstI32, 1, 0);
        }
        sb.emit_site(std::move(site));
        sb.emit(Op::ConstI32, 1, 0);
        sb.emit(Op::Ret, 1);
        plan.methods.push_back(std::move(sb.method));
        expect_failure(Error::Unsupported, [&] { (void)runtime::compile_calls(plan, statics); },
                       "Missing plan.instances must reject Wave 4/5 service");
    }

    // 2. validate_edges: initonly non-string FieldAddress requires readonly_field + readonly_byref;
    //    readonly_receiver requires plan.instances.
    {
        const auto build_dt_ldflda = [&](bool ro_field, bool ro_byref) {
            auto plan = fx.base_plan(fx.m_entry);
            SiteBuilder sb(fx.m_entry, fx.t_harness, fa.harness_entry, 0, 1, 4, true);
            sb.method.checked.locals = {{Kind::Value, dt_t}};
            ir::ManagedSite addr{};
            addr.op = ManagedOp::Address;
            addr.source = 0;
            addr.count = 1;
            addr.destination = 1;
            addr.result = {Kind::ByRef, dt_t};
            addr.roots = {{0, {Kind::Value, dt_t}}};
            sb.emit_site(std::move(addr));

            ir::ManagedSite fld{};
            fld.op = ManagedOp::FieldAddress;
            fld.source = 1;
            fld.count = 1;
            fld.destination = 1;
            fld.result = {Kind::ByRef, dt_field_type, ro_byref};
            fld.binding.symbol = dt_initonly;
            fld.binding.owner = {Kind::Value, dt_t};
            fld.binding.value = {Kind::I64, dt_field_type};
            fld.binding.readonly_field = ro_field;
            fld.roots = {{0, {Kind::Value, dt_t}}, {1, {Kind::ByRef, dt_t}}};
            sb.emit_site(std::move(fld));
            sb.emit(Op::ConstI32, 2, 0);
            sb.emit(Op::Ret, 2);
            plan.methods.push_back(std::move(sb.method));
            return plan;
        };
        (void)runtime::compile_calls(build_dt_ldflda(true, true), statics);
        expect_failure(Error::Unsupported,
                       [&] { (void)runtime::compile_calls(build_dt_ldflda(false, false), statics); },
                       "Non-ctor initonly FieldAddress without readonly_field must reject");

        // readonly_receiver with plan.instances == nullptr must reject in validate_edges.
        prepare::CallPlan no_inst{};
        no_inst.entry = fx.m_entry;
        no_inst.instances = nullptr;
        no_inst.types = {{fx.t_harness, 0, 0, false}, {dt_t, 0, 0, false}};
        SiteBuilder target(fx.m_plain_ctor, dt_t, fa.plain_box.ctor, 1, 0, 2, false);
        target.emit(Op::RetVoid);
        SiteBuilder caller(fx.m_entry, fx.t_harness, fa.harness_entry, 0, 1, 4, true);
        caller.method.checked.locals = {{Kind::Value, dt_t}};
        ir::ManagedSite addr{};
        addr.op = ManagedOp::Address;
        addr.source = 0;
        addr.count = 1;
        addr.destination = 1;
        addr.result = {Kind::ByRef, dt_t, true};
        addr.roots = {{0, {Kind::Value, dt_t}}};
        caller.emit_site(std::move(addr));
        ir::ManagedSite call{};
        call.op = ManagedOp::Call;
        call.source = 1;
        call.count = 1;
        call.destination = 0;
        call.binding.symbol = fx.m_plain_ctor;
        call.binding.owner = {Kind::Value, dt_t};
        call.binding.readonly_receiver = true;
        call.roots = {{0, {Kind::Value, dt_t}}, {1, {Kind::ByRef, dt_t, true}}};
        caller.emit_site(std::move(call));
        caller.emit(Op::ConstI32, 2, 0);
        caller.emit(Op::Ret, 2);
        no_inst.methods.push_back(std::move(caller.method));
        no_inst.methods.push_back(std::move(target.method));
        expect_failure(Error::Unsupported, [&] { (void)runtime::compile_calls(no_inst, statics); },
                       "readonly_receiver without plan.instances must reject");
    }

    // 3. Service::MathIntrinsic positive compilation/execution + tamper rejection.
    const auto math_def = scope.find_type(core, "System", "Math");
    const auto math_t = fx.table.bind_type_in(fx.table.module_type(core), math_def.token);
    Id math_sin = 0;
    {
        const auto rid = math_def.token & 0x00ffffffu;
        const auto first = core_tables.column(math_def.token, 5);
        const auto end = rid == core_tables.rows(2) ? core_tables.rows(6) + 1
                                                    : core_tables.column(math_def.token + 1, 5);
        for (auto r = first; r < end; ++r) {
            const auto tok = 0x06000000u | r;
            const auto info = core_img.method(tok);
            if (info.name == "Sin" && info.signature.size == 4 &&
                info.signature.data[0] == 0x00 && info.signature.data[1] == 0x01 &&
                info.signature.data[2] == 0x0d && info.signature.data[3] == 0x0d) {
                math_sin = fx.table.declared_method(math_t, tok);
                break;
            }
        }
    }
    check(math_sin != 0, "Expected System.Math::Sin(double)");
    {
        const auto build_math = [&](std::uint32_t count, ir::ValueType result_type,
                                    bool writes_last, bool bad_caller_def) {
            auto plan = fx.base_plan(fx.m_entry);
            SiteBuilder sb(fx.m_entry, fx.t_harness, fa.harness_entry, 0, 0, 4, true);
            sb.emit(Op::ConstF64, 0, 0);
            sb.emit(Op::ConstF64, 1, 0);
            ir::ManagedSite call{};
            call.op = ManagedOp::Call;
            call.source = 0;
            call.count = count;
            call.destination = 0;
            call.result = result_type;
            call.binding.symbol = math_sin;
            call.binding.value = result_type;
            call.binding.parameters.assign(count, {Kind::F64, f64_t});
            call.binding.service = static_cast<Id>(Service::MathIntrinsic);
            call.binding.writes_last_argument = writes_last;
            sb.emit_site(std::move(call));
            sb.emit(Op::F64ToI32, 0, 0);
            sb.emit(Op::Ret, 0);
            if (bad_caller_def) {
                sb.method.definition.token = fa.plain_box.ctor;
            }
            plan.methods.push_back(std::move(sb.method));
            return plan;
        };
        const auto prog = runtime::compile_calls(build_math(1, {Kind::F64, f64_t}, false, false), statics);
        interp::Execution exec{1000};
        runtime::CallStatus status{};
        const auto val = runtime::invoke_calls(prog, statics, nullptr, 0, exec, {}, &status, &services);
        check(val == 0, "Math::Sin(0.0) should return 0");
        expect_failure(Error::Unsupported,
                       [&] { (void)runtime::compile_calls(build_math(2, {Kind::F64, f64_t}, false, false), statics); },
                       "MathIntrinsic arity tamper must reject");
        expect_failure(Error::Unsupported,
                       [&] { (void)runtime::compile_calls(build_math(1, {Kind::F32, f32_t}, false, false), statics); },
                       "MathIntrinsic float-width tamper must reject");
        expect_failure(Error::Unsupported,
                       [&] { (void)runtime::compile_calls(build_math(1, {Kind::F64, f64_t}, true, false), statics); },
                       "MathIntrinsic writes_last_argument tamper must reject");
        expect_failure(Error::Unsupported,
                       [&] { (void)runtime::compile_calls(build_math(1, {Kind::F64, f64_t}, false, true), statics); },
                       "MathIntrinsic mismatched caller definition must reject");
    }

    // 4. Service::SkipInit positive compilation/execution + tamper matrix.
    const auto unsafe_def = scope.find_type(core, "System.Runtime.CompilerServices", "Unsafe");
    U32 skip_init_def = 0;
    {
        const auto rid = unsafe_def.token & 0x00ffffffu;
        const auto first = core_tables.column(unsafe_def.token, 5);
        const auto end = rid == core_tables.rows(2) ? core_tables.rows(6) + 1
                                                    : core_tables.column(unsafe_def.token + 1, 5);
        for (auto r = first; r < end; ++r) {
            const auto tok = 0x06000000u | r;
            if (core_img.method(tok).name == "SkipInit") {
                skip_init_def = tok;
                break;
            }
        }
    }
    check(skip_init_def != 0, "Expected Unsafe::SkipInit");
    Id skip_init_inst = 0;
    Id skip_init_elem = 0;
    for (U32 r = 1; r <= core_tables.rows(0x2b); ++r) {
        const auto spec = 0x2b000000u | r;
        const auto raw = core_tables.column(spec, 0);
        if (raw & 1u) continue;
        if ((0x06000000u | (raw >> 1)) != skip_init_def) continue;
        const auto sig = core_tables.blob(core_tables.column(spec, 1));
        if (sig.size == 3 && sig.data[0] == 0x0a && sig.data[1] == 0x01 && sig.data[2] == 0x08) {
            skip_init_inst = fx.table.bind_method(math_sin, spec);
            skip_init_elem = fx.i32_t;
            break;
        }
    }
    if (!skip_init_inst) {
        for (U32 r = 1; r <= core_tables.rows(0x2b); ++r) {
            const auto spec = 0x2b000000u | r;
            const auto raw = core_tables.column(spec, 0);
            if (raw & 1u) continue;
            if ((0x06000000u | (raw >> 1)) != skip_init_def) continue;
            const auto sig = core_tables.blob(core_tables.column(spec, 1));
            if (sig.size >= 3 && sig.data[0] == 0x0a && sig.data[1] == 0x01 &&
                sig.data[2] == 0x11) {
                skip_init_inst = fx.table.bind_method(math_sin, spec);
                skip_init_elem = fx.table.method(skip_init_inst).arguments.front();
                break;
            }
        }
    }
    check(skip_init_inst != 0 && skip_init_elem != 0, "Expected closed CoreLib Unsafe::SkipInit MethodSpec");
    {
        const bool is_i32 = skip_init_elem == fx.i32_t;
        const ir::ValueType local_vt{is_i32 ? Kind::I32 : Kind::Value, skip_init_elem};
        const auto build_skip = [&](bool writes_last, bool ro_param, bool drop_root,
                                    bool dup_root, bool wrong_root_type) {
            auto plan = fx.base_plan(fx.m_entry);
            SiteBuilder sb(fx.m_entry, fx.t_harness, fa.harness_entry, 0, 1, 4, true);
            sb.method.checked.locals = {local_vt};
            if (is_i32) {
                sb.emit(Op::ConstI32, 0, 42);
            }
            ir::ManagedSite addr{};
            addr.op = ManagedOp::Address;
            addr.source = 0;
            addr.count = 1;
            addr.destination = 1;
            addr.result = {Kind::ByRef, skip_init_elem, ro_param};
            if (!is_i32) addr.roots = {{0, local_vt}};
            sb.emit_site(std::move(addr));

            ir::ManagedSite call{};
            call.op = ManagedOp::Call;
            call.source = 1;
            call.count = 1;
            call.destination = 0;
            call.binding.symbol = skip_init_inst;
            call.binding.parameters = {{Kind::ByRef, skip_init_elem, ro_param}};
            call.binding.service = static_cast<Id>(Service::SkipInit);
            call.binding.writes_last_argument = writes_last;
            if (!is_i32) call.roots.push_back({0, local_vt});
            if (!drop_root) {
                const ir::ValueType root_vt = wrong_root_type
                    ? ir::ValueType{Kind::Ref, fx.obj_t}
                    : ir::ValueType{Kind::ByRef, skip_init_elem, ro_param};
                call.roots.push_back({1, root_vt});
                if (dup_root) {
                    call.roots.push_back({1, root_vt});
                }
            }
            sb.emit_site(std::move(call));
            if (is_i32) {
                sb.emit(Op::Ret, 0);
            } else {
                sb.emit(Op::ConstI32, 2, 0);
                sb.emit(Op::Ret, 2);
            }
            plan.methods.push_back(std::move(sb.method));
            return plan;
        };
        const auto prog = runtime::compile_calls(build_skip(true, false, false, false, false), statics);
        interp::Execution exec{1000};
        runtime::CallStatus status{};
        const auto val = runtime::invoke_calls(prog, statics, nullptr, 0, exec, {}, &status, &services);
        check(val == 0 && status.wrote_heap, "SkipInit should zero local and record write");
        expect_failure(Error::Unsupported,
                       [&] { (void)runtime::compile_calls(build_skip(false, false, false, false, false), statics); },
                       "SkipInit without writes_last_argument must reject");
        expect_failure(Error::Unsupported,
                       [&] { (void)runtime::compile_calls(build_skip(true, true, false, false, false), statics); },
                       "SkipInit on readonly_byref must reject");
        expect_failure(Error::Unsupported,
                       [&] { (void)runtime::compile_calls(build_skip(true, false, true, false, false), statics); },
                       "SkipInit missing source root must reject");
        expect_failure(Error::Unsupported,
                       [&] { (void)runtime::compile_calls(build_skip(true, false, false, false, true), statics); },
                       "SkipInit mismatched source root type must reject");
        expect_failure(Error::InternalError,
                       [&] { (void)runtime::compile_calls(build_skip(true, false, false, true, false), statics); },
                       "SkipInit duplicate source root must reject");
    }
    std::puts("Wave 4 call_driver guards OK");
}

void test_wave6_lifetime_guards(const types::BindingScope& scope, const FixtureAssembly& fa) {
    using bcl::net10::LifetimeService;
    using bcl::net10::lifetime_service_tag;
    const auto core = *scope.core_library();

    // 1. !allow_lifetime compile guards (#379 item 3c) and LifetimeService tag gates (#386).
    {
        BoundFixture fx(scope, fa);
        vm::StaticState statics;
        const auto noop_plan = [&] {
            auto plan = fx.base_plan(fx.m_entry);
            SiteBuilder sb(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 0, 2, true);
            sb.emit(Op::Ret, 0);
            plan.methods.push_back(std::move(sb.method));
            return plan;
        };

        auto lp = noop_plan();
        lp.lifetime_enabled = true;
        expect_failure(Error::Unsupported, [&] { (void)runtime::compile_calls(lp, statics); },
                       "compile_calls accepted lifetime_enabled");
        // ADR-0032 Accepted (Option C Phase C1): compile_lifetime accepts host_entry with
        // hard-coded {false, false} experiment flags, while still rejecting experiment flags
        // and synthetic LifetimeOp sites on host_entry, and requiring active FinalizerExecutor.
        lp.host_entry = true;
        {
            vm::ManagedHeap lheap(fx.table, fx.layouts);
            vm::StaticState lstat;
            ManagedServices lservices{fx.table, fx.layouts, lheap};
            const auto host_prog = runtime::compile_lifetime(lp, lstat);
            check(host_prog.needs_finalizers() && !host_prog.needs_tracing(),
                  "compile_lifetime host_entry flags mismatch");
            const runtime::HostValue arg_val{1, 19, {}};
            runtime::HostCall call{&arg_val, 1};
            interp::Execution exec{1000};
            expect_failure(Error::WrongState, [&] {
                runtime::invoke_values(host_prog, lstat, call, exec, {}, nullptr, &lservices);
            }, "invoke_values accepted lifetime host_entry without FinalizerExecutor");
            check(exec.executed == 0, "Refused lifetime host_entry executed instructions");
            FinalizerExecutor fin(lservices, lstat, {709, 16, 10000});
            runtime::invoke_values(host_prog, lstat, call, exec, {}, nullptr, &lservices);
            check(call.result.kind == 1 && call.result.bits == 19,
                  "Phase C1 lifetime host_entry returned unexpected result");
            fin.close();
        }
        {
            auto host_rk = lp;
            host_rk.resource_key_experiment = true;
            expect_failure(Error::Unsupported, [&] { (void)runtime::compile_lifetime(host_rk, statics); },
                           "compile_lifetime accepted host_entry with resource_key_experiment");
            auto host_com = lp;
            host_com.com_absent_experiment = true;
            expect_failure(Error::Unsupported, [&] { (void)runtime::compile_lifetime(host_com, statics); },
                           "compile_lifetime accepted host_entry with com_absent_experiment");
            auto host_op = fx.base_plan(fx.m_entry);
            host_op.lifetime_enabled = true;
            host_op.host_entry = true;
            SiteBuilder sb(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 0, 2, true);
            sb.emit_wait(1, {});
            sb.emit(Op::Ret, 0);
            host_op.methods.push_back(std::move(sb.method));
            expect_failure(Error::Unsupported, [&] { (void)runtime::compile_lifetime(host_op, statics); },
                           "compile_lifetime accepted synthetic LifetimeOp on host_entry");
        }
        // Phase C2 tracing_enabled compilation & runtime seam guards.
        {
            auto tp = noop_plan();
            tp.tracing_enabled = true;
            expect_failure(Error::Unsupported, [&] { (void)runtime::compile_calls(tp, statics); },
                           "compile_calls accepted tracing_enabled");
            expect_failure(Error::Unsupported, [&] { (void)runtime::compile_lifetime(tp, statics, true); },
                           "compile_lifetime accepted tracing_enabled without lifetime_enabled");
            tp.lifetime_enabled = true;
            expect_failure(Error::Unsupported, [&] { (void)runtime::compile_lifetime(tp, statics, false); },
                           "Phase C1 compile_lifetime(allow_tracing=false) accepted tracing_enabled");
            vm::ManagedHeap theap(fx.table, fx.layouts);
            vm::StaticState tstat;
            ManagedServices tservices{fx.table, fx.layouts, theap};
            const auto tprog = runtime::compile_lifetime(tp, tstat, true);
            check(tprog.needs_finalizers() && tprog.needs_tracing(),
                  "Phase C2 compile_lifetime tracing_enabled flags mismatch");
            FinalizerExecutor fin(tservices, tstat, {710, 16, 10000});
            const std::int32_t arg_in = 5;
            interp::Execution texec{1000};
            expect_failure(Error::WrongState, [&] {
                (void)runtime::invoke_calls(tprog, tstat, &arg_in, 1, texec, {}, nullptr, &tservices);
            }, "invoke_calls accepted needs_tracing() program without TracingRuntime");
            check(texec.executed == 0, "Refused tracing program executed instructions");
            fin.close();
        }
        auto exp_only = noop_plan();
        exp_only.resource_key_experiment = true;
        expect_failure(Error::Unsupported, [&] { (void)runtime::compile_calls(exp_only, statics); },
                       "compile_calls accepted resource_key_experiment");
        expect_failure(Error::Unsupported, [&] { (void)runtime::compile_lifetime(exp_only, statics); },
                       "compile_lifetime accepted experiment without lifetime_enabled");
        auto com_only = noop_plan();
        com_only.com_absent_experiment = true;
        expect_failure(Error::Unsupported, [&] { (void)runtime::compile_lifetime(com_only, statics); },
                       "compile_lifetime accepted com_absent_experiment without lifetime_enabled");

        // !allow_lifetime rejects Finalize in plan.methods, NewObject of finalizable class,
        // direct Call to Finalize, and LoadFunction of Finalize.
        {
            auto fin_method = noop_plan();
            SiteBuilder fb(fx.m_parent_fin, fx.t_parent, fa.parent.finalizer, 1, 0, 2, false);
            fb.emit(Op::RetVoid);
            fin_method.methods.push_back(std::move(fb.method));
            expect_failure(Error::Unsupported, [&] { (void)runtime::compile_calls(fin_method, statics); },
                           "compile_calls accepted Finalize method in plan.methods");
        }
        {
            auto alloc_fin = fx.base_plan(fx.m_entry);
            SiteBuilder sb(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 0, 3, true);
            sb.emit_newobj(1, fx.t_parent, fx.m_parent_ctor, {});
            sb.emit(Op::Ret, 0);
            alloc_fin.methods.push_back(std::move(sb.method));
            alloc_fin.methods.push_back(trivial_ctor(fx.m_parent_ctor, fx.t_parent, fa.parent.ctor));
            expect_failure(Error::Unsupported, [&] { (void)runtime::compile_calls(alloc_fin, statics); },
                           "compile_calls accepted finalizable NewObject");
        }
        {
            auto ldftn_fin = fx.base_plan(fx.m_entry);
            SiteBuilder sb(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 0, 3, true);
            ir::ManagedSite lf{};
            lf.op = ManagedOp::LoadFunction;
            lf.source = 1;
            lf.destination = 1;
            lf.result = {Kind::NativeInt, fx.table.primitive(0x18)};
            lf.binding.symbol = fx.m_parent_fin;
            sb.emit_site(std::move(lf));
            sb.emit(Op::Ret, 0);
            ldftn_fin.methods.push_back(std::move(sb.method));
            expect_failure(Error::Unsupported, [&] { (void)runtime::compile_calls(ldftn_fin, statics); },
                           "compile_calls accepted LoadFunction of Finalize");
        }
        // High-bit LifetimeService tags and unknown 0x8000xxxx tags rejected.
        for (const U32 bad_tag : {lifetime_service_tag(LifetimeService::DependentAlloc),
                                  lifetime_service_tag(LifetimeService::GcHandleAlloc),
                                  lifetime_service_tag(LifetimeService::GetNextFinalizableObject),
                                  lifetime_service_tag(LifetimeService::ExperimentResourceKeysTrue),
                                  lifetime_service_tag(LifetimeService::ExperimentComRefusal),
                                  0x80000004u, 0x80009999u}) {
            auto tag_plan = fx.base_plan(fx.m_entry);
            SiteBuilder sb(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 0, 2, true);
            ir::ManagedSite call{};
            call.op = ManagedOp::Call;
            call.source = 1;
            call.count = 0;
            call.destination = 0;
            call.binding.service = bad_tag;
            sb.emit_site(std::move(call));
            sb.emit(Op::Ret, 0);
            tag_plan.methods.push_back(std::move(sb.method));
            expect_failure(Error::Unsupported, [&] { (void)runtime::compile_calls(tag_plan, statics); },
                           "compile_calls accepted high-bit lifetime tag");
            expect_failure(Error::Unsupported, [&] { (void)runtime::compile_lifetime(tag_plan, statics); },
                           "compile_lifetime accepted unverified/disabled high-bit tag");
            tag_plan.lifetime_enabled = true;
            expect_failure(Error::Unsupported, [&] { (void)runtime::compile_lifetime(tag_plan, statics); },
                           "compile_lifetime accepted invalid LifetimeService site");
        }
    }

    // 2. Framework RuntimeLifetime vs PlatformEventTracing finalizers + B7 WeakReference<T> release.
    {
        BoundFixture fx(scope, fa);
        const auto hl = bcl::net10::verify_lifetime_layouts(fx.table, fx.layouts);
        check(bcl::net10::is_weak_reference_generic(fx.table, hl.weak_reference_generic),
              "Expected WeakReference<object> to match is_weak_reference_generic");

        vm::ManagedHeap heap(fx.table, fx.layouts);
        vm::StaticState statics;
        ManagedServices services{fx.table, fx.layouts, heap};

        // PlatformEventTracing finalizer (ArrayPoolEventSource -> EventSource::Finalize) rejected
        // by BOTH compile_finalizer AND FinalizerExecutor::register_finalizer.
        const auto pool_es = fx.table.bind_type_in(
            fx.table.module_type(core),
            scope.find_type(core, "System.Buffers", "ArrayPoolEventSource").token);
        const auto pool_fin = heap.finalizer_method(pool_es, true);
        check(pool_fin != 0, "Expected ArrayPoolEventSource inherited EventSource::Finalize");
        {
            const auto& fin_info = fx.table.method(pool_fin);
            prepare::CallPlan bad_fin;
            bad_fin.entry = pool_fin;
            bad_fin.instances = &fx.table;
            bad_fin.types = {{fin_info.owner, 0, 0, false}};
            SiteBuilder fb(pool_fin, fin_info.owner, fin_info.definition.token, 1, 0, 2, false);
            fb.method.definition = fin_info.definition;
            fb.emit(Op::RetVoid);
            bad_fin.methods.push_back(std::move(fb.method));
            expect_failure(Error::Unsupported, [&] { (void)runtime::compile_finalizer(bad_fin, statics); },
                           "compile_finalizer accepted PlatformEventTracing finalizer");
        }

        // RuntimeLifetime finalizer (WeakReference<object>::Finalize) accepted & B7 frees _taggedHandle!
        FinalizerExecutor executor(services, statics, {701, 16, 100000});
        const auto compile_wr_gen_fin = [&](vm::StaticState& st) {
            const auto& fin_info = fx.table.method(hl.weak_reference_generic_finalizer);
            const auto core_mod = fx.table.module_type(core);
            const auto mod_init = fx.table.initializer(core_mod);
            const auto wr_init = fx.table.initializer(hl.weak_reference_generic);
            const auto wr_def = fx.table.type(hl.weak_reference_generic).definition;
            const bool wr_bfi = (scope.image(core).tables().column(wr_def.token, 0) & 0x100000u) != 0;
            prepare::CallPlan plan;
            plan.entry = hl.weak_reference_generic_finalizer;
            plan.instances = &fx.table;
            plan.types = {{core_mod, 0, mod_init, false},
                          {hl.weak_reference_generic, core_mod, wr_init, wr_bfi}};
            SiteBuilder fb(hl.weak_reference_generic_finalizer, hl.weak_reference_generic,
                           fin_info.definition.token, 1, 0, 2, false);
            fb.method.definition = fin_info.definition;
            fb.emit(Op::RetVoid);
            plan.methods.push_back(std::move(fb.method));
            return runtime::compile_finalizer(plan, st);
        };
        executor.register_finalizer(hl.weak_reference_generic, compile_wr_gen_fin(statics));

        const auto target = heap.allocate(fx.t_plain);
        const auto wr_obj = executor.allocate_finalizable(hl.weak_reference_generic);
        const auto handle = heap.alloc_gc_handle(target, vm::GcHandleKind::Weak);
        const std::uint64_t tagged = handle | UINT64_C(1);  // trackResurrection tag bit 0
        heap.heap().write_bytes(wr_obj, hl.weak_reference_generic_offset, &tagged, sizeof(tagged));
        check(heap.lifetime_handle_count() == 1, "Expected 1 handle before WeakReference<T> finalize");

        // Drop wr_obj and target; collect & drain -> B7 natively zeroes & frees tagged & ~3!
        (void)executor.collect_idle();
        (void)executor.wait_idle(50000);
        check(heap.lifetime_handle_count() == 0,
              "B7 WeakReference<T>::Finalize leaked GCHandle slot");
        expect_failure(Error::StaleHandle, [&] { heap.free_gc_handle(handle); },
                       "B7 freed GCHandle remained live");
        executor.close();

        // Post-detach public invoke_values isolation (#397 item 2): even after
        // FinalizerExecutor closes (services.finalizers == nullptr), public HostCall
        // must refuse any ManagedHeap with has_lifetime_state() at 0 steps.
        {
            vm::StaticState host_statics;
            auto host_plan = fx.base_plan(fx.m_entry);
            host_plan.host_entry = true;
            SiteBuilder sb(fx.m_entry, fx.t_harness, fa.harness_entry, 1, 0, 2, true);
            sb.emit(Op::Ret, 0);
            host_plan.methods.push_back(std::move(sb.method));
            const auto host_prog = runtime::compile_calls(host_plan, host_statics);
            const runtime::HostValue arg_val{1, 7, {}};
            runtime::HostCall call{&arg_val, 1};
            interp::Execution exec{1000};
            expect_failure(Error::Unsupported, [&] {
                runtime::invoke_values(host_prog, host_statics, call, exec, {}, nullptr, &services);
            }, "Public invoke_values accepted lifetime-tainted heap after detach");
            check(exec.executed == 0, "Refused public invoke_values executed instructions");
        }

        // B7 negative control: forged COM-tagged bit 1 on WeakReference<T> faults domain!
        {
            vm::ManagedHeap heap2(fx.table, fx.layouts);
            vm::StaticState statics2;
            ManagedServices services2{fx.table, fx.layouts, heap2};
            FinalizerExecutor exec2(services2, statics2, {702, 16, 100000});
            exec2.register_finalizer(hl.weak_reference_generic, compile_wr_gen_fin(statics2));
            const auto wr2 = exec2.allocate_finalizable(hl.weak_reference_generic);
            const auto h2 = heap2.alloc_gc_handle({}, vm::GcHandleKind::Weak);
            const std::uint64_t com_tagged = h2 | UINT64_C(2);
            heap2.heap().write_bytes(wr2, hl.weak_reference_generic_offset, &com_tagged, sizeof(com_tagged));
            (void)exec2.collect_idle();
            expect_failure(Error::CallbackFailed, [&] { (void)exec2.wait_idle(50000); },
                           "COM-tagged WeakReference<T> handle was not rejected");
            check(exec2.fault() && exec2.fault()->code == Error::Unsupported,
                  "Expected Error::Unsupported for COM-tagged WeakReference<T>");
            exec2.close();
        }
    }
    std::puts("Wave 6 lifetime & RuntimeLifetime guards OK");
}

void test_wave7_group_c_guards(const types::BindingScope& scope, const FixtureAssembly& fa) {
    BoundFixture fx(scope, fa);
    vm::ManagedHeap heap(fx.table, fx.layouts);
    vm::StaticState statics;
    runtime::ManagedServices services{fx.table, fx.layouts, heap};
    const auto core = *scope.core_library();
    const auto& core_img = scope.image(core);
    const auto& core_tables = core_img.tables();

    const auto find_core_method = [&](types::TypeId owner, std::string_view name,
                                      std::uint32_t param_count) -> Id {
        const auto def = fx.table.type(owner).definition;
        const auto rid = def.token & 0x00ffffffu;
        const auto first = core_tables.column(def.token, 5);
        const auto end = rid == core_tables.rows(2) ? core_tables.rows(6) + 1
                                                    : core_tables.column(def.token + 1, 5);
        for (auto r = first; r < end; ++r) {
            const auto tok = 0x06000000u | r;
            const auto info = core_img.method(tok);
            if (info.name == name && info.parameter_count == param_count && !(info.flags & 0x10u)) {
                return fx.table.declared_method(owner, tok);
            }
        }
        return 0;
    };

    const auto str_t = fx.table.primitive(0x0e);
    const auto obj_get_hash = find_core_method(fx.obj_t, "GetHashCode", 0);
    const auto obj_get_type = find_core_method(fx.obj_t, "GetType", 0);
    const auto i32_get_hash = find_core_method(fx.i32_t, "GetHashCode", 0);
    check(obj_get_hash != 0 && obj_get_type != 0 && i32_get_hash != 0,
          "Expected Object::GetHashCode, Object::GetType, and Int32::GetHashCode");

    const auto build_val_constrained = [&](bool mutate_this, bool use_non_virtual,
                                           bool drop_instances, bool drop_dispatch) {
        auto plan = fx.base_plan(fx.m_entry);
        const auto call_sym = use_non_virtual ? obj_get_type : obj_get_hash;
        const auto ret_vt = use_non_virtual
            ? ir::ValueType{Kind::Ref, fx.table.core_type("Type")}
            : ir::ValueType{Kind::I32, fx.i32_t};

        SiteBuilder entry(fx.m_entry, fx.t_harness, fa.harness_entry, 0, 1, 4, true);
        entry.method.checked.locals = {{Kind::I32, fx.i32_t}};
        entry.emit(Op::ConstI32, 0, 42);
        ir::ManagedSite addr{};
        addr.op = ManagedOp::Address;
        addr.source = 0;
        addr.count = 1;
        addr.destination = 1;
        addr.result = {Kind::ByRef, fx.i32_t};
        entry.emit_site(std::move(addr));

        ir::ManagedSite cv{};
        cv.op = ManagedOp::CallVirt;
        cv.source = 1;
        cv.count = 1;
        cv.destination = 1;
        cv.result = ret_vt;
        cv.binding.symbol = call_sym;
        cv.binding.owner = {Kind::Ref, fx.obj_t};
        cv.binding.value = ret_vt;
        cv.binding.constrained_type = fx.i32_t;
        cv.binding.readonly_receiver = true;
        cv.roots = {{1, {Kind::ByRef, fx.i32_t}}};
        entry.emit_site(std::move(cv));
        if (use_non_virtual) {
            entry.emit(Op::ConstI32, 2, 0);
            entry.emit(Op::Ret, 2);
        } else {
            entry.emit(Op::Ret, 1);
        }

        const auto target_id = use_non_virtual ? obj_get_type : i32_get_hash;
        const auto& target_info = fx.table.method(target_id);
        const auto core_mod = fx.table.module_type(core);
        const auto mod_init = fx.table.initializer(core_mod);
        const auto owner_init = fx.table.initializer(target_info.owner);
        const auto owner_def = fx.table.type(target_info.owner).definition.token;
        const bool owner_bfi = (core_tables.column(owner_def, 0) & 0x00100000u) != 0;
        plan.types.push_back({core_mod, 0, mod_init, false});
        plan.types.push_back({target_info.owner, core_mod, owner_init, owner_bfi});
        SiteBuilder callee(target_id, target_info.owner, target_info.definition.token,
                           1, 0, 3, true);
        callee.method.definition = target_info.definition;
        if (use_non_virtual) {
            callee.emit_null(1, ret_vt.type, {{0, {Kind::ByRef, fx.i32_t}}});
            ir::ManagedSite ret_site{};
            ret_site.op = ManagedOp::Return;
            ret_site.source = 1;
            ret_site.count = 1;
            ret_site.roots = {{0, {Kind::ByRef, fx.i32_t}}, {1, ret_vt}};
            callee.emit_site(std::move(ret_site));
        } else if (mutate_this) {
            callee.emit(Op::ConstI32, 1, 99);
            ir::ManagedSite st{};
            st.op = ManagedOp::StoreIndirect;
            st.source = 0;
            st.count = 2;
            st.binding.value = {Kind::I32, fx.i32_t};
            st.roots = {{0, {Kind::ByRef, fx.i32_t}}};
            callee.emit_site(std::move(st));
            callee.emit(Op::Ret, 1);
        } else {
            ir::ManagedSite ld{};
            ld.op = ManagedOp::LoadIndirect;
            ld.source = 0;
            ld.count = 1;
            ld.destination = 0;
            ld.result = {Kind::I32, fx.i32_t};
            ld.binding.value = {Kind::I32, fx.i32_t};
            ld.roots = {{0, {Kind::ByRef, fx.i32_t}}};
            callee.emit_site(std::move(ld));
            callee.emit(Op::Ret, 0);
        }

        if (!drop_dispatch && !use_non_virtual) {
            prepare::DispatchClosure closure;
            (void)closure.observe(fx.table, fx.m_entry, entry.method.checked, plan.dispatch);
            closure.finish(plan.dispatch);
        }
        plan.methods.push_back(std::move(entry.method));
        plan.methods.push_back(std::move(callee.method));
        if (drop_instances) {
            plan.instances = nullptr;
        }
        return plan;
    };

    // 1. Positive Shape 2 (BorrowValue) runs cleanly and returns 42.
    {
        const auto prog = runtime::compile_calls(
            build_val_constrained(false, false, false, false), statics);
        interp::Execution exec{1000};
        const auto val = runtime::invoke_calls(prog, statics, nullptr, 0, exec, {}, nullptr, &services);
        check(val == 42, "Shape 2 constrained readonly_receiver BorrowValue should return 42");
    }

    // 2. Runtime defense-in-depth: even if caller passed a writable ByRef, BorrowValue with
    //    readonly_receiver=true narrows it to .read_only(), aborting a forged mutating callee!
    {
        const auto prog = runtime::compile_calls(
            build_val_constrained(true, false, false, false), statics);
        interp::Execution exec{1000};
        expect_failure(Error::Unsupported, [&] {
            (void)runtime::invoke_calls(prog, statics, nullptr, 0, exec, {}, nullptr, &services);
        }, "Mutating forged BorrowValue callee must fail under defensive .read_only()");
    }

    // 3. Compile-time Shape 2 guards: non-virtual slot, missing instances, and empty dispatch reject.
    expect_failure(Error::Unsupported, [&] {
        (void)runtime::compile_calls(build_val_constrained(false, true, false, true), statics);
    }, "Non-virtual constrained readonly_receiver must reject");
    expect_failure(Error::Unsupported, [&] {
        (void)runtime::compile_calls(build_val_constrained(false, false, true, false), statics);
    }, "Constrained readonly_receiver without plan.instances must reject");
    expect_failure(Error::Unsupported, [&] {
        (void)runtime::compile_calls(build_val_constrained(false, false, false, true), statics);
    }, "Constrained readonly_receiver with 0 dispatch targets must reject");

    // 4. Reference-constrained readonly_receiver with 0 dispatch targets must reject.
    {
        auto plan = fx.base_plan(fx.m_entry);
        SiteBuilder entry(fx.m_entry, fx.t_harness, fa.harness_entry, 0, 1, 4, true);
        entry.method.checked.locals = {{Kind::Ref, str_t}};
        entry.emit_null(0, str_t, {{0, {Kind::Ref, str_t}}});
        ir::ManagedSite addr{};
        addr.op = ManagedOp::Address;
        addr.source = 0;
        addr.count = 1;
        addr.destination = 1;
        addr.result = {Kind::ByRef, str_t};
        addr.roots = {{0, {Kind::Ref, str_t}}};
        entry.emit_site(std::move(addr));
        ir::ManagedSite cv{};
        cv.op = ManagedOp::CallVirt;
        cv.source = 1;
        cv.count = 1;
        cv.destination = 1;
        cv.result = {Kind::I32, fx.i32_t};
        cv.binding.symbol = obj_get_hash;
        cv.binding.owner = {Kind::Ref, fx.obj_t};
        cv.binding.value = {Kind::I32, fx.i32_t};
        cv.binding.constrained_type = str_t;
        cv.binding.readonly_receiver = true;
        cv.roots = {{0, {Kind::Ref, str_t}}, {1, {Kind::ByRef, str_t}}};
        entry.emit_site(std::move(cv));
        entry.emit(Op::Ret, 1);
        plan.methods.push_back(std::move(entry.method));
        expect_failure(Error::Unsupported, [&] { (void)runtime::compile_calls(plan, statics); },
                       "Ref-constrained readonly_receiver with 0 dispatch targets must reject");
    }
    std::puts("Wave 7 Group C call_driver guards OK");
}

void run_all(const std::filesystem::path& framework) {
    using loader::FrameworkInput;
    const FrameworkInput core(Input(framework / "System.Private.CoreLib.dll").bytes(), "win-x64");
    const FrameworkInput runtime_fx(Input(framework / "System.Runtime.dll").bytes(), "win-x64");
    const FrameworkInput collections(Input(framework / "System.Collections.dll").bytes(), "win-x64");
    const FixtureAssembly fa(runtime_fx);
    const metadata::CliImage fixture_img(fa.bytes());
    const types::BindingScope scope({&fixture_img, &core.image(), &runtime_fx.image(), &collections.image()},
                                    {&core, &runtime_fx, &collections});
    test_default_refusals(scope, fa);
    test_wait_cases_matrix(scope, fa);
    test_constructor_throw_and_cctor_failure(scope, fa);
    test_clone_independent_registration(scope, fa);
    test_suppress_reregister_and_resurrection(scope, fa);
    test_tls_monitor_and_waiter_roots(scope, fa);
    test_budget_and_unhandled_exception(scope, fa);
    test_shutdown_draining(scope, fa);
    test_wave4_driver_guards(scope, fa);
    test_wave6_lifetime_guards(scope, fa);
    test_wave7_group_c_guards(scope, fa);
}

}  // namespace finalizer_suite
}  // namespace

int main(int argc, char** argv) {
    check(argc == 3 || argc == 4, "usage: managed_driver_test KernelCases.dll framework [SpanReturns.dll]");
    try {
        test(argv[1], argv[2]);
        finalizer_suite::run_all(argv[2]);
        if (argc == 4) {
            span_returns(argv[3], argv[2]);
        }
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "failure %s, token %08X IL %u steps %llu\n",
                     failure.reason, failure.token, failure.il_offset,
                     static_cast<unsigned long long>(failure.steps));
        return 1;
    }
    std::puts("Managed driver OK");
}
