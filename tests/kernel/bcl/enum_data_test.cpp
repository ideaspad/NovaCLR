#include "bcl/net10/enum_service.h"
#include "bcl/net10/type_query_internal.h"
#include "bcl/net10/type_queries.h"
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
    const auto token = table.scope().image(0).resolve_i32("EnumBoxes.Cases", name, "i32()");
    return prepare::plan_managed(table, table.entry({0, token}));
}

template<class Action>
void reject(Action action, const char* message) {
    try {
        action();
    } catch (const Failure& f) {
        check(f.code == Error::Unsupported && !f.steps, message);
        return;
    }
    check(false, message);
}

struct Observation {
    struct Event {
        Id caller, offset;
        Service service;
        Id count = 0;
    };
    std::vector<Event> events;
    static void visit(void* user, Id method, Id, Id offset) noexcept {
        auto& o = *static_cast<Observation*>(user);
        for (auto& event : o.events) {
            if (event.caller == method && event.offset == offset) ++event.count;
        }
    }
    Id calls(Service op) const {
        Id count = 0;
        for (const auto& event : events) if (event.service == op) count += event.count;
        return count;
    }
};

void inspect(types::InstantiationTable& table, Id caller, const ir::ManagedSite& site, Observation& o) {
    const auto op = static_cast<Service>(site.binding.service);
    if (op != Service::RawObjectView && op != Service::RawObjectData &&
        op != Service::EnumIntegerView && op != Service::PrimitiveElement) return;
    const auto valid = [&](const ir::ManagedSite& value) {
        return op == Service::PrimitiveElement ? metadata_site(table, caller, value) :
                                                raw_data_site(table, caller, value);
    };
    check(valid(site), "invalid original grant");
    validate_restricted_site(table, caller, site);
    o.events.push_back({caller, site.il_offset, op});
    auto bad = site;
    ++bad.il_offset;
    check(!valid(bad), "offset inside an operand");
    bad = site;
    bad.roots.clear();
    check(!valid(bad), "missing live owner");
    bad = site;
    bad.roots.push_back({site.source, site.binding.parameters.front()});
    check(!valid(bad), "duplicate source");
    bad = site;
    bad.binding.function = caller;
    check(!valid(bad), "unrelated permission");
    bad = site;
    bad.binding.parameters.front().readonly_byref = true;
    check(!valid(bad), "changed input permission");
    bad = site;
    bad.source = bad.destination = 0;
    check(!valid(bad), "input substituted with a frame slot");
    if (op == Service::PrimitiveElement) {
        const auto def = table.method(site.binding.symbol).definition;
        reject([&] { classify_service(table.scope(), def, {op}); }, "direct grant on internal query");
    }
    Id budget = 0;
    try {
        reserve_restricted_site(table, caller, site, budget);
        check(false, "unmetered projection");
    } catch (const Failure& f) {
        check(f.code == Error::LimitExceeded && !f.steps && f.il_offset == site.il_offset &&
              f.token == table.method(caller).definition.token, "budget charged at wrong instruction");
    }
}

