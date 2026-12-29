#include "novaclr.h"
#include "metadata/type_spec.h"
#include "vm/typed/array_bind.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace md = novaclr::metadata;
namespace typed = novaclr::vm::typed;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

std::string diagnostic() {
    char message[2048]{};
    uint32_t size = 0;
    CHECK(novaclr_diagnostic(message, sizeof message, &size) == 0);
    CHECK(size && size <= sizeof message && message[size - 1] == 0);
    return message;
}

const md::Method& find(const md::Image& image, std::string_view name) {
    for (const auto& method : image.methods) {
        if (method.type == "MatrixCases" && method.name == name) return method;
    }
    throw std::runtime_error("missing matrix method");
}

void check_address(const md::Image& image, const char* name, typed::Kind kind) {
    const auto plan = typed::compile(image, find(image, name));
    for (const auto& entry : plan.calls) {
        const auto& call = entry.second;
        if (call.builtin == typed::Builtin::ArrayExtension &&
            call.id == static_cast<uint32_t>(typed::ArrayOp::MatrixAddress)) {
            CHECK(call.signature.parameters.size() == 2 && call.signature.result.kind == kind);
            if (kind == typed::Kind::StructAddress) {
                CHECK(typed::struct_element_token(call.owner) == call.signature.result.token);
            }
            return;
        }
    }
    throw std::runtime_error("fixture did not call the array Address member");
}

void check_specs(const md::Image& image) {
    using E = md::ElementType;
    const typed::Module module(image);
    uint32_t general = 0, wide_bound = 0, limit = 0, matrix = 0, vector = 0;
    uint32_t words = 0, cells = 0;
    for (uint32_t row = 1; row <= module.tables.count(27); ++row) {
        const auto token = 0x1b000000u | row;
        const auto blob = module.tables.blob(module.tables.get(27, row, 0));
        if (image.bytes.at(blob.offset) != 0x14 && image.bytes.at(blob.offset) != 0x1d) continue;
        const auto spec = md::read_type_spec(module.pe, module.tables, token);
        const auto& type = spec.type;
        const auto element = type.children.at(0).kind;
        if (type.kind == E::Array && element == E::U4) {
            CHECK(type.rank == 1 && type.sizes == std::vector<uint32_t>{7});
            CHECK(type.lower_bounds == std::vector<int32_t>{-65});
            general = token;
        }
        if (type.kind == E::Array && element == E::I4 && type.rank == 1) {
            CHECK(type.sizes == std::vector<uint32_t>{5});
            CHECK(type.lower_bounds == std::vector<int32_t>{-8193});
            wide_bound = token;
        }
        if (type.kind == E::Array && element == E::I4 && type.rank == 2) {
            CHECK(type.sizes == std::vector<uint32_t>{9});
            CHECK(type.lower_bounds == std::vector<int32_t>{-3});
            words = token;
        }
        if (type.kind == E::Array && element == E::ValueType) {
            CHECK(type.rank == 2 && type.sizes.empty());
            CHECK((type.lower_bounds == std::vector<int32_t>{-1, 2}));
            cells = token;
        }
        if (type.kind == E::Array && element == E::U1) {
            CHECK(type.rank == 32 && type.sizes.empty() && type.lower_bounds.empty());
            limit = token;
        }
        if (element == E::R8) {
            if (type.kind == E::SzArray) vector = token;
            else matrix = token;
        }
    }
    CHECK(general && wide_bound && limit && matrix && vector && words && cells);
    // Exercise both the byte-level decoder and the typed plan builder. Error
    // positions use file offsets in metadata and the originating IL in plans.
    const auto reject = [&](uint32_t token, size_t position, uint8_t value, size_t offset, int32_t status) {
        const auto range = module.tables.blob(module.tables.get(27, token & 0xffffffu, 0));
        auto copy = image.bytes;
        CHECK(position < range.size);
        copy.at(range.offset + position) = value;
        const auto altered = md::parse_image(copy.data(), copy.size());
        const typed::Module other(altered);
        try {
            const auto spec = md::read_type_spec(other.pe, other.tables, token);
            CHECK(status == 5 && spec.type.rank == 33);
        } catch (const md::ParseError& error) {
            CHECK(error.status == status && error.offset == range.offset + offset);
        }
        const bool constructor = token == words || token == cells;
        const auto& method = find(altered, token == general ? "General" : token == limit ? "Limit" :
                                          token == words ? "Address" : "ValueAddress");
        const auto il = constructor ? 2u : 0u;
        CHECK(altered.bytes.at(method.il_offset + il) == (constructor ? 0x73 : 0xd0));
        try {
            typed::compile(altered, method);
            throw std::runtime_error("accepted invalid matrix shape");
        } catch (const novaclr::ir::Error& error) {
            CHECK(error.status == status && error.token == method.token && error.il_offset == il);
        }
    };
    reject(general, 2, 0, 2, 3);     // zero rank
    reject(general, 3, 2, 3, 3);     // too many explicit sizes
    reject(general, 5, 2, 5, 3);     // too many lower bounds
    reject(general, 7, 0xff, 6, 3);  // non-minimal signed -1
    reject(limit, 2, 33, 2, 5);     // valid metadata beyond runtime rank limit
    reject(limit, 2, 0x91, 2, 7);   // compressed rank 4352 exceeds decoder budget
    reject(words, 3, 3, 3, 3);      // malformed constructor owner size count
    reject(cells, 6, 0xff, 6, 3);   // reserved signed integer prefix
    auto plan = typed::compile(image, find(image, "Real"));
    auto& type = plan.types.at(matrix);
    const auto saved = type;
    type = plan.types.at(vector);
    CHECK(type != saved);
    const auto& function = plan.methods.at(plan.entry);
    try {
        typed::verify(module, plan, function);
        throw std::runtime_error("accepted a substituted array identity");
    } catch (const novaclr::ir::Error& error) {
        CHECK(error.status == 3 && error.token == plan.entry && error.il_offset == 0);
    }
    type = saved;
    typed::verify(module, plan, function);
    check_address(image, "Address", typed::Kind::ByRef);
    check_address(image, "ValueAddress", typed::Kind::StructAddress);
    std::cout << "2 Address bindings, 8 invalid or unsupported shapes and 1 identity substitution OK\n";
}

