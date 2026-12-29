#include "interp/execute.h"

#include "gc/heap.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>

namespace {

using novaclr::interp::execute;
using novaclr::interp::Options;
using novaclr::ir::compile;
using novaclr::ir::Optimization;
using novaclr::metadata::Image;
using novaclr::metadata::Method;

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "%s failed at line %d: %s\n", __func__, __LINE__, #expr); \
        return false; \
    } \
} while (0)

constexpr Optimization modes[] = {
    Optimization::None, Optimization::CopyPropagation, Optimization::RedundantConstants
};

// Hand-assembled CIL in MethodDef row order. Tests enter through the verifier,
// without depending on a particular compiler's IL optimizations.
void add_method(Image& image, std::initializer_list<uint8_t> il, uint32_t parameters = 2) {
    Method method;
    method.type = "Test";
    method.name = "F" + std::to_string(image.methods.size());
    method.signature = parameters ? "i32(i32,i32)" : "i32()";
    method.parameter_count = parameters;
    method.token = 0x06000001u + static_cast<uint32_t>(image.methods.size());
    method.flags = 0x16;  // public static
    method.max_stack = 8;
    method.supported = true;
    method.il_offset = image.bytes.size();
    method.il_size = il.size();
    image.bytes.insert(image.bytes.end(), il);
    image.methods.push_back(method);
}

bool test_scalar_ops() {
    struct Case {
        uint8_t opcode;
        int32_t a, b, expected;
    };
    // CIL add through shr.un. Division truncates toward zero.
    const Case cases[] = {
        {0x58, INT32_MAX, 1, INT32_MIN}, {0x59, INT32_MIN, 1, INT32_MAX},
        {0x5a, INT32_MIN, 2, 0}, {0x5b, -17, 3, -5}, {0x5c, -1, 2, INT32_MAX},
        {0x5d, -17, 3, -2}, {0x5e, -1, 2, 1}, {0x5f, -2, 3, 2},
        {0x60, INT32_MIN, 1, INT32_MIN + 1}, {0x61, -1, INT32_MIN, INT32_MAX},
        {0x62, 1, -1, INT32_MIN}, {0x63, -3, 33, -2}, {0x63, -3, 32, -3},
        {0x64, -1, 1, INT32_MAX}
    };
    for (const auto& item : cases) {
        Image image;
        add_method(image, {2, 3, item.opcode, 0x2a});
        const int32_t args[] = {item.a, item.b};
        for (auto mode : modes) {
            const auto program = compile(image, image.methods[0], mode);
            const auto result = execute(program, args, 2);
            CHECK(result.status == 0 && result.value == item.expected && result.steps == 4);
        }
    }
    for (uint8_t op = 0x5b; op <= 0x5e; ++op) {
        Image image;
        add_method(image, {2, 3, op, 0x2a});
        const auto program = compile(image, image.methods[0]);
        const int32_t zero[] = {1, 0};
        const auto fault = execute(program, zero, 2);
        CHECK(fault.status == 6 && fault.il_offset == 2);
        CHECK(std::strcmp(fault.reason, "System.DivideByZeroException") == 0);
        const int32_t overflow[] = {INT32_MIN, -1};
        const auto result = execute(program, overflow, 2);
        if (op == 0x5b || op == 0x5d) {
            CHECK(result.status == 6 && result.il_offset == 2);
            CHECK(std::strcmp(result.reason, "System.OverflowException") == 0);
        } else {
            CHECK(result.status == 0 && result.value == (op == 0x5c ? 0 : INT32_MIN));
        }
    }
    return true;
}

