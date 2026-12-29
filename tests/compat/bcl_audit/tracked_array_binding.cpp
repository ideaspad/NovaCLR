// Run with a DLL containing TrackedArrayCases.cs and the audited x64 CoreLib.
// Observe the actual roots at each FastPollGC call, including an incomplete copy.
#include "vm/typed/array_bind.h"
#include "vm/typed/linked_value_array.h"
#include "vm/typed/values.h"
#include "vm/typed/struct_array_boxes.h"

#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;

void require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

Image read(const char* path) {
    std::ifstream file(path, std::ios::binary);
    require(file.good(), "missing assembly");
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    return metadata::parse_image(bytes.data(), bytes.size());
}

struct Snapshot {
    ValuePool& pool;
    Storage& storage;
    uint32_t type;
    uint32_t from;
    uint32_t to;
    uint32_t first;
    uint32_t last;
    uint32_t old_first;
    uint32_t old_last;
    int polls = 0;
    std::exception_ptr failure{};

    void collect() {
        std::vector<gc::Ref> roots;
        std::set<uint32_t> delegates;
        pool.append_roots(std::set<uint32_t>{from, to}, roots, delegates);
        storage.collect(std::move(roots));
    }

    static void at_poll(void* user, const Method& method, const ir::Instruction& site, uint32_t depth) noexcept {
        auto& state = *static_cast<Snapshot*>(user);
        if (state.failure) return;
        try {
            state.collect();
            require(state.storage.alive(state.first) && state.storage.alive(state.last), "source root lost");
            // Managed helper call sites also report a safepoint, before
            // the first write. Both old references must still be visible.
            if (site.immediate != 0x06003eacu) {
                require(!state.polls && state.storage.alive(state.old_first) &&
                        state.storage.alive(state.old_last), "early destination mutation");
                return;
            }
            require(method.type == "System.Buffer" && method.name == "BulkMoveWithWriteBarrierBatch" &&
                    site.op == ir::Op::Call && depth == 3, "wrong GC poll");
            ++state.polls;
            require(!state.storage.alive(state.old_first), "overwritten reference retained");
            require(state.storage.alive(state.old_last) == (state.polls == 1), "wrong batch boundary");
            // Grow the owner and page tables during a poll. The next store
            // must reacquire both pages from their invocation-local IDs.
            state.pool.new_array(state.type, 1);
        } catch (...) {
            state.failure = std::current_exception();
        }
    }
};

struct BoxSnapshot {
    ValuePool& pool;
    Storage& storage;
    StructArrayBoxes& boxes;
    uint32_t values, objects, field, expected;
    uint32_t removed = 0;
    int box_moves = 0, unbox_moves = 0, polls = 0;
    std::exception_ptr failure{};

    void collect() {
        std::vector<gc::Ref> roots{objects};
        std::set<uint32_t> delegates;
        std::vector<DelegateDependency> subscriptions;
        pool.append_roots(values, roots, delegates);
        StructArrayBoxes::Edges edges(boxes);
        boxes.trace(edges, subscriptions, [](ValueReference) -> gc::Ref {
            throw std::runtime_error("unexpected nonheap field");
        });
        require(delegates.empty() && subscriptions.empty(), "unexpected delegate");
        storage.collect(std::move(roots));
    }

