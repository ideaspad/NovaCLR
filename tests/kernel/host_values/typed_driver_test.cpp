#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "runtime/host_values.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using runtime::HostCall;
using runtime::HostValue;

void require(bool ok, const char* reason) {
    if (!ok) {
        throw std::runtime_error(reason);
    }
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    require(file.good(), "missing host test input");
    return {std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}

Bytes view(const std::vector<std::uint8_t>& bytes) {
    require(bytes.size() <= UINT32_MAX, "oversized host test input");
    return {bytes.data(), static_cast<std::uint32_t>(bytes.size())};
}

void exercise(const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    runtime::CallStatus status;
    const auto token = [&](const char* name, const char* shape) {
        return types::Definition{0, scope.image(0).resolve_values("Independent.Values", name, shape)};
    };
    const auto prepare = [&](const char* name, const char* shape, types::Definition callback = {}) {
        const auto id = table.entry_values(token(name, shape));
        return runtime::compile_calls(prepare::plan_host(table, id, callback), state);
    };
    const auto enter = [&](const runtime::CallProgram& program, HostCall& call) {
        interp::Execution ledger{100000};
        runtime::invoke_values(program, state, call, ledger, {}, &status, &services);
        require(ledger.executed && !call.exception.address && !status.faulted, "invalid host completion");
    };
    const auto single = prepare("Single", "f32(f32)");
    HostValue input{3, 0x80000000u};
    HostCall call{&input, 1};
    enter(single, call);
    require(call.result.kind == 3 && call.result.bits == input.bits, "lost negative zero");
    input = {3, UINT64_C(0x180000000)};
    try {
        enter(single, call);
        throw std::runtime_error("accepted dirty f32");
    } catch (const Failure& failure) {
        require(failure.code == Error::BadArgument && !status.peak_depth && !call.result.kind,
                "bad f32 entered the driver");
    }
    const auto make = prepare("Make", "object(i32)");
    const auto echo = prepare("Echo", "object(object)");
    input = {1, 39};
    enter(make, call);
    input = call.result;
    require(input.kind == 5 && input.object.address && !input.bits, "missing object result");
    enter(echo, call);
    require(!(input.object != call.result.object) && status.stress_collections && status.collection_calls,
            "root lost at explicit or stress collection");
    input = {5};
    enter(echo, call);
    require(call.result.kind == 5 && !call.result.object.address, "null returned as non-null");

    const auto raise = prepare("Raise", "i32(i32)");
    const auto inspect = prepare("Inspect", "i32(object)");
    input = {1, 1};
    try {
        enter(raise, call);
        throw std::runtime_error("missing unhandled exception");
    } catch (const Failure& failure) {
        require(failure.code == Error::ManagedException && call.exception.address && !call.result.kind &&
                !status.faulted, "missing exception handoff");
    }
    input = {5, 0, call.exception};
    enter(inspect, call);
    require(call.result.kind == 1 && call.result.bits == 1, "wrong exception identity");

    const auto twice = prepare("Twice", "i32(i32)", token("Map", "i32(i32)"));
    input = {1, 11};
    try {
        enter(twice, call);
        throw std::runtime_error("missing callback entered");
    } catch (const Failure& failure) {
        require(failure.code == Error::Unsupported && !status.peak_depth, "late callback rejection");
    }
    int calls = 0;
    call.user = &calls;
    call.callback = [](void* user, std::int32_t x, std::int32_t* y) {
        *y = x * 2;
        return ++*static_cast<int*>(user) <= 2;
    };
    enter(twice, call);
    require(calls == 2 && status.called_host && call.result.bits == 44, "callback result or count changed");
    try {
        enter(twice, call);
        throw std::runtime_error("callback failure ignored");
    } catch (const Failure& failure) {
        require(failure.code == Error::CallbackFailed && status.called_host && status.faulted &&
                !call.result.kind && !call.exception.address && calls == 3, "callback retried or not faulted");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 4, "expected Values.dll, CoreLib and Runtime");
        const metadata::CliImage user(view(read_file(argv[1])));
        const loader::FrameworkInput core(view(read_file(argv[2])), "win-x64");
        const loader::FrameworkInput runtime(view(read_file(argv[3])), "win-x64");
        exercise(types::BindingScope({&user, &core.image(), &runtime.image()}, {&core, &runtime}));
        std::puts("typed driver OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "driver failure %08x IL_%04x: %s\n", failure.token, failure.il_offset, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
