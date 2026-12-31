#include "bcl/net10/argument_frames.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace {

using namespace novaclr;
using Id = std::uint32_t;
using ir::FactKind;
using ir::ManagedOp;

void check(bool ok, const char* reason) {
    if (!ok) {
        throw std::runtime_error(reason);
    }
}

std::vector<std::uint8_t> load(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    check(stream.good(), "cannot read input");
    return {std::istreambuf_iterator<char>{stream}, std::istreambuf_iterator<char>{}};
}

Bytes view(const std::vector<std::uint8_t>& data) {
    check(data.size() <= UINT32_MAX, "oversized image");
    return {data.data(), static_cast<Id>(data.size())};
}

constexpr Id methods[] = {0x06000251, 0x0600025a, 0x06000255, 0x0600025b, 0x06000259};
using Counts = std::array<Id, 5>;

struct Trace {
    Counts ids{};
    Counts calls{};

    static void observe(void* context, Id id, Id pc, Id) noexcept {
        if (!pc) {
            auto& trace = *static_cast<Trace*>(context);
            for (std::size_t i = 0; i < trace.ids.size(); ++i) {
                if (trace.ids[i] == id) {
                    ++trace.calls[i];
                }
            }
        }
    }
};

Id proven(const types::InstantiationTable& table, const ir::CheckedMethod& code) {
    Id result = 0;
    for (const auto& site : code.sites) {
        if (site.op == ManagedOp::Call && site.binding.argument_frame &&
            table.method(site.binding.symbol).definition.token == 0x06000255 &&
            site.input_facts.at(0).kind == FactKind::NonEmptyIterator) {
            ++result;
        }
    }
    return result;
}

void replay(types::InstantiationTable& table, const prepare::PlannedMethod& caller, bool copy) {
    using bcl::net10::prove_argument_frames;
    auto code = caller.checked;
    const auto expected = copy ? 3u : 1u;
    check(proven(table, code) == expected, "missing nonempty proof");
    if (copy) {
        // Revisiting the exact same graph with a narrower incoming bound
        // invalidates only the second read of the left copy.
        prove_argument_frames(table, caller.id, code, 1);
        check(proven(table, code) == 2, "independent cursors lost or stale evidence retained");
        prove_argument_frames(table, caller.id, code, 0);
        check(!proven(table, code), "unknown arity authorized cursor consumption");
    } else {
        // A branch against -1 also admits an empty cursor. No positive
        // lower bound follows from that branch.
        for (auto& ins : code.instructions) {
            if (ins.op == ir::Op::ConstI32 && !ins.y) {
                ins.y = UINT32_MAX;
            }
        }
        prove_argument_frames(table, caller.id, code, 0);
        check(!proven(table, code), "changed guard retained nonempty proof");
    }
    code = caller.checked;
    for (auto& site : code.sites) {
        if (site.op == ManagedOp::Arglist) {
            site.op = ManagedOp::Copy;
        }
    }
    prove_argument_frames(table, caller.id, code, 2);
    check(!proven(table, code), "unproven frame origin retained a cursor grant");
}

void run(const types::BindingScope& scope, std::string_view name, int expected, Counts counts) {
    types::InstantiationTable table(scope);
    const auto token = scope.image(0).resolve_i32("Kernel.Typed.Entry", name, "i32(i32)");
    const auto plan = prepare::plan_managed(table, table.entry({0, token}));
    int callers = 0;
    for (const auto& method : plan.methods) {
        if (table.method(method.id).vararg) {
            replay(table, method, name == "CursorCopy");
            ++callers;
        }
    }
    check(callers == 1, "expected exactly one vararg consumer");
    Trace trace;
    for (std::size_t i = 0; i < trace.ids.size(); ++i) {
        trace.ids[i] = table.entry({*scope.core_library(), methods[i]});
    }
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState statics;
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto program = runtime::compile_calls(plan, statics);
    interp::Execution execution{10000};
    execution.user = &trace;
    execution.method_trace = Trace::observe;
    runtime::CallStatus status;
    const std::int32_t input = 7;
    const auto result = runtime::invoke_calls(program, statics, &input, 1, execution, {}, &status, &services);
    std::printf("%.*s(7)=%d .ctor=%u Count=%u Next=%u Type=%u End=%u stress=%llu\n",
                static_cast<int>(name.size()), name.data(), result, trace.calls[0], trace.calls[1],
                trace.calls[2], trace.calls[3], trace.calls[4], status.stress_collections);
    check(trace.calls == counts && result == expected && !status.faulted &&
          !status.compiled_entries && status.stress_collections, "wrong original iterator execution trace");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "expected TypedCases.dll and runtime directory");
        const std::filesystem::path runtime(argv[2]);
        const metadata::CliImage image(view(load(argv[1])));
        const loader::FrameworkInput core(view(load(runtime / "System.Private.CoreLib.dll")), "win-x64");
        const loader::FrameworkInput facade(view(load(runtime / "System.Runtime.dll")), "win-x64");
        const types::BindingScope scope({&image, &core.image(), &facade.image()}, {&core, &facade});
        run(scope, "Iterator", 93, {1, 4, 2, 2, 1});
        run(scope, "EmptyIterator", 7, {1, 2, 0, 0, 1});
        run(scope, "CursorCopy", 35, {1, 2, 3, 0, 2});
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "iterator failure %08x IL_%04x %s\n", failure.token, failure.il_offset, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
