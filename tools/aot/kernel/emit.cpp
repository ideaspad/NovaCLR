#include "emit.h"

#include "aot/managed_ir.h"
#include "base/kernel.h"

#include <locale>
#include <sstream>
#include <vector>

namespace novaclr::aot {
namespace {

using ir::Op;

// Keep generated stack storage and compilation work bounded independently
// of the larger R1 input limits. No dynamic allocation in the emitted entry.
constexpr std::uint32_t max_slots = 4096;
constexpr std::uint32_t max_instructions = 8192;

std::string slot(const ir::CheckedMethod& method, std::uint32_t index) {
    if (index >= method.slot_count) {
        throw Failure{Error::InternalError, "Invalid scalar IR register"};
    }
    return "r[" + std::to_string(index) + "]";
}

std::string expression(Op op, const std::string& a, const std::string& b) {
    // Bias both operands for signed comparisons without an implementation-
    // defined conversion to int32_t. All arithmetic wraps in unsigned words.
    const auto bias = op >= Op::Bge64 && op <= Op::Clt64
        ? " ^ 0x8000000000000000ull)" : " ^ 0x80000000u)";
    const auto sa = "(" + a + bias;
    const auto sb = "(" + b + bias;
    const auto shift = "(" + b + " & 31u)";
    switch (op) {
        case Op::Add: case Op::Add64: return a + " + " + b;
        case Op::Sub: case Op::Sub64: return a + " - " + b;
        case Op::Mul: case Op::Mul64: return a + " * " + b;
        case Op::And: case Op::And64: return a + " & " + b;
        case Op::Or: case Op::Or64: return a + " | " + b;
        case Op::Xor: case Op::Xor64: return a + " ^ " + b;
        case Op::Shl: return a + " << " + shift;
        case Op::ShrUn: return a + " >> " + shift;
        case Op::Shl64: return a + " << (" + b + " & 63u)";
        case Op::ShrUn64: return a + " >> (" + b + " & 63u)";
        case Op::Shr64: {
            const auto mask = "(0ull - (" + a + " >> 63u))";
            return "((" + a + " ^ " + mask + ") >> (" + b + " & 63u)) ^ " + mask;
        }
        case Op::AddNativeI32:
            return a + " + (((" + b + " & 0xffffffffull) ^ 0x80000000ull) - 0x80000000ull)";
        case Op::SubNativeI32:
            return a + " - (((" + b + " & 0xffffffffull) ^ 0x80000000ull) - 0x80000000ull)";
        case Op::RemUn64: return a + " % " + b;
        case Op::Shr: {
            // Complement negative words before and after the logical shift.
            const auto mask = "(0u - (" + a + " >> 31u))";
            return "((" + a + " ^ " + mask + ") >> " + shift + ") ^ " + mask;
        }
        case Op::Ceq: case Op::Beq: return a + " == " + b;
        case Op::BneUn: return a + " != " + b;
        case Op::Cgt: case Op::Bgt: case Op::Cgt64: case Op::Bgt64: return sa + " > " + sb;
        case Op::CgtUn: case Op::BgtUn: return a + " > " + b;
        case Op::Clt: case Op::Blt: case Op::Clt64: case Op::Blt64: return sa + " < " + sb;
        case Op::CltUn: case Op::BltUn: return a + " < " + b;
        case Op::Ble: case Op::Ble64: return sa + " <= " + sb;
        case Op::BleUn: return a + " <= " + b;
        case Op::Bge: case Op::Bge64: return sa + " >= " + sb;
        case Op::BgeUn: return a + " >= " + b;
        default: throw Failure{Error::Unsupported, "Unsupported scalar AOT operation"};
    }
}

bool is_branch(Op op) {
    return (op >= Op::Br && op <= Op::BltUn) || (op >= Op::Bge64 && op <= Op::Blt64);
}

bool supported_mixed_op(Op op) {
    return op <= Op::Clt64 || op == Op::ConstI64 || op == Op::Move64 || op == Op::Managed;
}

bool full_word(Op op) {
    // I4 writes clear the upper word. Use the canonical full value for
    // equality, null tests and unsigned ordering, including object handles.
    switch (op) {
        case Op::Ceq: case Op::CgtUn: case Op::CltUn:
        case Op::Brtrue: case Op::Brfalse: case Op::Beq: case Op::BneUn:
        case Op::BgeUn: case Op::BgtUn: case Op::BleUn: case Op::BltUn:
        case Op::Bge64: case Op::Bgt64: case Op::Ble64: case Op::Blt64:
        case Op::Cgt64: case Op::Clt64:
        case Op::Add64: case Op::Sub64: case Op::Mul64:
        case Op::Shl64: case Op::Shr64: case Op::ShrUn64:
        case Op::AddNativeI32: case Op::SubNativeI32: case Op::RemUn64:
        case Op::And64: case Op::Or64: case Op::Xor64: case Op::Not64: case Op::Neg64:
        case Op::Move64:
            return true;
        default: return false;
    }
}

void write_action(std::ostream& out, const ir::CheckedMethod& method, const ir::Instruction& ins,
                  bool wide_frame) {
    // VM storage is 64 bits, but R2 arithmetic and unsigned comparisons still
    // consume exactly the low 32 bits. Widen only after the result has wrapped.
    const auto read = [&](std::uint32_t index) {
        const auto source = slot(method, index);
        return wide_frame && !full_word(ins.op) ? "static_cast<std::uint32_t>(" + source + ")" : source;
    };
    if (ins.op == Op::Nop) {
        return;
    }
    if (is_branch(ins.op)) {
        if (ins.op != Op::Br) {
            const auto left = read(ins.x);
            out << "    if (";
            if (ins.op == Op::Brtrue || ins.op == Op::Brfalse) {
                out << left << (ins.op == Op::Brtrue ? " != 0u" : " == 0u");
            } else {
                out << expression(ins.op, left, read(ins.y));
            }
            out << ") ";
        }
        out << "    goto il_" << ins.z << ";\n";
        return;
    }
    const auto x = slot(method, ins.x);
    if (ins.op == Op::Ret) {
        out << "    *result = " << x << "; *steps = used; *offset = " << ins.il_offset << "u; return 0u;\n";
        return;
    }
    if (ins.op == Op::RemUn64) {
        // A violated nonzero proof is an invalid transfer. Never evaluate
        // C++ remainder with a zero divisor.
        out << "    if (!" << read(ins.z) << ") return invalid;\n";
    }
    out << "    " << x << " = ";
    if (ins.op == Op::ConstI32) {
        out << ins.y << 'u';
    } else if (ins.op == Op::ConstI64) {
        const std::uint64_t value = ins.y | (static_cast<std::uint64_t>(ins.z) << 32);
        out << value << "ull";
    } else {
        const auto y = read(ins.y);
        switch (ins.op) {
            case Op::Move: case Op::Move64: case Op::ConvI4: case Op::ConvU: out << y; break;
            case Op::ConvU1: out << y << " & 0xffu"; break;
            case Op::ConvU2: out << y << " & 0xffffu"; break;
            case Op::ConvI1: out << "((" << y << " & 0xffu) ^ 0x80u) - 0x80u"; break;
            case Op::ConvI2: out << "((" << y << " & 0xffffu) ^ 0x8000u) - 0x8000u"; break;
            case Op::ConvI:
                out << "static_cast<std::uint64_t>(" << y << " ^ 0x80000000u) - 0x80000000ull";
                break;
            case Op::Neg: out << "0u - " << y; break;
            case Op::Neg64: out << "0ull - " << y; break;
            case Op::Not: case Op::Not64: out << '~' << y; break;
            default: out << expression(ins.op, y, read(ins.z)); break;
        }
    }
    out << ";\n";
}

std::vector<bool> check_shape(const ir::CheckedMethod& method, bool mixed) {
    const auto& code = method.instructions;
    if (code.size() > max_instructions || method.slot_count > max_slots) {
        throw Failure{Error::LimitExceeded, "Scalar AOT code or frame too large"};
    }
    // The standalone v1 entry has neither a VM continuation nor a static
    // store. Never reinterpret a bound R2 operation as a register expression.
    for (const auto& ins : code) {
        if (mixed ? !supported_mixed_op(ins.op) : ins.op > Op::Ret) {
            throw Failure{Error::Unsupported,
                          mixed ? "Operation is not supported by mixed AOT emission"
                                : "Operation requires a VM handoff",
                          unknown_offset, ins.il_offset};
        }
    }
    if (!mixed && (!method.returns_value || !method.sites.empty() || !method.regions.empty() ||
                   !method.locals.empty() || !method.proofs.empty())) {
        throw Failure{Error::Unsupported, "Standalone scalar AOT requires a scalar-only i32 method"};
    }
    if (code.empty() || method.argument_count > method.slot_count ||
        method.local_count > method.slot_count - method.argument_count ||
        (code.back().op != Op::Ret && code.back().op != Op::RetVoid &&
         code.back().op != Op::Managed && code.back().op != Op::Br)) {
        throw Failure{Error::InternalError, "Invalid scalar AOT method shape"};
    }
    std::vector<bool> labels(code.size());
    for (const auto& ins : code) {
        if ((ins.op == Op::Ret && !method.returns_value) ||
            (ins.op == Op::RetVoid && method.returns_value) ||
            ((ins.op == Op::Ret || ins.op == Op::LoadStatic || ins.op == Op::StoreStatic) &&
             ins.x >= method.slot_count) ||
            (ins.op == Op::Call &&
             (ins.x > method.slot_count || ins.z > method.slot_count - ins.x))) {
            throw Failure{Error::InternalError, "Invalid scalar transfer shape",
                          unknown_offset, ins.il_offset};
        }
        if (ins.il_offset == unknown_offset) {
            throw Failure{Error::InternalError, "Missing scalar AOT IL location"};
        }
        if (is_branch(ins.op)) {
            if (ins.z >= code.size()) {
                throw Failure{Error::InternalError, "Invalid scalar AOT branch target"};
            }
            labels[ins.z] = true;
        }
    }

    return labels;
}

const char* stop_name(Op op) {
    switch (op) {
        case Op::Call: return "Call";
        case Op::LoadStatic: return "LoadStatic";
        case Op::StoreStatic: return "StoreStatic";
        case Op::Ret: return "Ret";
        case Op::RetVoid: return "RetVoid";
        case Op::Managed: return "Managed";
        default: return nullptr;
    }
}

}  // namespace

std::string emit_cpp(const ir::CheckedMethod& method, std::uint32_t index) {
    const auto labels = check_shape(method, false);
    const auto& code = method.instructions;
    std::ostringstream out;
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.imbue(std::locale::classic());
    out << "#include <cstdint>\n"
        << "extern \"C\" std::uint32_t ncr_scalar_" << index << "(\n"
        << "    const std::uint32_t* args, std::uint32_t count, std::uint64_t budget,\n"
        << "    std::uint32_t* result, std::uint64_t* steps, std::uint32_t* offset) noexcept {\n"
        << "    if (count != " << method.argument_count << "u || (count && !args) ||\n"
        << "        !result || !steps || !offset || result == offset) return 1u;\n"
        << "    std::uint64_t used = 0;\n";
    if (method.slot_count) {
        out << "    [[maybe_unused]] std::uint32_t r[" << method.slot_count << "]{};\n";
        if (method.argument_count) {
            out << "    for (std::uint32_t i = 0; i < count; ++i) r[i] = args[i];\n";
        }
    }
    for (std::size_t i = 0; i < code.size(); ++i) {
        if (labels[i]) {
            out << "il_" << i << ":\n";
        }
        // Charge before each source operation, including nop/pop and ret.
        out << "    if (used == budget) { *steps = used; *offset = " << code[i].il_offset
            << "u; return 2u; }\n    ++used;\n";
        write_action(out, method, code[i], false);
    }
    out << "}\n";
    return out.str();
}

std::string emit_mixed_cpp(const ir::CheckedMethod& method, std::uint32_t index,
                           bool internal_linkage) {
    auto labels = check_shape(method, true);
    const auto resume = managed_resume_points(method);
    const auto& code = method.instructions;
    std::ostringstream out;
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.imbue(std::locale::classic());
    out << "#include \"aot/mixed.h\"\n"
        << (internal_linkage ? "static " : "extern \"C\" ")
        << "novaclr::aot::Action ncr_mixed_" << index << "(\n"
        << "    std::uint64_t* r, std::uint32_t count, std::uint32_t resume,\n"
        << "    void* user, novaclr::aot::Charge charge) noexcept {\n"
        << "    using novaclr::aot::Stop;\n"
        << "    constexpr novaclr::aot::Action invalid{Stop::Invalid,0,0,0,UINT32_MAX,UINT32_MAX};\n"
        << "    if (!charge || count != " << method.slot_count << "u || (count && !r)) return invalid;\n"
        << "    switch (resume) {\n";
    // Resume gates are shared with the proof, including filter, cleanup and
    // handler targets. Ordinary branch labels alone never authorize entry.
    for (std::size_t i = 0; i < code.size(); ++i) {
        if (resume[i]) {
            labels[i] = true;
            out << "        case " << i << "u: goto il_" << i << ";\n";
        }
    }
    out << "        default: return invalid;\n    }\n";
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto& ins = code[i];
        if (labels[i]) {
            out << "il_" << i << ":\n";
        }
        out << "    if (!charge(user," << i << "u," << ins.il_offset
            << "u)) return {Stop::Budget,0,0,0," << i << "u," << ins.il_offset << "u};\n";
        if (const auto* stop = stop_name(ins.op)) {
            out << "    return {Stop::" << stop << "," << ins.x << "u," << ins.y << "u,"
                << ins.z << "u," << i << "u," << ins.il_offset << "u};\n";
        } else {
            write_action(out, method, ins, true);
        }
    }
    out << "}\n";
    return out.str();
}

}  // namespace novaclr::aot
