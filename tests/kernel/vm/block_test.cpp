#include "vm/block_ops.h"

#include "types/layout_table.h"

#include <cstdio>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::vm;
using namespace novaclr::types;
using namespace novaclr::gc;

#define CHECK(condition) do { if (!(condition)) throw __LINE__; } while (false)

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
    static constexpr std::uint32_t p = sizeof(std::uintptr_t);
    const LayoutTarget target{p, 8};
    const ManagedLayout byte = ManagedLayout::primitive(target, StorageKind::Byte);
    const ManagedLayout i32 = ManagedLayout::primitive(target, StorageKind::Int32);
    const ManagedLayout i64 = ManagedLayout::primitive(target, StorageKind::Int64);
    const ManagedLayout ref = ManagedLayout::primitive(target, StorageKind::Reference);
    const ManagedLayout pair = ManagedLayout::explicit_value(target, {&i64, &ref}, {0, 8}, 0, 16);
    const ManagedLayout nested = ManagedLayout::explicit_value(target, {&pair, &pair}, {0, 16}, 0, 32);
    const HeapType box{HeapShape::Box, i32};
    const HeapType array{HeapShape::Array, byte};
    const HeapType objects{HeapShape::Array, nested};
    PreciseHeap heap{1u << 20, 64};
    CallStack stack{4, 32};
    ManagedValues values{stack, heap};

    Fixture() {
        stack.enter({1, 0x06000001, 12, 0}, nullptr, 0);
        values.push();
    }

    CollectionStats collect() {
        std::vector<ObjectRef> roots;
        values.visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
            roots.push_back({address, generation});
        });
        return heap.collect(roots.data(), roots.size());
    }
};

void raw_intervals() {
    Fixture f;
    const auto id = f.heap.allocate(f.array, 48);
    const auto raw = ManagedAccess::elements(f.heap, id, 0, 48);
    const auto data = f.values.view(raw);
    init_block(data, 0x19, 48, 0);
    init_block(data.advance(1), 0x82, 15, 1);
    copy_block(data.advance(17), data.advance(1).read_only(), 15, 1);
    CHECK(data.slice(0, 1).load_bits() == 0x19);
    CHECK(data.slice(16, 1).load_bits() == 0x19);
    CHECK(data.slice(17, 8).load_bits() == UINT64_C(0x8282828282828282));
    CHECK(data.slice(31, 1).load_bits() == 0x82);
    CHECK(data.slice(32, 1).load_bits() == 0x19);
    check_alignment(data.advance(2), 2);
    check_alignment(data.advance(4), 4);
    reject(Error::BadImage, [&] { init_block(data, 0, 1, 3); });
    reject(Error::Unsupported, [&] { init_block(data.advance(1), 0, 2, 2); });
    reject(Error::Unsupported, [&] { copy_block(data, data.advance(1), 1, 0); });
    reject(Error::Unsupported, [&] { copy_block(data, data.advance(2), 1, 4); });
    reject(Error::Unsupported, [&] { copy_block(data, data.advance(8), 9, 0); });
    reject(Error::Unsupported, [&] { copy_block(data.advance(8), data, 9, 0); });
    reject(Error::Unsupported, [&] { copy_block(data, data, 1, 0); });
    reject(Error::Unsupported, [&] { copy_block(data, data.advance(40), 9, 0); });
    reject(Error::Unsupported, [&] { init_block(data.advance(40), 0, 9, 0); });
    reject(Error::Unsupported, [&] { init_block(data.read_only(), 0, 1, 0); });
    reject(Error::Unsupported, [&] { init_block(f.values.view(raw.read_only()), 0, 0, 0); });
    reject(Error::LimitExceeded, [&] { init_block(data, 1, UINT64_C(0x100000001), 1); });
    CHECK(data.slice(0, 1).load_bits() == 0x19 && data.slice(47, 1).load_bits() == 0x19);
    copy_block(data.advance(48), data.advance(48), 0, 0);
    init_block(data.advance(48), 255, 0, 0);
    // A scalar slot and heap payload both round trip by bytes.
    f.values.set_bits(1, 0);
    const auto slot = f.values.local(1, f.i64);
    copy_block(slot, data.advance(17), 8, 1);
    CHECK(slot.load_bits() == UINT64_C(0x8282828282828282));
    copy_block(data.advance(40), slot, 8, 0);
    CHECK(data.slice(40, 8).load_bits() == slot.load_bits());
    CHECK(f.collect().objects_freed == 1);
    reject(Error::StaleHandle, [&] { init_block(data, 0, 0, 1); });
}

