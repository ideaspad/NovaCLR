#include "vm/managed_move.h"

#include "vm/managed_values.h"

#include <cstdio>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::gc;
using namespace novaclr::types;
using namespace novaclr::vm;
using Count = std::uint32_t;

void check(bool ok, int line) {
    if (!ok) {
        throw line;
    }
}

template<class Action>
void reject(Error expected, Action action, int line) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code != expected) {
            throw;
        }
        return;
    }
    throw line;
}

struct Fixture {
    const LayoutTarget target{8, 8};
    const ManagedLayout byte = ManagedLayout::primitive(target, StorageKind::Byte);
    const ManagedLayout word = ManagedLayout::primitive(target, StorageKind::Int64);
    const ManagedLayout ref = ManagedLayout::primitive(target, StorageKind::Reference);
    const ManagedLayout pair = ManagedLayout::aggregate(target, {&ref, &ref});
    const ManagedLayout mixed = ManagedLayout::aggregate(target, {&ref, &word});
    const HeapType box{HeapShape::Box, word};
    const HeapType bytes{HeapShape::Array, byte};
    const HeapType pairs{HeapShape::Array, pair};
    const HeapType records{HeapShape::Array, mixed};
    PreciseHeap heap{256 * 1024, 64};
    CallStack frames{2, 8};
    ManagedValues values{frames, heap};

    Fixture() {
        frames.enter({1, 0x06000001, 8, 0}, nullptr, 0);
        values.push();
    }

    ManagedAddress array(const HeapType& type, Count length) {
        const auto object = heap.allocate(type, length);
        return values.view(ManagedAccess::elements(heap, object, 0, length));
    }

    CollectionStats collect() {
        std::vector<ObjectRef> roots;
        values.visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
            roots.push_back({address, generation});
        });
        return heap.collect(roots.data(), roots.size());
    }
};

void test_raw_overlap(bool backward) {
    Fixture f;
    constexpr Count offset = 17;
    constexpr Count count = 2 * ManagedAccess::max_batch_bytes + 31;
    const auto data = f.array(f.bytes, count + offset);
    for (Count i = 0; i < data.size_bytes(); ++i) {
        data.slice(i, 1).store_bits(i % 251);
    }
    const auto dst = backward ? offset : 0;
    const auto src = backward ? 0 : offset;
    buffer_move(data.advance(dst), data.advance(src).read_only(), count, false);
    for (Count i = 0; i < data.size_bytes(); ++i) {
        const auto origin = (i >= dst && i - dst < count) ? src + i - dst : i;
        check(data.slice(i, 1).load_bits() == origin % 251, __LINE__);
    }
    const auto before = data.slice(0, 8).load_bits();
    reject(Error::BadArgument, [&] { buffer_move(data.slice(0, count - 1), data, count, false); }, __LINE__);
    reject(Error::BadArgument, [&] { buffer_move(data, data, UINT64_MAX, false); }, __LINE__);
    reject(Error::Unsupported, [&] { buffer_move(data.read_only(), data, count, false); }, __LINE__);
    check(data.slice(0, 8).load_bits() == before, __LINE__);
    const auto empty = f.array(f.bytes, 0);
    buffer_move(empty, data, 0, false);
    buffer_move(data, empty, 0, true);
    reject(Error::BadArgument, [&] { buffer_move(data, empty, 1, false); }, __LINE__);
}

