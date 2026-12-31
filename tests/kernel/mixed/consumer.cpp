#include "fixture.h"

#include "interp/slot_machine.h"
#include "runtime/mixed_calls.h"
#include "vm/static_state.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <iterator>
#include <string_view>
#include <tuple>

novaclr::aot::MixedPackage linked(unsigned index);

namespace {

using namespace fixture;
using Index = std::uint32_t;

enum class Mode { Interpreter, Compiled, CompiledRoot, InterpretedRoot };

struct Trace {
    using Point = std::tuple<Index, Index, Index>;
    std::array<Point, 256> points{};
    unsigned count = 0;
    bool overflow = false;
};

void record(void* user, Index method, Index pc, Index offset) noexcept {
    auto& trace = *static_cast<Trace*>(user);
    if (trace.count == trace.points.size()) {
        trace.overflow = true;
        return;
    }
    trace.points[trace.count++] = {method, pc, offset};
}

struct Observed {
    Trace trace;
    std::int32_t result = -101;
    std::uint64_t steps = 0;
    std::uint64_t remaining = 0;
    Index method = 0, offset = unknown_offset, token = 0;
    runtime::CallStatus status;
};

runtime::CallProgram build(types::InstantiationTable& table, Index entry,
                           vm::StaticState& state, Index index, Mode mode) {
    if (mode == Mode::Interpreter) {
        return runtime::compile_calls(prepare::plan_calls(table, entry), state);
    }
    const auto plan = prepare::plan_calls(table, entry);
    std::vector<Index> selected;
    for (const auto& row : plan.methods) {
        if (mode == Mode::Compiled || (row.id == entry) == (mode == Mode::CompiledRoot)) {
            selected.push_back(row.id);
        }
    }
    auto package = linked(index);
    auto& symbols = package.symbols;
    symbols.erase(std::remove_if(symbols.begin(), symbols.end(), [&](const auto& symbol) {
        return std::find(selected.begin(), selected.end(), symbol.method) == selected.end();
    }), symbols.end());
    return runtime::compile_mixed(table, entry, state, selected, package);
}

Observed run(const Inputs& input, Index index, Mode mode, std::uint64_t budget, bool complete) {
    const auto& test = cases[index];
    types::InstantiationTable table(input.scope);
    const auto entry = input.resolve(table, test);
    vm::StaticState state;
    const auto program = build(table, entry, state, index, mode);
    Observed observed;
    interp::Execution execution{budget};
    execution.user = &observed.trace;
    execution.method_trace = record;
    try {
        observed.result = runtime::invoke_calls(program, state, &test.input, 1, execution,
                                                {64, 512}, &observed.status);
        check(complete && observed.result == test.expected, "unexpected scalar result");
    } catch (const Failure& failure) {
        check(!complete && failure.code == Error::LimitExceeded, "wrong rejection");
        check(failure.steps == budget && failure.il_offset == execution.il_offset &&
              failure.token == program.method(execution.method).token, "wrong budget location");
        observed.token = failure.token;
    }
    observed.steps = execution.executed;
    observed.remaining = execution.remaining;
    observed.method = execution.method;
    observed.offset = execution.il_offset;
    check(!observed.trace.overflow && observed.steps == observed.trace.count &&
          observed.steps + observed.remaining == budget, "lost instruction charge");
    if (complete) {
        const auto& status = observed.status;
        const bool compiled = mode != Mode::Interpreter;
        const bool interpreted = mode != Mode::Compiled;
        check((status.compiled_entries != 0) == compiled &&
              (status.interpreted_entries != 0) == interpreted, "wrong backend participation");
        if (status.started_initializer) {
            interp::Execution next{512};
            runtime::CallStatus repeated;
            check(runtime::invoke_calls(program, state, &test.input, 1, next, {64, 512}, &repeated)
                      == test.expected && !repeated.started_initializer, "initializer re-entered");
        }
        if (std::string_view(test.name) == "Pending") {
            const auto writes = table.entry({0, input.client.resolve_i32("Sample.Calls", "Writes", "i32(i32)")});
            const auto read = runtime::compile_calls(prepare::plan_calls(table, writes), state);
            interp::Execution next{512};
            check(runtime::invoke_calls(read, state, &test.input, 1, next, {64, 512}) == 1,
                  "static store replayed across call");
        }
    }
    return observed;
}

void compare(const Observed& a, const Observed& b) {
    check(a.steps == b.steps && a.remaining == b.remaining && a.method == b.method &&
          a.token == b.token && a.result == b.result && a.offset == b.offset &&
          a.trace.points == b.trace.points, "outcome or instruction trace differs");
    const auto& x = a.status;
    const auto& y = b.status;
    check(x.faulted == y.faulted && x.wrote_statics == y.wrote_statics &&
          x.started_initializer == y.started_initializer && x.peak_depth == y.peak_depth &&
          x.peak_slots == y.peak_slots &&
          x.compiled_entries + x.interpreted_entries == y.compiled_entries + y.interpreted_entries,
          "frame, entry count or failure disposition differs");
}

void exercise(const Inputs& input, Index index) {
    const auto baseline = run(input, index, Mode::Interpreter, 512, true);
    const bool nested = linked(index).symbols.size() > 1;
    for (const auto mode : {Mode::Compiled, Mode::CompiledRoot, Mode::InterpretedRoot}) {
        if (mode != Mode::Compiled && !nested) {
            continue;
        }
        const auto actual = run(input, index, mode, 512, true);
        compare(baseline, actual);
        for (std::uint64_t cutoff = 1; cutoff <= baseline.steps; ++cutoff) {
            const bool complete = cutoff == baseline.steps;
            compare(run(input, index, Mode::Interpreter, cutoff, complete),
                    run(input, index, mode, cutoff, complete));
        }
        std::printf("%s result=%d steps=%llu compiled=%llu interpreted=%llu cuts=%llu\n",
                    cases[index].name, actual.result, actual.steps, actual.status.compiled_entries,
                    actual.status.interpreted_entries, baseline.steps);
    }
}

void test_poll(const Inputs& input) {
    for (const auto mode : {Mode::Interpreter, Mode::CompiledRoot, Mode::InterpretedRoot,
                            Mode::Compiled}) {
        types::InstantiationTable table(input.scope);
        const auto entry = input.resolve(table, cases[0]);
        vm::StaticState state;
        const auto program = build(table, entry, state, 0, mode);
        interp::Execution execution{512};
        Index polls = 0;
        execution.safepoint_context = &polls;
        execution.safepoint = [](void* context, Index, Index, Index) {
            if (++*static_cast<Index*>(context) == 4) {
                throw Failure{Error::Unsupported, "poll interrupted"};
            }
        };
        try {
            runtime::invoke_calls(program, state, &cases[0].input, 1, execution);
            check(false, "ignored poll failure");
        } catch (const Failure& failure) {
            check(failure.code == Error::Unsupported && failure.steps == 3 &&
                  failure.il_offset == execution.il_offset && execution.remaining == 509 &&
                  execution.executed == 3 && polls == 4, "poll charged, replayed or obscured");
        }
    }
}

// Each index, offset and return operand is genuine. Only their order is wrong.
enum class Deviation { SkipEntry, CrossCall, RestartCaller, WrongArm };
struct BadTransition {
    Deviation deviation;
    const ir::CheckedMethod* code;
    aot::MixedEntry original;
};
BadTransition trial{};

aot::Action misplaced(std::uint64_t* slots, Index count, Index resume,
                      void* user, aot::Charge charge) noexcept {
    const auto& body = trial.code->instructions;
    if (trial.deviation == Deviation::RestartCaller) {
        return trial.original(slots, count, 0, user, charge);
    }
    if (trial.deviation == Deviation::CrossCall) {
        const auto action = trial.original(slots, count, resume, user, charge);
        if (action.stop != aot::Stop::Call) return action;
    }
    if (trial.deviation == Deviation::WrongArm) {
        // Sum(nonzero) must fall through the initial brfalse.
        charge(user, 0, body[0].il_offset);
        slots[body[0].x] = slots[body[0].y];
        charge(user, 1, body[1].il_offset);
        const Index other = body[1].z;
        charge(user, other, body[other].il_offset);
    }
    const auto last = static_cast<Index>(body.size() - 1);
    const auto& ret = body.back();
    charge(user, last, ret.il_offset);
    return {aot::Stop::Ret, ret.x, ret.y, ret.z, last, ret.il_offset};
}

void reject_bad_transitions(const Inputs& input) {
    for (const auto deviation : {Deviation::SkipEntry, Deviation::CrossCall,
                                 Deviation::RestartCaller, Deviation::WrongArm}) {
        const Index index = deviation == Deviation::WrongArm ? 1 : 0;
        const auto& test = cases[index];
        types::InstantiationTable table(input.scope);
        const auto entry = input.resolve(table, test);
        const auto plan = prepare::plan_calls(table, entry);
        auto package = linked(index);
        std::vector<Index> selected;
        const auto row = std::find_if(plan.methods.begin(), plan.methods.end(),
                                      [&](const auto& method) { return method.id == entry; });
        check(row != plan.methods.end(), "missing entry");
        const auto& body = row->checked.instructions;
        check(body.size() >= 3 && body.front().op == ir::Op::Move && body.back().op == ir::Op::Ret &&
              (index ? body[1].op == ir::Op::Brfalse && body[1].z > 2 && body[1].z < body.size()
                     : body[1].op == ir::Op::Call), "unexpected transition fixture");
        for (auto& symbol : package.symbols) {
            selected.push_back(symbol.method);
            if (symbol.method == entry) {
                trial = {deviation, &row->checked, symbol.entry};
                symbol.entry = misplaced;
            }
        }
        vm::StaticState state;
        const auto program = runtime::compile_mixed(table, entry, state, selected, package);
        runtime::CallStatus status;
        interp::Execution execution{128};
        try {
            runtime::invoke_calls(program, state, &test.input, 1, execution, {}, &status);
            check(false, "accepted inconsistent instruction transition");
        } catch (const Failure& failure) {
            const auto steps = deviation == Deviation::SkipEntry ? 0u :
                               deviation == Deviation::RestartCaller ? 6u : 2u;
            check(failure.code == Error::InternalError && status.faulted &&
                  failure.token == program.entry().token && execution.method == entry &&
                  failure.steps == steps && execution.executed == steps &&
                  execution.remaining == 128 - steps, "invalid transition was charged or replayed");
        }
        trial = {};
    }
}

void reject_bad_packages(const Inputs& input) {
    types::InstantiationTable table(input.scope);
    const auto entry = input.resolve(table, cases[2]); // Cross-image closure.
    const auto plan = prepare::plan_calls(table, entry);
    std::vector<Index> selected;
    for (const auto& row : plan.methods) {
        selected.push_back(row.id);
    }
    vm::StaticState state;
    const auto pristine = state.retained_bytes();
    const auto reject = [&](const auto& package, Error code) {
        try {
            runtime::compile_mixed(table, entry, state, selected, package);
            check(false, "accepted inconsistent static package");
        } catch (const Failure& failure) {
            check(failure.code == code && !failure.steps && state.retained_bytes() == pristine,
                  "failed package left partial state");
        }
    };
    auto bad = linked(2);
    check(bad.proof.images.size() == 2, "provider not covered by manifest");
    auto& provider = bad.proof.images.back();
    std::vector<std::uint8_t> copy(provider.data, provider.data + provider.size);
    copy.back() ^= 1;
    provider.data = copy.data();
    reject(bad, Error::BadImage);
    bad = linked(2);
    ++bad.proof.words.back();
    reject(bad, Error::BadImage);
    bad = linked(2);
    ++bad.protocol;
    reject(bad, Error::Unsupported);
    bad = linked(2);
    ++bad.target;
    reject(bad, Error::Unsupported);
    bad = linked(2);
    bad.symbols.back().entry = nullptr;
    reject(bad, Error::ResolutionFailed);
    bad = linked(2);
    bad.symbols.back() = bad.symbols.front();
    reject(bad, Error::ResolutionFailed);
    bad = linked(2);
    bad.symbols.pop_back();
    reject(bad, Error::ResolutionFailed);
    bad = linked(2);
    ++bad.symbols.back().token;
    reject(bad, Error::ResolutionFailed);
    const auto program = runtime::compile_mixed(table, entry, state, selected, linked(2));
    interp::Execution execution{512};
    check(runtime::invoke_calls(program, state, &cases[2].input, 1, execution) == cases[2].expected,
          "valid recovery failed");
}

}  // namespace

int main() {
    try {
        Inputs input;
        reject_bad_packages(input);
        reject_bad_transitions(input);
        test_poll(input);
        for (Index i = 0; i < std::size(cases); ++i) {
            exercise(input, i);
        }
        std::puts("Mixed scalar package rejection, recovery and budget comparison passed");
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "runtime error: %s token=%u IL=%u\n", failure.reason,
                     failure.token, failure.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
