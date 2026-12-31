#include "prepare/managed_calli.h"

#include "il/decode.h"
#include "loader/framework_input.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace novaclr;
using namespace novaclr::types;
using namespace novaclr::prepare;
using Index = std::uint32_t;

void check(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(what);
}

std::vector<std::uint8_t> read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = file.tellg();
    check(length > 0 && length <= UINT32_MAX, "unreadable image");
    std::vector<std::uint8_t> result(static_cast<std::size_t>(length));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(result.data()), length);
    check(file.good(), "image read failed");
    return result;
}

Bytes view(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<Index>(data.size())};
}

template<class F>
void expect(const char* name, Error expected, F action) {
    try {
        action();
    } catch (const Failure& reason) {
        std::printf("reject %s: %s offset=%u\n", name, reason.reason,
                    static_cast<unsigned>(reason.il_offset));
        if (reason.code == expected) return;
        throw;
    }
    throw std::runtime_error(name);
}

void run(const char* path, const std::filesystem::path& framework) {
    using loader::FrameworkInput;
    const metadata::CliImage image(view(read(path)));
    const FrameworkInput core(view(read(framework / "System.Private.CoreLib.dll")), "win-x64");
    const FrameworkInput runtime(view(read(framework / "System.Runtime.dll")), "win-x64");
    const BindingScope scope({&image, &core.image(), &runtime.image()}, {&core, &runtime});
    InstantiationTable table(scope);
    const auto entry = [&](std::string_view name) -> MethodId {
        for (Index i = 1; i <= image.tables().rows(6); ++i) {
            const auto token = 0x06000000u | i;
            if (image.method(token).name == name) return table.entry({0, token});
        }
        throw std::runtime_error("method not found");
    };
    const auto code = [&](MethodId id) {
        return il::decode(image.body(table.method(id).definition.token).il);
    };
    const auto one = [&](MethodId id, il::Code operation) {
        for (auto instruction : code(id)) {
            if (instruction.code == operation) return instruction;
        }
        throw std::runtime_error("instruction not found");
    };
    const auto managed = entry("Managed");
    const auto twice = entry("Twice");
    const auto call = one(managed, il::Code::Calli);
    auto sites = managed_function_sites(table, managed);
    check(sites.functions.size() == 1 && sites.functions[0] == twice && sites.locals[0] == 0,
          "local is not an exact function");
    check(sites.target(table, managed, call.operand, call.il_offset) == twice, "wrong indirect target");
    const auto verify = [&](MethodId caller, MethodId expected, unsigned count) {
        auto prepared = managed_function_sites(table, caller);
        unsigned found = 0;
        for (const auto& instruction : code(caller)) {
            if (instruction.code != il::Code::Calli) continue;
            check(prepared.target(table, caller, instruction.operand, instruction.il_offset) == expected,
                  "wrong call site");
            ++found;
        }
        check(found == count, "wrong site count");
    };
    verify(entry("Local"), twice, 2);
    verify(entry("Empty"), entry("Unit"), 1);
    const auto closed = entry("Closed");
    const auto identity = table.bind_method(closed, one(closed, il::Code::Ldftn).operand);
    verify(closed, identity, 1);
    const auto invoke = entry("UseGeneric");
    const auto generic = table.bind_method(invoke, one(invoke, il::Code::Call).operand);
    verify(generic, identity, 1);
    for (const auto* name : {"Unsigned", "Distinct", "BadReturn", "Plus", "Unit"}) {
        expect(name, Error::BadImage, [&] { validate_managed_calli(table, managed, call.operand, entry(name)); });
    }
    for (const auto* name : {"UnmanagedTarget", "Instance"}) {
        expect(name, Error::Unsupported, [&] { validate_managed_calli(table, managed, call.operand, entry(name)); });
    }
    for (const auto* name : {"Native", "Naked", "Branch"}) {
        expect(name, Error::Unsupported, [&] { (void)managed_function_sites(table, entry(name)); });
    }
    for (const auto* name : {"Raw", "Erased"}) {
        expect(name, Error::BadImage, [&] { (void)managed_function_sites(table, entry(name)); });
    }
    const auto local = image.body(table.method(managed).definition.token).local_signature;
    for (const auto token : {0x11000000u, 0x11ffffffu, 0x06000001u, local}) {
        expect("token", Error::BadImage, [&] { validate_managed_calli(table, managed, token, twice); });
    }
    const auto native = one(entry("Native"), il::Code::Calli);
    expect("standalone unmanaged", Error::Unsupported, [&] {
        validate_managed_calli(table, managed, native.operand, twice);
    });
    expect("zero target", Error::BadImage, [&] { validate_managed_calli(table, managed, call.operand, 0); });
    expect("site offset", Error::BadImage, [&] { sites.target(table, managed, call.operand, call.il_offset + 1); });
    expect("site signature", Error::BadImage, [&] { sites.target(table, managed, native.operand, call.il_offset); });
    expect("caller", Error::BadArgument, [&] { sites.target(table, twice, call.operand, call.il_offset); });
    InstantiationTable other(scope);
    expect("cross table", Error::BadArgument, [&] { sites.target(other, managed, call.operand, call.il_offset); });
    validate_managed_calli(table, managed, call.operand, twice);
    std::puts("managed calli signatures and local provenance passed");
}
}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "expected CalliCases.dll and Windows framework directory");
        run(argv[1], argv[2]);
        return 0;
    } catch (const novaclr::Failure& error) {
        std::fprintf(stderr, "unexpected %d %s token=%08x offset=%u\n", static_cast<int>(error.code),
                     error.reason, static_cast<unsigned>(error.token), static_cast<unsigned>(error.il_offset));
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
