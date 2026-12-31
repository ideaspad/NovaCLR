#include "prepare/runtime_type.h"
#include "bcl/net10/core_bootstrap.h"
#include "runtime/call_driver.h"
#include "bcl/net10/service_catalog.h"
#include "interp/slot_machine.h"
#include "prepare/managed_plan.h"
#include "vm/assembly_borrow.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"
#include "types/assignability.h"
#include "loader/framework_input.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::types;
using Blob = std::vector<std::uint8_t>;

void require(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

Blob read(const char* path) {
    std::ifstream input(path, std::ios::binary);
    require(input.good(), "Missing input file");
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

Bytes view(const Blob& blob) {
    require(blob.size() <= UINT32_MAX, "Input size");
    return {blob.data(), static_cast<std::uint32_t>(blob.size())};
}

MethodId entry(InstantiationTable& table, std::string_view name) {
    const auto& image = table.scope().image(0);
    return table.entry({0, image.resolve_i32("Reflect.Cases", name, "i32(i32)")});
}

template<class F>
Failure rejected(F fn, Error expected) {
    try {
        fn();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return failure;
        }
        throw;
    }
    throw std::runtime_error("Expected rejection");
}

struct Trace {
    std::vector<MethodId> methods;

    MethodId get_type = 0;
    std::uint32_t offsets = 0;

    static void visit(void* user, MethodId id, std::uint32_t, std::uint32_t offset) noexcept {
        auto& trace = *static_cast<Trace*>(user);
        if (id == trace.get_type && offset < 32) {
            trace.offsets |= 1u << offset;
        }
        for (auto& pending : static_cast<Trace*>(user)->methods) {
            if (pending == id) {
                pending = 0;
            }
        }
    }

    void expect(const InstantiationTable& table, const prepare::CallPlan& plan,
                std::string_view owner, std::string_view name) {
        const auto& scope = table.scope();
        const auto def = scope.find_type(*scope.core_library(), "System", owner);
        for (const auto& planned : plan.methods) {
            const auto& method = table.method(planned.id);
            if (table.type(method.owner).definition == def &&
                scope.image(def.image).method(method.definition.token).name == name) {
                methods.push_back(planned.id);
                return;
            }
        }
        throw std::runtime_error("Expected original CoreLib body missing");
    }
};

void exercise(const BindingScope& scope) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    for (std::string_view name : {"Same", "Distinct", "Array", "Null", "Typed", "Mismatch",
                                  "Identity", "ColdType", "AfterGc", "Echo", "VoidType",
                                  "AssemblyOf", "AssemblyOfArray", "DifferentAssembly"}) {
        const auto plan = prepare::plan_managed(table, entry(table, name));
        require((name == "Null") == plan.type_tokens.empty(), "Unexpected materialized token sites");
        const auto program = runtime::compile_calls(plan, statics);
        for (const std::int32_t input : {37, 41}) {
            Trace trace;
            trace.expect(table, plan, "Type", "GetTypeFromHandle");
            if (name == "Typed" || name == "Mismatch" || name == "Echo") {
                trace.expect(table, plan, "RuntimeType", "get_TypeHandle");
                trace.expect(table, plan, "RuntimeTypeHandle", ".ctor");
            }
            if (name == "Typed" || name == "Mismatch") {
                trace.expect(table, plan, "RuntimeTypeHandle", "Equals");
            }
            if (name == "AssemblyOf" || name == "AssemblyOfArray" || name == "DifferentAssembly") {
                trace.expect(table, plan, "RuntimeType", "get_Assembly");
                trace.expect(table, plan, "RuntimeTypeHandle", "GetAssembly");
            }
            if (name == "Identity") {
                trace.expect(table, plan, "Type", "op_Equality");
            }
            interp::Execution execution{10000};
            execution.user = &trace;
            execution.method_trace = Trace::visit;
            runtime::CallStatus status;
            const auto result = runtime::invoke_calls(program, statics, &input, 1, execution, {}, &status, &services);
            require(result == input && !status.faulted && status.stress_collections, "Wrong result under collection");
            if (name == "AfterGc") {
                require(status.collection_calls != 0, "Collection did not run");
            }
            for (auto id : trace.methods) {
                require(!id, "Original CoreLib IL not executed");
            }
        }
    }
    std::puts("RuntimeTypeHandle identity, original CoreLib bodies and stress collection OK");
}

