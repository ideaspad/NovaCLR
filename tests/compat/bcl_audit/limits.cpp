// Internal observer-free invocation with the public registry and external_cases.py inputs.
#include "host/invoke.h"
#include "novaclr.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

namespace {
bool load(uint64_t context, const char* path, uint64_t& handle) {
    std::ifstream file(path, std::ios::binary);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    return !bytes.empty() && bytes.size() <= UINT32_MAX &&
        novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &handle) == 0;
}
}

int main(int argc, char** argv) {
    uint64_t context = 0, caller = 0, method = 0, dependency = 0;
    if (argc != 3 || novaclr_create(NOVACLR_ABI_V1, &context) ||
        !load(context, argv[1], caller) ||
        novaclr_resolve(context, caller, "Entry", "Invoke", "i32(i32)", &method)) return 1;
    const int32_t arg = 4;
    const auto check = [&](uint32_t depth, uint64_t budget, int32_t expected) {
        novaclr::interp::Options options;
        options.max_depth = depth;
        options.budget = budget;
        int32_t result = -123;
        const auto status = novaclr::host::invoke(context, method, &arg, 1, &result, options);
        if (status == expected && result == (expected == 0 ? 23 : -123)) return true;
        std::fprintf(stderr, "expected %d got %d result %d\n", expected, status, result);
        return false;
    };
    // Four IL operations in Invoke and six in Combine. Reuse the very same
    // caller handle across missing, unique and ambiguous dependency states.
    const bool ok = check(2, 10, 5) && load(context, argv[2], dependency) &&
        check(1, 10, 7) && check(2, 4, 7) && check(2, 9, 7) && check(2, 10, 0) &&
        load(context, argv[2], dependency) && check(2, 10, 5);
    if (novaclr_destroy(context) || !ok) return 1;
    std::puts("PASS depth, shared IL budget, unchanged output, late load and duplicate rejection");
    return 0;
}
