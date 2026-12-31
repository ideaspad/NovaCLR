// Private AOT + mixed interpreter parity, budget-prefix, and borrow-proof
// tamper driver for TASK-078 nullable struct borrows and direct borrow returns.
#define linked_package test_generated_package
#include "generated.cpp"
#undef linked_package

#include "aot/mixed_manifest.h"
#include "base/kernel.h"
#include "interp/slot_machine.h"
#include "loader/catalog_image.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "runtime/mixed_calls.h"
#include "types/binding.h"
#include "types/instantiation.h"
#include "types/layout_table.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace {

using namespace novaclr;
using Index = std::uint32_t;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "borrows_mixed failed: %s\n", message);
        std::exit(1);
    }
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(file.tellg());
    check(size > 0 && size <= 64 * 1024 * 1024, "unreadable DLL input");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    file.seekg(0);
    check(static_cast<bool>(file.read(reinterpret_cast<char*>(data.data()), size)), "DLL read failed");
    return data;
}

struct Trace {
    using Point = std::tuple<Index, Index, Index>;
    std::vector<Point> points;
    static void record(void* user, Index method, Index pc, Index il) noexcept {
        auto& self = *static_cast<Trace*>(user);
        if (self.points.size() < 65536) {
            self.points.emplace_back(method, pc, il);
        }
    }
};

enum class Mode { Interpreter, NativeRoot, NativeCallees, Native };

struct Outcome {
    bool faulted = false;
    int value = 0;
    Error error = Error::BadArgument;
    Index image_index = unknown_offset;
    Index token = 0;
    Index il_offset = unknown_offset;
    std::uint64_t steps = 0;
    std::uint64_t collection_calls = 0;
    std::uint64_t filters = 0;
    std::uint64_t cleanups = 0;
    std::uint64_t handlers = 0;
    bool wrote_heap = false;
    std::uint64_t compiled_entries = 0;
    std::uint64_t interpreted_entries = 0;
    Trace trace;
};

aot::MixedPackage linked_from_generated(const std::vector<Index>& selected) {
    const auto* source = novaclr::aot::test_generated_package();
    check(source != nullptr, "missing generated static package");
    aot::MixedPackage pkg{source->target, source->protocol, {}, {}};
    pkg.proof.words.assign(source->words, source->words + source->word_count);
    for (Index i = 0; i < source->image_count; ++i) {
        pkg.proof.images.push_back({source->images[i].data, source->images[i].size});
    }
    for (Index i = 0; i < source->symbol_count; ++i) {
        const auto& sym = source->symbols[i];
        if (std::find(selected.begin(), selected.end(), sym.method) != selected.end()) {
            pkg.symbols.push_back({sym.method, sym.token, sym.entry});
        }
    }
    return pkg;
}

std::vector<Index> select_methods(const prepare::CallPlan& plan, Index entry, Mode mode) {
    std::vector<Index> selected;
    for (const auto& row : plan.methods) {
        if (mode == Mode::Native || (mode == Mode::NativeRoot) == (row.id == entry)) {
            selected.push_back(row.id);
        }
    }
    return selected;
}

Outcome execute_once(const types::BindingScope& scope, Index token, int argument,
                     Mode mode, std::uint64_t budget) {
    types::InstantiationTable table(scope);
    const auto entry = table.entry({0, token});
    const auto plan = prepare::plan_managed(table, entry);
    types::LayoutTable layouts(table);
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};

    const auto program = [&]() {
        if (mode == Mode::Interpreter) {
            return runtime::compile_calls(plan, state);
        }
        const auto selected = select_methods(plan, entry, mode);
        const auto pkg = linked_from_generated(selected);
        return runtime::compile_mixed(table, entry, state, selected, pkg, true);
    }();

    Outcome out;
    runtime::CallStatus status;
    interp::Execution execution{budget};
    execution.user = &out.trace;
    execution.method_trace = Trace::record;
    const auto raw = static_cast<std::int32_t>(argument);
    try {
        out.value = static_cast<int>(runtime::invoke_calls(
            program, state, &raw, 1, execution, {}, &status, &services));
        out.faulted = false;
        out.steps = execution.executed;
    } catch (const Failure& failure) {
        out.faulted = true;
        out.error = failure.code;
        out.image_index = failure.image_index;
        out.token = failure.token;
        out.il_offset = failure.il_offset;
        out.steps = failure.steps;
    }
    out.collection_calls = status.collection_calls;
    out.filters = status.filters;
    out.cleanups = status.cleanups;
    out.handlers = status.handlers;
    out.wrote_heap = status.wrote_heap;
    out.compiled_entries = status.compiled_entries;
    out.interpreted_entries = status.interpreted_entries;
    check(execution.executed == out.trace.points.size(), "trace length disagrees with executed steps");
    check(out.steps == execution.executed, "step accounting mismatch");
    return out;
}