void test_raw_clear() {
    Fixture f;
    constexpr Count batch = ManagedAccess::max_batch_bytes;
    constexpr Count count = 2 * batch + 3;
    const auto data = f.array(f.bytes, count + 2);
    for (Count i = 0; i < count + 2; ++i) data.slice(i, 1).store_bits(0x5a);
    const auto start = data.advance(1);
    reject(Error::BadArgument, [&] { buffer_clear(start, UINT64_MAX); }, __LINE__);
    reject(Error::BadArgument, [&] { buffer_clear(start, count + 2); }, __LINE__);
    reject(Error::Unsupported, [&] { buffer_clear(start.read_only(), count); }, __LINE__);
    reject(Error::Unsupported, [&] { buffer_clear(start.read_only(), 0); }, __LINE__);
    check(start.slice(0, 1).load_bits() == 0x5a, __LINE__);
    buffer_clear(start, count);
    for (Count i = 0; i < count + 2; ++i) {
        const auto expected = (i == 0 || i == count + 1) ? 0x5au : 0u;
        check(data.slice(i, 1).load_bits() == expected, __LINE__);
    }
    buffer_clear(data.advance(count + 2), 0);

    // The first batch contains only numbers. A partial reference in a later
    // batch must reject the entire service before it changes the first word.
    const auto record = ManagedLayout::explicit_value(f.target, {&f.word, &f.ref},
                                                      {0, batch}, 0, batch + 8);
    const HeapType records{HeapShape::Array, record};
    const auto value = f.array(records, 1);
    const auto child = f.heap.allocate(f.box);
    value.slice(0, 8).store_bits(0xdeadbeef);
    value.slice(batch, 8).store_reference(child);
    reject(Error::Unsupported, [&] { buffer_clear(value, batch + 1); }, __LINE__);
    reject(Error::Unsupported, [&] { buffer_clear(value, batch + 8); }, __LINE__);
    check(value.slice(0, 8).load_bits() == 0xdeadbeef, __LINE__);
    buffer_clear(value, batch);
    check(!value.slice(0, 8).load_bits() && value.slice(batch, 8).load_reference() == child, __LINE__);
    const auto local = f.values.allocate_local(count, count);
    local.slice(count - 1, 1).store_bits(0xff);
    buffer_clear(local, count);
    check(!local.slice(count - 1, 1).load_bits(), __LINE__);
}

void test_reference_batch() {
    Fixture f;
    const auto data = f.array(f.pairs, 2);
    const auto a = f.heap.allocate(f.box);
    const auto b = f.heap.allocate(f.box);
    const auto c = f.heap.allocate(f.box);
    data.slice(0, 8).store_reference(a);
    data.slice(8, 8).store_reference(b);
    data.slice(16, 8).store_reference(c);
    buffer_move(data.advance(8), data, 24, true);
    check(data.slice(8, 8).load_reference() == a && data.slice(16, 8).load_reference() == b &&
          data.slice(24, 8).load_reference() == c, __LINE__);
    data.slice(0, 8).store_reference({});
    buffer_move(data, data.advance(8), 24, true);
    check(data.slice(0, 8).load_reference() == a && data.slice(8, 8).load_reference() == b &&
          data.slice(16, 8).load_reference() == c, __LINE__);

    const auto mixed = f.array(f.records, 1);
    mixed.slice(0, 8).store_reference(c);
    mixed.slice(8, 8).store_bits(0x1234);
    reject(Error::Unsupported, [&] { buffer_move(mixed, data, 16, true); }, __LINE__);
    reject(Error::Unsupported, [&] { buffer_move(data, mixed, 16, true); }, __LINE__);
    reject(Error::Unsupported, [&] { buffer_move(mixed, data, 8, false); }, __LINE__);
    reject(Error::Unsupported, [&] { buffer_move(data, data.advance(8), 9, true); }, __LINE__);
    reject(Error::BadArgument, [&] { buffer_move(mixed, data, 17, true); }, __LINE__);
    check(data.slice(0, 8).load_reference() == a && mixed.slice(0, 8).load_reference() == c &&
          mixed.slice(8, 8).load_bits() == 0x1234, __LINE__);
    const auto other = f.array(f.records, 1);
    buffer_move(other, mixed, 16, true);
    check(other.slice(0, 8).load_reference() == c && other.slice(8, 8).load_bits() == 0x1234, __LINE__);
    // Authorization is for the exact slice, not every byte after that slot.
    mixed.slice(8, 8).store_bits(0x5678);
    buffer_move(other.advance(8), mixed.advance(8), 8, false);
    check(other.slice(0, 8).load_reference() == c && other.slice(8, 8).load_bits() == 0x5678, __LINE__);
}

