#include "vm/interop/imports.h"

#include "metadata/image.h"
#include "metadata/tables.h"

#include <cstdio>
#include <cstring>
#include <exception>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <thread>

namespace {

using namespace novaclr::vm::interop;
using novaclr::metadata::PeView;
using novaclr::metadata::Tables;

void require(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

template<class Operation>
Error reject(int32_t status, uint32_t token, Operation operation, Site site = {}) {
    try {
        operation();
    } catch (const Error& e) {
        if (e.status == status && e.method == token && e.site.caller == site.caller &&
            e.site.il_offset == site.il_offset && e.reason && *e.reason) {
            return e;
        }
        throw;
    }
    throw std::runtime_error("unexpected success");
}

uint32_t calls = 0;
Imports* active = nullptr;
uint32_t current = 0;

int32_t bits(uint32_t value) {
    int32_t result;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

int32_t combine(int32_t first, int32_t second) {
    ++calls;
    return bits(static_cast<uint32_t>(first) * 3u - static_cast<uint32_t>(second));
}

int32_t twice(int32_t value) {
    ++calls;
    return bits(static_cast<uint32_t>(value) * 2u);
}

int32_t constant() {
    ++calls;
    return 19;
}

int32_t nested(int32_t value) {
    ++calls;
    int32_t out = 77;
    reject(8, current, [&] { active->invoke(current, &value, 1, out); });
    reject(8, 0, [] { active->close(); });
    require(out == 77, "nested output changed");
    return value;
}

int32_t throwing(int32_t) {
    ++calls;
    throw std::runtime_error("test exception");
}

uint32_t method(const Tables& tables, std::string_view name) {
    for (uint32_t i = 1; i <= tables.count(6); ++i) {
        if (tables.string(tables.get(6, i, 3)) == name) {
            return 0x06000000 | i;
        }
    }
    throw std::runtime_error("fixture method missing");
}

void check_corruption(const PeView& image, const Tables& tables) {
    auto copy = image.bytes();
    const size_t first = tables.offset(28, 1, 1);
    const size_t second = tables.offset(28, 2, 1);
    const auto token = 0x06000000 | (tables.get(28, 1, 1) >> 1);
    auto parse = [&] { const Imports invalid{PeView(copy)}; };
    std::memcpy(copy.data() + second, copy.data() + first, tables.offset(28, 1, 2) - first);
    require(reject(3, token, parse).file_offset == second, "duplicate ImplMap location");

    copy = image.bytes();
    const auto module = tables.offset(28, 1, 3);
    std::memset(copy.data() + module, 0, tables.offset(28, 2, 0) - module);
    require(reject(3, 0, parse).file_offset == module, "invalid ModuleRef location");

    copy = image.bytes();
    const auto ordinary = method(tables, "Ordinary");
    const auto flags = tables.offset(6, ordinary & 0x00ffffff, 2);
    copy[flags + 1] |= 0x20;
    require(reject(3, ordinary, parse).file_offset == flags, "missing ImplMap location");
}

void check_imports(Imports& imports, Imports& independent, uint32_t ordinary) {
    std::map<std::string, uint32_t> methods;
    for (const auto& [token, d] : imports.declarations()) {
        methods.emplace(d.name, token);
        std::printf("%08X %s %s %s %04X ", token, d.name.c_str(), d.module.c_str(), d.entry.c_str(),
                    static_cast<unsigned>(d.flags));
        for (const auto b : d.signature) {
            std::printf("%02X", static_cast<unsigned>(b));
        }
        std::puts("");
    }
    const auto unary = methods.at("Twice");
    const auto binary = methods.at("Combine");
    const auto no_args = methods.at("Constant");
    const auto error = methods.at("Throwing");
    const auto platform = Convention::Platform;
    const Site site{ordinary, 12};
    int32_t output = -42;
    int32_t input = 8;
    auto invoke = [&](uint32_t token) { imports.invoke(token, &input, 1, output, site); };
    auto allow = [&](uint32_t token) {
        imports.permit(token, "NovaFixture", "twice", platform, twice);
    };
    reject(8, unary, [&] { invoke(unary); }, site);
    reject(4, ordinary, [&] { allow(ordinary); });
    const auto other = methods.at("Other");
    reject(4, other, [&] { allow(other); });
    reject(4, unary, [&] { imports.permit(unary, "novafixture", "twice", platform, twice); });
    reject(4, unary, [&] { imports.permit(unary, "NovaFixture", "Twice", platform, twice); });
    reject(4, unary, [&] { imports.permit(unary, "NovaFixture", "twice", platform, constant); });
    reject(4, unary, [&] {
        imports.permit(unary, "NovaFixture", "twice", Convention::Cdecl, twice);
    });
    reject(2, unary, [&] {
        imports.permit(unary, "NovaFixture", "twice", platform, static_cast<decltype(&twice)>(nullptr));
    });
    for (const auto* name : {"WrongType", "LastError", "StdCall", "Marshalled", "Modified",
                             "Path", "Inexact"}) {
        const auto token = methods.at(name);
        require(reject(5, token, [&] { allow(token); }).file_offset != 0, "unsupported location");
    }
    allow(unary);
    reject(8, unary, [&] { allow(unary); });
    imports.permit(binary, "NovaFixture", "combine", Convention::Cdecl, combine);
    imports.permit(no_args, "NovaFixture", "constant", platform, constant);
    imports.permit(error, "NovaFixture", "throwing", platform, throwing);
    current = methods.at("Nested");
    imports.permit(current, "NovaFixture", "nested", platform, nested);
    imports.seal();
    independent.seal();
    reject(4, unary, [&] { independent.invoke(unary, &input, 1, output); });
    independent.close();
    reject(8, 0, [&] { imports.seal(); });
    reject(8, unary, [&] { allow(unary); });
    reject(2, unary, [&] { imports.invoke(unary, nullptr, 1, output, site); }, site);
    reject(2, binary, [&] { invoke(binary); }, site);
    reject(4, ordinary, [&] { invoke(ordinary); }, site);
    for (const auto* name : {"Unregistered", "Other", "Alias"}) {
        const auto token = methods.at(name);
        const auto e = reject(4, token, [&] { invoke(token); }, site);
        require(e.file_offset == imports.declarations().at(token).map_offset, "missing permit location");
    }
    std::exception_ptr failure;
    std::thread secondary([&] {
        try {
            reject(8, unary, [&] { invoke(unary); }, site);
            reject(8, 0, [&] { imports.close(); });
        } catch (...) {
            failure = std::current_exception();
        }
    });
    secondary.join();
    if (failure) {
        std::rethrow_exception(failure);
    }
    require(output == -42 && calls == 0, "rejected call had side effects");
    const auto thrown = reject(6, error, [&] { invoke(error); }, site);
    require(thrown.file_offset == imports.declarations().at(error).map_offset, "target failure location");
    require(output == -42 && calls == 1, "failed target committed output or retried");
    active = &imports;
    invoke(current);
    active = nullptr;
    require(output == input && calls == 2, "failed to recover after exception");
    for (int32_t x : {-13, 0, 7, INT32_MIN, INT32_MAX}) {
        const int32_t args[] = {x, 7};
        int32_t a = 0, b = 0, c = 0;
        imports.invoke(binary, args, 2, a);
        imports.invoke(unary, args, 1, b);
        imports.invoke(no_args, nullptr, 0, c);
        std::printf("values %d %d %d %d\n", x, a, b, c);
    }
    imports.close();
    output = -42;
    reject(8, unary, [&] { invoke(unary); }, site);
    reject(8, unary, [&] { allow(unary); });
    reject(8, 0, [&] { imports.close(); });
    require(output == -42 && calls == 17, "closed table still active");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2, "expected Reference.dll");
        std::ifstream stream(argv[1], std::ios::binary);
        require(stream.good(), "cannot read Reference.dll");
        std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(stream), {}};
        const PeView image(bytes);
        const Tables tables(image);
        check_corruption(image, tables);
        const auto ordinary = method(tables, "Ordinary");
        Imports imports(image);
        Imports independent(image);
        std::vector<uint8_t>().swap(bytes);
        check_imports(imports, independent, ordinary);
        return 0;
    } catch (const Error& e) {
        std::fprintf(stderr, "interop %d method %08X file %zu caller %08X IL %u %s\n",
                     e.status, e.method, e.file_offset, e.site.caller, e.site.il_offset, e.reason);
    } catch (const novaclr::metadata::ParseError& e) {
        std::fprintf(stderr, "metadata %d file %zu %s\n", e.status, e.offset, e.reason);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    return 1;
}