void identity_layout(const BindingScope& scope) {
    InstantiationTable table(scope), other(scope);
    LayoutTable layouts(table), foreign(other);
    const auto identity = bcl::CoreBootstrap::runtime_identity(table);
    const ir::ValueType result{ir::Kind::Value, identity.handle};
    require(prepare::prepare_type_handle(table, layouts, result) == identity.handle,
            "Valid handle was refused");
    const auto& layout = layouts.storage(identity.handle);
    require(layout.reference_offsets() == std::vector<std::uint32_t>{0} &&
            layouts.field_offset(identity.referent) == 0 && layout.size_bytes() == 8,
            "Wrong handle root map");
    rejected([&] { prepare::prepare_type_handle(table, foreign, result); }, Error::Unsupported);
    rejected([&] {
        LayoutTable narrow(table, {4, 4});
        prepare::prepare_type_handle(table, narrow, result);
    }, Error::Unsupported);
    rejected([&] {
        prepare::prepare_type_handle(table, layouts, {ir::Kind::Value, table.core_type("RuntimeFieldHandle")});
    }, Error::Unsupported);
    for (const auto field : {identity.keepalive, identity.cache, identity.native_type, identity.native_assembly}) {
        rejected([&] { prepare::verify_runtime_field(table, field); }, Error::Unsupported);
    }
}

void extra_consumer(const prepare::CallPlan& plan, const prepare::PlannedMethod& method) {
    const auto check = [&](auto corrupt) {
        auto changed = plan;
        vm::StaticState clean;
        for (auto& projected : changed.methods) {
            if (projected.id == method.id) corrupt(projected.checked);
        }
        const auto failure = rejected([&] { runtime::compile_calls(changed, clean); }, Error::Unsupported);
        require(failure.token == method.definition.token && failure.image_index == method.definition.image &&
                !failure.steps, "Lost origin of invalid type consumer");
    };
    check([](ir::CheckedMethod& body) {
        // Both grant sites are unchanged. A third, untracked consumer reads
        // the producer result before the authorized conversion.
        body.instructions.insert(body.instructions.begin() + 2, {ir::Op::Move, 2, 1, 0, 5});
        ++body.blocks.front().count;
    });
    check([](ir::CheckedMethod& body) {
        // A known KeepAlive symbol is insufficient if it keeps the wrong object.
        body.sites[4].source = 1;
        body.instructions[4].x = 1;
    });
    check([](ir::CheckedMethod& body) {
        body.sites[4].roots.erase(body.sites[4].roots.begin());
    });
    check([](ir::CheckedMethod& body) {
        body.sites[1].binding.service = body.sites[2].binding.service = 0;
    });
    check([](ir::CheckedMethod& body) {
        body.instructions[2].y = body.instructions[1].y;
    });
}

