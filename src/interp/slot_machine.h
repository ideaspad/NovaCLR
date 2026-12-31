#ifndef NOVACLR_INTERP_SLOT_MACHINE_H
#define NOVACLR_INTERP_SLOT_MACHINE_H

#include "base/kernel.h"
#include "ir/checked.h"

#include <cstdint>

namespace novaclr::interp {

struct SlotCode;
struct SlotInstruction;

// One ledger per host invocation, shared across frame transitions. Only
// instructions admitted by the ledger produce a trace event.
struct Execution {
    std::uint64_t remaining;
    std::uint64_t executed = 0;
    std::uint32_t il_offset = unknown_offset;
    void (*trace)(void* user, std::uint32_t pc, std::uint32_t il_offset) noexcept = nullptr;
    void* user = nullptr;
    std::uint32_t method = 0;
    void (*method_trace)(void* user, std::uint32_t method, std::uint32_t pc,
                         std::uint32_t il_offset) noexcept = nullptr;

    // Optional cooperative poll before charging an instruction. A refusal
    // throws Failure. Only a driver with valid roots for the stopped position
    // may park here. The existence of a poll does not imply a GC map.
    void (*safepoint)(void* context, std::uint32_t method, std::uint32_t pc,
                      std::uint32_t il_offset) = nullptr;
    void* safepoint_context = nullptr;
};

// code is immutable, verified and reverse-checked. The caller lends count
// arguments and code.slot_count disjoint scratch words until return. Trace
// observers must not mutate these views or the ledger, or re-enter execution.
std::int32_t execute(const SlotCode& code, const std::int32_t* args, std::uint32_t count,
                     std::uint32_t* slots, Execution& state);

// The driver supplies a verified, initialized frame with code.slot_count words,
// sets state.method, and owns entry, return and exception handling. PC remains
// on the charged VM operation. Commit it once, then continue at instruction.next.
// An intervening initializer must not cause this operation to be charged again.
SlotInstruction resume(const SlotCode& code, std::uint64_t* slots, std::uint32_t& pc,
                       Execution& state);

// Inspect an already decoded and verified instruction before executing it.
// Pure scalar operations fall through or choose their actual branch target.
// A VM handoff (including switch and return) has no local successor until the
// driver commits it. This query never writes slots, polls or charges a step.
std::uint32_t branch_successor(const SlotInstruction& instruction, const std::uint64_t* slots);

enum class NumericFault { None, Overflow, DivideByZero };

struct NumericResult {
    std::uint64_t bits;
    NumericFault fault;
};

// The caller owns the already charged ManagedOp::Numeric site. Read all
// inputs before a write. A fault carries no result and must enter VM EH.
NumericResult numeric(ir::Numeric op, ir::Kind source, std::uint64_t left,
                      std::uint64_t right = 0);

struct CheckedInteger {
    std::uint64_t bits;
    bool overflow;
};

// Only for a verified signed AddOvf / SubOvf / MulOvf site returned by resume.
// Its IL was already charged. On overflow the VM starts exception dispatch at
// that site without committing a destination. bits is invalid in this case.
CheckedInteger checked_integer(ir::ManagedOp op, ir::Kind kind, std::uint64_t left,
                               std::uint64_t right);

}  // namespace novaclr::interp

#endif
