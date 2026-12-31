#include <novaclr/api.h>

#include "bcl/net10/service_catalog.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using U32 = std::uint32_t;
using I32 = std::int32_t;
constexpr U32 wrapper = 0x06000551;
constexpr U32 import_token = 0x06000590;
constexpr U32 terminal_il = 0x18;
constexpr I32 sentinel = 0x61626364;

void require(bool test, const char* message) {
    if (!test) {
        throw std::runtime_error(message);
    }
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = file.tellg();
    require(size > 0 && size <= UINT32_MAX, "Invalid file size");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    file.seekg(0);
    require(file.read(reinterpret_cast<char*>(data.data()), size).good(), "File read failed");
    return data;
}

Bytes bytes(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<U32>(data.size())};
}

struct Event {
    U32 method, pc, il;
};

struct Trace {
    std::array<Event, 512> events{};
    std::size_t count = 0;

    static void record(void* user, U32 method, U32 pc, U32 il) noexcept {
        auto& self = *static_cast<Trace*>(user);
        if (self.count < self.events.size()) {
            self.events[self.count] = {method, pc, il};
        }
        ++self.count;
    }

    void verify(const runtime::CallProgram& program, const metadata::CliImage& core) const {
        // Locked 10.0.14 CoreLib. These are IL call operands, not VM labels.
        struct Edge {
            U32 token, il, target;
        };
        constexpr Edge path[] = {
            {0x0600054d, 7, 0x06000550}, {0x06000550, 15, wrapper}, {wrapper, terminal_il, import_token}
        };
        require(count && count <= events.size(), "Missing or truncated trace");
        std::size_t matched = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const auto& event = events[i];
            const auto& method = program.method(event.method);
            if (method.image != 1) {
                continue;
            }
            for (const auto& edge : path) {
                if (edge.token != method.token || edge.il != event.il) {
                    continue;
                }
                require(matched < std::size(path) && &edge == &path[matched], "Repeated or misplaced call");
                ++matched;
                const auto body = core.body(edge.token);
                require(body.il.size >= edge.il + 5 && body.il.data[edge.il] == 0x28, "Missing direct call");
                const auto* p = body.il.data + edge.il + 1;
                const auto target = U32{p[0]} | U32{p[1]} << 8 | U32{p[2]} << 16 | U32{p[3]} << 24;
                require(target == edge.target, "Unexpected call target");
                if (edge.target == import_token) {
                    require(i + 1 == count, "Execution continued after terminal service");
                    const auto instruction = interp::decode(method.code, event.pc);
                    require(instruction.op == ir::Op::Managed, "Missing VM operation");
                    const auto service = method.code.sites.at(instruction.y).binding.service;
                    require(service == static_cast<U32>(bcl::net10::Service::RefuseFailFast),
                            "Terminal service identity lost");
                }
            }
        }
        require(matched == std::size(path), "Incomplete CoreLib execution path");
    }
};

std::uint64_t verify_driver(const types::BindingScope& scope) {
    const auto& input = scope.image(0);
    const auto& core = scope.image(1);
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    vm::StaticState state;
    const auto token = input.resolve_i32("Nova.Tests.Termination", "Probe", "i32(i32)");
    const auto id = table.entry({0, token});
    const auto program = runtime::compile_calls(prepare::plan_managed(table, id), state);
    Trace trace;
    runtime::CallStatus status{};
    auto invoke = [&](I32 value) {
        trace.count = 0;
        interp::Execution execution{100000};
        execution.method_trace = Trace::record;
        execution.user = &trace;
        return runtime::invoke_calls(program, state, &value, 1, execution, {}, &status, &services);
    };
    require(invoke(0) == 17 && !status.fail_fast && !status.faulted && !status.wrote_statics &&
            !status.wrote_heap && !status.handlers && !status.cleanups && !heap.heap().live_objects(),
            "Untaken branch produced effects");
    require(invoke(INT32_MIN) == 7 && !status.fail_fast && !status.faulted && status.handlers == 1 &&
            status.cleanups == 1, "Control did not exercise the same catch and finally");
    try {
        (void)invoke(1);
    } catch (const Failure& failure) {
        if (failure.code != Error::Unsupported || failure.image_index != 1 || failure.token != wrapper ||
            failure.il_offset != terminal_il || !failure.steps || failure.steps != trace.count) {
            throw;
        }
        require(status.fail_fast && status.faulted && status.wrote_statics && !status.filters &&
                !status.handlers && !status.cleanups, "Termination entered managed EH or stayed live");
        trace.verify(program, core);
        std::printf("driver normal=17 control=7 refused=%08X IL=%u steps=%llu handlers=0 cleanups=0\n",
                    failure.token, failure.il_offset, failure.steps);
        return failure.steps;
    }
    throw std::runtime_error("Terminal service returned");
}

