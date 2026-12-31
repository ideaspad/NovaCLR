#include "gc/precise_heap.h"

#include <cstdio>
#include <cstdlib>

namespace {
using namespace novaclr;
using namespace novaclr::gc;
using namespace novaclr::types;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "Finalizer assertion at line %d\n", line);
        std::exit(1);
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

struct Fixture {
    const LayoutTarget target{sizeof(std::uintptr_t), 8};
    const ManagedLayout ref = ManagedLayout::primitive(target, StorageKind::Reference);
    const ManagedLayout object = ManagedLayout::aggregate(target, {&ref}, LayoutRule::Sequential, 0,
                                                          StorageKind::ObjectData);
    const HeapType ordinary{HeapShape::Object, object, false, 1};
    const HeapType finalizable{HeapShape::Object, object, true, 2};
    PreciseHeap heap{4096, 64};
};

const char* flag(bool value) {
    return value ? "True" : "False";
}

void resurrection() {
    Fixture fixture;
    auto& heap = fixture.heap;
    const auto a = heap.allocate_finalizable(fixture.finalizable, 19);
    const auto b = heap.allocate(fixture.ordinary);
    const auto c = heap.allocate(fixture.ordinary);
    const auto d = heap.allocate(fixture.ordinary);
    heap.write_reference(a, 0, b);
    // B is held only through a finalizer. Its dependent C has its own D.
    const auto cd = heap.make_weak(WeakKind::Dependent, c, d);
    const auto bc = heap.make_weak(WeakKind::Dependent, b, c);
    const auto early = heap.make_weak(WeakKind::Short, a);
    const auto inner = heap.make_weak(WeakKind::Short, d);
    const auto late = heap.make_weak(WeakKind::TrackResurrection, a);
    const auto leaf = heap.make_weak(WeakKind::TrackResurrection, d);
    const auto key = heap.allocate(fixture.ordinary);
    const auto dependent = heap.allocate(fixture.ordinary);
    heap.write_reference(dependent, 0, key);
    const auto cycle = heap.make_weak(WeakKind::Dependent, key, dependent);
    std::uint32_t calls = 0;
    const auto report = [&] {
        const auto link = heap.weak_targets(bc, WeakKind::Dependent);
        const auto end = heap.weak_targets(cd, WeakKind::Dependent);
        const auto back = heap.weak_targets(cycle, WeakKind::Dependent);
        const auto parent = heap.weak_targets(late, WeakKind::TrackResurrection).primary;
        const auto last = heap.weak_targets(leaf, WeakKind::TrackResurrection).primary;
        const bool connected = parent == a && link.primary == b && link.secondary == c &&
                               end.primary == c && end.secondary == d && last == d;
        const bool cleared = !link.primary.address && !link.secondary.address &&
                             !end.primary.address && !end.secondary.address;
        std::printf("calls=%u early=%s late=%s leaf=%s connected=%s cleared=%s cycle=%s\n", calls,
                    flag(heap.weak_targets(early, WeakKind::Short).primary.address != 0),
                    flag(parent.address != 0), flag(last.address != 0), flag(connected), flag(cleared),
                    flag(back.primary.address || back.secondary.address));
    };
    CHECK(heap.collect(&a, 1).objects_marked == 4 && !heap.pending_finalizers());
    CHECK(heap.weak_targets(inner).primary == d);
    CHECK(!heap.alive(key) && !heap.alive(dependent));
    const ObjectRef invalid{a.address, d.generation};
    reject(Error::InternalError, [&] { heap.collect(&invalid, 1); });
    CHECK(heap.weak_targets(early).primary == a && !heap.pending_finalizers());
    reject(Error::InternalError, [&] {
        heap.collect_from([&](auto) { heap.release_weak(early); });
    });

    const auto pending = heap.collect(nullptr, 0);
    CHECK(!pending.roots && pending.objects_marked == 4 && heap.pending_finalizers() == 1);
    CHECK(heap.weak_targets(early).primary == ObjectRef{});
    CHECK(heap.weak_targets(inner).primary == ObjectRef{});
    CHECK(heap.weak_targets(late).primary == a && heap.weak_targets(leaf).primary == d);
    CHECK(heap.weak_targets(bc).secondary == c && heap.weak_targets(cd).secondary == d);
    CHECK(heap.collect(nullptr, 0).objects_marked == 4 && heap.pending_finalizers() == 1);

    FinalizerWork work;
    reject(Error::InternalError, [&] {
        heap.collect_from([&](auto) { heap.take_finalizer(work); });
    });
    CHECK(heap.pending_finalizers() == 1 && !heap.finalizer_running());
    CHECK(heap.take_finalizer(work) && work.object == a && work.method == 19 && work.ticket);
    const auto first = work;
    CHECK(!heap.pending_finalizers() && heap.finalizer_running());
    reject(Error::WrongState, [&] { heap.take_finalizer(work); });
    CHECK(work.object == first.object && work.ticket == first.ticket && work.method == first.method);
    reject(Error::InternalError, [&] {
        heap.collect_from([&](auto) { heap.complete_finalizer(work, true); });
    });
    CHECK(heap.collect(nullptr, 0).objects_marked == 4);
    auto root = work.object;
    heap.complete_finalizer(work, true);
    ++calls;
    report();
    CHECK(!heap.finalizer_running() && !heap.take_finalizer(work));
    CHECK(!work.ticket && !work.method && work.object == ObjectRef{});
    reject(Error::StaleHandle, [&] { heap.complete_finalizer(first, true); });
    CHECK(heap.collect(&root, 1).objects_marked == 4);
    CHECK(heap.weak_targets(early).primary == ObjectRef{} && heap.weak_targets(late).primary == a);
    heap.reregister_finalize(a);
    root = {};
    CHECK(heap.collect(nullptr, 0).objects_marked == 4 && heap.pending_finalizers() == 1);
    CHECK(heap.take_finalizer(work) && work.object == a && work.ticket != first.ticket);
    reject(Error::StaleHandle, [&] { heap.complete_finalizer(first, false); });
    auto bad = work;
    ++bad.method;
    reject(Error::StaleHandle, [&] { heap.complete_finalizer(bad, true); });
    bad = work;
    ++bad.object.generation;
    reject(Error::StaleHandle, [&] { heap.complete_finalizer(bad, true); });
    CHECK(heap.collect(nullptr, 0).objects_marked == 4 && heap.finalizer_running());
    heap.complete_finalizer(work, true);
    ++calls;
    report();
    CHECK(heap.collect(nullptr, 0).objects_freed == 4);
    report();
    CHECK(heap.weak_targets(late).primary == ObjectRef{} && heap.weak_targets(leaf).primary == ObjectRef{});
    CHECK(heap.weak_targets(bc).primary == ObjectRef{} && heap.weak_targets(cd).secondary == ObjectRef{});
    reject(Error::StaleHandle, [&] { heap.reregister_finalize(a); });
    reject(Error::StaleHandle, [&] { heap.weak_targets(bc, WeakKind::Short); });
    reject(Error::StaleHandle, [&] { heap.release_weak(bc, WeakKind::TrackResurrection); });
    CHECK(heap.weak_targets(bc, WeakKind::Dependent).primary == ObjectRef{});
    heap.release_weak(bc, WeakKind::Dependent);
    reject(Error::StaleHandle, [&] { heap.release_weak(bc, WeakKind::Dependent); });
    reject(Error::StaleHandle, [&] { heap.weak_targets(bc); });
}

void cycles_and_suppression() {
    Fixture fixture;
    auto& heap = fixture.heap;
    const auto first = heap.allocate_finalizable(fixture.finalizable, 19);
    const auto second = heap.allocate_finalizable(fixture.finalizable, 19);
    heap.write_reference(first, 0, second);
    heap.write_reference(second, 0, first);
    heap.collect(nullptr, 0);
    CHECK(heap.pending_finalizers() == 2);
    heap.suppress_finalize(first);
    heap.suppress_finalize(second);
    FinalizerWork work;
    CHECK(heap.pending_finalizers() == 2 && !heap.take_finalizer(work) && !heap.pending_finalizers());
    heap.reregister_finalize(first);
    heap.collect(nullptr, 0);
    CHECK(heap.pending_finalizers() == 1);
    CHECK(heap.take_finalizer(work) && work.object == first);
    heap.reregister_finalize(work.object);
    CHECK(!heap.collect(nullptr, 0).objects_freed && !heap.pending_finalizers());
    heap.complete_finalizer(work, true);
    CHECK(heap.collect(nullptr, 0).objects_marked == 2 && heap.pending_finalizers() == 1);
    heap.suppress_finalize(first);
    CHECK(!heap.take_finalizer(work));
    CHECK(heap.collect(nullptr, 0).objects_freed == 2);

    // Two unrooted dependent edges cannot keep one another alive.
    const auto x = heap.allocate(fixture.ordinary);
    const auto y = heap.allocate(fixture.ordinary);
    const auto xy = heap.make_weak(WeakKind::Dependent, x, y);
    const auto yx = heap.make_weak(WeakKind::Dependent, y, x);
    CHECK(heap.collect(nullptr, 0).objects_freed == 2);
    CHECK(heap.weak_targets(xy).secondary == ObjectRef{} && heap.weak_targets(yx).primary == ObjectRef{});
}

