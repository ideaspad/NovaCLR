#include "types/instantiation.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::types;
using metadata::CliImage;
using Id = std::uint32_t;

void check(bool ok, const char* reason) {
    if (!ok) {
        throw std::runtime_error(reason);
    }
}

template<class Action>
void expect(Error code, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == code) {
            std::printf("Expected rejection %d token=%08X %s\n",
                        static_cast<int>(failure.code), failure.token, failure.reason);
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected binding failure");
}

CliImage read_image(const char* file) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    const auto length = input.tellg();
    check(length > 0 && length <= UINT32_MAX, "Invalid fixture length");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(length));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(data.data()), length);
    check(input.good(), "Cannot read fixture");
    return CliImage({data.data(), static_cast<Id>(data.size())});
}

// Offsets and opcodes belong to the independently pinned C# fixture, not
// production decoding. Read tokens from that image to retain scope identity.
Id operand(const CliImage& image, Id method, Id offset, std::uint8_t opcode) {
    const auto il = image.body(method).il;
    check(offset < il.size && il.size - offset >= 5 && il.data[offset] == opcode,
          "Unexpected fixture instruction");
    const auto* p = il.data + offset + 1;
    return p[0] | (Id{p[1]} << 8) | (Id{p[2]} << 16) | (Id{p[3]} << 24);
}

void check_identity(const CliImage& cases, const CliImage& probe) {
    const BindingScope scope({&cases, &probe});
    InstantiationTable table(scope);
    const auto first = cases.resolve_i32("Nova.Tests.KernelCases", "Clamp", "i32(i32)");
    const auto second = probe.resolve_i32("Probe", "Clamp", "i32(i32,i32)");
    check(first == second, "Fixture no longer has a MethodDef collision");
    const auto a = table.entry({0, first});
    const auto b = table.entry({1, second});
    check(a != b && table.method(a).owner != table.method(b).owner,
          "Different images shared an instance");
    check(table.method(a).parameters.size() == 1 && table.method(b).parameters.size() == 2,
          "Signature identity lost");
    check(table.module_type(0) != table.module_type(1), "Global types collided");
    check(table.initializer(table.module_type(0)) == 0, "Unexpected global initializer");
    expect(Error::BadArgument, [&] { table.method(0); });
    expect(Error::BadArgument, [&] { table.field(UINT32_MAX); });
    expect(Error::BadArgument, [&] { table.type(0); });
    expect(Error::ResolutionFailed, [&] { table.declared_method(table.module_type(0), first); });
    check(table.entry({0, first}) == a, "Failure invalidated existing identity");
}

