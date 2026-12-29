#include "gc/heap.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

using namespace novaclr::gc;

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "TEST-035 string pin line %d: %s\n", __LINE__, #expression); \
    std::exit(EXIT_FAILURE); \
} } while (false)

void collect(Heap& heap, bool incremental) {
    if (!incremental) {
        CHECK(heap.collect());
        return;
    }
    const auto limit = heap.live_count() + 1;
    for (std::size_t i = 0; i < limit; ++i) {
        const auto state = heap.step(1, 512);
        if (state == Slice::Complete) {
            return;
        }
        CHECK(state == Slice::Pending);
    }
    CHECK(false);
}

Ref target(Heap& heap, Handle handle) {
    Ref result = 0;
    CHECK(heap.resolve(handle, result));
    return result;
}

void run(int id, const std::u16string& original, bool incremental) {
    Heap heap;
    auto input = original;
    const auto item = heap.allocate_string(input);
    const auto duplicate = heap.allocate_string(input);
    std::fill(input.begin(), input.end(), u'X');
    std::uint32_t length = UINT32_MAX;
    std::int32_t generation = -1;
    CHECK(heap.get_generation(item, generation) && heap.string_length(item, length));
    CHECK(length == original.size());
    char16_t unit = 0;
    for (std::size_t i = 0; i < length; ++i) {
        CHECK(heap.read_string_unit(item, i, unit) && unit == original[i]);
    }
    unit = u'?';
    CHECK(!heap.read_string_unit(item, length, unit) && unit == u'?');
    CHECK(!heap.read_string_unit(item, SIZE_MAX, unit) && unit == u'?');
    const auto first = heap.retain(item, RootKind::Pinned);
    const auto alias = heap.allocate_handle(item, RootKind::Pinned);
    const auto other = heap.retain(duplicate, RootKind::Pinned);
    const auto weak = heap.retain(item, RootKind::Weak);
    const auto empty = heap.allocate_string({});
    std::printf("new %d %u %d %d %d\n", id, length, generation, item == duplicate, item == empty);
    const std::uint8_t* initial = nullptr;
    std::size_t bytes = 0;
    CHECK(heap.pinned_bytes(first, initial, bytes) && initial && bytes == (length + 1) * 2u);
    CHECK(heap.collect_generation(0) && heap.release(first));
    collect(heap, incremental);
    const std::uint8_t* data = nullptr;
    const std::uint8_t* second = nullptr;
    std::size_t size = 0;
    CHECK(heap.pinned_bytes(alias, data, size) && size == bytes);
    CHECK(heap.pinned_bytes(other, second, size) && size == bytes);
    std::printf("pin %d %d %d %d ", target(heap, weak) != 0, data != nullptr,
                initial == data, data == second);
    for (std::size_t i = 0; i < bytes; ++i) {
        std::printf("%02X", static_cast<unsigned>(data[i]));
    }
    std::putchar('\n');
    CHECK(heap.release(other));
    const auto next = heap.allocate_string(std::u16string_view(u"Z\0", 2));
    const auto next_weak = heap.retain(next, RootKind::Weak);
    CHECK(heap.set_handle_target(alias, next));
    collect(heap, incremental);
    CHECK(heap.pinned_bytes(alias, data, size) && size == 6);
    std::printf("replace %d %d %d\n", target(heap, weak) != 0, target(heap, next_weak) != 0,
                data[0] | (data[1] << 8));
    CHECK(heap.set_handle_target(alias, 0));
    collect(heap, incremental);
    CHECK(heap.pinned_bytes(alias, data, size) && !size);
    std::printf("clear %d %d %d\n", target(heap, weak) != 0, target(heap, next_weak) != 0, !data);
    CHECK(heap.release(alias) && heap.release(weak) && heap.release(next_weak));
    CHECK(heap.live_count() == 1 && heap.allocate_string({}) == empty);
}

void check_invariants() {
    Heap heap, other;
    std::uint32_t length = 77;
    const auto text = heap.allocate_string(u"readonly");
    const auto chars = heap.allocate_primitive_array(PrimitiveElement::Char, 4);
    const auto foreign = other.allocate_string(u"other");
    CHECK(!heap.string_length(chars, length) && !heap.string_length(foreign, length) && length == 77);
    CHECK(!heap.write_i32(text, 0, 22) && !heap.write_ref(text, 0, chars));
    CHECK(!heap.write_primitive_bits(text, PrimitiveElement::Char, 0, 3));
    CHECK(!heap.register_finalizer(text, 1));
    const auto pin = heap.allocate_handle(text, RootKind::Pinned);
    CHECK(!heap.set_handle_target(pin, foreign) && target(heap, pin) == text);
    CHECK(heap.step(0, 256) == Slice::Pending);
    const auto empty = heap.allocate_string({});
    CHECK(heap.set_handle_target(pin, chars));
    collect(heap, true);
    CHECK(!heap.alive(text) && heap.alive(chars) && heap.alive(empty));
    CHECK(!heap.string_length(text, length) && length == 77);
    const auto child = heap.allocate_string(u"reachable");
    const auto parent = heap.allocate_ref_array(1);
    CHECK(heap.write_ref(parent, 0, child) && heap.collect({parent}) && heap.alive(child));
    {
        Frame frame(heap, 1);
        CHECK(frame.set_byref(0, {child, 2}) && heap.collect() && !heap.alive(parent));
        CHECK(heap.alive(child) && heap.set_handle_target(pin, child));
    }
    CHECK(heap.step(1, 1) == Slice::Fallback && heap.alive(child));
    CHECK(heap.release(pin) && heap.collect() && !heap.alive(child) && heap.live_count() == 1);
    heap.set_stress(true);
    CHECK(heap.allocate_string(u"fresh") && heap.alive(empty));
}

}  // namespace

int main() {
    check_invariants();
    const std::u16string inputs[] = {
        {}, {u'A', 0, u'B'}, {0xd83d, 0xde00}, {0xd800}, {0xdfff}, {0}, {0x4e2d, 0x6587, 0, 0}
    };
    for (bool incremental : {false, true}) {
        int id = 0;
        for (const auto& input : inputs) {
            run(id++, input, incremental);
        }
    }
}
