#include "threading/execution_gate.h"

#include "base/kernel.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <thread>

namespace {

using namespace novaclr::threading;
using namespace std::chrono_literals;
using novaclr::Error;
using novaclr::Failure;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "execution gate assertion at line %d\n", line);
        std::abort();
    }
}

#define CHECK(test) check((test), __LINE__)

template<class Action>
void rejects(Error expected, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        CHECK(failure.code == expected);
        return;
    }
    CHECK(false);
}

// Rendezvous determine ordering. Deadlines only detect hangs.
class Signal {
public:
    void send() { promise_.set_value(); }
    void wait() { CHECK(future_.wait_for(10s) == std::future_status::ready); }

private:
    std::promise<void> promise_;
    std::future<void> future_ = promise_.get_future();
};

void await_gathering(ExecutionGate& gate) {
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    while (gate.progress().phase != PausePhase::Gathering) {
        CHECK(std::chrono::steady_clock::now() < deadline);
        std::this_thread::yield();
    }
}

struct Root {
    std::uintptr_t address;
    std::uint64_t generation;
};

void check_single_root(const RootBatch* batches, std::size_t count, const Root& expected) {
    std::size_t found = 0;
    for (std::size_t i = 0; i < count; ++i) {
        if (batches[i].count) {
            CHECK(batches[i].count == 1);
            CHECK(batches[i].data == &expected);
            const auto& value = *static_cast<const Root*>(batches[i].data);
            CHECK(value.address == expected.address && value.generation == expected.generation);
            ++found;
        }
    }
    CHECK(found == 1);
}

void unexpected_scan(const RootBatch*, std::size_t, void*) {
    CHECK(false);
}

void test_blocked_return_while_scanning() {
    ExecutionGate gate(9, 2);
    struct Run {
        ExecutionGate& gate;
        Signal blocked, scanning, confirmed, released;
        Root root{0x1120, 35};
        unsigned scans = 0;
    } run{gate, {}, {}, {}, {}};
    std::thread worker([&] {
        Lease current;
        CHECK(gate.try_enter(current));
        CHECK(!gate.try_enter(current));
        CHECK(!gate.pause_for(0ms, unexpected_scan, nullptr));
        const Lease ticket = gate.block(current, {&run.root, 1});
        CHECK(!gate.try_resume(current, ReturnMode::Continue));
        run.blocked.send();
        run.scanning.wait();
        // A native completion can be acknowledged but cannot take the root.
        CHECK(!gate.try_resume(ticket, ReturnMode::Continue));
        CHECK(!gate.try_resume(ticket, ReturnMode::Cleanup));
        gate.request_close();
        CHECK(!gate.try_finish_close());
        run.confirmed.send();
        run.released.wait();
        CHECK(gate.try_resume(ticket, ReturnMode::Continue));
        CHECK(!gate.try_resume(ticket, ReturnMode::Continue));
        CHECK(run.root.generation == 35);
        run.root = {};
        gate.leave(ticket);
        CHECK(!gate.try_resume(ticket, ReturnMode::Continue));
    });
    run.blocked.wait();
    CHECK(gate.progress().blocked == 1);
    CHECK(gate.pause_for(0ms, [](const RootBatch* batches, std::size_t count, void* state) {
        auto& test = *static_cast<Run*>(state);
        ++test.scans;
        CHECK(test.gate.progress().phase == PausePhase::Scanning);
        Lease fresh;
        CHECK(!test.gate.try_enter(fresh));
        CHECK(!test.gate.try_reserve({}, fresh));
        CHECK(!test.gate.pause_for(0ms, unexpected_scan, nullptr));
        test.scanning.send();
        test.confirmed.wait();
        CHECK(test.gate.progress().closing);
        CHECK(!test.gate.try_finish_close());
        ExecutionGate::Access access(test.gate);
        CHECK(static_cast<bool>(access));
        check_single_root(batches, count, test.root);
    }, &run));
    CHECK(run.scans == 1);
    CHECK(!gate.try_finish_close());
    Lease fresh;
    CHECK(!gate.try_enter(fresh));
    run.released.send();
    worker.join();
    CHECK(gate.try_finish_close());
    CHECK(!gate.try_finish_close());
    CHECK(!gate.pause_for(0ms, unexpected_scan, nullptr));
}

void test_timeout_then_stale_acknowledgement() {
    ExecutionGate gate(8, 3);
    struct Run {
        ExecutionGate& gate;
        Root root{0x250, 471};
        bool scanned = false;
    } run{gate};
    Signal running, start;
    Lease ticket;
    std::thread worker([&] {
        CHECK(gate.try_enter(ticket));
        running.send();
        start.wait();
        await_gathering(gate);
        CHECK(gate.poll(ticket, {}, 1) == PollResult::StaleEpoch);
        const auto now = gate.progress();
        CHECK(now.epoch == 2 && now.executing == 1 && now.parked == 0);
        CHECK(gate.poll(ticket, {&run.root, 1}, 2) == PollResult::Continue);
        CHECK(run.scanned);
        gate.leave(ticket);
    });
    running.wait();
    rejects(Error::WrongState, [&] { gate.leave(ticket); });
    CHECK(!gate.pause_for(0ms, unexpected_scan, nullptr));
    const auto cancelled = gate.progress();
    CHECK(cancelled.epoch == 1 && cancelled.phase == PausePhase::Idle);
    CHECK(cancelled.executing == 1 && !cancelled.parked);
    start.send();
    CHECK(gate.pause_for(10s, [](const RootBatch* roots, std::size_t count, void* state) {
        auto& test = *static_cast<Run*>(state);
        const auto paused = test.gate.progress();
        CHECK(paused.epoch == 2 && paused.parked == 1 && !paused.executing);
        check_single_root(roots, count, test.root);
        CHECK(!test.scanned);
        test.scanned = true;
    }, &run));
    worker.join();
    CHECK(gate.progress().executing == 0 && gate.progress().parked == 0);
}

