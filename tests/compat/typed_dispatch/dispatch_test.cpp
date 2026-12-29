#include "novaclr.h"
#include "vm/typed/dispatch.h"
#include "vm/typed/plan.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace typed = novaclr::vm::typed;
namespace metadata = novaclr::metadata;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

void check_map(const typed::Module& module, std::istream& row) {
    uint32_t method, count;
    CHECK(row >> method >> count);
    std::map<uint32_t, uint32_t> expected;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t receiver, target;
        CHECK(row >> receiver >> target);
        CHECK(expected.emplace(receiver, target).second);
    }
    CHECK(typed::virtual_targets(module, method) == expected);
}

void reject(const typed::Module& module, uint32_t token, int32_t status) {
    try {
        typed::virtual_targets(module, token);
    } catch (const metadata::ParseError& error) {
        CHECK(error.status == status && error.offset < module.image.bytes.size());
        CHECK(error.reason && *error.reason);
        return;
    }
    throw std::runtime_error("invalid virtual target accepted");
}

void reject_mutations(const typed::Module& module, std::istream& row) {
    uint32_t original, child;
    CHECK(row >> original >> child);
    for (uint32_t token : {original, child}) {
        auto bytes = module.image.bytes;
        const size_t index = module.tables.offset(6, token & 0x00ffffffu, 2);
        // Make Root.Score final, or reduce Middle.Score from public to family.
        bytes.at(index) = static_cast<uint8_t>(token == original ? bytes[index] | 0x20u
                                                                : (bytes[index] & 0xf8u) | 4u);
        const auto altered = metadata::parse_image(bytes.data(), bytes.size());
        const typed::Module invalid(altered);
        reject(invalid, original, 3);
        reject(invalid, child, 3);
    }
}

void check_call(uint64_t context, uint64_t assembly, std::istream& row) {
    std::string name;
    int32_t arg, expected;
    CHECK(row >> name >> arg >> expected);
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "DispatchCases", name.c_str(), "i32(i32)", &method) == 0);
    CHECK(method != 0);
    int32_t actual = expected == 0 ? 1 : 0;
    const int32_t status = novaclr_invoke_i32(context, method, &arg, 1, &actual);
    if (status != 0 || actual != expected) {
        uint32_t needed = 0;
        CHECK(novaclr_diagnostic(nullptr, 0, &needed) == 0 && needed > 0);
        std::vector<char> message(needed);
        CHECK(novaclr_diagnostic(message.data(), needed, &needed) == 0);
        std::fprintf(stderr, "%s(%d): status=%d expected=%d actual=%d %s\n",
                     name.c_str(), arg, status, expected, actual, message.data());
        throw std::runtime_error("callvirt mismatch");
    }
}

metadata::Image load(const char* path, uint64_t context, uint64_t& assembly) {
    std::ifstream dll(path, std::ios::binary);
    CHECK(dll);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(dll), std::istreambuf_iterator<char>()};
    CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
    CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0);
    CHECK(assembly != 0);
    return metadata::parse_image(bytes.data(), bytes.size());
}

void compare(const char* dll, const char* rows, uint64_t context, size_t& line_number) {
    uint64_t assembly = 0;
    const auto image = load(dll, context, assembly);
    const typed::Module module(image);
    std::ifstream file(rows);
    CHECK(file);
    std::string line;
    size_t maps = 0, calls = 0, unsupported = 0, invalid = 0;
    while (std::getline(file, line)) {
        ++line_number;
        std::istringstream row(line);
        char op;
        CHECK(row >> op);
        if (op == 'M') {
            check_map(module, row);
            ++maps;
        } else if (op == 'R') {
            uint32_t token;
            CHECK(row >> token);
            reject(module, token, 5);
            ++unsupported;
        } else if (op == 'X') {
            reject_mutations(module, row);
            invalid += 2;
        } else {
            CHECK(op == 'I');
            check_call(context, assembly, row);
            ++calls;
        }
        CHECK((row >> std::ws).eof());
    }
    CHECK(file.eof() && maps == 14 && calls == 84 && unsupported == 5 && invalid == 2);
    std::printf("maps=%zu calls=%zu unsupported=%zu invalid=%zu\n", maps, calls, unsupported, invalid);
}

}  // namespace

int main(int argc, char** argv) {
    uint64_t context = 0;
    if (argc != 3 || novaclr_create(NOVACLR_ABI_V1, &context) != 0) {
        return 1;
    }
    size_t line_number = 0;
    bool success = false;
    try {
        compare(argv[1], argv[2], context, line_number);
        success = true;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "dispatch row %zu: %s\n", line_number, error.what());
    } catch (const metadata::ParseError& error) {
        std::fprintf(stderr, "dispatch row %zu: error %d at %zu (%s)\n",
                     line_number, error.status, error.offset, error.reason);
    }
    return novaclr_destroy(context) == 0 && success ? 0 : 1;
}
