#include "loader/framework_input.h"
#include "il/decode.h"
#include "interp/slot_machine.h"
#include "prepare/dispatch_plan.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "types/dispatch_map.h"
#include "vm/delegate_object.h"
#include "vm/static_state.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::types;

void require(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

template<class Action>
void rejects(Error expected, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        throw;
    }
    throw std::runtime_error("expected delegate refusal");
}

std::vector<std::uint8_t> load(const char* path) {
    std::ifstream input(path, std::ios::binary);
    require(input.good(), "missing input");
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

Bytes view(const std::vector<std::uint8_t>& bytes) {
    require(bytes.size() <= UINT32_MAX, "oversized fixture");
    return {bytes.data(), static_cast<std::uint32_t>(bytes.size())};
}

void exercise(const BindingScope& scope) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    const auto& image = scope.image(0);
    const auto type = [&](std::string_view name) {
        return table.bind_type_in(table.module_type(0), scope.find_type(0, "DelegateTargets", name).token);
    };
    const auto method = [&](TypeId owner, std::string_view name) {
        for (std::uint32_t row = 1; row <= image.tables().rows(6); ++row) {
            const auto info = image.method(0x06000000 | row);
            if (info.owner == table.type(owner).definition.token && info.name == name) {
                return table.declared_method(owner, info.token);
            }
        }
        throw std::runtime_error("missing method");
    };
    const auto program = type("Program");
    const auto reader = type("IReader");
    const auto derived = type("Derived");
    const auto fun = type("Transform");
    const auto map = table.method(method(program, "Direct")).result;
    const auto builtin = table.method(method(program, "BuiltIn")).result;
    const auto slot = method(reader, "Read");
    const auto direct = method(program, "Twice");
    const auto shape = delegate_shape(table, fun);
    const auto closed = delegate_shape(table, map);
    require(shape.invoke == method(fun, "Invoke") && shape.constructor == method(fun, ".ctor") &&
            closed.owner != shape.owner && closed.invoke != shape.invoke, "wrong closed delegate shape");
    validate_delegate_layout(table, layouts, fun);
    validate_delegate_layout(table, layouts, map);
    validate_delegate_layout(table, layouts, builtin);
    validate_delegate_target(table, delegate_shape(table, builtin), direct, 0, false);
    validate_delegate_target(table, shape, slot, reader, true);
    validate_delegate_target(table, closed, direct, 0, false);
    rejects(Error::BadImage, [&] { delegate_shape(table, program); });
    rejects(Error::BadImage, [&] { validate_delegate_target(table, shape, slot, reader, false); });
    rejects(Error::BadImage, [&] { validate_delegate_target(table, shape, direct, 0, true); });
    rejects(Error::Unsupported, [&] { validate_delegate_target(table, shape, slot, type("Other"), true); });
    rejects(Error::Unsupported, [&] { validate_delegate_target(table, shape, direct, derived, false); });
    rejects(Error::BadImage, [&] {
        validate_delegate_target(table, shape, method(program, "WrongCount"), 0, false);
    });
    for (const auto name : {"Wrong", "WrongResult"}) {
        rejects(Error::Unsupported, [&] {
            validate_delegate_target(table, shape, method(program, name), 0, false);
        });
    }
    require(is_delegate_storage_owner(table, table.core_type("Delegate")) &&
            is_delegate_storage_owner(table, table.core_type("MulticastDelegate")) &&
            !is_delegate_storage_owner(table, type("Other")), "wrong storage identity");
    const auto selected = resolve_virtual(table, slot, derived);
    require(selected.method == method(derived, "Read") && selected.receiver == ReceiverAction::Object,
            "wrong virtual target");

    // Replay the binding of the actual IL load with an exact receiver, then
    // weaken the same site. No creation-time fact may constrain Invoke.
    const auto caller = method(program, "Bind");
    const auto code = il::decode(image.body(table.method(caller).definition.token).il);
    require(code.size() == 5 && code[1].code == il::Code::Dup && code[2].code == il::Code::Ldvirtftn &&
            table.bind_method(caller, code[2].operand) == slot, "missing virtual function load");
    prepare::DispatchClosure closure;
    prepare::DispatchPlan plan;
    ir::CheckedMethod allocations;
    for (const auto owner : {type("Base"), derived, type("Other")}) {
        ir::ManagedSite create{};
        create.op = ir::ManagedOp::NewObject;
        create.binding.owner = {ir::Kind::Ref, owner};
        allocations.sites.push_back(create);
    }
    closure.observe(table, method(program, "Virtual"), allocations, plan);
    ir::CheckedMethod body;
    body.sites.reserve(3);
    auto& site = body.sites.emplace_back();
    site.op = ir::ManagedOp::LoadVirtualFunction;
    site.il_offset = code[2].il_offset;
    site.binding.symbol = slot;
    site.binding.receiver_type = reader;
    site.input_facts = {{ir::FactKind::NonNull, 0, 0, derived}};
    auto& create = body.sites.emplace_back();
    create.op = ir::ManagedOp::NewDelegate;
    create.binding.owner = {ir::Kind::Ref, fun};
    create.binding.function = slot;
    auto& invoke = body.sites.emplace_back();
    invoke.op = ir::ManagedOp::InvokeDelegate;
    invoke.binding.owner = {ir::Kind::Ref, fun};
    const auto first = closure.observe(table, caller, body, plan);
    require(first.size() == 1 && first[0].inputs.empty() &&
            plan.select(caller, site.il_offset, slot, derived).method == selected.method,
            "wrong exact virtual method binding");
    const DelegateTargets before{{fun, {selected.method}}, {map, {direct}}};
    const DelegateTargets later{{fun, {selected.method, method(type("Base"), "Read")}}};
    require(plan.supports_delegates(before) && !plan.supports_delegates(later),
            "unseen target did not invalidate the cached plan");
    site.input_facts = {ir::Fact{}};
    const auto more = closure.observe(table, caller, body, plan);
    closure.finish();
    require(more.size() == 1 && more[0].inputs.empty() && more[0].receiver == type("Base") &&
            plan.targets().size() == 2 && plan.supports_delegates(later),
            "incorrect virtual function candidate set");
    rejects(Error::Unsupported, [&] { plan.select(caller, site.il_offset, slot, type("Other")); });
    prepare::DispatchClosure nulls;
    prepare::DispatchPlan none;
    site.input_facts = {{ir::FactKind::Null}};
    require(nulls.observe(table, caller, body, none).empty(), "null created a callable candidate");
    nulls.finish();

    const auto object = heap.allocate(fun);
    const auto receiver = heap.allocate(derived);
    rejects(Error::WrongState, [&] { vm::read_delegate(heap, object, fun); });
    rejects(Error::Unsupported, [&] { vm::initialize_delegate(heap, object, receiver, direct); });
    vm::initialize_delegate(heap, object, receiver, selected.method);
    require(heap.delegate_targets().at(fun).count(selected.method) == 1, "target not indexed");
    rejects(Error::WrongState, [&] { vm::initialize_delegate(heap, object, receiver, selected.method); });
    rejects(Error::Unsupported, [&] { vm::read_delegate(heap, object, map); });
    const auto roots = heap.heap().collect(&object, 1);
    const auto retained = vm::read_delegate(heap, object, fun);
    require(roots.objects_marked == 2 && heap.heap().alive(receiver) &&
            retained.target == selected.method && retained.receiver == receiver,
            "delegate did not retain the receiver");
    const auto second = heap.allocate(map);
    vm::initialize_delegate(heap, second, {}, direct);
    const auto next = heap.heap().collect(&second, 1);
    const auto unbound = vm::read_delegate(heap, second, map);
    require(next.objects_freed == 2 && !heap.heap().alive(receiver) &&
            unbound.target == direct && unbound.receiver == gc::ObjectRef{}, "static delegate retained state");
    require(heap.heap().collect(nullptr, 0).objects_freed == 1, "delegate remained rooted");
}

