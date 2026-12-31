#include "gc/precise_heap.h"
#include "threading/execution_gate.h"

#include <chrono>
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
        std::fprintf(stderr, "Incremental pause assertion at line %d\n", line);
        std::abort();
    }
}

#define CHECK(condition) check((condition), __LINE__)

struct Scan {
    ExecutionGate& gate;
    gc::PreciseHeap& heap;
    gc::CollectionPhase phase = gc::CollectionPhase::Begin;
    gc::CollectionStats result{};
    unsigned visits = 0;
};

void scan(const RootBatch* batch, std::size_t count, void* context) {
    auto& request = *static_cast<Scan*>(context);
    ExecutionGate::Access access(request.gate);
    CHECK(static_cast<bool>(access));
    ++request.visits;
    request.result = request.heap.collect_from([&](auto visit) {
        for (std::size_t i = 0; i < count; ++i) {
            const auto* roots = static_cast<const gc::ObjectRef*>(batch[i].data);
            for (std::size_t j = 0; j < batch[i].count; ++j) {
                visit(roots[j]);
            }
        }
    }, request.phase);
    if (request.phase == gc::CollectionPhase::Begin) {
        CHECK(!request.heap.mark_slice(1));
    }
}

void exercise() {
    constexpr std::uint32_t word = sizeof(std::uintptr_t);
    const auto layout = types::ManagedLayout::primitive({word, 8}, types::StorageKind::Reference);
    const gc::HeapType array{gc::HeapShape::Array, layout};
    gc::PreciseHeap heap(1024, 8);
    heap.prepare_incremental(256);
    const auto root = heap.allocate(array, 2);
    const auto child = heap.allocate(array, 0);
    const auto garbage = heap.allocate(array, 0);
    heap.write_reference(root, 2 * word, child);
    ExecutionGate gate(431, 1);
    Scan request{gate, heap};
    std::promise<void> blocked, resume, written;
    std::promise<std::uint64_t> expired;
    auto blocked_ready = blocked.get_future();
    auto may_resume = resume.get_future();
    auto has_written = written.get_future();
    auto old_epoch = expired.get_future();
    std::thread worker([&] {
        Lease lease;
        CHECK(gate.try_enter(lease));
        lease = gate.block(lease, {&root, 1});
        blocked.set_value();
        CHECK(may_resume.wait_for(10s) == std::future_status::ready);
        CHECK(gate.try_resume(lease, ReturnMode::Continue));
        {
            ExecutionGate::Access access(gate, lease);
            CHECK(static_cast<bool>(access));
            CHECK(heap.incremental_active() && heap.alive(garbage));
            // Move the only path to the child behind the scan cursor.
            heap.write_reference(root, word, heap.read_reference(root, 2 * word));
            heap.write_reference(root, 2 * word, {});
        }
        written.set_value();
        CHECK(old_epoch.wait_for(10s) == std::future_status::ready);
        const auto expired_epoch = old_epoch.get();
        const auto end = std::chrono::steady_clock::now() + 10s;
        while (gate.progress().phase != PausePhase::Gathering) {
            CHECK(std::chrono::steady_clock::now() < end);
            std::this_thread::yield();
        }
        CHECK(gate.poll(lease, {}, expired_epoch) == PollResult::StaleEpoch);
        CHECK(gate.poll(lease, {&root, 1}) == PollResult::Continue);
        {
            ExecutionGate::Access access(gate, lease);
            CHECK(static_cast<bool>(access));
            CHECK(heap.read_reference(root, word) == child && !heap.alive(garbage));
        }
        gate.leave(lease);
    });
    CHECK(blocked_ready.wait_for(10s) == std::future_status::ready);
    CHECK(gate.pause_for(0ms, scan, &request));
    CHECK(request.visits == 1 && request.result.roots == 1);
    resume.set_value();
    CHECK(has_written.wait_for(10s) == std::future_status::ready);
    request.phase = gc::CollectionPhase::Finish;
    CHECK(!gate.pause_for(0ms, scan, &request));
    CHECK(request.visits == 1);
    expired.set_value(gate.progress().epoch);
    CHECK(gate.pause_for(10s, scan, &request));
    worker.join();
    CHECK(request.visits == 2 && !request.result.fell_back && request.result.barrier_marks == 1);
    CHECK(request.result.objects_marked == 2 && request.result.objects_freed == 1);
    request.phase = gc::CollectionPhase::Full;
    CHECK(gate.pause_for(0ms, scan, &request));
    CHECK(request.result.roots == 0 && request.result.objects_freed == 2);
    gate.request_close();
    CHECK(gate.try_finish_close());
}

}  // namespace

int main() {
    for (int i = 0; i < 32; ++i) {
        exercise();
    }
    std::puts("Incremental gate OK: 32 blocked-root, timeout, stale epoch and behind-cursor updates");
}
