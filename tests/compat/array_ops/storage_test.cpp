#include "vm/typed/storage.h"
#include "vm/typed/int_read_span.h"
#include "vm/typed/list_value.h"
#include "vm/typed/span_bind.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>

namespace {

using novaclr::vm::typed::Plan;
using novaclr::vm::typed::Storage;
using novaclr::vm::typed::StorageError;

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "array storage line %d: %s\n", __LINE__, #expression); \
    std::exit(EXIT_FAILURE); \
} } while (false)

template<class Action>
void reject(Action action, int32_t status, const char* reason = nullptr) {
    try {
        action();
    } catch (const StorageError& error) {
        CHECK(error.status == status);
        CHECK(!reason || std::strcmp(error.reason, reason) == 0);
        return;
    }
    CHECK(false);
}

void identity() {
    const Plan plan;
    Storage storage(plan);
    const auto empty = storage.empty_array();
    CHECK(empty && storage.length(empty) == 0);
    CHECK(empty != storage.array(0));
    storage.attach(plan);
    CHECK(storage.empty_array() == empty);
    Storage next(plan);
    CHECK(next.empty_array() != empty);
    reject([&] { next.fill(empty, 1); }, 3);
    storage.fill(empty, 7);
    storage.fill(empty, 7, 0, 0);
    CHECK(storage.index_of(empty, 7) == -1 && storage.last_index_of(empty, 7) == -1);
    CHECK(storage.last_index_of(empty, 7, -1, 0) == -1);
    CHECK(storage.last_index_of(empty, 7, 0, 0) == -1);
}

void mutation() {
    Storage storage(Plan{});
    const auto a = storage.array(5);
    storage.fill(a, INT32_MIN);
    storage.fill(a, INT32_MAX, 1, 3);
    storage.fill(a, 0, 5, 0);
    constexpr auto range = "System.ArgumentOutOfRangeException";
    reject([&] { storage.fill(a, 0, 1, INT32_MAX); }, 6, range);
    reject([&] { storage.fill(a, 0, 4, 2); }, 6, range);
    reject([&] { storage.fill(a, 0, INT32_MIN, 0); }, 6, range);
    reject([&] { storage.fill(a, 0, 0, -1); }, 6, range);
    reject([&] { storage.fill(0, 0, -1, -1); }, 6, "System.ArgumentNullException");
    reject([&] { storage.index_of(a, 0, INT32_MIN); }, 6, range);
    reject([&] { storage.last_index_of(a, 0, INT32_MAX); }, 6, range);
    reject([&] { storage.last_index_of(a, 0, 0, INT32_MIN); }, 6, range);
    for (int32_t i = 0; i < 5; ++i) {
        CHECK(storage.element(a, i) == (i == 0 || i == 4 ? INT32_MIN : INT32_MAX));
    }
    CHECK(storage.index_of(a, INT32_MIN) == 0);
    CHECK(storage.index_of(a, INT32_MIN, 1) == 4);
    CHECK(storage.index_of(a, INT32_MIN, 1, 3) == -1);
    CHECK(storage.last_index_of(a, INT32_MIN) == 4);
    CHECK(storage.last_index_of(a, INT32_MIN, 3) == 0);
    CHECK(storage.last_index_of(a, INT32_MIN, 3, 3) == -1);
    CHECK(storage.index_of(a, INT32_MAX, 0, 1) == -1);
    CHECK(storage.last_index_of(a, INT32_MAX, 4, 2) == 3);
}

