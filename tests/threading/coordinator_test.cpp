#include "threading/coordinator.h"

#include "gc/heap.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <future>
#include <iostream>
#include <thread>

namespace {

using namespace novaclr::threading;
using namespace std::chrono_literals;

#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << "TEST-009 failed at line " << __LINE__ << ": " #condition << std::endl; \
    std::exit(1); \
} } while (false)

void test_attachment_generation() {
    Coordinator group;
    Ticket first = 0;
    CHECK(!group.has_access(first, Access::Read));
    CHECK(group.attach(first) == Status::Ok);
    Ticket other = 37;
    CHECK(group.attach(other) == Status::Invalid);
    CHECK(other == 37);
    CHECK(group.detach(first) == Status::Ok);
    CHECK(group.detach(first) == Status::Invalid);
    CHECK(group.attach(other) == Status::Ok);
    CHECK(other != first);
    CHECK(group.enter(first, Access::Write) == Status::Invalid);
    CHECK(group.enter(other, Access::Read) == Status::Ok);
    CHECK(group.enter(other, Access::Read) == Status::Invalid);
    CHECK(group.collect(0ms, [](const Roots&) { return true; }) == Status::Invalid);
    CHECK(group.leave(other) == Status::Ok);
    CHECK(group.detach(other) == Status::Ok);
    CHECK(group.close() == Status::Ok);
}

void test_waiting_root_survives_collection_and_drain() {
    Coordinator group;
    novaclr::gc::Heap heap;
    Ticket owner = 0;
    CHECK(group.attach(owner) == Status::Ok);
    CHECK(group.enter(owner, Access::Write) == Status::Ok);
    std::promise<void> rejected;
    std::promise<void> grant;
    std::promise<void> waiting;
    std::promise<void> wake;
    std::thread worker([&] {
        Ticket ticket = 0;
        CHECK(group.attach(ticket) == Status::Ok);
        CHECK(group.enter(ticket, Access::Write) == Status::Conflict);
        CHECK(group.enter(ticket, Access::Read) == Status::Conflict);
        CHECK(!group.has_access(ticket, Access::Write));
        rejected.set_value();
        CHECK(grant.get_future().wait_for(10s) == std::future_status::ready);
        CHECK(group.enter(ticket, Access::Write) == Status::Ok);
        CHECK(group.has_access(ticket, Access::Write));
        const auto object = heap.allocate(sizeof(std::int32_t));
        CHECK(object != 0 && heap.write_i32(object, 0, 719));
        CHECK(heap.allocate(sizeof(std::int32_t)) != 0);  // Unrooted control.
        Roots roots{object};
        CHECK(group.yield(ticket, roots) == Status::Ok);
        roots[0] = 0;  // The host can reuse its temporary buffer.
        CHECK(!group.has_access(ticket, Access::Read));
        CHECK(!group.has_access(ticket, Access::Write));
        CHECK(group.detach(ticket) == Status::Invalid);
        CHECK(group.leave(ticket) == Status::Invalid);
        CHECK(group.close() == Status::Invalid);
        waiting.set_value();
        CHECK(wake.get_future().wait_for(10s) == std::future_status::ready);
        CHECK(group.resume(ticket) == Status::Ok);
        CHECK(group.has_access(ticket, Access::Write));
        std::int32_t value = -1;
        CHECK(heap.read_i32(object, 0, value) && value == 719);
        CHECK(group.leave(ticket) == Status::Ok);
        CHECK(group.enter(ticket, Access::Write) == Status::Closing);
        CHECK(group.detach(ticket) == Status::Ok);
    });
    CHECK(rejected.get_future().wait_for(10s) == std::future_status::ready);
    CHECK(group.leave(owner) == Status::Ok);
    grant.set_value();
    CHECK(waiting.get_future().wait_for(10s) == std::future_status::ready);
    CHECK(group.enter(owner, Access::Write) == Status::Ok);
    CHECK(group.leave(owner) == Status::Ok);
    CHECK(group.detach(owner) == Status::Ok);
    CHECK(group.collect(1s, [&](const Roots& roots) {
        CHECK(roots.size() == 1);
        CHECK(heap.collect(roots));
        return heap.live_count() == 1 && heap.alive(roots[0]);
    }) == Status::Ok);
    CHECK(group.close() == Status::Conflict);
    Ticket sentinel = 43;
    CHECK(group.attach(sentinel) == Status::Closing && sentinel == 43);
    wake.set_value();
    worker.join();
    CHECK(group.collect(1s, [&](const Roots& roots) {
        return roots.empty() && heap.collect(roots) && heap.live_count() == 0;
    }) == Status::Ok);
    CHECK(group.close() == Status::Ok);
    CHECK(group.close() == Status::Invalid);
}

