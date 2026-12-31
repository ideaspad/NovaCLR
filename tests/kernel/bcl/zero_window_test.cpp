#include "bcl/net10/zero_window.h"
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
constexpr auto stage = static_cast<Id>(Service::StageZeroWindow);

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
    const auto token = table.scope().image(0).resolve_i32("UserWrites.Cases", name, "i32()");
    return prepare::plan_managed(table, table.entry({0, token}));
}

struct Observation {
    Id caller = 0, cast = 0, transfer = 0, consumer = 0;
    Id requests = 0, calls = 0, steps = 0, writes = 0;
    std::vector<Id> stores;

    static void visit(void* user, Id method, Id, Id il) noexcept {
        auto& o = *static_cast<Observation*>(user);
        if (method == o.caller && il == o.cast) ++o.requests;
        if (method == o.caller && il == o.transfer) ++o.calls;
        if (method != o.consumer) return;
        ++o.steps;
        for (const auto offset : o.stores) if (offset == il) ++o.writes;
    }
};

void inspect(types::InstantiationTable& table, const prepare::PlannedMethod& method,
             const ir::ManagedSite& site, Observation& o) {
    const auto& checked = method.checked;
    check(!o.caller && valid_zero_window_site(table, method.id, site, &checked), "invalid original grant");
    const auto edge = zero_window_detail::transfer(table, method.id, site);
    o.caller = method.id;
    o.cast = site.il_offset;
    o.transfer = edge.offset;
    o.consumer = zero_window_detail::checked_target(table, method.id, site, checked, edge);
    check(o.consumer != 0, "missing ordinary consumer");

    auto bad = site;
    bad.roots.clear();
    check(!valid_zero_window_site(table, method.id, bad, &checked), "grant stripped of roots");
    bad = site;
    bad.binding.parameters[0].readonly_byref = true;
    check(!valid_zero_window_site(table, method.id, bad, &checked), "readonly source");
    bad = site;
    bad.binding.function = o.consumer;
    check(!valid_zero_window_site(table, method.id, bad, &checked), "unrelated permission");

    auto altered = checked;
    for (auto& item : altered.sites) {
        if (item.il_offset == o.transfer) item.binding.symbol = o.caller;
    }
    check(!valid_zero_window_site(table, method.id, site, &altered), "modified consumer");
    const auto bytes = [&](Id id) {
        const auto target = table.method(id).definition;
        return table.scope().image(target.image).body(target.token).il.size;
    };
    auto budget = 3u * (bytes(method.id) + bytes(o.consumer));
    require_zero_window_site(table, method.id, checked, site, budget);
    check(!budget, "wrong producer/consumer budget");
    budget = 3u * bytes(method.id);
    try {
        require_zero_window_site(table, method.id, checked, site, budget);
        check(false, "uncosted consumer");
    } catch (const Failure& f) {
        check(f.code == Error::LimitExceeded && !budget && !f.steps && f.il_offset == site.il_offset &&
              f.token == method.definition.token, "wrong limit position");
    }
}

void exercise(const types::BindingScope& scope, const char* name, int expected, Id words) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    const auto plan = prepare_case(table, name);
    Observation o;
    for (const auto& method : plan.methods) {
        for (const auto& site : method.checked.sites) {
            if (site.binding.service == stage) inspect(table, method, site, o);
        }
    }
    for (const auto& method : plan.methods) {
        if (method.id != o.consumer) continue;
        for (const auto& site : method.checked.sites) {
            if (site.op != ir::ManagedOp::StoreIndirect) continue;
            check(site.binding.value.kind == ir::Kind::NativeInt && !site.binding.service,
                  "expected original stind.i");
            o.stores.push_back(site.il_offset);
        }
    }
    check(!o.stores.empty(), "missing checked consumer body");

    const auto program = runtime::compile_calls(plan, state);
    runtime::ManagedServices services{table, layouts, heap, true};
    runtime::CallStatus status;
    interp::Execution execution{100000};
    execution.user = &o;
    execution.method_trace = Observation::visit;
    try {
        const auto result = runtime::invoke_calls(program, state, nullptr, 0, execution, {}, &status, &services);
        check(expected >= 0 && result == expected && !status.faulted, "bad result under pressure");
        check(o.steps && (words ? o.writes >= words : !o.writes), "wrong managed store coverage");
    } catch (const Failure& f) {
        if (expected >= 0) throw;
        const auto def = table.method(o.caller).definition;
        check(f.code == Error::Unsupported && f.token == def.token && f.il_offset == o.transfer &&
              f.image_index == def.image && f.steps == execution.executed && !o.steps && !o.writes,
              "range error entered consumer or lost its original position");
    }
    check(o.requests == 1 && o.calls == 1 && status.stress_collections, "replayed call or no pressure");
    std::cout << name << " producer=" << o.requests << " transfer=" << o.calls
              << " consumer=" << o.steps << " stores=" << o.writes
              << " collections=" << status.stress_collections << '\n';
}

}  // namespace

int main() {
    try {
        const Input cases("Zero.dll"), core_file("System.Private.CoreLib.dll"), runtime_file("System.Runtime.dll");
        const Input interop_file("System.Runtime.InteropServices.dll");
        const metadata::CliImage dll(cases.view());
        const loader::FrameworkInput core(core_file.view(), "win-x64");
        const loader::FrameworkInput runtime(runtime_file.view(), "win-x64");
        const loader::FrameworkInput interop(interop_file.view(), "win-x64");
        const types::BindingScope scope({&dll, &core.image(), &runtime.image(), &interop.image()},
                                        {&core, &runtime, &interop});
        exercise(scope, "Refs", 21, 13);
        exercise(scope, "Nested", 0, 27);
        exercise(scope, "Partial", 78, 4);
        exercise(scope, "Empty", 0, 0);
        exercise(scope, "Default", 51, 0);
        exercise(scope, "Single", 71, 1);
        exercise(scope, "Loop", 31, 5);
        exercise(scope, "Oversize", -1, 0);
        exercise(scope, "Split", -1, 0);
    } catch (const Failure& f) {
        std::cerr << f.reason << " token " << std::hex << f.token << " IL " << f.il_offset << '\n';
        return 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

