#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "runtime/host_values.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using U32 = std::uint32_t;
using U64 = std::uint64_t;

void check(bool valid, const char* why) {
    if (!valid) throw std::runtime_error(why);
}

struct Source {
    explicit Source(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::ate | std::ios::binary);
        const auto size = file.tellg();
        check(size > 0 && size <= UINT32_MAX, "invalid input");
        data.resize(static_cast<std::size_t>(size));
        file.seekg(0);
        file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
        check(file.good(), "incomplete input");
    }
    Bytes view() const { return {data.data(), static_cast<U32>(data.size())}; }
    std::vector<std::uint8_t> data;
};

struct Trace {
    struct Step {
        U32 method, pc, offset;
        U64 filters, cleanups, handlers, collections;
    };
    const runtime::CallStatus* status;
    Step entries[512]{};
    U32 count = 0;

    static void capture(void* user, U32 method, U32 pc, U32 offset) noexcept {
        auto& trace = *static_cast<Trace*>(user);
        const auto& s = *trace.status;
        if (trace.count < std::size(trace.entries)) {
            trace.entries[trace.count] = {method, pc, offset, s.filters, s.cleanups, s.handlers,
                                          s.stress_collections};
        }
        ++trace.count;
    }
};

constexpr U64 seed = 19;

// Recreate a cold invocation for each cut. Re-entry after a charged effect
// must reproduce the original failure without entering managed code again.
void limits(const prepare::CallPlan& plan, types::InstantiationTable& table, types::LayoutTable& layouts,
            const runtime::HostCall& original, const Trace& full, bool stress) {
    check(full.count && full.count < std::size(full.entries), "trace capacity");
    for (U32 cut = 1; cut <= full.count; ++cut) {
        vm::ManagedHeap heap(table, layouts, 256u * 1024, 256);
        vm::StaticState state;
        runtime::ManagedServices services{table, layouts, heap, stress};
        const auto program = runtime::compile_calls(plan, state);
        runtime::HostCall call{original.args, 1};
        runtime::CallStatus status{};
        interp::Execution execution{cut, seed};
        Trace trace{&status};
        execution.method_trace = Trace::capture;
        execution.user = &trace;
        try {
            runtime::invoke_values(program, state, call, execution, {}, &status, &services);
            check(cut == full.count && !original.exception.address && !call.exception.address &&
                  call.result.kind == 1 && call.result.bits == original.result.bits, "prefix returned early");
        } catch (const Failure& error) {
            if (cut == full.count) {
                check(original.exception.address && error.code == Error::ManagedException && !call.result.kind &&
                      call.exception.address && heap.type_id(call.exception) == table.core_type("NullReferenceException"),
                      "missing exact-budget exception");
            } else {
                const auto& stop = full.entries[cut];
                const auto& method = program.method(stop.method);
                check(error.code == Error::LimitExceeded && error.steps == cut + seed && error.token == method.token &&
                      error.image_index == method.image && error.il_offset == stop.offset &&
                      execution.method == stop.method && !call.result.kind && !call.exception.address,
                      "interrupt location or partial output");
                check(status.filters == stop.filters && status.cleanups == stop.cleanups &&
                      status.handlers == stop.handlers, "interruption ran managed EH");
                check(status.faulted == (status.wrote_statics || status.wrote_heap || status.managed_sites ||
                      status.started_initializer), "wrong effect status");
                if (status.faulted) {
                    interp::Execution retry{8192};
                    try {
                        runtime::invoke_values(program, state, call, retry, {}, nullptr, &services);
                        check(false, "replayed after effects");
                    } catch (const Failure& frozen) {
                        check(!retry.executed && !call.result.kind && !call.exception.address &&
                              frozen.code == error.code && frozen.steps == error.steps &&
                              frozen.image_index == error.image_index && frozen.token == error.token &&
                              frozen.il_offset == error.il_offset, "lost failure after effects");
                    }
                }
            }
        }
        check(execution.executed == seed + cut && !execution.remaining && trace.count == cut, "charge mismatch");
        for (U32 i = 0; i < cut; ++i) {
            const auto& x = full.entries[i];
            const auto& y = trace.entries[i];
            check(x.method == y.method && x.pc == y.pc && x.offset == y.offset &&
                  x.filters == y.filters && x.handlers == y.handlers && x.cleanups == y.cleanups &&
                  x.collections == y.collections, "changed execution prefix");
        }
    }
}

