#include "vm/managed_values.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/call_stack.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdint>
#include <filesystem>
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
    explicit Input(const std::filesystem::path& path) {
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

int run(const char* path, const std::filesystem::path& fx) {
    using loader::FrameworkInput;
    const metadata::CliImage dll(Input(path).bytes());
    const FrameworkInput core(Input(fx / "System.Private.CoreLib.dll").bytes(), "win-x64");
    const FrameworkInput runtime_pack(Input(fx / "System.Runtime.dll").bytes(), "win-x64");
    const FrameworkInput collections(Input(fx / "System.Collections.dll").bytes(), "win-x64");
    const types::BindingScope scope({&dll, &core.image(), &runtime_pack.image(), &collections.image()},
                                    {&core, &runtime_pack, &collections});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);

    vm::ManagedHeap active(table, layouts);
    vm::StaticState statics;
    runtime::ManagedServices services{table, layouts, active, true};
    const auto invoke = [&](const char* name, std::int32_t input, std::int32_t expected) {
        const auto target = dll.resolve_i32("Independent.Places", name, "i32(i32)");
        const auto methods = prepare::plan_managed(table, table.entry({0, target}));
        const auto program = runtime::compile_calls(methods, statics);
        runtime::CallStatus status{};
        interp::Execution execution{100000};
        const auto result = runtime::invoke_calls(program, statics, &input, 1, execution, {}, &status, &services);
        std::cout << name << "(" << input << ")=" << result << '\n';
        require(result == expected && status.collection_calls == 1 && status.stress_collections,
                "static address result or collection count");
    };
    invoke("Same", 37, 176);
    invoke("Separate", 37, 154);
    invoke("Rooted", 37, 148);
    invoke("Composite", 37, 37);
    for (const auto* name : {"Readonly", "PerThread", "Escape"}) {
        const auto target = dll.resolve_i32("Independent.Limits", name, "i32(i32)");
        try {
            (void)prepare::plan_managed(table, table.entry({0, target}));
        } catch (const Failure& failure) {
            if (failure.code != Error::Unsupported || failure.steps) throw;
            continue;
        }
        throw std::runtime_error("unexpected static address grant");
    }
    invoke("Same", -9, -8);

    const auto token = dll.resolve_i32("Independent.Places", "Rooted", "i32(i32)");
    const auto plan = prepare::plan_managed(table, table.entry({0, token}));
    Index owner = 0;
    Index id = 0;
    for (const auto& field : plan.fields) {
        if (field.reference) {
            require(!owner, "expected one static object field");
            owner = field.owner;
            id = field.id;
        }
    }
    require(owner && id, "missing static object field");
    const auto array = table.szarray(table.field(id).value);
    const auto i4 = table.primitive(0x08);
    for (bool per_thread : {true, false}) {
        vm::StaticState restricted;
        restricted.prepare_type(owner, 0, 0, false);
        restricted.prepare_reference(id, owner, !per_thread, per_thread);
        require(!restricted.begin(owner, vm::StaticTrigger::Field).method, "unexpected initializer");
        const auto before = active.heap().live_objects();
        try {
            (void)restricted.storage(active, owner, id, array, true, false);
            throw std::runtime_error("restricted field granted a domain alias");
        } catch (const Failure& failure) {
            require(failure.code == Error::Unsupported && before == active.heap().live_objects(),
                    "restricted alias had allocation effects");
        }
    }
    for (Index capacity : {1u, 3u}) {
        vm::ManagedHeap heap(table, layouts, 4096, capacity);
        vm::StaticState state;
        vm::CallStack stack(1, 1);
        vm::ManagedValues inactive(stack, heap.heap());
        state.prepare_type(owner, 0, 1, false);
        state.prepare_reference(id, owner);
        require(state.begin(owner, vm::StaticTrigger::Field).method == 1, "initializer not entered");
        const auto previous = heap.allocate(i4);
        state.store_reference(owner, id, previous);
        require(!state.begin(owner, vm::StaticTrigger::Field).method, "recursive initializer");
        auto storage = [&] { return state.storage(heap, owner, id, array, true, false); };
        if (capacity == 1) {
            require(heap.heap().should_collect(heap.descriptor(array), 1), "missed allocation pressure");
            require(heap.collect(state, inactive).objects_marked == 1, "lost old inline static before migration");
            try {
                storage();
                throw std::runtime_error("missing migration limit");
            } catch (const Failure& failure) {
                require(failure.code == Error::LimitExceeded, "unexpected allocation failure");
            }
            require(!state.has_storage(owner, id, true) && state.load_reference(owner, id) == previous &&
                    heap.collect(state, inactive).objects_marked == 1, "failed migration changed static state");
            state.store_reference(owner, id, {});
            require(heap.collect(state, inactive).objects_freed == 1, "lost inline static release");
            require(!storage().load_reference().address, "nonzero recovered field");
            state.complete(owner);
            continue;
        }
        const auto cell = storage();
        require(!heap.known_receivers().count(array), "internal static storage array leaked into known_receivers");
        require(cell.load_reference() == previous, "lost pre-address reference");
        const auto current = heap.allocate(i4);
        cell.store_reference(current);
        require(state.load_reference(owner, id) == current, "direct load missed alias store");
        state.store_reference(owner, id, previous);
        require(cell.load_reference() == previous, "alias load missed direct store");
        const auto live = heap.collect(state, inactive);
        require(live.roots == 1 && live.objects_marked == 2 && live.objects_freed == 1 &&
                !heap.heap().alive(current), "stale or missing inline root");
        state.prepare_reference(id, owner);
        require(storage().owner() == cell.owner(), "re-preparation changed owner");
        const auto exception = heap.allocate(i4);
        state.fail(owner, Failure{Error::ManagedException, "test managed failure"}, exception);
        try {
            storage();
            throw std::runtime_error("escaped type initialization failure");
        } catch (const Failure& failure) {
            require(failure.code == Error::ManagedException, "lost initializer failure");
        }
        const auto failed = heap.collect(state, inactive);
        require(failed.roots == 2 && failed.objects_marked == 3 && state.failure_root(owner) == exception,
                "failed initializer lost its cause or prior static writes");
    }
    std::cout << "Static borrow OK: migration limit, recovery, recursion, alias, exact roots, failure\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        return run(argv[1], argv[2]);
    } catch (const novaclr::Failure& failure) {
        std::cerr << failure.reason << " token " << std::hex << failure.token << " IL " << failure.il_offset << '\n';
    } catch (const std::exception& failure) {
        std::cerr << failure.what() << '\n';
    }
    return 1;
}

