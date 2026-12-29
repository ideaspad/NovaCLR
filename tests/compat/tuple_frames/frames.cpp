#include "ir/program.h"
#include "metadata/image.h"
#include "vm/managed_calls.h"
#include "vm/typed/frame_map.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"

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

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

metadata::Image read_image(const char* path) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
    check(!file.bad() && !bytes.empty(), "cannot read fixture");
    return metadata::parse_image(bytes.data(), bytes.size());
}

const typed::Instruction& first_call(const typed::LinkedFunction& root) {
    for (const auto& ins : root.function.code) {
        if (ins.op == 0x28) return ins;
    }
    throw std::runtime_error("missing call in relay");
}

const typed::LinkedFunction& callee(const typed::LinkedFunction& root) {
    const auto* value = root.edges.at(first_call(root).il).target;
    check(value != nullptr, "missing target in relay");
    return *value;
}

void inspect(const typed::LinkedFunction& body, const metadata::Image& image, const metadata::Image& source,
             bool method, uint8_t tag_value) {
    const auto& fn = body.function;
    const auto& args = body.arguments;
    const auto& tags = method ? args.method : args.declaring;
    const auto tuple = typed::linked_record_type(tag_value);
    check(fn.origin == &image && typed::valid_linked_closure(body), "invalid tuple closure");
    check(fn.frame_map && fn.frame_map->belongs_to(image, fn, &body) &&
          !fn.frame_map->belongs_to(source, fn, &body), "invalid map ownership");
    check(tags.size() == 1 && tags.front() == tag_value && tuple.kind == typed::Kind::ValueTuple &&
          (method ? args.declaring : args.method).empty() && args.enum_types.size() == 1 &&
          args.enum_types.front().image == &source && args.enum_token(0) >> 24 == 1,
          "lost TypeRef origin, variable scope or arity");
    check(fn.signature.result == tuple && body.slots.result == tags.front() &&
          fn.signature.parameters == std::vector<typed::Type>{tuple, tuple, {typed::Kind::I32}} &&
          body.slots.parameters == std::vector<uint8_t>{tags.front(), tags.front(), 8},
          "incorrect tuple signature");
    for (const auto local : fn.locals) check(local == tuple, "tuple local lost its arity");

    // Reconstruct only the immutable fields consumed by the two validators.
    typed::LinkedFunction bad;
    bad.function.origin = fn.origin;
    bad.function.owner = fn.owner;
    bad.function.method = fn.method;
    bad.function.signature = fn.signature;
    bad.function.locals = fn.locals;
    bad.arguments = args;
    bad.bindings = body.bindings;
    bad.module = body.module;
    bad.slots = body.slots;
    const auto valid = [&] { return typed::valid_linked_closure(bad); };
    const auto belongs = [&] { return fn.frame_map->belongs_to(image, bad.function, &bad); };
    check(valid() && belongs(), "invalid test control");
    bad.arguments.enum_types.clear();
    check(!valid() && !belongs(), "missing tuple origin accepted");
    bad.arguments = args;
    bad.arguments.enum_types.front().image = &image;
    check(!valid() && !belongs(), "foreign tuple RID accepted");
    bad.arguments = args;
    auto& tag = (method ? bad.arguments.method : bad.arguments.declaring).front();
    tag = typed::linked_int_pair;
    check(!valid() && !belongs(), "pair aliases tuple");
    tag = tags.front() == 0xf7 ? 0xf1 : 0xf7;
    check(!valid() && !belongs(), "wrong tuple arity accepted");
    if (metadata::record_shape::is_tuple(tag_value)) {
        tag = tag_value == 0xd1 ? 0xd4 : 0xd1;
        check(!valid() && !belongs(), "mixed tuple element order lost");
    }
    tag = tags.front();
    bad.slots.result = typed::linked_int_pair;
    check(!valid(), "altered return tag accepted");
    bad.slots = body.slots;
    bad.slots.parameters.front() = typed::linked_int_pair;
    check(!valid(), "altered parameter tag accepted");
    bad.slots = body.slots;
    check(valid() && belongs(), "control did not recover");
}