void check_statics(const CliImage& cases) {
    const BindingScope scope({&cases});
    InstantiationTable table(scope);
    const auto root = cases.resolve_i32("Nova.Tests.KernelCases", "Statics", "i32(i32)");
    const auto caller = table.entry({0, root});
    const auto signed_call = operand(cases, root, 2, 0x28);
    const auto unsigned_call = operand(cases, root, 10, 0x28);
    const auto signed_id = table.bind_method(caller, signed_call);
    const auto& signed_method = table.method(signed_id);
    const auto unsigned_id = table.bind_method(caller, unsigned_call);
    const auto& unsigned_method = table.method(unsigned_id);
    check(signed_id == table.bind_method(caller, operand(cases, root, 17, 0x28)),
          "Duplicate closed call not interned");
    check(signed_id != unsigned_id && signed_method.definition == unsigned_method.definition,
          "Closed method identity conflated with definition");
    check(signed_method.arguments.size() == 1 && unsigned_method.arguments.size() == 1 &&
          table.type(signed_method.arguments[0]).element == 8 &&
          table.type(unsigned_method.arguments[0]).element == 9,
          "Expected distinct I4 and U4 arguments");
    const auto symbolic = table.symbolic_call({0, root}, unsigned_call);
    check(symbolic.definition == unsigned_method.definition && symbolic.owner_arguments.empty() &&
          symbolic.method_arguments.size() == 1 && symbolic.method_arguments[0].element == 9,
          "Symbolic argument lost");
    const auto load = operand(cases, signed_method.definition.token, 0, 0x7e);
    const auto store = operand(cases, signed_method.definition.token, 8, 0x80);
    const auto x = table.bind_field(signed_id, load);
    const auto y = table.bind_field(unsigned_id, load);
    const auto& sx = table.field(x);
    const auto& sy = table.field(y);
    check(x != y && sx.definition == sy.definition && sx.owner != sy.owner,
          "Closed fields incorrectly aliased");
    check(table.type(sx.owner).arguments == signed_method.arguments &&
          table.type(sy.owner).arguments == unsigned_method.arguments,
          "MVAR did not reach declaring TypeSpec");
    check(table.type(sx.owner).definition == table.type(sy.owner).definition &&
          sx.value == sy.value && table.type(sx.value).element == 8 &&
          (sx.flags & 0x10) && (sy.flags & 0x10), "Field metadata mismatch");
    check(table.bind_field(signed_id, store) == x && table.bind_field(unsigned_id, store) == y,
          "Field stores use a different instance");
    check(table.static_fields(sx.owner) == std::vector<FieldId>{x} &&
          table.static_fields(sy.owner) == std::vector<FieldId>{y},
          "Static field list lost owner");
    check(table.initializer(sx.owner) == 0 && table.initializer(sy.owner) == 0,
          "Unexpected type initializer");
    const auto parent = cases.tables().column(load, 0);
    check((parent & 7) == 4 && table.bind_type(signed_id, 0x1b000000 | (parent >> 3)) == sx.owner,
          "Explicit TypeSpec and MemberRef parent differ");
    expect(Error::BadImage, [&] { table.bind_field(caller, load); });
    expect(Error::BadImage, [&] { table.bind_method(signed_id, load); });
    expect(Error::BadImage, [&] { table.bind_field(caller, signed_call); });
    expect(Error::BadImage, [&] { table.entry(signed_method.definition); });
    check(table.bind_field(signed_id, load) == x, "Failed request poisoned field identity");

    InstantiationTable small(scope, 3);
    const auto one = small.entry({0, root});
    expect(Error::LimitExceeded, [&] { small.bind_method(one, signed_call); });
    check(small.entry({0, root}) == one, "Existing entry lost at capacity");
    InstantiationTable retry(scope, 4);
    const auto two = retry.entry({0, root});
    expect(Error::LimitExceeded, [&] { retry.bind_method(two, unsigned_call); });
    check(retry.bind_method(two, signed_call) != 0, "Rejected binding consumed the last ID");
    InstantiationTable shallow(scope, 64, 1);
    const auto bump = shallow.bind_method(shallow.entry({0, root}), signed_call);
    expect(Error::LimitExceeded, [&] { shallow.bind_field(bump, load); });
    check(shallow.method(bump).definition == signed_method.definition, "Failed depth lookup mutated method");
}

void check_direct(const CliImage& cases) {
    const BindingScope scope({&cases});
    InstantiationTable table(scope);
    const auto root = cases.resolve_i32("Nova.Tests.KernelCases", "Unwind", "i32(i32)");
    const auto caller = table.entry({0, root});
    const auto fields = table.static_fields(table.method(caller).owner);
    check(fields.size() == 1 && table.bind_field(caller, operand(cases, root, 1, 0x80)) == fields[0],
          "Direct field did not match static enumeration");
    const auto target = operand(cases, root, 7, 0x28);
    const auto id = table.bind_method(caller, target);
    check(table.entry({0, target}) == id && table.method(id).parameters.size() == 1,
          "Direct MethodDef identity mismatch");
}

