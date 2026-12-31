#include "types/static_dispatch.h"
#include "types/assignability.h"
#include "types/dispatch_map.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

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

MethodId named(InstantiationTable& table, TypeId owner, std::string_view name) {
    const auto def = table.type(owner).definition;
    const auto& image = table.scope().image(def.image);
    const auto& rows = image.tables();
    const auto end = (def.token & 0xffffff) == rows.rows(2) ? rows.rows(6) + 1 : rows.column(def.token + 1, 5);
    for (auto i = rows.column(def.token, 5); i < end; ++i) {
        const auto token = 0x06000000u | i;
        if (image.method(token).name == name) {
            return table.declared_method(owner, token);
        }
    }
    throw std::runtime_error("Missing method");
}

template<class F>
void rejected(F check, Error expected) {
    try {
        check();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected rejection");
}

void numeric(const BindingScope& scope) {
    InstantiationTable table(scope);
    // UInt64.Parse -> ParseBinaryInteger -> TryParseBinaryInteger ->
    // TryParseBinaryIntegerStyle -> INumberBase<UInt64>.CreateTruncating<UInt32>.
    auto parser = table.entry({*scope.core_library(), 0x0600287f});
    for (const auto spec : {0x2b000607u, 0x2b00046au, 0x2b00046cu, 0x2b000473u}) {
        parser = table.bind_method(parser, spec);
    }
    const auto receiver64 = table.primitive(11);
    const auto concrete = resolve_static_interface(table, receiver64, parser);
    const auto& target = table.method(concrete);
    require(target.owner == receiver64 && target.result == receiver64 &&
            target.arguments == std::vector<TypeId>{table.primitive(9)} &&
            target.arguments == target.parameters, "Closed numeric method arguments");
    rejected([&] { resolve_static_interface(table, table.primitive(8), parser); }, Error::ResolutionFailed);
    const auto contract = scope.find_type(*scope.core_library(), "System.Numerics", "INumberBase`1");
    for (auto tag : {8, 10, 12, 13}) {
        const auto receiver = table.primitive(static_cast<std::uint8_t>(tag));
        TypeId slot_owner = 0;
        for (const auto id : direct_interfaces(table, receiver)) {
            if (table.type(id).definition == contract) {
                slot_owner = id;
            }
        }
        require(slot_owner && table.type(slot_owner).arguments.at(0) == receiver, "Missing closed INumberBase");
        const auto slot = named(table, slot_owner, "IsNegative");
        const auto body = resolve_static_interface(table, receiver, slot);
        rejected([&] { resolve_static_interface(table, table.primitive(9), slot); }, Error::ResolutionFailed);
        const auto& method = table.method(body);
        require(method.owner == receiver && method.result == table.primitive(2) &&
                method.parameters == std::vector<TypeId>{receiver}, "Wrong numeric implementation");
        std::printf("numeric %d: %08x -> %08x\n", tag, table.method(slot).definition.token, method.definition.token);
    }
}

std::vector<TypeId> shape(InstantiationTable& table) {
    const auto def = table.scope().find_type(0, "StaticCases", "Entry");
    const auto owner = table.bind_type_in(table.module_type(0), def.token);
    return table.method(named(table, owner, "Shape")).parameters;
}

MethodId caller(InstantiationTable& table) {
    const auto& image = table.scope().image(0);
    return table.entry({0, image.resolve_i32("StaticCases.Entry", "Run", "i32(i32)")});
}

void execution(const BindingScope& scope) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap};
    const auto test = [&](MethodId method, std::int32_t value, std::int32_t expected, std::size_t count,
                          std::size_t defaults = 0) {
        const auto plan = prepare::plan_managed(table, method);
        require(plan.dispatch.targets().empty(), "Static calls must not use a virtual receiver");
        std::vector<MethodId> pending;
        for (const auto& target : plan.methods) {
            for (const auto& site : target.checked.sites) {
                if (site.op == ir::ManagedOp::Call && site.binding.constrained_type) {
                    const auto& body = table.method(site.binding.symbol);
                    require((body.flags & 0x410) == 0x10, "Static call must select a nonabstract body");
                    if (body.owner != site.binding.constrained_type) {
                        const auto def = table.type(body.owner).definition;
                        require(defaults && (scope.image(def.image).tables().column(def.token, 0) & 0x20),
                                "Unexpected static default");
                        --defaults;
                    }
                    pending.push_back(site.binding.symbol);
                }
            }
        }
        require(!defaults && pending.size() == count, "Missing constrained static sites");
        const auto program = runtime::compile_calls(plan, statics);
        interp::Execution execution{10000};
        execution.user = &pending;
        execution.method_trace = [](void* p, MethodId id, std::uint32_t, std::uint32_t) noexcept {
            for (auto& target : *static_cast<std::vector<MethodId>*>(p)) {
                if (target == id) {
                    target = 0;
                }
            }
        };
        runtime::CallStatus status;
        const auto result = runtime::invoke_calls(program, statics, &value, 1, execution, {}, &status, &services);
        require(result == expected && !status.faulted, "Unexpected static call result");
        for (const auto target : pending) {
            require(!target, "Static body did not execute");
        }
    };
    test(caller(table), 37, 76, 2);
    const auto open = [&](const char* name) {
        return table.entry({0, scope.image(0).resolve_i32("StaticCases.Open", name, "i32(i32)")});
    };
    test(open("Use"), 37, 274, 7, 2);
    test(open("Multiple"), 37, 44, 1, 1);
    test(open("Single"), 37, 42, 1, 1);
    const auto generic = scope.image(0).resolve_i32("StaticCases.Generic", "Run", "i32(i32)");
    test(table.entry({0, generic}), 37, 92, 2);
    const auto expand = scope.image(0).resolve_i32("StaticCases.Generic", "Expand", "i32(i32)");
    rejected([&] { prepare::plan_managed(table, table.entry({0, expand})); }, Error::Unsupported);
    const auto number = table.entry({0, scope.image(0).resolve_i32("StaticCases.Entry", "Numeric", "i32(i32)")});
    test(number, -1, 11, 1);
    test(number, 0, 22, 1);
}

