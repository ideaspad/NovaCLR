#include "vm/dispatch/dispatch.h"

#include "metadata/pe.h"
#include "metadata/tables.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string_view>
#include <vector>

#if defined(NOVACLR_DISPATCH_DIAGNOSTIC)
#include <chrono>
#if defined(NOVACLR_DISPATCH_ALLOCATIONS)
#include "allocation_probe.h"
#endif
#endif

namespace {

using namespace novaclr;
using vm::dispatch::Kind;
using vm::dispatch::Site;

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "dispatch failed at line %d: %s\n", __LINE__, #expr); \
        std::exit(EXIT_FAILURE); \
    } \
} while (false)

std::vector<uint8_t> read(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = file.tellg();
    CHECK(size > 0 && size <= UINT32_MAX);
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    CHECK(file.seekg(0).read(reinterpret_cast<char*>(bytes.data()), size));
    return bytes;
}

uint32_t type(const metadata::Tables& tables, std::string_view name) {
    for (uint32_t rid = 1; rid <= tables.count(2); ++rid) {
        if (tables.string(tables.get(2, rid, 1)) == name) {
            return 0x02000000u | rid;
        }
    }
    std::exit(EXIT_FAILURE);
}

template<class F>
void rejected(int32_t status, F bind) {
    try {
        bind();
    } catch (const ir::Error& error) {
        CHECK(error.status == status && error.reason);
        return;
    }
    CHECK(false);
}

