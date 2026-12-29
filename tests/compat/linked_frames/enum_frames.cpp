#include "metadata/image.h"
#include "metadata/linked_generic.h"
#include "metadata/member_ref.h"
#include "vm/managed_calls.h"
#include "vm/typed/frame_map.h"
#include "vm/typed/linked_scalar.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

namespace typed = novaclr::vm::typed;
namespace metadata = novaclr::metadata;

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

metadata::Image load(const char* path, std::string_view name) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
    check(!file.bad() && !bytes.empty(), "cannot read frame fixture");
    auto image = metadata::parse_image(bytes.data(), bytes.size());
    check(image.assembly_name == name, "wrong fixture assembly");
    return image;
}

uint32_t entry(const typed::Module& gate, std::string_view name) {
    uint32_t token = 0;
    for (uint32_t rid = 1; rid <= gate.tables.count(10); ++rid) {
        metadata::MemberIdentity ref;
        const auto candidate = 0x0a000000u | rid;
        if (metadata::read_member_identity(gate.pe, gate.tables, candidate, ref) ||
            ref.type != "Linked.Bridge" || ref.name != name) continue;
        check(!token, "ambiguous bridge call");
        token = candidate;
    }
    check(token != 0, "no bridge call");
    return token;
}

struct Site {
    const typed::Instruction& instruction;
    const typed::LinkedFunction& body;
};

void compare(const typed::LinkedFunction& root, const Site& foreign, const Site& local,
             const metadata::Image& leaf, const metadata::Image& mirror, size_t slot) {
    const auto& a = foreign.body;
    const auto& b = local.body;
    check(a.function.method == b.function.method && &a != &b, "same-RID closures incorrectly shared");
    check(a.function.method->name == (slot ? "Return" : "Choose"), "unexpected generic body");
    for (const auto* body : {&a, &b}) {
        const auto& fn = body->function;
        check(fn.origin == &leaf && fn.frame_map && fn.frame_map->belongs_to(leaf, fn, body),
              "unowned frame map");
        check(fn.locals.size() == 1 && fn.locals.front() == typed::Type{typed::Kind::I32, 5} &&
              body->slots.result == 5 && fn.signature.result == typed::Type{typed::Kind::I32},
              "wrong enum local or result projection");
        const auto& types = body->arguments.enum_types;
        check(types.size() == 2, "lost generic argument scope");
        for (size_t i = 0; i < types.size(); ++i) {
            check(types[i].token == 0x02000005u &&
                  types[i].image == ((body == &a && i == slot) ? &mirror : &leaf),
                  "wrong enum definition image");
        }
    }
    check(!a.function.frame_map->belongs_to(leaf, b.function, &b) &&
          !b.function.frame_map->belongs_to(leaf, a.function, &a), "foreign frame map accepted");
    check(typed::valid_linked_closed_call(root, foreign.instruction, a) &&
          typed::valid_linked_closed_call(root, local.instruction, b), "original edge rejected");
    check(!typed::valid_linked_closed_call(root, foreign.instruction, b) &&
          !typed::valid_linked_closed_call(root, local.instruction, a), "swapped closure accepted");
}

Site call_at(const typed::LinkedFunction& body, size_t index) {
    for (const auto& ins : body.function.code) {
        if (ins.op != 0x28) continue;
        if (index != 0) {
            --index;
            continue;
        }
        const auto* target = body.edges.at(ins.il).target;
        check(target != nullptr, "missing forwarding edge");
        return {ins, *target};
    }
    throw std::runtime_error("missing forwarding call");
}