// See list_capacity.py for the corresponding CoreLib _items observations.
void list_array() {
    using namespace novaclr::vm::typed;
    Storage storage(Plan{});
    IntLists lists;
    uint32_t id = 0;
    const auto invoke = [&](ListOp op, std::initializer_list<uint32_t> input = {}) {
        Call call{};
        call.id = static_cast<uint32_t>(op);
        call.owner = {Kind::IntList};
        std::vector<Number> args;
        for (auto value : input) args.push_back({Kind::I32, value});
        return lists.invoke(storage, call, id, args);
    };
    id = static_cast<uint32_t>(invoke(ListOp::Construct).bits);
    CHECK(lists.items(id).empty());
    invoke(ListOp::SetCapacity, {2});
    CHECK(lists.items(id) == std::vector<int32_t>({0, 0}));
    invoke(ListOp::Add, {17});
    invoke(ListOp::Add, {23});
    invoke(ListOp::RemoveAt, {0});
    invoke(ListOp::Clear);
    CHECK(lists.length(id) == 0 && lists.items(id) == std::vector<int32_t>({23, 23}));
    reject([&] { lists.item(id, 0); }, 6);
    invoke(ListOp::Add, {42});
    invoke(ListOp::SetCapacity, {3});
    CHECK(lists.items(id) == std::vector<int32_t>({42, 0, 0}));
    reject([&] { invoke(ListOp::SetCapacity, {0}); }, 6);
    invoke(ListOp::Add, {11});
    lists.invoke_callback(storage, id, ListOp::CompareSort, {{Kind::I32, 1}},
                          [](int32_t x, int32_t y) { return (x > y) - (x < y); });
    CHECK(lists.items(id) == std::vector<int32_t>({11, 42, 0}));
    uint32_t pos = 0, current = 0;
    const auto version = lists.version(id);
    CHECK(lists.move_next(id, version, pos, current) && current == 11);
    CHECK(lists.move_next(id, version, pos, current) && current == 42);
    CHECK(!lists.move_next(id, version, pos, current));
    invoke(ListOp::Clear);
    invoke(ListOp::SetCapacity, {0});
    CHECK(lists.items(id).empty());
    reject([&] { lists.items(0); }, 3);
    const auto packed = lists.materialize({11, 42});
    reject([&] { lists.items(static_cast<uint32_t>(packed.bits)); }, 3);
}

// Exercise a VM read lease, not a managed CollectionsMarshal.AsSpan binding.
void list_read_span() {
    using namespace novaclr::vm::typed;
    Storage storage(Plan{});
    IntLists lists;
    const auto id = static_cast<uint32_t>(lists.materialize({4, -17, 42, 99}, true).bits);
    const auto change = [&](ListOp op, std::vector<Number> args) {
        Call call{};
        call.id = static_cast<uint32_t>(op);
        call.owner = {Kind::IntList};
        lists.invoke(storage, call, id, args);
    };
    change(ListOp::RemoveAt, {{Kind::I32, 3}});
    CHECK(lists.items(id).back() == 99 && lists.length(id) == 3);
    const auto snapshot = lists.version(id);
    const auto full = lists.read_span(id, 0, 3);
    const auto tail = lists.read_span(id, 1, 2);
    const auto end = lists.read_span(id, 3, 0);
    CHECK(full.storage == tail.storage && tail.byte_offset == 4 && tail.length == 2);
    CHECK(tail.get && end.get && end.length == 0);
    reject([&] { run_span(SpanOp::Clear, tail, {}, {}, 0, 0); }, 3, "readonly list span");
    reject([&] { lists.transfer(ListOp::CopyToSpan, id, 0, full); }, 3, "readonly list span");
    CHECK(full.get(0) == 4 && tail.get(0) == -17 && tail.get(1) == 42);
    constexpr auto range = "System.ArgumentOutOfRangeException";
    reject([&] { lists.read_span(id, 1, 3); }, 6, range);
    reject([&] { lists.read_span(id, 4, 0); }, 6, range);
    reject([&] { lists.read_span(id, -1, 0); }, 6, range);
    reject([&] { lists.read_span(id, 1, INT32_MAX); }, 6, range);
    reject([&] { lists.read_span(id, 0, -1); }, 6, range);
    reject([&] { lists.read_span(0, 0, 0); }, 3);
    const auto packed = static_cast<uint32_t>(lists.materialize({4, -17, 42}).bits);
    reject([&] { lists.read_span(packed, 0, 3); }, 3);
    reject([&] { end.get(0); }, 6, "System.IndexOutOfRangeException");
    reject([&] { tail.get(2); }, 6, "System.IndexOutOfRangeException");
    reject([&] { tail.get(UINT32_MAX); }, 6, "System.IndexOutOfRangeException");
    const auto before = storage.collection_count(0);
    storage.collect({});
    CHECK(storage.collection_count(0) > before);
    CHECK(lists.version(id) == snapshot && tail.get(1) == 42);
    CHECK(run_span(SpanOp::OverlapOffset, full, tail, {}, 0, 0).offset == 1);
    constexpr auto invalid = "System.InvalidOperationException";
    // Reassigning Capacity to itself does not replace the array. Changing it
    // away and back does, even when Count and the iterator version agree.
    change(ListOp::SetCapacity, {{Kind::I32, 4}});
    CHECK(tail.get(0) == -17);
    reject([&] { change(ListOp::SetCapacity, {{Kind::I32, 2}}); }, 6, range);
    CHECK(tail.get(0) == -17);
    change(ListOp::SetCapacity, {{Kind::I32, 8}});
    CHECK(lists.version(id) == snapshot);
    reject([&] { tail.get(1); }, 6, invalid);
    change(ListOp::SetCapacity, {{Kind::I32, 4}});
    CHECK(lists.version(id) == snapshot);
    reject([&] { tail.get(1); }, 6, invalid);
    const auto replacement = lists.read_span(id, 1, 2);
    CHECK(replacement.storage != tail.storage && replacement.get(1) == 42);
    reject([&] { lists.transfer(ListOp::AddSpan, id, 0, tail); }, 6, invalid);
    CHECK(lists.version(id) == snapshot && lists.length(id) == 3);
    const auto fresh = lists.read_span(id, 1, 2);
    CHECK(fresh.get(0) == -17 && fresh.storage == replacement.storage);
    change(ListOp::SetItem, {{Kind::I32, 1}, {Kind::I32, 7}});
    CHECK(lists.version(id) != snapshot);
    reject([&] { fresh.get(0); }, 6, invalid);
    reject([&] { replacement.get(1); }, 6, invalid);
    const auto changed = lists.read_span(id, 1, 2);
    CHECK(changed.get(0) == 7 && changed.storage == fresh.storage);
    lists.transfer(ListOp::AddSpan, id, 0, changed);
    CHECK(lists.length(id) == 5 && lists.item(id, 3) == 7 && lists.item(id, 4) == 42);
    reject([&] { changed.get(0); }, 6, invalid);
    CHECK(lists.read_span(id, 3, 2).storage != changed.storage);
}

