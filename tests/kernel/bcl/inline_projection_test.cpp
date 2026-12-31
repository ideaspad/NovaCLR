#include "bcl/net10/inline_element.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using namespace bcl::net10;
using Id = std::uint32_t;
constexpr auto stage = static_cast<Id>(Service::InlineElement);

void check(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

struct Input {
    std::vector<std::uint8_t> bytes;
    explicit Input(const char* name) {
        std::ifstream file(name, std::ios::binary | std::ios::ate);
        const std::streamoff size = file.tellg();
        check(size > 0 && size <= UINT32_MAX, "invalid image size");
        bytes.resize(static_cast<std::size_t>(size));
        file.seekg(0);
        check(!!file.read(reinterpret_cast<char*>(bytes.data()), size), "image read");
    }
    Bytes view() const { return {bytes.data(), static_cast<Id>(bytes.size())}; }
};

prepare::CallPlan prepare_case(types::InstantiationTable& table, const char* name) {
    const auto token = table.scope().image(0).resolve_i32("Cells.Cases", name, "i32()");
    return prepare::plan_managed(table, table.entry({0, token}));
}

struct Observation {
    struct Call { Id method, offset, count = 0; };
    std::vector<Call> sites;

    static void visit(void* user, Id method, Id, Id il) noexcept {
        auto& o = *static_cast<Observation*>(user);
        for (auto& site : o.sites) if (method == site.method && il == site.offset) ++site.count;
    }
};

void inspect(types::InstantiationTable& table, const prepare::PlannedMethod& method,
             const ir::ManagedSite& site, Observation& o) {
    check(valid_inline_site(table, method.id, site), "rejected actual projection");
    const auto valid = [&](const ir::ManagedSite& bad) { return valid_inline_site(table, method.id, bad); };
    auto bad = site;
    bad.roots.clear();
    check(!valid(bad), "missing live owner");
    bad = site;
    bad.roots.push_back({site.source, site.binding.parameters[0]});
    check(!valid(bad), "duplicate source");
    bad = site;
    bad.binding.parameters[0].readonly_byref = true;
    check(!valid(bad), "changed input permission");
    bad = site;
    bad.result.readonly_byref = bad.binding.value.readonly_byref = true;
    check(!valid(bad), "changed output permission");
    bad = site;
    bad.binding.function = method.id;
    check(!valid(bad), "unrelated permission");
    bad = site;
    bad.binding.symbol = method.id;
    check(!valid(bad), "altered symbol");
    bad = site;
    ++bad.il_offset;
    check(!valid(bad), "offset inside call operand");
    bad = site;
    bad.input_facts.clear();
    check(!valid(bad), "unproven input");
    bad = site;
    bad.binding.service = static_cast<Id>(Service::ReinterpretByRef);
    check(!valid(bad), "altered service");
    bad = site;
    bad.destination++;
    check(!valid(bad), "altered destination");
    if (site.binding.service == stage) {
        const auto& args = table.method(site.binding.symbol).arguments;
        bad = site;
        bad.binding.value.type = bad.result.type = args.front();
        check(!valid(bad), "altered element");
        o.sites.push_back({method.id, site.il_offset});
    }
}

void exercise(const types::BindingScope& scope, const char* name, int expected, Id casts) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    const auto plan = prepare_case(table, name);
    Observation o;
    for (const auto& method : plan.methods) {
        if (method.definition.image) continue;
        for (const auto& site : method.checked.sites) {
            if (site.binding.service == stage || site.binding.service == static_cast<Id>(Service::InlineBorrow)) {
                inspect(table, method, site, o);
            }
        }
    }
    check(!o.sites.empty(), "no ordinary managed helper");
    const auto program = runtime::compile_calls(plan, state);
    runtime::ManagedServices services{table, layouts, heap, true};
    runtime::CallStatus status;
    interp::Execution execution{100000};
    execution.user = &o;
    execution.method_trace = Observation::visit;
    const auto result = runtime::invoke_calls(program, state, nullptr, 0, execution, {}, &status, &services);
    Id calls = 0;
    for (const auto& site : o.sites) calls += site.count;
    std::cout << name << " value=" << result << " casts=" << calls
              << " collections=" << status.stress_collections << '\n';
    check(result == expected && !status.faulted && status.stress_collections, "bad result under pressure");
    check(calls == casts, "skipped or replayed inline cast");
}

}  // namespace

int main() {
    try {
        const Input cases("Inline.dll"), core_file("System.Private.CoreLib.dll"), runtime_file("System.Runtime.dll");
        const Input interop_file("System.Runtime.InteropServices.dll");
        const metadata::CliImage dll(cases.view());
        const loader::FrameworkInput core(core_file.view(), "win-x64");
        const loader::FrameworkInput runtime(runtime_file.view(), "win-x64");
        const loader::FrameworkInput interop(interop_file.view(), "win-x64");
        const types::BindingScope scope({&dll, &core.image(), &runtime.image(), &interop.image()},
                                        {&core, &runtime, &interop});
        exercise(scope, "Aliases", 76, 4);
        exercise(scope, "Independent", 69, 4);
        exercise(scope, "Nested", 25, 6);
        exercise(scope, "Copy", 31, 4);
        exercise(scope, "Neighbors", 1845, 2);
        exercise(scope, "Mutable", 4, 1);
        exercise(scope, "Immutable", 4, 1);
        exercise(scope, "Crop", 3, 1);
    } catch (const Failure& f) {
        std::cerr << f.reason << " token " << std::hex << f.token << " IL " << f.il_offset << '\n';
        return 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

