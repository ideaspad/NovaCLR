#include <novaclr/api.h>

#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"
#include "vm/thread_identity.h"

#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>

namespace {

using namespace novaclr;
using U32 = std::uint32_t;
using I32 = std::int32_t;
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

template<typename Action>
void expect(Error code, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code != code) {
            throw;
        }
        return;
    }
    throw std::runtime_error("Unexpected static access");
}

template<typename Action>
void on_worker(Action action) {
    std::exception_ptr failure;
    std::thread worker([&] {
        try {
            action();
        } catch (...) {
            failure = std::current_exception();
        }
    });
    worker.join();
    if (failure) {
        std::rethrow_exception(failure);
    }
}

void verify_owner() {
    using vm::StaticTrigger;
    vm::StaticState state;
    state.prepare_type(1, 0, 1, false);
    state.prepare_field(1, 1, true);
    state.prepare_reference(2, 1, false, true);
    state.prepare_field(3, 1);
    state.prepare_reference(4, 1);
    expect(Error::InternalError, [&] { state.prepare_field(1, 1); });
    expect(Error::InternalError, [&] { state.prepare_reference(4, 1, false, true); });
    expect(Error::Unsupported, [&] { state.prepare_reference(5, 1, true, true); });
    require(state.begin(1, StaticTrigger::Field).method == 1, "Missing type initializer");
    state.store(1, 1, 7);
    state.store(1, 3, 9);
    require(!state.begin(1, StaticTrigger::Field).method && state.load(1, 1) == 7, "Recursive initializer");
    std::uint64_t retired = 0;
    auto check_foreign = [&] {
        const auto id = vm::current_thread_identity();
        require(id != retired, "Reused retired worker identity");
        retired = id;
        expect(Error::WrongState, [&] { (void)state.begin(1, StaticTrigger::Field); });
        expect(Error::WrongState, [&] { state.complete(1); });
        expect(Error::WrongState, [&] { state.store(1, 1, 5); });
        expect(Error::WrongState, [&] { (void)state.load(1, 1); });
        expect(Error::WrongState, [&] { state.store_reference(1, 2, {}); });
        expect(Error::WrongState, [&] { (void)state.load_reference(1, 2); });
        expect(Error::WrongState, [&] { state.visit_roots([](auto, auto) {}); });
        expect(Error::WrongState, [&] { state.abort({Error::InternalError, "foreign abort"}); });
    };
    on_worker(check_foreign);
    on_worker(check_foreign);
    state.complete(1);
    require(!state.begin(1, StaticTrigger::Field).method && state.load(1, 1) == 7 &&
            state.load(1, 3) == 9, "Owner state corrupted");
    vm::StaticState other;
    other.prepare_type(1, 0, 0, false);
    other.prepare_field(1, 1, true);
    require(!other.begin(1, StaticTrigger::Field).method && !other.load(1, 1), "Domain leaked state");
}

void verify_native(const types::BindingScope& scope) {
    using types::ManagedLayout;
    using types::StorageKind;
    for (auto width : {4u, 8u}) {
        const types::LayoutTarget target{width, 8};
        const auto layout = ManagedLayout::primitive(target, StorageKind::NativeInt);
        const auto mask = vm::StaticState::native_mask(layout);
        require(mask == (width == 4 ? UINT32_MAX : UINT64_MAX), "Static native width mismatch");
        for (auto invalid : {StorageKind::Reference, StorageKind::Int32, StorageKind::Int64}) {
            expect(Error::Unsupported, [&] {
                (void)vm::StaticState::native_mask(ManagedLayout::primitive(target, invalid));
            });
        }
    }

    types::InstantiationTable table(scope);
    const auto token = scope.image(0).resolve_i32("Nova.Tests.ThreadStorage", "Native", "i32(i32)");
    const auto plan = prepare::plan_managed(table, table.entry({0, token}));
    U32 readonly_id = 0;
    U32 local_id = 0;
    for (const auto& storage : plan.fields) {
        const auto& field = table.field(storage.id);
        if (table.type(field.owner).definition.image == 0 && table.type(field.value).element == 0x18) {
            if (field.flags & 0x20) readonly_id = storage.id;
            if (storage.thread_static) local_id = storage.id;
        }
    }
    require(readonly_id && local_id && readonly_id != local_id, "Missing native declarations");
    auto reject = [&](const prepare::CallPlan& invalid) {
        vm::StaticState unused;
        expect(Error::Unsupported, [&] { (void)runtime::compile_calls(invalid, unused); });
        require(!unused.retained_bytes(), "Invalid static plan partially registered");
    };

    auto invalid = plan;
    for (auto& storage : invalid.fields) {
        if (storage.id == local_id) storage.reference = true;
    }
    reject(invalid);
    invalid = plan;
    for (auto& method : invalid.methods) {
        if (method.id != plan.entry) continue;
        for (auto& site : method.checked.sites) {
            if (site.op != ir::ManagedOp::StoreStatic || site.binding.symbol != local_id) continue;
            site.binding.symbol = readonly_id;
            reject(invalid);
            site.binding.symbol = local_id;
            site.binding.value.type = table.primitive(0x19);
            reject(invalid);
            return;
        }
    }
    throw std::runtime_error("Missing native static store");
}

