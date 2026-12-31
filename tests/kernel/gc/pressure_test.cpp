#include "gc/precise_heap.h"

#include <cstdio>
#include <cstdlib>

namespace {

using namespace novaclr;
using namespace novaclr::gc;

void check(bool result, int line) {
    if (!result) {
        std::fprintf(stderr, "Heap pressure assertion at line %d\n", line);
        std::abort();
    }
}

#define CHECK(condition) check((condition), __LINE__)

template<class Action>
void reject(Error expected, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        CHECK(failure.code == expected);
        return;
    }
    CHECK(false);
}

void test_remaining_threshold(const HeapType& bytes) {
    // Array costs 3*P + length rounded up to eight bytes (24 on x64, 12 on 32-bit).
    constexpr std::uint32_t base = 3 * sizeof(std::uintptr_t);
    PreciseHeap heap(256, 1000);
    CHECK(!heap.should_collect());
    const auto retained = heap.allocate(bytes, 128 - base);
    CHECK(heap.live_bytes() == 128 && !heap.should_collect());
    CHECK(heap.collect(&retained, 1).objects_marked == 1);
    // Of 128 remaining bytes, 96 trigger the next pressure hint.
    const auto other = heap.allocate(bytes, 64 - base);
    CHECK(heap.live_bytes() == 192 && !heap.should_collect());
    const auto last = heap.allocate(bytes, 32 - base - 7);
    CHECK(heap.live_bytes() == 224 && heap.should_collect());
    CHECK(!heap.should_collect(bytes, 256 - base + 1));  // Even an empty heap cannot hold this.
    CHECK(!heap.should_collect(bytes, UINT32_MAX));
    const ObjectRef wrong{other.address, last.generation};
    reject(Error::InternalError, [&] { heap.collect(&wrong, 1); });
    CHECK(heap.should_collect() && heap.live_bytes() == 224);
    const ObjectRef roots[]{retained, other, last};
    const auto survived = heap.collect_from([&](auto visit) {
        CHECK(!heap.should_collect() && !heap.should_collect(bytes, 100));
        for (auto object : roots) {
            visit(object);
        }
    });
    CHECK(survived.objects_freed == 0 && !heap.should_collect());
    for (int i = 0; i < 100; ++i) {
        CHECK(!heap.should_collect(bytes, 32 - base));
    }
    // A later allocation consumes 24 of the final 32 bytes, triggering again.
    heap.allocate(bytes, 24 - base);
    CHECK(heap.should_collect());
    CHECK(heap.collect(roots, 3).objects_freed == 1 && !heap.should_collect());
}

void test_large_request(const HeapType& bytes) {
    constexpr std::uint32_t base = 3 * sizeof(std::uintptr_t);
    constexpr std::uint32_t empty_block = (base + 7) & ~7u;
    PreciseHeap heap(128, 32);
    const auto small = heap.allocate(bytes, 32 - base - 7);
    CHECK(!heap.should_collect() && heap.live_bytes() == 32);
    CHECK(!heap.should_collect(bytes, 96 - base)); // Exactly fits the 96 left.
    CHECK(heap.should_collect(bytes, 96 - base + 1));  // Rounded up to 104.
    CHECK(heap.should_collect(bytes, 128 - base));
    CHECK(!heap.should_collect(bytes, 96 - empty_block - base, bytes)); // Fits 96 exactly.
    CHECK(heap.should_collect(bytes, 96 - empty_block - base + 1, bytes));  // 104 requires a stop.
    CHECK(!heap.should_collect(bytes, 128 - empty_block - base + 1, bytes)); // 136 cannot fit.
    CHECK(!heap.should_collect(bytes, 128 - base + 1));
    CHECK(!heap.should_collect(bytes, INT32_MAX));
    // Native allocation never initiates GC. The VM must first publish all
    // active roots. A rejected allocation cannot charge, publish or replay.
    ObjectRef output = small;
    reject(Error::LimitExceeded, [&] { output = heap.allocate(bytes, 128 - base); });
    CHECK(output == small && heap.alive(small) && heap.live_bytes() == 32);
    const auto kept = heap.collect(&small, 1);
    CHECK(kept.objects_freed == 0 && !heap.should_collect());
    // Root dropped since the previous stop, without any new allocation.
    CHECK(heap.should_collect(bytes, 128 - base));
    CHECK(heap.collect(nullptr, 0).objects_freed == 1);
    const auto large = heap.allocate(bytes, 128 - base);
    CHECK(heap.live_bytes() == 128 && heap.length(large) == 128 - base && heap.should_collect());
    CHECK(heap.collect(&large, 1).objects_marked == 1 && !heap.should_collect());
    reject(Error::LimitExceeded, [&] { heap.allocate(bytes, 0); });
    CHECK(heap.live_objects() == 1 && !heap.should_collect());
    CHECK(heap.collect(nullptr, 0).bytes_freed == 128);
}

