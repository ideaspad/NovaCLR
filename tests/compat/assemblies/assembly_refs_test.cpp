#include "metadata/assembly_refs.h"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>

namespace {

using namespace novaclr::metadata;

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); \
        return false; \
    } \
} while (0)

struct Loaded {
    size_t index;
    std::string identity;
};

Loaded load(AssemblyCatalog& catalog, const std::string& root, const std::string& name) {
    std::ifstream stream(root + "/" + name + ".dll", std::ios::binary);
    if (!stream) {
        throw ParseError{2, 0, "missing fixture"};
    }
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{stream}, {});
    const PeView pe(bytes);
    const Tables tables(pe);
    return {catalog.add(pe, tables), read_assembly_identity(pe, tables)};
}

template<class Action>
bool rejects(int32_t status, Action action) {
    try {
        action();
    } catch (const ParseError& error) {
        return error.status == status && error.reason[0] && error.offset != 0;
    }
    return false;
}

bool run(const std::string& root) {
    AssemblyCatalog catalog;
    std::map<std::string, Loaded> loaded;
    for (const auto* name : {"Facade", "Relay", "Impl", "System.Runtime", "System.Private.CoreLib"}) {
        std::printf("Reading %s\n", name);
        loaded.emplace(name, load(catalog, root, name));
    }
    std::ifstream expected(root + "/oracle.tsv");
    std::string line;
    size_t count = 0;
    while (std::getline(expected, line)) {
        std::istringstream fields(line);
        std::array<std::string, 5> row;
        for (auto& value : row) {
            CHECK(std::getline(fields, value, '\t'));
        }
        const Loaded& source = loaded.at(row[0]);
        const Loaded& target = loaded.at(row[2]);
        const auto result = catalog.resolve(source.identity, row[1]);
        CHECK(target.identity == row[4]);
        CHECK(result.module == target.index);
        CHECK(result.type_rid == std::stoul(row[3]));
        ++count;
    }
    CHECK(count == 9);
    const auto source = loaded.at("Facade");
    CHECK(catalog.resolve(source.index, 1, "Example.Outer+Inner").type_rid == 3);
    CHECK(rejects(3, [&] { load(catalog, root, "BadToken"); }));
    CHECK(rejects(3, [&] { load(catalog, root, "Malformed"); }));
    CHECK(rejects(4, [&] { load(catalog, root, "Ambiguous"); }));
    load(catalog, root, "CycleB");
    for (const auto* invalid : {"CycleA", "WrongVersion", "WrongKey", "WrongCulture"}) {
        const auto from = load(catalog, root, invalid);
        CHECK(rejects(4, [&] { catalog.resolve(from.identity, "Example.Outer"); }));
        CHECK(catalog.resolve(source.identity, "Example.Outer").type_rid == 2);
    }
    AssemblyCatalog missing;
    const auto from = load(missing, root, "Facade");
    CHECK(rejects(4, [&] { missing.resolve(from.identity, "Example.Outer"); }));
    load(catalog, root, "Impl");
    CHECK(rejects(4, [&] { catalog.resolve(source.identity, "Example.Outer"); }));
    std::puts("NovaCLR: 9 CLR matches, invalid metadata, cycles, ambiguity and identity mismatches rejected");
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        return argc == 2 && run(argv[1]) ? 0 : 1;
    } catch (const novaclr::metadata::ParseError& error) {
        std::fprintf(stderr, "%d at %zu: %s\n", error.status, error.offset, error.reason);
        return 1;
    }
}
