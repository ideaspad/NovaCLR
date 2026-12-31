#include "prepare/managed_plan.h"

#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "runtime/call_driver.h"
#include "runtime/catalog.h"
#include "types/layout_table.h"
#include "vm/delegate_object.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <novaclr/api.h>

#include <algorithm>
#include <array>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::types;

void require(bool ok, const char* reason) {
    if (!ok) {
        throw std::runtime_error(reason);
    }
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    require(file.good(), "missing dispatch test input");
    return {std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}

Bytes view(const std::vector<std::uint8_t>& bytes) {
    require(bytes.size() <= UINT32_MAX, "dispatch image too large");
    return {bytes.data(), static_cast<std::uint32_t>(bytes.size())};
}

void runtime_types(const BindingScope& scope) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto actual = table.core_type("RuntimeType");
    struct Trace {
        // GetType, Type.op_Equality, Type.Equals(Type), RuntimeType's
        // underlying type getter and the original GC.KeepAlive call.
        std::array<MethodId, 5> methods{};
        std::array<unsigned, 5> calls{};
    };
    constexpr std::array<std::uint32_t, 5> tokens{
        0x060006eb, 0x06000b35, 0x06000b34, 0x060008c1, 0x060005e0};
    for (std::string_view name : {"Compare", "Missing", "EqualsExplicitly", "Hidden"}) {
        const bool missing = name == "Missing";
        const bool hidden = name == "Hidden";
        const bool direct = name == "EqualsExplicitly";
        const auto token = scope.image(0).resolve_i32("DispatchCases.RuntimeSources", name, "i32(i32)");
        const auto plan = prepare::plan_managed(table, table.entry({0, token}));
        Trace trace;
        for (const auto& method : plan.methods) {
            if (method.definition.image != scope.core_library()) continue;
            for (std::size_t i = 0; i < tokens.size(); ++i) {
                if (method.definition.token == tokens[i]) trace.methods[i] = method.id;
            }
        }
        require(trace.methods[1] && bool(trace.methods[0]) == !hidden &&
                bool(trace.methods[2]) == direct && bool(trace.methods[3]) == direct,
                "wrong live branch of Type equality");
        require(plan.dispatch.targets().size() == (direct ? 3u : 0u), "wrong runtime type candidate count");
        for (const auto& edge : plan.dispatch.targets()) {
            require(std::get<3>(edge.first) == actual, "represented type used as receiver");
        }
        const auto program = runtime::compile_calls(plan, statics);
        for (const auto value : {7, -2}) {
            interp::Execution ledger{10000};
            trace.calls = {};
            ledger.user = &trace;
            ledger.method_trace = [](void* user, MethodId id, std::uint32_t pc, std::uint32_t) noexcept {
                if (pc) return;
                auto& item = *static_cast<Trace*>(user);
                for (std::size_t i = 0; i < item.methods.size(); ++i) {
                    if (item.methods[i] == id) ++item.calls[i];
                }
            };
            runtime::CallStatus report;
            const auto result = runtime::invoke_calls(program, statics, &value, 1, ledger, {}, &report, &services);
            const auto expected = missing ? value + 10 : hidden ? value : (direct ? 30 : 10) + (value > 0 ? 1 : 2);
            const auto gets = hidden ? 0u : missing ? 1u : 2u;
            require(result == expected && !report.faulted && report.stress_collections &&
                    report.handlers == unsigned(missing) &&
                    trace.calls == std::array<unsigned, 5>{gets, missing ? 0u : 1u,
                        direct ? 1u : 0u, direct ? 2u : 0u, gets}, "incorrect type comparison effects");
        }
    }
}

void captures(const BindingScope& scope) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto build = [&](const char* name) {
        const auto token = scope.image(0).resolve_i32("DispatchCases.Capture", name, "i32(i32)");
        return prepare::plan_managed(table, table.entry({0, token}), {}, heap.delegate_targets());
    };
    const auto invoke = [&](const runtime::CallProgram& program, std::int32_t arg, int expected) {
        interp::Execution ledger{10000};
        runtime::CallStatus report;
        const auto result = runtime::invoke_calls(program, statics, &arg, 1, ledger, {}, &report, &services);
        require(result == expected && report.stress_collections && !report.faulted,
                "wrong generic delegate result");
    };
    // A program compiled before a second set of closed methods was bound
    // must not be reused with stale assumptions about an Invoke site.
    const auto first = runtime::compile_calls(build("Early"), statics);
    invoke(first, 7, 17);
    invoke(first, -2, 18);
    const auto late = runtime::compile_calls(build("Late"), statics);
    invoke(late, 7, 17);
    invoke(late, -2, 18);
    require(!first.dispatch().supports_delegates(heap.delegate_targets()),
            "stale delegate receiver set accepted");
    const auto rebuilt = runtime::compile_calls(build("Early"), statics);
    invoke(rebuilt, -2, 18);
    // Via is verified after the capture. Its Invoke triggers validation,
    // but the expanding MethodSpec belongs to the earlier ldvirtftn.
    const auto late_token = scope.image(0).resolve_i32("DispatchCases.Repeater", "Delayed", "i32(i32)");
    try {
        prepare::plan_managed(table, table.entry({0, late_token}), {}, heap.delegate_targets());
        throw std::runtime_error("unbounded delayed virtual substitution accepted");
    } catch (const Failure& failure) {
        require(failure.code == Error::Unsupported && failure.image_index == 0 &&
                failure.il_offset == 8 && scope.image(0).method(failure.token).name == "Current" &&
                std::string_view(failure.reason) == "Expanding recursion requires a guarded call",
                "late virtual expansion blamed the consumer instead of the capture site");
    }
    // Only the address is captured, so its recursively expanding body
    // must not be entered or demanded until an Invoke consumes the set.
    const auto saved = build("SaveOnly");
    require(saved.dispatch.invoked_delegates().empty(), "capture treated as invocation");
    invoke(runtime::compile_calls(saved, statics), 7, 7);
    try {
        build("Growing");
        throw std::runtime_error("unbounded virtual delegate substitution accepted");
    } catch (const Failure& failure) {
        require(failure.code == Error::Unsupported && failure.image_index == 0 &&
                failure.token == 0x06000064 && failure.il_offset == 8 &&
                std::string_view(failure.reason) == "Expanding recursion requires a guarded call",
                "generic capture expansion not attributed to the original site");
    }
}

