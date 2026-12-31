#include "types/assignability.h"
#include "types/dispatch_map.h"

#include "loader/framework_input.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::types;
using Blob = std::vector<std::uint8_t>;

void require(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

Blob read(const char* path) {
    std::ifstream input(path, std::ios::binary);
    require(input.good(), "Missing input file");
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

Bytes view(const Blob& blob) {
    require(blob.size() <= UINT32_MAX, "Input size");
    return {blob.data(), static_cast<std::uint32_t>(blob.size())};
}

template<class Op>
Failure rejected(Op op, Error error) {
    try {
        op();
    } catch (const Failure& failure) {
        if (failure.code == error) {
            return failure;
        }
        throw;
    }
    throw std::runtime_error("Expected rejected relation");
}

void framework(const BindingScope& scope) {
    InstantiationTable types(scope);
    const auto root = types.entry({0, scope.image(0).resolve_i32("Nova.Tests.KernelCases", "Fill", "i32(i32)")});
    validate_method_constraints(types, root);
    const auto locals = types.locals(root);
    require(locals.size() == 3, "Unexpected Fill local signature");
    const auto node = locals[0];
    const auto array = locals[1];
    const auto cell = locals[2];
    const auto object = types.core_type("Object");
    require(types.szarray(cell) == array, "Cell<Node> array not interned");
    require(compatible(types, node, object) && !compatible(types, object, node), "Class assignment");
    require(compatible(types, array, types.core_type("Array")), "Array base");
    require(!compatible(types, array, types.szarray(object)), "No covariance for value elements");
    require(compatible(types, types.szarray(node), types.szarray(object)), "Array covariance");
    require(!compatible(types, types.byref(node), types.byref(object)), "Invariant ref");
    require(!compatible(types, cell, object) && can_cast(types, cell, object), "Boxing boundary");
    validate_constraints(types, array);
    const auto integer = types.primitive(8);
    require(integer == types.core_type("Int32") && !compatible(types, integer, types.primitive(9)),
            "Primitive identity");
    require(can_cast(types, types.szarray(integer), types.szarray(types.primitive(9))) &&
            !can_cast(types, types.szarray(integer), types.szarray(types.primitive(0x0c))) &&
            !can_cast(types, types.szarray(types.primitive(2)), types.szarray(types.primitive(5))),
            "Only matching reduced array kinds");
    const auto generic = scope.find_type(scope.core_library().value(), "System.Numerics", "IBinaryInteger`1");
    TypeId witness = 0;
    for (const auto id : direct_interfaces(types, integer)) {
        if (types.type(id).definition == generic) {
            witness = id;
        }
    }
    require(witness && types.type(witness).arguments.at(0) == integer, "Integer generic interface");
    validate_constraints(types, witness);
    // The generic numeric interfaces include the same bound in CoreLib,
    // encoded with TypeDef rather than the fixture's forwarded TypeRef.
    for (const auto name : {"Half", "Int128", "UInt128"}) {
        validate_constraints(types, types.core_type(name));
    }
    require(can_cast(types, integer, witness) && !can_cast(types, types.primitive(9), witness),
            "Closed integer interface identity");
}

struct Fixture {
    const loader::FrameworkInput& core;
    const loader::FrameworkInput& runtime;

    BindingScope bind(const metadata::CliImage& image) const {
        return BindingScope({&image, &core.image(), &runtime.image()}, {&core, &runtime});
    }
};

MethodId shape(InstantiationTable& types) {
    const auto& image = types.scope().image(0);
    for (std::uint32_t i = 1; i <= image.tables().rows(6); ++i) {
        const auto token = 0x06000000u | i;
        if (image.method(token).name == "Shape") {
            return types.entry({0, token});
        }
    }
    throw std::runtime_error("Missing Shape method");
}

// The modreq on the C# unmanaged constraint has meaning here alone.
// Do not infer blittability from the marker: the CLI permits a non-nullable
// value with a reference field as a runtime argument to the same method.
void unmanaged(const Fixture& fixture, const Blob& source, const BindingScope& scope, MethodId caller,
               InstantiationTable& types, std::uint32_t spec) {
    const auto& rows = scope.image(0).tables();
    const auto method = rows.column(spec, 0) >> 1;
    std::uint32_t param = 0, bound = 0;
    for (std::uint32_t i = 1; i <= rows.rows(42); ++i) {
        if (rows.column(0x2a000000u | i, 2) == ((method << 1) | 1)) {
            param = 0x2a000000u | i;
        }
    }
    require(param && rows.column(param, 1) == 0x18, "Missing struct constraints");
    for (std::uint32_t i = 1; i <= rows.rows(44); ++i) {
        const auto row = 0x2c000000u | i;
        if (rows.column(row, 0) == (param & 0xffffff)) {
            const auto coded = rows.column(row, 1);
            require((coded & 3) == 2, "Expected TypeSpec constraint");
            bound = 0x1b000000u | (coded >> 2);
        }
    }
    require(bound, "Missing unmanaged bound");
    const auto start = rows.blob_file_offset(rows.column(bound, 0));
    require(source.at(start) == 0x1f && source.at(start + 2) == 0x12, "Expected modified class");
    rejected([&] { types.bind_type(caller, bound); }, Error::Unsupported);
    const auto verify = [&](const Blob& bytes) {
        const metadata::CliImage image(view(bytes));
        const auto current = fixture.bind(image);
        InstantiationTable table(current);
        const auto check = table.entry({0, image.resolve_i32("Relations.Inputs", "Check", "i32()")});
        validate_method_constraints(table, table.bind_method(check, spec));
    };
    const auto contains = scope.find_type(0, "Relations", "ContainsReference").token & 0xffffff;
    require(contains < 32, "Small reference-bearing type token");
    auto changed = source;
    const auto argument = rows.blob_file_offset(rows.column(spec, 1));
    changed.at(argument + 3) = static_cast<std::uint8_t>(contains << 2);
    verify(changed);
    changed.at(argument + 2) = 0x12;  // Replace the enum with a reference class.
    changed.at(argument + 3) = static_cast<std::uint8_t>(
        (scope.find_type(0, "Relations", "Child").token & 0xffffff) << 2);
    rejected([&] { verify(changed); }, Error::BadImage);

    const auto bad = [&](std::uint32_t offset, std::uint8_t byte) {
        auto mutation = source;
        mutation.at(offset) = byte;
        const auto failure = rejected([&] { verify(mutation); }, Error::Unsupported);
        require(failure.token == bound && failure.image_index == 0, "Wrong modifier diagnostic");
    };
    bad(start, 0x20);  // modopt is not modreq.
    bad(start + 1, source.at(start + 3));  // An unknown required modifier.
    bad(start + 3, source.at(start + 1));  // Wrong bound with the right marker.
    bad(rows.file_offset(param, 1), 0);  // Marker alone cannot establish the struct flags.
}

MethodId named(InstantiationTable& table, TypeId owner, std::string_view name) {
    const auto def = table.type(owner).definition;
    const auto& image = table.scope().image(def.image);
    for (std::uint32_t i = 1; i <= image.tables().rows(6); ++i) {
        const auto token = 0x06000000u | i;
        const auto method = image.method(token);
        if (method.owner == def.token && method.name == name) {
            return table.declared_method(owner, token);
        }
    }
    throw std::runtime_error("Missing closed declaration");
}

void projections(InstantiationTable& types, const std::vector<TypeId>& args) {
    const auto def = types.scope().find_type(0, "Relations", "Projections");
    const auto owner = types.bind_type_in(types.module_type(0), def.token);
    const auto& views = types.method(named(types, owner, "Views")).parameters;
    require(views.size() == 10, "Unexpected array and variance probe");
    const auto child = types.szarray(args[0]);
    const auto parent = types.szarray(args[1]);
    const auto integer = types.szarray(types.primitive(8));
    require(can_cast(types, integer, views[0]) && can_cast(types, args[13], views[1]) &&
            !can_cast(types, integer, views[2]), "Array implements only compatible element views");
    require(compatible(types, child, views[2]) && compatible(types, child, views[3]) &&
            compatible(types, child, views[4]) && !compatible(types, parent, views[5]) &&
            !compatible(types, views[5], views[3]), "Array variance must not escape to ordinary types");
    require(compatible(types, types.szarray(child), types.szarray(parent)) &&
            !compatible(types, types.szarray(parent), types.szarray(child)) &&
            !compatible(types, types.byref(child), types.byref(parent)), "Nested covariance boundary");

    require(common_reference(types, args[0], args[1]) == args[1] &&
            common_reference(types, args[1], args[0]) == args[1],
            "Nearest base must not depend on traversal order");
    require(common_reference(types, child, integer) == types.core_type("Array") &&
            common_reference(types, child, args[1]) == types.primitive(0x1c),
            "Array and ordinary class base mismatch");
    require(!common_reference(types, args[4], args[6]) &&
            !common_reference(types, types.primitive(8), args[1]) &&
            !common_reference(types, types.byref(args[0]), types.byref(args[1])) &&
            !common_reference(types, args[0], 0), "Unproven reference merge");

    const auto measure = named(types, views[7], "Measure");
    const auto gauge = views[8];
    const auto boxed = resolve_virtual(types, measure, gauge);
    const auto borrowed = resolve_virtual(types, measure, gauge, gauge);
    require(boxed.receiver == ReceiverAction::Object && borrowed.receiver == ReceiverAction::Box &&
            boxed.method == borrowed.method && boxed.explicit_implementation &&
            types.type(types.method(boxed.method).owner).definition ==
                types.scope().find_type(0, "Relations", "IPrecise`1"),
            "Most-specific variant default requires a boxed receiver");

    // A non-generic inherited System.Array implementation is a real method.
    // Synthetic generic array slots need a distinct VM contract.
    const auto count = named(types, views[6], "get_Count");
    for (auto array : {child, integer, parent}) {
        const auto target = resolve_virtual(types, count, array);
        const auto alias = resolve_virtual(types, count, array, views[6]);
        require(target.method == alias.method && target.receiver == ReceiverAction::Object &&
                alias.receiver == ReceiverAction::Dereference &&
                types.method(target.method).owner == types.core_type("Array"),
                "Array class must supply its exact interface slot");
    }
    const auto item = named(types, views[0], "get_Item");
    rejected([&] { resolve_virtual(types, item, integer); }, Error::Unsupported);
    rejected([&] { resolve_virtual(types, measure, child); }, Error::Unsupported);

    // A different generic arity cannot satisfy or hide the projected slot.
    const auto mixed = resolve_virtual(types, measure, views[9]);
    require(types.method(mixed.method).owner == views[9] &&
            types.method(mixed.method).arguments.empty() && !mixed.explicit_implementation,
            "Unrelated generic MethodImpl or overload captured the slot");
}

void class_overrides(InstantiationTable& types) {
    const auto declaration = named(types, types.primitive(0x1c), "Finalize");
    const auto probe = [&](const char* name) {
        const auto def = types.scope().find_type(0, "Relations", name);
        const auto id = types.bind_type_in(types.module_type(0), def.token);
        const auto target = resolve_virtual(types, declaration, id);
        require(target.receiver == ReceiverAction::Object, "Incorrect class override receiver");
        return target;
    };
    const auto original = probe("Registered");
    const auto inherited = probe("Inherits");
    const auto replacement = probe("Replaces");
    require(original.explicit_implementation && inherited.explicit_implementation &&
            replacement.explicit_implementation && original.method == inherited.method &&
            original.method != replacement.method && types.type(types.method(replacement.method).owner).definition ==
            types.scope().find_type(0, "Relations", "Replaces"), "Incorrect explicit class override");
    const auto first = probe("First");
    const auto second = probe("Second");
    require(first.method != second.method &&
            types.method(first.method).definition == types.method(second.method).definition &&
            types.method(first.method).owner != types.method(second.method).owner,
            "Closed generic class overrides must remain distinct");
    for (const auto name : {"Separate", "Overload"}) {
        const auto other = probe(name);
        require(other.method == declaration && !other.explicit_implementation,
                "A distinct slot or overload hijacked the base class declaration");
    }
}

void relations(const Fixture& fixture, const Blob& source) {
    const metadata::CliImage image(view(source));
    const auto scope = fixture.bind(image);
    InstantiationTable types(scope);
    const auto method = shape(types);
    const auto& args = types.method(method).parameters;
    require(args.size() == 14, "Unexpected shape");
    validate_method_constraints(types, method);
    projections(types, args);
    class_overrides(types);
    require(compatible(types, args[0], args[2]) && !compatible(types, args[1], args[2]), "IRecursive");
    require(compatible(types, args[3], args[4]) && !compatible(types, args[4], args[3]), "Covariance");
    require(!compatible(types, args[5], args[6]) && compatible(types, args[6], args[5]), "Contravariance");
    require(!compatible(types, args[7], args[8]), "No variance on value arguments");
    require(is_byref_like(types, args[9]) && !can_cast(types, args[9], types.core_type("Object")),
            "No boxed ref struct");
    require(constrained_receiver(types, args[9], args[11]) && !can_cast(types, args[9], args[11]),
            "Direct constrained receiver does not grant boxing");
    require(is_byref_like(types, args[12]), "CoreLib Span is byref-like");
    require(can_cast(types, args[13], types.szarray(types.primitive(8))),
            "Enum vector cast to an integral vector");
    require(can_cast(types, types.primitive(8), args[10]), "Nullable unboxing");
    rejected([&] { validate_constraints(types, types.szarray(args[9])); }, Error::BadImage);
    const auto run = types.entry({0, image.resolve_i32("Relations.Inputs", "Run", "i32()")});
    const auto& rows = image.tables();
    require(rows.rows(43) == 4, "Unexpected number of method instantiations");
    for (std::uint32_t i = 1; i <= rows.rows(43); ++i) {
        validate_method_constraints(types, types.bind_method(run, 0x2b000000u | i));
    }

    const auto hidden = scope.find_type(0, "Relations", "HiddenCtor").token & 0xffffff;
    require(hidden < 32, "Small hidden class token");
    for (std::uint32_t i = 1; i <= rows.rows(43); ++i) {
        const auto token = 0x2b000000u | i;
        const auto method_row = rows.column(token, 0) >> 1;
        const auto name = image.method(0x06000000u | method_row).name;
        const auto sig = rows.blob_file_offset(rows.column(token, 1));
        auto change = source;
        if (name == "Unmanaged") {
            unmanaged(fixture, source, scope, run, types, token);
            continue;
        }
        if (name == "New") {
            change.at(sig + 3) = static_cast<std::uint8_t>(hidden << 2);  // private .ctor
        } else if (name == "Value") {
            change.at(sig + 2) = 0x0e;  // String violates the non-nullable value bound
        } else {
            require(name == "Allow", "Unexpected constrained method");
            for (std::uint32_t j = 1; j <= rows.rows(42); ++j) {
                const auto param = 0x2a000000u | j;
                if (rows.column(param, 2) == ((method_row << 1) | 1)) {
                    change.at(rows.file_offset(param, 1)) = 0;  // revoke allows ref struct
                }
            }
        }
        require(change != source, "Missing constraint mutation");
        const metadata::CliImage altered(view(change));
        const auto modified_scope = fixture.bind(altered);
        InstantiationTable changed(modified_scope);
        const auto caller = changed.entry({0, altered.resolve_i32("Relations.Inputs", "Run", "i32()")});
        const auto closed = changed.bind_method(caller, token);
        const auto failure = rejected([&] { validate_method_constraints(changed, closed); }, Error::BadImage);
        require((failure.token >> 24) == 42, "Generic parameter failure location");
    }

    // Only change Child's ITag edge. The recursive proof cannot grant the
    // missing second interface, regardless of the first node queried.
    auto bad = source;
    const auto child = types.type(args[0]).definition.token & 0xffffff;
    const auto tag = scope.find_type(0, "Relations", "ITag").token & 0xffffff;
    const auto other = scope.find_type(0, "Relations", "IOther").token & 0xffffff;
    require(other < 32, "Expected small type index");
    for (std::uint32_t i = 1; i <= rows.rows(9); ++i) {
        const auto token = 0x09000000u | i;
        if (rows.column(token, 0) == child && rows.column(token, 1) == (tag << 2)) {
            bad.at(rows.file_offset(token, 1)) = static_cast<std::uint8_t>(other << 2);
        }
    }
    require(bad != source, "Missing ITag relation");
    const metadata::CliImage changed(view(bad));
    const auto bad_scope = fixture.bind(changed);
    for (const auto n : {0, 2}) {
        InstantiationTable alternate(bad_scope);
        const auto& args2 = alternate.method(shape(alternate)).parameters;
        const auto failure = rejected([&] { validate_constraints(alternate, args2.at(n)); }, Error::BadImage);
        require((failure.token >> 24) == 44, "Constraint diagnostic must identify its row");
        rejected([&] { validate_constraints(alternate, args2.at(2 - n)); }, Error::BadImage);
    }
    validate_constraints(types, args[2]);
    // Exactly enough space to intern the module and Child identity. The
    // declaration succeeds, the proof cannot complete in this table.
    InstantiationTable tiny(scope, 2);
    const auto root = tiny.bind_type_in(tiny.module_type(0), 0x02000000u | child);
    for (int retry = 0; retry < 2; ++retry) {
        rejected([&] { validate_constraints(tiny, root); }, Error::LimitExceeded);
    }
    InstantiationTable fresh(scope);
    const auto child_again = fresh.bind_type_in(fresh.module_type(0), 0x02000000u | child);
    validate_constraints(fresh, child_again);
    validate_constraints(types, args[0]);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 5 || argc == 6, "Expected KernelCases, CoreLib, Runtime, Collections and optional Relations");
        const metadata::CliImage cases(view(read(argv[1])));
        const loader::FrameworkInput core(view(read(argv[2])), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput runtime(view(read(argv[3])), "win-x64", loader::FrameworkRole::Runtime);
        const loader::FrameworkInput collections(view(read(argv[4])), "win-x64", loader::FrameworkRole::Collections);
        framework(BindingScope({&cases, &core.image(), &runtime.image(), &collections.image()},
                               {&core, &runtime, &collections}));
        std::puts("CoreLib and KernelCases type relations OK");
        if (argc == 6) {
            relations({core, runtime}, read(argv[5]));
            std::puts("Recursive constraints, variance, ref structs and missing edge OK");
        }
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s, token %08x, offset %08x\n", failure.reason, failure.token, failure.file_offset);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    return 1;
}
