#include "threading/coordinator.h"
#include "threading/monitor.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <thread>

namespace {

using namespace novaclr::threading;
using namespace std::chrono_literals;

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "monitor failed at line %d: %s\n", __LINE__, #expr); \
        std::abort(); \
    } \
} while (0)

const char* result_name(MonitorResult result) {
    switch (result) {
        case MonitorResult::Ok: return "ok";
        case MonitorResult::Timeout: return "timeout";
        case MonitorResult::NotOwner: return "SynchronizationLockException";
        case MonitorResult::InvalidTimeout: return "ArgumentOutOfRangeException";
        case MonitorResult::Interrupted: return "ThreadInterruptedException";
        case MonitorResult::RecursionLimit: return "recursion limit";
    }
    std::abort();
}

void report(const char* name, MonitorResult result) {
    std::printf("%s %s\n", name, result_name(result));
}

void test_timeouts_and_ownership() {
    Monitor gate;
    CHECK(gate.try_enter() == MonitorResult::Ok);
    CHECK(gate.try_enter() == MonitorResult::Ok);
    report("recursive", gate.try_enter(0));
    report("invalid-enter", gate.try_enter(-2));
    report("invalid-wait", gate.wait(-2));
    CHECK(gate.pulse() == MonitorResult::Ok);
    CHECK(gate.pulse_all() == MonitorResult::Ok);
    report("empty", gate.wait(0));
    const auto started = std::chrono::steady_clock::now();
    report("finite", gate.wait(10));
    CHECK(std::chrono::steady_clock::now() - started >= 10ms);
    std::thread outsider([&] {
        CHECK(!gate.is_entered());
        report("busy", gate.try_enter(0));
        const auto attempted = std::chrono::steady_clock::now();
        report("busy-timed", gate.try_enter(10));
        CHECK(std::chrono::steady_clock::now() - attempted >= 10ms);
        report("exit", gate.exit());
        report("wait", gate.wait(0));
        report("pulse", gate.pulse());
        report("all", gate.pulse_all());
    });
    outsider.join();
    for (int i = 0; i < 3; ++i) {
        CHECK(gate.exit() == MonitorResult::Ok);
        std::printf("release-%d %d\n", i, gate.is_entered() ? 1 : 0);
    }
}

void test_contended_increments() {
    Monitor gate;
    std::array<std::thread, 4> workers;
    std::promise<void> start;
    const auto ready = start.get_future().share();
    int count = 0;
    for (auto& worker : workers) {
        worker = std::thread([&, ready] {
            ready.wait();
            for (int i = 0; i < 512; ++i) {
                CHECK(gate.try_enter(30000) == MonitorResult::Ok);
                ++count;
                CHECK(gate.exit() == MonitorResult::Ok);
            }
        });
    }
    start.set_value();
    for (auto& worker : workers) {
        worker.join();
    }
    CHECK(count == 2048);
}

void test_pulses() {
    Monitor gate;
    std::array<std::thread, 3> workers;
    std::array<std::promise<void>, 3> ready;
    std::promise<void> resumed;
    int mask = 0;
    for (std::size_t i = 0; i < workers.size(); ++i) {
        workers[i] = std::thread([&, i] {
            CHECK(gate.try_enter() == MonitorResult::Ok);
            CHECK(gate.try_enter() == MonitorResult::Ok);
            ready[i].set_value();
            CHECK(gate.wait(i == 0 ? -1 : 30000) == MonitorResult::Ok);
            CHECK(gate.exit() == MonitorResult::Ok);
            CHECK(gate.is_entered());
            const bool first = mask == 0;
            mask |= 1 << i;
            if (first) {
                resumed.set_value();
            }
            CHECK(gate.exit() == MonitorResult::Ok);
            CHECK(!gate.is_entered());
        });
        CHECK(ready[i].get_future().wait_for(30s) == std::future_status::ready);
        // Entering after the handshake proves the worker released both levels.
        CHECK(gate.try_enter(30000) == MonitorResult::Ok);
        CHECK(gate.exit() == MonitorResult::Ok);
    }
    CHECK(gate.try_enter() == MonitorResult::Ok);
    CHECK(gate.pulse() == MonitorResult::Ok);
    std::printf("held %d\n", mask);
    CHECK(gate.exit() == MonitorResult::Ok);
    CHECK(resumed.get_future().wait_for(30s) == std::future_status::ready);
    CHECK(gate.try_enter() == MonitorResult::Ok);
    std::printf("one %d\n", mask);
    CHECK(gate.pulse_all() == MonitorResult::Ok);
    CHECK(gate.exit() == MonitorResult::Ok);
    for (auto& worker : workers) {
        worker.join();
    }
    std::printf("all-done %d\n", mask);
}