    static void visit(void* user, const Method& method, const ir::Instruction& site, uint32_t) noexcept {
        auto& state = *static_cast<BoxSnapshot*>(user);
        if (state.failure) return;
        try {
            if (site.immediate == 0x0600814du && method.name == "CopyImplUnBoxEachElement") {
                state.removed = state.storage.object_element(state.objects, 0).bits;
                state.storage.set_object_element(state.objects, 0, {0, Kind::Null});
            } else if (site.immediate == 0x0600036cu) {
                if (method.name == "Box") {
                    ++state.box_moves;
                    require(!state.storage.object_element(state.objects, 0).bits, "early box publication");
                } else {
                    ++state.unbox_moves;
                    require(method.name == "CopyImplUnBoxEachElement" && state.removed &&
                            !state.pool.read_ref(state.pool.element_address(state.values, 0), state.field).bits,
                            "early unbox publication");
                }
            } else if (site.immediate == 0x06003eacu) {
                ++state.polls;
            } else {
                return;
            }
            state.collect();
            require(state.storage.alive(state.expected), "boxed field lost at safepoint");
            if (state.removed) require(state.storage.alive(state.removed), "loaded box lost at safepoint");
        } catch (...) {
            state.failure = std::current_exception();
        }
    }
};

void exercise_boxes(const Module& core, const Plan& plan, uint32_t type, uint32_t field) {
    ValuePool pool(plan);
    Storage storage(plan);
    StructArrayBoxes boxes(storage, pool);
    StructMatrices matrices;
    const auto values = pool.new_array(type, 1);
    const auto element = pool.element_address(values, 0);
    const auto objects = storage.object_array(1);
    BoxSnapshot state{pool, storage, boxes, values, objects, field, storage.array(1)};
    pool.write_ref(element, field, {state.expected, Kind::Array});
    const LinkedValueArray copy(core, core.image.methods.at(0x27f - 1));
    require(copy.accepts_mixed(boxes, matrices, true, values, 0, objects, 0, 1) &&
            !copy.accepts_mixed(boxes, matrices, true, values, 1, objects, 0, 1),
            "incorrect mixed array selection");
    interp::Options options;
    options.user = &state;
    options.on_safepoint = BoxSnapshot::visit;
    const std::u16string* message = nullptr;
    const auto run = [&](bool boxing) {
        const auto result = copy.run_mixed(boxes, matrices, boxing, boxing ? values : objects, 0,
                                           boxing ? objects : values, 0, 1, options, nullptr, message);
        if (state.failure) std::rethrow_exception(state.failure);
        return result;
    };
    options.budget = 1;
    require(run(true).status == 7 && !storage.object_element(objects, 0).bits, "box published on budget failure");
    options.budget = 100000;
    require(!run(true).status && state.box_moves == 1 && state.polls == 1, "missing boxed barrier");
    const auto handle = storage.object_element(objects, 0).bits;
    const auto record = boxes.resolve(handle);
    require(pool.read_ref(record, field).bits == state.expected, "wrong boxed field");
    pool.clear_array(values, 0, 1);
    state.collect();
    require(storage.alive(state.expected), "sole boxed edge lost");
    const auto old = state.expected;
    state.expected = storage.array(1);
    pool.write_ref(record, field, {state.expected, Kind::Array});
    state.collect();
    require(!storage.alive(old) && storage.alive(state.expected), "stale mutable box edge");
    ValuePool other(plan);
    StructArrayBoxes foreign(storage, other);
    try {
        (void)foreign.resolve(handle);
        throw std::runtime_error("foreign pool accepted a box");
    } catch (const StorageError& error) {
        require(error.status == 5, "wrong foreign box refusal");
    }
    try {
        pool.transfer_root_words(record, 16, values, 0, 8);
        throw std::runtime_error("write beyond box accepted");
    } catch (const StorageError& error) {
        require(error.status == 3, "wrong box range refusal");
    }
    require(!run(false).status && state.removed == handle && state.unbox_moves == 1 && state.polls == 2 &&
            pool.read_ref(element, field).bits == state.expected, "wrong unboxed field");
    state.collect();
    require(!storage.alive(handle) && storage.alive(state.expected), "incorrect transient box root");
    pool.clear_array(values, 0, 1);
    state.collect();
    require(!storage.alive(state.expected), "released field not collected");
    std::cout << "PASS mixed struct barriers, exact owner, sole roots, mutation and release\n";
}

