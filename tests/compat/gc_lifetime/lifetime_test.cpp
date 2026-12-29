#include "gc/heap.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

using namespace novaclr::gc;

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "TEST-035 line %d: %s\n", __LINE__, #expression); \
    std::exit(EXIT_FAILURE); \
} } while (false)

Ref target(Heap& heap, Handle handle) {
    Ref object = 0;
    CHECK(heap.resolve(handle, object));
    return object;
}

void collect(Heap& heap, bool incremental) {
    if (!incremental) {
        CHECK(heap.collect());
        return;
    }
    for (std::size_t i = 0; i <= heap.live_count(); ++i) {
        auto state = heap.step(1, 4096);
        if (state == Slice::Complete) {
            return;
        }
        CHECK(state == Slice::Pending);
    }
    CHECK(false);
}

void scenario(int mode, bool incremental) {
    Heap heap;
    const auto item = heap.allocate(sizeof(RefSlot), {0});
    const auto payload = heap.allocate_i32_array(1);
    CHECK(item && payload && heap.write_ref(item, 0, payload));
    CHECK(heap.write_i32(payload, 0, 731));
    CHECK(heap.register_finalizer(item, 0x06000002));
    if (mode == 1 || mode == 2) {
        CHECK(heap.suppress_finalize(item) && heap.suppress_finalize(item));
    }
    if (mode == 2) {
        CHECK(heap.reregister_finalize(item));
    }
    const auto weak = heap.retain(item, RootKind::Weak);
    const auto longer = heap.retain(item, RootKind::WeakTrackResurrection);
    Handle saved{};
    int calls = 0;
    int sum = 0;
    for (int round = 1; round <= 4; ++round) {
        collect(heap, incremental);
        while (heap.pending_finalizers()) {
            FinalizerScope job(heap);
            CHECK(job.object() == item && job.method() == 0x06000002);
            Ref child = 0;
            std::int32_t value = 0;
            CHECK(heap.read_ref(job.object(), 0, child) && child == payload);
            CHECK(heap.read_i32(child, 0, value) && value == 731);
            ++calls;
            sum += value;
            if (mode == 3 && calls == 1) {
                saved = heap.retain(job.object(), RootKind::Static);
                CHECK(saved.id);
            }
            if (mode == 4 && calls == 1) {
                CHECK(heap.reregister_finalize(job.object()));
            }
        }
        std::printf("%d %d %d %d %d %d %d\n", mode, round, calls, sum,
                    target(heap, weak) != 0, target(heap, longer) != 0, saved.id != 0);
        if (round == 2 && saved.id) {
            CHECK(heap.reregister_finalize(target(heap, saved)));
            CHECK(heap.release(saved));
            saved = {};
        }
    }
    CHECK(!heap.live_count() && heap.stats().finalizers_completed == static_cast<std::size_t>(calls));
    CHECK(heap.stats().finalizers_completed == heap.stats().finalizers_queued);
    CHECK(heap.release(weak) && heap.release(longer));
}

void pin(bool incremental) {
    Heap heap;
    const auto array = heap.allocate_i32_array(1);
    CHECK(heap.write_i32(array, 0, 42));
    const auto weak = heap.retain(array, RootKind::Weak);
    const auto handle = heap.retain(array, RootKind::Pinned);
    const std::uint8_t* before = nullptr;
    const std::uint8_t* after = nullptr;
    std::size_t bytes = 0;
    CHECK(heap.pinned_bytes(handle, before, bytes) && bytes == 4);
    collect(heap, incremental);
    CHECK(heap.pinned_bytes(handle, after, bytes) && after == before && bytes == 4);
    std::printf("pin %d\n", target(heap, weak) == array && before == after);
    CHECK(heap.release(handle) && !heap.release(handle));
    CHECK(!heap.pinned_bytes(handle, after, bytes));
    collect(heap, incremental);
    std::printf("free %d\n", target(heap, weak) != 0);
}

