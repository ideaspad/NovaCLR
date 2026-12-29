#include "vm/typed/plan.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>

namespace {

using namespace novaclr::vm::typed;
namespace md = novaclr::metadata;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

uint32_t find(const Module& module, std::string_view name) {
    for (uint32_t row = 1; row <= module.tables.count(2); ++row) {
        if (module.tables.string(module.tables.get(2, row, 1)) == name) {
            return 0x02000000u | row;
        }
    }
    throw std::runtime_error("missing test type");
}

void expect_invalid(const Image& image) {
    try {
        const Module bad(image);
    } catch (const md::ParseError& error) {
        CHECK(error.status == 3);
        return;
    }
    throw std::runtime_error("accepted invalid type hierarchy");
}

void check_module(const Image& image) {
    const Module module(image);
    const auto& tables = module.tables;
    CHECK(module.classes.size() == tables.count(2));
    CHECK(module.owners.size() == tables.count(4) + tables.count(6));
    const uint32_t counter = find(module, "Counter");
    const uint32_t sample = find(module, "Sample");
    const uint32_t update = find(module, "Update");
    const uint32_t closure = find(module, "<>c");
    CHECK(allowed_instance(module, counter) && allowed_instance(module, closure));
    CHECK(!allowed_instance(module, find(module, "Language14")));
    CHECK(!allowed_instance(module, update) && module.classes.at(update).delegate);
    const auto initializer = module.classes.at(closure).initializer;
    CHECK(module.owners.at(initializer) == closure);
    CHECK(image.methods.at((initializer & 0xffffffu) - 1).name == ".cctor");
    unsigned field_count = 0;
    for (const auto& owner : module.owners) {
        if (owner.second == counter && (owner.first >> 24) == 4) {
            ++field_count;
        }
    }
    CHECK(field_count == 2);
    CHECK(module.assignable({Kind::Object}, {Kind::Delegate, update}));
    CHECK(module.assignable({Kind::Delegate}, {Kind::Delegate, update}));
    CHECK(module.assignable({Kind::Object, counter}, {Kind::Null}));
    CHECK(!module.assignable({Kind::Object}, {Kind::I32}));
    CHECK(!module.assignable({Kind::ByRef}, {Kind::Null}));
    CHECK(!module.assignable({Kind::Object, sample}, {Kind::Object, counter}));

    // The simple names remain unchanged, but a different facade token must
    // not grant runtime object or delegate status.
    const uint32_t root_ref = module.classes.at(counter).base & 0xffffffu;
    const uint32_t assembly = tables.get(1, root_ref, 0) >> 2;
    const auto key = tables.blob(tables.get(35, assembly, 5));
    CHECK(key.size == 8);
    {
        auto other = image;
        other.bytes.at(key.offset) ^= 1;
        const Module alternate(other);
        CHECK(!allowed_instance(alternate, counter));
        CHECK(!alternate.classes.at(update).delegate);
    }

    // Use checked small RIDs in this fixture. Only the low byte changes.
    const auto child = counter & 0xffffffu;
    const auto parent = sample & 0xffffffu;
    CHECK(parent < 64 && child < 64 && tables.get(2, child, 3) < 256);
    auto modified = image;
    const auto base = tables.offset(2, child, 3);
    modified.bytes.at(base) = static_cast<uint8_t>(parent << 2);
    expect_invalid(modified); // Sample is sealed.
    modified.bytes.at(tables.offset(2, parent, 0) + 1) &= 0xfe;
    {
        const Module derived(modified);
        CHECK(allowed_instance(derived, counter));
        CHECK(derived.assignable({Kind::Object, sample}, {Kind::Object, counter}));
        CHECK(!derived.assignable({Kind::Object, counter}, {Kind::Object, sample}));
    }
    modified.bytes.at(tables.offset(2, parent, 0)) |= 0x10;
    CHECK(!allowed_instance(Module(modified), counter));
    modified.bytes.at(base) = static_cast<uint8_t>(child << 2);
    expect_invalid(modified);
    CHECK(allowed_instance(module, counter));
}

}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 2);
        std::ifstream file(argv[1], std::ios::binary);
        CHECK(file);
        const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
        check_module(md::parse_image(bytes.data(), bytes.size()));
        std::puts("TASK-025/027 typed module checks OK");
        return 0;
    } catch (const md::ParseError& error) {
        std::fprintf(stderr, "file offset %zu: %s\n", error.offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "typed module checks failed: %s\n", error.what());
    }
    return 1;
}
