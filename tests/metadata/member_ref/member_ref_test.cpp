#include "metadata/member_ref.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace {

namespace md = novaclr::metadata;
using Bytes = std::vector<uint8_t>;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

void reject(const md::Image& image, uint32_t token, int32_t status) {
    md::MemberIdentity out{"before", "type", "old", {1, 2, 3}};
    CHECK(md::read_member_identity(image, token, out) == status);
    CHECK(out.assembly == "before" && out.type == "type" && out.name == "old");
    CHECK(out.signature == Bytes({1, 2, 3}));
}

void verify(md::Image& image) {
    const md::PeView pe(image.bytes);
    const md::Tables tables(pe);
    constexpr uint32_t base = 0x0a000000;
    reject(image, 0x06000001, 3);
    reject(image, base, 3);
    reject(image, base + tables.count(10) + 1, 3);
    reject(md::Image{}, base + 1, 3);
    md::MemberIdentity reused{"before", "type", "old", {1}};
    CHECK(md::read_member_identity(pe, tables, base, reused) == 3);
    CHECK(reused.assembly == "before" && reused.name == "old");

    // Expected values from an independent PEReader over the Release Probe.dll.
    const std::string suffix =
        ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    uint32_t write_line = 0;
    bool found_object = false;
    bool found_type_spec = false;
    md::MemberIdentity console;
    for (uint32_t row = 1; row <= tables.count(10); ++row) {
        if ((tables.get(10, row, 0) & 7) == 4) {
            reject(image, base + row, 5);
            const auto previous = reused;
            CHECK(md::read_member_identity(pe, tables, base + row, reused) == 5);
            CHECK(reused.name == previous.name && reused.type == previous.type);
            CHECK(reused.assembly == previous.assembly && reused.signature == previous.signature);
            found_type_spec = true;
            continue;
        }
        md::MemberIdentity member;
        CHECK(md::read_member_identity(image, base + row, member) == 0);
        CHECK(md::read_member_identity(pe, tables, base + row, reused) == 0);
        CHECK(reused.type == member.type && reused.name == member.name);
        CHECK(reused.assembly == member.assembly && reused.signature == member.signature);
        if (member.type == "System.Console" && member.name == "WriteLine") {
            CHECK(member.assembly == "System.Console" + suffix);
            CHECK(member.signature == Bytes({0x00, 0x01, 0x01, 0x08}));
            write_line = row;
            console = member;
        }
        if (member.type == "System.Object" && member.name == ".ctor") {
            CHECK(member.assembly == "System.Runtime" + suffix);
            CHECK(member.signature == Bytes({0x20, 0, 1}));
            found_object = true;
        }
    }
    CHECK(write_line != 0 && found_object && found_type_spec);

    const uint32_t token = base + write_line;
    const uint32_t type = tables.get(10, write_line, 0) >> 3;
    const uint32_t assembly = tables.get(1, type, 0) >> 2;
    const size_t parent = tables.offset(10, write_line, 0);
    const size_t scope = tables.offset(1, type, 0);
    const size_t flags = tables.offset(35, assembly, 4);
    const auto key = tables.blob(tables.get(35, assembly, 5));
    const auto sig = tables.blob(tables.get(10, write_line, 2));
    CHECK(key.size == 8 && key.offset > 0 && sig.size == 4);

    auto bad = image;
    {
        const md::PeView other(bad.bytes);
        CHECK(tables.belongs_to(pe) && !tables.belongs_to(other));
        CHECK(md::read_member_identity(other, tables, token, reused) == 3);
    }
    bad.bytes.at(parent) |= 7; // Reserved MemberRefParent tag.
    reject(bad, token, 3);
    bad = image;
    bad.bytes.at(scope) = 4; // ResolutionScope points to Module 1.
    reject(bad, token, 5);
    bad = image;
    bad.bytes.at(flags) = 1; // PublicKey set, not a token.
    reject(bad, token, 5);
    bad = image;
    bad.bytes.at(key.offset - 1) = 7;
    reject(bad, token, 3);

    // A real binding must compare all four fields, not just the simple names.
    image.bytes.at(key.offset) ^= 1;
    image.bytes.at(sig.offset + 3) = 0x09;
    md::MemberIdentity changed;
    CHECK(md::read_member_identity(image, token, changed) == 0);
    CHECK(changed.name == console.name && changed.type == console.type);
    CHECK(changed.assembly != console.assembly && console.assembly == "System.Console" + suffix);
    CHECK(changed.signature == Bytes({0, 1, 1, 9}) && console.signature == Bytes({0, 1, 1, 8}));
}

}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 2);
        std::ifstream input(argv[1], std::ios::binary);
        CHECK(input);
        md::Image image;
        image.bytes.assign(std::istreambuf_iterator<char>{input}, {});
        verify(image);
        std::puts("TASK-016 MemberRef identities and rejections OK");
        return 0;
    } catch (const md::ParseError& error) {
        std::fprintf(stderr, "offset %zu: %s\n", error.offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "MemberRef: %s\n", error.what());
    }
    return 1;
}
