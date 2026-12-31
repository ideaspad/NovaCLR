#include "gc/precise_heap.h"

#include <cstdio>
#include <cstring>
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

constexpr LayoutTarget x64{8, 8};

void check(bool condition, const char* reason) {
    if (!condition) {
        throw reason;
    }
}

template<class Action>
void reject(Error error, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == error) {
            return;
        }
        throw;
    }
    throw "invalid operation accepted";
}

ManagedLayout class_data(const std::vector<const ManagedLayout*>& fields) {
    return ManagedLayout::aggregate(x64, fields, LayoutRule::Auto, 0, StorageKind::ObjectData);
}

void test_interior_owner_and_nested_slots() {
    const auto byte = ManagedLayout::primitive(x64, StorageKind::Byte);
    const auto ref = ManagedLayout::primitive(x64, StorageKind::Reference);
    const auto inner = ManagedLayout::aggregate(x64, {&byte, &ref, &byte});
    const auto outer = ManagedLayout::aggregate(x64, {&byte, &inner});
    const auto leaf = class_data({});
    const HeapType elements{HeapShape::Array, outer};
    const HeapType empty{HeapShape::Object, leaf};
    PreciseHeap heap(1024, 10);
    const auto first = heap.allocate(elements, 2);
    const auto other = heap.allocate(elements, 2);
    const auto a = heap.allocate(empty);
    const auto b = heap.allocate(empty);
    const auto fake = heap.allocate(empty);
    const auto payload = heap.data(first);
    check(payload.size == 56 && heap.length(first) == 2, "array payload or length");
    check(reinterpret_cast<std::uintptr_t>(payload.data) == first.address + 8, "D relative to O");
    check(&heap.type(first) == &elements && &heap.layout(first) == &outer, "type identity");
    // Two 24-byte elements after an 8-byte prefix. Each has a nested reference
    // at +8. Hand-computed D-relative offsets are 16 and 40.
    for (std::uint32_t start = 0; start <= 56; ++start) {
        check(heap.reference_slot(first, start) == (start == 16 || start == 40), "slot offset");
        for (std::uint32_t end = start; end <= 56; ++end) {
            const bool expected = end > start && ((start < 24 && end > 16) || (start < 48 && end > 40));
            check(heap.contains_reference(first, start, end - start) == expected, "reference projection");
        }
    }
    check(heap.read_reference(first, 40) == ObjectRef{}, "fresh array slot");
    heap.write_reference(first, 40, a);
    heap.write_reference(other, 16, b);
    heap.write_bytes(first, 24, &fake.address, 8);
    // The byref's owner is the sole root. The pointed-to reference can change
    // through an alias. The scalar with identical bits must not retain fake.
    const ObjectRef owner = first;
    auto stats = heap.collect(&owner, 1);
    check(stats.roots == 1 && stats.objects_marked == 2 && stats.references_scanned == 2 &&
          stats.objects_freed == 3 && stats.bytes_freed == 104, "first trace counts");
    check(heap.alive(a) && !heap.alive(other) && !heap.alive(b) && !heap.alive(fake), "precise trace");
    check(heap.data(first).data == payload.data && heap.read_reference(owner, 40) == a, "owner moved");
    const auto replacement = heap.allocate(empty);
    heap.write_reference(first, 40, replacement);
    stats = heap.collect(&owner, 1);
    check(!heap.alive(a) && heap.read_reference(owner, 40) == replacement, "stale byref read");
    check(stats.objects_freed == 1 && stats.bytes_freed == 16, "alias replacement");
    stats = heap.collect(nullptr, 0);
    check(stats.objects_freed == 2 && heap.live_bytes() == 0 && heap.live_objects() == 0, "last owner removed");
    reject(Error::StaleHandle, [&] { heap.data(owner); });
}

