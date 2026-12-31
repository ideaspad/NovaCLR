#include "runtime/cooperative_driver.h"

#include "bcl/net10/core_bootstrap.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace {

using namespace novaclr;
using namespace novaclr::threading;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "cooperative initializer assertion at line %d\n", line);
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

void test(const std::filesystem::path& path, const std::filesystem::path& framework) {
    using loader::FrameworkInput;
    const metadata::CliImage image(Input(path).view());
    const FrameworkInput core(Input(framework / "System.Private.CoreLib.dll").view(), "win-x64");
    const FrameworkInput system(Input(framework / "System.Runtime.dll").view(), "win-x64");
    const FrameworkInput collections(Input(framework / "System.Collections.dll").view(), "win-x64");
    const types::BindingScope scope({&image, &core.image(), &system.image(), &collections.image()},
                                    {&core, &system, &collections});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::StaticState state;
    // The dead object initially occupies one of three available slots.
    // Constructing a wrapper plus its name requires retaining the original
    // exception after popping its frame and before committing the static.
    vm::ManagedHeap heap(table, layouts, 1u << 20, 3);
    const auto dead = heap.allocate(table.core_type("Object"));
    const auto token = image.resolve_i32("Nova.InitTests.Failing", "Read", "i32(i32)");
    const auto method = table.entry({0, token});
    const auto program = runtime::compile_calls(prepare::plan_managed(table, method), state);
    runtime::ManagedServices services{table, layouts, heap};
    runtime::CooperativeDriver driver(1020, 1, state, &services);
    const auto owner = table.method(method).owner;
    gc::ObjectRef previous;
    for (std::uint64_t attempt = 1; attempt <= 2; ++attempt) {
        const auto ticket = driver.submit(attempt, program, 100000);
        {
            auto origin = driver.completions().enter(ticket);
            CHECK(origin && origin.complete(0));
            CHECK(driver.completions().confirm_stopped(ticket));
        }
        runtime::Delivery out;
        CHECK(driver.advance(Clock::now() + 10s, out) == PumpResult::Work);
        CHECK(!out.result && !out.status.faulted && out.failure);
        CHECK(out.failure->code == Error::ManagedException && out.failure->il_offset == 0x29);
        CHECK(out.status.started_initializer == (attempt == 1));
        CHECK(out.status.pressure_collections == (attempt == 1 ? 1u : 0u));
        CHECK(out.status.pressure_freed == out.status.pressure_collections);
        CHECK(!heap.heap().alive(dead) && heap.heap().live_objects() == 3);
        const auto wrapper = state.failure_root(owner);
        const auto seed = bcl::CoreBootstrap(table).initialization_failure();
        const auto offset = layouts.field_offset(seed.inner_exception_field);
        CHECK(heap.type_id(heap.heap().read_reference(wrapper, offset)) ==
              table.core_type("OverflowException"));
        CHECK(attempt == 1 || previous == wrapper);
        previous = wrapper;
        CHECK(driver.advance(Clock::now() + 10s, out) == PumpResult::Work);
        CHECK(out.action == CompletionAction::Release);
        gc::CollectionStats stats;
        CHECK(driver.collect_for(10s, stats));
        CHECK(stats.objects_marked == 3 && !stats.objects_freed);
    }
    driver.request_close();
    runtime::Delivery unused;
    CompletionReport report{};
    CHECK(driver.advance(Clock::now() + 10s, unused, &report, sizeof(report)) == PumpResult::Closed);
    CHECK(!report.faulted);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 3);
    try {
        test(argv[1], argv[2]);
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s at IL %u\n", failure.reason, failure.il_offset);
        return 1;
    }
    std::puts("Cooperative initializer OK: pressure freed 1, retained 3, reused failure");
}
