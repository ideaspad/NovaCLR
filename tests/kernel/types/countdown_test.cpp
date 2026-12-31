#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <novaclr/api.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::types;
using Blob = std::vector<std::uint8_t>;
using Oracle = std::map<std::pair<std::string, int>, int>;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Blob read(const char* name) {
    std::ifstream file(name, std::ios::binary);
    Blob data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    check(!data.empty() && data.size() < UINT32_MAX, name);
    return data;
}

Bytes view(const Blob& blob) {
    return {blob.data(), static_cast<std::uint32_t>(blob.size())};
}

void internal(const BindingScope& scope, const Oracle& expected, bool reverse) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap};
    const auto entry = [&](const char* name) {
        const std::string type = std::string(name) == "MethodGrowth" ? "Boundary.Cases" : "Boundary.Countdowns";
        return table.entry({0, scope.image(0).resolve_i32(type, name, "i32(i32)")});
    };
    const auto rejected = [&](const char* name, Error error, prepare::PlanLimits limits = {}) {
        try {
            prepare::plan_managed(table, entry(name), limits);
        } catch (const Failure& failure) {
            std::printf("%s internalError=%u %s\n", name, static_cast<unsigned>(failure.code), failure.reason);
            check(failure.code == error, name);
            if (std::string(name) == "BeforeMissing") {
                check(scope.image(0).method(failure.token).name == "Body", "missed fixed dependency");
            }
            return;
        }
        throw std::runtime_error(name);
    };
    const auto negative = [&] {
        for (const auto name : {"Rebound", "Equal", "Weak", "WeakFirst", "Merged", "MethodGrowth",
                                "BeforeUnknown", "BeforeMissing"}) {
            rejected(name, Error::Unsupported);
        }
    };
    if (reverse) negative();
    // The wrapper and MethodGrowth take two more nodes than A/B alone.
    prepare::PlanLimits limits;
    limits.methods = 6;
    rejected("Four", Error::LimitExceeded, limits);
    limits.methods = 7;
    check(prepare::plan_managed(table, entry("Four"), limits).methods.size() == 7, "last node");
    const auto run = [&](const char* name, unsigned count) {
        const auto plan = prepare::plan_managed(table, entry(name));
        const auto program = runtime::compile_calls(plan, statics);
        for (const std::int32_t x : {0, 3, 4}) {
            std::map<MethodId, unsigned> traces;
            for (const auto& method : plan.methods) {
                check(program.method(method.id).id == method.id, "missing emitted method");
                if (!table.method(method.id).arguments.empty()) traces.emplace(method.id, 0u);
            }
            check(traces.size() == count, name);
            interp::Execution execution{10000};
            execution.user = &traces;
            execution.method_trace = [](void* user, MethodId method, std::uint32_t pc, std::uint32_t) noexcept {
                auto& hits = *static_cast<std::map<MethodId, unsigned>*>(user);
                const auto it = hits.find(method);
                if (!pc && it != hits.end()) ++it->second;
            };
            runtime::CallStatus status;
            const auto result = runtime::invoke_calls(program, statics, &x, 1, execution, {}, &status, &services);
            check(!status.faulted && result == expected.at({name, x}), name);
            for (const auto& hit : traces) check(hit.second == 1, "missing or repeated generic entry");
        }
        std::printf("%s verified=%zu emitted=%zu genericEntries=%u\n",
                    name, plan.methods.size(), plan.methods.size(), count);
    };
    run("Zero", 1);
    run("Two", 3);
    run("Three", 4);
    run("Four", 5);
    run("Alternating", 7);
    run("Mutual", 2);
    run("Instance", 3);
    if (!reverse) negative();
    rejected("Huge", Error::LimitExceeded);
    run("Four", 5);
    run("Writes", 0);
}

NCR_Bytes text(const std::string& str) {
    return {reinterpret_cast<const std::uint8_t*>(str.data()), static_cast<std::uint32_t>(str.size())};
}

