#include "bcl/net10/generic_factory.h"
#include "bcl/net10/service_catalog.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/dispatch_plan.h"
#include "prepare/managed_plan.h"
#include "prepare/obligations.h"
#include "runtime/call_driver.h"
#include "types/layout_table.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using Index = std::uint32_t;

void check(bool ok, const char* detail) {
    if (!ok) {
        throw std::runtime_error(detail);
    }
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<std::uint8_t> data(std::istreambuf_iterator<char>{file}, {});
    check(!data.empty() && data.size() <= UINT32_MAX, "invalid fixture");
    return data;
}

Bytes view(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<Index>(data.size())};
}

template<class Action>
void rejects(Action action, Error expected = Error::Unsupported) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        throw;
    }
    throw std::runtime_error("expected failure did not occur");
}

template<class Action>
void rejects_at(Action action, Error expected, Index token, Index il_offset) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected && failure.token == token && failure.il_offset == il_offset) {
            return;
        }
        throw;
    }
    throw std::runtime_error("expected located failure did not occur");
}

Index find_method_token(const metadata::CliImage& image, Index type_token, std::string_view name) {
    const auto& tables = image.tables();
    const Index row = type_token & 0x00ffffffu;
    const Index begin = tables.column(type_token, 5);
    const Index end = row < tables.rows(2) ? tables.column(type_token + 1, 5) : tables.rows(6) + 1;
    Index found = 0;
    for (Index i = begin; i < end; ++i) {
        const auto method = image.method(0x06000000u | i);
        if (method.name == name) {
            check(!found, "ambiguous method lookup");
            found = method.token;
        }
    }
    check(found != 0, "missing method lookup");
    return found;
}

struct CoreSymbols {
    Index core_image = 0;
    types::MethodId create_eq = 0;
    types::MethodId create_cmp = 0;
    types::MethodId object_ctor = 0;
    types::TypeId open_eq_comparer = 0;
    types::TypeId open_cmp = 0;
    types::TypeId open_generic_eq = 0;
    types::TypeId open_generic_cmp = 0;
    types::TypeId open_sort_helper = 0;
    types::TypeId open_generic_sort_helper = 0;
    types::TypeId open_iequatable = 0;
    types::TypeId open_icomparable = 0;
    types::TypeId open_nullable = 0;
    types::TypeId open_span = 0;
    types::TypeId open_ro_span = 0;
    types::TypeId string_eq_type = 0;
    types::MethodId string_eq_ctor = 0;
    types::MethodId non_randomized_get = 0;
    Index eq_get_default_token = 0;
    Index cmp_get_default_token = 0;
    Index sort_get_default_token = 0;
    Index sort_create_token = 0;
    Index sort_ctor_token = 0;
    Index generic_eq_ctor_token = 0;
    Index generic_cmp_ctor_token = 0;
    Index generic_sort_ctor_token = 0;
    types::MethodId make_generic_type = 0;
    types::MethodId is_assignable_from = 0;
    types::MethodId is_assignable_to = 0;
    types::MethodId create_instance_for_param = 0;
    types::TypeId type_string = 0;
    types::TypeId type_int = 0;
    types::TypeId type_long = 0;
    types::TypeId type_object = 0;
    types::TypeId type_exception = 0;
    types::TypeId type_plain_struct = 0;
};

