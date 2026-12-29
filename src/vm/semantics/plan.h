#ifndef NOVACLR_VM_SEMANTICS_PLAN_H
#define NOVACLR_VM_SEMANTICS_PLAN_H

#include "bcl/net10/corelib.h"
#include "ir/program.h"
#include "metadata/image.h"
#include "vm/semantics/exceptions.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace novaclr::vm::semantics {

constexpr uint32_t max_registers = 48;
constexpr uint32_t max_arguments = 8;
constexpr std::size_t max_array_elements = (64 * 1024 * 1024) / sizeof(int32_t);

enum class Kind { Int, Array, Span, SpanAddress, Element, Exception };
enum class Op {
    Constant, Move, Null, NewArray, Store, Call, Convert, Item, Load, Return,
    LoadLocal, StoreLocal, LoadStatic, StoreStatic, Add, Multiply, Pop, Leave, EndFinally
};

enum class Fault : int32_t { Bounds = 1, Overflow, Null };

struct Instruction {
    Op op;
    uint32_t il_offset;
    uint32_t reg;      // First consecutive operand, also the result.
    uint32_t operand;  // Immediate, register, local, token or leave target IL offset.
};

struct Function {
    std::vector<Kind> arguments;
    std::vector<Instruction> code;
    Regions regions;
    std::map<uint32_t, Fault> catch_types;
    std::map<uint32_t, std::size_t> targets;
};

// Keyed by MethodDef in one immutable module. Every managed call target is
// included. Consumers must check their own entry ABI and supported ops.
using Plan = std::map<uint32_t, Function>;

// Borrows the prepared target profile and parsed image until return. An
// offline target can compile a plan without granting native execution.
// Static field access requires interpreter-owned storage and is rejected.
// Rejects invalid or unsupported input with ir::Error or metadata::ParseError.
[[nodiscard]] Plan compile(const bcl::net10::CoreLib& core, const metadata::Image& image,
                           uint32_t entry);

}  // namespace novaclr::vm::semantics
#endif
