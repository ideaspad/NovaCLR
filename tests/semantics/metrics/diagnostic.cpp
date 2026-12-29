// TASK-007 service diagnostics. No managed collection, generic body or EH IL runs here.
#include "gc/heap.h"
#include "vm/semantics/exceptions.h"
#include "vm/semantics/instances.h"
#include "vm/semantics/span.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using namespace novaclr::vm::semantics;
namespace gc = novaclr::gc;
using Clock = std::chrono::steady_clock;
constexpr int calls = 65536;
constexpr int reads = 262144;

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "semantics diagnostic line %d: %s\n", __LINE__, #condition); \
    std::exit(EXIT_FAILURE); \
} } while (false)

long long elapsed_ns(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

void instances(bool shared) {
    // Synthetic, already-resolved identities. A sharing dictionary is a VM
    // descriptor identity and has no relation to a managed Dictionary<K,V>.
    const GenericDefinition definition{1, 2, 1, 1, 3, 4, 5};
    const Instance dedicated{definition, {11}, {12}, Sharing::Dedicated, 0};
    const Instance dictionary{definition, {21}, {22}, Sharing::Dictionary, 23};
    const auto& key = shared ? dictionary : dedicated;
    InstanceTable table;
    auto start = Clock::now();
    const Instance* first = table.intern(key);
    const auto first_ns = elapsed_ns(start);
    const auto* other = table.intern(shared ? dedicated : dictionary);
    CHECK(first && other && first != other);
    int hits = 0;
    start = Clock::now();
    for (int i = 0; i < reads; ++i) {
        hits += table.intern(key) == first;
    }
    const auto steady_ns = elapsed_ns(start);
    CHECK(hits == reads && table.size() == 2);
    std::printf("%s %lld %lld %d %zu\n", shared ? "shared" : "dedicated",
                first_ns, steady_ns, hits, table.size());
}

void span_reads() {
    gc::Heap heap;
    const auto array = heap.allocate_i32_array(64);
    ReadOnlyI32Span span{};
    gc::ByRef item{};
    {
        gc::Frame frame(heap, 1);
        CHECK(array && frame.set(0, array));
        for (int i = 0; i < 64; ++i) {
            CHECK(heap.write_i32(array, sizeof(int32_t) * static_cast<size_t>(i), i));
        }
        CHECK(as_span(heap, array, span) == Access::Ok && span.length == 64);
        CHECK(get_item(heap, span, 63, item) == Access::Ok);
        CHECK(frame.set_byref(0, item) && heap.collect() && heap.alive(array));
        for (int index : {-1, 64}) {
            CHECK(get_item(heap, span, index, item) == Access::IndexOutOfRange);
            CHECK(item.owner == array && item.offset == 63 * sizeof(int32_t));
        }
        int32_t sum = 0;
        const auto start = Clock::now();
        for (int i = 0; i < reads; ++i) {
            int32_t value = 0;
            CHECK(get_item(heap, span, i % 64, item) == Access::Ok);
            CHECK(load_i32(heap, item, value) == Access::Ok);
            sum += value;
        }
        const auto time_ns = elapsed_ns(start);
        CHECK(sum == reads / 2 * 63 && heap.live_count() == 1);
        std::printf("span %lld %d %zu\n", time_ns, sum, heap.live_count());
    }
    CHECK(heap.collect() && !heap.alive(array));
    int32_t sentinel = 19;
    CHECK(load_i32(heap, item, sentinel) == Access::InvalidReference && sentinel == 19);
}

bool matches(size_t frame, uint32_t token, void*) {
    return frame == 0 && token == 0x01000001;
}

struct Counts {
    int caught = 0;
    int resumed = 0;
    int finalizers = 0;
    int allocations = 0;
};

// One probe region with two nested finally handlers then an outer catch,
// encoded in the small CLI section format used by semantics_tests.cpp.
void unwind(int period) {
    constexpr uint8_t section[] = {
        1, 40, 0, 0,
        0, 0, 0, 0, 15, 15, 0, 4, 1, 0, 0, 1,
        2, 0, 0, 0, 10, 10, 0, 5, 0, 0, 0, 0,
        2, 0, 0, 0, 5, 5, 0, 5, 0, 0, 0, 0
    };
    Regions regions;
    CHECK(regions.decode(section, sizeof(section), 20) == RegionStatus::Ok);
    const std::vector<Site> sites{{&regions, 0}};
    gc::Heap heap;
    const auto array = heap.allocate_i32_array(1);
    ReadOnlyI32Span span{};
    CHECK(array && as_span(heap, array, span) == Access::Ok);
    gc::Frame roots(heap, 1);
    CHECK(roots.set(0, array) && heap.write_i32(array, 0, 0));
    // Force collection with only the exception root, outside both timed paths.
    {
        Unwind preflight(heap);
        const auto error = heap.allocate(8);
        gc::Ref current = 0;
        CHECK(error && preflight.raise(error, sites, matches, nullptr));
        CHECK(heap.collect() && preflight.exception(current) && current == error && heap.alive(error));
    }
    CHECK(heap.collect() && heap.live_count() == 1);
    const auto reclaimed_before = heap.stats().reclaimed;
    Counts counts;
    long long normal_ns = 0;
    long long error_ns = 0;
    for (int i = 1; i <= calls; ++i) {
        const bool inject = period != 0 && i % period == 0;
        const auto start = Clock::now();
        int32_t previous = 0;
        CHECK(heap.read_i32(array, 0, previous) && previous == i - 1);
        CHECK(heap.write_i32(array, 0, previous + 1));
        gc::ByRef item{};
        const auto access = get_item(heap, span, inject ? 1 : 0, item);
        {
            Unwind plan(heap);
            if (access == Access::IndexOutOfRange) {
                const auto error = heap.allocate(8);
                CHECK(inject && error && plan.raise(error, sites, matches, nullptr));
                ++counts.allocations;
            } else {
                int32_t current = 0;
                CHECK(!inject && access == Access::Ok);
                CHECK(load_i32(heap, item, current) == Access::Ok && current == i);
                CHECK(plan.leave(sites[0], 19));
            }
            Step step{};
            for (const uint32_t offset : {5u, 10u}) {
                CHECK(plan.next(step) && step.action == Action::Finally &&
                      step.frame == 0 && step.il_offset == offset);
                ++counts.finalizers;
            }
            CHECK(plan.next(step) && step.frame == 0);
            if (step.action == Action::Catch) {
                gc::Ref current = 0;
                CHECK(inject && step.il_offset == 15 && plan.exception(current) && heap.alive(current));
                ++counts.caught;
            } else {
                CHECK(!inject && step.action == Action::Resume && step.il_offset == 19);
                ++counts.resumed;
            }
            CHECK(!plan.next(step));
        }
        (inject ? error_ns : normal_ns) += elapsed_ns(start);
    }
    int32_t writes = 0;
    CHECK(heap.read_i32(array, 0, writes) && writes == calls);
    const int expected = period ? calls / period : 0;
    CHECK(counts.caught == expected && counts.allocations == expected);
    CHECK(counts.resumed == calls - expected && counts.finalizers == 2 * calls);
    CHECK(heap.collect() && heap.live_count() == 1);
    const auto reclaimed = heap.stats().reclaimed - reclaimed_before;
    CHECK(reclaimed == static_cast<size_t>(expected));
    std::printf("unwind %d %lld %lld %d %d %d %d %d %zu\n", period, normal_ns, error_ns,
                counts.resumed, counts.caught, counts.finalizers, writes, counts.allocations,
                reclaimed);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2 && argv[1][0] >= '0' && argv[1][0] <= '5' && argv[1][1] == '\0');
    for (int i = 0; i < 6; ++i) {
        switch ((i + argv[1][0] - '0') % 6) {
        case 0: instances(false); break;
        case 1: instances(true); break;
        case 2: span_reads(); break;
        case 3: unwind(0); break;
        case 4: unwind(1024); break;
        case 5: unwind(16); break;
        }
    }
    return 0;
}
