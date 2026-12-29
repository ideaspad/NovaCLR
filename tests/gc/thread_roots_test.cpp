#include "gc/heap.h"
#include "threading/coordinator.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <thread>

namespace {

using namespace novaclr::gc;
using namespace novaclr::threading;
using namespace std::chrono_literals;

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "TEST-006/009 line %d: %s\n", __LINE__, #expression); \
    std::exit(EXIT_FAILURE); \
} } while (false)

void wait_for(std::promise<void>& signal) {
    CHECK(signal.get_future().wait_for(15s) == std::future_status::ready);
}

void test_waiting_root_write_and_replacement() {
    Heap heap;
    Coordinator group;
    std::promise<void> ready, attempt, denied, resume, written, replace, replaced, done;
    std::thread worker([&] {
        Ticket ticket = 0;
        CHECK(group.attach(ticket) == Status::Ok);
        CHECK(group.enter(ticket, Access::Write) == Status::Ok);
        const Ref parent = heap.allocate(16, {0, 8});
        const Ref tail = heap.allocate(4);
        CHECK(parent && tail && heap.write_ref(parent, 0, tail));
        CHECK(heap.allocate(4));  // Unrelated garbage.
        Roots temporary{parent};
        CHECK(group.yield(ticket, temporary) == Status::Ok);
        temporary[0] = 0;
        ready.set_value();
        wait_for(attempt);
        CHECK(group.resume(ticket) == Status::Conflict);
        CHECK(!group.has_access(ticket, Access::Read));
        denied.set_value();
        wait_for(resume);
        CHECK(group.resume(ticket) == Status::Ok);
        // Parent was scanned before resuming. Only the write barrier can
        // make this new child reachable without a retrace.
        const Ref late = heap.allocate(4);
        CHECK(late && heap.write_i32(late, 0, 813));
        CHECK(heap.write_ref(parent, 8, late));
        CHECK(group.yield(ticket, {0, parent, parent}) == Status::Ok);
        written.set_value();
        wait_for(replace);
        CHECK(group.resume(ticket) == Status::Ok);
        Ref observed = 0;
        std::int32_t value = 0;
        CHECK(heap.read_ref(parent, 8, observed) && observed == late);
        CHECK(heap.read_i32(observed, 0, value) && value == 813);
        const Ref replacement = heap.allocate(4);
        CHECK(replacement && heap.write_i32(replacement, 0, 441));
        CHECK(group.yield(ticket, {0, replacement, replacement}) == Status::Ok);
        replaced.set_value();
        wait_for(done);
        CHECK(group.resume(ticket) == Status::Ok);
        CHECK(!heap.alive(parent) && !heap.alive(tail) && !heap.alive(late));
        CHECK(heap.read_i32(replacement, 0, value) && value == 441);
        CHECK(group.leave(ticket) == Status::Ok);
        CHECK(group.detach(ticket) == Status::Ok);
    });
    wait_for(ready);
    CHECK(group.collect(2s, [&](const Roots& roots) {
        CHECK(roots.size() == 1 && roots[0]);
        CHECK(heap.step_with_roots(1, 128, roots) == Slice::Pending);
        attempt.set_value();
        wait_for(denied);
        return true;
    }) == Status::Ok);
    resume.set_value();
    wait_for(written);
    const auto slice = [&](std::size_t budget, std::size_t bytes, Slice expected) {
        CHECK(group.collect(2s, [&](const Roots& roots) {
            CHECK(roots.size() == 3 && roots[0] == 0 && roots[1] && roots[1] == roots[2]);
            CHECK(heap.step_with_roots(budget, bytes, roots) == expected);
            return heap.alive(roots[1]);
        }) == Status::Ok);
    };
    slice(1, 128, Slice::Pending);
    slice(1, 128, Slice::Complete);
    CHECK(group.collect(2s, [&](const Roots& roots) {
        CHECK(heap.live_count() == 3 && heap.stats().retraces == 0 && heap.stats().barriers == 2);
        CHECK(heap.step_with_roots(1, 128, roots) == Slice::Pending);
        CHECK(heap.step(1, 128) == Slice::Rejected && !heap.collect());
        return true;
    }) == Status::Ok);
    replace.set_value();
    wait_for(replaced);
    slice(4, 128, Slice::Complete);
    slice(1, 1, Slice::Fallback);
    CHECK(group.collect(2s, [&](const Roots& roots) {
        CHECK(heap.live_count() == 1 && heap.alive(roots[1]));
        CHECK(heap.stats().retraces == 1 && heap.stats().fallbacks == 1);
        CHECK(heap.stats().incremental == 2 && heap.stats().full == 1);
        return true;
    }) == Status::Ok);
    done.set_value();
    worker.join();
    CHECK(group.collect(2s, [&](const Roots& roots) {
        return roots.empty() && heap.step_with_roots(1, 128, roots) == Slice::Complete &&
               heap.live_count() == 0;
    }) == Status::Ok);
    CHECK(group.close() == Status::Ok);
}

void test_rejected_snapshot_and_recovery() {
    Heap heap;
    Heap other;
    const Ref foreign = other.allocate(4);
    const Ref parent = heap.allocate(8, {0});
    const Ref child = heap.allocate(4);
    CHECK(heap.write_ref(parent, 0, child));
    heap.set_stress(true);
    CHECK(heap.step_with_roots(1, 32, {parent}) == Slice::Rejected);
    heap.set_stress(false);
    CHECK(heap.step_with_roots(1, 32, {parent}) == Slice::Pending);
    CHECK(heap.step_with_roots(1, 1, {parent, foreign}) == Slice::Rejected);
    CHECK(heap.step_with_roots(1, 1, {}, false) == Slice::Rejected);
    CHECK(!heap.stats().full && !heap.stats().fallbacks && heap.live_count() == 2);
    CHECK(heap.step_with_roots(1, 1, {child}) == Slice::Fallback);
    CHECK(heap.alive(child) && !heap.alive(parent) && heap.stats().fallbacks == 1);
    CHECK(heap.step_with_roots(0, 32, {child}) == Slice::Pending);
    CHECK(heap.collect({}) && heap.live_count() == 0);
}

}  // namespace

int main() {
    test_waiting_root_write_and_replacement();
    test_rejected_snapshot_and_recovery();
    std::puts("TEST-006/009 coordinated GC OK");
}
