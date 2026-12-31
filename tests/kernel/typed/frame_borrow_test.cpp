#include "base/kernel.h"
#include "types/layout_table.h"
#include "vm/managed_values.h"

#include <cstdio>
#include <stdexcept>

namespace {
using namespace novaclr;
using namespace novaclr::vm;
using types::ManagedLayout;
using types::StorageKind;
using types::StackLayout;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class Action>
void reject(Error expected, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code != expected) throw;
        return;
    }
    throw std::runtime_error("Expected a rejected borrow");
}

void run() {
    const types::LayoutTarget target{sizeof(std::uintptr_t), 8};
    const auto width = target.pointer_bytes;
    const auto native = ManagedLayout::primitive(target, StorageKind::NativeInt);
    const auto integer = ManagedLayout::primitive(target, StorageKind::Int32);
    const auto pair = ManagedLayout::aggregate(target, {&native, &native});
    const auto scalar = ManagedLayout::aggregate(target, {&native});
    const auto cursor = ManagedLayout::aggregate(target, {&native, &integer});
    const StackLayout typed{pair, {0}}, handle{scalar, {}}, iterator{cursor, {}};
    const ManagedValues::IteratorFields offsets{0, width};
    const gc::HeapType array{gc::HeapShape::Array, integer};
    gc::PreciseHeap heap(4096, 32);
    CallStack stack(8, 96);
    ManagedValues values(stack, heap);
    stack.enter({1, 1, 12, 0}, nullptr, 0);
    values.push();
    const auto object = heap.allocate(array, 1);
    const auto source = values.view(ManagedAccess::elements(heap, object, 0, 1));
    values.set_value(0, typed);
    const auto output = values.local(0, pair);
    values.write_typed(output, source, 1);
    values.copy(1, 0);
    values.clear(0);
    const auto collect = [&] {
        return heap.collect_from([&](const auto& visit) {
            values.visit_roots([&](auto address, auto generation) { visit(gc::ObjectRef{address, generation}); });
        });
    };
    check(collect().objects_marked == 1 && heap.alive(object), "Typed reference lost its only owner");
    values.typed_address(1, typed).store_bits(17);
    check(source.load_bits() == 17, "Typed reference lost writeback");
    const auto copy = values.local(1, pair);
    reject(Error::Unsupported, [&] { values.write_typed(copy, source.read_only(), 1); });
    copy.slice(width, width).store_bits(2);
    reject(Error::Unsupported, [&] { (void)values.typed_type(1, typed); });
    values.clear(1);
    check(!collect().objects_marked && !heap.alive(object), "Released reference retained the object");
    reject(Error::StaleHandle, [&] { (void)source.load_bits(); });

    // Two live executions can have identical frame indexes and epochs.
    // Neither an address nor a typed-reference output may cross the boundary.
    gc::PreciseHeap other_heap(4096, 32);
    CallStack other_stack(2, 12);
    ManagedValues other(other_stack, other_heap);
    other_stack.enter({1, 1, 12, 0}, nullptr, 0);
    other.push();
    values.set_value(1, typed);
    other.set_value(1, typed);
    reject(Error::Unsupported, [&] { values.write_typed(values.local(1, pair), other.local(0, integer), 1); });
    reject(Error::Unsupported, [&] { values.write_typed(other.local(1, pair), values.local(0, integer), 1); });
    reject(Error::Unsupported, [&] { values.argument_list(2, handle); });

    values.set_bits(2, 31);
    values.set_bits(3, 12);
    stack.call({2, 2, 12, 0}, 2, 1, 2);
    values.enter(2, 0);
    values.capture_arguments(2, 2);
    values.argument_list(1, handle);
    const auto cookie = values.local(1, scalar).load_bits();
    values.set_value(2, iterator);
    const auto left = values.local(2, cursor);
    values.set_address(0, left);
    stack.call({3, 3, 4, 2}, 0, 1, no_slot);
    values.enter(0, 2);
    reject(Error::Unsupported, [&] { values.iterator_init(values.address(0), offsets, cookie + 1); });
    values.iterator_init(values.address(0), offsets, cookie);
    stack.ret(no_slot, values, false);
    values.copy(3, 2);
    const auto right = values.local(3, cursor);
    check(values.iterator_next(left, offsets, false).load_bits() == 31, "Peek advanced cursor");
    stack.call({4, 4, 4, 1}, 0, 1, 4);
    values.enter(0, 1);
    const auto first = values.iterator_next(values.address(0), offsets, true);
    reject(Error::Unsupported, [&] { first.check_stack_output(4, 2); });
    values.set_value(1, typed);
    values.write_typed(values.local(1, pair), first, 1);
    stack.ret(1, values, false);
    values.typed_address(4, typed).store_bits(19);
    check(values.iterator_next(right, offsets, true).load_bits() == 19, "Copied iterator lost alias");
    check(values.iterator_next(left, offsets, true).load_bits() == 12, "Wrong optional argument");
    reject(Error::Unsupported, [&] { (void)values.iterator_next(left, offsets, true); });
    reject(Error::Unsupported, [&] { values.returned(4, 2); });
    reject(Error::Unsupported, [&] { values.returned(1, 2); });
    values.discard();
    stack.discard();
    stack.call({2, 2, 12, 0}, 2, 1, 2);
    values.enter(2, 0);
    values.capture_arguments(2, 0);
    values.argument_list(1, handle);
    check(values.local(1, scalar).load_bits() != cookie, "Reused activation epoch");
    reject(Error::StaleHandle, [&] { (void)first.load_bits(); });
    reject(Error::StaleHandle, [&] { (void)values.iterator_next(left, offsets, false); });
    values.discard();
    stack.discard();
    check(!values.local_bytes(), "Discard retained optional argument storage");
}
}  // namespace

int main() {
    try {
        run();
        std::puts("Typed reference roots, identity, frame lifetime and iterator copies verified");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Failure %d %s\n", static_cast<int>(failure.code), failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
