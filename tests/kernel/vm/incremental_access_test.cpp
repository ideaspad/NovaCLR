#include "vm/managed_values.h"
#include "vm/managed_move.h"

#include <cstdint>
#include <cstdio>

namespace {

using namespace novaclr;
using namespace novaclr::gc;
using namespace novaclr::types;
using namespace novaclr::vm;

void check(bool condition, int line) {
    if (!condition) {
        throw line;
    }
}
#define CHECK(condition) check((condition), __LINE__)

template<class Operation>
void rejected(Operation operation) {
    try {
        operation();
    } catch (const Failure& failure) {
        if (failure.code == Error::Unsupported) {
            return;
        }
        throw;
    }
    throw __LINE__;
}

struct Graph {
    const LayoutTarget target{8, 8};
    const ManagedLayout number = ManagedLayout::primitive(target, StorageKind::Int64);
    const ManagedLayout reference = ManagedLayout::primitive(target, StorageKind::Reference);
    const ManagedLayout inner = ManagedLayout::aggregate(target, {&reference, &reference});
    const ManagedLayout nested = ManagedLayout::aggregate(target, {&number, &inner});
    const HeapType box{HeapShape::Box, number};
    const HeapType mixed{HeapShape::Array, nested};
    const HeapType pointers{HeapShape::Array, reference};
    PreciseHeap heap{1u << 20, 64};
    CallStack stack{4, 32};
    ManagedValues values{stack, heap};

    Graph() {
        CHECK(nested.size_bytes() == 24 && nested.reference_offsets().size() == 2);
        CHECK(nested.reference_offsets()[0] == 8 && nested.reference_offsets()[1] == 16);
        stack.enter({1, 0x06000001, 8, 0}, nullptr, 0);
        values.push();
        heap.prepare_incremental(4096);
    }

    CollectionStats trace(CollectionPhase phase) {
        return heap.collect_from([&](auto mark) {
            values.visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
                mark(ObjectRef{address, generation});
            });
        }, phase);
    }

    void start(const ManagedAccess& array, std::uint32_t edges) {
        // The only root is an internal element byref carried into a child.
        values.set_address(0, array.slice(0, 8));
        stack.call({2, 0x06000002, 5, 1}, 0, 2, no_slot);
        values.enter(0, 1);
        values.clear_at(0, 0);
        trace(CollectionPhase::Begin);
        CHECK(heap.incremental_active() && !heap.mark_slice(edges));
    }

    void finish(std::uint64_t expected, std::uint64_t marks, bool fallback = false,
                std::uint64_t root_count = 1) {
        const auto stats = trace(CollectionPhase::Finish);
        CHECK(!heap.incremental_active() && stats.fell_back == fallback);
        CHECK(stats.objects_marked == expected && heap.live_objects() == expected);
        if (!fallback) {
            CHECK(stats.barrier_marks == marks && stats.slices > 0);
        }
        const auto frozen = trace(CollectionPhase::Full);
        CHECK(frozen.objects_marked == expected && frozen.objects_freed == 0 && frozen.roots == root_count);
        values.returned(no_slot, no_slot);
        stack.ret(no_slot);
        CHECK(trace(CollectionPhase::Full).objects_freed == expected);
    }
};

enum class Mutation { Direct, HeapCopy, ValueCopy, Byref, Buffer };

void back_edge(Mutation path, bool fallback = false) {
    Graph g;
    if (fallback) {
        // One queued, partly scanned owner leaves no room for a white child.
        for (std::size_t n = 1; n <= 1024; n *= 2) {
            g.heap.prepare_incremental(n);
            if (g.heap.queue_capacity()) {
                break;
            }
        }
        CHECK(g.heap.queue_capacity() == 1);
    }
    const auto d = g.heap.allocate(g.mixed, 2);
    const auto s = g.heap.allocate(g.mixed, 1);
    const auto a = g.heap.allocate(g.box);
    const auto b = g.heap.allocate(g.box);
    const auto decoy = g.heap.allocate(g.box);
    const auto array = ManagedAccess::elements(g.heap, d, 0, 2);
    const auto src = ManagedAccess::elements(g.heap, s, 0, 1);
    src.slice(0, 8).store_bits(decoy.address);
    src.slice(8, 8).store_reference(a);
    src.slice(16, 8).store_reference(b);
    // D[1] is the sole path to S, and that edge has not yet been scanned.
    array.slice(32, 8).store_reference(s);
    g.start(array, 2);
    CHECK(array.slice(32, 8).load_reference() == s);
    const auto dst = array.slice(0, 24);
    rejected([&] { dst.read_only().copy_from(src); });
    rejected([&] { dst.slice(0, 20).copy_from(src.slice(0, 20)); });
    rejected([&] { dst.slice(8, 8).store_bits(a.address); });
    CHECK(dst.slice(0, 8).load_bits() == 0 && dst.slice(8, 8).load_reference() == ObjectRef{});
    switch (path) {
    case Mutation::Direct:
        dst.slice(0, 8).store_bits(src.slice(0, 8).load_bits());
        dst.slice(8, 8).store_reference(src.slice(8, 8).load_reference());
        dst.slice(16, 8).store_reference(src.slice(16, 8).load_reference());
        break;
    case Mutation::HeapCopy:
        dst.copy_from(src);
        break;
    case Mutation::Buffer:
        rejected([&] { buffer_move(g.values.view(dst), g.values.view(src), 24, false); });
        buffer_move(g.values.view(dst), g.values.view(src), 24, true);
        break;
    case Mutation::ValueCopy:
        g.values.load_value(1, g.nested, g.values.view(src));
        g.values.view(dst).copy_from(g.values.borrow(1, 0, 24));
        g.values.clear(1);
        break;
    case Mutation::Byref:
        g.values.set_address(1, dst);
        g.values.copy(2, 1);
        g.values.borrow(2, 0, 8).store_bits(decoy.address);
        g.values.borrow(2, 8, 8).store_reference(a);
        g.values.borrow(2, 16, 8).store_reference(b);
        g.values.clear(1);
        g.values.clear(2);
        break;
    }
    CHECK(g.heap.needs_full() == fallback);
    // Remove the old path. Only slots behind the mark cursor reach A and B.
    array.slice(32, 8).clear();
    CHECK(dst.slice(8, 8).load_reference() == a && dst.slice(16, 8).load_reference() == b);
    CHECK(dst.slice(0, 8).load_bits() == decoy.address);
    g.finish(3, 2, fallback);
}

