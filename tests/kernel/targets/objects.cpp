#include "base/kernel.h"
#include "gc/precise_heap.h"
#include "loader/catalog_image.h"
#include "types/managed_layout.h"
#include "vm/managed_access.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <vector>

#if !defined(__wasm32__)
#error This test must be cross-compiled for wasm32.
#endif

static_assert(sizeof(void*) == 4 && alignof(std::uint64_t) == 8);

namespace {

using namespace novaclr;
using types::ManagedLayout;
using types::StorageKind;
using vm::ManagedAccess;

#define CHECK(x) do { if (!(x)) throw __LINE__; } while (0)

template<class F>
void reject(Error expected, F action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code != expected) {
            throw;
        }
        return;
    }
    throw __LINE__;
}

void verify_heap() {
    constexpr types::LayoutTarget target{4, 8};
    auto word = ManagedLayout::primitive(target, StorageKind::NativeInt);
    auto ref = ManagedLayout::primitive(target, StorageKind::Reference);
    auto wide = ManagedLayout::primitive(target, StorageKind::Int64);
    auto cell = ManagedLayout::aggregate(target, {&ref, &word});
    auto node = ManagedLayout::aggregate(target, {&word}, types::LayoutRule::Auto, 0,
                                         StorageKind::ObjectData);
    CHECK(word.size_bytes() == 4 && ref.size_bytes() == 4 && wide.alignment_bytes() == 8);
    CHECK(cell.size_bytes() == 8 && cell.alignment_bytes() == 4);
    CHECK(cell.field_offsets() == std::vector<std::uint32_t>({0, 4}));
    CHECK(cell.reference_offsets() == std::vector<std::uint32_t>({0}));
    auto repeated = ManagedLayout::inline_array(cell, 3);
    CHECK(repeated.reference_offsets() == std::vector<std::uint32_t>({0, 8, 16}));
    auto other = ManagedLayout::primitive({8, 8}, StorageKind::Reference);
    reject(Error::BadArgument, [&] { ManagedLayout::aggregate(target, {&other}); });

    const gc::HeapType cells{gc::HeapShape::Array, cell};
    const gc::HeapType nodes{gc::HeapShape::Object, node};
    const gc::HeapType foreign{gc::HeapShape::Array, other};
    const gc::HeapType longs{gc::HeapShape::Array, wide};
    auto wide_cell = ManagedLayout::explicit_value(target, {&wide, &ref}, {0, 8}, 0, 16);
    CHECK(wide_cell.size_bytes() == 16 && wide_cell.alignment_bytes() == 8);
    CHECK(wide_cell.reference_offsets() == std::vector<std::uint32_t>({8}));
    const gc::HeapType wide_cells{gc::HeapShape::Array, wide_cell};
    gc::PreciseHeap heap(8192, 32);
    reject(Error::Unsupported, [&] { heap.allocate(foreign, 1); });
    CHECK(!heap.live_objects() && !heap.live_bytes());

    // 8-byte-aligned arrays on Wasm32 place element 0 at D + 8 (B + 16) with
    // an immutable 4-byte zero alignment pad at D + [4..7].
    CHECK(gc::PreciseHeap::array_prefix(cell) == 4);
    CHECK(gc::PreciseHeap::array_prefix(wide) == 8);
    CHECK(gc::PreciseHeap::array_prefix(wide_cell) == 8);
    const auto wide_array = heap.allocate(longs, 3);
    CHECK(heap.length(wide_array) == 3 && heap.data(wide_array).size == 8 + 24);
    CHECK(reinterpret_cast<std::uintptr_t>(heap.data(wide_array).data + 8) % 8 == 0);
    auto wide_elems = ManagedAccess::elements(heap, wide_array, 0, 3);
    CHECK(wide_elems.offset_bytes() == 8 && wide_elems.size_bytes() == 24);
    // Reject mutations to both length [0..3] and alignment padding [4..7].
    const std::uint32_t nonzero = 1;
    reject(Error::BadArgument, [&] { heap.write_bytes(wide_array, 0, &nonzero, 4); });
    reject(Error::BadArgument, [&] { heap.write_bytes(wide_array, 4, &nonzero, 4); });
    wide_elems.slice(0, 8).store_bits(UINT64_C(0x1122334455667788));
    wide_elems.slice(16, 8).store_bits(UINT64_C(0xfedcba9876543210));
    CHECK(wide_elems.slice(0, 8).load_bits() == UINT64_C(0x1122334455667788));
    CHECK(wide_elems.slice(16, 8).load_bits() == UINT64_C(0xfedcba9876543210));
    const auto wide_clone = heap.allocate(longs, 3);
    auto wide_src = ManagedAccess::clone_array(heap, wide_array, wide_clone, true);
    auto wide_dst = ManagedAccess::clone_array(heap, wide_array, wide_clone, false);
    CHECK(wide_src.size_bytes() == 32 && wide_dst.size_bytes() == 32);
    reject(Error::Unsupported, [&] { wide_dst.slice(0, 4).store_bits(4); });
    reject(Error::Unsupported, [&] { wide_dst.slice(4, 4).store_bits(1); });
    wide_dst.copy_from(wide_src);
    auto clone_elems = ManagedAccess::elements(heap, wide_clone, 0, 3);
    CHECK(clone_elems.slice(0, 8).load_bits() == UINT64_C(0x1122334455667788));
    CHECK(clone_elems.slice(16, 8).load_bits() == UINT64_C(0xfedcba9876543210));
    // Verify 8-byte-aligned struct arrays with managed references under full & incremental GC.
    const auto pair_array = heap.allocate(wide_cells, 2);
    CHECK(heap.data(pair_array).size == 8 + 32);
    CHECK(!heap.reference_slot(pair_array, 0) && !heap.reference_slot(pair_array, 4));
    CHECK(!heap.reference_slot(pair_array, 8) && heap.reference_slot(pair_array, 16));
    CHECK(!heap.reference_slot(pair_array, 24) && heap.reference_slot(pair_array, 32));
    auto p0 = ManagedAccess::elements(heap, pair_array, 0, 1);
    auto p1 = ManagedAccess::elements(heap, pair_array, 1, 1);
    CHECK(p0.offset_bytes() == 8 && p1.offset_bytes() == 24);
    const auto kept = heap.allocate(nodes);
    const auto dropped = heap.allocate(nodes);
    ManagedAccess::payload(heap, kept).store_bits(91);
    p0.slice(0, 8).store_bits(dropped.address);
    p0.slice(8, 4).store_reference(kept);
    p1.slice(8, 4).store_reference(dropped);
    // Incremental GC + interior owner root + write barrier on 8B-aligned array.
    heap.prepare_incremental(4096);
    const auto pair_root = p1.owner();
    heap.begin_incremental(&pair_root, 1);
    p1.slice(8, 4).store_reference(kept);
    while (!heap.mark_slice(1)) {}
    const auto inc = heap.finish_incremental(&pair_root, 1);
    CHECK(!inc.fell_back && inc.objects_marked == 2 && !heap.alive(dropped) && heap.alive(kept));
    CHECK(p0.slice(8, 4).load_reference() == kept && p1.slice(8, 4).load_reference() == kept);
    CHECK(ManagedAccess::payload(heap, p1.slice(8, 4).load_reference()).load_bits() == 91);
    CHECK(heap.collect(nullptr, 0).objects_freed == 2 && !heap.live_objects() && !heap.live_bytes());

    const auto array = heap.allocate(cells, 2);
    auto second = ManagedAccess::elements(heap, array, 1, 1);
    auto slot = second.slice(0, 4);
    auto scalar = second.slice(4, 4);
    CHECK(slot.offset_bytes() == 12 && scalar.offset_bytes() == 16);
    CHECK(heap.reference_slot(array, 4) && heap.reference_slot(array, 12));
    CHECK(!heap.reference_slot(array, 8) && !heap.reference_slot(array, 16));
    CHECK(slot.load_reference() == gc::ObjectRef{} && scalar.load_bits() == 0);
    reject(Error::Unsupported, [&] { slot.store_bits(1); });
    reject(Error::BadArgument, [&] { second.slice(1, 4).store_reference({}); });
    reject(Error::Unsupported, [&] { slot.read_only().store_reference({}); });

    const auto old = heap.allocate(nodes);
    const auto live = heap.allocate(nodes);
    ManagedAccess::payload(heap, live).store_bits(37);
    slot.store_reference(old);
    scalar.store_bits(old.address);
    auto alias = slot;
    alias.store_reference(live);
    // Only the interior owner's identity is submitted. Equal bits in a
    // numeric slot must not keep the overwritten referent alive.
    const auto root = slot.owner();
    const auto first = heap.collect(&root, 1);
    CHECK(first.roots == 1 && first.objects_marked == 2 && first.objects_freed == 1);
    CHECK(first.references_scanned == 2 && !heap.alive(old) && heap.alive(live));
    CHECK(slot.load_reference() == live && scalar.load_bits() == old.address);
    CHECK(ManagedAccess::payload(heap, slot.load_reference()).load_bits() == 37);
    alias.store_reference({});
    const auto next = heap.collect(&root, 1);
    CHECK(next.objects_marked == 1 && next.objects_freed == 1 && heap.alive(array));
    CHECK(!heap.alive(live) && slot.load_reference() == gc::ObjectRef{});
    CHECK(heap.collect(nullptr, 0).objects_freed == 1 && !heap.live_objects() && !heap.live_bytes());
    reject(Error::StaleHandle, [&] { slot.load_reference(); });
}

void check_image(const char* path, bool any_cpu) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(input.tellg());
    CHECK(size > 0 && size <= UINT32_MAX);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(bytes.data()), size);
    CHECK(input.good());
    const Bytes file{bytes.data(), static_cast<std::uint32_t>(size)};
    reject(Error::Unsupported, [&] { loader::CatalogImage wrong(file, true); });
    reject(Error::Unsupported, [&] { loader::FrameworkInput wrong(file, "win-x64"); });
    if (any_cpu) {
        const loader::CatalogImage image(file, false);
        CHECK(!image.grant());
        image->check_target_wasm32();
    }
}

}  // namespace

extern "C" int verify_objects() {
    try {
        check_image("System.Private.CoreLib.dll", false);
        check_image("System.Runtime.dll", false);
        check_image("System.Collections.dll", false);
        check_image("KernelCases.dll", true);
        verify_heap();
        return 0;
    } catch (int line) {
        return line;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "Unexpected VM rejection %s\n", failure.reason);
        return -1;
    } catch (...) {
        return -2;
    }
}
