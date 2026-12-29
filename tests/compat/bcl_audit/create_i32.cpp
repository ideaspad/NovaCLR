#include "create_i32.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

int main(int argc, char** argv) try {
    if (argc != 2) return 1;
    std::ifstream file(argv[1], std::ios::binary);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    auto core = novaclr::metadata::parse_image(bytes.data(), bytes.size());
    const audit::CreateI32 probe(core);
    constexpr int32_t values[]{0, 1, -1, INT32_MIN, INT32_MAX, 123456789, -987654321};
    for (auto value : values) {
        const auto actual = probe.convert(value);
        if (actual != value) return 2;
        std::cout << value << '\t' << actual << '\n';
    }
    const auto reject = [&]() {
        try {
            const audit::CreateI32 unexpected(core);
        } catch (const std::invalid_argument&) {
            return;
        }
        throw std::runtime_error("accepted modified CoreLib");
    };
    auto& entry = core.methods.at(0x16af);
    core.sha256[0] ^= 1;
    reject();
    core.sha256[0] ^= 1;
    core.bytes.at(entry.il_offset + 0x19) ^= 1;
    reject();
    core.bytes.at(entry.il_offset + 0x19) ^= 1;
    ++entry.il_offset;
    reject();
    --entry.il_offset;
    ++entry.signature_offset;
    reject();
    --entry.signature_offset;
    core.methods.at(0xb34).name.clear();
    reject();
    std::cout << "5 rejected\n";
    return 0;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << error.reason << '\n';
    return 3;
} catch (const novaclr::ir::Error& error) {
    std::cerr << error.reason << '\n';
    return 4;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 5;
}
