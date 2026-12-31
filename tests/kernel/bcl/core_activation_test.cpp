#include "bcl/net10/core_bootstrap.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "runtime/core_activation.h"
#include "vm/exception_driver.h"
#include "vm/managed_access.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;

void require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

void exercise(types::InstantiationTable& table, const bcl::CoreBootstrap& core,
              bool literal_first, bool restrict_heap) {
    const auto field = core.empty_string_field();
    const auto owner = core.type(bcl::CoreType::String);
    const auto image = table.type(owner).definition.image;
    const auto module = table.module_type(image);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts, restrict_heap ? 1 : 65536);
    vm::StaticState state;
    state.prepare_type(module, 0, table.initializer(module), false);
    state.prepare_type(owner, module, table.initializer(owner), true);
    state.prepare_reference(field, owner);
    require(!heap.heap().live_bytes(), "preparation allocated a managed string");
    require(!state.begin(owner, vm::StaticTrigger::Field).method, "unexpected String initializer");
    require(!state.load_reference(owner, field).address, "non-null slot before activation");

    // The locked win-x64 10.0.14 CoreLib has a genuine empty string record
    // (01 00) at #US offset 0x91. Verify the fixture before using its token.
    constexpr std::uint32_t empty = 0x70000091;
    require(!table.scope().image(image).tables().user_string(empty & 0xffffff).size,
            "unexpected CoreLib empty literal fixture");
    const auto prior = literal_first ? heap.literal(image, empty) : gc::ObjectRef{};
    bool wrote = false;
    gc::ObjectRef first;
    try {
        first = runtime::load_static_reference(heap, state, field, &wrote);
    } catch (const Failure& failure) {
        if (!restrict_heap || failure.code != Error::LimitExceeded) throw;
        require(!wrote && !state.load_reference(owner, field).address && !heap.heap().live_bytes(),
                "failed creation published a static reference");
        return;
    }
    require(!restrict_heap && wrote && first.address && state.load_reference(owner, field) == first,
            "failed to publish the first empty string");
    require(first == heap.literal(image, empty) && (!literal_first || first == prior),
            "empty literal and static field identities diverged");
    require(heap.heap().string_length(first) == 0, "empty string length");
    vm::CallStack stack(4, 16);
    vm::ManagedValues values(stack, heap.heap());
    heap.collect(state, values);
    wrote = false;
    require(heap.heap().alive(first) && runtime::load_static_reference(heap, state, field, &wrote) == first &&
            !wrote, "lost or repeated empty string commit");
}

// Inject a failure at a real initializer boundary. The failed type slot is
// the only root after publication. This does not execute Enum's actual IL.
void wrapper(types::InstantiationTable& table, const bcl::CoreBootstrap& core) {
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    vm::ExceptionDriver driver(table, layouts, heap, 8);
    const auto owner = core.type(bcl::CoreType::Enum);
    const auto module = table.module_type(table.type(owner).definition.image);
    state.prepare_type(module, 0, table.initializer(module), false);
    state.prepare_type(owner, module, table.initializer(owner), true);
    require(state.begin(owner, vm::StaticTrigger::Field).method != 0, "missing Enum initializer");
    const auto inner = driver.exception_object("OverflowException");
    const auto outer = driver.wrap_initializer(owner, inner);
    state.fail(owner, Failure{Error::ManagedException, "test initializer failed"}, outer);
    vm::CallStack stack(4, 16);
    vm::ManagedValues values(stack, heap.heap());
    heap.collect(state, values);
    const auto seed = core.initialization_failure();
    require(state.failure_root(owner) == outer && heap.type_id(outer) == seed.type,
            "initializer wrapper not rooted");
    const auto data = vm::ManagedAccess::payload(heap.heap(), outer);
    const auto at = [&](types::FieldId field, std::uint32_t size) {
        return data.slice(layouts.field_offset(field), size);
    };
    require(at(seed.exception.hresult_field, 4).load_bits() == 0x80131534 &&
            at(seed.exception.xcode_field, 4).load_bits() == 0xe0434352, "wrapper error codes");
    require(at(seed.inner_exception_field, 8).load_reference() == inner && heap.heap().alive(inner),
            "lost original exception");
    const auto text = at(seed.type_name_field, 8).load_reference();
    require(heap.type_id(text) == core.type(bcl::CoreType::String), "wrong wrapper name type");
    const auto bytes = heap.heap().data(text);
    constexpr std::string_view expected = "System.Enum";
    require(heap.heap().string_length(text) == expected.size() && bytes.size >= 6 + 2 * expected.size(),
            "wrong wrapper name length");
    for (std::size_t i = 0; i < expected.size(); ++i) {
        require(bytes.data[4 + 2 * i] == expected[i] && bytes.data[5 + 2 * i] == 0, "wrong wrapper name");
    }
    try {
        (void)state.begin(owner, vm::StaticTrigger::Field);
    } catch (const Failure& failure) {
        if (failure.code != Error::ManagedException) throw;
        require(state.failure_root(owner) == outer, "repeated failure changed object");
        return;
    }
    throw std::runtime_error("failed initializer executed twice");
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream input(path, std::ios::binary);
    require(input.good(), "missing activation input");
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(input), {});
}