void late_frame_roots() {
    Graph g;
    const auto dst = ManagedAccess::elements(g.heap, g.heap.allocate(g.mixed, 2), 0, 2);
    const auto src = ManagedAccess::elements(g.heap, g.heap.allocate(g.mixed, 1), 0, 1);
    const auto a = g.heap.allocate(g.box);
    const auto b = g.heap.allocate(g.box);
    src.slice(8, 8).store_reference(a);
    src.slice(16, 8).store_reference(b);
    dst.slice(32, 8).store_reference(src.owner());
    g.start(dst, 2);
    g.values.load_value(1, g.nested, g.values.view(src));
    g.values.copy(2, 1);
    g.values.clear(1);
    dst.slice(32, 8).clear();
    // Only the current frame snapshot reaches these two references. A stack
    // value store must not be counted as an insertion into a marked object.
    g.finish(3, 0, false, 3);
}

void object_and_box_payload() {
    const LayoutTarget target{8, 8};
    const auto ref = ManagedLayout::primitive(target, StorageKind::Reference);
    const auto obj = ManagedLayout::aggregate(target, {&ref, &ref}, LayoutRule::Auto, 0,
                                               StorageKind::ObjectData);
    const auto value = ManagedLayout::aggregate(target, {&ref, &ref});
    const HeapType object_type{HeapShape::Object, obj};
    const HeapType box_type{HeapShape::Box, value};
    Graph g;
    const auto dst = ManagedAccess::payload(g.heap, g.heap.allocate(object_type));
    const auto src = ManagedAccess::payload(g.heap, g.heap.allocate(box_type));
    const auto child = g.heap.allocate(g.box);
    src.slice(0, 8).store_reference(child);
    dst.slice(8, 8).store_reference(src.owner());
    g.start(dst, 1);
    dst.copy_from(src);
    CHECK(dst.slice(0, 8).load_reference() == child);
    g.finish(2, 1);
}

void overlapping_move(bool reverse) {
    Graph g;
    const auto array = ManagedAccess::elements(g.heap, g.heap.allocate(g.pointers, 5), 0, 5);
    const ObjectRef items[] = {g.heap.allocate(g.box), g.heap.allocate(g.box), g.heap.allocate(g.box)};
    for (std::uint32_t i = 0; i < 3; ++i) {
        array.slice((i + 1) * 8, 8).store_reference(items[i]);
    }
    g.start(array, 1);
    const auto dst = array.slice(reverse ? 16 : 0, 24);
    buffer_move(g.values.view(dst), g.values.view(array.slice(8, 24)), 24, true);
    array.slice(reverse ? 8 : 24, 8).clear();
    for (std::uint32_t i = 0; i < 3; ++i) {
        CHECK(dst.slice(i * 8, 8).load_reference() == items[i]);
    }
    g.finish(4, 3);
}

void split_nested_value() {
    Graph g;
    constexpr auto batch = ManagedAccess::max_batch_bytes;
    constexpr auto count = batch / 24 + 1;
    static_assert(batch % 24 == 16, "split between two nested references");
    const auto dst = ManagedAccess::elements(g.heap, g.heap.allocate(g.mixed, count), 0, count);
    const auto src = ManagedAccess::elements(g.heap, g.heap.allocate(g.mixed, count), 0, count);
    const auto a = g.heap.allocate(g.box);
    const auto b = g.heap.allocate(g.box);
    src.slice(8, 8).store_reference(a);
    src.slice(batch - 8, 8).store_reference(a);
    src.slice(batch, 8).store_reference(b);
    dst.slice(batch - 8, 8).store_reference(src.owner());
    g.start(dst, 2);
    g.values.set_address(1, src);
    buffer_move(g.values.view(dst), g.values.address(1), batch, true);
    CHECK(!g.heap.mark_slice(1));
    buffer_move(g.values.view(dst).advance(batch), g.values.address(1).advance(batch), 8, true);
    g.values.clear(1);
    CHECK(dst.slice(batch - 8, 8).load_reference() == a && dst.slice(batch, 8).load_reference() == b);
    g.finish(3, 2);
}

}  // namespace

int main() {
    try {
        back_edge(Mutation::Direct);
        back_edge(Mutation::HeapCopy);
        back_edge(Mutation::ValueCopy);
        back_edge(Mutation::Byref);
        back_edge(Mutation::Buffer);
        back_edge(Mutation::HeapCopy, true);
        late_frame_roots();
        object_and_box_payload();
        overlapping_move(false);
        overlapping_move(true);
        split_nested_value();
    } catch (int line) {
        std::fprintf(stderr, "incremental access failed at line %d\n", line);
        return 1;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "unexpected failure %d: %s\n", static_cast<int>(failure.code), failure.reason);
        return 1;
    }
    std::puts("incremental access passed: back edges, aliases, overlap, split values and fallback");
    return 0;
}
