#include "base/sha256.h"
#include "bcl/net10/corelib.h"
#include "gc/heap.h"
#include "metadata/image.h"
#include "metadata/pe.h"
#include "metadata/tables.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace {
using namespace novaclr::bcl::net10;

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "BCL failure at " << __LINE__ << " " << #expression << '\n'; \
    std::exit(1); } } while (false)

std::vector<uint8_t> read_file(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    CHECK(stream.good());
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

std::string digest(std::string_view value) {
    const auto bytes = novaclr::base::sha256(reinterpret_cast<const uint8_t*>(value.data()), value.size());
    std::string text;
    constexpr char hex[] = "0123456789abcdef";
    for (uint8_t byte : bytes) {
        text += hex[byte >> 4];
        text += hex[byte & 15];
    }
    return text;
}

void check_hash() {
    CHECK(digest({}) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(digest("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(digest("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(digest(std::string(1000000, 'a')) ==
          "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

void check_profile(CoreLib& core, std::vector<uint8_t> bytes, const std::vector<uint8_t>& reference) {
    CHECK(core.activate(reference.data(), reference.size()) == Error::Identity);
    CHECK(core.activate(bytes.data(), bytes.size(), 32) == Error::Target);
    CHECK(core.activate(bytes.data(), bytes.size() - 1) == Error::Identity);
    const novaclr::metadata::ByteReader reader(bytes);
    const size_t machine = static_cast<size_t>(reader.read32(0x3c)) + 4;
    CHECK(reader.read16(machine) == 0x8664);
    bytes[machine] ^= 1;
    CHECK(core.activate(bytes.data(), bytes.size()) == Error::Identity);
    bytes[machine] ^= 1;
    const auto expect = [&](const Profile& p, Error error) {
        CHECK(core.activate(bytes.data(), bytes.size(), 64, p) == error);
        CHECK(!core.active() && !core.find_type("System.Object"));
        CHECK(!core.has_binding("System.Object", ".ctor", "200001"));
    };
    Profile copy = win_x64_profile();
    CHECK(copy.types.at(5).name == "System.OperatingSystem");
    copy.types[5].fields[0].offset_bytes = 8;
    expect(copy, Error::Field);
    copy = win_x64_profile();
    copy.types[5].fields[1].signature_hex = "0608";
    expect(copy, Error::Field);
    copy = win_x64_profile();
    copy.types[5].reference_offsets[1] = 8;
    expect(copy, Error::ReferenceMap);
    copy = win_x64_profile();
    copy.types[5].base = "System.ValueType";
    expect(copy, Error::Identity);
    copy = win_x64_profile();
    copy.types[5].has_initializer = true;
    expect(copy, Error::Initializer);
    copy = win_x64_profile();
    copy.types[5].fields.pop_back();
    expect(copy, Error::Field);
    copy = win_x64_profile();
    copy.bindings.erase(copy.bindings.begin() + 1);
    expect(copy, Error::Binding);
    copy = win_x64_profile();
    copy.bindings[0].signature_hex = "000001";
    expect(copy, Error::Binding);
    bytes.back() ^= 1;
    CHECK(core.activate(bytes.data(), bytes.size()) == Error::Identity);
    CHECK(!core.active());
    bytes.back() ^= 1;
    const auto result = core.activate(bytes.data(), bytes.size());
    std::cout << "CoreLib activation status " << static_cast<int>(result) << '\n';
    CHECK(result == Error::None);
    CHECK(core.active() && core.has_binding("System.Object", ".ctor", "200001"));
    CHECK(core.has_binding("System.Math", "Floor", "00010D0D"));
    CHECK(!core.has_binding("System.Math", "Floor", "0001118204118204"));
    CHECK(!core.has_binding("System.Version", ".ctor", "200001"));
    CHECK(core.has_binding("System.ReadOnlySpan`1", "get_Item", "20011F991C10130008"));
    CHECK(core.activate(reference.data(), reference.size()) == Error::Identity);
    CHECK(core.active());
}

void check_class(const CoreLib& core, const std::vector<uint8_t>& bytes) {
    const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
    const novaclr::metadata::PeView pe(image.bytes);
    const novaclr::metadata::Tables tables(pe);
    uint32_t token = 0;
    for (uint32_t rid = 1; rid <= tables.count(2); ++rid) {
        if (tables.string(tables.get(2, rid, 1)) == "Meter") {
            token = 0x02000000 | rid;
        }
    }
    CHECK(token != 0);
    TypeLayout layout;
    layout.name = "unchanged";
    CHECK(load_class(CoreLib{}, image, token, layout) == Error::Inactive);
    CHECK(load_class(core, image, 0x04000001, layout) == Error::Identity);
    CHECK(layout.name == "unchanged");
    CHECK(load_class(core, image, token, layout) == Error::None);
    CHECK(layout.name == "Meter" && layout.base == "System.Object");
    CHECK(layout.fields.size() == 1 && layout.size_bytes == 4 && layout.alignment_bytes == 4);
    CHECK(layout.fields[0].offset_bytes == 0 && layout.fields[0].signature_hex == "0608");
    CHECK(layout.reference_offsets.empty());
    // Preserve the type and module names, change only the instance field shape.
    const auto sig = tables.blob(tables.get(4, layout.fields[0].token & 0xffffff, 2));
    auto changed = bytes;
    changed[sig.offset + 1] = 0x1c;
    const auto changed_image = novaclr::metadata::parse_image(changed.data(), changed.size());
    TypeLayout other;
    CHECK(load_class(core, changed_image, token, other) == Error::None);
    CHECK(other.name == layout.name && other.size_bytes == 8 && other.alignment_bytes == 8);
    CHECK(other.reference_offsets == std::vector<uint32_t>({0}));
    CHECK(compare_layout(layout, other) != Error::None);

    changed = bytes;
    const auto scope = tables.get(1, tables.get(2, token & 0xffffff, 3) >> 2, 0);
    const auto public_key = tables.blob(tables.get(35, scope >> 2, 5));
    changed[public_key.offset] ^= 1;
    const auto wrong_scope = novaclr::metadata::parse_image(changed.data(), changed.size());
    CHECK(load_class(core, wrong_scope, token, other) == Error::Identity);
    CHECK(other.size_bytes == 8);
    novaclr::gc::Heap heap;
    heap.set_stress(true);
    const auto* os = core.find_type("System.OperatingSystem");
    const auto* version = core.find_type("System.Version");
    CHECK(os && version && os->reference_offsets == std::vector<uint32_t>({0, 16, 24}));
    {
        novaclr::gc::Frame frame(heap, 2);
        const auto meter = heap.allocate(layout.size_bytes, layout.reference_offsets);
        CHECK(meter && frame.set(0, meter));
        CHECK(heap.write_i32(meter, layout.fields[0].offset_bytes, -9));
        const auto owner = heap.allocate(os->size_bytes, os->reference_offsets);
        CHECK(owner && frame.set(1, owner));
        const auto child = heap.allocate(version->size_bytes, version->reference_offsets);
        CHECK(child && heap.write_ref(owner, os->fields[0].offset_bytes, child));
        CHECK(!heap.write_i32(owner, os->fields[0].offset_bytes, 13));
        CHECK(heap.collect() && heap.alive(child));
        int32_t value = 0;
        CHECK(heap.read_i32(meter, layout.fields[0].offset_bytes, value) && value == -9);
    }
    CHECK(heap.collect() && heap.live_count() == 0);
}
}  // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 4);
    check_hash();
    CoreLib core;
    check_profile(core, read_file(argv[1]), read_file(argv[2]));
    check_class(core, read_file(argv[3]));
    std::cout << "TASK-005 hash, CoreLib, layout and GC checks OK\n";
    return 0;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << error.reason << " file offset " << error.offset << '\n';
    return 1;
}
