#include "wide_cases.h"

#include "host/invoke.h"
#include "novaclr.h"

namespace {

auto bind_host(uint64_t context, uint64_t assembly, const metadata::Method& method) {
    const auto& name = method.name;
    uint64_t handle = 0;
    CHECK(!novaclr_resolve(context, assembly, "Wide", name.c_str(), "i32(i32,i32)", &handle));
    // Use the host's actual verified graph too. A typed fallback would
    // leave no scalar cache entry and cannot honor the selection hooks.
    const int32_t warmup[] = {1, 1};
    int32_t initial = 0;
    CHECK(!novaclr_invoke_i32(context, handle, warmup, 2, &initial));
    const auto* cached = host::cached_program(handle);
    CHECK(cached && !cached->linked);
    return [context, handle, hosted = TracePlan(*cached->functions.front().image, *cached, aot::generated())]
        (const int32_t* args, const interp::Result& baseline, const TracePlan& compiled, const TracePlan&) mutable {
        constexpr int32_t sentinel = 0x12345678;
        int32_t value = sentinel;
        CHECK(novaclr_invoke_i32(context, handle, args, 2, &value) == baseline.status);
        CHECK(value == (baseline.status ? sentinel : baseline.value));
        int32_t selected = sentinel;
        CHECK(host::invoke(context, handle, args, 2, &selected, hosted.reset()) == baseline.status);
        CHECK(selected == value && hosted.hits == compiled.hits && hosted.path == compiled.path);
        CHECK(hosted.mask == compiled.mask && hosted.polls == compiled.polls);
    };
}

}  // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 3 || argc == 4);
    std::ifstream file(argv[1], std::ios::binary);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>{file}, {}};
    CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    uint64_t context = 0, assembly = 0;
    CHECK(!novaclr_create(NOVACLR_ABI_V1, &context));
    CHECK(!novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly));
    if (argc == 4) {
        // Optional integration case with an unrelated trusted assembly.
        std::ifstream extra(argv[3], std::ios::binary);
        const std::vector<uint8_t> other{std::istreambuf_iterator<char>{extra}, {}};
        CHECK(!other.empty() && other.size() <= UINT32_MAX);
        uint64_t additional = 0;
        CHECK(!novaclr_load(context, other.data(), static_cast<uint32_t>(other.size()), &additional));
        CHECK(additional != assembly);
    }
    uint64_t untouched = 99;
    CHECK(novaclr_resolve(context, assembly, "Wide", "Outside", "i64(i32,i32)", &untouched) == 5);
    CHECK(untouched == 99 && aot::generated().methods.size() == root_count);
    std::ifstream oracle(argv[2]);
    Totals total;
    const auto bind = [&](const metadata::Method& method) { return bind_host(context, assembly, method); };
    for (size_t i = 0; i < root_count; ++i) run_method(image, oracle, total, bind);
    CHECK((oracle >> std::ws).eof() && total.rows == root_count * rows_per_root && total.overflow && total.divide);
    check_storage(image);
    CHECK(!novaclr_destroy(context));
    std::printf("I8/U8 locals, %d DLL(s), direct and host matched: %u rows, %u hits, %u interpreted, "
                "%u overflows, %u zero divisors, %u budgets\n",
                argc - 2, total.rows, total.hits, total.interpreted, total.overflow, total.divide, total.budgets);
} catch (const ir::Error& error) {
    std::fprintf(stderr, "IR %08x IL_%04x %s\n", error.token, error.il_offset, error.reason);
    return 1;
} catch (const metadata::ParseError& error) {
    std::fprintf(stderr, "metadata %zu %s\n", error.offset, error.reason);
    return 1;
}
