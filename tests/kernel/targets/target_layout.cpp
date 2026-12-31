#include "aot/mixed_manifest.h"
#include "aot/static_package.h"
#include "gc/precise_heap.h"
#include "novaclr/api.h"
#include "prepare/call_plan.h"
#include "types/managed_layout.h"
#include "vm/managed_move.h"
#include "vm/managed_values.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::gc;
using namespace novaclr::types;
using namespace novaclr::vm;
using Offsets = std::vector<std::uint32_t>;

constexpr std::uint32_t p = sizeof(std::uintptr_t);
constexpr LayoutTarget target{p, 8};
static_assert((p == 4 && aot::runtime_target() == aot::wasm32) ||
              (p == 8 && aot::runtime_target() == aot::win_x64));
static_assert(sizeof(Slot) == 8 && sizeof(NCR_Handle) == 8 && sizeof(NCR_FailureInfo) == 80);
static_assert(sizeof(NCR_Bytes) == 2 * p && sizeof(NCR_Api) == 8 + 3 * p);
static_assert(offsetof(NCR_ApiR1, load) == sizeof(NCR_Api) && sizeof(NCR_ApiR1) == 8 + 8 * p);
static_assert(sizeof(aot::Action) == 24 && sizeof(aot::MixedEntry) == p);
static_assert(sizeof(aot::StaticImage) == 2 * p && sizeof(aot::StaticSymbol) == 8 + p);
static_assert(offsetof(aot::StaticPackage, images) == 24);
static_assert(offsetof(aot::StaticPackage, words) == 24 + 2 * p);
static_assert(offsetof(aot::StaticPackage, symbols) == 24 + 4 * p);
static_assert(sizeof(aot::StaticPackage) == 24 + 6 * p);

void check(bool ok, int line) {
    if (!ok) {
        throw line;
    }
}

#define CHECK(...) check((__VA_ARGS__), __LINE__)

template<class F>
void reject(Error expected, F action, int line) {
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

#define REJECT(code, action) reject(Error::code, [&] { action; }, __LINE__)

template<std::size_t N>
NCR_Bytes literal(const char (&text)[N]) {
    return {reinterpret_cast<const std::uint8_t*>(text), static_cast<std::uint32_t>(N - 1)};
}

void verify_scalar_and_description() {
    std::ifstream stream("WidthFixture.dll", std::ios::binary | std::ios::ate);
    const auto length = static_cast<std::streamoff>(stream.tellg());
    CHECK(length > 0 && length <= 65536);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    stream.seekg(0);
    stream.read(reinterpret_cast<char*>(bytes.data()), length);
    CHECK(stream.good());
    const auto size = static_cast<std::uint32_t>(length);
    const metadata::CliImage image({bytes.data(), size});
    const BindingScope scope({&image});
    InstantiationTable types(scope);
    const auto token = image.resolve_i32("WidthFixture.Cases", "Step", "i32(i32)");
    auto plan = prepare::plan_calls(types, types.entry({0, token}));
    CHECK(plan.methods.size() == 1 && plan.methods.front().definition.token == token);
    const auto native = aot::describe_mixed(plan, types, aot::win_x64);
    const auto wasm = aot::describe_mixed(plan, types, aot::wasm32);
    CHECK(native.images.size() == 1 && wasm.images.size() == 1);
    CHECK(native.images[0].size == size && wasm.images[0].size == size);
    CHECK(!native.words.empty() && wasm.words.size() == native.words.size() + 3);
    CHECK(std::equal(native.words.begin(), native.words.end(), wasm.words.begin()));
    CHECK(Offsets(wasm.words.end() - 3, wasm.words.end()) == Offsets{2, 32, 64});
    const auto local = aot::describe_mixed(plan, types);
    CHECK(local.words == (p == 8 ? native.words : wasm.words));
    // Compare the actual descriptions from the two independently built kernels.
    std::printf("proof");
    for (const auto word : local.words) {
        std::printf(" %u", word);
    }
    std::putchar('\n');
    REJECT(Unsupported, aot::describe_mixed(plan, types, 0));
    // A simulated managed directory must be refused for the scalar-only target.
    plan.instances = &types;
    REJECT(Unsupported, aot::describe_mixed(plan, types, aot::wasm32));

    const NCR_Api* base = nullptr;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR1), &base) == NCR_OK);
    CHECK(base && base->size >= sizeof(NCR_ApiR1));
    const auto* api = reinterpret_cast<const NCR_ApiR1*>(base);
    NCR_Handle context = 0, input = 0, method = 0;
    CHECK(base->create(&context) == NCR_OK);
    CHECK(api->load(context, {bytes.data(), size}, &input) == NCR_OK);
    std::fill(bytes.begin(), bytes.end(), std::uint8_t{0});
    CHECK(api->seal(context) == NCR_OK);
    CHECK(api->resolve(context, input, literal("WidthFixture.Cases"), literal("Step"),
                       literal("i32(i32)"), &method) == NCR_OK);
    const std::int32_t args[] = {7, INT32_MAX};
    std::int32_t results[] = {0, 0};
    for (unsigned i = 0; i < 2; ++i) {
        CHECK(api->invoke_i32(context, method, &args[i], 1, &results[i]) == NCR_OK);
    }
    CHECK(base->close(context) == NCR_OK);
    std::printf("scalar %d %d\n", results[0], results[1]);
}

