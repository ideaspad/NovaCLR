#include "emit.h"

#include "base/kernel.h"
#include "metadata/cli_image.h"
#include "prepare/scalar.h"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

constexpr std::streamoff max_image_bytes = 64 * 1024 * 1024;
constexpr std::size_t max_source_bytes = 64 * 1024 * 1024;

std::vector<std::uint8_t> read_image(const char* path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto length = static_cast<std::streamoff>(input.tellg());
    if (length <= 0 || length > max_image_bytes) {
        throw std::runtime_error("Cannot read scalar image within size limit");
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), length)) {
        throw std::runtime_error("Incomplete scalar image");
    }
    return bytes;
}

// The trusted packager computes SHA-256 over the sealed files and the target
// description. Never interpolate command line text into generated source.
std::string digest_literal(std::string_view hex) {
    if (hex.size() != 64) {
        throw std::runtime_error("Expected 32-byte digest");
    }
    std::string result = "{";
    bool nonzero = false;
    while (!hex.empty()) {
        unsigned value = 0;
        const auto parsed = std::from_chars(hex.data(), hex.data() + 2, value, 16);
        if (parsed.ec != std::errc{} || parsed.ptr != hex.data() + 2) {
            throw std::runtime_error("Expected hex digest");
        }
        nonzero |= value != 0;
        result += std::to_string(value) + ",";
        hex.remove_prefix(2);
    }
    if (!nonzero) {
        throw std::runtime_error("Empty digest");
    }
    return result + "}";
}

std::string generate(int argc, char** argv) {
    const auto capabilities = digest_literal(argv[2]);
    std::string source;
    std::ostringstream rows;
    rows.exceptions(std::ios::failbit | std::ios::badbit);
    rows.imbue(std::locale::classic());
    for (int i = 3; i < argc; i += 5) {
        const auto index = static_cast<std::uint32_t>((i - 3) / 5 + 1);
        const auto bytes = read_image(argv[i]);
        const auto digest = digest_literal(argv[i + 1]);
        const novaclr::metadata::CliImage image({bytes.data(), static_cast<std::uint32_t>(bytes.size())});
        image.check_target_x64();
        const auto token = image.resolve_i32(argv[i + 2], argv[i + 3], argv[i + 4]);
        const auto method = novaclr::prepare::verify_scalar(image, token);
        source += novaclr::aot::emit_cpp(method, index);
        if (source.size() > max_source_bytes) {
            throw std::runtime_error("Generated batch too large");
        }
        rows << "        {ScalarBinding{ScalarKey{" << digest << ", " << token << "u}, "
             << method.argument_count << "u, " << index << "u, {}}, &ncr_scalar_" << index << "},\n";
    }
    // Pin the protocol emitted here, even when a later host changes defaults.
    source += "\n#ifdef NCR_AOT_STATIC_BINDINGS\n"
              "#include \"aot/verified_batch.h\"\n"
              "namespace novaclr::aot {\n"
              "BatchHeader generated_header() { return BatchHeader{" + capabilities + ", 1u, 1u}; }\n"
              "std::vector<LinkedScalar> generated_entries() {\n    return {\n" + rows.str() +
              "    };\n}\n}\n#endif\n";
    return source;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 8 || (argc - 3) % 5) {
        std::cerr << "Usage: compile output.cpp capabilities-sha256 "
                     "(dll image-sha256 type method signature)+\n";
        return 1;
    }
    try {
        if (std::filesystem::exists(argv[1])) {
            throw std::runtime_error("Use a fresh output path");
        }
        const auto source = generate(argc, argv);
        std::ofstream output;
        output.exceptions(std::ios::failbit | std::ios::badbit);
        output.open(argv[1], std::ios::binary);
        output << source;
        output.close();
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::cerr << failure.reason << " token=" << failure.token << " IL=" << failure.il_offset << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
