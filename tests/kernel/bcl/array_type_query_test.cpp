#include "bcl/net10/array_type_query.h"
#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "il/verify.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "types/assignability.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using Id = std::uint32_t;

void require(bool condition, const char* reason) {
    if (!condition) {
        throw std::runtime_error(reason);
    }
}

std::vector<std::uint8_t> read(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<std::uint8_t> data(std::istreambuf_iterator<char>{file}, {});
    require(!data.empty() && data.size() <= UINT32_MAX, "bad fixture");
    return data;
}

Bytes view(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<Id>(data.size())};
}

struct Trace {
    struct Step { Id method, offset; };
    std::array<Step, 256> steps{};
    Id count = 0;

    static void record(void* context, Id method, Id, Id offset) noexcept {
        auto& trace = *static_cast<Trace*>(context);
        if (trace.count < trace.steps.size()) {
            trace.steps[trace.count++] = {method, offset};
        }
    }
};

// Verify the real generic method a second time without planner rewrites.
// Break one precondition at a time and require the entire call chain to stay.
void check_boundaries(types::InstantiationTable& table, Id query) {
    using ir::Kind;
    using ir::ValueType;
    struct Context {
        types::InstantiationTable& table;
        Id caller;
        ValueType type(Id id) {
            if (id == table.primitive(2) || id == table.primitive(8)) {
                return {Kind::I32, id};
            }
            return {table.is_value_type(id) ? Kind::Value : Kind::Ref, id};
        }
    } context{table, query};
    const auto& method = table.method(query);
    const auto body = table.scope().image(method.definition.image).body(method.definition.token);
    il::ManagedInput input;
    input.arguments = {context.type(method.parameters.front())};
    input.result = context.type(method.result);
    input.compatible = [](void* ctx, ValueType actual, ValueType expected) {
        return types::can_cast(static_cast<Context*>(ctx)->table, actual.type, expected.type);
    };
    input.bind = [](void* ctx, ir::ManagedOp op, Id token, Id) {
        auto& c = *static_cast<Context*>(ctx);
        ir::ManagedBinding binding;
        if (op == ir::ManagedOp::TypeToken) {
            binding.symbol = c.table.bind_type(c.caller, token);
            binding.value = c.type(c.table.core_type("RuntimeTypeHandle"));
            return binding;
        }
        binding.symbol = c.table.bind_method(c.caller, token);
        const auto& callee = c.table.method(binding.symbol);
        if (!(callee.flags & 0x10)) {
            binding.owner = c.type(callee.owner);
        }
        binding.value = c.type(callee.result);
        for (auto arg : callee.parameters) {
            binding.parameters.push_back(c.type(arg));
        }
        return binding;
    };
    const auto original = il::verify({body.il, 1, 0, body.max_stack, body.init_locals, true,
                                     &context, nullptr, &input});
    auto altered = original;
    const auto attempt = [&](bool expected) {
        bcl::net10::project_array_type_queries(table, query, altered);
        require(altered.sites.size() + (expected ? 3 : 0) == original.sites.size(), "unsafe query grant");
        altered = original;
    };
    attempt(true);
    const auto first = original.instructions.at(1).y;
    altered.sites.at(first).roots.clear();
    attempt(false);
    altered.sites.at(first + 1).binding.symbol = table.szarray(table.primitive(8));
    attempt(false);
    altered.sites.at(first + 2).source = original.sites.at(first).source;
    attempt(false);
    altered.sites.at(first + 3).binding.symbol = original.sites.at(first).binding.symbol;
    attempt(false);
    altered.blocks = {{0, 3, 0}, {3, static_cast<Id>(original.instructions.size()) - 3, 2}};
    attempt(false);
}

void run(const types::BindingScope& scope, std::string_view name, int increment,
         Id expected_calls = 1, bool null = false) {
    const auto& image = scope.image(0);
    const auto token = image.resolve_i32("Independent.Identity", name, "i32(i32)");
    types::InstantiationTable table(scope);
    const auto plan = prepare::plan_managed(table, table.entry({0, token}));
    Id query = 0, query_offset = 0;
    std::vector<Id> offsets;
    for (const auto& method : plan.methods) {
        const auto declaration = table.method(method.id).definition;
        if (declaration.image != 0 || image.method(declaration.token).name != "Compare") {
            continue;
        }
        require(!query, "same generic instance split");
        query = method.id;
        const auto& checked = method.checked;
        const auto code = il::decode(image.body(declaration.token).il);
        require(code.size() == checked.instructions.size(), "missing query steps");
        for (Id i = 0; i < code.size(); ++i) {
            offsets.push_back(code[i].il_offset);
            const auto& ins = checked.instructions[i];
            require(ins.il_offset == code[i].il_offset, "changed query IL location");
            if (code[i].code != il::Code::Callvirt) {
                continue;
            }
            query_offset = code[i].il_offset;
            require(ins.op == ir::Op::Managed && i + 3 < code.size(), "missing receiver check");
            const auto& site = checked.sites.at(ins.y);
            const auto& vector = table.type(site.binding.symbol);
            require(site.binding.service == static_cast<Id>(bcl::net10::Service::ArrayTypeMismatch) &&
                    site.count == 1 && site.source == site.destination && vector.element == 0x1d &&
                    vector.arguments == table.method(method.id).arguments, "wrong closed target");
            for (Id n = 1; n <= 3; ++n) {
                require(checked.instructions[i + n].op == ir::Op::Nop, "escaping runtime type");
            }
        }
    }
    require(query && query_offset, "no original query");
    check_boundaries(table, query);
    vm::StaticState statics;
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    const auto program = runtime::compile_calls(plan, statics);
    for (const auto arg : {41, -17}) {
        const bool stress = arg < 0;
        runtime::ManagedServices services{table, layouts, heap, stress};
        Trace trace;
        interp::Execution execution{trace.steps.size()};
        execution.user = &trace;
        execution.method_trace = Trace::record;
        runtime::CallStatus status;
        const auto result = runtime::invoke_calls(program, statics, &arg, 1, execution, {}, &status, &services);
        require(!status.faulted && result == arg + increment && execution.executed == trace.count &&
                (status.stress_collections != 0) == stress && status.handlers == (null ? 1u : 0u),
                "wrong result, exception, stress setting or charge count");
        Id called = 0, pos = 0;
        for (Id i = 0; i < trace.count; ++i) {
            const auto step = trace.steps[i];
            if (step.method != query) {
                continue;
            }
            require(offsets.at(pos++) == step.offset, "trace lost IL order");
            if ((null && step.offset == query_offset) || pos == offsets.size()) {
                ++called;
                pos = 0;
            }
        }
        require(!pos && called == expected_calls, "missing trace or incorrect null fault");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 4, "usage: array_type_query_test ArrayQueryCases.dll CoreLib.dll System.Runtime.dll");
        const metadata::CliImage cases(view(read(argv[1])));
        const loader::FrameworkInput core(view(read(argv[2])), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput runtime(view(read(argv[3])), "win-x64", loader::FrameworkRole::Runtime);
        const types::BindingScope scope({&cases, &core.image(), &runtime.image()}, {&core, &runtime});
        run(scope, "Exact", 0);
        run(scope, "Covariant", 1);
        run(scope, "Foreign", 1);
        run(scope, "Combined", 1, 2);
        run(scope, "Null", 3, 1, true);
        std::puts("Closed array identity, shared generic query, rooted receiver and null fault OK");
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%s token=%08x IL=%08x\n", error.reason, error.token, error.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
