#include "runtime/call_driver.h"

#include "base/kernel.h"
#include "interp/slot_machine.h"
#include "metadata/cli_image.h"
#include "prepare/call_plan.h"
#include "types/binding.h"
#include "types/instantiation.h"
#include "vm/static_state.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <vector>

namespace {

using namespace novaclr;
using ir::Op;
using runtime::compile_calls;
using runtime::invoke_calls;

void check(bool condition, int line) {
    if (!condition) {
        std::fprintf(stderr, "call_driver_test failed at line %d\n", line);
        std::exit(1);
    }
}

#define CHECK(condition) check((condition), __LINE__)

template<class F>
Failure rejected(Error code, F action) {
    try {
        action();
    } catch (const Failure& failure) {
        CHECK(failure.code == code);
        return failure;
    }
    std::fputs("unexpected call success\n", stderr);
    std::exit(1);
}

struct Trace {
    std::array<std::uint32_t, 128> methods{};
    std::size_t count = 0;

    static void append(void* user, std::uint32_t method, std::uint32_t, std::uint32_t) noexcept {
        auto& trace = *static_cast<Trace*>(user);
        if (trace.count < trace.methods.size()) {
            trace.methods[trace.count] = method;
        }
        ++trace.count;
    }
};

void test_fixture(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = file.tellg();
    CHECK(length > 0 && length <= UINT32_MAX);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(bytes.data()), length);
    CHECK(file.good());
    metadata::CliImage image({bytes.data(), static_cast<std::uint32_t>(bytes.size())});
    bytes.clear();
    const types::BindingScope scope({&image});
    types::InstantiationTable types(scope);
    const auto entry = types.entry({0, image.resolve_i32("Nova.Tests.KernelCases", "Statics", "i32(i32)")});
    const auto plan = prepare::plan_calls(types, entry);
    const std::int32_t arg = 0;
    vm::StaticState state;
    runtime::CallStatus report;
    {
        const auto program = compile_calls(plan, state);
        CHECK(runtime::retained_bytes(program) > 0);
        interp::Execution execution{1000};
        Trace trace;
        execution.user = &trace;
        execution.method_trace = Trace::append;
        CHECK(invoke_calls(program, state, &arg, 1, execution, {}, &report) == 112);
        CHECK(report.peak_depth == 2 && report.wrote_statics && !report.faulted);
        CHECK(trace.count == execution.executed && execution.remaining + trace.count == 1000);
        CHECK(trace.count <= trace.methods.size());
        std::vector<std::uint32_t> sequence;
        for (std::size_t i = 0; i < trace.count; ++i) {
            if (sequence.empty() || trace.methods[i] != sequence.back()) {
                sequence.push_back(trace.methods[i]);
            }
        }
        CHECK(sequence.size() == 7 && sequence[0] == entry && sequence[6] == entry);
        CHECK(sequence[1] == sequence[5] && sequence[1] != sequence[3]);
        CHECK(program.method(sequence[1]).token == program.method(sequence[3]).token);
    }
    // Re-encoding the same closure cannot reset the two generic statics.
    const auto program = compile_calls(plan, state);
    interp::Execution second{1000};
    CHECK(invoke_calls(program, state, &arg, 1, second) == 324);
    vm::StaticState fresh;
    interp::Execution third{1000};
    rejected(Error::WrongState, [&] { invoke_calls(program, fresh, &arg, 1, third); });
    CHECK(third.executed == 0);
    CHECK(invoke_calls(compile_calls(plan, fresh), fresh, &arg, 1, third) == 112);
    const auto wrap = types.entry({0, image.resolve_i32("Nova.Tests.KernelCases", "Wrap", "i32(i32)")});
    const auto wrap_program = compile_calls(prepare::plan_calls(types, wrap), state);
    const std::int32_t max = INT32_MAX;
    interp::Execution wrapped{100};
    CHECK(invoke_calls(wrap_program, state, &max, 1, wrapped) == INT32_MIN);
    std::printf("KernelCases Statics 112/324/112, %llu steps per repeated call\n",
                static_cast<unsigned long long>(second.executed));
}

// Hand-checked frame contracts isolate the dispatch protocol from metadata.
prepare::PlannedMethod method(std::uint32_t id, std::uint32_t owner, bool result,
                              std::uint32_t slots, std::initializer_list<ir::Instruction> body) {
    prepare::PlannedMethod row{id, owner, {0, 0x06000000u | id}, {}};
    row.checked.slot_count = slots;
    row.checked.returns_value = result;
    row.checked.instructions = body;
    return row;
}

prepare::CallPlan make_plan(types::MethodId entry, std::vector<prepare::PlannedType> types,
                            std::vector<prepare::PlannedField> fields,
                            std::vector<prepare::PlannedMethod> methods) {
    prepare::CallPlan plan{};
    plan.entry = entry;
    plan.types = std::move(types);
    plan.fields = std::move(fields);
    plan.methods = std::move(methods);
    return plan;
}

