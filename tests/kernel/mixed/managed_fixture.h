#ifndef NOVACLR_TEST_MIXED_MANAGED_FIXTURE_H
#define NOVACLR_TEST_MIXED_MANAGED_FIXTURE_H

#include "fixture.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"

namespace fixture {

struct ManagedInput {
    metadata::CliImage client;
    loader::FrameworkInput core{read("System.Private.CoreLib.dll"), "win-x64"};
    loader::FrameworkInput runtime{read("System.Runtime.dll"), "win-x64"};
    loader::FrameworkInput collections{read("System.Collections.dll"), "win-x64"};
    types::BindingScope scope{{&client, &core.image(), &runtime.image(), &collections.image()},
                              {&core, &runtime, &collections}};

    explicit ManagedInput(const char* name) : client(read_image(name)) {}

private:
    struct File {
        std::vector<std::uint8_t> bytes;
        operator Bytes() const { return {bytes.data(), static_cast<std::uint32_t>(bytes.size())}; }
    };

    static File read(const char* name) {
        std::ifstream stream(name, std::ios::binary | std::ios::ate);
        const auto length = static_cast<std::streamoff>(stream.tellg());
        check(length > 0 && length <= 64 * 1024 * 1024, "invalid framework size");
        File result;
        result.bytes.resize(static_cast<std::size_t>(length));
        stream.seekg(0);
        stream.read(reinterpret_cast<char*>(result.bytes.data()), length);
        check(stream.good(), "framework read failed");
        return result;
    }
};

}  // namespace fixture

#endif