void broadcast(const BindingScope& scope) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto& image = scope.image(0);
    const auto entry = [&](const char* name) {
        return table.entry({0, image.resolve_i32("DispatchCases.Broadcast", name, "i32(i32)")});
    };
    const auto owner = table.method(entry("Save")).owner;
    const auto field = [&](const char* name) {
        for (const auto id : table.static_fields(owner)) {
            const auto token = table.field(id).definition.token;
            if (image.tables().string(image.tables().column(token, 1)) == name) return id;
        }
        throw std::runtime_error("missing multicast static");
    };
    const auto saved = prepare::plan_managed(table, entry("Save"));
    require(saved.dispatch.targets().size() == 2, "missing closed virtual captures");
    const auto program = runtime::compile_calls(saved, state);
    interp::Execution ledger{10000};
    runtime::CallStatus report;
    const std::int32_t initial = 7;
    require(runtime::invoke_calls(program, state, &initial, 1, ledger, {}, &report, &services) == 7,
            "failed to capture virtual receivers");
    const auto run = runtime::compile_calls(
        prepare::plan_managed(table, entry("Run"), {}, heap.delegate_targets()), state);
    const auto first = state.load_reference(owner, field("First"));
    const auto middle = state.load_reference(owner, field("Middle"));
    // VM-only list creation. The captures and all invocations are genuine
    // managed calls. This is not evidence that Delegate.Combine succeeded.
    const auto list = heap.allocate(table.szarray(table.primitive(0x1c)), 3);
    const auto step = table.field(field("Current")).value;
    const auto combined = heap.allocate(step);
    const auto stride = heap.heap().layout(list).target().pointer_bytes;
    heap.heap().write_reference(list, stride, first);
    heap.heap().write_reference(list, 2 * stride, middle);
    heap.heap().write_reference(list, 3 * stride, first);
    vm::initialize_multicast(heap, combined, list, 3);
    state.store_reference(owner, field("Current"), combined);
    for (const auto value : {2, -1, 3}) {
        interp::Execution execution{10000};
        runtime::CallStatus status;
        const auto result = runtime::invoke_calls(run, state, &value, 1, execution, {}, &status, &services);
        require(result == (value == 2 ? 121004 : value < 0 ? 11993 : 121009) &&
                status.stress_collections && !status.faulted && status.handlers == unsigned(value < 0) &&
                status.collection_calls == (value < 0 ? 3u : 4u), "multicast order, effects or roots lost");
    }
}