void typed_transfer() {
    Fixture f;
    constexpr auto p = Fixture::p;
    auto& values = f.values;
    const auto outer = f.heap.allocate(f.objects, 2);
    const auto child = f.heap.allocate(f.box);
    values.set_address(0, ManagedAccess::elements(f.heap, outer, 0, 2));
    const auto output = values.address(0);
    values.set_value(1, f.nested);
    const auto input = values.local(1, f.nested);
    input.slice(0, 8).store_bits(0x1234);
    input.slice(24, p).store_reference(child);
    output.slice(8, p).store_reference(child);
    reject(Error::Unsupported, [&] { copy_block(output, input, 9, 0); });
    reject(Error::Unsupported, [&] { init_block(output, 0xff, 25, 0); });
    CHECK(output.slice(0, 8).load_bits() == 0 && output.slice(8, p).load_reference() == child);
    // Neither two integer positions nor two reference positions are proof
    // of a different token's projection. Reject before touching the target.
    reject(Error::Unsupported, [&] { copy_object(output, input, f.ref); });
    reject(Error::Unsupported, [&] { copy_object(output.advance(8), input.advance(8), f.i64); });
    reject(Error::Unsupported, [&] { copy_object(output.read_only(), input, f.nested); });
    reject(Error::Unsupported, [&] { copy_object(output.advance(16), output, f.nested); });
    CHECK(output.slice(0, 8).load_bits() == 0 && output.slice(8, p).load_reference() == child);
    copy_object(output, input.read_only(), f.nested);
    copy_object(output.advance(32), output, f.nested);
    copy_object(output, output, f.nested);
    CHECK(output.slice(8, p).load_reference() == ObjectRef{});
    CHECK(output.slice(32, 8).load_bits() == 0x1234);
    CHECK(output.slice(56, p).load_reference() == child);
    values.clear(1);
    CHECK(f.collect().objects_marked == 2);
    output.slice(0, 32).clear();
    CHECK(f.collect().objects_marked == 2);
    output.slice(32, 32).clear();
    CHECK(f.collect().objects_freed == 1 && !f.heap.alive(child));
    const StackLayout stack_only{f.pair, {0}};
    values.set_value(2, stack_only);
    const auto stack = values.local(2, f.pair);
    stack.slice(0, p).store_address(output);
    reject(Error::Unsupported, [&] { init_block(stack, 0, 1, 1); });
    reject(Error::Unsupported, [&] { copy_block(output, stack, 1, 1); });
    reject(Error::Unsupported, [&] { copy_object(output, stack, f.i64); });
    CHECK(stack.slice(0, p).load_address().owner() == outer);
}

