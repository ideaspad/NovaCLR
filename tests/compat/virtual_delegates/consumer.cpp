#include "novaclr.h"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

std::string diagnostic() {
    std::array<char, 2048> text{};
    uint32_t length = 0;
    if (novaclr_diagnostic(text.data(), static_cast<uint32_t>(text.size()), &length) != 0) {
        return "diagnostic unavailable";
    }
    return text.data();
}

void require(bool success, const std::string& action) {
    if (!success) {
        throw std::runtime_error(action + " " + diagnostic());
    }
}

void compare(uint64_t context, const char* path, const char* reference) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(file), {});
    uint64_t assembly = 0;
    require(!bytes.empty() && bytes.size() <= UINT32_MAX &&
            novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0,
            "load");
    std::ifstream rows(reference);
    std::string name, expected;
    uint64_t method = 0;
    std::string current;
    int32_t x = 0;
    size_t count = 0;
    size_t exceptions = 0;
    constexpr int32_t sentinel = 0x1234abcd;
    while (rows >> name) {
        require(bool(rows >> x >> expected), "invalid reference row");
        if (name != current) {
            current = name;
            require(novaclr_resolve(context, assembly, "Cases", current.c_str(), "i32(i32)", &method) == 0,
                    "resolve " + name);
        }
        const auto where = name + "(" + std::to_string(x) + ")";
        auto result = sentinel;
        const auto status = novaclr_invoke_i32(context, method, &x, 1, &result);
        if (expected.rfind("System.", 0) == 0) {
            require(status == 6 && result == sentinel && diagnostic().find(expected) != std::string::npos,
                    where + " expected " + expected);
            ++exceptions;
        } else {
            require(status == 0 && std::to_string(result) == expected,
                    where + " expected " + expected + " got " + std::to_string(result));
        }
        ++count;
    }
    require(rows.eof() && count == 232 && exceptions == 40, "incomplete coverage");
    std::printf("virtual delegates: %zu calls including %zu exceptions\n", count, exceptions);
}

}  // namespace

int main(int argc, char** argv) try {
    uint64_t context = 0;
    require(argc == 3 && novaclr_create(NOVACLR_ABI_V1, &context) == 0, "create");
    try {
        compare(context, argv[1], argv[2]);
    } catch (...) {
        (void)novaclr_destroy(context);
        throw;
    }
    require(novaclr_destroy(context) == 0, "destroy");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "virtual delegates: %s\n", error.what());
    return 1;
}
