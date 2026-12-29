// Pass the .NET 10 runtime directory and the assembly with BoxedMethodCases.
#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;

Image load(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("missing " + path.string());
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(file), {});
    return metadata::parse_image(bytes.data(), bytes.size());
}

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template<class Action>
void reject(Action action, int status) {
    try {
        action();
    } catch (const ir::Error& error) {
        if (error.status != status) throw;
        return;
    }
    throw std::runtime_error("invalid delegate operation accepted");
}

const Method& find(const Image& app, std::string_view name) {
    for (const auto& m : app.methods) {
        if (m.type == "BoxedMethodCases" && m.name == name && m.signature == "i32(i32)") return m;
    }
    throw std::runtime_error("missing delegate case");
}

uint32_t implementation(const Image& core) {
    uint32_t token = 0;
    for (const auto& row : core.methods) {
        if (row.type == "System.Int64" && row.name == "System.IConvertible.ToInt32") {
            check(!token, "ambiguous Int64 implementation");
            token = row.token;
        }
    }
    check(token >> 24 == 6, "missing Int64 implementation");
    return token;
}

void retained(const Image& app, const Image& facade, const Image& core) {
    StaticState state;
    const int32_t input = -14473;
    const auto method = static_cast<int32_t>(implementation(core));
    {
        ModuleIndex index;
        const auto save = index.compile(app, find(app, "Save"), {&app, &facade, &core});
        check(execute(save, &input, 1, 100000, 16, &state) == method, "wrong stored MethodDef");
    }
    // A fresh plan has no access to the previous stack image registry.
    const int32_t argument = 70;
    {
        ModuleIndex index;
        const auto restore = index.compile(app, find(app, "Restore"), {&app, &facade, &core});
        check(restore.linked_calls.empty(), "unexpected direct use of the boxed interface");
        const auto read = [&](uint64_t fuel, uint32_t depth) {
            return execute(restore, &argument, 1, fuel, depth, &state);
        };
        const auto expected = input ^ argument;
        check(read(100000, 16) == expected, "lost retained receiver or method");
        reject([&] { read(1, 16); }, 7);
        reject([&] { read(100000, 1); }, 7);
        check(read(100000, 16) == expected, "lost receiver or method after budget fault");
    }
    for (const auto name : {"Drop", "Read"}) {
        ModuleIndex index;
        const auto plan = index.compile(app, find(app, name), {&app, &facade, &core});
        check(execute(plan, &argument, 1, 100000, 16, &state) == (method ^ argument),
              "metadata depended on the receiver's lifetime");
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        const std::filesystem::path fx(argv[1]);
        const auto app = load(argv[2]);
        const auto facade = load(fx / "System.Runtime.dll");
        const auto core = load(fx / "System.Private.CoreLib.dll");
        retained(app, facade, core);
        std::cout << "PASS retained boxed MethodDef, receiver and budget recovery\n";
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