void dependent(bool incremental) {
    Heap heap;
    const auto key = heap.allocate(4);
    const auto middle = heap.allocate(4);
    const auto tail = heap.allocate_ref_array(1);
    CHECK(heap.write_ref(tail, 0, key));
    const auto first = heap.retain_dependent(key, middle);
    const auto second = heap.retain_dependent(middle, tail);
    const auto hold = heap.retain(key);
    for (int round = 0; round < 2; ++round) {
        collect(heap, incremental);
        Ref a = 7, b = 7, c = 7, d = 7;
        CHECK(heap.resolve_dependent(first, a, b) && heap.resolve_dependent(second, c, d));
        CHECK(b == c && heap.live_count() == (round ? 0u : 3u));
        std::printf("dependent %d %d\n", a != 0, d != 0);
        if (!round) {
            CHECK(heap.release(hold));
        }
    }
    CHECK(heap.release_dependent(first) && heap.release_dependent(second));
    CHECK(!heap.release_dependent(first));
}

// The typed store indexes objects by ID, but that index is not a strong
// root. Model explicit frame/static snapshots with no retaining handles.
void check_snapshot_finalizers(bool incremental, bool fallback) {
    Heap heap, other;
    constexpr auto width = sizeof(RefSlot);
    const Ref a = heap.allocate(2 * width, {0, width});
    const Ref b = heap.allocate(2 * width, {0, width});
    const Ref payload = heap.allocate_i32_array(1);
    const Ref unrelated = heap.allocate(4);
    const Ref foreign = other.allocate(4);
    CHECK(a && b && payload && unrelated && foreign);
    CHECK(heap.write_ref(a, 0, b) && heap.write_ref(a, width, payload));
    CHECK(heap.copy_fields({b, 0}, {a, 0}, 2 * width));
    CHECK(heap.write_ref(b, 0, a) && heap.write_i32(payload, 0, 407));
    CHECK(heap.register_finalizer(a, 0x06000003) && heap.register_finalizer(b, 0x06000004));
    const auto weak = heap.retain(a, RootKind::Weak);
    const auto longer = heap.retain(b, RootKind::WeakTrackResurrection);
    std::vector<Ref> roots{a, 0, a, unrelated};
    CHECK(!heap.collect({a, foreign}) && !heap.collect(roots, false));
    CHECK(!heap.pending_finalizers() && heap.live_count() == 4);
    CHECK(heap.collect(roots) && heap.live_count() == 4 && !heap.pending_finalizers());
    CHECK(target(heap, weak) == a && target(heap, longer) == b);
    if (incremental) {
        CHECK(heap.step_with_roots(1, 4096, roots) == Slice::Pending);
        CHECK(heap.step_with_roots(1, 4096, {foreign}) == Slice::Rejected);
    }
    roots.assign(1, unrelated);
    if (incremental) {
        CHECK(heap.step_with_roots(16, fallback ? 1 : 4096, roots) ==
              (fallback ? Slice::Fallback : Slice::Complete));
    } else {
        CHECK(heap.collect(roots));
    }
    CHECK(heap.pending_finalizers() == 2 && !target(heap, weak) && target(heap, longer) == b);
    CHECK(heap.collect(roots) && heap.pending_finalizers() == 2 && heap.live_count() == 4);

    unsigned seen = 0;
    for (;;) {
        FinalizerScope job(heap);
        if (!job.object()) {
            break;
        }
        const bool first = job.object() == a;
        CHECK(first || job.object() == b);
        CHECK(job.method() == (first ? 0x06000003u : 0x06000004u));
        seen |= first ? 1u : 2u;
        CHECK(!FinalizerScope(heap).object());
        CHECK(heap.collect(roots) && heap.live_count() == 4);
        Ref child = 0;
        std::int32_t value = 0;
        CHECK(heap.read_ref(job.object(), width, child) && child == payload);
        CHECK(heap.read_i32(child, 0, value) && value == 407);
        if (first) {
            CHECK(heap.reregister_finalize(a));
            roots.push_back(b);
        }
    }
    CHECK(seen == 3 && heap.stats().finalizers_completed == 2);
    // Only the resurrected static remains. The running root must now be
    // gone and the other side is reachable only through the field.
    roots.erase(roots.begin());
    CHECK(heap.collect(roots) && !heap.alive(unrelated) && !heap.pending_finalizers());
    CHECK(!heap.collect({unrelated}) && heap.live_count() == 3);
    CHECK(!target(heap, weak) && target(heap, longer) == b);
    CHECK(heap.write_ref(b, 0, 0));
    CHECK(heap.collect(roots) && heap.pending_finalizers() == 1);
    {
        FinalizerScope job(heap);
        CHECK(job.object() == a && job.method() == 0x06000003);
        CHECK(heap.collect(roots) && heap.alive(a));
    }
    CHECK(heap.collect(roots) && !heap.alive(a) && heap.live_count() == 2);
    CHECK(!heap.reregister_finalize(a) && !heap.register_finalizer(a, 1));
    roots.clear();
    CHECK(heap.collect(roots) && !heap.live_count() && !target(heap, longer));
    CHECK(heap.stats().finalizers_queued == 3 && heap.stats().finalizers_completed == 3);
    CHECK(heap.release(weak) && heap.release(longer));
}