void zero_permissions(std::uint32_t words) {
    Fixture f;
    constexpr auto p = Fixture::p;
    constexpr auto words_per_pair = 16u / p;
    const HeapType cells{HeapShape::Array, f.pair};
    const auto count = words / words_per_pair;
    const auto array = f.heap.allocate(cells, count + 2);
    const auto data = f.values.view(ManagedAccess::elements(f.heap, array, 0, count + 2));
    const auto edge = f.heap.allocate(f.box);
    const auto interior = f.heap.allocate(f.box);
    const auto number = f.heap.allocate(f.box);
    for (std::uint32_t i = 0; i < count + 2; ++i) {
        data.slice(16 * i, 8).store_bits(number.address);
        data.slice(16 * i + 8, p).store_reference(!i || i > count ? edge : interior);
    }
    const auto first = data.advance(16);
    reject(Error::Unsupported, [&] { first.read_only().stage_zero_window(f.pair); });
    reject(Error::Unsupported, [&] { first.stage_zero_window(f.i64); });
    reject(Error::Unsupported, [&] { first.advance(8).zero_window(f.pair, 1); });
    reject(Error::Unsupported, [&] { first.zero_window(f.ref, 1); });
    reject(Error::BadArgument, [&] { first.zero_window(f.pair, UINT64_MAX); });
    const auto staged = first.stage_zero_window(f.pair);
    CHECK(staged.staged_zero_window() && !staged.writable_storage());
    reject(Error::Unsupported, [&] { staged.advance(0); });
    reject(Error::Unsupported, [&] { staged.slice(0, p); });
    reject(Error::Unsupported, [&] { staged.materialize_zero_window(1); });
    reject(Error::Unsupported, [&] { staged.materialize_zero_window(UINT64_MAX); });
    const auto window = staged.materialize_zero_window(words);
    CHECK(!window.staged_zero_window() && window.only_zero() && !window.writable_storage());
    CHECK(window.size_bytes() == words * p);
    reject(Error::BadArgument, [&] { window.advance(-static_cast<std::int64_t>(p)); });
    reject(Error::BadArgument, [&] { window.slice(words * p, p); });
    reject(Error::Unsupported, [&] { window.advance(1).slice(0, p).store_zero_word(0); });
    reject(Error::Unsupported, [&] { window.slice(0, p / 2).store_zero_word(0); });
    reject(Error::Unsupported, [&] { window.slice(0, p).store_bits(0); });
    reject(Error::Unsupported, [&] { window.slice(0, p).load_bits(); });
    reject(Error::Unsupported, [&] { window.slice(8, p).load_reference(); });
    reject(Error::Unsupported, [&] { window.slice(8, p).store_reference({}); });
    reject(Error::Unsupported, [&] { window.slice(8, p).store_zero_word(1); });
    reject(Error::Unsupported, [&] { window.slice(0, p).read_only().store_zero_word(0); });
    reject(Error::Unsupported, [&] { window.clear(); });
    reject(Error::Unsupported, [&] { data.slice(0, 16).copy_from(window.slice(0, 16)); });
    reject(Error::Unsupported, [&] { init_block(window, 0, p, 0); });
    CHECK(first.slice(0, 8).load_bits() == number.address);
    CHECK(first.slice(8, p).load_reference() == interior);

    f.values.set_address(0, window);
    f.stack.call({2, 0x06000002, 2, 1}, 0, 1, no_slot);
    f.values.enter(0, 1);
    f.values.clear_at(0, 0);
    reject(Error::Unsupported, [&] { f.values.returned(0, 1); });
    // The only owner is now the callee's restricted byref. A numeric
    // payload equal to an object address must not keep that object alive.
    CHECK(f.collect().objects_freed == 1 && !f.heap.alive(number));
    const auto end = f.values.address(0).advance(words * p);
    for (std::uint32_t i = words; i; --i) {
        end.advance(-static_cast<std::int64_t>(i * p)).slice(0, p).store_zero_word(0);
    }
    // The upstream loop may rewrite the same word in an overlapping tail.
    end.advance(-static_cast<std::int64_t>(p)).slice(0, p).store_zero_word(0);
    CHECK(f.collect().objects_freed == 1 && !f.heap.alive(interior));
    for (std::uint32_t i = 0; i < count + 2; ++i) {
        const bool guard = !i || i > count;
        CHECK(data.slice(i * 16, 8).load_bits() == (guard ? number.address : 0));
        CHECK(data.slice(i * 16 + 8, p).load_reference() == (guard ? edge : ObjectRef{}));
    }
    f.stack.ret(no_slot, f.values, false);
    CHECK(f.collect().objects_freed == 2);
    reject(Error::StaleHandle, [&] { window.slice(0, p).store_zero_word(0); });
}