// Retain the actual call and field metadata. Change only one decoded
// operation at a time and require the verifier to reject at that IL offset.
void verify_item_address(const typed::Module& source, const metadata::Image& relay,
                         const metadata::Image& leaf, const metadata::Image& shadow) {
    const auto& caller = source.image;
    const metadata::Method* method = nullptr;
    check(metadata::resolve_method(caller, "Transfer.Entry", "Reuse", "i32(i32)", method) == 0 && method,
          "missing tuple copy entry");
    typed::ModuleIndex index;
    const auto plan = index.compile(caller, *method, {&caller, &relay, &leaf, &shadow});
    const auto& original = plan.methods.at(method->token);
    size_t rejected = 0;
    for (size_t i = 0; i < original.code.size(); ++i) {
        const auto op = original.code[i].op;
        if (op != 0x7c && op != 0x4a && op != 0x54) continue;
        auto wrong = original;
        auto& instruction = wrong.code[i];
        if (op == 0x7c) instruction.is_volatile = true;
        else instruction.op = op == 0x4a ? 0x47 : 0x52;
        try {
            typed::verify(source, plan, wrong);
            check(false, "invalid tuple field access accepted");
        } catch (const novaclr::ir::Error& error) {
            check(error.status == 3 && error.token == method->token && error.il_offset == instruction.il,
                  "incorrect tuple field error location");
            ++rejected;
        }
    }
    check(rejected == 3, "expected ldflda, ldind.i4 and stind.i4");
    typed::verify(source, plan, original);
}

// Redirect an actual ldfld to a different tuple's field with exactly the
// same result kind. The field and its signature remain valid in isolation.
void verify_mixed_fields(const typed::Module& source, const metadata::Image& relay,
                         const metadata::Image& leaf, const metadata::Image& shadow) {
    const auto& caller = source.image;
    const metadata::Method* method = nullptr;
    check(metadata::resolve_method(caller, "Transfer.Entry", "Across", "i32(i32)", method) == 0 && method,
          "missing mixed field entry");
    typed::ModuleIndex index;
    const auto plan = index.compile(caller, *method, {&caller, &relay, &leaf, &shadow});
    const auto& original = plan.methods.at(method->token);
    unsigned kinds = 0;
    for (size_t i = 0; i < original.code.size(); ++i) {
        const auto& input = original.code[i];
        if (input.op != 0x7b) continue;
        const auto& field = plan.calls.at(input.operand);
        if (field.builtin != typed::Builtin::ValueTupleField) continue;
        for (const auto& entry : plan.calls) {
            const auto& other = entry.second;
            if (other.builtin != field.builtin || field.owner == other.owner ||
                field.signature.result != other.signature.result) continue;
            auto wrong = original;
            wrong.code[i].operand = entry.first;
            try {
                typed::verify(source, plan, wrong);
                check(false, "wrong mixed receiver accepted");
            } catch (const novaclr::ir::Error& error) {
                check(error.status == 3 && error.token == method->token && error.il_offset == input.il,
                      "incorrect mixed receiver rejection");
                kinds |= field.signature.result.kind == typed::Kind::I32 ? 1u : 2u;
            }
        }
    }
    check(kinds == 3, "missing mixed field width");
    typed::verify(source, plan, original);
}

// Changing only the indirect opcode must never turn an interior Int64
// into a native integer, Double or Int32. Keep the valid plan for replay.
void verify_nested_address(const typed::Module& source, const metadata::Image& relay,
                           const metadata::Image& leaf, const metadata::Image& shadow) {
    const auto& caller = source.image;
    const metadata::Method* method = nullptr;
    check(metadata::resolve_method(caller, "Transfer.Entry", "NestedRewrite", "i32(i32)", method) == 0 && method,
          "missing nested edit entry");
    typed::ModuleIndex index;
    const auto plan = index.compile(caller, *method, {&caller, &relay, &leaf, &shadow});
    const auto& original = plan.methods.at(method->token);
    unsigned seen = 0;
    unsigned rejected = 0;
    for (size_t i = 0; i < original.code.size(); ++i) {
        const auto op = original.code[i].op;
        const auto refuse = [&](uint16_t replacement) {
            auto wrong = original;
            auto& changed = wrong.code[i];
            if (replacement == op) changed.is_volatile = true;
            else changed.op = replacement;
            try {
                typed::verify(source, plan, wrong);
                check(false, "invalid nested address accepted");
            } catch (const novaclr::ir::Error& error) {
                check(error.status == 3 && error.token == method->token && error.il_offset == changed.il,
                      "incorrect nested address rejection");
                ++rejected;
            }
        };
        switch (op) {
        case 0x7c: seen |= 1; refuse(0x7c); break;
        case 0x4a: seen |= 2; refuse(0x4c); break;
        case 0x54: seen |= 4; refuse(0x55); break;
        case 0x4c: seen |= 8; refuse(0x4a); refuse(0x4f); refuse(0x4d); break;
        case 0x55: seen |= 16; refuse(0x54); refuse(0x57); refuse(0xdf); break;
        default: break;
        }
    }
    check(seen == 31, "missing nested ldflda or indirect width");
    typed::verify(source, plan, original);
    std::cout << "nested_address_rejections=" << rejected << '\n';
}