bool test_wide_arithmetic_join() {
    // Fold the high and low words of 0x200000005 op rhs. Both branches
    // start from the same I4 -1. Only the longer arm sign-extends it.
    constexpr int32_t overflow = INT32_MIN;
    struct Case {
        uint8_t opcode;
        int32_t sign, zero;
    };
    constexpr Case cases[] = {
        {0x58, 6, 7}, {0x59, 4, 7}, {0x5a, 6, -7}, {0x5b, 6, 2}, {0x5c, 0, 2},
        {0x5d, 0, 7}, {0x5e, 7, 7}, {0x5f, 7, 5}, {0x60, 0, -3}, {0x61, 7, -8},
        {0xd6, 6, 7}, {0xd7, overflow, 7}, {0xd8, 6, overflow},
        {0xd9, overflow, overflow}, {0xda, 4, 7}, {0xdb, overflow, 7}
    };
    for (const auto& item : cases) {
        Image image;
        add_method(image, {0x21, 5, 0, 0, 0, 2, 0, 0, 0,
                           0x02, 0x2c, 6, 0x2b, 0, 0x03, 0x6a, 0x2b, 2, 0x03, 0x6e,
                           item.opcode, 0x25, 0x1f, 32, 0x64, 0x61, 0x69, 0x2a});
        for (auto mode : modes) {
            const auto program = compile(image, image.methods.front(), mode);
            for (int32_t arm : {0, 1}) {
                const int32_t args[] = {arm, -1};
                const auto result = execute(program, args, 2);
                const auto expected = arm ? item.sign : item.zero;
                if (expected == overflow) {
                    CHECK(result.status == 6 && result.il_offset == 20 && result.reason);
                    CHECK(std::strcmp(result.reason, "System.OverflowException") == 0);
                } else {
                    CHECK(!result.status && result.value == expected);
                }
                if (item.opcode >= 0x5b && item.opcode <= 0x5e) {
                    const int32_t zero[] = {arm, 0};
                    const auto fault = execute(program, zero, 2);
                    CHECK(fault.status == 6 && fault.il_offset == 20 && fault.reason);
                    CHECK(std::strcmp(fault.reason, "System.DivideByZeroException") == 0);
                }
            }
        }
    }
    return true;
}

bool test_selected_shift() {
    // The unsigned arm reaches the count calculation first. The longer
    // signed arm must update the shift's left operand after lowering.
    struct Case {
        int32_t selector, left, arithmetic, logical;
    };
    constexpr Case cases[] = {
        {0, 0, 0, 0}, {1, -1, -1, INT32_MAX}, {32, -1, -1, 0},
        {-1, INT32_MIN, -1, 0}, {64, -1, -1, -1}
    };
    for (uint8_t op = 0x62; op <= 0x64; ++op) {
        Image image;
        add_method(image, {0x02, 0x2c, 6, 0x2b, 0, 0x03, 0x6a, 0x2b, 2, 0x03, 0x6e,
                           0x02, 0x1f, 63, 0x5f, op, 0x1f, 32, 0x64, 0x69, 0x2a});
        for (auto mode : modes) {
            const auto program = compile(image, image.methods.front(), mode);
            for (const auto& item : cases) {
                const int32_t args[] = {item.selector, -1};
                const auto result = execute(program, args, 2);
                const auto expected = op == 0x62 ? item.left : (op == 0x63 ? item.arithmetic : item.logical);
                CHECK(!result.status && result.value == expected);
            }
        }
    }

    // Widening the count to I8 or native int is still invalid.
    for (uint8_t conversion : {uint8_t{0x6a}, uint8_t{0xd3}}) {
        Image image;
        add_method(image, {0x02, 0x2c, 6, 0x2b, 0, 0x03, 0x6a, 0x2b, 2, 0x03, 0x6e,
                           0x02, conversion, 0x63, 0x69, 0x2a});
        for (auto mode : modes) {
            try {
                (void)compile(image, image.methods.front(), mode);
                CHECK(false);
            } catch (const novaclr::ir::Error& error) {
                CHECK(error.status == 5 && error.il_offset == 12);
                CHECK(std::strcmp(error.reason, "incompatible wide operands") == 0);
            }
        }
    }
    return true;
}