void user(const BindingScope& scope) {
    InstantiationTable table(scope);
    const auto args = shape(table);
    require(args.size() == 4, "Wrong Shape");
    const auto slot = named(table, args[2], "Transform");
    const auto other = named(table, args[3], "Transform");
    const auto signed_body = resolve_static_interface(table, args[0], slot);
    const auto unsigned_body = resolve_static_interface(table, args[0], other);
    const auto generic_body = resolve_static_interface(table, args[1], slot);
    require(signed_body != unsigned_body && signed_body != named(table, args[0], "Transform") &&
            (table.method(signed_body).flags & 7) == 1, "Explicit private implementation");
    require(table.method(signed_body).result == table.primitive(8) &&
            table.method(unsigned_body).result == table.primitive(9), "Distinct closed slots");
    require(table.method(generic_body).owner == args[1] &&
            table.method(generic_body).parameters == std::vector<TypeId>{table.primitive(8)},
            "Closed generic class implementation");
    rejected([&] { resolve_static_interface(table, args[1], other); }, Error::ResolutionFailed);
    rejected([&] { resolve_static_interface(table, args[0], signed_body); }, Error::BadArgument);
    std::uint32_t remaining = 1;
    rejected([&] { resolve_static_slot(table, slot, args[0], remaining); }, Error::LimitExceeded);
    const auto entry = caller(table);
    require(scope.image(0).tables().rows(43) == 19, "Unexpected MethodSpec count");
    const auto choice = table.bind_type_in(table.module_type(0), scope.find_type(0, "StaticCases", "Choice").token);
    const auto first = resolve_static_interface(table, choice, table.bind_method(entry, 0x2b000004));
    const auto second = resolve_static_interface(table, choice, table.bind_method(entry, 0x2b000005));
    require(first != second && table.method(first).definition == table.method(second).definition &&
            table.method(first).arguments == std::vector<TypeId>{table.primitive(8)} &&
            table.method(second).arguments == std::vector<TypeId>{table.primitive(9)}, "Generic slot alias");
    for (const auto token : {0x2b000001u, 0x2b000002u, 0x2b000003u}) {
        const auto method = table.bind_method(entry, token);
        validate_method_constraints(table, method);
    }
}

void replace_index(Blob& bytes, const metadata::CliTables& rows, std::uint32_t row,
                   std::uint32_t column, std::uint32_t value) {
    require(value <= 0xffff, "Expected small index");
    const auto offset = rows.file_offset(row, column);
    bytes.at(offset) = static_cast<std::uint8_t>(value);
    bytes.at(offset + 1) = static_cast<std::uint8_t>(value >> 8);
}