CoreSymbols resolve_core_symbols(types::InstantiationTable& table) {
    CoreSymbols sym;
    const auto& scope = table.scope();
    sym.core_image = scope.core_library().value();
    const auto& core = scope.image(sym.core_image);

    const auto helpers = scope.find_type(sym.core_image, "System.Collections.Generic", "ComparerHelpers");
    sym.create_eq = table.entry({sym.core_image, find_method_token(core, helpers.token, "CreateDefaultEqualityComparer")});
    sym.create_cmp = table.entry({sym.core_image, find_method_token(core, helpers.token, "CreateDefaultComparer")});
    check(table.method(sym.create_eq).definition.token == 0x0600a2bd &&
          table.method(sym.create_cmp).definition.token == 0x0600a2bc,
          "unexpected ComparerHelpers tokens");

    const auto obj_def = scope.find_type(sym.core_image, "System", "Object");
    sym.object_ctor = table.entry({sym.core_image, find_method_token(core, obj_def.token, ".ctor")});

    const auto eq_def = scope.find_type(sym.core_image, "System.Collections.Generic", "EqualityComparer`1");
    const auto cmp_def = scope.find_type(sym.core_image, "System.Collections.Generic", "Comparer`1");
    const auto geq_def = scope.find_type(sym.core_image, "System.Collections.Generic", "GenericEqualityComparer`1");
    const auto gcmp_def = scope.find_type(sym.core_image, "System.Collections.Generic", "GenericComparer`1");
    const auto ash_def = scope.find_type(sym.core_image, "System.Collections.Generic", "ArraySortHelper`1");
    const auto gash_def = scope.find_type(sym.core_image, "System.Collections.Generic", "GenericArraySortHelper`1");
    const auto ieq_def = scope.find_type(sym.core_image, "System", "IEquatable`1");
    const auto icmp_def = scope.find_type(sym.core_image, "System", "IComparable`1");
    const auto nul_def = scope.find_type(sym.core_image, "System", "Nullable`1");
    const auto span_def = scope.find_type(sym.core_image, "System", "Span`1");
    const auto rospan_def = scope.find_type(sym.core_image, "System", "ReadOnlySpan`1");
    const auto seq_def = scope.find_type(sym.core_image, "System.Collections.Generic", "StringEqualityComparer");
    const auto nr_def = scope.find_type(sym.core_image, "System.Collections.Generic",
                                        "NonRandomizedStringEqualityComparer");
    const auto plain_def = scope.find_type(sym.core_image, "System.Runtime.CompilerServices",
                                           "AsyncVoidMethodBuilder");

    sym.open_eq_comparer = table.bind_type_token(sym.create_eq, eq_def.token);
    sym.open_cmp = table.bind_type_token(sym.create_cmp, cmp_def.token);
    sym.open_generic_eq = table.bind_type_token(sym.create_eq, geq_def.token);
    sym.open_generic_cmp = table.bind_type_token(sym.create_cmp, gcmp_def.token);
    sym.open_sort_helper = table.bind_type_token(sym.create_cmp, ash_def.token);
    sym.open_generic_sort_helper = table.bind_type_token(sym.create_cmp, gash_def.token);
    sym.open_iequatable = table.bind_type_token(sym.create_eq, ieq_def.token);
    sym.open_icomparable = table.bind_type_token(sym.create_cmp, icmp_def.token);
    sym.open_nullable = table.bind_type_token(sym.create_eq, nul_def.token);
    sym.open_span = table.bind_type_token(sym.create_eq, span_def.token);
    sym.open_ro_span = table.bind_type_token(sym.create_eq, rospan_def.token);

    sym.string_eq_type = table.bind_type(sym.create_eq, seq_def.token);
    sym.string_eq_ctor = table.declared_method(sym.string_eq_type, find_method_token(core, seq_def.token, ".ctor"));
    sym.non_randomized_get = table.entry({sym.core_image, find_method_token(core, nr_def.token, "GetStringComparer")});
    sym.eq_get_default_token = find_method_token(core, eq_def.token, "get_Default");
    sym.cmp_get_default_token = find_method_token(core, cmp_def.token, "get_Default");
    sym.sort_get_default_token = find_method_token(core, ash_def.token, "get_Default");
    sym.sort_create_token = find_method_token(core, ash_def.token, "CreateArraySortHelper");
    sym.sort_ctor_token = find_method_token(core, ash_def.token, ".ctor");
    sym.generic_eq_ctor_token = find_method_token(core, geq_def.token, ".ctor");
    sym.generic_cmp_ctor_token = find_method_token(core, gcmp_def.token, ".ctor");
    sym.generic_sort_ctor_token = find_method_token(core, gash_def.token, ".ctor");
    check(sym.sort_create_token == 0x0600a27bu && sym.generic_sort_ctor_token == 0x0600a296u,
          "unexpected ArraySortHelper tokens");
    sym.make_generic_type = table.entry({sym.core_image, 0x06000b2cu});
    sym.is_assignable_from = table.entry({sym.core_image, 0x06000b47u});
    sym.is_assignable_to = table.entry({sym.core_image, 0x06000aceu});
    sym.create_instance_for_param = table.entry({sym.core_image, 0x06000712u});

    sym.type_string = table.primitive(0x0e);
    sym.type_int = table.primitive(0x08);
    sym.type_long = table.primitive(0x0a);
    sym.type_object = table.primitive(0x1c);
    sym.type_exception = table.core_type("Exception");
    sym.type_plain_struct = table.bind_type(sym.create_eq, plain_def.token);
    check(table.is_value_type(sym.type_plain_struct) && !types::is_byref_like(table, sym.type_plain_struct),
          "expected ordinary CoreLib value type");
    return sym;
}

types::MethodId equality_get_default(types::InstantiationTable& table, const CoreSymbols& sym, types::TypeId arg) {
    const auto owner = table.construct_unary(sym.open_eq_comparer, arg);
    return table.declared_method(owner, sym.eq_get_default_token);
}

types::MethodId comparer_get_default(types::InstantiationTable& table, const CoreSymbols& sym, types::TypeId arg) {
    const auto owner = table.construct_unary(sym.open_cmp, arg);
    return table.declared_method(owner, sym.cmp_get_default_token);
}

types::MethodId generic_eq_ctor(types::InstantiationTable& table, const CoreSymbols& sym, types::TypeId arg) {
    const auto owner = table.construct_unary(sym.open_generic_eq, arg);
    return table.declared_method(owner, sym.generic_eq_ctor_token);
}

types::MethodId generic_cmp_ctor(types::InstantiationTable& table, const CoreSymbols& sym, types::TypeId arg) {
    const auto owner = table.construct_unary(sym.open_generic_cmp, arg);
    return table.declared_method(owner, sym.generic_cmp_ctor_token);
}

types::MethodId sort_get_default(types::InstantiationTable& table, const CoreSymbols& sym, types::TypeId arg) {
    const auto owner = table.construct_unary(sym.open_sort_helper, arg);
    return table.declared_method(owner, sym.sort_get_default_token);
}

types::MethodId sort_create(types::InstantiationTable& table, const CoreSymbols& sym, types::TypeId arg) {
    const auto owner = table.construct_unary(sym.open_sort_helper, arg);
    return table.declared_method(owner, sym.sort_create_token);
}

types::MethodId sort_ctor(types::InstantiationTable& table, const CoreSymbols& sym, types::TypeId arg) {
    const auto owner = table.construct_unary(sym.open_sort_helper, arg);
    return table.declared_method(owner, sym.sort_ctor_token);
}

types::MethodId generic_sort_ctor(types::InstantiationTable& table, const CoreSymbols& sym, types::TypeId arg) {
    const auto owner = table.construct_unary(sym.open_generic_sort_helper, arg);
    return table.declared_method(owner, sym.generic_sort_ctor_token);
}

