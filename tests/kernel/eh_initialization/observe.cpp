#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "runtime/host_values.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;

void check(bool ok, const char* reason) {
    if (!ok) {
        throw std::runtime_error(reason);
    }
}

struct Source {
    explicit Source(const std::filesystem::path& file) {
        std::ifstream input(file, std::ios::binary | std::ios::ate);
        const auto length = input.tellg();
        check(length > 0 && length <= UINT32_MAX, "invalid input");
        bytes.resize(static_cast<std::size_t>(length));
        input.seekg(0);
        input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(length));
        check(input.good(), "incomplete input");
    }

    Bytes view() const { return {bytes.data(), static_cast<std::uint32_t>(bytes.size())}; }
    std::vector<std::uint8_t> bytes;
};

// Cold and warm visits alternate in a single scope. The expected EH events
// follow the source clauses. A CLI filter tests the type in its own IL, so a
// type mismatch still counts as entering the filter.
struct Request {
    const char* name;
    std::int32_t input;
    unsigned filters, cleanups, handlers, collections;
    bool cold = false;
    bool escapes = false;
    bool check_writes = false;
};

constexpr Request requests[]{
    {"FailedFilter", 1, 2, 3, 1, 4, true},
    {"FailedFilter", 0, 2, 2, 1, 2},
    {"FailedFilter", 7, 2, 2, 1, 3},
    {"ReadAttempts", 0, 0, 0, 0, 0},
    {"CachedRethrow", -1, 2, 2, 3, 4, true},
    {"CachedRethrow", 2, 2, 1, 2, 3},
    {"CachedRethrow", -3, 2, 1, 3, 3},
    {"ReadAttempts", 1, 0, 0, 0, 0},
    {"InInitializer", 1, 1, 2, 1, 2, true},
    {"InInitializer", 2, 0, 0, 0, 0},
    {"ReadAttempts", 2, 0, 0, 0, 0},
    {"Replacement", 1, 1, 2, 1, 1},
    {"Replacement", -1, 3, 3, 1, 3, true},
    {"Replacement", -2, 3, 2, 1, 2},
    {"Replacement", 2, 1, 2, 1, 1},
    {"ReadAttempts", 3, 0, 0, 0, 0},
    {"LocalAlias", 1, 1, 1, 1, 2},
    {"LocalAlias", -1, 1, 1, 1, 2},
    {"LocalAlias", 2, 1, 1, 1, 2},
    {"Nested", 1, 2, 3, 2, 4, true},
    {"Nested", 0, 2, 2, 1, 3},
    {"Nested", -1, 2, 2, 1, 3},
    {"Nested", 2, 2, 2, 2, 3},
    {"ReadAttempts", 4, 0, 0, 0, 0},
    {"InCleanup", -1, 2, 3, 1, 3, true},
    {"InCleanup", 2, 1, 2, 1, 2},
    {"InCleanup", -3, 2, 2, 1, 2},
    {"InCleanup", 0, 2, 2, 1, 2},
    {"ReadAttempts", 5, 0, 0, 0, 0},
    {"DoubleRethrow", 0, 2, 1, 4, 2},
    {"DoubleRethrow", -1, 2, 1, 4, 2},
    {"Escape", 1, 1, 2, 1, 3, true, true},
    {"CheckEscaped", 1, 0, 0, 0, 1},
    {"Escape", 2, 1, 1, 1, 2, false, true},
    {"CheckEscaped", 2, 0, 0, 0, 1},
    {"ReadAttempts", 6, 0, 0, 0, 0},
    {"RefOrder", 1, 0, 1, 0, 3, false, false, true},
    {"RefOrder", -1, 0, 1, 1, 3, false, false, true}
};

void check_status(const Request& row, const runtime::CallStatus& status, bool stress) {
    check(status.started_initializer == row.cold && !status.faulted, "wrong initialization state");
    check(status.filters == row.filters && status.cleanups == row.cleanups &&
          status.handlers == row.handlers && status.collection_calls == row.collections,
          "unexpected filter, cleanup, catch or explicit collection");
    check((status.stress_collections != 0) == (stress && status.managed_sites != 0),
          "inconsistent stress mode");
}

constexpr std::uint64_t seed = 23;

struct Trace {
    struct Step {
        std::uint32_t method, pc, offset;
        std::uint64_t filters, cleanups, handlers, collections;
        bool statics, heap;
        std::uint32_t order;
    };
    const runtime::CallStatus* status;
    const vm::StaticState* state = nullptr;
    const prepare::PlannedField* field = nullptr;
    bool invalid = false;
    Step events[512]{};
    std::size_t count = 0;

