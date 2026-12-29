// Run against the same pinned CoreLib as char_categories.py.
#include "vm/typed/linked_span.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

using namespace novaclr::vm::typed;
namespace md = novaclr::metadata;

namespace {
void check(bool ok) {
    if (!ok) throw std::runtime_error("invalid UnicodeCategory projection");
}

void frame(const Module& module, const Method& method, LinkedFunction& body) {
    auto& fn = body.function;
    body.module = &module;
    body.scope.image = fn.origin = &module.image;
    body.scope.entry = method.token;
    fn.method = &method;
    fn.owner = module.owners.at(method.token);
    check(linked_span_signature(module, method, body.slots));
    if (method.local_count) check(linked_span_locals(module, method, fn.locals));
    fn.signature = body.slots.signature;
    decode(module, fn);
    check(valid_linked_internal(body));
}

unsigned check_edge(const Module& module) {
    LinkedFunction outer, leaf;
    frame(module, module.image.methods.at(0x3389 - 1), outer);
    frame(module, module.image.methods.at(0x338e - 1), leaf);
    const auto& code = outer.function.code;
    const auto call = std::find_if(code.begin(), code.end(), [](const auto& ins) {
        return ins.op == 0x28 && ins.il == 1;
    });
    check(call != code.end() && call->operand == leaf.scope.entry);
    auto& edge = outer.edges[call->il];
    edge.target = &leaf;
    edge.signature = leaf.function.signature;
    check(valid_linked_internal_call(outer, *call, edge));
    verify_linked(outer);

    // The enum and an Int32 have the same stack width. Recheck the actual
    // method, return tag, argument, declaring owner and local on every edge.
    unsigned rejected = 0;
    auto mutate = [&](auto& slot, auto invalid) {
        const auto original = slot;
        slot = invalid;
        check(!valid_linked_internal_call(outer, *call, edge));
        slot = original;
        check(valid_linked_internal_call(outer, *call, edge));
        ++rejected;
    };
    mutate(leaf.slots.result, uint8_t{8});
    mutate(leaf.slots.parameters.at(0), uint8_t{3});
    mutate(leaf.scope.entry, outer.scope.entry);
    mutate(leaf.function.owner, uint32_t{0});
    mutate(leaf.function.locals.at(0), Type{Kind::CharAddress});
    mutate(leaf.function.signature.result, Type{Kind::Decimal});
    mutate(leaf.arguments.method, std::vector<uint8_t>{8});
    mutate(edge.target, &outer);
    verify_linked(outer);
    return rejected;
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 2);
    std::ifstream input(argv[1], std::ios::binary);
    check(input.good());
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)), {});
    auto image = md::parse_image(bytes.data(), bytes.size());
    Module module(image);
    const auto& tables = module.tables;
    const auto value = tables.get(2, 0x2fa, 4);
    const auto storage = tables.blob(tables.get(4, value, 2));
    check(tables.string(tables.get(4, value, 1)) == "value__" && storage.size == 2);
    unsigned rejected = 0;
    for (const auto rid : {0x3389u, 0x338eu}) {
        const auto& method = image.methods.at(rid - 1);
        check(method.signature_size == 6);
        auto valid = [&] {
            LinkedSignature slots;
            check(linked_span_signature(module, method, slots) && slots.result == 0x11 &&
                  slots.signature.result == Type{Kind::I32} && slots.parameters.size() == 1 &&
                  slots.parameters.front() == (rid == 0x3389 ? 3 : 9));
        };
        auto refuse = [&] {
            LinkedSignature slots;
            slots.result = 0x7f;
            check(!linked_span_signature(module, method, slots) && slots.result == 0x7f);
            ++rejected;
        };
        valid();
        const auto offset = method.signature_offset;
        for (auto pos : {size_t(offset + 2), size_t(offset + 4), size_t(offset + 5), storage.offset + 1}) {
            image.bytes.at(pos) ^= 1;
            refuse();
            image.bytes.at(pos) ^= 1;
            valid();
        }
        image.assembly_name = "Other";
        refuse();
        image.assembly_name = "System.Private.CoreLib";
        valid();
    }
    const auto altered = check_edge(module);
    std::cout << "PASS two enum result helpers, " << rejected << " metadata and "
              << altered << " edge refusals with recovery\n";
    return 0;
} catch (const md::ParseError& e) {
    std::cerr << e.reason << '\n';
    return 1;
} catch (const novaclr::ir::Error& e) {
    std::cerr << "unexpected IL error " << e.status << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