void normal_exits(const BindingScope& scope) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto build = [&](const char* name) {
        const auto token = scope.image(0).resolve_i32("DispatchCases.Exits", name, "i32(i32)");
        return prepare::plan_managed(table, table.entry({0, token}));
    };
    const auto type = [&](const char* name) {
        return table.bind_type_in(table.module_type(0), scope.find_type(0, "DispatchCases", name).token);
    };
    const auto invoke = [&](const runtime::CallProgram& program, std::int32_t value, int expected, bool caught) {
        interp::Execution ledger{10000};
        runtime::CallStatus report;
        const auto result = runtime::invoke_calls(program, state, &value, 1, ledger, {}, &report, &services);
        require(result == expected && report.handlers == unsigned(caught) && !report.faulted &&
                report.stress_collections, "wrong normal or exceptional factory result");
    };
    const auto empty = build("Empty");
    require(empty.dispatch.empty(), "null receiver fabricated a virtual target");
    invoke(runtime::compile_calls(empty, state), 7, 8, true);
    const auto either = build("Either");
    require(either.dispatch.targets().size() == 1, "lost a non-null alternative");
    const auto branch = runtime::compile_calls(either, state);
    invoke(branch, -2, 1, false);
    invoke(branch, 7, 17, true);
    const auto apply = build("Apply");
    require(apply.dispatch.targets().size() == 1, "expected the sealed constrained receiver");
    const auto& edge = *apply.dispatch.targets().begin();
    require(edge.second.receiver == ReceiverAction::Dereference &&
            std::get<3>(edge.first) == type("Book") && table.method(edge.second.method).owner == type("Book"),
            "receiver address mistaken for an object");
    const auto call = runtime::compile_calls(apply, state);
    const auto save = runtime::compile_calls(build("Save"), state);
    const auto miss = build("TextMiss");
    require(miss.dispatch.empty(), "string acquired an unrelated interface");
    invoke(runtime::compile_calls(miss, state), 4, 7, false);
    const auto typed = build("TypedMiss");
    require(typed.dispatch.empty(), "failed isinst acquired a target");
    const auto null_call = runtime::compile_calls(typed, state);
    invoke(null_call, 4, 10, true);
    const auto fork = build("Both");
    require(fork.dispatch.targets().size() == 2, "reference join lost an implementation");
    const auto both = runtime::compile_calls(fork, state);
    invoke(both, 7, 17, true);
    invoke(both, -2, 1, false);
    const auto held = build("Retained");
    require(held.dispatch.targets().size() == 1 &&
            std::get<3>(held.dispatch.targets().begin()->first) == type("Book"),
            "lazy initialization retained an unrelated candidate");
    const auto retained = runtime::compile_calls(held, state);
    invoke(retained, 4, 8, false);
    invoke(null_call, 1, 7, true);
    invoke(retained, 3, 11, false);
    invoke(both, 5, 16, false);
    invoke(save, -1, -1, false);
    invoke(retained, 7, 14, false);
    invoke(save, -1, -1, false);
    invoke(call, 1, 1001, true);
    invoke(save, 11, 11, false);
    invoke(call, 3, 16, false);
    invoke(call, 4, 23, false);
    invoke(save, -1, -1, false);
    invoke(call, 7, 1004, true);
    invoke(save, 20, 20, false);
    invoke(call, 1, 26, false);
    const auto selected = build("Select");
    require(selected.dispatch.targets().size() == 1, "unrelated allocation added to early-return factory");
    const auto& match = *selected.dispatch.targets().begin();
    require(std::get<3>(match.first) == type("Last") && table.method(match.second.method).owner == type("Derived"),
            "factory result selected a hidden slot");
    const auto program = runtime::compile_calls(selected, state);
    for (int i = 1; i <= 5; ++i) {
        const auto caught = i == 3 || i == 4;
        invoke(program, i, i + (caught ? 100 : 3), caught);
    }
    const auto mixed = build("Alternate");
    require(mixed.dispatch.targets().size() == 2, "different return types conflated");
    const auto alternate = runtime::compile_calls(mixed, state);
    invoke(alternate, 0, 1, false);
    invoke(alternate, -1, -101, true);
    invoke(alternate, 2, 5, false);
    const auto swapped = build("Swap");
    require(swapped.dispatch.targets().size() == 2, "lost mutable reference targets");
    const auto& [caller, offset, declaration, receiver] = swapped.dispatch.targets().begin()->first;
    require(receiver && table.method(declaration).owner == type("ILeft"), "lost original interface slot");
    const auto payload = swapped.dispatch.select(caller, offset, declaration, type("Counter"));
    const auto reference = swapped.dispatch.select(caller, offset, declaration, type("Last"));
    require(payload.receiver == ReceiverAction::Unbox && table.method(payload.method).owner == type("Counter") &&
            reference.receiver == ReceiverAction::Dereference && table.method(reference.method).owner == type("Derived"),
            "receiver action reused across a mutable constrained reference");
    const auto swap = runtime::compile_calls(swapped, state);
    invoke(swap, 7, 1007, false);
    invoke(swap, -2, -199, false);
    invoke(swap, 7, 1007, false);
}

