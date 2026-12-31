// Observe explicit managed collections in the same sealed scope. No fixture
// supplies an object reference or a root to the test observer.
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr;
using Index = std::uint32_t;

struct Input {
    std::vector<std::uint8_t> storage;
    explicit Input(const char* path) {
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        const std::streamoff length = f.tellg();
        if (length <= 0 || length > UINT32_MAX) throw std::runtime_error("input size");
        storage.resize(static_cast<std::size_t>(length));
        f.seekg(0);
        if (!f.read(reinterpret_cast<char*>(storage.data()), length)) throw std::runtime_error("read failed");
    }
    Bytes bytes() const { return {storage.data(), static_cast<Index>(storage.size())}; }
};


void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

int run(const char* path, const char* type) {
    using loader::FrameworkInput;
    const metadata::CliImage dll(Input(path).bytes());
    const FrameworkInput core(Input("System.Private.CoreLib.dll").bytes(), "win-x64");
    const FrameworkInput runtime_pack(Input("System.Runtime.dll").bytes(), "win-x64");
    const FrameworkInput collections(Input("System.Collections.dll").bytes(), "win-x64");
    const types::BindingScope scope({&dll, &core.image(), &runtime_pack.image(), &collections.image()},
                                    {&core, &runtime_pack, &collections});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);

    const bool boxes = std::string(type) == "Independent.Boxes";
    const auto plan = [&](const char* name) {
        const auto token = dll.resolve_i32(type, name, "i32(i32)");
        return prepare::plan_managed(table, table.entry({0, token}));
    };
    const auto sweep = plan("Sweep");
    const std::vector<const char*> cases = boxes
        ? std::vector<const char*>{"Owner", "WriteBack", "Nested", "Copy"}
        : std::vector<const char*>{"Rooted", "Composite"};
    std::cout << "method,stress,result,roots,marked,live_after_call,live_after_sweep,freed,stress_collections\n";
    for (const auto* name : cases) {
        const auto entry = plan(name);
        for (bool stress : {false, true}) {
            vm::StaticState statics;
            vm::ManagedHeap heap(table, layouts);
            runtime::ManagedServices services{table, layouts, heap, stress};
            const auto program = runtime::compile_calls(entry, statics);
            const auto release = runtime::compile_calls(sweep, statics);
            const std::int32_t value = 41;
            auto invoke = [&](const runtime::CallProgram& target, runtime::CallStatus& report) {
                interp::Execution execution{1000000};
                const auto result = runtime::invoke_calls(target, statics, &value, 1, execution, {}, &report, &services);
                require(!report.faulted && report.interpreted_entries && !report.compiled_entries, "invalid route");
                require(report.collection_calls == 1 && !report.pressure_collections, "unexpected collection");
                require((report.stress_collections != 0) == stress, "missing stress collection");
                return result;
            };
            runtime::CallStatus held, released;
            const auto result = invoke(program, held);
            const auto live = heap.heap().live_objects();
            require(invoke(release, released) == value, "sweep returned wrong result");
            const auto remaining = heap.heap().live_objects();
            std::cout << name << ',' << stress << ',' << result << ',' << held.last_roots << ','
                      << held.last_marked << ',' << live << ',' << remaining << ',' << released.last_freed
                      << ',' << held.stress_collections + released.stress_collections << std::endl;
            require(held.last_roots && held.last_marked && released.last_marked == remaining, "missing roots");
            if (boxes) {
                const auto count = std::string(name) == "Nested" ? 2u : 1u;
                require(held.last_marked == count && !remaining && !released.last_roots, "box owner lifetime");
                if (!stress) require(live == count && released.last_freed == count, "box reclamation");
            } else {
                // Static backing may remain, but clearing the reference must
                // remove exactly one boxed child from the reachable graph.
                require(remaining && held.last_marked == remaining + 1, "static root lifetime");
                if (!stress) require(live == remaining + 1 && released.last_freed == 1, "child reclamation");
            }
        }
    }
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        return run(argv[1], argv[2]);
    } catch (const novaclr::Failure& f) {
        std::cerr << "setup: " << f.reason << '\n';
    } catch (const std::exception& e) {
        std::cerr << "trace: " << e.what() << '\n';
    }
    return 2;
}
