#include "aot/mixed_manifest.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/mixed_calls.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace {

using namespace novaclr;
using U8 = std::uint8_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using I32 = std::int32_t;

void check(bool ok, const char* msg, int line) {
    if (!ok) {
        std::fprintf(stderr, "managed_poll_budget_test.cpp:%d: %s\n", line, msg);
        std::exit(1);
    }
}

#define CHECK(cond, msg) check((cond), (msg), __LINE__)

std::vector<U8> read_file(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = stream.tellg();
    CHECK(size > 0 && size <= 64 * 1024 * 1024, "invalid file size");
    std::vector<U8> data(static_cast<std::size_t>(size));
    CHECK(static_cast<bool>(stream.seekg(0).read(reinterpret_cast<char*>(data.data()), size)),
          "file read failed");
    return data;
}

Bytes view(const std::vector<U8>& data) {
    return {data.data(), static_cast<U32>(data.size())};
}

// Protocol-3 checked-IR executor mirroring tools/aot/kernel/emit.cpp exactly.
aot::Action execute_checked(const ir::CheckedMethod& method, U64* r, U32 count,
                            U32 resume, void* user, aot::Charge charge) noexcept {
    using aot::Stop;
    using ir::Op;
    constexpr aot::Action invalid{Stop::Invalid, 0, 0, 0, UINT32_MAX, UINT32_MAX};
    if (!charge || count != method.slot_count || (count && !r)) {
        return invalid;
    }
    const auto& code = method.instructions;
    if (resume >= code.size()) {
        return invalid;
    }
    auto u32 = [&](U32 idx) -> U32 { return static_cast<U32>(r[idx]); };
    for (U32 i = resume; i < code.size();) {
        const auto& ins = code[i];
        if (!charge(user, i, ins.il_offset)) {
            return {Stop::Budget, 0, 0, 0, i, ins.il_offset};
        }
        switch (ins.op) {
            case Op::Call: return {Stop::Call, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::LoadStatic: return {Stop::LoadStatic, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::StoreStatic: return {Stop::StoreStatic, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::Ret: return {Stop::Ret, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::RetVoid: return {Stop::RetVoid, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::Managed: return {Stop::Managed, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::Nop: ++i; break;
            case Op::ConstI32: r[ins.x] = ins.y; ++i; break;
            case Op::ConstI64: r[ins.x] = ins.y | (U64{ins.z} << 32); ++i; break;
            case Op::Move: r[ins.x] = u32(ins.y); ++i; break;
            case Op::Move64: r[ins.x] = r[ins.y]; ++i; break;
            case Op::Add: r[ins.x] = static_cast<U32>(u32(ins.y) + u32(ins.z)); ++i; break;
            case Op::Add64: r[ins.x] = r[ins.y] + r[ins.z]; ++i; break;
            case Op::Sub: r[ins.x] = static_cast<U32>(u32(ins.y) - u32(ins.z)); ++i; break;
            case Op::Sub64: r[ins.x] = r[ins.y] - r[ins.z]; ++i; break;
            case Op::Mul: r[ins.x] = static_cast<U32>(u32(ins.y) * u32(ins.z)); ++i; break;
            case Op::Mul64: r[ins.x] = r[ins.y] * r[ins.z]; ++i; break;
            case Op::And: r[ins.x] = u32(ins.y) & u32(ins.z); ++i; break;
            case Op::And64: r[ins.x] = r[ins.y] & r[ins.z]; ++i; break;
            case Op::Or: r[ins.x] = u32(ins.y) | u32(ins.z); ++i; break;
            case Op::Or64: r[ins.x] = r[ins.y] | r[ins.z]; ++i; break;
            case Op::Xor: r[ins.x] = u32(ins.y) ^ u32(ins.z); ++i; break;
            case Op::Xor64: r[ins.x] = r[ins.y] ^ r[ins.z]; ++i; break;
            case Op::Shl: r[ins.x] = static_cast<U32>(u32(ins.y) << (u32(ins.z) & 31u)); ++i; break;
            case Op::Shl64: r[ins.x] = r[ins.y] << (r[ins.z] & 63u); ++i; break;
            case Op::ShrUn: r[ins.x] = u32(ins.y) >> (u32(ins.z) & 31u); ++i; break;
            case Op::ShrUn64: r[ins.x] = r[ins.y] >> (r[ins.z] & 63u); ++i; break;
            case Op::Shr: {
                const U32 a = u32(ins.y);
                const U32 mask = 0u - (a >> 31u);
                r[ins.x] = (((a ^ mask) >> (u32(ins.z) & 31u)) ^ mask);
                ++i;
                break;
            }
            case Op::Shr64: {
                const U64 a = r[ins.y];
                const U64 mask = 0ull - (a >> 63u);
                r[ins.x] = (((a ^ mask) >> (r[ins.z] & 63u)) ^ mask);
                ++i;
                break;
            }
            case Op::AddNativeI32: {
                const U64 delta = ((r[ins.z] & 0xffffffffull) ^ 0x80000000ull) - 0x80000000ull;
                r[ins.x] = r[ins.y] + delta;
                ++i;
                break;
            }
            case Op::SubNativeI32: {
                const U64 delta = ((r[ins.z] & 0xffffffffull) ^ 0x80000000ull) - 0x80000000ull;
                r[ins.x] = r[ins.y] - delta;
                ++i;
                break;
            }
            case Op::RemUn64:
                if (!r[ins.z]) return invalid;
                r[ins.x] = r[ins.y] % r[ins.z];
                ++i;
                break;
            case Op::Neg: r[ins.x] = static_cast<U32>(0u - u32(ins.y)); ++i; break;
            case Op::Neg64: r[ins.x] = 0ull - r[ins.y]; ++i; break;
            case Op::Not: r[ins.x] = static_cast<U32>(~u32(ins.y)); ++i; break;
            case Op::Not64: r[ins.x] = ~r[ins.y]; ++i; break;
            case Op::ConvI4: case Op::ConvU: r[ins.x] = u32(ins.y); ++i; break;
            case Op::ConvU1: r[ins.x] = u32(ins.y) & 0xffu; ++i; break;
            case Op::ConvU2: r[ins.x] = u32(ins.y) & 0xffffu; ++i; break;
            case Op::ConvI1: r[ins.x] = static_cast<U32>(((u32(ins.y) & 0xffu) ^ 0x80u) - 0x80u); ++i; break;
            case Op::ConvI2: r[ins.x] = static_cast<U32>(((u32(ins.y) & 0xffffu) ^ 0x8000u) - 0x8000u); ++i; break;
            case Op::ConvI:
                r[ins.x] = static_cast<U64>(u32(ins.y) ^ 0x80000000u) - 0x80000000ull;
                ++i;
                break;
            case Op::Ceq: r[ins.x] = (r[ins.y] == r[ins.z]) ? 1u : 0u; ++i; break;
            case Op::Cgt: r[ins.x] = ((u32(ins.y) ^ 0x80000000u) > (u32(ins.z) ^ 0x80000000u)) ? 1u : 0u; ++i; break;
            case Op::CgtUn: r[ins.x] = (r[ins.y] > r[ins.z]) ? 1u : 0u; ++i; break;
            case Op::Cgt64: r[ins.x] = ((r[ins.y] ^ 0x8000000000000000ull) > (r[ins.z] ^ 0x8000000000000000ull)) ? 1u : 0u; ++i; break;
            case Op::Clt: r[ins.x] = ((u32(ins.y) ^ 0x80000000u) < (u32(ins.z) ^ 0x80000000u)) ? 1u : 0u; ++i; break;
            case Op::CltUn: r[ins.x] = (r[ins.y] < r[ins.z]) ? 1u : 0u; ++i; break;
            case Op::Clt64: r[ins.x] = ((r[ins.y] ^ 0x8000000000000000ull) < (r[ins.z] ^ 0x8000000000000000ull)) ? 1u : 0u; ++i; break;
            case Op::Br: i = ins.z; break;
            case Op::Brtrue: i = (r[ins.x] != 0u) ? ins.z : i + 1; break;
            case Op::Brfalse: i = (r[ins.x] == 0u) ? ins.z : i + 1; break;
            case Op::Beq: i = (r[ins.x] == r[ins.y]) ? ins.z : i + 1; break;
            case Op::BneUn: i = (r[ins.x] != r[ins.y]) ? ins.z : i + 1; break;
            case Op::Bge: i = ((u32(ins.x) ^ 0x80000000u) >= (u32(ins.y) ^ 0x80000000u)) ? ins.z : i + 1; break;
            case Op::BgeUn: i = (r[ins.x] >= r[ins.y]) ? ins.z : i + 1; break;
            case Op::Bge64: i = ((r[ins.x] ^ 0x8000000000000000ull) >= (r[ins.y] ^ 0x8000000000000000ull)) ? ins.z : i + 1; break;
            case Op::Bgt: i = ((u32(ins.x) ^ 0x80000000u) > (u32(ins.y) ^ 0x80000000u)) ? ins.z : i + 1; break;
            case Op::BgtUn: i = (r[ins.x] > r[ins.y]) ? ins.z : i + 1; break;
            case Op::Bgt64: i = ((r[ins.x] ^ 0x8000000000000000ull) > (r[ins.y] ^ 0x8000000000000000ull)) ? ins.z : i + 1; break;
            case Op::Ble: i = ((u32(ins.x) ^ 0x80000000u) <= (u32(ins.y) ^ 0x80000000u)) ? ins.z : i + 1; break;
            case Op::BleUn: i = (r[ins.x] <= r[ins.y]) ? ins.z : i + 1; break;
            case Op::Ble64: i = ((r[ins.x] ^ 0x8000000000000000ull) <= (r[ins.y] ^ 0x8000000000000000ull)) ? ins.z : i + 1; break;
            case Op::Blt: i = ((u32(ins.x) ^ 0x80000000u) < (u32(ins.y) ^ 0x80000000u)) ? ins.z : i + 1; break;
            case Op::BltUn: i = (r[ins.x] < r[ins.y]) ? ins.z : i + 1; break;
            case Op::Blt64: i = ((r[ins.x] ^ 0x8000000000000000ull) < (r[ins.y] ^ 0x8000000000000000ull)) ? ins.z : i + 1; break;
            default: return invalid;
        }
    }
    return invalid;
}

constexpr std::size_t max_thunks = 64;
std::array<const ir::CheckedMethod*, max_thunks> active_bodies{};

template<std::size_t I>
aot::Action method_thunk(U64* slots, U32 count, U32 resume,
                         void* user, aot::Charge charge) noexcept {
    return execute_checked(*active_bodies[I], slots, count, resume, user, charge);
}

template<std::size_t... Is>
std::array<aot::MixedEntry, sizeof...(Is)> make_thunks(std::index_sequence<Is...>) {
    return {&method_thunk<Is>...};
}

const auto thunks = make_thunks(std::make_index_sequence<max_thunks>{});

enum class Mode { Interpreter, Compiled, CompiledRoot, InterpretedRoot };

struct Trace {
    using Point = std::tuple<U32, U32, U32>;
    std::vector<Point> points;
};

void record_trace(void* user, U32 method, U32 pc, U32 il) noexcept {
    static_cast<Trace*>(user)->points.emplace_back(method, pc, il);
}

struct Observed {
    Trace trace;
    I32 result = -777;
    U64 steps = 0;
    U64 remaining = 0;
    U32 method = 0;
    U32 offset = unknown_offset;
    U32 token = 0;
    std::optional<Error> error;
    U32 polls = 0;
    runtime::CallStatus status{};
};

struct PollGuard {
    U32 limit = 0;
    U32 polls = 0;
};

void poll_callback(void* context, U32, U32, U32) {
    auto& guard = *static_cast<PollGuard*>(context);
    ++guard.polls;
    if (guard.limit && guard.polls == guard.limit) {
        throw Failure{Error::Unsupported, "cooperative poll refused"};
    }
}

struct CaseSpec {
    const char* name;
    I32 input;
    I32 expected;
};

Observed run_once(const types::BindingScope& scope, const CaseSpec& spec, Mode mode,
                  U64 budget, U32 poll_fail_at, bool stress_gc) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState statics;
    runtime::ManagedServices services{table, layouts, heap, stress_gc};

    const U32 token = scope.image(0).resolve_i32("Nova.Tests.KernelCases", spec.name, "i32(i32)");
    const U32 entry = table.entry({0, token});
    const auto plan = prepare::plan_managed(table, entry);
    CHECK(plan.methods.size() <= max_thunks, "plan exceeds thunk capacity");

    runtime::CallProgram program = [&]() {
        if (mode == Mode::Interpreter) {
            return runtime::compile_calls(plan, statics);
        }
        const auto proof = aot::describe_mixed(plan, table);
        aot::MixedPackage pkg{aot::runtime_target(), 3u, proof, {}};
        std::vector<U32> selected;
        for (std::size_t i = 0; i < plan.methods.size(); ++i) {
            active_bodies[i] = &plan.methods[i].checked;
            const auto& row = plan.methods[i];
            if (mode == Mode::Compiled || (row.id == entry) == (mode == Mode::CompiledRoot)) {
                selected.push_back(row.id);
                pkg.symbols.push_back({row.id, row.definition.token, thunks[i]});
            }
        }
        return runtime::compile_mixed(table, entry, statics, selected, pkg, true);
    }();

    Observed obs{};
    interp::Execution exec{budget};
    exec.user = &obs.trace;
    exec.method_trace = record_trace;
    PollGuard guard{poll_fail_at, 0};
    if (poll_fail_at) {
        exec.safepoint_context = &guard;
        exec.safepoint = poll_callback;
    }

    try {
        obs.result = runtime::invoke_calls(program, statics, &spec.input, 1, exec,
                                           {64, 1024}, &obs.status, &services);
        obs.error.reset();
    } catch (const Failure& failure) {
        obs.error = failure.code;
        obs.token = failure.token;
        CHECK(failure.steps == exec.executed, "failure steps disagree with execution ledger");
        CHECK(failure.il_offset == exec.il_offset, "failure il_offset disagrees with execution");
        if (poll_fail_at) {
            CHECK(failure.code == Error::Unsupported && guard.polls == poll_fail_at &&
                  exec.executed == poll_fail_at - 1u && exec.remaining == budget - (poll_fail_at - 1u),
                  "poll refusal charged, replayed, or obscured");
        } else {
            CHECK(failure.code == Error::LimitExceeded && exec.executed == budget &&
                  exec.remaining == 0,
                  "budget exhaustion charged or stopped incorrectly");
        }
    }

    obs.steps = exec.executed;
    obs.remaining = exec.remaining;
    obs.method = exec.method;
    obs.offset = exec.il_offset;
    obs.polls = guard.polls;
    CHECK(obs.steps == obs.trace.points.size() && obs.steps + obs.remaining == budget,
          "lost or extra instruction charge");
    if (!obs.error) {
        CHECK(obs.result == spec.expected && !obs.status.faulted, "unexpected managed result");
        const bool want_compiled = mode != Mode::Interpreter;
        const bool want_interp = mode != Mode::Compiled;
        CHECK((obs.status.compiled_entries != 0) == want_compiled &&
              (obs.status.interpreted_entries != 0) == want_interp,
              "wrong backend participation");
    }
    return obs;
}

void compare(const Observed& a, const Observed& b) {
    CHECK(a.error == b.error && a.result == b.result && a.steps == b.steps &&
          a.remaining == b.remaining && a.method == b.method && a.offset == b.offset &&
          a.token == b.token && a.polls == b.polls && a.trace.points == b.trace.points,
          "mode trace, result, or stop location differs");
    const auto& x = a.status;
    const auto& y = b.status;
    CHECK(x.faulted == y.faulted && x.wrote_statics == y.wrote_statics &&
          x.wrote_heap == y.wrote_heap && x.started_initializer == y.started_initializer &&
          x.filters == y.filters && x.handlers == y.handlers && x.cleanups == y.cleanups &&
          x.collection_calls == y.collection_calls && x.peak_depth == y.peak_depth &&
          x.peak_slots == y.peak_slots &&
          x.compiled_entries + x.interpreted_entries == y.compiled_entries + y.interpreted_entries,
          "managed execution status or EH counters differ across modes");
}

void exercise_case(const types::BindingScope& scope, const CaseSpec& spec) {
    const auto baseline = run_once(scope, spec, Mode::Interpreter, 4096, 0, true);
    CHECK(!baseline.error && baseline.steps > 4, "baseline managed execution failed");

    for (const auto mode : {Mode::Compiled, Mode::CompiledRoot, Mode::InterpretedRoot}) {
        const auto full = run_once(scope, spec, mode, 4096, 0, true);
        compare(baseline, full);
    }

    // 1. Exhaustive budget cutoff sweep across all 4 modes: 1..baseline.steps.
    for (U64 cutoff = 1; cutoff <= baseline.steps; ++cutoff) {
        const auto ref = run_once(scope, spec, Mode::Interpreter, cutoff, 0, false);
        CHECK((cutoff == baseline.steps) == !ref.error, "unexpected cutoff completion");
        for (const auto mode : {Mode::Compiled, Mode::CompiledRoot, Mode::InterpretedRoot}) {
            compare(ref, run_once(scope, spec, mode, cutoff, 0, false));
        }
    }

    // 2. Cooperative safepoint poll refusal across all 4 modes at representative points:
    //    first step, early entry, callee boundary, mid-body/EH, penultimate, and final step.
    const std::vector<U32> poll_points = {
        1u,
        2u,
        static_cast<U32>(baseline.steps / 4u + 1u),
        static_cast<U32>(baseline.steps / 2u + 1u),
        static_cast<U32>((3u * baseline.steps) / 4u + 1u),
        static_cast<U32>(baseline.steps > 1u ? baseline.steps - 1u : 1u),
        static_cast<U32>(baseline.steps)
    };
    for (const U32 at : poll_points) {
        const auto ref = run_once(scope, spec, Mode::Interpreter, 4096, at, false);
        CHECK(ref.error == Error::Unsupported && ref.steps == at - 1u && ref.polls == at,
              "interpreter poll refusal mismatch");
        for (const auto mode : {Mode::Compiled, Mode::CompiledRoot, Mode::InterpretedRoot}) {
            compare(ref, run_once(scope, spec, mode, 4096, at, false));
        }
    }

    std::printf("%s(%d)=%d steps=%llu: 4-mode parity, %llu budget cuts, %zu poll refusals OK\n",
                spec.name, spec.input, baseline.result,
                static_cast<unsigned long long>(baseline.steps),
                static_cast<unsigned long long>(baseline.steps),
                poll_points.size());
}

}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 3, "usage: managed_poll_budget_test KernelCases.dll <framework-dir>");
        const std::filesystem::path fx(argv[2]);
        const metadata::CliImage client(view(read_file(argv[1])));
        const loader::FrameworkInput core(view(read_file(fx / "System.Private.CoreLib.dll")),
                                          "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput rt(view(read_file(fx / "System.Runtime.dll")),
                                        "win-x64", loader::FrameworkRole::Runtime);
        const loader::FrameworkInput cols(view(read_file(fx / "System.Collections.dll")),
                                          "win-x64", loader::FrameworkRole::Collections);
        const types::BindingScope scope({&client, &core.image(), &rt.image(), &cols.image()},
                                        {&core, &rt, &cols});

        const CaseSpec cases[] = {
            {"Interior", 37, 37},
            {"Interior", -9, -9},
            {"Unwind", 1, 13},
            {"Unwind", INT32_MAX, 51},
            {"Statics", 0, 112},
        };
        for (const auto& spec : cases) {
            exercise_case(scope, spec);
        }
        std::puts("Managed 4-mode budget-cutoff sweep and cooperative poll refusal OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Failure code=%d image=%u token=%08X IL=%u: %s\n",
                     static_cast<int>(failure.code), failure.image_index, failure.token,
                     failure.il_offset, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
