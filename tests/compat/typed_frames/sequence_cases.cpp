#include "checks.h"

#include "metadata/image.h"

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string_view>

namespace typed_frames {
namespace {

using typed::Function;
using typed::Kind;
using typed::Module;
using typed::Plan;
using typed::Type;

struct Edge {
    const Function& producer;
    const Function& consumer;
    Kind container;
    std::string_view name_space;
    std::string_view name;
};

void reference(const typed::FramePoint& state, size_t index, Type expected) {
    const auto& item = slot(state, index, expected.kind, StackKind::Reference, Root::Object);
    check(item.type == expected, "assembly element identity changed across a frame boundary");
}

uint32_t contains_call(const Plan& plan, const Function& consumer) {
    for (uint32_t pc = 1; pc < consumer.code.size(); ++pc) {
        const auto& ins = consumer.code[pc];
        if (ins.op == 0x28 && plan.calls.at(ins.operand).signature.parameters.size() == 2) return pc;
    }
    throw std::runtime_error("expected Enumerable.Contains");
}

void check_edge(const Module& module, const Plan& plan, const Function& caller, const Edge& edge) {
    const auto& producer = edge.producer;
    const auto& consumer = edge.consumer;
    const auto sequence = producer.signature.result;
    const auto rid = sequence.token & 0xffffffu;
    const auto& tables = module.tables;
    check(sequence.kind == edge.container && (sequence.token >> 24) == 1 && rid && rid <= tables.count(1),
          "expected a sequence of named TypeRef elements");
    check(tables.string(tables.get(1, rid, 1)) == edge.name &&
          tables.string(tables.get(1, rid, 2)) == edge.name_space, "wrong TypeRef for assembly sequence");
    check(consumer.signature.parameters.size() == 1 && consumer.signature.parameters.front() == sequence,
          "sequence parameter and return disagree");
    const auto& result = producer.frame_map->layout.result;
    check(result.kind == StackKind::Reference && result.root == Root::Object, "unrooted sequence return");
    check(producer.code.back().op == 0x2a, "missing sequence return");
    const auto last = static_cast<uint32_t>(producer.code.size() - 1);
    reference(point(*producer.frame_map, last, 1), producer.frame_map->layout.stack_begin(), sequence);

    const auto give = call_index(caller, producer);
    const auto take = call_index(caller, consumer);
    check(give + 1 == take && !caller.frame_map->layout.local_count, "unexpected retained caller local");
    const auto& handoff = point(*caller.frame_map, take, 2);
    // Input or running checksum, then exactly one reference consumed by the call.
    slot(handoff, 0, Kind::I32, StackKind::I32, Root::None);
    slot(handoff, 1, Kind::I32, StackKind::I32, Root::None);
    reference(handoff, 2, sequence);
    slot(point(*caller.frame_map, take + 1, 2), 2, Kind::I32, StackKind::I32, Root::None);

    const auto& map = *consumer.frame_map;
    check(is_collection(plan, consumer.code.front()), "consumer must collect before copying its argument");
    reference(point(map, 0, 0), 0, sequence);
    const Type element{Kind::AssemblyContext, sequence.token};
    size_t loads = 0;
    for (uint32_t pc = 0; pc < consumer.code.size(); ++pc) {
        const auto& ins = consumer.code[pc];
        reference(*map.point(pc), 0, sequence);
        if (ins.op == 0x9a) { // ldelem.ref on both a legal and a failing index.
            const auto& next = *map.point(pc + 1);
            reference(next, next.slots.size() - 1, element);
            ++loads;
        }
    }
    if (sequence.kind == Kind::AssemblyArray) {
        check(loads == 2 && consumer.handlers.size() == 1, "missing array bounds probe");
        const auto& caught = point(map, consumer.handlers.front().handler, 1);
        check(caught.slots.back().slot.root == Root::Object, "array bounds exception lost its root");
    } else {
        check(!loads, "unexpected direct access to enumerable");
        const auto& args = point(map, contains_call(plan, consumer), 2);
        reference(args, map.layout.stack_begin(), sequence);
        reference(args, map.layout.stack_begin() + 1, element);
    }
}

void incompatible(const Module& module, const Plan& plan, const Function& caller,
                  const Edge& expected, const Edge& other) {
    // Both paths are valid individually. Discarding the value at the join
    // must not make two different element types interchangeable.
    auto branch = caller;
    branch.frame_map.reset();
    const auto a = expected.producer.method->token;
    const auto b = other.producer.method->token;
    branch.code = {
        instruction(0, 0x02), instruction(1, 0x2d, 0, 4),
        instruction(3, 0x28, a), instruction(8, 0x2b, 0, 5), instruction(10, 0x28, a),
        instruction(15, 0x26), instruction(16, 0x16), instruction(17, 0x2a)
    };
    const auto valid = typed::verify_frame(module, plan, branch);
    reference(point(*valid, 5, 1), 1, expected.producer.signature.result);
    branch.code[4].operand = b;
    reject(module, plan, branch, 15);

    auto bad_call = caller;
    bad_call.frame_map.reset();
    bad_call.code[call_index(caller, expected.producer)].operand = b;
    reject(module, plan, bad_call, caller.code[call_index(caller, expected.consumer)].il);

    auto bad_return = expected.producer;
    bad_return.frame_map.reset();
    bad_return.code = {instruction(0, 0x28, b), instruction(5, 0x2a)};
    reject(module, plan, bad_return, 5);
}

void check_invalid_uses(const Module& module, const Plan& plan, const Function& caller, const Edge& edge) {
    auto producer = edge.producer;
    auto consumer = edge.consumer;
    producer.frame_map.reset();
    consumer.frame_map.reset();
    // A TypeDef with a real row and an out-of-range TypeRef are both invalid.
    producer.signature.result.token = producer.owner;
    reject(module, plan, producer, 0);
    consumer.signature.parameters[0].token = 0x01000000u | (module.tables.count(1) + 1);
    reject(module, plan, consumer, 0);

    auto graph = caller;
    graph.frame_map.reset();
    const auto source = instruction(0, 0x28, producer.method->token);
    graph.signature.result = {Kind::Object};
    graph.code = {source, instruction(5, 0x2a)};
    reject(module, plan, graph, 5);
    graph.code = {source, instruction(5, 0x16), instruction(6, 0x9a), instruction(7, 0x2a)};
    if (edge.container == Kind::AssemblyArray) {
        // Neither the container nor its specialized element is a general Object.
        reject(module, plan, graph, 7);
        graph.signature.result = {Kind::I32};
        graph.code = {source, instruction(5, 0x16), instruction(6, 0x14), instruction(7, 0xa2),
                      instruction(8, 0x16), instruction(9, 0x2a)};
        reject(module, plan, graph, 7, 5); // Projected arrays do not support stelem.ref.
    } else {
        reject(module, plan, graph, 6); // An enumerable is not indexable by ldelem.ref.
        graph.signature.result = {Kind::I32};
        graph.code = {source, instruction(5, 0x8e), instruction(6, 0x2a)};
        reject(module, plan, graph, 5); // ldlen has the same array-only requirement.
    }
}

void check_array_element(const Module& module, const Plan& plan, const Function& caller,
                         const Edge& array, const Edge& other) {
    auto graph = caller;
    graph.frame_map.reset();
    graph.signature.result = {Kind::AssemblyContext, array.producer.signature.result.token};
    graph.code = {instruction(0, 0x28, array.producer.method->token), instruction(5, 0x16),
                  instruction(6, 0x9a), instruction(7, 0x2a)};
    const auto valid = typed::verify_frame(module, plan, graph);
    reference(point(*valid, 3, 1), 1, graph.signature.result);
    graph.signature.result.token = other.producer.signature.result.token;
    reject(module, plan, graph, 7);
}

void check_query_element(const Module& module, const Plan& plan, const Edge& query, const Edge& other) {
    auto graph = query.consumer;
    graph.frame_map.reset();
    const uint32_t call = contains_call(plan, graph);
    auto& getter = graph.code[call - 1];
    const auto& replacement = other.consumer.code[contains_call(plan, other.consumer) - 1];
    check(getter.op == 0x28 && replacement.op == 0x28, "element must come from a direct getter call");
    // Keep the enumerable and Contains<T> intact. Change only its search key.
    getter.operand = replacement.operand;
    reject(module, plan, graph, graph.code[call].il);
}

void check_adapter(const Module& module, const Plan& plan, bool images) {
    const auto& caller = method(plan, "Adapt");
    const auto& snapshot = method(plan, images ? "ImageSnapshot" : "ContextSnapshot");
    const auto& wrong = method(plan, images ? "ContextSnapshot" : "ImageSnapshot");
    const auto& query = method(plan, images ? "ImageQuery" : "ContextQuery");
    const auto& merge = method(plan, images ? "MergeImages" : "MergeContexts");
    const auto& consumer = method(plan, images ? "EnumerateImages" : "EnumerateContexts");
    const auto array = snapshot.signature.result;
    const auto view = query.signature.result;
    check(array.kind == Kind::AssemblyArray && view.kind == Kind::AssemblyEnumerable &&
          array.token == view.token && consumer.signature.parameters.at(0) == view,
          "expected array and enumerable with identical element type");
    const auto give = call_index(caller, snapshot);
    const auto take = call_index(caller, consumer);
    check(give + 1 == take && !caller.frame_map->layout.local_count, "unexpected adapter temporary");
    reference(point(*caller.frame_map, take, 2), 2, array);
    const auto& body = *consumer.frame_map;
    check(is_collection(plan, consumer.code.front()), "expected GC before enumeration");
    reference(point(body, 0, 0), 0, view);
    size_t collections = 0;
    size_t operations = 0;
    for (uint32_t pc = 0; pc < consumer.code.size(); ++pc) {
        const auto& ins = consumer.code[pc];
        if (ins.op != 0x28) continue;
        if (is_collection(plan, ins)) {
            const auto& state = point(body, pc, 0);
            reference(state, 0, view);
            if (++collections == 2) {
                bool found = false;
                for (size_t i = 1; i < body.layout.stack_begin(); ++i) {
                    if (state.slots[i].type == array) {
                        reference(state, i, array);
                        found = true;
                    }
                }
                check(found, "ToArray result not rooted during collection");
            }
        }
        const auto& sig = plan.calls.at(ins.operand).signature;
        if (sig.parameters.empty() || sig.parameters.front() != view) continue;
        const auto& before = *body.point(pc);
        reference(before, before.slots.size() - sig.parameters.size(), view);
        ++operations;
    }
    check(collections == 2 && operations == 4, "expected Any, Contains, ToArray and Count across GC");
    const auto& join = *merge.frame_map;
    const auto store = call_index(merge, snapshot) + 1;
    check(join.layout.local_count == 1 && merge.code[store].op == 0x0a, "missing enumerable local");
    bool collected = false;
    for (uint32_t pc = 0; pc < merge.code.size(); ++pc) {
        if (is_collection(plan, merge.code[pc])) {
            reference(point(join, pc, 0), 1, view);
            collected = true;
        }
    }
    check(collected, "expected GC after joining the query and snapshot paths");
    auto bad = caller;
    bad.frame_map.reset();
    bad.code[give].operand = wrong.method->token;
    reject(module, plan, bad, caller.code[take].il);
    bad = merge;
    bad.frame_map.reset();
    bad.code[store - 1].operand = wrong.method->token;
    reject(module, plan, bad, merge.code[store].il);
}

void check_context_views(const Plan& plan) {
    const auto& caller = method(plan, "ContextViews");
    const auto& snapshot = method(plan, "ContextSnapshot");
    const auto& query = method(plan, "ContextQuery");
    const auto& compare = method(plan, "CompareContextViews");
    const auto array = snapshot.signature.result;
    const auto view = query.signature.result;
    check(array.kind == Kind::AssemblyArray && view.kind == Kind::AssemblyEnumerable &&
          array.token == view.token && compare.signature.parameters.size() == 2 &&
          compare.signature.parameters[0] == view && compare.signature.parameters[1] == view,
          "expected two identical enumerable declarations");
    const auto take = call_index(caller, compare);
    const auto& map = *caller.frame_map;
    check(!map.layout.local_count && call_index(caller, query) + 1 == take &&
          call_index(caller, snapshot) + 2 == take, "unexpected extra context roots");
    // The caller retains an array while the second argument is evaluated.
    reference(point(map, take - 1, 2), 2, array);
    reference(point(map, take, 3), 2, array);
    reference(point(map, take, 3), 3, view);
    const auto& body = *compare.frame_map;
    size_t operations = 0;
    bool collected = false;
    for (uint32_t pc = 0; pc < compare.code.size(); ++pc) {
        const auto& ins = compare.code[pc];
        if (ins.op != 0x28) continue;
        if (is_collection(plan, ins)) {
            const auto& state = point(body, pc, 0);
            reference(state, 0, view);
            reference(state, 1, view);
            reference(state, 2, {Kind::AssemblyContext, view.token});
            collected = true;
        }
        const auto& sig = plan.calls.at(ins.operand).signature;
        if (sig.parameters.empty() || sig.parameters.front() != view) continue;
        check(collected, "context query evaluated before GC");
        const auto& args = *body.point(pc);
        reference(args, args.slots.size() - sig.parameters.size(), view);
        ++operations;
    }
    check(operations == 8, "expected four operations on each view");
}

void check_closed_sequence(const Plan& plan, std::string_view name, Type container, Type argument) {
    const auto& pass = method(plan, name);
    check(pass.method_arguments.size() == 1 && pass.method_arguments.front() == argument &&
          pass.signature.result == container && pass.signature.parameters.size() == 2 &&
          pass.signature.parameters.front() == container, "lost a closed assembly container signature");
    const auto& map = *pass.frame_map;
    const auto& entry = point(map, 0, 0);
    reference(entry, 0, container);
    slot(entry, 1, argument.kind, argument.token ? StackKind::NativeInt : StackKind::I32, Root::None);
    check(map.layout.result.kind == StackKind::Reference && map.layout.result.root == Root::Object &&
          pass.code.back().op == 0x2a, "expected a rooted assembly container return");
    const auto last = static_cast<uint32_t>(pass.code.size() - 1);
    reference(point(map, last, 1), map.layout.stack_begin(), container);
}

void check_unsupported_sequence(const Module& module, std::string_view name) {
    const typed::Method* entry = nullptr;
    check(novaclr::metadata::resolve_method(module.image, "TypedFrames", name, "i32(i32)", entry) == 0 &&
          entry, "missing unsupported sequence control");
    for (int i = 0; i < 2; ++i) {
        try {
            (void)typed::compile(module.image, *entry);
            throw std::runtime_error("unsupported closed sequence was accepted");
        } catch (const novaclr::ir::Error& error) {
            check(error.status == 5 && error.token == entry->token && error.il_offset == 2,
                  "expected unsupported sequence at the first generic call");
        }
    }
}

void check_suspended_views(const Module& module, const Plan& plan) {
    const auto& caller = method(plan, "SuspendedViews");
    const auto& acquire = method(plan, "UnloadedView");
    const auto& collect = method(plan, "CollectView");
    const auto& consume = method(plan, "InspectView");
    const auto view = acquire.signature.result;
    check(view.kind == Kind::AssemblyEnumerable && consume.signature.parameters.size() == 2 &&
          consume.signature.parameters[0] == view, "expected an enumerable passed between frames");
    check_closed_sequence(plan, "PassArray", {Kind::AssemblyArray, view.token}, {Kind::I32});
    check_closed_sequence(plan, "PassView", view, {sizeof(void*) == 8 ? Kind::I64 : Kind::I32, 24});
    check_unsupported_sequence(module, "UnsupportedArray");
    check_unsupported_sequence(module, "UnsupportedView");

    // The producer has returned. Its result is the only managed reference
    // still in the caller when the second argument triggers both collections.
    const auto& map = *caller.frame_map;
    const auto pause = call_index(caller, collect);
    check(!map.layout.local_count && call_index(caller, acquire) + 2 == pause &&
          call_index(caller, consume) == pause + 1, "unexpected suspended view shape");
    for (const auto pc : {pause, pause + 1}) {
        const auto& state = point(map, pc, 3);
        slot(state, 0, Kind::I32, StackKind::I32, Root::None);
        slot(state, 1, Kind::I32, StackKind::I32, Root::None);
        reference(state, 2, view);
        slot(state, 3, Kind::I32, StackKind::I32, Root::None);
    }
    reference(point(*consume.frame_map, 0, 0), 0, view);
    size_t collections = 0;
    for (const auto& ins : collect.code) {
        if (is_collection(plan, ins)) ++collections;
    }
    check(collections == 2, "suspended view must cross two collections");
}

}  // namespace

void check_sequences(const Module& module, const Plan& plan) {
    if (plan.methods.at(plan.entry).method->name == "SuspendedViews") {
        check_suspended_views(module, plan);
        std::cerr << "Verified suspended assembly view across two full collections\n";
        return;
    }
    if (plan.methods.at(plan.entry).method->name == "ContextViews") {
        check_context_views(plan);
        std::cerr << "Verified live and snapshot semantics through identical enumerable parameters\n";
        return;
    }
    if (plan.methods.at(plan.entry).method->name == "Adapt") {
        check_adapter(module, plan, true);
        check_adapter(module, plan, false);
        std::cerr << "Verified assembly arrays passed and joined as typed enumerables\n";
        return;
    }
    const auto& caller = method(plan, "Sequences");
    const Edge images{method(plan, "ImageSnapshot"), method(plan, "ReadImages"),
                      Kind::AssemblyArray, "System.Reflection", "Assembly"};
    const Edge names{method(plan, "NameSnapshot"), method(plan, "ReadNames"),
                     Kind::AssemblyArray, "System.Reflection", "AssemblyName"};
    const Edge query{method(plan, "ImageQuery"), method(plan, "HasImage"),
                     Kind::AssemblyEnumerable, "System.Reflection", "Assembly"};
    const Edge contexts{method(plan, "ContextQuery"), method(plan, "HasContext"),
                        Kind::AssemblyEnumerable, "System.Runtime.Loader", "AssemblyLoadContext"};
    for (const auto* edge : {&images, &names, &query, &contexts}) {
        check_edge(module, plan, caller, *edge);
        check_invalid_uses(module, plan, caller, *edge);
    }
    incompatible(module, plan, caller, images, names);
    incompatible(module, plan, caller, names, images);
    incompatible(module, plan, caller, query, contexts);
    incompatible(module, plan, caller, contexts, query);
    // Assembly[] itself can implement IEnumerable<Assembly>. Use an
    // incompatible element for this cross-container negative case.
    incompatible(module, plan, caller, names, query);
    incompatible(module, plan, caller, query, names);
    check_array_element(module, plan, caller, images, names);
    check_array_element(module, plan, caller, names, images);
    check_query_element(module, plan, query, contexts);
    check_query_element(module, plan, contexts, query);
    auto invalid = query.producer;
    invalid.frame_map.reset();
    invalid.signature.result.token = names.producer.signature.result.token;
    reject(module, plan, invalid, 0); // AssemblyName[] support does not project to IEnumerable<AssemblyName>.
    std::cerr << "Verified four assembly sequence handoffs and their invalid uses\n";
}

}  // namespace typed_frames
