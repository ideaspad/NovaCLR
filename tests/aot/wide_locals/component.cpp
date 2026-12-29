// Identical scalar component on both targets. The public host ABI and
// registry remain covered by the separate native wide_locals.cpp driver.
#include "wide_cases.h"

namespace {

void budget_row(uint64_t budget, const interp::Result& result, const TracePlan& plan) {
    std::printf("B %llu %d %u %u %llu %u %u %u %u\n",
                static_cast<unsigned long long>(budget), result.status,
                result.method ? result.method->token : 0, result.il_offset,
                static_cast<unsigned long long>(result.steps), plan.frames, plan.mask, plan.hits, plan.polls);
}

auto observe(const metadata::Method& root) {
    return [&root](const int32_t* args, const interp::Result& result, const TracePlan& plan,
                   const TracePlan& fallback) {
        std::printf("R %s %d %d %d %d %u %u %llu %u %u %u %u %u %s\n",
                    root.name.c_str(), args[0], args[1], result.status, result.value,
                    result.method ? result.method->token : 0, result.il_offset,
                    static_cast<unsigned long long>(result.steps), plan.frames, plan.mask, plan.hits,
                    plan.polls, fallback.hits, result.status ? result.reason : "-");
    };
}

void reject_width(const metadata::Image& image) {
    auto wrong = aot::generated();
    wrong.pointer_bits = sizeof(void*) == 4 ? 64 : 32;
    const auto program = ir::compile(image, image.methods.front());
    TracePlan denied(image, program, wrong);
    for (const auto& slot : denied.slots()) {
        CHECK(!slot.entry && slot.reason == aot::Reason::Incompatible);
    }
    const int32_t args[] = {INT32_MIN, -1};
    const auto plain = interp::execute(program, args, 2);
    CHECK(!plain.status);
    same(plain, interp::execute(program, args, 2, denied.reset()));
    CHECK(denied.frames == 9 && !denied.hits);
}

}  // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 4);
    std::ifstream file(argv[1], std::ios::binary);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>{file}, {}};
    CHECK(!bytes.empty());
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const auto& package = aot::generated();
    CHECK(aot::compatible(package, image) && package.target == argv[3] && package.methods.size() == root_count);
    CHECK((package.target == "wasm32-emscripten" && sizeof(void*) == 4) ||
          (package.target == "x64-windows" && sizeof(void*) == 8));
    reject_width(image);
    check_storage(image);

    std::ifstream oracle(argv[2]);
    Totals total;
    for (size_t i = 0; i < package.methods.size(); ++i) {
        run_method(image, oracle, total, observe, budget_row);
    }
    CHECK((oracle >> std::ws).eof() && total.rows == root_count * rows_per_root && total.overflow && total.divide);
    std::printf("T %u %u %u %u %u %u\n", total.rows, total.hits, total.interpreted,
                total.overflow, total.divide, total.budgets);
    return 0;
} catch (const ir::Error& error) {
    std::fprintf(stderr, "IR %08x IL_%04x %s\n", error.token, error.il_offset, error.reason);
    return 1;
} catch (const metadata::ParseError& error) {
    std::fprintf(stderr, "metadata %zu %s\n", error.offset, error.reason);
    return 1;
}