bool test_selected_call_operand() {
    // The extra jump delays the sign-extended arm until after the call and
    // add have been lowered. The helper returns -1 or 0, sign-extended by
    // the caller. Only unsigned addition on the zero arm overflows.
    for (auto mode : modes) {
        for (uint8_t op : {uint8_t{0xd6}, uint8_t{0xd7}}) {
            Image image;
            add_method(image, {0x02, 0x2c, 6, 0x2b, 0, 0x03, 0x6a, 0x2b, 2, 0x03, 0x6e,
                               0x02, 0x03, 0x28, 2, 0, 0, 6, 0x6a, op, 0x1f, 32, 0x63, 0x69, 0x2a});
            add_method(image, {0x02, 0x03, 0x58, 0x2a});
            const auto program = compile(image, image.methods.front(), mode);
            for (int32_t arm : {0, 1}) {
                const int32_t args[] = {arm, -1};
                const auto result = execute(program, args, 2);
                if (op == 0xd7 && !arm) {
                    CHECK(result.status == 6 && result.method == &image.methods.front());
                    CHECK(result.il_offset == 19 && result.reason);
                    CHECK(std::strcmp(result.reason, "System.OverflowException") == 0);
                } else {
                    CHECK(!result.status && result.value == -arm);
                }
            }
        }

        // A live I8 cannot supply an I4 argument. A returned I4 or native
        // int cannot act as the second I8 just because a call intervened.
        for (uint8_t step : {uint8_t{0x28}, uint8_t{0x00}, uint8_t{0xd3}}) {
            Image image;
            if (step == 0x28) {
                add_method(image, {0x02, 0x2c, 6, 0x2b, 0, 0x03, 0x6a, 0x2b, 2, 0x03, 0x6e,
                                   0x02, 0x28, 2, 0, 0, 6, 0x2a});
            } else {
                add_method(image, {0x02, 0x2c, 6, 0x2b, 0, 0x03, 0x6a, 0x2b, 2, 0x03, 0x6e,
                                   0x02, 0x03, 0x28, 2, 0, 0, 6, step, 0x58, 0x69, 0x2a});
            }
            add_method(image, {0x02, 0x03, 0x58, 0x2a});
            try {
                (void)compile(image, image.methods.front(), mode);
                CHECK(false);
            } catch (const novaclr::ir::Error& error) {
                CHECK(error.status == 5 && error.token == image.methods.front().token);
                const auto* reason = step == 0x28 ? "unsupported wide conversion consumer" :
                                                   "incompatible wide operands";
                CHECK(error.reason && std::strcmp(error.reason, reason) == 0);
            }
        }
    }
    return true;
}

bool test_wide_negation() {
    // Inspect the high word. Negating the low word alone cannot distinguish
    // conv.i8(-1) from conv.u8(-1), or materialize the borrow from zero.
    Image image;
    add_method(image, {0x02, 0x6a, 0x65, 0x1f, 32, 0x63, 0x69, 0x2a});
    add_method(image, {0x02, 0x6e, 0x65, 0x1f, 32, 0x63, 0x69, 0x2a});
    add_method(image, {0x21, 0, 0, 0, 0, 0, 0, 0, 0x80, 0x65, 0x1f, 32, 0x63, 0x69, 0x2a});
    for (auto mode : modes) {
        const auto signed_input = compile(image, image.methods[0], mode);
        const auto unsigned_input = compile(image, image.methods[1], mode);
        const auto minimum = compile(image, image.methods[2], mode);
        for (int32_t x : {INT32_MIN, -1, 0, 1, INT32_MAX}) {
            const int32_t args[] = {x, 0};
            const auto a = execute(signed_input, args, 2);
            const auto b = execute(unsigned_input, args, 2);
            const auto c = execute(minimum, args, 2);
            CHECK(!a.status && a.steps == 7 && a.value == (x > 0 ? -1 : 0));
            CHECK(!b.status && b.steps == 7 && b.value == (x != 0 ? -1 : 0));
            CHECK(!c.status && c.steps == 6 && c.value == INT32_MIN);
        }
    }
    return true;
}

bool test_signed_and_unsigned_comparisons() {
    // ceq, cgt, cgt.un, clt, clt.un on (-1,1).
    const int32_t args[] = {-1, 1};
    const int32_t comparisons[] = {0, 0, 1, 1, 0};
    for (uint8_t op = 1; op <= 5; ++op) {
        Image image;
        add_method(image, {2, 3, 0xfe, op, 0x2a});
        const auto result = execute(compile(image, image.methods[0]), args, 2);
        CHECK(result.status == 0 && result.value == comparisons[op - 1]);
    }
    // beq.s through blt.un.s. Both paths join with one live stack slot.
    const int32_t branches[] = {0, 0, 0, 1, 1, 1, 1, 1, 0, 0};
    for (uint8_t op = 0x2e; op <= 0x37; ++op) {
        Image image;
        add_method(image, {2, 3, op, 3, 0x16, 0x2b, 1, 0x17, 0x2a});
        for (auto mode : modes) {
            const auto result = execute(compile(image, image.methods[0], mode), args, 2);
            CHECK(result.status == 0 && result.value == branches[op - 0x2e]);
        }
    }
    return true;
}

