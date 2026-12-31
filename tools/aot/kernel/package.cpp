#include "emit.h"

#include "aot/mixed_manifest.h"
#include "aot/static_package.h"
#include "loader/catalog_image.h"
#include "prepare/managed_plan.h"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <locale>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
namespace fs = std::filesystem;
using Word = std::uint32_t;

constexpr auto usage =
    "usage: ncr_aot [--target win-x64|wasm32] output.cpp package_id scalar|managed root|callees|all "
    "type method signature main.dll [dependency.dll ...] [--framework framework.dll ...]\n";

Word parse_id(std::string_view text) {
    Word id{};
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, id);
    if (result.ec != std::errc{} || result.ptr != end || id == 0) {
        throw std::invalid_argument("package_id must be a positive decimal uint32");
    }
    return id;
}

aot::Selection parse_selection(std::string_view text) {
    if (text == "root") return aot::Selection::Root;
    if (text == "callees") return aot::Selection::Callees;
    if (text == "all") return aot::Selection::All;
    throw std::invalid_argument("invalid method selection");
}

// Use the catalog's image owner and authentication path, including the distinction
// between ordinary DLLs and framework grants. Preserve command-line order.
std::vector<loader::CatalogImage> load_images(int count, char** paths, bool managed, Word target) {
    constexpr Word mib = 1024 * 1024;
    Word remaining = 256 * mib;
    bool framework = false;
    std::vector<loader::CatalogImage> images;
    for (int i = 0; i < count; ++i) {
        if (std::string_view(paths[i]) == "--framework") {
            if (!managed || framework || images.empty() || i + 1 == count) {
                throw std::invalid_argument("invalid --framework directory");
            }
            framework = true;
            continue;
        }
        if (images.size() >= 64) {
            throw std::invalid_argument("image directory full");
        }
        std::ifstream file(paths[i], std::ios::binary | std::ios::ate);
        const auto size = static_cast<std::streamoff>(file.tellg());
        if (size <= 0 || size > 64 * mib || size > remaining) {
            throw std::runtime_error("unreadable or oversized image");
        }
        const auto length = static_cast<Word>(size);
        remaining -= length;
        std::vector<std::uint8_t> bytes(length);
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(bytes.data()), size)) {
            throw std::runtime_error("image read failed");
        }
        images.emplace_back(Bytes{bytes.data(), length}, framework);
        if (target == aot::wasm32) {
            images.back()->check_target_wasm32();
        } else {
            images.back()->check_target_x64();
        }
    }
    if (managed && !framework) {
        throw std::invalid_argument("managed preparation requires --framework");
    }
    return images;
}

// Emit only numbers and fixed identifiers. No path, type or method name is
// spliced into the generated source. Only user DLLs are embedded verbatim.
void write_proof(std::ostream& out, const aot::MixedProof& proof) {
    out << "namespace {\n";
    for (std::size_t i = 0; i < proof.images.size(); ++i) {
        const auto bytes = proof.images[i];
        out << "constexpr std::uint8_t image_" << i << "[] = {\n";
        for (Word j = 0; j < bytes.size; ++j) {
            out << static_cast<unsigned>(bytes.data[j]) << ',';
            if (j % 32 == 31) out << '\n';
        }
        out << "};\n";
    }
    out << "constexpr novaclr::aot::StaticImage images[] = {\n";
    for (std::size_t i = 0; i < proof.images.size(); ++i) {
        out << "{image_" << i << ',' << proof.images[i].size << "u},\n";
    }
    out << "};\nconstexpr std::uint32_t words[] = {\n";
    for (std::size_t i = 0; i < proof.words.size(); ++i) {
        out << proof.words[i] << "u,";
        if (i % 24 == 23) out << '\n';
    }
    out << "};\n";
}

