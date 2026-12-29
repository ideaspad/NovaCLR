#include "novaclr.h"
#include "host/invoke.h"
#include "metadata/image.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace {

using Bytes = std::vector<uint8_t>;
using Results = std::array<int32_t, 4>;
constexpr Results sentinels{1001, 1002, 1003, 1004};

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "batch test failed at line %d: %s\n", __LINE__, #expr); \
        std::exit(EXIT_FAILURE); \
    } \
} while (0)

struct Probe {
    uint64_t context = 0;
    uint64_t assembly = 0;
    uint64_t clamp = 0;
    uint64_t extension = 0;

    explicit Probe(const Bytes& bytes) {
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
        CHECK(bytes.size() <= UINT32_MAX);
        CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()),
                           &assembly) == 0);
        CHECK(novaclr_resolve(context, assembly, "Probe", "Clamp", "i32(i32,i32)", &clamp) == 0);
        CHECK(novaclr_resolve(context, assembly, "Probe", "ViaExtension", "i32(i32)",
                              &extension) == 0);
    }

    Probe(const Probe&) = delete;
    Probe& operator=(const Probe&) = delete;
    ~Probe() { CHECK(novaclr_destroy(context) == 0); }
};

std::string diagnostic() {
    uint32_t size = 0;
    CHECK(novaclr_diagnostic(nullptr, 0, &size) == 0 && size > 1);
    std::vector<char> message(size);
    CHECK(novaclr_diagnostic(message.data(), size, &size) == 0);
    CHECK(size == message.size() && message.back() == '\0');
    return message.data();
}

void check_location(const char* row, const char* offset, const char* method) {
    const auto message = diagnostic();
    if (message.find(row) == std::string::npos || message.find(offset) == std::string::npos ||
        message.find(method) == std::string::npos) {
        std::fprintf(stderr, "expected %s%s %s, got %s\n", row, offset, method, message.c_str());
        std::exit(EXIT_FAILURE);
    }
}

void check_arguments(const Probe& probe) {
    Results out = sentinels;
    const uint64_t ctx = probe.context;
    const uint64_t method = probe.extension;
    const int32_t args[] = {-1, 4, 11, 2, 3, 4, 5, 6};
    CHECK(novaclr_invoke_i32_batch(ctx, method, args, 1, 4, nullptr) == 2);
    CHECK(novaclr_invoke_i32_batch(ctx, method, nullptr, 1, 4, out.data()) == 2);
    CHECK(novaclr_invoke_i32_batch(ctx, method, nullptr, 0, 4, out.data()) == 2);
    CHECK(novaclr_invoke_i32_batch(ctx, method, args, 2, 4, out.data()) == 2);
    CHECK(novaclr_invoke_i32_batch(ctx, probe.assembly, args, 1, 4, out.data()) == 2);
    CHECK(novaclr_invoke_i32_batch(0, method, args, 1, 4, out.data()) == 2);
    CHECK(out == sentinels);
    const auto owner_message = diagnostic();
    CHECK(owner_message.find("row=") == std::string::npos);
    std::thread worker([&] {
        CHECK(novaclr_invoke_i32_batch(ctx, method, args, 1, 4, out.data()) == 8);
        CHECK(diagnostic().find("row=") == std::string::npos);
    });
    worker.join();
    CHECK(out == sentinels && diagnostic() == owner_message);
    CHECK(novaclr_invoke_i32_batch(ctx, method, args, 1, 4, out.data()) == 0);
    CHECK(out == Results({0, 4, 10, 2}));
}

struct Observation {
    const Probe& probe;
    const Results& out;
    unsigned entries = 0;
};

void observe(void* user, const novaclr::metadata::Method&, uint32_t depth) noexcept {
    auto& state = *static_cast<Observation*>(user);
    CHECK(depth == 1 && state.out == sentinels);
    ++state.entries;
    const int32_t args[] = {7, 8};
    int32_t nested = 99;
    CHECK(novaclr_invoke_i32_batch(state.probe.context, state.probe.clamp, args, 2, 1,
                                   &nested) == 8 && nested == 99);
    CHECK(novaclr_destroy(state.probe.context) == 8);
}