void verify_step(const typed::LinkedFunction& first, const typed::LinkedFunction& second,
                 const metadata::Image& destination, std::string_view method,
                 const metadata::Image& owner, const metadata::Image& argument) {
    const auto a = call_at(first, 0);
    const auto b = call_at(second, &first == &second ? 1 : 0);
    check(a.body.function.method == b.body.function.method && a.body.function.method->name == method &&
          &a.body != &b.body, "wrong forwarded generic declaration");
    for (const auto* target : {&a.body, &b.body}) {
        const auto& args = target->arguments;
        const bool direct = target == &a.body;
        check(target->function.origin == &destination && args.declaring.size() == 1 &&
              args.method.size() == 1 && args.enum_types.size() == 2 &&
              args.enum_types[0].image == (direct ? &owner : &argument) &&
              args.enum_types[1].image == (direct ? &argument : &owner) &&
              args.enum_token(0) == 0x02000005u && args.enum_token(1) == 0x02000005u,
              "forwarding lost the enum image or argument order");
        check(target->function.frame_map &&
              target->function.frame_map->belongs_to(destination, target->function, target),
              "unowned forwarding frame");
    }
    check(!a.body.function.frame_map->belongs_to(destination, b.body.function, &b.body) &&
          !b.body.function.frame_map->belongs_to(destination, a.body.function, &a.body),
          "interchanged forwarder frame maps accepted");
    check(typed::valid_linked_closed_call(first, a.instruction, a.body) &&
          typed::valid_linked_closed_call(second, b.instruction, b.body) &&
          !typed::valid_linked_closed_call(first, a.instruction, b.body) &&
          !typed::valid_linked_closed_call(second, b.instruction, a.body),
          "invalid forwarded closure replay");
}

void verify_inherited(const typed::LinkedFunction& root, const metadata::Image& leaf,
                      const metadata::Image& mirror, const metadata::Image& relay) {
    const auto a = call_at(root, 0);
    const auto b = call_at(root, 1);
    check(&a.body != &b.body && a.body.function.method == b.body.function.method &&
          a.body.function.method->type == "Linked.Root`4" && a.body.function.method->name == "Pick",
          "wrong inherited declaration");
    for (const auto* site : {&a, &b}) {
        const auto& target = site->body;
        const auto& args = target.arguments;
        const auto& types = args.enum_types;
        const auto* owner = site == &a ? &leaf : &mirror;
        check(target.function.origin == &leaf && args.declaring == std::vector<uint8_t>{5, 5, 6, 11} &&
              args.method == std::vector<uint8_t>{5} && types.size() == 5 &&
              !types[0].image && !types[0].token &&
              types[1].image == owner && types[1].token == 0x02000005u &&
              types[2].image == &relay && types[3].image == &leaf && types[3].token == 0x02000006u &&
              types[1] == types[4], "wrong inherited enum scope or order");
        const auto& other = site == &a ? b.body : a.body;
        check(target.function.frame_map &&
              target.function.frame_map->belongs_to(leaf, target.function, &target) &&
              !target.function.frame_map->belongs_to(leaf, other.function, &other),
              "inherited frame ownership");
        check(typed::valid_linked_closed_call(root, site->instruction, target) &&
              !typed::valid_linked_closed_call(root, site->instruction, other), "inherited call replay");
    }
}

