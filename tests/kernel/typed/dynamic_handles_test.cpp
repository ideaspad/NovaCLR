#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "interp/slot_machine.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"
#include "loader/framework_input.h"

#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using Id = std::uint32_t;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
std::vector<std::uint8_t> read(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    std::streamoff n = input.tellg();
    check(n > 0 && n <= UINT32_MAX, "missing input");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(n));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(bytes.data()), n);
    check(input.good(), "input read");
    return bytes;
}
Bytes view(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<Id>(data.size())};
}

struct Trace {
    std::array<Id, 512> entries{};
    std::size_t count = 0;
    static void record(void* user, Id method, Id pc, Id) noexcept {
        auto& self = *static_cast<Trace*>(user);
        if (!pc && self.count < self.entries.size()) self.entries[self.count++] = method;
    }
};

void run(const char* fixture, const std::filesystem::path& fx, const char* cls,
         const char* method, int x, int expected, std::string_view comparison, bool stress) {
    const metadata::CliImage image(view(read(fixture)));
    const loader::FrameworkInput core(view(read(fx / "System.Private.CoreLib.dll")), "win-x64");
    const loader::FrameworkInput runtime(view(read(fx / "System.Runtime.dll")), "win-x64");
    const loader::FrameworkInput collections(view(read(fx / "System.Collections.dll")), "win-x64");
    types::BindingScope scope({&image, &core.image(), &runtime.image(), &collections.image()},
                              {&core, &runtime, &collections});
    types::InstantiationTable table(scope);
    const auto entry = table.entry({0, image.resolve_i32(cls, method, "i32(i32)")});
    if (comparison == "reject" || comparison == "prior") {
        try {
            (void)prepare::plan_managed(table, entry);
        } catch (const Failure& e) {
            std::printf("rejected %s code=%d il=%u %s\n", method, static_cast<int>(e.code),
                        static_cast<unsigned>(e.il_offset), e.reason);
            check(e.code == Error::Unsupported && !e.steps, "wrong failure");
            const std::string_view name = method;
            const std::string_view reason = e.reason;
            if (comparison == "prior") {
                check(e.token == 0x06000b35 && e.il_offset == 32 && e.image_index == 1 &&
                      reason == "Virtual call has no verified receiver", "prior allocation control");
            } else if (name == "Native") {
                check(reason == "RuntimeType native fields are unavailable", "native field check");
            } else if (name == "UIntVararg") {
                check(reason == "Expected a static Int32 vararg signature", "vararg control");
            } else {
                check(name == "RefInt" && e.il_offset == 2, "unexpected typed baseline failure");
            }
            return;
        }
        throw std::runtime_error("unexpected plan admission");
    }
    const auto plan = prepare::plan_managed(table, entry);
    vm::StaticState statics;
    const auto program = runtime::compile_calls(plan, statics);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, stress};
    interp::Execution execution{100000};
    Trace trace;
    execution.user = &trace;
    execution.method_trace = Trace::record;
    runtime::CallStatus status;
    const auto result = runtime::invoke_calls(program, statics, &x, 1, execution, {}, &status, &services);
    unsigned from = 0;
    unsigned compare = 0;
    for (std::size_t i = 0; i < trace.count; ++i) {
        const auto def = table.method(trace.entries[i]).definition;
        if (def.image != scope.core_library()) continue;
        const auto info = core.image().method(def.token);
        if (core.image().tables().string(core.image().tables().column(info.owner, 1)) != "Type") continue;
        if (info.name == "GetTypeFromHandle") ++from;
        if (info.name == comparison) ++compare;
    }
    std::printf("%s(%d)=%d steps=%llu from_handle=%u compare=%u explicit=%llu stress=%llu\n", method,
                x, result, (unsigned long long)execution.executed, from, compare,
                (unsigned long long)status.collection_calls, (unsigned long long)status.stress_collections);
    check(result == expected && !status.faulted, "result mismatch");
    const std::string_view name = method;
    const unsigned expected_calls = comparison == "none" ? 0u : name == "Iterator" ? 2u : 1u;
    const unsigned expected_handles = (name == "Equal" || name == "Different") ? 3u : expected_calls * 2;
    check(from == expected_handles && compare == expected_calls, "original managed Type entry count");
    const bool collected = name == "Equal" || name == "Different" || name == "RefInt" ||
                           name == "RefUnsigned" || name == "ArgOnly";
    check(status.collection_calls == (collected ? 1u : 0u), "explicit collection count");
    if (stress) check(status.stress_collections > 0, "no injected GC");
}
}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 8, "expected DLL framework type method input result comparison");
        run(argv[1], argv[2], argv[3], argv[4], std::stoi(argv[5]), std::stoi(argv[6]), argv[7], false);
        run(argv[1], argv[2], argv[3], argv[4], std::stoi(argv[5]), std::stoi(argv[6]), argv[7], true);
        return 0;
    } catch (const novaclr::Failure& e) {
        std::fprintf(stderr, "failure code=%d token=%08x il=%u image=%u reason=%s\n",
                     static_cast<int>(e.code), static_cast<unsigned>(e.token),
                     static_cast<unsigned>(e.il_offset), static_cast<unsigned>(e.image_index), e.reason);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    return 1;
}