void test_prove_factory(types::InstantiationTable& table, const CoreSymbols& sym) {
    using ir::Fact;
    using ir::FactKind;

    // Unrelated CoreLib method returns an empty proof without rejecting.
    const auto unrelated = prove_factory(table, sym.object_ctor, {Fact{FactKind::Type, sym.type_string}});
    check(!unrelated.caller && unrelated.targets.empty(), "unrelated method matched generic factory");

    // CreateDefaultEqualityComparer(typeof(string)) takes the direct
    // StringEqualityComparer path: valid proof, empty activation target list.
    const auto eq_str = prove_factory(table, sym.create_eq, {Fact{FactKind::Type, sym.type_string}});
    check(eq_str.caller == sym.create_eq && eq_str.reverse && eq_str.targets.empty() &&
          eq_str.definition == sym.open_iequatable &&
          table.type(eq_str.prototype).definition == table.type(sym.open_generic_eq).definition,
          "wrong string equality factory proof");

    // CreateDefaultEqualityComparer(typeof(int)) and typeof(long) keep exact
    // unary GenericEqualityComparer<T> activation proofs.
    const auto eq_int = prove_factory(table, sym.create_eq, {Fact{FactKind::Type, sym.type_int}});
    check(eq_int.caller == sym.create_eq && eq_int.reverse && eq_int.targets.size() == 1 &&
          eq_int.definition == eq_str.definition && eq_int.prototype == eq_str.prototype &&
          eq_int.targets[0].argument == sym.type_int &&
          eq_int.targets[0].interface_type == table.construct_unary(sym.open_iequatable, sym.type_int) &&
          eq_int.targets[0].constructor == generic_eq_ctor(table, sym, sym.type_int),
          "wrong int equality factory proof");

    const auto eq_long = prove_factory(table, sym.create_eq, {Fact{FactKind::Type, sym.type_long}});
    check(eq_long.targets.size() == 1 && eq_long.targets[0].argument == sym.type_long &&
          eq_long.targets[0].constructor == generic_eq_ctor(table, sym, sym.type_long),
          "wrong long equality factory proof");

    // CreateDefaultComparer(typeof(string)) has no string shortcut in CoreLib IL
    // and continues to activate GenericComparer<string> via IComparable<string>.
    const auto cmp_str = prove_factory(table, sym.create_cmp, {Fact{FactKind::Type, sym.type_string}});
    check(cmp_str.caller == sym.create_cmp && !cmp_str.reverse && cmp_str.targets.size() == 1 &&
          cmp_str.definition == sym.open_icomparable &&
          table.type(cmp_str.prototype).definition == table.type(sym.open_generic_cmp).definition &&
          cmp_str.targets[0].argument == sym.type_string &&
          cmp_str.targets[0].constructor == generic_cmp_ctor(table, sym, sym.type_string),
          "wrong string comparer factory proof");

    const auto cmp_int = prove_factory(table, sym.create_cmp, {Fact{FactKind::Type, sym.type_int}});
    check(cmp_int.targets.size() == 1 && cmp_int.targets[0].argument == sym.type_int &&
          cmp_int.targets[0].constructor == generic_cmp_ctor(table, sym, sym.type_int),
          "wrong int comparer factory proof");

    // Invalid fact shapes must reject.
    rejects([&] { prove_factory(table, sym.create_eq, {}); });
    rejects([&] { prove_factory(table, sym.create_eq,
                                {Fact{FactKind::Type, sym.type_string}, Fact{FactKind::Type, sym.type_int}}); });
    rejects([&] { prove_factory(table, sym.create_eq, {Fact{}}); });
    rejects([&] { prove_factory(table, sym.create_eq, {Fact{FactKind::I32, sym.type_string}}); });
    rejects([&] { prove_factory(table, sym.create_eq, {Fact{FactKind::TypeToken, sym.type_string}}); });
    rejects([&] { prove_factory(table, sym.create_eq, {Fact{FactKind::NonNull}}); });
    rejects([&] { prove_factory(table, sym.create_eq, {Fact{FactKind::Null}}); });
    rejects([&] { prove_factory(table, sym.create_eq, {Fact{FactKind::Type, 0}}); });

    // Open generic definitions and byref-like types must reject.
    const auto span_int = table.construct_unary(sym.open_span, sym.type_int);
    const auto ro_span_char = table.construct_unary(sym.open_ro_span, table.primitive(0x03));
    for (const auto bad : {sym.open_iequatable, sym.open_nullable, sym.open_eq_comparer,
                           span_int, ro_span_char}) {
        rejects([&] { prove_factory(table, sym.create_eq, {Fact{FactKind::Type, bad}}); });
        rejects([&] { prove_factory(table, sym.create_cmp, {Fact{FactKind::Type, bad}}); });
    }

    // Non-IEquatable / non-IComparable closed non-generic non-enum nominal types
    // bind the ObjectEqualityComparer<T> / ObjectComparer<T> fallback constructors.
    for (const auto fallback : {sym.type_object, sym.type_exception, sym.type_plain_struct}) {
        const auto eq_proof = prove_factory(table, sym.create_eq, {Fact{FactKind::Type, fallback}});
        check(eq_proof.targets.size() == 1 && eq_proof.targets[0].argument == fallback &&
              eq_proof.is_fallback_constructor(table, eq_proof.targets[0].constructor) &&
              !eq_proof.is_primary_constructor(table, eq_proof.targets[0].constructor),
              "expected ObjectEqualityComparer<T> fallback proof");
        const auto cmp_proof = prove_factory(table, sym.create_cmp, {Fact{FactKind::Type, fallback}});
        check(cmp_proof.targets.size() == 1 && cmp_proof.targets[0].argument == fallback &&
              cmp_proof.is_fallback_constructor(table, cmp_proof.targets[0].constructor) &&
              !cmp_proof.is_primary_constructor(table, cmp_proof.targets[0].constructor),
              "expected ObjectComparer<T> fallback proof");
    }
    // Nullable<T> and enums remain rejected on the generic factory path.
    const auto nullable_int = table.construct_unary(sym.open_nullable, sym.type_int);
    const auto day_enum = table.bind_type(
        sym.create_eq, table.scope().find_type(sym.core_image, "System", "DayOfWeek").token);
    for (const auto unsupported : {nullable_int, day_enum}) {
        rejects([&] { prove_factory(table, sym.create_eq, {Fact{FactKind::Type, unsupported}}); });
        rejects([&] { prove_factory(table, sym.create_cmp, {Fact{FactKind::Type, unsupported}}); });
    }

    // ArraySortHelper<T>::CreateArraySortHelper (0x0600a27b): comparable types
    // bind GenericArraySortHelper<T>::.ctor; non-comparable closed types record
    // constructor == 0 so IL_0014 folds to 0 and selects ArraySortHelper<T>::.ctor.
    for (const auto comparable : {sym.type_int, sym.type_long, sym.type_string}) {
        const auto caller = sort_create(table, sym, comparable);
        const auto proof = prove_factory(table, caller, {});
        check(proof.caller == caller && !proof.reverse && proof.sort_helper &&
              proof.definition == sym.open_icomparable &&
              table.type(proof.prototype).definition == table.type(sym.open_generic_sort_helper).definition &&
              proof.targets.size() == 1 && proof.targets[0].argument == comparable &&
              proof.targets[0].interface_type == table.construct_unary(sym.open_icomparable, comparable) &&
              proof.targets[0].constructor == generic_sort_ctor(table, sym, comparable),
              "wrong comparable ArraySortHelper factory proof");
        // Strictly scoped GenericFactory::service(): never MakeUnaryType, exact offsets/ops/tokens only.
        check(proof.service(table, sym.make_generic_type, ir::ManagedOp::CallVirt, 0x1du) == Service::Managed &&
              proof.service(table, sym.make_generic_type, ir::ManagedOp::CallVirt, 0x36u) == Service::Managed &&
              proof.service(table, sym.make_generic_type, ir::ManagedOp::CallVirt, 0x14u) == Service::Managed,
              "ArraySortHelper must never authorize MakeUnaryType");
        check(proof.service(table, sym.is_assignable_from, ir::ManagedOp::CallVirt, 0x14u) == Service::TypeAssignable &&
              proof.service(table, sym.is_assignable_from, ir::ManagedOp::CallVirt, 0x23u) == Service::Managed &&
              proof.service(table, sym.is_assignable_from, ir::ManagedOp::Call, 0x14u) == Service::Managed &&
              proof.service(table, sym.is_assignable_to, ir::ManagedOp::CallVirt, 0x14u) == Service::Managed,
              "ArraySortHelper TypeAssignable service scoping mismatch");
        check(proof.service(table, sym.create_instance_for_param, ir::ManagedOp::Call, 0x39u) == Service::ActivateGeneric &&
              proof.service(table, sym.create_instance_for_param, ir::ManagedOp::Call, 0x3au) == Service::Managed &&
              proof.service(table, sym.create_instance_for_param, ir::ManagedOp::CallVirt, 0x39u) == Service::Managed,
              "ArraySortHelper ActivateGeneric service scoping mismatch");
        rejects([&] { prove_factory(table, caller, {Fact{FactKind::Type, comparable}}); });
    }
    for (const auto non_comparable : {sym.type_object, sym.type_exception, sym.type_plain_struct}) {
        const auto caller = sort_create(table, sym, non_comparable);
        const auto proof = prove_factory(table, caller, {});
        check(proof.caller == caller && !proof.reverse && proof.sort_helper &&
              proof.targets.size() == 1 && proof.targets[0].argument == non_comparable &&
              proof.targets[0].interface_type == table.construct_unary(sym.open_icomparable, non_comparable) &&
              proof.targets[0].constructor == 0,
              "wrong non-comparable ArraySortHelper factory proof");
    }
}

