#include "runtime/cooperative_driver.h"

#include "gc/precise_heap.h"
#include "metadata/cli_image.h"
#include "prepare/call_plan.h"
#include "vm/call_stack.h"
#include "vm/static_state.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <future>

namespace {

using namespace novaclr;
using namespace novaclr::runtime;
using namespace novaclr::threading;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "cooperative driver assertion at line %d\n", line);
        std::exit(1);
    }
}

#define CHECK(test) check((test), __LINE__)

template<class Action>
void rejects(Error code, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code != code) {
            std::fprintf(stderr, "unexpected rejection: %s\n", failure.reason);
        }
        CHECK(failure.code == code);
        return;
    }
    CHECK(false);
}

metadata::CliImage load(const char* path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = input.tellg();
    CHECK(length > 0 && length <= UINT32_MAX);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(bytes.data()), length);
    CHECK(input.good());
    return metadata::CliImage({bytes.data(), static_cast<std::uint32_t>(length)});
}

struct Fixture {
    const metadata::CliImage image;
    const types::BindingScope scope;
    types::InstantiationTable types;
    vm::StaticState state;

    explicit Fixture(const char* path) : image(load(path)), scope({&image}), types(scope) {}

    CallProgram prepare(const char* type, const char* name) {
        const auto token = image.resolve_i32(type, name, "i32(i32)");
        return compile_calls(prepare::plan_calls(types, types.entry({0, token})), state);
    }
};

void post(CompletionQueue& queue, CompletionTicket ticket, std::int32_t value) {
    auto visitor = queue.enter(ticket);
    CHECK(visitor && visitor.complete(value));
    CHECK(queue.confirm_stopped(ticket));
}

Delivery work(CooperativeDriver& driver, CompletionAction action) {
    Delivery output;
    CHECK(driver.advance(Clock::now() + 10s, output) == PumpResult::Work);
    CHECK(output.action == action);
    return output;
}

CompletionReport finish(CooperativeDriver& driver) {
    CompletionReport final{};
    Delivery unused;
    CHECK(driver.advance(Clock::now() + 10s, unused, &final, sizeof(final) - 1) ==
          PumpResult::NeedSpace);
    CHECK(!driver.gate().progress().closed && !final.context);
    CHECK(driver.advance(Clock::now() + 10s, unused, &final, sizeof(final)) ==
          PumpResult::Closed);
    CHECK(driver.gate().progress().closed && driver.completions().progress().closed);
    return final;
}

struct Stop {
    CooperativeDriver& driver;
    gc::PreciseHeap& heap;
    std::promise<void> nested;
    std::uint32_t observations = 0;
    bool requested = false;
    bool collected = false;

    static void observe(const SuspendedCall& call, void* context) noexcept {
        auto& test = *static_cast<Stop*>(context);
        CHECK(call.stack && call.method && call.il_offset != unknown_offset);
        ++test.observations;
        if (!test.requested && call.stack->depth() == 2) {
            test.requested = true;
            test.nested.set_value();
            const auto end = Clock::now() + 10s;
            for (;;) {
                const auto gate = test.driver.gate().progress();
                if (gate.phase == PausePhase::Gathering && gate.epoch == 2) {
                    break;
                }
                CHECK(Clock::now() < end);
                std::this_thread::yield();
            }
        }
    }

    static void scan(const SuspendedCall& call, const RootBatch* roots,
                     std::size_t count, void* context) {
        auto& test = *static_cast<Stop*>(context);
        CHECK(call.stack && call.stack->depth() == 2);
        CHECK(call.pc == 0 && call.il_offset == 0);
        CHECK(test.driver.gate().progress().parked == 1);
        // The verified scalar frames contain no object references.
        call.stack->visit_roots([](std::uintptr_t, std::uint64_t) { CHECK(false); });
        CHECK(!test.collected);
        test.driver.gate().request_close();
        CHECK(!test.driver.gate().try_finish_close());
        gc::ObjectRef only{};
        for (std::size_t i = 0; i != count; ++i) {
            if (roots[i].count) {
                CHECK(!only.address && roots[i].count == 1);
                only = *static_cast<const gc::ObjectRef*>(roots[i].data);
            }
        }
        ExecutionGate::Access access(test.driver.gate());
        CHECK(static_cast<bool>(access));
        const auto stats = test.heap.collect(&only, 1);
        CHECK(stats.roots == 1 && stats.objects_marked == 1 && stats.objects_freed == 1);
        test.collected = true;
    }
};

