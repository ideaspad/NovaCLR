#include "gc/heap.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

namespace {

using namespace novaclr::gc;

// Retain side effects and line diagnostics in optimized builds.
#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "TEST-006 line %d: %s\n", __LINE__, #expression); \
    std::exit(EXIT_FAILURE); \
} } while (false)

void test_stress_cycle_and_handles() {
    Heap heap;
    heap.set_stress(true);
    Frame frame(heap, 1);
    const Ref parent = heap.allocate(24, {16, 0});
    CHECK(parent && frame.set(0, parent));
    const Ref child = heap.allocate(16, {0});
    CHECK(child && heap.write_ref(parent, 16, child));
    CHECK(heap.write_ref(child, 0, parent) && heap.write_i32(child, 8, -91));
    const Handle weak = heap.retain(child, RootKind::Weak);
    const Ref garbage = heap.allocate(4);
    CHECK(garbage && heap.stats().full == 3 && heap.live_count() == 3);
    const Handle strong = heap.retain(parent);
    CHECK(strong.id && frame.set(0, 0) && heap.collect());
    std::int32_t content = 0;
    Ref out = 0;
    CHECK(!heap.alive(garbage) && heap.read_i32(child, 8, content) && content == -91);
    CHECK(heap.resolve(weak, out) && out == child);
    CHECK(heap.release(strong) && !heap.release(strong));
    CHECK(!heap.resolve(strong, out) && out == child);
    CHECK(heap.collect() && !heap.live_count() && heap.stats().reclaimed == 3);
    CHECK(heap.resolve(weak, out) && out == 0 && heap.stats().weak_cleared == 1);
    CHECK(heap.release(weak) && !frame.set(0, child));
}

void test_failed_updates_are_atomic() {
    Heap heap;
    Heap other;
    Frame frame(heap, 1);
    const Ref owner = heap.allocate(16, {8});
    const Ref foreign = other.allocate(4);
    const Handle foreign_handle = other.retain(foreign);
    CHECK(frame.set(0, owner) && !frame.set(1, owner) && !frame.set(0, foreign));
    CHECK(!heap.retain(foreign).id && !heap.release(foreign_handle));
    CHECK(!heap.allocate(8, {0, 0}) && !heap.allocate(sizeof(void*) - 1, {0}));
    CHECK(!heap.allocate(16, {2}));
    constexpr auto large = std::numeric_limits<std::size_t>::max();
    CHECK(!heap.allocate(large) && !heap.allocate_ref_array(large) && !heap.allocate_i32_array(large));
    CHECK(!heap.write_i32(owner, 8, 5));
    CHECK(heap.write_i32(owner, 12, 5) == (sizeof(void*) == 4));
    CHECK(!heap.write_ref(owner, 8, foreign) && !heap.write_ref(owner, 0, owner));
    Ref out = 91;
    CHECK(!heap.read_ref(owner, large, out) && out == 91);
    CHECK(heap.read_ref(owner, 8, out) && out == 0);
    const Ref alias = heap.allocate(4);
    CHECK(heap.write_i32(owner, 0, static_cast<std::int32_t>(alias)));
    CHECK(!heap.collect({alias, foreign}) && !heap.collect({}, false));
    CHECK(heap.step(1, 16, false) == Slice::Rejected && heap.stats().full == 0);
    CHECK(heap.live_count() == 2 && heap.collect() && heap.alive(owner) && !heap.alive(alias));
    CHECK(frame.set(0, 0) && heap.collect({0, owner}) && heap.alive(owner));
    CHECK(heap.collect() && !heap.live_count());
}

void test_array_byref_is_the_only_root() {
    Heap heap;
    Frame frame(heap, 1);
    const Ref empty = heap.allocate_i32_array(0);
    std::uint32_t length = 42;
    CHECK(heap.i32_array_length(empty, length) && !length && !frame.set_byref(0, {empty, 0}));
    const Ref array = heap.allocate_i32_array(2);
    CHECK(heap.i32_array_length(array, length) && length == 2);
    CHECK(heap.write_i32(array, 4, 712) && !heap.write_i32(array, 8, -1));
    CHECK(frame.set_byref(0, {array, 4}) && !frame.set_byref(0, {array, 8}));
    CHECK(heap.collect() && heap.live_count() == 1);
    std::int32_t out = -8;
    CHECK(!heap.read_i32(array, 2, out) && out == -8);
    CHECK(heap.read_i32(array, 4, out) && out == 712);
    CHECK(frame.set(0, 0) && heap.collect() && !heap.alive(array));
}

struct Unwind {};

void initialize_and_unwind(Heap& heap, Ref object) {
    Frame nested(heap, 0, 75, 75);
    CHECK(nested.valid() && heap.frame_depth() == 2 && heap.collect() && heap.alive(object));
    throw Unwind{};
}

