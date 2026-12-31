#include "managed_fixture.h"

#include "interp/slot_machine.h"
#include "runtime/mixed_calls.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <tuple>

novaclr::aot::MixedPackage linked();

namespace {
using namespace fixture;
using Index = std::uint32_t;

struct Trace {
    using Point = std::tuple<Index, Index, Index>;
    std::array<Point, 4096> points{};
    Index count = 0;
    bool overflow = false;
    static void record(void* user, Index method, Index pc, Index il) noexcept {
        auto& self = *static_cast<Trace*>(user);
        if (self.count == self.points.size()) {
            self.overflow = true;
            return;
        }
        self.points[self.count++] = {method, pc, il};
    }
};

enum class Mode { Interpreter, NativeRoot, NativeCallees, Native };

void reject_root_mismatch(types::InstantiationTable& table, Index entry, vm::StaticState& state,
                          const std::vector<Index>& selected) {
    auto bad = linked();
    auto& words = bad.proof.words;
    bool changed = false;
    for (std::size_t i = 0; i + 5 < words.size(); ++i) {
        if (words[i] == 0x524f4f54u && words[i + 2] != 0) {
            words[i + 5] ^= 1;
            changed = true;
            break;
        }
    }
    check(changed, "missing reference-bearing stop");
    const auto bytes = state.retained_bytes();
    try {
        runtime::compile_mixed(table, entry, state, selected, bad, true);
        check(false, "accepted corrupted root metadata");
    } catch (const Failure& failure) {
        check(failure.code == Error::BadImage && failure.steps == 0 &&
              state.retained_bytes() == bytes, "partial publication after bad root");
    }
}

Trace run(const ManagedInput& input, Index token, const Case& test, Mode mode) {
    types::InstantiationTable table(input.scope);
    const auto entry = table.entry({0, token});
    const auto plan = prepare::plan_managed(table, entry);
    types::LayoutTable layouts(table);
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto build = [&]() {
        if (mode == Mode::Interpreter) {
            return runtime::compile_calls(plan, state);
        }
        std::vector<Index> selected;
        for (const auto& row : plan.methods) {
            if (mode == Mode::Native || (mode == Mode::NativeRoot) == (row.id == entry)) {
                selected.push_back(row.id);
            }
        }
        if (mode == Mode::Native && std::string_view(test.name) == "Interior") {
            reject_root_mismatch(table, entry, state, selected);
        }
        if (mode == Mode::Native && std::string_view(test.name) == "Step") {
            // A trusted link still needs the exact storage kind for each
            // field. Flipping only the TLS bit must prevent publication.
            auto stale = plan;
            const auto field = std::find_if(stale.fields.begin(), stale.fields.end(),
                [](const auto& item) { return item.thread_static; });
            check(field != stale.fields.end(), "no thread static field in test plan");
            field->thread_static = false;
            auto mismatch = linked();
            mismatch.proof = aot::describe_mixed(stale, table);
            const auto before = state.retained_bytes();
            try {
                runtime::compile_mixed(table, entry, state, selected, mismatch, true);
                check(false, "accepted stale thread storage class");
            } catch (const Failure& failure) {
                check(failure.code == Error::BadImage && !failure.steps && state.retained_bytes() == before,
                      "changed static state on TLS proof rejection");
            }
        }
        if (mode == Mode::Native && std::string_view(test.name) == "Delegate") {
            auto stale = plan;
            auto& sites = stale.methods.front().checked.sites;
            const auto ctor = std::find_if(sites.begin(), sites.end(),
                [](const auto& item) { return item.op == ir::ManagedOp::NewDelegate; });
            check(ctor != sites.end() && ctor->binding.function && ctor->binding.delegate,
                  "no managed function in test plan");
            for (const bool change_target : {true, false}) {
                auto original = ctor->binding;
                if (change_target) ctor->binding.function = 0;
                else ctor->binding.delegate = false;
                auto mismatch = linked();
                mismatch.proof = aot::describe_mixed(stale, table);
                ctor->binding = original;
                const auto before = state.retained_bytes();
                try {
                    runtime::compile_mixed(table, entry, state, selected, mismatch, true);
                    check(false, "accepted stale delegate binding");
                } catch (const Failure& failure) {
                    check(failure.code == Error::BadImage && !failure.steps && state.retained_bytes() == before,
                          "changed static state on delegate proof rejection");
                }
            }
        }
        if (mode == Mode::Native && std::string_view(test.name) == "AfterGc") {
            auto stale = plan;
            check(!stale.type_tokens.empty(), "no materialized type token");
            stale.type_tokens.clear();
            auto mismatch = linked();
            mismatch.proof = aot::describe_mixed(stale, table);
            const auto before = state.retained_bytes();
            try {
                runtime::compile_mixed(table, entry, state, selected, mismatch, true);
                check(false, "accepted missing type token mapping");
            } catch (const Failure& failure) {
                check(failure.code == Error::BadImage && !failure.steps && state.retained_bytes() == before,
                      "changed static state on type token proof rejection");
            }
        }
        auto package = linked();
        auto& symbols = package.symbols;
        symbols.erase(std::remove_if(symbols.begin(), symbols.end(), [&](const auto& item) {
            return std::find(selected.begin(), selected.end(), item.method) == selected.end();
        }), symbols.end());
        return runtime::compile_mixed(table, entry, state, selected, package, true);
    };
    const auto program = build();
    Trace trace;
    runtime::CallStatus status;
    interp::Execution execution{4096};
    execution.user = &trace;
    execution.method_trace = Trace::record;
    const auto actual = runtime::invoke_calls(program, state, &test.input, 1, execution,
                                              {}, &status, &services);
    check(actual == test.expected && !status.faulted, "incorrect managed result");
    check(!trace.overflow && execution.executed == trace.count && execution.remaining + trace.count == 4096,
          "incorrect trace or charges");
    check((status.compiled_entries != 0) == (mode != Mode::Interpreter) &&
          (status.interpreted_entries != 0) == (mode != Mode::Native), "missing requested backend");
    check(status.stress_collections != 0, "no stress collections");
    const std::string_view name(test.name);
    if (name == "Interior") {
        check(status.collection_calls == 1 && status.last_roots == 1 && status.last_marked == 2,
              "lost sole interior root");
    } else if (name == "Unwind") {
        check(status.cleanups == 1 && status.filters == (test.input == INT32_MAX ? 1u : 0u) &&
              status.handlers == status.filters, "incorrect exceptional continuation");
    } else if (name == "Search") {
        check(status.collection_calls == 1 && status.filters == 1 &&
              status.cleanups == 1 && status.handlers == 1, "incorrect cross-frame search");
    } else if (name == "RoundTrip") {
        check(status.collection_calls == 2 && status.last_marked == 1, "lost returned reference");
    } else if (name == "Delegate") {
        check(status.collection_calls == 1 && status.last_marked == 1, "lost delegate root");
    } else if (name == "Step") {
        check(status.started_initializer, "missing generic thread static initializer");
    } else if (name == "Save") {
        check(status.collection_calls == 1 && status.last_marked == 1, "lost thread static root");
    }
    std::printf("%s(%d)=%d steps=%u compiled=%llu interpreted=%llu GC=%llu stress=%llu roots=%llu "
                "filters=%llu cleanups=%llu handlers=%llu\n", test.name, test.input, actual,
                trace.count, status.compiled_entries, status.interpreted_entries,
                status.collection_calls, status.stress_collections, status.last_roots,
                status.filters, status.cleanups, status.handlers);
    return trace;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 6, "usage: managed image type method input expected");
        const ManagedInput input(argv[1]);
        const Case test{argv[3], std::stoi(argv[4]), std::stoi(argv[5])};
        const auto token = input.client.resolve_i32(argv[2], test.name, "i32(i32)");
        const auto baseline = run(input, token, test, Mode::Interpreter);
        for (const auto mode : {Mode::NativeRoot, Mode::NativeCallees, Mode::Native}) {
            const auto trace = run(input, token, test, mode);
            check(trace.count == baseline.count && trace.points == baseline.points,
                  "method/pc/IL trace differs from interpretation");
        }
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "mixed: %s token=%08X IL=%u steps=%llu\n",
                     failure.reason, failure.token, failure.il_offset, failure.steps);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
