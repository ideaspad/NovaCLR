#include "slot_machine.h"

#include "float_ops.h"
#include "slot_code.h"

#include <algorithm>
#include <limits>

namespace novaclr::interp {
namespace {

// Converting a high-bit-set unsigned word directly to int32_t, or shifting
// a negative signed integer right, is implementation-defined in C++17.
constexpr std::int32_t as_signed(std::uint32_t bits) noexcept {
    return bits <= INT32_MAX ? static_cast<std::int32_t>(bits)
                             : -1 - static_cast<std::int32_t>(~bits);
}

template<class Word>
constexpr Word shift_signed(Word bits, std::uint32_t count) noexcept {
    constexpr unsigned mask = std::numeric_limits<Word>::digits - 1;
    const Word fill = Word{0} - (bits >> mask);
    return ((bits ^ fill) >> (count & mask)) ^ fill;
}

template<class Word>
std::uint32_t integer_successor(const SlotInstruction& instruction, const Word* slots) {
    using ir::Op;
    const auto [op, x, y, z, next] = instruction;
    const auto read = [slots](std::uint32_t index) {
        return static_cast<std::uint32_t>(slots[index]);
    };
    // Bias the sign bit to compare two's-complement words using only
    // unsigned ordering. Both operands must already have their full width.
    const auto signed_key = [slots](std::uint32_t index) {
        return slots[index] ^ (std::uint64_t{1} << 63);
    };
    switch (op) {
    case Op::Bge64: return signed_key(x) >= signed_key(y) ? z : next;
    case Op::Bgt64: return signed_key(x) > signed_key(y) ? z : next;
    case Op::Ble64: return signed_key(x) <= signed_key(y) ? z : next;
    case Op::Blt64: return signed_key(x) < signed_key(y) ? z : next;
    case Op::Br: return z;
    case Op::Brtrue: return slots[x] != 0 ? z : next;
    case Op::Brfalse: return slots[x] == 0 ? z : next;
    case Op::Beq: return slots[x] == slots[y] ? z : next;
    case Op::BneUn: return slots[x] != slots[y] ? z : next;
    case Op::Bge: return as_signed(read(x)) >= as_signed(read(y)) ? z : next;
    case Op::BgeUn: return slots[x] >= slots[y] ? z : next;
    case Op::Bgt: return as_signed(read(x)) > as_signed(read(y)) ? z : next;
    case Op::BgtUn: return slots[x] > slots[y] ? z : next;
    case Op::Ble: return as_signed(read(x)) <= as_signed(read(y)) ? z : next;
    case Op::BleUn: return slots[x] <= slots[y] ? z : next;
    case Op::Blt: return as_signed(read(x)) < as_signed(read(y)) ? z : next;
    case Op::BltUn: return slots[x] < slots[y] ? z : next;
    default: throw Failure{Error::InternalError, "invalid integer branch"};
    }
}

// i4 writes zero the upper half of VM words. Equality, null checks and
// unsigned ordering therefore work on canonical words of both widths.
// The verifier excludes byrefs from these raw word comparisons.
template<class Word>
SlotInstruction run(const SlotCode& code, Word* slots, std::uint32_t& pc, Execution& state) {
    using ir::Op;
    const auto read = [slots](std::uint32_t index) {
        return static_cast<std::uint32_t>(slots[index]);
    };
    // Bias the sign bit to compare two's-complement words using only
    // unsigned ordering. Both operands must already have their full width.
    const auto signed_key = [slots](std::uint32_t index) {
        return slots[index] ^ (std::uint64_t{1} << 63);
    };
    for (;;) {
        if (pc >= code.il_offsets.size() || code.il_offsets[pc] == unknown_offset) {
            throw Failure{Error::InternalError, "invalid slot continuation"};
        }
        state.il_offset = code.il_offsets[pc];
        if (state.remaining == 0) {
            throw Failure{Error::LimitExceeded, "execution step limit exceeded"};
        }

        const SlotInstruction instruction = decode(code, pc);
        const auto [op, x, y, z, next] = instruction;
        if constexpr (sizeof(Word) == 4) {
            if ((op >= Op::Add64 && op < Op::Managed) || op == Op::ConvI || op == Op::ConvU) {
                throw Failure{Error::InternalError, "wide operation in narrow frame"};
            }
        }
        if (state.safepoint != nullptr) {
            state.safepoint(state.safepoint_context, state.method, pc, state.il_offset);
        }
        --state.remaining;
        ++state.executed;
        if (state.trace != nullptr) {
            state.trace(state.user, pc, state.il_offset);
        }
        if (state.method_trace != nullptr) {
            state.method_trace(state.user, state.method, pc, state.il_offset);
        }
        // Decoded operands have been checked against this exact frame layout.
        // Binary operations may consume their own destination. C++17 evaluates
        // the complete RHS before the store. All wrapping math is unsigned.
        std::uint32_t target = next;
        switch (op) {
        case Op::Nop: break;
        case Op::ConstI32: slots[x] = y; break;
        case Op::Move: slots[x] = read(y); break;
        // Small conversions normalize to i4. Flipping the destination sign
        // bit before subtracting the bias sign-extends without signed casts.
        case Op::ConvU1: slots[x] = read(y) & 0xffu; break;
        case Op::ConvI1: slots[x] = ((read(y) & 0xffu) ^ 0x80u) - 0x80u; break;
        case Op::ConvU2: slots[x] = read(y) & 0xffffu; break;
        case Op::ConvI2: slots[x] = ((read(y) & 0xffffu) ^ 0x8000u) - 0x8000u; break;
        case Op::ConvI4: slots[x] = read(y); break;
        case Op::ConvU: slots[x] = read(y); break;
        case Op::ConvI: slots[x] = static_cast<Word>(as_signed(read(y))); break;
        case Op::Add64: slots[x] = slots[y] + slots[z]; break;
        case Op::Sub64: slots[x] = slots[y] - slots[z]; break;
        case Op::Mul64: slots[x] = slots[y] * slots[z]; break;
        case Op::And64: slots[x] = slots[y] & slots[z]; break;
        case Op::Xor64: slots[x] = slots[y] ^ slots[z]; break;
        case Op::Or64: slots[x] = slots[y] | slots[z]; break;
        case Op::Shl64: slots[x] = slots[y] << (read(z) & 63u); break;
        case Op::Shr64: slots[x] = shift_signed(slots[y], read(z)); break;
        case Op::ShrUn64: slots[x] = slots[y] >> (read(z) & 63u); break;
        case Op::AddNativeI32:
            slots[x] = slots[y] + static_cast<Word>(as_signed(read(z)));
            break;
        case Op::SubNativeI32:
            slots[x] = slots[y] - static_cast<Word>(as_signed(read(z)));
            break;
        case Op::RemUn64:
            // The verifier only emits this non-throwing form with a proven
            // nonzero divisor. Never execute the C++ remainder if that fails.
            if (slots[z] == 0) {
                throw Failure{Error::InternalError, "invalid nonzero divisor proof"};
            }
            slots[x] = slots[y] % slots[z];
            break;
        case Op::Not64: slots[x] = ~slots[y]; break;
        case Op::Neg64: slots[x] = Word{0} - slots[y]; break;
        case Op::Add: slots[x] = read(y) + read(z); break;
        case Op::Sub: slots[x] = read(y) - read(z); break;
        case Op::Mul: slots[x] = read(y) * read(z); break;
        case Op::And: slots[x] = read(y) & read(z); break;
        case Op::Or: slots[x] = read(y) | read(z); break;
        case Op::Xor: slots[x] = read(y) ^ read(z); break;
        case Op::Shl: slots[x] = read(y) << (read(z) & 31u); break;
        case Op::Shr: slots[x] = shift_signed(read(y), read(z)); break;
        case Op::ShrUn: slots[x] = read(y) >> (read(z) & 31u); break;
        case Op::Neg: slots[x] = 0u - read(y); break;
        case Op::Not: slots[x] = read(y) ^ UINT32_MAX; break;
        case Op::Cgt64: slots[x] = signed_key(y) > signed_key(z); break;
        case Op::Clt64: slots[x] = signed_key(y) < signed_key(z); break;
        case Op::Ceq: slots[x] = slots[y] == slots[z]; break;
        case Op::Cgt: slots[x] = as_signed(read(y)) > as_signed(read(z)); break;
        case Op::CgtUn: slots[x] = slots[y] > slots[z]; break;
        case Op::Clt: slots[x] = as_signed(read(y)) < as_signed(read(z)); break;
        case Op::CltUn: slots[x] = slots[y] < slots[z]; break;
        case Op::Br: case Op::Brtrue: case Op::Brfalse: case Op::Beq: case Op::BneUn:
        case Op::Bge: case Op::BgeUn: case Op::Bgt: case Op::BgtUn:
        case Op::Ble: case Op::BleUn: case Op::Blt: case Op::BltUn:
        case Op::Bge64: case Op::Bgt64: case Op::Ble64: case Op::Blt64:
            target = integer_successor(instruction, slots);
            break;
        case Op::Managed:
        case Op::Call:
        case Op::LoadStatic:
        case Op::StoreStatic:
        case Op::RetVoid:
        case Op::Ret:
            return instruction;
        default:
            if constexpr (sizeof(Word) == 8) {
                if (op >= Op::ConstF32 && op < Op::Managed) {
                    target = execute_floating(instruction, slots);
                    break;
                }
            }
            throw Failure{Error::InternalError, "unknown slot operation"};
        }
        pc = target;
    }
}

template<class Word>
SlotInstruction advance(const SlotCode& code, Word* slots, std::uint32_t& pc, Execution& state) {
    try {
        return run(code, slots, pc, state);
    } catch (Failure& failure) {
        failure.il_offset = state.il_offset;
        failure.steps = state.executed;
        throw;
    }
}

// Detect overflow entirely in unsigned arithmetic, even for INT64_MIN * -1.
// The negative range has one more magnitude than the positive range.
template<class Word>
CheckedInteger checked_signed(ir::ManagedOp op, Word left, Word right) {
    constexpr Word sign = Word{1} << (std::numeric_limits<Word>::digits - 1);
    Word result;
    bool overflow;
    switch (op) {
    case ir::ManagedOp::AddOvf:
        result = left + right;
        overflow = ((left ^ result) & (right ^ result) & sign) != 0;
        break;
    case ir::ManagedOp::SubOvf:
        result = left - right;
        overflow = ((left ^ right) & (left ^ result) & sign) != 0;
        break;
    case ir::ManagedOp::MulOvf: {
        const Word a = (left & sign) ? Word{0} - left : left;
        const Word b = (right & sign) ? Word{0} - right : right;
        const Word limit = ((left ^ right) & sign) ? sign : sign - 1;
        overflow = a != 0 && b > limit / a;
        result = left * right;
        break;
    }
    default:
        throw Failure{Error::InternalError, "unexpected checked integer operation"};
    }
    return {overflow ? 0 : result, overflow};
}

}  // namespace

std::uint32_t branch_successor(const SlotInstruction& instruction, const std::uint64_t* slots) {
    using ir::Op;
    const auto op = instruction.op;
    if (op == Op::Managed || (op >= Op::Ret && op <= Op::RetVoid)) {
        return unknown_offset;
    }
    if ((op >= Op::Br && op <= Op::BltUn) || (op >= Op::Bge64 && op <= Op::Blt64)) {
        return integer_successor(instruction, slots);
    }
    if (ir::floating_branch(op)) {
        // Use the same width conversions, unordered comparison and floating
        // environment as execution, without granting a write to the frame.
        std::uint64_t inputs[] = {slots[instruction.x], slots[instruction.y]};
        return execute_floating({op, 0, 1, instruction.z, instruction.next}, inputs);
    }
    return instruction.next;
}

CheckedInteger checked_integer(ir::ManagedOp op, ir::Kind kind, std::uint64_t left,
                               std::uint64_t right) {
    switch (kind) {
    case ir::Kind::I32:
        return checked_signed(op, static_cast<std::uint32_t>(left), static_cast<std::uint32_t>(right));
    case ir::Kind::I64:
        return checked_signed(op, left, right);
    case ir::Kind::NativeInt:
        return checked_signed(op, static_cast<std::uintptr_t>(left), static_cast<std::uintptr_t>(right));
    default:
        throw Failure{Error::InternalError, "unexpected checked integer kind"};
    }
}

std::int32_t execute(const SlotCode& code, const std::int32_t* args, std::uint32_t count,
                     std::uint32_t* slots, Execution& state) {
    if (count != code.argument_count || (count != 0 && args == nullptr)) {
        throw Failure{Error::BadArgument, "invalid scalar arguments"};
    }
    if ((code.slot_count != 0 && slots == nullptr) || count > code.slot_count ||
        code.local_count > code.slot_count - count || state.executed > UINT64_MAX - state.remaining) {
        throw Failure{Error::InternalError, "invalid scalar execution state"};
    }
    for (std::uint32_t i = 0; i != count; ++i) {
        slots[i] = static_cast<std::uint32_t>(args[i]);
    }
    if (code.init_locals && code.local_count != 0) {
        std::fill_n(slots + count, code.local_count, 0u);
    }
    std::uint32_t pc = 0;
    const auto stop = advance(code, slots, pc, state);
    if (stop.op != ir::Op::Ret) {
        throw Failure{Error::InternalError, "scalar method requires VM handoff",
                      unknown_offset, state.il_offset, 0, state.executed};
    }
    return as_signed(slots[stop.x]);
}

SlotInstruction resume(const SlotCode& code, std::uint64_t* slots, std::uint32_t& pc,
                       Execution& state) {
    if ((code.slot_count != 0 && slots == nullptr) || state.executed > UINT64_MAX - state.remaining) {
        throw Failure{Error::InternalError, "invalid VM execution state",
                      unknown_offset, state.il_offset, 0, state.executed};
    }
    return advance(code, slots, pc, state);
}

}  // namespace novaclr::interp
