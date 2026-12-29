#include "novaclr.h"
#include "host/context.h"
#include "metadata/image.h"
#include "vm/registry.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "%s failed at line %d: %s\n", __func__, __LINE__, #expr); \
        return false; \
    } \
} while (0)

using novaclr::metadata::Image;
using novaclr::metadata::Method;
using std::filesystem::path;

// One row per target MethodDef, in metadata order, from oracle/Program.cs.
struct Expected {
    std::string assembly, version, culture, public_key, module, mvid;
    std::string type, name;
    bool is_static;
    uint32_t convention, arity;
    std::string signature, blob;
    uint32_t token, rva;
    size_t body_offset, body_size, il_offset;
    std::string il, sha256;
};

bool read_expected(const path& folder, std::vector<Expected>& rows) {
    std::ifstream file(folder / "expected.tsv");
    CHECK(file);
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream fields(line);
        Expected row{};
        CHECK(fields >> row.assembly >> row.version >> row.culture >> row.public_key
                     >> row.module >> row.mvid >> row.type >> row.name >> row.is_static
                     >> row.convention >> row.arity >> row.signature >> row.blob
                     >> row.token >> row.rva >> row.body_offset >> row.body_size
                     >> row.il_offset >> row.il >> row.sha256);
        CHECK((fields >> std::ws).eof());
        rows.push_back(row);
    }
    return file.eof() && !rows.empty();
}

std::string hex(const uint8_t* bytes, size_t count) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string text;
    for (size_t i = 0; i < count; ++i) {
        text += digits[bytes[i] >> 4];
        text += digits[bytes[i] & 15];
    }
    return text;
}

bool check_record(const Image& image, const Method& method, const Expected& row) {
    CHECK(image.assembly_name == row.assembly && image.module_name == row.module);
    CHECK(row.culture == "-" && row.public_key == "-");
    CHECK(image.assembly_identity == row.assembly + ", Version=" + row.version +
          ", Culture=neutral, PublicKey=null, Flags=0");
    CHECK(hex(image.mvid.data(), image.mvid.size()) == row.mvid);
    CHECK(hex(image.sha256.data(), image.sha256.size()) == row.sha256);
    CHECK(method.type == row.type && method.name == row.name);
    CHECK(method.signature == row.signature && method.supported);
    CHECK(method.parameter_count == (row.signature == "i32(i32)" ? 1u : 2u));
    CHECK(method.calling_convention == row.convention);
    CHECK(((method.flags & 0x10u) != 0) == row.is_static);
    CHECK(method.token == row.token && method.rva == row.rva);
    CHECK(method.signature_offset < image.bytes.size() && method.signature_size > 0);
    CHECK(method.signature_size <= image.bytes.size() - method.signature_offset);
    const uint8_t* signature = image.bytes.data() + method.signature_offset;
    CHECK(signature[0] == row.convention && (signature[0] & 0x10u) == 0 && row.arity == 0);
    CHECK(hex(signature, method.signature_size) == row.blob);
    CHECK(method.body_offset == row.body_offset && method.body_size == row.body_size);
    CHECK(method.body_offset < image.bytes.size());
    CHECK(method.body_size <= image.bytes.size() - method.body_offset);
    CHECK(method.il_offset == row.il_offset && method.il_offset >= method.body_offset);
    CHECK(method.il_offset < image.bytes.size());
    CHECK(method.il_size <= image.bytes.size() - method.il_offset);
    CHECK(method.il_size == row.il.size() / 2 && row.il.size() % 2 == 0);
    // Validate the original file coordinate and byte at each relative IL offset.
    for (size_t offset = 0; offset < method.il_size; ++offset) {
        if (hex(&image.bytes[method.il_offset + offset], 1) != row.il.substr(2 * offset, 2)) {
            std::fprintf(stderr, "Token 0x%08X mismatch at IL_%04zX\n", method.token, offset);
            return false;
        }
    }
    return true;
}