prepare::CallPlan initializers() {
    return make_plan(10,
            {{1, 0, 55, false}, {2, 1, 80, false}, {3, 1, 77, true}},
            {{6, 2}, {8, 3}, {2, 1}},
            {
                method(10, 2, true, 2, {{Op::Call, 0, 9, 0, 0}, {Op::LoadStatic, 1, 6, 0, 5},
                                        {Op::Add, 0, 0, 1, 10}, {Op::Ret, 0, 0, 0, 11}}),
                method(55, 1, false, 1, {{Op::ConstI32, 0, 7, 0, 0}, {Op::StoreStatic, 0, 2, 0, 1},
                                         {Op::RetVoid, 0, 0, 0, 6}}),
                method(80, 2, false, 0, {{Op::Call, 0, 7, 0, 0}, {Op::RetVoid, 0, 0, 0, 5}}),
                method(7, 2, false, 2, {{Op::LoadStatic, 0, 6, 0, 0}, {Op::ConstI32, 1, 1, 0, 5},
                                        {Op::Add, 0, 0, 1, 6}, {Op::StoreStatic, 0, 6, 0, 7},
                                        {Op::RetVoid, 0, 0, 0, 12}}),
                method(9, 3, true, 1, {{Op::LoadStatic, 0, 8, 0, 0}, {Op::Ret, 0, 0, 0, 5}}),
                method(77, 3, false, 1, {{Op::ConstI32, 0, 40, 0, 0}, {Op::StoreStatic, 0, 8, 0, 2},
                                         {Op::RetVoid, 0, 0, 0, 7}}),
            });
}

void test_closed_frame_width() {
    const auto plan = make_plan(20, {{1, 0, 0, false}}, {},
        {method(20, 1, true, 1, {{Op::Call, 0, 21, 0, 0}, {Op::Ret, 0, 0, 0, 5}}),
         method(21, 1, true, 4, {{Op::ConstI32, 3, 42, 0, 0}, {Op::Ret, 3, 0, 0, 2}})});
    vm::StaticState state;
    const auto program = compile_calls(plan, state);
    CHECK(program.max_frame_slots() == 4);
    runtime::CallStatus report;
    for (const auto slots : {5u, 65536u}) {
        interp::Execution ledger{4};
        CHECK(invoke_calls(program, state, nullptr, 0, ledger, {2, slots}, &report) == 42);
        CHECK(!ledger.remaining && report.peak_depth == 2 && report.peak_slots == 5);
    }
    for (const auto limits : {runtime::CallLimits{2, 4}, runtime::CallLimits{1, 5}}) {
        interp::Execution ledger{4};
        const auto failure = rejected(Error::LimitExceeded, [&] {
            invoke_calls(program, state, nullptr, 0, ledger, limits, &report);
        });
        CHECK(failure.steps == 1 && failure.token == program.entry().token && failure.il_offset == 0);
    }
}

void test_initialization_and_budget() {
    vm::StaticState state;
    auto plan = initializers();
    const auto program = compile_calls(plan, state);
    rejected(Error::WrongState, [&] { state.load(1, 2); });
    runtime::CallStatus report;
    // Reject a bad shared ledger before begin() changes any owner to Running.
    interp::Execution overflow{19, UINT64_MAX - 18};
    const auto invalid = rejected(Error::InternalError, [&] {
        invoke_calls(program, state, nullptr, 0, overflow, {}, &report);
    });
    CHECK(!report.faulted && !report.wrote_statics && !report.started_initializer && !report.peak_depth);
    CHECK(invalid.image_index == program.entry().image && invalid.token == program.entry().token &&
          invalid.il_offset == unknown_offset && invalid.steps == UINT64_MAX - 18);
    CHECK(overflow.executed == invalid.steps && overflow.remaining == 19);
    interp::Execution empty{0};
    const auto exhausted = rejected(Error::LimitExceeded, [&] {
        invoke_calls(program, state, nullptr, 0, empty, {}, &report);
    });
    CHECK(exhausted.image_index == program.entry().image && exhausted.token == program.entry().token);
    CHECK(!report.faulted && !report.started_initializer);
    Trace trace;
    interp::Execution execution{19, UINT64_MAX - 19};
    execution.user = &trace;
    execution.method_trace = Trace::append;
    CHECK(invoke_calls(program, state, nullptr, 0, execution, {}, &report) == 41);
    CHECK(report.started_initializer && report.wrote_statics && report.peak_depth == 3);
    CHECK(execution.remaining == 0 && execution.executed == UINT64_MAX && trace.count == 19);
    constexpr std::uint32_t expected[]{55,55,55,80,7,7,7,7,7,80,10,9,77,77,77,9,10,10,10};
    for (std::size_t i = 0; i < trace.count; ++i) {
        CHECK(trace.methods[i] == expected[i]);
    }
    interp::Execution warm{6};
    CHECK(invoke_calls(program, state, nullptr, 0, warm, {}, &report) == 41);
    CHECK(warm.remaining == 0 && !report.wrote_statics && !report.started_initializer);
    CHECK(state.load(1, 2) == 7 && state.load(2, 6) == 1 && state.load(3, 8) == 40);

    vm::StaticState cold;
    const auto interrupted = compile_calls(plan, cold);
    interp::Execution limited{14};
    const auto failure = rejected(Error::LimitExceeded, [&] {
        invoke_calls(interrupted, cold, nullptr, 0, limited, {}, &report);
    });
    CHECK(failure.token == (0x06000000u | 77) && failure.il_offset == 7 && failure.steps == 14);
    CHECK(report.faulted && report.wrote_statics);
    interp::Execution later{100};
    const auto stopped = rejected(Error::LimitExceeded, [&] {
        invoke_calls(interrupted, cold, nullptr, 0, later);
    });
    CHECK(later.executed == 0 && stopped.steps == 14 && stopped.token == failure.token);
    vm::StaticState shallow;
    interp::Execution no_room{99};
    rejected(Error::LimitExceeded, [&] {
        invoke_calls(compile_calls(plan, shallow), shallow, nullptr, 0, no_room, {1, 4}, &report);
    });
    CHECK(report.started_initializer && report.faulted && no_room.executed == 0);
}

