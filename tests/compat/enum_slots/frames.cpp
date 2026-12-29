#include "ir/program.h"
#include "metadata/image.h"
#include "vm/managed_calls.h"
#include "vm/typed/frame_map.h"
#include "vm/typed/linked_scalar.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

namespace metadata = novaclr::metadata;
namespace typed = novaclr::vm::typed;
using typed::LinkedEnum;
using typed::LinkedFunction;
using Graph = std::shared_ptr<const typed::LinkedGraph>;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

metadata::Image read_image(const char* path) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
    check(!file.bad() && !bytes.empty(), "cannot read enum fixture");
    return metadata::parse_image(bytes.data(), bytes.size());
}

const typed::Instruction& first_call(const LinkedFunction& function) {
    for (const auto& ins : function.function.code) if (ins.op == 0x28) return ins;
    throw std::runtime_error("missing relay call");
}

const LinkedFunction& next(const LinkedFunction& function) {
    const auto& ins = first_call(function);
    const auto* target = function.edges.at(ins.il).target;
    check(target && typed::valid_linked_closed_call(function, ins, *target), "invalid relay target");
    return *target;
}

void copy_closure(LinkedFunction& out, const LinkedFunction& body) {
    out.function.origin = body.function.origin;
    out.function.method = body.function.method;
    out.function.owner = body.function.owner;
    out.function.signature = body.function.signature;
    out.function.locals = body.function.locals;
    out.arguments = body.arguments;
    out.module = body.module;
    out.bindings = body.bindings;
    out.slots = body.slots;
    out.enum_slots = body.enum_slots;
}

size_t reject_substitutions(const LinkedFunction& body, const LinkedEnum& wrong) {
    const auto& fn = body.function;
    check(!body.enum_slots.empty() && fn.frame_map && body.bindings, "missing slot evidence");
    const auto owner = body.enum_slots.front().definition;
    LinkedEnum first;
    LinkedEnum second;
    const auto tag = body.bindings->enum_definition(owner, first);
    check(!(owner == wrong) && tag && tag == body.bindings->enum_definition(wrong, second) &&
          first == owner && second == wrong, "need two same-storage declarations");
    LinkedFunction bad;
    copy_closure(bad, body);
    const auto valid = [&] { return typed::valid_linked_closure(bad); };
    const auto belongs = [&] { return fn.frame_map->belongs_to(*fn.origin, bad.function, &bad); };
    check(valid() && belongs(), "bad slot control");
    size_t rejected = 0;
    for (size_t i = 0; i < body.enum_slots.size(); ++i) {
        auto& slot = bad.enum_slots[i];
        check(slot.definition == owner, "test expected one declared enum");
        slot.definition = wrong;
        check(!valid() && !belongs(), "wrong same-width declaration accepted");
        slot = body.enum_slots[i];
        ++slot.position;
        check(!valid() && !belongs(), "shifted enum position accepted");
        slot = body.enum_slots[i];
        rejected += 2;
    }
    bad.enum_slots.clear();
    check(!valid() && !belongs(), "missing enum declaration accepted");
    bad.enum_slots = body.enum_slots;
    check(valid() && belongs(), "slot control did not recover");
    return rejected + 1;
}

void verify_framework(const char* runtime_path, const char* core_path) {
    const auto caller = read_image("Caller.dll");
    const auto leaf = read_image("Leaf.dll");
    const auto codes = read_image("Codes.dll");
    const auto mirror = read_image("Mirror.dll");
    const auto runtime = read_image(runtime_path);
    const auto core = read_image(core_path);
    const typed::Module source(caller);
    const metadata::PeView pe(core.bytes);
    const metadata::Tables core_tables(pe);
    novaclr::vm::ManagedCalls links({&caller, &leaf, &codes, &mirror, &core, &runtime});
    const auto& tables = source.tables;
    std::vector<Graph> graphs;
    bool day = false;
    bool kind = false;
    for (uint32_t rid = 1; rid <= tables.count(43); ++rid) {
        const auto ref = tables.get(43, rid, 0);
        if (!(ref & 1) || tables.string(tables.get(10, ref >> 1, 1)) != "PickDay") continue;
        const auto graph = links.bind_typed(caller, source.pe, tables, 0x2b000000u | rid);
        check(graph && typed::valid_linked_closure(graph->root()), "invalid framework closure");
        const auto& body = graph->root();
        const auto& args = body.arguments.enum_types;
        check(args.size() == 2 && args[0].image == &codes && args[1].image == &mirror &&
              args[0].token == args[1].token, "mixed generic origins changed");
        const auto& slots = body.enum_slots;
        check(slots.size() == 4 && slots[0].position == 0 && slots[1].position == 3 &&
              slots[2].position == 4 && slots[3].position == 6, "framework slot positions changed");
        const auto type = slots[0].definition;
        check(type.image == &core && type.token >> 24 == 2 && !body.bindings->enum_storage(type),
              "explicit framework enum escaped into generic argument policy");
        const auto row = type.token & 0xffffffu;
        check(core_tables.string(core_tables.get(2, row, 2)) == "System", "framework enum namespace changed");
        const auto name = core_tables.string(core_tables.get(2, row, 1));
        day |= name == "DayOfWeek";
        kind |= name == "DateTimeKind";
        graphs.push_back(graph);
    }
    check(graphs.size() == 2 && day && kind, "missing framework overloads");
    const auto& a = graphs[0]->root();
    const auto& b = graphs[1]->root();
    check(a.arguments == b.arguments && a.slots.result == 8 && a.slots.parameters == b.slots.parameters,
          "expected same stack slots");
    const auto rejected = reject_substitutions(a, b.enum_slots.front().definition) +
        reject_substitutions(b, a.enum_slots.front().definition);
    std::cout << "framework_overloads=" << graphs.size() << " slot_rejections=" << rejected << '\n';
}