void external(const Oracle& expected, bool reverse) {
    const NCR_Api* api = nullptr;
    check(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &api) == NCR_OK && api, "api");
    const auto* extension = reinterpret_cast<const NCR_ApiR3*>(api);
    NCR_Handle context = 0;
    check(api->create(&context) == NCR_OK, "create");
    const auto load = [&](const char* file, bool framework) {
        const auto data = read(file);
        const NCR_Bytes bytes{data.data(), static_cast<std::uint32_t>(data.size())};
        NCR_Handle image = 0;
        const auto status = framework ? extension->load_framework(context, bytes, &image)
                                      : extension->base.load(context, bytes, &image);
        check(status == NCR_OK && image, file);
        return image;
    };
    const auto app = load("Growth.dll", false);
    load("System.Private.CoreLib.dll", true);
    load("System.Runtime.dll", true);
    load("System.Collections.dll", true);
    check(extension->base.seal(context) == NCR_OK, "seal");
    const auto run = [&](const std::string& name, NCR_Status wanted) {
        const auto owner = name == "MethodGrowth" ? "Boundary.Cases" : "Boundary.Countdowns";
        NCR_Handle method = 0;
        check(extension->base.resolve(context, app, text(owner), text(name), text("i32(i32)"), &method) == NCR_OK,
              "resolve");
        for (const std::int32_t x : {0, 3, 4}) {
            std::int32_t result = INT32_MIN;
            const auto outcome = extension->base.invoke_i32(context, method, &x, 1, &result);
            check(outcome == wanted, name.c_str());
            if (outcome == NCR_OK) {
                check(result == expected.at({name, x}), name.c_str());
                continue;
            }
            std::uint32_t needed = 0;
            NCR_FailureInfo info{};
            check(extension->base.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK,
                  "failure_info");
            check(info.status == wanted && info.stage == NCR_STAGE_PREPARE && info.method == method &&
                  info.context == context && info.request_id && info.image == app && info.token &&
                  info.il_offset != UINT32_MAX && !info.steps && !info.effects && result == INT32_MIN &&
                  info.disposition == NCR_DISPOSITION_CONTINUE && info.health == NCR_HEALTH_HEALTHY, "atomic refusal");
        }
        std::printf("public %s status=%d\n", name.c_str(), static_cast<int>(wanted));
    };
    const auto failures = [&] {
        for (const auto name : {"MethodGrowth", "Weak", "WeakFirst", "Merged", "Rebound", "Equal",
                                "BeforeUnknown", "BeforeMissing"}) {
            run(name, NCR_UNSUPPORTED);
        }
        run("Huge", NCR_LIMIT_EXCEEDED);
        run("Writes", NCR_OK);
    };
    if (reverse) failures();
    for (const auto name : {"Zero", "Two", "Three", "Four", "Alternating", "NoGrowth", "Mutual", "Instance"}) run(name, NCR_OK);
    if (!reverse) failures();
    run("Three", NCR_OK);
    check(api->close(context) == NCR_OK, "close");
}
}  // namespace

int main() {
    try {
        Oracle expected;
        std::ifstream file("expected.txt");
        std::string name;
        int x = 0, value = 0;
        while (file >> name >> x >> value) check(expected.emplace(std::make_pair(name, x), value).second, "duplicate");
        check(expected.size() == 45, "incomplete reference");
        const metadata::CliImage cases(view(read("Growth.dll")));
        const loader::FrameworkInput core(view(read("System.Private.CoreLib.dll")), "win-x64");
        const loader::FrameworkInput runtime(view(read("System.Runtime.dll")), "win-x64");
        const loader::FrameworkInput collections(view(read("System.Collections.dll")), "win-x64");
        const BindingScope scope({&cases, &core.image(), &runtime.image(), &collections.image()},
                                 {&core, &runtime, &collections});
        for (const bool reverse : {false, true}) {
            internal(scope, expected, reverse);
            external(expected, reverse);
        }
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token=%08x IL=%08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
