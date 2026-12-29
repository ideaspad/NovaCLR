// TASK-035. Windows x64 diagnostic of the internal heap, with explicit collections.
#include "gc/heap.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using namespace novaclr::gc;
using Clock = std::chrono::steady_clock;
constexpr std::size_t garbage = 512;
constexpr std::size_t rounds = 524288;
constexpr std::size_t pin_bytes = 4096;
constexpr std::size_t bytes_per_round = garbage * 256 + pin_bytes + 2 * 64;

void check(bool ok, std::size_t round, const char* phase) {
    if (!ok) {
        std::fprintf(stderr, "round=%zu phase=%s\n", round, phase);
        std::exit(EXIT_FAILURE);
    }
}

void sweep(Heap& heap, bool incremental, std::size_t round) {
    if (!incremental) {
        check(heap.collect(), round, "full");
        return;
    }
    for (int i = 0; i < 5; ++i) {
        const auto state = heap.step(1, 4096);
        if (state == Slice::Complete) {
            return;
        }
        check(state == Slice::Pending, round, "incremental");
    }
    check(false, round, "no progress");
}

void exercise(Heap& heap, bool incremental, std::size_t round) {
    const auto owner = heap.allocate(64);
    const auto child = heap.allocate(64);
    const auto array = heap.allocate_i32_array(pin_bytes / 4);
    const auto value = static_cast<std::int32_t>(round);
    check(owner && child && array && heap.write_i32(child, 0, value) &&
          heap.write_i32(array, 0, value) && heap.register_finalizer(owner, 1), round, "setup");
    const auto edge = heap.retain_dependent(owner, child);
    const auto weak = heap.retain(owner, RootKind::Weak);
    const auto tracked = heap.retain(owner, RootKind::WeakTrackResurrection);
    const auto pin = heap.retain(array, RootKind::Pinned);
    const std::uint8_t* address = nullptr;
    std::size_t length = 0;
    check(heap.pinned_bytes(pin, address, length) && address && length == pin_bytes,
          round, "pin");

    for (std::size_t i = 0; i < garbage; ++i) {
        const auto cycle = heap.allocate(256, {0});
        check(cycle && heap.write_ref(cycle, 0, cycle), round, "unreachable cycle");
    }
    const auto& stats = heap.stats();
    check(heap.live_count() == garbage + 3 && stats.allocated_bytes == round * bytes_per_round,
          round, "allocation accounting");
    sweep(heap, incremental, round);
    Ref target = 0;
    check(heap.pending_finalizers() == 1 && heap.resolve(weak, target) && !target &&
          heap.resolve(tracked, target) && target == owner && heap.live_count() == 3 &&
          stats.survived_bytes == pin_bytes + 128, round, "weak ordering");

    {
        Frame resurrected(heap, 1);
        {
            FinalizerScope job(heap);
            check(job.object() == owner && job.method() == 1 &&
                  heap.reregister_finalize(owner) && resurrected.set(0, owner), round, "claim");
        }
        sweep(heap, incremental, round);
        Ref primary = 0;
        Ref secondary = 0;
        std::int32_t marker = 0;
        const std::uint8_t* after = nullptr;
        check(!heap.pending_finalizers() && heap.resolve_dependent(edge, primary, secondary) &&
              primary == owner && secondary == child && heap.read_i32(child, 0, marker) &&
              marker == value && heap.pinned_bytes(pin, after, length) && after == address &&
              length == pin_bytes && heap.read_i32(array, 0, marker) && marker == value,
              round, "resurrection");
    }
    check(heap.release(pin) && !heap.release(pin), round, "double unpin");
    sweep(heap, incremental, round);
    check(heap.pending_finalizers() == 1 && !heap.alive(array) &&
          heap.resolve(tracked, target) && target == owner &&
          heap.live_count() == 2 && stats.survived_bytes == 128, round, "requeue");
    {
        FinalizerScope again(heap);
        check(again.object() == owner && again.method() == 1, round, "second claim");
    }
    sweep(heap, incremental, round);
    Ref secondary = child;
    check(heap.resolve(tracked, target) && !target &&
          heap.resolve_dependent(edge, target, secondary) && !target && !secondary &&
          heap.release_dependent(edge) && !heap.release_dependent(edge) &&
          heap.release(weak) && !heap.release(weak) && heap.release(tracked) &&
          !heap.release(tracked), round, "retire");
    check(!heap.frame_depth() && !heap.pending_finalizers() && !heap.live_count() &&
          !stats.survived_bytes && !stats.last.committed && !stats.fallbacks &&
          stats.finalizers_queued == round * 2 && stats.finalizers_completed == round * 2 &&
          stats.reclaimed == round * (garbage + 3) && stats.weak_cleared == 2 * round &&
          stats.full == (incremental ? 0 : round * 4) &&
          stats.incremental == (incremental ? round * 4 : 0), round, "drain");
}

void sample(const Heap& heap, std::size_t round, Clock::time_point start) {
    PROCESS_MEMORY_COUNTERS_EX memory{};
    check(GetProcessMemoryInfo(GetCurrentProcess(),
          reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)) != 0,
          round, "memory");
    const double seconds = std::chrono::duration<double>(Clock::now() - start).count();
    const auto& s = heap.stats();
    std::printf("%zu,%.6f,%llu,%zu,%zu,%zu,%zu,%zu,%llu,%zu,%zu,%zu\n",
                round, seconds, s.allocated_bytes, s.reclaimed, s.full, s.incremental,
                s.finalizers_completed, heap.live_count(), s.survived_bytes,
                memory.PrivateUsage, memory.WorkingSetSize, memory.PeakWorkingSetSize);
    std::fflush(stdout);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2 || (std::strcmp(argv[1], "full") && std::strcmp(argv[1], "incremental"))) {
        return EXIT_FAILURE;
    }
    const bool incremental = std::strcmp(argv[1], "incremental") == 0;
    Heap heap;
    std::puts("round,seconds,allocated_bytes,reclaimed,full,incremental,finalized,live,"
              "survived_bytes,private_bytes,working_set_bytes,peak_working_set_bytes");
    const auto start = Clock::now();
    sample(heap, 0, start);
    for (std::size_t i = 1; i <= rounds; ++i) {
        exercise(heap, incremental, i);
        if (i == 1 || i == 1024 || i % 16384 == 0) {
            sample(heap, i, start);
        }
    }
}