void fallback_and_fault() {
    Fixture fixture;
    auto& heap = fixture.heap;
    heap.prepare_incremental(4096);
    const auto leaf = heap.allocate(fixture.ordinary);
    heap.begin_incremental(&leaf, 1);
    CHECK(heap.mark_slice(8));
    const auto weak = heap.make_weak(WeakKind::Short, leaf);
    CHECK(heap.needs_full() && heap.finish_incremental(nullptr, 0).fell_back);
    CHECK(heap.weak_targets(weak).primary == ObjectRef{} && !heap.alive(leaf));
    heap.release_weak(weak);
    heap.begin_incremental(nullptr, 0);
    heap.allocate_finalizable(fixture.finalizable, 19);
    heap.allocate_finalizable(fixture.finalizable, 19);
    CHECK(heap.finish_incremental(nullptr, 0).fell_back && heap.pending_finalizers() == 2);
    heap.begin_incremental(nullptr, 0);
    CHECK(heap.finish_incremental(nullptr, 0).fell_back && heap.pending_finalizers() == 2);
    FinalizerWork work;
    CHECK(heap.take_finalizer(work));
    heap.reregister_finalize(work.object);
    heap.complete_finalizer(work, false);
    CHECK(!heap.pending_finalizers() && !heap.finalizer_running());
    reject(Error::WrongState, [&] { heap.take_finalizer(work); });
    reject(Error::WrongState, [&] { heap.allocate_finalizable(fixture.finalizable, 19); });
    heap.close_finalizers();
    CHECK(heap.collect(nullptr, 0).objects_freed == 2);
    CHECK(!heap.pending_finalizers());
}

void failed_candidate_scan() {
    Fixture fixture;
    auto& heap = fixture.heap;
    const auto parent = heap.allocate_finalizable(fixture.finalizable, 19);
    const auto child = heap.allocate(fixture.ordinary);
    const auto short_ref = heap.make_weak(WeakKind::Short, parent);
    const auto long_ref = heap.make_weak(WeakKind::TrackResurrection, child);
    reject(Error::BadArgument, [&] { heap.make_weak(WeakKind::Short, parent, child); });
    heap.write_reference(parent, 0, child);

    // Model corruption after the initial root pass. This field is only
    // reached by the second traversal through staged finalizer candidates.
    auto* slot = const_cast<std::uint8_t*>(heap.data(parent).data);
    const auto saved = *slot;
    *slot |= 1;
    reject(Error::InternalError, [&] { heap.collect(nullptr, 0); });
    CHECK(!heap.pending_finalizers() && heap.alive(parent) && heap.alive(child));
    CHECK(heap.weak_targets(short_ref).primary == parent);
    CHECK(heap.weak_targets(long_ref).primary == child);
    *slot = saved;
    CHECK(heap.collect(nullptr, 0).objects_marked == 2);
    CHECK(heap.pending_finalizers() == 1 && heap.weak_targets(short_ref).primary == ObjectRef{});
    CHECK(heap.weak_targets(long_ref).primary == child);
}

void close_during_handoff() {
    Fixture first;
    Fixture second;
    auto& heap = first.heap;
    const auto a = heap.allocate_finalizable(first.finalizable, 19);
    const auto b = second.heap.allocate_finalizable(second.finalizable, 19);
    const auto identity = heap.identity_hash(a);
    heap.collect(nullptr, 0);
    second.heap.collect(nullptr, 0);
    FinalizerWork work;
    FinalizerWork other;
    CHECK(heap.take_finalizer(work) && work.object == a);
    CHECK(second.heap.take_finalizer(other) && other.object == b);
    reject(Error::StaleHandle, [&] { heap.complete_finalizer(other, false); });
    heap.reregister_finalize(a);
    heap.close_finalizers();
    CHECK(heap.collect(nullptr, 0).objects_marked == 1 && heap.try_identity_hash(a) == identity);
    heap.complete_finalizer(work, true);
    CHECK(heap.collect(nullptr, 0).objects_freed == 1);
    reject(Error::WrongState, [&] { heap.take_finalizer(work); });
    second.heap.complete_finalizer(other, true);
    CHECK(second.heap.collect(nullptr, 0).objects_freed == 1);
}

void allocation_policy_and_pressure() {
    Fixture fixture;
    auto& heap = fixture.heap;
    const HeapType unnamed{HeapShape::Object, fixture.object, true};
    const HeapType wrong_shape{HeapShape::Array, fixture.ref, true, 3};
    reject(Error::Unsupported, [&] { heap.allocate(fixture.finalizable); });
    reject(Error::Unsupported, [&] { heap.allocate_finalizable(fixture.finalizable, 0); });
    reject(Error::Unsupported, [&] { heap.allocate_finalizable(fixture.ordinary, 19); });
    reject(Error::Unsupported, [&] { heap.allocate_finalizable(unnamed, 19); });
    reject(Error::Unsupported, [&] { heap.allocate_finalizable(wrong_shape, 19); });
    CHECK(!heap.live_objects() && !heap.pending_finalizers() && !heap.live_bytes());

    PreciseHeap small{4096, 1};
    const auto ordinary = small.allocate(fixture.ordinary);
    CHECK(!small.has_finalizer(ordinary));
    small.suppress_finalize(ordinary);
    small.reregister_finalize(ordinary);
    CHECK(!small.should_collect(fixture.finalizable));
    CHECK(!small.should_collect_finalizable(unnamed, 19));
    CHECK(!small.should_collect_finalizable(fixture.finalizable, 0));
    CHECK(small.should_collect_finalizable(fixture.finalizable, 19));
    CHECK(small.collect(nullptr, 0).objects_freed == 1);
    const auto parent = small.allocate_finalizable(fixture.finalizable, 19);
    CHECK(small.has_finalizer(parent));
    small.suppress_finalize(parent);
    CHECK(small.has_finalizer(parent));
    small.reregister_finalize(parent);
    CHECK(small.collect(nullptr, 0).objects_marked == 1 && small.pending_finalizers() == 1);
    small.close_finalizers();
    CHECK(!small.should_collect_finalizable(fixture.finalizable, 19));
    CHECK(small.collect(nullptr, 0).objects_freed == 1);
    reject(Error::StaleHandle, [&] { small.has_finalizer(parent); });
}

void weak_exchange_and_ownership() {
    Fixture fixture;
    Fixture other;
    auto& heap = fixture.heap;
    const auto a = heap.allocate(fixture.ordinary);
    const auto b = heap.allocate(fixture.ordinary);
    const auto foreign = other.heap.allocate(other.ordinary);
    const auto kind = WeakKind::TrackResurrection;
    const auto handle = heap.make_weak(kind, {});
    CHECK(heap.compare_exchange_weak_target(handle, kind, a, {}) == ObjectRef{});
    CHECK(heap.compare_exchange_weak_target(handle, kind, b, {}) == a);
    CHECK(heap.weak_targets(handle, kind).primary == a);
    const ObjectRef stale{a.address, b.generation};
    reject(Error::StaleHandle, [&] { heap.compare_exchange_weak_target(handle, kind, b, stale); });
    reject(Error::StaleHandle, [&] { heap.compare_exchange_weak_target(handle, kind, foreign, a); });
    reject(Error::StaleHandle, [&] { other.heap.compare_exchange_weak_target(handle, kind, {}, {}); });
    reject(Error::StaleHandle, [&] { heap.compare_exchange_weak_target(handle, WeakKind::Short, {}, a); });
    reject(Error::InternalError, [&] {
        heap.collect_from([&](auto) { heap.compare_exchange_weak_target(handle, kind, b, a); });
    });
    CHECK(heap.weak_targets(handle, kind).primary == a);
    const auto pair = heap.make_weak(WeakKind::Dependent, b, a);
    reject(Error::BadArgument, [&] { heap.compare_exchange_weak_target(pair, WeakKind::Dependent, a, b); });
    CHECK(heap.compare_exchange_weak_target(handle, kind, b, a) == a);
    CHECK(heap.collect(&b, 1).objects_marked == 2);
    CHECK(heap.weak_targets(handle, kind).primary == b);
    CHECK(heap.collect(nullptr, 0).objects_freed == 2);
    CHECK(heap.weak_targets(handle, kind).primary == ObjectRef{});
    reject(Error::StaleHandle, [&] { heap.compare_exchange_weak_target(handle, kind, a, {}); });
    const auto c = heap.allocate(fixture.ordinary);
    CHECK(heap.compare_exchange_weak_target(handle, kind, c, {}) == ObjectRef{});
    CHECK(heap.compare_exchange_weak_target(handle, kind, {}, c) == c);
    CHECK(heap.weak_targets(handle, kind).primary == ObjectRef{});
    heap.release_weak(handle, kind);
    reject(Error::StaleHandle, [&] { heap.compare_exchange_weak_target(handle, kind, c, {}); });
}