void test_bind_factory_orders(types::InstantiationTable& table, const CoreSymbols& sym) {
    using ir::Fact;
    using ir::FactKind;
    const auto fact = [](types::TypeId id) { return std::vector<Fact>{Fact{FactKind::Type, id}}; };

    // String only, then repeated string (idempotent, empty targets).
    {
        prepare::DispatchPlan dispatch;
        check(dispatch.bind_factory(table, sym.create_eq, fact(sym.type_string)), "first string bind");
        const auto* slot = dispatch.factory(sym.create_eq);
        check(slot && slot->reverse && slot->targets.empty(), "string-only slot");
        check(!dispatch.bind_factory(table, sym.create_eq, fact(sym.type_string)), "repeat string bind");
        check(slot->targets.empty(), "repeat string mutated targets");
    }

    // String first, then int.
    {
        prepare::DispatchPlan dispatch;
        check(dispatch.bind_factory(table, sym.create_eq, fact(sym.type_string)), "string before int");
        check(dispatch.bind_factory(table, sym.create_eq, fact(sym.type_int)), "int after string");
        const auto* slot = dispatch.factory(sym.create_eq);
        check(slot && slot->targets.size() == 1 && slot->targets[0].argument == sym.type_int,
              "string-then-int targets");
        check(!dispatch.bind_factory(table, sym.create_eq, fact(sym.type_int)), "repeat int after string");
    }

    // Int first, then string (regression for empty proof.targets).
    {
        prepare::DispatchPlan dispatch;
        check(dispatch.bind_factory(table, sym.create_eq, fact(sym.type_int)), "int before string");
        check(!dispatch.bind_factory(table, sym.create_eq, fact(sym.type_string)), "string after int");
        const auto* slot = dispatch.factory(sym.create_eq);
        check(slot && slot->targets.size() == 1 && slot->targets[0].argument == sym.type_int,
              "int-then-string targets");
    }

    // Multiple generic targets plus string in either order, plus independent
    // Comparer<string> slot and failed Nullable<int> binding leaving state intact.
    {
        prepare::DispatchPlan dispatch;
        check(dispatch.bind_factory(table, sym.create_eq, fact(sym.type_int)), "int bind");
        check(dispatch.bind_factory(table, sym.create_eq, fact(sym.type_long)), "long bind");
        check(!dispatch.bind_factory(table, sym.create_eq, fact(sym.type_string)), "string after int/long");
        check(dispatch.bind_factory(table, sym.create_cmp, fact(sym.type_string)), "comparer string bind");
        const auto nullable_int = table.construct_unary(sym.open_nullable, sym.type_int);
        rejects([&] { dispatch.bind_factory(table, sym.create_eq, fact(nullable_int)); });

        const auto* eq_slot = dispatch.factory(sym.create_eq);
        const auto* cmp_slot = dispatch.factory(sym.create_cmp);
        check(eq_slot && eq_slot->reverse && eq_slot->targets.size() == 2 &&
              eq_slot->targets[0].argument == sym.type_int &&
              eq_slot->targets[1].argument == sym.type_long,
              "multi-target equality slot corrupted");
        check(cmp_slot && !cmp_slot->reverse && cmp_slot->targets.size() == 1 &&
              cmp_slot->targets[0].argument == sym.type_string,
              "comparer slot corrupted");
    }
}

