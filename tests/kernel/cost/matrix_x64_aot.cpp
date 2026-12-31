// Win-x64 Release static AOT benchmark driver for tests/kernel/cost/matrix.py.
// Compiled separately per AOT cell with -DCELL_KIND=1|2|3 and -DPACKAGE_ID=<id>
// alongside the generated.cpp emitted by ncr_aot.exe.
#define linked_package bench_generated_package
#include "generated.cpp"
#undef linked_package

#include <novaclr/api.h>

#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>

namespace novaclr::aot {
namespace {

std::uint64_t g_entries = 0;
std::uint64_t g_resumes = 0;

Action observed_entry(std::uint64_t* slots, std::uint32_t count, std::uint32_t resume,
                      void* user, Charge charge) noexcept {
    const auto action = bench_generated_package()->symbols[0].entry(slots, count, resume, user, charge);
    if (resume) {
        ++g_resumes;
    } else {
        ++g_entries;
    }
    return action;
}

}  // namespace

const StaticPackage* linked_package() noexcept {
    static StaticSymbol rows[4096];
    static StaticImage files[64];
    static StaticPackage view;
    const auto* original = bench_generated_package();
    if (!original || !original->symbol_count || original->symbol_count > 4096 ||
        !original->image_count || original->image_count > 64) {
        return nullptr;
    }
    view = *original;
    for (std::uint32_t i = 0; i < original->symbol_count; ++i) {
        rows[i] = original->symbols[i];
    }
    for (std::uint32_t i = 0; i < original->image_count; ++i) {
        files[i] = original->images[i];
    }
    rows[0].entry = observed_entry;
    view.symbols = rows;
    view.images = files;
    return &view;
}

}  // namespace novaclr::aot

namespace {

#define CHECK(expr)                                                               \
    do {                                                                          \
        if (!(expr)) {                                                            \
            std::fprintf(stderr, "matrix_x64_aot.cpp:%d: %s\n", __LINE__, #expr); \
            std::exit(1);                                                         \
        }                                                                         \
    } while (0)

NCR_Bytes text(const char* value) {
    return NCR_Bytes{reinterpret_cast<const std::uint8_t*>(value),
                     static_cast<std::uint32_t>(std::strlen(value))};
}

std::int64_t now_ticks() {
    LARGE_INTEGER t{};
    CHECK(QueryPerformanceCounter(&t));
    return t.QuadPart;
}

std::vector<std::uint8_t> read_file(const char* path) {
    FILE* file = nullptr;
    CHECK(fopen_s(&file, path, "rb") == 0 && file != nullptr);
    CHECK(std::fseek(file, 0, SEEK_END) == 0);
    const long length = std::ftell(file);
    CHECK(length > 0 && std::fseek(file, 0, SEEK_SET) == 0);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    CHECK(std::fread(bytes.data(), 1, bytes.size(), file) == bytes.size());
    CHECK(std::fclose(file) == 0);
    return bytes;
}

NCR_Handle load_pe(const NCR_ApiR3* r3, NCR_Handle context, const char* path, bool framework) {
    auto bytes = read_file(path);
    const NCR_Bytes view{bytes.data(), static_cast<std::uint32_t>(bytes.size())};
    NCR_Handle image = 0;
    const NCR_Status status = framework ? r3->load_framework(context, view, &image)
                                        : r3->base.load(context, view, &image);
    std::memset(bytes.data(), 0, bytes.size());
    CHECK(status == NCR_OK && image != 0);
    return image;
}

struct BatchOut {
    std::uint32_t calls;
    std::int64_t ticks;
    std::int64_t sum;
    std::uint64_t entries;
    std::uint64_t resumes;
};

BatchOut run_clamp_batch(const NCR_ApiR1* r1, NCR_Handle ctx, NCR_Handle method, std::uint32_t count) {
    static constexpr std::int32_t inputs[8] = {INT32_MIN, -1, 0, 1, 4, 10, 11, INT32_MAX};
    static constexpr std::int32_t expected[8] = {0, 0, 0, 1, 4, 10, 10, 10};
    std::vector<std::int32_t> out(count, 0);
    const std::uint64_t e0 = novaclr::aot::g_entries;
    const std::uint64_t r0 = novaclr::aot::g_resumes;
    std::int64_t sum = 0;
    const std::int64_t t0 = now_ticks();
    for (std::uint32_t i = 0; i < count; ++i) {
        std::int32_t args[2] = {inputs[i & 7u], 10};
        CHECK(r1->invoke_i32(ctx, method, args, 2, &out[i]) == NCR_OK);
        sum += out[i];
    }
    const std::int64_t dt = now_ticks() - t0;
    for (std::uint32_t i = 0; i < count; ++i) {
        CHECK(out[i] == expected[i & 7u]);
    }
    return BatchOut{count, dt, sum, novaclr::aot::g_entries - e0, novaclr::aot::g_resumes - r0};
}

BatchOut run_statics_batch(const NCR_ApiR1* r1, NCR_Handle ctx, NCR_Handle method,
                           std::uint32_t count, std::uint32_t start_index) {
    std::vector<std::int32_t> out(count, 0);
    const std::uint64_t e0 = novaclr::aot::g_entries;
    const std::uint64_t r0 = novaclr::aot::g_resumes;
    std::int64_t sum = 0;
    std::int32_t arg = 0;
    const std::int64_t t0 = now_ticks();
    for (std::uint32_t i = 0; i < count; ++i) {
        CHECK(r1->invoke_i32(ctx, method, &arg, 1, &out[i]) == NCR_OK);
        sum += out[i];
    }
    const std::int64_t dt = now_ticks() - t0;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::int32_t want = static_cast<std::int32_t>(212u * (start_index + i) + 112u);
        CHECK(out[i] == want);
    }
    return BatchOut{count, dt, sum, novaclr::aot::g_entries - e0, novaclr::aot::g_resumes - r0};
}

BatchOut run_interior_batch(const NCR_ApiR1* r1, NCR_Handle ctx, NCR_Handle method, std::uint32_t count) {
    static constexpr std::int32_t inputs[8] = {INT32_MIN, -1, 0, 1, 4, 10, 11, INT32_MAX};
    std::vector<std::int32_t> out(count, 0);
    const std::uint64_t e0 = novaclr::aot::g_entries;
    const std::uint64_t r0 = novaclr::aot::g_resumes;
    std::int64_t sum = 0;
    const std::int64_t t0 = now_ticks();
    for (std::uint32_t i = 0; i < count; ++i) {
        std::int32_t arg = inputs[i & 7u];
        CHECK(r1->invoke_i32(ctx, method, &arg, 1, &out[i]) == NCR_OK);
        sum += out[i];
    }
    const std::int64_t dt = now_ticks() - t0;
    for (std::uint32_t i = 0; i < count; ++i) {
        CHECK(out[i] == inputs[i & 7u]);
    }
    return BatchOut{count, dt, sum, novaclr::aot::g_entries - e0, novaclr::aot::g_resumes - r0};
}

void print_batch(const char* name, const BatchOut& b) {
    std::printf("\"%s\":{\"calls\":%" PRIu32 ",\"ticks\":%" PRId64 ",\"sum\":%" PRId64
                ",\"compiled_entries\":%" PRIu64 ",\"compiled_resumes\":%" PRIu64 "}",
                name, b.calls, b.ticks, b.sum, b.entries, b.resumes);
}

}  // namespace