void dependency_fixed_point() {
    Fixture fixture;
    constexpr std::uint32_t count = 2048;
    PreciseHeap heap{1024 * 1024, count + 4};
    const auto first = heap.allocate(fixture.ordinary);
    auto tail = first;
    for (std::uint32_t i = 1; i != count; ++i) {
        const auto next = heap.allocate(fixture.ordinary);
        heap.make_weak(WeakKind::Dependent, tail, next);
        tail = next;
    }
    const auto candidate = heap.allocate_finalizable(fixture.finalizable, 47);
    const auto sibling = heap.allocate(fixture.ordinary);
    // The same key owns multiple secondaries. A live key discovered at
    // the end of this chain prevents the dependent object's finalization.
    const auto tail_ref = heap.make_weak(WeakKind::Dependent, tail, candidate);
    heap.make_weak(WeakKind::Dependent, tail, sibling);
    const auto short_ref = heap.make_weak(WeakKind::Short, candidate);
    CHECK(heap.collect(&first, 1).objects_marked == count + 2 && !heap.pending_finalizers());
    CHECK(heap.weak_targets(short_ref).primary == candidate);
    CHECK(heap.collect(nullptr, 0).objects_freed == count + 1 && heap.pending_finalizers() == 1);
    CHECK(!heap.alive(sibling) && heap.weak_targets(short_ref).primary == ObjectRef{});
    CHECK(heap.weak_targets(tail_ref).primary == ObjectRef{} && !heap.weak_targets(tail_ref).secondary.address);
    FinalizerWork work;
    CHECK(heap.take_finalizer(work) && work.method == 47 && work.object == candidate);
    heap.complete_finalizer(work, true);
    CHECK(heap.collect(nullptr, 0).objects_freed == 1);
}

void close_with_running_and_queued_work() {
    Fixture fixture;
    auto& heap = fixture.heap;
    heap.allocate_finalizable(fixture.finalizable, 19);
    heap.allocate_finalizable(fixture.finalizable, 19);
    const auto live = heap.allocate_finalizable(fixture.finalizable, 19);
    CHECK(heap.collect(&live, 1).objects_marked == 3 && heap.pending_finalizers() == 2);
    FinalizerWork work;
    CHECK(heap.take_finalizer(work) && heap.pending_finalizers() == 1);
    // Force registration-table rehashes while both kinds of queue
    // pointers are live. Closure must never start unclaimed work.
    for (std::uint32_t i = 0; i < 32; ++i) {
        heap.allocate_finalizable(fixture.finalizable, 19);
    }
    CHECK(heap.collect(&live, 1).objects_marked == 35 && heap.pending_finalizers() == 33);
    heap.close_finalizers();
    heap.close_finalizers();
    CHECK(!heap.pending_finalizers() && heap.finalizer_running());
    reject(Error::WrongState, [&] { heap.reregister_finalize(live); });
    CHECK(heap.collect(nullptr, 0).objects_freed == 34 && heap.alive(work.object));
    heap.complete_finalizer(work, true);
    CHECK(heap.collect(nullptr, 0).objects_freed == 1);
    CHECK(!heap.live_objects() && !heap.finalizer_running());
}

// WeakReferenceCases.cs performs the same registrations on .NET 10.
// A single suppression bit cancels one registration. A later registration
// clears that bit before it may add work for a new collection.
void registration_rounds() {
    constexpr std::uint32_t expected[][3] = {
        {3, 3, 3}, {2, 2, 2}, {2, 2, 2}, {3, 3, 3}, {0, 0, 0},
        {1, 1, 1}, {1, 2, 2}, {1, 1, 1}, {2, 2, 2}, {3, 3, 3}
    };
    for (unsigned mode = 0; mode < 10; ++mode) {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto item = heap.allocate_finalizable(fixture.finalizable, 19);
        if (mode <= 3 || mode == 8 || mode == 9) {
            heap.reregister_finalize(item);
            heap.reregister_finalize(item);
        }
        if (mode >= 1 && mode <= 5) {
            heap.suppress_finalize(item);
        }
        if (mode == 2 || mode == 3) {
            heap.suppress_finalize(item);
        }
        if (mode == 3 || mode == 5) {
            heap.reregister_finalize(item);
        }
        std::uint32_t counts[3]{};
        std::uint32_t completed = 0;
        FinalizerWork previous;
        for (unsigned round = 0; round < 3; ++round) {
            heap.collect(nullptr, 0);
            FinalizerWork work;
            while (heap.take_finalizer(work)) {
                CHECK(work.object == item && work.method == 19 && work.ticket != previous.ticket);
                if (previous.ticket) {
                    reject(Error::StaleHandle, [&] { heap.complete_finalizer(previous, false); });
                }
                CHECK(heap.owns_finalizer(work) && !heap.owns_finalizer(previous));
                ++completed;
                CHECK(completed <= 3);
                if (completed == 1) {
                    if (mode == 6) {
                        heap.reregister_finalize(item);
                        heap.reregister_finalize(item);
                    }
                    if (mode >= 6) {
                        heap.suppress_finalize(item);
                    }
                    if (mode == 7 || mode == 9) {
                        heap.reregister_finalize(item);
                    }
                }
                CHECK(heap.collect(nullptr, 0).objects_marked == 1 && heap.alive(item));
                heap.complete_finalizer(work, true);
                previous = work;
            }
            CHECK(!heap.pending_finalizers() && completed == expected[mode][round]);
            counts[round] = completed;
        }
        std::printf("mode=%u rounds=%u,%u,%u\n", mode, counts[0], counts[1], counts[2]);
        CHECK(!heap.live_objects());
    }
}

void dependent_replacement() {
    Fixture fixture;
    auto& heap = fixture.heap;
    const auto key = heap.allocate(fixture.ordinary);
    const auto a = heap.allocate(fixture.ordinary);
    const auto b = heap.allocate(fixture.ordinary);
    const auto kind = WeakKind::Dependent;
    const auto empty = heap.make_weak(kind, {}, a);
    const auto initial = heap.weak_targets(empty, kind);
    CHECK(!initial.primary.address && !initial.secondary.address);
    std::printf("nullKey=%s nullValue=%s nullGetter=%s\n", flag(!initial.primary.address),
                flag(!initial.secondary.address), flag(!heap.weak_targets(empty, kind).secondary.address));
    heap.set_dependent_value(empty, b);
    CHECK(!heap.weak_targets(empty, kind).secondary.address);
    std::printf("nullRetarget=%s\n", flag(!heap.weak_targets(empty, kind).secondary.address));
    const auto pair = heap.make_weak(kind, key, a);
    heap.set_dependent_value(pair, b);
    CHECK(heap.weak_targets(pair, kind).primary == key && heap.weak_targets(pair, kind).secondary == b);
    CHECK(heap.collect(&key, 1).objects_freed == 1 && !heap.alive(a) && heap.alive(b));
    reject(Error::StaleHandle, [&] { heap.set_dependent_value(pair, a); });
    CHECK(heap.weak_targets(pair, kind).secondary == b);
    reject(Error::InternalError, [&] {
        heap.collect_from([&](auto) { heap.clear_dependent_target(pair); });
    });
    CHECK(heap.weak_targets(pair, kind).primary == key && heap.weak_targets(pair, kind).secondary == b);
    const auto before = heap.weak_targets(pair, kind);
    heap.clear_dependent_target(pair);
    const auto after = heap.weak_targets(pair, kind);
    CHECK(!after.primary.address && !after.secondary.address);
    std::printf("retarget=%s detach=%s\n", flag(before.primary == key && before.secondary == b),
                flag(!after.primary.address && !after.secondary.address));
    CHECK(heap.collect(&key, 1).objects_freed == 1 && !heap.alive(b));
    heap.release_weak(pair, kind);
    reject(Error::StaleHandle, [&] { heap.clear_dependent_target(pair); });
}

void registration_budget() {
    Fixture fixture;
    PreciseHeap heap(4096, 2);
    const auto first = heap.allocate_finalizable(fixture.finalizable, 19);
    heap.reregister_finalize(first);
    reject(Error::LimitExceeded, [&] { heap.reregister_finalize(first); });
    reject(Error::LimitExceeded, [&] { heap.allocate_finalizable(fixture.finalizable, 19); });
    CHECK(heap.live_objects() == 1 && heap.should_collect_finalizable(fixture.finalizable, 19));
    heap.suppress_finalize(first);
    heap.reregister_finalize(first);
    CHECK(heap.collect(nullptr, 0).objects_marked == 1 && heap.pending_finalizers() == 2);
    FinalizerWork work;
    CHECK(heap.take_finalizer(work) && work.object == first);
    heap.reregister_finalize(first);
    reject(Error::LimitExceeded, [&] { heap.reregister_finalize(first); });
    heap.complete_finalizer(work, true);
    CHECK(heap.take_finalizer(work) && work.object == first);
    heap.complete_finalizer(work, true);
    CHECK(!heap.take_finalizer(work));
    CHECK(heap.collect(nullptr, 0).objects_marked == 1 && heap.pending_finalizers() == 1);
    CHECK(heap.take_finalizer(work) && work.object == first);
    heap.complete_finalizer(work, true);
    CHECK(heap.collect(nullptr, 0).objects_freed == 1 && !heap.live_objects());
}

void quota_and_ownership() {
    Fixture fixture;
    auto& heap = fixture.heap;
    const HeapType invalid{HeapShape::Object, fixture.object, true, 1};
    reject(Error::Unsupported, [&] { heap.allocate(invalid); });
    PreciseHeap small{4096, 1};
    const auto object = small.allocate_finalizable(fixture.finalizable, 19);
    const auto weak = small.make_weak(WeakKind::TrackResurrection, object);
    reject(Error::StaleHandle, [&] { heap.weak_targets(weak); });
    reject(Error::StaleHandle, [&] { heap.make_weak(WeakKind::Short, object); });
    reject(Error::LimitExceeded, [&] { small.make_weak(WeakKind::Short, object); });
    reject(Error::LimitExceeded, [&] { small.allocate_finalizable(fixture.finalizable, 19); });
    small.suppress_finalize(object);
    CHECK(small.collect(nullptr, 0).objects_freed == 1 && !small.pending_finalizers());
    CHECK(small.weak_targets(weak).primary == ObjectRef{});
    small.release_weak(weak);
    const auto next = small.allocate(fixture.ordinary);
    const auto second = small.make_weak(WeakKind::Short, next);
    CHECK(weak.serial != second.serial);
    reject(Error::StaleHandle, [&] { small.weak_targets(weak); });
    CHECK(small.weak_targets(second).primary == next);
}

