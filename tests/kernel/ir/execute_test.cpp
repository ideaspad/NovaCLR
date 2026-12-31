#include "interp/slot_machine.h"
#include "interp/slot_code.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <iterator>
#include <vector>

namespace {

using novaclr::Error;
using novaclr::Failure;
using novaclr::interp::branch_successor;
using novaclr::interp::decode;
using novaclr::interp::encode;
using novaclr::interp::execute;
using novaclr::interp::resume;
using novaclr::interp::Execution;
using novaclr::ir::CheckedMethod;
using novaclr::ir::Instruction;
using novaclr::ir::Op;
using std::int32_t;
using std::uint32_t;

void require(bool condition, const char* description) {
    if (!condition) {
        std::fprintf(stderr, "slot execution failure: %s\n", description);
        std::exit(1);
    }
}

// These fixtures enter below the verifier and exercise only slot semantics.
CheckedMethod fixture(uint32_t args, uint32_t locals, uint32_t slots, bool init,
                      std::initializer_list<Instruction> instructions) {
    CheckedMethod method;
    method.argument_count = args;
    method.local_count = locals;
    method.slot_count = slots;
    method.init_locals = init;
    method.instructions = instructions;
    return method;
}

// Constants here are hand-derived from CLI i4 semantics, independent of
// encoder layout, backend helpers and the host's signed shift conventions.
void arithmetic() {
    struct Case {
        Op op;
        int32_t left, right, expected;
    };
    constexpr Case cases[] = {
        {Op::Add, INT32_MAX, 1, INT32_MIN}, {Op::Sub, INT32_MIN, 1, INT32_MAX},
        {Op::Mul, 65537, 65537, 131073}, {Op::Mul, INT32_MIN, -1, INT32_MIN},
        {Op::And, -2, 11, 10}, {Op::Or, 8, 3, 11}, {Op::Xor, -1, 5, -6},
        {Op::Shl, 1, -1, INT32_MIN}, {Op::Shl, -7, 32, -7},
        {Op::Shr, -5, 33, -3}, {Op::Shr, 5, 1, 2}, {Op::Shr, -9, 32, -9},
        {Op::Shr, INT32_MIN, -1, -1}, {Op::ShrUn, -1, 1, INT32_MAX},
        {Op::ShrUn, INT32_MIN, 63, 1}, {Op::Ceq, -1, -1, 1}, {Op::Ceq, 0, 1, 0},
        {Op::Cgt, -1, 1, 0}, {Op::CgtUn, -1, 1, 1},
        {Op::Clt, INT32_MIN, 0, 1}, {Op::CltUn, INT32_MIN, 0, 0},
    };
    for (const auto& sample : cases) {
        const int32_t args[] = {sample.left, sample.right};
        for (uint32_t destination : {0u, 1u}) {
            const auto code = encode(fixture(2, 0, 2, false, {
                {sample.op, destination, 0, 1, 4}, {Op::Ret, destination, 0, 0, 6}
            }));
            uint32_t slots[2]{};
            Execution state{2};
            require(execute(code, args, 2, slots, state) == sample.expected, "binary alias");
            require(state.remaining == 0 && state.executed == 2 && state.il_offset == 6, "return cost");
        }
    }
    const auto unary = encode(fixture(0, 0, 1, false, {
        {Op::ConstI32, 0, 0x80000000u, 0, 0}, {Op::Neg, 0, 0, 0, 5},
        {Op::Not, 0, 0, 0, 6}, {Op::Ret, 0, 0, 0, 7}
    }));
    Execution state{4};
    uint32_t slot = 0;
    require(execute(unary, nullptr, 0, &slot, state) == INT32_MAX, "negate minimum and complement");
}

void branches() {
    struct Case {
        Op op;
        bool taken[3];  // (-1,1), (1,-1), (0,0)
    };
    constexpr Case cases[] = {
        {Op::Brtrue, {true, true, false}}, {Op::Brfalse, {false, false, true}},
        {Op::Beq, {false, false, true}}, {Op::BneUn, {true, true, false}},
        {Op::Bge, {false, true, true}}, {Op::BgeUn, {true, false, true}},
        {Op::Bgt, {false, true, false}}, {Op::BgtUn, {true, false, false}},
        {Op::Ble, {true, false, true}}, {Op::BleUn, {false, true, true}},
        {Op::Blt, {true, false, false}}, {Op::BltUn, {false, true, false}},
    };
    constexpr int32_t args[][2] = {{-1, 1}, {1, -1}, {0, 0}};
    for (const auto& sample : cases) {
        const uint32_t y = sample.op == Op::Brtrue || sample.op == Op::Brfalse ? 0u : 1u;
        const auto code = encode(fixture(2, 0, 3, false, {
            {sample.op, 0, y, 3, 0}, {Op::ConstI32, 2, 0, 0, 2},
            {Op::Br, 0, 0, 4, 3}, {Op::ConstI32, 2, 1, 0, 5}, {Op::Ret, 2, 0, 0, 6}
        }));
        for (unsigned i = 0; i != 3; ++i) {
            Execution state{4};
            uint32_t slots[3]{};
            const std::uint64_t before[] = {static_cast<uint32_t>(args[i][0]),
                                            static_cast<uint32_t>(args[i][1]), 0};
            require(branch_successor(decode(code, 0), before) == (sample.taken[i] ? 3u : 1u),
                    "pre-charge successor for signed, unsigned and unary branches");
            const int32_t result = execute(code, args[i], 2, slots, state);
            require(result == (sample.taken[i] ? 1 : 0), "branch predicate");
            require(state.executed == (sample.taken[i] ? 3u : 4u), "taken path cost");
        }
    }
}

struct Trace {
    std::array<uint32_t, 16> il{};
    std::array<uint32_t, 16> pc{};
    unsigned count = 0;