void run(const types::BindingScope& scope, U32 image, bool stress) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, stress};
    const auto& client = scope.image(image);

    const auto invoke = [&](std::string_view name, int input, bool has_input, bool scenario) {
        const auto token = client.resolve_i32("NullableLocation.Cases", name, has_input ? "i32(i32)" : "i32()");
        const auto plan = prepare::plan_host(table, table.entry({image, token}), {});
        const auto program = runtime::compile_calls(plan, state);
        const runtime::HostValue argument{1, static_cast<U32>(input), {}};
        runtime::HostCall call{has_input ? &argument : nullptr, has_input ? 1u : 0u};
        runtime::CallStatus status{};
        interp::Execution execution{8192, seed};
        Trace trace{&status};
        execution.method_trace = Trace::capture;
        execution.user = &trace;
        const bool escapes = name == "Escape" && !input;
        try {
            runtime::invoke_values(program, state, call, execution, {}, &status, &services);
            check(!escapes && !call.exception.address && call.result.kind == 1, "incorrect normal return");
        } catch (const Failure& error) {
            if (!escapes || error.code != Error::ManagedException) throw;
            check(!call.result.kind && call.exception.address &&
                  heap.type_id(call.exception) == table.core_type("NullReferenceException"),
                  "missing typed NullReferenceException");
            check(error.image_index == image && client.method(error.token).name == "StoreNumber" &&
                  error.steps == execution.executed, "incorrect fault origin");
            const auto body = client.body(error.token);
            check(error.il_offset < body.il.size && body.il.data[error.il_offset] == 0x54, "expected stind.i4");
            std::fprintf(stderr, "origin,%u,%u,%llu\n", error.token, error.il_offset, execution.executed - seed);
        }

        check(!status.faulted && trace.count && trace.count == execution.executed - seed &&
              execution.executed + execution.remaining == 8192 + seed &&
              (status.stress_collections != 0) == (stress && status.managed_sites != 0), "trace/GC mismatch");
        const bool caught = scenario && !input && !escapes;
        check(status.filters == (caught ? 1u : 0u) && status.handlers == (caught ? 1u : 0u) &&
              status.cleanups == (scenario ? 2u : 0u), "wrong EH sequence");
        std::printf("%.*s,", static_cast<int>(name.size()), name.data());
        if (has_input) std::printf("%d,", input);
        else std::printf("-,");
        if (escapes) std::puts("NullReferenceException");
        else std::printf("%d\n", static_cast<int>(call.result.bits));
        if (scenario) {
            check(status.wrote_statics && status.wrote_heap, "missing prior writes");
            std::fprintf(stderr, "run,%.*s,%d,%u,%llu,%llu,%llu,%llu\n",
                         static_cast<int>(name.size()), name.data(), input, trace.count,
                         status.filters, status.cleanups, status.handlers, status.stress_collections);
            if (image == 0 && !input) limits(plan, table, layouts, call, trace, stress);
        }
    };
    for (const auto name : {"IntRead", "IntWrite", "ObjectRead", "ObjectWrite", "Escape"}) {
        for (const auto path : {0, 1, 2}) {
            invoke(name, path, true, true);
            for (const auto read : {"Order", "Code", "Write", "Filter", "Cleanup",
                                    "NumberValue", "ObjectValue", "Identity"}) {
                invoke(read, 0, false, false);
            }
            invoke("FollowUp", 11, true, false);
        }
    }
}
}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 5, "expected DLL, framework directory, order and collection mode");
        const std::filesystem::path dir(argv[2]);
        const Source dll(argv[1]), a(dir / "System.Private.CoreLib.dll"), b(dir / "System.Runtime.dll");
        const Source c(dir / "System.Collections.dll");
        const metadata::CliImage image(dll.view());
        const loader::FrameworkInput core(a.view(), "win-x64"), runtime(b.view(), "win-x64"),
            collections(c.view(), "win-x64");
        const bool stress = std::string_view(argv[4]) == "stress";
        if (std::string_view(argv[3]) == "reverse") {
            const types::BindingScope scope({&collections.image(), &runtime.image(), &core.image(), &image},
                                             {&collections, &runtime, &core});
            run(scope, 3, stress);
        } else {
            const types::BindingScope scope({&image, &core.image(), &runtime.image(), &collections.image()},
                                             {&core, &runtime, &collections});
            run(scope, 0, stress);
        }
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%s token=%08X IL=%u\n", error.reason, error.token, error.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