// Keep all extra tests below silent on stdout so verify_deferred.ps1 observes
// the exact 16 reference lines from resurrection, registration_rounds and
// dependent_replacement.
void ephemeron_stress_and_order_permutations() {
    for (const bool reverse : {false, true}) {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto a = heap.allocate(fixture.ordinary);
        const auto b = heap.allocate(fixture.ordinary);
        const auto c = heap.allocate(fixture.ordinary);
        const auto d = heap.allocate(fixture.ordinary);
        const auto e = heap.allocate(fixture.ordinary);
        const auto f = heap.allocate(fixture.ordinary);
        heap.write_reference(a, 0, b);
        heap.write_reference(c, 0, d);
        WeakHandle bc{}, de{}, ef{};
        if (reverse) {
            ef = heap.make_weak(WeakKind::Dependent, e, f);
            de = heap.make_weak(WeakKind::Dependent, d, e);
            bc = heap.make_weak(WeakKind::Dependent, b, c);
        } else {
            bc = heap.make_weak(WeakKind::Dependent, b, c);
            de = heap.make_weak(WeakKind::Dependent, d, e);
            ef = heap.make_weak(WeakKind::Dependent, e, f);
        }
        CHECK(heap.collect(&a, 1).objects_marked == 6);
        CHECK(heap.weak_targets(bc, WeakKind::Dependent).secondary == c);
        CHECK(heap.weak_targets(de, WeakKind::Dependent).secondary == e);
        CHECK(heap.weak_targets(ef, WeakKind::Dependent).secondary == f);
        CHECK(heap.collect(nullptr, 0).objects_freed == 6);
        CHECK(heap.weak_targets(bc).primary == ObjectRef{} && heap.weak_targets(bc).secondary == ObjectRef{});
        CHECK(heap.weak_targets(de).primary == ObjectRef{} && heap.weak_targets(de).secondary == ObjectRef{});
        CHECK(heap.weak_targets(ef).primary == ObjectRef{} && heap.weak_targets(ef).secondary == ObjectRef{});
    }

    // Multi-hop ephemeron + strong back-edge cycle must collect completely when
    // unrooted, and stay completely alive when any member is rooted.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto x1 = heap.allocate(fixture.ordinary);
        const auto x2 = heap.allocate(fixture.ordinary);
        const auto x3 = heap.allocate(fixture.ordinary);
        const auto x4 = heap.allocate(fixture.ordinary);
        heap.write_reference(x2, 0, x3);
        heap.write_reference(x4, 0, x1);
        const auto d34 = heap.make_weak(WeakKind::Dependent, x3, x4);
        const auto d12 = heap.make_weak(WeakKind::Dependent, x1, x2);
        CHECK(heap.collect(&x1, 1).objects_marked == 4);
        CHECK(heap.collect(&x2, 1).objects_marked == 4);
        CHECK(heap.collect(&x3, 1).objects_marked == 4);
        CHECK(heap.collect(&x4, 1).objects_marked == 4);
        CHECK(heap.collect(nullptr, 0).objects_freed == 4);
        CHECK(heap.weak_targets(d12).primary == ObjectRef{} && heap.weak_targets(d12).secondary == ObjectRef{});
        CHECK(heap.weak_targets(d34).primary == ObjectRef{} && heap.weak_targets(d34).secondary == ObjectRef{});
    }

    // Self-dependent handle (key == value), both ordinary and finalizable.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto k = heap.allocate(fixture.ordinary);
        const auto self = heap.make_weak(WeakKind::Dependent, k, k);
        CHECK(heap.collect(&k, 1).objects_marked == 1);
        CHECK(heap.weak_targets(self).primary == k && heap.weak_targets(self).secondary == k);
        CHECK(heap.collect(nullptr, 0).objects_freed == 1);
        CHECK(heap.weak_targets(self).primary == ObjectRef{} && heap.weak_targets(self).secondary == ObjectRef{});

        const auto fk = heap.allocate_finalizable(fixture.finalizable, 31);
        const auto fself = heap.make_weak(WeakKind::Dependent, fk, fk);
        const auto sw = heap.make_weak(WeakKind::Short, fk);
        const auto lw = heap.make_weak(WeakKind::TrackResurrection, fk);
        CHECK(heap.collect(nullptr, 0).objects_marked == 1 && heap.pending_finalizers() == 1);
        CHECK(heap.weak_targets(sw).primary == ObjectRef{});
        CHECK(heap.weak_targets(lw).primary == fk);
        CHECK(heap.weak_targets(fself).primary == fk && heap.weak_targets(fself).secondary == fk);
        FinalizerWork work;
        CHECK(heap.take_finalizer(work) && work.object == fk && work.method == 31);
        CHECK(heap.collect(nullptr, 0).objects_marked == 1);
        CHECK(heap.weak_targets(fself).primary == fk && heap.weak_targets(fself).secondary == fk);
        heap.complete_finalizer(work, true);
        CHECK(heap.collect(nullptr, 0).objects_freed == 1);
        CHECK(heap.weak_targets(lw).primary == ObjectRef{});
        CHECK(heap.weak_targets(fself).primary == ObjectRef{} && heap.weak_targets(fself).secondary == ObjectRef{});
    }

    // Finalizable key with value pointing back to key: secondary stays alive
    // during finalization, then both collect if key is not resurrected.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto key = heap.allocate_finalizable(fixture.finalizable, 37);
        const auto val = heap.allocate(fixture.ordinary);
        heap.write_reference(val, 0, key);
        const auto dh = heap.make_weak(WeakKind::Dependent, key, val);
        const auto sw_key = heap.make_weak(WeakKind::Short, key);
        const auto sw_val = heap.make_weak(WeakKind::Short, val);
        const auto lw_key = heap.make_weak(WeakKind::TrackResurrection, key);
        const auto lw_val = heap.make_weak(WeakKind::TrackResurrection, val);
        CHECK(heap.collect(nullptr, 0).objects_marked == 2 && heap.pending_finalizers() == 1);
        CHECK(heap.weak_targets(sw_key).primary == ObjectRef{} && heap.weak_targets(sw_val).primary == ObjectRef{});
        CHECK(heap.weak_targets(lw_key).primary == key && heap.weak_targets(lw_val).primary == val);
        CHECK(heap.weak_targets(dh).primary == key && heap.weak_targets(dh).secondary == val);
        FinalizerWork work;
        CHECK(heap.take_finalizer(work) && work.object == key);
        heap.complete_finalizer(work, true);
        CHECK(heap.collect(nullptr, 0).objects_freed == 2);
        CHECK(heap.weak_targets(lw_key).primary == ObjectRef{} && heap.weak_targets(lw_val).primary == ObjectRef{});
        CHECK(heap.weak_targets(dh).primary == ObjectRef{} && heap.weak_targets(dh).secondary == ObjectRef{});
    }

    // Ordinary key held only by finalizable secondary via strong ref, with dh(key -> secondary).
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto key = heap.allocate(fixture.ordinary);
        const auto fin = heap.allocate_finalizable(fixture.finalizable, 41);
        heap.write_reference(fin, 0, key);
        const auto dh = heap.make_weak(WeakKind::Dependent, key, fin);
        const auto sw_key = heap.make_weak(WeakKind::Short, key);
        const auto sw_fin = heap.make_weak(WeakKind::Short, fin);
        const auto lw_key = heap.make_weak(WeakKind::TrackResurrection, key);
        CHECK(heap.collect(nullptr, 0).objects_marked == 2 && heap.pending_finalizers() == 1);
        CHECK(heap.weak_targets(sw_key).primary == ObjectRef{} && heap.weak_targets(sw_fin).primary == ObjectRef{});
        CHECK(heap.weak_targets(lw_key).primary == key);
        CHECK(heap.weak_targets(dh).primary == key && heap.weak_targets(dh).secondary == fin);
        FinalizerWork work;
        CHECK(heap.take_finalizer(work) && work.object == fin);
        heap.complete_finalizer(work, true);
        CHECK(heap.collect(nullptr, 0).objects_freed == 2);
        CHECK(heap.weak_targets(lw_key).primary == ObjectRef{});
        CHECK(heap.weak_targets(dh).primary == ObjectRef{} && heap.weak_targets(dh).secondary == ObjectRef{});
    }

    // Reverse-registered chain a->b->c where only middle node b is finalizable:
    // dropping a collects a and clears a->b, while b's promotion retains c and b->c.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto a = heap.allocate(fixture.ordinary);
        const auto b = heap.allocate_finalizable(fixture.finalizable, 43);
        const auto c = heap.allocate(fixture.ordinary);
        const auto bc = heap.make_weak(WeakKind::Dependent, b, c);
        const auto ab = heap.make_weak(WeakKind::Dependent, a, b);
        CHECK(heap.collect(&a, 1).objects_marked == 3 && !heap.pending_finalizers());
        const auto stats = heap.collect(nullptr, 0);
        CHECK(stats.objects_freed == 1 && stats.objects_marked == 2 && heap.pending_finalizers() == 1);
        CHECK(!heap.alive(a) && heap.alive(b) && heap.alive(c));
        CHECK(heap.weak_targets(ab).primary == ObjectRef{} && heap.weak_targets(ab).secondary == ObjectRef{});
        CHECK(heap.weak_targets(bc).primary == b && heap.weak_targets(bc).secondary == c);
        FinalizerWork work;
        CHECK(heap.take_finalizer(work) && work.object == b);
        heap.complete_finalizer(work, true);
        CHECK(heap.collect(nullptr, 0).objects_freed == 2);
        CHECK(heap.weak_targets(bc).primary == ObjectRef{} && heap.weak_targets(bc).secondary == ObjectRef{});
    }
}

