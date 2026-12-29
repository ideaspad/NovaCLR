#include "gc/heap.h"

#include <cstdio>
#include <cstdlib>

namespace {

using namespace novaclr::gc;
using Element = PrimitiveElement;

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "TEST-035 primitive pins line %d: %s\n", __LINE__, #expression); \
    std::exit(EXIT_FAILURE); \
} } while (false)

struct Sample {
    Element type;
    std::uint64_t bits[3];
};

constexpr Sample samples[] = {
    {Element::Boolean, {1, 0, 1}},
    {Element::Byte, {0, 127, 255}},
    {Element::SByte, {0x80, 0xff, 0x7f}},
    {Element::Char, {0, 0xd83d, 0xde00}},
    {Element::Int16, {0x8000, 0xffff, 0x7fff}},
    {Element::UInt16, {0, 0x1234, 0xffff}},
    {Element::Int32, {0x80000000, 0xffffffff, 0x7fffffff}},
    {Element::UInt32, {0, 0x12345678, 0xffffffff}},
    {Element::Int64, {0x8000000000000000, UINT64_MAX, INT64_MAX}},
    {Element::UInt64, {0, 0x123456789abcdef0, UINT64_MAX}},
    {Element::Single, {0x80000000, 0x3fc00000, 0x7fc01234}},
    {Element::Double, {0x8000000000000000, 0x3ff8000000000000, 0x7ff8000000001234}},
    {Element::IntPtr, {UINTPTR_MAX ^ INTPTR_MAX, UINTPTR_MAX, INTPTR_MAX}},
    {Element::UIntPtr, {0, 42, UINTPTR_MAX}}
};

void collect(Heap& heap, bool incremental) {
    if (incremental) {
        CHECK(heap.step(1, 512) == Slice::Complete);
    } else {
        CHECK(heap.collect());
    }
}

Ref target(const Heap& heap, Handle handle) {
    Ref result = 0;
    CHECK(heap.resolve(handle, result));
    return result;
}

void run(std::size_t id, std::uint32_t count, bool incremental) {
    Heap heap;
    const auto& sample = samples[id];
    const auto item = heap.allocate_primitive_array(sample.type, count);
    std::uint32_t length = UINT32_MAX;
    CHECK(heap.primitive_array_length(item, sample.type, length) && length == count);
    const auto a = heap.retain(item, RootKind::Pinned);
    const auto b = heap.allocate_handle(item, RootKind::Pinned);
    const auto weak = heap.retain(item, RootKind::Weak);
    const std::uint8_t* before = nullptr;
    std::size_t size = 0;
    CHECK(heap.pinned_bytes(a, before, size) && before);
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < count; ++i) {
        CHECK(heap.read_primitive_bits(item, sample.type, i, value) && !value);
        CHECK(heap.write_primitive_bits(item, sample.type, i, sample.bits[i]));
    }
    value = 123;
    CHECK(!heap.read_primitive_bits(item, sample.type, count, value) && value == 123);
    CHECK(!heap.write_primitive_bits(item, sample.type, SIZE_MAX, 0));
    // Rehash the object table with outstanding borrows, including empty arrays.
    for (int i = 0; i < 200; ++i) {
        CHECK(heap.allocate(4));
    }
    CHECK(heap.collect_generation(0) && heap.release(a));
    collect(heap, incremental);
    CHECK(heap.live_count() == 1);
    for (std::size_t i = 0; i < count; ++i) {
        CHECK(heap.read_primitive_bits(item, sample.type, i, value) && value == sample.bits[i]);
    }
    const auto other = heap.allocate_primitive_array(sample.type, count);
    const auto clone = heap.retain(other, RootKind::Pinned);
    const std::uint8_t* address = nullptr;
    const std::uint8_t* different = nullptr;
    std::size_t current = 0, other_size = 0;
    CHECK(heap.pinned_bytes(b, address, current) && current == size);
    CHECK(heap.pinned_bytes(clone, different, other_size) && other_size == size);
    std::printf("pin %zu %zu %d %d %d %d ", id, size, target(heap, weak) == item,
                address != nullptr, address == before, address != different);
    if (!size) {
        Frame frame(heap, 1);
        CHECK(!frame.set_byref(0, {item, 0}));
        std::putchar('-');
    }
    for (std::size_t i = 0; i < size; ++i) {
        std::printf("%02X", static_cast<unsigned>(address[i]));
    }
    std::putchar('\n');
    CHECK(heap.release(clone));
    const auto replacement = heap.allocate_primitive_array(Element::Byte, 1);
    CHECK(heap.write_primitive_bits(replacement, Element::Byte, 0, 0xa5));
    CHECK(heap.set_handle_target(b, replacement));
    const auto replacement_weak = heap.retain(replacement, RootKind::Weak);
    collect(heap, incremental);
    CHECK(heap.pinned_bytes(b, address, size) && size == 1);
    std::printf("replace %d %d %u\n", target(heap, weak) != 0, target(heap, replacement_weak) != 0,
                static_cast<unsigned>(address[0]));
    CHECK(heap.release(b));
    collect(heap, incremental);
    std::printf("free %d\n", target(heap, replacement_weak) != 0);
    CHECK(!heap.live_count() && heap.release(weak) && heap.release(replacement_weak));
}

