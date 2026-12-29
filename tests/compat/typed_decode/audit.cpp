#include "vm/typed/plan.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>

namespace {

using namespace novaclr;
using namespace novaclr::vm::typed;

std::map<uint32_t, uint64_t> visits;
std::map<uint32_t, uint64_t> volatile_visits;

// Supply valid table rows for the expected operand class. A zero-filled
// operand area also covers the longest literal, zero-delta edges and a
// zero-arm switch. Any unused bytes are nops. Never execute this probe.
int32_t probe(Image image, uint32_t encoding) {
    Method method;
    method.token = 0x06000001;
    method.parameter_count = 4;
    method.local_count = 4;
    method.il_offset = image.bytes.size();
    if (encoding > 0xff) {
        image.bytes.push_back(0xfe);
    }
    image.bytes.push_back(static_cast<uint8_t>(encoding));
    uint32_t op = encoding;
    if (encoding == 0xfe16) { // constrained. TypeRef 1 + callvirt
        image.bytes.insert(image.bytes.end(), {1, 0, 0, 1, 0x6f});
        op = 0x6f;
    } else if (encoding == 0xfe1e) { // readonly. + ldelema
        image.bytes.push_back(0x8f);
        op = 0x8f;
    } else if (encoding == 0xfe13) { // volatile. + ldind.i4
        image.bytes.push_back(0x4a);
        op = 0x4a;
    } else if (encoding == 0xfe12) { // unaligned. 1 + ldind.i4
        image.bytes.insert(image.bytes.end(), {1, 0x4a});
        op = 0x4a;
    }
    const auto operand = image.bytes.size();
    image.bytes.resize(operand + 8);
    uint8_t table = 0;
    if (op == 0x28 || op == 0x6f || op == 0x73 || op == 0xfe06 || op == 0xfe07) {
        table = 6;
    } else if (op == 0x29) {
        table = 0x11; // calli uses StandAloneSig
    } else if ((op >= 0x7b && op <= 0x80) || op == 0xd0) {
        table = 4;
    } else if (op == 0x72) {
        table = 0x70;
    } else if (op == 0x70 || op == 0x71 || op == 0x74 || op == 0x75 || op == 0x79 ||
               op == 0x81 || op == 0x8c || op == 0x8d || op == 0x8f ||
               (op >= 0xa3 && op <= 0xa5) || op == 0xc2 || op == 0xc6 ||
               op == 0xfe15 || op == 0xfe1c) {
        table = 1;
    }
    if (table) {
        image.bytes[operand] = 1;
        image.bytes[operand + 3] = table;
    }
    image.bytes.push_back(0x2a);
    method.il_size = image.bytes.size() - method.il_offset;
    const Module module(image);
    Function function;
    function.method = &method;
    try {
        decode(module, function);
    } catch (const ir::Error& error) {
        if (error.status == 5 && error.il_offset == 0) {
            return 5;
        }
        throw;
    }
    if (function.code.empty() || function.code.front().op != op ||
        function.code.front().alignment != (encoding == 0xfe12 ? 1 : 0) ||
        (table && function.code.front().operand != ((uint32_t{table} << 24) | 1u)) ||
        function.code.front().constraint != (encoding == 0xfe16 ? 0x01000001u : 0u) ||
        function.code.front().read_only != (encoding == 0xfe1e) ||
        function.code.front().is_volatile != (encoding == 0xfe13)) {
        throw std::runtime_error("probe decoded as another opcode");
    }
    return 0;
}

}  // namespace

void record_opcode(uint32_t op, bool is_volatile) {
    ++visits[op];
    if (is_volatile) {
        ++volatile_visits[op];
    }
}

int main(int argc, char** argv) try {
    if (argc != 3 && argc != 5 && argc != 6) {
        throw std::runtime_error("expected DLL and expected.tsv or DLL type method expected [argument]");
    }
    std::ifstream file(argv[1], std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    if (argc != 3) {
#ifdef NOVACLR_DECODE_ONLY
        throw std::runtime_error("variant requires the instrumented executor");
#else
        const Method* method = nullptr;
        const int32_t arg = argc == 6 ? std::stoi(argv[5]) : 0;
        if (metadata::resolve_method(image, argv[2], argv[3], argc == 6 ? "i32(i32)" : "i32()", method)) {
            throw std::runtime_error("cannot resolve variant");
        }
        const auto plan = compile(image, *method);
        const auto value = execute(plan, &arg, argc == 6 ? 1u : 0u, 1000000, 64);
        if (value != std::stoi(argv[4]) || visits.empty()) {
            throw std::runtime_error("variant result or dispatch mismatch");
        }
        std::cout << "entry " << method->name << ' ' << value << '\n';
        for (const auto& [code, count] : visits) {
            std::cout << "visit " << std::hex << code << std::dec << ' ' << count
                      << " volatile " << volatile_visits[code] << '\n';
        }
        return 0;
#endif
    }
    uint32_t op;
    while (std::cin >> op) {
        const auto status = probe(image, op);
        std::cout << "probe " << op << ' ' << status << '\n';
    }
    const Module module(image);
    std::map<uint32_t, uint64_t> bodies;
    for (const auto& method : image.methods) {
        if (method.il_size) {
            Function function;
            function.method = &method;
            decode(module, function);
            for (const auto& ins : function.code) {
                ++bodies[ins.op];
            }
        }
    }
    for (const auto& [code, count] : bodies) {
        std::cout << "body " << code << ' ' << count << '\n';
    }
#ifndef NOVACLR_DECODE_ONLY
    std::ifstream cases(argv[2]);
    std::string name;
    int32_t expected;
    while (cases >> name >> expected) {
        const Method* method = nullptr;
        if (metadata::resolve_method(image, "Language14", name, "i32()", method)) {
            throw std::runtime_error("cannot resolve " + name);
        }
        const auto plan = compile(image, *method);
        const auto value = execute(plan, nullptr, 0, 1000000, 64);
        if (value != expected) {
            throw std::runtime_error("unexpected result for " + name);
        }
        std::cout << "entry " << name << ' ' << value << '\n';
    }
    for (const auto& [code, count] : visits) {
        std::cout << "visit " << code << ' ' << count << '\n';
    }
    if (!cases.eof() || visits.empty()) {
        throw std::runtime_error("missing typed execution evidence");
    }
#endif
    return 0;
} catch (const ir::Error& error) {
    std::cerr << "typed " << error.status << ' ' << std::hex << error.token << " IL_"
              << error.il_offset << ' ' << error.reason << '\n';
    return 1;
} catch (const metadata::ParseError& error) {
    std::cerr << "metadata " << error.offset << ' ' << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