    static void observe(void* user, uint32_t pc, uint32_t il) noexcept {
        auto& log = *static_cast<Trace*>(user);
        if (log.count < log.il.size()) {
            log.il[log.count] = il;
            log.pc[log.count] = pc;
        }
        ++log.count;
    }
};

void budgets() {
    // Return the number of loop iterations. Input is copied before mutation,
    // the local starts at zero even if the same storage was used previously.
    const auto code = encode(fixture(1, 1, 4, true, {
        {Op::ConstI32, 2, 1, 0, 0}, {Op::Move, 3, 0, 0, 1}, {Op::Brfalse, 3, 0, 6, 2},
        {Op::Add, 1, 1, 2, 4}, {Op::Sub, 0, 0, 2, 5}, {Op::Br, 0, 0, 1, 6},
        {Op::Nop, 0, 0, 0, 8}, {Op::Ret, 1, 0, 0, 9}
    }));
    constexpr uint32_t path[] = {0, 1, 2, 4, 5, 6, 1, 2, 4, 5, 6, 1, 2, 8, 9};
    const int32_t input = 2;
    uint32_t slots[4] = {0, 777, 0, 0};
    for (unsigned limit = 0; limit <= std::size(path); ++limit) {
        Trace trace;
        Execution state{limit};
        state.trace = &Trace::observe;
        state.user = &trace;
        int32_t output = 99;
        try {
            output = execute(code, &input, 1, slots, state);
            require(limit == std::size(path) && output == 2, "exactly sufficient budget");
        } catch (const Failure& error) {
            require(error.code == Error::LimitExceeded && limit < std::size(path), "loop limit");
            require(error.steps == limit && error.il_offset == path[limit] &&
                    state.il_offset == path[limit] && output == 99, "first unexecuted position");
        }
        require(state.remaining == 0 && state.executed == limit && trace.count == limit, "step count");
        require(slots[1] == (limit >= 4u ? 1u : 0u) + (limit >= 9u ? 1u : 0u), "committed prefix");
        for (unsigned i = 0; i < limit; ++i) {
            require(trace.il[i] == path[i] && code.il_offsets.at(trace.pc[i]) == path[i], "trace");
        }
    }
    const auto spin = encode(fixture(0, 0, 0, false, {{Op::Br, 0, 0, 0, 11}}));
    Execution shared{7};
    shared.executed = 5;
    try {
        execute(spin, nullptr, 0, nullptr, shared);
        require(false, "empty-frame loop must terminate");
    } catch (const Failure& error) {
        require(error.code == Error::LimitExceeded && error.steps == 12 &&
                error.il_offset == 11 && shared.remaining == 0, "shared ledger");
    }
}

void wide_slots() {
    // Direct backend fixture. An extended record is still one IL instruction.
    constexpr uint32_t high = 65536;
    const auto code = encode(fixture(0, 0, high + 1, false, {
        {Op::ConstI32, high, 0xff00ff00u, 0, 10}, {Op::Ret, high, 0, 0, 15}
    }));
    std::vector<uint32_t> slots(code.slot_count);
    Trace trace;
    Execution state{2};
    state.trace = &Trace::observe;
    state.user = &trace;
    require(execute(code, nullptr, 0, slots.data(), state) == -16711936, "pooled constant");
    require(trace.count == 2 && trace.pc[0] == 0 && trace.pc[1] == 2 &&
            trace.il[0] == 10 && trace.il[1] == 15, "wide continuation");
}

void rejected_entry() {
    const auto code = encode(fixture(1, 0, 1, false, {{Op::Ret, 0, 0, 0, 4}}));
    const int32_t input = -1;
    uint32_t slot = 11;
    Execution state{1};
    for (uint32_t count : {0u, 1u}) {
        try {
            execute(code, nullptr, count, &slot, state);
            require(false, "invalid arguments accepted");
        } catch (const Failure& error) {
            require(error.code == Error::BadArgument && slot == 11 && state.executed == 0 &&
                    state.il_offset == novaclr::unknown_offset, "argument rejection has no effects");
        }
    }
    require(execute(code, &input, 1, &slot, state) == -1, "valid invocation after rejected entry");
}

// Supply VM-owned words and consume each transfer explicitly. These are
// component checks, independent of the actual binder and static initializer.
void vm_handoffs() {
    const auto caller = encode(fixture(0, 0, 1, false, {
        {Op::LoadStatic, 0, 70000, 0, 0}, {Op::Call, 0, 2, 1, 5},
        {Op::StoreStatic, 0, 70000, 0, 10}, {Op::Ret, 0, 0, 0, 15}
    }));
    const auto callee = encode(fixture(1, 0, 2, false, {
        {Op::ConstI32, 1, 1, 0, 0}, {Op::Add, 0, 0, 1, 1},
        {Op::Not, 0, 0, 0, 2}, {Op::Ret, 0, 0, 0, 3}
    }));
    std::uint64_t arg = 17;
    uint32_t pc = 0;
    Execution state{8};
    Trace trace;
    state.user = &trace;
    state.method = 1;
    state.method_trace = [](void* data, uint32_t method, uint32_t, uint32_t il) noexcept {
        Trace::observe(data, method, il);
    };

    const auto load = resume(caller, &arg, pc, state);
    require(load.op == Op::LoadStatic && load.y == 70000 && pc == 0 && load.next == 2 &&
            arg == 17 && state.executed == 1, "charged wide load awaits VM");
    arg = UINT32_MAX;
    pc = load.next;
    const auto call = resume(caller, &arg, pc, state);
    require(call.op == Op::Call && call.x == 0 && call.y == 2 && call.z == 1 &&
            pc == 2 && state.il_offset == 5, "argument range and call site");
    state.method = call.y;
    uint32_t child_pc = 0;
    std::uint64_t child[2] = {arg, 0};
    const auto returned = resume(callee, child, child_pc, state);
    require(returned.op == Op::Ret && child_pc == 3 && child[returned.x] == UINT32_MAX,
            "i4 wrap and complement clear high bits");
    arg = child[returned.x];
    state.method = 1;
    pc = call.next;
    const auto store = resume(caller, &arg, pc, state);
    require(store.op == Op::StoreStatic && store.y == 70000 && pc == 3 &&
            state.executed == 7 && state.il_offset == 10, "resume at store");
    pc = store.next;
    const auto end = resume(caller, &arg, pc, state);
    require(end.op == Op::Ret && pc == 5 && state.remaining == 0 &&
            state.executed == 8 && trace.count == 8, "shared cross-frame cost");
    constexpr uint32_t methods[] = {1, 1, 2, 2, 2, 2, 1, 1};
    constexpr uint32_t offsets[] = {0, 5, 0, 1, 2, 3, 10, 15};
    for (unsigned i = 0; i < std::size(methods); ++i) {
        require(trace.pc[i] == methods[i] && trace.il[i] == offsets[i], "method-specific trace");
    }

    auto body = fixture(0, 0, 0, false, {{Op::Call, 0, 1, 0, 0}, {Op::RetVoid, 0, 0, 0, 5}});
    body.returns_value = false;
    const auto empty = encode(body);
    Execution limited{1};
    pc = 0;
    const auto zero = resume(empty, nullptr, pc, limited);
    require(zero.op == Op::Call && zero.z == 0 && pc == 0, "zero argument call");
    pc = zero.next;
    try {
        resume(empty, nullptr, pc, limited);
        require(false, "unpaid return");
    } catch (const Failure& error) {
        require(error.code == Error::LimitExceeded && error.steps == 1 && error.il_offset == 5 &&
                pc == zero.next, "first uncharged return unchanged");
    }
    Execution fresh{1};
    require(resume(empty, nullptr, pc, fresh).op == Op::RetVoid, "void handoff");
}

using std::uint64_t;
using novaclr::interp::checked_integer;
using novaclr::ir::Kind;
using novaclr::ir::ManagedOp;
using novaclr::ir::ManagedSite;

void word_widths() {
    constexpr uint64_t high = uint64_t{1} << 32;
    struct Example { Op op; uint64_t left, right, result; };
    constexpr Example conversions[] = {
        {Op::ConvU1, 0x180, 0, 0x80}, {Op::ConvI1, 0x180, 0, 0xffffff80},
        {Op::ConvU2, 0x18000, 0, 0x8000}, {Op::ConvI2, 0x18000, 0, 0xffff8000},
        {Op::ConvU, UINT32_MAX, 0, UINT32_MAX}, {Op::ConvI, UINT32_MAX, 0, UINT64_MAX},
        {Op::ConvI4, high + 1, 0, 1}, {Op::Not64, 7, 0, UINT64_MAX - 7},
        {Op::Neg64, high, 0, UINT64_MAX - high + 1}
    };
    for (const auto& item : conversions) {
        const auto code = encode(fixture(1, 0, 1, false, {
            {item.op, 0, 0, 0, 0}, {Op::Ret, 0, 0, 0, 1}
        }));
        uint64_t word = item.left;
        uint32_t pc = 0;
        Execution state{2};
        require(resume(code, &word, pc, state).op == Op::Ret && word == item.result,
                "integer conversion and stack extension");
    }
    constexpr Example binary[] = {
        {Op::Add64, UINT64_MAX, 2, 1}, {Op::Sub64, 0, 1, UINT64_MAX},
        {Op::Mul64, high + 1, high + 1, high * 2 + 1}, {Op::And64, high + 3, high + 1, high + 1},
        {Op::Or64, high, 1, high + 1}, {Op::Xor64, high + 1, 1, high},
        {Op::CgtUn, high, 1, 1}, {Op::Ceq, high, 0, 0},
        {Op::Cgt64, UINT64_MAX, 1, 0}, {Op::Clt64, UINT64_MAX, 1, 1},
        {Op::Cgt64, UINT32_MAX, 1, 1}, {Op::Clt64, uint64_t{1} << 63, UINT64_MAX, 1}
    };
    for (const auto& item : binary) {
        const auto code = encode(fixture(2, 0, 2, false, {
            {item.op, 0, 0, 1, 0}, {Op::Ret, 0, 0, 0, 1}
        }));
        uint64_t words[2] = {item.left, item.right};
        uint32_t pc = 0;
        Execution state{2};
        require(resume(code, words, pc, state).op == Op::Ret && words[0] == item.result,
                "wide binary including equal low halves");
    }
    const auto code = encode(fixture(2, 0, 2, false, {
        {Op::Brfalse, 0, 0, 3, 0}, {Op::Beq, 0, 1, 3, 2},
        {Op::Ret, 0, 0, 0, 4}, {Op::Ret, 1, 0, 0, 5}
    }));
    uint64_t references[2] = {high, 0};
    uint32_t pc = 0;
    Execution state{3};
    require(resume(code, references, pc, state).x == 0 && state.il_offset == 4,
            "full word null and identity checks");
}

void signed_wide_branches() {
    struct Branch { Op op; bool negative, positive, equal; };
    constexpr Branch branches[] = {
        {Op::Bge64, false, true, true}, {Op::Bgt64, false, true, false},
        {Op::Ble64, true, false, true}, {Op::Blt64, true, false, false}
    };
    for (const auto& branch : branches) {
        const auto code = encode(fixture(2, 0, 2, false, {
            {branch.op, 0, 1, 2, 0}, {Op::Ret, 0, 0, 0, 2}, {Op::Ret, 1, 0, 0, 3}
        }));
        const auto taken = [&](uint64_t a, uint64_t b) {
            Execution state{2};
            uint32_t pc = 0;
            uint64_t words[] = {a, b};
            const auto successor = branch_successor(decode(code, 0), words);
            const auto result = resume(code, words, pc, state);
            require(successor == pc && words[0] == a && words[1] == b, "full-width successor");
            return result.x == 1;
        };
        require(taken(UINT64_MAX, 1) == branch.negative &&
                taken(UINT32_MAX, INT32_MAX) == branch.positive &&
                taken(0, 0) == branch.equal, "signed i8 branch with different high bits");
    }
}

void wide_integer_operations() {
    constexpr uint64_t sign = uint64_t{1} << 63;
    struct Case { Op op; uint64_t left, right, expected; };
    constexpr Case cases[] = {
        {Op::Shl64, 1, UINT32_MAX, sign}, {Op::Shl64, sign, 1, 0},
        {Op::Shr64, sign, 63, UINT64_MAX}, {Op::Shr64, sign, 64, sign},
        {Op::Shr64, sign + 3, 65, 0xc000000000000001ull},
        {Op::ShrUn64, sign, 63, 1}, {Op::ShrUn64, UINT64_MAX, 32, UINT32_MAX},
        {Op::AddNativeI32, 0, UINT32_MAX, UINT64_MAX},
        {Op::AddNativeI32, 0x80000000ull, 0x80000000u, 0},
        {Op::AddNativeI32, UINT64_MAX, 1, 0},
        {Op::AddNativeI32, 10, UINT64_C(0xdeadbeef00000005), 15},
        {Op::AddNativeI32, 10, UINT64_C(0xdeadbeefffffffff), 9},
        {Op::SubNativeI32, 0, UINT32_MAX, 1}, {Op::SubNativeI32, 0, 0x80000000u, 0x80000000u},
        {Op::SubNativeI32, 0, 1, UINT64_MAX}, {Op::RemUn64, UINT64_MAX, sign + 1, sign - 2},
        {Op::RemUn64, sign, 3, 2}, {Op::RemUn64, UINT64_MAX, 16, 15}
    };
    for (const auto& item : cases) {
        const auto code = encode(fixture(2, 0, 2, false, {
            {item.op, 1, 0, 1, 7}, {Op::Ret, 1, 0, 0, 8}
        }));
        Execution state{2};
        uint32_t pc = 0;
        uint64_t words[] = {item.left, item.right};
        const auto end = resume(code, words, pc, state);
        require(end.op == Op::Ret && words[1] == item.expected && state.executed == 2,
                "wide shift, mixed native subtraction and unsigned remainder");
    }
    const auto code = encode(fixture(2, 0, 2, false, {
        {Op::RemUn64, 0, 0, 1, 9}, {Op::Ret, 0, 0, 0, 10}
    }));
    Execution state{2};
    uint32_t pc = 0;
    uint64_t words[] = {sign, 0};
    try {
        resume(code, words, pc, state);
        require(false, "invalid nonzero proof accepted");
    } catch (const Failure& error) {
        require(error.code == Error::InternalError && error.steps == 1 && error.il_offset == 9 &&
                words[0] == sign, "invalid proof cannot execute native remainder or write");
    }
}

void checked_arithmetic() {
    for (const Kind kind : {Kind::I32, Kind::I64, Kind::NativeInt}) {
        const unsigned width = kind == Kind::I32 ? 32u :
            (kind == Kind::I64 ? 64u : static_cast<unsigned>(sizeof(std::uintptr_t) * 8));
        const uint64_t minimum = uint64_t{1} << (width - 1);
        const uint64_t maximum = minimum - 1;
        const uint64_t negative_one = minimum | maximum;
        struct Case { ManagedOp op; uint64_t a, b, value; bool overflow; };
        const Case edges[] = {
            {ManagedOp::AddOvf, maximum, 1, 0, true}, {ManagedOp::AddOvf, minimum, negative_one, 0, true},
            {ManagedOp::AddOvf, minimum, maximum, negative_one, false},
            {ManagedOp::SubOvf, minimum, 1, 0, true}, {ManagedOp::SubOvf, maximum, negative_one, 0, true},
            {ManagedOp::SubOvf, minimum, minimum, 0, false},
            {ManagedOp::MulOvf, minimum, negative_one, 0, true},
            {ManagedOp::MulOvf, minimum, 1, minimum, false}, {ManagedOp::MulOvf, minimum, 0, 0, false},
            {ManagedOp::MulOvf, minimum / 2, 2, 0, true},
            {ManagedOp::MulOvf, minimum + minimum / 2, 2, minimum, false},
            {ManagedOp::MulOvf, negative_one, negative_one, 1, false}
        };
        for (const auto& edge : edges) {
            const auto result = checked_integer(edge.op, kind, edge.a, edge.b);
            require(result.overflow == edge.overflow && (edge.overflow || result.bits == edge.value),
                    "signed checked arithmetic");
        }
    }
}

void exceptional_handoff() {
    auto method = fixture(2, 0, 2, false, {
        {Op::Managed, 0, 0, 2, 2}, {Op::Ret, 0, 0, 0, 3},
        {Op::Managed, 0, 1, 0, 4}
    });
    ManagedSite arithmetic{};
    arithmetic.op = ManagedOp::AddOvf;
    arithmetic.count = 2;
    arithmetic.il_offset = 2;
    arithmetic.result.kind = Kind::I32;
    ManagedSite cleanup{};
    cleanup.op = ManagedOp::EndFinally;
    cleanup.il_offset = 4;
    method.sites = {arithmetic, cleanup};
    const auto code = encode(method);
    uint64_t words[2] = {INT32_MAX, 1};
    uint32_t pc = 0;
    Execution state{2};
    const auto at_add = resume(code, words, pc, state);
    require(at_add.op == Op::Managed && pc == 0 && state.executed == 1 && state.il_offset == 2,
            "checked arithmetic site charged once");
    const auto& site = code.sites.at(at_add.y);
    const auto result = checked_integer(site.op, site.result.kind, words[0], words[1]);
    require(result.overflow && words[0] == INT32_MAX, "overflow leaves aliased result uncommitted");
    // Simulate only the VM's choice of continuation. The dispatch algorithm
    // itself is tested by the VM, not by this slot backend fixture.
    pc = novaclr::interp::pc_for_il(code, 4);
    const auto at_cleanup = resume(code, words, pc, state);
    require(at_cleanup.op == Op::Managed && code.sites.at(at_cleanup.y).op == ManagedOp::EndFinally &&
            state.il_offset == 4 && state.executed == 2 && pc == 2, "cleanup leaves PC with driver");
}

void cooperative_poll() {
    const auto code = encode(fixture(0, 0, 1, false, {
        {Op::ConstI32, 0, 4, 0, 0}, {Op::Neg, 0, 0, 0, 5}, {Op::Ret, 0, 0, 0, 6}
    }));
    for (const unsigned limit : {1u, 2u}) {
        Trace trace;
        unsigned polls = 0;
        Execution state{limit};
        state.method = 9;
        state.user = &trace;
        state.trace = &Trace::observe;
        state.safepoint_context = &polls;
        state.safepoint = [](void* context, uint32_t method, uint32_t pc, uint32_t il) {
            ++*static_cast<unsigned*>(context);
            if (method == 9 && pc == 1 && il == 5) {
                throw Failure{Error::WrongState, "cooperative stop"};
            }
        };
        uint32_t pc = 0;
        uint64_t word = 0;
        try {
            resume(code, &word, pc, state);
            require(false, "missing cooperative refusal");
        } catch (const Failure& failure) {
            require(failure.code == (limit == 1 ? Error::LimitExceeded : Error::WrongState) &&
                    failure.il_offset == 5 && failure.steps == 1 && pc == 1, "budget before poll");
            require(word == 4 && polls == limit && trace.count == 1 &&
                    state.remaining == limit - 1, "refusal before charge, trace and write");
        }
    }
}

void successor_handoffs() {
    using novaclr::unknown_offset;
    for (const auto op : {Op::Ret, Op::RetVoid, Op::Call, Op::LoadStatic, Op::StoreStatic, Op::Managed}) {
        require(branch_successor({op, 0, 0, 0, 7}, nullptr) == unknown_offset, "VM owns continuation");
    }
    require(branch_successor({Op::Br, 0, 0, 3, 7}, nullptr) == 3, "backedge");
    const uint64_t words[] = {0, UINT64_C(1) << 32};
    require(branch_successor({Op::Brtrue, 1, 0, 3, 7}, words) == 3 &&
            branch_successor({Op::Beq, 0, 1, 3, 7}, words) == 7 &&
            branch_successor({Op::BgeUn, 0, 1, 3, 7}, words) == 7, "upper bits affect selection");
    require(branch_successor({Op::RemUn64, 1, 1, 0, 7}, words) == 7 &&
            branch_successor({Op::ConstI64, 1, 0, 0, 7}, words) == 7 &&
            words[1] == (UINT64_C(1) << 32), "no speculative arithmetic, fault or store");
}

}  // namespace

int main() {
    arithmetic();
    branches();
    budgets();
    wide_slots();
    rejected_entry();
    vm_handoffs();
    word_widths();
    signed_wide_branches();
    wide_integer_operations();
    checked_arithmetic();
    exceptional_handoff();
    cooperative_poll();
    successor_handoffs();
    std::puts("slot machine: arithmetic, branches, budget prefixes, wide records and checked VM handoffs passed");
    return 0;
}
