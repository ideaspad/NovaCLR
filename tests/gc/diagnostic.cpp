// Windows-only instrumented kernel workload. Do not link into the runtime.
#include "gc/heap.h"

#define NOMINMAX
#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using namespace novaclr::gc;
using Clock = std::chrono::steady_clock;
using Ns = std::uint64_t;

Ns elapsed(Clock::time_point start) {
    return static_cast<Ns>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        Clock::now() - start).count());
}

void check(bool valid, const char* label, std::size_t round = 0, std::size_t slot = 0) {
    if (!valid) {
        std::fprintf(stderr, "%s round=%zu slot=%zu\n", label, round, slot);
        std::exit(EXIT_FAILURE);
    }
}

Ns cpu_ns() {
    FILETIME created, exit_time, kernel, user;
    check(GetProcessTimes(GetCurrentProcess(), &created, &exit_time, &kernel, &user) != 0,
          "process CPU");
    const auto ticks = [](FILETIME value) {
        return (static_cast<Ns>(value.dwHighDateTime) << 32) + value.dwLowDateTime;
    };
    return 100 * (ticks(kernel) + ticks(user));
}

struct Round {
    Ns publish_ns = 0;
    Ns request_ns = 0;
    std::vector<Ns> slices;
    std::size_t remaining_after_first = 0;
};

void collect_round(Heap& heap, Round& sample, std::size_t count, Ns budget_ns) {
    auto request = Clock::now();
    if (!budget_ns) {
        check(heap.collect(), "full");
    } else {
        Slice state = Slice::Pending;
        std::size_t remaining = count;
        // Each flat graph has exactly count distinct roots without edges.
        // Poll time after every 128 scans. Final sweep cannot be interrupted.
        while (state == Slice::Pending) {
            const auto start = Clock::now();
            Ns duration;
            do {
                check(remaining >= 128, "progress");
                state = heap.step(128, count * sizeof(void*));
                remaining -= 128;
                duration = elapsed(start);
            } while (state == Slice::Pending && duration < budget_ns);
            if (sample.slices.empty()) {
                sample.remaining_after_first = remaining;
            }
            sample.slices.push_back(duration);
        }
        check(state == Slice::Complete && !remaining, "incremental completion");
    }
    sample.request_ns = elapsed(request);
}

void run_graph(std::size_t count, Ns budget_ns) {
    Heap heap;
    Frame frame(heap, count);
    std::vector<Ref> slots(count);
    std::vector<Round> rounds(100);
    for (auto& sample : rounds) {
        sample.slices.reserve(count / 128);
    }
    const auto publish = [&](std::size_t i, int round) {
        slots[i] = heap.allocate(64 + i % 128);
        check(slots[i] && frame.set(i, slots[i]) && heap.write_i32(slots[i], 0, round) &&
              heap.write_i32(slots[i], 4, static_cast<std::int32_t>(i)), "publish", round, i);
    };
    for (std::size_t i = 0; i < count; ++i) {
        publish(i, 0);
    }
    const auto cpu_start = cpu_ns();
    const auto quarter = count / 4;
    for (int round = 1; round <= 100; ++round) {
        auto& sample = rounds[round - 1];
        const auto base = ((round - 1) % 4) * quarter;
        const auto start = Clock::now();
        for (std::size_t i = base; i < base + quarter; ++i) {
            publish(i, round);
        }
        sample.publish_ns = elapsed(start);
        check(heap.live_count() == count + quarter, "peak", round);
        collect_round(heap, sample, count, budget_ns);
        check(heap.live_count() == count, "live", round);
        for (std::size_t i = 0; i < count; ++i) {
            const auto group = static_cast<int>(i / quarter) + 1;
            const int expected = round < group ? 0 : round - (round - group) % 4;
            std::int32_t generation = -1, index = -1;
            check(heap.read_i32(slots[i], 0, generation) && generation == expected &&
                  heap.read_i32(slots[i], 4, index) && index == static_cast<std::int32_t>(i),
                  "payload", round, i);
        }
    }
    const auto cpu = cpu_ns() - cpu_start;
    const auto& stats = heap.stats();
    check(stats.reclaimed == 25 * count && !stats.fallbacks, "reclaimed");
    PROCESS_MEMORY_COUNTERS counters{};
    check(GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) != 0, "peak RSS");
    std::printf("%llu %zu %zu %zu %zu %zu %zu\n", cpu, counters.PeakWorkingSetSize,
                stats.full, stats.incremental, stats.fallbacks, stats.reclaimed, stats.peak_frontier);
    for (const auto& sample : rounds) {
        std::printf("%llu %llu %zu", sample.publish_ns, sample.request_ns,
                    sample.remaining_after_first);
        for (const Ns duration : sample.slices) {
            std::printf(" %llu", duration);
        }
        std::puts("");
    }
}

void run_array(std::uint32_t length, bool permuted) {
    Heap heap;
    const auto array = heap.allocate_i32_array(length);
    Frame roots(heap, 1);
    check(roots.set(0, array), "array root");
    std::vector<std::size_t> offsets(length);
    std::uint32_t index = 0;
    for (std::uint32_t i = 0; i < length; ++i) {
        check(heap.write_i32(array, i * 4, static_cast<std::int32_t>(i)), "array setup", 0, i);
        offsets[i] = index * 4;
        index = permuted ? (1664525u * index + 1013904223u) % length : i + 1;
    }
    std::int32_t sentinel = -77;
    check(!heap.read_i32(array, length * 4, sentinel) && sentinel == -77, "array bounds");
    constexpr auto operations = 1u << 20;
    for (std::size_t batch = 0; batch < 16; ++batch) {
        std::int64_t sum = 0;
        const auto start = Clock::now();
        for (std::uint32_t i = 0; i < operations / length; ++i) {
            for (const auto offset : offsets) {
                std::int32_t value = 0;
                check(heap.read_i32(array, offset, value), "array access", batch, offset);
                sum += value;
            }
        }
        const auto duration = elapsed(start);
        check(sum == static_cast<std::int64_t>(operations / 2) * (length - 1), "sum", batch);
        check(heap.live_count() == 1 && !heap.stats().reclaimed, "unexpected allocation", batch);
        std::printf("%llu %lld\n", duration, sum);
    }
}

}  // namespace

int main(int argc, char** argv) {
    check(argc == 3, "expected length and mode");
    const auto count = std::strtoul(argv[1], nullptr, 10);
    const auto mode = std::strtoul(argv[2], nullptr, 10);
    if ((count == 64 || count == 4096) && mode <= 1) {
        run_array(count, mode != 0);
    } else {
        check((count == 1024 || count == 8192 || count == 65536) &&
              (mode == 0 || mode == 250 || mode == 500 || mode == 1000), "invalid graph case");
        run_graph(count, mode * 1000);
    }
}
