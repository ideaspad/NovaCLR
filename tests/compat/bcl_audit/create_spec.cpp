// .NET 10.0.14 Windows x64. Pass System.Linq, System.Runtime and CoreLib in that order.
// Only declaration resolution is under test. Static interface dispatch is a separate step.
#include "metadata/linked_generic.h"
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

void check(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

template<class F>
void rejects(int status, F action) {
    try {
        action();
    } catch (const ParseError& e) {
        if (e.status != status) throw;
        return;
    }
    throw std::runtime_error("incorrect MethodSpec accepted");
}

Image load(const char* path) {
    std::ifstream input(path, std::ios::binary);
    check(input.good(), "missing implementation assembly");
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
    return parse_image(bytes.data(), bytes.size());
}

uint32_t call_at(const typed::Module& module, const Method& method, uint32_t il, uint32_t constraint = 0) {
    typed::Function body;
    body.method = &method;
    typed::decode(module, body);
    for (const auto& ins : body.code) {
        if (ins.il != il) continue;
        check(ins.op == 0x28 && !ins.tail && ins.constraint == constraint, "wrong constrained call");
        return ins.operand;
    }
    throw std::runtime_error("missing call site");
}

void check_slots(const ClosedMethodSpec& result, E input, E accumulator) {
    check(result.declaring_arguments.size() == 1 && result.arguments.size() == 1 &&
          result.declaring_arguments.front().kind == accumulator && result.arguments.front().kind == input &&
          !result.arguments_from_source && result.declaring_origins.empty(), "incorrect generic substitution");
}

TypeNode scalar(E kind) {
    TypeNode result;
    result.kind = kind;
    return result;
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 4, "expected System.Linq.dll System.Runtime.dll System.Private.CoreLib.dll");
    const auto linq = load(argv[1]);
    const auto facade = load(argv[2]);
    const auto core = load(argv[3]);
    check(linq.assembly_name == "System.Linq" && facade.assembly_name == "System.Runtime" &&
          core.assembly_name == "System.Private.CoreLib", "unexpected implementation assemblies");
    const typed::Module source(linq);
    const auto& entry = linq.methods.at(0x10c);
    check(entry.type == "System.Linq.Enumerable" && entry.name == "Sum", "unexpected entry");
    const auto outer = typed::local_i4_spec(source, entry, call_at(source, entry, 1));
    const auto inner = typed::local_i4_spec(source, *outer.method, call_at(source, *outer.method, 0x15),
                                            outer.arguments);
    check(inner.method->token == 0x06000113 && inner.arguments.method == std::vector<uint8_t>{8, 8},
          "unexpected Sum<TSource,TResult> closure");
    constexpr uint32_t constraint = 0x1b000021;
    const auto token = call_at(source, *inner.method, 0xcb, constraint);
    check(token == 0x2b000013, "unexpected MethodSpec");
    const MethodSignatureReader reader(source.pe, source.tables);
    const auto scope = reader.method_scope(inner.method->token);
    const auto receiver = read_type_spec(source.pe, source.tables, constraint, scope);
    const auto spec = read_method_spec(source.pe, source.tables, token, scope);
    check(scope.type_arity == 0 && scope.method_arity == 2 &&
          receiver.type.kind == E::MethodVar && receiver.type.variable == 1 &&
          spec.arguments.size() == 1 && spec.arguments.front().kind == E::MethodVar &&
          spec.arguments.front().variable == 0, "expected constrained !!1 and CreateChecked<!!0>");

    const PeView target(core.bytes), runtime(facade.bytes);
    const Tables to(target), forwarding(runtime);
    AssemblyCatalog graph;
    const auto caller = graph.add(source.pe, source.tables, &linq);
    const auto destination = graph.add(target, to, &core);
    const auto bind = [&](const PeView& pe, const Tables& tables, const std::vector<TypeNode>& args) {
        return close_linked_method_spec(source.pe, source.tables, token, pe, tables, {}, args, &graph);
    };
    std::vector<TypeNode> arguments;
    for (auto kind : inner.arguments.method) arguments.push_back(scalar(static_cast<E>(kind)));
    rejects(4, [&] { bind(target, to, arguments); });
    const auto runtime_key = graph.add(runtime, forwarding, &facade);
    const auto ref = read_linked_generic_ref(source.pe, source.tables, token);
    check(spec.method_token == 0x0a00005e && ref.type == "System.Numerics.INumberBase`1" &&
          graph.bind(read_assembly_ref(source.pe, source.tables, ref.assembly_ref)) == runtime_key,
          "wrong MemberRef scope");
    const auto owner = graph.resolve(caller, ref.assembly_ref, ref.type);
    check(owner.module == destination && owner.type_rid == 0x287, "wrong forwarded interface");
    const auto result = bind(target, to, arguments);
    const auto& declaration = core.methods.at(0x327b);
    check(result.origin.mvid == linq.mvid && result.origin.token == token &&
          result.target_mvid == core.mvid && result.target_assembly == core.assembly_identity &&
          result.referenced_type == result.declaring_type && result.declaring_type == 0x02000287 &&
          result.method_token == declaration.token && declaration.name == "CreateChecked" &&
          declaration.type == ref.type && (declaration.flags & 0x57) == 0x56,
          "wrong static virtual declaration");
    const auto signature = MethodSignatureReader(target, to).read(result.method_token);
    const auto& slots = signature.signature.children;
    check(signature.generic_arity == 1 && slots.size() == 2 && slots[0].kind == E::Var &&
          !slots[0].variable && slots[1].kind == E::MethodVar && !slots[1].variable,
          "expected !0 CreateChecked<!!0>(!!0)");
    check_slots(result, E::I4, E::I4);

    // Independent legal instantiations reveal a swapped !0 / !!0 even when both actuals are Int32.
    const auto i4 = scalar(E::I4), i8 = scalar(E::I8), text = scalar(E::String);
    check_slots(bind(target, to, {i4, i8}), E::I4, E::I8);
    rejects(4, [&] { bind(runtime, forwarding, arguments); });
    rejects(3, [&] { bind(target, to, {i4}); });
    rejects(5, [&] { bind(target, to, {text, i4}); });
    rejects(5, [&] { bind(target, to, {i4, text}); });
    check_slots(bind(target, to, arguments), E::I4, E::I4);
    std::cout << "PASS 06000113 IL_00cb constrained. !!1 call 2b000013 via 0a00005e -> "
                 "CoreLib 0600327c INumberBase<int>.CreateChecked<int>, forwarding, constraints, "
                 "rejection and recovery (metadata only)\n";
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
