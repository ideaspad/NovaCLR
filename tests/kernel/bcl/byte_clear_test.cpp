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
    const auto token = table.scope().image(0).resolve_i32("RawClear.Cases", name, "i32()");
    return prepare::plan_managed(table, table.entry({0, token}));
}

struct Observation {
    Id producer = 0, cast = 0, transfer = 0, consumer = 0, wrapper = 0, import = 0;
    Id casts = 0, calls = 0, steps = 0, writes = 0, probes = 0, native = 0;
    std::vector<Id> stores, reads;
    static void visit(void* user, Id method, Id, Id offset) noexcept {
        auto& o = *static_cast<Observation*>(user);
        if (method == o.producer && offset == o.cast) ++o.casts;
        if (method == o.producer && offset == o.transfer) ++o.calls;
        if (method == o.wrapper && offset == o.import) ++o.native;
        if (method != o.consumer) return;
        ++o.steps;
        for (const auto site : o.stores) if (site == offset) ++o.writes;
        for (const auto site : o.reads) if (site == offset) ++o.probes;
    }
};

void inspect(types::InstantiationTable& table, const prepare::PlannedMethod& method,
             const ir::ManagedSite& site, Observation& o) {
    const auto& checked = method.checked;
    check(!o.producer && valid_zero_window_site(table, method.id, site, &checked), "invalid original cast");
    const auto edge = zero_window_detail::transfer(table, method.id, site);
    o.producer = method.id;
    o.cast = site.il_offset;
    o.transfer = edge.offset;
    o.consumer = zero_window_detail::checked_target(table, method.id, site, checked, edge);
    check(o.consumer && table.type(site.result.type).element == 5, "not a byte consumer");
    auto bad = site;
    bad.binding.value.type = bad.result.type = table.primitive(0x18);
    check(!valid_zero_window_site(table, method.id, bad, &checked), "word/byte confusion");
    bad = site;
    bad.roots.clear();
    check(!valid_zero_window_site(table, method.id, bad, &checked), "missing owner");
    auto altered = checked;
    for (auto& item : altered.sites) {
        if (item.il_offset == o.transfer) item.binding.symbol = o.producer;
    }
    check(!valid_zero_window_site(table, method.id, site, &altered), "altered handoff");
}

void inspect_operation(types::InstantiationTable& table, Id caller, const ir::ManagedSite& site) {
    check(valid_byte_clear_site(table, caller, site), "rejected true clear use");
    auto bad = site;
    ++bad.il_offset;
    check(!valid_byte_clear_site(table, caller, bad), "offset inside operand");
    bad = site;
    bad.roots.clear();
    check(!valid_byte_clear_site(table, caller, bad), "unrooted clear operation");
    bad = site;
    bad.binding.parameters[0].readonly_byref = true;
    check(!valid_byte_clear_site(table, caller, bad), "readonly input");
    bad = site;
    bad.binding.function = caller;
    check(!valid_byte_clear_site(table, caller, bad), "unrelated permission");
    bad = site;
    ++bad.destination;
    check(!valid_byte_clear_site(table, caller, bad), "altered result slot");
    bad = site;
    bad.binding.symbol = caller;
    check(!valid_byte_clear_site(table, caller, bad), "wrong closed method");
}

void exercise(const types::BindingScope& scope, const char* name, int expected, bool large, bool empty) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    const auto plan = prepare_case(table, name);
    Observation o;
    for (const auto& method : plan.methods) {
        for (const auto& site : method.checked.sites) {
            if (site.binding.service == stage) inspect(table, method, site, o);
            if (site.binding.service != static_cast<Id>(Service::ClearBytes)) continue;
            check(!o.wrapper, "multiple imports");
            o.wrapper = method.id;
            o.import = site.il_offset;
            validate_restricted_site(table, method.id, site);
            auto bad = site;
            ++bad.il_offset;
            try {
                validate_restricted_site(table, method.id, bad);
                check(false, "altered pinned leaf");
            } catch (const Failure& f) {
                check(f.code == Error::Unsupported && !f.steps, "wrong leaf rejection");
            }
        }
    }
    for (const auto& method : plan.methods) {
        if (method.id != o.consumer) continue;
        for (const auto& site : method.checked.sites) {
            const auto op = static_cast<Service>(site.binding.service);
            if (site.op == ir::ManagedOp::StoreIndirect) o.stores.push_back(site.il_offset);
            if (op != Service::ReadUnaligned && op != Service::WriteUnaligned) continue;
            inspect_operation(table, method.id, site);
            (op == Service::ReadUnaligned ? o.reads : o.stores).push_back(site.il_offset);
        }
    }
    check(o.consumer && o.wrapper && !o.stores.empty() && !o.reads.empty(), "missing original IL path");
    const auto program = runtime::compile_calls(plan, state);
    runtime::ManagedServices services{table, layouts, heap, true};
    runtime::CallStatus status;
    interp::Execution execution{100000};
    execution.user = &o;
    execution.method_trace = Observation::visit;
    const auto result = runtime::invoke_calls(program, state, nullptr, 0, execution, {}, &status, &services);
    std::cout << name << " value=" << result << " casts=" << o.casts << " transfer=" << o.calls
              << " consumer=" << o.steps << " stores=" << o.writes << " reads=" << o.probes
              << " import=" << o.native << " heap=" << status.wrote_heap
              << " collections=" << status.stress_collections << '\n';
    check(result == expected && !status.faulted && status.stress_collections, "bad result under pressure");
    check(o.casts == 1 && o.calls == 1 && o.steps, "skipped or replayed handoff");
    check(o.native == Id(large) && o.probes == Id(large), "missing or repeated pinned call");
    check((empty || large) ? !o.writes : o.writes > 0, "wrong managed stores");
    check(empty || status.wrote_heap, "heap write was not reported");
}

}  // namespace

int main() {
    try {
        const Input cases("Clear.dll"), core_file("System.Private.CoreLib.dll"), runtime_file("System.Runtime.dll");
        const Input interop_file("System.Runtime.InteropServices.dll");
        const metadata::CliImage dll(cases.view());
        const loader::FrameworkInput core(core_file.view(), "win-x64");
        const loader::FrameworkInput runtime(runtime_file.view(), "win-x64");
        const loader::FrameworkInput interop(interop_file.view(), "win-x64");
        const types::BindingScope scope({&dll, &core.image(), &runtime.image(), &interop.image()},
                                        {&core, &runtime, &interop});
        exercise(scope, "Default", 57, false, true);
        exercise(scope, "Bytes1", 31, false, false);
        exercise(scope, "Struct", 102, false, false);
        exercise(scope, "Bytes65", 95, false, false);
        exercise(scope, "Wide", 102, true, false);
        exercise(scope, "OnlyLarge", 0, true, false);
    } catch (const Failure& f) {
        std::cerr << f.reason << " token " << std::hex << f.token << " IL " << f.il_offset << '\n';
        return 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

