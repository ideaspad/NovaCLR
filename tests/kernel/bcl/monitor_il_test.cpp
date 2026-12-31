#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "runtime/cooperative_driver.h"
#include "bcl/net10/service_catalog.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <chrono>
#include <cstdio>
#include <future>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace {
using namespace novaclr;
using Id = std::uint32_t;
using Buffer = std::vector<std::uint8_t>;

#define CHECK(check) do { if (!(check)) throw __LINE__; } while (false)

Buffer read(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    CHECK(stream.good());
    return Buffer(std::istreambuf_iterator<char>(stream), {});
}

Bytes view(const Buffer& bytes) {
    CHECK(bytes.size() < UINT32_MAX);
    return {bytes.data(), static_cast<Id>(bytes.size())};
}

// The authenticated win-x64 10.0.14 wrappers and their internal call sites.
struct Calls {
    Id enter = 0, taken = 0, exit = 0, null_check = 0;
    Id enters = 0, taken_enters = 0, exits = 0, checks = 0;
};

void trace(void* data, Id method, Id, Id il) noexcept {
    auto& calls = *static_cast<Calls*>(data);
    if (method == calls.enter && il == 8) ++calls.enters;
    if (method == calls.taken && il == 17) ++calls.taken_enters;
    if (method == calls.exit && il == 8) ++calls.exits;
    if (method == calls.null_check && il == 0) ++calls.checks;
}

// Select an actual executed operation on this build. The request stops
// before the collection inside both locks, without any fixed IL offset.
struct Cut {
    const runtime::CallProgram& program;
    std::uint64_t steps = 0;
    std::uint64_t budget = 0;

    static void inspect(void* context, Id method, Id, Id il) noexcept {
        auto& cut = *static_cast<Cut*>(context);
        ++cut.steps;
        if (cut.budget) return;
        for (const auto& site : cut.program.method(method).code.sites) {
            if (site.il_offset == il && site.binding.service ==
                    static_cast<Id>(bcl::net10::Service::Collect)) {
                cut.budget = cut.steps - 1;
                return;
            }
        }
    }
};