struct Trace {
    uint32_t calls = 0;
    uint32_t entries = 0;
    bool valid = true;

    static void enter(void* user, const Method& method, uint32_t depth) noexcept {
        auto& trace = *static_cast<Trace*>(user);
        ++trace.entries;
        trace.valid &= depth == trace.entries && method.token == 0x06000000u + depth;
    }

    static void call(void* user, const Method& caller, const novaclr::ir::Instruction& site,
                     const Method& callee) noexcept {
        auto& trace = *static_cast<Trace*>(user);
        ++trace.calls;
        trace.valid &= site.il_offset == 2 && site.immediate == callee.token &&
                       caller.token == 0x06000000u + trace.calls &&
                       callee.token == caller.token + 1 && callee.signature == caller.signature;
    }
};

bool test_nested_calls_first_fault_and_recovery() {
    Image image;
    add_method(image, {2, 3, 0x28, 2, 0, 0, 6, 0x2a});
    add_method(image, {2, 3, 0x28, 3, 0, 0, 6, 0x2a});
    // ((x + 2) - 2) / y. Repeated constants and argument moves can be
    // optimized, but each occupies its original step and IL offset.
    add_method(image, {2, 0x18, 0x58, 0x18, 0x59, 3, 0x5b, 0x2a});
    const int32_t good[] = {30, 3};
    const int32_t zero[] = {30, 0};
    const int32_t overflow[] = {INT32_MIN, -1};
    for (auto mode : modes) {
        const auto program = compile(image, image.methods[0], mode);
        const auto& leaf = program.functions.at(2).code;
        CHECK((leaf.at(3).op == novaclr::ir::Op::Nop) == (mode == Optimization::RedundantConstants));
        CHECK((leaf.at(5).op == novaclr::ir::Op::Nop) == (mode == Optimization::CopyPropagation));
        Trace trace;
        Options options;
        options.user = &trace;
        options.on_enter = Trace::enter;
        options.on_call = Trace::call;
        CHECK(execute(program, nullptr, 2, options).status == 2);
        CHECK(execute(program, good, 1, options).status == 2);
        CHECK(trace.entries == 0);
        // Three steps per caller before entry, eight in the leaf, two returns.
        for (uint32_t budget = 0; budget < 16; ++budget) {
            trace = {};
            options.budget = budget;
            const auto result = execute(program, good, 2, options);
            const auto index = budget < 3 || budget == 15 ? 0 : budget < 6 || budget == 14 ? 1 : 2;
            const auto offset = budget < 6 ? budget % 3 : budget < 14 ? budget - 6 : 7;
            CHECK(result.status == 7 && result.steps == budget && result.il_offset == offset);
            CHECK(result.method == &image.methods[index]);
            CHECK(trace.valid && trace.calls == (budget < 3 ? 0u : budget < 6 ? 1u : 2u));
            CHECK(trace.entries == trace.calls + 1);
        }
        options.budget = 16;
        for (const auto* args : {zero, overflow}) {
            trace = {};
            const auto fault = execute(program, args, 2, options);
            CHECK(fault.status == 6 && fault.steps == 13 && fault.il_offset == 6);
            CHECK(fault.method == &image.methods[2]);
            CHECK(std::strcmp(fault.reason, args == zero ? "System.DivideByZeroException"
                                                        : "System.OverflowException") == 0);
            CHECK(trace.valid && trace.calls == 2 && trace.entries == 3);
        }
        trace = {};
        options.max_depth = 2;
        const auto limit = execute(program, good, 2, options);
        CHECK(limit.status == 7 && limit.steps == 6 && limit.il_offset == 2);
        CHECK(limit.method == &image.methods[1] && trace.calls == 1 && trace.entries == 2);
        trace = {};
        options.max_depth = 3;
        const auto success = execute(program, good, 2, options);
        CHECK(success.status == 0 && success.steps == 16 && success.value == 10);
        CHECK(trace.valid && trace.calls == 2 && trace.entries == 3);
    }
    return true;
}