void reject_package(types::InstantiationTable& table, Index entry, vm::StaticState& state,
                    const std::vector<Index>& selected, const aot::MixedPackage& bad,
                    const char* label) {
    const auto before = state.retained_bytes();
    try {
        (void)runtime::compile_mixed(table, entry, state, selected, bad, true);
        check(false, label);
    } catch (const Failure& failure) {
        check(failure.code == Error::BadImage && failure.steps == 0 &&
              state.retained_bytes() == before, label);
    }
}

void test_tamper(const types::BindingScope& scope, Index token) {
    types::InstantiationTable table(scope);
    const auto entry = table.entry({0, token});
    const auto plan = prepare::plan_managed(table, entry);
    vm::StaticState state;
    const auto selected = select_methods(plan, entry, Mode::Native);
    const auto original = linked_from_generated(selected);

    // 1. Locate the 0x4e434231 ("NCB1") borrow/field proof trailer.
    const auto& proof_words = original.proof.words;
    std::size_t trailer = proof_words.size();
    for (std::size_t i = 0; i + 2 <= proof_words.size(); ++i) {
        if (proof_words[i] == 0x4e434231u && i + 2 + proof_words[i + 1] == proof_words.size()) {
            trailer = i;
            break;
        }
    }
    check(trailer < proof_words.size(), "missing 0x4e434231 borrow/field proof trailer");

    // 2. Stripping the trailer (simulating a pre-TASK-078 static package) must reject.
    {
        auto stripped = original;
        stripped.proof.words.resize(trailer);
        reject_package(table, entry, state, selected, stripped, "accepted package without NCB1 trailer");
    }

    // 3. Flipping every single word in the NCB1 trailer must reject cleanly.
    for (std::size_t i = trailer; i < proof_words.size(); ++i) {
        auto mutated = original;
        mutated.proof.words[i] ^= 1u;
        reject_package(table, entry, state, selected, mutated, "accepted mutated NCB1 trailer word");
    }

    // 4. Stale / forged FieldReference mutations must fail in describe_mixed or compile_mixed.
    if (!plan.field_references.empty()) {
        auto stale = plan;
        stale.field_references.clear();
        auto bad = original;
        bad.proof = aot::describe_mixed(stale, table);
        reject_package(table, entry, state, selected, bad, "accepted plan with cleared field_references");

        stale = plan;
        stale.field_references.erase(stale.field_references.begin());
        bad = original;
        bad.proof = aot::describe_mixed(stale, table);
        reject_package(table, entry, state, selected, bad, "accepted plan with erased field_reference");

        // Mutate a FieldAddress site's permission without updating its FieldReference proof.
        for (const auto& [loc, ref] : plan.field_references) {
            auto broken = plan;
            bool tested = false;
            for (auto& row : broken.methods) {
                if (row.id != loc.first) continue;
                for (auto& site : row.checked.sites) {
                    if (site.il_offset == loc.second && site.op == ir::ManagedOp::FieldAddress &&
                        site.binding.owner.kind == ir::Kind::Value) {
                        site.result.readonly_byref = !site.result.readonly_byref;
                        tested = true;
                        break;
                    }
                }
            }
            if (tested) {
                bool rejected = false;
                try {
                    (void)aot::describe_mixed(broken, table);
                } catch (const Failure& f) {
                    rejected = f.code == Error::BadImage;
                }
                check(rejected, "describe_mixed accepted mismatched FieldReference::matches_address");
                break;
            }
        }
    }

    // 5. Stale / forged BorrowCall mutations must fail in describe_mixed or compile_mixed.
    if (!plan.borrow_calls.empty()) {
        // Mismatched borrowed_calls count on PlannedMethod.
        {
            auto broken = plan;
            bool edited = false;
            for (auto& row : broken.methods) {
                if (row.borrowed_calls) {
                    --row.borrowed_calls;
                    edited = true;
                    break;
                }
            }
            check(edited, "expected nonzero borrowed_calls");
            bool rejected = false;
            try {
                (void)aot::describe_mixed(broken, table);
            } catch (const Failure& f) {
                rejected = f.code == Error::BadImage;
            }
            check(rejected, "describe_mixed accepted mismatched borrowed_calls count");
        }
        // Cleared borrow_calls + zeroed borrowed_calls must produce a different proof.
        {
            auto stale = plan;
            stale.borrow_calls.clear();
            for (auto& row : stale.methods) row.borrowed_calls = 0;
            auto bad = original;
            bad.proof = aot::describe_mixed(stale, table);
            reject_package(table, entry, state, selected, bad, "accepted plan with cleared borrow_calls");
        }
        // Mutating a BorrowCall site's result permission without matching proof must throw BadImage.
        {
            auto broken = plan;
            const auto& first = *broken.borrow_calls.begin();
            const auto caller = first.first;
            const auto offset = first.second.begin()->first;
            bool mutated = false;
            for (auto& row : broken.methods) {
                if (row.id != caller) continue;
                for (auto& site : row.checked.sites) {
                    if (site.il_offset == offset && site.op == ir::ManagedOp::Call) {
                        site.result.readonly_byref = !site.result.readonly_byref;
                        mutated = true;
                        break;
                    }
                }
            }
            check(mutated, "expected surviving borrow call site");
            bool rejected = false;
            try {
                (void)aot::describe_mixed(broken, table);
            } catch (const Failure& f) {
                rejected = f.code == Error::BadImage;
            }
            check(rejected, "describe_mixed accepted mismatched BorrowCall site");
        }
    }

    std::printf("tamper OK (NCB1=%zu words, field_refs=%zu, borrow_callers=%zu)\n",
                proof_words.size() - trailer, plan.field_references.size(), plan.borrow_calls.size());
}