void test_cleanup_and_generation() {
    ExecutionGate gate(1, 1), replacement(2, 1);
    Lease first, other, next;
    rejects(Error::BadArgument, [&] { gate.try_reserve({nullptr, 1}, first); });
    CHECK(gate.try_reserve({}, first));
    CHECK(!gate.try_reserve({}, next) && !next.serial);
    CHECK(replacement.try_reserve({}, other));
    CHECK(!replacement.try_resume(first, ReturnMode::Continue));
    CHECK(replacement.try_resume(other, ReturnMode::Cleanup));
    replacement.leave(other);
    CHECK(gate.try_resume(first, ReturnMode::Continue));
    gate.leave(first);
    CHECK(gate.try_reserve({}, next));
    CHECK(first.slot == next.slot && first.serial != next.serial);
    CHECK(!gate.try_resume(first, ReturnMode::Cleanup));
    gate.request_close();
    gate.fault();
    CHECK(!gate.try_resume(next, ReturnMode::Continue));
    CHECK(gate.try_resume(next, ReturnMode::Cleanup));
    CHECK(gate.poll(next, {}) == PollResult::Cleanup);
    CHECK(!gate.try_finish_close());
    gate.leave(next);
    CHECK(gate.try_finish_close());
    CHECK(gate.progress().faulted);
    rejects(Error::StaleHandle, [&] { gate.leave(next); });
}

void test_failed_scan_keeps_cleanup_available() {
    ExecutionGate gate(5, 1);
    Lease ticket;
    CHECK(gate.try_reserve({}, ticket));
    rejects(Error::InternalError, [&] {
        gate.pause_for(0ms, [](const RootBatch*, std::size_t, void*) {
            throw Failure{Error::InternalError, "collector failed"};
        }, nullptr);
    });
    const auto after = gate.progress();
    CHECK(after.phase == PausePhase::Idle && after.faulted && after.blocked == 1);
    CHECK(!gate.try_resume(ticket, ReturnMode::Continue));
    CHECK(gate.try_resume(ticket, ReturnMode::Cleanup));
    gate.leave(ticket);
    gate.request_close();
    CHECK(gate.try_finish_close());
}

void test_access_cannot_park() {
    ExecutionGate gate(4, 2);
    Lease owner;
    CHECK(gate.try_enter(owner));
    rejects(Error::WrongState, [&] { ExecutionGate::Access not_collector(gate); });
    rejects(Error::WrongState, [&] {
        ExecutionGate::Access lock(gate, owner);
        CHECK(static_cast<bool>(lock));
        gate.poll(owner, {});
    });
    CHECK(gate.progress().executing == 1);
    Signal ready, failed_access;
    std::atomic<bool> held{false}, attempted{false};
    int value = 0;
    struct Run {
        ExecutionGate& gate;
        Root operand{0x400, 54};
        unsigned evaluations = 0;
        bool scanned = false;
    } run{gate};
    std::thread collector([&] {
        failed_access.wait();
        CHECK(gate.pause_for(10s, [](const RootBatch* batches, std::size_t count, void* state) {
            auto& test = *static_cast<Run*>(state);
            CHECK(test.gate.progress().parked == 2);
            CHECK(test.evaluations == 1);
            check_single_root(batches, count, test.operand);
            ExecutionGate::Access access(test.gate);
            CHECK(static_cast<bool>(access));
            test.scanned = true;
        }, &run));
    });
    std::thread contender([&] {
        Lease current;
        CHECK(gate.try_enter(current));
        const auto* operand = &run.operand;
        ++run.evaluations;
        ready.send();
        while (!held.load()) {
            std::this_thread::yield();
        }
        {
            ExecutionGate::Access access(gate, current);
            CHECK(!access);
        }
        attempted.store(true);
        failed_access.send();
        await_gathering(gate);
        CHECK(gate.poll(current, {operand, 1}) == PollResult::Continue);
        CHECK(run.scanned);
        {
            ExecutionGate::Access access(gate, current);
            CHECK(static_cast<bool>(access));
            CHECK(value == 17);
            ++value;
        }
        gate.leave(current);
    });
    ready.wait();
    {
        ExecutionGate::Access access(gate, owner);
        CHECK(static_cast<bool>(access));
        value = 17;
        held.store(true);
        // Test-only preemption point. Do not take a second lock, enter a
        // condition wait or call into the gate while this access is live.
        while (!attempted.load()) {
        }
    }
    await_gathering(gate);
    CHECK(gate.poll(owner, {}) == PollResult::Continue);
    gate.leave(owner);
    contender.join();
    collector.join();
    CHECK(value == 18 && run.evaluations == 1);
}

}  // namespace

int main() {
    test_blocked_return_while_scanning();
    test_timeout_then_stale_acknowledgement();
    test_cleanup_and_generation();
    test_failed_scan_keeps_cleanup_available();
    test_access_cannot_park();
    std::puts("Execution gate OK");
    return 0;
}