void check_queue_and_unwind() {
    Heap heap;
    const Ref a = heap.allocate(8, {0});
    const Ref b = heap.allocate(8, {0});
    CHECK(heap.write_ref(a, 0, b) && heap.write_ref(b, 0, a));
    CHECK(heap.register_finalizer(a, 10) && heap.register_finalizer(b, 11));
    CHECK(!heap.register_finalizer(a, 12));
    const auto weak = heap.retain(a, RootKind::Weak);
    const auto longer = heap.retain(a, RootKind::WeakTrackResurrection);
    CHECK(heap.step(1, 1) == Slice::Fallback && heap.stats().fallbacks == 1);
    CHECK(heap.pending_finalizers() == 2 && heap.stats().finalizers_queued == 2);
    CHECK(!target(heap, weak) && target(heap, longer) == a);
    CHECK(heap.collect() && heap.pending_finalizers() == 2);
    CHECK(heap.suppress_finalize(b) && heap.pending_finalizers() == 1);
    CHECK(heap.set_weak_target(weak, b) && target(heap, weak) == b);
    CHECK(heap.step(1, 64) == Slice::Pending);
    CHECK(!FinalizerScope(heap).object());
    CHECK(heap.step(1, 64) == Slice::Complete);
    struct Unwind {};
    try {
        FinalizerScope job(heap);
        CHECK(job.object() == a && job.method() == 10);
        CHECK(!FinalizerScope(heap).object());
        CHECK(heap.reregister_finalize(a) && heap.suppress_finalize(a));
        heap.set_stress(true);
        CHECK(heap.allocate(4) && heap.alive(a) && heap.alive(b));
        throw Unwind{};
    } catch (const Unwind&) {
        CHECK(heap.stats().finalizers_completed == 1 && !heap.pending_finalizers());
    }
    CHECK(heap.collect() && !heap.live_count());
    CHECK(!target(heap, weak) && !target(heap, longer));
    CHECK(!heap.reregister_finalize(a) && !heap.suppress_finalize(b));
    CHECK(!heap.set_weak_target(weak, b) && heap.set_weak_target(weak, 0));
}

void check_invalid_handles_and_barriers() {
    Heap heap, other;
    const Ref foreign = other.allocate(4);
    const Ref item = heap.allocate(4);
    const Ref tail = heap.allocate(4);
    const auto strong = heap.retain(item);
    CHECK(!heap.register_finalizer(0, 1) && !heap.register_finalizer(item, 0));
    CHECK(!heap.register_finalizer(foreign, 1) && !heap.reregister_finalize(foreign));
    CHECK(!heap.retain(item, RootKind::Pinned).id && !heap.set_weak_target(strong, item));
    CHECK(!heap.retain_dependent(item, foreign).id && !heap.retain_dependent(0, tail).id);
    Ref a = 100, b = 200;
    CHECK(!heap.resolve_dependent({strong.id}, a, b) && a == 100 && b == 200);
    Frame frame(heap, 2);
    CHECK(frame.set(0, tail) && frame.set(1, item));
    CHECK(heap.step(2, 128) == Slice::Complete);
    CHECK(heap.release(strong));
    CHECK(heap.step(1, 128) == Slice::Pending);
    const auto value = heap.allocate(4);
    const auto edge = heap.retain_dependent(item, value);
    CHECK(heap.step(2, 128) == Slice::Complete && heap.alive(value));
    CHECK(heap.step(1, 128) == Slice::Pending);
    CHECK(heap.release_dependent(edge));
    CHECK(heap.step(2, 128) == Slice::Complete && !heap.alive(value));
    CHECK(heap.stats().retraces == 1);
}