void suppressed_finalizer_retained_by_other_finalizer() {
    // Suppressed f1 retained only by promoted f2: suppression is consumed so
    // f1 does not queue, its dependent s stays alive, and a subsequent
    // reregister_finalize(f1) after resurrection schedules one new finalization.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto f1 = heap.allocate_finalizable(fixture.finalizable, 19);
        const auto f2 = heap.allocate_finalizable(fixture.finalizable, 23);
        const auto s = heap.allocate(fixture.ordinary);
        heap.write_reference(f2, 0, f1);
        heap.suppress_finalize(f1);
        const auto dh = heap.make_weak(WeakKind::Dependent, f1, s);
        const auto sw1 = heap.make_weak(WeakKind::Short, f1);
        const auto lw1 = heap.make_weak(WeakKind::TrackResurrection, f1);
        CHECK(heap.collect(nullptr, 0).objects_marked == 3 && heap.pending_finalizers() == 1);
        CHECK(heap.weak_targets(sw1).primary == ObjectRef{});
        CHECK(heap.weak_targets(lw1).primary == f1 && heap.weak_targets(dh).secondary == s);
        FinalizerWork work;
        CHECK(heap.take_finalizer(work) && work.object == f2 && work.method == 23);
        ObjectRef kept = f1;
        heap.reregister_finalize(f1);
        heap.complete_finalizer(work, true);
        CHECK(!heap.take_finalizer(work));
        CHECK(heap.collect(&kept, 1).objects_freed == 1 && !heap.alive(f2) && heap.alive(f1) && heap.alive(s));
        kept = {};
        CHECK(heap.collect(nullptr, 0).objects_marked == 2 && heap.pending_finalizers() == 1);
        CHECK(heap.take_finalizer(work) && work.object == f1 && work.method == 19);
        heap.complete_finalizer(work, true);
        CHECK(heap.collect(nullptr, 0).objects_freed == 2);
        CHECK(heap.weak_targets(lw1).primary == ObjectRef{} && heap.weak_targets(dh).primary == ObjectRef{});
    }

    // Without reregistration, resurrected suppressed f1 collects without finalizing.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto f1 = heap.allocate_finalizable(fixture.finalizable, 19);
        const auto f2 = heap.allocate_finalizable(fixture.finalizable, 23);
        heap.write_reference(f2, 0, f1);
        heap.suppress_finalize(f1);
        CHECK(heap.collect(nullptr, 0).objects_marked == 2 && heap.pending_finalizers() == 1);
        FinalizerWork work;
        CHECK(heap.take_finalizer(work) && work.object == f2);
        const auto kept = f1;
        heap.complete_finalizer(work, true);
        CHECK(heap.collect(&kept, 1).objects_freed == 1 && heap.alive(f1));
        CHECK(heap.collect(nullptr, 0).objects_freed == 1 && !heap.pending_finalizers());
    }

    // f1 registered twice and suppressed once, retained by f2: both f1 (once) and f2 run.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto f1 = heap.allocate_finalizable(fixture.finalizable, 19);
        const auto f2 = heap.allocate_finalizable(fixture.finalizable, 23);
        heap.reregister_finalize(f1);
        heap.suppress_finalize(f1);
        heap.write_reference(f2, 0, f1);
        CHECK(heap.collect(nullptr, 0).objects_marked == 2 && heap.pending_finalizers() == 2);
        std::uint32_t saw_f1 = 0;
        std::uint32_t saw_f2 = 0;
        FinalizerWork work;
        while (heap.take_finalizer(work)) {
            if (work.object == f1) {
                ++saw_f1;
            } else if (work.object == f2) {
                ++saw_f2;
            } else {
                CHECK(false);
            }
            heap.complete_finalizer(work, true);
        }
        CHECK(saw_f1 == 1 && saw_f2 == 1);
        CHECK(heap.collect(nullptr, 0).objects_freed == 2);
    }
}

