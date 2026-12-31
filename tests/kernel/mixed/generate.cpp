#include "fixture.h"
#include "tools/aot/kernel/emit.h"

#include <cstdio>
#include <sstream>

namespace {
using namespace fixture;

void image(std::ostream& out, unsigned id, Bytes bytes) {
    out << "static const std::uint8_t image" << id << "[] = {\n";
    for (std::uint32_t i = 0; i < bytes.size; ++i) {
        out << static_cast<unsigned>(bytes.data[i]) << ',';
        if (i % 32 == 31) {
            out << '\n';
        }
    }
    out << "};\n";
}

void generate() {
    Inputs input;
    std::ostringstream code;
    std::ostringstream bindings;
    code << "#include \"aot/mixed_manifest.h\"\n";
    image(code, 0, input.client.file());
    image(code, 1, input.provider.file());
    bindings << "novaclr::aot::MixedPackage linked(unsigned index) {\n";
    unsigned index = 0;
    std::uint32_t symbol = 0;
    for (const auto& test : cases) {
        types::InstantiationTable table(input.scope);
        const auto plan = prepare::plan_calls(table, input.resolve(table, test));
        const auto proof = aot::describe_mixed(plan, table);
        bindings << "if (index == " << index++ << ") return {1,3,{{";
        for (const auto bytes : proof.images) {
            const unsigned id = bytes.data == input.client.file().data ? 0 : 1;
            bindings << "{image" << id << ',' << bytes.size << "u},";
        }
        bindings << "},{";
        for (const auto word : proof.words) {
            bindings << word << "u,";
        }
        bindings << "}},{\n";
        for (const auto& method : plan.methods) {
            code << aot::emit_mixed_cpp(method.checked, ++symbol);
            bindings << "{" << method.id << "u," << method.definition.token
                     << "u,ncr_mixed_" << symbol << "},\n";
        }
        bindings << "}};\n";
    }
    bindings << "return {};\n}\n";
    std::ofstream output("generated.cpp");
    output.exceptions(std::ios::badbit | std::ios::failbit);
    output << code.str() << bindings.str();
    output.close();
    std::printf("Emitted %u static method entries across %u checked closures\n", symbol, index);
}
}  // namespace

int main() {
    try {
        generate();
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "emission failed: %s token=%u\n", failure.reason, failure.token);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