std::int32_t age(const Heap& heap, Ref ref) {
    std::int32_t value = -1;
    CHECK(heap.get_generation(ref, value));
    return value;
}

std::uint64_t count(const Heap& heap, std::int32_t generation) {
    std::uint64_t value = 0;
    CHECK(heap.collection_count(generation, value));
    return value;
}

void generations() {
    Heap heap;
    std::printf("max %d\n", Heap::max_generation);
    std::int32_t generation = -7;
    std::uint64_t value = 321;
    std::printf("null accepted=%d\n", heap.get_generation(0, generation));
    std::printf("negative accepted=%d\n", heap.collect_generation(-1));
    std::printf("count-negative accepted=%d\n", heap.collection_count(-1, value));
    CHECK(generation == -7 && value == 321 && count(heap, 0) == 0);
    std::printf("count-high %llu\n", static_cast<unsigned long long>(count(heap, 3)));
    CHECK(heap.collect());
    Frame frame(heap, 1);
    const Ref owner = heap.allocate(sizeof(RefSlot), {0});
    CHECK(frame.set(0, owner));
    std::printf("initial %d\n", age(heap, owner));
    for (const int request : {0, 0, 1, 2, 3, INT32_MAX}) {
        const auto before = heap.stats().generation_collections;
        CHECK(heap.collect_generation(request));
        std::printf("collect %d %d", request, age(heap, owner));
        for (int i = 0; i <= Heap::max_generation; ++i) {
            std::printf(" %llu", static_cast<unsigned long long>(count(heap, i) - before[i]));
        }
        std::puts("");
    }
    CHECK(heap.stats().remembered_scans == 0);
    const Ref child = heap.allocate_i32_array(1);
    CHECK(child && heap.write_i32(child, 0, 731) && heap.write_ref(owner, 0, child));
    const auto weak = heap.retain(child, RootKind::Weak);
    for (int request : {-1, 0, 1}) {
        if (request >= 0) {
            CHECK(heap.collect_generation(request));
        }
        Ref observed = 0;
        std::int32_t payload = 0;
        CHECK(heap.read_ref(owner, 0, observed) && observed == child);
        CHECK(heap.read_i32(observed, 0, payload));
        std::printf("child %d %d %d\n", age(heap, owner), age(heap, observed), payload);
    }
    CHECK(heap.stats().remembered_scans == 2 && heap.write_ref(owner, 0, 0));
    for (int request : {0, 1, 2}) {
        CHECK(heap.collect_generation(request));
        std::printf("drop %d %d\n", request, target(heap, weak) != 0);
    }
    CHECK(!heap.get_generation(child, generation) && generation == -7);
    const Ref fresh = heap.allocate(4);
    CHECK(frame.set(0, fresh) && heap.collect());
    std::printf("full %d\n", age(heap, fresh));
}