void empty_byref_zero() {
    Fixture f;
    constexpr auto p = Fixture::p;
    auto& values = f.values;
    const auto pointer = ManagedLayout::primitive(f.target, StorageKind::NativeInt);
    const auto span = ManagedLayout::aggregate(f.target, {&pointer, &f.i32});
    values.set_value(0, StackLayout{span, {0}});
    const auto field = values.borrow(0, 0, p);
    reject(Error::Unsupported, [&] { field.load_address(); });
    reject(Error::Unsupported, [&] { field.slice(0, p / 2).load_address_or_null(); });
    reject(Error::Unsupported, [&] { values.borrow(0, p, p).load_address_or_null(); });
    const auto empty = field.load_address_or_null();
    CHECK(empty.is_null() && !empty.writable_storage());
    const auto staged = empty.stage_zero_window(f.pair);
    CHECK(staged.staged_zero_window() && staged.only_zero() && staged.is_null());
    values.set_address(1, staged);
    CHECK(!values.is_null(1) && values.address(1).is_null());
    reject(Error::Unsupported, [&] { values.address(1).materialize_zero_window(1); });
    reject(Error::Unsupported, [&] { values.address(1).materialize_zero_window(UINT64_MAX); });
    reject(Error::Unsupported, [&] { values.address(1).stage_zero_window(f.pair); });
    const auto exact = values.address(1).materialize_zero_window(0);
    CHECK(exact.only_zero() && !exact.staged_zero_window() && exact.is_null());
    reject(Error::Unsupported, [&] { exact.store_zero_word(0); });
    reject(Error::Unsupported, [&] { exact.check_block_permission(false); });
    reject(Error::Unsupported, [&] { exact.advance(0); });
    values.set_address(1, exact);
    f.stack.call({2, 2, 3, 1}, 1, 2, 2);
    values.enter(1, 1);
    CHECK(values.address(0).is_null() && f.collect().roots == 0);
    reject(Error::Unsupported, [&] { values.returned(0, 2); });
    values.discard();
    f.stack.discard();
}

void byte_windows() {
    Fixture f;
    auto& values = f.values;
    const auto array = f.heap.allocate(f.array, 64);
    const auto data = values.view(ManagedAccess::elements(f.heap, array, 0, 64));
    init_block(data, 0x73, 64, 0);
    reject(Error::Unsupported, [&] { data.stage_byte_window(f.ref); });
    reject(Error::Unsupported, [&] { data.stage_byte_window(f.nested); });
    reject(Error::Unsupported, [&] { data.read_only().stage_byte_window(f.i32); });
    const auto staged = data.advance(4).stage_byte_window(f.i32);
    CHECK(staged.staged_zero_window() && staged.only_zero() && staged.owner() == array);
    reject(Error::Unsupported, [&] { staged.slice(0, 4); });
    reject(Error::Unsupported, [&] { staged.advance(0); });
    reject(Error::Unsupported, [&] { staged.check_block_permission(false); });
    reject(Error::Unsupported, [&] { staged.check_block_permission(true); });
    reject(Error::Unsupported, [&] { staged.read_only().materialize_zero_window(4); });
    reject(Error::Unsupported, [&] { staged.materialize_zero_window(7); });
    reject(Error::Unsupported, [&] { staged.materialize_zero_window(64); });
    reject(Error::Unsupported, [&] { staged.materialize_zero_window(UINT64_MAX); });
    values.set_address(0, staged);
    CHECK(f.collect().roots == 1 && f.heap.alive(array));
    const auto exact = values.address(0).materialize_zero_window(40);
    CHECK(!exact.only_zero() && !exact.staged_zero_window() && exact.owner() == array);
    CHECK(exact.size_bytes() == 40 && !exact.contains_reference());
    reject(Error::BadArgument, [&] { exact.advance(-1); });
    reject(Error::BadArgument, [&] { exact.advance(41); });
    init_block(exact, 0, 40, 4);
    CHECK(data.slice(3, 1).load_bits() == 0x73 && data.slice(44, 1).load_bits() == 0x73);
    CHECK(data.slice(4, 4).load_bits() == 0 && data.slice(40, 4).load_bits() == 0);

    const auto mixed = f.heap.allocate(f.objects, 1);
    const auto view = values.view(ManagedAccess::elements(f.heap, mixed, 0, 1));
    const auto target = f.heap.allocate(f.box);
    constexpr auto p = Fixture::p;
    view.slice(8, p).store_reference(target);
    reject(Error::Unsupported, [&] { view.stage_byte_window(f.i32).materialize_zero_window(12); });
    CHECK(view.slice(8, p).load_reference() == target);
    const auto pointer = ManagedLayout::primitive(f.target, StorageKind::NativeInt);
    const auto span = ManagedLayout::aggregate(f.target, {&pointer, &f.i32});
    values.set_value(1, StackLayout{span, {0}});
    const auto field = values.borrow(1, 0, p);
    reject(Error::Unsupported, [&] { field.stage_byte_window(f.i32).materialize_zero_window(p); });
    const auto empty = values.null_address().stage_byte_window(f.i32);
    reject(Error::Unsupported, [&] { empty.materialize_zero_window(4); });
    const auto zero = empty.materialize_zero_window(0);
    CHECK(zero.is_null() && zero.only_zero() && !zero.staged_zero_window());
    reject(Error::Unsupported, [&] { zero.check_block_permission(true); });
}

