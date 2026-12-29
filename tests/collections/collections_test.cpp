#include "vm/collections/collections.h"

#include "ir/program.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string_view>

namespace {

using namespace novaclr;
using namespace novaclr::vm::collections;
using Clock = std::chrono::steady_clock;

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "failure line %d: %s\n", __LINE__, #condition); std::exit(1); \
} } while (false)

std::vector<uint8_t> read(const char* path) {
    std::ifstream file(path, std::ios::binary);
    CHECK(file);
    return {std::istreambuf_iterator<char>(file), {}};
}

const metadata::Method& find(const metadata::Image& image, std::string_view name) {
    for (const auto& method : image.methods) {
        if (method.type == "Cases" && method.name == name) {
            return method;
        }
    }
    std::exit(1);
}

void correctness(const Profile& profile, const metadata::Image& image) {
    gc::Heap heap;
    heap.set_stress(true);
    const auto verify = [&](const char* name, std::initializer_list<int32_t> inputs) {
        Site site(profile, image, find(image, name).token, heap);
        for (int32_t input : inputs) {
            const auto result = site.invoke(input);
            if (result.status == 0) {
                std::printf("%d ", result.value);
            } else {
                CHECK(result.status == 6 && result.reason);
                std::printf("%s ", result.reason);
            }
            CHECK(!heap.frame_depth() && heap.collect());
        }
        std::puts("");
    };
    verify("ListAt", {0, 1, 2, 3, -1, 4});
    verify("Lookup", {0, 28, 7, -1, 13});
    verify("Duplicate", {4});
    verify("At", {0, 1, 2, 3, 4, 5, -1, 6});
    verify("Scan", {0, 97, -1});
    CHECK(heap.collect() && !heap.live_count());
    bool rejected = false;
    try {
        Site unsupported(profile, image, find(image, "Unsupported").token, heap);
    } catch (const ir::Error& error) {
        rejected = error.status == 5;
    }
    CHECK(rejected && !heap.live_count());
    // Corrupt independent copies at known compiler boundaries. A branch
    // into a literal operand must fail before any literal is materialized.
    const auto invalid = [&](const char* name, uint32_t delta, uint8_t byte) {
        auto copy = image;
        const auto& method = find(copy, name);
        CHECK(delta < method.il_size);
        copy.bytes[method.il_offset + delta] = byte;
        bool failed = false;
        try {
            Site site(profile, copy, method.token, heap);
        } catch (const ir::Error& error) {
            failed = error.status == 3;
        }
        CHECK(failed && !heap.live_count() && !heap.frame_depth());
    };
    const auto& scan_method = find(image, "Scan");
    CHECK(image.bytes[scan_method.il_offset + 4] == 0x2b);
    invalid("Scan", 5, 5);  // br.s to offset 11, inside ldstr
    invalid("At", 4, 0x01); // invalid #US token
    {
        auto copy = image;
        const auto& method = find(copy, "ListAt");
        CHECK(copy.bytes[method.il_offset] == 0x1a);
        copy.bytes[method.il_offset] = 0x17;  // capacity one, four appends
        Site small(profile, copy, method.token, heap);
        const auto result = small.invoke(0);
        CHECK(result.status == 5 && result.additions == 1);
        CHECK(heap.collect() && !heap.live_count() && !heap.frame_depth());
    }
    {
        Site scan(profile, image, find(image, "Scan").token, heap);
        const auto limit = scan.invoke(0, 10);
        CHECK(limit.status == 7 && limit.steps == 10 && !heap.frame_depth());
        const auto recovered = scan.invoke(0);
        CHECK(!recovered.status && recovered.value == -1782905263 && recovered.char_reads == 6);
    }
    CHECK(heap.collect() && !heap.live_count());
}

int64_t elapsed(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

void measure(const Profile& profile, const metadata::Image& image, const char* name,
             int32_t argument, int32_t expected, uint32_t objects, uint32_t chars) {
    gc::Heap heap;
    const auto token = find(image, name).token;
    const auto start = Clock::now();
    Site site(profile, image, token, heap);
    const auto bind_ns = elapsed(start);
    const auto cold = Clock::now();
    const auto first = site.invoke(argument);
    const auto first_ns = elapsed(cold);
    CHECK(!first.status && first.value == expected && first.char_reads == chars);
    CHECK(first.allocations == (chars ? 1 : objects));
    CHECK(heap.collect());
    constexpr uint32_t calls = 4096;
    int64_t sum = 0;
    uint64_t payload = 0;
    const auto steady = Clock::now();
    for (uint32_t i = 0; i < calls; ++i) {
        const auto result = site.invoke(argument);
        CHECK(result.status == 0 && result.allocations == objects && result.char_reads == chars);
        CHECK(result.additions == (chars ? 0u : 4u));
        sum += result.value;
        payload += result.payload_bytes;
    }
    const auto ns = elapsed(steady);
    CHECK(sum == int64_t{expected} * calls && !heap.frame_depth());
    CHECK(heap.collect() && heap.live_count() == (chars ? 1u : 0u));
    std::printf("%s %lld %lld %u %u %u %lld %u %llu %lld\n", name,
                static_cast<long long>(bind_ns), static_cast<long long>(first_ns),
                first.allocations, first.payload_bytes, calls, static_cast<long long>(ns),
                objects, static_cast<unsigned long long>(payload), static_cast<long long>(sum));
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 3);
    try {
        const auto dll = read(argv[1]);
        const auto image = metadata::parse_image(dll.data(), dll.size());
        auto bytes = read(argv[2]);
        const Profile profile(bytes);
        CHECK(profile.active());
        bytes.at(0) ^= 1;
        CHECK(!Profile(bytes).active());
        correctness(profile, image);
        measure(profile, image, "ListAt", 3, 901, 2, 0);
        measure(profile, image, "Lookup", 28, -2, 3, 0);
        measure(profile, image, "Scan", 97, -1594394126, 0, 6);
        return 0;
    } catch (const ir::Error& error) {
        std::fprintf(stderr, "%d %08x IL=%04x %s\n", error.status, error.token,
                     error.il_offset, error.reason);
    } catch (const metadata::ParseError& error) {
        std::fprintf(stderr, "%d offset=%zu %s\n", error.status, error.offset, error.reason);
    }
    return 1;
}