void object_queries(const BindingScope& scope) {
    using bcl::net10::Service;
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    for (std::string_view name : {"Derived", "Boxed", "Text", "Vector", "Closed", "Owner", "Shadow", "Absent"}) {
        auto plan = prepare::plan_managed(table, entry(table, name));
        const auto program = runtime::compile_calls(plan, statics);
        for (const std::int32_t input : {-31, 47}) {
            Trace trace;
            if (name != "Shadow" && name != "Absent") {
                trace.expect(table, plan, "Object", "GetType");
                trace.get_type = trace.methods.back();
                trace.expect(table, plan, "GC", "KeepAlive");
            }
            interp::Execution execution{10000};
            execution.user = &trace;
            execution.method_trace = Trace::visit;
            runtime::CallStatus status;
            const auto result = runtime::invoke_calls(program, statics, &input, 1, execution, {}, &status, &services);
            require(result == input && !status.faulted && status.stress_collections, "GetType stress result");
            if (name == "Closed") {
                require(status.collection_calls, "Missing interleaved collection");
            }
            if (name == "Absent") {
                require(status.handlers == 1, "Null receiver failed to throw");
            }
            for (auto id : trace.methods) {
                require(!id, "GetType or KeepAlive IL missing");
            }
            if (trace.get_type) {
                constexpr auto calls = (1u << 1) | (1u << 6) | (1u << 12);
                require((trace.offsets & calls) == calls, "GetType call sites not reached");
            }
        }
        unsigned operations = 0;
        for (auto& method : plan.methods) {
            for (auto& site : method.checked.sites) {
                const auto service = static_cast<Service>(site.binding.service);
                if (service == Service::TypeReceiver || service == Service::ResolveRuntimeType) {
                    require(method.definition == Definition{1, 0x060006eb}, "Untrusted GetType service");
                    if (service == Service::TypeReceiver) extra_consumer(plan, method);
                    ++operations;
                    const auto original = site.binding.service;
                    site.binding.service = static_cast<std::uint32_t>(service == Service::TypeReceiver
                        ? Service::ResolveRuntimeType : Service::TypeReceiver);
                    rejected([&] { runtime::compile_calls(plan, statics); }, Error::Unsupported);
                    site.binding.service = original;
                    const auto roots = site.roots;
                    site.roots.clear();
                    rejected([&] { runtime::compile_calls(plan, statics); }, Error::Unsupported);
                    site.roots = roots;
                }
            }
        }
        require(operations == (name == "Shadow" ? 0u : 2u), "Invalid type service grants");
    }
    std::puts("GetType original IL, closed identity, GC, null and same-name rejection OK");
}

void object_pressure(const BindingScope& scope) {
    for (auto capacity : {2u, 3u}) {
        InstantiationTable table(scope);
        LayoutTable layouts(table);
        vm::StaticState statics;
        vm::ManagedHeap heap(table, layouts, 4096, capacity);
        runtime::ManagedServices services{table, layouts, heap};
        const auto plan = prepare::plan_managed(table, entry(table, "Fresh"));
        const auto program = runtime::compile_calls(plan, statics);
        require(plan.type_tokens.size() == 1, "Missing type token");
        const auto represented = plan.type_tokens.begin()->second.represented;
        const std::int32_t input = 29;
        interp::Execution execution{10000};
        runtime::CallStatus status;
        const auto run = [&] {
            return runtime::invoke_calls(program, statics, &input, 1, execution, {}, &status, &services);
        };
        if (capacity == 3) {
            heap.allocate(table.core_type("Object")); // Garbage before receiver + assembly + mirror.
            require(run() == input && heap.has_runtime_type(represented), "Pressure retry failed");
            require(!status.faulted && status.pressure_collections == 1 && status.pressure_freed == 1,
                    "Receiver or assembly not preserved during pressure collection");
        } else {
            const auto f = rejected(run, Error::LimitExceeded);
            require(f.token == 0x060006eb && f.il_offset == 6 && status.pressure_collections == 1 &&
                    status.faulted && !heap.has_runtime_type(represented), "Failed mirror published");
        }
    }
    std::puts("GetType allocation retry and exhausted budget OK");
}

void negative(const BindingScope& scope) {
    InstantiationTable table(scope);
    vm::StaticState statics;
    auto plan = prepare::plan_managed(table, entry(table, "Same"));
    const auto before = statics.retained_bytes();
    auto& site = plan.type_tokens.begin()->second;
    const auto expected = site.represented;
    site.represented = table.primitive(8);
    rejected([&] { runtime::compile_calls(plan, statics); }, Error::Unsupported);
    site.represented = expected;
    plan.type_tokens.clear();
    rejected([&] { runtime::compile_calls(plan, statics); }, Error::Unsupported);
    require(statics.retained_bytes() == before, "Tampered token published state");

    for (const auto name : {"NativeEscape", "Query", "Factory", "Probe", "ProbeStatic",
                            "ProbeUnknown", "ProbeDynamic"}) {
        const auto id = entry(table, name);
        const auto f = rejected([&] { prepare::plan_managed(table, id); }, Error::Unsupported);
        require(f.token && !f.steps, "Missing rejection origin or managed effects");
        std::printf("%s %u:%08x IL_%08x %s\n", name, f.image_index, f.token, f.il_offset, f.reason);
    }
}

