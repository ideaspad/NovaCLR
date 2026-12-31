#include "bcl/net10/class_constructor.h"
#include "bcl/net10/service_catalog.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace novaclr;
using U32 = std::uint32_t;
using Buffer = std::vector<std::uint8_t>;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Buffer read_file(const char* path) {
    std::ifstream input(path, std::ios::binary);
    check(input.good(), "missing input");
    return Buffer(std::istreambuf_iterator<char>(input), {});
}

Bytes view(const Buffer& input) {
    check(input.size() < UINT32_MAX, "oversized input");
    return {input.data(), static_cast<U32>(input.size())};
}

struct Trace {
    types::MethodId wrapper = 0;
    unsigned count = 0;
    U32 offsets[40]{};
};

void trace(void* data, U32 method, U32, U32 il) noexcept {
    auto& record = *static_cast<Trace*>(data);
    if (method == record.wrapper) {
        if (record.count < 40) record.offsets[record.count] = il;
        ++record.count;
    }
}

void test(const metadata::CliImage& user, const loader::FrameworkInput& core,
          const loader::FrameworkInput& runtime_input) {
    const types::BindingScope scope({&user, &core.image(), &runtime_input.image()}, {&core, &runtime_input});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto entry = [&](const char* name) {
        return table.entry({0, user.resolve_i32("Nova.Tests.ExplicitInitialization", name, "i32(i32)")});
    };
    const auto plan = prepare::plan_managed(table, entry("Run"));
    U32 wrapper = 0;
    U32 count = 0;
    bool before = false;
    for (const auto& type : plan.types) {
        if (!type.explicit_run) continue;
        ++count;
        before |= type.before_field_init && type.initializer;
    }
    check(count == 2 && before, "explicit initialization target set");
    for (const auto& method : plan.methods) {
        if (!bcl::net10::is_class_constructor_wrapper(table, method.id)) continue;
        check(!wrapper && method.checked.sites.size() == 1, "wrapper uniqueness");
        wrapper = method.id;
        const auto& site = method.checked.sites.front();
        check(site.il_offset == 35 && site.op == ir::ManagedOp::Call && site.count == 1 &&
              site.binding.service == static_cast<U32>(bcl::net10::Service::RunClassConstructor) &&
              bcl::net10::is_class_constructor_qcall_site(table, wrapper, site.binding.symbol, 35) &&
              !bcl::net10::is_class_constructor_qcall_site(table, wrapper, site.binding.symbol, 34) &&
              !bcl::net10::is_class_constructor_qcall_site(table, plan.entry, site.binding.symbol, 35) &&
              !bcl::net10::is_class_constructor_qcall_site(table, wrapper, wrapper, 35), "QCall proof");
    }
    check(wrapper != 0, "missing managed initializer wrapper");
    const auto program = runtime::compile_calls(plan, state);
    const auto invoke = [&](const runtime::CallProgram& compiled, std::int32_t input,
                            std::int32_t expected, U32 repetitions) {
        Trace record{wrapper};
        interp::Execution execution{100000};
        execution.user = &record;
        execution.method_trace = trace;
        runtime::CallStatus status{};
        const auto result = runtime::invoke_calls(compiled, state, &input, 1, execution, {}, &status, &services);
        check(result == expected, "wrong initializer count");
        // ldarga, GetRuntimeType, dup, proven brtrue, stloc, ldloca,
        // QCallTypeHandle construction, QCall, ret. A failing QCall unwinds.
        constexpr U32 offsets[]{0, 2, 7, 8, 27, 28, 30, 35, 40};
        const U32 size = repetitions ? repetitions * 9 : 8;
        check(size == record.count, "wrong initializer wrapper charge count");
        for (U32 i = 0; i < size; ++i) {
            check(record.offsets[i] == offsets[i % 9], "wrong initializer wrapper IL path");
        }
    };
    invoke(program, 1, 12, 3);
    for (const auto target : {entry("DefaultHandle"), entry("Split"), wrapper}) {
        try {
            (void)prepare::plan_managed(table, target);
        } catch (const Failure& failure) {
            if (failure.code != Error::Unsupported || failure.steps) throw;
            continue;
        }
        throw std::runtime_error("unchecked initializer call accepted");
    }
    invoke(program, 2, 13, 3);
    const auto retry = runtime::compile_calls(prepare::plan_managed(table, entry("Retry")), state);
    invoke(retry, 7, 19, 0);
    invoke(retry, 8, 20, 0);
}
}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 4, "expected CoreLib, Runtime, ExplicitInitialization");
        const loader::FrameworkInput core(view(read_file(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput facade(view(read_file(argv[2])), "win-x64", loader::FrameworkRole::Runtime);
        const metadata::CliImage user(view(read_file(argv[3])));
        test(user, core, facade);
        std::puts("RunClassConstructor: original IL, QCall, beforefieldinit and cached failure OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token %08x il %08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "%s\n", failure.what());
    }
    return 1;
}
