#include "vm/managed_values.h"

#include "types/layout_table.h"
#include "vm/exception_flow.h"

#include <cstdio>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::vm;
using namespace novaclr::types;
using namespace novaclr::gc;

void check(bool condition, int line) {
    if (!condition) {
        throw line;
    }
}

#define CHECK(condition) check((condition), __LINE__)

template<class Operation>
void reject(Error expected, Operation operation) {
    try {
        operation();
    } catch (const Failure& failure) {
        if (failure.code != expected) {
            throw;
        }
        return;
    }
    throw __LINE__;
}

struct Fixture {
    const LayoutTarget target{8, 8};
    const ManagedLayout i32 = ManagedLayout::primitive(target, StorageKind::Int32);
    const ManagedLayout native = ManagedLayout::primitive(target, StorageKind::NativeInt);
    const ManagedLayout ref = ManagedLayout::primitive(target, StorageKind::Reference);
    const ManagedLayout value = ManagedLayout::aggregate(target, {&ref, &i32, &i32});
    const ManagedLayout pair = ManagedLayout::aggregate(target, {&value, &value});
    const ManagedLayout span = ManagedLayout::aggregate(target, {&native, &i32});
    const StackLayout stack_span{span, {0}};
    const HeapType box{HeapShape::Box, i32};
    const HeapType array{HeapShape::Array, value};
    PreciseHeap heap{65536, 128};
    CallStack stack{5, 128};
    ManagedValues values{stack, heap};

    Fixture() {
        stack.enter({1, 0x06000001, 16, 0}, nullptr, 0);
        values.push();
    }

    CollectionStats collect() {
        std::vector<ObjectRef> roots;
        values.visit_roots([&](std::uintptr_t address, std::uint64_t epoch) {
            roots.push_back({address, epoch});
        });
        return heap.collect(roots.data(), roots.size());
    }
};

void test_interior_transfer_and_return() {
    Fixture f;
    auto& values = f.values;
    const auto owner = f.heap.allocate(f.array, 2);
    const auto item = f.heap.allocate(f.box);
    ManagedAccess::payload(f.heap, item).store_bits(37);
    const auto initial = ManagedAccess::elements(f.heap, owner, 1, 1);
    initial.slice(0, 8).store_reference(item);
    values.set_address(1, initial.slice(0, 8));
    f.stack.call({2, 0x06000002, 3, 1}, 1, 2, 2);
    values.enter(1, 1);
    values.clear_at(0, 1);
    CHECK(f.collect().roots == 1 && f.heap.live_objects() == 2);
    const auto held = values.address(0).load_reference();
    CHECK(ManagedAccess::payload(f.heap, held).load_bits() == 37);
    values.returned(0, 2);
    f.stack.ret(0);
    CHECK(values.address(2).owner() == owner && f.collect().roots == 1);
    values.clear(2);
    CHECK(f.collect().objects_freed == 2);
}

