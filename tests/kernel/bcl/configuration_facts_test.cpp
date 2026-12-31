#include "bcl/net10/configuration_facts.h"
#include "il/decode.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/field_facts.h"
#include "prepare/managed_plan.h"
#include "prepare/write_analysis.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using Index = std::uint32_t;

void check(bool valid, const char* message) {
    if (!valid) {
        throw std::runtime_error(message);
    }
}

template<class Action>
void reject(Action action, Index token = 0) {
    try {
        action();
    } catch (const Failure& failure) {
        check(failure.code == Error::Unsupported, failure.reason);
        check(!token || failure.token == token, "unexpected rejection site");
        return;
    }
    throw std::runtime_error("configuration should have been rejected");
}

struct File {
    std::vector<std::uint8_t> contents;
    explicit File(const std::filesystem::path& path) {
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        const auto size = static_cast<std::streamoff>(input.tellg());
        check(size > 0 && size <= UINT32_MAX, "fixture size");
        contents.resize(static_cast<std::size_t>(size));
        input.seekg(0);
        input.read(reinterpret_cast<char*>(contents.data()), size);
        check(input.good(), "fixture read");
    }
    Bytes bytes() const { return {contents.data(), static_cast<Index>(contents.size())}; }
};

struct Trace {
    struct Event {
        Index method, offset;
    };
    std::array<Event, 512> events{};
    std::size_t count = 0;

    static void observe(void* context, Index method, Index, Index offset) noexcept {
        auto& self = *static_cast<Trace*>(context);
        if (self.count < self.events.size()) {
            self.events[self.count++] = {method, offset};
        }
    }

    Index hits(Index method, Index offset) const {
        Index result = 0;
        for (std::size_t i = 0; i < count; ++i) {
            result += events[i].method == method && events[i].offset == offset;
        }
        return result;
    }
};