void exercise(const BindingScope& scope) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto& image = scope.image(0);
    const auto type = [&](std::string_view name) {
        return table.bind_type_in(table.module_type(0), scope.find_type(0, "DispatchCases", name).token);
    };
    const auto prepare_entry = [&](std::string_view name) {
        const auto entry = table.entry({0, image.resolve_i32("DispatchCases.Entry", name, "i32(i32)")});
        return prepare::plan_managed(table, entry);
    };
    const auto execute = [&](const prepare::CallPlan& plan, std::int32_t argument, std::int32_t expected,
                             bool null_receiver = false) {
        const auto program = runtime::compile_calls(plan, statics);
        std::vector<MethodId> pending;
        for (const auto& entry : plan.dispatch.targets()) {
            pending.push_back(entry.second.method);
        }
        interp::Execution ledger{10000};
        ledger.user = &pending;
        ledger.method_trace = [](void* user, MethodId method, std::uint32_t, std::uint32_t) noexcept {
            for (auto& target : *static_cast<std::vector<MethodId>*>(user)) {
                if (method == target) {
                    target = 0;
                }
            }
        };
        runtime::CallStatus report;
        const auto result = runtime::invoke_calls(program, statics, &argument, 1, ledger, {}, &report, &services);
        require(result == expected && report.stress_collections && !report.faulted,
                "unexpected virtual execution or missing collection");
        require(null_receiver == pending.empty() && report.handlers == (null_receiver ? 1u : 0u),
                "incorrect null receiver handling");
        require(std::all_of(pending.begin(), pending.end(), [](auto m) { return !m; }),
                "virtual target did not enter the slot interpreter");
    };
    const auto check = [&](const prepare::CallPlan& plan, TypeId receiver, TypeId owner,
                           ReceiverAction action, bool mapped) {
        int found = 0;
        for (const auto& method : plan.methods) {
            for (const auto& site : method.checked.sites) {
                if (site.op != ir::ManagedOp::CallVirt) {
                    continue;
                }
                const auto selected = plan.dispatch.select(method.id, site.il_offset, site.binding.symbol, receiver);
                require(table.method(selected.method).owner == owner && selected.receiver == action &&
                        selected.explicit_implementation == mapped, "incorrect prepared dispatch");
                require(std::any_of(plan.methods.begin(), plan.methods.end(), [&](const auto& m) {
                    return m.id == selected.method;
                }), "virtual implementation not verified");
                try {
                    plan.dispatch.select(method.id, site.il_offset, site.binding.symbol, type("Hidden"));
                    throw std::runtime_error("unprepared subclass accepted");
                } catch (const Failure& failure) {
                    require(failure.code == Error::Unsupported && failure.il_offset == site.il_offset &&
                            failure.token == method.definition.token && failure.image_index == method.definition.image,
                            "unprepared receiver not attributed to virtual site");
                }
                ++found;
            }
        }
        require(found == 1, "expected one checked virtual site");
    };
    const auto pair = prepare_entry("Pair");
    check(pair, type("Last"), type("Derived"), ReceiverAction::Object, false);
    check(pair, type("Base"), type("Base"), ReceiverAction::Object, false);
    // Single allocates a Base but only passes the Last instance to Apply.
    // Losing that exact argument must reconsider the already seen Base.
    const auto single = prepare_entry("Single");
    require(single.dispatch.targets().size() == 1, "extra receiver despite exact allocation");
    check(single, type("Last"), type("Derived"), ReceiverAction::Object, false);
    execute(single, 7, 10);
    prepare::DispatchPlan widened;
    prepare::DispatchClosure widening;
    for (const auto& method : single.methods) {
        widening.observe(table, method.id, method.checked, widened);
    }
    require(widened.targets().size() == 1, "replay lost exact receiver");
    for (const auto& method : pair.methods) {
        widening.observe(table, method.id, method.checked, widened);
    }
    widening.finish();
    require(widened.targets().size() == 2, "lost previously excluded receiver after widening");
    prepare::DispatchPlan replay;
    prepare::DispatchClosure closure;
    std::size_t edges = 0;
    // The same helper and receivers occur first under constant arguments
    // and later under an unrestricted argument in a second checked plan.
    const auto literal = prepare_entry("Literal");
    for (const auto& method : literal.methods) {
        for (const auto& edge : closure.observe(table, method.id, method.checked, replay)) {
            require(edge.added && edge.inputs.size() == 2 &&
                    edge.inputs[1] == ir::Fact{ir::FactKind::I32, 37}, "lost constant virtual argument");
            ++edges;
        }
    }
    require(edges == 2, "missing initial virtual candidates");
    edges = 0;
    for (const auto& method : pair.methods) {
        for (const auto& edge : closure.observe(table, method.id, method.checked, replay)) {
            require(!edge.added && edge.inputs.size() == 2 &&
                    edge.inputs[1].kind == ir::FactKind::Unknown, "stale argument after re-verification");
            ++edges;
        }
        require(closure.observe(table, method.id, method.checked, replay).empty(),
                "rechecking a caller duplicated virtual targets");
    }
    closure.finish();
    require(edges == 2 && replay.retained_bytes() > prepare::DispatchPlan{}.retained_bytes(),
            "wrong virtual target count or charge");
    prepare::DispatchClosure restart;
    const auto initial = restart.remaining();
    const auto remaining = closure.remaining();
    require(remaining.pairs < initial.pairs && remaining.facts < initial.facts, "dispatch work not charged");
    restart.restrict_budget(remaining);
    restart.restrict_budget(initial);
    require(restart.remaining().pairs == remaining.pairs && restart.remaining().facts == remaining.facts,
            "rebuilding an invalidated proof refilled the budget");
    for (const bool pairs : {true, false}) {
        prepare::DispatchClosure limited;
        prepare::DispatchPlan scratch;
        limited.restrict_budget({pairs ? 0u : remaining.pairs, pairs ? remaining.facts : 0u});
        try {
            for (const auto& method : pair.methods) limited.observe(table, method.id, method.checked, scratch);
            throw std::runtime_error("spent budget was reusable after invalidation");
        } catch (const Failure& failure) {
            require(failure.code == Error::LimitExceeded && failure.token && failure.il_offset != unknown_offset,
                    "unattributed dispatch budget failure");
        }
    }
    execute(literal, 7, 85);
    execute(pair, 7, 18);
    const auto explicit_call = prepare_entry("Explicit");
    check(explicit_call, type("Derived"), type("Base"), ReceiverAction::Object, true);
    execute(explicit_call, 7, 9);
    const auto simple = prepare_entry("Default");
    check(simple, type("DefaultOnly"), type("IDefault"), ReceiverAction::Object, false);
    execute(simple, 7, 7);
    const auto join = prepare_entry("Join");
    check(join, type("InheritedJoin"), type("IJoin"), ReceiverAction::Object, true);
    execute(join, 7, 28);
    const auto prior = prepare_entry("PriorWins");
    check(prior, type("ClassWinner"), type("Prior"), ReceiverAction::Object, false);
    execute(prior, 7, 39);
    execute(prepare_entry("Generic"), 7, 4847);
    const auto copied = prepare_entry("DefaultCopy");
    std::size_t boxes = 0;
    std::size_t payloads = 0;
    for (const auto& edge : copied.dispatch.targets()) {
        boxes += edge.second.receiver == ReceiverAction::Box;
        payloads += edge.second.receiver == ReceiverAction::Unbox;
    }
    require(boxes == 1 && payloads == 2, "default receiver must use a single boxed copy");
    execute(copied, 7, 21);
    const auto alias = prepare_entry("BoxAlias");
    execute(alias, 7, 1421);
    std::size_t dereferenced = 0;
    for (const auto& edge : alias.dispatch.targets()) {
        if (table.method(edge.second.method).owner == type("IState")) {
            require(edge.second.receiver == ReceiverAction::Dereference,
                    "default interface call via constrained reference must use the original box");
            ++dereferenced;
        } else {
            require(edge.second.receiver == ReceiverAction::Unbox, "lost boxed payload alias");
        }
    }
    require(dereferenced == 1, "missing constrained reference to boxed receiver");
    execute(prepare_entry("CloneLiteral"), 7, 7);
    const auto writer = prepare_entry("WriterOnly");
    const auto alternate = prepare_entry("AlternateWrite");
    const auto reverse = prepare_entry("AlternateRead");
    // Observe the helper before its caller allocates either receiver. A
    // later edge must retain the helper's original call token, even though
    // the current method (and its token resolver) has changed.
    require(!alternate.dispatch.empty(), "missing virtual writer");
    const auto helper = std::get<0>(alternate.dispatch.targets().begin()->first);
    prepare::DispatchPlan delayed;
    prepare::DispatchClosure delayed_edges;
    unsigned delayed_count = 0;
    for (const auto observe_helper : {true, false}) {
        for (const auto& method : alternate.methods) {
            if ((method.id == helper) != observe_helper) continue;
            auto original = observe_helper ? 0x06000041u : 0u;
            const auto token = [](void* context, std::uint32_t offset) {
                return offset == 6 ? *static_cast<std::uint32_t*>(context) : 0u;
            };
            const auto changes = delayed_edges.observe(table, method.id, method.checked, delayed, &original, token);
            for (const auto& edge : changes) {
                require(!observe_helper && edge.caller == helper && edge.token == 0x06000041u,
                        "lost delayed receiver's symbolic caller token");
                ++delayed_count;
            }
        }
    }
    delayed_edges.finish();
    require(delayed_count == 2, "expected two late symbolic calls");
    execute(writer, 7, 12);
    execute(alternate, 7, 1207);
    execute(reverse, 7, 712);
    execute(reverse, -2, -197);
    prepare::DispatchPlan writes;
    prepare::DispatchClosure tracking;
    for (const auto& method : writer.methods) {
        tracking.observe(table, method.id, method.checked, writes);
    }
    require(writes.targets().size() == 1, "exact writer bound lost");
    std::size_t new_targets = 0;
    for (const auto& method : alternate.methods) {
        for (const auto& edge : tracking.observe(table, method.id, method.checked, writes)) {
            if (edge.added) {
                require(edge.receiver == type("Observer"), "wrong new virtual write dependency");
                ++new_targets;
            }
        }
    }
    tracking.finish();
    require(new_targets == 1 && writes.targets().size() == 2, "missed non-writing implementation");
    for (const auto& method : reverse.methods) {
        require(tracking.observe(table, method.id, method.checked, writes).empty(),
                "reversed allocation order changed candidate set");
    }
    const auto boxed = prepare_entry("Boxed");
    check(boxed, type("Counter"), type("Counter"), ReceiverAction::Unbox, false);
    execute(boxed, 7, 7);
    const auto constrained = prepare_entry("Constrained");
    check(constrained, type("Counter"), type("Counter"), ReceiverAction::BorrowValue, false);
    execute(constrained, 7, 7);
    const auto numeric = prepare_entry("Numeric");
    const auto i32 = table.primitive(8);
    check(numeric, i32, i32, ReceiverAction::BorrowValue, false);
    execute(numeric, 6, -1);
    execute(numeric, 7, 0);
    execute(numeric, 8, 1);
    execute(prepare_entry("Separate"), 7, 8);
    execute(prepare_entry("Null"), 7, 8, true);
    check(pair, type("Last"), type("Derived"), ReceiverAction::Object, false);
    execute(pair, -2, 0);
    const auto source = [&](const char* name) {
        const auto token = image.resolve_i32("DispatchCases.Sources", name, "i32(i32)");
        return prepare::plan_managed(table, table.entry({0, token}));
    };
    const auto frozen = source("ThroughStatic");
    require(frozen.dispatch.targets().size() == 1, "extra receiver for readonly static");
    check(frozen, type("Last"), type("Derived"), ReceiverAction::Object, false);
    execute(frozen, 7, 10);
    const auto factory = source("ThroughFactory");
    require(factory.dispatch.targets().size() == 1, "extra receiver for closed factory");
    const auto exact = std::get<3>(factory.dispatch.targets().begin()->first);
    require(table.type(exact).arguments == std::vector<TypeId>{i32}, "incorrect closed factory result");
    execute(factory, 7, 18);
    const auto array = source("ThroughArray");
    require(array.dispatch.targets().size() == 1 &&
            std::get<3>(array.dispatch.targets().begin()->first) == table.szarray(i32),
            "array factory confused reduced-element-compatible vectors");
    execute(array, 7, 7);
    const auto first = source("First");
    const auto both = source("Both");
    prepare::DispatchPlan vectors;
    prepare::DispatchClosure array_edges;
    for (const auto& method : first.methods) {
        array_edges.observe(table, method.id, method.checked, vectors);
    }
    require(vectors.targets().size() == 1, "lost exact array argument");
    unsigned expanded = 0;
    for (const auto& method : both.methods) {
        for (const auto& edge : array_edges.observe(table, method.id, method.checked, vectors)) {
            if (edge.added) {
                require(edge.receiver == table.szarray(table.primitive(9)), "wrong late array receiver");
                ++expanded;
            }
        }
    }
    array_edges.finish();
    require(expanded == 1 && vectors.targets().size() == 2, "array join did not invalidate exact receiver");
    execute(first, 7, 8);
    execute(both, 7, 9);
    {
        // Reading the initonly field inside its own initializer observes null.
        // An exact non-null alternative must never suppress this exception.
        const auto program = runtime::compile_calls(source("Reentry"), statics);
        interp::Execution ledger{10000};
        runtime::CallStatus report;
        const std::int32_t value = 7;
        const auto result = runtime::invoke_calls(program, statics, &value, 1, ledger, {}, &report, &services);
        require(result == 13 && report.handlers == 1 && report.stress_collections && !report.faulted,
                "lost null receiver while constructing a readonly static");
    }
    // Unknown selection and mutable storage must admit both alternatives.
    for (auto name : {"ThroughMutable", "ThroughChoice"}) {
        const auto many = source(name);
        require(many.dispatch.targets().size() == 2, "unproved source narrowed virtual receivers");
        const auto program = runtime::compile_calls(many, statics);
        for (const auto value : {7, -2}) {
            interp::Execution ledger{10000};
            runtime::CallStatus report;
            const auto actual = runtime::invoke_calls(program, statics, &value, 1, ledger, {}, &report, &services);
            require(actual == (value > 0 ? 8 : 1) && !report.faulted && report.stress_collections,
                    "wrong mutable or merged receiver");
        }
    }
}

