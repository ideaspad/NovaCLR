#include "gc/heap.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using namespace novaclr::gc;

void require(bool valid, const char* operation, std::size_t count, int round, std::size_t slot) {
    if (!valid) {
        std::fprintf(stderr, "%s count=%zu round=%d slot=%zu\n", operation, count, round, slot);
        std::exit(EXIT_FAILURE);
    }
}

// Functional replay only. Elapsed time here includes verification work.
void test_replacement(std::size_t count, bool incremental) {
    Heap heap;
    Frame roots(heap, count);
    std::vector<Ref> objects(count);
    std::vector<int> generations(count);
    for (int round = 0; round <= 100; ++round) {
        const auto replacements = round == 0 ? count : count / 4;
        const auto start = round == 0 ? 0 : (round - 1) % 4 * replacements;
        for (std::size_t i = start; i < start + replacements; ++i) {
            const Ref value = heap.allocate(64 + i % 128);
            require(value && roots.set(i, value) && heap.write_i32(value, 0, round) &&
                    heap.write_i32(value, 4, static_cast<std::int32_t>(i)),
                    "publish", count, round, i);
            objects[i] = value;
            generations[i] = round;
        }
        if (!round) {
            continue;
        }
        if (incremental) {
            Slice state;
            std::size_t slices = 0;
            do {
                state = heap.step(256, count * sizeof(void*));
                require(++slices <= count / 256, "progress", count, round, slices);
            } while (state == Slice::Pending);
            require(state == Slice::Complete, "completion", count, round, slices);
        } else {
            require(heap.collect(), "collection", count, round, 0);
        }
        require(heap.live_count() == count, "live count", count, round, heap.live_count());
        for (std::size_t i = 0; i < count; ++i) {
            std::int32_t generation = 0;
            std::int32_t index = 0;
            require(heap.read_i32(objects[i], 0, generation) && generation == generations[i] &&
                    heap.read_i32(objects[i], 4, index) && index == static_cast<std::int32_t>(i),
                    "payload", count, round, i);
        }
    }
    const auto& stats = heap.stats();
    require(stats.reclaimed == count * 25, "reclaimed", count, 100, stats.reclaimed);
    std::printf("roots=%zu full=%zu incremental=%zu fallback=%zu reclaimed=%zu\n",
                count, stats.full, stats.incremental, stats.fallbacks, stats.reclaimed);
}

void test_traversal(std::uint32_t length) {
    Heap heap;
    const auto array = heap.allocate_i32_array(length);
    for (std::uint32_t i = 0; i < length; ++i) {
        require(heap.write_i32(array, i * 4, static_cast<std::int32_t>(i)),
                "setup", length, 0, i);
    }
    for (int pass = 0; pass < 2; ++pass) {
        std::uint32_t index = 0;
        std::int32_t sum = 0;
        for (std::uint32_t i = 0; i < length; ++i) {
            std::int32_t value = 0;
            require(heap.read_i32(array, index * 4, value) &&
                    value == static_cast<std::int32_t>(index), "read", length, pass, i);
            sum += value;
            // Full period for the two power-of-two lengths.
            index = pass ? (1664525u * index + 1013904223u) % length : i + 1;
        }
        require(sum == static_cast<std::int32_t>(length * (length - 1) / 2),
                "sum", length, pass, 0);
    }
    std::int32_t out = -1;
    require(!heap.read_i32(array, length * 4, out) && out == -1, "bounds", length, 0, length);
    std::printf("length=%u sequential and permuted checks OK\n", length);
}

}  // namespace

int main() {
    for (const auto count : {1024u, 8192u, 65536u}) {
        test_replacement(count, false);
        test_replacement(count, true);
    }
    test_traversal(64);
    test_traversal(4096);
}
