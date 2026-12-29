// Native metadata and original IL comparison for integer_conversion_map.py.
// No numerical branch is evaluated in this executable.
#include "vm/typed/static_interface_target.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>

namespace {
using namespace novaclr::metadata;
namespace typed = novaclr::vm::typed;
using E = ElementType;
using Mode = typed::IntegerConversionMode;
using typed::integer_conversion_targets;

void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void rejects(const typed::Module& core, E source, E destination, Mode mode) {
    try {
        integer_conversion_targets(core, source, destination, mode);
    } catch (const ParseError& e) {
        if (e.status != 5) throw;
        return;
    }
    throw std::runtime_error("accepted invalid integer conversion");
}

void check_bytes(const Image& image, FileRange range, std::string_view hex) {
    static constexpr char digits[] = "0123456789ABCDEF";
    check(hex.size() == range.size * 2, "wrong metadata or IL length");
    for (size_t i = 0; i < range.size; ++i) {
        const auto value = image.bytes.at(range.offset + i);
        check(hex[i * 2] == digits[value >> 4] && hex[i * 2 + 1] == digits[value & 15],
              "wrong metadata or IL byte");
    }
}

void bodies(const typed::Module& core, std::istream& input, std::set<uint32_t> pending) {
    check(pending.size() == 66, "wrong number of physical definitions");
    input >> std::hex;
    while (!pending.empty()) {
        uint32_t token, owner, flags, implementation;
        std::string signature, locals, il;
        check((input >> token >> owner >> flags >> implementation >> signature >> locals >> il) &&
              pending.erase(token) == 1, "missing or repeated MethodDef");
        const auto& method = core.image.methods.at((token & 0xffffffu) - 1);
        check(method.token == token && core.owners.at(token) == owner && method.flags == flags &&
              method.impl_flags == implementation, "wrong MethodDef identity or flags");
        check_bytes(core.image, {method.signature_offset, method.signature_size}, signature);
        check_bytes(core.image, {method.il_offset, method.il_size}, il);
        if (method.local_signature) {
            const auto& t = core.tables;
            check_bytes(core.image, t.blob(t.get(17, method.local_signature & 0xffffffu, 0)), locals);
        } else {
            check(locals == "-", "unexpected local signature");
        }
    }
    input >> std::ws;
    check(input.eof(), "extra method body");
}

void compare(const typed::Module& core, std::istream& targets, std::istream& methods) {
    constexpr uint32_t tags[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 24, 25};
    std::set<uint32_t> definitions;
    targets >> std::hex;
    for (const auto src : tags) {
        for (const auto dst : tags) {
            for (const auto mode : {Mode::Saturating, Mode::Truncating}) {
                std::string name;
                uint32_t source, destination, entry, from_operand, from, to_operand, to;
                check((targets >> source >> destination >> name >> entry >> from_operand >> from >> to_operand >> to) &&
                      source == src && destination == dst &&
                      name == (mode == Mode::Saturating ? "Saturating" : "Truncating"), "wrong reference pair");
                const auto result = integer_conversion_targets(core, static_cast<E>(src), static_cast<E>(dst), mode);
                const auto verify = [&](const typed::LinkedTarget& target, uint32_t token, uint32_t argument) {
                    const auto& method = core.image.methods.at((token & 0xffffffu) - 1);
                    check(method.token == token && target.method == &method && target.image == &core.image &&
                          !target.inherited && target.arguments.enum_types.empty() &&
                          target.arguments.method.size() == 1 && target.arguments.method.front() == argument,
                          "wrong conversion target");
                    definitions.insert(token);
                };
                verify(result.entry, entry, src);
                verify(result.from, from, src);
                verify(result.to, to, dst);
                const auto& args = result.entry.arguments.declaring;
                check((dst == 3 ? args.size() == 1 && args.front() == dst : args.empty()) &&
                      result.from.arguments.declaring.empty() && result.to.arguments.declaring.empty() &&
                      result.from_operand == from_operand && result.to_operand == to_operand,
                      "wrong declaring arguments or raw MethodSpec");
            }
        }
    }
    targets >> std::ws;
    check(targets.eof(), "extra target row");
    bodies(core, methods, definitions);
}

// Replace a call with a real MethodSpec of the same signature on the same
// type, but from a different mode. These mutations must fail at resolution.
void substitute(const typed::Module& core, E destination, Mode mode, Mode other) {
    const auto first = integer_conversion_targets(core, E::U4, destination, mode);
    const auto wrong = integer_conversion_targets(core, E::U4, destination, other);
    const auto start = first.entry.method->il_offset;
    const auto offset = destination == E::Char ? 0x33u : 0x2du;
    const ByteReader bytes(core.image.bytes);
    for (const bool from : {true, false}) {
        const auto at = start + offset + (from ? 0 : 16);
        const auto operand = from ? wrong.from_operand : wrong.to_operand;
        check(bytes.read32(at) == (from ? first.from_operand : first.to_operand) && bytes.read32(at) != operand,
              "unexpected mode or call offset");
        auto data = core.image.bytes;
        for (size_t i = 0; i < 4; ++i) data.at(at + i) = static_cast<uint8_t>(operand >> (8 * i));
        const auto changed = parse_image(data.data(), data.size());
        const typed::Module altered(changed);
        rejects(altered, E::U4, destination, mode);
    }
    const auto recovered = integer_conversion_targets(core, E::U4, destination, mode);
    check(recovered.from.method == first.from.method && recovered.to.method == first.to.method,
          "original image changed");
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 4, "expected System.Private.CoreLib.dll, targets.tsv and bodies.tsv");
    std::ifstream file(argv[1], std::ios::binary), targets(argv[2]), methods(argv[3]);
    check(file && targets && methods, "missing inputs");
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    const auto image = parse_image(bytes.data(), bytes.size());
    const typed::Module core(image);
    compare(core, targets, methods);
    for (const auto dst : {E::I4, E::Char}) {
        substitute(core, dst, Mode::Saturating, Mode::Truncating);
        substitute(core, dst, Mode::Truncating, Mode::Checked);
        substitute(core, dst, Mode::Checked, Mode::Saturating);
    }
    for (const auto mode : {Mode::Saturating, Mode::Truncating}) {
        for (const auto invalid : {E::Boolean, E::String, E::R4, E::R8, E::ValueType, E::MethodVar}) {
            rejects(core, E::I4, invalid, mode);
            rejects(core, invalid, E::I4, mode);
        }
    }
    rejects(core, E::I4, E::U4, static_cast<Mode>(255));
    rejects(core, E::I4, E::I4, Mode::Checked);
    std::cout << "PASS 242 closures, 484 MethodSpecs, 66 original bodies, 12 mode swaps, "
                 "invalid types and recovery (metadata only)\n";
    return 0;
} catch (const novaclr::metadata::ParseError& e) {
    std::cerr << e.status << " at " << std::hex << e.offset << " " << e.reason << "\n";
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