bool plan_has_method(const prepare::CallPlan& plan, types::MethodId target) {
    for (const auto& method : plan.methods) {
        if (method.id == target) {
            return true;
        }
    }
    return false;
}

const prepare::PlannedMethod* find_planned(const prepare::CallPlan& plan, types::MethodId target) {
    for (const auto& method : plan.methods) {
        if (method.id == target) {
            return &method;
        }
    }
    return nullptr;
}

void verify_plan_invariants(types::InstantiationTable& table, const prepare::CallPlan& plan) {
    Index review = 1u << 24;
    prepare::validate_obligations(table, plan, review);
    for (const auto& method : plan.methods) {
        const auto code = interp::encode(method.checked);
        interp::verify_encoding(method.checked, code);
    }
}

void test_corelib_plans(types::InstantiationTable& table, const CoreSymbols& sym) {
    const auto geq_str_ctor = generic_eq_ctor(table, sym, sym.type_string);
    const auto geq_int_ctor = generic_eq_ctor(table, sym, sym.type_int);
    const auto gcmp_str_ctor = generic_cmp_ctor(table, sym, sym.type_string);

    // 1. EqualityComparer<string>.Default alone: Type::op_Equality folds to 1,
    // no factory_service sites survive, StringEqualityComparer::.ctor is present,
    // GenericEqualityComparer<string>::.ctor is never admitted.
    {
        const auto entry = equality_get_default(table, sym, sym.type_string);
        const auto plan = prepare::plan_managed(table, entry);
        verify_plan_invariants(table, plan);

        const auto* factory = plan.dispatch.factory(sym.create_eq);
        check(factory && factory->reverse && factory->targets.empty() &&
              factory->definition == sym.open_iequatable &&
              table.type(factory->prototype).definition == table.type(sym.open_generic_eq).definition,
              "string default plan factory mismatch");

        const auto* helper = find_planned(plan, sym.create_eq);
        check(helper != nullptr, "missing CreateDefaultEqualityComparer in plan");
        for (const auto& site : helper->checked.sites) {
            check(!factory_service(static_cast<Service>(site.binding.service)),
                  "unexpected surviving factory_service site for string-only comparer");
        }
        check(plan_has_method(plan, sym.string_eq_ctor), "missing StringEqualityComparer::.ctor");
        check(!plan_has_method(plan, geq_str_ctor), "GenericEqualityComparer<string> must not be admitted");

        Index activation_obligations = 0;
        Index review = 1u << 24;
        prepare::collect_obligations(table, plan, [&](const prepare::CallObligation& item) {
            if (item.kind == prepare::ObligationKind::Activation) {
                ++activation_obligations;
            }
        }, review);
        check(activation_obligations == 0, "string-only comparer emitted generic activation obligations");
    }

    // 2. EqualityComparer<int>.Default: keeps exact 1-target generic activation.
    {
        const auto entry = equality_get_default(table, sym, sym.type_int);
        const auto plan = prepare::plan_managed(table, entry);
        verify_plan_invariants(table, plan);

        const auto* factory = plan.dispatch.factory(sym.create_eq);
        check(factory && factory->reverse && factory->targets.size() == 1 &&
              factory->targets[0].argument == sym.type_int &&
              factory->targets[0].constructor == geq_int_ctor,
              "int default plan factory mismatch");
        check(plan_has_method(plan, geq_int_ctor), "missing GenericEqualityComparer<int>::.ctor");
        check(!plan_has_method(plan, sym.string_eq_ctor),
              "int-only comparer should fold away StringEqualityComparer branch");
    }

    // 3. Comparer<string>.Default: keeps GenericComparer<string> activation.
    {
        const auto entry = comparer_get_default(table, sym, sym.type_string);
        const auto plan = prepare::plan_managed(table, entry);
        verify_plan_invariants(table, plan);

        const auto* factory = plan.dispatch.factory(sym.create_cmp);
        check(factory && !factory->reverse && factory->targets.size() == 1 &&
              factory->targets[0].argument == sym.type_string &&
              factory->targets[0].constructor == gcmp_str_ctor,
              "string comparer plan mismatch");
        check(plan_has_method(plan, gcmp_str_ctor), "missing GenericComparer<string>::.ctor");
    }

    // 4. NonRandomizedStringEqualityComparer.GetStringComparer: exercises
    // EqualityComparer<string>.Default through the real CoreLib dictionary path.
    {
        const auto plan = prepare::plan_managed(table, sym.non_randomized_get);
        verify_plan_invariants(table, plan);
        const auto* factory = plan.dispatch.factory(sym.create_eq);
        check(factory && factory->reverse && factory->targets.empty(),
              "NonRandomizedStringEqualityComparer factory proof mismatch");
        check(plan_has_method(plan, sym.string_eq_ctor),
              "NonRandomizedStringEqualityComparer missing StringEqualityComparer::.ctor");
        check(!plan_has_method(plan, geq_str_ctor),
              "NonRandomizedStringEqualityComparer admitted GenericEqualityComparer<string>");
    }

    // 5. Fallback CoreLib plans: object, Exception, plain struct plan cleanly via
    // ObjectEqualityComparer<T> / ObjectComparer<T>, while Nullable<int> and enums reject cleanly.
    for (const auto fallback : {sym.type_object, sym.type_exception, sym.type_plain_struct}) {
        const auto eq_plan = prepare::plan_managed(table, equality_get_default(table, sym, fallback));
        verify_plan_invariants(table, eq_plan);
        const auto cmp_plan = prepare::plan_managed(table, comparer_get_default(table, sym, fallback));
        verify_plan_invariants(table, cmp_plan);
    }
    const auto nullable_int = table.construct_unary(sym.open_nullable, sym.type_int);
    const auto day_enum = table.bind_type(
        sym.create_eq, table.scope().find_type(sym.core_image, "System", "DayOfWeek").token);
    for (const auto unsupported : {nullable_int, day_enum}) {
        rejects_at([&] { prepare::plan_managed(table, equality_get_default(table, sym, unsupported)); },
                   Error::Unsupported, 0x0600a2c7, 0x0000000a);
        rejects_at([&] { prepare::plan_managed(table, comparer_get_default(table, sym, unsupported)); },
                   Error::Unsupported, 0x0600a2b5, 0x0000000a);
    }

    // 6. ArraySortHelper<int/string>.Default: activates GenericArraySortHelper<T>,
    // folds out ArraySortHelper<T>::.ctor, emits 1 Activation obligation, and rejects tampered sites.
    for (const auto comparable : {sym.type_int, sym.type_string}) {
        const auto entry = sort_get_default(table, sym, comparable);
        const auto helper_id = sort_create(table, sym, comparable);
        const auto gctor = generic_sort_ctor(table, sym, comparable);
        const auto plan = prepare::plan_managed(table, entry);
        verify_plan_invariants(table, plan);

        const auto* factory = plan.dispatch.factory(helper_id);
        check(factory && factory->sort_helper && !factory->reverse &&
              factory->targets.size() == 1 && factory->targets[0].argument == comparable &&
              factory->targets[0].constructor == gctor,
              "comparable ArraySortHelper plan factory mismatch");
        check(plan_has_method(plan, gctor), "missing GenericArraySortHelper<T>::.ctor");
        check(!plan_has_method(plan, sort_ctor(table, sym, comparable)),
              "comparable ArraySortHelper should fold away fallback .ctor");

        const auto* helper = find_planned(plan, helper_id);
        check(helper != nullptr, "missing CreateArraySortHelper in plan");
        Index assignable_sites = 0;
        Index activate_sites = 0;
        for (const auto& site : helper->checked.sites) {
            const auto svc = static_cast<Service>(site.binding.service);
            check(svc != Service::MakeUnaryType, "unexpected MakeUnaryType in CreateArraySortHelper");
            if (svc == Service::TypeAssignable) ++assignable_sites;
            if (svc == Service::ActivateGeneric) ++activate_sites;
        }
        check(assignable_sites == 1 && activate_sites == 1, "expected TypeAssignable + ActivateGeneric");

        Index activation_obligations = 0;
        Index review = 1u << 24;
        prepare::collect_obligations(table, plan, [&](const prepare::CallObligation& item) {
            if (item.kind == prepare::ObligationKind::Activation) ++activation_obligations;
        }, review);
        check(activation_obligations == 1, "comparable ArraySortHelper expected 1 activation obligation");

        // Tamper: swapping TypeAssignable -> MakeUnaryType or ActivateGeneric must reject via GenericFactory::service.
        for (const auto forged : {Service::MakeUnaryType, Service::ActivateGeneric}) {
            for (const auto& s : helper->checked.sites) {
                if (static_cast<Service>(s.binding.service) == Service::TypeAssignable) {
                    check(factory->service(table, s.binding.symbol, s.op, s.il_offset) != forged,
                          "GenericFactory::service accepted forged service at IL_0014");
                }
            }
        }
    }

    // 7. ArraySortHelper<object/plain_struct>.Default: constructor == 0 folds IL_0014 to 0,
    // selects ArraySortHelper<T>::.ctor, emits 0 Activation obligations, and rejects forged ActivateGeneric.
    for (const auto non_comparable : {sym.type_object, sym.type_plain_struct}) {
        const auto entry = sort_get_default(table, sym, non_comparable);
        const auto helper_id = sort_create(table, sym, non_comparable);
        const auto fallback_ctor = sort_ctor(table, sym, non_comparable);
        const auto plan = prepare::plan_managed(table, entry);
        verify_plan_invariants(table, plan);

        const auto* factory = plan.dispatch.factory(helper_id);
        check(factory && factory->sort_helper && !factory->reverse &&
              factory->targets.size() == 1 && factory->targets[0].argument == non_comparable &&
              factory->targets[0].constructor == 0,
              "non-comparable ArraySortHelper plan factory mismatch");
        check(plan_has_method(plan, fallback_ctor), "missing fallback ArraySortHelper<T>::.ctor");

        const auto* helper = find_planned(plan, helper_id);
        check(helper != nullptr, "missing CreateArraySortHelper in non-comparable plan");
        Index assignable_sites = 0;
        for (const auto& site : helper->checked.sites) {
            const auto svc = static_cast<Service>(site.binding.service);
            check(svc != Service::MakeUnaryType && svc != Service::ActivateGeneric,
                  "non-comparable CreateArraySortHelper must not retain MakeUnaryType or ActivateGeneric");
            if (svc == Service::TypeAssignable) ++assignable_sites;
        }
        check(assignable_sites == 1, "expected folded TypeAssignable site in non-comparable plan");

        Index activation_obligations = 0;
        Index review = 1u << 24;
        prepare::collect_obligations(table, plan, [&](const prepare::CallObligation& item) {
            if (item.kind == prepare::ObligationKind::Activation) ++activation_obligations;
        }, review);
        check(activation_obligations == 0, "non-comparable ArraySortHelper emitted activation obligation");

        // Tamper (#381): forging ActivateGeneric when every target has constructor == 0 must reject
        // in validate_obligations.
        auto forged_plan = plan;
        for (auto& m : forged_plan.methods) {
            if (m.id != helper_id) continue;
            for (auto& s : m.checked.sites) {
                if (static_cast<Service>(s.binding.service) == Service::TypeAssignable) {
                    s.binding.service = static_cast<Index>(Service::ActivateGeneric);
                    s.il_offset = 0x39u;
                    s.binding.symbol = sym.create_instance_for_param;
                    s.binding.owner = {};
                    s.result = {ir::Kind::Ref, sym.type_object};
                    s.binding.value = s.result;
                }
            }
        }
        Index forged_work = 1u << 24;
        rejects([&] { prepare::validate_obligations(table, forged_plan, forged_work); }, Error::Unsupported);
    }
}

