// Diagnostic only. Link a Release library without instruction or BCL tracing.
#include "novaclr.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
struct Context {
    uint64_t handle = 0;

    ~Context() {
        if (handle) novaclr_destroy(handle);
    }

    uint64_t load(const char* file) const {
        std::ifstream input(file, std::ios::binary);
        if (!input) throw std::runtime_error("assembly missing");
        const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
        uint64_t assembly = 0;
        if (bytes.empty() || bytes.size() > UINT32_MAX ||
            novaclr_load(handle, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) || !assembly) {
            throw std::runtime_error("load failed");
        }
        return assembly;
    }
};
}  // namespace

int main(int argc, char** argv) try {
    const bool batch = argc == 6 && std::string_view(argv[5]) == "batch";
    if (argc != 5 && !batch) throw std::runtime_error("expected three framework images, caller and optional batch");
    Context context;
    if (novaclr_create(NOVACLR_ABI_V1, &context.handle) || !context.handle) throw std::runtime_error("create failed");
    for (int i = 1; i < 4; ++i) context.load(argv[i]);
    const auto app = context.load(argv[4]);
    constexpr std::array<const char*, 3> names{"Fresh", "Refill", "TrimRefill"};
    std::array<uint64_t, names.size()> methods{};
    for (size_t i = 0; i < names.size(); ++i) {
        if (novaclr_resolve(context.handle, app, "Entry", names[i], "i32(i32)", &methods[i]) || !methods[i]) {
            throw std::runtime_error("resolve failed");
        }
    }

    // Rotate the starting case, warm all three entries, and keep only timed
    // invocations and the rolling checksum inside the steady clock interval.
    constexpr int iterations = 16;
    constexpr int32_t input = 1;
    std::array<int32_t, iterations> inputs{}, results{};
    inputs.fill(input);
    for (int sample = -2; sample < 11; ++sample) {
        for (size_t k = 0; k < names.size(); ++k) {
            const auto slot = (static_cast<size_t>(sample + 3) + k) % names.size();
            const auto method = methods[slot];
            uint32_t checksum = 0;
            const auto start = std::chrono::steady_clock::now();
            if (batch) {
                if (novaclr_invoke_i32_batch(context.handle, method, inputs.data(), 1, iterations, results.data())) {
                    throw std::runtime_error("batch invocation failed");
                }
            } else {
                for (auto& result : results) {
                    if (novaclr_invoke_i32(context.handle, method, &input, 1, &result)) {
                        throw std::runtime_error("invocation failed");
                    }
                }
            }
            for (auto result : results) {
                checksum = checksum * 31u + static_cast<uint32_t>(result);
            }
            const auto elapsed = std::chrono::steady_clock::now() - start;
            const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
            if (sample >= 0) {
                std::cout << names[slot] << '\t' << sample << '\t' << iterations << '\t' << ns
                          << "\t1000000000\t-\t" << checksum << '\n';
            }
        }
    }
    if (novaclr_destroy(context.handle)) throw std::runtime_error("destroy failed");
    context.handle = 0;
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