void test_nested_pause_and_close(const char* path) {
    Fixture fixture(path);
    const auto program = fixture.prepare("Nova.Tests.KernelCases", "Statics");
    CooperativeDriver driver(1001, 2, fixture.state);
    const auto layout = types::ManagedLayout::primitive({8, 8}, types::StorageKind::Int32);
    const gc::HeapType type{gc::HeapShape::Box, layout};
    gc::PreciseHeap heap(4096, 2);
    const auto root = heap.allocate(type);
    const auto dead = heap.allocate(type);
    const auto first = driver.submit(1, program, 28, {&root, 1});
    const auto second = driver.submit(2, program, 28);
    post(driver.completions(), first, 0);
    post(driver.completions(), second, 0);
    Stop stop{driver, heap, {}};
    driver.observe(Stop::observe, &stop);
    auto nested = stop.nested.get_future();
    std::thread gc_thread([&] {
        CHECK(nested.wait_for(10s) == std::future_status::ready);
        CHECK(!driver.pause_for(0ms, Stop::scan, &stop));
        CHECK(!stop.collected);
        CHECK(driver.pause_for(10s, Stop::scan, &stop));
    });
    Delivery sentinel;
    sentinel.result = -5;
    CHECK(driver.advance(Clock::now(), sentinel) == PumpResult::TimedOut);
    CHECK(sentinel.result == -5);
    const auto a = work(driver, CompletionAction::Resume);
    gc_thread.join();
    CHECK(a.result == 112 && a.status.peak_depth == 2 && a.status.wrote_statics);
    CHECK(stop.collected && stop.observations == a.steps && a.steps == 28);
    CHECK(heap.alive(root) && !heap.alive(dead));
    rejects(Error::WrongState, [&] { driver.submit(3, program, 28); });
    CHECK(work(driver, CompletionAction::Resume).result == 324);
    CHECK(work(driver, CompletionAction::Release).ticket.serial == first.serial);
    CHECK(work(driver, CompletionAction::Release).ticket.serial == second.serial);
    CHECK(!finish(driver).faulted);
    CHECK(heap.collect(nullptr, 0).objects_freed == 1);
}

void test_static_fault_and_recovery_boundary(const char* path) {
    Fixture fixture(path);
    const auto program = fixture.prepare("Nova.Tests.KernelCases", "Statics");
    CooperativeDriver driver(1002, 2, fixture.state);
    auto& queue = driver.completions();
    const auto one = driver.submit(40, program, 1);
    post(queue, one, 0);
    const auto before = work(driver, CompletionAction::Resume);
    CHECK(!before.result && before.failure && before.failure->code == Error::LimitExceeded);
    CHECK(!before.status.wrote_statics && !before.status.faulted);
    work(driver, CompletionAction::Release);
    // Two entry instructions then Bump's ldsfld, ldc, add, dup and stsfld.
    const auto two = driver.submit(41, program, 7);
    const auto three = driver.submit(42, program, 100);
    post(queue, two, 0);
    post(queue, three, 0);
    const auto after = work(driver, CompletionAction::Resume);
    CHECK(!after.result && after.failure && after.failure->code == Error::LimitExceeded);
    CHECK(after.steps == 7 && after.failure->il_offset == 13);
    CHECK(after.status.faulted && after.status.wrote_statics && driver.gate().progress().faulted);
    rejects(Error::LimitExceeded, [&] { (void)fixture.state.begin(program.entry().owner, vm::StaticTrigger::Method); });
    CHECK(!queue.owner_fault(42, Error::InternalError, 7));
    driver.request_close();
    CHECK(work(driver, CompletionAction::Release).ticket.serial == three.serial);
    CHECK(work(driver, CompletionAction::Release).ticket.serial == two.serial);
    const auto report = finish(driver);
    CHECK(report.faulted && report.request == 41 && report.error == Error::LimitExceeded);
    CHECK(report.il_offset == 13);
}

