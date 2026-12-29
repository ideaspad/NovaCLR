#include "gc/heap.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using namespace novaclr::gc;

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "TEST-035 targets line %d: %s\n", __LINE__, #expression); \
    std::exit(EXIT_FAILURE); \
} } while (false)

void collect(Heap& heap, bool incremental) {
    if (!incremental) {
        CHECK(heap.collect());
        return;
    }
    const auto limit = heap.live_count() + 1;
    for (std::size_t i = 0; i < limit; ++i) {
        const auto state = heap.step(1, 256);
        if (state == Slice::Complete) {
            return;
        }
        CHECK(state == Slice::Pending);
    }
    CHECK(false);
}

Ref target(Heap& heap, Handle handle) {
    Ref ref = 0;
    CHECK(heap.resolve(handle, ref));
    return ref;
}

Ref array(Heap& heap, int value) {
    const auto item = heap.allocate_i32_array(1);
    CHECK(item && heap.write_i32(item, 0, value));
    return item;
}

int read(Heap& heap, Ref item) {
    std::int32_t value = 0;
    CHECK(!item || heap.read_i32(item, 0, value));
    return value;
}

void reject(const char* name, bool accepted) {
    CHECK(!accepted);
    std::printf("%s rejected\n", name);
}

void pin(Heap& heap, Handle handle) {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
    CHECK(heap.pinned_bytes(handle, data, size) && data && size == sizeof(std::int32_t));
    std::int32_t value;
    std::memcpy(&value, data, size);
    std::printf("pin %d\n", value);
}

void retarget(RootKind kind, const char* label, bool incremental) {
    Heap heap;
    const auto handle = heap.allocate_handle(0, kind);
    CHECK(handle.id);
    Handle first{}, second{};
    const auto show = [&](const char* stage) {
        std::printf("%s 1 %d %d %d\n", stage, read(heap, target(heap, handle)),
                    first.id && target(heap, first), second.id && target(heap, second));
    };
    show(label);
    if (kind == RootKind::Pinned) {
        const std::uint8_t sentinel = 42;
        const std::uint8_t* data = &sentinel;
        std::size_t size = 7;
        CHECK(heap.pinned_bytes(handle, data, size));
        std::printf("empty-pin %d\n", !data && !size);
    }
    const auto install = [&](int value) {
        const auto item = array(heap, value);
        CHECK(heap.set_handle_target(handle, item));
        return heap.retain(item, RootKind::Weak);
    };
    first = install(11);
    collect(heap, incremental);
    show("first");
    if (kind == RootKind::Pinned) {
        reject("bad-pin", heap.set_handle_target(handle, heap.allocate_ref_array(1)));
        pin(heap, handle);
    }
    second = install(23);
    collect(heap, incremental);
    show("replace");
    if (kind == RootKind::Pinned) {
        pin(heap, handle);
    }
    CHECK(heap.set_handle_target(handle, 0));
    collect(heap, incremental);
    show("clear");
    CHECK(!heap.live_count() && heap.release(handle) && !heap.release(handle));
    reject("freed", heap.set_handle_target(handle, 0));
    CHECK(heap.release(first) && heap.release(second));
}

void finalization(bool incremental) {
    Heap heap;
    const auto strong = heap.allocate_handle(0);
    const auto weak = heap.allocate_handle(0, RootKind::Weak);
    const auto longer = heap.allocate_handle(0, RootKind::WeakTrackResurrection);
    int calls = 0;
    for (int i = 0; i < 2; ++i) {
        const auto item = heap.allocate(4);
        CHECK(heap.register_finalizer(item, 42));
        CHECK(heap.set_handle_target(strong, item));
        CHECK(heap.set_handle_target(weak, item) && heap.set_handle_target(longer, item));
        for (int round = 0; round < 3; ++round) {
            if (round == 1) {
                CHECK(heap.set_handle_target(strong, 0));
            }
            collect(heap, incremental);
            if (heap.pending_finalizers()) {
                FinalizerScope job(heap);
                CHECK(job.object() == item && job.method() == 42);
                ++calls;
            }
            std::printf("final %d %d %d\n", calls, target(heap, weak) != 0, target(heap, longer) != 0);
        }
        CHECK(!heap.live_count());
    }
    CHECK(heap.release(strong) && heap.release(weak) && heap.release(longer));
}

