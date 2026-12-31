#include "il/verify.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using namespace novaclr;
using ir::CallTransfer;
using ir::ManagedOp;
using std::uint32_t;
using Body = std::vector<std::uint8_t>;
constexpr ir::ValueType i32{ir::Kind::I32, 8};

void check(bool ok, const char* reason) {
    if (!ok) {
        std::fprintf(stderr, "transfer ledger failed: %s\n", reason);
        std::exit(1);
    }
}

interp::SlotCode compile(const Body& body) {
    il::ManagedInput input;
    input.arguments = {i32};
    input.result = i32;
    input.primitive = [](void*, std::uint8_t element) { return static_cast<uint32_t>(element); };
    input.integer_element = [](void*, uint32_t id) { return static_cast<std::uint8_t>(id); };
    input.bind = [](void*, ManagedOp op, uint32_t token, uint32_t) {
        check(op == ManagedOp::Call && token == 0x06000003, "incorrect transfer token");
        ir::ManagedBinding target{};
        target.symbol = 76;
        target.parameters = {i32};
        target.value = i32;
        return target;
    };
    input.can_transfer = [](void*, uint32_t method) { return method == 76; };
    const auto checked = il::verify({{body.data(), static_cast<uint32_t>(body.size())},
                                     1, 0, 2, false, true, nullptr, nullptr, &input});
    return interp::encode(checked);
}

void unsupported(const Body& body, uint32_t il) {
    try {
        (void)compile(body);
    } catch (const Failure& failure) {
        check(failure.code == Error::Unsupported && failure.il_offset == il && !failure.steps,
              "unsupported prefix must fail before an executable record exists");
        return;
    }
    check(false, "unsupported prefix disappeared before publication");
}

struct Trace {
    struct Event { uint32_t method, pc, il; };
    Event events[4]{};
    uint32_t count = 0;

    static void record(void* context, uint32_t method, uint32_t pc, uint32_t il) noexcept {
        auto& trace = *static_cast<Trace*>(context);
        check(trace.count < 4, "unexpected event after terminal transfer");
        trace.events[trace.count++] = {method, pc, il};
    }
};

// Resume up to the VM handoff, never substituting a call or simulating
// a callee. A separate driver test covers activation and frame removal.
void run(const interp::SlotCode& code, uint32_t arg, const std::vector<uint32_t>& offsets,
         CallTransfer transfer) {
    for (uint32_t limit = 0; limit <= offsets.size(); ++limit) {
        std::vector<std::uint64_t> slots(code.slot_count);
        slots[0] = arg;
        uint32_t pc = 0;
        Trace trace;
        interp::Execution execution{limit};
        execution.method = 51;
        execution.user = &trace;
        execution.method_trace = Trace::record;
        try {
            auto ins = interp::resume(code, slots.data(), pc, execution);
            if (transfer == CallTransfer::Jump) {
                check(ins.op == ir::Op::Managed && code.sites.at(ins.y).op == ManagedOp::Break &&
                      pc == 0 && execution.executed == 1, "break was skipped or charged twice");
                pc = ins.next;
                ins = interp::resume(code, slots.data(), pc, execution);
            }
            check(limit == offsets.size() && execution.il_offset == offsets.back(),
                  "completed before expected transfer");
            if (transfer == CallTransfer::Normal) {
                check(ins.op == ir::Op::Ret && slots[ins.x] == arg, "independent ret edge lost");
            } else {
                check(ins.op == ir::Op::Managed && ins.z == 1 && slots.at(ins.x) == arg,
                      "transfer changed argument");
                const auto& site = code.sites.at(ins.y);
                check(site.op == ManagedOp::Call && site.binding.symbol == 76 &&
                      site.binding.transfer == transfer && site.il_offset == offsets.back(),
                      "wrong transfer target or mode");
            }
        } catch (const Failure& failure) {
            check(limit < offsets.size() && failure.code == Error::LimitExceeded &&
                  failure.il_offset == offsets.at(limit) && failure.steps == limit,
                  "budget refusal did not identify next IL operation");
        }
        check(trace.count == limit && execution.executed == limit && !execution.remaining,
              "budget and tracing diverged");
        for (uint32_t i = 0; i < limit; ++i) {
            const auto& event = trace.events[i];
            check(event.method == 51 && event.il == offsets[i] &&
                  event.pc == interp::pc_for_il(code, offsets[i]), "method or PC identity changed");
        }
    }
}

}  // namespace

int main() {
    try {
        // The syntax decoder can retain these prefixes in order. This
        // profile cannot authorize either combination or a no. hint, even
        // on an otherwise unreachable fallthrough.
        unsupported({2, 0xfe, 0x14, 0xfe, 0x16, 1, 0, 0, 2, 0x28, 3, 0, 0, 6, 0x2a}, 1);
        unsupported({2, 0xfe, 0x16, 1, 0, 0, 2, 0xfe, 0x14, 0x28, 3, 0, 0, 6, 0x2a}, 1);
        unsupported({0x14, 0x16, 0xfe, 0x19, 6, 0x94, 0x2a}, 2);
        unsupported({2, 0x2a, 0x14, 0x16, 0xfe, 0x19, 6, 0x94, 0x2a}, 4);
        const auto jump = compile({1, 0x27, 3, 0, 0, 6});
        run(jump, 17, {0, 1}, CallTransfer::Jump);
        // ldarg.0; dup; brtrue.s ret; tail. call; ret
        const auto tail = compile({2, 0x25, 0x2d, 7, 0xfe, 0x14, 0x28, 3, 0, 0, 6, 0x2a});
        run(tail, 0, {0, 1, 2, 4}, CallTransfer::Tail);
        run(tail, 29, {0, 1, 2, 11}, CallTransfer::Normal);
        std::puts("Transfer method identity, budget cuts and independent ret target passed");
    } catch (const Failure& failure) {
        std::fprintf(stderr, "transfer ledger: %s at IL %u\n", failure.reason, failure.il_offset);
        return 1;
    }
}
