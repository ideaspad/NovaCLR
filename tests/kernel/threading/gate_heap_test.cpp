#include "gc/precise_heap.h"
#include "threading/execution_gate.h"

#include <cstdio>
#include <cstdlib>
#include <future>
#include <thread>

namespace {

using namespace novaclr;
using namespace novaclr::threading;
using namespace std::chrono_literals;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "heap and gate assertion at line %d\n", line);
        std::abort();
    }
}

#define CHECK(test) check((test), __LINE__)

struct ScanState {
    ExecutionGate& gate;
    gc::PreciseHeap& heap;
    gc::CollectionStats stats{};
    unsigned visits = 0;
};

void collect_blocked(const RootBatch* batches, std::size_t count, void* state) {
    auto& scan = *static_cast<ScanState*>(state);
    ++scan.visits;
    CHECK(count == 1);
    const auto* roots = static_cast<const gc::ObjectRef*>(batches[0].data);
    ExecutionGate::Access access(scan.gate);
    CHECK(static_cast<bool>(access));
    scan.stats = scan.heap.collect(roots, batches[0].count);
}

void test_only_root_during_native_wait() {
    const auto layout = types::ManagedLayout::primitive({8, 8}, types::StorageKind::Reference);
    const gc::HeapType type{gc::HeapShape::Array, layout};
    gc::PreciseHeap heap(4096, 4);
    ExecutionGate gate(700, 1);
    ScanState scan{gate, heap};
    std::promise<void> running, publish, blocked, resume;
    auto running_wait = running.get_future();
    auto publish_wait = publish.get_future();
    auto blocked_wait = blocked.get_future();
    auto resume_wait = resume.get_future();
    // One mutator. Only the scanning thread may enter the heap during a stop.
    std::thread worker([&] {
        Lease token;
        CHECK(gate.try_enter(token));
        // Constructors target x64. The first reference is at D + one word.
        const auto root = heap.allocate(type, 1);
        const auto child = heap.allocate(type, 0);
        const auto garbage = heap.allocate(type, 0);
        {
            ExecutionGate::Access access(gate, token);
            CHECK(static_cast<bool>(access));
            heap.write_reference(root, 8, child);
        }
        running.set_value();
        CHECK(publish_wait.wait_for(10s) == std::future_status::ready);
        token = gate.block(token, {&root, 1});
        blocked.set_value();
        CHECK(resume_wait.wait_for(10s) == std::future_status::ready);
        CHECK(gate.try_resume(token, ReturnMode::Continue));
        {
            ExecutionGate::Access access(gate, token);
            CHECK(static_cast<bool>(access));
            CHECK(heap.alive(root) && heap.read_reference(root, 8) == child);
            CHECK(!heap.alive(garbage));
        }
        gate.leave(token);
    });
    CHECK(running_wait.wait_for(10s) == std::future_status::ready);
    CHECK(!gate.pause_for(0ms, collect_blocked, &scan));
    CHECK(scan.visits == 0);
    publish.set_value();
    CHECK(blocked_wait.wait_for(10s) == std::future_status::ready);
    gate.request_close();
    CHECK(!gate.try_finish_close());
    CHECK(gate.pause_for(0ms, collect_blocked, &scan));
    CHECK(scan.visits == 1 && scan.stats.roots == 1 && scan.stats.objects_marked == 2);
    CHECK(scan.stats.objects_freed == 1);
    resume.set_value();
    worker.join();
    CHECK(gate.pause_for(0ms, collect_blocked, &scan));
    CHECK(scan.visits == 2 && scan.stats.roots == 0 && scan.stats.objects_freed == 2);
    CHECK(heap.live_objects() == 0 && gate.try_finish_close());
}

}  // namespace

int main() {
    test_only_root_during_native_wait();
    std::puts("real GC and gate OK");
}