// Witnesses from the original DispatchEntry.dll (SHA256 81726B56...3666B94E).
// Append new entry methods after DefaultCopy to preserve these tokens.
// Pair calls Entry.Apply twice in order Last, Base. Their sum alone cannot
// expose a swap. Explicit calls Base's IRight implementation. Constrained
// discards the return value and reads Counter.Count from the caller's local.
struct Witness {
    const char* entry;
    std::int32_t result;
    std::int32_t hot_result;
    std::uint32_t caller;
    std::uint32_t site;
    std::uint32_t declaration;
    std::array<std::uint32_t, 2> targets;
    std::array<const char*, 2> receivers;
    ReceiverAction action;
    bool mapped;
};

constexpr Witness witnesses[] = {
    {"Pair", 18, 0, 0x06000028, 2, 0x06000001, {0x0600000b, 0x06000008},
     {"Last", "Base"}, ReceiverAction::Object, false},
    {"Explicit", 9, 0, 0x0600002c, 6, 0x06000002, {0x06000009, 0},
     {"Derived", nullptr}, ReceiverAction::Object, true},
    {"Constrained", 7, -2, 0x0600002e, 2, 0x06000001, {0x0600001a, 0},
     {"Counter", nullptr}, ReceiverAction::BorrowValue, false},
    // One implementation leaves the incoming cell unchanged. Verify both
    // orders at the same Use IL offset, including cache hits and eviction.
    {"AlternateWrite", 1207, 298, 0x0600003d, 6, 0x06000041, {0x06000042, 0x06000044},
     {"Writer", "Observer"}, ReceiverAction::Object, false},
    {"AlternateRead", 712, -197, 0x0600003d, 6, 0x06000041, {0x06000044, 0x06000042},
     {"Observer", "Writer"}, ReceiverAction::Object, false},
};