void test_interruptions() {
    Monitor gate;
    std::thread pending([&] {
        CHECK(gate.try_enter() == MonitorResult::Ok);
        const auto self = Monitor::interrupt_target();
        CHECK(self.interrupt());
        CHECK(self.interrupt());
        const auto recurse = gate.try_enter(0);
        const auto wait = gate.wait(50);
        CHECK(gate.exit() == MonitorResult::Ok);
        const auto again = gate.wait(0);
        CHECK(self.interrupt());
        const auto invalid = gate.wait(-2);
        const auto zero = gate.wait(0);
        const auto finite = gate.wait(10);
        CHECK(gate.exit() == MonitorResult::Ok);
        std::printf("pre-interrupt %s %s %s\n", result_name(recurse), result_name(wait), result_name(again));
        std::printf("zero-interrupt %s %s %s\n", result_name(invalid), result_name(zero), result_name(finite));
    });
    pending.join();

    CHECK(gate.try_enter() == MonitorResult::Ok);
    std::thread contender([&] {
        CHECK(Monitor::interrupt_target().interrupt());
        const auto immediate = gate.try_enter(0);
        const auto blocked = gate.try_enter(1000);
        const auto again = gate.try_enter(10);
        std::printf("enter-interrupt %s %s %s %d\n", result_name(immediate), result_name(blocked),
                    result_name(again), gate.is_entered() ? 1 : 0);
    });
    contender.join();
    CHECK(gate.exit() == MonitorResult::Ok);

    std::promise<Monitor::InterruptTarget> target;
    std::promise<void> retry;
    std::thread worker([&] {
        CHECK(gate.try_enter() == MonitorResult::Ok);
        CHECK(gate.try_enter() == MonitorResult::Ok);
        target.set_value(Monitor::interrupt_target());
        const auto interrupted = gate.wait(30000);
        CHECK(gate.is_entered());
        CHECK(gate.exit() == MonitorResult::Ok);
        std::printf("wait-interrupt %s %d\n", result_name(interrupted), gate.is_entered() ? 1 : 0);
        retry.set_value();
        const auto resumed = gate.wait(30000);
        CHECK(gate.exit() == MonitorResult::Ok);
        std::printf("after-interrupt %s %d\n", result_name(resumed), gate.is_entered() ? 1 : 0);
    });
    const auto handle = target.get_future().get();
    CHECK(gate.try_enter(30000) == MonitorResult::Ok);
    CHECK(handle.interrupt());
    CHECK(gate.exit() == MonitorResult::Ok);
    CHECK(retry.get_future().wait_for(30s) == std::future_status::ready);
    CHECK(gate.try_enter(30000) == MonitorResult::Ok);
    CHECK(gate.pulse() == MonitorResult::Ok);
    CHECK(gate.exit() == MonitorResult::Ok);
    worker.join();
    CHECK(!handle.interrupt());
}

void test_waiting_worker_keeps_roots(bool interrupt) {
    Coordinator group;
    Monitor gate;
    std::promise<Monitor::InterruptTarget> published;
    const Roots live{13, 29};
    std::thread worker([&] {
        ScopedAttachment attachment(group);
        CHECK(attachment.status() == Status::Ok);
        const Ticket ticket = attachment.ticket();
        CHECK(group.enter(ticket, Access::Write) == Status::Ok);
        CHECK(gate.try_enter(0) == MonitorResult::Ok);
        CHECK(group.yield(ticket, live) == Status::Ok);
        published.set_value(Monitor::interrupt_target());
        CHECK(gate.wait(30000) == (interrupt ? MonitorResult::Interrupted : MonitorResult::Ok));
        CHECK(gate.is_entered());
        CHECK(!group.has_access(ticket, Access::Read));
        CHECK(group.resume(ticket) == Status::Ok);
        CHECK(group.has_access(ticket, Access::Write));
        CHECK(gate.exit() == MonitorResult::Ok);
        CHECK(group.leave(ticket) == Status::Ok);
    });
    const auto target = published.get_future().get();
    CHECK(gate.try_enter(30000) == MonitorResult::Ok);
    CHECK(group.collect(1s, [&](const Roots& roots) { return roots == live; }) == Status::Ok);
    if (interrupt) {
        CHECK(target.interrupt());
    } else {
        CHECK(gate.pulse() == MonitorResult::Ok);
    }
    CHECK(gate.exit() == MonitorResult::Ok);
    worker.join();
    CHECK(group.collect(1s, [](const Roots& roots) { return roots.empty(); }) == Status::Ok);
    CHECK(group.close() == Status::Ok);
}

}  // namespace

int main() {
    test_timeouts_and_ownership();
    test_contended_increments();
    test_pulses();
    test_interruptions();
    test_waiting_worker_keeps_roots(false);
    test_waiting_worker_keeps_roots(true);
    return 0;
}
