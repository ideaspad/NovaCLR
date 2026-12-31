#include "vm/managed_access.h"

#include "vm/call_stack.h"

#include <cstdint>
#include <cstdio>
#include <vector>

namespace {

using novaclr::Error;
using novaclr::Failure;
using novaclr::gc::HeapShape;
using novaclr::gc::HeapType;
using novaclr::gc::ObjectRef;
using novaclr::gc::PreciseHeap;
using novaclr::types::LayoutRule;
using novaclr::types::LayoutTarget;
using novaclr::types::ManagedLayout;
using novaclr::types::StorageKind;
using novaclr::vm::CallStack;
using novaclr::vm::ManagedAccess;

constexpr LayoutTarget target{8, 8};

void check(bool condition, const char* message) {
    if (!condition) {
        throw message;
    }
}

template<class Operation>
void rejects(Error expected, Operation operation) {
    try {
        operation();
    } catch (const Failure& fault) {
        if (fault.code == expected) {
            return;
        }
        throw;
    }
    throw "invalid access was accepted";
}

void collect_from_stack(PreciseHeap& heap, const CallStack& stack, ObjectRef expected_owner) {
    std::vector<ObjectRef> roots;
    stack.visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
        roots.push_back({address, generation});
    });
    check(roots.size() == 1 && roots.front() == expected_owner, "missing or duplicate owner");
    const auto stats = heap.collect(roots.data(), roots.size());
    check(stats.objects_marked == 2, "wrong reachable set at handoff");
}

void test_interior_owner_and_alias(bool choose_first) {
    const auto i32 = ManagedLayout::primitive(target, StorageKind::Int32);
    const auto ref = ManagedLayout::primitive(target, StorageKind::Reference);
    const auto node = ManagedLayout::aggregate(target, {&i32}, LayoutRule::Sequential, 0,
                                               StorageKind::ObjectData);
    const auto cell = ManagedLayout::aggregate(target, {&ref});
    const HeapType nodes{HeapShape::Object, node};
    const HeapType cells{HeapShape::Array, cell};
    PreciseHeap heap(1024, 16);
    const auto a = heap.allocate(cells, 2);
    const auto b = heap.allocate(cells, 2);
    const auto x = heap.allocate(nodes);
    ManagedAccess::payload(heap, x).store_bits(37);
    const auto first = ManagedAccess::elements(heap, a, 1, 1).slice(0, 8);
    const auto second = ManagedAccess::elements(heap, b, 0, 1).slice(0, 8);
    const auto p = choose_first ? first : second;
    const auto q = choose_first ? second : first;
    const auto selected = choose_first ? a : b;
    const auto discarded = choose_first ? b : a;
    p.store_reference(x);
    q.store_reference(x);
    const auto alias = p.read_only().slice(0, 8);
    const auto root = alias.owner();
    CallStack stack(2, 4);
    auto& caller = stack.enter({1, 0x06000001, 2, 0}, nullptr, 0);
    // The slot holds the borrowed position. The root visitor must report
    // the containing object, never the slot address or current referent.
    caller.slots[0] = reinterpret_cast<std::uintptr_t>(heap.data(root).data + alias.offset_bytes());
    stack.set_owner(0, 0, root.address, root.generation);
    collect_from_stack(heap, stack, selected);
    const auto& callee = stack.call({2, 0x06000002, 1, 1}, 0, 4, 1);
    stack.clear_root(0, 0);
    check(callee.slots[0] == caller.slots[0], "byref position lost on entry");
    collect_from_stack(heap, stack, selected);
    check(heap.alive(selected) && !heap.alive(discarded), "wrong interior owner");
    check(ManagedAccess::payload(heap, alias.load_reference()).load_bits() == 37, "lost referent");
    rejects(Error::StaleHandle, [&] { q.load_reference(); });
    rejects(Error::Unsupported, [&] { alias.store_reference({}); });
    rejects(Error::Unsupported, [&] { p.load_bits(); });
    rejects(Error::Unsupported, [&] { p.slice(4, 4).store_bits(0); });
    rejects(Error::BadArgument, [&] { p.slice(1, 7).load_reference(); });
    check(p.load_reference() == x, "rejected write changed old value");
    const auto y = heap.allocate(nodes);
    p.store_reference(y);
    collect_from_stack(heap, stack, selected);
    check(alias.load_reference() == y && !heap.alive(x), "alias retained stale reference");
    stack.ret(0);
    check(caller.slots[1] == caller.slots[0], "byref position lost on return");
    collect_from_stack(heap, stack, selected);
    rejects(Error::StaleHandle, [&] { p.store_reference(x); });
    check(p.load_reference() == y, "stale store damaged current reference");
    p.clear();
    heap.collect(&root, 1);
    check(!heap.alive(y) && alias.load_reference() == ObjectRef{}, "null slot lost owner");
    stack.discard();
    heap.collect(nullptr, 0);
    check(heap.live_objects() == 0, "abandoned owner leaked");
    rejects(Error::StaleHandle, [&] { p.clear(); });
}

