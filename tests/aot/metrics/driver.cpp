#include "aot/bridge.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "BM-401 assertion failed at driver.cpp line %d\n", line);
        std::exit(1);
    }
}

#define CHECK(test) check((test), __LINE__)

struct Route {
    const char* name;
    uint32_t mask; // Top, Scale, Divide in ascending bit order.
    bool missing;
};

constexpr Route routes[] = {
    {"III", 0, false}, {"AAA", 7, false}, {"AIA", 5, false}, {"IAI", 2, false}, {"missing", 5, true}
};

struct Probe : aot::Plan {
    using Plan::Plan;
    uint32_t entered = 0;
    uint32_t compiled = 0;
    uint32_t calls = 0;
    const metadata::Method* current = nullptr;

    interp::Options observe() {
        entered = compiled = calls = 0;
        auto opts = options();
        opts.on_enter = [](void* user, const metadata::Method& method, uint32_t depth) noexcept {
            auto& p = *static_cast<Probe*>(static_cast<aot::Trace*>(user));
            CHECK(depth == p.entered + 1 && depth <= 3);
            p.current = &method;
            ++p.entered;
        };
        opts.on_call = [](void* user, const metadata::Method& caller, const ir::Instruction& op,
                          const metadata::Method& target) noexcept {
            auto& p = *static_cast<Probe*>(static_cast<aot::Trace*>(user));
            CHECK(p.current == &caller && op.immediate == target.token);
            CHECK((caller.name == "Top" && target.name == "Scale") ||
                  (caller.name == "Scale" && target.name == "Divide"));
            ++p.calls;
        };
        on_aot = [](aot::Trace* trace, uint32_t token) noexcept {
            auto& p = *static_cast<Probe*>(trace);
            CHECK(p.current && p.current->token == token && p.entered > 0);
            const uint32_t bit = 1u << (p.entered - 1);
            CHECK(!(bit & p.compiled));
            p.compiled |= bit;
        };
        return opts;
    }
};

void verify(Probe& probe, const ir::Program& program, Route route) {
    for (uint32_t i = 0; i < 3; ++i) {
        const auto expected = (route.mask & (1u << i)) ? aot::Reason::Compiled :
            (route.missing ? aot::Reason::Missing : aot::Reason::InterpreterRequested);
        CHECK(probe.slots()[i].reason == expected);
    }
    constexpr int32_t cases[][2] = {{10, 2}, {10, 0}, {INT32_MIN, -1}, {-10, 2}};
    for (const auto& args : cases) {
        const auto reference = interp::execute(program, args, 2);
        const auto actual = interp::execute(program, args, 2, probe.observe());
        CHECK(actual.status == reference.status && actual.steps == reference.steps &&
              actual.method == reference.method && actual.il_offset == reference.il_offset);
        if (args[1] == 2) {
            CHECK(actual.status == 0 && actual.value == reference.value && actual.value == args[0] * 3 / 2 + 1);
        } else {
            const char* reason = args[1] ? "System.OverflowException" : "System.DivideByZeroException";
            CHECK(actual.status == 6 && actual.method == program.functions[2].method);
            CHECK(actual.reason && std::string_view(actual.reason) == reason);
            CHECK(reference.reason && std::string_view(reference.reason) == reason);
        }
        CHECK(probe.entered == 3 && probe.calls == 2 && probe.compiled == route.mask);
    }
    std::printf("trace %s %u %u %u %u\n", route.name, probe.entered, probe.compiled,
                probe.calls, route.missing ? 1u : 0u);
}

void measure(const ir::Program& program, const interp::Options& options) {
    constexpr int ops = 65536;
    struct Sample {
        long long elapsed_ns;
        int64_t sum;
    };
    std::array<Sample, 16> samples{};
    int64_t expected = 0;
    for (int i = 0; i < ops; ++i) {
        expected += i * 3 / 2 + 1;
    }
    CHECK(!options.on_enter && !options.on_call);
    for (auto& sample : samples) {
        int64_t sum = 0;
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < ops; ++i) {
            const int32_t args[] = {i, 2};
            const auto result = interp::execute(program, args, 2, options);
            CHECK(result.status == 0);
            sum += result.value;
        }
        const auto elapsed = std::chrono::steady_clock::now() - start;
        CHECK(sum == expected);
        sample = {std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count(), sum};
    }
    for (const auto& sample : samples) {
        std::printf("sample %lld %lld\n", sample.elapsed_ns, static_cast<long long>(sample.sum));
    }
}

void run(const metadata::Image& image, const ir::Program& program, Route route, bool timed) {
    auto package = aot::generated();
    std::vector<uint32_t> interpreted;
    for (uint32_t i = 0; i < 3; ++i) {
        if (route.mask & (1u << i)) {
            continue;
        }
        const auto token = program.functions[i].method->token;
        if (route.missing) {
            const auto pos = std::find_if(package.methods.begin(), package.methods.end(),
                [token](const aot::Method& method) { return method.token == token; });
            CHECK(pos != package.methods.end());
            package.methods.erase(pos);
        } else {
            interpreted.push_back(token);
        }
    }
    Probe probe(image, program, package, interpreted);
    verify(probe, program, route);
    if (timed) {
        probe.on_aot = nullptr;
        measure(program, probe.options());
    }
}
}  // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 2 || argc == 3);
    std::ifstream file(argv[1], std::ios::binary);
    CHECK(file.good());
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const metadata::Method* entry = nullptr;
    CHECK(metadata::resolve_method(image, "Scalar", "Top", "i32(i32,i32)", entry) == 0);
    const auto program = ir::compile(image, *entry);
    CHECK(program.functions.size() == 3);
    for (const auto route : routes) {
        if (argc == 2 || route.name == std::string_view(argv[2])) {
            run(image, program, route, argc == 3);
            if (argc == 3) {
                return 0;
            }
        }
    }
    CHECK(argc == 2);
} catch (const metadata::ParseError& error) {
    std::fprintf(stderr, "metadata error at %zu: %s\n", error.offset, error.reason);
    return 1;
} catch (const ir::Error& error) {
    std::fprintf(stderr, "IR error %08x IL_%04x: %s\n", error.token, error.il_offset, error.reason);
    return 1;
}
