#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "runtime/host_values.h"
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

void check(bool result, const char* reason) {
    if (!result) {
        throw std::runtime_error(reason);
    }
}

std::vector<std::uint8_t> read_image(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    check(size > 0 && size <= UINT32_MAX, "Invalid input size");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
    check(file.good(), "Input read failed");
    return data;
}

Bytes bytes(const std::vector<std::uint8_t>& image) {
    return {image.data(), static_cast<std::uint32_t>(image.size())};
}

struct CleanupStop {
    const runtime::CallStatus* status = nullptr;
    std::uint64_t before = 0;
    std::uint32_t method = 0;
    std::uint32_t offset = unknown_offset;

    static void record(void* context, std::uint32_t method, std::uint32_t, std::uint32_t offset) noexcept {
        auto& stop = *static_cast<CleanupStop*>(context);
        if (stop.offset != unknown_offset) {
            return;
        }
        if (stop.status->cleanups == 2) {
            stop.method = method;
            stop.offset = offset;
        } else {
            ++stop.before;
        }
    }
};

void run(const char* path, const std::filesystem::path& framework, bool stress, std::string_view suite) {
    const bool range = suite == "Range";
    const metadata::CliImage original(bytes(read_image(path)));
    using loader::FrameworkInput;
    using loader::FrameworkRole;
    const FrameworkInput core(bytes(read_image(framework / "System.Private.CoreLib.dll")),
                              "win-x64", FrameworkRole::CoreLib);
    const FrameworkInput facade(bytes(read_image(framework / "System.Runtime.dll")),
                                "win-x64", FrameworkRole::Runtime);
    const FrameworkInput collections(bytes(read_image(framework / "System.Collections.dll")),
                                     "win-x64", FrameworkRole::Collections);
    const types::BindingScope scope({&original, &core.image(), &facade.image(), &collections.image()},
                                    {&core, &facade, &collections});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, stress};
    vm::StaticState state;
    auto compile = [&](const char* name, bool typed = false) {
        const auto token = original.resolve_i32("Nova.Tests.ExceptionWrites", name, "i32(i32)");
        const auto id = table.entry({0, token});
        return runtime::compile_calls(typed ? prepare::plan_host(table, id, {}) :
                                              prepare::plan_managed(table, id), state);
    };
    auto verify = [&](const runtime::CallProgram& program, int input, unsigned filters,
                      unsigned cleanups, unsigned handlers, unsigned collections, bool escapes = false,
                      CleanupStop* stop = nullptr) {
        runtime::CallStatus status{};
        interp::Execution execution{1000000};
        if (stop) {
            stop->status = &status;
            execution.user = stop;
            execution.method_trace = CleanupStop::record;
        }
        const runtime::HostValue argument{1, static_cast<std::uint32_t>(input), {}};
        runtime::HostCall call{&argument, 1};
        const auto name = original.method(program.entry().token).name;
        std::printf("%.*s,%d,", static_cast<int>(name.size()), name.data(), input);
        try {
            int value;
            if (program.host_result()) {
                runtime::invoke_values(program, state, call, execution, {}, &status, &services);
                check(call.result.kind == 1 && !call.exception.address, "Invalid typed return");
                value = static_cast<int>(call.result.bits);
            } else {
                value = runtime::invoke_calls(program, state, &input, 1, execution, {}, &status, &services);
            }
            check(!escapes, "Missing unhandled exception");
            std::printf("%d", value);
        } catch (const Failure& failure) {
            if (!escapes || failure.code != Error::ManagedException) {
                throw;
            }
            check(failure.image_index == 0 && original.method(failure.token).name == "Read",
                  "Rethrow replaced the original method");
            const auto body = original.body(failure.token);
            check(failure.il_offset < body.il.size && body.il.data[failure.il_offset] == 0x94 &&
                  failure.steps == execution.executed, "Rethrow lost ldelem.i4 or step count");
            check(!call.result.kind && call.exception.address, "Missing typed exception handoff");
            const auto type = heap.type_id(call.exception);
            check(type == table.core_type("IndexOutOfRangeException"), "Escaped the wrong exception");
            const auto definition = table.type(type).definition;
            const auto& tables = scope.image(definition.image).tables();
            const auto actual = tables.string(tables.column(definition.token, 1));
            std::printf("%.*s", static_cast<int>(actual.size()), actual.data());
            std::fprintf(stderr, "origin=%08X+%X\n", failure.token, failure.il_offset);
        }
        std::printf(",stress=%d,steps=%llu,filters=%llu,cleanups=%llu,handlers=%llu,gc=%llu,collections=%llu\n",
                    stress, execution.executed, status.filters, status.cleanups, status.handlers,
                    status.collection_calls, status.stress_collections);
        check(!status.faulted && execution.executed && (status.stress_collections != 0) == stress,
              "Wrong execution or stress state");
        if (stop) {
            stop->status = nullptr;
            check(stop->offset != unknown_offset && stop->before > 0, "Missing replacement cleanup");
        }
        if (suite == "Dynamic") {
            check(status.local_allocations == 1 &&
                  status.peak_localloc_bytes >= static_cast<unsigned>(input + 1) * sizeof(int),
                  "Dynamic cleanup did not retain its frame allocation");
        }
        if (range) {
            // The original BCL is free to perform additional internal handling.
            check(status.handlers >= handlers, "Missing range handler");
        } else {
            check(status.filters == filters && status.cleanups == cleanups && status.handlers == handlers &&
                  status.collection_calls == collections, "Wrong exception or explicit GC sequence");
        }
    };

    if (range) {
        const auto fill = compile("Range");
        verify(fill, 0, 0, 0, 0, 0);
        for (int start : {-1, 2, 3}) {
            verify(fill, start, 0, 0, 1, 0);
        }
        return;
    }

    auto suspended_writes = [&] {
        const auto suspended = compile("Suspended");
        verify(suspended, 0, 1, 2, 1, 2);
        verify(suspended, 1, 2, 2, 1, 2);
        verify(suspended, 2, 2, 2, 2, 2);
        verify(suspended, 3, 3, 2, 3, 2);
        verify(suspended, 4, 4, 2, 2, 2);
    };
    if (suite == "Dynamic") {
        suspended_writes();
        return;
    }
    const auto partial = compile("Partial");
    for (int mode : {1, 0, -1}) {
        verify(partial, mode, 1, 2, 1, 3);
    }
    verify(compile("Same"), 1, 0, 0, 3, 1);
    const auto rethrow = compile("Rethrow", true);
    verify(rethrow, 1, 0, 0, 2, 1, true);
    verify(rethrow, 0, 0, 0, 0, 0);
    CleanupStop stop;
    const auto cascade = compile("Cascade");
    verify(cascade, 96, 0, 96, 1, 0, false, &stop);
    const auto nested = compile("Nested");
    verify(nested, 1, 1, 1, 2, 2);
    verify(nested, 0, 0, 1, 1, 1);
    const auto each = compile("Iterate");
    verify(each, 0, 0, 1, 0, 0);
    verify(each, 1, 1, 1, 1, 1);
    verify(each, 2, 1, 1, 1, 1);
    suspended_writes();

    // Stop at the first instruction of the second cleanup, after the first
    // replacement. A VM limit must not be caught or run any more cleanups.
    const auto token = cascade.method(stop.method).token;
    vm::StaticState abort_state;
    vm::ManagedHeap abort_heap(table, layouts);
    runtime::ManagedServices abort_services{table, layouts, abort_heap, stress};
    const auto id = table.entry({0, cascade.entry().token});
    const auto program = runtime::compile_calls(prepare::plan_host(table, id, {}), abort_state);
    const runtime::HostValue argument{1, 96, {}};
    runtime::HostCall call{&argument, 1};
    runtime::CallStatus status{};
    interp::Execution execution{stop.before};
    try {
        runtime::invoke_values(program, abort_state, call, execution, {}, &status, &abort_services);
    } catch (const Failure& failure) {
        check(failure.code == Error::LimitExceeded && failure.token == token && failure.image_index == 0 &&
              failure.il_offset == stop.offset && failure.steps == stop.before && execution.executed == stop.before,
              "Replacement cleanup aborted at the wrong site");
        check(status.faulted && status.wrote_statics && status.cleanups == 2 && !status.filters &&
              !status.handlers && !call.result.kind && !call.exception.address,
              "Budget abort entered managed handling or committed a result");
        std::fprintf(stderr, "abort=%08X+%X steps=%llu cleanups=2 stress=%d\n", token, stop.offset,
                     stop.before, stress);
        return;
    }
    check(false, "Replacement cleanup unexpectedly survived budget stop");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 4, "Expected ExceptionWrites.dll framework-directory Dispatch|Dynamic|Range");
        const std::string_view suite = argv[3];
        check(suite == "Dispatch" || suite == "Dynamic" || suite == "Range", "Unknown suite");
        for (bool stress : {false, true}) {
            run(argv[1], argv[2], stress, suite);
        }
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Error=%d image=%u token=%08X IL=%08X steps=%llu: %s\n",
                     static_cast<int>(failure.code), failure.image_index, failure.token,
                     failure.il_offset, failure.steps, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