void verify_pairs(novaclr::vm::ManagedCalls& bindings, const metadata::Image& bridge,
                  const metadata::Image& leaf, const metadata::Image& mirror) {
    const typed::Module source(bridge);
    const auto& tables = source.tables;
    for (const bool method : {false, true}) {
        const auto name = method ? "Rotate" : "Select";
        uint32_t token = 0;
        for (uint32_t rid = 1; rid <= tables.count(10); ++rid) {
            if (tables.string(tables.get(10, rid, 1)) != name) continue;
            check(!token, "ambiguous pair MemberRef");
            if (!method) token = 0x0a000000u | rid;
            else {
                for (uint32_t spec = 1; spec <= tables.count(43); ++spec) {
                    if (tables.get(43, spec, 0) != ((rid << 1) | 1u)) continue;
                    check(!token, "ambiguous pair MethodSpec");
                    token = 0x2b000000u | spec;
                }
            }
        }
        check(token, "missing pair call");
        const auto graph = bindings.bind_typed(bridge, source.pe, tables, token);
        const typed::Function caller;
        check(graph && graph->matches(&bindings, bridge, token, caller) &&
              !graph->matches(&bindings, mirror, token, caller), "foreign pair source accepted");
        const auto& body = graph->root();
        const auto& fn = body.function;
        const auto& args = body.arguments;
        const typed::Type pair{typed::Kind::IntPair};
        check(fn.origin == &leaf && fn.method->type == "Linked.Selection`1" && fn.method->name == name &&
              fn.signature.parameters == std::vector<typed::Type>{pair, pair, {typed::Kind::I32}} &&
              fn.signature.result == pair && fn.locals == std::vector<typed::Type>{pair} &&
              args.enum_types.size() == (method ? 2u : 1u) &&
              args.enum_types.back().image == &bridge && args.enum_types.back().token >> 24 == 1 &&
              args.declaring.size() == 1 && args.method.size() == (method ? 1u : 0u) &&
              (method ? args.method.front() : args.declaring.front()) == typed::linked_int_pair &&
              typed::valid_linked_closure(body), "invalid pair closure");
        check(fn.frame_map && fn.frame_map->belongs_to(leaf, fn, &body) &&
              !fn.frame_map->belongs_to(mirror, fn, &body) && graph->bytes() == fn.method->il_size &&
              graph->frame_bytes() == fn.frame_map->storage_bytes() && graph->frame_bytes() > 0,
              "pair frame owner or accounting");
        typed::LinkedFunction wrong;
        wrong.function.origin = fn.origin;
        wrong.function.method = fn.method;
        wrong.function.owner = fn.owner;
        wrong.arguments = args;
        check(fn.frame_map->belongs_to(leaf, wrong.function, &wrong), "pair ownership control");
        (method ? wrong.arguments.method : wrong.arguments.declaring).front() = 0x0a;
        check(!fn.frame_map->belongs_to(leaf, wrong.function, &wrong), "Int64 reused a pair frame");
    }
    size_t negatives = 0;
    for (uint32_t rid = 1; rid <= tables.count(10); ++rid) {
        if (tables.string(tables.get(10, rid, 1)) != "Tag") continue;
        try {
            bindings.bind_typed(bridge, source.pe, tables, 0x0a000000u | rid);
            check(false, "unsupported pair identity accepted");
        } catch (const metadata::ParseError& error) {
            check(error.status == 5 && std::string_view(error.reason) == "unsupported linked value argument",
                  "pair identity rejected at the wrong boundary");
            ++negatives;
        }
    }
    check(negatives == 2, "missing wrong pair calls");
    typed::LinkedSignature untrusted;
    check(!typed::linked_signature({0x10, 1, 0, 0x1e, 0}, typed::linked_int_pair, false, untrusted),
          "raw scalar signature accepted a private pair tag");
}