void shutdown(const metadata::CliImage& user, const types::BindingScope& scope, bool interrupt) {
    using namespace threading;
    using namespace std::chrono_literals;
    using Clock = std::chrono::steady_clock;
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto id = user.resolve_i32("Nova.Tests.MonitorCases", interrupt ? "Nested" : "Keep", "i32(i32)");
    const auto plan = prepare::plan_managed(table, table.entry({0, id}));
    const auto program = runtime::compile_calls(plan, state);
    runtime::CooperativeDriver driver(7, 1, state, &services);
    std::uint64_t budget = 100000;
    if (interrupt) {
        Cut cut{program};
        interp::Execution sample{budget};
        sample.user = &cut;
        sample.method_trace = Cut::inspect;
        const std::int32_t argument = 10000;
        CHECK(runtime::invoke_calls(program, state, &argument, 1, sample, {}, nullptr, &services) == 10001);
        CHECK(cut.budget && cut.steps == sample.executed);
        heap.monitors().visit_roots([](gc::ObjectRef) { CHECK(false); });
        budget = cut.budget;
    }
    const auto ticket = driver.submit(19, program, budget);
    auto& queue = driver.completions();
    {
        auto producer = queue.enter(ticket);
        CHECK(producer && producer.complete(10000));
    }
    runtime::Delivery out;
    const auto later = Clock::time_point::max();
    CHECK(driver.advance(later, out) == PumpResult::Work && out.action == CompletionAction::Resume);
    CHECK(out.status.wrote_heap && out.status.faulted == interrupt);
    if (interrupt) {
        CHECK(!out.result && out.failure && out.failure->code == Error::LimitExceeded);
        CHECK(out.steps == budget && !out.status.collection_calls && !out.status.cleanups && !out.status.handlers);
    } else {
        CHECK(out.result == 10000 && !out.failure);
    }
    gc::ObjectRef retained{};
    heap.monitors().visit_roots([&](gc::ObjectRef obj) {
        CHECK(!retained.address);
        retained = obj;
    });
    CHECK(retained.address && heap.heap().alive(retained));
    if (!interrupt) {
        gc::CollectionStats stats;
        CHECK(driver.collect_for(5s, stats));
        CHECK(stats.objects_marked == 1 && heap.heap().alive(retained));
    }
    const auto wrong_thread = [&] {
        try {
            driver.request_close();
            return false;
        } catch (const Failure& failure) {
            return failure.code == Error::WrongState;
        }
    };
    CHECK(std::async(std::launch::async, wrong_thread).get());
    driver.request_close();
    CompletionReport report{};
    CHECK(driver.advance(later, out, &report, sizeof(report)) == PumpResult::Pending);
    CHECK(queue.confirm_stopped(ticket));
    CHECK(driver.advance(later, out) == PumpResult::Work && out.action == CompletionAction::Release);
    CHECK(driver.advance(later, out, &report, sizeof(report) - 1) == PumpResult::NeedSpace);
    CHECK(driver.advance(Clock::time_point::min(), out, &report, sizeof(report)) == PumpResult::TimedOut);
    // Neither quota interruption nor producer release tears down a live root.
    bool found = false;
    heap.monitors().visit_roots([&](gc::ObjectRef obj) { found |= obj == retained; });
    CHECK(found);
    if (!interrupt) {
        // A scan already in progress can still use the monitor table.
        // Closing must remain pending until the scanner has returned.
        struct Scan {
            std::promise<void> entered;
            std::promise<void> resume;
            const vm::MonitorState& monitors;
            gc::ObjectRef root;
        } scan{{}, {}, heap.monitors(), retained};
        auto entered = scan.entered.get_future();
        auto worker = std::async(std::launch::async, [&] {
            return driver.pause_for(10s, [](const runtime::SuspendedCall&, const RootBatch*,
                                            std::size_t, void* context) {
                auto& active = *static_cast<Scan*>(context);
                active.entered.set_value();
                CHECK(active.resume.get_future().wait_for(10s) == std::future_status::ready);
                bool alive = false;
                active.monitors.visit_roots([&](gc::ObjectRef obj) { alive |= obj == active.root; });
                CHECK(alive);
            }, &scan);
        });
        CHECK(entered.wait_for(10s) == std::future_status::ready);
        const auto pending = driver.advance(later, out, &report, sizeof(report));
        scan.resume.set_value();
        CHECK(worker.get() && pending == PumpResult::Pending);
    }
    CHECK(driver.advance(later, out, &report, sizeof(report)) == PumpResult::Closed);
    CHECK(report.faulted == interrupt);
    if (interrupt) {
        CHECK(report.request == 19 && report.error == Error::LimitExceeded);
    }
    heap.monitors().visit_roots([](gc::ObjectRef) { CHECK(false); });
    const auto final = heap.heap().collect(nullptr, 0);
    CHECK(final.objects_freed && !heap.heap().alive(retained));
    std::printf("Monitor shutdown interrupt=%d, last root retired after producer and report\n",
                interrupt ? 1 : 0);
}

