// Compile with the ordinary host's library and include paths. This probe
// lowers the internal execution limits without adding a runtime entry point.
#include "host/invoke.h"
#include "novaclr.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

uint64_t load(uint64_t context, const char* path) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    uint64_t module = 0;
    require(!bytes.empty() && bytes.size() <= UINT32_MAX &&
            novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &module) == 0,
            "cannot load image");
    return module;
}

// These thresholds were measured with the pinned C# 14 Release fixture.
// Check both sides of each boundary on a single method handle.
void check(uint64_t context, uint64_t method, const std::string& name,
           int32_t input, int32_t expected, uint32_t budget) {
    const auto run = [&](uint32_t depth, uint32_t fuel) {
        novaclr::interp::Options options;
        options.max_depth = depth;
        options.budget = fuel;
        constexpr int32_t sentinel = -172946019;
        int32_t result = sentinel;
        const auto status = novaclr::host::invoke(context, method, &input, 1, &result, options);
        require(status == 0 || status == 7, "unexpected invocation status");
        require(result == (status ? sentinel : expected), "wrong result or return slot overwritten");
        return status == 0;
    };
    constexpr uint32_t depth = 6;
    require(!run(depth, budget - 1) && run(depth, budget) &&
            !run(depth - 1, budget) && run(depth, budget), "limit or recovery mismatch");
    std::cout << "PASS " << name << " input=" << input << " depth=" << depth << " budget=" << budget << '\n';
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 5) {
        std::cerr << "usage: time_span_parts_budget System.Runtime.dll System.Private.CoreLib.dll caller.dll oracle.tsv\n";
        return 1;
    }
    uint64_t context = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &context)) return 1;
    try {
        load(context, argv[1]);
        load(context, argv[2]);
        const auto caller = load(context, argv[3]);
        std::ifstream oracle(argv[4]);
        std::string owner, name;
        std::array<int32_t, 5> result{};
        int tested = 0;
        while (oracle >> owner >> name) {
            require(owner == "Entry", "unexpected caller");
            for (auto& value : result) require(bool(oracle >> value), "malformed oracle");
            if (name != "Days" && name != "Milliseconds" && name != "Range") continue;
            uint64_t method = 0;
            require(novaclr_resolve(context, caller, owner.c_str(), name.c_str(), "i32(i32)", &method) == 0,
                    "cannot resolve test method");
            const auto budget = name == "Days" ? 852u : name == "Milliseconds" ? 281u : 635u;
            check(context, method, name, INT32_MAX, result.back(), budget);
            if (name == "Range") check(context, method, name, -1, result[2], 673);
            ++tested;
        }
        require(tested == 3, "incomplete oracle");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        novaclr_destroy(context);
        return 1;
    }
    return novaclr_destroy(context) ? 1 : 0;
}