void check_cross_assembly(const CliImage& app, const CliImage& library) {
    const auto root = app.resolve_i32("Host", "Entry", "i32(i32)");
    const auto call = operand(app, root, 1, 0x28);
    const BindingScope missing({&app});
    InstantiationTable incomplete(missing);
    const auto unbound = incomplete.entry({0, root});
    expect(Error::ResolutionFailed, [&] { incomplete.bind_method(unbound, call); });

    const BindingScope scope({&app, &library});
    InstantiationTable table(scope, 256, 4);
    const auto caller = table.entry({0, root});
    const auto closed = table.bind_method(caller, call);
    const auto& initial = table.method(closed);
    check(initial.definition.image == 1 && initial.arguments.size() == 1, "Wrong method scope");
    const auto& owner = table.type(initial.owner);
    const auto fields = table.static_fields(initial.owner);
    check(owner.arguments.size() == 2 && fields.size() == 3 &&
          table.field(fields[0]).value == owner.arguments[0] &&
          table.field(fields[1]).value == owner.arguments[1], "VAR field resolution");
    const auto init = table.initializer(initial.owner);
    check(init && table.bind_field(init, operand(library, table.method(init).definition.token, 2, 0x80))
          == fields[2], "Initializer lost closed static owner");

    const auto nested = operand(library, initial.definition.token, 7, 0x28);
    const auto symbolic = table.symbolic_call(initial.definition, nested);
    check(symbolic.owner_arguments.size() == 2 && symbolic.method_arguments.size() == 1 &&
          symbolic.owner_arguments[1].children.size() == 1 &&
          symbolic.owner_arguments[1].children[0].element == 0x1e &&
          symbolic.method_arguments[0].element == 0x13, "Symbolic VAR and MVAR");
    const auto& next = table.method(table.bind_method(closed, nested));
    const auto& next_owner = table.type(next.owner);
    check(next.definition == initial.definition && next.owner != initial.owner &&
          next_owner.arguments.size() == 2 && next_owner.arguments[0] == owner.arguments[1] &&
          table.type(next_owner.arguments[1]).arguments == initial.arguments &&
          next.arguments.size() == 1 && next.arguments[0] == owner.arguments[0],
          "Nested type and method argument substitution");
    check(table.initializer(next.owner) != init, "Closed types shared an initializer");

    // Both overloads have the same closed parameter types. The declaration
    // selected by Roslyn has I4 (not VAR 0) as its first parameter.
    const auto pick = app.resolve_i32("Host", "Pick", "i32(i32)");
    const auto pick_id = table.bind_method(table.entry({0, pick}), operand(app, pick, 3, 0x28));
    const auto& selected = table.method(pick_id);
    const auto signature = library.method(selected.definition.token).signature;
    const auto tree = metadata::parse_signature(signature, metadata::SignatureKind::MethodDef);
    check(tree.parameters.size() == 2 && tree.parameters[0].element == 8 &&
          selected.parameters == owner.arguments && selected.result == owner.arguments[0],
          "Signature substitution conflated distinct overloads");
    const auto constraint = app.resolve_i32("Host", "Constraint", "i32(i32)");
    expect(Error::Unsupported, [&] {
        table.bind_method(table.entry({0, constraint}), operand(app, constraint, 1, 0x28));
    });
    auto current = closed;
    expect(Error::LimitExceeded, [&] {
        for (int i = 0; i < 12; ++i) {
            current = table.bind_method(current, nested);
        }
    });
    check(table.bind_method(caller, call) == closed, "Depth failure invalidated old instance");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 4 && std::string_view(argv[1]) == "--cross") {
            check_cross_assembly(read_image(argv[2]), read_image(argv[3]));
            std::puts("Cross-assembly generic binding OK");
            return 0;
        }
        check(argc == 3, "Expected KernelCases.dll and Probe.dll");
        const auto cases = read_image(argv[1]);
        const auto probe = read_image(argv[2]);
        check_identity(cases, probe);
        check_statics(cases);
        check_direct(cases);
        std::puts("Closed method, type and field binding OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Binding failure %d at token %08X: %s\n",
                     static_cast<int>(failure.code), failure.token, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