void nested_list_views() {
    using namespace novaclr::vm::typed;
    Storage storage(Plan{});
    IntLists lists;
    const auto id = static_cast<uint32_t>(lists.materialize({31, 53}, true).bits);
    const auto outer = lists.read_span(id, 0, 2);
    uint32_t calls = 0;
    lists.invoke_callback(storage, id, ListOp::ForEach, {{Kind::I32, 1}}, [&](int32_t value, int32_t) {
        const auto alias = lists.read_span(id, 0, 2);
        CHECK(alias.storage == outer.storage && alias.get(calls) == value);
        const auto other = static_cast<uint32_t>(lists.materialize({31, 53}, true).bits);
        const auto sibling = lists.read_span(other, 0, 2);
        CHECK(sibling.storage != outer.storage);
        lists.transfer(ListOp::AddSpan, other, 0, alias);
        reject([&] { sibling.get(0); }, 6, "System.InvalidOperationException");
        CHECK(lists.read_span(other, 2, 2).get(calls) == value);

        // Nested invocations can issue the same local list id.
        IntLists nested;
        const auto inner_id = static_cast<uint32_t>(nested.materialize({31, 53}, true).bits);
        CHECK(inner_id == id);
        const auto inner = nested.read_span(inner_id, 0, 2);
        CHECK(!run_span(SpanOp::Overlaps, outer, inner, {}, 0, 0).value);
        CHECK(outer.get(calls) == value);
        ++calls;
        return 0;
    });
    CHECK(calls == 2 && outer.get(1) == 53);
}

// Check a copied getter in a synchronous callee, including a safepoint at
// which the only root for the backing array belongs to the caller.
void read_during_collection(Storage& storage, novaclr::vm::typed::SpanView view) {
    CHECK(view.length == 2 && view.get(0) == -7);
    storage.collect({});
    CHECK(view.get(1) == 23);
    reject([&] { view.set(0, 12); }, 3, "readonly int span");
    reject([&] { view.get(2); }, 6, "System.IndexOutOfRangeException");
}

void scoped_array_span() {
    using namespace novaclr::vm::typed;
    Storage storage(Plan{});
    IntLists lists;
    const auto id = storage.array(4);
    storage.set_element(id, 1, -7);
    storage.set_element(id, 2, 23);
    SpanView escaped;
    {
        IntReadSpan outer(storage, lists, Kind::Array, id, 1, 2);
        escaped = outer.view();
        CHECK(escaped.storage == id && escaped.byte_offset == 4 && escaped.element_size == 4);
        read_during_collection(storage, escaped);
        CHECK(storage.alive(id) && storage.element(id, 1) == -7);
        storage.set_element(id, 1, 99);
        CHECK(escaped.get(0) == 99);
        const auto nested = storage.array(2);
        std::function<int32_t(uint32_t)> getter;
        reject([&] {
            IntReadSpan inner(storage, lists, Kind::Array, nested);
            getter = inner.view().get;
            storage.collect({});
            CHECK(storage.alive(nested) && escaped.get(0) == 99);
            getter(UINT32_MAX);
        }, 6, "System.IndexOutOfRangeException");
        reject([&] { getter(0); }, 3, "expired int span");
        storage.collect({});
        CHECK(!storage.alive(nested) && escaped.get(1) == 23);
        IntReadSpan suffix(storage, lists, Kind::Array, id, 2);
        CHECK(suffix.view().length == 2 && suffix.view().get(0) == 23);
        CHECK(run_span(SpanOp::OverlapOffset, escaped, suffix.view(), {}, 0, 0).offset == 1);
    }
    reject([&] { escaped.get(0); }, 3, "expired int span");
    storage.collect({});
    CHECK(!storage.alive(id));
    reject([&] { IntReadSpan stale(storage, lists, Kind::Array, id); }, 3);
}

