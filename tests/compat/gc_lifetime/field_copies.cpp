#include "gc/heap.h"

#include <array>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace novaclr::gc;
constexpr std::uint32_t width = sizeof(RefSlot);
constexpr std::uint32_t stride = 3 * width;
constexpr std::uint32_t length = 5;
constexpr auto unlimited = std::numeric_limits<std::size_t>::max();
enum class Mode { Full, Incremental, Fallback };

void check(bool ok, int line) {
    if (!ok) {
        throw std::runtime_error("GC field copy failed at line " + std::to_string(line));
    }
}

#define CHECK(condition) check((condition), __LINE__)

void finish(Heap& heap, Mode mode) {
    if (mode == Mode::Full) {
        CHECK(heap.collect());
        return;
    }
    auto state = Slice::Pending;
    while (state == Slice::Pending) {
        state = heap.step(1, mode == Mode::Fallback ? 1 : unlimited);
    }
    CHECK(state == (mode == Mode::Fallback ? Slice::Fallback : Slice::Complete));
}

void observe(const Heap& heap, const std::array<Handle, 2 * length>& watched) {
    for (auto weak : watched) {
        Ref ref = 0;
        CHECK(heap.resolve(weak, ref));
        std::putchar(ref ? '1' : '0');
    }
    std::putchar('\n');
}

void move(std::uint32_t src, std::uint32_t dst, std::uint32_t count, Mode mode) {
    Heap heap;
    std::array<Handle, 2 * length> watched{};
    {
        Frame caller(heap, 1, 19, 19);
        std::vector<std::uint32_t> offsets;
        for (std::uint32_t i = 0; i < length; ++i) {
            offsets.push_back(i * stride);
            offsets.push_back(i * stride + 2 * width);
        }
        const Ref owner = heap.allocate(length * stride, offsets);
        CHECK(caller.set_byref(0, {owner, length * stride - 1}));
        for (std::uint32_t i = 0; i < 2 * length; ++i) {
            const auto ref = heap.allocate(width + 4, {0});
            CHECK(heap.write_ref(ref, 0, ref));
            CHECK(heap.write_i32(ref, width, static_cast<std::int32_t>(i + 1)));
            CHECK(heap.write_ref(owner, offsets[i], ref));
            watched[i] = heap.retain(ref, RootKind::Weak);
        }
        for (std::uint32_t i = 0; i < length; ++i) {
            CHECK(heap.write_i32(owner, i * stride + width, ~static_cast<std::int32_t>(i)));
        }
        if (mode != Mode::Full) {
            CHECK(heap.step(1, unlimited) == Slice::Pending); // All old targets marked.
        }
        CHECK(heap.copy_fields({owner, dst * stride}, {owner, src * stride}, count * stride));
        finish(heap, mode);
        if (mode == Mode::Incremental && count && src != dst) {
            CHECK(heap.stats().retraces == 1);
        }
        for (std::uint32_t i = 0; i < length; ++i) {
            Ref a = 0, b = 0;
            std::int32_t x = 0, tag = 0, y = 0;
            CHECK(heap.read_ref(owner, offsets[2 * i], a));
            CHECK(heap.read_ref(owner, offsets[2 * i + 1], b));
            CHECK(heap.read_i32(a, width, x) && heap.read_i32(b, width, y));
            CHECK(heap.read_i32(owner, i * stride + width, tag));
            std::printf("%d/%d/%d ", static_cast<int>(x), static_cast<int>(tag), static_cast<int>(y));
        }
        observe(heap, watched);
    }
    CHECK(heap.frame_depth() == 0);
    CHECK(heap.collect() && heap.live_count() == 0);
    observe(heap, watched);
}