void test_string_length_boundary() {
    constexpr types::LayoutTarget target{sizeof(std::uintptr_t), 8};
    const auto length = types::ManagedLayout::primitive(target, types::StorageKind::Int32);
    const auto unit = types::ManagedLayout::primitive(target, types::StorageKind::Int16);
    const auto prefix = types::ManagedLayout::aggregate(target, {&length, &unit},
        types::LayoutRule::Sequential, 2, types::StorageKind::ObjectData);
    const HeapType text{HeapShape::String, prefix};
    constexpr std::uint32_t limit = 0x3fffffdf;  // .NET 10 String.MaxLength, in UTF-16 units.
    // The object count is already full, so a valid request requires a
    // collection. No collection can repair a length above the CLI target's
    // limit. Neither query actually allocates a multi-gigabyte string.
    PreciseHeap heap(UINT32_MAX, 1);
    const auto empty = heap.allocate_string(text, {});
    CHECK(heap.should_collect(text, limit - 1));
    CHECK(heap.should_collect(text, limit));
    CHECK(!heap.should_collect(text, limit + 1));
    CHECK(!heap.should_collect(text, INT32_MAX));
    CHECK(!heap.should_collect(text, UINT32_MAX));
    reject(Error::LimitExceeded, [&] { heap.begin_string(text, limit + 1); });
    CHECK(heap.live_objects() == 1 && heap.alive(empty) && heap.string_length(empty) == 0);
}

void test_object_limit(const HeapType& bytes) {
    PreciseHeap heap(UINT64_MAX, 4);
    const ObjectRef roots[]{heap.allocate(bytes), heap.allocate(bytes)};
    CHECK(!heap.should_collect());
    heap.allocate(bytes);
    CHECK(heap.should_collect());
    CHECK(heap.collect(roots, 2).objects_freed == 1 && !heap.should_collect());
    const auto third = heap.allocate(bytes);
    CHECK(!heap.should_collect());  // Newly used one out of two free records.
    const auto fourth = heap.allocate(bytes);
    CHECK(heap.should_collect());
    const ObjectRef all[]{roots[0], roots[1], third, fourth};
    CHECK(heap.collect(all, 4).objects_marked == 4);
    CHECK(!heap.should_collect() && heap.should_collect(bytes));
    reject(Error::LimitExceeded, [&] { heap.allocate(bytes); });
    CHECK(heap.live_objects() == 4 && heap.collect(roots, 2).objects_freed == 2);
    const auto recovered = heap.allocate(bytes);
    CHECK(heap.alive(recovered) && !heap.alive(fourth));
    PreciseHeap pair(512, 2);
    pair.allocate(bytes);
    CHECK(!pair.should_collect(bytes) && pair.should_collect(bytes, 0, bytes));
    PreciseHeap single(512, 1);
    single.allocate(bytes);
    CHECK(single.should_collect(bytes) && !single.should_collect(bytes, 0, bytes));
    PreciseHeap limited(256, 0);
    CHECK(!limited.should_collect() && !limited.should_collect(bytes));
    reject(Error::LimitExceeded, [&] { limited.allocate(bytes); });
}

}  // namespace

int main() {
    const auto element = types::ManagedLayout::primitive({sizeof(std::uintptr_t), 8}, types::StorageKind::Byte);
    const HeapType bytes{HeapShape::Array, element};
    test_remaining_threshold(bytes);
    test_large_request(bytes);
    test_object_limit(bytes);
    test_string_length_boundary();
    std::puts("Heap pressure OK: survivor thresholds, exact fits, hard limits, rejection and recovery");
}
