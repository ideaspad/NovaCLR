#include "gc/precise_heap.h"

#include <array>
#include <cstdio>
#include <cstdlib>

namespace {

using namespace novaclr;
using namespace novaclr::gc;

void check(bool result, int line) {
    if (!result) {
        std::fprintf(stderr, "Incremental heap assertion at line %d\n", line);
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

constexpr std::uint32_t word = sizeof(std::uintptr_t);
constexpr std::uint32_t vertices = 192;
constexpr std::uint32_t live = 128;
using Set = std::array<bool, vertices>;

// Two disjoint cycles. Additional edges never cross between the two groups.
// The expected set depends only on the hand-constructed graph, not a GC map.
Set frozen(const HeapType& array, std::uint32_t budget) {
    PreciseHeap heap(1 << 20, vertices);
    std::array<ObjectRef, vertices> refs;
    for (auto& object : refs) {
        object = heap.allocate(array, 3);
    }
    for (std::uint32_t i = 0; i < vertices; ++i) {
        const auto base = i < live ? 0u : live;
        const auto size = i < live ? live : vertices - live;
        heap.write_reference(refs[i], word, refs[base + (i + 1) % size]);
        heap.write_reference(refs[i], 2 * word, refs[base + (i * 11 + 7) % size]);
        heap.write_reference(refs[i], 3 * word, refs[i]);
    }
    const ObjectRef roots[]{refs[0], {}, refs[0]};
    CollectionStats stats;
    if (budget) {
        heap.prepare_incremental(8192);
        heap.begin_incremental(roots, 3);
        for (std::uint32_t step = 0; !heap.mark_slice(budget); ++step) {
            CHECK(step < 3 * live && heap.live_objects() == vertices);
        }
        stats = heap.finish_incremental(roots, 3);
        CHECK(stats.slices == (3 * live + budget - 1) / budget);
    } else {
        stats = heap.collect(roots, 3);
    }
    CHECK(!stats.fell_back && stats.barrier_marks == 0 && stats.roots == 2);
    CHECK(stats.objects_marked == live && stats.references_scanned == live * 3);
    CHECK(stats.objects_freed == vertices - live && heap.live_objects() == live);
    Set result{};
    for (std::uint32_t i = 0; i < vertices; ++i) {
        result[i] = heap.alive(refs[i]);
        CHECK(result[i] == (i < live));
    }
    return result;
}

void changed_graph(const HeapType& array) {
    PreciseHeap heap(1 << 20, 1024);
    heap.prepare_incremental(8192);
    const auto black = heap.allocate(array, 2);
    const auto lost = heap.allocate(array, 0);
    heap.write_reference(black, word, lost);
    heap.begin_incremental(&black, 1);
    CHECK(heap.mark_slice(3));
    // Queue drained, but final root confirmation has not happened. Allocation
    // between slices can rehash the block index while work is still pending.
    const auto first = heap.allocate(array, 1);
    heap.write_reference(black, word, first);
    for (int i = 0; i < 256; ++i) {
        heap.allocate(array, 0);
    }
    const auto transitive = heap.allocate(array, 0);
    heap.write_reference(first, word, transitive);
    heap.write_reference(first, word, transitive);
    const auto late = heap.allocate(array, 1);
    const auto leaf = heap.allocate(array, 0);
    heap.write_reference(late, word, leaf);
    // Rejected writes must leave both the slot and the barrier unchanged.
    reject(Error::BadArgument, [&] { heap.write_reference(black, 1, late); });
    reject(Error::StaleHandle, [&] { heap.write_reference(black, word, {late.address, lost.generation}); });
    CHECK(heap.read_reference(black, word) == first);
    const ObjectRef final_roots[]{black, late};
    const auto result = heap.finish_incremental(final_roots, 2);
    CHECK(!result.fell_back && result.barrier_marks == 2 && result.roots == 2);
    CHECK(heap.alive(lost) && heap.alive(transitive) && heap.alive(leaf));
    CHECK(result.objects_freed == 256 && result.objects_marked == 6);
    // One former child floated for a cycle. The exact graph is stable now.
    const auto stable = heap.collect(final_roots, 2);
    CHECK(stable.objects_freed == 1 && !heap.alive(lost) && stable.objects_marked == 5);
    CHECK(heap.read_reference(black, word) == first && heap.read_reference(first, word) == transitive);
    CHECK(heap.read_reference(late, word) == leaf);
    CHECK(heap.collect(nullptr, 0).objects_freed == 5);
}

// Apply identical mutations to separate heaps. Their object addresses and
// generations differ, so compare membership by the original allocation index.
void compare_mutating_heap(const HeapType& array) {
    struct Graph {
        PreciseHeap heap{65536, 256};
        ObjectRef root;
        std::array<ObjectRef, 128> leaves{};

        explicit Graph(const HeapType& type) : root(heap.allocate(type, 128)) {
            for (std::uint32_t i = 0; i < leaves.size(); ++i) {
                leaves[i] = heap.allocate(type, 0);
                heap.write_reference(root, (i + 1) * word, leaves[i]);
            }
        }

        void move_to_front(std::uint32_t index) {
            const auto tail = (128 - index) * word;
            const auto child = heap.read_reference(root, tail);
            heap.write_reference(root, (1 + index) * word, child);
            heap.write_reference(root, tail, {});
        }
    };
    Graph incremental(array);
    Graph reference(array);
    auto& heap = incremental.heap;
    heap.prepare_incremental(512);
    heap.begin_incremental(&incremental.root, 1);
    for (std::uint32_t i = 0; i < 64; ++i) {
        // Scan one old edge and its leaf. Subsequent slices also retire the
        // leaf discovered by the previous barrier. All writes go behind the
        // cursor before either heap drops the last unscanned path.
        CHECK(!heap.mark_slice(i == 0 ? 2 : 3));
        incremental.move_to_front(i);
        reference.move_to_front(i);
    }
    const auto marked = heap.finish_incremental(&incremental.root, 1);
    CHECK(!marked.fell_back && marked.barrier_marks == 64 && marked.objects_marked == 129);
    const auto full = reference.heap.collect(&reference.root, 1);
    CHECK(full.objects_marked == 65 && full.objects_freed == 64);
    for (std::size_t i = 0; i < reference.leaves.size(); ++i) {
        if (reference.heap.alive(reference.leaves[i])) {
            CHECK(heap.alive(incremental.leaves[i]));
        }
    }
    const auto stable = heap.collect(&incremental.root, 1);
    CHECK(stable.objects_freed == 64 && stable.objects_marked == full.objects_marked);
    for (std::size_t i = 0; i < reference.leaves.size(); ++i) {
        CHECK(heap.alive(incremental.leaves[i]) == reference.heap.alive(reference.leaves[i]));
    }
    CHECK(heap.live_bytes() == reference.heap.live_bytes());
}

void construction_during_mark(const HeapType& array) {
    using namespace types;
    const auto length = ManagedLayout::primitive({word, 8}, StorageKind::Int32);
    const auto unit = ManagedLayout::primitive({word, 8}, StorageKind::Int16);
    const auto data = ManagedLayout::aggregate({word, 8}, {&length, &unit},
                                               LayoutRule::Sequential, 2, StorageKind::ObjectData);
    const HeapType string{HeapShape::String, data};
    PreciseHeap heap(4096, 16);
    heap.prepare_incremental(1024);
    const auto parent = heap.allocate(array, 1);
    heap.begin_incremental(&parent, 1);
    CHECK(heap.mark_slice(8));
    const auto pending = heap.begin_string(string, 1);
    heap.begin_string_write(pending);
    const std::uint8_t bytes[] = {0x41, 0};
    heap.write_string_bytes(pending, 4, bytes, 1);
    reject(Error::Unsupported, [&] { heap.write_reference(parent, word, pending); });
    CHECK(heap.read_reference(parent, word) == ObjectRef{});
    const ObjectRef roots[]{parent, pending};
    const auto first = heap.finish_incremental(roots, 2);
    CHECK(!first.fell_back && first.objects_marked == 2 && first.barrier_marks == 0);
    CHECK(heap.building_string(pending));
    heap.begin_incremental(roots, 2);
    heap.write_string_bytes(pending, 5, bytes + 1, 1);
    heap.finish_string(pending);
    heap.write_reference(parent, word, pending);
    CHECK(!heap.finish_incremental(&parent, 1).fell_back);
    CHECK(heap.alive(pending) && !heap.building_string(pending));

    // A constructor can complete and lose its stack slot between two stops.
    // Publishing into a scanned owner must shade the newly frozen object.
    heap.begin_incremental(&parent, 1);
    CHECK(heap.mark_slice(8));
    const auto late = heap.begin_string(string, 1);
    heap.begin_string_write(late);
    heap.write_string_bytes(late, 4, bytes, 2);
    heap.finish_string(late);
    heap.write_reference(parent, word, late);
    const auto last = heap.finish_incremental(&parent, 1);
    CHECK(!last.fell_back && last.barrier_marks == 1 && heap.alive(late));
    CHECK(heap.collect(&parent, 1).objects_freed == 1 && !heap.alive(pending));

    // Same for untouched zero-string construction frozen via finish_zero_string.
    heap.begin_incremental(&parent, 1);
    CHECK(heap.mark_slice(8));
    const auto zero_str = heap.begin_string(string, 3);
    heap.begin_string_write(zero_str);
    reject(Error::Unsupported, [&] { heap.write_reference(parent, word, zero_str); });
    heap.finish_zero_string(zero_str);
    heap.write_reference(parent, word, zero_str);
    const auto zero_done = heap.finish_incremental(&parent, 1);
    CHECK(!zero_done.fell_back && zero_done.barrier_marks == 1 && heap.alive(zero_str));
    CHECK(!heap.building_string(zero_str) && heap.string_length(zero_str) == 3);
    CHECK(heap.collect(&parent, 1).objects_freed == 1 && !heap.alive(late) && heap.alive(zero_str));
}

void fallback_and_recovery(const HeapType& array) {
    PreciseHeap heap(4096, 64);
    const auto parent = heap.allocate(array, 2);
    const auto child = heap.allocate(array, 0);
    const auto garbage = heap.allocate(array, 0);
    heap.write_reference(parent, 2 * word, child);
    heap.prepare_incremental(1);
    CHECK(heap.queue_capacity() == 0);
    heap.begin_incremental(&parent, 1);
    CHECK(heap.needs_full() && heap.mark_slice(1));
    CHECK(heap.live_objects() == 3);
    CHECK(heap.finish_incremental(&parent, 1).fell_back && !heap.alive(garbage));
    // One work record fits on both targets. A late root, a grey store and a
    // branching trace each exhaust it through a different path.
    heap.prepare_incremental(16);
    CHECK(heap.queue_capacity() == 1);
    const auto other = heap.allocate(array, 0);
    const ObjectRef roots[]{parent, other};
    heap.begin_incremental(&parent, 1);
    const auto final = heap.finish_incremental(roots, 2);
    CHECK(final.fell_back && final.roots == 2 && final.objects_marked == 3);
    heap.begin_incremental(&parent, 1);
    CHECK(!heap.mark_slice(1));
    heap.write_reference(parent, word, other);
    CHECK(heap.needs_full() && heap.read_reference(parent, word) == other);
    CHECK(heap.finish_incremental(&parent, 1).fell_back && heap.live_objects() == 3);
    heap.begin_incremental(&parent, 1);
    CHECK(heap.mark_slice(1) && heap.needs_full());
    CHECK(heap.finish_incremental(&parent, 1).fell_back && heap.alive(other));
    heap.begin_incremental(roots, 2);
    CHECK(heap.needs_full());
    CHECK(heap.collect(&parent, 1).fell_back && !heap.incremental_active());

    heap.prepare_incremental(1024);
    reject(Error::WrongState, [&] { heap.mark_slice(1); });
    reject(Error::WrongState, [&] { heap.finish_incremental(roots, 2); });
    heap.begin_incremental(&parent, 1);
    reject(Error::WrongState, [&] { heap.begin_incremental(roots, 2); });
    reject(Error::WrongState, [&] { heap.prepare_incremental(0); });
    reject(Error::BadArgument, [&] { heap.mark_slice(0); });
    CHECK(!heap.mark_slice(1));
    const ObjectRef stale{parent.address, child.generation};
    reject(Error::InternalError, [&] { heap.finish_incremental(&stale, 1); });
    CHECK(!heap.incremental_active() && !heap.needs_full() && heap.live_objects() == 3);
    reject(Error::InternalError, [&] {
        heap.collect_from([&](auto visit) {
            visit(parent);
            heap.write_reference(parent, word, {});
        }, CollectionPhase::Begin);
    });
    CHECK(!heap.incremental_active() && heap.read_reference(parent, word) == other);
    heap.begin_incremental(&parent, 1);
    CHECK(!heap.finish_incremental(&parent, 1).fell_back && heap.live_objects() == 3);
    heap.begin_incremental(nullptr, 0);
    CHECK(heap.finish_incremental(nullptr, 0).objects_freed == 3);
}

void incremental_weak_dependent_finalizer_fallback(const HeapType& array) {
    using namespace types;
    const auto ref = ManagedLayout::primitive({word, 8}, StorageKind::Reference);
    const auto obj_layout = ManagedLayout::aggregate({word, 8}, {&ref}, LayoutRule::Sequential, 0,
                                                     StorageKind::ObjectData);
    const HeapType ordinary{HeapShape::Object, obj_layout, false, 1};
    const HeapType finalizable{HeapShape::Object, obj_layout, true, 2};

    // 1. Clean incremental cycle advances epochs only at Finish, never at Begin/slice/abort.
    {
        PreciseHeap heap(8192, 64);
        heap.prepare_incremental(1024);
        const auto root = heap.allocate(array, 1);
        CHECK(heap.collection_epoch() == 0 && heap.finalizer_drain_epoch() == 0);
        heap.begin_incremental(&root, 1);
        CHECK(heap.collection_epoch() == 0 && heap.finalizer_drain_epoch() == 0);
        CHECK(heap.mark_slice(4));
        CHECK(heap.collection_epoch() == 0 && heap.finalizer_drain_epoch() == 0);
        const ObjectRef stale{root.address, root.generation + 1};
        reject(Error::InternalError, [&] { heap.finish_incremental(&stale, 1); });
        CHECK(heap.collection_epoch() == 0 && heap.finalizer_drain_epoch() == 0);
        heap.begin_incremental(&root, 1);
        CHECK(heap.mark_slice(4));
        const auto stats = heap.finish_incremental(&root, 1);
        CHECK(!stats.fell_back && heap.collection_epoch() == 1 && heap.finalizer_drain_epoch() == 1);
        CHECK(heap.finalizers_drained(1));
    }

    // 2. Existing weak/dependent/finalizable objects force fallback from Begin;
    //    short weaks clear before finalizer promotion, dependent chains on promoted
    //    finalizers stay alive, unrooted back-edge cycles collect, and cleared short
    //    weaks never resurrect on a later incremental cycle.
    {
        PreciseHeap heap(16384, 64);
        heap.prepare_incremental(1024);
        const auto fin = heap.allocate_finalizable(finalizable, 19);
        const auto child = heap.allocate(ordinary);
        const auto dep = heap.allocate(ordinary);
        const auto cyc_k = heap.allocate(ordinary);
        const auto cyc_v = heap.allocate(ordinary);
        heap.write_reference(fin, 0, child);
        heap.write_reference(cyc_v, 0, cyc_k);
        const auto dh_cyc = heap.make_weak(WeakKind::Dependent, cyc_k, cyc_v);
        const auto dh_fin = heap.make_weak(WeakKind::Dependent, child, dep);
        const auto sw_fin = heap.make_weak(WeakKind::Short, fin);
        const auto sw_dep = heap.make_weak(WeakKind::Short, dep);
        const auto lw_fin = heap.make_weak(WeakKind::TrackResurrection, fin);
        const auto lw_dep = heap.make_weak(WeakKind::TrackResurrection, dep);

        heap.begin_incremental(&fin, 1);
        CHECK(heap.needs_full() && heap.mark_slice(2) && heap.live_objects() == 5);
        CHECK(heap.collection_epoch() == 0 && heap.finalizer_drain_epoch() == 0);
        const auto first = heap.finish_incremental(nullptr, 0);
        CHECK(first.fell_back && first.objects_freed == 2 && first.objects_marked == 3);
        CHECK(heap.collection_epoch() == 1 && heap.finalizer_drain_epoch() == 0);
        CHECK(!heap.finalizers_drained(1) && heap.pending_finalizers() == 1);
        CHECK(!heap.alive(cyc_k) && !heap.alive(cyc_v));
        CHECK(heap.weak_targets(dh_cyc).primary == ObjectRef{});
        CHECK(heap.weak_targets(sw_fin).primary == ObjectRef{} && heap.weak_targets(sw_dep).primary == ObjectRef{});
        CHECK(heap.weak_targets(lw_fin).primary == fin && heap.weak_targets(lw_dep).primary == dep);
        CHECK(heap.weak_targets(dh_fin).primary == child && heap.weak_targets(dh_fin).secondary == dep);

        // Incremental cycle while fin is queued must keep fin/child/dep alive and not resurrect sw_fin.
        heap.begin_incremental(nullptr, 0);
        CHECK(heap.needs_full() && heap.finish_incremental(nullptr, 0).fell_back);
        CHECK(heap.alive(fin) && heap.alive(child) && heap.alive(dep) && heap.pending_finalizers() == 1);
        CHECK(heap.weak_targets(sw_fin).primary == ObjectRef{} && heap.weak_targets(lw_fin).primary == fin);
        CHECK(heap.collection_epoch() == 2 && heap.finalizer_drain_epoch() == 0);

        // Incremental cycle while fin is running must keep fin/child/dep alive.
        FinalizerWork work;
        CHECK(heap.take_finalizer(work) && work.object == fin);
        heap.begin_incremental(nullptr, 0);
        CHECK(heap.needs_full() && heap.finish_incremental(nullptr, 0).fell_back);
        CHECK(heap.alive(fin) && heap.alive(child) && heap.alive(dep) && heap.finalizer_running());
        CHECK(heap.collection_epoch() == 3 && heap.finalizer_drain_epoch() == 0);

        heap.complete_finalizer(work, true);
        CHECK(!heap.take_finalizer(work) && heap.finalizer_drain_epoch() == 3 && heap.finalizers_drained(3));
        heap.begin_incremental(nullptr, 0);
        const auto swept = heap.finish_incremental(nullptr, 0);
        CHECK(swept.fell_back && swept.objects_freed == 3 && heap.live_objects() == 0);
        CHECK(heap.weak_targets(lw_fin).primary == ObjectRef{} && heap.weak_targets(dh_fin).primary == ObjectRef{});
        CHECK(heap.collection_epoch() == 4 && heap.finalizer_drain_epoch() == 4);
    }

    // 3. Mid-cycle creation of dependent handle after mark_slice already marked objects:
    //    must discard partial mark so unrooted cycle/floating garbage is not retained.
    {
        PreciseHeap heap(8192, 64);
        heap.prepare_incremental(1024);
        const auto a = heap.allocate(ordinary);
        const auto b = heap.allocate(ordinary);
        heap.write_reference(a, 0, b);
        heap.begin_incremental(&a, 1);
        CHECK(!heap.needs_full() && heap.mark_slice(8));
        // Both a and b were marked by mark_slice; now drop a and attach a dependent cycle.
        heap.write_reference(b, 0, a);
        const auto dh = heap.make_weak(WeakKind::Dependent, a, b);
        CHECK(heap.needs_full());
        const auto done = heap.finish_incremental(nullptr, 0);
        CHECK(done.fell_back && done.objects_freed == 2 && !heap.alive(a) && !heap.alive(b));
        CHECK(heap.weak_targets(dh).primary == ObjectRef{} && heap.weak_targets(dh).secondary == ObjectRef{});
    }

    // 4. close_finalizers() during an otherwise non-fallback incremental cycle prevents drain advance.
    {
        PreciseHeap heap(8192, 64);
        heap.prepare_incremental(1024);
        const auto a = heap.allocate(ordinary);
        heap.begin_incremental(&a, 1);
        CHECK(!heap.needs_full() && heap.mark_slice(4));
        heap.close_finalizers();
        const auto done = heap.finish_incremental(&a, 1);
        CHECK(!done.fell_back && heap.collection_epoch() == 1 && heap.finalizer_drain_epoch() == 0);
        CHECK(heap.finalizers_closed() && !heap.finalizers_drained(0) && !heap.finalizers_drained(1));
    }
}

// Side-by-side full GC vs incremental->full fallback parity across finalizers,
// suppressions, reverse-registered dependent chains, rootless C->A cycles,
// short/long weaks, and drain epochs (TEST-080 #2).
void incremental_full_parity_deferred_graph() {
    using namespace types;
    const auto ref = ManagedLayout::primitive({word, 8}, StorageKind::Reference);
    const auto obj_layout = ManagedLayout::aggregate({word, 8}, {&ref}, LayoutRule::Sequential, 0,
                                                     StorageKind::ObjectData);
    const HeapType ordinary{HeapShape::Object, obj_layout, false, 1};
    const HeapType finalizable{HeapShape::Object, obj_layout, true, 2};

    struct Scenario {
        PreciseHeap heap{65536, 128};
        ObjectRef root_a, b, c;           // Rooted reverse chain A->B->C
        ObjectRef cyc_a, cyc_b, cyc_c;    // Unrooted reverse chain A->B->C + C->A back-edge
        ObjectRef f_live, f_dead, f_dep;  // Rooted finalizer; unrooted finalizer + dependent
        ObjectRef f_supp, f_dup;          // Suppressed finalizer; 2x-reg + 1x-suppress finalizer
        WeakHandle dh_bc, dh_ab, dh_cyc_bc, dh_cyc_ab, dh_f_dep;
        WeakHandle sw_f_dead, sw_f_dep, lw_f_dead, lw_f_dep;

        Scenario(const HeapType& ord, const HeapType& fin, bool incremental) {
            if (incremental) {
                heap.prepare_incremental(4096);
            }
            root_a = heap.allocate(ord);
            b = heap.allocate(ord);
            c = heap.allocate(ord);
            dh_bc = heap.make_weak(WeakKind::Dependent, b, c);
            dh_ab = heap.make_weak(WeakKind::Dependent, root_a, b);

            cyc_a = heap.allocate(ord);
            cyc_b = heap.allocate(ord);
            cyc_c = heap.allocate(ord);
            heap.write_reference(cyc_c, 0, cyc_a);
            dh_cyc_bc = heap.make_weak(WeakKind::Dependent, cyc_b, cyc_c);
            dh_cyc_ab = heap.make_weak(WeakKind::Dependent, cyc_a, cyc_b);

            f_live = heap.allocate_finalizable(fin, 11);
            f_dead = heap.allocate_finalizable(fin, 13);
            f_dep = heap.allocate(ord);
            dh_f_dep = heap.make_weak(WeakKind::Dependent, f_dead, f_dep);
            sw_f_dead = heap.make_weak(WeakKind::Short, f_dead);
            sw_f_dep = heap.make_weak(WeakKind::Short, f_dep);
            lw_f_dead = heap.make_weak(WeakKind::TrackResurrection, f_dead);
            lw_f_dep = heap.make_weak(WeakKind::TrackResurrection, f_dep);

            f_supp = heap.allocate_finalizable(fin, 17);
            heap.suppress_finalize(f_supp);

            f_dup = heap.allocate_finalizable(fin, 19);
            heap.reregister_finalize(f_dup);
            heap.suppress_finalize(f_dup);
        }

        CollectionStats step(const ObjectRef* roots, std::size_t count, bool incremental) {
            if (!incremental) {
                return heap.collect(roots, count);
            }
            heap.begin_incremental(roots, count);
            CHECK(heap.needs_full());
            CHECK(heap.mark_slice(1));
            const auto stats = heap.finish_incremental(roots, count);
            CHECK(stats.fell_back);
            return stats;
        }
    };

    Scenario ref_s(ordinary, finalizable, false);
    Scenario inc_s(ordinary, finalizable, true);

    auto assert_parity = [&](const CollectionStats& a, const CollectionStats& b) {
        CHECK(a.roots == b.roots);
        CHECK(a.objects_marked == b.objects_marked);
        CHECK(a.objects_freed == b.objects_freed);
        CHECK(a.bytes_freed == b.bytes_freed);
        CHECK(ref_s.heap.live_objects() == inc_s.heap.live_objects());
        CHECK(ref_s.heap.live_bytes() == inc_s.heap.live_bytes());
        CHECK(ref_s.heap.pending_finalizers() == inc_s.heap.pending_finalizers());
        CHECK(ref_s.heap.collection_epoch() == inc_s.heap.collection_epoch());
        CHECK(ref_s.heap.finalizer_drain_epoch() == inc_s.heap.finalizer_drain_epoch());
        CHECK(ref_s.heap.alive(ref_s.root_a) == inc_s.heap.alive(inc_s.root_a));
        CHECK(ref_s.heap.alive(ref_s.b) == inc_s.heap.alive(inc_s.b));
        CHECK(ref_s.heap.alive(ref_s.c) == inc_s.heap.alive(inc_s.c));
        CHECK(ref_s.heap.alive(ref_s.cyc_a) == inc_s.heap.alive(inc_s.cyc_a));
        CHECK(ref_s.heap.alive(ref_s.cyc_b) == inc_s.heap.alive(inc_s.cyc_b));
        CHECK(ref_s.heap.alive(ref_s.cyc_c) == inc_s.heap.alive(inc_s.cyc_c));
        CHECK(ref_s.heap.alive(ref_s.f_live) == inc_s.heap.alive(inc_s.f_live));
        CHECK(ref_s.heap.alive(ref_s.f_dead) == inc_s.heap.alive(inc_s.f_dead));
        CHECK(ref_s.heap.alive(ref_s.f_dep) == inc_s.heap.alive(inc_s.f_dep));
        CHECK(ref_s.heap.alive(ref_s.f_supp) == inc_s.heap.alive(inc_s.f_supp));
        CHECK(ref_s.heap.alive(ref_s.f_dup) == inc_s.heap.alive(inc_s.f_dup));
        auto same_weak = [&](WeakHandle h1, WeakHandle h2) {
            const auto t1 = ref_s.heap.weak_targets(h1);
            const auto t2 = inc_s.heap.weak_targets(h2);
            CHECK((t1.primary.address != 0) == (t2.primary.address != 0));
            CHECK((t1.secondary.address != 0) == (t2.secondary.address != 0));
        };
        same_weak(ref_s.dh_ab, inc_s.dh_ab);
        same_weak(ref_s.dh_bc, inc_s.dh_bc);
        same_weak(ref_s.dh_cyc_ab, inc_s.dh_cyc_ab);
        same_weak(ref_s.dh_cyc_bc, inc_s.dh_cyc_bc);
        same_weak(ref_s.dh_f_dep, inc_s.dh_f_dep);
        same_weak(ref_s.sw_f_dead, inc_s.sw_f_dead);
        same_weak(ref_s.sw_f_dep, inc_s.sw_f_dep);
        same_weak(ref_s.lw_f_dead, inc_s.lw_f_dead);
        same_weak(ref_s.lw_f_dep, inc_s.lw_f_dep);
    };

    // Round 1: root_a and f_live rooted -> cyc_a/b/c + f_supp freed (4), f_dead + f_dup queued (2).
    const ObjectRef ref_roots[]{ref_s.root_a, ref_s.f_live};
    const ObjectRef inc_roots[]{inc_s.root_a, inc_s.f_live};
    const auto s1_ref = ref_s.step(ref_roots, 2, false);
    const auto s1_inc = inc_s.step(inc_roots, 2, true);
    assert_parity(s1_ref, s1_inc);
    CHECK(s1_ref.objects_freed == 4 && s1_ref.objects_marked == 7 && ref_s.heap.pending_finalizers() == 2);
    CHECK(ref_s.heap.weak_targets(ref_s.sw_f_dead).primary == ObjectRef{});
    CHECK(ref_s.heap.weak_targets(ref_s.lw_f_dead).primary == ref_s.f_dead);
    CHECK(ref_s.heap.weak_targets(ref_s.dh_f_dep).secondary == ref_s.f_dep);

    // Drain both heaps completely and compare on Round 2.
    auto drain_all = [](PreciseHeap& heap) {
        std::uint32_t count = 0;
        FinalizerWork work;
        while (heap.take_finalizer(work)) {
            ++count;
            heap.complete_finalizer(work, true);
        }
        return count;
    };
    CHECK(drain_all(ref_s.heap) == 2 && drain_all(inc_s.heap) == 2);
    CHECK(ref_s.heap.finalizers_drained(1) && inc_s.heap.finalizers_drained(1));

    // Round 2: f_dead, f_dep, f_dup all collect (3 freed); root_a->b->c + f_live survive (4).
    const auto s2_ref = ref_s.step(ref_roots, 2, false);
    const auto s2_inc = inc_s.step(inc_roots, 2, true);
    assert_parity(s2_ref, s2_inc);
    CHECK(s2_ref.objects_freed == 3 && s2_ref.objects_marked == 4 && ref_s.heap.pending_finalizers() == 0);

    // Round 3: drop all roots -> root_a/b/c freed (3), f_live promoted (1).
    const auto s3_ref = ref_s.step(nullptr, 0, false);
    const auto s3_inc = inc_s.step(nullptr, 0, true);
    assert_parity(s3_ref, s3_inc);
    CHECK(s3_ref.objects_freed == 3 && s3_ref.objects_marked == 1 && ref_s.heap.pending_finalizers() == 1);
    CHECK(drain_all(ref_s.heap) == 1 && drain_all(inc_s.heap) == 1);

    // Round 4: f_live freed -> both heaps completely empty.
    const auto s4_ref = ref_s.step(nullptr, 0, false);
    const auto s4_inc = inc_s.step(nullptr, 0, true);
    assert_parity(s4_ref, s4_inc);
    CHECK(s4_ref.objects_freed == 1 && ref_s.heap.live_objects() == 0 && inc_s.heap.live_objects() == 0);
}

}  // namespace

int main() {
    const auto references = types::ManagedLayout::primitive({word, 8}, types::StorageKind::Reference);
    const HeapType array{HeapShape::Array, references};
    const auto expected = frozen(array, 0);
    for (const auto steps : {1u, 2u, 7u, 64u, 1000u}) {
        CHECK(frozen(array, steps) == expected);
    }
    changed_graph(array);
    compare_mutating_heap(array);
    construction_during_mark(array);
    fallback_and_recovery(array);
    incremental_weak_dependent_finalizer_fallback(array);
    incremental_full_parity_deferred_graph();
    std::puts("Incremental GC OK: 128/192 survivors, five budgets, 64 live rewrites, late roots, barriers and full fallback");
}