struct Module {
    uint64_t assembly = 0;
    std::vector<Expected> rows;
};

bool load_module(uint64_t context, const path& folder, Module& module) {
    CHECK(read_expected(folder, module.rows));
    std::ifstream file(folder / "Probe.dll", std::ios::binary);
    CHECK(file);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
    CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &module.assembly) == 0);
    CHECK(module.assembly != 0);
    volatile uint8_t* data = bytes.data();
    for (size_t i = 0; i < bytes.size(); ++i) {
        data[i] = 0;
    }
    return true;
}

bool check_renamed_rejects_old_name(uint64_t context, uint64_t assembly) {
    novaclr::vm::Registry* registry = nullptr;
    CHECK(novaclr::host::get_registry(context, registry) == 0 && registry != nullptr);
    const size_t count = registry->method_count();
    uint64_t out = UINT64_MAX;
    CHECK(novaclr_resolve(context, assembly, "Probe", "Clamp", "i32(i32,i32)", &out) == 4);
    CHECK(out == UINT64_MAX && registry->method_count() == count);
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(nullptr, 0, &needed) == 0 && needed > 1);
    return true;
}

bool test_same_name_modules(const path& root) {
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context != 0);
    Module original, before, after, renamed;
    CHECK(load_module(context, root / "original", original));
    CHECK(load_module(context, root / "before", before));
    CHECK(load_module(context, root / "after", after));
    CHECK(load_module(context, root / "renamed", renamed));
    CHECK(original.rows.size() == 1 && renamed.rows.size() == 1);
    CHECK(original.rows[0].signature == "i32(i32,i32)" && renamed.rows[0].signature == "i32(i32,i32)");
    CHECK(before.rows.size() == 2 && after.rows.size() == 2);
    CHECK(before.rows[0].signature == "i32(i32)" && after.rows[1].signature == "i32(i32)");
    CHECK(before.rows[1].signature == "i32(i32,i32)" && after.rows[0].signature == "i32(i32,i32)");
    CHECK(before.rows[1].token != after.rows[0].token);
    CHECK(before.rows[1].blob == after.rows[0].blob);
    CHECK(check_renamed_rejects_old_name(context, renamed.assembly));

    // Keep all four images live. A lookup by assembly name or Token alone
    // would silently return an identically named method from another module.
    std::set<std::string> mvids;
    std::set<uint64_t> handles;
    const Expected& baseline = original.rows.front();
    for (const Module* module : {&original, &before, &after, &renamed}) {
        CHECK(mvids.insert(module->rows.front().mvid).second);
        for (const Expected& row : module->rows) {
            CHECK(row.assembly == baseline.assembly && row.version == baseline.version);
            CHECK(row.module == baseline.module && row.mvid == module->rows.front().mvid);
            CHECK(row.type == "Probe" && row.name == (module == &renamed ? "Rebound" : "Clamp"));
            CHECK(row.is_static && row.convention == 0 && row.arity == 0);
            uint64_t handle = 0;
            CHECK(novaclr_resolve(context, module->assembly, row.type.c_str(), row.name.c_str(),
                                  row.signature.c_str(), &handle) == 0);
            CHECK(handle != 0 && handles.insert(handle).second);
            const Image* image = nullptr;
            const Method* method = nullptr;
            CHECK(novaclr::host::find_method(context, handle, image, method) == 0);
            CHECK(image != nullptr && method != nullptr);
            CHECK(check_record(*image, *method, row));
            std::printf("%s %s.%s %s Token=0x%08X RVA=0x%X IL_0000=%zu\n", row.mvid.c_str(),
                        row.type.c_str(), row.name.c_str(), row.signature.c_str(),
                        method->token, method->rva, method->il_offset);
        }
    }
    CHECK(novaclr_destroy(context) == 0);
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2 || !test_same_name_modules(argv[1])) {
        return 1;
    }
    std::puts("TASK-003 L05 same-name modules, overloads, reorder and rename OK");
    return 0;
}