void test_ranges_and_bit_patterns() {
    const auto octet = ManagedLayout::primitive(target, StorageKind::Byte);
    const auto i64 = ManagedLayout::primitive(target, StorageKind::Int64);
    const HeapType bytes{HeapShape::Array, octet};
    const HeapType boxes{HeapShape::Box, i64};
    PreciseHeap heap(65536, 8);
    const auto array = heap.allocate(bytes, 5);
    const auto view = ManagedAccess::elements(heap, array, 1, 3);
    check(view.offset_bytes() == 9 && view.size_bytes() == 3, "wrong element base");
    const auto pair = view.slice(0, 2);
    view.slice(2, 1).store_bits(0xab);
    pair.store_bits(0x1234);
    check(pair.load_bits() == 0x1234 && view.slice(2, 1).load_bits() == 0xab, "partial element");
    rejects(Error::BadArgument, [&] { pair.slice(2, 1); });
    rejects(Error::BadArgument, [&] { view.slice(1, UINT32_MAX); });
    rejects(Error::BadArgument, [&] { ManagedAccess::elements(heap, array, UINT32_MAX, 2); });
    rejects(Error::BadArgument, [&] { ManagedAccess::elements(heap, array, 3, UINT32_MAX); });
    rejects(Error::BadArgument, [&] { ManagedAccess::payload(heap, array); });
    rejects(Error::Unsupported, [&] { view.read_only().slice(1, 1).store_bits(0); });
    const auto empty = ManagedAccess::elements(heap, array, 5, 0);
    empty.clear();
    empty.copy_from(view.slice(3, 0));
    rejects(Error::BadArgument, [&] { empty.load_bits(); });
    rejects(Error::BadArgument, [&] { empty.slice(0, 1); });
    const auto scalar = ManagedAccess::payload(heap, heap.allocate(boxes));
    scalar.store_bits(array.address);
    const auto root = scalar.owner();
    heap.collect(&root, 1);
    check(!heap.alive(array) && scalar.load_bits() == array.address, "integer mistaken for root");
    rejects(Error::BadArgument, [&] { scalar.store_reference({}); });
    PreciseHeap other(1024, 4);
    const auto foreign = ManagedAccess::payload(other, other.allocate(boxes));
    rejects(Error::BadArgument, [&] { scalar.copy_from(foreign); });
    check(scalar.load_bits() == array.address, "cross-heap write changed destination");
    const auto large = heap.allocate(bytes, ManagedAccess::max_batch_bytes + 1);
    const auto span = ManagedAccess::elements(heap, large, 0, ManagedAccess::max_batch_bytes + 1);
    rejects(Error::LimitExceeded, [&] { span.clear(); });
    span.slice(0, 4).store_bits(0x12345678);
    span.slice(1, 4).copy_from(span.slice(0, 4));
    check(span.slice(1, 4).load_bits() == 0x12345678, "overlapping scalar copy");
    span.slice(1, ManagedAccess::max_batch_bytes).clear();
    check(span.slice(0, 4).load_bits() == 0x78, "bounded clear modified prefix");
}

