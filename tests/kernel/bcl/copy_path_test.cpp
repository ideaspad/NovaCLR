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

// These are the real tokens and IL offsets from the win-x64 10.0.14
// implementation. The public array entry must reach either the pinned
// memmove wrapper or two distinct poll-separated barrier batches.
void check_trace(const runtime::CallProgram& program, const Trace& trace, bool references) {
    unsigned copies = 0, lengths = 0, payloads = 0, barriers = 0, probes = 0, moves = 0;
    unsigned memmoves = 0, batches = 0;
    for (std::size_t i = 0; i < trace.count; ++i) {
        const auto& event = trace.events[i];
        const auto& method = program.method(event.method);
        if (method.image != 1) {
            continue;
        }
        if (!event.pc) {
            copies += method.token == 0x0600027e;
            lengths += method.token == 0x06000269;
            memmoves += method.token == 0x06001eab;
            batches += method.token == 0x0600036d;
        }
        const auto& code = method.code;
        check(code.il_offsets.at(event.pc) == event.offset, "trace location mismatch");
        const auto ins = interp::decode(code, event.pc);
        if (ins.op != ir::Op::Managed) {
            continue;
        }
        const auto service = static_cast<Service>(code.sites.at(ins.y).binding.service);
        if (service == Service::ArrayPayload) {
            check(method.token == 0x0600027e && event.offset == (payloads ? 0x54u : 0x48u),
                  "unexpected array payload");
            ++payloads;
        } else if (service == Service::MoveBytes) {
            check(method.token == 0x06000369 && event.offset == 0x0b, "missing pinned move wrapper");
            ++moves;
        } else if (service == Service::MoveReferences) {
            check(method.token == 0x0600036d && event.offset == (barriers ? 0x8bu : 0x26u) &&
                  barriers == probes, "unexpected reference batch");
            ++barriers;
        } else if (service == Service::PollGc) {
            check(method.token == 0x0600036d && event.offset == (probes ? 0x90u : 0x2bu) &&
                  barriers == probes + 1, "missing GC poll after barrier");
            ++probes;
        }
    }
    check(copies == 1 && lengths == 2 && payloads == 2, "missing original array operations");
    check(memmoves == (references ? 0u : 1u) && moves == memmoves && batches == (references ? 1u : 0u) &&
          barriers == (references ? 2u : 0u) && probes == barriers, "unexpected movement path");
}

void check_consumers(const types::InstantiationTable& table, const prepare::CallPlan& plan) {
    const auto denied = [&](Id caller, const ir::ManagedSite& site) {
        try {
            bcl::net10::validate_restricted_site(table, caller, site);
        } catch (const Failure& failure) {
            check(failure.code == Error::Unsupported, failure.reason);
            return;
        }
        throw std::runtime_error("unverified move consumer accepted");
    };
    unsigned sites = 0;
    for (const auto& method : plan.methods) {
        for (const auto& site : method.checked.sites) {
            const auto op = static_cast<Service>(site.binding.service);
            if (op != Service::MoveBytes && op != Service::MoveReferences && op != Service::PollGc) continue;
            ++sites;
            bcl::net10::validate_restricted_site(table, method.id, site);
            denied(plan.entry, site);
            auto bad = site;
            ++bad.il_offset;
            denied(method.id, bad);
            bad = site;
            bad.binding.service = static_cast<Id>(op == Service::MoveBytes
                ? Service::MoveReferences : Service::MoveBytes);
            denied(method.id, bad);
            bad = site;
            bad.binding.writes_last_argument = true;
            denied(method.id, bad);
            if (op != Service::PollGc) {
                bad = site;
                bad.binding.parameters[0].readonly_byref = true;
                denied(method.id, bad);
                bad = site;
                bad.binding.parameters[1].type = bad.binding.parameters[2].type;
                denied(method.id, bad);
            }
        }
    }
    check(sites != 0, "missing transfer service sites");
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
    for (const bool refs : {false, true}) {
        const auto name = refs ? "CopyReference" : "CopyData";
        const auto token = cases.resolve_i32("Unrelated.Transfer", name, "i32(i32)");
        const auto plan = prepare::plan_managed(table, table.entry({0, token}));
        check_consumers(table, plan);
        const auto program = runtime::compile_calls(plan, statics);
        for (const auto arg : {37, -5}) {
            Trace trace;
            interp::Execution execution{trace.events.size()};
            execution.user = &trace;
            execution.method_trace = Trace::observe;
            services.collect_at_stops = arg < 0;
            runtime::CallStatus report;
            const auto result = runtime::invoke_calls(program, statics, &arg, 1, execution, {}, &report, &services);
            check(result == arg + (refs ? 7 : 14), "unexpected transfer result");
            check(!report.faulted && report.wrote_heap && execution.executed == trace.count, "missing events");
            check((report.stress_collections != 0) == services.collect_at_stops, "stress GC setting");
            check(report.gc_polls == (refs ? 2u : 0u) && report.collection_calls == (refs ? 1u : 0u),
                  "wrong count for GC polls or full collections");
            check_trace(program, trace, refs);
            std::printf("%s(%d) = %d, %zu traced instructions, %llu stress collections\n", name, arg,
                        result, trace.count, static_cast<unsigned long long>(report.stress_collections));
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "usage: copy_path_test Transfer.dll framework");
        run(argv[1], argv[2]);
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s (token %08x IL %04x)\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "%s\n", failure.what());
    }
    return 1;
}
