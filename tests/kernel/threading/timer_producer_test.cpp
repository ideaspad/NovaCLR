#include "threading/timer_producer.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <thread>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace {

using namespace novaclr;
using namespace novaclr::threading;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "timer check failed at line %d\n", line);
        std::abort();
    }
}

#define CHECK(expr) check((expr), __LINE__)

template<class F>
void expect(Error expected, F action) {
    try {
        action();
    } catch (const Failure& failure) {
        CHECK(failure.code == expected);
        return;
    }
    CHECK(false);
}

template<class F>
void until(F condition) {
    const auto deadline = Clock::now() + 10s;
    while (!condition()) {
        CHECK(Clock::now() < deadline);
        std::this_thread::yield();
    }
}

struct Fixture {
    CallbackRegistry registry{57, 1};
    CompletionQueue queue{57, 1};
    ExecutionGate gate{57, 2};
    TimerProducer producer;
    CompletionTicket ticket;
    Lease continuation{};
    std::uint64_t root = 101;
    std::promise<void>* resume = nullptr;

    explicit Fixture(TimerOptions options = {})
        : producer(registry, queue, gate, options), ticket(queue.submit({5, 9, 7, 0, 0, 100})) {
        CHECK(gate.try_reserve({}, continuation));
    }

    void prepare() {
        producer.prepare(ticket, {&root, 1});
        CHECK(gate.progress().blocked == 2);
    }

    void close() {
        registry.request_close();
        queue.request_close();
        gate.request_close();
        Lease extra{};
        CHECK(!gate.try_enter(extra) && !gate.try_reserve({}, extra));
        expect(Error::WrongState, [&] { queue.submit({7, 6, 5, 0, 0, 99}); });
        CHECK(!gate.try_finish_close());
    }

    void consume(bool canceled, std::int64_t value) {
        CompletionItem item{};
        CHECK(queue.advance(Clock::now() + 1s, item) == PumpResult::Work);
        CHECK(item.action == CompletionAction::Resume && item.ticket.serial == ticket.serial);
        CHECK(item.canceled == canceled && item.value == value);
        CHECK(gate.try_resume(continuation, ReturnMode::Continue));
        CHECK(queue.begin_resume(ticket));
        continuation = gate.block(continuation, {});
        queue.finish(item);
    }

    void finish(bool faulted = false) {
        until([&] { return producer.pump(); });
        CHECK(producer.pump() && registry.progress().drained());
        CHECK(!registry.dispatch(producer.token(), 0));
        CHECK(!queue.enter(ticket) && queue.progress().producers == 0);
        CHECK(gate.progress().blocked == 1 && !gate.try_finish_close());
        CompletionItem item{};
        CHECK(queue.advance(Clock::now() + 1s, item) == PumpResult::Work);
        CHECK(item.action == CompletionAction::Release && item.ticket.serial == ticket.serial);
        CHECK(gate.try_resume(continuation, ReturnMode::Cleanup));
        queue.finish(item);
        gate.leave(continuation);
        CompletionReport report{};
        CHECK(queue.advance(Clock::now() + 1s, item, &report, sizeof(report)) == PumpResult::Closed);
        CHECK(report.faulted == faulted);
        if (faulted) {
            CHECK(report.error == Error::InternalError && report.request == 5);
        }
        CHECK(gate.try_finish_close());
    }
};

void test_real_delivery() {
    Fixture f;
    std::thread outsider([&] {
        expect(Error::WrongState, [&] { f.producer.prepare(f.ticket, {}); });
    });
    outsider.join();
    CHECK(f.queue.progress().producers == 1 && !f.queue.progress().ready);
    f.prepare();
    std::thread intruder([&] {
        expect(Error::WrongState, [&] { f.producer.arm(0); });
        expect(Error::WrongState, [&] { f.producer.request_stop(); });
        expect(Error::WrongState, [&] { f.producer.pump(); });
    });
    intruder.join();
    CHECK(!f.producer.pump());
    f.producer.arm(1);
    expect(Error::WrongState, [&] { f.producer.arm(0); });
    until([&] { return f.producer.delivered(); });
    CHECK(f.queue.progress().ready == 1);
    f.consume(false, 1);
    f.close();
    f.finish();
}

struct Blocker {
    std::promise<void> entered;
    std::promise<void> resume;
    std::atomic<unsigned> calls{0};

    static std::int64_t run(void* data) {
        auto& self = *static_cast<Blocker*>(data);
        ++self.calls;
        self.entered.set_value();
        CHECK(self.resume.get_future().wait_for(15s) == std::future_status::ready);
        return 99;
    }
};

