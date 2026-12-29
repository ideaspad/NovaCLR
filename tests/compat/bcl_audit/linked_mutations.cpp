// Run math_cases.py, width_cases.py and exception_cases.py with --out
// <cases>/math, <cases>/width and <cases>/exception. From an x64 MSVC shell:
// cl /std:c++17 /MD /EHsc /O2 /W4 /WX /Isrc tests/compat/bcl_audit/linked_mutations.cpp <build>/novaclr.lib
// linked_mutations.exe <10.0.14 runtime directory> <cases>
#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>

namespace {

using namespace novaclr;
using namespace novaclr::vm::typed;
using Path = std::filesystem::path;

Image load(const Path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("missing " + path.string());
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(input), {});
    return metadata::parse_image(bytes.data(), bytes.size());
}

template<class Check>
void reject(uint32_t token, uint32_t offset, Check check) {
    try {
        check();
    } catch (const ir::Error& error) {
        if (error.status == 3 && error.token == token && error.il_offset == offset) return;
        throw;
    }
    throw std::runtime_error("verifier accepted mutation");
}

// Only these width_cases.py wrappers call a second managed method. Pin both
// original IL sites so the conversion cannot stand in for the Middle.Map root.
struct WidthObserver {
    const char* name;
    uint32_t caller, map_il, bits_il;
    bool single;
};

constexpr WidthObserver observers[] = {
    {"Float",           0x06000010, 0x06, 0x0b, true},
    {"DoubleHigh",      0x06000011, 0x0f, 0x14, false},
    {"DoubleLow",       0x06000012, 0x0f, 0x14, false},
    {"SinglePrecision", 0x06000013, 0x08, 0x0d, true},
    {"DoublePrecision", 0x06000014, 0x0c, 0x11, false},
};

void check_width(const WidthObserver& row, const Instruction& ins, const LinkedFunction& root,
                 const Image& expected, bool bits) {
    const auto& target = *root.function.method;
    const uint8_t arg = row.single ? 0x0c : 0x0d;
    const uint8_t result = bits ? (row.single ? 0x08 : 0x0a) : arg;
    const auto key = row.single ? 0x0a000019u : 0x0a00001cu;
    const auto token = bits ? (row.single ? 0x06000d4bu : 0x06000d49u)
                            : (row.single ? 0x06000003u : 0x06000002u);
    const auto name = bits ? (row.single ? "SingleToInt32Bits" : "DoubleToInt64Bits") : "Map";
    if (ins.il != (bits ? row.bits_il : row.map_il) || ins.operand != key + (bits ? 1u : 0u) ||
        &root.module->image != &expected || expected.assembly_name != (bits ? "System.Private.CoreLib" : "Middle") ||
        target.type != (bits ? "System.BitConverter" : "Second.Calc") || target.name != name ||
        target.token != token || root.slots.signature.instance || root.slots.result != result ||
        root.slots.parameters != std::vector<uint8_t>{arg})
        throw std::runtime_error(std::string("wrong width target in ") + row.name);
}

struct Checks {
    // The same helper MethodDef closes over different narrow types. Use raw
    // parameter tags so two types sharing a CLI stack slot remain distinct.
    std::set<std::pair<uint32_t, std::vector<uint8_t>>> core;
    size_t edges = 0;
    size_t callers = 0;
    std::set<const WidthObserver*> observed;

    void body(const LinkedFunction& node) {
        const auto token = node.function.method->token;
        if (node.module->image.assembly_name != "System.Private.CoreLib" ||
            !core.emplace(token, node.slots.parameters).second) return;
        verify_linked(node);
        const auto mutate = [&](uint32_t il, auto change) {
            auto copy = node;
            change(copy);
            reject(token, il, [&] { verify_linked(copy); });
        };
        mutate(0, [](auto& n) { n.scope.image = nullptr; });
        mutate(0, [](auto& n) { n.function.origin = nullptr; });
        mutate(0, [](auto& n) { n.slots.signature.instance = true; });
        for (const auto& entry : node.edges) {
            const auto il = entry.first;
            mutate(il, [&](auto& n) { n.edges.erase(il); });
            mutate(il, [&](auto& n) { n.edges.at(il).signature.instance = true; });
            mutate(il, [&](auto& n) {
                for (auto& ins : n.function.code) if (ins.il == il) ins.operand ^= 1u;
            });
            ++edges;
            if (entry.second.target) body(*entry.second.target);
        }
    }

