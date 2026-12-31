// Private execution witness. An R3 scalar diagnostic alone carries no exception type.
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "runtime/host_values.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using Index = std::uint32_t;

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

struct File {
    std::vector<std::uint8_t> bytes;

    explicit File(const char* name) {
        std::ifstream file(name, std::ios::binary);
        check(file.good(), "missing input");
        bytes.assign(std::istreambuf_iterator<char>(file), {});
        check(!bytes.empty() && bytes.size() <= UINT32_MAX && !file.bad(), "invalid input");
    }

    Bytes view() const { return {bytes.data(), static_cast<Index>(bytes.size())}; }
};

void invoke(const types::BindingScope& scope, const char* name, std::int32_t x, bool stress) {
    const auto& image = scope.image(0);
    const auto token = image.resolve_i32("Unrelated.Exercises", name, "i32(i32)");
    const auto body = image.body(token);
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, stress};
    const runtime::HostValue arg{1, static_cast<Index>(x), {}};
    runtime::HostCall call{&arg, 1};
    runtime::CallStatus status{};
    interp::Execution execution{8192};
    bool entered = false;
    const char* kind = "value";
    Index offset = 0;
    try {
        const auto plan = prepare::plan_host(table, table.entry({0, token}), {});
        const auto program = runtime::compile_calls(plan, state);
        entered = true;
        runtime::invoke_values(program, state, call, execution, {}, &status, &services);
        check(call.result.kind == 1 && !call.exception.address, "ambiguous normal return");
    } catch (const Failure& error) {
        if (error.image_index != 0 || error.token != token || error.steps != execution.executed) throw;
        offset = error.il_offset;
        if (offset >= body.il.size || body.il.data[offset] != 0x4a) throw; // ldind.i4
        check(!call.result.kind && !call.result.bits && !call.result.object.address, "partial result");
        if (!entered && error.code == Error::Unsupported &&
            std::string_view(error.reason) == "Unproven null borrow consumer") {
            check(!call.exception.address && !execution.executed, "observable preflight refusal");
            kind = "refused";
        } else if (entered && error.code == Error::ManagedException) {
            check(!status.wrote_statics && !status.wrote_heap, "unexpected write before read fault");
            check(call.exception.address && heap.type_id(call.exception) == table.core_type("NullReferenceException"),
                  "different managed exception type");
            kind = "System.NullReferenceException";
        } else {
            throw;
        }
    }
    check(!status.faulted && (execution.executed != 0) == entered &&
          execution.executed + execution.remaining == 8192, "wrong execution state");
    check((status.stress_collections != 0) == (stress && status.managed_sites != 0), "wrong GC mode");
    std::printf("%s,%d,%s,%d,%08x,%08x,%llu\n", name, x, kind, static_cast<std::int32_t>(call.result.bits),
                token, offset, execution.executed);
}
}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "expected normal or stress");
        const std::string_view mode = argv[1];
        check(mode == "normal" || mode == "stress", "unknown mode");
        const File app("Novel.dll"), a("System.Private.CoreLib.dll"), b("System.Runtime.dll"),
            c("System.Collections.dll");
        const metadata::CliImage image(app.view());
        const loader::FrameworkInput core(a.view(), "win-x64"), runtime(b.view(), "win-x64"),
            collections(c.view(), "win-x64");
        const types::BindingScope scope({&image, &core.image(), &runtime.image(), &collections.image()},
                                        {&core, &runtime, &collections});
        std::puts("method,input,state,value,token,offset,steps");
        for (const auto name : {"DefaultCase", "BadResult", "WrongBranch"}) {
            for (const auto x : {13, -9, 0, INT32_MIN, INT32_MAX}) {
                invoke(scope, name, x, mode == "stress");
            }
        }
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%s token=%08x IL=%08x\n", error.reason, error.token, error.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