void assembly_roots(const BindingScope& scope, const BindingScope& other) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    vm::ManagedHeap foreign(table, layouts);
    vm::CallStack stack(2, 8);
    vm::ManagedValues values(stack, heap.heap());
    const auto push = [&] {
        stack.enter({1, 0x06000001, 4, 0}, nullptr, 0);
        values.push();
    };
    push();
    const auto first = heap.runtime_assembly(0);
    const auto second = heap.runtime_assembly(1);
    require(first != second && heap.runtime_assembly(0) == first, "Assembly identity mismatch");
    values.set_reference(0, first);
    vm::AssemblyBorrow borrow(heap, values, 0);
    vm::CallStack second_stack(1, 4);
    vm::ManagedValues other_values(second_stack, heap.heap());
    require(borrow.belongs_to(values) && !borrow.belongs_to(other_values), "Wrong assembly invocation");
    require(borrow.belongs_to(heap) && !borrow.belongs_to(foreign) && borrow.image(scope) == 0,
            "Wrong QCallAssembly scope");
    rejected([&] { vm::AssemblyBorrow invalid(foreign, values, 0); }, Error::StaleHandle);
    rejected([&] { borrow.image(other); }, Error::StaleHandle);
    const auto gc = heap.collect(statics, values);
    require(gc.roots == 3 && gc.objects_marked == 2 && borrow.image(scope) == 0,
            "Assembly roots lost during collection");
    values.set_reference(0, second);
    rejected([&] { borrow.image(scope); }, Error::StaleHandle);
    values.set_reference(0, first);
    const auto runtime = heap.runtime_assembly_type();
    const auto fields = table.instance_fields(runtime);
    const auto field = fields.back();
    require(table.field(field).definition.token == 0x040017c1, "Missing m_assembly");
    const auto offset = layouts.field_offset(field);
    const auto word = vm::ManagedAccess::payload(heap.heap(), first).slice(offset, 8);
    word.store_bits(2);
    rejected([&] { borrow.image(scope); }, Error::StaleHandle);
    word.store_bits(1);
    const auto impostor = heap.allocate(runtime);
    vm::ManagedAccess::payload(heap.heap(), impostor).slice(offset, 8).store_bits(1);
    values.set_reference(1, impostor);
    rejected([&] { vm::AssemblyBorrow invalid(heap, values, 1); }, Error::StaleHandle);
    values.discard();
    stack.discard();
    push();
    values.set_reference(0, first);
    rejected([&] { borrow.image(scope); }, Error::StaleHandle);
    values.discard();
    stack.discard();
    std::puts("Assembly local, scoped identity, stale frame and replaced ordinal checks OK");
}

void limits(const BindingScope& scope) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts, 4096, 2);
    const auto first = table.primitive(8);
    const auto second = table.primitive(9);
    const auto object = heap.runtime_type(first);
    require(heap.type_id(object) == table.core_type("RuntimeType"), "Incorrect mirror type");
    rejected([&] { heap.runtime_type(second); }, Error::LimitExceeded);
    require(!heap.has_runtime_type(second) && heap.runtime_type(first) == object,
            "Allocation failure retained an invalid type object");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 4, "Expected CoreLib, Runtime and user assembly");
        const loader::FrameworkInput core(view(read(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput runtime(view(read(argv[2])), "win-x64", loader::FrameworkRole::Runtime);
        const auto bytes = read(argv[3]);
        const metadata::CliImage cases(view(bytes));
        const BindingScope scope({&cases, &core.image(), &runtime.image()}, {&core, &runtime});
        identity_layout(scope);
        object_queries(scope);
        object_pressure(scope);
        exercise(scope);
        negative(scope);
        limits(scope);
        const BindingScope other({&cases, &core.image(), &runtime.image()}, {&core, &runtime});
        assembly_roots(scope, other);
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s, token %08x, offset %08x\n", failure.reason, failure.token, failure.file_offset);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    return 1;
}
