#include "interp/slot_code.h"
#include "interp/slot_machine.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>

#if defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#endif

namespace {

using novaclr::Error;
using novaclr::Failure;
using novaclr::interp::encode;
using novaclr::interp::Execution;
using novaclr::interp::resume;
using novaclr::ir::CheckedMethod;
using novaclr::ir::Instruction;
using novaclr::ir::Kind;
using novaclr::ir::Op;
using std::uint32_t;
using std::uint64_t;

void require(bool condition, const char* name) {
    if (!condition) {
        std::fprintf(stderr, "floating slot failure: %s\n", name);
        std::exit(1);
    }
}

// Exercise the encoded machine independently of the IL verifier. All
// reference values are raw words, never computed by native float casts.
CheckedMethod fixture(std::initializer_list<Instruction> instructions) {
    CheckedMethod method;
    method.slot_count = 3;
    method.instructions = instructions;
    return method;
}

uint64_t evaluate(Op op, uint64_t a, uint64_t b = 0) {
    const auto code = encode(fixture({
        {op, 0, 0, novaclr::ir::floating_binary(op) ? 1u : 0u, 12},
        {Op::Ret, 0, 0, 0, 13}
    }));
    uint64_t slots[] = {a, b, 0};
    Execution state{2};
    uint32_t pc = 0;
    const auto end = resume(code, slots, pc, state);
    require(end.op == Op::Ret && state.il_offset == 13 && state.executed == 2, "arithmetic ledger");
    return slots[0];
}

bool branch(Op op, uint64_t a, uint64_t b) {
    const auto code = encode(fixture({
        {op, 0, 1, 3, 22},
        {Op::ConstF64, 2, UINT32_MAX, 0x7ff80000, 24},
        {Op::Ret, 2, 0, 0, 33},
        {Op::Ret, 2, 0, 0, 34}
    }));
    uint64_t slots[] = {a, b, 0};
    Execution state{3};
    uint32_t pc = 0;
    const auto predicted = novaclr::interp::branch_successor(novaclr::interp::decode(code, 0), slots);
    require(slots[0] == a && slots[1] == b && !slots[2], "inspection changed input");
    const auto end = resume(code, slots, pc, state);
    require(predicted == (state.il_offset == 34 ? 4u : 1u), "floating branch successor");
    require(end.op == Op::Ret && slots[0] == a && slots[1] == b, "branch input preserved");
    if (state.il_offset == 34) {
        require(state.executed == 2 && slots[2] == 0, "taken branch skips wide constant");
        return true;
    }
    require(state.il_offset == 33 && state.executed == 3 &&
            slots[2] == 0x7ff80000ffffffffull, "untaken branch executes wide constant");
    return false;
}

void comparisons() {
    // Columns are less, equal, greater, unordered. Both quiet and signaling
    // NaNs must select the unordered column on either side.
    struct Row {
        Op family;
        bool less, equal, greater, unordered;
    };
    constexpr Row rows[] = {
        {Op::Ceq, false, true, false, false},
        {Op::Clt, true, false, false, false},
        {Op::CltUn, true, false, false, true},
        {Op::Cgt, false, false, true, false},
        {Op::CgtUn, false, false, true, true},
        {Op::Beq, false, true, false, false},
        {Op::BneUn, true, false, true, true},
        {Op::Bge, false, true, true, false},
        {Op::BgeUn, false, true, true, true},
        {Op::Bgt, false, false, true, false},
        {Op::BgtUn, false, false, true, true},
        {Op::Ble, true, true, false, false},
        {Op::BleUn, true, true, false, true},
        {Op::Blt, true, false, false, false},
        {Op::BltUn, true, false, false, true}
    };
    for (const auto& row : rows) {
        for (Kind left : {Kind::F32, Kind::F64}) {
            for (Kind right : {Kind::F32, Kind::F64}) {
                const Op op = novaclr::ir::floating_op(row.family, left, right);
                const auto check = [op](uint64_t a, uint64_t b, bool expected) {
                    const uint64_t value = novaclr::ir::floating_branch(op) ?
                        branch(op, a, b) : evaluate(op, a, b);
                    require(value == static_cast<uint64_t>(expected), "ordered and unordered truth table");
                };
                check(0, right == Kind::F32 ? 0x3f800000u : 0x3ff0000000000000ull, row.less);
                check(left == Kind::F32 ? 0x80000000u : 0x8000000000000000ull, 0, row.equal);
                check(left == Kind::F32 ? 0x7f800000u : 0x7ff0000000000000ull, 0, row.greater);
                check(left == Kind::F32 ? 0x7fc00001u : 0x7ff8000000000001ull, 0, row.unordered);
                check(0, right == Kind::F32 ? 0x7f800001u : 0x7ff0000000000001ull, row.unordered);
            }
        }
    }
}

void arithmetic() {
    struct Case { Op op; uint64_t a, b, expected; };
    constexpr Case cases[] = {
        {Op::Move64, 0x7ff0000000000001ull, 0, 0x7ff0000000000001ull},
        {Op::NegF32, 0x7f800001, 0, 0xff800001},
        {Op::NegF64, 0, 0, 0x8000000000000000ull},
        {Op::AddF32, 0x4b800000, 0x3f800000, 0x4b800000},
        {Op::AddF32F64, 0x4b800000, 0x3ff0000000000000ull, 0x4170000010000000ull},
        {Op::SubF64F32, 0x3ff0000000000000ull, 0x40000000, 0xbff0000000000000ull},
        {Op::MulF32, 0x00000001, 0x40000000, 0x00000002},
        {Op::DivF32, 0x3f800000, 0x80000000, 0xff800000},
        {Op::DivF64, 0, 0, 0xfff8000000000000ull},
        {Op::RemF32, 0xc0b00000, 0x40000000, 0xbfc00000},
        {Op::RemF64, 0x8000000000000000ull, 0x7ff0000000000000ull, 0x8000000000000000ull},
        {Op::RemF32, 0x3f800000, 0, 0xffc00000},
        {Op::F32ToF64, 0x80000000, 0, 0x8000000000000000ull},
        {Op::F64ToF32, 0x7fefffffffffffffull, 0, 0x7f800000},
        {Op::I32ToF32, UINT32_MAX, 0, 0xbf800000},
        {Op::U32ToF32, UINT32_MAX, 0, 0x4f800000},
        {Op::U32ToF64, UINT32_MAX, 0, 0x41efffffffe00000ull},
        {Op::I64ToF32, UINT64_MAX, 0, 0xbf800000},
        {Op::U64ToF32, 0x8000008000000001ull, 0, 0x5f000001},
        {Op::U64ToF64, UINT64_MAX, 0, 0x43f0000000000000ull},
        {Op::F32ToI8, 0x4300c000, 0, 0xffffff80},
        {Op::F64ToU8, 0xbff0000000000000ull, 0, 255},
        {Op::F32ToI16, 0x7f800000, 0, UINT32_MAX},
        {Op::F64ToU16, 0x7ff0000000000000ull, 0, 65535},
        {Op::F32ToI32, 0xff800000, 0, 0x80000000},
        {Op::F32ToI32, 0x7fc00000, 0, 0},
        {Op::F32ToU32, 0xff800000, 0, 0},
        {Op::F64ToU32, 0x41f0000000000000ull, 0, UINT32_MAX},
        {Op::F64ToI64, 0x43e0000000000000ull, 0, INT64_MAX},
        {Op::F64ToI64, 0xc3e0000000000000ull, 0, 0x8000000000000000ull},
        {Op::F64ToU64, 0x43efffffffffffffull, 0, 0xfffffffffffff800ull},
        {Op::F64ToU64, 0x43f0000000000000ull, 0, UINT64_MAX},
        {Op::F64ToU64, 0x7ff8000000000001ull, 0, 0}
    };
    for (const auto& c : cases) {
        const auto actual = evaluate(c.op, c.a, c.b);
        if (actual != c.expected) {
            std::fprintf(stderr, "opcode %u gave %llx, expected %llx\n",
                         static_cast<unsigned>(c.op), static_cast<unsigned long long>(actual),
                         static_cast<unsigned long long>(c.expected));
            require(false, "arithmetic and conversion word");
        }
    }
}

void ledger() {
    const auto method = fixture({
        {Op::ConstF32, 0, 0x8000, 0, 0},
        {Op::ConstI64, 1, 0x87654321, 0x12345678, 5},
        {Op::NegF32, 0, 0, 0, 14},
        {Op::Ret, 0, 0, 0, 15}
    });
    auto code = encode(method);
    uint64_t slots[] = {0, 0, 0};
    uint32_t pc = 0;
    Execution state{2};
    unsigned events = 0;
    state.user = &events;
    state.trace = [](void* context, uint32_t location, uint32_t il) noexcept {
        auto& count = *static_cast<unsigned*>(context);
        require(location == count && il == count * 5, "trace position");
        ++count;
    };
    try {
        resume(code, slots, pc, state);
        require(false, "expected budget exhaustion");
    } catch (const Failure& error) {
        require(error.code == Error::LimitExceeded && error.il_offset == 14 &&
                error.steps == 2 && events == 2 && slots[0] == 0x8000 &&
                slots[1] == 0x1234567887654321ull, "budget before effects");
    }
    code.units[2] ^= uint64_t{1} << 63;
    try {
        verify_encoding(method, code);
        require(false, "corrupted wide constant accepted");
    } catch (const Failure& error) {
        require(error.code == Error::InternalError, "reverse check");
    }
    for (Op invalid : {Op::Div, Op::Rem, Op::NegF32, Op::AddF64, Op::BleUnF64}) {
        try {
            encode(fixture({{invalid, 0, 0, 3, 12}}));
            require(false, "invalid operands accepted");
        } catch (const Failure& error) {
            require(error.il_offset == 12, "invalid checked instruction position");
        }
    }
}

}  // namespace

int main() {
    comparisons();
    arithmetic();
    ledger();
#if defined(_M_X64) || defined(__x86_64__)
    const unsigned initial = _mm_getcsr();
    _mm_setcsr(0xdfc0u);
    arithmetic();
    const unsigned after = _mm_getcsr();
    _mm_setcsr(initial);
    require(after == 0xdfc0u, "host rounding and denormal controls");
#endif
    std::puts("floating slot semantics passed");
}