// No plan or program survives this function. Only the domain and its
// instance IDs persist between preparations.
void dispatch_round(InstantiationTable& table, vm::StaticState& statics, runtime::ManagedServices& services,
                    unsigned round) {
    const auto& image = table.scope().image(0);
    const auto type = [&](std::string_view name) {
        return table.bind_type_in(table.module_type(0), table.scope().find_type(0, "DispatchCases", name).token);
    };
    for (const auto& witness : witnesses) {
        const auto entry = table.entry({0, image.resolve_i32("DispatchCases.Entry", witness.entry, "i32(i32)")});
        const auto program = runtime::compile_calls(prepare::plan_managed(table, entry), statics);
        // The temporary CallPlan has already been destroyed.
        const auto& edges = program.dispatch().targets();
        const auto count = witness.targets[1] ? 2u : 1u;
        require(edges.size() == count, "incorrect rebuilt candidate count");
        const auto caller = std::get<0>(edges.begin()->first);
        const auto site = std::get<1>(edges.begin()->first);
        const auto declaration = std::get<2>(edges.begin()->first);
        require(table.method(caller).definition == Definition{0, witness.caller} && site == witness.site &&
                table.method(declaration).definition == Definition{0, witness.declaration},
                "incorrect rebuilt virtual site");
        const auto constraint = witness.action == ReceiverAction::BorrowValue ? type("Counter") : 0u;
        const auto& sites = program.method(caller).code.sites;
        require(std::any_of(sites.begin(), sites.end(), [&](const auto& s) {
            return s.op == ir::ManagedOp::CallVirt && s.il_offset == site && s.binding.symbol == declaration &&
                   s.binding.constrained_type == constraint;
        }), "incorrect encoded virtual constraint");
        std::array<MethodId, 2> expected{};
        for (unsigned i = 0; i < count; ++i) {
            const auto receiver = type(witness.receivers[i]);
            const auto selected = program.dispatch().select(caller, site, declaration, receiver);
            const auto& target = program.method(selected.method);
            require(target.image == 0 && target.token == witness.targets[i] &&
                    selected.explicit_implementation == witness.mapped && selected.receiver == witness.action,
                    "incorrect encoded implementation or receiver action");
            expected[i] = selected.method;
        }
        struct Trace {
            MethodId caller;
            std::uint32_t site;
            std::array<MethodId, 2> entered{};
            unsigned count = 0;
            bool pending = false;
            bool invalid = false;
        } trace{caller, site};
        interp::Execution ledger{10000};
        ledger.user = &trace;
        ledger.method_trace = [](void* user, MethodId method, std::uint32_t pc, std::uint32_t il) noexcept {
            auto& log = *static_cast<Trace*>(user);
            if (log.pending) {
                if (pc || log.count >= log.entered.size()) {
                    log.invalid = true;
                } else {
                    log.entered[log.count++] = method;
                }
            }
            log.pending = method == log.caller && il == log.site;
        };
        runtime::CallStatus report;
        const std::int32_t input = 7;
        const auto result = runtime::invoke_calls(program, statics, &input, 1, ledger, {}, &report, &services);
        require(result == witness.result && report.stress_collections && !report.faulted &&
                !trace.pending && !trace.invalid && trace.count == count && trace.entered == expected,
                "incorrect target order or result after plan destruction");
        for (unsigned i = 0; i < count; ++i) {
            std::printf("round=%u %s receiver=%s caller=%08x IL_%04x declaration=%08x entered=%08x result=%d\n",
                        round, witness.entry, witness.receivers[i], witness.caller, site, witness.declaration,
                        program.method(trace.entered[i]).token, result);
        }
    }
}