void test_null_address_handoff() {
    Fixture f;
    auto& values = f.values;
    const auto owner = f.heap.allocate(f.array, 1);
    const auto end = values.view(ManagedAccess::elements(f.heap, owner, 1, 0));
    CHECK(!end.is_null() && end.owner() == owner && end.size_bytes() == 0);
    values.set_address(1, end);
    CHECK(f.collect().roots == 1 && f.heap.alive(owner));

    const auto empty = values.null_address();
    CHECK(empty.is_null() && !empty.writable_storage() && empty.owner() == ObjectRef{});
    values.set_address(1, empty);
    values.copy(3, 1);
    CHECK(f.collect().objects_freed == 1 && !f.heap.alive(owner));
    CHECK(values.address(1).is_null() && values.address(3).is_null() && !values.is_null(1));
    reject(Error::InternalError, [&] { values.load_bits(1); });
    reject(Error::InternalError, [&] { values.reference(1); });
    values.set_bits(2, 0);
    reject(Error::Unsupported, [&] { values.address(2); });
    values.set_reference(2, {});
    reject(Error::Unsupported, [&] { values.address(2); });
    reject(Error::Unsupported, [&] { empty.check_block_permission(false); });
    reject(Error::Unsupported, [&] { empty.check_block_permission(true); });
    reject(Error::Unsupported, [&] { empty.advance(0); });
    reject(Error::Unsupported, [&] { empty.slice(0, 0); });
    reject(Error::Unsupported, [&] { empty.byte_offset(empty); });
    reject(Error::Unsupported, [&] { empty.alignment_bits(); });
    reject(Error::Unsupported, [&] { empty.load_reference(); });
    reject(Error::Unsupported, [&] { empty.store_reference({}); });
    reject(Error::Unsupported, [&] { empty.store_bits(0); });
    reject(Error::Unsupported, [&] { empty.clear(); });
    reject(Error::Unsupported, [&] { empty.copy_from(empty); });

    f.stack.call({2, 0x06000002, 3, 1}, 1, 2, 2);
    values.enter(1, 1);
    values.clear_at(0, 1);
    CHECK(values.address(0).is_null() && f.collect().roots == 0);
    values.returned(0, 2);
    f.stack.ret(0);
    CHECK(values.address(2).is_null() && f.collect().roots == 0);

    // A plain zero-filled field has no authorized borrow, even if the
    // installed null address would have the same physical representation.
    values.set_value(4, f.stack_span);
    auto field = values.borrow(4, 0, 8);
    reject(Error::Unsupported, [&] { field.load_address(); });
    field.store_address(empty);
    CHECK(field.load_address().is_null());
    values.load_value(5, f.stack_span, values.local(4, f.span));
    values.set_value(6, f.stack_span);
    values.local(6, f.span).copy_from(values.local(5, f.span));
    CHECK(values.borrow(6, 0, 8).load_address().is_null() && f.collect().roots == 0);
    Fixture other;
    reject(Error::InternalError, [&] { other.values.set_address(0, empty); });
    reject(Error::Unsupported, [&] { field.store_address(other.values.null_address()); });
    CHECK(field.load_address().is_null());
}

void test_snapshot_and_alias() {
    Fixture f;
    auto& values = f.values;
    const auto a = f.heap.allocate(f.box);
    const auto b = f.heap.allocate(f.box);
    values.set_value(0, f.pair);
    auto second = values.borrow(0, 16, 16);
    second.slice(0, 8).store_reference(a);
    second.slice(8, 4).store_bits(9);
    values.copy(1, 0);
    second.slice(0, 8).store_reference(b);
    CHECK(f.collect().objects_marked == 2);
    values.load_value(0, f.value, second);
    CHECK(values.borrow(0, 0, 8).load_reference() == b);
    CHECK(values.borrow(1, 16, 8).load_reference() == a);
    CHECK(values.borrow(0, 8, 4).load_bits() == 9);
    const auto array = f.heap.allocate(f.array, 1);
    const auto dst = values.view(ManagedAccess::elements(f.heap, array, 0, 1));
    dst.copy_from(values.borrow(0, 0, 16));
    values.borrow(1, 16, 16).copy_from(dst);
    CHECK(values.borrow(1, 16, 8).load_reference() == b);
    reject(Error::Unsupported, [&] { values.borrow(0, 2, 4).store_bits(1); });
    reject(Error::Unsupported, [&] { values.borrow(1, 16, 8).read_only().store_reference(a); });
    CHECK(f.collect().objects_freed == 2 && f.heap.alive(b));
    values.set_reference(4, b);
    const auto local = values.local(4, f.ref);
    values.set_address(5, local);
    values.set_bits(6, 23);
    f.stack.call({3, 0x06000003, 4, 2}, 5, 3, no_slot);
    values.enter(5, 2);
    const auto c = f.heap.allocate(f.box);
    values.address(0).store_reference(c);
    CHECK(values.load_bits(1) == 23 && f.collect().objects_marked == 2);
    values.returned(no_slot, no_slot);
    f.stack.ret(no_slot);
    CHECK(values.reference(4) == c);
    values.borrow(0, 0, 16).clear();
    values.clear(1);
    CHECK(f.collect().objects_marked == 1 && !f.heap.alive(b));
}