void verify_driver(const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    vm::StaticState state;
    runtime::CallStatus status{};
    auto invoke = [&](std::string_view name, I32 value) {
        const auto token = scope.image(0).resolve_i32("Nova.Tests.ThreadStorage", name, "i32(i32)");
        const auto plan = prepare::plan_managed(table, table.entry({0, token}));
        U32 tls = 0, shared = 0;
        for (const auto& field : plan.fields) {
            if (table.type(field.owner).definition.image == 0) {
                if (field.thread_static) {
                    ++tls;
                } else {
                    ++shared;
                }
            }
        }
        require(tls && shared, "Lost thread/ordinary field classification");
        // Deliberately drop and rebuild the call program between requests.
        const auto program = runtime::compile_calls(plan, state);
        interp::Execution execution{100000};
        const auto result = runtime::invoke_calls(program, state, &value, 1, execution, {}, &status, &services);
        require(!status.faulted, "Unexpected VM abort");
        std::printf("%d\n", result);
        return result;
    };
    require(invoke("Step", 2) == 121111 && status.started_initializer, "First generic static access");
    require(invoke("Step", 3) == 151211 && !status.started_initializer, "Repeated type initializer");
    require(invoke("Read", 0) == -1, "Non-null initial value");
    require(invoke("Save", 37) == 37 && status.collection_calls, "Collection during save");
    gc::ObjectRef saved{};
    state.visit_roots([&](auto address, auto generation) {
        require(!saved.address, "Duplicate or unexpected static root");
        saved = {address, generation};
    });
    require(saved.address && heap.heap().alive(saved), "Lost static reference");
    on_worker([&] {
        expect(Error::WrongState, [&] {
            state.visit_roots([](auto, auto) { throw std::runtime_error("Foreign root leak"); });
        });
    });
    require(invoke("Read", 0) == 37 && heap.heap().alive(saved), "Read lost thread root");
    require(invoke("Clear", 0) == -1 && !heap.heap().alive(saved), "Cleared root still alive");
    require(invoke("Order", 0) == 12441 && !status.started_initializer, "Module order or recursive read");
    require(invoke("Order", 0) == 12442 && !status.started_initializer, "Module or type initializer replay");
    require(invoke("Native", 37) == 22 && status.started_initializer && status.collection_calls,
            "Native static type initialization");
    require(invoke("Native", -19) == 3748 && !status.started_initializer && status.collection_calls,
            "Native static storage after recompile");
    require(invoke("Native", 3) == -1908 && !status.started_initializer && status.collection_calls,
            "Signed and unsigned native storage");
    const auto nested = scope.image(0).resolve_i32("Nova.Tests.ThreadStorage", "Nested", "i32(i32)");
    require(!scope.image(0).body(nested).init_locals, "Expected uninitialized stack scopes");
    require(invoke("Nested", 37) == 38 && status.cleanups == 2 && status.collection_calls,
            "Nested stack scope restoration");
    require(invoke("Nested", INT32_MAX) == -7 && status.cleanups == 2 && status.collection_calls,
            "Nested stack scope exceptional restoration");
    require(invoke("Wide", 37) == 4108 && status.collection_calls, "Wide static storage across GC");
    require(invoke("Wide", -19) == 1628 && status.collection_calls, "Wide static storage after recompile");
    require(invoke("Retry", 2) == 2422 && status.started_initializer, "Failure leaked across closed types");
    require(invoke("Retry", 4) == 2422 && !status.started_initializer, "Cached failure lost after GC");
    for (auto name : {"ThreadAddress", "NativeAddress"}) {
        const auto token = scope.image(0).resolve_i32("Nova.Tests.ThreadStorage", name, "i32(i32)");
        expect(Error::Unsupported, [&] { (void)prepare::plan_managed(table, table.entry({0, token})); });
    }
}

