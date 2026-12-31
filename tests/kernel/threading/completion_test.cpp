#include "threading/completion_queue.h"

#include <atomic>
#include <cstdio>
#include <future>
#include <thread>

namespace {

using namespace novaclr::threading;
using novaclr::Error;
using novaclr::Failure;

constexpr auto later = CompletionQueue::Deadline::max();
constexpr auto expired = CompletionQueue::Deadline::min();

void require(bool condition, int line) {
    if (!condition) {
        throw line;
    }
}

#define CHECK(condition) require((condition), __LINE__)

template <typename Action>
bool rejects(Error expected, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        return failure.code == expected;
    }
    return false;
}

Continuation work(std::uint64_t request) {
    return {request, 102, 103, 104, 105, 400};
}

void test_cancel_before_late_producer() {
    CompletionQueue queue(11, 1);
    const auto ticket = queue.submit(work(7));
    CHECK(rejects(Error::LimitExceeded, [&] { queue.submit(work(8)); }));
    std::promise<void> entered;
    std::promise<void> resume;
    auto release = resume.get_future();
    auto main_ready = entered.get_future();
    bool late_won = true;
    std::thread producer([&] {
        auto access = queue.enter(ticket);
        entered.set_value();
        release.wait();
        late_won = access.complete(98);
    });
    main_ready.wait();
    CompletionItem item{};
    CompletionReport report{};
    bool canceled = queue.cancel(ticket);
    queue.request_close();
    bool delivered = queue.advance(later, item) == PumpResult::Work &&
                     item.action == CompletionAction::Resume && item.canceled &&
                     queue.begin_resume(item.ticket);
    if (delivered) {
        queue.finish(item);
    }
    auto pending = queue.advance(later, item);
    auto held = queue.progress();
    bool confirmed = queue.confirm_stopped(ticket);
    auto in_flight = queue.progress();
    auto timeout = queue.advance(expired, item, &report, sizeof(report));
    auto still_held = queue.advance(later, item);
    resume.set_value();
    producer.join();
    CHECK(canceled && delivered && !late_won && pending == PumpResult::Pending);
    CHECK(confirmed && held.producers == 1 && in_flight.producers == 1);
    CHECK(timeout == PumpResult::TimedOut && still_held == PumpResult::Pending);
    CHECK(queue.advance(later, item) == PumpResult::Work);
    CHECK(item.action == CompletionAction::Release && item.continuation.root == 102);
    queue.finish(item);
    CHECK(queue.advance(later, item, &report, sizeof(report)) == PumpResult::Closed);
    CHECK(!report.faulted && !queue.cancel(ticket));
}

void test_successor_and_delivery_order() {
    CompletionQueue queue(12, 3);
    auto first = queue.submit(work(1));
    auto second = queue.submit(work(2));
    CHECK(queue.enter(second).complete(32));
    CHECK(!queue.cancel(second));
    CHECK(queue.enter(first).complete(31));
    CHECK(queue.confirm_stopped(second));
    CHECK(!queue.enter(second).complete(33));
    CompletionItem item{};
    CHECK(queue.advance(expired, item) == PumpResult::TimedOut);
    CHECK(queue.advance(later, item) == PumpResult::Work);
    CHECK(item.continuation.request == 2 && !item.canceled && item.value == 32);
    CHECK(rejects(Error::WrongState, [&] { queue.finish(item); }));
    CHECK(queue.begin_resume(item.ticket));
    CHECK(rejects(Error::WrongState, [&] { queue.begin_resume(item.ticket); }));
    queue.request_close();
    CHECK(rejects(Error::WrongState, [&] { queue.advance(later, item); }));
    CHECK(rejects(Error::WrongState, [&] { queue.submit(work(3)); }));
    CHECK(rejects(Error::WrongState, [&] { queue.submit(work(4), second); }));
    auto next = item.continuation;
    CHECK(rejects(Error::WrongState, [&] { queue.submit(next, second); }));
    next.budget--;
    next.scheduler = 0;
    auto child = queue.submit(next, second);
    CHECK(rejects(Error::WrongState, [&] { queue.submit(next, second); }));
    CHECK(queue.progress().live == 3);
    auto previous = item;
    queue.finish(item);
    CHECK(queue.confirm_stopped(first));
    CHECK(queue.enter(child).complete(34));
    CHECK(queue.confirm_stopped(child));
    CHECK(queue.advance(later, item) == PumpResult::Work);
    CHECK(item.value == 31 && item.continuation.request == 1);
    CHECK(queue.begin_resume(item.ticket));
    queue.finish(item);
    CHECK(queue.advance(later, item) == PumpResult::Work);
    CHECK(item.action == CompletionAction::Release && item.continuation.request == 2);
    CHECK(rejects(Error::WrongState, [&] { queue.finish(previous); }));
    queue.finish(item);
    CHECK(queue.advance(later, item) == PumpResult::Work);
    CHECK(item.action == CompletionAction::Resume && item.value == 34);
    CHECK(item.continuation.scheduler == 0 && item.continuation.execution_context == 105);
    CHECK(item.continuation.target == 103 && item.continuation.budget == 399);
    CHECK(queue.begin_resume(item.ticket));
    queue.finish(item);
    for (int i = 0; i < 2; ++i) {
        CHECK(queue.advance(later, item) == PumpResult::Work);
        CHECK(item.action == CompletionAction::Release);
        queue.finish(item);
    }
    CompletionReport report{};
    CHECK(queue.advance(later, item, &report, sizeof(report)) == PumpResult::Closed);
}