void test_scope_and_span() {
    Fixture f;
    auto& values = f.values;
    const auto array = f.heap.allocate(f.array, 3);
    const auto base = values.view(ManagedAccess::elements(f.heap, array, 0, 3));
    const auto start = reinterpret_cast<std::uintptr_t>(f.heap.data(array).data + 8);
    CHECK(base.alignment_bits() == (start & 63u));
    CHECK(base.read_only().advance(29).alignment_bits() == ((start + 29) & 63u));
    const auto end = base.advance(48);
    CHECK(end.size_bytes() == 0);
    CHECK(base.byte_offset(end) == 48 && end.byte_offset(base) == std::uintptr_t(0) - 48);
    CHECK(base.advance(16).are_same(base.slice(16, 0)));
    CHECK(!end.contains_reference() && base.slice(7, 2).contains_reference());
    CHECK(!base.slice(8, 8).contains_reference());
    reject(Error::BadArgument, [&] { end.advance(1); });
    reject(Error::BadArgument, [&] { end.advance(INT64_MIN); });
    reject(Error::BadArgument, [&] { base.slice(16, 16).advance(-1); });
    end.advance(-16).slice(8, 4).store_bits(21);
    values.set_value(0, f.stack_span);
    values.borrow(0, 0, 8).store_address(base.advance(16));
    CHECK(values.borrow(0, 7, 2).contains_reference() && !values.borrow(0, 8, 4).contains_reference());
    CHECK(!values.borrow(0, 8, 4).are_same(base));
    values.borrow(0, 8, 4).store_bits(2);
    values.copy(1, 0);
    values.load_value(2, f.stack_span, values.borrow(1, 0, 16));
    values.borrow(0, 0, 16).clear();
    values.clear(1);
    CHECK(f.collect().roots == 1 && f.heap.alive(array));
    const auto alias = values.borrow(2, 0, 8).load_address();
    CHECK(alias.advance(16).slice(8, 4).load_bits() == 21);
    CHECK(values.borrow(2, 8, 4).load_bits() == 2);
    reject(Error::Unsupported, [&] { values.borrow(2, 0, 8).load_bits(); });
    reject(Error::Unsupported, [&] { values.borrow(2, 4, 4).store_bits(0); });
    values.borrow(0, 0, 16).copy_from(values.borrow(2, 0, 16));
    CHECK(values.borrow(0, 0, 8).load_address().owner() == array);
    // A returned read-only slice must survive the caller dropping its
    // original receivers. No direct heap reference remains at either stop.
    f.stack.call({4, 0x06000004, 4, 1}, 2, 1, 7);
    values.enter(2, 1);
    values.clear_at(0, 0);
    values.clear_at(0, 2);
    const auto last = values.borrow(0, 0, 8).load_address().advance(16);
    values.borrow(0, 0, 8).store_address(last);
    values.borrow(0, 8, 4).store_bits(1);
    CHECK(f.collect().roots == 1 && f.heap.alive(array));
    values.returned(0, 7, true);
    f.stack.ret(0);
    CHECK(f.collect().roots == 1 && f.heap.alive(array));
    const auto field = values.borrow(7, 0, 8).load_address().slice(8, 4);
    CHECK(field.load_bits() == 21 && values.borrow(7, 8, 4).load_bits() == 1);
    reject(Error::Unsupported, [&] { field.store_bits(0); });
    last.slice(8, 4).store_bits(22);
    CHECK(field.load_bits() == 22);
    f.stack.call({4, 0x06000004, 4, 0}, 0, 1, 7);
    values.enter(0, 0);
    values.set_bits(0, 9);
    const auto scoped = values.local(0, f.i32);
    values.set_address(1, scoped);
    reject(Error::Unsupported, [&] { values.returned(1, 7); });
    values.set_value(2, f.stack_span);
    values.borrow(2, 0, 8).store_address(scoped);
    reject(Error::Unsupported, [&] { values.returned(2, 7); });
    reject(Error::Unsupported, [&] { values.returned(2, 7, true); });
    CHECK(values.borrow(2, 0, 8).load_address().load_bits() == 9);
    values.discard();
    f.stack.discard();
    f.stack.call({4, 0x06000004, 4, 0}, 0, 1, 7);
    values.enter(0, 0);
    reject(Error::StaleHandle, [&] { scoped.store_bits(1); });
    reject(Error::StaleHandle, [&] { scoped.alignment_bits(); });
    values.discard();
    f.stack.discard();
    CHECK(values.borrow(7, 0, 8).load_address().slice(8, 4).load_bits() == 22);
    values.clear(7);
    CHECK(f.collect().objects_freed == 1);
    reject(Error::StaleHandle, [&] { base.alignment_bits(); });
}

