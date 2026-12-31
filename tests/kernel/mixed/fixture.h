#ifndef NOVACLR_TEST_MIXED_FIXTURE_H
#define NOVACLR_TEST_MIXED_FIXTURE_H

#include "aot/mixed_manifest.h"
#include "prepare/call_plan.h"

#include <fstream>
#include <stdexcept>

namespace fixture {

using namespace novaclr;

struct Case {
    const char* name;
    std::int32_t input;
    std::int32_t expected;
};

// Independent assertions also checked by tests/kernel/calls/Oracle.cs.
constexpr Case cases[] = {
    {"Twice", 5, 15}, {"Sum", 9, 45}, {"Remote", 7, 22},
    {"Initialized", 1, 142}, {"Pending", 7, 22}, {"Isolated", 0, 13}
};

inline void check(bool ok, const char* reason) {
    if (!ok) {
        throw std::runtime_error(reason);
    }
}

inline metadata::CliImage read_image(const char* name) {
    std::ifstream stream(name, std::ios::binary | std::ios::ate);
    const auto length = static_cast<std::streamoff>(stream.tellg());
    check(length > 0 && length <= 65536, "invalid fixture image size");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    stream.seekg(0);
    stream.read(reinterpret_cast<char*>(bytes.data()), length);
    check(stream.good(), "fixture read failed");
    return metadata::CliImage({bytes.data(), static_cast<std::uint32_t>(length)});
}

struct Inputs {
    metadata::CliImage client = read_image("Calls.dll");
    metadata::CliImage provider = read_image("Provider.dll");
    types::BindingScope scope{{&client, &provider}};

    types::MethodId resolve(types::InstantiationTable& table, const Case& test) const {
        return table.entry({0, client.resolve_i32("Sample.Calls", test.name, "i32(i32)")});
    }
};

}  // namespace fixture

#endif
