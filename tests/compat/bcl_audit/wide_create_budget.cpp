// Verify nested conversion calls against the caller's existing fuel and depth.
#include "vm/managed_calls.h"
#include "vm/typed/module_index.h"
#include "vm/typed/linked_conversion.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
namespace typed = vm::typed;

void require(bool value, const char* reason) {
    if (!value) throw std::runtime_error(reason);
}

metadata::Image image(const char* file) {
    std::ifstream stream(file, std::ios::binary);
    require(bool(stream), "missing assembly");
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(stream), {});
    return metadata::parse_image(bytes.data(), bytes.size());
}

uint64_t sweep(const typed::Plan& plan, const metadata::Image& core, const metadata::Image& user,
               int32_t input, int32_t expected, typed::Kind kind, std::string_view op,
               size_t count, size_t at, bool fault = false) {
    require(plan.linked_calls.size() == 1, "conversion must be linked exactly once");
    const auto& root = *plan.linked_calls.begin()->second;
    require(root.conversion() && root.root().function.signature.result == typed::Type{kind} &&
            root.bytes(), "missing wide graph or nested IL bodies");
    const auto owner = kind == typed::Kind::Int128Bits ? "System.Int128" : "System.UInt128";
    size_t operators = 0, constructors = 0, throws = 0;
    for (uint64_t budget = 0; budget < 2048; ++budget) {
        try {
            const auto result = typed::execute(plan, &input, 1, budget, 5);
            require(result == expected, "incorrect output");
        } catch (const ir::Error& e) {
            require(e.status == 7, "unexpected instruction failure");
            if (e.image != &core) continue;
            require(e.caller_image == &user && e.caller_token == plan.entry, "lost user call site");
            const auto& method = core.methods.at((e.token & 0xffffffu) - 1);
            if (method.type == owner && method.name == op) ++operators;
            if (method.type == owner && method.name == ".ctor") ++constructors;
            if (method.type == "System.ThrowHelper" && method.name == "ThrowOverflowException") ++throws;
            continue;
        }
        std::cout << owner << "::" << op << " input=" << input << " budget=" << budget << " operators="
                  << operators << " ctor=" << constructors << " throw=" << throws << "\n";
        require(operators == count && constructors == (fault ? 0u : 7u) && throws == (fault ? 2u : 0u),
                "wrong nested instruction cost");
        try {
            (void)typed::execute(plan, &input, 1, budget, 4);
            throw std::runtime_error("nested method escaped depth limit");
        } catch (const ir::Error& e) {
            require(e.status == 7 && e.caller_image == &user && e.image == &core &&
                    e.caller_token == plan.entry && e.il_offset == at &&
                    core.methods.at((e.token & 0xffffffu) - 1).name == op, "lost nested depth fault");
        }
        require(typed::execute(plan, &input, 1, budget, 5) == expected, "failed to recover after depth fault");
        return budget;
    }
    throw std::runtime_error("no successful budget");
}

void verify(const metadata::Image& user, const metadata::Image& facade, const metadata::Image& core) {
    const std::vector<const metadata::Image*> dependencies{&core, &user, &facade};
    typed::ModuleIndex index;
    const auto plan = [&](std::string_view name) {
        for (const auto& m : user.methods) {
            if (m.name == name && m.type == "Entry") return index.compile(user, m, dependencies);
        }
        throw std::runtime_error("missing fixture method");
    };
    using Kind = typed::Kind;
    const auto check = plan("Int128CreateCheckedInt64Word0");
    const auto p = sweep(check, core, user, 37, 37, Kind::Int128Bits, "op_Implicit", 8, 7);
    const auto n = sweep(check, core, user, -37, -37, Kind::Int128Bits, "op_Implicit", 8, 7);
    require(p == n, "Int128 instruction count changed with sign");
    const auto sat = plan("UInt128CreateSaturatingInt64Word3");
    sweep(sat, core, user, 37, 0, Kind::UInt128Bits, "op_Explicit", 8, 7);
    sweep(sat, core, user, -37, 0, Kind::UInt128Bits, "get_MinValue", 6, 4);
    const auto convert = plan("UInt128CreateCheckedInt32Word0");
    sweep(convert, core, user, 37, 37, Kind::UInt128Bits, "op_CheckedExplicit", 9, 13);
    sweep(convert, core, user, -37, -90817, Kind::UInt128Bits, "op_CheckedExplicit", 4, 4, true);
}
}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 4, "expected caller, facade and CoreLib paths");
        verify(image(argv[1]), image(argv[2]), image(argv[3]));
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
    } catch (...) {
        std::cerr << "unexpected conversion fixture failure\n";
    }
    return 1;
}
