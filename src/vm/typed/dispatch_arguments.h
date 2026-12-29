#ifndef NOVACLR_VM_TYPED_DISPATCH_ARGUMENTS_H
#define NOVACLR_VM_TYPED_DISPATCH_ARGUMENTS_H

#include "vm/typed/dispatch.h"
#include "vm/typed/frame_map.h"

namespace novaclr::vm::typed {

// Only non-branch producers can start a pending argument expression.
// The otherwise unused target points to the faulting call, never a body.
inline bool argument_start(uint32_t op) {
    return (op >= 0x02 && op <= 0x09) || op == 0x0e || op == 0x11 ||
           (op >= 0x15 && op <= 0x23) || op == 0x28 || op == 0xfe09 || op == 0xfe0c;
}

// The .NET 10 importer can report a static resolution failure before
// materializing the call's pending argument expressions. Never discard a
// prior statement, a store or any value entering from another block.
// Attach the edge only after checking the original IL and its full stack.
inline void mark_dispatch_arguments(Function& fn, const Plan& plan, bool debug_calls) {
    std::vector<bool> boundary(fn.code.size() + 1);
    for (const auto& ins : fn.code) {
        boundary.at(ins.target) = true;
        for (const auto target : ins.targets) boundary.at(target) = true;
    }
    for (const auto& handler : fn.handlers) {
        boundary.at(handler.begin) = boundary.at(handler.end) = true;
        boundary.at(handler.handler) = boundary.at(handler.handler_end) = true;
        if (handler.filter != UINT32_MAX) boundary.at(handler.filter) = true;
    }
    for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
        const auto& call = fn.code[pc];
        if (call.op != 0x28 || !call.constraint || !dispatch_fault(call.implementation)) continue;
        const auto& bound = plan.calls.at(call.operand);
        const auto* site = fn.frame_map->point(pc);
        if (!site || bound.builtin != Builtin::None || bound.signature.parameters.empty()) continue;
        auto base = site->slots.size() - bound.signature.parameters.size();
        auto pending = pc;
        for (auto first = pc; first && !boundary[first];) {
            auto& ins = fn.code[--first];
            const auto* point = fn.frame_map->point(first);
            if (!point || point->slots.size() < base || ins.constraint || ins.tail) break;
            const auto op = ins.op;
            const auto available = point->slots.size() - base;
            if (op == 0x28) {
                // A completed intermediate call commits its effects and
                // exceptions. A pure arithmetic expression may still be pending.
                if (debug_calls) {
                    if (pending != pc) fn.code[pending].target = pc;
                    break;
                }
                const auto& callee = plan.calls.at(ins.operand);
                if (callee.builtin != Builtin::None || callee.signature.instance ||
                    callee.signature.result.kind == Kind::Void ||
                    callee.signature.parameters.size() > available) break;
                // Importing a call flushes older pending operands below its
                // own argument list. Preserve those even in optimized code.
                base = point->slots.size() - callee.signature.parameters.size();
            } else if (op >= 0x58 && op <= 0x64) {
                if (available < 2) break;
            } else if (op >= 0x65 && op <= 0x6e) {
                if (!available) break;
            } else if (!argument_start(op)) {
                break;
            }
            if (argument_start(op)) pending = first;
            if (point->slots.size() == base) {
                ins.target = pc;
                break;
            }
        }
    }
}

}  // namespace novaclr::vm::typed

#endif