void verify_parity(const types::BindingScope& scope, Index token, const char* method_name,
                   int input, bool expect_nre, int expected_value, bool check_budgets) {
    // Discover whether NativeCallees has any methods to compile.
    bool has_callees = false;
    {
        types::InstantiationTable table(scope);
        const auto entry = table.entry({0, token});
        const auto plan = prepare::plan_managed(table, entry);
        has_callees = plan.methods.size() > 1;
    }

    const auto baseline = execute_once(scope, token, input, Mode::Interpreter, 100000);
    if (expect_nre) {
        check(baseline.faulted && baseline.error == Error::ManagedException,
              "expected NullReferenceException in interpreter");
    } else {
        check(!baseline.faulted && baseline.value == expected_value,
              "unexpected return value in interpreter");
    }

    const Mode modes[] = {Mode::NativeRoot, Mode::NativeCallees, Mode::Native};
    for (const auto mode : modes) {
        if (mode == Mode::NativeCallees && !has_callees) continue;
        const auto actual = execute_once(scope, token, input, mode, 100000);
        check(actual.faulted == baseline.faulted &&
              actual.value == baseline.value &&
              actual.error == baseline.error &&
              actual.image_index == baseline.image_index &&
              actual.token == baseline.token &&
              actual.il_offset == baseline.il_offset &&
              actual.steps == baseline.steps &&
              actual.collection_calls == baseline.collection_calls &&
              actual.filters == baseline.filters &&
              actual.cleanups == baseline.cleanups &&
              actual.handlers == baseline.handlers &&
              actual.wrote_heap == baseline.wrote_heap &&
              actual.trace.points == baseline.trace.points,
              "AOT/mixed execution diverged from interpreter");
        check(actual.compiled_entries > 0, "expected compiled entries");
        if (mode == Mode::Native) {
            check(actual.interpreted_entries == 0, "unexpected interpreted entry in full native mode");
        }
    }

    if (check_budgets) {
        check(baseline.steps > 0 && baseline.steps <= 2000, "unexpected step count for budget sweep");
        for (std::uint64_t cutoff = 1; cutoff <= baseline.steps; ++cutoff) {
            const auto ref = execute_once(scope, token, input, Mode::Interpreter, cutoff);
            if (cutoff < baseline.steps) {
                check(ref.faulted && ref.error == Error::LimitExceeded && ref.steps == cutoff,
                      "interpreter budget cutoff did not stop at exact step");
            } else {
                check(ref.faulted == baseline.faulted && ref.value == baseline.value &&
                      ref.error == baseline.error && ref.il_offset == baseline.il_offset &&
                      ref.steps == baseline.steps,
                      "interpreter exact-step budget diverged from full run");
            }
            for (const auto mode : modes) {
                if (mode == Mode::NativeCallees && !has_callees) continue;
                const auto cur = execute_once(scope, token, input, mode, cutoff);
                check(cur.faulted == ref.faulted &&
                      cur.value == ref.value &&
                      cur.error == ref.error &&
                      cur.image_index == ref.image_index &&
                      cur.token == ref.token &&
                      cur.il_offset == ref.il_offset &&
                      cur.steps == ref.steps &&
                      cur.trace.points == ref.trace.points,
                      "budget prefix diverged between interpreter and AOT/mixed");
            }
        }
    }

    if (expect_nre) {
        std::printf("%s(%d)=NRE img=%u tok=%08X IL=%u steps=%llu budgets=%s OK\n",
                    method_name, input, baseline.image_index, baseline.token,
                    baseline.il_offset, baseline.steps, check_budgets ? "all" : "full");
    } else {
        std::printf("%s(%d)=%d steps=%llu GC=%llu filters=%llu handlers=%llu budgets=%s OK\n",
                    method_name, input, baseline.value, baseline.steps, baseline.collection_calls,
                    baseline.filters, baseline.handlers, check_budgets ? "all" : "full");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        std::vector<loader::CatalogImage> owned;
        bool framework = false;
        int i = 1;
        std::string type_name, method_name;
        struct RunSpec {
            int input;
            bool nre;
            int expected;
            bool budgets;
        };
        std::vector<RunSpec> runs;
        bool do_tamper = false;
        while (i < argc) {
            const std::string_view arg(argv[i]);
            if (arg == "--framework") {
                framework = true;
                ++i;
                continue;
            }
            if (arg == "--method") {
                check(i + 2 < argc, "missing --method args");
                type_name = argv[i + 1];
                method_name = argv[i + 2];
                i += 3;
                continue;
            }
            if (arg == "--run" || arg == "--budgets") {
                check(i + 2 < argc, "missing --run/--budgets args");
                const int input = std::stoi(argv[i + 1]);
                const std::string_view spec(argv[i + 2]);
                const bool nre = spec == "NRE";
                runs.push_back({input, nre, nre ? 0 : std::stoi(argv[i + 2]), arg == "--budgets"});
                i += 3;
                continue;
            }
            if (arg == "--tamper") {
                do_tamper = true;
                ++i;
                continue;
            }
            const auto bytes = read_file(argv[i]);
            owned.emplace_back(Bytes{bytes.data(), static_cast<Index>(bytes.size())}, framework);
            ++i;
        }
        check(!owned.empty() && !type_name.empty() && !method_name.empty() && !runs.empty(),
              "incomplete borrows_mixed arguments");
        std::vector<const metadata::CliImage*> cli_images;
        std::vector<const loader::FrameworkInput*> grants;
        for (const auto& item : owned) {
            cli_images.push_back(item.get());
            if (item.grant()) grants.push_back(item.grant());
        }
        types::BindingScope scope(std::move(cli_images), grants);
        const auto token = scope.image(0).resolve_i32(type_name, method_name, "i32(i32)");
        if (do_tamper) {
            test_tamper(scope, token);
        }
        for (const auto& spec : runs) {
            verify_parity(scope, token, method_name.c_str(), spec.input, spec.nre, spec.expected,
                          spec.budgets);
        }
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "borrows_mixed failure: %s img=%u tok=%08X IL=%u steps=%llu\n",
                     failure.reason, failure.image_index, failure.token, failure.il_offset,
                     failure.steps);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "borrows_mixed exception: %s\n", error.what());
    }
    return 1;
}