bool test_backedges_and_recursion_are_bounded() {
    Image image;
    add_method(image, {0x00, 0x2b, 0xfd}, 0);  // nop; br.s IL_0000
    add_method(image, {0x28, 2, 0, 0, 6, 0x2a}, 0);  // recursive call
    Options options;
    options.budget = 101;
    options.max_depth = UINT32_MAX;
    for (auto mode : modes) {
        const auto loop = execute(compile(image, image.methods[0], mode), nullptr, 0, options);
        CHECK(loop.status == 7 && loop.steps == 101 && loop.il_offset == 1);
        const auto depth = execute(compile(image, image.methods[1], mode), nullptr, 0, options);
        CHECK(depth.status == 7 && depth.steps == novaclr::interp::depth_limit);
        CHECK(depth.method == &image.methods[1] && depth.il_offset == 0);
    }
    return true;
}

struct Polls {
    uint32_t calls = 0;
    uint32_t edges = 0;
    bool valid = true;
    novaclr::gc::Heap* heap = nullptr;

    static void observe(void* user, const Method& source, const novaclr::ir::Instruction& site,
                        uint32_t depth) noexcept {
        auto& polls = *static_cast<Polls*>(user);
        if (site.op == novaclr::ir::Op::Call) {
            polls.valid &= depth == 1 && source.token == 0x06000001 && site.il_offset == 2 &&
                           site.immediate == 0x06000002 && !polls.edges;
            ++polls.calls;
            return;
        }
        polls.valid &= depth == 2 && source.token == 0x06000002 && polls.calls == 1 &&
                       site.op == novaclr::ir::Op::Bgt && site.il_offset == 9;
        if (++polls.edges == 1 && polls.heap) {
            polls.valid &= polls.heap->frame_depth() == 1 && polls.heap->collect() &&
                           polls.heap->live_count() == 1;
        }
    }
};

bool test_taken_backedges_and_call_safepoints() {
    Image image;
    add_method(image, {2, 3, 0x28, 2, 0, 0, 6, 0x2a});
    // Jump forward to the condition, decrement arg0 while positive, return arg1.
    add_method(image, {0x2b, 5, 2, 0x17, 0x59, 0x10, 0, 2, 0x16, 0x30, 0xf7, 3, 0x2a});
    add_method(image, {0x2b, 0xfe}, 0); // Self jump is also a backedge.
    const int32_t args[] = {2, 42};
    for (auto mode : modes) {
        const auto program = compile(image, image.methods[0], mode);
        // Steps 3, 7 and 14 commit the call and two taken edges. Step 4 is
        // forward and step 21 tests the backward condition without taking it.
        for (uint64_t budget = 0; budget <= 24; ++budget) {
            Options options;
            options.budget = budget;
            const auto baseline = execute(program, args, 2, options);
            Polls polls;
            options.user = &polls;
            options.on_safepoint = Polls::observe;
            const auto result = execute(program, args, 2, options);
            CHECK(result.steps == budget && result.steps == baseline.steps);
            CHECK(result.status == baseline.status && result.status == (budget < 24 ? 7 : 0));
            CHECK(result.method == baseline.method && result.il_offset == baseline.il_offset);
            CHECK(result.value == baseline.value && (budget < 24 || result.value == 42));
            CHECK(polls.valid && polls.calls == (budget >= 3 ? 1u : 0u));
            CHECK(polls.edges == (budget < 7 ? 0u : budget < 14 ? 1u : 2u));
        }

        Polls polls;
        Options options;
        options.user = &polls;
        options.on_safepoint = Polls::observe;
        options.max_depth = 1;
        const auto rejected = execute(program, args, 2, options);
        CHECK(rejected.status == 7 && rejected.steps == 3 && !polls.calls && !polls.edges);
        options.max_depth = 2;
        novaclr::gc::Heap heap;
        polls.heap = &heap;
        const auto kept = heap.allocate(4);
        const auto discarded = heap.allocate(4);
        CHECK(kept && discarded && heap.write_i32(kept, 0, 123));
        {
            // Scalar frames carry no references. This outer frame supplies
            // the only registered root through a nested backedge collection.
            novaclr::gc::Frame outer(heap, 1);
            CHECK(outer.valid() && outer.set(0, kept));
            const auto result = execute(program, args, 2, options);
            CHECK(result.status == 0 && result.value == 42 && result.steps == 24);
            CHECK(polls.valid && polls.calls == 1 && polls.edges == 2);
            CHECK(heap.stats().full == 1 && !heap.alive(discarded) && heap.frame_depth() == 1);
            int32_t payload = 0;
            CHECK(heap.read_i32(kept, 0, payload) && payload == 123);
        }
        CHECK(heap.frame_depth() == 0 && heap.collect() && !heap.alive(kept));

        uint32_t self = 0;
        options.user = &self;
        options.budget = 11;
        options.on_safepoint = [](void* user, const Method&, const novaclr::ir::Instruction& site,
                                  uint32_t depth) noexcept {
            if (site.op == novaclr::ir::Op::Br && !site.il_offset && !site.target && depth == 1) {
                ++*static_cast<uint32_t*>(user);
            }
        };
        const auto spin = execute(compile(image, image.methods[2], mode), nullptr, 0, options);
        CHECK(spin.status == 7 && spin.steps == 11 && self == 11);
    }
    return true;
}