void verify_transfers(novaclr::vm::ManagedCalls& bindings, const metadata::Image& bridge,
                      const metadata::Image& relay, const metadata::Image& leaf, const metadata::Image& mirror,
                      bool inherited = false) {
    const typed::Module source(bridge);
    const auto& tables = source.tables;
    std::vector<std::shared_ptr<const typed::LinkedGraph>> graphs;
    const typed::LinkedFunction* long_key = nullptr;
    const typed::LinkedFunction* long_value = nullptr;
    const typed::LinkedFunction* long_pair = nullptr;
    const typed::LinkedFunction* ordered_leaf = nullptr;
    const typed::LinkedFunction* ordered_mirror = nullptr;
    unsigned ordered = 0;
    const auto key_tag = metadata::record_shape::pair_tag(10, 8);
    const auto value_tag = metadata::record_shape::pair_tag(8, 10);
    const auto both_tag = metadata::record_shape::pair_tag(10, 10);
    const typed::LinkedFunction* move = nullptr;
    const typed::LinkedFunction* other = nullptr;
    const typed::LinkedFunction* first = nullptr;
    const typed::LinkedFunction* second = nullptr;
    const auto visit = [&](uint32_t member, uint32_t token) {
        const auto name = tables.string(tables.get(10, member, 1));
        if (name != "Move" && name != "Mirror" && name != "Back" && name != "Same") return;
        if (metadata::read_linked_generic_ref(source.pe, tables, token).type != "Linked.Shift`1") return;
        graphs.push_back(bindings.bind_typed(bridge, source.pe, tables, token));
        const auto& graph = graphs.back();
        check(graph && graph->root().function.origin == &relay, "missing pair forwarding body");
        const auto& root = graph->root();
        const auto site = call_at(root, 0);
        const auto& leaf_body = site.body;
        const auto& args = root.arguments;
        const auto& target = leaf_body.arguments;
        const auto* destination = name == "Mirror" ? &mirror : &leaf;
        check(leaf_body.function.origin == destination &&
              leaf_body.function.method->name == (name == "Back" ? "Restore" : "Transfer") &&
              args.declaring.size() == 1 && args.method.size() == (name == "Same" ? 0u : 1u) &&
              target.method.size() == 1 && target.enum_types.size() == target.declaring.size() + 1 &&
              args.enum_types.size() == args.declaring.size() + args.method.size() &&
              typed::valid_linked_closed_call(root, site.instruction, leaf_body), "wrong pair forwarding target");
        const auto index = name == "Back" ? 1u : 0u;
        const auto origin = args.enum_types[index];
        const auto returned = (index ? args.method : args.declaring).front();
        const auto pair = typed::linked_record_type(returned);
        check(origin.image == &bridge && origin.token >> 24 == 1 && metadata::record_shape::is_pair(returned) &&
              root.function.signature.result == pair && leaf_body.function.signature.result == pair &&
              root.slots.result == returned && leaf_body.slots.result == returned &&
              target.method == args.declaring && target.enum_types.back() == args.enum_types[0],
              "pair scope lost on substitution");
        const auto& owner = name == "Same" ? args.declaring : args.method;
        size_t extra_frames = 0;
        size_t extra_il = 0;
        if (inherited) {
            const auto& types = target.enum_types;
            const auto tag = owner.front();
            check(leaf_body.function.method->type == "Linked.InheritedTurn`4" &&
                  target.declaring == std::vector<uint8_t>{11, tag, 5, tag} &&
                  types[0] == typed::LinkedEnum{destination, 0x02000006u} &&
                  types[2] == typed::LinkedEnum{destination, 0x02000005u} &&
                  types[1] == args.enum_types.back() && types[3] == types[1],
                  "wrong inherited pair owner or edge constant");
            const auto last = call_at(leaf_body, 0);
            const auto& final = last.body;
            const auto& stamp = index ? args.enum_types.front() : args.enum_types.back();
            const auto& fn = final.function;
            check(fn.origin == destination && fn.method->type == "Linked.Finish`1" && fn.method->name == "Pick" &&
                  final.arguments.declaring == std::vector<uint8_t>{returned} &&
                  final.arguments.method == (index ? args.declaring : owner) &&
                  final.arguments.enum_types == std::vector<typed::LinkedEnum>{origin, stamp} &&
                  fn.signature.result == pair && fn.locals == std::vector<typed::Type>{pair} &&
                  typed::valid_linked_closure(final) &&
                  typed::valid_linked_closed_call(leaf_body, last.instruction, final) &&
                  fn.frame_map && fn.frame_map->belongs_to(*destination, fn, &final),
                  "lost pair scope on return through inherited call");
            extra_frames = fn.frame_map->storage_bytes();
            extra_il = fn.method->il_size;
        } else {
            check(target.declaring == owner && target.enum_types[0] == args.enum_types.back(),
                  "wrong direct pair owner");
        }
        check(root.function.frame_map && leaf_body.function.frame_map &&
              root.function.frame_map->belongs_to(relay, root.function, &root) &&
              leaf_body.function.frame_map->belongs_to(*destination, leaf_body.function, &leaf_body) &&
              graph->frame_bytes() == root.function.frame_map->storage_bytes() +
                                      leaf_body.function.frame_map->storage_bytes() + extra_frames &&
              graph->bytes() == root.function.method->il_size + leaf_body.function.method->il_size + extra_il,
              "wrong forwarding graph charge");
        if (returned != typed::linked_int_pair) {
            if (name == "Same") {
                if (returned == key_tag) long_key = &root;
                else if (returned == value_tag) long_value = &root;
                else if (returned == both_tag) long_pair = &root;
                else check(false, "unknown pair layout");
            } else {
                if (name == "Move") ordered_leaf = &root;
                if (name == "Mirror") ordered_mirror = &root;
                check((name == "Move" || name == "Back" || name == "Mirror") &&
                      args.declaring.front() == key_tag && args.method.front() == value_tag &&
                      args.enum_types[0] == args.enum_types[1] &&
                      root.function.signature.parameters.at(2) ==
                          typed::linked_record_type(index ? key_tag : value_tag), "wrong mixed argument order");
                ++ordered;
            }
            return;
        }
        if (name == "Mirror") other = &root;
        if (name != "Move") return;
        if (args.method.front() == 8) move = &root;
        if (args.enum_types[1].image == &leaf) first = &root;
        if (args.enum_types[1].image == &mirror) second = &root;
    };
    for (uint32_t rid = 1; rid <= tables.count(10); ++rid) {
        if (tables.string(tables.get(10, rid, 1)) == "Same") visit(rid, 0x0a000000u | rid);
    }
    for (uint32_t rid = 1; rid <= tables.count(43); ++rid) {
        const auto coded = tables.get(43, rid, 0);
        if (coded & 1u) visit(coded >> 1, 0x2b000000u | rid);
    }
    check(graphs.size() == 13 && move && other && first && second && long_key && long_value && long_pair &&
          ordered == 3 && ordered_leaf && ordered_mirror, "incomplete pair forwarding matrix");
    const auto reject = [](const typed::LinkedFunction& a, const typed::LinkedFunction& b) {
        const auto left = call_at(a, 0);
        const auto right = call_at(b, 0);
        check(left.body.function.method->token == right.body.function.method->token &&
              !typed::valid_linked_closed_call(a, left.instruction, right.body) &&
              !typed::valid_linked_closed_call(b, right.instruction, left.body) &&
              !left.body.function.frame_map->belongs_to(*right.body.function.origin,
                                                          right.body.function, &right.body),
              "swapped pair target or frame accepted");
    };
    check(long_key->function.method == long_value->function.method &&
          long_key->arguments.enum_types == long_value->arguments.enum_types &&
          !long_key->function.frame_map->belongs_to(relay, long_value->function, long_value),
          "reversed fields reused the same frame");
    reject(*ordered_leaf, *ordered_mirror);
    reject(*long_key, *long_value);
    reject(*long_value, *long_pair);
    reject(*move, *other);
    reject(*first, *second);
    if (inherited) {
        reject(call_at(*ordered_leaf, 0).body, call_at(*ordered_mirror, 0).body);
        reject(call_at(*long_key, 0).body, call_at(*long_value, 0).body);
        reject(call_at(*long_value, 0).body, call_at(*long_pair, 0).body);
        reject(call_at(*move, 0).body, call_at(*other, 0).body);
        reject(call_at(*first, 0).body, call_at(*second, 0).body);
    }
}