void test_return_alias_in_caller_storage() {
    Fixture f;
    auto& values = f.values;
    values.set_bits(1, 0x1234);
    const auto local = values.local(1, f.i32);
    values.set_address(2, local);
    f.stack.call({4, 0x06000004, 4, 1}, 2, 1, 3);
    values.enter(2, 1);
    values.set_value(1, f.stack_span);
    values.borrow(1, 0, 8).store_address(values.address(0));
    values.borrow(1, 8, 4).store_bits(1);
    f.stack.call({5, 0x06000005, 3, 1}, 1, 2, 2);
    values.enter(1, 1);
    values.returned(0, 2, true);
    f.stack.ret(0);
    // Replacing the very storage we still point at is an escape, even
    // though the referenced frame itself will outlive the callee.
    reject(Error::Unsupported, [&] { values.returned(2, 1, true); });
    CHECK(local.load_bits() == 0x1234);
    values.returned(2, 3, true);
    f.stack.ret(2);
    const auto saved = values.borrow(3, 0, 8).load_address();
    CHECK(saved.are_same(local) && saved.load_bits() == 0x1234);
    reject(Error::Unsupported, [&] { saved.store_bits(0); });
    local.store_bits(0x5678);
    CHECK(saved.load_bits() == 0x5678);

    // A primitive cell cannot masquerade as a typed empty span.
    f.stack.call({6, 0x06000006, 2, 0}, 0, 3, 3);
    values.enter(0, 0);
    values.set_bits(0, 0);
    reject(Error::Unsupported, [&] { values.returned(0, 3, true); });
    values.set_value(0, f.stack_span);
    values.returned(0, 3, true);
    f.stack.ret(0);
    CHECK(values.borrow(3, 8, 4).load_bits() == 0);
    reject(Error::Unsupported, [&] { values.borrow(3, 0, 8).load_address(); });
}

void test_constructor_and_filter() {
    Fixture f;
    auto& values = f.values;
    const auto ref = f.heap.allocate(f.box);
    values.set_reference(6, ref);
    values.set_bits(2, 17);
    f.stack.call({5, 0x06000005, 4, 2}, 0, 3, no_slot);
    values.enter_constructor(6, 2, 1);
    CHECK(values.reference(0) == ref && values.load_bits(1) == 17);
    values.returned(no_slot, no_slot);
    f.stack.ret(no_slot);
    f.stack.call({6, 0x06000006, 8, 0}, 0, 0, no_slot);
    values.filter(0, 7);
    CHECK(values.reference(6) == ref);
    values.set_bits(2, 39);
    values.finish_filter(0, 7);
    f.stack.discard();
    CHECK(values.load_bits(2) == 39);
    values.set_address(1, values.local(2, f.i32));
    const auto initial = f.stack.top().slots[1];
    const auto original = values.address(1);
    const auto other = f.heap.allocate(f.box);
    values.set_address(3, values.local(6, f.ref));
    values.set_value(4, f.value);
    const auto field = values.borrow(4, 0, 8);
    field.store_reference(ref);
    // Keep a suspended callee's alias to the defining frame during search.
    f.stack.call({8, 0x06000008, 2, 1}, 3, 1, no_slot);
    values.enter(3, 1);
    const auto held = values.address(0);
    f.stack.call({6, 0x06000006, 8, 0}, 0, 0, no_slot);
    values.filter(0, 7);
    held.store_reference(other);
    field.store_reference(other);
    CHECK(values.reference(6) == other && values.borrow(4, 0, 8).load_reference() == other);
    CHECK(f.collect().objects_freed == 1 && !f.heap.alive(ref));
    values.address(1).store_bits(51);
    CHECK(values.load_bits(2) == 51);
    values.set_address(5, values.local(2, f.i32));
    CHECK(f.stack.top().slots[5] == initial);
    CHECK(values.address(5).are_same(original));
    f.stack.call({6, 0x06000006, 8, 0}, 0, 0, no_slot);
    values.filter(0, 7);
    values.set_bits(2, 72);
    CHECK(values.address(1).load_bits() == 72);
    values.finish_filter(0, 7);
    f.stack.discard();
    CHECK(values.address(5).load_bits() == 72 && f.collect().objects_marked == 1);
    values.finish_filter(0, 7);
    f.stack.discard();
    CHECK(values.address(0).load_reference() == other);
    values.discard();
    f.stack.discard();
    CHECK(values.load_bits(2) == 72 && values.reference(6) == other);
    CHECK(field.load_reference() == other && f.collect().objects_marked == 1);
}