void stack_output() {
    Fixture f;
    auto& values = f.values;
    const auto block = values.allocate_local(314, 4096);
    block.check_stack_output(314, 2);
    block.slice(0, 2).store_bits(0x6821);
    block.slice(312, 2).store_bits(0x6587);
    reject(Error::Unsupported, [&] { block.check_stack_output(UINT64_MAX, 2); });
    reject(Error::Unsupported, [&] { block.check_stack_output(312, 2); });
    reject(Error::Unsupported, [&] { block.advance(2).check_stack_output(312, 2); });
    reject(Error::Unsupported, [&] { block.slice(0, 312).check_stack_output(312, 2); });
    reject(Error::Unsupported, [&] { block.read_only().check_stack_output(314, 2); });
    reject(Error::BadImage, [&] { block.check_stack_output(314, 3); });
    const auto odd = values.allocate_local(3, 4096);
    reject(Error::Unsupported, [&] { odd.check_stack_output(3, 2); });
    const auto empty = values.allocate_local(0, 4096);
    reject(Error::Unsupported, [&] { empty.check_stack_output(0, 2); });
    const auto array = f.heap.allocate(f.array, 314);
    const auto bytes = values.view(ManagedAccess::elements(f.heap, array, 0, 314));
    reject(Error::Unsupported, [&] { bytes.check_stack_output(314, 2); });
    reject(Error::Unsupported, [&] { values.local(3, f.i32).check_stack_output(4, 2); });
    values.set_value(4, f.pair);
    reject(Error::Unsupported, [&] { values.local(4, f.pair).check_stack_output(16, 2); });
    values.set_address(0, block);
    f.stack.call({2, 2, 6, 1}, 0, 1, no_slot);
    values.enter(0, 1);
    const auto child = values.allocate_local(100, 4096);
    values.address(0).check_stack_output(314, 2);
    child.check_stack_output(100, 2);
    CHECK(f.collect().roots == 0);
    f.stack.ret(no_slot, values, false);
    reject(Error::StaleHandle, [&] { child.check_stack_output(100, 2); });
    CHECK(block.slice(0, 2).load_bits() == 0x6821 && block.slice(312, 2).load_bits() == 0x6587);
}

void bounded_batch() {
    Fixture f;
    constexpr auto size = ManagedAccess::max_batch_bytes;
    const auto id = f.heap.allocate(f.array, 2 * size + 1);
    const auto bytes = f.values.view(ManagedAccess::elements(f.heap, id, 0, 2 * size + 1));
    init_block(bytes, 0x7d, size, 0);
    reject(Error::LimitExceeded, [&] { copy_block(bytes.advance(size), bytes, size + 1, 0); });
    CHECK(bytes.slice(size, 1).load_bits() == 0);
    copy_block(bytes.advance(size), bytes, size, 0);
    CHECK(bytes.slice(2 * size - 1, 1).load_bits() == 0x7d && bytes.slice(2 * size, 1).load_bits() == 0);
}

}  // namespace

int main() {
    try {
        raw_intervals();
        typed_transfer();
        for (auto pairs : {2u, 4u, 5u}) zero_permissions(pairs * (16u / Fixture::p));
        empty_byref_zero();
        byte_windows();
        stack_output();
        bounded_batch();
    } catch (int line) {
        std::fprintf(stderr, "block check failed at line %d\n", line);
        return 1;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "unexpected block failure %d: %s\n", static_cast<int>(failure.code), failure.reason);
        return 1;
    }
    std::puts("managed block checks passed: ranges, alignment, typed maps, owner roots, rejected writes");
    return 0;
}