void verify_record_body(const typed::LinkedFunction& body, const metadata::Image& leaf, uint8_t tag) {
    const auto& fn = body.function;
    const auto pair = typed::linked_record_type(tag);
    const auto& slots = body.slots;
    check(fn.origin == &leaf && fn.signature.result == pair &&
          fn.signature.parameters.size() >= 2 && fn.signature.parameters[0] == pair &&
          fn.signature.parameters[1] == pair && fn.locals == std::vector<typed::Type>{pair} &&
          slots.result == tag && slots.parameters.size() >= 2 &&
          slots.parameters[0] == tag && slots.parameters[1] == tag &&
          typed::valid_linked_closure(body) &&
          fn.frame_map && fn.frame_map->belongs_to(leaf, fn, &body), "wrong explicit pair projection");
    const auto& method = *fn.method;
    const auto* begin = leaf.bytes.data() + method.signature_offset;
    const std::vector<uint8_t> bytes(begin, begin + method.signature_size);
    typed::LinkedSignature raw;
    raw.result = 0x55;
    std::vector<typed::Type> locals{{typed::Kind::I32}};
    check(!typed::linked_closed_signature(bytes, body.arguments, raw) && raw.result == 0x55 &&
          !typed::linked_locals(*body.module, method, body.arguments.declaring, body.arguments.method, locals) &&
          locals == std::vector<typed::Type>{{typed::Kind::I32}}, "raw signature accepted a named record");
}