void test_string_constructor_window() {
    Fixture f;
    auto& values = f.values;
    const auto unit = ManagedLayout::primitive(f.target, StorageKind::Int16);
    const auto prefix = ManagedLayout::aggregate(f.target, {&f.i32, &unit},
                                                LayoutRule::Sequential, 2, StorageKind::ObjectData);
    const HeapType text{HeapShape::String, prefix};
    const HeapType chars{HeapShape::Array, unit};
    const auto source = f.heap.allocate(chars, 5);
    const auto input = ManagedAccess::elements(f.heap, source, 0, 5);
    input.slice(0, 8).store_bits(0xde00d83d00000041ULL);
    input.slice(8, 2).store_bits(0x4e2d);
    reject(Error::BadArgument, [&] { ManagedAccess::string_constructor(f.heap, source); });
    reject(Error::BadArgument, [&] { f.heap.begin_string(text, 0); });
    values.set_value(0, f.stack_span);
    const auto parent = values.borrow(0, 0, 8);
    f.stack.call({2, 0x06000002, 6, 0}, 0, 2, 1);
    values.enter(0, 0);
    const auto owner = f.heap.begin_string(text, 5);
    values.set_address(0, ManagedAccess::string_constructor(f.heap, owner));
    values.set_address(1, input);
    const auto writer = values.address(0);
    CHECK(writer.owner() == owner && writer.size_bytes() == 10);
    reject(Error::Unsupported, [&] { ManagedAccess::string_constructor(f.heap, owner); });
    reject(Error::Unsupported, [&] { ManagedAccess::payload(f.heap, owner); });
    reject(Error::Unsupported, [&] { ManagedAccess::string_units(f.heap, owner); });
    reject(Error::Unsupported, [&] { ManagedAccess::string_field(f.heap, owner, 4, 2); });
    CHECK(writer.slice(0, 1).load_bits() == 0);
    reject(Error::Unsupported, [&] { writer.slice(1, 1).load_bits(); });
    reject(Error::Unsupported, [&] { writer.slice(0, 2).load_bits(); });
    reject(Error::Unsupported, [&] { writer.clear(); });
    reject(Error::Unsupported, [&] { writer.read_only().slice(0, 2).store_bits(2); });
    reject(Error::Unsupported, [&] { values.address(1).copy_from(writer); });
    reject(Error::BadArgument, [&] { writer.advance(-1); });
    reject(Error::BadArgument, [&] { writer.advance(10).slice(0, 1); });
    reject(Error::Unsupported, [&] { parent.store_address(writer); });
    reject(Error::Unsupported, [&] { values.returned(0, 1); });
    values.set_value(2, f.stack_span);
    values.borrow(2, 0, 8).store_address(writer);
    reject(Error::Unsupported, [&] { values.returned(2, 1); });
    // Span.Slice can hand a derived window back to the active constructor.
    // It retains the constructor epoch and cannot leave that activation.
    f.stack.call({3, 0x06000003, 3, 1}, 2, 2, 2);
    values.enter(2, 1);
    const auto suffix = values.borrow(0, 0, 8).load_address().advance(2);
    values.borrow(0, 0, 8).store_address(suffix);
    values.borrow(0, 8, 4).store_bits(4);
    values.returned(0, 2);
    f.stack.ret(0);
    const auto nested = values.borrow(2, 0, 8).load_address();
    CHECK(nested.owner() == owner && nested.size_bytes() == 8);
    nested.slice(0, 2).store_bits(0);
    reject(Error::Unsupported, [&] { values.returned(2, 1); });
    values.clear(2);

    // The last reference of a nested value cannot publish an unfinished
    // string, even if all previous bytes passed the layout checks.
    const auto objects = f.heap.allocate(f.array, 2);
    const auto output = values.view(ManagedAccess::elements(f.heap, objects, 0, 2));
    values.set_value(3, f.pair);
    values.borrow(3, 8, 4).store_bits(42);
    values.borrow(3, 16, 8).store_reference(owner);
    reject(Error::Unsupported, [&] { output.copy_from(values.borrow(3, 0, 32)); });
    CHECK(output.slice(8, 4).load_bits() == 0);
    values.clear(3);

    // The child borrows are now the only roots. Repeated writes to the
    // same bytes must not allow publication with a missing prefix.
    f.stack.call({3, 0x06000003, 3, 2}, 0, 3, no_slot);
    values.enter(0, 2);
    values.clear_at(1, 0);
    values.clear_at(1, 1);
    const auto tail = values.address(0).advance(2);
    const auto bits = values.address(1).advance(2).load_bits();
    tail.store_bits(bits);
    tail.store_bits(bits);
    CHECK(f.collect().objects_marked == 2 && f.heap.alive(owner));
    reject(Error::Unsupported, [&] { f.heap.finish_string(owner); });
    values.address(0).slice(0, 8).copy_from(values.address(1).slice(0, 8));
    values.returned(no_slot, no_slot);
    f.stack.ret(no_slot);
    values.set_reference(0, owner);
    f.heap.finish_string(owner);
    reject(Error::Unsupported, [&] { nested.slice(0, 2).store_bits(1); });
    reject(Error::Unsupported, [&] { writer.slice(0, 1).load_bits(); });
    reject(Error::Unsupported, [&] { tail.store_bits(0); });
    reject(Error::Unsupported, [&] { writer.slice(0, 2).store_bits(1); });
    reject(Error::Unsupported, [&] { ManagedAccess::string_constructor(f.heap, owner); });
    values.returned(0, 1);
    f.stack.ret(0);
    CHECK(values.reference(1) == owner && f.collect().objects_marked == 1);
    reject(Error::StaleHandle, [&] { tail.store_bits(0); });
    const auto units = ManagedAccess::string_units(f.heap, owner);
    CHECK(units.slice(0, 8).load_bits() == 0xde00d83d00000041ULL);
    CHECK(units.slice(8, 2).load_bits() == 0x4e2d);
    CHECK(ManagedAccess::string_field(f.heap, owner, 0, 4).load_bits() == 5);
    CHECK(f.heap.data(owner).data[14] == 0 && f.heap.data(owner).data[15] == 0);
    reject(Error::Unsupported, [&] { units.slice(0, 2).store_bits(0); });
    reject(Error::Unsupported, [&] { ManagedAccess::string_field(f.heap, owner, 4, 2).store_bits(0); });
}