void dependent(bool incremental) {
    Heap heap;
    const auto key = heap.allocate(4);
    const auto hold = heap.retain(key);
    const auto edge = heap.allocate_dependent_handle(key, 0);
    const auto replace = [&](DependentHandle handle, int value) {
        const auto item = array(heap, value);
        CHECK(heap.set_dependent_value(handle, item));
        return heap.retain(item, RootKind::Weak);
    };
    const auto inspect = [&](DependentHandle handle, Handle first, Handle second = {}) {
        collect(heap, incremental);
        Ref primary = 0, secondary = 0;
        CHECK(heap.resolve_dependent(handle, primary, secondary));
        std::printf("edge %d %d %d %d\n", primary != 0, read(heap, secondary),
                    target(heap, first) != 0, second.id && target(heap, second));
    };
    const auto first = replace(edge, 37);
    inspect(edge, first);
    reject("change-key", heap.set_dependent_target(edge, key));
    auto second = replace(edge, 41);
    inspect(edge, first, second);
    CHECK(heap.set_dependent_value(edge, 0));
    inspect(edge, first, second);
    CHECK(heap.release(second));
    second = replace(edge, 43);
    inspect(edge, first, second);
    CHECK(heap.set_dependent_target(edge, 0));
    inspect(edge, first, second);
    CHECK(heap.set_dependent_target(edge, 0));
    const auto ignored = replace(edge, 47);
    inspect(edge, ignored);
    reject("restore-key", heap.set_dependent_target(edge, key));
    CHECK(heap.release_dependent(edge));
    reject("disposed", heap.set_dependent_value(edge, 0));
    const auto empty = heap.allocate_dependent_handle(0, key);
    const auto ignored_empty = replace(empty, 53);
    inspect(empty, ignored_empty);
    CHECK(heap.release_dependent(empty) && heap.release(hold));
    CHECK(heap.release(first) && heap.release(second) && heap.release(ignored) && heap.release(ignored_empty));
    collect(heap, incremental);
    CHECK(!heap.live_count());
}

void barriers() {
    Heap heap, other;
    const auto foreign = other.allocate(4);
    const auto old = array(heap, 2);
    const auto replacement = array(heap, 3);
    const auto weak = heap.allocate_handle(old, RootKind::Weak);
    const auto pin_root = heap.allocate_handle(old, RootKind::Pinned);
    CHECK(!heap.retain(0).id && !heap.allocate_handle(foreign).id);
    CHECK(!heap.allocate_handle(0, RootKind::Static).id);
    CHECK(!heap.allocate_handle(0, RootKind::Exception).id);
    CHECK(!heap.allocate_handle(0, static_cast<RootKind>(-1)).id);
    CHECK(!heap.allocate_dependent_handle(0, foreign).id);
    for (auto kind : {RootKind::Static, RootKind::Exception}) {
        const auto internal = heap.retain(old, kind);
        CHECK(!heap.set_handle_target(internal, replacement) && target(heap, internal) == old);
        CHECK(heap.release(internal));
    }
    CHECK(heap.step(0, 256) == Slice::Pending);
    CHECK(!heap.set_handle_target(pin_root, foreign) && target(heap, pin_root) == old);
    CHECK(heap.set_handle_target(pin_root, replacement));
    CHECK(heap.step(2, 256) == Slice::Complete && heap.stats().retraces == 1);
    CHECK(!target(heap, weak) && !heap.alive(old) && heap.alive(replacement));
    CHECK(!heap.set_handle_target(pin_root, old) && target(heap, pin_root) == replacement);
    CHECK(heap.release(pin_root));

    const auto strong = heap.allocate_handle(replacement);
    const auto edge = heap.allocate_dependent_handle(replacement, 0);
    CHECK(heap.collect_generation(1) && heap.alive(replacement));
    const auto child = array(heap, 7);
    CHECK(heap.set_dependent_value(edge, child));
    CHECK(heap.collect_generation(0) && heap.alive(child) && heap.stats().remembered_scans);
    CHECK(!heap.set_dependent_value(edge, foreign));
    Ref key = 0, secondary = 0;
    CHECK(heap.resolve_dependent(edge, key, secondary) && key == replacement && secondary == child);
    CHECK(heap.step(1, 256) == Slice::Pending);
    const auto newer = array(heap, 9);
    CHECK(heap.set_dependent_value(edge, newer));
    CHECK(heap.step(2, 256) == Slice::Complete && heap.stats().retraces == 2);
    CHECK(!heap.alive(child) && heap.alive(newer));
    CHECK(heap.step(1, 256) == Slice::Pending);
    CHECK(heap.set_dependent_target(edge, 0));
    CHECK(heap.step(1, 256) == Slice::Complete && !heap.alive(newer));
    CHECK(heap.release_dependent(edge) && heap.release(strong) && heap.release(weak));
    CHECK(heap.collect() && !heap.live_count());
}

}  // namespace

int main() {
    barriers();
    for (bool incremental : {false, true}) {
        retarget(RootKind::Strong, "Normal", incremental);
        retarget(RootKind::Pinned, "Pinned", incremental);
        retarget(RootKind::Weak, "Weak", incremental);
        retarget(RootKind::WeakTrackResurrection, "WeakTrackResurrection", incremental);
        finalization(incremental);
        dependent(incremental);
    }
}