void test_reader_conflicts_and_cooperative_stop() {
    Coordinator group;
    Ticket owner = 0;
    CHECK(group.attach(owner) == Status::Ok);
    std::promise<Ticket> running;
    std::promise<void> start_polling;
    std::atomic<bool> visited{false};
    std::thread worker([&] {
        Ticket ticket = 0;
        CHECK(group.attach(ticket) == Status::Ok);
        CHECK(group.enter(ticket, Access::Read) == Status::Ok);
        CHECK(group.has_access(ticket, Access::Read));
        CHECK(!group.has_access(ticket, Access::Write));
        running.set_value(ticket);
        CHECK(start_polling.get_future().wait_for(10s) == std::future_status::ready);
        const Roots roots{11, 29};
        while (!visited.load()) {
            CHECK(group.safepoint(ticket, roots) == Status::Ok);
            std::this_thread::yield();
        }
        CHECK(group.has_access(ticket, Access::Read));
        CHECK(group.leave(ticket) == Status::Ok);
        CHECK(group.detach(ticket) == Status::Ok);
    });
    auto active = running.get_future();
    CHECK(active.wait_for(10s) == std::future_status::ready);
    const Ticket foreign = active.get();
    CHECK(!group.has_access(foreign, Access::Read));
    CHECK(group.leave(foreign) == Status::Invalid);
    CHECK(group.enter(owner, Access::Write) == Status::Conflict);
    CHECK(group.enter(owner, Access::Read) == Status::Ok);
    CHECK(group.yield(owner, {7}) == Status::Ok);
    CHECK(group.collect(0ms, [&](const Roots&) {
        visited = true;
        return true;
    }) == Status::Timeout);
    CHECK(!visited);
    start_polling.set_value();
    CHECK(group.collect(5s, [&](const Roots& roots) {
        Roots sorted = roots;
        std::sort(sorted.begin(), sorted.end());
        CHECK(sorted == Roots({7, 11, 29}));
        CHECK(group.resume(owner) == Status::Conflict);
        CHECK(group.close() == Status::Invalid);
        visited = true;
        return true;
    }) == Status::Ok);
    worker.join();
    CHECK(group.resume(owner) == Status::Ok);
    CHECK(group.leave(owner) == Status::Ok);
    CHECK(group.enter(owner, Access::Write) == Status::Ok);
    CHECK(group.leave(owner) == Status::Ok);
    CHECK(group.detach(owner) == Status::Ok);
    CHECK(group.close() == Status::Ok);
}

void test_failed_visit_releases_pause() {
    Coordinator group;
    Ticket ticket = 0;
    CHECK(group.attach(ticket) == Status::Ok);
    CHECK(group.enter(ticket, Access::Write) == Status::Ok);
    CHECK(group.yield(ticket, {17}) == Status::Ok);
    CHECK(group.collect(1s, [&](const Roots&) {
        CHECK(group.resume(ticket) == Status::Conflict);
        return false;
    }) == Status::CollectionFailed);
    struct Failure {};
    try {
        (void)group.collect(1s, [](const Roots& roots) -> bool {
            CHECK(roots == Roots{17});
            throw Failure{};
        });
        CHECK(false);
    } catch (const Failure&) {
        CHECK(group.resume(ticket) == Status::Ok);
    }
    CHECK(group.leave(ticket) == Status::Ok);
    CHECK(group.detach(ticket) == Status::Ok);
    CHECK(group.close() == Status::Ok);
}

void test_worker_exit_records_only_unbalanced_scopes() {
    Coordinator group;
    {
        ScopedAttachment normal(group);
        CHECK(normal.status() == Status::Ok);
        ScopedAttachment duplicate(group);
        CHECK(duplicate.status() == Status::Invalid && duplicate.ticket() == 0);
        CHECK(group.enter(normal.ticket(), Access::Read) == Status::Ok);
        CHECK(group.leave(normal.ticket()) == Status::Ok);
    }
    CHECK(group.last_abnormal_exit().count == 0);
    Ticket abandoned = 0;
    std::thread worker([&] {
        ScopedAttachment scope(group);
        CHECK(scope.status() == Status::Ok);
        abandoned = scope.ticket();
        CHECK(group.enter(abandoned, Access::Write) == Status::Ok);
        // Simulate a worker returning early without leaving the invocation.
    });
    worker.join();
    const auto exit = group.last_abnormal_exit();
    CHECK(exit.count == 1 && exit.ticket == abandoned && exit.state == State::Running);
    CHECK(!exit.unwinding && exit.root_count == 0);
    ScopedAttachment blocked(group);
    CHECK(blocked.status() == Status::Closing);
    CHECK(group.close() == Status::Ok);
}

}  // namespace

int main() {
    test_attachment_generation();
    test_waiting_root_survives_collection_and_drain();
    test_reader_conflicts_and_cooperative_stop();
    test_failed_visit_releases_pause();
    test_worker_exit_records_only_unbalanced_scopes();
    std::cout << "TEST-009 OK\n";
}