void execute(const BindingScope& scope, bool stress) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, stress};
    const auto run = [&](std::string_view name, std::int32_t expected, std::size_t targets) {
        const auto token = scope.image(0).resolve_i32("DelegateTargets.Program", name, "i32(i32)");
        const auto plan = prepare::plan_managed(table, table.entry({0, token}), {}, heap.delegate_targets());
        require(plan.dispatch.targets().size() == targets, "incorrect virtual load target count");
        const auto program = runtime::compile_calls(plan, statics);
        for (unsigned i = 0; i < 2; ++i) {
            interp::Execution ledger{10000};
            runtime::CallStatus status;
            const std::int32_t arg = 7;
            const auto value = runtime::invoke_calls(program, statics, &arg, 1, ledger, {}, &status, &services);
            require(value == expected && !status.faulted && status.interpreted_entries && !status.compiled_entries,
                    "wrong interpreted delegate result");
            require((!stress || status.stress_collections != 0) &&
                    status.handlers == (name == "Null" ? 1u : 0u), "incorrect collection or exception trace");
            std::printf("%.*s(7)=%d stress=%llu handlers=%llu\n", static_cast<int>(name.size()), name.data(),
                        value, status.stress_collections, status.handlers);
        }
    };
    run("Virtual", 1728, 2);
    run("Numeric", 14, 0);
    run("Library", 14, 0);
    run("Null", 7, 0);
}