void wrong_box(types::InstantiationTable& table, vm::ManagedHeap& heap, Id entry,
               const ir::ManagedSite& site) {
    vm::CallStack stack(2, 8);
    stack.enter({1, entry, 4, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();
    const auto slot = site.source;
    const auto invoke = [&] { execute_enum_service(site, values, heap, heap.layouts()); };
    values.set_reference(slot, heap.allocate(table.primitive(8)));
    reject(invoke, "boxed int is not a boxed enum");
    values.set_reference(slot, heap.allocate(table.szarray(table.primitive(5)), 8));
    reject(invoke, "array data is not a boxed enum");
}

void check_type_fact(types::InstantiationTable& table, const ir::ManagedBinding& binding, Service op) {
    using ir::Fact;
    using ir::FactKind;
    const auto first = table.primitive(8);
    if (op == Service::ObjectGetType) {
        Fact input{FactKind::NonNull, 0, 0, first};
        const auto fold = [&] { return fold_call(table, binding, &input, 1); };
        check(fold() == Fact{FactKind::Type, first}, "exact integral box");
        input.kind = FactKind::MaybeReference;
        check(fold().kind != FactKind::Type, "maybe-null box");
        input = {FactKind::NonNull};
        check(fold().kind != FactKind::Type, "missing allocation identity");
        input = {FactKind::Null};
        check(fold().kind != FactKind::Type, "null box");
    } else {
        Fact args[2]{{FactKind::Type, first}, {FactKind::Type, first}};
        const auto fold = [&] { return fold_call(table, binding, args, 2); };
        check(fold() == Fact{FactKind::I32, 0}, "same type");
        args[1].bits = table.primitive(9);
        check(fold().kind != FactKind::I32, "same-width identity conflation");
        args[1] = {FactKind::NonNull, 0, 0, first};
        check(fold().kind != FactKind::I32, "object class treated as represented type");
        args[0] = args[1] = {FactKind::Type};
        check(fold().kind != FactKind::I32, "missing represented type");
    }
}

void exercise(const types::BindingScope& scope, const char* name, int expected, Id probes, Id casts,
              bool require_type_check = false) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    const auto plan = prepare_case(table, name);
    Observation o;
    for (const auto& method : plan.methods) {
        for (const auto& site : method.checked.sites) {
            inspect(table, method.id, site, o);
            if (require_type_check && !site.binding.service && site.binding.symbol &&
                (site.op == ir::ManagedOp::Call || site.op == ir::ManagedOp::CallVirt)) {
                const auto def = table.method(site.binding.symbol).definition;
                for (auto op : {Service::ObjectGetType, Service::TypeInequality}) {
                    if (query_detail::has_projection(scope, def, op)) {
                        o.events.push_back({method.id, site.il_offset, op});
                        check_type_fact(table, site.binding, op);
                    }
                }
            }
            if (site.binding.service == static_cast<Id>(Service::RawObjectData)) {
                wrong_box(table, heap, plan.entry, site);
            }
            if (site.op != ir::ManagedOp::Call || site.binding.service || !site.binding.symbol ||
                !raw_data::describe(scope, table.method(site.binding.symbol).definition).cast) continue;
            Id budget = 50000;
            raw_data::require_use(table, method.id, site, budget);
            auto bad = site;
            bad.roots.clear();
            reject([&] { raw_data::require_use(table, method.id, bad, budget); }, "unknown source");
            reject([&] { raw_data::require_use(table, plan.entry, site, budget); }, "wrong caller");
        }
    }
    const auto program = runtime::compile_calls(plan, state);
    runtime::ManagedServices services{table, layouts, heap, true};
    runtime::CallStatus status;
    interp::Execution execution{100000};
    execution.user = &o;
    execution.method_trace = Observation::visit;
    const auto result = runtime::invoke_calls(program, state, nullptr, 0, execution, {}, &status, &services);
    std::cout << name << " value=" << result << " view=" << o.calls(Service::RawObjectView)
              << " payload=" << o.calls(Service::RawObjectData) << " reads=" << o.calls(Service::EnumIntegerView)
              << " queries=" << o.calls(Service::PrimitiveElement)
              << " types=" << o.calls(Service::ObjectGetType) << " checks=" << o.calls(Service::TypeInequality)
              << " collections=" << status.stress_collections << '\n';
    check(result == expected && !status.faulted && status.stress_collections, "bad result under pressure");
    if (require_type_check) {
        check(o.calls(Service::ObjectGetType) == 2 && o.calls(Service::TypeInequality) == 1,
              "type comparison did not execute exactly once");
    }
    check(o.calls(Service::RawObjectView) == 2 * probes && o.calls(Service::RawObjectData) == 2 * probes &&
          o.calls(Service::PrimitiveElement) == probes && o.calls(Service::EnumIntegerView) == casts,
          "skipped, repeated or bypassed raw data instruction");
}

}  // namespace

int main() {
    try {
        const Input cases("EnumBoxes.dll"), core_file("System.Private.CoreLib.dll"), runtime_file("System.Runtime.dll");
        const Input interop_file("System.Runtime.InteropServices.dll");
        const metadata::CliImage dll(cases.view());
        const loader::FrameworkInput core(core_file.view(), "win-x64");
        const loader::FrameworkInput runtime(runtime_file.view(), "win-x64");
        const loader::FrameworkInput interop(interop_file.view(), "win-x64");
        const types::BindingScope scope({&dll, &core.image(), &runtime.image(), &interop.image()},
                                        {&core, &runtime, &interop});
        exercise(scope, "Equal0", 1, 1, 0);
        exercise(scope, "Equal1", 1, 1, 0);
        exercise(scope, "Equal2", 1, 1, 2);
        exercise(scope, "Equal3", 1, 1, 2);
        exercise(scope, "Equal4", 1, 1, 2);
        exercise(scope, "Equal5", 1, 1, 2);
        exercise(scope, "Equal6", 1, 1, 2);
        exercise(scope, "Equal7", 1, 1, 2);
        exercise(scope, "Different7", 0, 1, 2);
        exercise(scope, "Identity", 1, 0, 0);
        exercise(scope, "PeerType", 0, 0, 0);
        exercise(scope, "Null", 0, 0, 0);
        exercise(scope, "Contains0", 1, 1, 0, true);
        exercise(scope, "Missing0", 0, 1, 0, true);
        exercise(scope, "Contains1", 1, 1, 0, true);
        exercise(scope, "Missing1", 0, 1, 0, true);
        exercise(scope, "Contains2", 1, 1, 2, true);
        exercise(scope, "Missing2", 0, 1, 2, true);
        exercise(scope, "Contains3", 1, 1, 2, true);
        exercise(scope, "Missing3", 0, 1, 2, true);
        exercise(scope, "Contains4", 1, 1, 2, true);
        exercise(scope, "Missing4", 0, 1, 2, true);
        exercise(scope, "Contains5", 1, 1, 2, true);
        exercise(scope, "Missing5", 0, 1, 2, true);
        exercise(scope, "Contains6", 1, 1, 2, true);
        exercise(scope, "Missing6", 0, 1, 2, true);
        exercise(scope, "Contains7", 1, 1, 2, true);
        exercise(scope, "Missing7", 0, 1, 2, true);
        exercise(scope, "EmptyMask", 1, 1, 2, true);
    } catch (const Failure& f) {
        std::cerr << f.reason << " token " << std::hex << f.token << " IL " << f.il_offset << '\n';
        return 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