void exercise(const char* dll, const char* runtime, std::string_view order) {
    const auto bytes = read(dll);
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const metadata::Tables tables{metadata::PeView(image.bytes)};
    const uint32_t base = type(tables, "Base");
    const uint32_t child = type(tables, "Child");
    const uint32_t alternative = type(tables, "Alternative");
    const auto token = [&](std::string_view owner, std::string_view method_name) {
        uint32_t value = 0;
        for (const auto& method : image.methods) {
            if (method.type == owner && method.name == method_name) {
                CHECK(!value);
                value = method.token;
            }
        }
        CHECK(value);
        return value;
    };

    const uint32_t direct = token("Sites", "Direct");
    const uint32_t virt = token("Sites", "Virtual");
    const uint32_t iface = token("Sites", "Interface");
    const uint32_t delegate = token("Sites", "Delegate");
    const uint32_t factory = token("Sites", "Capture");
    const uint32_t pack = token("Sites", "Pack");
    const uint32_t unpack = token("Sites", "Unpack");
    bcl::net10::CoreLib core;
    rejected(5, [&] { Site::bind(core, image, Kind::Direct, direct); });
    const auto implementation = read(runtime);
    CHECK(core.activate(implementation.data(), implementation.size()) == bcl::net10::Error::None);

    rejected(4, [&] { Site::bind(core, image, Kind::Virtual, virt, 0, {alternative}); });
    rejected(4, [&] { Site::bind(core, image, Kind::Interface, iface, 0, {base}); });
    rejected(4, [&] { Site::bind(core, image, Kind::Interface, iface, 0, {child, child}); });
    rejected(5, [&] { Site::bind(core, image, Kind::Delegate, delegate, direct); });
    // Change only the unbox.any type operand; do not run an invalid plan.
    auto changed = bytes;
    const auto& method = image.methods[(unpack & 0xffffffu) - 1];
    CHECK(method.il_size >= 6 && changed[method.il_offset + 1] == 0xa5);
    changed[method.il_offset + 5] = 2;  // TypeDef, not the box instruction's TypeRef.
    const auto bad = metadata::parse_image(changed.data(), changed.size());
    rejected(4, [&] { Site::bind(core, bad, Kind::Box, unpack, pack); });

    // A valid MethodDef with an instance signature is not a static delegate target.
    changed = bytes;
    const auto& capture = image.methods[(factory & 0xffffffu) - 1];
    CHECK(capture.il_size >= 7 && changed[capture.il_offset + 1] == 0xfe &&
          changed[capture.il_offset + 2] == 0x06);
    const uint32_t instance = token("Child", "Run");
    for (unsigned i = 0; i < 4; ++i) {
        changed[capture.il_offset + 3 + i] = static_cast<uint8_t>(instance >> (8 * i));
    }
    const auto wrong_target = metadata::parse_image(changed.data(), changed.size());
    rejected(5, [&] { Site::bind(core, wrong_target, Kind::Delegate, delegate, factory); });

    const auto direct_site = Site::bind(core, image, Kind::Direct, direct);
    const auto virtual_site = Site::bind(core, image, Kind::Virtual, virt, 0, {base, child});
    const auto interface_site = Site::bind(core, image, Kind::Interface, iface, 0, {child, alternative});
    const auto delegate_site = Site::bind(core, image, Kind::Delegate, delegate, factory);
    const auto box_site = Site::bind(core, image, Kind::Box, unpack, pack);

    gc::Heap heap;
    const auto missing = virtual_site.invoke(heap, 0, 9);
    const auto unrelated = interface_site.invoke(heap, base, 9);
    CHECK(missing.status == 6 && missing.target_entries == 0);
    CHECK(unrelated.status == 4 && unrelated.target_entries == 0);
    const auto inherited = virtual_site.invoke(heap, base, 9);
    const auto alternate = interface_site.invoke(heap, alternative, 9);
    CHECK(inherited.status == 0 && inherited.target == token("Targets", "Plus") && inherited.value == 26);
    CHECK(alternate.status == 0 && alternate.target == token("Targets", "Minus") && alternate.value == 4);
    CHECK(inherited.implementation == token("Base", "Run") && inherited.target_entries == 1);
    CHECK(alternate.implementation == token("Alternative", "Run") && alternate.target_entries == 1);
    CHECK(heap.live_count() == 0);

    struct Case {
        const char* name;
        const Site& site;
        uint32_t receiver;
        uint32_t implementation;
        uint32_t scalar;
        int32_t (*expected)(int32_t);
        bool box;
    };
    const uint32_t run = token("Child", "Run");
    const uint32_t plus = token("Targets", "Plus");
    const uint32_t times = token("Targets", "Times");
    const uint32_t mask = token("Targets", "Mask");
    const Case cases[] = {
        {"direct", direct_site, 0, plus, plus, [](int32_t x) { return x + 17; }, false},
        {"virtual", virtual_site, child, run, times, [](int32_t x) { return x * 3; }, false},
        {"interface", interface_site, child, run, times, [](int32_t x) { return x * 3; }, false},
        {"delegate", delegate_site, 0, token("Unary", "Invoke"), token("Targets", "Toggle"),
            [](int32_t x) { return x ^ 42; }, false},
        {"box", box_site, 0, mask, mask, [](int32_t x) { return x & 255; }, true}
    };

    constexpr uint32_t count = 262144;
#if defined(NOVACLR_DISPATCH_DIAGNOSTIC)
    // A single untimed allocation probe runs in a different executable.
    // Timings are taken with the normal operator new and unchanged allocator.
    CHECK(order.size() % 5 == 0 && !order.empty() && order.size() <= 20);
    for (const char digit : order) {
        CHECK(digit >= '0' && digit <= '4');
        const auto& test = cases[digit - '0'];
#if defined(NOVACLR_DISPATCH_ALLOCATIONS)
        const uint64_t before = requested_bytes;
#else
        const auto before = std::chrono::steady_clock::now();
#endif
#else
    CHECK(order.empty());
    for (const auto& test : cases) {
#endif
        int64_t sum = 0;
        uint32_t entries = 0;
        uint32_t boxes = 0;
        uint64_t payload = 0;
        const auto reclaimed = heap.stats().reclaimed;
        const auto collections = heap.stats().full;
        for (uint32_t i = 0; i < count; ++i) {
            const int32_t operand = static_cast<int32_t>(i) - 131072;
            const auto result = test.site.invoke(heap, test.receiver, operand, (i % 1024) == 0);
            CHECK(!result.status && result.value == test.expected(operand));
            CHECK(result.implementation == test.implementation && result.target == test.scalar);
            CHECK(result.target_entries == 1 && result.boxes == (test.box ? 1u : 0u));
            CHECK(heap.frame_depth() == 0);
            sum += result.value;
            entries += result.target_entries;
            boxes += result.boxes;
            payload += result.payload_bytes;
        }
#if defined(NOVACLR_DISPATCH_DIAGNOSTIC)
#if defined(NOVACLR_DISPATCH_ALLOCATIONS)
        const uint64_t metric = requested_bytes - before;
#else
        const auto elapsed = std::chrono::steady_clock::now() - before;
        const auto metric = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
#endif
#endif
        CHECK(payload == sizeof(int32_t) * boxes);
        CHECK(heap.stats().full - collections == (test.box ? count / 1024 : 0));
        CHECK(heap.collect() && heap.live_count() == 0);
        CHECK(heap.stats().reclaimed - reclaimed == boxes);
#if defined(NOVACLR_DISPATCH_DIAGNOSTIC)
        std::printf("%s %u %u %lld %llu %llu\n", test.name, static_cast<unsigned>(entries),
                    static_cast<unsigned>(boxes), static_cast<long long>(sum),
                    static_cast<unsigned long long>(payload), static_cast<unsigned long long>(metric));
#else
        std::printf("%s %u %u %lld\n", test.name, static_cast<unsigned>(entries),
                    static_cast<unsigned>(boxes), static_cast<long long>(sum));
#endif
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
#if defined(NOVACLR_DISPATCH_DIAGNOSTIC)
        CHECK(argc == 4);
        exercise(argv[1], argv[2], argv[3]);
#else
        CHECK(argc == 3);
        exercise(argv[1], argv[2], {});
#endif
    } catch (const novaclr::ir::Error& error) {
        std::fprintf(stderr, "dispatch token %08x IL+%u %s\n", static_cast<unsigned>(error.token),
                     static_cast<unsigned>(error.il_offset), error.reason);
        return EXIT_FAILURE;
    } catch (const novaclr::metadata::ParseError& error) {
        std::fprintf(stderr, "dispatch file offset %zu %s\n", error.offset, error.reason);
        return EXIT_FAILURE;
    }
    return 0;
}