void run(uint64_t context, const char* dll, const char* reference) {
    uint64_t assembly = 0;
    {
        std::ifstream input(dll, std::ios::binary);
        const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
        CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
        CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0);
    }
    std::set<std::string> pending{"Address", "ValueAddress", "Signed", "Unsigned",
                                  "Adjusted", "General", "Limit", "Real", "Recovery"};
    std::ifstream rows(reference);
    std::string name;
    unsigned failed = 0;
    while (rows >> name) {
        CHECK(pending.erase(name) == 1);
        std::array<int32_t, 7> inputs{}, expected{}, values{};
        for (size_t i = 0; i < inputs.size(); ++i) CHECK(rows >> inputs[i] >> expected[i]);
        uint64_t method = 0;
        CHECK(novaclr_resolve(context, assembly, "MatrixCases", name.c_str(), "i32(i32)", &method) == 0);
        constexpr int32_t sentinel = 0x46211531;
        bool ok = true;
        for (size_t i = 0; i < inputs.size(); ++i) {
            int32_t output = sentinel;
            const auto status = novaclr_invoke_i32(context, method, &inputs[i], 1, &output);
            if (status || output != expected[i]) {
                std::cerr << name << " input=" << inputs[i] << " status=" << status
                          << " actual=" << output << " expected=" << expected[i];
                if (status) std::cerr << ' ' << diagnostic();
                std::cerr << '\n';
                CHECK(!status || output == sentinel);
                ok = false;
                break;
            }
        }
        if (!ok) {
            ++failed;
            continue;
        }
        values.fill(sentinel);
        CHECK(novaclr_invoke_i32_batch(context, method, inputs.data(), 1,
                                       static_cast<uint32_t>(inputs.size()), values.data()) == 0);
        CHECK(values == expected);
        std::cout << name << " OK\n";
    }
    CHECK(rows.eof() && pending.empty() && !failed);
    std::cout << "9 matrix methods, 63 scalar and 9 batch calls OK\n";
    std::ifstream input(dll, std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
    check_specs(md::parse_image(bytes.data(), bytes.size()));
}

}  // namespace

int main(int argc, char** argv) {
    uint64_t context = 0;
    try {
        CHECK(argc == 3 && novaclr_abi_version() == NOVACLR_ABI_V1);
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
        run(context, argv[1], argv[2]);
        CHECK(novaclr_destroy(context) == 0);
        return 0;
    } catch (const md::ParseError& error) {
        std::cerr << error.status << " at byte " << error.offset << ' ' << error.reason << '\n';
    } catch (const novaclr::ir::Error& error) {
        std::cerr << error.status << " at IL " << error.il_offset << ' ' << error.reason << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    if (context) novaclr_destroy(context);
    return 1;
}
