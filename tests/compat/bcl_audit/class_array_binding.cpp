// Run with the x64 CoreLib used for class_array_linked.py. Force collections
// at real FastPollGC calls, between the two writes of a large Object[] copy.
#include "vm/typed/linked_value_array.h"
#include "vm/typed/storage.h"

#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;

void require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

struct Roots {
    Storage& store;
    uint32_t source, target, first, last, old_first, old_last;
    int polls = 0;
    std::exception_ptr failure{};

    static void visit(void* context, const Method& method, const ir::Instruction& site, uint32_t depth) noexcept {
        auto& state = *static_cast<Roots*>(context);
        if (site.immediate != 0x06003eacu || state.failure) return;
        try {
            require(method.name == "BulkMoveWithWriteBarrierBatch" && depth == 3, "incorrect poll source");
            ++state.polls;
            auto& heap = state.store;
            heap.collect({state.source, state.target});
            require(heap.alive(state.first) && heap.alive(state.last), "source edge lost");
            require(!heap.alive(state.old_first) && heap.alive(state.old_last) == (state.polls == 1),
                    "stale or premature destination edge");
            const auto text = heap.object_element(state.target, 1);
            require(text.kind == Kind::String && text.bits == state.first, "side slots not published at poll");
            const auto cell = heap.object_element(state.target, 2);
            require(cell.kind == Kind::Array && cell.bits == state.first, "stale string tag at poll");
        } catch (...) {
            state.failure = std::current_exception();
        }
    }
};

struct PayloadRoots {
    Storage& store;
    uint32_t values, objects;
    int boxes = 0, unboxes = 0;
    uint32_t removed = 0;
    std::exception_ptr failure{};

    static void visit(void* context, const Method& method, const ir::Instruction& site, uint32_t) noexcept {
        auto& state = *static_cast<PayloadRoots*>(context);
        if (state.failure) return;
        try {
            auto& heap = state.store;
            // The helper has already executed ldind.ref. Removing that
            // edge must not invalidate the managed local before the test.
            if (site.immediate == 0x0600814du && method.name == "CopyImplUnBoxEachElement" && !state.removed) {
                state.removed = heap.object_element(state.objects, 0).bits;
                heap.set_object_element(state.objects, 0, {0, Kind::Null});
                heap.collect({state.values, state.objects});
                require(heap.alive(state.removed), "unboxing lost the loaded box during a poll");
                return;
            }
            if (site.immediate != 0x06001eabu) return;
            heap.collect({state.values, state.objects});
            if (method.name == "Box") {
                require(heap.object_element(state.objects, state.boxes).kind == Kind::Null,
                        "uninitialized box was exposed");
                ++state.boxes;
            } else {
                require(method.name == "CopyImplUnBoxEachElement", "wrong payload caller");
                require(heap.element(state.values, state.unboxes) == -1, "unbox wrote before Memmove");
                ++state.unboxes;
            }
        } catch (...) {
            state.failure = std::current_exception();
        }
    }
};

void payloads(const Module& core) {
    Plan plan;
    plan.image = &core.image;
    Storage store(plan);
    const auto a = store.array(3);
    const auto b = store.object_array(3);
    for (int i = 0; i < 3; ++i) store.set_element(a, i, i + 71);
    const LinkedValueArray copy(core, core.image.methods.at(0x27f - 1));
    const LinkedValueArray constrained(core, core.image.methods.at(0x27d - 1));
    require(copy.accepts(store, a, 0, b, 0, 3) && copy.accepts(store, b, 0, a, 0, 3) &&
            !copy.accepts(store, a, 0, a, 0, 3), "unexpected scalar admission");
    PayloadRoots roots{store, a, b};
    interp::Options options;
    options.user = &roots;
    options.on_safepoint = PayloadRoots::visit;
    const auto atomic = constrained.run(store, a, 0, b, 0, 3, options, nullptr);
    require(atomic.status == 6 && roots.boxes == 0 && store.object_element(b, 0).kind == Kind::Null,
            "constrained boxing wrote a slot");
    const auto result = copy.run(store, a, 0, b, 0, 3, options, nullptr);
    if (roots.failure) std::rethrow_exception(roots.failure);
    require(!result.status && roots.boxes == 3, "missing boxed payload moves");
    const auto last = store.object_element(b, 2).bits;
    for (int i = 0; i < 3; ++i) {
        require(store.unbox(store.object_element(b, i).bits) == i + 71, "lost temporary box");
        store.set_element(a, i, -1);
    }
    store.set_object_element(b, 2, {0, Kind::Null});
    const auto rejected = constrained.run(store, b, 0, a, 0, 3, options, nullptr);
    require(rejected.status == 6 && roots.unboxes == 0 && store.element(a, 0) == -1, "unreliable unboxing");
    const auto partial = copy.run(store, b, 0, a, 0, 3, options, nullptr);
    if (roots.failure) std::rethrow_exception(roots.failure);
    require(partial.status == 6 && partial.method && partial.method->name == "CopyImplUnBoxEachElement" &&
            partial.il_offset == 0x71 && roots.unboxes == 2 && !store.alive(last) &&
            roots.removed && !store.alive(roots.removed) &&
            store.element(a, 0) == 71 && store.element(a, 1) == 72 && store.element(a, 2) == -1,
            "wrong unboxing prefix or leaked temporary");
    std::cout << "PASS transient box roots, delayed publication, partial writes and atomic rejection\n";
}