// Both branches in a private Mixed variant now enter a single ret.
// The lexically nearest producer is Last, but argument 0 returns Base.
void joined_return(const metadata::CliImage& user, const loader::FrameworkInput& core) {
    const auto body = user.body(0x06000084);
    const auto original = user.file();
    std::vector<std::uint8_t> bytes(original.data, original.data + original.size);
    const auto offset = body.file_offset;
    require(user.method(0x06000084).name == "Mixed" && body.il.size == 21 &&
            bytes.at(offset + 3) == 0x73 && bytes.at(offset + 8) == 0x2a &&
            bytes.at(offset + 15) == 0x73 && bytes.at(offset + 20) == 0x2a,
            "unexpected shared return fixture");
    bytes[offset + 2] = 12; // brtrue.s to newobj Last
    bytes[offset + 8] = 0x2b;
    bytes[offset + 9] = 10; // br.s to ret
    std::fill_n(bytes.data() + offset + 10, 5, std::uint8_t{0});
    const metadata::CliImage changed(view(bytes));
    const BindingScope scope({&changed, &core.image()}, {&core});
    InstantiationTable table(scope);
    const auto token = changed.resolve_i32("DispatchCases.Exits", "Alternate", "i32(i32)");
    const auto plan = prepare::plan_managed(table, table.entry({0, token}));
    require(plan.dispatch.targets().size() == 2, "branch into ret lost the first producer");
    LayoutTable layouts(table);
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto program = runtime::compile_calls(plan, state);
    for (const auto value : {0, 2}) {
        interp::Execution ledger{10000};
        runtime::CallStatus report;
        const auto result = runtime::invoke_calls(program, state, &value, 1, ledger, {}, &report, &services);
        require(result == (value ? 5 : 1) && !report.faulted && !report.handlers && report.stress_collections,
                "incorrect merged factory dispatch");
    }
}

// Remove both sources of initialization from Use in a private image. The
// Observer implementation can return without writing the passed address.
// There is no defined value to compare with Microsoft for this negative IL.
void missing_write(const metadata::CliImage& user, const loader::FrameworkInput& core) {
    const auto body = user.body(0x0600003d);
    const auto offset = body.file_offset;
    const auto original = user.file();
    std::vector<std::uint8_t> bytes(original.data, original.data + original.size);
    require(body.init_locals && offset >= 12 && body.il.size == 13 &&
            bytes.at(offset - 12) == 0x13 && bytes.at(offset - 11) == 0x30 &&
            bytes.at(offset) == 3 && bytes.at(offset + 1) == 0x0a &&
            bytes.at(offset + 6) == 0x6f, "unexpected virtual write fixture");
    bytes[offset - 12] = 3; // fat header without InitLocals
    bytes[offset] = bytes[offset + 1] = 0; // nop over ldarg.1, stloc.0
    const metadata::CliImage changed(view(bytes));
    const BindingScope scope({&changed, &core.image()}, {&core});
    InstantiationTable table(scope);
    for (const auto name : {"AlternateWrite", "AlternateRead"}) {
        const auto entry = table.entry({0, changed.resolve_i32("DispatchCases.Entry", name, "i32(i32)")});
        try {
            prepare::plan_managed(table, entry);
            throw std::runtime_error("accepted a virtual target that may leave a local unwritten");
        } catch (const Failure& failure) {
            require(failure.code == Error::Unsupported && failure.token == 0x0600003d &&
                    failure.il_offset == 6 && failure.image_index == 0,
                    "missing write not rejected at the virtual call");
        }
    }
}