void across_entries(const BindingScope& scope) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto build = [&](std::string_view name) {
        const auto token = scope.image(0).resolve_i32("DelegateTargets.Program", name, "i32(i32)");
        const auto plan = prepare::plan_managed(table, table.entry({0, token}), {}, heap.delegate_targets());
        if (name == "Save") {
            require(plan.dispatch.invoked_delegates().empty() && plan.dispatch.delegate_targets().size() == 1,
                    "constructing a delegate lost its identity or implied invocation");
            const auto& bound = plan.dispatch.delegate_targets().begin()->second;
            require(bound.size() == 1, "unexpected virtual delegate target");
            for (const auto& method : plan.methods) {
                require(!bound.count(method.id), "capture alone prepared the uninvoked target body");
            }
        }
        return runtime::compile_calls(plan, statics);
    };
    const std::int32_t input = 7;
    const auto stale = build("Recall");
    const auto save = build("Save");
    interp::Execution store{10000};
    require(runtime::invoke_calls(save, statics, &input, 1, store, {}, nullptr, &services) == 7,
            "failed to save delegate");
    interp::Execution blocked{10000};
    rejects(Error::Unsupported, [&] {
        runtime::invoke_calls(stale, statics, &input, 1, blocked, {}, nullptr, &services);
    });
    require(!blocked.executed, "stale plan ran managed code");
    const auto updated = build("Recall");
    interp::Execution load{10000};
    require(runtime::invoke_calls(updated, statics, &input, 1, load, {}, nullptr, &services) == 115,
            "updated plan lost target or stale invocation changed the static field");
}

void malformed(const metadata::CliImage& user, const loader::FrameworkInput& core) {
    const BindingScope scope({&user, &core.image()}, {&core});
    InstantiationTable table(scope);
    const auto token = scope.find_type(0, "DelegateTargets", "Transform").token;
    const auto shape = delegate_shape(table, table.bind_type_in(table.module_type(0), token));
    const auto ctor = user.method(table.method(shape.constructor).definition.token);
    const auto invoke = table.method(shape.invoke).definition.token;
    const auto file = user.file();
    const auto change = [&](std::size_t offset, std::uint8_t mask) {
        std::vector<std::uint8_t> bytes(file.data, file.data + file.size);
        bytes.at(offset) ^= mask;
        const metadata::CliImage modified(view(bytes));
        const BindingScope altered({&modified, &core.image()}, {&core});
        InstantiationTable local(altered);
        const auto owner = local.bind_type_in(local.module_type(0), token);
        require(is_delegate_type(local, owner), "modified delegate lost trusted base identity");
        rejects(Error::BadImage, [&] { delegate_shape(local, owner); });
    };
    change(user.tables().file_offset(token, 0) + 1, 1);  // Remove sealed.
    change(user.tables().file_offset(invoke, 2), 0x40); // Remove virtual.
    const auto last = ctor.signature.data + ctor.signature.size - 1;
    require(*last == 0x18, "expected a native-int constructor parameter");
    change(static_cast<std::size_t>(last - file.data), 1); // Change to native unsigned.
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 3, "expected DelegateTargets.dll and System.Private.CoreLib.dll");
        const metadata::CliImage user(view(load(argv[1])));
        const loader::FrameworkInput core(view(load(argv[2])), "win-x64", loader::FrameworkRole::CoreLib);
        const BindingScope scope({&user, &core.image()}, {&core});
        exercise(scope);
        malformed(user, core);
        execute(scope, false);
        execute(scope, true);
        across_entries(scope);
        std::puts("Delegate closure and GC OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "delegate error image %u %08x IL_%04x: %s\n", failure.image_index,
                     failure.token, failure.il_offset, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