    void watch(const Request& row, const prepare::CallPlan& plan, const vm::StaticState& scope) {
        if (!row.check_writes) return;
        // Marks.Order is the only static field accessed by this entry.
        check(plan.fields.size() == 1 && !plan.fields.front().reference, "unexpected marker field");
        field = &plan.fields.front();
        state = &scope;
    }

    void check_order(const Request& row) const {
        check(!invalid && count <= std::size(events), "incomplete write trace");
        if (!row.check_writes) return;
        std::vector<std::uint32_t> values;
        for (std::size_t i = 0; i < count; ++i) {
            const auto& step = events[i];
            if (step.statics && (values.empty() || values.back() != step.order)) {
                values.push_back(step.order);
            }
        }
        const std::vector<std::uint32_t> normal{0, 1, 12, 123};
        const std::vector<std::uint32_t> caught{0, 1, 14, 143, 1435};
        check(values == (row.input > 0 ? normal : caught), "wrong visible write order");
    }

    static void record(void* data, std::uint32_t method, std::uint32_t pc, std::uint32_t offset) noexcept {
        auto& trace = *static_cast<Trace*>(data);
        if (trace.count < std::size(trace.events)) {
            const auto& owner = *trace.status;
            std::uint32_t order = 0;
            // The callback is observational only. Wait for the entry's own
            // reset before inspecting the static, including on a warm scope.
            if (trace.field && owner.wrote_statics) {
                try {
                    order = trace.state->load(trace.field->owner, trace.field->id);
                } catch (...) {
                    trace.invalid = true;
                }
            }
            trace.events[trace.count] = {method, pc, offset, owner.filters, owner.cleanups,
                                         owner.handlers, owner.collection_calls, owner.wrote_statics,
                                         owner.wrote_heap, order};
        }
        ++trace.count;
    }
};

// Each strict prefix starts from fresh type state. The interrupted invocation
// cannot resume, even when the instruction that stopped belongs to a filter.
void prefixes(const Request& row, const prepare::CallPlan& plan, const runtime::HostValue& argument,
              const Trace& trace, types::InstantiationTable& table, types::LayoutTable& layouts,
              bool stress, const runtime::HostCall& completed) {
    check(trace.count && trace.count < std::size(trace.events), "missing execution prefix");
    const runtime::CallLimits limits{32, 512};
    std::size_t stopped_after_write = 0;
    for (std::size_t cut = 1; cut <= trace.count; ++cut) {
        vm::ManagedHeap heap(table, layouts, 256u * 1024, 256);
        vm::StaticState state;
        runtime::ManagedServices services{table, layouts, heap, stress};
        const auto program = runtime::compile_calls(plan, state);
        runtime::HostCall call{&argument, 1};
        runtime::CallStatus status{};
        interp::Execution execution{cut, seed};
        Trace observed{&status};
        observed.watch(row, plan, state);
        execution.user = &observed;
        execution.method_trace = Trace::record;
        try {
            runtime::invoke_values(program, state, call, execution, limits, &status, &services);
            check(cut == trace.count && !row.escapes && !call.exception.address &&
                  call.result.kind == completed.result.kind && call.result.bits == completed.result.bits,
                  "premature or different return");
        } catch (const Failure& error) {
            if (cut == trace.count) {
                check(row.escapes && error.code == Error::ManagedException && !call.result.kind &&
                      call.exception.address && heap.type_id(call.exception) == table.core_type("NullReferenceException"),
                      "incorrect exact-budget escape");
            } else {
                const auto& stop = trace.events[cut];
                const auto& body = program.method(stop.method);
                check(error.code == Error::LimitExceeded && error.steps == seed + cut &&
                      error.token == body.token && error.image_index == body.image &&
                      error.il_offset == stop.offset && execution.method == stop.method,
                      "incorrect interruption location");
                check(!call.result.kind && !call.exception.address && status.filters == stop.filters &&
                      status.cleanups == stop.cleanups && status.handlers == stop.handlers &&
                      status.collection_calls == stop.collections, "budget entered managed handling");
                check(status.wrote_statics == stop.statics && status.wrote_heap == stop.heap,
                      "interruption changed the committed effects");
                check(status.faulted == (status.managed_sites != 0 || status.started_initializer ||
                                         status.wrote_heap || status.wrote_statics), "incorrect effect state");
                if (status.faulted) {
                    interp::Execution retry{8192};
                    try {
                        runtime::invoke_values(program, state, call, retry, limits, nullptr, &services);
                        check(false, "replayed interrupted invocation");
                    } catch (const Failure& frozen) {
                        check(!retry.executed && !call.result.kind && !call.exception.address &&
                              error.code == frozen.code && error.steps == frozen.steps &&
                              error.image_index == frozen.image_index && error.token == frozen.token &&
                              error.il_offset == frozen.il_offset, "failed to preserve first stop");
                        // At the last recorded instruction boundary, the
                        // byref write was visible before the interruption.
                        if (row.check_writes && observed.count && observed.count <= std::size(observed.events) &&
                            observed.events[observed.count - 1].order) {
                            ++stopped_after_write;
                        }
                    }
                }
            }
        }
        check(!observed.invalid && !execution.remaining && execution.executed == seed + cut &&
              observed.count == cut, "incorrect cumulative charge");
        if (cut == trace.count) {
            check_status(row, status, stress);
            observed.check_order(row);
        }
        for (std::size_t i = 0; i < cut; ++i) {
            const auto& a = observed.events[i];
            const auto& b = trace.events[i];
            check(a.method == b.method && a.pc == b.pc && a.offset == b.offset &&
                  a.filters == b.filters && a.cleanups == b.cleanups && a.handlers == b.handlers &&
                  a.collections == b.collections && a.statics == b.statics && a.heap == b.heap &&
                  a.order == b.order, "incorrect execution prefix");
        }
    }
    if (row.check_writes) {
        check(stopped_after_write != 0, "missing interruption after a byref write");
        std::fprintf(stderr, "blocked=%s input=%d after_write=%zu\n", row.name, row.input, stopped_after_write);
    }
    std::fprintf(stderr, "sweep=%s exact=%zu\n", row.name, trace.count);
}