struct ConstructorTrace {
    std::vector<types::MethodId> expected;
    std::vector<Index> counts;

    static void visit(void* user, Index id, Index, Index) noexcept {
        auto* self = static_cast<ConstructorTrace*>(user);
        for (std::size_t i = 0; i < self->expected.size(); ++i) {
            if (self->expected[i] == id) {
                ++self->counts[i];
            }
        }
    }
};

void verify_tamper_empty_targets(prepare::CallPlan plan, types::MethodId helper_id) {
    vm::StaticState statics;
    const auto before = statics.retained_bytes();
    for (auto& method : plan.methods) {
        if (method.id != helper_id) {
            continue;
        }
        check(!method.checked.sites.empty(), "expected at least one managed site in helper");
        for (const auto forged : {Service::MakeUnaryType, Service::TypeAssignable, Service::ActivateGeneric}) {
            auto& site = method.checked.sites.front();
            const auto original = site.binding.service;
            site.binding.service = static_cast<Index>(forged);
            rejects([&] { runtime::compile_calls(plan, statics); }, Error::Unsupported);
            site.binding.service = original;
        }
    }
    check(statics.retained_bytes() == before, "tampered factory service published static state");
}

void verify_tamper_active_factory(prepare::CallPlan plan, types::MethodId helper_id) {
    vm::StaticState statics;
    const auto before = statics.retained_bytes();
    Index count = 0;
    for (auto& method : plan.methods) {
        if (method.id != helper_id) {
            continue;
        }
        for (auto& site : method.checked.sites) {
            if (!factory_service(static_cast<Service>(site.binding.service))) {
                continue;
            }
            ++count;
            const auto original = site.binding.service;
            site.binding.service = static_cast<Index>(
                original == static_cast<Index>(Service::TypeAssignable)
                    ? Service::MakeUnaryType : Service::TypeAssignable);
            rejects([&] { runtime::compile_calls(plan, statics); }, Error::Unsupported);
            site.binding.service = original;
        }
    }
    check(count == 3, "missing active factory service sites");
    check(statics.retained_bytes() == before, "tampered active factory published static state");
}