void check_minor_edges() {
    Heap heap;
    const Ref owner = heap.allocate_ref_array(2);
    CHECK(heap.collect({owner}) && heap.collect({owner}) && age(heap, owner) == 2);
    const Ref temporary = heap.allocate_ref_array(2);
    const Ref child = heap.allocate(8, {0});
    const Ref nested = heap.allocate(4);
    CHECK(heap.write_ref(child, 0, nested));
    CHECK(heap.write_ref(temporary, sizeof(RefSlot), child));
    CHECK(heap.copy_refs(owner, 0, temporary, 1, 1));
    const Ref dependent = heap.allocate(4);
    const auto edge = heap.retain_dependent(owner, dependent);
    CHECK(edge.id && heap.collect_generation(0));
    // The old array is deliberately unreachable and is still outside gen 0.
    CHECK(!heap.alive(temporary) && age(heap, child) == 1 && age(heap, nested) == 1);
    CHECK(age(heap, dependent) == 1 && heap.stats().remembered_scans == 1);
    CHECK(heap.write_ref(owner, 0, 0) && heap.release_dependent(edge));
    CHECK(heap.collect_generation(0) && heap.live_count() == 4);
    CHECK(heap.collect_generation(1) && heap.live_count() == 1 && heap.alive(owner));
    const Ref another = heap.allocate(4);
    const auto new_edge = heap.retain_dependent(owner, another);
    CHECK(new_edge.id && heap.collect_generation(0) && age(heap, another) == 1);
    CHECK(heap.collect() && heap.live_count() == 0);
    CHECK(heap.release_dependent(new_edge));
}

void check_minor_finalizers() {
    Heap heap;
    const Ref item = heap.allocate(8, {0});
    CHECK(heap.register_finalizer(item, 23));
    const auto short_ref = heap.retain(item, RootKind::Weak);
    const auto long_ref = heap.retain(item, RootKind::WeakTrackResurrection);
    CHECK(heap.collect_generation(0, {item}));
    CHECK(heap.collect_generation(0) && !heap.pending_finalizers());
    CHECK(target(heap, short_ref) == item && age(heap, item) == 1);
    CHECK(heap.collect_generation(1) && heap.pending_finalizers() == 1);
    CHECK(!target(heap, short_ref) && target(heap, long_ref) == item && age(heap, item) == 2);
    {
        FinalizerScope running(heap);
        CHECK(running.object() == item);
        const auto late = heap.allocate(4);
        CHECK(heap.write_ref(item, 0, late) && heap.collect_generation(0) && age(heap, late) == 1);
    }
    CHECK(heap.collect_generation(1) && target(heap, long_ref) == item);
    CHECK(heap.collect_generation(2) && !target(heap, long_ref) && !heap.live_count());
}

void check_minor_rejection() {
    Heap heap, other;
    const auto foreign = other.allocate(4);
    const auto value = heap.allocate(4);
    CHECK(!heap.collect_generation(1, {value, foreign}));
    CHECK(!heap.collect_generation(0, {}, false));
    CHECK(count(heap, 0) == 0 && age(heap, value) == 0);
    CHECK(heap.step_with_roots(0, 64, {value}) == Slice::Pending);
    CHECK(!heap.collect_generation(2) && !heap.collect_generation(0, {value}));
    CHECK(count(heap, 0) == 0 && age(heap, value) == 0);
    CHECK(heap.step_with_roots(1, 1, {value}) == Slice::Fallback);
    CHECK(count(heap, 2) == 1 && age(heap, value) == 1);
    CHECK(heap.step_with_roots(1, 64, {value}) == Slice::Complete);
    CHECK(count(heap, 2) == 2 && age(heap, value) == 2);
}

