// TASK-025. Pinned to the .NET 10.0.14 win-x64 implementation, not the ref pack.
// Metadata and reflection only. No call to Enumerable.Sum or TryGetSpan is executed.
#include "metadata/method_identity.h"
#include "vm/reflection/catalog.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr::metadata;
using novaclr::vm::reflection::Catalog;
using novaclr::vm::reflection::MethodInfo;
using E = ElementType;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void check_instance(const PeView& pe, const Tables& tables, const TypeNode& instance,
                    E category, std::string_view expected, E argument) {
    check(instance.kind == E::GenericInst && instance.children.size() == 2, "generic instance");
    const auto& head = instance.children[0];
    check(head.kind == category && (head.type_token >> 24) == 1, "generic head");
    const auto path = read_reference_path(tables, head.type_token);
    check(path.type == expected && path.assembly_ref &&
          read_assembly_ref(pe, tables, path.assembly_ref) ==
              "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0",
          "TypeRef and assembly scope");
    const auto& element = instance.children[1];
    check(element.kind == argument && element.variable == 0 && element.children.empty(),
          "generic element");
}

void check_signature(const PeView& pe, const Tables& tables, const MethodInfo& info, E argument) {
    check(info.token == 0x06000062 && info.name == "TryGetSpan" && (info.attributes & 0x10) &&
          info.result.type.kind == E::Boolean && info.parameters.size() == 2, "method identity");
    check(info.type_parameters.empty() && info.method_parameters.size() == 1 &&
          info.method_parameters[0].name == "TSource", "generic parameter");
    if (argument == E::MethodVar) {
        check(info.is_generic_definition(), "open definition");
    } else {
        check(!info.contains_generic_parameters() && info.method_arguments.size() == 1 &&
              info.method_arguments[0].kind == argument, "closed method");
    }
    const auto& source = info.parameters[0];
    const auto& span = info.parameters[1];
    check(source.token == 0x080000a2 && source.name == "source" && source.attributes == 0,
          "source parameter");
    check(span.token == 0x080000a3 && span.name == "span" && span.attributes == 2,
          "span Param.Out");
    check_instance(pe, tables, source.type, E::Class, "System.Collections.Generic.IEnumerable`1", argument);
    check(span.type.kind == E::ByRef && span.type.children.size() == 1, "span ByRef wrapper");
    check_instance(pe, tables, span.type.children[0], E::ValueType, "System.ReadOnlySpan`1", argument);
}

void verify(const Image& image) {
    const PeView pe(image.bytes);
    const Tables tables(pe);
    const Catalog catalog(image);
    const auto& caller = image.methods.at(0x112 - 1);
    check(image.assembly_name == "System.Linq" && caller.type == "System.Linq.Enumerable" &&
          caller.name == "Sum" && caller.il_size >= 0x12, "Sum caller");
    const auto scope = method_definition_scope(tables, caller.token);
    check(scope.type_arity == 0 && scope.method_arity == 2, "Sum generic context");
    const size_t call = caller.il_offset + 0x0d;
    check(image.bytes.at(call) == 0x28, "Sum IL_000d call");
    uint32_t token = 0;
    for (unsigned i = 0; i < 4; ++i) {
        token |= static_cast<uint32_t>(image.bytes.at(call + 1 + i)) << (8 * i);
    }
    check(token == 0x2b000009, "Sum call operand");
    const auto spec = read_method_spec(pe, tables, token, scope);
    check(spec.arguments.size() == 1 && spec.arguments[0].kind == E::MethodVar &&
          spec.arguments[0].variable == 0, "TryGetSpan<!!0>");
    const auto open = catalog.method_info(spec.method_token);
    check(open.declaring_type == catalog.find_type(caller.type).token, "Enumerable owner");
    check_signature(pe, tables, open, E::MethodVar);
    TypeNode i4{}, i8{};
    i4.kind = E::I4;
    i8.kind = E::I8;
    const auto first = catalog.resolve_method_spec(token, {}, {i4, i4});
    check_signature(pe, tables, first, E::I4);
    // Distinct caller slots detect substitution of TResult instead of TSource.
    check_signature(pe, tables, catalog.resolve_method_spec(token, {}, {i8, i4}), E::I8);
    try {
        catalog.resolve_method_spec(token, {i4}, {});
        throw std::runtime_error("type argument satisfied missing method argument");
    } catch (const ParseError& error) {
        check(error.status == 3, "missing MVAR status");
    }
    check_signature(pe, tables, catalog.resolve_method_spec(token, {}, {i4, i8}), E::I4);
    check_signature(pe, tables, first, E::I4);
    check_signature(pe, tables, catalog.method_info(spec.method_token), E::MethodVar);
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "expected System.Linq.dll path");
    std::ifstream file(argv[1], std::ios::binary);
    check(file.is_open(), "open DLL");
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    verify(parse_image(bytes.data(), bytes.size()));
    std::cout << "TryGetSpan metadata OK: 1 definition, 3 closures, 1 rejection, 0 calls\n";
    return 0;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << error.status << " at " << error.offset << ": " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
