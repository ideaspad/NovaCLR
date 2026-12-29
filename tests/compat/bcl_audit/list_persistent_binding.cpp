// Exercise the storage boundary with the actual caller's FieldDefs. Linked
// BCL execution, return values and user exceptions run in both consumers.
#include "vm/typed/list_fields.h"
#include "vm/typed/linked_list_add.h"
#include "vm/typed/span_bind.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

template<class F>
void rejected(F run, int32_t status, const char* reason) {
    try {
        run();
    } catch (const StorageError& error) {
        check(error.status == status, "unexpected storage failure");
        return;
    }
    throw std::runtime_error(reason);
}

uint32_t create(IntLists& lists, std::vector<int32_t> data, bool backed = true) {
    return static_cast<uint32_t>(lists.materialize(std::move(data), backed).bits);
}

void verify(const Module& module) {
    Plan plan{};
    plan.image = &module.image;
    plan.classes = module.classes;
    std::vector<uint32_t> refs, words;
    for (const auto& member : module.owners) {
        const auto token = member.first;
        if ((token >> 24) != 4 || (module.tables.get(4, token & 0xffffffu, 0) & 0x10u)) continue;
        try {
            const auto field = module.field(token);
            if (field.type.kind == Kind::IntList) refs.push_back(token);
            else if (field.type.kind == Kind::I32) words.push_back(token);
            else continue;
            plan.fields.emplace(token, field);
        } catch (const metadata::ParseError&) {
            // Compiler-generated display class fields outside this fixture.
        }
    }
    check(refs.size() == 2 && words.size() == 2, "expected two lists and two scalar neighbors");
    const auto type = plan.fields.at(refs[0]).owner;
    Storage heap(plan);
    const auto owner = heap.object(type);
    const auto peer = heap.object(type);
    heap.write(owner, words[0], 0x77aaff00u);
    heap.write(owner, words[1], 0xaabbccffu);
    ListFields::Image image;
    uint32_t clone = 0, target = 0;
    uint64_t key = 0;
    SpanView expired;
    {
        IntLists arena;
        ListFields fields(image, arena, heap);
        check(!fields.load(owner, refs[0]) && !fields.load(peer, refs[1]), "non-null initial field");
        heap.collect({owner, peer});
        fields.after_collect();
        heap.collect({owner, peer});
        fields.after_collect();
        const auto local = create(arena, {5, 6, 7, 8, 9});
        auto state = arena.add_storage(local);
        state.count = 3;
        state.version = 0xfffffffdu;
        fields.store(owner, refs[0], local);
        fields.store(peer, refs[1], local);
        target = fields.root(local);
        check(target && heap.alive(target), "missing managed identity");
        heap.collect({owner, peer}, 0);
        fields.after_collect();
        check(heap.alive(target), "old owner failed to retain young list");
        clone = heap.memberwise_clone(owner);
        fields.store(owner, refs[0], 0);
        fields.store(peer, refs[1], 0);
        heap.collect({clone, owner});
        fields.after_collect();
        check(!heap.alive(peer) && heap.alive(target), "clone did not keep original edge");
        check(fields.load(clone, refs[0]) == local, "clone changed identity");
        expired = arena.array_span(local, 0, 3, false);
        expired.set(1, 23);
        key = expired.storage;
        check(key && state.array_key == key, "array identity missing");
        rejected([&] { fields.store(clone, refs[0], create(arena, {1}, false)); }, 3, "packed List field");
        rejected([&] { fields.store(clone, words[0], local); }, 3, "overwritten scalar");
        rejected([&] { heap.write(clone, refs[0], owner); }, 3, "forged list identity");
        rejected([&] { (void)heap.read(clone, refs[0]); }, 3, "raw list read");
        check(fields.load(clone, refs[0]) == local, "bad write replaced valid edge");
    }
    rejected([&] { (void)expired.get(0); }, 3, "read expired span");
    try {
        IntLists arena;
        ListFields fields(image, arena, heap);
        const auto other = create(arena, {91, 92});
        const auto local = fields.load(clone, refs[0]);
        auto state = arena.add_storage(local);
        check(local != other && fields.root(local) == target && !fields.root(other), "local ID reused");
        check(state.data == std::vector<int32_t>({5, 23, 7, 8, 9}), "physical tail was truncated");
        check(state.version == 0xfffffffdu && state.count == 3 && state.array_key == key, "lost list state");
        check(state.allocated == 7 && state.capacity == 5, "restored array charged twice");
        const auto view = arena.array_span(local, 1, 2, false);
        check(view.storage == key && view.get(0) == 23, "restored borrow changed identity");
        view.set(0, 33);
        fields.store(owner, refs[1], local);
        fields.store(clone, refs[0], 0);
        ++state.version;
        // A failed allocation after the write must preserve the new edge
        // and the physical data. The dormant array consumes five items.
        (void)create(arena, std::vector<int32_t>(state.item_limit - 6));
        throw std::runtime_error("retained item limit bypass");
    } catch (const StorageError& error) {
        check(error.status == 7, "expected bounded failure after mutation");
    }
    {
        IntLists arena;
        ListFields fields(image, arena, heap);
        heap.collect({owner});
        fields.after_collect();
        check(heap.alive(target) && !heap.alive(clone), "wrong escaped reachability");
        const auto local = fields.load(owner, refs[1]);
        auto state = arena.add_storage(local);
        check(state.data[1] == 33 && state.version == 0xfffffffeu, "unwind discarded prior writes");
        check(heap.read(owner, words[0]) == 0x77aaff00u &&
              heap.read(owner, words[1]) == 0xaabbccffu, "scalar neighbor overwritten");
        fields.store(owner, refs[1], 0);
        heap.collect({owner, fields.root(local)});
        fields.after_collect();
        check(heap.alive(target), "live local failed to retain identity");
        // No field, holder or delegate retains this list. The deferred
        // query is the last owner of the list identity until it goes away.
        IntQueries queries;
        const auto first = queries.create(LinqOp::Where, {Kind::IntList, local}, {Kind::Delegate, 1});
        const auto second = queries.create(LinqOp::Select, {Kind::IntEnumerable, first}, {Kind::Delegate, 2});
        std::vector<uint64_t> live{owner};
        std::set<uint32_t> listeners, lists;
        queries.append_roots(live, listeners, lists, second);
        check(live.size() == 1 && lists == std::set<uint32_t>{local} &&
              listeners == std::set<uint32_t>{1, 2}, "wrong query roots");
        for (auto id : lists) {
            if (const auto edge = fields.root(id)) live.push_back(edge);
        }
        heap.collect(live);
        fields.after_collect();
        check(heap.alive(target) && fields.root(local) == target, "query lost field identity");
        fields.store(owner, refs[0], local);
    }
    {
        IntLists arena;
        ListFields fields(image, arena, heap);
        const auto tiny = create(arena, {1});
        auto state = arena.add_storage(tiny);
        check(state.allocated == 6, "missing dormant charge");
        fields.store(owner, refs[0], 0);
        heap.collect({owner});
        fields.after_collect();
        check(!heap.alive(target) && state.allocated == 1, "dead list leaked its charge");
        const auto large = create(arena, std::vector<int32_t>(state.item_limit - 1));
        fields.store(owner, refs[1], large);
        target = fields.root(large);
    }
    {
        IntLists arena;
        ListFields fields(image, arena, heap);
        rejected([&] { (void)create(arena, {42, 43}); }, 7, "bypassed dormant quota");
        heap.collect({});
        fields.after_collect();
        check(!heap.alive(owner) && !heap.alive(target), "side table rooted dead graph");
        const auto tiny = create(arena, {13});
        check(arena.add_storage(tiny).allocated == 1, "dead owner retained allocation");
    }
    // Over the live-identity limit in aggregate, while at most two arrays
    // are reachable at any point. Collection must reclaim dead entries.
    const auto holder = heap.object(type);
    for (uint32_t i = 0; i <= IntLists::list_limit; ++i) {
        IntLists arena;
        ListFields fields(image, arena, heap);
        const auto local = create(arena, {static_cast<int32_t>(i)});
        fields.store(holder, refs[0], local);
        heap.collect({holder});
        fields.after_collect();
        check(arena.add_storage(local).allocated == 1, "replacement leaked dormant array");
    }
    std::cout << "PASS query and field roots, barriers, aliases, clones, expired views, version, tail, "
                 "unwind, invalid stores, full capacity, dead owner, replacements="
              << IntLists::list_limit + 1 << '\n';
}
} // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "expected ListPersistent.dll");
    std::ifstream source(argv[1], std::ios::binary);
    check(source.good(), "caller missing");
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(source), {}};
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    verify(Module(image));
    return 0;
} catch (const StorageError& error) {
    std::cerr << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "metadata error\n";
    return 1;
}
