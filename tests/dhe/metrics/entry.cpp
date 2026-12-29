// The generated entry bodies have internal linkage. Compile the two wrappers
// with those exact bodies, never substitute host arithmetic for a managed call.
#include "entries.cpp"

#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>

using namespace novaclr;

namespace {

struct Context : aot::Trace {
    interp::Entry wrapper;
    interp::Entry slot;
    uint32_t observed;
    uint32_t count;
};

template<interp::Entry entry>
__declspec(noinline) int32_t direct(interp::Frame& frame) {
    return entry(frame);
}

__declspec(noinline) int32_t through_slot(interp::Frame& frame) {
    auto* ctx = static_cast<Context*>(static_cast<aot::Trace*>(frame.user));
    return ctx->slot(frame);
}

struct Target {
    interp::Entry compiled;
    interp::Entry wrapper;
};

constexpr Target targets[] = {
#include "targets.inc"
};
static_assert(std::size(targets) == 100);

void require(bool test) {
    if (!test) {
        throw std::runtime_error("entry control mismatch");
    }
}

}  // namespace

int main(int argc, char** argv) try {
    require(argc == 3);
    const std::string_view mode = argv[2];
    require(mode == "direct" || mode == "slot");
    std::ifstream file(argv[1], std::ios::binary);
    require(file.good());
    std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(file), {});
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const auto& package = aot::generated();
    require(aot::compatible(package, image) && package.methods.size() == 100);
    std::array<ir::Program, 100> programs;
    std::array<Context, 100> contexts{};
    std::array<interp::Options, 100> options;
    for (size_t i = 0; i < programs.size(); ++i) {
        programs[i] = ir::compile(image, image.methods.at(i));
        const auto& method = package.methods[i];
        require(aot::matches(method, programs[i].functions.at(0)));
        require(method.entry == targets[i].compiled);
        auto& ctx = contexts[i];
        ctx.slot = method.entry;
        ctx.wrapper = mode == "direct" ? targets[i].wrapper : through_slot;
        ctx.on_aot = [](aot::Trace* trace, uint32_t token) noexcept {
            auto* context = static_cast<Context*>(trace);
            context->observed = token;
            ++context->count;
        };
        options[i].user = static_cast<aot::Trace*>(&ctx);
        options[i].select = [](void* data, const ir::Program&, uint32_t) {
            return static_cast<Context*>(static_cast<aot::Trace*>(data))->wrapper;
        };
        const int32_t input = 0;
        const auto result = interp::execute(programs[i], &input, 1, options[i]);
        require(result.status == 0 && ctx.count == 1 && ctx.observed == method.token);
        ctx.on_aot = nullptr;
    }
    for (int batch = 0; batch < 16; ++batch) {
        uint64_t checksum = 0;
        const auto start = std::chrono::steady_clock::now();
        for (int32_t n = 0; n < 1'000'000; ++n) {
            const auto i = n % 1000 < 100 ? n % 1000 : 0;
            const int32_t input = n & 1023;
            const auto result = interp::execute(programs[i], &input, 1, options[i]);
            require(result.status == 0);
            checksum += static_cast<uint64_t>(result.value);
        }
        const auto time = std::chrono::steady_clock::now() - start;
        std::printf("%lld %llu\n", std::chrono::duration_cast<std::chrono::nanoseconds>(time).count(),
                    static_cast<unsigned long long>(checksum));
    }
    return 0;
} catch (...) {
    std::fputs("BM-402 entry check failed\n", stderr);
    return 1;
}
