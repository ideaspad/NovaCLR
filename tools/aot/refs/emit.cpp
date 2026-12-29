#include "maps.h"
#include "base/sha256.h"

#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {

using namespace novaclr;
using namespace aot::refs;

std::vector<uint8_t> read(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (size <= 0 || size > 64 * 1024 * 1024) {
        throw std::runtime_error("missing or oversized input");
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    if (!file.seekg(0).read(reinterpret_cast<char*>(bytes.data()), size)) {
        throw std::runtime_error("short input");
    }
    return bytes;
}

void emit(std::ostream& out, const sem::Instruction& ins) {
    using sem::Op;
    const uint32_t a = ins.reg;
    const uint32_t b = ins.operand;
    out << "    frame.step(); // IL " << ins.il_offset << '\n';
    const auto dst = "    frame.regs[" + std::to_string(a) + "]";
    switch (ins.op) {
    case Op::Move: out << dst << " = frame.regs[" << b << "];"; break;
    case Op::Null: out << dst << " = {};"; break;
    case Op::Constant: out << dst << " = {interp::signed_bits(" << b << "u)};"; break;
    case Op::NewArray: out << dst << " = frame.allocate(frame.regs[" << a << "].integer);"; break;
    case Op::Store: out << "    frame.store(" << a << ");"; break;
    case Op::Convert: out << dst << " = frame.convert(frame.regs[" << a << "]);"; break;
    case Op::Item: out << dst << " = frame.item(" << a << ");"; break;
    case Op::Load: out << dst << " = frame.load(frame.regs[" << a << "]);"; break;
    case Op::Call:
        out << "    ++state.report.result.calls;\n" << dst << " = {method_" << b
            << "(state, &frame.regs[" << a << "], &frame)};";
        break;
    case Op::Add: case Op::Multiply:
        out << dst << " = {interp::signed_bits(static_cast<uint32_t>(frame.regs[" << a
            << "].integer)" << (ins.op == Op::Add ? " + " : " * ")
            << "static_cast<uint32_t>(frame.regs[" << a + 1 << "].integer))};";
        break;
    case Op::Return: out << "    return frame.regs[" << a << "].integer;"; break;
    default: throw std::runtime_error("unsupported reference AOT instruction");
    }
    out << '\n';
}

void generate(const bcl::net10::CoreLib& core, const metadata::Image& image,
              const sem::Plan& plan, uint32_t entry, const char* path) {
    const auto maps = analyze(plan, entry);
    std::ofstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.open(path, std::ios::binary);
    out << "#include \"frame.h\"\n#include \"interp/arithmetic.h\"\n\n"
        << "namespace novaclr::aot::refs {\n";
    for (const auto& pair : plan) {
        out << "static int32_t method_" << pair.first << "(State&, const Value*, Frame*);\n";
    }
    for (const auto& [token, fn] : plan) {
        out << "\nstatic int32_t method_" << token << "(State& state, const Value* args, Frame* caller) {\n"
            << "    Frame frame(state, " << token << ", args, " << fn.arguments.size() << ", caller);\n";
        for (const auto& ins : fn.code) {
            emit(out, ins);
        }
        out << "}\n";
    }
    out << "\nint32_t invoke_generated(State& state, const Value* args) {\n"
        << "    return method_" << entry << "(state, args, nullptr);\n}\n"
        << "\nconst Package& generated() {\n    static const Package package{{";
    for (const auto byte : base::sha256(image.bytes.data(), image.bytes.size())) {
        out << static_cast<unsigned>(byte) << ", ";
    }
    out << "}, {";
    for (const auto byte : core.digest()) {
        out << static_cast<unsigned>(byte) << ", ";
    }
    out << "}, " << core.pointer_bits() << ", " << entry << ", 2, {\n";
    for (const auto& [token, points] : maps) {
        out << "        {" << token << ", {\n";
        for (const auto& p : points) {
            out << "            {" << p.il_offset << ", " << p.owners << "ull, "
                << p.interiors << "ull},\n";
        }
        out << "        }},\n";
    }
    out << "    }};\n    return package;\n}\n}  // namespace novaclr::aot::refs\n";
    out.close();
}

}  // namespace

int main(int argc, char* argv[]) try {
    const bool wasm = argc == 8 && std::string_view(argv[7]) == "wasm32";
    if (argc != 7 && !wasm) {
        std::cerr << "usage: novaclr_refc input.dll corelib.dll output.cpp type name signature [wasm32]\n";
        return 2;
    }
    const auto bytes = read(argv[1]);
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const auto library = read(argv[2]);
    bcl::net10::CoreLib core;
    const auto status = wasm ? core.prepare_wasm32(library.data(), library.size())
                             : core.activate(library.data(), library.size());
    if (status != bcl::net10::Error::None || core.pointer_bits() != (wasm ? 32u : 64u)) {
        throw std::runtime_error("CoreLib mismatch");
    }
    const metadata::Method* method = nullptr;
    if (metadata::resolve_method(image, argv[4], argv[5], argv[6], method)) {
        throw std::runtime_error("missing scalar entry");
    }
    const auto plan = sem::compile(core, image, method->token);
    generate(core, image, plan, method->token, argv[3]);
    std::cout << "Generated verified reference methods: " << plan.size() << '\n';
    return 0;
} catch (const ir::Error& error) {
    std::cerr << "IR " << error.token << " IL " << error.il_offset << ": " << error.reason << '\n';
    return error.status;
} catch (const metadata::ParseError& error) {
    std::cerr << "metadata: " << error.reason << '\n';
    return error.status;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
