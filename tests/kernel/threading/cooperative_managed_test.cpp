#include "runtime/cooperative_driver.h"

#include "aot/static_package.h"
#include "bcl/net10/service_catalog.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/static_binding.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <string_view>

namespace {

using namespace novaclr;
using namespace novaclr::threading;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "cooperative managed assertion at line %d\n", line);
        std::exit(1);
    }
}

#define CHECK(test) check((test), __LINE__)

struct Input {
    std::vector<std::uint8_t> bytes;
    explicit Input(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const std::streamoff size = file.tellg();
        CHECK(size > 0 && size <= UINT32_MAX);
        bytes.resize(static_cast<std::size_t>(size));
        file.seekg(0);
        file.read(reinterpret_cast<char*>(bytes.data()), size);
        CHECK(file.good());
    }
    Bytes view() const { return {bytes.data(), static_cast<std::uint32_t>(bytes.size())}; }
};

// A timer owner holds the only managed reference in a thread-static slot.
void test_static_roots(runtime::ManagedServices& services) {
    vm::StaticState state;
    state.prepare_type(1, 0, 0, false);
    state.prepare_reference(1, 1, false, true);
    CHECK(state.begin(1, vm::StaticTrigger::Field).method == 0);
    runtime::CooperativeDriver driver(1119, 1, state, &services);
    const auto layout = types::ManagedLayout::primitive({8, 8}, types::StorageKind::Int32);
    const gc::HeapType type{gc::HeapShape::Box, layout};
    auto& heap = services.heap.heap();
    const auto retained = heap.allocate(type);
    state.store_reference(1, 1, retained);
    auto scan = [&] {
        try {
            state.visit_roots([](std::uintptr_t, std::uint64_t) {});
            CHECK(false);
        } catch (const Failure& failure) {
            CHECK(failure.code == Error::WrongState);
        }
        gc::CollectionStats stats;
        CHECK(driver.collect_for(10s, stats));
        return stats;
    };
    const auto live = std::async(std::launch::async, scan).get();
    CHECK(live.roots == 1 && live.objects_marked == 1 && heap.alive(retained));
    state.store_reference(1, 1, {});
    const auto dead = std::async(std::launch::async, scan).get();
    CHECK(!dead.roots && dead.objects_freed == 1 && !heap.alive(retained));
    driver.request_close();
    runtime::Delivery out;
    CompletionReport final{};
    CHECK(driver.advance(Clock::now() + 10s, out, &final, sizeof(final)) == PumpResult::Closed);
}

enum class Strategy { Full, Incremental, Fallback };

struct Barrier {
    runtime::CooperativeDriver& driver;
    const runtime::CallProgram& program;
    Strategy strategy;
    std::promise<void> allocation;
    std::promise<void> reached;
    bool started = false;
    bool issued = false;

    static void observe(const runtime::SuspendedCall& call, void* state) noexcept {
        auto& self = *static_cast<Barrier*>(state);
        CHECK(call.managed && call.stack);
        if (self.issued) {
            return;
        }
        const auto& method = self.program.method(call.method);
        for (const auto& site : method.code.sites) {
            if (site.il_offset != call.il_offset) {
                continue;
            }
            if (site.op == ir::ManagedOp::NewObject && self.strategy != Strategy::Full && !self.started) {
                self.started = true;
                self.allocation.set_value();
            } else if (site.binding.service == static_cast<std::uint32_t>(bcl::net10::Service::Collect)) {
                self.issued = true;
                CHECK(call.stack->depth() > 2);
                self.reached.set_value();
            } else {
                continue;
            }
            const auto end = Clock::now() + 10s;
            while (self.driver.gate().progress().phase != PausePhase::Gathering) {
                CHECK(Clock::now() < end);
                std::this_thread::yield();
            }
            return;
        }
    }
};