void test_string_return_borrows() {
    Fixture f;
    auto& values = f.values;
    const auto unit = ManagedLayout::primitive(f.target, StorageKind::Int16);
    const auto prefix = ManagedLayout::aggregate(f.target, {&f.i32, &unit},
                                                LayoutRule::Sequential, 2, StorageKind::ObjectData);
    const HeapType text{HeapShape::String, prefix};
    for (const bool empty : {false, true}) {
        const std::uint8_t data[]{0x2d, 0x4e, 0, 0};
        const auto owner = f.heap.allocate_string(text, {data, empty ? 0u : 4u});
        f.stack.call({8, 0x06000008, 3, 0}, 0, 1, 3);
        values.enter(0, 0);
        // A zero-length cursor alone is not proof: advance(-4) could
        // otherwise recover the private length from the initial grant.
        const auto length = values.view(ManagedAccess::string_field(f.heap, owner, 0, 4));
        values.set_address(0, length.advance(4));
        reject(Error::Unsupported, [&] { values.returned(0, 3); });
        values.set_value(1, f.stack_span);
        values.borrow(1, 0, 8).store_address(length);
        reject(Error::Unsupported, [&] { values.returned(1, 3, true); });
        if (empty) {
            values.set_address(0, ManagedAccess::string_field(f.heap, owner, 4, 2));
            reject(Error::Unsupported, [&] { values.returned(0, 3); });
        }
        values.set_address(0, ManagedAccess::string_units(f.heap, owner));
        values.returned(0, 3);
        f.stack.ret(0);
        CHECK(f.collect().objects_marked == 1 && values.address(3).owner() == owner);
        CHECK(values.address(3).size_bytes() == (empty ? 0u : 4u));
        reject(Error::BadArgument, [&] { values.address(3).advance(-1); });
        if (!empty) {
            CHECK(values.address(3).slice(0, 2).load_bits() == 0x4e2d);
            reject(Error::Unsupported, [&] { values.address(3).slice(0, 2).store_bits(7); });
        }
        values.clear(3);
        CHECK(f.collect().objects_freed == 1);
    }
}

