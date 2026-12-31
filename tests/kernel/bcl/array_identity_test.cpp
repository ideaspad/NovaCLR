#include "bcl/net10/array_identity.h"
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
constexpr auto identity = static_cast<Id>(Service::ExactArrayIdentity);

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
    const auto token = table.scope().image(0).resolve_i32("UserArrays.Cases", name, "i32()");
    return prepare::plan_managed(table, table.entry({0, token}));
}

void tamper(const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    auto plan = prepare_case(table, "Multiple");
    std::vector<ir::ManagedSite*> calls;
    for (auto& method : plan.methods) {
        if (method.id != plan.entry) continue;
        for (auto& site : method.checked.sites) {
            if (site.binding.service == identity) calls.push_back(&site);
        }
    }
    check(calls.size() == 2 && calls[0]->binding.symbol != calls[1]->binding.symbol, "two closed casts");
    const auto original = *calls[0];
    const auto def = table.method(plan.entry).definition;
    const auto body = scope.image(def.image).body(def.token).il;
    const auto reject = [&](auto change) {
        auto copy = original;
        change(copy);
        check(!valid_array_identity_site(table, plan.entry, copy), "forged array grant");
    };
    reject([](auto& site) { site.roots.clear(); });
    reject([](auto& site) { site.input_facts.clear(); });
    reject([](auto& site) { ++site.destination; });
    reject([](auto& site) { ++site.count; });
    reject([](auto& site) { site.result.type = 0; });
    reject([](auto& site) { site.binding.service = 0; });
    reject([](auto& site) { site.binding.function = site.binding.symbol; });
    reject([](auto& site) { site.binding.writes_last_argument = true; });
    reject([](auto& site) { site.op = ir::ManagedOp::NewObject; });
    reject([&](auto& site) { site.il_offset = calls[1]->il_offset; });
    reject([&](auto& site) { site.binding.symbol = calls[1]->binding.symbol; });
    bool interior = false;
    for (const auto& ins : il::decode(body)) {
        for (auto offset = ins.il_offset + 1; offset < ins.next_offset; ++offset) {
            if (body.data[offset] != 0x28) continue;
            interior = true;
            reject([&](auto& site) { site.il_offset = offset; });
        }
    }
    check(interior, "test must have a call-shaped operand byte");
    check(valid_array_identity_site(table, plan.entry, original), "valid cast");
    auto remaining = 3u * body.size;
    require_array_identity_site(table, plan.entry, original, remaining);
    check(!remaining, "incorrect analysis debit");
    try {
        require_array_identity_site(table, plan.entry, *calls[1], remaining);
        check(false, "second cast escaped analysis limit");
    } catch (const Failure& f) {
        check(f.code == Error::LimitExceeded && f.token == def.token && f.il_offset == calls[1]->il_offset &&
              !f.steps && !remaining, "incorrect analysis failure");
    }

    auto binding = original.binding;
    binding.service = 0;
    try {
        types::LayoutTable other_target(table, {4, 8});
        bind_array_identity(table, other_target, plan.entry, binding);
        check(false, "wrong target");
    } catch (const Failure& f) {
        check(f.code == Error::Unsupported && !binding.service, "wrong target effect");
    }
    calls[0]->binding = calls[1]->binding;
    calls[0]->result = calls[1]->result;
    vm::StaticState state;
    try {
        runtime::compile_calls(plan, state);
        check(false, "changed closed call reached publication");
    } catch (const Failure& f) {
        check(f.code == Error::Unsupported, "wrong publication failure");
    }
}

struct Trace {
    Id method = 0, offset = 0, visits = 0;
    const vm::StaticState* state = nullptr;
    const prepare::PlannedField* field = nullptr;
    Id writes = 0;
    static void step(void* user, Id method, Id, Id il) noexcept {
        auto& trace = *static_cast<Trace*>(user);
        if (trace.method != method || trace.offset != il) return;
        ++trace.visits;
        if (trace.field) {
            try {
                trace.writes = trace.state->load(trace.field->owner, trace.field->id);
            } catch (...) {
                trace.writes = UINT32_MAX;
            }
        }
    }
};

void run(const types::BindingScope& scope, const char* name, int expected) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    const auto plan = prepare_case(table, name);
    const auto program = runtime::compile_calls(plan, state);
    Trace trace;
    for (const auto& method : plan.methods) {
        for (const auto& site : method.checked.sites) {
            if (site.binding.service == identity) {
                check(!trace.method, "unexpected second cast");
                trace = {method.id, site.il_offset};
            }
        }
    }
    check(trace.method != 0, "missing original managed cast");
    if (expected < 0) {
        check(plan.fields.size() == 1, "expected one static write");
        trace.state = &state;
        trace.field = &plan.fields.front();
    }
    runtime::ManagedServices services{table, layouts, heap, true};
    runtime::CallStatus status;
    interp::Execution execution{10000};
    execution.user = &trace;
    execution.method_trace = Trace::step;
    try {
        const auto value = runtime::invoke_calls(program, state, nullptr, 0, execution, {}, &status, &services);
        check(expected > 0 && value == expected && !status.faulted, "wrong result under GC pressure");
    } catch (const Failure& f) {
        if (expected > 0) throw;
        const auto def = table.method(trace.method).definition;
        check(f.code == Error::Unsupported && f.token == def.token && f.il_offset == trace.offset &&
              f.steps == execution.executed && f.image_index == def.image, "lost identity fault location");
        check(status.wrote_statics && plan.fields.size() == 1, "lost earlier static write");

        check(trace.writes == 1, "write repeated or erased");
    }
    check(trace.visits == 1 && status.stress_collections, "cast replay or missing stress");
    std::cout << name << " visits=" << trace.visits << " steps=" << execution.executed
              << " collections=" << status.stress_collections << '\n';
}

}  // namespace

int main() {
    try {
        const Input cases("Cases.dll"), core_file("System.Private.CoreLib.dll"), runtime_file("System.Runtime.dll");
        const metadata::CliImage dll(cases.view());
        const loader::FrameworkInput core(core_file.view(), "win-x64");
        const loader::FrameworkInput runtime(runtime_file.view(), "win-x64");
        const types::BindingScope scope({&dll, &core.image(), &runtime.image()}, {&core, &runtime});
        tamper(scope);
        run(scope, "Field", 57);
        run(scope, "Nested", 110);
        run(scope, "WrongAtRuntime", -1);
    } catch (const Failure& f) {
        std::cerr << f.reason << " token " << std::hex << f.token << " IL " << f.il_offset << '\n';
        return 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