void negative() {
    Heap heap;
    CHECK(!heap.allocate_primitive_array(Element::None, 0));
    CHECK(!heap.allocate_primitive_array(static_cast<Element>(255), 2));
    CHECK(!heap.allocate_primitive_array(Element::Double, SIZE_MAX));
    CHECK(!heap.allocate_primitive_array(Element::UInt16, 32u * 1024 * 1024 + 1));
    const auto bytes = heap.allocate_primitive_array(Element::Byte, 8);
    const auto booleans = heap.allocate_primitive_array(Element::Boolean, 1);
    const auto floats = heap.allocate_primitive_array(Element::Single, 2);
    CHECK(!heap.write_primitive_bits(bytes, Element::SByte, 0, 2));
    CHECK(!heap.write_primitive_bits(bytes, Element::Byte, 0, 256));
    CHECK(!heap.write_primitive_bits(booleans, Element::Boolean, 0, 2));
    CHECK(!heap.write_primitive_bits(floats, Element::Int32, 0, 1));
    CHECK(!heap.write_i32(floats, 0, 1) && !heap.write_ref(bytes, 0, floats));
    CHECK(!heap.register_finalizer(bytes, 42));
    std::uint32_t length = 17;
    CHECK(!heap.i32_array_length(floats, length) && length == 17);
    const auto integers = heap.allocate_i32_array(2);
    CHECK(heap.write_primitive_bits(integers, Element::Int32, 1, UINT32_MAX));
    std::int32_t number = 0;
    CHECK(heap.read_i32(integers, 4, number) && number == -1);
    CHECK(heap.write_i32(integers, 0, -2));
    std::uint64_t bits = 0;
    CHECK(heap.read_primitive_bits(integers, Element::Int32, 0, bits) && bits == 0xfffffffe);
    const auto owner = heap.allocate_primitive_array(Element::UInt64, 1);
    CHECK(heap.write_primitive_bits(owner, Element::UInt64, 0, integers));
    const auto handle = heap.allocate_handle(owner, RootKind::Pinned);
    CHECK(handle.id && heap.collect() && heap.live_count() == 1 && !heap.alive(integers));
    CHECK(!heap.read_primitive_bits(integers, Element::Int32, 0, bits) && bits == 0xfffffffe);
    CHECK(heap.release(handle) && heap.collect() && heap.live_count() == 0);
}

}  // namespace

int main() {
    negative();
    for (bool incremental : {false, true}) {
        for (std::size_t id = 0; id < sizeof(samples) / sizeof(samples[0]); ++id) {
            run(id, 3, incremental);
            run(id, 0, incremental);
        }
        Heap heap;
        for (int count : {0, 3}) {
            const auto refs = heap.allocate_ref_array(count);
            CHECK(refs && !heap.allocate_handle(refs, RootKind::Pinned).id);
            std::printf("reject %d denied\n", count);
        }
    }
}