void test_root_handoff_rejection() {
    Fixture f;
    auto& values = f.values;
    const auto ref = f.heap.allocate(f.box);
    const auto other = f.heap.allocate(f.box);
    const auto collect = [&](CollectionPhase phase) {
        return f.heap.collect_from([&](auto visit) {
            values.visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
                visit(ObjectRef{address, generation});
            });
        }, phase);
    };
    // The records disagree even when the address itself names a live object.
    values.set_reference(1, ref);
    f.stack.clear_root(0, 1);
    reject(Error::InternalError, [&] { collect(CollectionPhase::Full); });
    CHECK(f.heap.alive(ref) && f.heap.alive(other));
    f.stack.set_owner(0, 1, ref.address, ref.generation);
    reject(Error::InternalError, [&] { collect(CollectionPhase::Full); });
    values.set_reference(1, ref);
    values.set_bits(2, other.address);
    f.stack.set_reference(0, 2, other.address, other.generation);
    reject(Error::InternalError, [&] { collect(CollectionPhase::Full); });
    f.stack.clear_root(0, 2);
    values.set_address(1, ManagedAccess::payload(f.heap, ref));
    f.stack.set_owner(0, 1, other.address, other.generation);
    reject(Error::InternalError, [&] { collect(CollectionPhase::Full); });
    f.stack.set_owner(0, 1, ref.address, ref.generation);
    CHECK(collect(CollectionPhase::Full).objects_freed == 1 && f.heap.alive(ref));

    f.stack.call({2, 0x06000002, 2, 0}, 0, 1, no_slot);
    reject(Error::InternalError, [&] { collect(CollectionPhase::Full); });
    values.enter(0, 0);
    values.set_value(0, f.pair);
    const auto child = f.heap.allocate(f.box);
    values.borrow(0, 0, 8).store_reference(child);
    f.heap.prepare_incremental(4096);
    CHECK(collect(CollectionPhase::Begin).roots == 2);
    values.discard();
    // No complete map exists between typed discard and physical pop.
    reject(Error::InternalError, [&] { collect(CollectionPhase::Finish); });
    CHECK(!f.heap.incremental_active() && !f.heap.tracing() && f.heap.alive(child));
    f.stack.discard();
    CHECK(collect(CollectionPhase::Full).objects_freed == 1 && !f.heap.alive(child));
}