void invalid_open(const Blob& bytes, const BindingScope& original,
                  const loader::FrameworkInput& core, const loader::FrameworkInput& runtime) {
    const auto& rows = original.image(0).tables();
    const auto id = [&](const char* name) {
        return original.find_type(0, "StaticCases", name).token & 0xffffff;
    };
    const auto check = [&](const Blob& fixture, std::uint32_t spec, Error error) {
        const metadata::CliImage image(view(fixture));
        const BindingScope scope({&image, &core.image(), &runtime.image()}, {&core, &runtime});
        InstantiationTable table(scope);
        const auto root = caller(table);
        const auto method = table.bind_method(root, spec);
        rejected([&] { validate_method_constraints(table, method); }, error);
    };
    const auto row_for = [&](std::uint32_t relation, std::uint32_t owner) {
        const auto count = rows.rows(relation);
        for (std::uint32_t i = 1; i <= count; ++i) {
            const auto row = (relation << 24) | i;
            if (rows.column(row, 0) == owner) {
                return row;
            }
        }
        throw std::runtime_error("Missing fixture relation");
    };
    const auto first = row_for(25, id("Reader"));
    constexpr auto invoke = 0x2b000010u; // Invoke<Reader>
    constexpr auto use = 0x2b00000au;    // IOperation<int>.Read<uint>(uint,int)
    require(rows.column(use, 0) == rows.column(first, 2), "Unexpected Read MethodSpec");
    auto changed = bytes;
    replace_index(changed, rows, first + 1, 2, rows.column(first, 2));
    check(changed, invoke, Error::BadImage); // two implementations for one slot

    changed = bytes;
    replace_index(changed, rows, first, 2, rows.column(row_for(25, id("Choice")), 2));
    check(changed, invoke, Error::Unsupported); // no implementation for the first overload

    changed = bytes;
    const auto generic = [&](std::uint32_t mapping) {
        const auto method = rows.column(mapping, 1) >> 1;
        for (std::uint32_t i = 1; i <= rows.rows(42); ++i) {
            const auto param = 0x2a000000u | i;
            if (rows.column(param, 2) == ((method << 1) | 1)) {
                return param;
            }
        }
        throw std::runtime_error("Missing generic MethodImpl parameter");
    };
    replace_index(changed, rows, generic(first), 1, 0);
    check(changed, invoke, Error::BadImage); // implementation lacks the struct flags
    changed = bytes;
    const auto bound = row_for(44, generic(first + 3) & 0xffffff);
    replace_index(changed, rows, bound, 1, id("Key") << 2);
    check(changed, invoke, Error::BadImage); // ITag<!!0> is not the concrete argument

    changed = bytes;
    changed.at(rows.blob_file_offset(rows.column(use, 1)) + 2) = 0x0e;
    {
        const metadata::CliImage image(view(changed));
        const BindingScope scope({&image, &core.image(), &runtime.image()}, {&core, &runtime});
        InstantiationTable table(scope);
        const auto slot = table.bind_method(caller(table), use);
        const auto receiver = table.bind_type_in(table.module_type(0), 0x02000000u | id("Reader"));
        rejected([&] { resolve_static_interface(table, receiver, slot); }, Error::BadImage);
    }

    const auto conflict = row_for(9, id("OneSide")) + 2;
    require(rows.column(conflict, 1) == id("IRival") << 2, "Unexpected diamond fixture");
    for (const auto alternative : {"IRight", "IReabstract"}) {
        changed = bytes;
        replace_index(changed, rows, conflict, 1, id(alternative) << 2);
        check(changed, 0x2b000013u, Error::Unsupported); // Via<OneSide>
    }

    const auto next_identity = [&](bool proof) {
        InstantiationTable table(original);
        const auto declaration = table.bind_method(caller(table), use);
        const auto& slot = table.method(declaration);
        const auto receiver = table.bind_type_in(table.module_type(0), 0x02000000u | id("Reader"));
        if (proof) {
            std::uint32_t work = 0;
            rejected([&] { verify_static_witness(table, slot.owner, slot.definition.token, receiver, work); },
                     Error::LimitExceeded);
            work = 10000;
            verify_static_witness(table, slot.owner, slot.definition.token, receiver, work);
        }
        return table.szarray(table.primitive(8));
    };
    require(next_identity(false) == next_identity(true), "Formal identities escaped the witness lookup");
}