void run(const metadata::CliImage& user, const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto invoke = [&](const char* name, std::int32_t arg, std::int32_t expected,
                            Id enters, Id taken, Id exits) {
        const auto entry = table.entry({0, user.resolve_i32("Nova.Tests.MonitorCases", name, "i32(i32)")});
        const auto plan = prepare::plan_managed(table, entry);
        Calls calls;
        for (const auto& method : plan.methods) {
            if (method.definition.image != 1) continue;
            switch (method.definition.token) {
            case 0x06003e2e: calls.enter = method.id; break;
            case 0x06003e36: calls.taken = method.id; break;
            case 0x06003e3b: calls.exit = method.id; break;
            case 0x06000c99: calls.null_check = method.id; break;
            }
        }
        const auto program = runtime::compile_calls(plan, state);
        runtime::CallStatus status{};
        interp::Execution execution{100000};
        execution.user = &calls;
        execution.method_trace = trace;
        const auto result = runtime::invoke_calls(program, state, &arg, 1, execution, {}, &status, &services);
        std::printf("%s(%d) = %d, Enter %u, Enter(ref) %u, Exit %u, ThrowIfNull %u\n",
                    name, arg, result, calls.enters, calls.taken_enters, calls.exits, calls.checks);
        CHECK(result == expected && status.stress_collections);
        CHECK(status.wrote_heap == (enters + taken != 0));
        CHECK(calls.enters == enters && calls.taken_enters == taken && calls.exits == exits);
        CHECK(calls.checks == enters + taken + exits);
        heap.monitors().visit_roots([](gc::ObjectRef) { CHECK(false); });
        return status;
    };
    CHECK(invoke("Recurse", 37, 37, 2, 0, 2).collection_calls == 1);
    CHECK(invoke("Unowned", 37, 39, 0, 0, 1).handlers == 1);
    invoke("Taken", -19, -19, 0, 1, 1);
    CHECK(invoke("Literal", 37, 38, 1, 0, 1).cleanups == 1);
    const auto literal = invoke("Literal", INT32_MAX, 51, 1, 0, 1);
    CHECK(literal.cleanups == 1 && literal.handlers == 1 && literal.collection_calls == 1);
    for (const auto* name : {"Wait", "Try", "Pulse"}) {
        const auto entry = table.entry({0, user.resolve_i32("Nova.Tests.MonitorCases", name, "i32(i32)")});
        try {
            (void)prepare::plan_managed(table, entry);
        } catch (const Failure& error) {
            if (error.code != Error::Unsupported || error.steps) throw;
            heap.monitors().visit_roots([](gc::ObjectRef) { CHECK(false); });
            continue;
        }
        throw __LINE__;
    }
    CHECK(invoke("Locked", 10, 11, 0, 1, 1).cleanups == 1);
    CHECK(invoke("Unwind", 37, 38, 1, 0, 1).cleanups == 1);
    const auto fault = invoke("Unwind", INT32_MAX, 51, 1, 0, 1);
    CHECK(fault.cleanups == 1 && fault.handlers == 1);
    CHECK(invoke("Recurse", -1, -1, 2, 0, 2).collection_calls == 1);
    const auto normal = invoke("Nested", 37, 38, 0, 2, 2);
    CHECK(normal.cleanups == 2 && normal.collection_calls == 1 && !normal.handlers);
    const auto nested = invoke("Nested", INT32_MAX, -7, 0, 2, 2);
    CHECK(nested.cleanups == 2 && nested.collection_calls == 2 && nested.handlers == 1);
    shutdown(user, scope, false);
    shutdown(user, scope, true);
}
}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 3 || argc == 4);
        const metadata::CliImage user(view(read(argv[1])));
        const std::filesystem::path framework(argv[2]);
        const loader::FrameworkInput core(view(read(framework / "System.Private.CoreLib.dll")), "win-x64");
        const loader::FrameworkInput runtime_input(view(read(framework / "System.Runtime.dll")), "win-x64");
        if (argc == 4) {
            const loader::FrameworkInput threading(view(read(argv[3])), "win-x64");
            run(user, types::BindingScope({&user, &core.image(), &runtime_input.image(), &threading.image()},
                                          {&core, &runtime_input, &threading}));
        } else {
            run(user, types::BindingScope({&user, &core.image(), &runtime_input.image()}, {&core, &runtime_input}));
        }
        std::puts("Monitor IL OK");
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%s token %08x IL %08x\n", error.reason, error.token, error.il_offset);
    } catch (int line) {
        std::fprintf(stderr, "Monitor IL check failed at %d\n", line);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