void interactions(int mode, bool incremental) {
    Heap heap;
    const auto item = heap.allocate(4);
    const auto child = heap.allocate(4);
    CHECK(heap.register_finalizer(item, 31));
    const auto short_ref = heap.retain(item, RootKind::Weak);
    const auto long_ref = heap.retain(item, RootKind::WeakTrackResurrection);
    const auto short_child = heap.retain(child, RootKind::Weak);
    const auto long_child = heap.retain(child, RootKind::WeakTrackResurrection);
    const auto edge = heap.retain_dependent(item, child);
    if (mode <= 1 || mode >= 4) {
        CHECK(heap.reregister_finalize(item));
    }
    if (mode <= 1) {
        CHECK(heap.reregister_finalize(item));
    }
    if (mode == 1) {
        CHECK(heap.suppress_finalize(item) && heap.suppress_finalize(item));
    }
    Handle saved{};
    int calls = 0;
    for (const int generation : {0, 0, 1, 1, 2, 2}) {
        if (incremental && generation == 2) {
            collect(heap, true);
        } else {
            CHECK(heap.collect_generation(generation));
        }
        while (heap.pending_finalizers()) {
            FinalizerScope job(heap);
            CHECK(job.object() == item && job.method() == 31 && ++calls <= 3);
            if (calls != 1) {
                continue;
            }
            if (mode == 3) {
                saved = heap.retain(item, RootKind::Static);
                CHECK(saved.id);
            }
            if (mode == 4 || mode == 5) {
                CHECK(heap.suppress_finalize(item));
            }
            if (mode == 2) {
                CHECK(heap.reregister_finalize(item));
            }
            if (mode == 2 || mode == 3 || mode == 5 || mode == 6) {
                CHECK(heap.reregister_finalize(item));
            }
        }
        Ref key = 0, value = 0;
        CHECK(heap.resolve_dependent(edge, key, value));
        const Ref observed = target(heap, long_ref);
        CHECK(key == observed && value == target(heap, long_child));
        std::printf("%d %d %d %d %d %d %d %d %d %d %d\n", mode, generation, calls,
                    observed ? age(heap, observed) : -1, target(heap, short_ref) != 0,
                    observed != 0, target(heap, short_child) != 0, value != 0,
                    key != 0, value != 0, saved.id != 0);
        if (generation == 1 && saved.id) {
            CHECK(heap.release(saved));
            saved = {};
        }
    }
    CHECK(!heap.live_count() && heap.stats().finalizers_completed == static_cast<std::size_t>(calls));
    CHECK(heap.release_dependent(edge));
    CHECK(heap.release(short_ref) && heap.release(long_ref));
    CHECK(heap.release(short_child) && heap.release(long_child));
}

void check_interleaved_barriers() {
    Heap heap;
    Frame roots(heap, 2);
    const auto owner = heap.allocate_ref_array(1);
    CHECK(roots.set(0, heap.allocate(4)) && roots.set(1, owner));
    CHECK(heap.collect_generation(0) && heap.collect_generation(1) && age(heap, owner) == 2);

    // The old array was scanned before the young object existed. The copied
    // slot must cover both the active incremental cycle and the next minor GC.
    CHECK(heap.step(1, 256) == Slice::Pending);
    const auto source = heap.allocate_ref_array(1);
    const auto item = heap.allocate(sizeof(RefSlot), {0});
    CHECK(heap.register_finalizer(item, 43) && heap.reregister_finalize(item));
    const auto weak = heap.retain(item, RootKind::Weak);
    const auto longer = heap.retain(item, RootKind::WeakTrackResurrection);
    CHECK(heap.write_ref(source, 0, item) && heap.copy_refs(owner, 0, source, 0, 1));
    const auto payload = heap.allocate(4);
    const auto dependent = heap.retain_dependent(item, payload);
    CHECK(dependent.id && heap.step(4, 256) == Slice::Complete);
    CHECK(!heap.alive(source) && age(heap, item) == 1 && age(heap, payload) == 1);
    CHECK(heap.collect_generation(1) && age(heap, item) == 2 && age(heap, payload) == 2);
    CHECK(target(heap, weak) == item && !heap.pending_finalizers());

    // Deleting a previously scanned edge must retrace before weak processing.
    CHECK(heap.step(2, 256) == Slice::Pending);
    CHECK(heap.write_ref(owner, 0, 0));
    CHECK(heap.step(4, 256) == Slice::Complete && heap.stats().retraces == 1);
    CHECK(!target(heap, weak) && target(heap, longer) == item && heap.alive(payload));
    CHECK(heap.pending_finalizers() == 2);
    Handle saved{};
    {
        FinalizerScope job(heap);
        CHECK(job.object() == item && heap.pending_finalizers() == 1);
        saved = heap.retain(item, RootKind::Static);
        CHECK(saved.id && heap.reregister_finalize(item));
        const auto young = heap.allocate(4);
        CHECK(heap.write_ref(item, 0, young) && heap.collect_generation(0));
        CHECK(age(heap, young) == 1 && !target(heap, weak));
    }
    {
        FinalizerScope second(heap);
        CHECK(second.object() == item && !heap.pending_finalizers());
        CHECK(heap.step(1, 256) == Slice::Pending);
    }
    CHECK(heap.release(saved) && heap.step(8, 256) == Slice::Complete);
    CHECK(heap.stats().retraces == 2 && heap.pending_finalizers() == 1);
    CHECK(!target(heap, weak) && target(heap, longer) == item && heap.alive(payload));
    {
        FinalizerScope last(heap);
        CHECK(last.object() == item);
    }
    CHECK(heap.collect_generation(1) && heap.alive(item));
    CHECK(heap.step(1, 1) == Slice::Fallback);
    CHECK(!target(heap, longer) && !heap.alive(payload) && heap.live_count() == 2);
    CHECK(heap.stats().finalizers_completed == 3 && heap.stats().finalizers_queued == 3);
    CHECK(heap.release_dependent(dependent) && heap.release(weak) && heap.release(longer));
}

