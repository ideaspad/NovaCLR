#include "vm/managed_values.h"

#include "base/kernel.h"
#include "types/layout_table.h"

#include <cstdio>

namespace {
using namespace novaclr;
using namespace novaclr::vm;

void check(bool ok, int line) {
    if (!ok) {
        throw line;
    }
}

#define CHECK(test) check((test), __LINE__)

template<class Action>
void reject(Error code, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code != code) {
            throw;
        }
        return;
    }
    throw __LINE__;
}

void test() {
    using namespace novaclr::types;
    const LayoutTarget native{sizeof(std::uintptr_t), 8};
    const auto number = ManagedLayout::primitive(native, StorageKind::Int32);
    const auto pointer = ManagedLayout::primitive(native, StorageKind::NativeInt);
    const StackLayout span{ManagedLayout::aggregate(native, {&pointer, &number}), {0}};
    const gc::HeapType box{gc::HeapShape::Box, number};
    gc::PreciseHeap heap(4096, 8);
    CallStack stack(4, 16);
    ManagedValues values(stack, heap);
    auto& parent = stack.enter({1, 1, 4, 0}, nullptr, 0);
    values.push();
    const auto empty = values.allocate_local(0, 0);
    values.set_address(0, empty);
    CHECK(!parent.slots[0] && !empty.size_bytes() && !values.local_bytes());
    empty.clear();
    reject(Error::BadArgument, [&] { empty.advance(1); });

    const auto area = values.allocate_local(512, 1024);
    values.set_address(1, area);
    CHECK(area.size_bytes() == 512 && !area.contains_reference());
    for (std::uint32_t pos = 0; pos != 512; pos += 8) {
        CHECK(area.slice(pos, 8).load_bits() == 0);
    }
    area.slice(510, 2).store_bits(0x4e2d);
    for (unsigned i = 0; i < 64; ++i) {
        values.allocate_local(4, 1024);
    }
    CHECK(values.local_bytes() == 768 && values.address(1).slice(510, 2).load_bits() == 0x4e2d);
    reject(Error::BadArgument, [&] { area.slice(511, 2); });
    reject(Error::Unsupported, [&] { area.read_only().slice(0, 4).store_bits(1); });
    reject(Error::LimitExceeded, [&] { values.allocate_local(UINT64_MAX, 1024); });
    CHECK(values.local_bytes() == 768);

    // An address-looking integer does not change the no-reference map.
    const auto object = heap.allocate(box);
    area.slice(0, sizeof(std::uintptr_t)).store_bits(object.address);
    reject(Error::Unsupported, [&] { area.slice(0, sizeof(std::uintptr_t)).store_reference(object); });
    unsigned roots = 0;
    values.visit_roots([&](std::uintptr_t, std::uint64_t) { ++roots; });
    CHECK(!roots && heap.collect(nullptr, 0).objects_freed == 1);
    parent.pc = 4;
    parent.il_offset = 17;
    stack.call({2, 2, 4, 1}, 1, 8, 2);
    values.enter(1, 1);
    CHECK(values.address(0).slice(510, 2).load_bits() == 0x4e2d);
    reject(Error::LimitExceeded, [&] { values.allocate_local(257, 1024); });
    const auto child = values.allocate_local(256, 1024);
    values.set_address(1, child);
    CHECK(values.local_bytes() == 1024);
    reject(Error::Unsupported, [&] { stack.ret(1, values, false); });
    values.set_value(2, span);
    values.local(2, span.layout).slice(0, sizeof(std::uintptr_t)).store_address(child);
    reject(Error::Unsupported, [&] { stack.ret(2, values, true); });
    CHECK(stack.depth() == 2 && parent.pc == 4 && parent.il_offset == 17 && values.local_bytes() == 1024);
    // An ancestor's own borrow can be returned to the supplying frame.
    stack.ret(0, values, false);
    CHECK(parent.pc == 8 && values.local_bytes() == 768);
    CHECK(values.address(2).are_same(area));
    reject(Error::StaleHandle, [&] { child.slice(0, 1); });
    stack.call({3, 3, 1, 0}, 0, 12, no_slot);
    values.enter(0, 0);
    const auto second = values.allocate_local(256, 1024);
    CHECK(second.slice(0, 8).load_bits() == 0);
    reject(Error::StaleHandle, [&] { child.slice(0, 1); });
    // Exceptional unwind discards the payload without committing the PC.
    values.discard();
    stack.discard();
    CHECK(parent.pc == 8 && values.local_bytes() == 768);
    reject(Error::StaleHandle, [&] { second.clear(); });
    // A filter shares ordinary locals only. The private storage stays on
    // its defining frame while the suspended caller and filter alias it.
    stack.call({1, 1, 4, 0}, 0, 0, no_slot);
    values.filter(0, 3);
    values.address(1).slice(510, 2).store_bits(0x6587);
    CHECK(area.slice(510, 2).load_bits() == 0x6587);
    values.finish_filter(0, 3);
    stack.discard();
    CHECK(parent.pc == 8 && values.local_bytes() == 768);
    CHECK(values.address(2).slice(510, 2).load_bits() == 0x6587);
    values.discard();
    stack.discard();
    CHECK(values.local_bytes() == 0);
    reject(Error::StaleHandle, [&] { area.slice(0, 1); });

    // Even empty requests cannot consume unbounded descriptor storage.
    stack.enter({4, 4, 1, 0}, nullptr, 0);
    ManagedValues tiny(stack, heap, 4096);
    tiny.push();
    reject(Error::LimitExceeded, [&] {
        for (unsigned i = 0; i < 4096; ++i) {
            tiny.allocate_local(0, 4096);
        }
    });
    tiny.discard();
    stack.discard();
}

}  // namespace

int main() {
    try {
        test();
    } catch (int line) {
        std::fprintf(stderr, "local allocation test failed at line %d\n", line);
        return 1;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "unexpected local storage failure %s\n", failure.reason);
        return 1;
    }
    std::puts("Frame local allocation OK");
}
