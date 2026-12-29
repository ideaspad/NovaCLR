// Win-x64 .NET 10.0.14. Field and ClassLayout inputs come from the
// implementation image used by the interpolation differential.
#include "metadata/field_data.h"
#include "metadata/image.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace novaclr::metadata;
constexpr uint32_t digits = 0x04002570;
constexpr uint32_t log_table = 0x04002576;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

template<class Fn>
void reject(int32_t status, Fn read) {
    try {
        read();
    } catch (const ParseError& e) {
        check(e.status == status, "unexpected rejection status");
        return;
    }
    throw std::runtime_error("invalid field extent accepted");
}

std::vector<uint8_t> load(const char* path) {
    std::ifstream file(path, std::ios::binary);
    check(file.good(), "cannot open implementation image");
    const std::vector<uint8_t> data{std::istreambuf_iterator<char>(file), {}};
    const PeView pe(data);
    const Tables tables(pe);
    reject(3, [&] { read_core_u64_bytes(pe, tables, digits, 31); });
    reject(3, [&] { read_core_u64_bytes(pe, tables, digits, 33); });
    reject(3, [&] { read_core_u64_bytes(pe, tables, digits, UINT32_MAX); });
    reject(5, [&] { read_core_u64_bytes(pe, tables, log_table, 4); });
    reject(5, [&] { read_core_byte_data(pe, tables, digits, 256); });
    check(read_core_byte_data(pe, tables, log_table, 32).size() == 32, "byte extent");
    return read_core_u64_bytes(pe, tables, digits, 32);
}
}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "expected CoreLib path");
        const auto bytes = load(argv[1]);
        check(bytes.size() == 256 && bytes[0] == 0 && bytes[4] == 1, "invalid copied Int64 data");
        std::cout << "PASS aligned Int64 data, extent, packing and ownership\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    } catch (const novaclr::metadata::ParseError& error) {
        std::cerr << error.status << " " << error.reason << '\n';
        return 1;
    }
}