void test_loop_budget(const char* path) {
    Fixture fixture(path);
    const auto program = fixture.prepare("Sample.Calls", "ReadOnly");
    CooperativeDriver driver(1003, 1, fixture.state);
    std::size_t polls = 0;
    driver.observe([](const SuspendedCall&, void* data) noexcept {
        ++*static_cast<std::size_t*>(data);
    }, &polls);
    const auto ticket = driver.submit(71, program, 350);
    post(driver.completions(), ticket, 0);
    const auto expired = work(driver, CompletionAction::Resume);
    CHECK(expired.failure && expired.failure->code == Error::LimitExceeded);
    CHECK(expired.steps == 350 && polls == 350 && !expired.status.faulted);
    work(driver, CompletionAction::Release);
    driver.request_close();
    CHECK(!finish(driver).faulted);
}

void test_scan_blocks_a_claim_and_rejects_new_work(const char* path) {
    Fixture fixture(path);
    auto program = fixture.prepare("Nova.Tests.KernelCases", "Wrap");
    CooperativeDriver driver(1004, 2, fixture.state);
    const auto ticket = driver.submit(90, program, 32);
    auto& queue = driver.completions();
    struct Barrier {
        std::promise<void> scanning;
        std::promise<void> release;
    } barrier;
    auto scanning = barrier.scanning.get_future();
    std::thread collector([&] {
        CHECK(driver.pause_for(10s, [](const SuspendedCall& call, const RootBatch*,
                                      std::size_t, void* context) {
            auto& barrier = *static_cast<Barrier*>(context);
            CHECK(!call.stack);
            barrier.scanning.set_value();
            CHECK(barrier.release.get_future().wait_for(10s) == std::future_status::ready);
        }, &barrier));
    });
    CHECK(scanning.wait_for(10s) == std::future_status::ready);
    rejects(Error::WrongState, [&] { driver.submit(91, program, 32); });
    CHECK(queue.progress().live == 1 && driver.gate().progress().blocked == 1);
    {
        auto producer = queue.enter(ticket);
        CHECK(producer && producer.complete(1));
        rejects(Error::WrongState, [&] { queue.withdraw_unpublished(ticket); });
        Delivery pending;
        pending.result = 222;
        CHECK(driver.advance(Clock::now() + 10s, pending) == PumpResult::Pending);
        CHECK(queue.progress().ready == 0 && pending.result == 222);
        CHECK(producer.fault(Error::Unsupported, 29));
        CHECK(queue.confirm_stopped(ticket));
    }
    barrier.release.set_value();
    collector.join();
    driver.request_close();
    const auto revoked = work(driver, CompletionAction::Resume);
    CHECK(revoked.steps == 0 && !revoked.result && revoked.status.faulted);
    CHECK(revoked.failure && revoked.failure->code == Error::Unsupported);
    work(driver, CompletionAction::Release);
    const auto report = finish(driver);
    CHECK(report.context == 1004 && report.request == 90 && report.il_offset == 29);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 3);
    test_nested_pause_and_close(argv[1]);
    test_static_fault_and_recovery_boundary(argv[1]);
    test_loop_budget(argv[2]);
    test_scan_blocks_a_claim_and_rejects_new_work(argv[1]);
    std::puts("Cooperative VM OK: Statics 112/324, 28 polls, fault at IL 13, loop 350");
}