// Independent oracle: unlike the collector this graph walks every old
// object's edges, regardless of the history of writes and promotions.
void check_mixed_generations() {
    struct Node {
        Ref id = 0;
        int generation = 0;
        int child[2] = {-1, -1};
    };
    Heap heap;
    std::vector<Node> nodes(80);
    std::uint32_t seed = 35027;
    const auto random_index = [&] {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 8) % nodes.size();
    };
    for (int round = 0; round < 120; ++round) {
        for (auto& node : nodes) {
            if (!node.id) {
                node.id = heap.allocate_ref_array(2);
                CHECK(node.id);
            }
        }
        for (int i = 0; i < 50; ++i) {
            auto& node = nodes[random_index()];
            const auto slot = random_index() % 2;
            const auto target_index = random_index();
            node.child[slot] = i % 7 ? static_cast<int>(target_index) : -1;
            CHECK(heap.write_ref(node.id, slot * sizeof(RefSlot), i % 7 ? nodes[target_index].id : 0));
        }
        const int through = round % 9 == 8 ? 2 : round % 3 == 2 ? 1 : 0;
        std::vector<Ref> roots;
        std::vector<std::size_t> stack;
        for (int i = 0; i < 14; ++i) {
            const auto index = random_index();
            roots.push_back(nodes[index].id);
            stack.push_back(index);
        }
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            if (nodes[i].generation > through) {
                stack.push_back(i);
            }
        }
        std::vector<bool> live(nodes.size());
        while (!stack.empty()) {
            const auto index = stack.back();
            stack.pop_back();
            if (live[index]) {
                continue;
            }
            live[index] = true;
            for (int child : nodes[index].child) {
                if (child >= 0) {
                    stack.push_back(static_cast<std::size_t>(child));
                }
            }
        }
        CHECK(heap.collect_generation(through, roots));
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            auto& node = nodes[i];
            CHECK(heap.alive(node.id) == live[i]);
            if (!live[i]) {
                node = Node{};
                continue;
            }
            if (node.generation <= through && node.generation < 2) {
                ++node.generation;
            }
            CHECK(age(heap, node.id) == node.generation);
        }
    }
    CHECK(heap.collect() && heap.live_count() == 0);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 2 && (std::strcmp(argv[1], "interactions") == 0 ||
                      std::strcmp(argv[1], "interactions-incremental") == 0)) {
        check_interleaved_barriers();
        for (int mode = 0; mode < 7; ++mode) {
            interactions(mode, std::strcmp(argv[1], "interactions-incremental") == 0);
        }
        return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "generations") == 0) {
        check_minor_edges();
        check_minor_finalizers();
        check_minor_rejection();
        check_mixed_generations();
        generations();
        return 0;
    }
    CHECK(argc == 1);
    check_snapshot_finalizers(false, false);
    check_snapshot_finalizers(true, false);
    check_snapshot_finalizers(true, true);
    check_queue_and_unwind();
    check_invalid_handles_and_barriers();
    for (bool incremental : {false, true}) {
        for (int mode = 0; mode < 5; ++mode) {
            scenario(mode, incremental);
        }
        pin(incremental);
        dependent(incremental);
    }
}