void wait_epoch_and_drain_receipts() {
    // Fresh heap, empty collection, and aborted collection epoch transitions.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        CHECK(heap.collection_epoch() == 0 && heap.finalizer_drain_epoch() == 0);
        CHECK(heap.finalizers_drained(0) && !heap.finalizers_drained(1) && !heap.finalizers_closed());
        const auto initial_canceled = heap.canceled_finalizers();
        CHECK(initial_canceled.queued == 0 && initial_canceled.registered == 0);
        const auto obj = heap.allocate(fixture.ordinary);
        CHECK(heap.finalizer_method(obj) == 0);
        CHECK(heap.collect(&obj, 1).objects_marked == 1);
        CHECK(heap.collection_epoch() == 1 && heap.finalizer_drain_epoch() == 1);
        CHECK(heap.finalizers_drained(1) && !heap.finalizers_drained(2));
        const ObjectRef bad{obj.address, obj.generation + 1};
        reject(Error::InternalError, [&] { heap.collect(&bad, 1); });
        CHECK(heap.collection_epoch() == 1 && heap.finalizer_drain_epoch() == 1);
        reject(Error::StaleHandle, [&] { heap.finalizer_method(bad); });
        reject(Error::StaleHandle, [&] { heap.finalizer_method({}); });
    }

    // DESIGN-036 §6.1 / WaitCases.cs modes 0, 1, 2 driven via collection/drain epochs.
    constexpr std::uint32_t expected_parent[3][3] = {
        {1, 1, 2},
        {1, 1, 2},
        {2, 2, 2},
    };
    constexpr std::uint32_t expected_child[3] = {0, 1, 1};
    constexpr std::uint32_t expected_grandchild[3] = {0, 0, 1};
    for (unsigned mode = 0; mode < 3; ++mode) {
        Fixture fixture;
        auto& heap = fixture.heap;
        constexpr std::uint32_t parent_method = 101;
        constexpr std::uint32_t child_method = 102;
        constexpr std::uint32_t grandchild_method = 103;
        std::uint32_t parent_calls = 0;
        std::uint32_t child_calls = 0;
        std::uint32_t grandchild_calls = 0;
        std::uint32_t child_at_self_wait = 99;
        bool in_finalizer = false;

        auto wait_for_pending_impl = [&](auto& self) -> void {
            // Self-wait from inside the finalizer executor returns immediately.
            if (in_finalizer) {
                return;
            }
            const auto target = heap.collection_epoch();
            if (heap.finalizers_drained(target)) {
                return;
            }
            FinalizerWork work;
            while (!heap.finalizers_drained(target)) {
                if (!heap.take_finalizer(work)) {
                    CHECK(heap.finalizers_drained(target));
                    break;
                }
                CHECK(!heap.finalizers_drained(target));
                in_finalizer = true;
                if (work.method == parent_method) {
                    if (++parent_calls == 1) {
                        heap.reregister_finalize(work.object);
                        if (mode >= 1) {
                            heap.allocate_finalizable(fixture.finalizable, child_method);
                        }
                        const auto before_gc = heap.collection_epoch();
                        heap.collect(nullptr, 0);
                        CHECK(heap.collection_epoch() == before_gc + 1);
                        // Running ticket prevents sweep from advancing drain epoch.
                        CHECK(!heap.finalizers_drained(target));
                        self(self);
                        child_at_self_wait = child_calls;
                    }
                } else if (work.method == child_method) {
                    ++child_calls;
                    if (mode >= 2) {
                        heap.allocate_finalizable(fixture.finalizable, grandchild_method);
                        const auto before_gc = heap.collection_epoch();
                        heap.collect(nullptr, 0);
                        CHECK(heap.collection_epoch() == before_gc + 1);
                        CHECK(!heap.finalizers_drained(target));
                    }
                } else if (work.method == grandchild_method) {
                    ++grandchild_calls;
                } else {
                    CHECK(false);
                }
                in_finalizer = false;
                heap.complete_finalizer(work, true);
                // Drain receipt is only issued once take_finalizer observes an empty queue.
                CHECK(!heap.finalizers_drained(target));
            }
        };
        auto wait_for_pending = [&] { wait_for_pending_impl(wait_for_pending_impl); };

        heap.allocate_finalizable(fixture.finalizable, parent_method);
        heap.collect(nullptr, 0);
        CHECK(heap.collection_epoch() == 1 && heap.finalizer_drain_epoch() == 0);
        CHECK(!heap.finalizers_drained(1));
        wait_for_pending();
        CHECK(parent_calls == expected_parent[mode][0]);
        CHECK(child_calls == expected_child[mode]);
        CHECK(grandchild_calls == expected_grandchild[mode]);
        CHECK(child_at_self_wait == 0);
        CHECK(heap.finalizers_drained(1) && heap.finalizer_drain_epoch() == heap.collection_epoch());

        // Second wait with no intervening collection is already drained.
        const auto epoch_after_first = heap.collection_epoch();
        wait_for_pending();
        CHECK(heap.collection_epoch() == epoch_after_first);
        CHECK(parent_calls == expected_parent[mode][1]);

        // Third step: collect again, then wait.
        heap.collect(nullptr, 0);
        CHECK(heap.collection_epoch() == epoch_after_first + 1);
        if (mode < 2) {
            CHECK(!heap.finalizers_drained(heap.collection_epoch()));
        } else {
            // Mode 2 already drained parent #2, child, and grandchild; this GC sweeps all 3.
            CHECK(heap.finalizers_drained(heap.collection_epoch()) && heap.live_objects() == 0);
        }
        wait_for_pending();
        CHECK(parent_calls == expected_parent[mode][2]);
        CHECK(child_calls == expected_child[mode]);
        CHECK(grandchild_calls == expected_grandchild[mode]);
        CHECK(heap.finalizers_drained(heap.collection_epoch()));
        heap.collect(nullptr, 0);
        CHECK(heap.live_objects() == 0 && heap.finalizers_drained(heap.collection_epoch()));
    }

    // Suppressed queued work keeps finalizers_drained false until handoff consumes suppression.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto a = heap.allocate_finalizable(fixture.finalizable, 19);
        heap.collect(nullptr, 0);
        const auto epoch = heap.collection_epoch();
        CHECK(epoch == 1 && !heap.finalizers_drained(epoch));
        heap.suppress_finalize(a);
        CHECK(heap.pending_finalizers() == 1 && !heap.finalizers_drained(epoch));
        // Even a second collection does not mark drained while the suppressed entry sits in ready_.
        heap.collect(nullptr, 0);
        CHECK(heap.collection_epoch() == 2 && !heap.finalizers_drained(1) && !heap.finalizers_drained(2));
        FinalizerWork work;
        CHECK(!heap.take_finalizer(work));
        CHECK(heap.finalizer_drain_epoch() == 2 && heap.finalizers_drained(1) && heap.finalizers_drained(2));
    }

    // Partial drain (e.g. budget exhaustion between two queued items) never claims drained.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        heap.allocate_finalizable(fixture.finalizable, 19);
        heap.allocate_finalizable(fixture.finalizable, 23);
        heap.collect(nullptr, 0);
        const auto epoch = heap.collection_epoch();
        FinalizerWork work;
        CHECK(heap.take_finalizer(work));
        heap.complete_finalizer(work, true);
        CHECK(heap.pending_finalizers() == 1 && !heap.finalizers_drained(epoch));
        CHECK(heap.take_finalizer(work));
        heap.complete_finalizer(work, true);
        CHECK(!heap.finalizers_drained(epoch));
        CHECK(!heap.take_finalizer(work) && heap.finalizers_drained(epoch));
    }

    // Shutdown records canceled_finalizers() once, keeps in-flight work + its
    // child and dependent rooted, preserves finalizer_method, and never drains.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto q1 = heap.allocate_finalizable(fixture.finalizable, 19);
        const auto q2 = heap.allocate_finalizable(fixture.finalizable, 23);
        const auto live = heap.allocate_finalizable(fixture.finalizable, 29);
        const auto child = heap.allocate(fixture.ordinary);
        const auto dep = heap.allocate(fixture.ordinary);
        heap.reregister_finalize(live);
        heap.write_reference(q1, 0, child);
        heap.write_reference(q2, 0, child);
        const auto dh1 = heap.make_weak(WeakKind::Dependent, q1, dep);
        const auto dh2 = heap.make_weak(WeakKind::Dependent, q2, dep);
        CHECK(heap.finalizer_method(q1) == 19 && heap.finalizer_method(live) == 29);
        CHECK(heap.collect(&live, 1).objects_marked == 5 && heap.pending_finalizers() == 2);
        const auto epoch_before_close = heap.collection_epoch();
        FinalizerWork work;
        CHECK(heap.take_finalizer(work));
        const auto running_obj = work.object;
        const auto running_method = work.method;
        const auto running_dh = running_obj == q1 ? dh1 : dh2;
        const auto dropped_dh = running_obj == q1 ? dh2 : dh1;
        heap.reregister_finalize(running_obj);
        // Active state: 1 queued (other of q1/q2), 3 registered (2 on live + 1 on running_obj).
        reject(Error::InternalError, [&] {
            heap.collect_from([&](auto) { heap.close_finalizers(); });
        });
        CHECK(!heap.finalizers_closed());
        heap.close_finalizers();
        heap.close_finalizers();  // Idempotent: must preserve counts from first close.
        CHECK(heap.finalizers_closed());
        const auto canceled = heap.canceled_finalizers();
        CHECK(canceled.queued == 1 && canceled.registered == 3);
        CHECK(!heap.finalizers_drained(0) && !heap.finalizers_drained(epoch_before_close));
        CHECK(heap.finalizer_drain_epoch() == 0);
        CHECK(heap.finalizer_method(running_obj) == running_method);
        CHECK(heap.finalizer_method(live) == 29);
        // Collecting while running_obj is in flight keeps running_obj, child, and dep alive.
        const auto mid = heap.collect(nullptr, 0);
        CHECK(mid.objects_marked == 3 && mid.objects_freed == 2);
        CHECK(heap.alive(running_obj) && heap.alive(child) && heap.alive(dep));
        CHECK(heap.weak_targets(running_dh).primary == running_obj && heap.weak_targets(running_dh).secondary == dep);
        CHECK(heap.weak_targets(dropped_dh).primary == ObjectRef{});
        CHECK(heap.finalizer_drain_epoch() == 0 && !heap.finalizers_drained(0));
        heap.complete_finalizer(work, true);
        CHECK(heap.canceled_finalizers().queued == 1 && heap.canceled_finalizers().registered == 3);
        CHECK(heap.collect(nullptr, 0).objects_freed == 3 && heap.live_objects() == 0);
        CHECK(heap.weak_targets(running_dh).primary == ObjectRef{});
        CHECK(heap.finalizer_drain_epoch() == 0 && !heap.finalizers_drained(0));
    }

    // Fault completion (succeeded == false) triggers close_finalizers() and records cancellations.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        heap.allocate_finalizable(fixture.finalizable, 19);
        heap.allocate_finalizable(fixture.finalizable, 23);
        const auto live = heap.allocate_finalizable(fixture.finalizable, 29);
        CHECK(heap.collect(&live, 1).objects_marked == 3 && heap.pending_finalizers() == 2);
        FinalizerWork work;
        CHECK(heap.take_finalizer(work));
        heap.complete_finalizer(work, false);
        CHECK(heap.finalizers_closed() && !heap.finalizer_running() && !heap.pending_finalizers());
        CHECK(heap.canceled_finalizers().queued == 1 && heap.canceled_finalizers().registered == 1);
        CHECK(heap.finalizer_drain_epoch() == 0 && !heap.finalizers_drained(1));
        CHECK(heap.collect(nullptr, 0).objects_freed == 3);
        CHECK(heap.finalizer_drain_epoch() == 0 && !heap.finalizers_drained(0));
    }
}