void verify_records(char** argv) {
    const auto bridge = load(argv[2], "FrameBridge");
    const auto leaf = load(argv[3], "FrameLeaf");
    const auto runtime = load(argv[4], "System.Runtime");
    const auto core = load(argv[5], "System.Private.CoreLib");
    novaclr::vm::ManagedCalls bindings({&bridge, &leaf, &runtime, &core});
    const typed::Module source(bridge);
    const auto& tables = source.tables;
    size_t fixed = 0, routed = 0, rejected = 0;
    std::shared_ptr<const typed::LinkedGraph> key_graph, value_graph;
    const auto verify = [&](uint32_t member, uint32_t token) {
        const auto name = tables.string(tables.get(10, member, 1));
        if (name != "Route" && name != "Fixed") return;
        if (metadata::read_linked_generic_ref(source.pe, tables, token).type != "Linked.RecordPipe`2") return;
        std::shared_ptr<const typed::LinkedGraph> graph;
        try {
            graph = bindings.bind_typed(bridge, source.pe, tables, token);
        } catch (const metadata::ParseError& error) {
            check(name == "Route" && error.status == 5 &&
                  std::string_view(error.reason) == "unsupported closed dependency signature",
                  "explicit record rejected at the wrong boundary");
            ++rejected;
            return;
        }
        check(graph != nullptr, "missing explicit record graph");
        const auto& root = graph->root();
        uint8_t tag = typed::linked_int_pair;
        if (name == "Route") {
            const auto& args = root.arguments;
            check(args.declaring.size() == 2 && args.declaring[1] == 6 && args.method.size() == 2 &&
                  args.method.front() == 5 && args.enum_types.empty(), "wrong explicit pair arguments");
            const auto key = args.declaring.front(), value = args.method[1];
            tag = metadata::record_shape::pair_tag(key, value);
            check(tag != 0, "non-integral pair elements accepted");
            if (key == 10 && value == 8) key_graph = graph;
            if (key == 8 && value == 10) value_graph = graph;
        }
        verify_record_body(root, leaf, tag);
        size_t frames = root.function.frame_map->storage_bytes();
        size_t bytes = root.function.method->il_size;
        if (name == "Route") {
            const auto call = call_at(root, 0);
            const auto& end = call.body;
            verify_record_body(end, leaf, tag);
            check(end.arguments.declaring.front() == root.arguments.method[1] &&
                  end.arguments.method.at(1) == root.arguments.declaring.front(), "record field order lost");
            check(end.function.method->name == "Finish" && end.function.method->type == "Linked.RecordEnd`2" &&
                  typed::valid_linked_closed_call(root, call.instruction, end),
                  "wrong nested explicit record call");
            frames += end.function.frame_map->storage_bytes();
            bytes += end.function.method->il_size;
            ++routed;
        } else {
            ++fixed;
        }
        check(graph->frame_bytes() == frames && graph->bytes() == bytes, "wrong explicit record graph charge");
    };
    for (uint32_t rid = 1; rid <= tables.count(10); ++rid) {
        if (tables.string(tables.get(10, rid, 1)) == "Fixed") verify(rid, 0x0a000000u | rid);
    }
    for (uint32_t rid = 1; rid <= tables.count(43); ++rid) {
        const auto coded = tables.get(43, rid, 0);
        if (coded & 1u) verify(coded >> 1, 0x2b000000u | rid);
    }
    check(fixed == 1 && routed == 4 && rejected == 4 && key_graph && value_graph, "incomplete explicit record matrix");
    const auto& a = key_graph->root();
    const auto& b = value_graph->root();
    const auto left = call_at(a, 0);
    const auto right = call_at(b, 0);
    check(a.function.method == b.function.method &&
          !a.function.frame_map->belongs_to(leaf, b.function, &b) &&
          !typed::valid_linked_closed_call(a, left.instruction, right.body) &&
          !typed::valid_linked_closed_call(b, right.instruction, left.body) &&
          !left.body.function.frame_map->belongs_to(leaf, right.body.function, &right.body),
          "ordered record call accepted reversed fields");
}

}  // namespace