void generations() {
    Heap heap;
    Frame caller(heap, 1);
    const Ref owner = heap.allocate(stride + width, {width, 3 * width});
    CHECK(caller.set_byref(0, {owner, width}));
    CHECK(heap.collect() && heap.collect());
    const Ref source = heap.allocate(stride, {0, 2 * width});
    const Ref child = heap.allocate(4);
    CHECK(child && heap.write_ref(source, 0, child));
    CHECK(heap.write_i32(source, width, 42));
    CHECK(heap.copy_fields({owner, width}, {source, 0}, stride));
    CHECK(heap.collect_generation(0) && !heap.alive(source) && heap.alive(child));
    CHECK(heap.collect_generation(1) && heap.alive(child));
    CHECK(heap.stats().remembered_scans == 2);
    CHECK(caller.set(0, 0) && heap.collect() && !heap.live_count());
}

void publish_after_scan() {
    Heap heap;
    Frame caller(heap, 1);
    const Ref owner = heap.allocate(stride, {0, 2 * width});
    const Ref pending = heap.allocate(4);
    CHECK(pending && caller.set_byref(0, {owner, width}));
    CHECK(heap.write_ref(owner, 0, pending));
    CHECK(heap.step(1, unlimited) == Slice::Pending);
    // The first slot keeps the collection open. Updating the second slot
    // from null must mark the incoming graph without a deletion retrace.
    const Ref source = heap.allocate(width, {0});
    const Ref child = heap.allocate(width, {0});
    const Ref leaf = heap.allocate(4);
    CHECK(child && leaf && heap.write_ref(child, 0, leaf));
    CHECK(heap.write_ref(source, 0, child));
    CHECK(heap.copy_fields({owner, 2 * width}, {source, 0}, width));
    finish(heap, Mode::Incremental);
    CHECK(!heap.alive(source) && heap.alive(child) && heap.alive(leaf));
    CHECK(heap.stats().retraces == 0 && heap.live_count() == 4);
    heap.set_stress(true);
    CHECK(heap.allocate(4) && heap.alive(child) && heap.alive(leaf));
    CHECK(caller.set(0, 0) && heap.collect() && !heap.live_count());
}

void rejected_ranges() {
    Heap heap, other;
    const Ref dst = heap.allocate(stride, {0, 2 * width});
    const Ref src = heap.allocate(stride, {0, width});
    const Ref no_refs = heap.allocate(stride);
    const Ref foreign = other.allocate(stride, {0, 2 * width});
    const Ref array = heap.allocate_ref_array(3);
    CHECK(heap.write_ref(dst, 0, src) && heap.write_i32(dst, width, -15));
    const auto barriers = heap.stats().barriers;
    CHECK(!heap.copy_fields({dst, 0}, {src, 0}, stride)); // Last slot differs.
    CHECK(!heap.copy_fields({dst, 0}, {no_refs, 0}, stride));
    CHECK(!heap.copy_fields({no_refs, 0}, {dst, 0}, stride));
    CHECK(!heap.copy_fields({dst, 1}, {dst, 1}, width));
    CHECK(!heap.copy_fields({dst, 0}, {dst, 0}, stride - 1));
    CHECK(!heap.copy_fields({dst, unlimited}, {dst, 0}, 0));
    CHECK(!heap.copy_fields({dst, 0}, {dst, 0}, unlimited));
    CHECK(!heap.copy_fields({dst, 0}, {foreign, 0}, stride));
    CHECK(!heap.copy_fields({dst, 0}, {array, 0}, width));
    CHECK(!heap.copy_fields({array, 0}, {dst, 0}, width));
    CHECK(heap.stats().barriers == barriers);
    Ref ref = 0;
    std::int32_t tag = 0;
    CHECK(heap.read_ref(dst, 0, ref) && ref == src);
    CHECK(heap.read_i32(dst, width, tag) && tag == -15);
    CHECK(heap.collect({dst}) && !heap.copy_fields({dst, 0}, {no_refs, 0}, 0));
}

}  // namespace

int main() {
    try {
        generations();
        publish_after_scan();
        rejected_ranges();
        for (auto mode : {Mode::Full, Mode::Incremental, Mode::Fallback}) {
            for (std::uint32_t n = 0; n <= length; ++n) {
                for (std::uint32_t src = 0; src <= length - n; ++src) {
                    for (std::uint32_t dst = 0; dst <= length - n; ++dst) {
                        move(src, dst, n, mode);
                    }
                }
            }
        }
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
