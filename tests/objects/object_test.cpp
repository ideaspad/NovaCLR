#include "vm/objects/execute.h"

#include "bcl/net10/corelib.h"
#include "gc/heap.h"
#include "metadata/image.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>

namespace {

using namespace novaclr;
namespace net = bcl::net10;

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "C03 failed at line %d: %s\n", __LINE__, #expr); \
        std::exit(EXIT_FAILURE); \
    } \
} while (false)

std::vector<uint8_t> read_image(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = file.tellg();
    CHECK(size > 0 && size <= UINT32_MAX);
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    CHECK(file.seekg(0).read(reinterpret_cast<char*>(bytes.data()), size));
    return bytes;
}

const metadata::Method& find_method(const metadata::Image& image, const char* type, const char* name) {
    const metadata::Method* found = nullptr;
    for (const auto& method : image.methods) {
        if (method.type == type && method.name == name) {
            CHECK(found == nullptr);
            found = &method;
        }
    }
    CHECK(found != nullptr);
    return *found;
}

void check_refused(const vm::objects::Result& result, const gc::Heap& heap, int32_t status) {
    CHECK(result.status == status && result.reason);
    CHECK(result.allocations == 0 && result.stores == 0 && result.steps == 0);
    CHECK(heap.live_count() == 0 && heap.frame_depth() == 0);
}

void check_execution(const net::CoreLib& core, gc::Heap& heap, const metadata::Image& image,
                     uint32_t entry, int32_t argument, int32_t expected) {
    const auto collections = heap.stats().full;
    const auto result = vm::objects::execute(core, heap, image, entry, argument, 1000, true);
    if (result.status) {
        std::fprintf(stderr, "C03 status %d token %08x IL+%u %s\n", static_cast<int>(result.status),
                     static_cast<unsigned>(result.token), static_cast<unsigned>(result.il_offset),
                     result.reason ? result.reason : "missing diagnostic");
    }
    CHECK(result.status == 0 && result.value == expected);
    CHECK(result.allocations == 1 && result.base_calls == 1 && result.scalar_calls == 1);
    CHECK(result.stores == 1 && result.loads == 1);
    CHECK(heap.stats().full >= collections + 6);  // Allocation and five call sites.
    CHECK(heap.frame_depth() == 0 && heap.live_count() == 1);
    CHECK(heap.collect() && heap.live_count() == 0);
}

void test_object_execution(const std::vector<uint8_t>& probe, const std::vector<uint8_t>& runtime) {
    const auto image = metadata::parse_image(probe.data(), probe.size());
    const metadata::Method* entry = nullptr;
    CHECK(metadata::resolve_method(image, "Probe", "ViaField", "i32(i32)", entry) == 0);
    const uint32_t token = entry->token;
    gc::Heap heap;
    heap.set_stress(true);
    net::CoreLib core;
    check_refused(vm::objects::execute(core, heap, image, token, -2), heap, 5);
    CHECK(core.activate(runtime.data(), runtime.size(), 32) != net::Error::None);
    check_refused(vm::objects::execute(core, heap, image, token, -2), heap, 5);
    auto profile = net::win_x64_profile();
    profile.bindings.clear();
    CHECK(core.activate(runtime.data(), runtime.size(), 64, profile) != net::Error::None);
    check_refused(vm::objects::execute(core, heap, image, token, -2), heap, 5);
    CHECK(core.activate(runtime.data(), runtime.size()) == net::Error::None);

    // Break the final getter. All reachable code must be verified before newobj,
    // including code that runs only after an otherwise valid field write.
    const auto& getter = find_method(image, "Meter", "get_Value");
    CHECK(getter.il_size >= 6 && probe[getter.il_offset] == 0x02 && probe[getter.il_offset + 1] == 0x7b);
    auto bad = probe;
    std::fill_n(bad.data() + getter.il_offset + 2, 4, uint8_t{0});
    const auto broken = metadata::parse_image(bad.data(), bad.size());
    const auto rejected = vm::objects::execute(core, heap, broken, token, 4);
    check_refused(rejected, heap, 3);
    CHECK(rejected.token == getter.token && rejected.il_offset == 1);

    const auto& ctor = find_method(image, "Meter", ".ctor");
    CHECK(ctor.il_size >= 6 && probe[ctor.il_offset] == 0x02 && probe[ctor.il_offset + 1] == 0x28);
    bad = probe;
    bad[ctor.il_offset] = 0x16;  // ldc.i4.0 in place of uninitialized this.
    const auto bad_ctor = metadata::parse_image(bad.data(), bad.size());
    const auto uninitialized = vm::objects::execute(core, heap, bad_ctor, token, 4);
    check_refused(uninitialized, heap, 3);
    CHECK(uninitialized.token == ctor.token && uninitialized.il_offset == 0);

    // Stop inside the scalar callee. The caller's live object must be released
    // when all frames unwind, and the next invocation must be independent.
    const auto& clamp = find_method(image, "Probe", "Clamp");
    const auto exhausted = vm::objects::execute(core, heap, image, token, 4, 12, true);
    CHECK(exhausted.status == 7 && exhausted.steps == 12 && exhausted.token == clamp.token);
    CHECK(exhausted.allocations == 1 && exhausted.scalar_calls == 1 && exhausted.stores == 0);
    CHECK(heap.frame_depth() == 0 && heap.collect() && heap.live_count() == 0);

    check_execution(core, heap, image, token, -2, 0);
    check_execution(core, heap, image, token, 4, 4);
    check_execution(core, heap, image, token, 11, 10);

    // Rebind the cap by changing only the setter's ldc.i4.s operand.
    const auto& setter = find_method(image, "Meter", "set_Value");
    CHECK(setter.il_size >= 4 && probe[setter.il_offset + 2] == 0x1f && probe[setter.il_offset + 3] == 10);
    auto changed = probe;
    changed[setter.il_offset + 3] = 6;
    const auto variant = metadata::parse_image(changed.data(), changed.size());
    check_execution(core, heap, variant, token, 11, 6);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 3);
    try {
        test_object_execution(read_image(argv[1]), read_image(argv[2]));
    } catch (const novaclr::metadata::ParseError& error) {
        std::fprintf(stderr, "C03 file offset %zu %s\n", error.offset, error.reason);
        return EXIT_FAILURE;
    }
    std::puts("TASK-005/006 C03 object execution OK");
    return 0;
}