void test_background_failure_during_close() {
    CompletionQueue queue(13, 3);
    auto posted = queue.submit(work(9));
    auto paused = queue.submit(work(10));
    auto later_fault = queue.submit(work(11));
    CHECK(queue.enter(posted).complete(15));
    CHECK(queue.confirm_stopped(posted));
    queue.request_close();
    CompletionItem item{};
    CompletionReport report{};
    report.request = 77;
    bool first = false;
    bool wrong_thread = false;
    std::thread thread([&] {
        wrong_thread = rejects(Error::WrongState, [&] { queue.advance(later, item); });
        first = queue.enter(paused).fault(Error::InternalError, 42);
    });
    thread.join();
    CHECK(first && wrong_thread);
    CHECK(!queue.enter(later_fault).fault(Error::Unsupported, 23));
    CHECK(!queue.cancel(paused) && !queue.enter(paused).complete(82));
    CHECK(queue.confirm_stopped(paused));
    CHECK(queue.confirm_stopped(later_fault));
    for (int i = 0; i < 3; ++i) {
        CHECK(queue.advance(later, item) == PumpResult::Work);
        CHECK(item.action == CompletionAction::Release);
        queue.finish(item);
    }
    CHECK(queue.advance(later, item, &report, sizeof(report) - 1) == PumpResult::NeedSpace);
    CHECK(report.request == 77 && !queue.progress().closed);
    CHECK(queue.advance(later, item, &report, sizeof(report)) == PumpResult::Closed);
    CHECK(report.faulted && report.error == Error::InternalError && report.request == 10);
    CHECK(report.context == 13 && report.il_offset == 42);
    CHECK(rejects(Error::WrongState, [&] { queue.advance(later, item, &report, sizeof(report)); }));
    CompletionQueue replacement(14, 1);
    auto fresh = replacement.submit(work(9));
    CHECK(!replacement.enter(posted).complete(90) && !replacement.confirm_stopped(posted));
    CHECK(replacement.cancel(fresh) && replacement.confirm_stopped(fresh));
    for (int i = 0; i < 2; ++i) {
        CHECK(replacement.advance(later, item) == PumpResult::Work);
        if (i == 0) {
            CHECK(replacement.begin_resume(item.ticket));
        }
        replacement.finish(item);
    }
    replacement.request_close();
    CHECK(replacement.advance(later, item, &report, sizeof(report)) == PumpResult::Closed);
    CHECK(!report.faulted && report.context == 14);
}

void test_fault_revokes_claim_before_resume() {
    CompletionQueue queue(16, 1);
    auto ticket = queue.submit(work(12));
    CHECK(queue.cancel(ticket));
    CompletionItem item{};
    CHECK(queue.advance(later, item) == PumpResult::Work);
    CHECK(item.action == CompletionAction::Resume && item.canceled);
    auto child = work(12);
    child.budget--;
    CHECK(rejects(Error::WrongState, [&] { queue.submit(child, ticket); }));
    bool failed = false;
    std::thread producer([&] {
        auto visit = queue.enter(ticket);
        failed = !visit.complete(10) && visit.fault(Error::OutOfMemory, 83);
    });
    producer.join();
    CHECK(failed && queue.progress().faulted && !queue.progress().closing);
    CHECK(!queue.begin_resume(ticket));
    queue.finish(item);
    queue.request_close();
    CHECK(queue.advance(later, item) == PumpResult::Pending);
    CHECK(queue.confirm_stopped(ticket));
    CHECK(queue.advance(later, item) == PumpResult::Work);
    CHECK(item.action == CompletionAction::Release);
    queue.finish(item);
    CompletionReport report{};
    CHECK(queue.advance(later, item, &report, sizeof(report)) == PumpResult::Closed);
    CHECK(report.faulted && report.error == Error::OutOfMemory && report.il_offset == 83);
}

void test_cancel_completion_race() {
    CompletionQueue queue(15, 1);
    CompletionTicket old{};
    CompletionItem item{};
    for (int round = 0; round < 64; ++round) {
        auto current = queue.submit(work(21));
        CHECK(!queue.cancel(old) && !queue.enter(old).complete(1));
        std::atomic<int> ready{0};
        bool completed = false;
        std::thread producer([&] {
            auto access = queue.enter(current);
            ++ready;
            while (ready.load() != 2) {
                std::this_thread::yield();
            }
            completed = access.complete(22);
        });
        ++ready;
        while (ready.load() != 2) {
            std::this_thread::yield();
        }
        const bool canceled = queue.cancel(current);
        producer.join();
        CHECK(completed != canceled && queue.confirm_stopped(current));
        CHECK(queue.advance(later, item) == PumpResult::Work);
        CHECK(item.action == CompletionAction::Resume && item.canceled == canceled);
        CHECK(item.value == (completed ? 22 : 0));
        CHECK(queue.begin_resume(item.ticket));
        queue.finish(item);
        CHECK(queue.advance(later, item) == PumpResult::Work);
        CHECK(item.action == CompletionAction::Release);
        queue.finish(item);
        CHECK(queue.progress().live == 0 && queue.advance(later, item) == PumpResult::Pending);
        old = current;
    }
    CompletionReport report{};
    queue.request_close();
    CHECK(queue.advance(later, item, &report, sizeof(report)) == PumpResult::Closed);
}

}  // namespace

int main() {
    try {
        test_cancel_before_late_producer();
        test_successor_and_delivery_order();
        test_background_failure_during_close();
        test_fault_revokes_claim_before_resume();
        test_cancel_completion_race();
    } catch (int line) {
        std::fprintf(stderr, "completion check failed at line %d\n", line);
        return 1;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s\n", failure.reason);
        return 2;
    }
    std::puts("R7 native completion queue: cancellation, handoff, fault, 64 races OK");
    return 0;
}
