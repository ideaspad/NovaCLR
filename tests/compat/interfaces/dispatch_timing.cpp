// Run every generated Timing entry through the public scalar ABI. Preserve
// each failure instead of stopping before the adjacent control entries.
#include <novaclr.h>

#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

namespace {
void diagnostic(const char* entry, int status) {
    char buffer[2048]{};
    uint32_t needed = 0;
    novaclr_diagnostic(buffer, sizeof(buffer), &needed);
    std::cerr << entry << " status=" << status << " " << buffer << "\n";
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 3 || novaclr_abi_version() != NOVACLR_ABI_V1) return 2;
    std::ifstream input(argv[1], std::ios::binary);
    if (!input.good()) return 2;
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
    if (bytes.empty() || bytes.size() > UINT32_MAX) return 2;
    uint64_t context = 0, image = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &context)) return 2;
    const auto loaded = novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &image);
    if (loaded) {
        diagnostic("load", loaded);
        novaclr_destroy(context);
        return 2;
    }
    int failed = 0;
    for (int index = 2; index < argc; ++index) {
        uint64_t method = 0;
        const auto status = novaclr_resolve(context, image, "Timing", argv[index], "i32(i32)", &method);
        if (status) diagnostic(argv[index], status);
        for (int32_t x : {-2, 0, 2}) {
            constexpr int32_t sentinel = 0x31357927;
            int32_t result = sentinel;
            const auto code = status ? status : novaclr_invoke_i32(context, method, &x, 1, &result);
            std::cout << argv[index] << "\t" << x << "\t";
            if (code) {
                diagnostic(argv[index], code);
                std::cout << "E" << code << "\n";
                failed = result == sentinel && failed < 2 ? 1 : 2;
            } else {
                std::cout << result << "\n";
            }
        }
    }
    return novaclr_destroy(context) ? 2 : failed;
}
