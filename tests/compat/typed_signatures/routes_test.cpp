#include "novaclr.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {

void check(bool condition) {
    if (!condition) throw std::runtime_error("generic route check failed");
}

void success(int32_t status) {
    if (!status) return;
    char message[1024]{};
    uint32_t needed = 0;
    novaclr_diagnostic(message, sizeof message, &needed);
    std::cerr << "status=" << status << " " << message << '\n';
    throw std::runtime_error("host call failed");
}

void run(uint64_t context, const char* dll, const char* reference) {
    constexpr const char* names[]{"Word", "Text", "Record", "Combined", "Reversed"};
    using Samples = std::array<int32_t, 7>;
    Samples inputs{};
    std::array<Samples, std::size(names)> expected{};
    std::ifstream rows(reference);
    for (size_t i = 0; i < inputs.size(); ++i) {
        rows >> inputs[i];
        for (auto& column : expected) rows >> column[i];
        check(rows.good());
    }
    rows >> std::ws;
    check(rows.eof());
    std::ifstream input(dll, std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
    check(!bytes.empty() && bytes.size() <= UINT32_MAX);
    uint64_t assembly = 0;
    success(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly));
    for (size_t n = 0; n < expected.size(); ++n) {
        const auto name = names[n];
        std::cout << name << std::endl;
        uint64_t method = 0;
        success(novaclr_resolve(context, assembly, "RouteCases", name, "i32(i32)", &method));
        Samples results{};
        for (size_t i = 0; i < inputs.size(); ++i) {
            success(novaclr_invoke_i32(context, method, &inputs[i], 1, &results[i]));
        }
        check(results == expected[n]);
        results.fill(0x13579bdf);
        success(novaclr_invoke_i32_batch(context, method, inputs.data(), 1,
                                         static_cast<uint32_t>(inputs.size()), results.data()));
        check(results == expected[n]);
    }
}

}  // namespace

int main(int argc, char** argv) {
    uint64_t context = 0;
    try {
        check(argc == 3 && novaclr_abi_version() == NOVACLR_ABI_V1);
        success(novaclr_create(NOVACLR_ABI_V1, &context));
        run(context, argv[1], argv[2]);
        success(novaclr_destroy(context));
        std::cout << "5 nested generic routes, 35 scalar and 5 batch calls OK\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        if (context) novaclr_destroy(context);
        return 1;
    }
}