struct Layouts {
    const ManagedLayout ref = ManagedLayout::primitive(target, StorageKind::Reference);
    const ManagedLayout word = ManagedLayout::primitive(target, StorageKind::NativeInt);
    const ManagedLayout byte = ManagedLayout::primitive(target, StorageKind::Byte);
    const ManagedLayout cell = ManagedLayout::aggregate(target, {&word, &ref});
    const ManagedLayout twin = ManagedLayout::aggregate(target, {&cell, &cell});
};

void verify_inheritance(const Layouts& l) {
    const auto half = ManagedLayout::primitive(target, StorageKind::Int16);
    const auto pair = ManagedLayout::aggregate(target, {&l.byte, &l.ref, &l.ref});
    const auto header = ManagedLayout::aggregate(target, {&l.byte, &l.ref}, LayoutRule::Auto,
                                                 0, StorageKind::ObjectData);
    const auto leaf = ManagedLayout::derived_class(header, {&l.word, &l.byte, &pair, &l.ref, &half});
    const auto& h = header.field_offsets();
    const auto& f = leaf.field_offsets();
    const auto& nested = pair.field_offsets();
    CHECK(h.size() == 2 && f.size() == 5 && nested.size() == 3);
    CHECK(leaf.reference_offsets() == Offsets{0, 2 * p, 4 * p, 5 * p});
    CHECK(leaf.size_bytes() == 7 * p && leaf.alignment_bytes() == p);
    std::printf("leaf %u %u %u %u %u %u %u %u %u %u\n", h[0], h[1], f[0], f[1], f[2], f[3],
                f[4], f[2] + nested[1], f[2] + nested[2], f[2] + nested[0]);
    const HeapType objects{HeapShape::Object, leaf};
    const HeapType boxes{HeapShape::Box, l.word};
    PreciseHeap heap(4096, 12);
    const auto owner = heap.allocate(objects);
    const auto data = ManagedAccess::payload(heap, owner);
    for (auto offset : leaf.reference_offsets()) {
        data.slice(offset, p).store_reference(heap.allocate(boxes));
    }
    const auto decoy = heap.allocate(boxes);
    data.slice(f[0], p).store_bits(decoy.address);
    const auto stats = heap.collect(&owner, 1);
    CHECK(stats.objects_marked == 5 && stats.objects_freed == 1 && stats.references_scanned == 4);
    CHECK(!heap.alive(decoy) && data.slice(f[0], p).load_bits() == decoy.address);
    for (auto offset : leaf.reference_offsets()) {
        CHECK(heap.alive(data.slice(offset, p).load_reference()));
    }
}

CollectionStats collect(PreciseHeap& heap, const ManagedValues& values) {
    return heap.collect_from([&](auto visit) {
        values.visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
            visit(ObjectRef{address, generation});
        });
    });
}

