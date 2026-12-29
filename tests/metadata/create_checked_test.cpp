// TASK-025. Metadata only. Tokens and IL offsets from System.Reflection.Metadata
// PEReader on Microsoft.NETCore.App 10.0.14 win-x64 System.Private.CoreLib.dll.
#include "vm/reflection/catalog.h"
#include "vm/typed/generic.h"
#include "vm/typed/linked_signature.h"

#include <array>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace novaclr::metadata;
using novaclr::vm::reflection::Catalog;
namespace typed = novaclr::vm::typed;
using E = ElementType;
using K = typed::Kind;
using T = typed::Type;

constexpr uint32_t create_checked = 0x0600327c;
constexpr uint32_t number_base = 0x02000287;
constexpr uint32_t other = 0x1b00002b;
constexpr uint32_t self = 0x1b000004;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template<class Action>
void reject_missing(Action action) {
    try {
        action();
        throw std::runtime_error("missing generic scope was accepted");
    } catch (const ParseError& e) {
        check(e.status == 3, "missing generic scope status");
    }
}

void verify_body(const typed::Module& module, const Method& method) {
    check(method.il_size == 0x50 && method.local_signature == 0x11000250 &&
          method.local_count == 1, "body shape");
    const auto& tables = module.tables;
    const auto scope = method_definition_scope(tables, method.token);
    check(scope.type_arity == 1 && scope.method_arity == 1, "two generic scopes");
    const auto locals = tables.blob(tables.get(17, method.local_signature & 0xffffff, 0));
    const auto nodes = decode_local_signature_tree(module.image.bytes.data() + locals.offset,
        locals.size, locals.offset, {tables.count(2), tables.count(1), scope.type_arity, scope.method_arity});
    check(nodes.size() == 1 && nodes[0].kind == E::Var && nodes[0].variable == 0, "local !0");

    const ByteReader il(module.image.bytes, {method.il_offset, method.il_size});
    const auto at = method.il_offset;
    const auto expect = [&](size_t offset, uint8_t opcode, uint32_t token) {
        check(il.read8(at + offset) == opcode && il.read32(at + offset + 1) == token,
              "unexpected opcode or token");
    };
    expect(0x00, 0xd0, other);
    expect(0x05, 0x28, 0x06000a81); // Type.GetTypeFromHandle
    expect(0x0a, 0xd0, self);
    expect(0x0f, 0x28, 0x06000a81);
    expect(0x14, 0x28, 0x06000b35); // Type.op_Equality
    check(il.read8(at + 0x19) == 0x2c && il.read8(at + 0x1a) == 0x0e &&
          il.read8(at + 0x1b) == 0x02, "brfalse.s IL_0029 / ldarg.0");
    expect(0x1c, 0x8c, other); // box !!0
    expect(0x21, 0xa5, self);  // unbox.any !0
    check(il.read8(at + 0x26) == 0x0a && il.read8(at + 0x27) == 0x2b &&
          il.read8(at + 0x28) == 0x25 && il.read8(at + 0x4e) == 0x06 &&
          il.read8(at + 0x4f) == 0x2a, "stloc.0 / br.s IL_004e / ldloc.0 / ret");

    for (auto token : {self, other}) {
        const auto spec = read_type_spec(module.pe, tables, token, scope);
        check(spec.origin.token == token && spec.origin.mvid == module.image.mvid &&
              spec.origin.signature.size == 2 && spec.type.variable == 0 &&
              spec.type.kind == (token == self ? E::Var : E::MethodVar), "TypeSpec identity");
    }
}

void verify_closure(const typed::Module& module, const Method& method, const Catalog& catalog,
                    E owner, E argument, T result, T parameter) {
    TypeNode type{}, input{};
    type.kind = owner;
    input.kind = argument;
    const auto info = catalog.make_method(method.token, {type}, {input});
    check(!info.contains_generic_parameters() && info.token == method.token &&
          info.declaring_type == number_base && info.result.type.kind == owner &&
          info.parameters.size() == 1 && info.parameters[0].type.kind == argument,
          "closed reflection signature");

    const auto* start = module.image.bytes.data() + method.signature_offset;
    const std::vector<uint8_t> blob(start, start + method.signature_size);
    const std::vector<uint8_t> types{static_cast<uint8_t>(owner)};
    const std::vector<uint8_t> methods{static_cast<uint8_t>(argument)};
    typed::LinkedSignature slots;
    check(typed::linked_signature(blob, types, methods, true, slots) &&
          slots.result == types.front() && slots.parameters == methods &&
          slots.signature.result == result && slots.signature.parameters == std::vector<T>{parameter},
          "closed frame signature");
    const auto box = typed::closed_type(module, other, {parameter}, {result});
    const auto unbox = typed::closed_type(module, self, {parameter}, {result});
    check(box == parameter && unbox == result && (box == unbox) == (owner == argument),
          "box/unbox.any identity");
    const auto locals = typed::closed_locals(module, method, {parameter}, {result});
    std::vector<T> linked;
    check(locals.size() == 1 && locals.front() == unbox &&
          typed::linked_locals(module, method, types, methods, linked) && linked == locals,
          "closed local must match unbox.any and return slot");
}

void verify(const Image& image) {
    constexpr std::array<uint8_t, 16> mvid{
        0x16, 0x76, 0xf8, 0x47, 0x44, 0xcc, 0xdb, 0x40,
        0x91, 0xdb, 0xa3, 0x91, 0x40, 0x06, 0x00, 0x03
    };
    check(image.assembly_name == "System.Private.CoreLib" && image.mvid == mvid, "CoreLib identity");
    const typed::Module module(image);
    const auto& method = image.methods.at((create_checked & 0xffffff) - 1);
    check(method.token == create_checked && method.type == "System.Numerics.INumberBase`1" &&
          method.name == "CreateChecked" && module.owners.at(create_checked) == number_base,
          "MethodDef identity");
    verify_body(module, method);
    const Catalog catalog(image);
    const auto open = catalog.method_info(create_checked);
    check(open.is_generic_definition() && open.type_parameters.size() == 1 &&
          open.type_parameters[0].name == "TSelf" && open.method_parameters.size() == 1 &&
          open.method_parameters[0].name == "TOther" && open.result.type.kind == E::Var &&
          open.parameters.size() == 1 && open.parameters[0].type.kind == E::MethodVar,
          "open !0 CreateChecked<!!0>(!!0)");
    constexpr T i4{K::I32}, i8{K::I64};
    verify_closure(module, method, catalog, E::I4, E::I4, i4, i4);
    verify_closure(module, method, catalog, E::I4, E::I8, i4, i8);
    verify_closure(module, method, catalog, E::I8, E::I4, i8, i4);
    reject_missing([&] { typed::closed_type(module, other, {}, {i4}); });
    reject_missing([&] { typed::closed_type(module, self, {i4}, {}); });
    std::vector<T> sentinel{i8};
    check(!typed::linked_locals(module, method, {}, {8}, sentinel) && sentinel == std::vector<T>{i8},
          "local !0 accepted !!0 or changed output");
    verify_closure(module, method, catalog, E::I4, E::I4, i4, i4);
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "expected System.Private.CoreLib.dll path");
    std::ifstream file(argv[1], std::ios::binary);
    check(file.is_open(), "open DLL");
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    verify(parse_image(bytes.data(), bytes.size()));
    std::cout << "CreateChecked metadata OK: 2 TypeSpecs, 4 closures, 3 rejections, 0 calls\n";
    return 0;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << error.status << " at " << error.offset << ": " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