void test_clone_extent() {
    Fixture f;
    constexpr Count batch = ManagedAccess::max_batch_bytes;
    constexpr Count length = 1024;
    const auto a = f.heap.allocate(f.pairs, length);
    const auto b = f.heap.allocate(f.pairs, length);
    const auto wrong = f.heap.allocate(f.records, length);
    const auto short_array = f.heap.allocate(f.pairs, length - 1);
    reject(Error::Unsupported, [&] { ManagedAccess::clone_array(f.heap, a, a, true); }, __LINE__);
    reject(Error::Unsupported, [&] { ManagedAccess::clone_array(f.heap, a, wrong, true); }, __LINE__);
    reject(Error::Unsupported, [&] { ManagedAccess::clone_array(f.heap, a, short_array, true); }, __LINE__);
    const auto before = f.heap.allocate(f.box);
    const auto tail = f.heap.allocate(f.box);
    const auto elements = ManagedAccess::elements(f.heap, a, 0, length);
    for (Count i = 0; i < 2047; ++i) elements.slice(i * 8, 8).store_reference(before);
    elements.slice(2047 * 8, 8).store_reference(tail);
    f.values.set_address(0, ManagedAccess::clone_array(f.heap, a, b, true));
    f.values.set_address(1, ManagedAccess::clone_array(f.heap, a, b, false));
    const auto input = f.values.address(0);
    const auto output = f.values.address(1);
    check(input.size_bytes() == batch + 8 && output.size_bytes() == batch + 8, __LINE__);
    reject(Error::Unsupported, [&] { input.slice(0, 8).store_bits(length); }, __LINE__);
    reject(Error::Unsupported, [&] { output.slice(0, 8).store_bits(length + 1); }, __LINE__);
    reject(Error::Unsupported, [&] { output.slice(7, 1).store_bits(1); }, __LINE__);
    reject(Error::Unsupported, [&] { output.slice(0, 8).clear(); }, __LINE__);
    reject(Error::Unsupported, [&] { buffer_move(output, input, batch - 1, true); }, __LINE__);
    check(output.slice(8, 8).load_reference() == ObjectRef{} && f.heap.length(b) == length, __LINE__);
    buffer_move(output, input, batch, true);
    for (Count i = 0; i < 2047; ++i) check(output.slice(8 + i * 8, 8).load_reference() == before, __LINE__);
    check(output.slice(batch, 8).load_reference() == ObjectRef{}, __LINE__);
    check(f.collect().objects_freed == 2 && f.heap.alive(tail), __LINE__);
    buffer_move(output.advance(batch), input.advance(batch), 8, true);
    f.values.clear(0);
    check(f.collect().objects_freed == 1 && !f.heap.alive(a), __LINE__);
    check(output.slice(batch, 8).load_reference() == tail && f.heap.alive(tail), __LINE__);
    f.values.clear(1);
    check(f.collect().objects_freed == 3 && !f.heap.live_objects(), __LINE__);
}

void test_clone_scalars() {
    Fixture f;
    const auto a = f.heap.allocate(f.bytes, 5);
    const auto b = f.heap.allocate(f.bytes, 5);
    ManagedAccess::elements(f.heap, a, 0, 5).slice(0, 4).store_bits(0xdeadbeef);
    const auto src = ManagedAccess::clone_array(f.heap, a, b, true);
    const auto dst = ManagedAccess::clone_array(f.heap, a, b, false);
    const auto bits = src.slice(4, 8).load_bits();
    reject(Error::Unsupported, [&] { dst.slice(4, 8).store_bits(bits ^ 1); }, __LINE__);
    check(dst.slice(8, 4).load_bits() == 0, __LINE__);
    dst.slice(4, 8).store_bits(bits);
    check(dst.slice(8, 4).load_bits() == 0xdeadbeef && f.heap.length(b) == 5, __LINE__);
    dst.slice(8, 4).store_bits(0);
    buffer_move(f.values.view(dst), f.values.view(src), src.size_bytes(), false);
    check(dst.slice(8, 4).load_bits() == 0xdeadbeef && f.heap.length(b) == 5, __LINE__);
    reject(Error::Unsupported, [&] { dst.check_return(); }, __LINE__);
}