void weak_set_target_and_unfinished_string() {
    Fixture fixture;
    Fixture other;
    auto& heap = fixture.heap;
    const auto length = ManagedLayout::primitive(fixture.target, StorageKind::Int32);
    const auto unit = ManagedLayout::primitive(fixture.target, StorageKind::Int16);
    const auto str_data = ManagedLayout::aggregate(fixture.target, {&length, &unit},
                                                   LayoutRule::Sequential, 2, StorageKind::ObjectData);
    const HeapType string_type{HeapShape::String, str_data};

    const auto a = heap.allocate(fixture.ordinary);
    const auto b = heap.allocate(fixture.ordinary);
    const auto foreign = other.heap.allocate(other.ordinary);
    const auto building = heap.begin_string(string_type, 1);
    const ObjectRef bad_null{0, a.generation};
    const ObjectRef stale{a.address, b.generation};

    reject(Error::Unsupported, [&] { heap.make_weak(WeakKind::Short, building); });
    reject(Error::Unsupported, [&] { heap.make_weak(WeakKind::Dependent, a, building); });
    reject(Error::Unsupported, [&] { heap.make_weak(WeakKind::Dependent, {}, building); });
    reject(Error::StaleHandle, [&] { heap.make_weak(WeakKind::Short, bad_null); });
    reject(Error::StaleHandle, [&] { heap.make_weak(WeakKind::Dependent, a, bad_null); });

    const auto short_h = heap.make_weak(WeakKind::Short, {});
    const auto long_h = heap.make_weak(WeakKind::TrackResurrection, a);
    const auto dep_h = heap.make_weak(WeakKind::Dependent, a, b);

    CHECK(heap.weak_kind(short_h) == WeakKind::Short);
    CHECK(heap.weak_kind(long_h) == WeakKind::TrackResurrection);
    CHECK(heap.weak_kind(dep_h) == WeakKind::Dependent);
    reject(Error::StaleHandle, [&] { other.heap.weak_kind(short_h); });
    reject(Error::StaleHandle, [&] { heap.weak_kind({}); });
    reject(Error::InternalError, [&] {
        heap.collect_from([&](auto) { heap.weak_kind(short_h); });
    });

    heap.set_weak_target(short_h, WeakKind::Short, a);
    CHECK(heap.weak_targets(short_h, WeakKind::Short).primary == a);
    heap.set_weak_target(short_h, b);  // Kind-agnostic overload for Short/TrackResurrection.
    CHECK(heap.weak_targets(short_h, WeakKind::Short).primary == b);
    CHECK(heap.compare_exchange_weak_target(short_h, a, {}) == b);
    CHECK(heap.weak_targets(short_h).primary == b);
    CHECK(heap.compare_exchange_weak_target(short_h, a, b) == b);
    CHECK(heap.weak_targets(short_h).primary == a);
    heap.set_weak_target(short_h, {});
    CHECK(heap.weak_targets(short_h, WeakKind::Short).primary == ObjectRef{});

    heap.set_weak_target(long_h, b);
    CHECK(heap.weak_targets(long_h, WeakKind::TrackResurrection).primary == b);
    CHECK(heap.compare_exchange_weak_target(long_h, a, b) == b);
    CHECK(heap.weak_targets(long_h, WeakKind::TrackResurrection).primary == a);

    reject(Error::BadArgument, [&] { heap.set_weak_target(dep_h, b); });
    reject(Error::BadArgument, [&] { heap.set_weak_target(dep_h, WeakKind::Dependent, b); });
    reject(Error::BadArgument, [&] { heap.compare_exchange_weak_target(dep_h, b, a); });
    reject(Error::StaleHandle, [&] { heap.set_weak_target(short_h, WeakKind::TrackResurrection, a); });
    reject(Error::StaleHandle, [&] { other.heap.set_weak_target(short_h, {}); });
    reject(Error::StaleHandle, [&] { other.heap.set_weak_target(short_h, WeakKind::Short, {}); });
    reject(Error::StaleHandle, [&] { other.heap.compare_exchange_weak_target(short_h, {}, {}); });
    reject(Error::StaleHandle, [&] { heap.set_weak_target(long_h, stale); });
    reject(Error::StaleHandle, [&] { heap.set_weak_target(long_h, WeakKind::TrackResurrection, stale); });
    reject(Error::StaleHandle, [&] { heap.set_weak_target(long_h, WeakKind::TrackResurrection, foreign); });
    reject(Error::StaleHandle, [&] { heap.set_weak_target(long_h, WeakKind::TrackResurrection, bad_null); });
    reject(Error::Unsupported, [&] { heap.set_weak_target(long_h, building); });
    reject(Error::Unsupported, [&] { heap.set_weak_target(long_h, WeakKind::TrackResurrection, building); });
    reject(Error::Unsupported, [&] { heap.set_dependent_value(dep_h, building); });
    reject(Error::StaleHandle, [&] { heap.set_dependent_value(dep_h, bad_null); });
    reject(Error::Unsupported, [&] { heap.compare_exchange_weak_target(long_h, building, a); });
    reject(Error::Unsupported, [&] { heap.compare_exchange_weak_target(long_h, WeakKind::TrackResurrection, building, a); });
    reject(Error::InternalError, [&] {
        heap.collect_from([&](auto) { heap.set_weak_target(long_h, b); });
    });
    reject(Error::InternalError, [&] {
        heap.collect_from([&](auto) { heap.set_weak_target(long_h, WeakKind::TrackResurrection, b); });
    });
    reject(Error::InternalError, [&] {
        heap.collect_from([&](auto) { heap.compare_exchange_weak_target(long_h, b, a); });
    });
    CHECK(heap.weak_targets(long_h, WeakKind::TrackResurrection).primary == a);

    // Retargeting a weak handle whose previous target was collected.
    CHECK(heap.collect(nullptr, 0).objects_freed == 3);
    CHECK(heap.weak_targets(long_h, WeakKind::TrackResurrection).primary == ObjectRef{});
    const auto c = heap.allocate(fixture.ordinary);
    heap.set_weak_target(long_h, c);
    CHECK(heap.weak_targets(long_h, WeakKind::TrackResurrection).primary == c);
    heap.release_weak(long_h, WeakKind::TrackResurrection);
    reject(Error::StaleHandle, [&] { heap.weak_kind(long_h); });
    reject(Error::StaleHandle, [&] { heap.set_weak_target(long_h, c); });
    reject(Error::StaleHandle, [&] { heap.set_weak_target(long_h, WeakKind::TrackResurrection, c); });
    reject(Error::StaleHandle, [&] { heap.compare_exchange_weak_target(long_h, c, {}); });
}