void scoped_list_span() {
    using namespace novaclr::vm::typed;
    Storage storage(Plan{});
    SpanView escaped;
    {
        IntLists lists;
        const auto id = static_cast<uint32_t>(lists.materialize({10, -7, 23, 9}, true).bits);
        const auto change = [&](ListOp op, std::vector<Number> args) {
            Call call{};
            call.owner = {Kind::IntList};
            call.id = static_cast<uint32_t>(op);
            lists.invoke(storage, call, id, args);
        };
        change(ListOp::RemoveAt, {{Kind::I32, 3}});
        IntReadSpan prefix(storage, lists, Kind::IntList, id);
        IntReadSpan tail(storage, lists, Kind::IntList, id, 1);
        CHECK(prefix.view().length == 3 && prefix.view().storage == tail.view().storage);
        read_during_collection(storage, tail.view());
        constexpr auto invalid = "System.InvalidOperationException";
        change(ListOp::SetItem, {{Kind::I32, 1}, {Kind::I32, 19}});
        reject([&] { prefix.view().get(0); }, 6, invalid);
        reject([&] { tail.view().get(0); }, 6, invalid);
        IntReadSpan updated(storage, lists, Kind::IntList, id);
        CHECK(updated.view().get(1) == 19);
        change(ListOp::RemoveAt, {{Kind::I32, 2}});
        change(ListOp::Add, {{Kind::I32, 23}});
        CHECK(lists.length(id) == 3);
        reject([&] { updated.view().get(2); }, 6, invalid);
        IntReadSpan restored(storage, lists, Kind::IntList, id);
        change(ListOp::SetCapacity, {{Kind::I32, 8}});
        change(ListOp::SetCapacity, {{Kind::I32, 4}});
        reject([&] { restored.view().get(1); }, 6, invalid);
        IntReadSpan fresh(storage, lists, Kind::IntList, id);
        escaped = fresh.view();
        CHECK(escaped.get(1) == 19 && escaped.get(2) == 23);
    }
    reject([&] { escaped.get(1); }, 3, "expired int span");
}

void nested_int_slices() {
    using namespace novaclr::vm::typed;
    Storage storage(Plan{});
    IntLists lists;
    const auto array = storage.array(6);
    storage.set_element(array, 3, 42);
    const auto list = lists.materialize({0, 0, 0, 42, 0, 0}, true).bits;
    for (const auto kind : {Kind::Array, Kind::IntList}) {
        const auto id = kind == Kind::Array ? array : list;
        std::optional<IntReadSpan> owner(std::in_place, storage, lists, kind, id, 1, 4);
        auto nested = owner->slice(1, 2).slice(1);
        const auto child = nested.view();
        CHECK(child.storage == owner->view().storage && child.byte_offset == 12 && child.length == 1);
        storage.collect({});
        CHECK(child.get(0) == 42);
        reject([&] { child.get(1); }, 6, "System.IndexOutOfRangeException");
        reject([&] { child.set(0, 5); }, 3, "readonly int span");
        reject([&] { nested.slice(0, 2); }, 6, "System.ArgumentOutOfRangeException");
        const auto end = nested.slice(1);
        CHECK(end.view().length == 0 && end.view().byte_offset == 16);
        reject([&] { end.slice(0, 1); }, 6, "System.ArgumentOutOfRangeException");
        if (kind == Kind::IntList) {
            Call call{};
            call.owner = {Kind::IntList};
            call.id = static_cast<uint32_t>(ListOp::SetCapacity);
            lists.invoke(storage, call, static_cast<uint32_t>(id), {{Kind::I32, 9}});
            lists.invoke(storage, call, static_cast<uint32_t>(id), {{Kind::I32, 6}});
            constexpr auto invalid = "System.InvalidOperationException";
            reject([&] { nested.view(); }, 6, invalid);
            reject([&] { end.slice(0); }, 6, invalid);
            reject([&] { child.get(0); }, 6, invalid);
        }
        owner.reset();
        storage.collect({});
        CHECK(!storage.alive(array));
        reject([&] { child.get(0); }, 3, "expired int span");
        reject([&] { nested.view(); }, 3, "expired int span");
        reject([&] { end.slice(0); }, 3, "expired int span");
    }
}