void check_budget(const Probe& probe) {
    // A negative x takes exactly five instructions. Each row gets a fresh budget.
    int32_t args[] = {-1, 10, -2, 10, -3, 10, -4, 10};
    Results out = sentinels;
    Observation observation{probe, out};
    novaclr::interp::Options options;
    options.budget = 5;
    options.user = &observation;
    options.on_enter = observe;
    CHECK(novaclr::host::invoke_batch(probe.context, probe.clamp, args, 2, 4, out.data(),
                                       options) == 0);
    CHECK(observation.entries == 4 && out == Results{});
    args[4] = 4;
    out = sentinels;
    observation.entries = 0;
    CHECK(novaclr::host::invoke_batch(probe.context, probe.clamp, args, 2, 4, out.data(),
                                       options) == 7);
    CHECK(observation.entries == 3 && out == sentinels);
    check_location("row=2 ", "IL_0008", "Clamp");
    CHECK(novaclr_invoke_i32_batch(probe.context, probe.clamp, args, 2, 4, out.data()) == 0);
    CHECK(out == Results({0, 0, 4, 0}));
}

// Preserve each method's original header and byte length. Pad the entry with nops.
void replace_body(Bytes& bytes, const novaclr::metadata::Image& image, const char* type,
                  const char* name, const char* signature, const Bytes& code) {
    const novaclr::metadata::Method* method = nullptr;
    CHECK(novaclr::metadata::resolve_method(image, type, name, signature, method) == 0);
    CHECK(method && method->il_offset <= bytes.size());
    CHECK(method->il_size <= bytes.size() - method->il_offset && method->il_size >= code.size());
    auto* start = bytes.data() + method->il_offset;
    const size_t padding = method->il_size - code.size();
    std::fill_n(start, padding, uint8_t{0});
    std::copy(code.begin(), code.end(), start + padding);
}

void check_runtime_failure(const novaclr::metadata::Image& image) {
    Bytes bytes = image.bytes;
    // ViaExtension calls get_Capped, now computing 42 / x. Two later rows divide by zero.
    replace_body(bytes, image, "Limits", "get_Capped", "i32(i32)",
                 {0x1f, 42, 0x02, 0x5b, 0x00, 0x00, 0x00, 0x00, 0x2a});
    const Probe probe(bytes);
    std::array<int32_t, 5> overlap{2, 7, 0, 0, 99};
    const auto original = overlap;
    CHECK(novaclr_invoke_i32_batch(probe.context, probe.extension, overlap.data(), 1, 4,
                                   overlap.data() + 1) == 6);
    CHECK(overlap == original);
    check_location("row=2 ", "IL_0003", "get_Capped");
    const auto message = diagnostic();
    CHECK(message.find("DivideByZeroException") != std::string::npos);
    overlap[2] = -3;
    overlap[3] = 1;
    CHECK(novaclr_invoke_i32_batch(probe.context, probe.extension, overlap.data(), 1, 4,
                                   overlap.data() + 1) == 0);
    CHECK(overlap[0] == 2 && overlap[1] == 21 && overlap[2] == 6 &&
          overlap[3] == -14 && overlap[4] == 42);
    CHECK(diagnostic() == message);
}

void check_zero_args_and_invalid_il(const novaclr::metadata::Image& image) {
    Bytes bytes = image.bytes;
    replace_body(bytes, image, "Program", "Main", "i32()", {0x1f, 42, 0x2a});
    // Invalid branch into its own displacement, rejected before the first row.
    replace_body(bytes, image, "Probe", "ViaExtension", "i32(i32)",
                 {0x2b, 0xff, 0x00, 0x00, 0x00, 0x02, 0x2a});
    const Probe probe(bytes);
    Results out = sentinels;
    const int32_t args[] = {1, 2, 3, 4};
    CHECK(novaclr_invoke_i32_batch(probe.context, probe.extension, args, 1, 4, out.data()) == 3);
    CHECK(out == sentinels);
    check_location("row=0 ", "IL_0000", "ViaExtension");
    uint64_t method = 0;
    CHECK(novaclr_resolve(probe.context, probe.assembly, "Program", "Main", "i32()", &method) == 0);
    CHECK(novaclr_invoke_i32_batch(probe.context, method, nullptr, 0, 4, out.data()) == 0);
    CHECK(out == Results({42, 42, 42, 42}));
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    std::ifstream file(argv[1], std::ios::binary);
    CHECK(file);
    const Bytes bytes{std::istreambuf_iterator<char>(file), {}};
    const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
    {
        const Probe probe(bytes);
        check_arguments(probe);
        check_budget(probe);
    }
    check_runtime_failure(image);
    check_zero_args_and_invalid_il(image);
    std::puts("TASK-010 batch atomicity and failures OK");
}
