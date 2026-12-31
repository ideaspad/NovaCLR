#include "managed_fixture.h"
#include "tools/aot/kernel/emit.h"

#include <cstdio>
#include <sstream>

int main(int argc, char** argv) {
    using namespace fixture;
    try {
        check(argc == 4, "usage: tool image type method");
        ManagedInput input(argv[1]);
        types::InstantiationTable table(input.scope);
        const auto token = input.client.resolve_i32(argv[2], argv[3], "i32(i32)");
        const auto plan = prepare::plan_managed(table, table.entry({0, token}));
        const auto proof = aot::describe_mixed(plan, table);
        check(proof.images.size() == 1, "expected one non-framework DLL");
        const auto bytes = proof.images.front();
        std::ostringstream out;
        out << "#include \"aot/mixed_manifest.h\"\n"
            << "static const std::uint8_t source[] = {\n";
        for (std::uint32_t i = 0; i < bytes.size; ++i) {
            out << static_cast<unsigned>(bytes.data[i]) << ',';
            if (i % 32 == 31) {
                out << '\n';
            }
        }
        out << "};\n";
        for (const auto& method : plan.methods) {
            out << aot::emit_mixed_cpp(method.checked, method.id);
        }
        out << "novaclr::aot::MixedPackage linked() {\n"
            << "return {1,3,{{{source," << bytes.size << "u}},{\n";
        std::size_t i = 0;
        for (const auto word : proof.words) {
            out << word << "u,";
            if (++i % 24 == 0) {
                out << '\n';
            }
        }
        out << "}},{\n";
        for (const auto& method : plan.methods) {
            out << "{" << method.id << "u," << method.definition.token << "u,ncr_mixed_"
                << method.id << "},\n";
        }
        out << "}};\n}\n";
        std::ofstream file("managed_generated.cpp");
        file.exceptions(std::ios::badbit | std::ios::failbit);
        file << out.str();
        file.close();
        std::printf("generated %s: %zu native methods, %zu proof words\n", argv[3],
                    plan.methods.size(), proof.words.size());
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "generation: %s token=%08X IL=%u\n", failure.reason,
                     failure.token, failure.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
