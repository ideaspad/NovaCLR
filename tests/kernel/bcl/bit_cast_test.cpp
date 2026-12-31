#include "bcl/net10/bit_cast.h"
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
using bcl::net10::Service;
using U32 = std::uint32_t;
using Buffer = std::vector<std::uint8_t>;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Buffer read(const char* path) {
    std::ifstream file(path, std::ios::binary);
    check(file.good(), "cannot open fixture");
    return Buffer(std::istreambuf_iterator<char>(file), {});
}

Bytes view(const Buffer& bytes) {
    return {bytes.data(), static_cast<U32>(bytes.size())};
}

template<class Action>
void unsupported(Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code != Error::Unsupported || failure.steps) throw;
        return;
    }
    throw std::runtime_error("unproven operation was accepted");
}

struct Trace {
    U32 methods[2]{};
    U32 count = 0;
    U32 offsets[36]{};
};

void observe(void* data, U32 method, U32, U32 il) noexcept {
    auto& trace = *static_cast<Trace*>(data);
    if (method && (method == trace.methods[0] || method == trace.methods[1])) {
        if (trace.count < std::size(trace.offsets)) trace.offsets[trace.count] = il;
        ++trace.count;
    }
}

void test(const types::BindingScope& scope, const metadata::CliImage& input) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto plan = [&](const char* name) {
        const auto token = input.resolve_i32("Nova.Tests.BitCastCases", name, "i32(i32)");
        return prepare::plan_managed(table, table.entry({0, token}));
    };
    const auto run = [&](const char* name, std::int32_t arg, std::int32_t expected, U32 calls) {
        auto graph = plan(name);
        Trace trace{};
        U32 bodies = 0;
        for (auto& method : graph.methods) {
            if (!bcl::net10::bit_cast_body(table, method.id)) continue;
            check(bodies < calls && method.checked.proofs.size() == 3, "missing closed predicates");
            trace.methods[bodies++] = method.id;
            unsigned granted = 0;
            for (auto& site : method.checked.sites) {
                if (!site.binding.service) continue;
                const auto target = static_cast<Service>(site.binding.service);
                check((site.il_offset == 0x37 && target == Service::ReinterpretByRef) ||
                      (site.il_offset == 0x3c && target == Service::ReadUnaligned), "invalid memory service");
                ++granted;
                unsupported([&] {
                    bcl::net10::bit_cast_service(table, method.id, site.binding, site.il_offset + 1);
                });
                const auto saved = site.binding.service;
                site.binding.service = static_cast<U32>(Service::WriteUnaligned);
                unsupported([&] { runtime::compile_calls(graph, state); });
                site.binding.service = saved;
            }
            check(granted == 2, "expected exactly two memory services");
        }
        check(bodies == calls, "expected original BitCast methods");
        const auto program = runtime::compile_calls(graph, state);
        interp::Execution execution{100000};
        execution.user = &trace;
        execution.method_trace = observe;
        runtime::CallStatus status{};
        const auto result = runtime::invoke_calls(program, state, &arg, 1, execution, {}, &status, &services);
        check(result == expected, "incorrect result bits");
        constexpr U32 path[]{0, 6, 12, 14, 19, 24, 29, 31, 36, 41, 46, 53, 55, 60, 65};
        check(trace.count == calls * std::size(path), "unexpected IL count");
        for (U32 i = 0; i < trace.count; ++i) {
            check(trace.offsets[i] == path[i % std::size(path)], "unexpected IL path");
        }
        std::printf("%s arg=%d result=%d BitCast IL steps=%u\n", name, arg, result, trace.count);
    };
    for (const auto bits : {0, INT32_MIN, 0x7f800001, 0x7fc12345, -1}) run("RoundTrip", bits, bits, 2);
    run("Wide", -89191, -89191, 2);
    run("High", -65535, -1, 1);
    run("Pack", 123, -65413, 1);
    run("Signed", 255, -1, 1);
    for (const auto* name : {"WrongSize", "ContainsReference", "DirectAddress", "DirectRead"}) {
        unsupported([&] { plan(name); });
        std::printf("%s rejected before execution\n", name);
    }
}
}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 4, "expected CoreLib, Runtime and BitCastCases");
        const loader::FrameworkInput core(view(read(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput runtime(view(read(argv[2])), "win-x64", loader::FrameworkRole::Runtime);
        const metadata::CliImage input(view(read(argv[3])));
        const types::BindingScope scope({&input, &core.image(), &runtime.image()}, {&core, &runtime});
        test(scope, input);
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token=%08x il=%08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "%s\n", failure.what());
    }
    return 1;
}