void test_explicit_frame_unwind_and_root_kinds() {
    Heap heap;
    const Ref temporary = heap.allocate(4);
    Frame stale(heap, 1, 76, 75);
    CHECK(!stale.valid() && !stale.set(0, temporary) && !heap.frame_depth());
    try {
        Frame frame(heap, 1, 75, 75);
        CHECK(frame.set(0, temporary));
        initialize_and_unwind(heap, temporary);
    } catch (const Unwind&) {
        CHECK(heap.frame_depth() == 0);
    }
    CHECK(heap.collect() && !heap.alive(temporary));
    for (auto kind : {RootKind::Static, RootKind::Exception}) {
        const Ref object = heap.allocate(4);
        const Handle root = heap.retain(object, kind);
        CHECK(heap.collect() && heap.alive(object));
        CHECK(heap.release(root) && heap.collect() && !heap.alive(object));
    }
}

void finish(Heap& heap) {
    for (std::size_t i = 0; i <= heap.live_count(); ++i) {
        const Slice state = heap.step(1, 4096);
        if (state == Slice::Complete) {
            return;
        }
        CHECK(state == Slice::Pending);
    }
    CHECK(false);
}

// TASK-035. One rooted array, a younger link and a two-object cycle.
// Weak handles observe the graph but must not add any strong path.
void test_mixed_generation_graph(bool incremental) {
    Heap heap;
    const auto expect_age = [&](Ref object, int age) {
        std::int32_t actual = -1;
        CHECK(heap.get_generation(object, actual) && actual == age);
    };
    const auto expect_target = [&](Handle handle, Ref expected) {
        Ref actual = 1;
        CHECK(heap.resolve(handle, actual) && actual == expected);
    };
    const Ref array = heap.allocate_ref_array(1);
    const Handle root = heap.retain(array);
    CHECK(root.id && heap.collect_generation(0) && heap.collect_generation(1));
    expect_age(array, 2);
    const Ref link = heap.allocate(8, {0});
    const Handle weak_link = heap.retain(link, RootKind::Weak);
    CHECK(heap.write_ref(array, 0, link) && heap.collect_generation(0));
    expect_age(link, 1);

    const Ref a = heap.allocate(8, {0});
    const Ref b = heap.allocate(16, {0});
    const Handle weak_a = heap.retain(a, RootKind::Weak);
    const Handle weak_b = heap.retain(b, RootKind::WeakTrackResurrection);
    CHECK(heap.write_ref(link, 0, a) && heap.write_ref(a, 0, b) && heap.write_ref(b, 0, a));
    CHECK(heap.write_i32(b, 8, 835) && heap.collect_generation(0));
    expect_age(link, 1);
    expect_age(a, 1);
    expect_age(b, 1);
    expect_target(weak_link, link);
    expect_target(weak_a, a);
    expect_target(weak_b, b);

    // Bypass link. A nursery collection cannot retire a generation-one link.
    CHECK(heap.write_ref(array, 0, b) && heap.collect_generation(0));
    expect_target(weak_link, link);
    CHECK(heap.collect_generation(1) && heap.live_count() == 3);
    expect_target(weak_link, 0);
    expect_age(a, 2);
    expect_age(b, 2);
    Ref edge = 0;
    CHECK(!heap.write_ref(array, 0, link) && heap.read_ref(array, 0, edge) && edge == b);
    if (!incremental) {
        CHECK(heap.release(root) && heap.collect_generation(1) && heap.live_count() == 3);
    }
    expect_target(weak_a, a);
    expect_target(weak_b, b);
    std::int32_t marker = 0;
    CHECK(heap.read_i32(b, 8, marker) && marker == 835);

    if (incremental) {
        // Drop the last strong path after the array has already been scanned.
        CHECK(heap.step(1, 4096) == Slice::Pending && heap.release(root));
        finish(heap);
        CHECK(heap.stats().incremental == 1 && heap.stats().retraces == 1);
        CHECK(!heap.stats().fallbacks);
    } else {
        CHECK(heap.collect() && heap.stats().full == 1);
    }
    expect_target(weak_a, 0);
    expect_target(weak_b, 0);
    CHECK(!heap.live_count() && !heap.stats().survived_bytes);
    CHECK(heap.stats().reclaimed == 4 && heap.stats().weak_cleared == 3);
    CHECK(!heap.set_weak_target(weak_a, a));
    expect_target(weak_a, 0);
    CHECK(heap.release(weak_link) && heap.release(weak_a) && heap.release(weak_b));
}