void test_running_callback() {
    Blocker block;
    Fixture f({Blocker::run, &block});
    f.resume = &block.resume;
    f.prepare();
    f.producer.arm(0);
    CHECK(block.entered.get_future().wait_for(10s) == std::future_status::ready);
    f.close();
    CHECK(!f.producer.pump());
    CHECK(f.registry.progress().in_flight == 1 && f.registry.progress().awaiting_revocation == 1);
    f.consume(true, 0);
    CompletionItem item{};
    CHECK(f.queue.advance(Clock::now() + 1s, item) == PumpResult::Pending);
    CHECK(f.queue.advance(Clock::now(), item) == PumpResult::TimedOut);
    CHECK(!f.producer.pump() && f.queue.progress().producers == 1);
    CHECK(f.gate.progress().blocked == 2 && !f.gate.try_finish_close());
    // A real Windows callback returns during the pause. The producer may
    // confirm quiet but must retain the root until cleanup is admitted.
    const auto scan = [](const RootBatch* batches, std::size_t count, void* data) {
        auto& state = *static_cast<Fixture*>(data);
        state.resume->set_value();
        CHECK(count == 2 && batches[1].count == 1 && batches[1].data == &state.root);
        until([&] {
            CHECK(!state.producer.pump());
            return state.registry.progress().awaiting_retirement == 1;
        });
        CHECK(!state.producer.pump() && state.queue.progress().producers == 0);
        CHECK(batches[1].count == 1 && batches[1].data == &state.root);
        CHECK(state.gate.progress().blocked == 2 && !state.gate.try_finish_close());
    };
    CHECK(f.gate.pause_for(10s, scan, &f));
    CHECK(block.calls == 1 && f.producer.delivered());
    f.finish();
}

void CALLBACK hold_lane(PTP_CALLBACK_INSTANCE, void* data, PTP_WORK) noexcept {
    Blocker::run(data);
}

void test_real_backlog() {
    // Only this private pool is constrained. A blocking work item owns its
    // sole lane before the timer submits a second, now provably queued item.
    auto* pool = CreateThreadpool(nullptr);
    CHECK(pool);
    SetThreadpoolThreadMaximum(pool, 1);
    CHECK(SetThreadpoolThreadMinimum(pool, 1) != FALSE);
    TP_CALLBACK_ENVIRON environment;
    InitializeThreadpoolEnvironment(&environment);
    SetThreadpoolCallbackPool(&environment, pool);
    Blocker blocker;
    auto* work = CreateThreadpoolWork(hold_lane, &blocker, &environment);
    DestroyThreadpoolEnvironment(&environment);
    CHECK(work);
    SubmitThreadpoolWork(work);
    CHECK(blocker.entered.get_future().wait_for(10s) == std::future_status::ready);
    {
        const auto unexpected = [](void*) -> std::int64_t { CHECK(false); return 0; };
        Fixture f({unexpected, nullptr, pool});
        f.prepare();
        f.producer.arm(0);
        until([&] { return f.producer.submitted(); });
        CHECK(!f.producer.delivered() && f.registry.progress().in_flight == 0);
        f.producer.request_stop();
        f.producer.request_stop();
        f.close();
        CHECK(!f.producer.pump());
        CHECK(f.queue.progress().producers == 1);
        f.consume(true, 0);
        blocker.resume.set_value();
        f.finish();
        CHECK(!f.producer.delivered());
    }
    WaitForThreadpoolWorkCallbacks(work, FALSE);
    CloseThreadpoolWork(work);
    CloseThreadpool(pool);
}