void test_shapes_and_budgets() {
    const auto ref = ManagedLayout::primitive(x64, StorageKind::Reference);
    const auto foreign = ManagedLayout::primitive({4, 4}, StorageKind::Reference);
    const auto leaf = class_data({});
    const HeapType refs{HeapShape::Array, ref};
    const HeapType empty{HeapShape::Object, leaf};
    const HeapType invalid_target{HeapShape::Array, foreign};
    const HeapType invalid_array{HeapShape::Array, leaf};
    const HeapType finalizable{HeapShape::Object, leaf, true};
    const HeapType invalid_box{HeapShape::Box, ref};
    PreciseHeap heap(80, 2);
    reject(Error::Unsupported, [&] { heap.allocate(invalid_target); });
    reject(Error::Unsupported, [&] { heap.allocate(invalid_array); });
    reject(Error::Unsupported, [&] { heap.allocate(invalid_box); });
    reject(Error::Unsupported, [&] { heap.allocate(finalizable); });
    reject(Error::BadArgument, [&] { heap.allocate(empty, 1); });
    reject(Error::BadArgument, [&] { heap.allocate(refs, UINT32_MAX); });
    reject(Error::LimitExceeded, [&] { heap.allocate(refs, INT32_MAX); });
    reject(Error::LimitExceeded, [&] { heap.allocate(refs, 8); });
    check(heap.live_bytes() == 0 && heap.live_objects() == 0, "failed allocation charged");
    const auto array = heap.allocate(refs, 4);
    check(heap.live_bytes() == 56 && heap.data(array).size == 40, "array footprint");
    std::uint64_t length_word = 0;
    std::memcpy(&length_word, heap.data(array).data, 8);
    check(length_word == 4, "length word and padding");
    const auto zero = heap.allocate(refs, 0);
    check(heap.live_bytes() == 80 && heap.data(zero).size == 8, "zero length array");
    heap.write_bytes(zero, 8, nullptr, 0);
    reject(Error::BadArgument, [&] { heap.read_reference(zero, 8); });
    reject(Error::LimitExceeded, [&] { heap.allocate(empty); });
    const ObjectRef roots[]{array, {}, zero, array};
    const auto stats = heap.collect(roots, 4);
    check(stats.roots == 3 && stats.objects_marked == 2 && stats.references_scanned == 4, "root aliases");
    heap.collect(nullptr, 0);
    const auto a = heap.allocate(empty);
    const auto b = heap.allocate(empty);
    check(a != b && heap.live_bytes() == 32, "distinct empty objects");
    reject(Error::LimitExceeded, [&] { heap.allocate(empty); });
    check(heap.live_objects() == 2 && !heap.alive(zero), "object cap or stale handle");
}

void test_equal_width_arrays() {
    const auto ref = ManagedLayout::primitive(x64, StorageKind::Reference);
    const auto scalar = ManagedLayout::primitive(x64, StorageKind::Int64);
    const auto nested = ManagedLayout::inline_array(ref, 2);
    const auto numeric = ManagedLayout::inline_array(scalar, 2);
    const HeapType refs{HeapShape::Array, nested};
    const HeapType bits{HeapShape::Array, numeric};
    PreciseHeap heap(512, 8);
    const auto first = heap.allocate(refs, 2);
    const auto second = heap.allocate(bits, 2);
    const auto target = heap.allocate(bits, 0);
    heap.write_reference(first, 32, target);
    heap.write_bytes(second, 32, &target.address, 8);
    check(std::memcmp(heap.data(first).data, heap.data(second).data, 40) == 0, "array payload differs");
    reject(Error::BadArgument, [&] { heap.read_reference(second, 32); });
    const ObjectRef roots[]{first, second};
    const auto stats = heap.collect(roots, 2);
    check(stats.references_scanned == 4 && heap.alive(target), "inline reference slots");
    const auto remaining = heap.collect(&second, 1);
    check(remaining.references_scanned == 0 && remaining.objects_freed == 2 && !heap.alive(target),
          "integer array retained an object");
}

void test_checked_stores_and_aborted_trace() {
    const auto ref = ManagedLayout::primitive(x64, StorageKind::Reference);
    const auto scalar = ManagedLayout::primitive(x64, StorageKind::Int64);
    const auto mixed = ManagedLayout::aggregate(x64, {&scalar, &ref});
    const HeapType box{HeapShape::Box, mixed};
    const HeapType refs{HeapShape::Array, ref};
    PreciseHeap heap(512, 8);
    PreciseHeap other(512, 8);
    const auto a = heap.allocate(box);
    const auto b = heap.allocate(refs, 1);
    const auto foreign = other.allocate(box);
    const ObjectRef stale{b.address, a.generation};
    check(!heap.alive(stale) && !heap.alive(foreign), "owner generation or heap");
    heap.write_reference(a, 0, b);
    heap.write_reference(b, 8, a);
    check(heap.checked_ref(0) == ObjectRef{} && heap.checked_ref(b.address) == b, "verified slots");
    reject(Error::InternalError, [&] { heap.checked_ref(b.address + 1); });
    reject(Error::StaleHandle, [&] { heap.write_reference(a, 0, stale); });
    reject(Error::StaleHandle, [&] { heap.write_reference(a, 0, foreign); });
    reject(Error::BadArgument, [&] { heap.write_reference(a, 8, b); });
    reject(Error::BadArgument, [&] { heap.write_reference(a, 1, b); });
    reject(Error::BadArgument, [&] { heap.write_bytes(a, 7, &a.address, 2); });
    reject(Error::BadArgument, [&] { heap.write_bytes(a, 8, nullptr, 1); });
    reject(Error::BadArgument, [&] { heap.write_bytes(a, 8, &a.address, UINT32_MAX); });
    reject(Error::BadArgument, [&] { heap.write_bytes(b, 0, &a.address, 1); });
    reject(Error::BadArgument, [&] { heap.contains_reference(a, UINT32_MAX, 1); });
    check(heap.read_reference(a, 0) == b && heap.length(b) == 1 && heap.data(b).data[0] == 1, "failed store");
    const ObjectRef broken[]{a, stale};
    reject(Error::BadArgument, [&] { heap.collect(nullptr, 1); });
    reject(Error::InternalError, [&] { heap.collect(broken, 2); });
    check(heap.live_objects() == 2, "partial trace swept an object");
    const auto stats = heap.collect(&a, 1);
    check(stats.objects_marked == 2 && stats.references_scanned == 2, "cycle after rejected trace");
    heap.write_reference(a, 0, {});
    check(heap.collect(&a, 1).objects_freed == 1 && !heap.alive(b), "cleared reference retained target");
}

