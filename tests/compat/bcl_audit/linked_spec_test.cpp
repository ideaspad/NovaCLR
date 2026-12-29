// Windows x64 .NET 10.0.14 implementation assemblies. The open declarations
// are the metadata controls from create_spec.cpp and the two adjacent calls.
#include "vm/typed/linked_method_spec.h"
#include "vm/typed/local_method_spec.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace novaclr::metadata;
namespace typed = novaclr::vm::typed;
using E = ElementType;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class F>
void rejects(int status, F action) {
    try {
        action();
    } catch (const ParseError& e) {
        if (e.status != status) throw;
        return;
    }
    throw std::runtime_error("invalid linked declaration accepted");
}

Image load(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    check(stream.good(), "missing implementation assembly");
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(stream), {}};
    return parse_image(bytes.data(), bytes.size());
}

uint32_t call(const typed::Module& module, const Method& caller, uint32_t offset, uint32_t constraint = 0) {
    typed::Function body;
    body.method = &caller;
    typed::decode(module, body);
    for (const auto& ins : body.code) {
        if (ins.il != offset) continue;
        check(ins.op == 0x28 && ins.constraint == constraint && !ins.tail, "wrong call site");
        return ins.operand;
    }
    throw std::runtime_error("missing call site");
}

void slots(const std::vector<TypeNode>& actual, std::initializer_list<E> expected) {
    check(actual.size() == expected.size(), "wrong arity");
    size_t index = 0;
    for (auto kind : expected) {
        const auto& arg = actual.at(index++);
        check(arg.kind == kind && !arg.type_token && arg.children.empty(), "wrong closed argument");
    }
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 4, "expected System.Linq.dll System.Runtime.dll System.Private.CoreLib.dll");
    const auto linq = load(argv[1]), runtime = load(argv[2]), core = load(argv[3]);
    const typed::Module source(linq);
    const auto& entry = linq.methods.at(0x10c);
    const auto local = call(source, entry, 1);
    const auto outer = typed::local_i4_spec(source, entry, local);
    const auto inner = typed::local_i4_spec(source, *outer.method, call(source, *outer.method, 0x15), outer.arguments);
    const auto& caller = *inner.method;
    const auto& args = inner.arguments;
    const auto zero = call(source, caller, 0xa9, 0x1b000021);
    const auto create = call(source, caller, 0xcb, 0x1b000021);
    const auto add = call(source, caller, 0xd6, 0x1b000021);
    check(caller.token == 0x06000113 && zero == 0x0a0000f5 && create == 0x2b000013 && add == 0x0a00005f,
          "wrong System.Linq implementation");
    rejects(5, [&] { typed::local_i4_spec(source, caller, create, args); });

    const PeView facade(runtime.bytes), target(core.bytes);
    const Tables forwarding(facade), to(target);
    AssemblyCatalog graph;
    const auto bind = [&](uint32_t token, const typed::LinkedArguments& actual) {
        return typed::linked_method_spec(source, caller, token, actual, graph);
    };
    // Registration order is independent of caller and target roles.
    graph.add(facade, forwarding, &runtime);
    rejects(4, [&] { bind(create, args); });
    graph.add(source.pe, source.tables, &linq);
    rejects(4, [&] { bind(create, args); });
    auto indexed = graph;
    indexed.add(target, to, &core);
    rejects(4, [&] { typed::linked_method_spec(source, caller, create, args, indexed); });
    const auto destination = graph.add_view(target, to);
    const auto verify = [&](uint32_t token, uint32_t method, uint32_t owner, const char* name,
                            const typed::LinkedArguments& actual) {
        const auto result = bind(token, actual);
        const auto& declaration = core.methods.at((method & 0xffffffu) - 1);
        check(result.origin.token == token && result.origin.mvid == linq.mvid &&
              result.target_mvid == core.mvid && result.target_assembly == core.assembly_identity &&
              result.referenced_module == destination && result.declaring_module == destination &&
              result.referenced_type == owner && result.declaring_type == owner && result.hierarchy.size() == 1 &&
              result.method_token == declaration.token && declaration.name == name &&
              (declaration.flags & 0x57) == 0x56 && !result.arguments_from_source &&
              result.declaring_origins.empty(), "wrong static interface declaration");
        return result;
    };
    const auto checked = [&](const typed::LinkedArguments& actual, E input, E accumulator) {
        const auto result = verify(create, 0x0600327c, 0x02000287, "CreateChecked", actual);
        slots(result.declaring_arguments, {accumulator});
        slots(result.arguments, {input});
    };
    checked(args, E::I4, E::I4);
    checked({{}, {8, 10}}, E::I4, E::I8);
    const auto identity = verify(zero, 0x0600327a, 0x02000287, "get_Zero", args);
    slots(identity.declaring_arguments, {E::I4});
    slots(identity.arguments, {});
    const auto sum = verify(add, 0x060031f8, 0x02000271, "op_CheckedAddition", {{}, {8, 10}});
    slots(sum.declaring_arguments, {E::I8, E::I8, E::I8});
    slots(sum.arguments, {});

    const auto copy = caller;
    rejects(3, [&] { typed::linked_method_spec(source, copy, create, args, graph); });
    rejects(3, [&] { bind(caller.token, args); });
    rejects(3, [&] { bind(0x2b000000, args); });
    rejects(3, [&] { bind(0x0affffff, args); });
    rejects(5, [&] { bind(local, args); });
    rejects(5, [&] { bind(call(source, caller, 0xbe), args); }); // instance member
    rejects(5, [&] { bind(create, {{8}, {8}}); });
    rejects(5, [&] { bind(create, {{}, {8}}); });
    rejects(5, [&] { bind(create, {{}, {8, 8}, {{}, {&source.image, 0x02000001}}}); });
    rejects(5, [&] { bind(create, {{}, {8, 0x1e}}); });
    rejects(5, [&] { bind(create, {{}, {8, 2}}); }); // Boolean fails the numeric bound.
    rejects(5, [&] { bind(zero, {{}, {2, 8}}); });   // Unused input still has a caller constraint.
    auto ambiguous = graph;
    ambiguous.add(facade, forwarding, &runtime);
    rejects(4, [&] { typed::linked_method_spec(source, caller, create, args, ambiguous); });

    // Same source MVID and metadata identity, but a changed MemberRef return
    // variable. A fresh catalog must still reject the wrong open signature.
    auto bytes = linq.bytes;
    const auto sig = source.tables.blob(source.tables.get(10, 0x5e, 2));
    check(sig.size == 7 && bytes.at(sig.offset + 3) == 0x13, "unexpected CreateChecked signature");
    bytes.at(sig.offset + 3) = 0x1e; // !0 -> !!0. Both substitute to Int32 on the original call.
    const auto changed = parse_image(bytes.data(), bytes.size());
    const typed::Module altered(changed);
    const auto& other = changed.methods.at(0x112);
    const auto wrong = [&](const AssemblyCatalog& catalog) {
        return typed::linked_method_spec(altered, other, create, args, catalog);
    };
    rejects(4, [&] { wrong(graph); });
    AssemblyCatalog fresh;
    fresh.add(altered.pe, altered.tables, &changed);
    fresh.add(facade, forwarding, &runtime);
    fresh.add_view(target, to);
    rejects(4, [&] { wrong(fresh); });
    checked(args, E::I4, E::I4);
    std::cout << "PASS linked_method_spec: CreateChecked, get_Zero, op_CheckedAddition, "
                 "forwarding, caller constraints, signature mutation and recovery (declarations only)\n";
    return 0;
} catch (const novaclr::ir::Error& e) {
    std::cerr << e.status << " at " << std::hex << e.token << " IL_" << e.il_offset << " " << e.reason << "\n";
    return 1;
} catch (const novaclr::metadata::ParseError& e) {
    std::cerr << e.status << " at " << e.offset << " " << e.reason << "\n";
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