void test_owned_value_and_slot_reuse() {
    CallbackRegistry registry(91, 1);
    CompletionQueue queue(91, 1);
    ExecutionGate gate(91, 2);
    CompletionTicket previous{};
    CallbackToken old{};
    for (std::uint32_t cycle = 0; cycle < 32; ++cycle) {
        // Two deterministic orderings, then a real cancel/delivery race.
        const bool complete_first = cycle % 3 == 0;
        const bool cancel_first = cycle % 3 == 1;
        const auto value = cycle % 2 ? INT32_MIN : INT32_MAX;
        TimerOptions options{};
        options.value = value;
        TimerProducer producer(registry, queue, gate, options);
        options.value = 0;
        const auto ticket = queue.submit({cycle + 1, 1, 1, 0, 0, 17});
        Lease continuation{};
        CHECK(gate.try_reserve({}, continuation));
        producer.prepare(ticket, {});
        CHECK(!registry.dispatch(old, 0) && !queue.cancel(previous));
        CHECK(!queue.confirm_stopped(previous) && !registry.confirm_revoked(old));
        producer.arm(cancel_first ? UINT32_MAX : 0);
        if (complete_first) {
            until([&] { return producer.delivered(); });
        }
        const bool canceled = queue.cancel(ticket);
        CHECK((!complete_first || !canceled) && (!cancel_first || canceled));
        producer.request_stop();
        CHECK(!queue.cancel(ticket));
        CompletionItem item{};
        CHECK(queue.advance(Clock::now() + 1s, item) == PumpResult::Work);
        CHECK(item.action == CompletionAction::Resume && item.canceled == canceled);
        CHECK(item.value == (canceled ? 0 : value));
        CHECK(gate.try_resume(continuation, canceled ? ReturnMode::Cleanup : ReturnMode::Continue));
        CHECK(queue.begin_resume(ticket));
        continuation = gate.block(continuation, {});
        queue.finish(item);
        until([&] { return producer.pump(); });
        CHECK(queue.advance(Clock::now() + 1s, item) == PumpResult::Work);
        CHECK(item.action == CompletionAction::Release && item.ticket.serial == ticket.serial);
        CHECK(gate.try_resume(continuation, ReturnMode::Cleanup));
        queue.finish(item);
        gate.leave(continuation);
        CHECK(!queue.progress().live && !registry.progress().registrations);
        CHECK(!gate.progress().blocked && !gate.progress().executing);
        previous = ticket;
        old = producer.token();
    }
    registry.request_close();
    queue.request_close();
    gate.request_close();
    CompletionItem item{};
    CompletionReport report{};
    CHECK(queue.advance(Clock::now() + 1s, item, &report, sizeof(report)) == PumpResult::Closed);
    CHECK(registry.progress().drained() && gate.try_finish_close());
}

void test_fallback_teardown() {
    // No VM resources in this test. Destroy just the native source before
    // asynchronous stop has necessarily finished, including pending timers.
    std::atomic<unsigned> calls{0};
    const auto count = [](void* state) noexcept { ++*static_cast<std::atomic<unsigned>*>(state); };
    for (int i = 0; i < 32; ++i) {
        pal::WindowsTimer timer(count, &calls, nullptr);
        timer.arm(UINT32_MAX);
        if (i % 2) {
            timer.stop();
        }
    }
    CHECK(calls == 0);
}

void test_failure_and_pre_activation_stop() {
    {
        Fixture f;
        auto stale = f.ticket;
        ++stale.context;
        expect(Error::StaleHandle, [&] { f.producer.prepare(stale, {}); });
        CHECK(f.queue.progress().producers == 1 && !f.queue.progress().ready);
        f.prepare();
        f.producer.arm(UINT32_MAX);
        f.close();
        CHECK(!f.producer.pump());
        f.consume(true, 0);
        f.finish();
        CHECK(!f.producer.delivered());
    }
    {
        Fixture f;
        CallbackRegistry wrong(58, 1);
        TimerProducer mismatch(wrong, f.queue, f.gate);
        expect(Error::BadArgument, [&] { mismatch.prepare(f.ticket, {}); });
        CHECK(mismatch.pump() && !wrong.progress().registrations);
        CHECK(f.gate.progress().blocked == 1);
        f.close();
        f.consume(true, 0);
        CompletionItem item{};
        CHECK(f.queue.advance(Clock::now() + 1s, item) == PumpResult::Work);
        CHECK(item.action == CompletionAction::Release);
        CHECK(f.gate.try_resume(f.continuation, ReturnMode::Cleanup));
        f.queue.finish(item);
        f.gate.leave(f.continuation);
        CompletionReport report{};
        CHECK(f.queue.advance(Clock::now() + 1s, item, &report, sizeof(report)) == PumpResult::Closed);
        CHECK(f.gate.try_finish_close());
    }
    {
        Fixture f;
        expect(Error::BadArgument, [&] { f.producer.prepare(f.ticket, {nullptr, 1}); });
        CHECK(f.registry.progress().registrations == 0 && f.gate.progress().blocked == 1);
        f.close();
        f.consume(true, 0);
        f.finish();
    }
    {
        Fixture f;
        f.prepare();
        f.close();
        expect(Error::WrongState, [&] { f.producer.arm(0); });
        CHECK(!f.producer.pump());
        f.consume(true, 0);
        f.finish();
    }
    {
        const auto fail = [](void*) -> std::int64_t { throw 5; };
        Fixture f({fail});
        f.prepare();
        f.producer.arm(0);
        until([&] { return f.producer.delivered(); });
        CHECK(f.queue.progress().faulted && !f.queue.progress().ready);
        f.gate.fault();
        f.close();
        f.finish(true);
    }
}

}  // namespace

int main() {
    static_assert(timer_supported, "requires Windows x64 timers");
    test_real_delivery();
    test_running_callback();
    test_real_backlog();
    test_failure_and_pre_activation_stop();
    test_owned_value_and_slot_reuse();
    test_fallback_teardown();
    std::puts("Windows timer producer OK: delivery, backlog, cancellation, deadline, cleanup, fault");
}