void verify_access(const Layouts& l) {
    constexpr auto stride = 4 * p;
    const auto& cell = l.cell.field_offsets();
    const auto& fields = l.twin.field_offsets();
    CHECK(cell == Offsets{p, 0} && fields == Offsets{0, 2 * p});
    CHECK(l.twin.reference_offsets() == Offsets{0, 2 * p});
    CHECK(l.twin.size_bytes() == stride && l.twin.alignment_bytes() == p);
    CHECK(ManagedLayout::inline_array(l.twin, 2).reference_offsets() == Offsets{0, 2 * p, 4 * p, 6 * p});
    REJECT(BadImage, ManagedLayout::explicit_value(target, {&l.twin, &l.byte}, {0, 3 * p - 1}, 1, 0));
    REJECT(BadImage, ManagedLayout::explicit_value(target, {&l.ref}, {p / 2}, 1, 0));
    REJECT(LimitExceeded, l.twin.array_bytes(UINT32_MAX, UINT32_MAX));

    const auto foreign = ManagedLayout::primitive({p == 4 ? 8u : 4u, 8}, StorageKind::Reference);
    const auto alternate = ManagedLayout::explicit_value(
        target, {&l.ref, &l.word, &l.word, &l.ref}, {0, p, 2 * p, 3 * p}, 0, stride);
    const HeapType arrays{HeapShape::Array, l.twin};
    const HeapType wrong_map{HeapShape::Array, alternate};
    const HeapType wrong_target{HeapShape::Array, foreign};
    const HeapType boxes{HeapShape::Box, l.word};
    PreciseHeap heap(8192, 24);
    REJECT(Unsupported, heap.allocate(wrong_target, 1));
    CHECK(!heap.live_bytes() && !heap.live_objects());
    CallStack frames(2, 8);
    ManagedValues values(frames, heap);
    frames.enter({1, 0x06000001, 4, 0}, nullptr, 0);
    values.push();

    // Physical zeroing keeps the second slot safe to scan. This is a VM
    // test and does not authorize a logical read of an unassigned local.
    values.set_value(0, l.twin);
    const auto local = values.borrow(0, 0, stride);
    const auto a = heap.allocate(boxes);
    const auto decoy = heap.allocate(boxes);
    local.slice(0, p).store_reference(a);
    local.slice(p, p).store_bits(decoy.address);
    CHECK(collect(heap, values).roots == 1 && heap.alive(a) && !heap.alive(decoy));
    const auto b = heap.allocate(boxes);
    local.slice(2 * p, p).store_reference(b);
    local.slice(3 * p, p).store_bits(29);
    CHECK(collect(heap, values).roots == 2 && heap.alive(a) && heap.alive(b));

    const auto array = heap.allocate(arrays, 3);
    const auto range = values.view(ManagedAccess::elements(heap, array, 0, 3));
    const auto first = range.slice(0, stride);
    const auto next = values.view(ManagedAccess::elements(heap, array, 1, 1));
    const auto step = first.byte_offset(next);
    CHECK(step == stride && next.byte_offset(first) == std::uintptr_t(0) - stride);
    CHECK(range.advance(stride).advance(-static_cast<std::int64_t>(stride)).are_same(first));
    CHECK(range.advance(3 * stride).size_bytes() == 0);
    REJECT(BadArgument, next.advance(-1));
    REJECT(BadArgument, next.advance(INT64_MAX));
    REJECT(BadArgument, range.advance(INT64_MIN));
    REJECT(BadArgument, range.advance(3 * stride + 1));
    std::printf("twin %u %u %u %u %u %u %u\n", p, l.twin.size_bytes(), fields[0] + cell[1],
                fields[0] + cell[0], fields[1] + cell[1], fields[1] + cell[0], static_cast<unsigned>(step));

    first.copy_from(local);
    values.set_address(1, next.advance(2 * p));
    values.clear(0);
    REJECT(StaleHandle, local.contains_reference());
    CHECK(collect(heap, values).roots == 1 && heap.live_objects() == 3);
    const auto control = heap.allocate(wrong_map, 1);
    const auto bad = values.view(ManagedAccess::elements(heap, control, 0, 1));
    // All rejected copies differ late or lack permission. Destination
    // sentinels and the original GC map must survive each failed operation.
    const auto unchanged = [&] {
        CHECK(first.slice(0, p).load_reference() == a);
        CHECK(first.slice(p, p).load_bits() == decoy.address);
        CHECK(first.slice(2 * p, p).load_reference() == b && first.slice(3 * p, p).load_bits() == 29);
    };
    REJECT(Unsupported, buffer_move(first, bad, stride, true));
    unchanged();
    REJECT(Unsupported, buffer_move(first, next, 3 * p - 1, true));
    unchanged();
    REJECT(Unsupported, buffer_move(first, next, stride, false));
    unchanged();
    REJECT(Unsupported, buffer_move(first.read_only(), next, stride, true));
    unchanged();
    REJECT(BadArgument, buffer_move(first, next, UINT64_MAX, true));
    unchanged();
    REJECT(Unsupported, first.slice(p - 1, 2).store_bits(0));
    unchanged();

    // Only the interior array owner is a root. Duplicate the two references
    // after enqueueing the owner and before the collector scans either slot.
    heap.prepare_incremental(4096);
    heap.begin_incremental(&array, 1);
    buffer_move(next, first.read_only(), stride, true);
    CHECK(!heap.mark_slice(1));
    const auto cycle = heap.finish_incremental(&array, 1);
    CHECK(!cycle.fell_back && cycle.barrier_marks == 2 && cycle.references_scanned == 6);
    CHECK(cycle.objects_marked == 3 && !heap.alive(control));
    CHECK(next.slice(0, p).load_reference() == a && next.slice(2 * p, p).load_reference() == b);

    next.slice(0, p).store_reference(b);
    next.slice(2 * p, p).store_reference(a);
    next.slice(3 * p, p).store_bits(71);
    const auto last = range.advance(2 * stride);
    buffer_move(range.advance(stride), range, 2 * stride, true);
    CHECK(next.slice(0, p).load_reference() == a && next.slice(3 * p, p).load_bits() == 29);
    CHECK(last.slice(0, p).load_reference() == b && last.slice(3 * p, p).load_bits() == 71);
    buffer_move(range, range.advance(stride), 2 * stride, true);
    unchanged();
    CHECK(next.slice(0, p).load_reference() == b && next.slice(2 * p, p).load_reference() == a);
    CHECK(next.slice(3 * p, p).load_bits() == 71);
    // Clear precisely one Twin as four zero-only native words. Mismatched
    // maps, a partial element or a foreign reference grant no permission.
    REJECT(Unsupported, next.zero_window(alternate, 1));
    REJECT(Unsupported, next.stage_zero_window(foreign));
    REJECT(Unsupported, next.read_only().stage_zero_window(l.twin));
    const auto staged = next.stage_zero_window(l.twin);
    CHECK(staged.staged_zero_window() && staged.only_zero() && !staged.writable_storage());
    // Pending counts are not byte permissions. The same high-bit count
    // must fail even on a target where truncation would authorize four words.
    REJECT(Unsupported, staged.slice(0, p));
    REJECT(Unsupported, staged.advance(0));
    REJECT(Unsupported, staged.load_bits());
    REJECT(Unsupported, staged.clear());
    REJECT(Unsupported, staged.store_zero_word(0));
    REJECT(Unsupported, staged.read_only().materialize_zero_window(4));
    REJECT(Unsupported, next.stage_zero_window(alternate).materialize_zero_window(4));
    REJECT(Unsupported, staged.materialize_zero_window(3));
    REJECT(Unsupported, staged.materialize_zero_window(UINT64_C(0x100000004)));
    REJECT(Unsupported, staged.materialize_zero_window(UINT64_MAX));
    const auto empty = staged.materialize_zero_window(0);
    CHECK(empty.only_zero() && !empty.staged_zero_window() && empty.size_bytes() == 0);
    REJECT(BadArgument, empty.advance(1));
    unchanged();
    CHECK(next.slice(0, p).load_reference() == b && next.slice(p, p).load_bits() == decoy.address);
    CHECK(next.slice(2 * p, p).load_reference() == a && next.slice(3 * p, p).load_bits() == 71);
    const auto clear = staged.materialize_zero_window(4);
    CHECK(clear.only_zero() && !clear.writable_storage() && clear.size_bytes() == stride);
    REJECT(Unsupported, clear.slice(0, p).load_reference());
    REJECT(Unsupported, clear.slice(p, p).load_bits());
    REJECT(Unsupported, clear.slice(p, p).store_bits(0));
    REJECT(Unsupported, clear.slice(0, p).store_zero_word(1));
    REJECT(Unsupported, clear.slice(0, p / 2).store_zero_word(0));
    CHECK(next.slice(0, p).load_reference() == b && next.slice(3 * p, p).load_bits() == 71);
    for (std::uint32_t i = 0; i < 4; ++i) {
        clear.slice(i * p, p).store_zero_word(0);
    }
    CHECK(next.slice(0, p).load_reference() == ObjectRef{} && next.slice(p, p).load_bits() == 0);
    CHECK(next.slice(2 * p, p).load_reference() == ObjectRef{} && next.slice(3 * p, p).load_bits() == 0);
    unchanged();
    CHECK(last.slice(0, p).load_reference() == b && last.slice(3 * p, p).load_bits() == 71);
    range.clear();
    CHECK(collect(heap, values).objects_freed == 2 && heap.alive(array));
    values.clear(1);
    CHECK(collect(heap, values).objects_freed == 1 && !heap.live_objects());
    REJECT(StaleHandle, next.contains_reference());
    REJECT(StaleHandle, staged.materialize_zero_window(0));
    REJECT(StaleHandle, staged.materialize_zero_window(4));
    REJECT(StaleHandle, clear.slice(0, p).store_zero_word(0));
}