int main(int argc, char** argv) try {
    if (argc == 6 && std::string_view(argv[1]) == "--records") {
        verify_records(argv);
        std::cout << "explicit_records=5 frames=9 rejected=4\n";
        return 0;
    }
    const bool inherited = argc == 7 && std::string_view(argv[6]) == "--hierarchy";
    const bool transferred = argc == 7 && std::string_view(argv[6]) == "--inherited-transfer";
    check(argc == 6 || inherited || transferred, "expected gate, leaf, mirror, bridge and relay paths");
    const auto gate = load(argv[1], "FrameGate");
    const auto leaf = load(argv[2], "FrameLeaf");
    const auto mirror = load(argv[3], "FrameMirror");
    const auto bridge = load(argv[4], "FrameBridge");
    const auto relay = load(argv[5], "FrameRelay");
    const typed::Module middle(relay);
    for (uint32_t rid = 1; rid <= middle.tables.count(1); ++rid) {
        const auto name = middle.tables.string(middle.tables.get(1, rid, 1));
        check(name != "Narrow" && name != "KeyValuePair`2", "unexpected concrete forwarded TypeRef");
    }
    const typed::Module source(gate);
    novaclr::vm::ManagedCalls bindings({&gate, &leaf, &mirror, &bridge, &relay});
    if (transferred) {
        verify_transfers(bindings, bridge, relay, leaf, mirror, true);
        std::cout << "inherited_transfers=13 frames_per_graph=3\n";
        return 0;
    }
    if (inherited) {
        const auto graph = bindings.bind_typed(gate, source.pe, source.tables, entry(source, "Inherited"));
        check(graph && graph->root().function.origin == &bridge, "missing inherited graph");
        verify_inherited(graph->root(), leaf, mirror, relay);
        verify_pairs(bindings, bridge, leaf, mirror);
        verify_transfers(bindings, bridge, relay, leaf, mirror);
        std::cout << "inherited=2 rejected_maps=2 rejected_edges=2 pair_frames=2 transfers=13\n";
        return 0;
    }
    const auto graph = bindings.bind_typed(gate, source.pe, source.tables, entry(source, "ReturnPath"));
    check(graph && graph->root().function.origin == &bridge, "missing bridge graph");
    const auto& root = graph->root();
    std::vector<Site> sites;
    for (const auto& ins : root.function.code) {
        if (ins.op != 0x28) continue;
        const auto& edge = root.edges.at(ins.il);
        check(edge.target != nullptr, "missing generic target");
        sites.push_back({ins, *edge.target});
    }
    check(sites.size() == 4, "unexpected ReturnPath call count");
    compare(root, sites[0], sites[2], leaf, mirror, 1);
    compare(root, sites[1], sites[3], leaf, mirror, 0);
    const auto forwarded = bindings.bind_typed(gate, source.pe, source.tables, entry(source, "ForwardMixed"));
    check(forwarded && forwarded->root().function.origin == &bridge, "missing enum forwarder");
    const auto& caller = forwarded->root();
    verify_step(caller, caller, relay, "Forward", leaf, mirror);
    const auto& first = call_at(caller, 0).body;
    const auto& second = call_at(caller, 1).body;
    verify_step(first, second, relay, "Reverse", mirror, leaf);
    verify_step(call_at(first, 0).body, call_at(second, 0).body, leaf, "Take", mirror, leaf);
    std::cout << "closures=10 rejected_maps=10 rejected_edges=10\n";
    return 0;
} catch (const metadata::ParseError& error) {
    std::cerr << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "unexpected linked frame failure\n";
    return 1;
}
