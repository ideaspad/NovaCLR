// Pass the same CoreLib image as for char_predicates.py.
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
    if (!ok) throw std::runtime_error("invalid UnicodeCategory argument projection");
}

void load(const Module& module, uint32_t rid, LinkedFunction& body) {
    const auto& method = module.image.methods.at(rid - 1);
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

unsigned check_range(const Module& module) {
    LinkedFunction caller, range;
    load(module, 0xe37, caller);
    load(module, 0xe36, range);
    const auto& code = caller.function.code;
    const auto call = std::find_if(code.begin(), code.end(), [](const auto& ins) {
        return ins.op == 0x28 && ins.il == 3;
    });
    check(call != code.end() && call->operand == range.scope.entry);
    auto& edge = caller.edges[call->il];
    edge.target = &range;
    edge.signature = range.function.signature;
    check(valid_linked_internal_call(caller, *call, edge));
    verify_linked(caller);
    verify_linked(range);
    unsigned rejected = 0;
    auto alter = [&](auto& slot, auto invalid) {
        const auto saved = slot;
        slot = invalid;
        check(!valid_linked_internal_call(caller, *call, edge));
        slot = saved;
        check(valid_linked_internal_call(caller, *call, edge));
        ++rejected;
    };
    for (size_t i = 0; i < 3; ++i) {
        alter(range.slots.parameters.at(i), uint8_t{8});
        alter(range.function.signature.parameters.at(i), Type{Kind::Decimal});
        alter(edge.signature.parameters.at(i), Type{Kind::I64});
    }
    alter(range.scope.entry, uint32_t{0x06000e35});  // public IsBetween(Char,Char,Char)
    alter(range.function.owner, uint32_t{0});
    alter(range.slots.result, uint8_t{8});
    alter(range.arguments.method, std::vector<uint8_t>{8});
    alter(edge.target, &caller);
    // A full substitution of Int32 slots must not bypass the definition check.
    range.slots.parameters.assign(3, 8);
    bool refused = false;
    try {
        verify_linked(range);
    } catch (const novaclr::ir::Error& error) {
        refused = error.status == 3;
    }
    check(refused);
    range.slots.parameters.assign(3, 0x11);
    verify_linked(range);
    verify_linked(caller);
    return rejected + 1;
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
    const auto first = tables.get(2, 0x2fa, 4);
    const auto storage = tables.blob(tables.get(4, first, 2));
    check(tables.string(tables.get(4, first, 1)) == "value__" && storage.size == 2);
    unsigned rejected = 0;
    for (const auto rid : {0xe37u, 0xe3fu, 0xe5du, 0xe3du, 0xe61u, 0xe67u, 0xe36u, 0xe1au}) {
        const auto& method = image.methods.at(rid - 1);
        const bool latin = rid == 0xe1a;
        const auto count = rid == 0xe36 ? 3u : 1u;
        check(method.signature_size == 3 + count * 3);
        auto valid = [&] {
            LinkedSignature slots;
            check(linked_span_signature(module, method, slots) && slots.result == (latin ? 0x11 : 2) &&
                  slots.signature.result == Type{Kind::I32} && !slots.signature.instance &&
                  slots.signature.parameters == std::vector<Type>(count, Type{Kind::I32}) &&
                  slots.parameters == std::vector<uint8_t>(count, latin ? 3 : 0x11));
        };
        auto refuse = [&] {
            LinkedSignature slots;
            slots.result = 0x7f;
            check(!linked_span_signature(module, method, slots) && slots.result == 0x7f);
            ++rejected;
        };
        valid();
        const auto offset = method.signature_offset;
        auto corrupt = [&](size_t pos) {
            image.bytes.at(pos) ^= 1;
            refuse();
            image.bytes.at(pos) ^= 1;
            valid();
        };
        for (size_t i = 0; i < method.signature_size; ++i) corrupt(offset + i);
        corrupt(storage.offset + 1);
        image.assembly_name = "Other";
        refuse();
        image.assembly_name = "System.Private.CoreLib";
        valid();
    }
    LinkedSignature slots;
    check(!linked_span_signature(module, image.methods.at(0xe35 - 1), slots));
    const auto altered = check_range(module);
    std::cout << "PASS eight category helpers, " << rejected << " metadata and "
              << altered << " frame/edge refusals with recovery\n";
    return 0;
} catch (const md::ParseError& error) {
    std::cerr << error.reason << '\n';
    return 1;
} catch (const novaclr::ir::Error& error) {
    std::cerr << "unexpected IL error " << error.status << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