void verify_clone_boundary(const Layouts& l) {
    // For this implementation the first 16 KiB includes one length word.
    // Stop between the references of the final pair, even on Wasm32.
    constexpr std::uint32_t batch = 16384;
    constexpr std::uint32_t count = batch / (2 * p);
    const auto pair = ManagedLayout::aggregate(target, {&l.ref, &l.ref});
    const HeapType pairs{HeapShape::Array, pair};
    const HeapType other_pairs{HeapShape::Array, pair};
    const HeapType boxes{HeapShape::Box, l.word};
    PreciseHeap heap(8 * batch, 16);
    CallStack frames(2, 8);
    ManagedValues values(frames, heap);
    frames.enter({1, 0x06000001, 4, 0}, nullptr, 0);
    values.push();
    const auto source = heap.allocate(pairs, count);
    const auto destination = heap.allocate(pairs, count);
    const auto distinct = heap.allocate(other_pairs, count);
    REJECT(Unsupported, ManagedAccess::clone_array(heap, source, distinct, false));
    REJECT(Unsupported, ManagedAccess::clone_array(heap, source, source, true));
    const auto prefix = heap.allocate(boxes);
    const auto tail = heap.allocate(boxes);
    const auto payload = ManagedAccess::elements(heap, source, 0, count);
    for (std::uint32_t offset = 0; offset < batch - p; offset += p) {
        payload.slice(offset, p).store_reference(prefix);
    }
    payload.slice(batch - p, p).store_reference(tail);
    const auto original = ManagedAccess::clone_array(heap, source, destination, true);
    const auto clone = ManagedAccess::clone_array(heap, source, destination, false);
    REJECT(Unsupported, clone.slice(p, p).check_return());
    values.set_address(0, original);
    values.set_address(1, clone);
    const auto input = values.address(0);
    const auto output = values.address(1);
    CHECK(input.size_bytes() == batch + p && output.size_bytes() == batch + p);
    REJECT(Unsupported, output.slice(0, p).store_bits(count + 1));
    REJECT(Unsupported, buffer_move(output, input, batch - 1, true));
    REJECT(LimitExceeded, buffer_move(output, input, batch + p, true));
    CHECK(heap.length(destination) == count && output.slice(p, p).load_reference() == ObjectRef{});

    buffer_move(output, input, batch, true);
    for (std::uint32_t offset = p; offset < batch; offset += p) {
        CHECK(output.slice(offset, p).load_reference() == prefix);
    }
    CHECK(output.slice(batch, p).load_reference() == ObjectRef{});
    // Retain the written prefix via the destination, the tail via the source.
    payload.slice(0, batch - p).clear();
    const auto middle = collect(heap, values);
    CHECK(middle.roots == 2 && middle.references_scanned == 4 * count);
    CHECK(!heap.alive(distinct) && heap.alive(prefix) && heap.alive(tail));
    buffer_move(output.advance(batch), input.advance(batch), p, true);
    values.clear(0);
    CHECK(collect(heap, values).objects_freed == 1 && !heap.alive(source));
    CHECK(output.slice(batch, p).load_reference() == tail && heap.alive(tail));
    CHECK(output.slice(batch - p, p).load_reference() == prefix && heap.alive(prefix));
    values.clear(1);
    CHECK(collect(heap, values).objects_freed == 3 && !heap.live_objects());
    std::printf("clone %u %u %u\n", count, batch / p - 1, p);
}

}  // namespace

int main() {
    try {
        verify_scalar_and_description();
        const Layouts layouts;
        verify_access(layouts);
        verify_inheritance(layouts);
        verify_clone_boundary(layouts);
        std::puts("PASS scalar descriptor, partial roots, restricted moves and inherited slots");
        return 0;
    } catch (int line) {
        std::fprintf(stderr, "target layout assertion failed at line %d\n", line);
    } catch (const Failure& failure) {
        std::fprintf(stderr, "unexpected target rejection %s\n", failure.reason);
    }
    return 1;
}