void test_nested_value_moves() {
    const auto i64 = ManagedLayout::primitive(target, StorageKind::Int64);
    const auto ref = ManagedLayout::primitive(target, StorageKind::Reference);
    const auto inner = ManagedLayout::aggregate(target, {&ref, &i64});
    const auto value = ManagedLayout::aggregate(target, {&i64, &inner});
    const HeapType elements{HeapShape::Array, value};
    const HeapType boxes{HeapShape::Box, i64};
    PreciseHeap heap(4096, 16);
    const auto owner = heap.allocate(elements, 6);
    const auto all = ManagedAccess::elements(heap, owner, 0, 6);
    check(all.size_bytes() == 144 && value.reference_offsets().size() == 1 &&
          value.reference_offsets()[0] == 8, "unexpected nested layout");
    ObjectRef children[6]{};
    for (std::uint32_t i = 0; i < 6; ++i) {
        children[i] = heap.allocate(boxes);
        all.slice(24 * i, 8).store_bits(100 + i);
        all.slice(24 * i + 8, 8).store_reference(children[i]);
        all.slice(24 * i + 16, 8).store_bits(200 + i);
    }
    const auto verify = [&](std::uint32_t i, std::uint32_t original) {
        check(all.slice(24 * i, 8).load_bits() == 100 + original &&
              all.slice(24 * i + 8, 8).load_reference() == children[original] &&
              all.slice(24 * i + 16, 8).load_bits() == 200 + original, "mixed value move");
    };
    // Rejection after a valid numeric prefix must not commit that prefix.
    rejects(Error::Unsupported, [&] { all.slice(24, 12).clear(); });
    rejects(Error::Unsupported, [&] { all.slice(24, 24).copy_from(all.slice(16, 24)); });
    rejects(Error::Unsupported, [&] { all.slice(24, 8).copy_from(all.slice(8, 8)); });
    rejects(Error::Unsupported, [&] { all.read_only().slice(24, 24).clear(); });
    verify(1, 1);
    const auto root = all.owner();
    all.slice(48, 72).copy_from(all.read_only().slice(24, 72));
    heap.collect(&root, 1);
    check(!heap.alive(children[4]), "backward copy retained overwritten object");
    verify(0, 0);
    verify(1, 1);
    verify(2, 1);
    verify(3, 2);
    verify(4, 3);
    verify(5, 5);
    all.slice(24, 72).copy_from(all.slice(48, 72));
    heap.collect(&root, 1);
    verify(1, 1);
    verify(2, 2);
    verify(3, 3);
    verify(4, 3);
    // The two ends are plain bytes. Every reference in between is complete.
    all.slice(25, 94).clear();
    heap.collect(&root, 1);
    verify(0, 0);
    verify(5, 5);
    check(heap.live_objects() == 3 && all.slice(24, 8).load_bits() == 101 &&
          all.slice(32, 8).load_reference() == ObjectRef{} &&
          all.slice(40, 8).load_bits() == 0, "mixed clear range or roots");
}

void test_segmented_reference_moves() {
    const auto ref = ManagedLayout::primitive(target, StorageKind::Reference);
    const auto i64 = ManagedLayout::primitive(target, StorageKind::Int64);
    const HeapType refs{HeapShape::Array, ref};
    const HeapType boxes{HeapShape::Box, i64};
    PreciseHeap heap(4096, 32);
    const auto array = heap.allocate(refs, 12);
    const auto all = ManagedAccess::elements(heap, array, 0, 12);
    ObjectRef items[12]{};
    for (std::uint32_t i = 0; i < 12; ++i) {
        items[i] = heap.allocate(boxes);
        all.slice(i * 8, 8).store_reference(items[i]);
    }
    // Moving [1,10) to [2,11) requires high-to-low order across stops as
    // well as inside each batch. The displaced object must become collectible.
    const auto root = all.owner();
    all.slice(6 * 8, 5 * 8).copy_from(all.slice(5 * 8, 5 * 8));
    heap.collect(&root, 1);
    check(!heap.alive(items[10]) && heap.alive(items[5]), "intermediate roots");
    all.slice(2 * 8, 4 * 8).copy_from(all.slice(1 * 8, 4 * 8));
    heap.collect(&root, 1);
    for (std::uint32_t i = 2; i <= 10; ++i) {
        check(all.slice(i * 8, 8).load_reference() == items[i - 1], "segment order");
    }
    for (std::uint32_t length : {4u, 8u, 10u}) {
        const auto area = all.slice(8, length * 8);
        area.clear();
        heap.collect(&root, 1);
        check(area.slice(length * 8 - 8, 8).load_reference() == ObjectRef{}, "uncleared tail");
        check(all.slice(0, 8).load_reference() == items[0] &&
              all.slice(11 * 8, 8).load_reference() == items[11], "clear damaged sentinel");
    }
    check(heap.live_objects() == 3, "cleared references kept objects alive");
}

}  // namespace

int main() {
    try {
        test_interior_owner_and_alias(true);
        test_interior_owner_and_alias(false);
        test_ranges_and_bit_patterns();
        test_nested_value_moves();
        test_segmented_reference_moves();
    } catch (const Failure& fault) {
        std::fprintf(stderr, "unexpected failure %d: %s\n", static_cast<int>(fault.code), fault.reason);
        return 1;
    } catch (const char* message) {
        std::fprintf(stderr, "%s\n", message);
        return 1;
    }
    std::puts("managed_access: heap borrow, ranges, roots and mixed moves passed");
    return 0;
}