void eviction(const BindingScope& scope) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    dispatch_round(table, statics, services, 1);
    dispatch_round(table, statics, services, 2);

    // Exercise the production cache separately, without borrowing the
    // private program above. Keep the same handles across the eviction.
    const NCR_Api* base = nullptr;
    require(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) == NCR_OK, "query R3");
    const auto& api = *reinterpret_cast<const NCR_ApiR3*>(base);
    NCR_Handle context = 0, image = 0, core = 0;
    const auto a = scope.image(0).file();
    const auto b = scope.image(1).file();
    require(base->create(&context) == NCR_OK &&
            api.base.load(context, {a.data, a.size}, &image) == NCR_OK &&
            api.load_framework(context, {b.data, b.size}, &core) == NCR_OK &&
            api.base.seal(context) == NCR_OK, "create dispatch catalog");
    const auto text = [](std::string_view name) {
        return NCR_Bytes{reinterpret_cast<const std::uint8_t*>(name.data()), static_cast<std::uint32_t>(name.size())};
    };
    std::array<NCR_Handle, std::size(witnesses)> methods{};
    for (std::size_t i = 0; i < methods.size(); ++i) {
        require(api.base.resolve(context, image, text("DispatchCases.Entry"), text(witnesses[i].entry),
                                 text("i32(i32)"), &methods[i]) == NCR_OK, "resolve dispatch entry");
    }
    for (unsigned pass = 1; pass <= 2; ++pass) {
        for (std::size_t i = 0; i < methods.size(); ++i) {
            for (const auto input : {7, -2}) {
                const auto before = runtime::cache_state();
                const auto hit = input == -2;
                const auto expected = hit ? witnesses[i].hot_result : witnesses[i].result;
                std::int32_t output = 99;
                require(api.base.invoke_i32(context, methods[i], &input, 1, &output) == NCR_OK &&
                        output == expected, "incorrect dispatch via cached method handle");
                const auto after = runtime::cache_state();
                require(after.attempts == before.attempts + !hit && after.publications == before.publications + !hit &&
                        after.entries == before.entries + !hit && after.hits == before.hits + hit &&
                        (hit ? after.retained_bytes == before.retained_bytes : after.retained_bytes > before.retained_bytes),
                        "incorrect dispatch cache publication or hit");
            }
        }
        const auto full = runtime::cache_state();
        require(full.entries == methods.size() && full.retained_bytes, "missing dispatch programs");
        runtime::evict_programs();
        const auto empty = runtime::cache_state();
        require(!empty.entries && !empty.retained_bytes && empty.attempts == full.attempts &&
                empty.publications == full.publications && empty.hits == full.hits, "incomplete dispatch eviction");
        std::printf("catalog pass=%u publications=%" PRIu64 " hits=%" PRIu64 " evicted=%" PRIu64
                    " remaining=%" PRIu64 " bytes=%" PRIu64 "\n", pass, full.publications,
                    full.hits, full.entries, empty.entries, empty.retained_bytes);
    }
    require(base->close(context) == NCR_OK, "close dispatch catalog");
}

void evolution(const BindingScope& scope, bool revised) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto& consumer = scope.image(0);
    for (std::string_view name : {"Forward", "Reverse", "Removed"}) {
        const auto token = consumer.resolve_i32("Evolution.Client", name, "i32(i32)");
        const auto method = table.entry({0, token});
        if (revised) {
            // The Microsoft comparison catches the managed exceptions after
            // writes. Until those exceptions are implemented reject distinctly
            // at preparation; this is deliberately not a compatibility pass.
            try {
                prepare::plan_managed(table, method);
                throw std::runtime_error("accepted unresolved interface hierarchy");
            } catch (const Failure& failure) {
                const auto expected = name == "Removed" ? "Missing or reabstracted default interface method"
                                                       : "Ambiguous default interface implementation";
                require(failure.code == Error::Unsupported && failure.reason == std::string_view(expected) &&
                        failure.token == token && failure.image_index == 0 && failure.il_offset != unknown_offset,
                        "incorrect refusal of revised interface");
            }
            continue;
        }
        const auto plan = prepare::plan_managed(table, method);
        const auto program = runtime::compile_calls(plan, statics);
        const std::int32_t value = 7;
        interp::Execution ledger{10000};
        runtime::CallStatus report;
        const auto result = runtime::invoke_calls(program, statics, &value, 1, ledger, {}, &report, &services);
        require(result == (name == "Removed" ? 8 : 9) && !report.faulted && report.stress_collections,
                "incorrect original interface result");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 6, "expected DispatchEntry, CoreLib, Consumer, original and revised Interfaces");
        const metadata::CliImage user(view(read_file(argv[1])));
        const loader::FrameworkInput core(view(read_file(argv[2])), "win-x64", loader::FrameworkRole::CoreLib);
        const BindingScope scope({&user, &core.image()}, {&core});
        exercise(scope);
        runtime_types(scope);
        captures(scope);
        broadcast(scope);
        normal_exits(scope);
        missing_write(user, core);
        joined_return(user, core);
        eviction(scope);
        const metadata::CliImage consumer(view(read_file(argv[3])));
        const metadata::CliImage original(view(read_file(argv[4])));
        const metadata::CliImage revised(view(read_file(argv[5])));
        evolution(BindingScope({&consumer, &original, &core.image()}, {&core}), false);
        evolution(BindingScope({&consumer, &revised, &core.image()}, {&core}), true);
        std::puts("Dispatch plan OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "dispatch plan error %08x IL_%04x: %s\n", failure.token,
                     failure.il_offset, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