// A resolver installed for the enum calls must not turn the non-enum
// Packet local into a scalar slot. Check the rejection before the host's
// typed retry so a later failure cannot conceal a regression here.
void check_struct_local(const metadata::Image& caller, novaclr::vm::ManagedCalls& links) {
    const metadata::Method* guard = nullptr;
    check(metadata::resolve_method(caller, "Slots.Entry", "Guard", "i32(i32)", guard) == 0 &&
          guard && guard->local_count == 1 && !guard->locals_i32, "missing struct local");
    for (const bool linked : {false, true}) {
        try {
            if (linked) {
                links.compile(caller, *guard);
            } else {
                novaclr::ir::compile(caller, *guard);
            }
            check(false, "non-enum struct compiled as a primitive local");
        } catch (const novaclr::ir::Error& e) {
            const auto* reason = linked ? "unsupported method, sections or locals" : "unsupported scalar locals";
            check(e.status == 5 && e.token == guard->token && e.il_offset == 0 &&
                  (!linked || e.image == &caller) && e.reason && std::string_view(e.reason) == reason,
                  "wrong struct local rejection");
        }
    }
}

void verify(std::string_view mode) {
    const auto caller = read_image("Caller.dll");
    const auto leaf = read_image("Leaf.dll");
    const auto relay = read_image("Relay.dll");
    const auto codes = read_image("Codes.dll");
    const auto mirror = read_image("Mirror.dll");
    const typed::Module source(caller);
    novaclr::vm::ManagedCalls links({&caller, &relay, &leaf, &mirror, &codes});
    const auto& tables = source.tables;
    if (mode == "strict" || mode == "wrong") {
        unsigned rejected = 0;
        const bool strict = mode == "strict";
        for (uint32_t rid = 1; rid <= tables.count(43); ++rid) {
            const auto ref = tables.get(43, rid, 0);
            if (!(ref & 1)) continue;
            const auto name = tables.string(tables.get(10, ref >> 1, 1));
            if (strict ? (name != "Cross" && name != "Switch") : name != "Original") continue;
            try {
                links.bind_typed(caller, source.pe, tables, 0x2b000000u | rid);
                check(false, "unexpected closed binding");
            } catch (const metadata::ParseError& e) {
                const std::string_view reason(e.reason);
                check(strict ? (name == "Cross" && e.status == 5 && reason == "generic type constraint failed")
                             : (e.status == 4 && reason == "assembly: missing identity"),
                      "wrong direct rejection");
                ++rejected;
            } catch (const novaclr::ir::Error& e) {
                check(strict && name == "Switch" && e.status == 5 && e.image == &relay &&
                      std::string_view(e.reason) == "generic type constraint failed", "wrong nested rejection");
                ++rejected;
            }
        }
        check(rejected == (strict ? 2u : 1u), "missing negative call site");
        std::cout << mode << " rejected=" << rejected << '\n';
        return;
    }
    check(mode == "normal", "invalid graph mode");
    check_struct_local(caller, links);
    std::vector<Graph> graphs;
    const LinkedFunction* left = nullptr;
    const LinkedFunction* right = nullptr;
    const LinkedFunction* peer = nullptr;
    const LinkedFunction* local = nullptr;
    const LinkedFunction* alpha = nullptr;
    const LinkedFunction* beta = nullptr;
    const LinkedFunction* forwarded = nullptr;
    const LinkedFunction* local_only = nullptr;
    std::vector<uint32_t> picks;
    uint32_t mirror_call = 0;
    unsigned tags = 0;
    unsigned denied = 0;
    for (uint32_t rid = 1; rid <= tables.count(43); ++rid) {
        const auto ref = tables.get(43, rid, 0);
        if (!(ref & 1)) continue;
        const auto name = tables.string(tables.get(10, ref >> 1, 1));
        if (name != "Pick" && name != "Cross" && name != "Original" && name != "Back" &&
            name != "Switch" && name != "Local" && name != "Guard") continue;
        const auto token = 0x2b000000u | rid;
        if (name == "Guard") {
            try {
                links.bind_typed(caller, source.pe, tables, token);
                check(false, "non-enum struct accepted");
            } catch (const metadata::ParseError& e) {
                check(e.status == 5 && std::string_view(e.reason) == "unsupported closed dependency signature",
                      "wrong non-enum status");
                ++denied;
            }
            continue;
        }
        auto graph = links.bind_typed(caller, source.pe, tables, token);
        check(graph && typed::valid_linked_closure(graph->root()), "invalid enum closure");
        const auto& root = graph->root();
        const auto& fn = root.function;
        check(fn.origin && fn.frame_map && fn.frame_map->belongs_to(*fn.origin, fn, &root) &&
              !fn.frame_map->belongs_to(caller, fn, &root), "wrong frame owner");
        check(root.arguments.enum_types.empty() && !root.enum_slots.empty(), "explicit names became variables");
        const auto& names = root.enum_slots;
        const auto first = names.front().definition;
        check(first.image && first.token >> 24 == 2, "unresolved enum");
        if (name == "Pick") {
            picks.push_back(token);
            const auto tag = root.bindings->enum_storage(first);
            check(tag >= 4 && tag <= 11 && tag == root.slots.result &&
                  root.slots.parameters == std::vector<uint8_t>{tag, tag, 8}, "wrong integral storage");
            tags |= 1u << (tag - 4);
            check(names.size() == 4 && fn.locals.size() == 1 &&
                  names[0].position == 0 && names[1].position == 1 &&
                  names[2].position == 2 && names[3].position == 4, "wrong named positions");
            if (first.image == &leaf) local = &root;
            else if (first.image == &mirror) {
                right = &root;
                mirror_call = token;
            } else if (tag == 8) {
                if (left) peer = &root;
                else left = &root;
            }
        } else if (name == "Back") {
            if (first.image == &codes) alpha = &root;
            if (first.image == &mirror) beta = &root;
        } else if (name == "Switch") {
            forwarded = &root;
        } else if (name == "Local") {
            local_only = &root;
        }
        graphs.push_back(graph);
    }
    check(graphs.size() == 17 && tags == 0xff && denied == 1, "missing enum family");
    check(left && right && peer && local && alpha && beta && forwarded && local_only, "missing graph");
    if (left->enum_slots[0].definition.token != right->enum_slots[0].definition.token) std::swap(left, peer);
    const auto a = left->enum_slots[0].definition;
    const auto b = right->enum_slots[0].definition;
    const auto c = peer->enum_slots[0].definition;
    check(a.image == &codes && b.image == &mirror && a.token == b.token && c.image == a.image &&
          c.token != a.token, "overloads did not exercise same-RID and same-image controls");
    // Damage only the field name on a private copy of the mirror. The RID,
    // integral type, assembly identity and call signature all remain intact.
    auto bytes = mirror.bytes;
    constexpr uint8_t field[] = {'v', 'a', 'l', 'u', 'e', '_', '_', 0};
    const auto at = std::search(bytes.begin(), bytes.end(), std::begin(field), std::end(field));
    check(at != bytes.end() && std::search(at + 1, bytes.end(), std::begin(field), std::end(field)) == bytes.end(),
          "expected a unique enum storage name");
    at[1] = 'A';
    const auto broken = metadata::parse_image(bytes.data(), bytes.size());
    novaclr::vm::ManagedCalls malformed({&caller, &relay, &leaf, &broken, &codes});
    try {
        malformed.bind_typed(caller, source.pe, tables, mirror_call);
        check(false, "missing enum storage accepted");
    } catch (const metadata::ParseError& e) {
        check(e.status == 5 && std::string_view(e.reason) == "unsupported closed dependency signature",
              "wrong enum storage failure");
    }

    // Identical Codes.dll bytes loaded in another registry produce a new
    // declaration. Keep every other image, MethodDef and argument identical.
    const auto twin = read_image("Codes.dll");
    novaclr::vm::ManagedCalls second({&caller, &relay, &leaf, &mirror, &twin});
    size_t isolated = 0;
    for (const auto token : picks) {
        const auto graph = second.bind_typed(caller, source.pe, tables, token);
        check(static_cast<bool>(graph), "reloaded graph missing");
        const auto& candidate = graph->root();
        const auto& fn = candidate.function;
        if (fn.method != left->function.method) continue;
        check(fn.origin == &leaf && candidate.arguments == left->arguments &&
              candidate.enum_slots[0].definition == LinkedEnum{&twin, a.token} &&
              !left->function.frame_map->belongs_to(leaf, fn, &candidate), "frame accepted reloaded enum image");
        const auto healthy = malformed.bind_typed(caller, source.pe, tables, token);
        check(healthy && typed::valid_linked_closure(healthy->root()) &&
              healthy->root().enum_slots == left->enum_slots, "other assembly's same-name enum did not recover");
        ++isolated;
    }
    check(isolated == 1, "missing reloaded enum");
    size_t owners = 0;
    for (uint32_t rid = 1; rid <= tables.count(10); ++rid) {
        if ((tables.get(10, rid, 0) & 7u) != 4 || tables.string(tables.get(10, rid, 1)) != "Local") continue;
        const auto blob = tables.blob(tables.get(10, rid, 2));
        if (!blob.size || caller.bytes.at(blob.offset) != 0) continue;
        const auto graph = links.bind_typed(caller, source.pe, tables, 0x0a000000u | rid);
        check(graph && typed::valid_linked_closure(graph->root()), "invalid closed owner");
        const auto& hop = graph->root();
        check(hop.function.origin == &relay && !hop.arguments.declaring.empty() && hop.arguments.method.empty() &&
              hop.enum_slots.size() == 3 && hop.enum_slots[0].definition == local->enum_slots[0].definition &&
              next(hop).enum_slots == local->enum_slots, "TypeRef and TypeDef did not converge");
        ++owners;
    }
    check(owners == 1, "missing closed owner");
    const auto& one = next(*alpha);
    const auto& two = next(*beta);
    check(one.enum_slots == left->enum_slots && two.enum_slots == right->enum_slots &&
          !typed::valid_linked_closed_call(*alpha, first_call(*alpha), two) &&
          !typed::valid_linked_closed_call(*beta, first_call(*beta), one), "swapped overload accepted");
    LinkedFunction altered;
    copy_closure(altered, one);
    altered.enum_slots.front().definition = b;
    check(!typed::valid_linked_closed_call(*alpha, first_call(*alpha), altered), "altered edge accepted");
    const auto& crossing = next(*forwarded);
    for (const auto* body : {forwarded, &crossing}) {
        const auto& slots = body->enum_slots;
        check(slots.size() >= 4 && slots[0].definition == b && slots[1].definition == a &&
              slots[2].definition == b && slots[3].definition == b, "mixed scope mismatch");
    }
    check(local_only->enum_slots.size() == 1 && local_only->enum_slots.front().position == 2 &&
          local_only->function.locals == std::vector<typed::Type>{{typed::Kind::I32, 5}},
          "local-only byte enum projection");
    copy_closure(altered, *local_only);
    altered.function.locals.front() = {typed::Kind::I32, 4};
    check(!typed::valid_linked_closure(altered), "changed enum signedness accepted");
    const auto rejected = reject_substitutions(*left, b) + reject_substitutions(*right, a) +
        reject_substitutions(*left, c);

    // Projection must reject raw valuetypes without permission to keep their
    // declaration. Bad late slots cannot publish an earlier partial result.
    const auto& fn = left->function;
    const auto& method = *fn.method;
    const auto* data = fn.origin->bytes.data() + method.signature_offset;
    std::vector<uint8_t> blob(data, data + method.signature_size);
    typed::LinkedSignature original;
    original.result = 0xfd;
    auto sentinel = left->enum_slots;
    check(!typed::linked_closed_signature(blob, left->arguments, original) && original.result == 0xfd,
          "raw named signature accepted");
    blob.back() = 0x1c;
    check(!typed::linked_closed_signature(*left->module, *left->bindings, blob, left->arguments, original, sentinel) &&
          original.result == 0xfd && sentinel == left->enum_slots, "partial projection published");
    std::cout << "enum_graphs=" << graphs.size() << " owners=" << owners << " isolated=" << isolated
              << " tags=8 slot_rejections=" << rejected
              << " swapped_edges=3 broken_enum=1 rejected_structs=" << denied << '\n';
}

}  // namespace

int main(int argc, char** argv) try {
    if (argc == 3) verify_framework(argv[1], argv[2]);
    else {
        check(argc <= 2, "unexpected graph argument");
        verify(argc == 2 ? argv[1] : "normal");
    }
    return 0;
} catch (const metadata::ParseError& e) {
    std::cerr << e.reason << " status=" << e.status << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "unexpected enum frame failure\n";
    return 1;
}