void invalid_images(const Blob& bytes, const BindingScope& original,
                    const loader::FrameworkInput& core, const loader::FrameworkInput& runtime) {
    InstantiationTable base(original);
    const auto args = shape(base);
    const auto& rows = original.image(0).tables();
    const auto slot = named(base, args[2], "Transform");
    const auto other = named(base, args[2], "Other");
    const auto wrong = named(base, args[3], "Transform");
    std::uint32_t first = 0;
    std::uint32_t duplicate = 0;
    std::uint32_t alternate = 0;
    for (std::uint32_t i = 1; i <= rows.rows(25); ++i) {
        const auto row = 0x19000000u | i;
        if (rows.column(row, 0) != (base.type(args[0]).definition.token & 0xffffff)) {
            continue;
        }
        const auto coded = rows.column(row, 2);
        const auto reference = ((coded & 1) ? 0x0a000000u : 0x06000000u) | (coded >> 1);
        const auto declaration = base.bind_method_in(args[0], reference);
        if (declaration == slot) {
            first = row;
        } else if (declaration == other) {
            duplicate = row;
        } else if (declaration == wrong) {
            alternate = row;
        }
    }
    require(first && duplicate && alternate, "Missing user MethodImpl rows");
    const auto check = [&](const Blob& altered, bool proof, Error expected, std::size_t index = 0) {
        const metadata::CliImage image(view(altered));
        const BindingScope scope({&image, &core.image(), &runtime.image()}, {&core, &runtime});
        InstantiationTable table(scope);
        const auto types = shape(table);
        const auto declaration = named(table, types[2], "Transform");
        if (proof) {
            const auto entry = caller(table);
            for (const auto token : {0x2b000001u, 0x2b000002u, 0x2b000003u}) {
                const auto call = table.bind_method(entry, token);
                if (table.method(call).arguments.at(0) == types[index]) {
                    rejected([&] { validate_method_constraints(table, call); }, expected);
                    return;
                }
            }
            throw std::runtime_error("Missing closed call");
        }
        rejected([&] { resolve_static_interface(table, types[index], declaration); }, expected);
    };

    auto mutated = bytes;
    // Trap<int>(int) has the same closed signature as Select<int>(int),
    // but its formal parameter is !!0. The slot requires System.Int32.
    const auto choice = original.find_type(0, "StaticCases", "Choice").token;
    std::uint32_t trap = 0;
    for (std::uint32_t i = 1; i <= rows.rows(6); ++i) {
        const auto candidate = original.image(0).method(0x06000000u | i);
        if (candidate.owner == choice && candidate.name == "Trap") {
            trap = i;
        }
    }
    require(trap != 0, "Missing generic signature decoy");
    for (std::uint32_t i = 1; i <= rows.rows(25); ++i) {
        const auto row = 0x19000000u | i;
        if (rows.column(row, 0) == (choice & 0xffffff)) {
            replace_index(mutated, rows, row, 1, trap << 1);
        }
    }
    {
        const metadata::CliImage image(view(mutated));
        const BindingScope scope({&image, &core.image(), &runtime.image()}, {&core, &runtime});
        InstantiationTable table(scope);
        const auto receiver = table.bind_type_in(table.module_type(0), choice);
        const auto generic = table.bind_method(caller(table), 0x2b000004);
        rejected([&] { resolve_static_interface(table, receiver, generic); }, Error::BadImage);
    }
    mutated = bytes;
    replace_index(mutated, rows, duplicate, 2, rows.column(first, 2));
    check(mutated, false, Error::BadImage);
    check(mutated, true, Error::BadImage);
    mutated = bytes;
    replace_index(mutated, rows, first, 1, rows.column(alternate, 1));
    check(mutated, false, Error::BadImage);
    check(mutated, true, Error::BadImage);

    // The concrete method with a matching name cannot stand in for a missing
    // implementation, including when the bound mentions only IChild<int>.
    mutated = bytes;
    replace_index(mutated, rows, first, 2, rows.column(duplicate, 2));
    check(mutated, false, Error::Unsupported);
    check(mutated, true, Error::Unsupported);

    // Replace Factory<T>'s struct flag with a class constraint. Its valid
    // MethodImpl and closed body signature alone cannot authorize the call.
    mutated = bytes;
    const auto factory_key = (base.type(args[1]).definition.token & 0xffffff) << 1;
    for (std::uint32_t row = 1; row <= rows.rows(42); ++row) {
        const auto token = 0x2a000000u | row;
        if (rows.column(token, 2) == factory_key) {
            replace_index(mutated, rows, token, 1, 4);
        }
    }
    require(mutated != bytes, "Factory constraint not changed");
    check(mutated, false, Error::BadImage, 1);
    check(mutated, true, Error::BadImage, 1);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 4, "Expected CoreLib, Runtime and user assembly");
        const loader::FrameworkInput core(view(read(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput runtime(view(read(argv[2])), "win-x64", loader::FrameworkRole::Runtime);
        const auto bytes = read(argv[3]);
        const metadata::CliImage cases(view(bytes));
        const BindingScope scope({&cases, &core.image(), &runtime.image()}, {&core, &runtime});
        numeric(scope);
        user(scope);
        execution(scope);
        invalid_images(bytes, scope, core, runtime);
        invalid_open(bytes, scope, core, runtime);
        std::puts("Generic static interface witnesses and MethodImpl conflict checks passed");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s, token %08x, offset %08x\n", failure.reason, failure.token, failure.file_offset);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    return 1;
}