void exercise(const Module& core) {
    Plan plan;
    plan.image = &core.image;
    Storage store(plan);
    constexpr int32_t count = 2049;
    const auto a = store.object_array(count);
    const auto b = store.object_array(count);
    Roots roots{store, a, b, store.array(1), store.array(1), store.array(1), store.array(1)};
    store.set_object_element(a, 0, {roots.first, Kind::Array});
    // String IDs occupy an independent pool. Deliberately reuse a GC ID.
    store.set_object_element(a, 1, {roots.first, Kind::String});
    store.set_object_element(a, 2, {roots.first, Kind::Array});
    store.set_object_element(a, count - 1, {roots.last, Kind::Array});
    store.set_object_element(b, 1, {roots.old_first, Kind::Array});
    store.set_object_element(b, 2, {roots.first, Kind::String});
    store.set_object_element(b, count - 1, {roots.old_last, Kind::Array});

    const LinkedValueArray copy(core, core.image.methods.at(0x27e - 1));
    const LinkedValueArray clear(core, core.image.methods.at(0x286 - 1));
    const LinkedValueArray range(core, core.image.methods.at(0x287 - 1));
    require(copy.accepts(store, a, 0, b, 0, count) && !copy.accepts(store, a, 0, b, 0, count + 1),
            "bad copy admission");
    const auto invalid = range.run(store, b, -1, b, -1, 1, {}, nullptr);
    require(invalid.status == 6 && invalid.method && invalid.method->name == "ThrowIndexOutOfRangeException" &&
            store.object_element(b, 1).bits == roots.old_first, "range error changed reference slots");
    interp::Options options;
    options.user = &roots;
    options.on_safepoint = Roots::visit;
    const auto copied = copy.run(store, a, 0, b, 0, count, options, nullptr);
    if (roots.failure) std::rethrow_exception(roots.failure);
    require(!copied.status && roots.polls == 2, "missing reference batch");
    for (const auto owner : {a, b}) {
        const auto cleared = clear.run(store, owner, 0, owner, 0, count, {}, nullptr);
        store.collect({a, b});
        require(!cleared.status && store.alive(roots.first) == (owner == a) &&
                store.alive(roots.last) == (owner == a), "wrong roots after clear");
        require(store.object_element(owner, 1).kind == Kind::Null, "missing string clear");
    }
    std::cout << "PASS two GC polls, reference and string slots, range throw and reclamation\n";
}
}  // namespace

int main(int argc, char** argv) try {
    require(argc == 2, "expected CoreLib");
    std::ifstream stream(argv[1], std::ios::binary);
    require(stream.good(), "missing CoreLib");
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(stream), {}};
    const auto core = metadata::parse_image(bytes.data(), bytes.size());
    const Module module(core);
    exercise(module);
    payloads(module);
    return 0;
} catch (const metadata::ParseError& e) {
    std::cerr << e.status << " metadata " << e.reason << '\n';
    return 1;
} catch (const StorageError& e) {
    std::cerr << e.status << " storage " << e.reason << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