void run(const types::BindingScope& scope, std::uint32_t client, bool stress) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, stress};
    const auto& image = scope.image(client);
    for (const auto& row : requests) {
        const auto token = image.resolve_i32("Steps.Entry", row.name, "i32(i32)");
        const auto plan = prepare::plan_host(table, table.entry({client, token}), {});
        const auto program = runtime::compile_calls(plan, state);
        const runtime::HostValue argument{1, static_cast<std::uint32_t>(row.input), {}};
        runtime::HostCall call{&argument, 1};
        runtime::CallStatus status{};
        interp::Execution execution{8192, seed};
        Trace trace{&status};
        trace.watch(row, plan, state);
        execution.user = &trace;
        execution.method_trace = Trace::record;
        try {
            runtime::invoke_values(program, state, call, execution, {}, &status, &services);
            check(!row.escapes && call.result.kind == 1 && !call.exception.address, "bad return");
            std::printf("%s,%d,%d", row.name, row.input, static_cast<int>(call.result.bits));
        } catch (const Failure& error) {
            if (!row.escapes || error.code != Error::ManagedException) {
                throw;
            }
            check(error.image_index == client && image.method(error.token).name == "Raise",
                  "rethrow changed method");
            const auto body = image.body(error.token);
            check(error.il_offset < body.il.size && body.il.data[error.il_offset] == 0x7a &&
                  error.steps == execution.executed, "rethrow changed original throw or charge");
            check(!call.result.kind && call.exception.address &&
                  heap.type_id(call.exception) == table.core_type("NullReferenceException"),
                  "wrong typed exception");
            std::printf("%s,%d,NullReferenceException", row.name, row.input);
            std::fprintf(stderr, "origin=%08X+%X\n", error.token, error.il_offset);
        }
        std::printf(",steps=%llu,filters=%llu,cleanups=%llu,handlers=%llu,gc=%llu,stress=%llu,cold=%d\n",
                    execution.executed - seed, status.filters, status.cleanups, status.handlers,
                    status.collection_calls, status.stress_collections, status.started_initializer);
        check(execution.executed > seed && execution.executed + execution.remaining == 8192 + seed,
              "inconsistent cumulative charge");
        check_status(row, status, stress);
        check(trace.count == execution.executed - seed, "incorrect trace size");
        trace.check_order(row);
        if (client == 0 && (row.cold || row.check_writes)) {
            prefixes(row, plan, argument, trace, table, layouts, stress, call);
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 5, "expected DLL, runtime, load order, collection mode");
        const std::filesystem::path directory(argv[2]);
        const Source a(argv[1]), b(directory / "System.Private.CoreLib.dll"), c(directory / "System.Runtime.dll");
        const metadata::CliImage image(a.view());
        const loader::FrameworkInput core(b.view(), "win-x64"), runtime(c.view(), "win-x64");
        const bool reverse = std::string_view(argv[3]) == "reverse";
        const bool stress = std::string_view(argv[4]) == "stress";
        if (reverse) {
            const types::BindingScope scope({&runtime.image(), &core.image(), &image}, {&runtime, &core});
            run(scope, 2, stress);
        } else {
            const types::BindingScope scope({&image, &core.image(), &runtime.image()}, {&core, &runtime});
            run(scope, 0, stress);
        }
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%s image=%u token=%08X IL=%08X steps=%llu\n",
                     error.reason, error.image_index, error.token, error.il_offset, error.steps);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