void test_long_cycle() {
    const auto ref = ManagedLayout::primitive(x64, StorageKind::Reference);
    const auto link = class_data({&ref});
    const HeapType node{HeapShape::Object, link};
    constexpr std::uint32_t count = 32768;
    PreciseHeap heap(count * 24, count);
    const auto first = heap.allocate(node);
    auto last = first;
    for (std::uint32_t i = 1; i < count; ++i) {
        const auto next = heap.allocate(node);
        heap.write_reference(last, 0, next);
        last = next;
    }
    heap.write_reference(last, 0, first);
    const auto retained = heap.collect(&first, 1);
    check(retained.objects_marked == count && retained.references_scanned == count, "iterative trace");
    const auto released = heap.collect(nullptr, 0);
    check(released.objects_freed == count && heap.live_bytes() == 0, "unreachable cycle");
}

void test_finish_zero_string() {
    const auto length = ManagedLayout::primitive(x64, StorageKind::Int32);
    const auto unit = ManagedLayout::primitive(x64, StorageKind::Int16);
    const auto data = ManagedLayout::aggregate(x64, {&length, &unit}, LayoutRule::Sequential, 2,
                                               StorageKind::ObjectData);
    const HeapType string_type{HeapShape::String, data};
    const auto ref = ManagedLayout::primitive(x64, StorageKind::Reference);
    const HeapType array{HeapShape::Array, ref};
    PreciseHeap heap(4096, 16);
    PreciseHeap other(4096, 16);

    const auto unclaimed = heap.begin_string(string_type, 3);
    reject(Error::Unsupported, [&] { heap.finish_zero_string(unclaimed); });
    reject(Error::StaleHandle, [&] { other.finish_zero_string(unclaimed); });
    reject(Error::StaleHandle, [&] { heap.finish_zero_string({}); });
    reject(Error::InternalError, [&] {
        heap.collect_from([&](auto visit) {
            visit(unclaimed);
            heap.finish_zero_string(unclaimed);
        });
    });
    check(heap.building_string(unclaimed), "failed finish_zero_string mutated state");

    // Partial write (even of zero bytes) must be rejected by finish_zero_string.
    const auto partial = heap.begin_string(string_type, 2);
    heap.begin_string_write(partial);
    const std::uint8_t zeros[4]{};
    heap.write_string_bytes(partial, 4, zeros, 1);
    reject(Error::Unsupported, [&] { heap.finish_zero_string(partial); });
    check(heap.building_string(partial), "partial zero write accepted");
    // Full write must use finish_string, never finish_zero_string.
    heap.write_string_bytes(partial, 5, zeros + 1, 3);
    reject(Error::Unsupported, [&] { heap.finish_zero_string(partial); });
    heap.finish_string(partial);
    check(!heap.building_string(partial), "finish_string after full write");
    reject(Error::Unsupported, [&] { heap.finish_zero_string(partial); });

    // Claimed string with 0 bytes written succeeds via finish_zero_string and is immutable.
    const auto untouched = heap.begin_string(string_type, 4);
    const auto holder = heap.allocate(array, 1);
    heap.begin_string_write(untouched);
    reject(Error::Unsupported, [&] { heap.finish_string(untouched); });
    reject(Error::Unsupported, [&] { heap.write_reference(holder, 8, untouched); });
    heap.finish_zero_string(untouched);
    check(!heap.building_string(untouched) && heap.string_length(untouched) == 4, "zero string frozen");
    const auto bytes = heap.data(untouched);
    check(bytes.size == 14, "zero string payload size");
    for (std::uint32_t i = 4; i < bytes.size; ++i) {
        check(bytes.data[i] == 0, "zero string byte nonzero");
    }
    reject(Error::Unsupported, [&] { heap.finish_zero_string(untouched); });
    reject(Error::Unsupported, [&] { heap.write_string_bytes(untouched, 4, zeros, 2); });
    heap.write_reference(holder, 8, untouched);
    check(heap.collect(&holder, 1).objects_marked == 2 && heap.alive(untouched), "zero string rooted");
    check(heap.collect(nullptr, 0).objects_freed == 2 && heap.live_objects() == 0, "zero string freed");
}

}  // namespace

int main() {
    try {
        test_interior_owner_and_nested_slots();
        test_shapes_and_budgets();
        test_equal_width_arrays();
        test_checked_stores_and_aborted_trace();
        test_long_cycle();
        test_finish_zero_string();
        std::puts("Precise heap component OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Unexpected heap failure: %s\n", failure.reason);
    } catch (const char* reason) {
        std::fprintf(stderr, "Heap test failed: %s\n", reason);
    }
    return 1;
}
