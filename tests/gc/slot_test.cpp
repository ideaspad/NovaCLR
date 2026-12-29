#include "gc/heap.h"

#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace novaclr::gc;

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "TEST-006 slot line %d: %s\n", __LINE__, #expression); \
    std::exit(EXIT_FAILURE); \
} } while (false)

int main() {
#ifdef __EMSCRIPTEN__
    static_assert(sizeof(void*) == 4, "expected wasm32");
#endif
    constexpr std::uint32_t width = sizeof(void*);
    Heap heap;
    static_assert(sizeof(RefSlot) == width);
    constexpr auto last = std::numeric_limits<RefSlot>::max();
    detail::IdSequence sequence(last - 1);
    CHECK(sequence.issue() == last - 1 && sequence.issue() == last);
    CHECK(sequence.issue() == 0 && sequence.issue() == 0);

    const Ref parent = heap.allocate(2 * width + 4, {0, width}, width * 8);
    CHECK(parent != 0);
    CHECK(!heap.allocate(16, {0}, width == 4 ? 64 : 32));
    CHECK(!heap.allocate(16, {width / 2}));
    CHECK(!heap.allocate(2 * width - 1, {width}));
    CHECK(!heap.allocate(2 * width, {width, width}));
    CHECK(!heap.allocate(16, {UINT32_MAX}));
    CHECK(heap.live_count() == 1);
    Frame frame(heap, 1);
    CHECK(frame.set(0, parent));
    const Ref left = heap.allocate(4);
    const Ref right = heap.allocate(4);
    const Ref array = heap.allocate_ref_array(3);
    CHECK(heap.write_i32(parent, width * 2, -318));
    CHECK(heap.write_ref(parent, width, array) && heap.write_ref(parent, 0, left));
    CHECK(heap.write_ref(array, 0, right) && heap.write_ref(array, width, left));
    CHECK(heap.copy_refs(array, 1, array, 0, 2));
    CHECK(heap.write_ref(array, 0, 0));
    CHECK(!heap.write_i32(parent, width, 523));
    CHECK(!heap.write_ref(array, width * 3, left));
    CHECK(!heap.write_ref(parent, 2 * width, left));
    CHECK(heap.collect() && heap.live_count() == 4);
    Ref out = 0;
    std::int32_t value = 0;
    CHECK(heap.read_ref(parent, 0, out) && out == left);
    CHECK(heap.read_ref(parent, width, out) && out == array);
    CHECK(heap.read_ref(array, width, out) && out == right);
    CHECK(heap.read_ref(array, width * 2, out) && out == left);
    CHECK(heap.read_i32(parent, width * 2, value) && value == -318);

    const auto root = heap.retain(right);
    CHECK(root.id && !heap.alive(root.id) && !heap.resolve({right}, out));
    constexpr Ref high = Ref{1} << 32;
    CHECK(!heap.write_ref(parent, 0, high | right));
    CHECK(!frame.set(0, high | parent));
    CHECK(!heap.resolve({high | root.id}, out) && out == left);
    CHECK(!heap.release({high | root.id}) && !heap.retain(high | parent).id);
    CHECK(!heap.collect({high | parent}));
    CHECK(heap.step_with_roots(1, 1024, {high | parent}) == Slice::Rejected);
    CHECK(heap.read_ref(parent, 0, out) && out == left && heap.live_count() == 4);
    CHECK(frame.set(0, 0) && heap.collect() && heap.live_count() == 1);
    CHECK(heap.resolve(root, out) && out == right);
    CHECK(heap.release(root) && !heap.resolve(root, out));
    CHECK(heap.collect() && heap.live_count() == 0);
    std::printf("TEST-006 %u-byte slots OK\n", width);
}