void test_overlap_at_polls(bool backward) {
    Fixture f;
    constexpr Count batch = ManagedAccess::max_batch_bytes;
    constexpr Count size = batch * 2 + 24;
    constexpr Count slots = size / 8 + 1;
    const auto data = f.array(f.pairs, slots / 2);
    f.values.set_address(0, data);
    std::vector<ObjectRef> expected;
    for (Count i = 0; i < 7; ++i) expected.push_back(f.heap.allocate(f.box));
    for (Count i = 0; i < slots; ++i) data.slice(i * 8, 8).store_reference(expected[i % 7]);
    const auto dst = backward ? 8u : 0u;
    const auto src = backward ? 0u : 8u;
    Count stops = 0;
    for (Count left = size; left;) {
        const Count bytes = left > batch ? batch : left;
        const auto start = backward ? left - bytes : size - left;
        buffer_move(data.advance(dst + start), data.advance(src + start).read_only(), bytes, true);
        check(f.collect().objects_marked == 8, __LINE__);
        ++stops;
        left -= bytes;
    }
    check(stops == 3, __LINE__);
    for (Count i = 0; i < slots; ++i) {
        const auto offset = i * 8;
        const auto origin = offset >= dst && offset - dst < size ? offset - dst + src : offset;
        check(data.slice(offset, 8).load_reference() == expected[(origin / 8) % 7], __LINE__);
    }
}

// The first two references have already been scanned. Moving a later record
// behind that cursor and clearing the old tail leaves the new slots as the
// sole owners. The scalar word is numerically equal to a live object address
// at the start, but must never be traced as a reference.
void test_overlap_behind_cursor(bool start_with_old, bool short_queue) {
    Fixture f;
    const auto cell = ManagedLayout::aggregate(f.target, {&f.word, &f.pair});
    const HeapType items{HeapShape::Array, cell};
    constexpr Count stride = 24;
    check(cell.size_bytes() == stride && cell.reference_offsets().size() == 2 &&
          cell.reference_offsets()[0] == 8 && cell.reference_offsets()[1] == 16, __LINE__);
    const auto data = f.array(items, 4);
    const auto owner = data.owner();
    const auto decoy = f.heap.allocate(f.box);
    const auto payload = [&](Count index) { return data.slice(index * stride, 8); };
    const auto link = [&](Count index, Count field) {
        return data.slice(index * stride + 8 + field * 8, 8);
    };
    ObjectRef children[4][2]{};
    for (Count i = 0; i < 4; ++i) {
        payload(i).store_bits(i == 1 ? decoy.address : i + 71);
        if (i || start_with_old) {
            for (Count j = 0; j < 2; ++j) {
                children[i][j] = f.heap.allocate(f.box);
                link(i, j).store_reference(children[i][j]);
            }
        }
    }

    f.heap.prepare_incremental(short_queue ? 16 : 512);
    f.heap.begin_incremental(&owner, 1);
    check(!f.heap.mark_slice(start_with_old ? 4 : 2), __LINE__);
    const auto input = data.advance(stride).read_only();
    // An invalid last reference must be discovered before the first store.
    reject(Error::Unsupported, [&] { buffer_move(data, input, stride * 3 - 1, true); }, __LINE__);
    for (Count i = 0; i < 4; ++i) {
        check(payload(i).load_bits() == (i == 1 ? decoy.address : i + 71), __LINE__);
        for (Count j = 0; j < 2; ++j) check(link(i, j).load_reference() == children[i][j], __LINE__);
    }
    check(!f.heap.needs_full(), __LINE__);

    buffer_move(data, input, stride * 3, true);
    check(f.heap.needs_full() == short_queue, __LINE__);
    data.slice(3 * stride, stride).clear();
    const auto result = f.heap.finish_incremental(&owner, 1);
    check(result.fell_back == short_queue && result.barrier_marks == (short_queue ? 0u : 6u), __LINE__);
    check(result.objects_marked == (start_with_old ? 9u : 7u), __LINE__);
    check(!f.heap.alive(decoy) && payload(0).load_bits() == decoy.address, __LINE__);
    check(payload(1).load_bits() == 73 && payload(2).load_bits() == 74 &&
          payload(3).load_bits() == 0, __LINE__);
    const auto full = f.heap.collect(&owner, 1);
    check(full.objects_marked == 7 && full.objects_freed == (start_with_old ? 2u : 0u), __LINE__);
    for (Count j = 0; j < 2; ++j) {
        if (start_with_old) check(!f.heap.alive(children[0][j]), __LINE__);
        check(link(3, j).load_reference() == ObjectRef{}, __LINE__);
        for (Count i = 0; i < 3; ++i) {
            check(f.heap.alive(children[i + 1][j]) &&
                  link(i, j).load_reference() == children[i + 1][j], __LINE__);
        }
    }
    check(f.heap.collect(nullptr, 0).objects_freed == 7, __LINE__);
}