// Covers DESIGN-036 §6/§9 + TEST-080 #1/#2 oracle-verified edge cases:
// reverse-order A->B / B->C / rootless C->A cycle, throwing ctor, MemberwiseClone
// independent registration, post-finalization suppress/reregister across rooted GCs,
// and ConditionalWeakTable Container 2-stage resize finalization.
void oracle_edge_cases_and_clone_independence() {
    // 1. DESIGN-036 §9 exact graph: reverse-registered B->C then A->B, keep A to verify
    //    all three survive, then add C->A back-edge and drop A to verify all three collect.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto a = heap.allocate(fixture.ordinary);
        const auto b = heap.allocate(fixture.ordinary);
        const auto c = heap.allocate(fixture.ordinary);
        const auto bc = heap.make_weak(WeakKind::Dependent, b, c);
        const auto ab = heap.make_weak(WeakKind::Dependent, a, b);
        const auto sw_c = heap.make_weak(WeakKind::Short, c);
        CHECK(heap.collect(&a, 1).objects_marked == 3);
        CHECK(heap.alive(a) && heap.alive(b) && heap.alive(c));
        CHECK(heap.weak_targets(ab).secondary == b && heap.weak_targets(bc).secondary == c);
        CHECK(heap.weak_targets(sw_c).primary == c);
        // Add strong back-edge C -> A and drop external root A: rootless cycle must collect.
        heap.write_reference(c, 0, a);
        CHECK(heap.collect(nullptr, 0).objects_freed == 3);
        CHECK(!heap.alive(a) && !heap.alive(b) && !heap.alive(c));
        CHECK(heap.weak_targets(ab).primary == ObjectRef{} && heap.weak_targets(ab).secondary == ObjectRef{});
        CHECK(heap.weak_targets(bc).primary == ObjectRef{} && heap.weak_targets(bc).secondary == ObjectRef{});
        CHECK(heap.weak_targets(sw_c).primary == ObjectRef{});
    }

    // 2. Same reverse-registered B->C, A->B, C->A cycle with finalizable A:
    //    short weaks clear before promotion, A promotes keeping A/B/C and both dependent
    //    edges alive across finalization, then all three collect if A does not resurrect.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto a = heap.allocate_finalizable(fixture.finalizable, 51);
        const auto b = heap.allocate(fixture.ordinary);
        const auto c = heap.allocate(fixture.ordinary);
        heap.write_reference(c, 0, a);
        const auto bc = heap.make_weak(WeakKind::Dependent, b, c);
        const auto ab = heap.make_weak(WeakKind::Dependent, a, b);
        const auto sw_a = heap.make_weak(WeakKind::Short, a);
        const auto sw_c = heap.make_weak(WeakKind::Short, c);
        const auto lw_a = heap.make_weak(WeakKind::TrackResurrection, a);
        const auto lw_c = heap.make_weak(WeakKind::TrackResurrection, c);
        CHECK(heap.collect(nullptr, 0).objects_marked == 3 && heap.pending_finalizers() == 1);
        CHECK(heap.weak_targets(sw_a).primary == ObjectRef{} && heap.weak_targets(sw_c).primary == ObjectRef{});
        CHECK(heap.weak_targets(lw_a).primary == a && heap.weak_targets(lw_c).primary == c);
        CHECK(heap.weak_targets(ab).primary == a && heap.weak_targets(ab).secondary == b);
        CHECK(heap.weak_targets(bc).primary == b && heap.weak_targets(bc).secondary == c);
        FinalizerWork work;
        CHECK(heap.take_finalizer(work) && work.object == a && work.method == 51);
        CHECK(heap.collect(nullptr, 0).objects_marked == 3);
        heap.complete_finalizer(work, true);
        CHECK(heap.collect(nullptr, 0).objects_freed == 3);
        CHECK(heap.weak_targets(lw_a).primary == ObjectRef{} && heap.weak_targets(lw_c).primary == ObjectRef{});
        CHECK(heap.weak_targets(ab).primary == ObjectRef{} && heap.weak_targets(bc).primary == ObjectRef{});
    }

    // 3. Oracle Case C2: suppressed F1 retained by promoted F2, resurrected + 2x ReRegister -> 2 callbacks.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto f1 = heap.allocate_finalizable(fixture.finalizable, 19);
        const auto f2 = heap.allocate_finalizable(fixture.finalizable, 23);
        heap.write_reference(f2, 0, f1);
        heap.suppress_finalize(f1);
        CHECK(heap.collect(nullptr, 0).objects_marked == 2 && heap.pending_finalizers() == 1);
        FinalizerWork work;
        CHECK(heap.take_finalizer(work) && work.object == f2);
        ObjectRef kept = f1;
        heap.reregister_finalize(f1);
        heap.reregister_finalize(f1);
        heap.complete_finalizer(work, true);
        CHECK(heap.collect(&kept, 1).objects_freed == 1 && !heap.alive(f2));
        kept = {};
        CHECK(heap.collect(nullptr, 0).objects_marked == 1 && heap.pending_finalizers() == 2);
        std::uint32_t f1_calls = 0;
        while (heap.take_finalizer(work)) {
            CHECK(work.object == f1 && work.method == 19);
            ++f1_calls;
            heap.complete_finalizer(work, true);
        }
        CHECK(f1_calls == 2 && heap.collect(nullptr, 0).objects_freed == 1);
    }

    // 4. Oracle Case E: suppressed F1 stays strongly rooted across GC1, then 1x ReRegister -> 1 callback.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto f1 = heap.allocate_finalizable(fixture.finalizable, 19);
        heap.suppress_finalize(f1);
        CHECK(heap.collect(&f1, 1).objects_marked == 1 && !heap.pending_finalizers());
        heap.reregister_finalize(f1);
        CHECK(heap.collect(nullptr, 0).objects_marked == 1 && heap.pending_finalizers() == 1);
        FinalizerWork work;
        CHECK(heap.take_finalizer(work) && work.object == f1);
        heap.complete_finalizer(work, true);
        CHECK(!heap.take_finalizer(work) && heap.collect(nullptr, 0).objects_freed == 1);
    }

    // 5. Oracle Cases F & G: MemberwiseClone creates an independent finalizer registration
    //    regardless of source suppression or extra registrations, with distinct identity hash.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto payload_ref = heap.allocate(fixture.ordinary);
        // Case F: suppressed source -> clone still runs once, source runs zero times.
        const auto orig_f = heap.allocate_finalizable(fixture.finalizable, 53);
        heap.write_reference(orig_f, 0, payload_ref);
        const auto orig_hash = heap.identity_hash(orig_f);
        heap.suppress_finalize(orig_f);
        const auto clone_f = heap.allocate_finalizable(heap.type(orig_f), heap.finalizer_method(orig_f));
        heap.write_reference(clone_f, 0, heap.read_reference(orig_f, 0));
        CHECK(heap.try_identity_hash(clone_f) == 0 && heap.identity_hash(clone_f) != orig_hash);
        CHECK(heap.collect(&payload_ref, 1).objects_freed == 1 && !heap.alive(orig_f) && heap.alive(clone_f));
        CHECK(heap.pending_finalizers() == 1);
        FinalizerWork work;
        CHECK(heap.take_finalizer(work) && work.object == clone_f && work.method == 53);
        heap.complete_finalizer(work, true);
        CHECK(heap.collect(&payload_ref, 1).objects_freed == 1 && !heap.alive(clone_f));

        // Case G: 2x-registered source -> source runs twice, clone runs once independently.
        const auto orig_g = heap.allocate_finalizable(fixture.finalizable, 59);
        heap.reregister_finalize(orig_g);
        const auto clone_g = heap.allocate_finalizable(heap.type(orig_g), heap.finalizer_method(orig_g));
        CHECK(heap.collect(&payload_ref, 1).objects_marked == 3 && heap.pending_finalizers() == 3);
        std::uint32_t orig_calls = 0;
        std::uint32_t clone_calls = 0;
        while (heap.take_finalizer(work)) {
            if (work.object == orig_g) {
                ++orig_calls;
            } else if (work.object == clone_g) {
                ++clone_calls;
            } else {
                CHECK(false);
            }
            heap.complete_finalizer(work, true);
        }
        CHECK(orig_calls == 2 && clone_calls == 1);
        CHECK(heap.collect(&payload_ref, 1).objects_freed == 2);
    }

    // 6. Oracle Case H: throwing constructor — registration committed at zeroed allocation
    //    survives immediate abandonment without publishing any managed root.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto thrown = heap.allocate_finalizable(fixture.finalizable, 61);
        CHECK(heap.read_reference(thrown, 0) == ObjectRef{});
        CHECK(heap.collect(nullptr, 0).objects_marked == 1 && heap.pending_finalizers() == 1);
        FinalizerWork work;
        CHECK(heap.take_finalizer(work) && work.object == thrown && work.method == 61);
        heap.complete_finalizer(work, true);
        CHECK(heap.collect(nullptr, 0).objects_freed == 1 && heap.live_objects() == 0);
    }

    // 7. Oracle Cases I1, I2, N, M: post-finalization resurrection + suppress/reregister.
    {
        auto finalize_and_resurrect = [](PreciseHeap& heap, const HeapType& fin_type) {
            const auto obj = heap.allocate_finalizable(fin_type, 67);
            CHECK(heap.collect(nullptr, 0).objects_marked == 1 && heap.pending_finalizers() == 1);
            FinalizerWork work;
            CHECK(heap.take_finalizer(work) && work.object == obj);
            heap.complete_finalizer(work, true);
            CHECK(!heap.take_finalizer(work));
            return obj;
        };

        // I1: after finalization + resurrection, Suppress + 1x ReRegister -> 0 additional runs.
        {
            Fixture fixture;
            auto& heap = fixture.heap;
            const auto obj = finalize_and_resurrect(heap, fixture.finalizable);
            heap.suppress_finalize(obj);
            heap.reregister_finalize(obj);
            CHECK(heap.collect(nullptr, 0).objects_freed == 1 && !heap.pending_finalizers());
        }
        // I2: after finalization + resurrection, direct 1x ReRegister -> 1 additional run.
        {
            Fixture fixture;
            auto& heap = fixture.heap;
            const auto obj = finalize_and_resurrect(heap, fixture.finalizable);
            heap.reregister_finalize(obj);
            CHECK(heap.collect(nullptr, 0).objects_marked == 1 && heap.pending_finalizers() == 1);
            FinalizerWork work;
            CHECK(heap.take_finalizer(work) && work.object == obj);
            heap.complete_finalizer(work, true);
            CHECK(heap.collect(nullptr, 0).objects_freed == 1);
        }
        // N: after finalization + resurrection, Suppress + 2x ReRegister -> 1 additional run.
        {
            Fixture fixture;
            auto& heap = fixture.heap;
            const auto obj = finalize_and_resurrect(heap, fixture.finalizable);
            heap.suppress_finalize(obj);
            heap.reregister_finalize(obj);
            heap.reregister_finalize(obj);
            CHECK(heap.collect(nullptr, 0).objects_marked == 1 && heap.pending_finalizers() == 1);
            FinalizerWork work;
            CHECK(heap.take_finalizer(work) && work.object == obj);
            heap.complete_finalizer(work, true);
            CHECK(heap.collect(nullptr, 0).objects_freed == 1);
        }
        // M: after finalization + resurrection, Suppress -> rooted GC -> 1x ReRegister -> 0 additional runs.
        {
            Fixture fixture;
            auto& heap = fixture.heap;
            const auto obj = finalize_and_resurrect(heap, fixture.finalizable);
            heap.suppress_finalize(obj);
            CHECK(heap.collect(&obj, 1).objects_marked == 1 && !heap.pending_finalizers());
            heap.reregister_finalize(obj);
            CHECK(heap.collect(nullptr, 0).objects_freed == 1 && !heap.pending_finalizers());
        }
    }

    // 8. ConditionalWeakTable Container 2-stage resize finalizer pattern:
    //    Stage 1 calls reregister_finalize(this) without resurrecting strong roots while live
    //    dependent keys remain observable and dead dependent keys (including value->key cycles)
    //    are cleared; Stage 2 releases handles and allows Container collection on next GC.
    {
        Fixture fixture;
        auto& heap = fixture.heap;
        const auto container = heap.allocate_finalizable(fixture.finalizable, 71);
        const auto live_key = heap.allocate(fixture.ordinary);
        const auto live_val = heap.allocate(fixture.ordinary);
        const auto dead_key = heap.allocate(fixture.ordinary);
        const auto dead_val = heap.allocate(fixture.ordinary);
        heap.write_reference(dead_val, 0, dead_key);  // value -> key cycle
        const auto live_entry = heap.make_weak(WeakKind::Dependent, live_key, live_val);
        const auto dead_entry = heap.make_weak(WeakKind::Dependent, dead_key, dead_val);

        // GC 1: container dropped, live_key still rooted, dead_key+dead_val cycle unrooted.
        CHECK(heap.collect(&live_key, 1).objects_freed == 2 && heap.pending_finalizers() == 1);
        CHECK(!heap.alive(dead_key) && !heap.alive(dead_val));
        CHECK(heap.weak_targets(dead_entry).primary == ObjectRef{});
        CHECK(heap.weak_targets(live_entry).primary == live_key && heap.weak_targets(live_entry).secondary == live_val);

        // Stage 1 finalizer: re-registers container for stage 2 without strong resurrection.
        FinalizerWork work;
        CHECK(heap.take_finalizer(work) && work.object == container && work.method == 71);
        heap.reregister_finalize(work.object);
        heap.complete_finalizer(work, true);
        CHECK(!heap.take_finalizer(work));

        // GC 2: container promoted again for Stage 2; live_entry still intact.
        CHECK(heap.collect(&live_key, 1).objects_marked == 3 && heap.pending_finalizers() == 1);
        CHECK(heap.take_finalizer(work) && work.object == container);
        heap.release_weak(live_entry, WeakKind::Dependent);
        heap.release_weak(dead_entry, WeakKind::Dependent);
        heap.complete_finalizer(work, true);
        CHECK(!heap.take_finalizer(work));

        // GC 3: container and live_val freed; only live_key remains.
        CHECK(heap.collect(&live_key, 1).objects_freed == 2 && heap.live_objects() == 1 && heap.alive(live_key));
    }
}
}  // namespace

int main() {
    resurrection();
    cycles_and_suppression();
    fallback_and_fault();
    failed_candidate_scan();
    close_during_handoff();
    registration_rounds();
    quota_and_ownership();
    registration_budget();
    dependent_replacement();
    allocation_policy_and_pressure();
    weak_exchange_and_ownership();
    dependency_fixed_point();
    close_with_running_and_queued_work();
    ephemeron_stress_and_order_permutations();
    suppressed_finalizer_retained_by_other_finalizer();
    wait_epoch_and_drain_receipts();
    weak_set_target_and_unfinished_string();
    oracle_edge_cases_and_clone_independence();
    return 0;
}