void test(const std::filesystem::path& path, const std::filesystem::path& framework,
          Strategy strategy, std::string_view selection) {
    using loader::FrameworkInput;
    const metadata::CliImage cases(Input(path).view());
    const FrameworkInput core(Input(framework / "System.Private.CoreLib.dll").view(), "win-x64");
    const FrameworkInput system(Input(framework / "System.Runtime.dll").view(), "win-x64");
    const FrameworkInput collections(Input(framework / "System.Collections.dll").view(), "win-x64");
    const types::BindingScope scope({&cases, &core.image(), &system.image(), &collections.image()},
                                    {&core, &system, &collections});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap};
    test_static_roots(services);
    const auto token = cases.resolve_i32("Nova.Tests.KernelCases", "Interior", "i32(i32)");
    const auto plan = prepare::plan_managed(table, table.entry({0, token}));
    const auto program = selection.empty() ? runtime::compile_calls(plan, state)
                                            : runtime::bind_static(table, state, 7011);
    if (!selection.empty()) {
        const auto* package = aot::linked_package();
        CHECK(package && package->token == token);
        CHECK((selection == "all" && package->selection == aot::Selection::All) ||
              (selection == "root" && package->selection == aot::Selection::Root) ||
              (selection == "callees" && package->selection == aot::Selection::Callees));
    }
    const auto unwind_token = cases.resolve_i32("Nova.Tests.KernelCases", "Unwind", "i32(i32)");
    const auto unwind = runtime::compile_calls(
        prepare::plan_managed(table, table.entry({0, unwind_token})), state);
    runtime::CooperativeDriver driver(1008, 2, state, &services);
    const bool incremental = strategy != Strategy::Full;
    if (incremental) {
        heap.heap().prepare_incremental(strategy == Strategy::Incremental ? 4096 : 0);
    }
    Barrier barrier{driver, program, strategy, {}, {}};
    driver.observe(Barrier::observe, &barrier);
    const auto input = driver.submit(11, program, 10000);
    auto& queue = driver.completions();
    {
        auto origin = queue.enter(input);
        CHECK(origin && origin.complete(37));
    }
    // One independently published producer root in addition to the array
    // kept alive through the interior address held by the active frames.
    const auto layout = types::ManagedLayout::primitive({8, 8}, types::StorageKind::Int32);
    const gc::HeapType type{gc::HeapShape::Box, layout};
    const auto root = heap.heap().allocate(type);
    Lease producer;
    CHECK(driver.gate().try_reserve({&root, 1}, producer));
    auto allocation = barrier.allocation.get_future();
    auto reached = barrier.reached.get_future();
    gc::CollectionStats stats;
    auto collector = std::async(std::launch::async, [&] {
        if (incremental) {
            CHECK(allocation.wait_for(10s) == std::future_status::ready);
            gc::CollectionStats initial;
            CHECK(driver.collect_for(10s, initial, gc::CollectionPhase::Begin, 1));
            CHECK(!initial.objects_freed);
        }
        CHECK(reached.wait_for(10s) == std::future_status::ready);
        const auto phase = incremental ? gc::CollectionPhase::Finish : gc::CollectionPhase::Full;
        CHECK(driver.collect_for(10s, stats, phase));
        CHECK(stats.roots == 2 && stats.objects_marked == 3);
        CHECK(stats.fell_back == (strategy == Strategy::Fallback));
        if (strategy == Strategy::Incremental) {
            CHECK(stats.slices && stats.barrier_marks == 1);
        }
    });
    runtime::Delivery out;
    CHECK(driver.advance(Clock::now() + 10s, out) == PumpResult::Work);
    collector.get();
    CHECK(out.result == 37 && !out.status.faulted);
    CHECK(out.status.collection_calls == 1 && out.status.last_roots == 2 && out.status.last_marked == 3);
    CHECK(driver.gate().progress().epoch == (incremental ? 3u : 2u));
    CHECK((out.status.compiled_entries != 0) == !selection.empty());
    CHECK((out.status.interpreted_entries != 0) == (selection != "all"));
    CHECK(!heap.heap().incremental_active());
    std::printf("Interior(37) compiled=%llu interpreted=%llu steps=%llu roots=%llu marked=%llu "
                "slices=%llu barriers=%llu fallback=%d\n",
                static_cast<unsigned long long>(out.status.compiled_entries),
                static_cast<unsigned long long>(out.status.interpreted_entries),
                static_cast<unsigned long long>(out.steps),
                static_cast<unsigned long long>(stats.roots),
                static_cast<unsigned long long>(stats.objects_marked),
                static_cast<unsigned long long>(stats.slices),
                static_cast<unsigned long long>(stats.barrier_marks), stats.fell_back ? 1 : 0);
    gc::CollectionStats swept;
    CHECK(driver.collect_for(10s, swept));
    CHECK(swept.objects_freed == 2 && swept.objects_marked == 1 && heap.heap().alive(root));
    // Full GC preempts a pending cycle. A late Finish cannot sweep again.
    CHECK(driver.collect_for(10s, swept, gc::CollectionPhase::Begin));
    CHECK(driver.collect_for(10s, swept) && swept.fell_back);
    CHECK(!driver.collect_for(10s, swept, gc::CollectionPhase::Finish) && swept.fell_back);
    services.collect_at_stops = true;
    const auto exceptional = driver.submit(12, unwind, 10000);
    {
        auto origin = queue.enter(exceptional);
        CHECK(origin && origin.complete(INT32_MAX));
        CHECK(queue.confirm_stopped(exceptional));
    }
    CHECK(driver.advance(Clock::now() + 10s, out) == PumpResult::Work);
    CHECK(out.result == 51 && !out.status.faulted);
    CHECK(out.status.cleanups == 1 && out.status.filters == 1 && out.status.handlers == 1);
    CHECK(out.status.stress_collections > 0 && heap.heap().alive(root));
    CHECK(driver.advance(Clock::now() + 10s, out) == PumpResult::Work);
    CHECK(out.action == CompletionAction::Release && out.ticket.serial == exceptional.serial);
    // No managed frame or producer holds the locked object. Recursive
    // ownership contributes one root until the last matching exit.
    Lease owner;
    CHECK(driver.gate().try_enter(owner));
    const auto locked = heap.heap().allocate(type);
    heap.monitors().enter(locked);
    heap.monitors().enter(locked);
    driver.gate().leave(owner);
    for (unsigned depth = 2; depth; --depth) {
        CHECK(driver.collect_for(10s, swept));
        CHECK(swept.roots == 2 && swept.objects_marked == 2 && heap.heap().alive(locked));
        CHECK(driver.gate().try_enter(owner));
        heap.monitors().exit(locked);
        driver.gate().leave(owner);
    }
    driver.request_close();
    CHECK(driver.collect_for(10s, swept));
    CHECK(swept.objects_freed == 1 && !heap.heap().alive(locked));
    CHECK(swept.objects_marked == 1 && heap.heap().alive(root));
    CHECK(queue.confirm_stopped(input));
    CHECK(driver.advance(Clock::now() + 10s, out) == PumpResult::Work);
    CompletionReport final{};
    CHECK(driver.advance(Clock::now() + 10s, out, &final, sizeof(final)) == PumpResult::Pending);
    CHECK(driver.gate().try_resume(producer, ReturnMode::Cleanup));
    driver.gate().leave(producer);
    CHECK(driver.collect_for(10s, swept));
    CHECK(swept.objects_freed == 1 && !heap.heap().live_objects());
    CHECK(driver.advance(Clock::now() + 10s, out, &final, sizeof(final)) == PumpResult::Closed);
    CHECK(!final.faulted);

    // Without a user frame the two canonical identities remain strongly
    // rooted. The collector must use the same heap roots as synchronous GC.
    const auto represented = table.core_type("Int32");
    const auto mirror = heap.runtime_type(represented);
    const auto assembly = heap.runtime_assembly(*scope.core_library());
    vm::StaticState control;
    runtime::CooperativeDriver idle(1009, 1, control, &services);
    auto scan = std::async(std::launch::async, [&] { return idle.collect_for(10s, swept); });
    CHECK(scan.get() && swept.roots == 2 && swept.objects_marked == 2);
    CHECK(heap.heap().alive(mirror) && heap.heap().alive(assembly));
    CHECK(heap.runtime_type(represented) == mirror && heap.runtime_assembly(*scope.core_library()) == assembly);
    idle.request_close();
    CHECK(idle.advance(Clock::now() + 10s, out, &final, sizeof(final)) == PumpResult::Closed);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 3 || argc == 4);
    try {
        for (const auto strategy : {Strategy::Full, Strategy::Incremental, Strategy::Fallback}) {
            test(argv[1], argv[2], strategy, argc == 4 ? argv[3] : "");
        }
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s at IL %u\n", failure.reason, failure.il_offset);
        return 1;
    }
    std::puts("Cooperative Unwind(INT32_MAX) = 51 with stress collection");
    std::puts("Cooperative Interior(37): external and internal GC marked 3, then 1, then 0");
}
