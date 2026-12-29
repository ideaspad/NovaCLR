// Windows x64 .NET 10.0.14. Compare potential calls against the accompanying
// Microsoft reflection oracle. Only metadata and the entry IL are decoded.
#include "vm/typed/static_interface_target.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace novaclr::metadata;
namespace typed = novaclr::vm::typed;
using E = ElementType;
using typed::checked_conversion_targets;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

void rejects(const typed::Module& core, E source, E destination) {
    try {
        checked_conversion_targets(core, source, destination);
    } catch (const ParseError& e) {
        if (e.status != 5) throw;
        return;
    }
    throw std::runtime_error("invalid conversion accepted");
}

void compare(const typed::Module& core, std::istream& reference) {
    constexpr uint32_t tags[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 24, 25};
    reference >> std::hex;
    for (auto source : tags) {
        for (auto destination : tags) {
            if (source == destination) continue;
            uint32_t src, dst, entry, from_call, from, to_call, to;
            check((reference >> src >> dst >> entry >> from_call >> from >> to_call >> to) &&
                  src == source && dst == destination, "wrong oracle pair");
            const auto actual = checked_conversion_targets(core, static_cast<E>(src), static_cast<E>(dst));
            const auto target = [&](const typed::LinkedTarget& value, uint32_t token, uint32_t method) {
                const auto& expected = core.image.methods.at((token & 0xffffffu) - 1);
                check(value.image == &core.image && value.method == &expected && expected.token == token &&
                      !value.inherited && value.arguments.enum_types.empty() &&
                      value.arguments.method.size() == 1 && value.arguments.method.front() == method,
                      "wrong closed method");
            };
            target(actual.entry, entry, src);
            target(actual.from, from, src);
            target(actual.to, to, dst);
            const auto& self = actual.entry.arguments.declaring;
            check((dst == 3 ? self.size() == 1 && self.front() == dst : self.empty()) &&
                  actual.from.arguments.declaring.empty() && actual.to.arguments.declaring.empty() &&
                  actual.from_operand == from_call && actual.to_operand == to_call, "wrong scope or operand");
        }
    }
    reference >> std::ws;
    check(reference.eof(), "extra conversion reference");
}

void overwrite(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
    for (size_t i = 0; i < 4; ++i) bytes.at(offset + i) = static_cast<uint8_t>(value >> (8 * i));
}

void mutations(const typed::Module& core) {
    const auto a = checked_conversion_targets(core, E::U4, E::I4);
    const auto b = checked_conversion_targets(core, E::I4, E::U4);
    const auto c = checked_conversion_targets(core, E::I4, E::Char);
    const auto& t = core.tables;
    const auto change = [&](E source, E destination, auto edit) {
        auto bytes = core.image.bytes;
        edit(bytes);
        const auto changed = parse_image(bytes.data(), bytes.size());
        const typed::Module other(changed);
        rejects(other, source, destination);
    };
    const auto start = a.entry.method->il_offset;
    const ByteReader il(core.image.bytes);
    check(il.read32(start + 0x2d) == a.from_operand && il.read32(start + 0x3d) == a.to_operand,
          "unexpected entry IL offsets");
    change(E::U4, E::I4, [&](auto& bytes) { overwrite(bytes, start + 0x2d, b.from_operand); });
    change(E::U4, E::I4, [&](auto& bytes) { overwrite(bytes, start + 0x3d, b.to_operand); });
    const auto fallback = c.entry.method->il_offset;
    check(il.read32(fallback + 0x33) == c.from_operand && il.read32(fallback + 0x43) == c.to_operand,
          "unexpected fallback IL offsets");
    // Both variables exist in this body. Swap !0 for !!0 without changing
    // either instantiation or the MethodSpec operand.
    change(E::I4, E::Char, [&](auto& bytes) {
        overwrite(bytes, fallback + 0x3e, il.read32(fallback + 0x2e));
    });
    // The result parameter must remain an out argument on both paths.
    for (const auto* helper : {a.from.method, a.to.method}) {
        const auto param = t.get(6, helper->token & 0xffffffu, 5) + 1;
        check(t.get(8, param, 0) == 2 && t.get(8, param, 1) == 2, "wrong out parameter");
        change(E::U4, E::I4, [&](auto& bytes) { bytes.at(t.offset(8, param, 0)) = 0; });
    }
    const auto recovered = checked_conversion_targets(core, E::U4, E::I4);
    check(recovered.from.method == a.from.method && recovered.to.method == a.to.method,
          "prior image did not recover");
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 3, "expected System.Private.CoreLib.dll and targets.txt");
    std::ifstream file(argv[1], std::ios::binary), reference(argv[2]);
    check(file && reference, "missing inputs");
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    const auto image = parse_image(bytes.data(), bytes.size());
    const typed::Module core(image);
    compare(core, reference);
    for (const auto type : {E::I4, E::Boolean, E::String, E::R4, E::R8, E::ValueType, E::MethodVar}) {
        rejects(core, type, E::I4);
        rejects(core, E::I4, type);
    }
    mutations(core);
    std::cout << "PASS 110 ordered pairs, 330 physical targets, 220 MethodSpecs, "
                 "invalid types, five mutations and recovery (metadata only)\n";
    return 0;
} catch (const novaclr::metadata::ParseError& e) {
    std::cerr << e.status << " at " << std::hex << e.offset << " " << e.reason << "\n";
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
