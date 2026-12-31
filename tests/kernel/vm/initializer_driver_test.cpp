#include "bcl/net10/core_bootstrap.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;

void check(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

struct Input {
    std::vector<std::uint8_t> data;

    explicit Input(const std::filesystem::path& file) {
        std::ifstream input(file, std::ios::binary | std::ios::ate);
        const auto size = input.tellg();
        check(size > 0 && size <= UINT32_MAX, "Invalid assembly size");
        data.resize(static_cast<std::size_t>(size));
        input.seekg(0);
        input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
        check(input.good(), "Incomplete assembly");
    }

    Bytes bytes() const {
        return {data.data(), static_cast<std::uint32_t>(data.size())};
    }
};

struct Trace {
    std::uint32_t inner = 0;
    std::uint32_t hresult = 0;
    std::uint32_t type_name = 0;
    unsigned inner_count = 0;
    unsigned hresult_count = 0;
    unsigned type_name_count = 0;

    static void visit(void* context, std::uint32_t id, std::uint32_t, std::uint32_t il) noexcept {
        auto& trace = *static_cast<Trace*>(context);
        if (il == 0 && id == trace.inner) {
            ++trace.inner_count;
        }
        if (il == 0 && id == trace.type_name) {
            ++trace.type_name_count;
        }
        if (il == 0 && id == trace.hresult) {
            ++trace.hresult_count;
        }
    }
};

void verify(const metadata::CliImage& image, types::InstantiationTable& table,
            types::LayoutTable& layouts, vm::ManagedHeap& heap, vm::StaticState& state) {
    runtime::ManagedServices services{table, layouts, heap, true};
    const bcl::CoreBootstrap bootstrap(table);
    const auto seed = bootstrap.initialization_failure();
    const auto name_offset = layouts.field_offset(seed.type_name_field);
    const auto inner_offset = layouts.field_offset(seed.inner_exception_field);
    const auto entry = [&](const char* name, const char* type = "Nova.InitTests.Probe") {
        return table.entry({0, image.resolve_i32(type, name, "i32(i32)")});
    };
    const auto read = entry("Read", "Nova.InitTests.Failing");
    const auto owner = table.method(read).owner;
    const auto enclosing = table.method(entry("Read", "Nova.InitTests.Enclosing")).owner;
    const auto cctor = table.method(table.initializer(owner)).definition.token;
    runtime::CallStatus status{};
    Trace trace;
    auto invoke = [&](std::uint32_t method, std::int32_t arg) {
        // Destroy both the plan and the executable program on every return.
        // The failure slot is the sole surviving root between invocations.
        const auto plan = prepare::plan_managed(table, method);
        for (const auto& body : plan.methods) {
            if (body.definition.image == 1 && body.owner == seed.type &&
                table.scope().image(1).method(body.definition.token).name == "get_TypeName") {
                trace.type_name = body.id;
            }
            if (body.definition.image == 1 && body.owner == bootstrap.type(bcl::CoreType::Exception)) {
                const auto name = table.scope().image(1).method(body.definition.token).name;
                if (name == "get_InnerException") {
                    trace.inner = body.id;
                } else if (name == "get_HResult") {
                    trace.hresult = body.id;
                }
            }
        }
        const auto program = runtime::compile_calls(plan, state);
        status = {};
        interp::Execution execution{100000};
        execution.user = &trace;
        execution.method_trace = Trace::visit;
        return runtime::invoke_calls(program, state, &arg, 1, execution, {}, &status, &services);
    };

    auto check_failure = [&](std::uint32_t method, std::uint32_t token, std::uint32_t offset) {
        try {
            (void)invoke(method, 0);
        } catch (const Failure& failure) {
            if (failure.code != Error::ManagedException) {
                throw;
            }
            check(failure.image_index == 0 && failure.token == token && failure.il_offset == offset,
                  "Incorrect initializer failure position");
            check(!status.faulted && !status.started_initializer, "Cached failure restarted initializer");
            return;
        }
        throw std::runtime_error("Expected cached initialization failure");
    };
    auto check_wrapper = [&](gc::ObjectRef object, std::string_view expected) {
        check(heap.type_id(object) == seed.type, "Wrong wrapper type");
        const auto text = heap.heap().read_reference(object, name_offset);
        check(heap.heap().string_length(text) == expected.size(), "Incorrect TypeName length");
        const auto payload = heap.heap().data(text);
        for (std::size_t i = 0; i < expected.size(); ++i) {
            check(payload.data[4 + 2 * i] == expected[i] && payload.data[5 + 2 * i] == 0,
                  "Incorrect failure TypeName");
        }
        return heap.heap().read_reference(object, inner_offset);
    };
    vm::CallStack stack(1, 1);
    vm::ManagedValues empty(stack, heap.heap());
    const auto first = invoke(entry("Catch"), 0);
    check(first == 172 && status.started_initializer && status.cleanups == 1 && status.filters == 1 &&
          status.handlers == 2 && status.collection_calls == 1, "First initialization order");
    check(trace.inner_count == 1 && trace.hresult_count == 1 && trace.type_name_count == 1, "Missing original exception getter IL");
    std::printf("first,%d\n", first);
    const auto failed = state.failure_root(owner);
    const auto cause = check_wrapper(failed, "Nova.InitTests.Failing");
    check(heap.type_id(cause) == bootstrap.type(bcl::CoreType::OverflowException), "Missing inner cause");
    check(heap.collect(state, empty).objects_marked == 3 && heap.heap().alive(cause),
          "Failed type did not retain wrapper, inner and name");
    const auto cached = invoke(entry("Catch"), 1);
    check(cached == 172 && !status.started_initializer && !status.cleanups && status.filters == 1 &&
          status.handlers == 2 && status.collection_calls == 1, "Cached initialization order");
    check(failed == state.failure_root(owner), "Wrapper identity changed after plan eviction");
    std::printf("cached,%d\nsame-wrapper,1\n", cached);
    // The direct entry has no triggering caller instruction. Escape has one.
    check_failure(read, cctor, 0x29);
    check_failure(entry("Escape"), table.method(entry("Escape")).definition.token, 1);
    const auto nested = invoke(entry("Nested"), 2);
    check(nested == 1172 && status.started_initializer, "Initializer dependency failed to wrap");
    const auto outer = state.failure_root(enclosing);
    check(check_wrapper(outer, "Nova.InitTests.Enclosing") == failed, "Lost inner wrapper identity");
    check(heap.collect(state, empty).objects_marked == 5, "Incorrect nested failure graph");
    const auto repeated = invoke(entry("Nested"), 3);
    check(repeated == 1172 && !status.started_initializer && state.failure_root(enclosing) == outer,
          "Outer failure was not reused");
    check(trace.inner_count == 6 && trace.hresult_count == 2 && trace.type_name_count == 2, "Missing getter executions");
    std::printf("nested,%d\nnested-cached,%d\n", nested, repeated);
}

void run(const char* input, const std::filesystem::path& framework) {
    const metadata::CliImage image(Input(input).bytes());
    const loader::FrameworkInput core(Input(framework / "System.Private.CoreLib.dll").bytes(), "win-x64");
    const loader::FrameworkInput runtime(Input(framework / "System.Runtime.dll").bytes(), "win-x64");
    const loader::FrameworkInput collections(Input(framework / "System.Collections.dll").bytes(), "win-x64");
    const types::BindingScope scope({&image, &core.image(), &runtime.image(), &collections.image()},
                                    {&core, &runtime, &collections});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    {
        vm::StaticState state;
        verify(image, table, layouts, heap, state);
    }
    vm::StaticState retired;
    vm::CallStack retired_stack(1, 1);
    vm::ManagedValues retired_values(retired_stack, heap.heap());
    const auto initial = heap.collect(retired, retired_values);
    check(!initial.objects_marked && initial.objects_freed == 5, "Retained nested failure graph");
    // Fresh state: an entry-triggered initializer fails before the user body.
    // Compare the original and cached locations without any program lease.
    {
        vm::StaticState state;
        runtime::ManagedServices services{table, layouts, heap, true};
        const auto id = table.entry({0, image.resolve_i32("Nova.InitTests.Failing", "Read", "i32(i32)")});
        const auto owner = table.method(id).owner;
        const auto token = table.method(table.initializer(owner)).definition.token;
        gc::ObjectRef previous;
        for (unsigned i = 0; i < 2; ++i) {
            const auto program = runtime::compile_calls(prepare::plan_managed(table, id), state);
            runtime::CallStatus status{};
            interp::Execution execution{100000};
            const std::int32_t value = 0;
            try {
                (void)runtime::invoke_calls(program, state, &value, 1, execution, {}, &status, &services);
                throw std::runtime_error("Initializer invoked entry body");
            } catch (const Failure& failure) {
                if (failure.code != Error::ManagedException) {
                    throw;
                }
                check(failure.image_index == 0 && failure.token == token && failure.il_offset == 0x29,
                      "Uncaught initializer lost original throw site");
                check(status.started_initializer == (i == 0) && !status.faulted,
                      "Wrong initial or cached root invocation");
                check(i == 0 ? failure.steps > 0 : failure.steps == 0, "Incorrect per-call failure steps");
                const auto current = state.failure_root(owner);
                check(current.address && (i == 0 || current == previous), "Root wrapper identity changed");
                previous = current;
            }
        }
    }
    vm::StaticState cleared;
    vm::CallStack stack(1, 1);
    vm::ManagedValues empty(stack, heap.heap());
    const auto collected = heap.collect(cleared, empty);
    check(!collected.objects_marked && collected.objects_freed == 3, "Failure graph retained after shutdown");

    // Two slots remain after making one unrelated object unreachable. The
    // two allocations for the wrapper would exceed the limit after throwing.
    // Their combined request must collect once and retain the inner object.
    {
        vm::ManagedHeap small(table, layouts, 1u << 20, 3);
        const auto dead = small.allocate(table.core_type("Object"));
        vm::StaticState state;
        runtime::ManagedServices services{table, layouts, small, false};
        const auto method = table.entry({0, image.resolve_i32("Nova.InitTests.Failing", "Read", "i32(i32)")});
        const auto compiled = runtime::compile_calls(prepare::plan_managed(table, method), state);
        runtime::CallStatus status{};
        interp::Execution execution{100000};
        const std::int32_t value = 0;
        try {
            (void)runtime::invoke_calls(compiled, state, &value, 1, execution, {}, &status, &services);
            throw std::runtime_error("Missing initializer exception during pressure collection");
        } catch (const Failure& failure) {
            if (failure.code != Error::ManagedException) {
                throw;
            }
            const auto wrapper = state.failure_root(table.method(method).owner);
            const auto seed = bcl::CoreBootstrap(table).initialization_failure();
            const auto cause = small.heap().read_reference(wrapper, layouts.field_offset(seed.inner_exception_field));
            check(!status.faulted && status.pressure_collections == 1 && status.pressure_freed == 1 &&
                  !small.heap().alive(dead) && small.heap().live_objects() == 3 &&
                  small.type_id(cause) == table.core_type("OverflowException"),
                  "Pressure transition lost a live initializer root");
        }
    }

    // The original exception fits. Wrapping cannot allocate both the name and
    // object. A VM resource failure must not turn into a user catch or cache.
    vm::ManagedHeap limited(table, layouts, 1u << 20, 1);
    vm::StaticState rejected;
    runtime::ManagedServices limited_services{table, layouts, limited, true};
    const auto id = table.entry({0, image.resolve_i32("Nova.InitTests.Probe", "Catch", "i32(i32)")});
    const auto program = runtime::compile_calls(prepare::plan_managed(table, id), rejected);
    runtime::CallStatus status{};
    interp::Execution execution{100000};
    const std::int32_t arg = 0;
    try {
        (void)runtime::invoke_calls(program, rejected, &arg, 1, execution, {}, &status, &limited_services);
        throw std::runtime_error("Expected wrapper allocation failure");
    } catch (const Failure& failure) {
        if (failure.code != Error::LimitExceeded) {
            throw;
        }
        check(status.faulted && status.started_initializer && status.cleanups == 1 &&
              !status.filters && !status.handlers && limited.heap().live_objects() == 1,
              "Wrapper resource failure entered user code");
        unsigned roots = 0;
        rejected.visit_roots([&](std::uintptr_t, std::uint64_t) { ++roots; });
        check(!roots, "Partial initializer failure root published");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "Expected InitializerCases.dll and framework directory");
        run(argv[1], argv[2]);
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Error %d token=%08X IL=%08X steps=%llu: %s\n",
                     static_cast<int>(failure.code), failure.token, failure.il_offset,
                     failure.steps, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
