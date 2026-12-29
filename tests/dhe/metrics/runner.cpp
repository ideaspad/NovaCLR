#include "dhe/analyze.h"

#define NOMINMAX
#include <windows.h>
#include <psapi.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace novaclr;
namespace routing = novaclr::vm::routing;
using Clock = std::chrono::steady_clock;
using Image = metadata::Image;
constexpr size_t method_count = 100;
constexpr int32_t calls = 1'000'000;

void check(bool test, const char* message) {
    if (!test) {
        throw std::runtime_error(message);
    }
}

long long elapsed(Clock::time_point since) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - since).count();
}

Image load(const char* path) {
    std::ifstream file(path, std::ios::binary);
    check(file.good(), "missing input");
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(file), {});
    auto image = metadata::parse_image(bytes.data(), bytes.size());
    check(image.methods.size() == method_count, "method count");
    for (size_t i = 0; i < method_count; ++i) {
        const auto& method = image.methods[i];
        check(method.supported && method.name == "M" + std::to_string(i) &&
              method.type == "Rules" && method.signature == "i32(i32)", "method identity");
    }
    return image;
}

#ifdef BM_DIAGNOSTIC
uint32_t observed_token;
unsigned aot_hits;
#endif

struct Work {
    std::array<routing::Session, method_count> sessions;
    std::array<routing::Session::Handle, method_count> handles;
    std::array<ir::Program, method_count> programs;
    std::vector<aot::Plan> plans;
    std::array<interp::Options, method_count> options;
    long long analysis_ns = 0;
    size_t slots_bytes = 0;

    void prepare(const char* base_path, const Image& candidate, const std::string& mode, int change) {
        if (mode == "mixed") {
            const auto start = Clock::now();
            const auto baseline = load(base_path);
            const auto& package = aot::generated();
            auto plan = dhe::Analyzer::analyze(package, baseline, candidate,
                {baseline.methods[0].token, baseline.methods[99].token});
            analysis_ns = elapsed(start);
            check(plan.routes().size() == method_count, "partial plan");
            for (size_t i = 0; i < method_count; ++i) {
                const auto reason = static_cast<int>(i) == change
                    ? routing::Reason::Changed : routing::Reason::Reuse;
                check(plan.routes()[i].decision.reason == reason, "unexpected invalidation");
                sessions[i].publish(plan, package, candidate, candidate.methods[i].token);
                handles[i] = sessions[i].handle();
            }
            slots_bytes = method_count * method_count * sizeof(interp::Entry);
            return;
        }
        check(mode == "ir" || mode == "aot", "unknown backend");
        plans.reserve(method_count);
        for (size_t i = 0; i < method_count; ++i) {
            programs[i] = ir::compile(candidate, candidate.methods[i]);
            if (mode == "aot") {
                auto& plan = plans.emplace_back(candidate, programs[i], aot::generated());
                check(plan.slots().size() == 1 && plan.slots()[0].entry, "missing AOT entry");
                slots_bytes += sizeof(aot::Slot);
#ifdef BM_DIAGNOSTIC
                plan.on_aot = [](aot::Trace*, uint32_t token) noexcept {
                    observed_token = token;
                    ++aot_hits;
                };
#endif
                options[i] = plan.options();
            }
        }
    }

    template<bool mixed>
    void sample(const Image& image, const std::string& mode, int change) {
        uint64_t checksum = 0;
        unsigned interpreted = 0;
        unsigned compiled = 0;
        const auto start = Clock::now();
        for (int32_t n = 0; n < calls; ++n) {
            // Per 1000 calls, 901 select M0 and each other method runs once.
            const int index = n % 1000;
            const int i = index < 100 ? index : 0;
            const int32_t input = n & 1023;
            interp::Result result;
#ifdef BM_DIAGNOSTIC
            const auto token = image.methods[i].token;
            observed_token = 0;
            aot_hits = 0;
            if constexpr (mixed) {
                routing::Event event{};
                routing::Observation trace{&event, 1};
                result = sessions[i].invoke(handles[i], &input, 1, trace);
                check(!trace.incomplete && trace.count == 1 && event.candidate_token == token,
                      "missing or wrong candidate entry");
                observed_token = event.baseline_token;
                aot_hits = observed_token != 0;
            } else {
                result = interp::execute(programs[i], &input, 1, options[i]);
            }
            const bool use_ir = mode == "ir" || (mixed && i == change);
            check(aot_hits == (use_ir ? 0u : 1u) && observed_token == (use_ir ? 0u : token),
                  "wrong backend");
            check(result.value == (((input + i + 2) * (i == change ? 5 : 3)) ^ 31),
                  "wrong candidate value");
            interpreted += use_ir;
            compiled += aot_hits;
#else
            (void)image;
            (void)mode;
            (void)change;
            if constexpr (mixed) {
                result = sessions[i].invoke(handles[i], &input, 1);
            } else {
                result = interp::execute(programs[i], &input, 1, options[i]);
            }
#endif
            check(!result.status, "failed method");
            checksum += static_cast<uint64_t>(result.value);
        }
        std::printf("batch %lld %llu %u %u\n", elapsed(start),
                    static_cast<unsigned long long>(checksum), compiled, interpreted);
    }
};

}  // namespace

int main(int argc, char** argv) try {
    check(argc == 5, "usage: runner BASE CANDIDATE MODE CHANGE_INDEX");
    const std::string mode = argv[3];
    const int change = std::stoi(argv[4]);
    const auto start = Clock::now();
    const auto image = load(argv[2]);
    const auto load_ns = elapsed(start);
    const auto setup = Clock::now();
    Work work;
    work.prepare(argv[1], image, mode, change);
    std::printf("setup %lld %lld %lld %zu\n", load_ns, elapsed(setup), work.analysis_ns,
                work.slots_bytes);
#ifdef BM_DIAGNOSTIC
    constexpr int samples = 1;
#else
    constexpr int samples = 16;
#endif
    for (int iteration = 0; iteration < samples; ++iteration) {
        if (mode == "mixed") {
            work.sample<true>(image, mode, change);
        } else {
            work.sample<false>(image, mode, change);
        }
    }
    PROCESS_MEMORY_COUNTERS counters{};
    check(GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) != 0,
          "process counters");
    std::printf("peak %zu\n", counters.PeakWorkingSetSize);
    return 0;
} catch (const routing::Failure& e) {
    std::fprintf(stderr, "routing %s %08X\n", e.reason, e.token);
    return 1;
} catch (const metadata::ParseError& e) {
    std::fprintf(stderr, "metadata %s %zu\n", e.reason, e.offset);
    return 1;
} catch (const ir::Error& e) {
    std::fprintf(stderr, "IR %s %08X %u\n", e.reason, e.token, e.il_offset);
    return 1;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
}