void test_collection_between_batches() {
    Fixture f;
    // Start one word into the first pair. A 16 KiB batch ends in the middle
    // of the last pair. Only the source keeps the final child alive at poll.
    constexpr Count batch = 16384;
    constexpr Count length = 1025;
    const auto input = f.array(f.pairs, length);
    const auto output = f.array(f.pairs, length);
    const auto child = f.heap.allocate(f.box);
    const auto replaced = f.heap.allocate(f.box);
    input.slice(batch + 8, 8).store_reference(child);
    output.slice(8, 8).store_reference(replaced);
    f.values.set_address(0, input);
    f.values.set_address(1, output);
    reject(Error::LimitExceeded, [&] { buffer_move(output, input, batch + 8, true); }, __LINE__);
    check(output.slice(8, 8).load_reference() == replaced, __LINE__);
    buffer_move(output.advance(8), input.advance(8), batch, true);
    check(output.slice(8, 8).load_reference() == ObjectRef{} &&
          output.slice(batch + 8, 8).load_reference() == ObjectRef{}, __LINE__);
    check(f.collect().objects_freed == 1 && f.heap.alive(child) && !f.heap.alive(replaced), __LINE__);
    buffer_move(output.advance(batch + 8), input.advance(batch + 8), 8, true);
    f.values.clear(0);
    check(f.collect().objects_freed == 1 && !f.heap.alive(input.owner()) && f.heap.alive(child), __LINE__);
    reject(Error::StaleHandle, [&] { buffer_move(output, input, 8, true); }, __LINE__);
    check(output.slice(batch + 8, 8).load_reference() == child, __LINE__);
    f.values.clear(1);
    check(f.collect().objects_freed == 2 && f.heap.live_objects() == 0, __LINE__);
}

}  // namespace

int main() {
    try {
        test_raw_overlap(false);
        test_raw_overlap(true);
        test_reference_batch();
        test_raw_clear();
        test_clone_extent();
        test_clone_scalars();
        test_overlap_at_polls(false);
        test_overlap_at_polls(true);
        test_overlap_behind_cursor(false, false);
        test_overlap_behind_cursor(true, false);
        test_overlap_behind_cursor(false, true);
        test_collection_between_batches();
    } catch (int line) {
        std::fprintf(stderr, "Managed move failure at test line %d\n", line);
        return 1;
    } catch (const Failure& error) {
        std::fprintf(stderr, "Unexpected managed move failure: %s\n", error.reason);
        return 1;
    }
    std::puts("Managed move OK: overlap, exact maps, rejected tails, collection between batches");
    return 0;
}