void test_preflight_and_pure_recursion() {
    auto bad = initializers();
    bad.methods.front().checked.instructions.front().z = 1;
    vm::StaticState state;
    const auto shape = rejected(Error::InternalError, [&] { compile_calls(bad, state); });
    CHECK(shape.token == 0x0600000a && shape.il_offset == 0 && state.retained_bytes() == 0);
    bad = initializers();
    bad.methods.pop_back();
    rejected(Error::InternalError, [&] { compile_calls(bad, state); });
    CHECK(state.retained_bytes() == 0);

    // Unused BeforeFieldInit initializer 82 has no executable body here.
    const auto loop = make_plan(9, {{1, 0, 82, true}}, {},
        {method(9, 1, true, 1, {{Op::Call, 0, 9, 0, 17}, {Op::Ret, 0, 0, 0, 22}})});
    const auto program = compile_calls(loop, state);
    runtime::CallStatus report;
    interp::Execution bounded{128};
    const auto overflow = rejected(Error::LimitExceeded, [&] {
        invoke_calls(program, state, nullptr, 0, bounded, {32, 32}, &report);
    });
    CHECK(!report.faulted && !report.started_initializer && report.peak_depth == 32);
    CHECK(overflow.steps == 32 && overflow.il_offset == 17 && overflow.token == 0x06000009);
    interp::Execution retry{2};
    rejected(Error::LimitExceeded, [&] { invoke_calls(program, state, nullptr, 0, retry); });
    CHECK(retry.executed == 2);
}

void test_write_before_exhaustion() {
    // Two different images deliberately use the same MethodDef token.
    auto plan = make_plan(1, {{1, 0, 0, false}, {2, 0, 0, false}}, {{1, 2}},
        {method(1, 1, true, 2, {{Op::Move, 1, 0, 0, 0}, {Op::Call, 1, 2, 1, 1},
                                {Op::Ret, 1, 0, 0, 6}}),
         method(2, 2, true, 1, {{Op::StoreStatic, 0, 1, 0, 3}, {Op::Br, 0, 0, 1, 8}})});
    plan.methods[0].checked.argument_count = 1;
    plan.methods[1].checked.argument_count = 1;
    plan.methods[1].definition = {1, plan.methods[0].definition.token};
    vm::StaticState state;
    const auto program = compile_calls(plan, state);
    const std::int32_t arg = -1;
    runtime::CallStatus report;
    interp::Execution before{2};
    const auto untouched = rejected(Error::LimitExceeded, [&] {
        invoke_calls(program, state, &arg, 1, before, {}, &report);
    });
    CHECK(!report.faulted && !report.wrote_statics && untouched.il_offset == 3);
    CHECK(before.method == 2 && state.load(2, 1) == 0);
    interp::Execution after{12};
    const auto aborted = rejected(Error::LimitExceeded, [&] {
        invoke_calls(program, state, &arg, 1, after, {}, &report);
    });
    CHECK(report.faulted && report.wrote_statics && !report.started_initializer);
    CHECK(aborted.il_offset == 8 && aborted.steps == 12 && aborted.token == program.entry().token);
    CHECK(program.method(after.method).image == 1 && program.entry().image == 0);
    rejected(Error::LimitExceeded, [&] { state.load(2, 1); });
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    try {
        test_closed_frame_width();
        test_initialization_and_budget();
        test_preflight_and_pure_recursion();
        test_write_before_exhaustion();
        test_fixture(argv[1]);
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "call failed %s token %u IL %u\n",
                     failure.reason, failure.token, failure.il_offset);
        return 1;
    }
    std::puts("Call driver OK");
}