void int_span_inputs() {
    using namespace novaclr::vm::typed;
    Storage storage(Plan{});
    IntLists lists;
    const auto array = storage.array(1);
    const auto list = lists.materialize({9}, true).bits;
    for (const auto kind : {Kind::Array, Kind::IntList}) {
        const auto id = kind == Kind::Array ? array : list;
        constexpr auto range = "System.ArgumentOutOfRangeException";
        reject([&] { IntReadSpan bad(storage, lists, kind, 0); }, 6, "System.ArgumentNullException");
        reject([&] { IntReadSpan bad(storage, lists, kind, id | (uint64_t{1} << 32)); }, 3);
        reject([&] { IntReadSpan bad(storage, lists, kind, id, INT32_MIN); }, 6, range);
        reject([&] { IntReadSpan bad(storage, lists, kind, id, 2, 0); }, 6, range);
        reject([&] { IntReadSpan bad(storage, lists, kind, id, 0, -1); }, 6, range);
        reject([&] { IntReadSpan bad(storage, lists, kind, id, 1, INT32_MAX); }, 6, range);
        IntReadSpan end(storage, lists, kind, id, 1, 0);
        CHECK(end.view().length == 0 && end.view().byte_offset == 4);
        reject([&] { end.view().get(0); }, 6, "System.IndexOutOfRangeException");
    }
    for (const auto kind : {Kind::I32, Kind::Object, Kind::ReadOnlyArray, Kind::ReadOnlyBuilder,
                            Kind::IntEnumerable, Kind::IntCollection, Kind::ByRef}) {
        reject([&] { IntReadSpan bad(storage, lists, kind, array); }, 5);
        reject([&] { IntReadSpan bad(storage, lists, kind, list); }, 5);
    }
    const auto objects = storage.object_array(1);
    const auto packed = lists.materialize({5}).bits;
    reject([&] { IntReadSpan bad(storage, lists, Kind::Array, objects); }, 3);
    reject([&] { IntReadSpan bad(storage, lists, Kind::IntList, packed); }, 3);
    reject([&] { IntReadSpan bad(storage, lists, Kind::IntList, UINT32_MAX); }, 3);
    storage.collect({});
    CHECK(!storage.alive(objects) && !storage.alive(array));
}

// Collection<int> uses list storage for members and the linear collection
// interface for enumeration into another collection. Both see the same
// live prefix, including after an invalid write or a non-mutating read.
void collection_prefix() {
    using namespace novaclr::vm::typed;
    Storage storage(Plan{});
    IntLists lists;
    constexpr auto kind = Kind::IntCollection;
    const auto id = static_cast<uint32_t>(lists.linear(kind, ListOp::Construct, storage, 0, {}).bits);
    const auto member = [&](ListOp op, std::initializer_list<uint32_t> input = {}) {
        std::vector<Number> args;
        for (auto value : input) args.push_back({Kind::I32, value});
        return lists.linear(kind, op, storage, id, args);
    };
    member(ListOp::Add, {5});
    CHECK(member(ListOp::Count).bits == 1);
    CHECK(lists.linear_length(id) == 1);
    reject([&] { member(ListOp::SetItem, {1, 3}); }, 6);
    reject([&] { member(ListOp::Insert, {2, 1}); }, 6);
    member(ListOp::Add, {17});
    member(ListOp::Add, {17});
    CHECK(lists.linear_length(id) == 3 && lists.linear_item(kind, id, 2) == 17);
    reject([&] { lists.linear_item(kind, id, 3); }, 6);
    member(ListOp::Clear);
    CHECK(member(ListOp::Count).bits == 0 && lists.linear_length(id) == 0);
    reject([&] { lists.linear_item(kind, id, 0); }, 6);
}

}  // namespace

int main() {
    identity();
    mutation();
    list_array();
    list_read_span();
    nested_list_views();
    scoped_array_span();
    scoped_list_span();
    nested_int_slices();
    int_span_inputs();
    collection_prefix();
    std::puts("TASK-031 array storage OK");
}
