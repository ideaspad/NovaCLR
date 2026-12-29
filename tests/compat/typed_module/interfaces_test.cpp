#include "vm/typed/plan.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace {

using namespace novaclr::vm::typed;
namespace md = novaclr::metadata;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

uint32_t token(const Module& module, std::string_view name) {
    for (uint32_t row = 1; row <= module.tables.count(2); ++row) {
        if (module.tables.string(module.tables.get(2, row, 1)) == name) {
            return 0x02000000u | row;
        }
    }
    throw std::runtime_error("test type missing");
}

void check_invalid(const Image& image, size_t offset, uint32_t target) {
    auto bytes = image.bytes;
    CHECK((target & 0xffffffu) < 64 && bytes.at(offset + 1) == 0);
    bytes.at(offset) = static_cast<uint8_t>(target << 2);
    const auto changed = md::parse_image(bytes.data(), bytes.size());
    try {
        const Module invalid(changed);
    } catch (const md::ParseError& error) {
        CHECK(error.status == 3 && error.offset == offset);
        return;
    }
    throw std::runtime_error("accepted invalid hierarchy edge");
}

void compare(const Module& module, const std::string& reference) {
    std::istringstream rows(reference);
    uint32_t expected = 0, actual = 0;
    int match = 0;
    std::set<std::pair<uint32_t, uint32_t>> pairs;
    while (rows >> expected >> actual >> match) {
        CHECK((match == 0 || match == 1) && pairs.emplace(expected, actual).second);
        const auto target = module.type(expected);
        const auto source = module.type(actual);
        CHECK(target.kind == Kind::Object && target.token == expected);
        CHECK(source.kind == Kind::Object && source.token == actual);
        CHECK(module.assignable(target, source) == (match != 0));
    }
    CHECK(rows.eof() && pairs.size() == 100);
}

// The fixture has 16-bit metadata and string indices. Change only the
// representation of existing edges, retaining the same reflection oracle.
void check_aliases(const Module& module, size_t contract, const std::string& reference) {
    const auto& tables = module.tables;
    auto bytes = module.image.bytes;
    const auto put = [&](size_t at, uint32_t value) {
        CHECK(value < 65536);
        bytes.at(at) = static_cast<uint8_t>(value);
        bytes.at(at + 1) = static_cast<uint8_t>(value >> 8);
    };
    const auto alias = [&](std::string_view spare, std::string_view name, uint32_t scope) {
        const auto target = token(module, name) & 0xffffffu;
        for (uint32_t row = 1; row <= tables.count(1); ++row) {
            if (tables.string(tables.get(1, row, 1)) != spare) continue;
            put(tables.offset(1, row, 0), scope);
            put(tables.offset(1, row, 1), tables.get(2, target, 1));
            put(tables.offset(1, row, 2), tables.get(2, target, 2));
            return row;
        }
        throw std::runtime_error("missing spare TypeRef");
    };
    const auto family = alias("Environment", "Family", 4u); // Module, row 1
    const auto middle = alias("Math", "Middle", (family << 2) | 3u);
    const auto face = alias("ConsoleColor", "IBase", 4u);
    const auto base = tables.offset(2, token(module, "Derived") & 0xffffffu, 3);
    put(base, (middle << 2) | 1u);
    put(contract, (face << 2) | 1u);
    const auto changed = md::parse_image(bytes.data(), bytes.size());
    const Module resolved(changed);
    CHECK(allowed_instance(resolved, token(resolved, "Leaf")));
    compare(resolved, reference);

    // Same name, different scope. No implicit cross-assembly binding.
    put(tables.offset(1, face, 0), tables.get(1, face, 0));
    const auto external = md::parse_image(bytes.data(), bytes.size());
    const Module unresolved(external);
    CHECK(!unresolved.assignable(unresolved.type(token(unresolved, "IBase")),
                                 unresolved.type(token(unresolved, "ILeft"))));

    put(tables.offset(1, family, 0), tables.get(1, family, 0));
    const auto other_base = md::parse_image(bytes.data(), bytes.size());
    const Module no_base(other_base);
    CHECK(!allowed_instance(no_base, token(no_base, "Leaf")));

    put(tables.offset(1, family, 0), (middle << 2) | 3u);
    const auto cycle = md::parse_image(bytes.data(), bytes.size());
    try {
        const Module invalid(cycle);
        throw std::runtime_error("accepted cyclic TypeRef scope");
    } catch (const md::ParseError& error) {
        CHECK(error.status == 3 && error.offset == tables.offset(1, middle, 0));
    }
}

void check_relations(const Image& image, const std::string& reference) {
    const Module module(image);
    const auto& tables = module.tables;
    compare(module, reference);
    const auto left = token(module, "ILeft");
    const auto base = token(module, "Base");
    CHECK(!allowed_instance(module, left) && !allowed_instance(module, base));
    CHECK(allowed_instance(module, token(module, "Leaf")));
    CHECK(module.assignable(module.type(left), {Kind::Null}));
    CHECK(module.field(0x04000001u).type == module.type(token(module, "IBase")));
    bool upcast = false;
    for (const auto& method : image.methods) {
        if (method.name == "Upcast") {
            const auto signature = module.signature(method.token);
            CHECK(signature.result == module.type(left));
            CHECK(signature.parameters == std::vector<Type>{module.type(base)});
            upcast = true;
        }
    }
    CHECK(upcast);
    try {
        module.type(token(module, "IOpen`1"));
        throw std::runtime_error("accepted open interface");
    } catch (const md::ParseError& error) {
        CHECK(error.status == 5);
    }
    for (uint32_t row = 1; row <= tables.count(9); ++row) {
        if (tables.get(9, row, 0) == (left & 0xffffffu)) {
            const auto offset = tables.offset(9, row, 1);
            check_invalid(image, offset, left);
            check_invalid(image, offset, base);
            check_aliases(module, offset, reference);
            check_invalid(image, tables.offset(2, token(module, "Derived") & 0xffffffu, 3),
                          token(module, "Open`1"));
            return;
        }
    }
    throw std::runtime_error("missing interface edge");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 3);
        std::ifstream dll(argv[1], std::ios::binary);
        std::ifstream rows(argv[2]);
        CHECK(dll && rows);
        const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{dll}, {});
        const std::string reference(std::istreambuf_iterator<char>{rows}, {});
        check_relations(md::parse_image(bytes.data(), bytes.size()), reference);
        std::puts("100 assignability pairs in two encodings and hierarchy rejections OK");
        return 0;
    } catch (const md::ParseError& error) {
        std::fprintf(stderr, "metadata %d at %zu: %s\n", error.status, error.offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "interface check failed: %s\n", error.what());
    }
    return 1;
}
