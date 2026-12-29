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
               int32_t input, int32_t expected, size_t ctor_instructions) {
    require(plan.linked_calls.size() == 1, "conversion must be linked exactly once");
    const auto& root = *plan.linked_calls.begin()->second;
    require(root.conversion() && root.root().function.signature.result == typed::Type{typed::Kind::Decimal} &&
            root.frame_bytes(), "missing Decimal graph or nested frame map");
    size_t operators = 0, constructors = 0;
    for (uint64_t budget = 0; budget < 2048; ++budget) {
        try {
            const auto result = typed::execute(plan, &input, 1, budget, 5);
            require(result == expected, "incorrect output");
        } catch (const ir::Error& e) {
            require(e.status == 7, "unexpected instruction failure");
            if (e.image != &core) continue;
            require(e.caller_image == &user && e.caller_token == plan.entry, "lost user call site");
            const auto& method = core.methods.at((e.token & 0xffffffu) - 1);
            if (method.type != "System.Decimal") continue;
            if (method.name == "op_Implicit") ++operators;
            if (method.name == ".ctor") ++constructors;
            continue;
        }
        require(operators == 3 && constructors == ctor_instructions, "wrong nested instruction cost");
        try {
            (void)typed::execute(plan, &input, 1, budget, 4);
            throw std::runtime_error("constructor escaped depth limit");
        } catch (const ir::Error& e) {
            require(e.status == 7 && e.caller_image == &user && e.image == &core &&
                    core.methods.at((e.token & 0xffffffu) - 1).name == "op_Implicit" && e.il_offset == 1,
                    "lost constructor depth fault");
        }
        require(typed::execute(plan, &input, 1, budget, 5) == expected, "failed to recover after depth fault");
        std::cout << "input=" << input << " budget=" << budget << " operators=" << operators
                  << " ctor=" << constructors << "\n";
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
    const auto check = plan("CreateCheckedInt32Word0");
    const auto positive = sweep(check, core, user, 37, 37, 15);
    const auto negative = sweep(check, core, user, -37, 37, 17);
    require(negative == positive + 2, "signed constructor branch not charged");
    sweep(plan("CreateSaturatingUInt32Word0"), core, user, -37, -37, 11);
    sweep(plan("CreateTruncatingIntPtrWord0"), core, user, -37, 37, 17);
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