bool test_large_frame_initialization_and_limit() {
    Image image;
    add_method(image, {0x11, 31, 0x2a}, 0);  // ldloc.s 31; ret
    auto& method = image.methods[0];
    method.local_count = 32;
    method.init_locals = true;
    const auto large = execute(compile(image, method), nullptr, 0);
    CHECK(large.status == 0 && large.value == 0 && large.steps == 2);
    method.local_count = 65536;
    const auto limit = execute(compile(image, method), nullptr, 0);
    CHECK(limit.status == 7 && limit.steps == 0 && limit.method == &method);
    return true;
}

bool test_throwing_backend_does_not_replay() {
    Image image;
    add_method(image, {0x16, 0x2a}, 0);
    const auto program = compile(image, image.methods[0]);
    uint32_t effects = 0;
    Options options;
    options.user = &effects;
    options.select = [](void*, const novaclr::ir::Program&, uint32_t) -> novaclr::interp::Entry {
        return [](novaclr::interp::Frame& frame) -> int32_t {
            if (!frame.step(0)) {
                return 7;
            }
            ++*static_cast<uint32_t*>(frame.user);
            throw 1;
        };
    };
    const auto failure = execute(program, nullptr, 0, options);
    CHECK(failure.status == 6 && failure.steps == 1 && effects == 1);
    CHECK(failure.method == &image.methods[0] && failure.il_offset == 0);
    CHECK(execute(program, nullptr, 0).status == 0 && effects == 1);

    auto forged = program;
    forged.linked = true;
    const auto rejected = execute(forged, nullptr, 0, options);
    CHECK(rejected.status == 6 && !rejected.steps && effects == 1);
    CHECK(rejected.reason && !std::strcmp(rejected.reason, "inconsistent verified frame"));

    // A genuine linked plan must ignore the single-image backend selector.
    novaclr::ir::Linker linker;
    linker.resolve = [](void*, const Image&, uint32_t, const novaclr::metadata::MemberIdentity&,
                        const Image*&, const Method*&) -> int32_t { return 4; };
    const auto linked = novaclr::ir::compile_linked(image, image.methods[0], linker);
    CHECK(linked.linked && linked.owns_frame(0));
    const auto safe = execute(linked, nullptr, 0, options);
    CHECK(safe.status == 0 && safe.steps == 2 && safe.value == 0 && effects == 1);
    return true;
}

}  // namespace

int main() {
    try {
        if (!test_scalar_ops() || !test_wide_arithmetic_join() || !test_selected_shift() ||
            !test_selected_call_operand() || !test_wide_negation() ||
            !test_signed_and_unsigned_comparisons() ||
            !test_nested_calls_first_fault_and_recovery() ||
            !test_backedges_and_recursion_are_bounded() ||
            !test_taken_backedges_and_call_safepoints() ||
            !test_large_frame_initialization_and_limit() ||
            !test_throwing_backend_does_not_replay()) {
            return 1;
        }
    } catch (const novaclr::ir::Error& error) {
        std::fprintf(stderr, "IR error %d at token %08x IL_%04x: %s\n",
                     error.status, error.token, error.il_offset, error.reason);
        return 1;
    }
    std::puts("TASK-004 interpreter scalar, calls, budgets and first faults OK");
    return 0;
}