void exercise(const Module& fixture, const Module& core) {
    uint32_t type = 0;
    for (uint32_t i = 1; i <= fixture.tables.count(2); ++i) {
        if (fixture.tables.string(fixture.tables.get(2, i, 1)) == "Links") type = 0x02000000u | i;
    }
    require(type != 0, "missing Links fixture");
    const auto layout = ValueLayout::load(fixture.image, type);
    const auto& shape = layout.descriptor();
    require(shape.size_bytes == 16 && shape.reference_offsets.size() == 2, "wrong fixture layout");
    const auto field = shape.fields.at(1).token;
    Plan plan;
    plan.image = &fixture.image;
    plan.classes = fixture.classes;
    plan.fields[field] = {{Kind::Array}, type};
    exercise_boxes(core, plan, type, field);
    ValuePool pool(plan);
    Storage storage(plan);
    StructMatrices matrices;
    constexpr int32_t count = 1025;  // 16 KiB + one two-reference struct.
    const auto from = pool.new_array(type, count);
    const auto to = pool.new_array(type, count);
    Snapshot state{pool, storage, type, from, to, storage.array(1), storage.array(1),
                   storage.array(1), storage.array(1)};
    const auto head = pool.element_address(to, 0);
    const auto tail = pool.element_address(to, count - 1);
    pool.write_ref(pool.element_address(from, 0), field, {state.first, Kind::Array});
    pool.write_ref(pool.element_address(from, count - 1), field, {state.last, Kind::Array});
    pool.write_ref(head, field, {state.old_first, Kind::Array});
    pool.write_ref(tail, field, {state.old_last, Kind::Array});

    const LinkedValueArray copy(core, core.image.methods.at(0x27e - 1));
    const LinkedValueArray clear(core, core.image.methods.at(0x286 - 1));
    require(copy.accepts(pool, matrices, from, 0, to, 0, count) &&
            !copy.accepts(pool, matrices, from, 0, to, 0, count + 1), "incorrect copy selection");
    for (size_t offset : {1u, 8u, 16u * count}) {
        try {
            pool.transfer_root_words(to, offset, from, 0, 8);
            throw std::runtime_error("invalid root transfer accepted");
        } catch (const StorageError& e) {
            require(e.status == 3, "wrong root transfer rejection");
        }
    }
    interp::Options options;
    options.user = &state;
    options.on_safepoint = Snapshot::at_poll;
    options.budget = 1;
    const auto limited = copy.run(pool, from, 0, to, 0, count, options, nullptr);
    require(limited.status == 7 && !state.polls && !state.failure &&
            pool.read_ref(head, field).bits == state.old_first &&
            pool.read_ref(tail, field).bits == state.old_last, "mutation on budget failure");

    options.budget = 100000;
    const auto moved = copy.run(pool, from, 0, to, 0, count, options, nullptr);
    if (state.failure) std::rethrow_exception(state.failure);
    require(!moved.status && state.polls == 2 && pool.read_ref(head, field).bits == state.first &&
            pool.read_ref(tail, field).bits == state.last, "incomplete transfer");
    for (const auto owner : {from, to}) {
        require(clear.accepts(pool, matrices, owner, 0, owner, 0, count), "incorrect clear selection");
        const auto cleared = clear.run(pool, owner, 0, owner, 0, count, {}, nullptr);
        state.collect();
        require(!cleared.status && storage.alive(state.first) == (owner == from) &&
                storage.alive(state.last) == (owner == from), "wrong roots after clear");
    }
    require(!pool.read_ref(head, field).bits && !pool.read_ref(tail, field).bits, "stale interior aliases");
    std::cout << "PASS two GC polls, owner growth, aliases, rejected ranges, budget and reclamation\n";
}
}  // namespace

int main(int argc, char** argv) try {
    require(argc == 3, "expected TrackedArray.dll CoreLib");
    const auto fixture = read(argv[1]);
    const auto core = read(argv[2]);
    exercise(Module(fixture), Module(core));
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
