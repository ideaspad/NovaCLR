#include "runtime/cooperative_driver.h"

#include "gc/precise_heap.h"
#include "metadata/cli_image.h"
#include "prepare/call_plan.h"
#include "threading/timer_producer.h"
#include "types/binding.h"
#include "types/instantiation.h"
#include "vm/static_state.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <future>
#include <optional>
#include <thread>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::threading;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "timer VM check failed at line %d\n", line);
        std::exit(1);
    }
}

#define CHECK(expr) check((expr), __LINE__)

enum class Mode { Deliver, Cancel, Fail };

struct Source {
    Mode mode;
    std::int32_t input;
    const std::thread::id owner = std::this_thread::get_id();
    std::atomic<unsigned> calls{0};
    std::promise<void> entered;
    std::promise<void> resume;

    static std::int64_t read(void* data) {
        auto& self = *static_cast<Source*>(data);
        CHECK(std::this_thread::get_id() != self.owner && ++self.calls == 1);
        if (self.mode == Mode::Fail) {
            throw Failure{Error::InternalError, "injected producer failure"};
        }
        if (self.mode == Mode::Cancel) {
            self.entered.set_value();
            CHECK(self.resume.get_future().wait_for(15s) == std::future_status::ready);
        }
        return self.input;
    }
};

struct Trace {
    const std::thread::id owner;
    const std::uint32_t method;
    std::uint64_t polls = 0;

    static void record(const runtime::SuspendedCall& call, void* data) noexcept {
        auto& self = *static_cast<Trace*>(data);
        CHECK(std::this_thread::get_id() == self.owner);
        CHECK(call.stack && call.method == self.method && call.il_offset != unknown_offset);
        ++self.polls;
    }
};

struct Collection {
    ExecutionGate& gate;
    gc::PreciseHeap& heap;
    std::size_t expected_roots;

    static void scan(const runtime::SuspendedCall& call, const RootBatch* roots,
                     std::size_t count, void* data) {
        auto& self = *static_cast<Collection*>(data);
        CHECK(!call.stack && count == 2);
        ExecutionGate::Access access(self.gate);
        CHECK(static_cast<bool>(access));
        gc::ObjectRef live[2]{};
        std::size_t n = 0;
        for (std::size_t i = 0; i < count; ++i) {
            CHECK(roots[i].count <= 1);
            if (roots[i].count) {
                live[n++] = *static_cast<const gc::ObjectRef*>(roots[i].data);
            }
        }
        CHECK(n == self.expected_roots);
        const auto stats = self.heap.collect(live, n);
        CHECK(stats.objects_marked == n);
    }
};

template<class F>
void until(F condition) {
    const auto deadline = Clock::now() + 10s;
    while (!condition()) {
        CHECK(Clock::now() < deadline);
        std::this_thread::yield();
    }
}