    void binding(const Module& module, const Plan& plan, const Instruction& ins, uint32_t primary) {
        const auto& fn = plan.methods.at(plan.entry);
        const auto key = ins.operand;
        const auto il = ins.il;
        const auto& root = plan.linked_calls.at(key)->root();
        body(root);
        const auto mutate = [&](auto change) {
            auto copy = plan;
            change(copy, copy.calls.at(key));
            reject(fn.method->token, il, [&] { verify(module, copy, fn); });
        };
        // scalar_limits.cpp already covers missing graph, builtin and registry.
        // The image belongs to the whole plan. A wrong image fails at its first linked call.
        if (key == primary) {
            mutate([&](Plan& p, Call&) { p.image = &root.module->image; });
        } else {
            mutate([&](Plan& p, Call&) { p.linked_calls.at(key) = p.linked_calls.at(primary); });
        }
        mutate([&](Plan& p, Call&) { p.external[key] = {}; });
        mutate([](Plan&, Call& c) { c.id = 1; });
        mutate([](Plan&, Call& c) { c.method ^= 1u; });
        mutate([](Plan&, Call& c) { c.specialization = 1; });
        mutate([](Plan&, Call& c) { c.signature.instance = true; });
        mutate([](Plan&, Call& c) { c.signature.result = {}; });
        mutate([](Plan&, Call& c) { c.signature.parameters.push_back({Kind::I32}); });
    }

    const Method* caller(const Module& module, const Plan& plan, const Image* middle, const Image& runtime) {
        const auto& fn = plan.methods.at(plan.entry);
        verify(module, plan, fn);
        const WidthObserver* observer = nullptr;
        if (middle) {
            for (const auto& row : observers) if (fn.method->name == row.name) observer = &row;
        }
        if (plan.linked_calls.size() != (observer ? 2u : 1u))
            throw std::runtime_error("wrong binding count in " + fn.method->name);
        std::vector<const Instruction*> sites;
        for (const auto& ins : fn.code) {
            if (ins.op == 0x28 && plan.linked_calls.count(ins.operand)) sites.push_back(&ins);
        }
        if (sites.empty()) throw std::runtime_error("missing call site");
        const auto primary = sites.front()->operand;
        const auto& root = plan.linked_calls.at(primary)->root();
        if (observer) {
            if (module.image.assembly_name != "Client" || fn.method->type != "Entry" ||
                fn.method->signature != "i32(i32)" || fn.method->token != observer->caller ||
                sites.size() != 2 || !observed.insert(observer).second)
                throw std::runtime_error("wrong width caller " + fn.method->name);
            check_width(*observer, *sites[0], root, *middle, false);
            check_width(*observer, *sites[1], plan.linked_calls.at(sites[1]->operand)->root(), runtime, true);
            binding(module, plan, *sites[1], primary);
        }
        // Recover calls the same MemberRef twice. Mutations fail at the first use.
        binding(module, plan, *sites.front(), primary);
        ++callers;
        return root.function.method;
    }

    void suite(const Path& folder, const char* file, size_t entries, size_t targets,
               const Image& facade, const Image& runtime) {
        const auto path = folder / "caller/bin/Release/net10.0";
        const auto image = load(path / file);
        std::vector<const Image*> images{&image, &facade, &runtime};
        std::vector<Image> dependencies;
        if (folder.filename() != "math") {
            dependencies.push_back(load(path / "Middle.dll"));
            dependencies.push_back(load(path / "Tail.dll"));
            for (const auto& dependency : dependencies) images.push_back(&dependency);
        }
        Module module(image);
        ModuleIndex index;
        std::set<const Method*> roots;
        const size_t start = callers;
        for (const auto& method : image.methods) {
            if (method.type != "Entry" || method.signature != "i32(i32)" || method.name == "ReadEffects") continue;
            const auto plan = index.compile(image, method, images);
            const auto* middle = folder.filename() == "width" ? &dependencies.at(0) : nullptr;
            roots.insert(caller(module, plan, middle, runtime));
        }
        if (callers - start != entries || roots.size() != targets) throw std::runtime_error("wrong suite coverage");
    }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        const Path fx(argv[1]), base(argv[2]);
        const auto facade = load(fx / "System.Runtime.dll");
        const auto core = load(fx / "System.Private.CoreLib.dll");
        Checks checks;
        checks.suite(base / "math", "MathCases.dll", 182, 48, facade, core);
        checks.suite(base / "width", "Client.dll", 21, 14, facade, core);
        checks.suite(base / "exception", "Caller.dll", 12, 6, facade, core);
        std::cout << checks.core.size() << " closed CoreLib methods, " << checks.edges << " edges, "
                  << checks.callers << " callers\n";
        if (checks.core.size() != 85 || checks.edges != 150 || checks.callers != 215 ||
            checks.observed.size() != std::size(observers)) return 1;
        return 0;
    } catch (const ir::Error& error) {
        std::cerr << error.status << " " << std::hex << error.token << "+" << error.il_offset << " " << error.reason;
    } catch (const metadata::ParseError& error) {
        std::cerr << error.status << " " << error.reason;
    } catch (const std::exception& error) {
        std::cerr << error.what();
    }
    return 1;
}