Bytes view(const std::vector<std::uint8_t>& file) {
    require(file.size() < UINT32_MAX, "oversized input");
    return {file.data(), static_cast<std::uint32_t>(file.size())};
}

// Real C# input through the normal verifier, slot code, and VM driver.
// Separate heaps ensure the first observation is genuinely cold in each order.
void execute(const loader::FrameworkInput& core, const char* runtime_path, const char* cases_path) {
    const loader::FrameworkInput facade(view(read_file(runtime_path)), "win-x64", loader::FrameworkRole::Runtime);
    const metadata::CliImage cases(view(read_file(cases_path)));
    const types::BindingScope scope({&cases, &facade.image(), &core.image()}, {&core, &facade});
    for (const auto* method : {"FieldFirst", "LiteralFirst"}) {
        types::InstantiationTable instances(scope);
        types::LayoutTable layouts(instances);
        vm::ManagedHeap heap(instances, layouts);
        vm::StaticState state;
        const auto token = cases.resolve_i32("Nova.Tests.EmptyCases", method, "i32(i32)");
        const auto plan = prepare::plan_managed(instances, instances.entry({0, token}));
        const auto program = runtime::compile_calls(plan, state);
        require(!heap.heap().live_bytes(), "method preparation allocated strings");
        runtime::ManagedServices services{instances, layouts, heap, true};
        for (std::int32_t arg : {432, 433}) {
            interp::Execution execution{100000};
            runtime::CallStatus status{};
            const auto result = runtime::invoke_calls(program, state, &arg, 1, execution, {}, &status, &services);
            require(result == arg && status.wrote_statics == (arg == 432) &&
                    status.collection_calls == 1 && status.stress_collections, "invalid empty string execution");
            std::printf("%s result %d static writes %d collect %llu stress %llu\n", method,
                        result, status.wrote_statics, static_cast<unsigned long long>(status.collection_calls),
                        static_cast<unsigned long long>(status.stress_collections));
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2 || argc == 4, "expected CoreLib and optionally Runtime and EmptyCases");
        const loader::FrameworkInput core(view(read_file(argv[1])),
                                          "win-x64", loader::FrameworkRole::CoreLib);
        const types::BindingScope scope({&core.image()}, {&core});
        types::InstantiationTable table(scope);
        const bcl::CoreBootstrap plan(table);
        wrapper(table, plan);
        exercise(table, plan, false, true);
        exercise(table, plan, false, false);
        exercise(table, plan, true, false);
        if (argc == 4) execute(core, argv[2], argv[3]);
        std::puts("CoreLib activation: initializer failure root, empty literal identity and collection OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token %08x\n", failure.reason, failure.token);
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "%s\n", failure.what());
    }
    return 1;
}