template<std::size_t N>
NCR_Bytes text(const char (&value)[N]) {
    return {reinterpret_cast<const std::uint8_t*>(value), static_cast<U32>(N - 1)};
}

void verify_host(const types::BindingScope& scope) {
    const NCR_Api* base = nullptr;
    require(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) == NCR_OK &&
            base && base->size >= sizeof(NCR_ApiR3), "Invalid API negotiation");
    const auto& r3 = *reinterpret_cast<const NCR_ApiR3*>(base);
    const auto& api = r3.base;
    NCR_Handle previous = 0;
    for (int round = 0; round < 2; ++round) {
        NCR_Handle ctx = 0, image = 0;
        require(base->create(&ctx) == NCR_OK && ctx && ctx != previous, "Create failed");
        previous = ctx;
        for (U32 i = 0; i < 3; ++i) {
            const auto file = scope.image(i).file();
            const auto load = i ? r3.load_framework : api.load;
            NCR_Handle handle = 0;
            require(load(ctx, {file.data, file.size}, &handle) == NCR_OK && handle, "Load failed");
            if (!i) {
                image = handle;
            }
        }
        require(api.seal(ctx) == NCR_OK, "Seal failed");
        auto resolve = [&](NCR_Bytes name) {
            NCR_Handle method = 0;
            require(api.resolve(ctx, image, text("Nova.Tests.ThreadStorage"), name, text("i32(i32)"),
                                &method) == NCR_OK && method, "Resolve failed");
            return method;
        };
        const auto step = resolve(text("Step"));
        const auto read = resolve(text("Read"));
        const auto save = resolve(text("Save"));
        const auto wide = resolve(text("Wide"));
        const auto order = resolve(text("Order"));
        auto invoke = [&](NCR_Handle method, I32 arg) {
            I32 result = sentinel;
            require(api.invoke_i32(ctx, method, &arg, 1, &result) == NCR_OK, "Invocation failed");
            return result;
        };
        require(invoke(step, 2) == 121111 && invoke(read, 0) == -1, "Context carried stale storage");
        require(invoke(save, 37) == 37, "Missing saved reference");
        require(invoke(order, 0) == 12441 && invoke(wide, 37) == 4108, "Fresh context storage");
        on_worker([&] {
            for (auto method : {step, save, read, wide, order}) {
                I32 arg = 11, result = sentinel;
                require(api.invoke_i32(ctx, method, &arg, 1, &result) == NCR_WRONG_STATE && result == sentinel,
                        "Foreign request entered");
                NCR_FailureInfo info{};
                U32 needed = 0;
                require(api.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK &&
                        info.status == NCR_WRONG_STATE && !info.steps && !info.effects, "Foreign request effects");
            }
        });
        require(invoke(step, 3) == 151211 && invoke(read, 0) == 37, "Foreign mutation");
        require(invoke(order, 0) == 12442 && invoke(wide, -19) == 1628, "Foreign wide static mutation");
        require(base->close(ctx) == NCR_OK, "Close failed");
    }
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
    verify_owner();
    verify_native(scope);
    verify_driver(scope);
    verify_host(scope);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 3, "Expected ThreadStorage.dll and framework directory");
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