void run_user_case(types::InstantiationTable& table, types::LayoutTable& layouts,
                   const CoreSymbols& sym, Index user_token,
                   std::int32_t in_a, std::int32_t out_a,
                   std::int32_t in_b, std::int32_t out_b,
                   const std::vector<types::MethodId>& expected_ctors,
                   Index expected_factory_targets,
                   bool expect_comparer_slot = false) {
    const auto entry = table.entry({0, user_token});
    const auto plan = prepare::plan_managed(table, entry);
    verify_plan_invariants(table, plan);

    const auto geq_str_ctor = generic_eq_ctor(table, sym, sym.type_string);
    check(!plan_has_method(plan, geq_str_ctor), "GenericEqualityComparer<string> admitted in user plan");

    const auto slot_id = expect_comparer_slot ? sym.create_cmp : sym.create_eq;
    const auto* factory = plan.dispatch.factory(slot_id);
    check(factory && factory->targets.size() == expected_factory_targets, "unexpected user factory target count");

    if (expected_factory_targets == 0) {
        const auto* helper = find_planned(plan, slot_id);
        check(helper != nullptr, "missing factory helper in user plan");
        for (const auto& site : helper->checked.sites) {
            check(!factory_service(static_cast<Service>(site.binding.service)),
                  "unexpected factory_service site with zero generic targets");
        }
        verify_tamper_empty_targets(plan, slot_id);
    } else {
        verify_tamper_active_factory(plan, slot_id);
    }

    for (const bool stress : {false, true}) {
        vm::StaticState statics;
        vm::ManagedHeap heap(table, layouts);
        runtime::ManagedServices services{table, layouts, heap, stress};
        const auto program = runtime::compile_calls(plan, statics);

        ConstructorTrace trace{expected_ctors, std::vector<Index>(expected_ctors.size(), 0)};
        std::vector<Index> after_first;
        const std::pair<std::int32_t, std::int32_t> inputs[] = {{in_a, out_a}, {in_b, out_b}};
        for (std::size_t step = 0; step < 2; ++step) {
            const auto [arg, expected] = inputs[step];
            interp::Execution execution{200000};
            execution.user = &trace;
            execution.method_trace = ConstructorTrace::visit;
            runtime::CallStatus status{};
            const auto actual = runtime::invoke_calls(program, statics, &arg, 1, execution, {}, &status, &services);
            check(actual == expected && !status.faulted, "unexpected managed execution result");
            if (stress) {
                check(status.stress_collections > 0, "stress GC did not run");
            }
            if (step == 0) {
                for (const auto count : trace.counts) {
                    check(count > 0, "expected comparer constructor to execute on first call");
                }
                after_first = trace.counts;
            } else {
                // Static singleton initialization must not re-run comparer constructors.
                check(trace.counts == after_first, "comparer constructor re-executed on second call");
            }
        }
    }
}

