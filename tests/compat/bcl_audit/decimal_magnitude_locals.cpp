// Run after decimal_magnitude.py with <runtime directory> <test output directory>.
#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {

using namespace novaclr;
using namespace novaclr::vm::typed;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

Image load(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("missing " + path.string());
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(file), {});
    return metadata::parse_image(bytes.data(), bytes.size());
}

const Method& named(const Image& image, const char* owner, const std::string& name) {
    for (const auto& method : image.methods) {
        if (method.type == owner && method.name == name) return method;
    }
    throw std::runtime_error("missing method " + name);
}

void exercise(const Image& client, const Image& facade, const Image& core, const std::string& op) {
    const auto& target = named(core, "System.Decimal", op);
    const auto& caller = named(client, "Entry", "Direct" + op + "0");
    const Module module(core);
    const auto& tables = module.tables;
    const auto rid = target.local_signature & 0xffffffu;
    check((target.local_signature >> 24) == 17 && rid && rid <= tables.count(17), "expected local signature");
    const auto range = tables.blob(tables.get(17, rid, 0));
    // .NET 10.0.14 System.Decimal TypeDef 0x02000081, encoded twice.
    const std::vector<uint8_t> original{7, 2, 0x11, 0x82, 4, 0x11, 0x82, 4};
    check(range.size == original.size() &&
          std::equal(original.begin(), original.end(), core.bytes.begin() + range.offset),
          "unexpected Decimal local metadata");

    auto compile = [&](const Image& image) {
        ModuleIndex index;
        const auto plan = index.compile(client, caller, {&client, &facade, &image});
        check(plan.linked_calls.size() == 1, "expected one direct root");
        const auto& root = plan.linked_calls.begin()->second->root();
        check(root.function.method == &named(image, "System.Decimal", op) &&
              root.function.locals == std::vector<Type>(2, Type{Kind::Decimal}), "wrong Decimal projection");
        verify_linked(root);
    };
    compile(core);
    // Keep a valid two-slot blob, changing just one slot to a class,
    // another local TypeDef (DecCalc), or a managed pointer to an Int32 array.
    for (const auto slot : {2u, 5u}) {
        for (const auto change : {0u, 1u, 2u}) {
            auto data = core.bytes;
            auto* local = data.data() + range.offset + slot;
            if (change == 0) local[0] = 0x12;
            if (change == 1) local[2] = 8;
            if (change == 2) {
                local[0] = 0x10;
                local[1] = 0x1d;
                local[2] = 0x08;
            }
            const auto wrong = metadata::parse_image(data.data(), data.size());
            try {
                compile(wrong);
            } catch (const ir::Error& error) {
                if (error.token == caller.token && (error.status == 3 || error.status == 5)) continue;
                throw;
            } catch (const metadata::ParseError& error) {
                if (error.status == 3 || error.status == 5) continue;
                throw;
            }
            throw std::runtime_error("accepted changed Decimal local");
        }
    }
    compile(core);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        const std::filesystem::path fx(argv[1]), cases(argv[2]);
        const auto facade = load(fx / "System.Runtime.dll");
        const auto core = load(fx / "System.Private.CoreLib.dll");
        const auto client = load(cases / "caller/bin/Release/net10.0/MagnitudeClient.dll");
        for (const auto* op : {"MaxMagnitude", "MinMagnitude"}) exercise(client, facade, core, op);
        std::cout << "PASS both Decimal magnitude bodies, 12 changed local signatures and restored originals\n";
        return 0;
    } catch (const ir::Error& e) {
        std::cerr << e.status << " " << e.reason << "\n";
    } catch (const metadata::ParseError& e) {
        std::cerr << e.status << " " << e.reason << "\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
    }
    return 1;
}