void test_incremental_writes_and_copy() {
    constexpr auto width = sizeof(void*);
    Heap heap;
    Frame frame(heap, 3);
    const Ref tail = heap.allocate(1);
    const Ref array = heap.allocate_ref_array(4);
    const Ref scratch = heap.allocate_ref_array(1);
    const Ref first = heap.allocate(8, {0});
    const Ref second = heap.allocate(4);
    CHECK(frame.set(0, tail) && frame.set(1, array));
    CHECK(heap.write_ref(scratch, 0, first));
    CHECK(heap.step(1, 4096) == Slice::Pending);
    // Array has been scanned. Its new edges must be shaded, including copies.
    CHECK(heap.copy_refs(array, 0, scratch, 0, 1) && heap.write_ref(array, width, second));
    const Ref late = heap.allocate(4);
    CHECK(heap.write_ref(first, 0, late));
    const Ref extra = heap.allocate(4);
    CHECK(frame.set(2, extra));
    finish(heap);
    CHECK(heap.stats().retraces == 0 && heap.stats().incremental == 1);
    CHECK(heap.alive(first) && heap.alive(second) && heap.alive(late) && heap.alive(extra));
    CHECK(!heap.alive(scratch) && heap.live_count() == 6);
    CHECK(heap.copy_refs(array, 1, array, 0, 2));
    CHECK(!heap.copy_refs(array, 3, array, 0, 2) && !heap.copy_refs(first, 0, array, 0, 1));
    Ref out = 0;
    CHECK(heap.read_ref(array, width, out) && out == first);
    CHECK(heap.read_ref(array, 2 * width, out) && out == second);
    CHECK(heap.step(1, 4096) == Slice::Pending && frame.set(2, 0));
    CHECK(heap.write_ref(array, 2 * width, 0));
    finish(heap);
    CHECK(heap.stats().retraces == 1 && !heap.alive(second) && !heap.alive(extra));
    CHECK(heap.live_count() == 4 && heap.stats().barriers == 7);
    CHECK(heap.step(1, 1) == Slice::Fallback && heap.stats().fallbacks == 1);
    CHECK(heap.stats().full == 1 && heap.live_count() == 4);
    CHECK(heap.step(1, 4096) == Slice::Pending && heap.collect());
    CHECK(heap.live_count() == 4 && heap.stats().full == 2);
}

void test_long_chain_without_recursion() {
    Heap heap;
    Ref head = 0;
    for (int i = 0; i < 20000; ++i) {
        const Ref link = heap.allocate(8, {0});
        CHECK(heap.write_ref(link, 0, head));
        head = link;
    }
    CHECK(heap.collect({head}) && heap.live_count() == 20000);
    CHECK(heap.collect() && !heap.live_count());
}

// Independent reachability oracle over indices. The same topology is
// replayed on two different heaps, including changes between slices.
void test_incremental_matches_full() {
    constexpr std::size_t count = 127;
    constexpr std::size_t root_count = 8;
    std::uint32_t seed = 0x65bc211u;
    const auto draw = [&]() -> std::size_t {
        seed = seed * 1664525u + 1013904223u;
        return seed >> 8;
    };
    for (int round = 0; round < 48; ++round) {
        Heap full;
        Heap slices;
        Frame roots(full, root_count);
        Frame shadow(slices, root_count);
        std::vector<Ref> a(count), b(count);
        std::vector<std::size_t> edges(count * 2, count), starts(root_count);
        for (std::size_t i = 0; i < count; ++i) {
            a[i] = full.allocate(16, {0, 8});
            b[i] = slices.allocate(16, {0, 8});
        }
        const auto assign = [&](std::size_t edge) {
            const std::size_t target = draw() % (count + 31);
            CHECK(full.write_ref(a[edge / 2], edge % 2 * 8, target < count ? a[target] : 0));
            CHECK(slices.write_ref(b[edge / 2], edge % 2 * 8, target < count ? b[target] : 0));
            edges[edge] = target;
        };
        for (std::size_t i = 0; i < edges.size(); ++i) {
            assign(i);
        }
        for (std::size_t i = 0; i < root_count; ++i) {
            starts[i] = i;
            CHECK(roots.set(i, a[i]) && shadow.set(i, b[i]));
        }
        CHECK(slices.step(5, 4096) == Slice::Pending);
        for (int i = 0; i < 30; ++i) {
            assign(draw() % edges.size());
        }
        starts[0] = draw() % count;
        CHECK(roots.set(0, a[starts[0]]) && shadow.set(0, b[starts[0]]));
        CHECK(full.collect());
        finish(slices);
        std::vector<bool> reachable(count);
        while (!starts.empty()) {
            const auto index = starts.back();
            starts.pop_back();
            if (index < count && !reachable[index]) {
                reachable[index] = true;
                starts.push_back(edges[index * 2]);
                starts.push_back(edges[index * 2 + 1]);
            }
        }
        for (std::size_t i = 0; i < count; ++i) {
            CHECK(full.alive(a[i]) == reachable[i] && slices.alive(b[i]) == reachable[i]);
        }
    }
}

}  // namespace

int main() {
    test_stress_cycle_and_handles();
    test_failed_updates_are_atomic();
    test_array_byref_is_the_only_root();
    test_explicit_frame_unwind_and_root_kinds();
    test_mixed_generation_graph(false);
    test_mixed_generation_graph(true);
    test_incremental_writes_and_copy();
    test_long_chain_without_recursion();
    test_incremental_matches_full();
    std::puts("TEST-006 GC OK");
}
