#include "vm/managed_values.h"

#include "types/layout_table.h"

#include <cstdint>
#include <cstdio>

namespace {

using namespace novaclr;
using namespace novaclr::gc;
using namespace novaclr::types;
using namespace novaclr::vm;

constexpr std::uint32_t p = sizeof(std::uintptr_t);
constexpr LayoutTarget target{p, 8};
static_assert(sizeof(Slot) == 8 && (p == 4 || p == 8), "unsupported target");

void check(bool ok, int line) {
    if (!ok) {
        throw line;
    }
}

#define CHECK(expression) check((expression), __LINE__)

void verify_width() {
    const auto reference = ManagedLayout::primitive(target, StorageKind::Reference);
    const auto pair = ManagedLayout::aggregate(target, {&reference, &reference});
    const auto native = ManagedLayout::primitive(target, StorageKind::NativeInt);
    const auto i32 = ManagedLayout::primitive(target, StorageKind::Int32);
    const auto span = ManagedLayout::aggregate(target, {&native, &i32});
    const StackLayout stack_span{span, {0}};
    const HeapType array_type{HeapShape::Array, pair};
    const HeapType box_type{HeapShape::Box, i32};
    CHECK(pair.size_bytes() == 2 * p && pair.reference_offsets()[1] == p);
    CHECK(span.field_offsets()[1] == p);
    PreciseHeap heap(4096, 32);
    CallStack stack(3, 12);
    ManagedValues values(stack, heap);
    stack.enter({1, 0x06000001, 6, 0}, nullptr, 0);
    values.push();
    auto collect = [&] {
        return heap.collect_from([&](auto visit) {
            values.visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
                visit(ObjectRef{address, generation});
            });
        });
    };

    const auto array = heap.allocate(array_type, 2);
    const auto a = heap.allocate(box_type);
    const auto b = heap.allocate(box_type);
    const auto element = values.view(ManagedAccess::elements(heap, array, 1, 1));
    element.slice(0, p).store_reference(a);
    element.slice(p, p).store_reference(b);
    values.load_value(0, pair, element);
    const LayoutTarget other{p == 4 ? 8u : 4u, 8};
    const auto other_ref = ManagedLayout::primitive(other, StorageKind::Reference);
    const auto other_pair = ManagedLayout::aggregate(other, {&other_ref, &other_ref});
    try {
        values.set_value(0, other_pair);
        throw __LINE__;
    } catch (const Failure& failure) {
        CHECK(failure.code == Error::Unsupported);
    }
    values.set_value(1, pair);
    values.borrow(1, 0, 2 * p).copy_from(values.borrow(0, 0, 2 * p));
    values.clear(0);
    element.clear();
    const auto stats = collect();
    CHECK(stats.roots == 2 && stats.objects_marked == 2 && !heap.alive(array));
    CHECK(values.borrow(1, 0, p).load_reference() == a);
    CHECK(values.borrow(1, p, p).load_reference() == b);

    // A full 64-bit scalar can occupy one slot, but on wasm32 the adjacent
    // two references in the value above must still be independently scanned.
    values.set_bits(2, UINT64_C(0x81234567abcdef01));
    const auto next = heap.allocate(array_type, 1);
    const auto dest = values.view(ManagedAccess::elements(heap, next, 0, 1));
    dest.copy_from(values.borrow(1, 0, 2 * p));
    values.set_value(3, stack_span);
    values.borrow(3, p, 4).store_bits(0x12345678u);
    values.borrow(3, 0, p).store_address(dest.advance(p));
    values.load_value(4, stack_span, values.borrow(3, 0, span.size_bytes()));
    values.clear(1);
    values.clear(3);
    CHECK(values.load_bits(2) == UINT64_C(0x81234567abcdef01));
    CHECK(collect().roots == 1 && heap.live_objects() == 3);
    CHECK(values.borrow(4, p, 4).load_bits() == 0x12345678u);
    const auto last = values.borrow(4, 0, p).load_address();
    CHECK(last.load_reference() == b && last.byte_offset(dest) == std::uintptr_t(0) - p);
    last.store_reference({});
    CHECK(collect().objects_freed == 1 && heap.alive(a) && !heap.alive(b));
    values.borrow(4, 0, span.size_bytes()).clear();
    CHECK(collect().objects_freed == 2 && heap.live_objects() == 0);
}

}  // namespace

int main() {
    try {
        verify_width();
    } catch (int line) {
        std::fprintf(stderr, "managed width failure, line %d\n", line);
        return 1;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "managed width failure: %s\n", failure.reason);
        return 1;
    }
    std::printf("managed width passed: reference=%u slot=%u, pair roots and adjacent byref\n",
                static_cast<unsigned>(p), static_cast<unsigned>(sizeof(Slot)));
    return 0;
}
