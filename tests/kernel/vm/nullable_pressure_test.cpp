#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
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

    const auto check_call = [&](const char* method, Index capacity, bool fill,
                                Index pressure, Index marked, Index expected) {
        const auto token = dll.resolve_i32(type, method, "i32(i32)");
        const auto plan = prepare::plan_managed(table, table.entry({0, token}));
        bool nullable_box = false;
        for (const auto& unit : plan.methods) {
            for (const auto& site : unit.checked.sites) {
                if (site.op == ir::ManagedOp::Box && layouts.nullable(site.binding.symbol)) {
                    nullable_box = true;
                }
            }
        }
        if (std::string(type) == "Independent.Options") {
            require(nullable_box, "compiler eliminated nullable boxing case");
        }
        vm::StaticState state;
        vm::ManagedHeap heap(table, layouts, capacity ? 4096 : 0, capacity);
        runtime::ManagedServices services{table, layouts, heap};
        const auto program = runtime::compile_calls(plan, state);
        gc::ObjectRef disposable{};
        if (fill) {
            disposable = heap.allocate(table.primitive(0x08));
        }
        const std::int32_t arg = 41;
        runtime::CallStatus status;
        interp::Execution execution{100000};
        const auto result = runtime::invoke_calls(program, state, &arg, 1, execution, {}, &status, &services);
        std::cout << method << " result=" << result << " pressure=" << status.pressure_collections
                  << " reclaimed=" << status.pressure_freed << " marked=" << status.last_marked << std::endl;
        require(!status.faulted && static_cast<Index>(result) == expected, "wrong result");
        require(status.pressure_collections == pressure && status.pressure_freed == pressure, "pressure count");
        require(status.collection_calls == 1 && status.last_marked == marked, "explicit collection");
        require(!fill || !heap.heap().alive(disposable), "garbage retained");
        vm::CallStack stack(1, 1);
        vm::ManagedValues empty(stack, heap.heap());
        const auto swept = heap.collect(state, empty);
        require(!swept.roots && !heap.heap().live_objects(), "nullable root leak");
    };
    if (std::string(type) == "Independent.Options") {
        // No allocation at all for a missing value. Even on a full heap
        // there must be no pressure stop before its explicit collection.
        check_call("Missing", 0, false, 0, 0, 41);
        check_call("Missing", 1, true, 0, 0, 41);
        check_call("Number", 1, true, 1, 1, 41);
        // Full heap when the outer box site executes. Only the T? value
        // carries its child after Record's evaluation stack has advanced.
        check_call("Child", 2, true, 1, 2, 41);
    } else {
        check_call("Read", 2, false, 0, 1, 41);
        check_call("Empty", 1, false, 0, 1, 1);
        check_call("Detach", 2, false, 0, 2, 41);

        const auto token = dll.resolve_i32(type, "Read", "i32(i32)");
        const auto plan = prepare::plan_managed(table, table.entry({0, token}));
        vm::StaticState state;
        vm::ManagedHeap heap(table, layouts, 4096, 1);
        runtime::ManagedServices services{table, layouts, heap};
        const auto program = runtime::compile_calls(plan, state);
        interp::Execution execution{100000};
        runtime::CallStatus report;
        const std::int32_t arg = 41;
        try {
            runtime::invoke_calls(program, state, &arg, 1, execution, {}, &report, &services);
            throw std::runtime_error("temporary allocated over capacity");
        } catch (const Failure& failure) {
            require(failure.code == Error::LimitExceeded && report.faulted && report.pressure_collections == 1 &&
                    !report.pressure_freed && !report.collection_calls && heap.heap().live_objects() == 1,
                    "allocation failure lost input or retried");
        }
    }
    std::cout << "Nullable pressure OK\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        return run(argv[1], argv[2]);
    } catch (const novaclr::Failure& failure) {
        std::cerr << failure.reason << " token=" << failure.token << " il=" << failure.il_offset << '\n';
    } catch (const std::exception& failure) {
        std::cerr << failure.what() << '\n';
    }
    return 1;
}