void generate(std::ostream& out, Word id, Word target, bool managed, aot::Selection selection,
              Word token, const prepare::CallPlan& plan, const aot::MixedProof& proof) {
    if (proof.words.empty() || proof.words.size() > 16 * 1024 * 1024) {
        throw std::runtime_error("invalid static proof size");
    }
    std::vector<const prepare::PlannedMethod*> selected;
    out << "#include \"aot/static_package.h\"\n";
    for (const auto& method : plan.methods) {
        if (selection == aot::Selection::All ||
            (selection == aot::Selection::Root) == (method.id == plan.entry)) {
            selected.push_back(&method);
            out << aot::emit_mixed_cpp(method.checked, method.id, target == aot::wasm32);
        }
    }
    if (selected.empty() || selected.size() > 4096) {
        throw std::invalid_argument("empty or oversized selection");
    }
    write_proof(out, proof);
    out << "constexpr novaclr::aot::StaticSymbol symbols[] = {\n";
    for (const auto* method : selected) {
        out << '{' << method->id << "u," << method->definition.token
            << "u,ncr_mixed_" << method->id << "},\n";
    }
    out << "};\nconstexpr novaclr::aot::StaticPackage package{\n"
        << id << "u," << target << "u,3u," << managed << "u," << token << "u,"
        << "static_cast<novaclr::aot::Selection>(" << static_cast<Word>(selection) << "u),\n"
        << "images," << proof.images.size() << "u,words," << proof.words.size()
        << "u,symbols," << selected.size() << "u};\n}\n"
        << "const novaclr::aot::StaticPackage* novaclr::aot::linked_package() noexcept {\n"
        << "    return &package;\n}\n";
}

void compile_package(int argc, char** argv) {
    Word target = aot::win_x64;
    if (std::string_view(argv[1]) == "--target") {
        if (argc < 11) throw std::invalid_argument(usage);
        const std::string_view name(argv[2]);
        if (name == "wasm32") target = aot::wasm32;
        else if (name != "win-x64") throw std::invalid_argument("unsupported static target");
        argc -= 2;
        argv += 2;
    }
    const fs::path output(argv[1]);
    const auto id = parse_id(argv[2]);
    const std::string_view mode(argv[3]);
    if (mode != "scalar" && mode != "managed") {
        throw std::invalid_argument("invalid preparation mode");
    }
    const bool managed = mode == "managed";
    if (managed && target == aot::wasm32) {
        throw std::invalid_argument("Wasm32 static packages require the scalar profile");
    }
    const auto selection = parse_selection(argv[4]);
    const auto directory = load_images(argc - 8, argv + 8, managed, target);
    std::vector<const metadata::CliImage*> images;
    std::vector<const loader::FrameworkInput*> grants;
    for (const auto& item : directory) {
        images.push_back(item.get());
        if (item.grant()) grants.push_back(item.grant());
    }
    types::BindingScope scope(std::move(images), grants);
    if (managed && !scope.core_library()) {
        throw std::invalid_argument("missing authenticated CoreLib");
    }
    types::InstantiationTable table(scope);
    const auto token = scope.image(0).resolve_i32(argv[5], argv[6], argv[7]);
    const auto entry = table.entry({0, token});
    const auto plan = managed ? prepare::plan_managed(table, entry)
                              : prepare::plan_calls(table, entry);
    const auto proof = aot::describe_mixed(plan, table, target);

    // Stream into an exclusively created sibling directory. Only a complete
    // provider can appear at the requested path, even on a late emit failure.
    auto staging = output;
    staging += ".tmp";
    const auto pending = staging / "provider.cpp";
    if (fs::exists(output) || !fs::create_directory(staging)) {
        throw std::runtime_error("output or staging directory already exists");
    }
    std::error_code ignored;
    try {
        std::ofstream file;
        file.exceptions(std::ios::failbit | std::ios::badbit);
        file.imbue(std::locale::classic());
        file.open(pending, std::ios::binary);
        generate(file, id, target, managed, selection, token, plan, proof);
        file.close();
        fs::rename(pending, output);
    } catch (...) {
        fs::remove(pending, ignored);
        fs::remove(staging, ignored);
        throw;
    }
    fs::remove(staging, ignored);
    std::cout << "package " << id << ", " << plan.methods.size()
              << " planned methods, " << proof.words.size() << " proof words\n";
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 9) {
        std::cerr << usage;
        return argc == 2 && std::string_view(argv[1]) == "--help" ? 0 : 1;
    }
    try {
        compile_package(argc, argv);
        return 0;
    } catch (const novaclr::Failure& error) {
        std::cerr << error.reason << " token=" << error.token << " IL=" << error.il_offset << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
