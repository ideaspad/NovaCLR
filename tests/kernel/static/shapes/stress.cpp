// Internal execution trace. Link to the unmodified generated provider and
// the same installed library as the C11 host, never to an alternative VM.
#include "../../mixed/fixture.h"

#include "aot/static_package.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "runtime/static_binding.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <array>
#include <cstdio>
#include <string_view>

namespace {
using namespace novaclr;
using fixture::check;
using Word = std::uint32_t;

loader::FrameworkInput framework(const char* file) {
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(in.tellg());
    check(size > 0 && size <= 64 * 1024 * 1024, "framework length");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(bytes.data()), size);
    check(in.good(), "framework input");
    return loader::FrameworkInput({bytes.data(), static_cast<Word>(size)}, "win-x64");
}

struct Trace {
    struct Step { Word id, pc, il; };
    std::array<Step, 4096> path{};
    Word count = 0;

    static void log(void* user, Word id, Word pc, Word il) noexcept {
        auto& trace = *static_cast<Trace*>(user);
        if (trace.count < trace.path.size()) trace.path[trace.count++] = {id, pc, il};
    }
};

bool selected(aot::Selection selection, Word id, Word root) {
    return selection == aot::Selection::All || (id == root) == (selection == aot::Selection::Root);
}

void observe(const types::BindingScope& scope, Word token, bool linked) {
    types::InstantiationTable table(scope);
    vm::StaticState state;
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto* package = aot::linked_package();
    check(package && package->token == token, "entry mismatch");
    const auto program = linked ? runtime::bind_static(table, state, 77) :
        runtime::compile_calls(prepare::plan_managed(table, table.entry({0, token})), state);
    const auto root = program.entry().id;
    for (const std::int32_t arg : {-8, 0, 11, INT32_MIN, INT32_MAX}) {
        runtime::CallStatus status;
        Trace trace;
        interp::Execution exec{trace.path.size()};
        exec.user = &trace;
        exec.method_trace = Trace::log;
        const auto result = runtime::invoke_calls(program, state, &arg, 1, exec, {}, &status, &services);
        check(!status.faulted && !status.fail_fast && trace.count &&
              trace.count == exec.executed && exec.executed + exec.remaining == trace.path.size(),
              "execution, ledger or trace mismatch");
        check(status.stress_collections != 0, "collection at stops missing");
        const bool root_only = package->selection == aot::Selection::Root;
        const bool all = package->selection == aot::Selection::All;
        check((status.compiled_entries > 0) == linked && (status.interpreted_entries > 0) == (!linked || !all),
              "backend mix");
        if (linked && root_only) check(status.compiled_entries == 1, "unexpected root reentry");
        for (Word i = 0; i < trace.count; ++i) {
            const auto step = trace.path[i];
            const auto& method = program.method(step.id);
            check(static_cast<bool>(method.compiled) == (linked && selected(package->selection, step.id, root)),
                  "unexpected compiled selection");
            std::printf("pc,%u,%u,%u,%u,%u\n", step.id, method.image, method.token, step.pc, step.il);
        }
        std::printf("end,%d,%d,%u,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu\n",
                    arg, result, trace.count, status.collection_calls, status.stress_collections,
                    status.last_roots, status.last_marked, status.last_freed,
                    status.filters, status.handlers, status.cleanups,
                    status.compiled_entries, status.interpreted_entries);
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 4, "expected owner, method and mode");
        const auto app = fixture::read_image("Consumer.dll");
        const auto impl = fixture::read_image("Supplier.dll");
        const auto core = framework("System.Private.CoreLib.dll");
        const auto runtime = framework("System.Runtime.dll");
        const novaclr::types::BindingScope scope{
            {&app, &impl, &core.image(), &runtime.image()}, {&core, &runtime}};
        const auto token = app.resolve_i32(argv[1], argv[2], "i32(i32)");
        const std::string_view mode = argv[3];
        check(mode == "interp" || mode == "static", "unknown mode");
        observe(scope, token, mode == "static");
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "%s token=%08X IL=%u steps=%llu\n", failure.reason,
                     failure.token, failure.il_offset, failure.steps);
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "%s\n", failure.what());
    }
    return 1;
}