void run_user_suite(const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    const auto sym = resolve_core_symbols(table);
    const auto& user = scope.image(0);

    const auto resolve = [&](const char* name) {
        return user.resolve_i32("Unrelated.Exercises", name, "i32(i32)");
    };

    const auto user_context = table.entry({0, resolve("EqCustomStruct")});
    const auto eq_struct_def = scope.find_type(0, "Unrelated", "EqStruct");
    const auto eq_class_def = scope.find_type(0, "Unrelated", "EqClass");
    const auto eq_struct_id = table.bind_type(user_context, eq_struct_def.token);
    const auto eq_class_id = table.bind_type(user_context, eq_class_def.token);

    const auto geq_int = generic_eq_ctor(table, sym, sym.type_int);
    const auto geq_long = generic_eq_ctor(table, sym, sym.type_long);
    const auto geq_struct = generic_eq_ctor(table, sym, eq_struct_id);
    const auto geq_class = generic_eq_ctor(table, sym, eq_class_id);
    const auto gcmp_str = generic_cmp_ctor(table, sym, sym.type_string);

    run_user_case(table, layouts, sym, resolve("EqStringCtor"), 13, 14, -5, -4, {sym.string_eq_ctor}, 0);
    run_user_case(table, layouts, sym, resolve("EqStringEquals"), 13, 2, -5, 4, {sym.string_eq_ctor}, 0);
    run_user_case(table, layouts, sym, resolve("EqStringNulls"), 13, 15, -5, 7, {sym.string_eq_ctor}, 0);
    run_user_case(table, layouts, sym, resolve("EqStringSingleton"), 13, 20, -5, 2, {sym.string_eq_ctor}, 0);
    run_user_case(table, layouts, sym, resolve("EqInt"), 13, 1, -5, 0, {geq_int}, 1);
    run_user_case(table, layouts, sym, resolve("EqStringThenInt"), 13, 11, -5, 0, {sym.string_eq_ctor, geq_int}, 1);
    run_user_case(table, layouts, sym, resolve("EqIntThenString"), 13, 11, -5, 0, {geq_int, sym.string_eq_ctor}, 1);
    run_user_case(table, layouts, sym, resolve("EqIntLongString"), 13, 7, -5, 0,
                  {geq_int, geq_long, sym.string_eq_ctor}, 2);
    run_user_case(table, layouts, sym, resolve("EqStringLongInt"), 13, 7, -5, 0,
                  {sym.string_eq_ctor, geq_long, geq_int}, 2);
    run_user_case(table, layouts, sym, resolve("EqCustomStruct"), 13, 5, -5, 6, {geq_struct}, 1);
    run_user_case(table, layouts, sym, resolve("EqCustomClass"), 13, 7, -5, 8, {geq_class}, 1);
    run_user_case(table, layouts, sym, resolve("EqStringThenCustom"), 13, 13, -5, 0,
                  {sym.string_eq_ctor, geq_struct}, 1);
    run_user_case(table, layouts, sym, resolve("EqCustomThenString"), 13, 13, -5, 0,
                  {geq_class, sym.string_eq_ctor}, 1);
    run_user_case(table, layouts, sym, resolve("DictStringCtorOnly"), 13, 13, -5, -5, {sym.string_eq_ctor}, 0);
    run_user_case(table, layouts, sym, resolve("DictStringWithCustomComparer"), 13, 13, -5, -5,
                  {sym.string_eq_ctor}, 0);
    run_user_case(table, layouts, sym, resolve("CmpString"), 13, 14, -5, -4, {gcmp_str}, 1, true);

    for (const auto* rejected : {"EqObject", "EqPlainStruct", "EqPlainClass"}) {
        rejects_at([&] { prepare::plan_managed(table, table.entry({0, resolve(rejected)})); },
                   Error::Unsupported, 0x0600a2c7, 0x0000000a);
    }
}

void run_core_suite(const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    const auto sym = resolve_core_symbols(table);
    test_prove_factory(table, sym);
    test_bind_factory_orders(table, sym);
    test_corelib_plans(table, sym);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2 || argc == 5,
              "usage: dict_comparer_test System.Private.CoreLib.dll "
              "[System.Runtime.dll System.Collections.dll UserCases.dll]");
        const loader::FrameworkInput core(view(read_file(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        if (argc == 2) {
            run_core_suite(types::BindingScope({&core.image()}, {&core}));
            std::puts("Dictionary and EqualityComparer generic factory CoreLib tests OK");
            return 0;
        }
        const loader::FrameworkInput runtime(view(read_file(argv[2])), "win-x64", loader::FrameworkRole::Runtime);
        const loader::FrameworkInput collections(view(read_file(argv[3])), "win-x64",
                                                 loader::FrameworkRole::Collections);
        const metadata::CliImage user(view(read_file(argv[4])));
        const types::BindingScope scope({&user, &core.image(), &runtime.image(), &collections.image()},
                                        {&core, &runtime, &collections});
        run_core_suite(scope);
        run_user_suite(scope);
        std::puts("Dictionary and EqualityComparer generic factory CoreLib + user tests OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token=%08x IL=%08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