void test_partial_value_during_filter(CollectionPhase start, bool fallback) {
    Fixture f;
    auto& values = f.values;
    const auto first = f.heap.allocate(f.box);
    const auto error = f.heap.allocate(f.box);
    const auto decoy = f.heap.allocate(f.box);
    values.set_value(0, f.pair);
    // A partial value is physically scannable. The second field starts
    // null. Zeroing grants no IL permission to read the aggregate.
    const auto pair = values.local(0, f.pair);
    pair.slice(0, 8).store_reference(first);
    pair.slice(8, 8).store_bits(decoy.address);
    values.set_address(1, pair.slice(16, 8));
    f.stack.call({2, 0x06000002, 2, 1}, 1, 1, no_slot);
    values.enter(1, 1);
    const auto write_back = values.address(0);
    constexpr ExceptionClause filter{ClauseKind::Filter, 0, 10, 20, 5, 10};
    constexpr ExceptionClause cleanup{ClauseKind::Finally, 0, 10, 10, 5, 0};
    const ExceptionFrame chain[] = {{0, 9, &filter, 1}, {1, 1, &cleanup, 1}};
    ExceptionFlow flow(4, 8, [](void*, std::uint32_t, std::uint32_t, std::uint64_t) {
        return false;
    }, nullptr);
    CHECK(flow.raise(error.address, chain, 2).step == ExceptionStep::Filter);
    f.stack.call({1, 0x06000001, 4, 0}, 0, 0, no_slot);
    values.filter(0, 2);
    const auto collect = [&](CollectionPhase phase) {
        return f.heap.collect_from([&](auto visit) {
            values.visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
                visit(ObjectRef{address, generation});
            });
            flow.visit_roots([&](std::uint64_t root) {
                visit(f.heap.checked_ref(static_cast<std::uintptr_t>(root)));
            });
        }, phase);
    };
    f.heap.prepare_incremental(fallback ? 0 : 4096);
    CHECK(collect(start).roots == 2);
    if (start == CollectionPhase::Begin) {
        CHECK(f.heap.mark_slice(2));
    }
    const auto second = f.heap.allocate(f.box);
    write_back.store_reference(second);
    values.finish_filter(0, 2);
    f.stack.discard();
    CHECK(flow.end_filter(true).step == ExceptionStep::Cleanup);
    const auto stats = collect(start == CollectionPhase::Begin ? CollectionPhase::Finish : CollectionPhase::Full);
    CHECK(stats.roots == 3 && stats.objects_marked == 3 && stats.fell_back == fallback);
    CHECK(f.heap.alive(first) && f.heap.alive(second) && f.heap.alive(error) && !f.heap.alive(decoy));
    CHECK(flow.end_cleanup().step == ExceptionStep::Pop);
    values.discard();
    f.stack.discard();
    const auto caught = flow.popped();
    CHECK(caught.step == ExceptionStep::Catch && caught.root == error.address);
    values.set_reference(2, error);
    CHECK(collect(CollectionPhase::Full).roots == 3);
    CHECK(pair.slice(0, 8).load_reference() == first && pair.slice(16, 8).load_reference() == second);
    values.clear(2);
    values.clear(1);
    values.clear(0);
    CHECK(collect(CollectionPhase::Full).objects_freed == 3);
}

void test_stack_storage_reuse_and_limits() {
    Fixture f;
    auto& values = f.values;
    values.set_value(0, f.value);
    auto original = values.local(0, f.value);
    values.set_value(1, f.value);
    values.borrow(1, 8, 4).store_bits(43);
    values.copy(0, 1);
    CHECK(original.slice(8, 4).load_bits() == 43);
    values.clear(0);
    values.set_value(0, f.value);
    reject(Error::StaleHandle, [&] { original.slice(8, 4); });
    values.set_bits(4, 3);
    auto numeric = values.local(4, f.i32);
    values.clear(4);
    numeric.store_bits(7);
    CHECK(values.load_bits(4) == 7);
    const auto receiver = values.local(0, f.value);
    f.stack.call({7, 0x06000007, 1, 1}, 0, 1, no_slot);
    values.enter(0, 1);
    values.set_address(0, receiver);
    values.borrow(0, 8, 4).store_bits(12);
    values.returned(no_slot, no_slot);
    f.stack.ret(no_slot);
    CHECK(values.borrow(0, 8, 4).load_bits() == 12);
    CallStack small(1, 3);
    ManagedValues limited(small, f.heap, 16);
    small.enter({1, 0x06000001, 3, 0}, nullptr, 0);
    limited.push();
    limited.set_value(1, f.value);
    limited.set_bits(2, 19);
    reject(Error::LimitExceeded, [&] { limited.copy(2, 1); });
    CHECK(limited.load_bits(2) == 19);
    limited.clear(1);
    limited.set_value(2, f.value);
}

}  // namespace

int main() {
    try {
        test_interior_transfer_and_return();
        test_null_address_handoff();
        test_snapshot_and_alias();
        test_scope_and_span();
        test_return_alias_in_caller_storage();
        test_constructor_and_filter();
        test_string_constructor_window();
        test_string_return_borrows();
        test_stack_storage_reuse_and_limits();
        test_partial_value_during_filter(CollectionPhase::Full, false);
        test_partial_value_during_filter(CollectionPhase::Begin, false);
        test_partial_value_during_filter(CollectionPhase::Begin, true);
        test_root_handoff_rejection();
    } catch (int line) {
        std::fprintf(stderr, "managed values check failed at line %d\n", line);
        return 1;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "unexpected failure %d: %s\n", static_cast<int>(failure.code), failure.reason);
        return 1;
    }
    std::puts("managed values passed: owner handoffs, aliases, aggregates, stack scopes, filters, string fill");
    return 0;
}
