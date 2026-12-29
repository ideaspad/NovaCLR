// Compile ConvertCastCases.cs with the .NET 10 reference assemblies.
// Invocation: linked_convertible_test <runtime directory> <sample DLL>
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

Image load(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("cannot load " + path.string());
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(input), {});
    return metadata::parse_image(bytes.data(), bytes.size());
}

template<class Change>
void reject(const LinkedFunction& body, uint32_t il, Change change) {
    auto copy = body;
    change(copy);
    try {
        verify_linked(copy);
    } catch (const ir::Error& error) {
        if (error.status == 3 && error.token == body.function.method->token && error.il_offset == il) return;
        throw;
    }
    throw std::runtime_error("accepted corrupted linked interface call");
}

uint32_t edge_site(const LinkedFunction& body, LinkedKind kind) {
    for (const auto& entry : body.edges)
        if (entry.second.kind == kind) return entry.first;
    throw std::runtime_error("missing linked edge");
}

void check(const LinkedFunction& root, const Image& runtime) {
    verify_linked(root);
    const auto box = edge_site(root, LinkedKind::Box);
    const auto invoke = edge_site(root, LinkedKind::Call);
    const auto* target = root.edges.at(invoke).target;
    if (!target || !target->boxed_receiver() || root.function.origin != &runtime ||
        target->function.origin != &runtime || target->slots.result != root.slots.result ||
        target->function.method->name != "System.IConvertible." + root.function.method->name ||
        root.edges.at(box).element != root.slots.parameters.at(0))
        throw std::runtime_error("missing concrete interface target");
    verify_linked(*target);

    reject(root, box, [&](auto& body) { body.edges.at(box).element ^= 1; });
    reject(root, box, [&](auto& body) { body.slots.parameters.at(0) ^= 1; });
    auto wrong = *target;
    wrong.function.owner ^= 1;
    reject(root, invoke, [&](auto& body) { body.edges.at(invoke).target = &wrong; });
    reject(root, invoke, [&](auto& body) {
        for (auto& ins : body.function.code)
            if (ins.op == 0x14) ins.op = 0x02; // Non-null IFormatProvider.
    });
    const auto format = edge_site(*target, LinkedKind::Format);
    reject(*target, format, [&](auto& body) { body.edges.at(format).signature.parameters.pop_back(); });
    const auto create = edge_site(*target, LinkedKind::Construct);
    reject(*target, create, [&](auto& body) { body.edges.at(create).exception = nullptr; });
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        const std::filesystem::path fx(argv[1]);
        const auto facade = load(fx / "System.Runtime.dll");
        const auto core = load(fx / "System.Private.CoreLib.dll");
        const auto sample = load(argv[2]);
        ModuleIndex modules;
        std::set<uint32_t> checked;
        for (const auto& method : sample.methods) {
            if (method.type != "ConvertCastCases" || method.signature != "i32(i32)") continue;
            const auto plan = modules.compile(sample, method, {&sample, &facade, &core});
            for (const auto& call : plan.linked_calls) {
                const auto& root = call.second->root();
                const auto& entry = *root.function.method;
                if (entry.type != "System.Convert" || !checked.insert(entry.token).second) continue;
                check(root, core);
            }
        }
        std::cout << checked.size() << " wrappers, " << checked.size() * 6 << " rejected mutations\n";
        return checked.size() == 6 ? 0 : 1;
    } catch (const ir::Error& error) {
        std::cerr << error.status << " " << std::hex << error.token << "+" << error.il_offset << " " << error.reason;
    } catch (const metadata::ParseError& error) {
        std::cerr << error.status << " " << error.reason;
    } catch (const std::exception& error) {
        std::cerr << error.what();
    }
    return 1;
}
