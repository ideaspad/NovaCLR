#include "novaclr.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

void check(bool success, int line) {
    if (success) return;
    char diagnostic[2048]{};
    uint32_t needed;
    novaclr_diagnostic(diagnostic, sizeof(diagnostic), &needed);
    std::fprintf(stderr, "ArrayCalls failed at line %d %s\n", line, diagnostic);
    std::exit(1);
}

}  // namespace

int main(int argc, char** argv) {
    check(argc == 3, __LINE__);
    std::ifstream input(argv[1], std::ios::binary), oracle(argv[2]);
    check(input.good() && oracle.good(), __LINE__);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
    check(!bytes.empty() && bytes.size() <= UINT32_MAX, __LINE__);
    uint64_t context = 0, assembly = 0;
    check(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context, __LINE__);
    check(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()),
                       &assembly) == 0 && assembly, __LINE__);
    const char* names[] = {"Publish", "Change", "Observe", "Escape"};
    uint64_t methods[4]{};
    for (size_t i = 0; i < 4; ++i) {
        check(novaclr_resolve(context, assembly, "ArrayCalls", names[i], "i32(i32,i32)",
                              &methods[i]) == 0 && methods[i], __LINE__);
    }
    unsigned token, offset;
    check(static_cast<bool>(oracle >> token >> offset), __LINE__);
    char origin[64]{};
    std::snprintf(origin, sizeof(origin), "invoke: 0x%08X IL_%04X: ", token, offset);
    const auto invoke = [&](size_t method, int32_t x, int32_t y, int32_t expected, int32_t status) {
        const int32_t args[] = {x, y};
        int32_t actual = 0x57260413;
        const auto result = novaclr_invoke_i32(context, methods[method], args, 2, &actual);
        if (result != status || actual != expected) {
            char diagnostic[2048]{};
            uint32_t needed;
            novaclr_diagnostic(diagnostic, sizeof(diagnostic), &needed);
            std::fprintf(stderr, "%s(%d,%d) expected %d/%d got %d/%d %s\n", names[method],
                         x, y, status, expected, result, actual, diagnostic);
            check(false, __LINE__);
        }
        if (status) {
            char diagnostic[2048]{};
            uint32_t needed;
            check(novaclr_diagnostic(diagnostic, sizeof(diagnostic), &needed) == 0, __LINE__);
            check(std::strstr(diagnostic, origin) == diagnostic &&
                  std::strstr(diagnostic, "[ValueTypes.dll!ArrayCalls.Escape]"), __LINE__);
        }
    };
    for (int row = 0; row < 25; ++row) {
        int32_t x, y, published, changed, observed, cleared;
        check(static_cast<bool>(oracle >> x >> y >> published >> changed >> observed >> cleared),
              __LINE__);
        invoke(0, x, y, published, 0);
        invoke(1, y, x, changed, 0);
        invoke(3, x, y, 0x57260413, 5);
        invoke(2, x, y, observed, 0);
        invoke(2, y, x, cleared, 0);
    }
    check((oracle >> std::ws).eof(), __LINE__);
    check(novaclr_destroy(context) == 0, __LINE__);
    std::puts("ArrayCalls: 100 public results, 25 static escape rejections");
}
