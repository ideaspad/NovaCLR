#include "novaclr.h"
#include "metadata/type_spec.h"
#include "vm/typed/array_bind.h"
#include "vm/typed/module_index.h"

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

md::Image image(const char* path) {
    std::ifstream input(path, std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
    CHECK(!bytes.empty());
    return md::parse_image(bytes.data(), bytes.size());
}

const md::Method& find(const md::Image& source, std::string_view name) {
    for (const auto& method : source.methods) {
        if (method.type == "MatrixCases" && method.name == name) return method;
    }
    throw std::runtime_error("missing matrix method");
}

void reject_substitution(const typed::Module& module, typed::Plan& plan, const typed::Function& fn,
                         const typed::Instruction& ins, typed::Type replacement) {
    auto& slot = plan.types.at(ins.operand);
    const auto saved = slot;
    CHECK(saved != replacement);
    slot = replacement;
    try {
        typed::verify(module, plan, fn);
        throw std::runtime_error("accepted a different array identity");
    } catch (const novaclr::ir::Error& error) {
        CHECK(error.status == 3 && error.token == fn.method->token && error.il_offset == ins.il);
    }
    slot = saved;
    typed::verify(module, plan, fn);
}

void check_shapes(const md::Image& source) {
    const typed::Module module(source);
    const auto& method = find(source, "Grid");
    const md::ByteReader il(source.bytes, {method.il_offset, method.il_size});
    CHECK(il.read8(method.il_offset) == 0xd0);
    const auto token = il.read32(method.il_offset + 1);
    CHECK((token >> 24) == 27);
    const auto range = module.tables.blob(module.tables.get(27, token & 0xffffffu, 0));
    const auto spec = md::read_type_spec(module.pe, module.tables, token, {0, 1});
    CHECK(spec.type.kind == md::ElementType::Array && spec.type.rank == 2 && range.size == 8);
    CHECK(spec.type.children.at(0).kind == md::ElementType::MethodVar);
    const auto reject = [&](size_t index, uint8_t replacement, int32_t status) {
        auto bytes = source.bytes;
        bytes.at(range.offset + index) = replacement;
        const auto changed = md::parse_image(bytes.data(), bytes.size());
        try {
            typed::compile(changed, find(changed, "GenericHandle"));
            throw std::runtime_error("accepted an invalid scoped matrix");
        } catch (const novaclr::ir::Error& error) {
            CHECK(error.status == status && error.token == method.token && error.il_offset == 0);
        }
    };
    reject(1, 0x13, 3); // !0 cannot borrow !!0 from a generic method.
    reject(2, 1, 3);    // !!1 is outside the one-argument scope.
    reject(3, 0, 3);
    reject(3, 33, 5);
    reject(7, 0xff, 3);
    std::cout << "Rejected 2 scope errors, zero rank, rank 33 and invalid signed bound\n";
}

void check_plans(const md::Image& source, const md::Image& left, const md::Image& right) {
    check_shapes(source);
    const typed::Module module(source);
    const auto& cross = find(source, "Cross");
    typed::ModuleIndex index;
    auto plan = index.compile(source, cross, {&source, &left, &right});
    const auto& entry = plan.methods.at(plan.entry);
    std::vector<typed::Instruction> matrices;
    for (const auto& ins : entry.code) {
        if (ins.op == 0xd0 && (ins.operand >> 24) == 27) matrices.push_back(ins);
    }
    CHECK(matrices.size() >= 2);
    reject_substitution(module, plan, entry, matrices[0], plan.types.at(matrices[1].operand));
    reject_substitution(module, plan, entry, matrices[0], {typed::Kind::I32});
    // An incomplete registry cannot use the same name from the wrong DLL.
    try {
        index.compile(source, cross, {&source, &left});
        throw std::runtime_error("accepted an unregistered matrix element");
    } catch (const novaclr::ir::Error& error) {
        CHECK(error.status == 5 && error.token == cross.token);
    }
    auto again = index.compile(source, cross, {&source, &right, &left});
    typed::verify(module, again, again.methods.at(again.entry));
    size_t handles = 0, tests = 0, casts = 0;
    for (const auto name : {"GenericCast", "GenericHandle"}) {
        auto graph = typed::compile(source, find(source, name));
        for (const auto& item : graph.methods) {
            const auto& fn = item.second;
            if (fn.method_arguments.empty()) continue;
            for (const auto& ins : fn.code) {
                if (ins.op != 0xd0 && ins.op != 0x74 && ins.op != 0x75) continue;
                CHECK((ins.operand >> 24) == 0xff);
                const auto old = graph.types.at(ins.operand);
                const auto rank = (old.token & 0xffu) == 3u ? 2u : 3u;
                reject_substitution(module, graph, fn, ins, typed::matrix_type(typed::Kind::I32, rank));
                reject_substitution(module, graph, fn, ins, {typed::Kind::Object});
                if (ins.op == 0xd0) ++handles;
                else if (ins.op == 0x74) ++casts;
                else ++tests;
            }
        }
    }
    CHECK(handles >= 3 && tests >= 3 && casts >= 1);
    std::cout << "Rejected missing owner, 2 external substitutions and 2 substitutions each for "
              << handles << " ldtoken, " << tests << " isinst, " << casts << " castclass sites\n";
}

uint64_t load(uint64_t context, const char* dll) {
    uint64_t assembly = 0;
    std::ifstream input(dll, std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
    CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
    CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0);
    return assembly;
}

void run(uint64_t context, const char* dll, const char* reference) {
    const auto assembly = load(context, dll);
    std::set<std::string> pending{"GenericCast", "Reduced", "InvalidCast", "Argument", "GenericHandle",
                                  "Reflected", "LocalStruct", "Declaring", "DirectHandle", "Projected", "Cross", "Recovery"};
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
    std::cout << "12 matrix methods, 84 scalar and 12 batch calls OK\n";
}

}  // namespace

int main(int argc, char** argv) {
    uint64_t context = 0;
    try {
        CHECK(argc == 5 && novaclr_abi_version() == NOVACLR_ABI_V1);
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
        load(context, argv[3]);
        load(context, argv[4]);
        run(context, argv[1], argv[2]);
        check_plans(image(argv[1]), image(argv[3]), image(argv[4]));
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