void verify() {
    const auto caller = read_image("Caller.dll");
    const auto relay = read_image("Relay.dll");
    const auto leaf = read_image("Leaf.dll");
    const auto shadow = read_image("Shadow.dll");
    novaclr::vm::ManagedCalls bindings({&caller, &relay, &leaf, &shadow});
    const typed::Module source(caller);
    const typed::Module middle(relay);
    verify_item_address(source, relay, leaf, shadow);
    verify_mixed_fields(source, relay, leaf, shadow);
    verify_nested_address(source, relay, leaf, shadow);
    for (uint32_t rid = 1; rid <= middle.tables.count(1); ++rid) {
        const auto name = middle.tables.string(middle.tables.get(1, rid, 1));
        check(name.substr(0, 10) != "ValueTuple", "relay contains a concrete tuple TypeRef");
    }
    const auto& tables = source.tables;
    std::vector<std::shared_ptr<const typed::LinkedGraph>> graphs;
    for (uint32_t rid = 1; rid <= tables.count(10); ++rid) {
        if (tables.string(tables.get(10, rid, 1)) != "Through") continue;
        const auto token = 0x0a000000u | rid;
        const auto graph = bindings.bind_typed(caller, source.pe, tables, token);
        const typed::Function entry;
        check(graph && graph->matches(&bindings, caller, token, entry) &&
              !graph->matches(&bindings, relay, token, entry), "incorrect origin");
        const auto& root = graph->root();
        const auto arity = typed::linked_tuple_arity(root.slots.result);
        check(arity == 2 || arity == 7, "unexpected arity");
        inspect(root, relay, caller, false, root.slots.result);
        const auto& target = callee(root);
        inspect(target, leaf, caller, true, root.slots.result);
        check(typed::valid_linked_closed_call(root, first_call(root), target), "invalid relay edge");
        graphs.push_back(graph);
    }
    check(graphs.size() == 8, "expected eight Through closures");
    unsigned swaps = 0;
    for (const auto& first : graphs) {
        const auto& root = first->root();
        const auto& a = callee(root);
        for (const auto& second : graphs) {
            if (first == second) continue;
            const auto& b = callee(second->root());
            check(a.function.method == b.function.method && a.slots.result != b.slots.result &&
                  !typed::valid_linked_closed_call(root, first_call(root), b) &&
                  !a.function.frame_map->belongs_to(leaf, b.function, &b), "swapped closures accepted");
            ++swaps;
        }
    }

    size_t rejected = 0;
    for (uint32_t rid = 1; rid <= tables.count(43); ++rid) {
        const auto owner = tables.get(43, rid, 0);
        if (!(owner & 1) || tables.string(tables.get(10, owner >> 1, 1)) != "Count") continue;
        try {
            bindings.bind_typed(caller, source.pe, tables, 0x2b000000u | rid);
            check(false, "unverified tuple accepted");
        } catch (const metadata::ParseError& e) {
            check(e.status == 5, "wrong unsupported tuple status");
            ++rejected;
        }
    }
    check(rejected == 11, "missing negative MethodSpecs");
    for (uint8_t tag = 0xd0; tag <= 0xf8; ++tag) {
        typed::LinkedSignature sentinel;
        sentinel.result = 0xff;
        check(!typed::linked_signature({0x10, 1, 0, 0x1e, 0}, tag, false, sentinel) &&
              !typed::linked_signature({0, 0, tag}, 0, true, sentinel) &&
              sentinel.result == 0xff, "private tuple tag accepted as CLI input");
    }
    std::cout << "tuple closures=" << graphs.size() * 2 << " swapped_edges=" << swaps
              << " swapped_maps=" << swaps << " field_rejections=3 mixed_widths=2 invalid_specs=" << rejected << '\n';
}

}  // namespace

int main() try {
    verify();
    return 0;
} catch (const novaclr::ir::Error& e) {
    std::cerr << e.reason << " status=" << e.status << " il=" << e.il_offset << '\n';
    return 1;
} catch (const metadata::ParseError& e) {
    std::cerr << e.reason << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "unexpected frame test failure\n";
    return 1;
}