void run(const std::filesystem::path& path, const std::filesystem::path& fx) {
    const metadata::CliImage cases(File(path).bytes());
    const loader::FrameworkInput core(File(fx / "System.Private.CoreLib.dll").bytes(), "win-x64");
    const loader::FrameworkInput runtime(File(fx / "System.Runtime.dll").bytes(), "win-x64");
    const types::BindingScope scope({&cases, &core.image(), &runtime.image()}, {&core, &runtime});
    types::InstantiationTable table(scope);
    const auto entry = [&](const char* name) {
        return table.entry({0, cases.resolve_i32("Nova.Tests.ConfigurationCases", name, "i32(i32)")});
    };
    // Pinned tokens select real IL for this test. The writer is proved
    // from its closed body and all normal successors, including failures.
    types::LayoutTable layouts(table);
    prepare::detail::WriteAnalysis writes;
    Index remaining = 1000000;
    const auto output = [&](types::MethodId caller, types::MethodId target, Index slot) {
        const auto source = table.method(caller).definition;
        for (const auto& ins : il::decode(scope.image(source.image).body(source.token).il)) {
            if (ins.code != il::Code::Call && ins.code != il::Code::Callvirt) continue;
            if (table.bind_method(caller, ins.operand) != target) continue;
            const auto* summary = writes.query(table, layouts, caller, target, ins.il_offset, remaining);
            if (!summary || !summary->permits(slot) || summary->arguments.size() != slot + 1) return false;
            for (Index i = 0; i < slot; ++i) {
                if (summary->permits(i)) return false;
            }
            return table.byref(summary->arguments[slot].referent) == table.method(target).parameters.back();
        }
        return false;
    };
    // Pinned 10.0.14 win-x64 MethodDefs and FieldDefs from independent IL inspection.
    const auto lookup = table.entry({1, 0x06000c0e});
    const auto data = table.entry({1, 0x06000c06});
    const auto numeric = table.entry({1, 0x0600287f});
    const auto parse = table.bind_method(numeric, 0x2b000607);
    const auto try_parse = table.bind_method(parse, 0x2b00046a);
    check(output(parse, try_parse, 3), "integer parser normal return write");
    check(!output(parse, try_parse, 2) && !output(parse, lookup, 1), "unrelated output or call");
    const auto keys = table.bind_field(lookup, 0x040003a2);
    const auto store = table.bind_field(data, 0x040003a1);
    check(configuration_null(table, keys) && configuration_null(table, store), "missing frozen fields");
    check(!configuration_null(table, table.bind_field(data, 0x040003a3)), "unrelated field");
    const auto read = entry("Read");
    check(output(read, lookup, 1) && !output(read, data, 0), "switch normal return write");
    prepare::FieldFacts results(table);
    check(results.normal_result(lookup) == ir::Fact{ir::FactKind::I32, 0}, "switch result");
    check(results.normal_result(data).kind == ir::FactKind::Null, "data result");
    check(results.normal_result(entry("Read")).kind == ir::FactKind::Unknown, "insufficient input facts");
    // The out proof for RuntimeResourceSet's cache must not grant any
    // execution shortcut for the generic dictionary or its lookup calls.
    const auto get_object = table.entry({1, 0x06002ce6});
    bool cache_lookup = false;
    bool locator_initialized = false;
    for (const auto& ins : il::decode(core.image().body(0x06002ce6).il)) {
        if (ins.code == il::Code::Callvirt && ins.il_offset == 0x3e) {
            const auto target = table.bind_method(get_object, ins.operand);
            check(table.method(target).definition.token == 0x0600a33b, "unexpected dictionary method");
            cache_lookup = output(get_object, target, 2);
        }
        if (ins.code == il::Code::Call && ins.il_offset == 0x10e) {
            const auto target = table.bind_method(get_object, ins.operand);
            check(table.method(target).definition.token == 0x06002cc4, "unexpected value constructor");
            const auto* summary = writes.query(table, layouts, get_object, target, ins.il_offset, remaining);
            locator_initialized = summary && summary->permits_fields(0);
        }
    }
    check(cache_lookup, "closed dictionary lookup normal return write");
    const auto* object_ctor = writes.query(table, layouts, get_object, table.entry({1, 0x060006ed}), 0, remaining);
    check(locator_initialized && !(object_ctor && object_ctor->permits_fields(0)),
          "resource locator initialization");
    const auto guard = table.entry({1, 0x060009bc});
    const auto guard_result = [&](ir::Fact input) { return results.normal_result(guard, &input, 1); };
    check(guard_result({ir::FactKind::StringLiteral, 38}) == ir::Fact{ir::FactKind::I32, 0},
          "literal guard return");
    check(guard_result({ir::FactKind::StringLiteral, 0}) == ir::Fact{ir::FactKind::I32, 1},
          "empty guard return");
    check(guard_result({ir::FactKind::Null}) == ir::Fact{ir::FactKind::I32, 1}, "null guard return");
    check(guard_result({ir::FactKind::NonEmptyString}) == ir::Fact{ir::FactKind::I32, 0},
          "nonempty strings with different lengths");
    check(guard_result({ir::FactKind::NonNull}).kind == ir::FactKind::Unknown, "unknown string length");
    check(results.normal_result(entry("Protected")).kind == ir::FactKind::Unknown,
          "summary crossed a protected region");
    prepare::FieldFacts exhausted(table);
    auto limits = exhausted.remaining();
    limits.results = 1;
    exhausted.restrict_budget(limits);
    check(exhausted.normal_result(lookup).kind == ir::FactKind::Unknown &&
          !exhausted.remaining().results, "truncated analysis published a result");
    for (const auto* name : {"Mixed", "Unbounded", "Writable"}) {
        reject([&] { prepare::plan_managed(table, entry(name)); });
    }
    reject([&] { prepare::plan_managed(table, entry("WriteSwitch")); }, 0x06000c0f);
    reject([&] { prepare::plan_managed(table, entry("WriteData")); }, 0x06000c07);
    reject([&] { prepare::plan_managed(table, entry("Direct")); }, 0x0600831b);
    reject([&] { prepare::plan_managed(table, entry("Compiled")); }, 0x0600831c);
    reject([&] { prepare::plan_managed(table, entry("Named")); }, 0x0600831a);

    const auto plan = prepare::plan_managed(table, read);
    bool retained = false;
    for (const auto& method : plan.methods) {
        if (method.id != read) continue;
        for (const auto& site : method.checked.sites) {
            if (site.op == ir::ManagedOp::Call && site.binding.symbol == lookup) {
                check(!site.binding.service && !site.binding.writes_last_argument, "legacy switch write grant");
                retained = true;
            }
        }
    }
    check(retained, "managed switch call removed");
    Index frozen = 0;
    for (const auto& field : plan.fields) {
        if (field.immutable_null) {
            check(field.reference && (field.id == keys || field.id == store), "foreign frozen field");
            ++frozen;
        }
    }
    check(frozen == 2, "incomplete plan");
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto program = runtime::compile_calls(plan, state);
    for (std::int32_t arg : {10, -100}) {
        Trace trace;
        runtime::CallStatus status;
        interp::Execution budget{1000};
        budget.method_trace = Trace::observe;
        budget.user = &trace;
        const auto result = runtime::invoke_calls(program, state, &arg, 1, budget, {}, &status, &services);
        check(result == arg && trace.count == budget.executed && status.stress_collections, "read result");
        check(trace.hits(lookup, 6) == 1 && trace.hits(lookup, 11) == 1 && trace.hits(lookup, 0x41) == 1 &&
              trace.hits(lookup, 0x46) == 1 && trace.hits(lookup, 0x5c) == 1, "lookup operations");
        check(trace.hits(data, 6) == 2 && trace.hits(data, 11) == 2, "missing GetData reads");
        check(trace.hits(guard, 4) == 1, "skipped managed string guard");
        check(!trace.hits(lookup, 0x1d) && !trace.hits(lookup, 0x51) && !trace.hits(data, 0x1f),
              "executed unreachable path");
        std::printf("Read(%d) = %d, %zu original instructions, %llu stress collections\n",
                    arg, result, trace.count, static_cast<unsigned long long>(status.stress_collections));
    }
    const auto nested = runtime::compile_calls(prepare::plan_managed(table, entry("Nested")), state);
    for (std::int32_t arg : {10, -100}) {
        Trace trace;
        runtime::CallStatus status;
        interp::Execution budget{1000};
        budget.method_trace = Trace::observe;
        budget.user = &trace;
        const auto result = runtime::invoke_calls(nested, state, &arg, 1, budget, {}, &status, &services);
        check(result == arg + 1 && trace.count == budget.executed, "lost nested output");
        check(trace.hits(lookup, 0x5c) == 1 && trace.hits(data, 6) == 2, "removed nested call or write");
    }
    reject([&] { state.store_reference(table.field(keys).owner, keys, {}); });
    vm::StaticState writable;
    for (const auto& type : plan.types) {
        writable.prepare_type(type.id, type.module, type.initializer, type.before_field_init);
    }
    writable.prepare_reference(store, table.field(store).owner);
    reject([&] { runtime::compile_calls(plan, writable); });
    // SR is internal and returns Boolean. Plan its real initializer and
    // query through the normal planner without publishing it as an i32 entry.
    const auto sr = prepare::plan_managed(table, table.entry({1, 0x06001f55}));
    bool initialized = false, checked_query = false;
    for (const auto& method : sr.methods) {
        initialized |= method.definition.token == 0x060023f3;
        checked_query |= method.id == lookup;
    }
    check(initialized && checked_query, "missing SR initialization");

    // Two switch names with different nonzero lengths share the same
    // TryGetSwitch instance. The first invocation must execute both stores.
    const auto init_plan = prepare::plan_managed(table, entry("Init"));
    const auto init = runtime::compile_calls(init_plan, state);
    const auto reader = table.entry({1, 0x06002cb8});
    for (std::int32_t arg : {41, -3}) {
        Trace trace;
        runtime::CallStatus status;
        interp::Execution budget{1000};
        budget.method_trace = Trace::observe;
        budget.user = &trace;
        const auto result = runtime::invoke_calls(init, state, &arg, 1, budget, {}, &status, &services);
        check(result == arg && trace.count == budget.executed, "ResourceReader entry");
        const auto expected = arg == 41 ? 1u : 0u;
        check(trace.hits(reader, 0x12) == expected && trace.hits(reader, 0x29) == expected &&
              trace.hits(lookup, 0x5c) == 2 * expected, "ResourceReader initialization order");
        Index fields = 0;
        for (const auto& field : init_plan.fields) {
            if (field.owner == table.method(reader).owner) {
                const auto token = table.field(field.id).definition.token;
                const auto& rows = core.image().tables();
                const auto name = rows.string(rows.column(token, 1));
                const bool custom = name == "<AllowCustomResourceTypes>k__BackingField";
                check(custom || name == "<EnableUnsafeBinaryFormatterSerialization>k__BackingField",
                      "unexpected reader field");
                check(state.load(field.owner, field.id) == (custom ? 1u : 0u), "wrong reader default");
                ++fields;
            }
        }
        check(fields == 2, "missing reader fields");
        std::printf("Init(%d) = %d, %zu original instructions, %u initializer runs\n",
                    arg, result, trace.count, trace.hits(reader, 0));
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "expected ConfigurationCases.dll and shared framework directory");
        run(argv[1], argv[2]);
        std::puts("Configuration facts, original reads, and conflicting plans passed");
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%s token=%08x il=%08x\n", error.reason, error.token, error.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