int main(int argc, char** argv) {
    LARGE_INTEGER frequency{};
    CHECK(QueryPerformanceFrequency(&frequency));
    const NCR_Api* base = nullptr;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR6), &base) == NCR_OK && base != nullptr);
    CHECK(base->size >= sizeof(NCR_ApiR6));
    const auto* r6 = reinterpret_cast<const NCR_ApiR6*>(base);
    const auto* r3 = &r6->base;
    const auto* r1 = &r3->base;

    NCR_Handle ctx = 0;
    const std::int64_t t0 = now_ticks();
    CHECK(base->create(&ctx) == NCR_OK && ctx != 0);
    const std::int64_t t1 = now_ticks();

    NCR_Handle image = 0;
#if CELL_KIND == 1
    CHECK(argc == 2);
    image = load_pe(r3, ctx, argv[1], false);
    const char* type_name = "Probe";
    const char* method_name = "Clamp";
    const char* sig = "i32(i32,i32)";
#elif CELL_KIND == 2
    CHECK(argc == 2);
    image = load_pe(r3, ctx, argv[1], false);
    const char* type_name = "Nova.Tests.KernelCases";
    const char* method_name = "Statics";
    const char* sig = "i32(i32)";
#elif CELL_KIND == 3
    CHECK(argc == 5);
    image = load_pe(r3, ctx, argv[1], false);
    load_pe(r3, ctx, argv[2], true);
    load_pe(r3, ctx, argv[3], true);
    load_pe(r3, ctx, argv[4], true);
    const char* type_name = "Nova.Tests.KernelCases";
    const char* method_name = "Interior";
    const char* sig = "i32(i32)";
#else
#error Unsupported CELL_KIND
#endif
    const std::int64_t t2 = now_ticks();
    CHECK(r6->seal_static(ctx, PACKAGE_ID) == NCR_OK);
    const std::int64_t t3 = now_ticks();
    NCR_Handle method = 0;
    CHECK(r1->resolve(ctx, image, text(type_name), text(method_name), text(sig), &method) == NCR_OK && method != 0);
    const std::int64_t t4 = now_ticks();

#if CELL_KIND == 1
    const BatchOut warmup = run_clamp_batch(r1, ctx, method, 65536u);
    const BatchOut sample = run_clamp_batch(r1, ctx, method, 65536u);
#elif CELL_KIND == 2
    const BatchOut warmup = run_statics_batch(r1, ctx, method, 16384u, 0u);
    const BatchOut sample = run_statics_batch(r1, ctx, method, 16384u, 16384u);
#elif CELL_KIND == 3
    const BatchOut warmup = run_interior_batch(r1, ctx, method, 512u);
    const BatchOut sample = run_interior_batch(r1, ctx, method, 4096u);
#endif

    PROCESS_MEMORY_COUNTERS counters{};
    CHECK(GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)));
    const std::int64_t t5 = now_ticks();
    CHECK(base->close(ctx) == NCR_OK);
    const std::int64_t t6 = now_ticks();

    std::printf("{\"hz\":%" PRId64 ",\"package_id\":%u,\"peak_working_set_bytes\":%zu,",
                frequency.QuadPart, static_cast<unsigned>(PACKAGE_ID),
                static_cast<std::size_t>(counters.PeakWorkingSetSize));
    std::printf("\"lifecycle_ticks\":{\"create\":%" PRId64 ",\"load\":%" PRId64
                ",\"seal\":%" PRId64 ",\"resolve\":%" PRId64 ",\"close\":%" PRId64 "},",
                t1 - t0, t2 - t1, t3 - t2, t4 - t3, t6 - t5);
    print_batch("warmup", warmup);
    std::printf(",");
    print_batch("sample", sample);
    std::printf("}\n");
    return 0;
}
