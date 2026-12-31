#include "loader/catalog_image.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

using novaclr::Bytes;
using novaclr::Error;
using novaclr::Failure;
using novaclr::loader::CatalogImage;
using novaclr::loader::FrameworkInput;
using novaclr::loader::FrameworkRole;
using Buffer = std::vector<std::uint8_t>;

void check(bool condition, const char* reason) {
    if (!condition) {
        throw std::runtime_error(reason);
    }
}

Buffer read_file(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(file.tellg());
    check(size > 0 && size <= UINT32_MAX, "fixture size");
    Buffer bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(bytes.data()), size);
    check(file.good(), "fixture read");
    return bytes;
}

template<class Operation>
void rejects(Error error, Operation operation) {
    try {
        operation();
    } catch (const Failure& failure) {
        if (failure.code != error) {
            throw;
        }
        return;
    }
    throw std::runtime_error("unexpected framework authorization");
}

void verify_one(const char* path, FrameworkRole role, std::string_view name) {
    auto bytes = read_file(path);
    const Bytes file{bytes.data(), static_cast<std::uint32_t>(bytes.size())};
    rejects(Error::Unsupported, [&] { FrameworkInput wrong(file, "win-x86"); });
    rejects(Error::Unsupported, [&] { FrameworkInput wrong(file, "wasm32"); });
    rejects(Error::Unsupported, [&] { FrameworkInput wrong(file, "browser-wasm"); });
    rejects(Error::Unsupported, [&] { FrameworkInput short_file({file.data, file.size - 1}, "win-x64"); });
    if (role == FrameworkRole::Runtime) {
        rejects(Error::Unsupported, [&] { FrameworkInput swapped(file, "win-x64", FrameworkRole::CoreLib); });
        // The facade is IL-only. Loading the same bytes through the ordinary
        // entry does not grant framework identity even after vector growth.
        std::vector<CatalogImage> catalog;
        catalog.emplace_back(file, true);
        const auto* grant = catalog.front().grant();
        check(grant && grant->role() == role, "framework role");
        catalog.reserve(catalog.capacity() + 1);
        catalog.emplace_back(file, false);
        check(catalog.front().grant() == grant && &*catalog.front() == &grant->image(),
              "framework address changed");
        check(!catalog.back().grant() && catalog.back()->assembly_name() == name &&
              catalog.back().get() != &grant->image(), "ordinary facade acquired a grant");
    }
    if (role == FrameworkRole::CoreLib) {
        rejects(Error::Unsupported, [&] { novaclr::metadata::CliImage ordinary(file); });
    }
    // A byte outside the metadata still contributes to the package digest.
    bytes.back() ^= 1;
    rejects(Error::Unsupported, [&] { FrameworkInput changed(file, "win-x64"); });
    bytes.back() ^= 1;
    const FrameworkInput verified(file, "win-x64", role);
    const FrameworkInput other(file, "win-x64");
    std::fill(bytes.begin(), bytes.end(), std::uint8_t{0});
    check(verified.role() == role && verified.image().assembly_name() == name, "wrong role or identity");
    check(verified.digest().size() == 64 && verified.digest() == other.digest(), "digest mismatch");
    check(verified.image().file().data[0] == 'M' && &verified.image() != &other.image(), "ownership");
    constexpr std::array<std::uint8_t, 8> core = {0x7c, 0xec, 0x85, 0xd7, 0xbe, 0xa7, 0x79, 0x8e};
    constexpr std::array<std::uint8_t, 8> other_key = {0xb0, 0x3f, 0x5f, 0x7f, 0x11, 0xd5, 0x0a, 0x3a};
    check(verified.token() == (role == FrameworkRole::CoreLib ? core : other_key), "binding token");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 5, "expected CoreLib, Runtime, Collections and Console DLLs");
        rejects(Error::BadArgument, [] { FrameworkInput empty({}, "win-x64"); });
        verify_one(argv[2], FrameworkRole::Runtime, "System.Runtime");
        verify_one(argv[3], FrameworkRole::Collections, "System.Collections");
        verify_one(argv[1], FrameworkRole::CoreLib, "System.Private.CoreLib");
        verify_one(argv[4], FrameworkRole::Console, "System.Console");
        std::puts("Framework inputs verified for win-x64 10.0.14");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "framework failure: %s\n", failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "verification failed: %s\n", error.what());
    }
    return 1;
}