void run(const prepare::CallPlan& plan, std::uint64_t epoch, Mode mode,
         std::int32_t input, std::int32_t expected) {
    vm::StaticState state;
    const auto program = runtime::compile_calls(plan, state);
    const auto layout = types::ManagedLayout::aggregate({8, 8}, {}, types::LayoutRule::Auto, 0,
                                                        types::StorageKind::ObjectData);
    const gc::HeapType type{gc::HeapShape::Object, layout};
    gc::PreciseHeap heap(256, 2);
    const auto pending_root = heap.allocate(type);
    const auto producer_root = heap.allocate(type);
    Source source{mode, input};
    Trace trace{source.owner, program.entry().id};
    runtime::CooperativeDriver driver(epoch, 1, state);
    driver.observe(Trace::record, &trace);
    CallbackRegistry registry(epoch, 1);
    TimerProducer producer(registry, driver.completions(), driver.gate(), {Source::read, &source});
    const auto ticket = driver.submit(15, program, 100, {&pending_root, 1});
    producer.prepare(ticket, {&producer_root, 1});
    Collection collection{driver.gate(), heap, 2};
    CHECK(driver.pause_for(10s, Collection::scan, &collection));
    CHECK(heap.alive(pending_root) && heap.alive(producer_root));
    producer.arm(0);
    if (mode == Mode::Cancel) {
        CHECK(source.entered.get_future().wait_for(10s) == std::future_status::ready);
    } else {
        until([&] { return producer.delivered(); });
    }
    registry.request_close();
    driver.request_close();
    CHECK(!producer.pump());
    runtime::Delivery delivery{};
    std::optional<std::int32_t> observed;
    CHECK(driver.advance(Clock::now(), delivery) == PumpResult::TimedOut);
    CHECK(!delivery.result && !trace.polls);
    if (mode == Mode::Fail) {
        CHECK(driver.advance(Clock::now() + 1s, delivery) == PumpResult::Pending);
        CHECK(driver.gate().progress().faulted);
    } else {
        CHECK(driver.advance(Clock::now() + 1s, delivery) == PumpResult::Work);
        CHECK(delivery.action == CompletionAction::Resume && !delivery.failure);
        CHECK(delivery.ticket.serial == ticket.serial && delivery.ticket.context == epoch);
        if (mode == Mode::Deliver) {
            CHECK(!delivery.canceled && delivery.result && *delivery.result == expected);
            observed = delivery.result;
            CHECK(delivery.steps > 0 && trace.polls == delivery.steps && delivery.status.peak_depth == 1);
        } else {
            CHECK(delivery.canceled && !delivery.result && !delivery.steps && !trace.polls);
            CHECK(registry.progress().in_flight == 1 && !producer.pump());
        }
        collection.expected_roots = 1;
        CHECK(driver.pause_for(10s, Collection::scan, &collection));
        CHECK(!heap.alive(pending_root) && heap.alive(producer_root));
        if (mode == Mode::Cancel) {
            source.resume.set_value();
        }
    }
    until([&] { return producer.pump(); });
    CHECK(source.calls == 1 && registry.progress().drained());
    CHECK(driver.advance(Clock::now() + 1s, delivery) == PumpResult::Work);
    CHECK(delivery.action == CompletionAction::Release && !delivery.result);
    if (mode != Mode::Fail) {
        collection.expected_roots = 0;
        CHECK(driver.pause_for(10s, Collection::scan, &collection));
        CHECK(!heap.alive(producer_root));
    }
    CompletionReport report{};
    CHECK(driver.advance(Clock::now() + 1s, delivery, &report, sizeof(report) - 1) == PumpResult::NeedSpace);
    CHECK(!driver.gate().progress().closed);
    CHECK(driver.advance(Clock::now() + 1s, delivery, &report, sizeof(report)) == PumpResult::Closed);
    CHECK(report.context == epoch && report.faulted == (mode == Mode::Fail));
    if (mode == Mode::Fail) {
        CHECK(report.request == 15 && report.error == Error::InternalError && !trace.polls);
    }
    std::printf("Timer VM epoch %llu input %d polls %llu status %s",
                static_cast<unsigned long long>(epoch), input, static_cast<unsigned long long>(trace.polls),
                mode == Mode::Fail ? "faulted" : mode == Mode::Cancel ? "canceled" : "delivered");
    if (observed) {
        std::printf(" result %d", *observed);
    }
    std::putchar('\n');
}

metadata::CliImage load(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = file.tellg();
    CHECK(length > 0 && length <= UINT32_MAX);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    file.seekg(0);
    CHECK(file.read(reinterpret_cast<char*>(bytes.data()), length).good());
    return metadata::CliImage({bytes.data(), static_cast<std::uint32_t>(length)});
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc >= 2);
    try {
        const auto image = load(argv[1]);
        const types::BindingScope scope({&image});
        types::InstantiationTable table(scope);
        const auto plan = [&](const char* method) {
            const auto token = image.resolve_i32("Nova.Tests.KernelCases", method, "i32(i32)");
            return prepare::plan_calls(table, table.entry({0, token}));
        };
        const auto wrap = plan("Wrap");
        const auto clamp = plan("Clamp");
        run(wrap, 61, Mode::Deliver, INT32_MAX, INT32_MIN);
        run(clamp, 62, Mode::Deliver, 11, 10);
        run(clamp, 63, Mode::Cancel, 4, 0);
        run(wrap, 64, Mode::Fail, -1, 0);
    } catch (const Failure& failure) {
        std::fprintf(stderr, "timer VM failure: %s\n", failure.reason);
        return 1;
    }
}
