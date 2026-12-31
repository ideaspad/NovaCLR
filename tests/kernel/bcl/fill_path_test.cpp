#include "bcl/net10/service_catalog.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using bcl::net10::Service;
using Id = std::uint32_t;

void check(bool condition, const char* detail) {
    if (!condition) {
        throw std::runtime_error(detail);
    }
}

struct File {
    std::vector<std::uint8_t> contents;
    explicit File(const std::filesystem::path& path) {
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        const auto size = static_cast<std::streamoff>(input.tellg());
        check(size > 0 && size <= UINT32_MAX, "fixture size");
        contents.resize(static_cast<std::size_t>(size));
        input.seekg(0);
        input.read(reinterpret_cast<char*>(contents.data()), size);
        check(input.good(), "fixture read");
    }
    Bytes bytes() const { return {contents.data(), static_cast<Id>(contents.size())}; }
};

struct Event {
    Id method, pc, offset;
};

struct Trace {
    std::array<Event, 4096> events{};
    std::size_t count = 0;

    static void observe(void* context, Id method, Id pc, Id offset) noexcept {
        auto& trace = *static_cast<Trace*>(context);
        if (trace.count < trace.events.size()) {
            trace.events[trace.count++] = {method, pc, offset};
        }
    }
};

// The pinned 10.0.14 win-x64 CoreLib tokens and offsets come from ILSpy.
// Require actual entry into the managed bodies, plus the two stobj sites
// on the length-two scalar path. Only the terminal services can be native.
void check_path(const runtime::CallProgram& program, const Trace& trace, Id core) {
    unsigned hits = 0;
    for (std::size_t i = 0; i < trace.count; ++i) {
        const auto& event = trace.events[i];
        const auto& method = program.method(event.method);
        if (method.image != core) {
            continue;
        }
        const auto& code = method.code;
        check(code.il_offsets.at(event.pc) == event.offset, "trace location mismatch");
        const auto ins = interp::decode(code, event.pc);
        if (ins.op != ir::Op::Managed) {
            continue;
        }
        const auto& site = code.sites.at(ins.y);
        const auto service = static_cast<Service>(site.binding.service);
        const auto token = method.token;
        if (token == 0x060002bf && event.offset == 0x61 && service == Service::ArrayData) {
            hits |= 1;
        }
        if (token == 0x060002bf && event.offset == 0x68 && service == Service::AddNativeInt) {
            hits |= 2;
        }
        if (token == 0x06001e85 && event.offset == 0x0e && service == Service::Managed) {
            hits |= 4;
        }
        if (token == 0x06001ebc && site.op == ir::ManagedOp::StoreIndirect) {
            check(event.offset == 0x330 || event.offset == 0x340, "unexpected scalar store");
            const auto flag = event.offset == 0x330 ? 8u : 16u;
            check(!(hits & flag), "replayed scalar store");
            hits |= flag;
        }
    }
    check(hits == 31, "missing original Fill control flow or required primitive");
}

void run(const std::filesystem::path& path, const std::filesystem::path& fx) {
    const metadata::CliImage cases(File(path).bytes());
    const loader::FrameworkInput core(File(fx / "System.Private.CoreLib.dll").bytes(), "win-x64");
    const loader::FrameworkInput runtime(File(fx / "System.Runtime.dll").bytes(), "win-x64");
    const loader::FrameworkInput collections(File(fx / "System.Collections.dll").bytes(), "win-x64");
    const types::BindingScope scope({&cases, &core.image(), &runtime.image(), &collections.image()},
                                    {&core, &runtime, &collections});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap};
    const auto token = cases.resolve_i32("Nova.Tests.KernelCases", "Fill", "i32(i32)");
    const auto plan = prepare::plan_managed(table, table.entry({0, token}));
    const auto program = runtime::compile_calls(plan, statics);
    for (const auto arg : {41, -9, INT32_MAX}) {
        Trace trace;
        interp::Execution execution{trace.events.size()};
        execution.user = &trace;
        execution.method_trace = Trace::observe;
        services.collect_at_stops = arg != 41;
        runtime::CallStatus report;
        const auto result = runtime::invoke_calls(program, statics, &arg, 1, execution, {}, &report, &services);
        check(result == (arg == INT32_MAX ? INT32_MIN : arg + 1), "wrong Fill result");
        check(!report.faulted && report.wrote_heap && execution.executed == trace.count, "missing events");
        check((report.stress_collections != 0) == services.collect_at_stops, "stress GC setting");
        check_path(program, trace, 1);
        std::printf("Fill(%d) = %d, %zu traced instructions, %llu stress collections\n", arg, result,
                    trace.count, static_cast<unsigned long long>(report.stress_collections));
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "usage: fill_path_test KernelCases.dll framework");
        run(argv[1], argv[2]);
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s (token %08x IL %04x)\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "%s\n", failure.what());
    }
    return 1;
}