template<std::size_t N>
NCR_Bytes text(const char (&value)[N]) {
    return {reinterpret_cast<const std::uint8_t*>(value), static_cast<U32>(N - 1)};
}

void verify_host(const types::BindingScope& scope, std::uint64_t expected_steps) {
    const NCR_Api* base = nullptr;
    require(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) == NCR_OK &&
            base && base->size >= sizeof(NCR_ApiR3), "Invalid API negotiation");
    const auto& r3 = *reinterpret_cast<const NCR_ApiR3*>(base);
    const auto& api = r3.base;
    NCR_Handle ctx = 0;
    require(base->create(&ctx) == NCR_OK && ctx, "Create failed");
    NCR_Handle images[3]{};
    for (U32 i = 0; i < std::size(images); ++i) {
        const auto file = scope.image(i).file();
        const auto load = i == 0 ? api.load : r3.load_framework;
        require(load(ctx, {file.data, file.size}, &images[i]) == NCR_OK && images[i], "Load failed");
    }
    require(api.seal(ctx) == NCR_OK, "Seal failed");
    NCR_Handle method = 0;
    auto resolve = [&] {
        return api.resolve(ctx, images[0], text("Nova.Tests.Termination"), text("Probe"),
                           text("i32(i32)"), &method);
    };
    require(resolve() == NCR_OK && method, "Resolve failed");
    auto failure = [&] {
        NCR_FailureInfo info{};
        U32 needed = 0;
        require(api.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK &&
                needed == sizeof(info) && info.context == ctx && info.request_id &&
                info.health == NCR_HEALTH_FAULTED && info.disposition == NCR_DISPOSITION_CLOSE_ONLY,
                "Missing close-only state");
        return info;
    };
    I32 value = 0, result = sentinel;
    require(api.invoke_i32(ctx, method, &value, 1, &result) == NCR_OK && result == 17, "Safe branch failed");
    value = 1;
    result = sentinel;
    require(api.invoke_i32(ctx, method, &value, 1, &result) == NCR_UNSUPPORTED && result == sentinel,
            "Terminal request changed output or returned wrong status");
    const auto info = failure();
    require(info.status == NCR_UNSUPPORTED && info.stage == NCR_STAGE_EXECUTE &&
            info.effects == (NCR_EFFECT_ENTERED | NCR_EFFECT_MAY_HAVE_WRITTEN) &&
            info.image == images[1] && info.method == method && info.token == wrapper &&
            info.il_offset == terminal_il && info.steps == expected_steps, "Wrong terminal diagnostic");

    // A distinct known-good branch cannot enter this faulted context.
    value = 0;
    require(api.invoke_i32(ctx, method, &value, 1, &result) == NCR_WRONG_STATE && result == sentinel,
            "Faulted context re-entered");
    const auto blocked = failure();
    require(blocked.status == NCR_WRONG_STATE && blocked.stage == NCR_STAGE_INVOKE &&
            blocked.request_id != info.request_id && !blocked.effects && !blocked.steps, "Replay after fault");
    method = UINT64_MAX;
    require(resolve() == NCR_WRONG_STATE && method == UINT64_MAX, "Faulted context resolved a method");
    const auto refused = failure();
    require(refused.stage == NCR_STAGE_RESOLVE && !refused.effects && !refused.steps, "Unexpected resolution");
    require(base->close(ctx) == NCR_OK, "Close failed");
    NCR_Handle next = 0;
    require(base->create(&next) == NCR_OK && next && next != ctx && base->close(next) == NCR_OK,
            "Host could not recover after retirement");
    std::printf("host status=%d effects=%u steps=%llu result=%08X blocked=%d closed=1 recreated=1\n",
                info.status, info.effects, info.steps, static_cast<U32>(result), blocked.status);
}

void run(const char* path, const std::filesystem::path& framework) {
    const metadata::CliImage file(bytes(read_file(path)));
    using loader::FrameworkInput;
    using loader::FrameworkRole;
    const FrameworkInput core(bytes(read_file(framework / "System.Private.CoreLib.dll")),
                              "win-x64", FrameworkRole::CoreLib);
    const FrameworkInput facade(bytes(read_file(framework / "System.Runtime.dll")),
                                "win-x64", FrameworkRole::Runtime);
    const types::BindingScope scope({&file, &core.image(), &facade.image()}, {&core, &facade});
    const auto steps = verify_driver(scope);
    verify_host(scope, steps);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 3, "Expected Termination.dll and framework directory");
        run(argv[1], argv[2]);
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Error %d image=%u token=%08X IL=%08X steps=%llu: %s\n",
                     static_cast<int>(failure.code), failure.image_index, failure.token, failure.il_offset,
                     failure.steps, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
