#include "bcl/net10/type_queries.h"
#include "bcl/net10/assembly_query.h"
#include "bcl/net10/core_bootstrap.h"
#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "il/verify.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "prepare/runtime_type.h"
#include "runtime/call_driver.h"
#include "types/layout_table.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using types::InstantiationTable;
using ir::Kind;
using ir::ValueType;
using Id = std::uint32_t;

void check(bool valid, const char* detail) {
    if (!valid) {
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
    return {data.data(), static_cast<Id>(data.size())};
}

// The real decoder and verifier consume a complete method, including ret.
// This fixture binder only describes the signatures needed by TypeCases.
struct Input {
    InstantiationTable& table;
    Id caller;

    ValueType describe(Id type) {
        if (table.type(type).element == 0x02) {
            return {Kind::I32, type};
        }
        return {table.is_value_type(type) ? Kind::Value : Kind::Ref, type};
    }

    ir::ManagedBinding bind(ir::ManagedOp op, Id token) {
        ir::ManagedBinding value;
        if (op == ir::ManagedOp::TypeToken) {
            value.symbol = table.bind_type_token(caller, token);
            value.value = describe(table.core_type("RuntimeTypeHandle"));
            return value;
        }
        check(op == ir::ManagedOp::Call || op == ir::ManagedOp::CallVirt, "unexpected call");
        value.symbol = table.bind_method(caller, token);
        const auto& target = table.method(value.symbol);
        if (!(target.flags & 0x10)) {
            value.owner = describe(target.owner);
        }
        value.value = describe(target.result);
        for (const auto arg : target.parameters) {
            value.parameters.push_back(describe(arg));
        }
        return value;
    }

    ir::CheckedMethod checked() {
        const auto& method = table.method(caller);
        const auto body = table.scope().image(method.definition.image).body(method.definition.token);
        il::ManagedInput env;
        env.result = describe(method.result);
        env.bind = [](void* state, ir::ManagedOp op, Id token, Id) {
            return static_cast<Input*>(state)->bind(op, token);
        };
        return il::verify({body.il, 0, 0, body.max_stack, body.init_locals, true, this, nullptr, &env});
    }
};

struct Expected {
    std::string_view name;
    bool value, references;
    Id bytes;
};

void verify(InstantiationTable& table, types::LayoutTable& layouts, Id caller, Expected expected) {
    const auto planned = prepare::plan_managed(table, caller);
    check(planned.methods.size() == 1 && planned.methods.front().id == caller,
          "unexpected managed projection plan");
    // The typed verifier retains a narrow return when it must normalize bool.
    const auto& sites = planned.methods.front().checked.sites;
    check(sites.empty() || (sites.size() == 1 && sites.front().op == ir::ManagedOp::Return &&
          sites.front().il_offset == 15 && sites.front().binding.value.type == table.primitive(2)),
          "projection retained a non-return site");
    auto method = Input{table, caller}.checked();
    check(method.instructions.size() == 4 && method.sites.size() == 3, "original call chain");
    const auto query = prove_type_query(table, caller, method, 0);
    check(query && query->result == expected.value, "incorrect value-type projection");
    const ir::Fact literal{ir::FactKind::TypeToken, query->type};
    const auto type = fold_call(table, method.sites[1].binding, &literal, 1);
    check(type == ir::Fact{ir::FactKind::Type, query->type}, "lost handle provenance");
    const auto property = fold_call(table, method.sites[2].binding, &type, 1);
    check(property == ir::Fact{ir::FactKind::I32, expected.value ? 1u : 0u}, "bad type predicate");
    check(fold_call(table, method.sites[2].binding, &literal, 1) == ir::Fact{}, "skipped type conversion");
    check(fold_call(table, method.sites[1].binding, nullptr, 0) == ir::Fact{}, "absent input facts");
    const auto layout = query_layout(table, layouts, query->type);
    check(layout.size_bytes == expected.bytes && layout.contains_references == expected.references,
          "wrong storage facts");

    auto altered = method;
    altered.blocks = {{0, 1, 0}, {1, 3, 1}};
    check(!prove_type_query(table, caller, altered, 0), "projection crosses block entry");
    altered = method;
    altered.sites[1].binding.symbol = method.sites[2].binding.symbol;
    check(!prove_type_query(table, caller, altered, 0), "projection used unrelated method");
    altered = method;
    altered.sites[0].binding.symbol = table.primitive(0x0a);
    check(!prove_type_query(table, caller, altered, 0), "projection used unrelated type");
    altered = method;
    altered.sites[2].destination = method.slot_count;
    check(!prove_type_query(table, caller, altered, 0), "projection used unrelated destination");
    altered = method;
    altered.sites[0].binding.writes_receiver = true;
    check(!prove_type_query(table, caller, altered, 0), "projection allowed tampered writes_receiver");
    altered = method;
    altered.sites[1].binding.writes_last_argument = true;
    check(!prove_type_query(table, caller, altered, 0), "projection allowed tampered writes_last_argument");
    altered = method;
    altered.sites[2].binding.host_callback = true;
    check(!prove_type_query(table, caller, altered, 0), "projection allowed tampered host_callback");
    altered = method;
    altered.sites[2].binding.delegate = true;
    check(!prove_type_query(table, caller, altered, 0), "projection allowed tampered delegate");
    altered = method;
    altered.sites[2].result.type = table.primitive(8);
    check(!prove_type_query(table, caller, altered, 0), "projection allowed non-bool result type");
    altered = method;
    altered.sites[2].result.readonly_byref = true;
    check(!prove_type_query(table, caller, altered, 0), "projection allowed readonly_byref flag");

    std::vector<TypeQuery> evidence;
    project_type_queries(table, caller, method, &evidence);
    check(evidence.size() == 1 && evidence[0].token_il == 0 && evidence[0].from_handle_il == 5 &&
          evidence[0].is_value_il == 10 && method.sites.empty(), "lost query provenance");
    const auto code = interp::encode(method);
    check(code.il_offsets == std::vector<Id>({0, 5, 10, 15}), "lost original budget locations");
    std::vector<Id> slots(code.slot_count);
    for (Id limit = 0; limit < 4; ++limit) {
        interp::Execution ledger{limit};
        try {
            interp::execute(code, nullptr, 0, slots.data(), ledger);
            throw std::runtime_error("budget did not stop query");
        } catch (const Failure& failure) {
            check(failure.code == Error::LimitExceeded && ledger.executed == limit &&
                  ledger.il_offset == limit * 5, "wrong rejection offset");
        }
    }
    interp::Execution ledger{4};
    check(interp::execute(code, nullptr, 0, slots.data(), ledger) == (expected.value ? 1 : 0) &&
          ledger.executed == 4 && ledger.remaining == 0, "wrong projected execution");
}

void monitor(InstantiationTable& table, Id caller_token, Id target_token, Service service) {
    const auto index = table.scope().core_library().value();
    const auto caller = table.entry({index, caller_token});
    ir::ManagedBinding binding;
    binding.symbol = table.entry({index, target_token});
    const auto& method = table.method(binding.symbol);
    binding.value = {Kind::I32, method.result};
    binding.parameters = {{Kind::Ref, method.parameters.at(0)}};
    binding.service = static_cast<Id>(service);
    const ir::Fact unknown{}, null{ir::FactKind::Null};
    check(fold_call(table, binding, &unknown, 1, nullptr, caller) ==
              ir::Fact{ir::FactKind::I32, service == Service::MonitorEnter ? 1u : 0u},
          "wrong monitor normal-return fact");
    check(fold_call(table, binding, &null, 1, nullptr, caller) == ir::Fact{},
          "monitor null result inferred");
    check(fold_call(table, binding, &unknown, 1) == ir::Fact{}, "unscoped monitor return inferred");
}

template<class Action>
void rejects(Action action, Error expected) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) return;
        throw;
    }
    throw std::runtime_error("open definition granted closed access");
}

void open_definition(InstantiationTable& table, types::LayoutTable& layouts, Id caller, bool value) {
    const auto body = table.scope().image(0).body(table.method(caller).definition.token);
    const auto load = il::decode(body.il).at(0);
    check(load.code == il::Code::Ldtoken && (load.operand >> 24) == (value ? 2u : 1u), "unexpected token");
    const auto id = table.bind_type_token(caller, load.operand);
    check(table.type(id).open_definition && table.type(id).arguments.empty(), "not an open definition");
    rejects([&] { table.bind_type(caller, load.operand); }, Error::BadImage);
    rejects([&] { table.initializer(id); }, Error::Unsupported);
    rejects([&] { layouts.storage(id); }, Error::Unsupported);
    rejects([&] { table.szarray(id); }, Error::Unsupported);
    check(table.bind_type_token(caller, load.operand) == id, "unstable definition identity");
    const auto plan = prepare::plan_managed(table, caller);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap};
    const auto program = runtime::compile_calls(plan, statics);
    interp::Execution execution{10000};
    const std::int32_t argument = 137;
    check(runtime::invoke_calls(program, statics, &argument, 1, execution, {}, nullptr, &services)
          == (value ? argument : -1), "open definition type query");
}

void generic_call(InstantiationTable& table, types::LayoutTable& layouts, Id caller) {
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap};
    const auto plan = prepare::plan_managed(table, caller);
    const auto program = runtime::compile_calls(plan, statics);
    const std::int32_t argument = 137;
    interp::Execution execution{10000};
    check(runtime::invoke_calls(program, statics, &argument, 1, execution, {}, nullptr, &services)
          == argument, "generic declaration, owner and method arguments were conflated");
}

struct ConstructorTrace {
    std::vector<Id> waiting;

    static void visit(void* user, Id id, Id, Id) noexcept {
        for (auto& pending : static_cast<ConstructorTrace*>(user)->waiting) {
            if (id == pending) pending = 0;
        }
    }
};

void factory_call(InstantiationTable& table, types::LayoutTable& layouts, Id caller, bool equal) {
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    auto plan = prepare::plan_managed(table, caller);
    ConstructorTrace trace;
    const auto before = statics.retained_bytes();
    for (auto& method : plan.methods) {
        const auto factory = plan.dispatch.factory(method.id);
        if (!factory) continue;
        check(factory->reverse == equal && factory->targets.size() == 2, "lost activation candidate");
        for (const auto& item : factory->targets) {
            trace.waiting.push_back(item.constructor);
        }
        rejects([&] { prove_factory(table, method.id, {}); }, Error::Unsupported);
        rejects([&] { table.construct_unary(factory->definition, factory->definition); }, Error::Unsupported);
        Id count = 0;
        for (auto& site : method.checked.sites) {
            if (!factory_service(static_cast<Service>(site.binding.service))) continue;
            ++count;
            const auto original = site.binding.service;
            site.binding.service = static_cast<Id>(original == static_cast<Id>(Service::TypeAssignable)
                ? Service::MakeUnaryType : Service::TypeAssignable);
            rejects([&] { runtime::compile_calls(plan, statics); }, Error::Unsupported);
            site.binding.service = original;
        }
        check(count == 3, "missing factory services");
    }
    check(trace.waiting.size() == 2 && trace.waiting.front() != trace.waiting.back(), "constructor identity");
    for (auto& method : plan.methods) {
        if (method.id == trace.waiting.back()) {
            const auto owner = method.owner;
            method.owner = table.method(trace.waiting.front()).owner;
            rejects([&] { runtime::compile_calls(plan, statics); }, Error::Unsupported);
            method.owner = owner;
        }
    }
    check(statics.retained_bytes() == before, "tampered service published static state");
    const auto program = runtime::compile_calls(plan, statics);
    for (const std::int32_t input : {-31, 0, 137}) {
        interp::Execution execution{10000};
        execution.user = &trace;
        execution.method_trace = ConstructorTrace::visit;
        runtime::CallStatus status;
        const auto result = runtime::invoke_calls(program, statics, &input, 1, execution, {}, &status, &services);
        const auto expected = equal ? int(input == 0) : (input > 0) - (input < 0);
        check(result == expected && status.stress_collections && !status.faulted, "factory result");
    }
    for (const auto pending : trace.waiting) check(!pending, "managed constructor did not execute");
}

void nullable_box(InstantiationTable& table, types::LayoutTable& layouts, Id caller) {
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto plan = prepare::plan_managed(table, caller);
    const auto program = runtime::compile_calls(plan, statics);
    for (const std::int32_t input : {0, 37}) {
        interp::Execution execution{10000};
        check(runtime::invoke_calls(program, statics, &input, 1, execution, {}, nullptr, &services)
              == int(input != 0), "nullable box was treated as unconditionally non-null");
    }
}

void conditional_references(InstantiationTable& table) {
    using ir::Fact;
    using ir::FactKind;
    const auto core = *table.scope().core_library();
    const auto equal = table.entry({core, 0x060004a0}); // Delegate.InternalEqualTypes
    const auto action = table.core_type("Action");
    const auto other = table.core_type("EventHandler");
    auto binding = Input{table, equal}.bind(ir::ManagedOp::Call, 0x060004a0);
    const Fact maybe{FactKind::MaybeReference, 0, 0, action};
    Fact args[]{maybe, maybe};
    const Fact present{FactKind::NonNull, 0, 0, action};
    const Fact created{FactKind::Fresh, 42, 0, action};
    const Fact absent{FactKind::Null};
    for (const auto candidate : {present, created, absent}) {
        check(ir::meet_fact(maybe, candidate) == maybe &&
              ir::meet_fact(candidate, maybe) == maybe, "lost cached reference class");
    }
    check(ir::meet_fact(created, absent) == maybe && ir::meet_fact(absent, present) == maybe &&
          ir::meet_fact(maybe, {}) == Fact{} && ir::meet_fact(maybe, {FactKind::NonNull}) == Fact{},
          "invalid null or unknown reference merge");
    check(fold_call(table, binding, args, 2) == Fact{FactKind::I32, 1},
          "missed equivalent classes on normal return");
    args[1] = {FactKind::MaybeReference, 0, 0, other};
    check(fold_call(table, binding, args, 2) == Fact{}, "lost distinct delegate classes");
    check(ir::meet_fact(args[0], args[1]) == Fact{}, "conflicting classes kept an exact fact");
    for (const auto value : {Fact{}, Fact{FactKind::NonNull}, Fact{FactKind::Null},
                             Fact{FactKind::Type, action}}) {
        args[1] = value;
        check(fold_call(table, binding, args, 2) == Fact{}, "unsupported class evidence");
    }
    args[1] = maybe;
    const auto unrelated = Input{table, equal}.bind(ir::ManagedOp::Call, 0x06000b35);
    check(fold_call(table, unrelated, args, 2) == Fact{}, "matched an unrelated comparison");
    check(fold_call(table, binding, args, 1) == Fact{}, "lost second type comparison argument");
    auto tampered = binding;
    tampered.writes_receiver = true;
    check(fold_call(table, tampered, args, 2) == Fact{}, "folded tampered writes_receiver");
    tampered = binding;
    tampered.host_callback = true;
    check(fold_call(table, tampered, args, 2) == Fact{}, "folded tampered host_callback");
}

std::string utf16_to_ascii(const std::vector<std::uint16_t>& units) {
    std::string out;
    out.reserve(units.size());
    for (const auto u : units) {
        check(u < 128u, "unexpected non-ASCII code unit");
        out.push_back(static_cast<char>(u));
    }
    return out;
}

void runtime_type_boundaries(InstantiationTable& table, types::LayoutTable& layouts) {
    const auto& scope = table.scope();
    const auto core = *scope.core_library();

    // 1. Verify native RuntimeType/RuntimeAssembly fields stay strictly rejected.
    const auto id = bcl::CoreBootstrap::runtime_identity(table);
    for (const auto field : {id.keepalive, id.cache, id.native_type, id.native_assembly}) {
        rejects([&] { prepare::verify_runtime_field(table, field); }, Error::Unsupported);
    }

    // 2. Verify RuntimeTypeCache layout checks reject foreign and non-x64 scopes.
    const auto cache_id = prepare::prepare_type_cache_identity(table, layouts);
    check(cache_id.cache && cache_id.runtime_type && cache_id.name && cache_id.to_string &&
          cache_id.is_global && cache_id.intptr_zero, "missing RuntimeTypeCache identity");
    InstantiationTable foreign_table(scope);
    types::LayoutTable foreign_layouts(foreign_table);
    rejects([&] { (void)prepare::prepare_type_cache_identity(table, foreign_layouts); }, Error::Unsupported);
    rejects([&] {
        types::LayoutTable narrow(table, {4, 4});
        (void)prepare::prepare_type_cache_identity(table, narrow);
    }, Error::Unsupported);

    // 3. Verify exact .NET 10.0.14 RuntimeTypeHandle.ConstructName formatting.
    const auto fmt = [&](types::TypeId type, Id flags) {
        return utf16_to_ascii(prepare::format_runtime_type_name(table, type, flags));
    };
    const auto i32 = table.primitive(0x08);
    const auto str = table.primitive(0x0e);
    check(fmt(table.primitive(0x01), 0) == "Void" && fmt(table.primitive(0x01), 1) == "System.Void", "void name");
    check(fmt(i32, 0) == "Int32" && fmt(i32, 1) == "System.Int32" && fmt(i32, 3) == "System.Int32", "int32 name");
    check(fmt(str, 0) == "String" && fmt(str, 1) == "System.String", "string name");
    check(fmt(table.szarray(i32), 0) == "Int32[]" && fmt(table.szarray(i32), 1) == "System.Int32[]", "array name");
    check(fmt(table.szarray(table.szarray(i32)), 1) == "System.Int32[][]", "jagged array name");
    check(fmt(cache_id.cache, 0) == "RuntimeTypeCache" &&
          fmt(cache_id.cache, 1) == "System.RuntimeType+RuntimeTypeCache" &&
          fmt(cache_id.cache, 3) == "System.RuntimeType+RuntimeTypeCache", "nested type name");
    const auto list_def = scope.find_type(core, "System.Collections.Generic", "List`1");
    const auto core_entry = table.entry({core, 0x06000720});
    const auto open_list = table.bind_type_token(core_entry, list_def.token);
    const auto closed_list = table.construct_unary(open_list, i32);
    check(fmt(open_list, 0) == "List`1" &&
          fmt(open_list, 1) == "System.Collections.Generic.List`1[T]" &&
          fmt(open_list, 3) == "System.Collections.Generic.List`1", "open generic name");
    check(fmt(closed_list, 0) == "List`1" &&
          fmt(closed_list, 1) == "System.Collections.Generic.List`1[System.Int32]", "closed generic name");
    {
        const auto asm_u16 = prepare::format_runtime_assembly_full_name(table, core);
        std::string asm_ascii(asm_u16.size(), '\0');
        for (std::size_t i = 0; i < asm_u16.size(); ++i) asm_ascii[i] = static_cast<char>(asm_u16[i]);
        check(fmt(closed_list, 3) ==
              "System.Collections.Generic.List`1[[System.Int32, " + asm_ascii + "]]",
              "closed generic FullName");
    }
    for (const Id bad_flags : {2u, 4u, 7u, 64u, 256u}) {
        rejects([&] { (void)prepare::format_runtime_type_name(table, i32, bad_flags); }, Error::Unsupported);
    }

    // 4. Verify hardened assembly_site negative controls (roots, slots, write permissions).
    const auto get_asm = table.entry({core, 0x06000720});
    const auto asm_plan = prepare::plan_managed(table, get_asm);
    Id asm_sites = 0;
    for (const auto& method : asm_plan.methods) {
        if (method.id != get_asm) continue;
        for (const auto& site : method.checked.sites) {
            if (static_cast<Service>(site.binding.service) != Service::GetAssemblyIfExists) continue;
            ++asm_sites;
            check(assembly_site(table, method.id, site), "valid GetAssemblyIfExists site rejected");
            auto altered = site;
            ++altered.il_offset;
            check(!assembly_site(table, method.id, altered), "shifted offset accepted");
            altered = site;
            altered.source = 0;
            check(!assembly_site(table, method.id, altered), "wrong source accepted");
            altered = site;
            altered.destination = 0;
            check(!assembly_site(table, method.id, altered), "wrong destination accepted");
            altered = site;
            altered.roots.clear();
            check(!assembly_site(table, method.id, altered), "missing roots accepted");
            altered = site;
            altered.roots.pop_back();
            check(!assembly_site(table, method.id, altered), "partial roots accepted");
            altered = site;
            altered.roots.push_back(altered.roots.front());
            check(!assembly_site(table, method.id, altered), "duplicate root accepted");
            altered = site;
            altered.roots.back().value.type = table.primitive(0x1c);
            check(!assembly_site(table, method.id, altered), "wrong root type accepted");
            altered = site;
            altered.binding.writes_receiver = true;
            check(!assembly_site(table, method.id, altered), "tampered writes_receiver accepted");
            altered = site;
            altered.binding.writes_last_argument = true;
            check(!assembly_site(table, method.id, altered), "tampered writes_last_argument accepted");
            altered = site;
            altered.binding.host_callback = true;
            check(!assembly_site(table, method.id, altered), "tampered host_callback accepted");
            altered = site;
            altered.binding.delegate = true;
            check(!assembly_site(table, method.id, altered), "tampered delegate accepted");
            check(!assembly_site(table, table.entry({core, 0x060004a0}), site), "wrong caller accepted");
        }
    }
    check(asm_sites == 1, "missing GetAssemblyIfExists site");

    // 5. Verify hardened validate_type_token rejects tampered write permissions/flags.
    const auto token_plan = prepare::plan_managed(table, table.entry({0, [&] {
        const auto& img = scope.image(0);
        for (Id i = 1; i <= img.tables().rows(6); ++i) {
            const auto m = img.method(0x06000000u | i);
            if (m.name == "GenericIdentity") return m.token;
        }
        throw std::runtime_error("missing GenericIdentity");
    }()}));
    Id token_sites = 0;
    for (const auto& method : token_plan.methods) {
        for (const auto& site : method.checked.sites) {
            if (site.op != ir::ManagedOp::TypeToken) continue;
            ++token_sites;
            prepare::validate_type_token(token_plan, method.id, site);
            auto bad = site;
            bad.binding.writes_receiver = true;
            rejects([&] { prepare::validate_type_token(token_plan, method.id, bad); }, Error::Unsupported);
            bad = site;
            bad.binding.host_callback = true;
            rejects([&] { prepare::validate_type_token(token_plan, method.id, bad); }, Error::Unsupported);
            bad = site;
            bad.binding.parameters.push_back(bad.result);
            rejects([&] { prepare::validate_type_token(token_plan, method.id, bad); }, Error::Unsupported);
        }
    }
    check(token_sites >= 1, "missing TypeToken site");

    // 6. Verify 0x06000850 (RuntimeType::get_Cache) plan, cold InitializeCache,
    //    validate_type_consumers, valid_runtime_type_site, tamper controls, and
    //    canonical GC-rooted RuntimeTypeCache heap lifecycle.
    const auto get_cache = table.entry({core, 0x06000850u});
    auto cache_plan = prepare::plan_managed(table, get_cache);
    check(cache_plan.methods.size() == 1 && cache_plan.methods.front().id == get_cache,
          "InitializeCache slow path was not proven cold");
    const auto& cache_method = cache_plan.methods.front();
    check(cache_method.checked.proofs.size() == 2 &&
          !cache_method.checked.proofs[0].taken && !cache_method.checked.proofs[1].taken,
          "missing get_Cache branch proofs");
    prepare::validate_type_consumers(cache_plan, cache_method);
    (void)interp::encode(cache_method.checked);
    Id cache_services = 0;
    for (std::size_t idx = 0; idx < cache_method.checked.sites.size(); ++idx) {
        const auto& site = cache_method.checked.sites[idx];
        const auto op = static_cast<Service>(site.binding.service);
        if (op != Service::RuntimeTypeCachePresent && op != Service::RuntimeTypeCacheView &&
            op != Service::RuntimeTypeCacheResolve && op != Service::RuntimeTypeCacheCast) {
            continue;
        }
        ++cache_services;
        check(prepare::valid_runtime_type_site(table, get_cache, site), "valid get_Cache site rejected");
        const auto reject_site = [&](const ir::ManagedSite& bad) {
            check(!prepare::valid_runtime_type_site(table, get_cache, bad), "tampered get_Cache site accepted");
            auto altered_plan = cache_plan;
            altered_plan.methods.front().checked.sites[idx] = bad;
            rejects([&] { prepare::validate_type_consumers(altered_plan, altered_plan.methods.front()); },
                    Error::Unsupported);
        };
        auto bad = site;
        ++bad.il_offset;
        reject_site(bad);
        bad = site;
        bad.roots.clear();
        reject_site(bad);
        bad = site;
        bad.roots.push_back(bad.roots.front());
        reject_site(bad);
        bad = site;
        bad.roots.back().value.type = table.primitive(0x0e);
        reject_site(bad);
        bad = site;
        bad.binding.writes_receiver = true;
        reject_site(bad);
        bad = site;
        bad.binding.writes_last_argument = true;
        reject_site(bad);
        bad = site;
        bad.binding.service = static_cast<Id>(
            op == Service::RuntimeTypeCachePresent ? Service::RuntimeTypeCacheView
                                                   : Service::RuntimeTypeCachePresent);
        reject_site(bad);
    }
    check(cache_services == 4, "missing RuntimeType::get_Cache service sites");
    // Deleted service tags & extra untracked consumer must both be rejected.
    {
        auto stripped = cache_plan;
        for (auto& site : stripped.methods.front().checked.sites) site.binding.service = 0;
        rejects([&] { prepare::validate_type_consumers(stripped, stripped.methods.front()); },
                Error::Unsupported);
        auto extra = cache_plan;
        auto& body = extra.methods.front().checked;
        body.instructions.insert(body.instructions.begin() + 6, {ir::Op::Move, 3, 2, 0, 0x0eu});
        ++body.blocks[1].count;
        rejects([&] { prepare::validate_type_consumers(extra, extra.methods.front()); },
                Error::Unsupported);
    }
    // Canonical RuntimeTypeCache allocation, GC rooting, forgery rejection, and OOM rollback.
    {
        vm::ManagedHeap heap(table, layouts);
        vm::StaticState statics;
        vm::CallStack stack(2, 16);
        stack.enter({1, get_cache, 4, 0}, nullptr, 0);
        vm::ManagedValues values(stack, heap.heap());
        values.push();
        const auto rt_i32 = heap.runtime_type(i32);
        const auto mod_type = table.module_type(core);
        const auto rt_mod = heap.runtime_type(mod_type);
        check(!heap.has_runtime_type_cache(i32), "cache existed before demand");
        const auto c1 = heap.runtime_type_cache(rt_i32, cache_id.cache, cache_id.runtime_type, cache_id.is_global);
        check(heap.has_runtime_type_cache(i32) && heap.type_id(c1) == cache_id.cache, "bad cache type");
        check(heap.runtime_type_cache(rt_i32, cache_id.cache, cache_id.runtime_type, cache_id.is_global) == c1,
              "non-canonical RuntimeTypeCache");
        const auto stored_rt = vm::ManagedAccess::payload(heap.heap(), c1)
            .slice(layouts.field_offset(cache_id.runtime_type), 8).load_reference();
        const auto stored_global = vm::ManagedAccess::payload(heap.heap(), c1)
            .slice(layouts.field_offset(cache_id.is_global), 1).load_bits();
        check(stored_rt == rt_i32 && stored_global == 0u, "wrong RuntimeTypeCache fields for Int32");
        const auto c_mod = heap.runtime_type_cache(rt_mod, cache_id.cache, cache_id.runtime_type, cache_id.is_global);
        const auto mod_global = vm::ManagedAccess::payload(heap.heap(), c_mod)
            .slice(layouts.field_offset(cache_id.is_global), 1).load_bits();
        check(mod_global == 1u, "wrong m_isGlobal for module type");
        const auto stats = heap.collect(statics, values);
        check(stats.objects_marked >= 4 && heap.heap().alive(c1) && heap.heap().alive(c_mod),
              "RuntimeTypeCache not GC-rooted");
        // Impostor RuntimeType must be rejected with StaleHandle.
        const auto impostor = heap.allocate(id.runtime);
        rejects([&] {
            (void)heap.runtime_type_cache(impostor, cache_id.cache, cache_id.runtime_type, cache_id.is_global);
        }, Error::StaleHandle);
        // Tight heap OOM rolls back map cleanly without publishing an invalid cache.
        vm::ManagedHeap tight(table, layouts, 4096, 2);
        const auto tight_rt = tight.runtime_type(i32);  // consumes 2 objects: assembly + RuntimeType.
        rejects([&] {
            (void)tight.runtime_type_cache(tight_rt, cache_id.cache, cache_id.runtime_type, cache_id.is_global);
        }, Error::LimitExceeded);
        check(!tight.has_runtime_type_cache(i32), "failed cache allocation left stale entry");
    }

    // 7. Verify 0x06000749 (RuntimeTypeHandle::ConstructName) RuntimeTypeView
    //    prove -> verify -> lower -> validate_type_consumers + tamper controls.
    {
        const auto construct_id = table.entry({core, 0x06000749u});
        const auto view = prepare::RuntimeTypeView::prove(table, layouts, construct_id);
        const auto& m = table.method(construct_id);
        const auto body = scope.image(core).body(0x06000749u);
        struct Binder {
            InstantiationTable& t;
            const prepare::RuntimeTypeView& v;
            Id caller;
            ir::ValueType desc(Id ty) {
                const auto& info = t.type(ty);
                if (info.element == 0x10) return {Kind::ByRef, info.arguments.front()};
                if (t.is_value_type(ty) && t.base_type(ty) == t.core_type("Enum")) return {Kind::I32, ty};
                return {t.is_value_type(ty) ? Kind::Value : Kind::Ref, ty};
            }
            ir::ManagedBinding bind(ir::ManagedOp op, Id tok, Id off) {
                if (const auto proj = v.binding(op, tok, off)) return *proj;
                ir::ManagedBinding b;
                b.symbol = t.bind_method(caller, tok);
                const auto& target = t.method(b.symbol);
                if (!(target.flags & 0x10)) b.owner = desc(target.owner);
                b.value = desc(target.result);
                for (const auto p : target.parameters) b.parameters.push_back(desc(p));
                return b;
            }
        } binder{table, view, construct_id};
        il::ManagedInput env;
        env.arguments = {{Kind::ByRef, m.owner}, {Kind::I32, m.parameters.front()}};
        env.locals = {{Kind::Ref, m.result}, {Kind::Value, m.owner}};
        env.result = {Kind::Ref, m.result};
        env.bind = [](void* ctx, ir::ManagedOp op, Id tok, Id off) {
            return static_cast<Binder*>(ctx)->bind(op, tok, off);
        };
        auto checked = il::verify({body.il, 2, 2, body.max_stack, body.init_locals, true, &binder, nullptr, &env});
        view.lower(checked);
        prepare::CallPlan synth;
        synth.instances = &table;
        synth.entry = construct_id;
        synth.methods.push_back({construct_id, m.owner, m.definition, std::move(checked)});
        prepare::validate_type_consumers(synth, synth.methods.front());
        Id name_services = 0;
        const auto& sites = synth.methods.front().checked.sites;
        for (std::size_t idx = 0; idx < sites.size(); ++idx) {
            const auto& site = sites[idx];
            const auto op = static_cast<Service>(site.binding.service);
            if (op != Service::TypeHandleBorrow && op != Service::StringSlotBorrow &&
                op != Service::ConstructTypeName) continue;
            ++name_services;
            check(prepare::valid_runtime_type_site(table, construct_id, site),
                  "valid ConstructName site rejected");
            auto bad = site;
            bad.roots.clear();
            check(!prepare::valid_runtime_type_site(table, construct_id, bad), "missing ConstructName roots accepted");
            bad = site;
            bad.roots.push_back(bad.roots.front());
            check(!prepare::valid_runtime_type_site(table, construct_id, bad), "duplicate ConstructName root accepted");
            bad = site;
            bad.binding.writes_receiver = true;
            check(!prepare::valid_runtime_type_site(table, construct_id, bad), "tampered ConstructName write accepted");
            auto altered = synth;
            altered.methods.front().checked.sites[idx] = bad;
            rejects([&] { prepare::validate_type_consumers(altered, altered.methods.front()); },
                    Error::Unsupported);
        }
        check(name_services == 3, "missing ConstructName service sites");
        auto stripped = synth;
        for (auto& site : stripped.methods.front().checked.sites) site.binding.service = 0;
        rejects([&] { prepare::validate_type_consumers(stripped, stripped.methods.front()); },
                Error::Unsupported);
    }

    // 8. Verify exact .NET 10.0.14 RuntimeAssembly.FullName formatting, SHA-1
    //    PublicKeyToken derivation, EscapeString quoting, Version=65535 omission,
    //    Retargetable=Yes, ContentType rejection, and invalid PublicKey rejection.
    {
        const auto fmt_asm = [&](const InstantiationTable& t, Id img) {
            return utf16_to_ascii(prepare::format_runtime_assembly_full_name(t, img));
        };
        check(fmt_asm(table, core) ==
              "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e",
              "CoreLib FullName mismatch");
        check(fmt_asm(table, 2) ==
              "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a",
              "System.Runtime FullName mismatch");
        check(fmt_asm(table, 0) ==
              "TypeCases, Version=0.0.0.0, Culture=neutral, PublicKeyToken=null",
              "TypeCases FullName mismatch");
        rejects([&] { (void)prepare::format_runtime_assembly_full_name(table, 99u); }, Error::BadArgument);

        const auto user_raw = scope.image(0).file();
        const auto& ut = scope.image(0).tables();
        const auto write_u16 = [](std::vector<std::uint8_t>& buf, std::size_t off, std::uint16_t v) {
            buf[off] = static_cast<std::uint8_t>(v & 0xffu);
            buf[off + 1] = static_cast<std::uint8_t>(v >> 8);
        };
        const auto write_u32 = [](std::vector<std::uint8_t>& buf, std::size_t off, std::uint32_t v) {
            buf[off] = static_cast<std::uint8_t>(v & 0xffu);
            buf[off + 1] = static_cast<std::uint8_t>((v >> 8) & 0xffu);
            buf[off + 2] = static_cast<std::uint8_t>((v >> 16) & 0xffu);
            buf[off + 3] = static_cast<std::uint8_t>(v >> 24);
        };
        const std::string_view marker("\0TypeCases\0", 11);
        const std::string_view raw_sv(reinterpret_cast<const char*>(user_raw.data), user_raw.size);
        const std::size_t name_off = raw_sv.find(marker);
        check(name_off != std::string_view::npos, "could not locate TypeCases assembly name");
        const auto format_mutated = [&](const auto& mutate) {
            std::vector<std::uint8_t> copy(user_raw.data, user_raw.data + user_raw.size);
            mutate(copy);
            const metadata::CliImage img({copy.data(), static_cast<Id>(copy.size())});
            const types::BindingScope single({&img});
            InstantiationTable single_table(single);
            return utf16_to_ascii(prepare::format_runtime_assembly_full_name(single_table, 0));
        };
        // Version 1.2.3.4 + Retargetable=Yes
        check(format_mutated([&](auto& b) {
            write_u16(b, ut.file_offset(0x20000001u, 1), 1);
            write_u16(b, ut.file_offset(0x20000001u, 2), 2);
            write_u16(b, ut.file_offset(0x20000001u, 3), 3);
            write_u16(b, ut.file_offset(0x20000001u, 4), 4);
            write_u32(b, ut.file_offset(0x20000001u, 5), 0x0100u);
        }) == "TypeCases, Version=1.2.3.4, Culture=neutral, PublicKeyToken=null, Retargetable=Yes",
              "version + retargetable FullName mismatch");
        // Major == 65535 omits Version; Minor == 65535 preserves Version
        check(format_mutated([&](auto& b) {
            write_u16(b, ut.file_offset(0x20000001u, 1), 0xffffu);
        }) == "TypeCases, Culture=neutral, PublicKeyToken=null", "65535 major omission mismatch");
        check(format_mutated([&](auto& b) {
            write_u16(b, ut.file_offset(0x20000001u, 2), 0xffffu);
        }) == "TypeCases, Version=0.65535.0.0, Culture=neutral, PublicKeyToken=null",
              "65535 minor formatting mismatch");
        // ContentType=WindowsRuntime (0x0200) rejected
        rejects([&] {
            (void)format_mutated([&](auto& b) {
                write_u32(b, ut.file_offset(0x20000001u, 5), 0x0200u);
            });
        }, Error::Unsupported);
        // CoreCLR EscapeString quoting & escaping matrix (9-byte in-place replacements)
        struct EscCase { const char* input; const char* expected; };
        constexpr EscCase esc_cases[] = {
            {"A,B=C\\D\tE", "A\\,B\\=C\\\\D\\tE"},
            {"A\"B'C D E", "'A\"B\\'C D E'"},
            {"A'B\"C D E", "\"A'B\\\"C D E\""},
            {"  A\"B'C  ", "\"  A\\\"B'C  \""},
            {"\r\nA\\B=C,D", "\"\\r\\nA\\\\B\\=C\\,D\""},
            {"A\rB\nC D E", "A\\rB\\nC D E"},
        };
        for (const auto& ec : esc_cases) {
            const std::string got = format_mutated([&](auto& b) {
                for (std::size_t k = 0; k < 9; ++k) {
                    b[name_off + 1 + k] = static_cast<std::uint8_t>(ec.input[k]);
                }
            });
            const std::string want = std::string(ec.expected) + ", Version=0.0.0.0, Culture=neutral, PublicKeyToken=null";
            check(got == want, "EscapeString assembly name mismatch");
        }
        // Invalid PublicKeyBlob rejected on a detached signed assembly copy
        const auto rt_raw = scope.image(2).file();
        const auto& rt_tables = scope.image(2).tables();
        const auto rt_key = rt_tables.blob(rt_tables.column(0x20000001u, 6));
        check(rt_key.size == 160u && rt_key.data >= rt_raw.data, "unexpected System.Runtime key");
        const std::size_t key_off = static_cast<std::size_t>(rt_key.data - rt_raw.data);
        std::vector<std::uint8_t> bad_rt(rt_raw.data, rt_raw.data + rt_raw.size);
        bad_rt[key_off + 23] = '2';  // corrupt "RSA1" -> "RSA2"
        const metadata::CliImage bad_rt_img({bad_rt.data(), static_cast<Id>(bad_rt.size())});
        const types::BindingScope bad_rt_scope({&bad_rt_img});
        InstantiationTable bad_rt_table(bad_rt_scope);
        rejects([&] { (void)prepare::format_runtime_assembly_full_name(bad_rt_table, 0); }, Error::BadImage);
    }

    // 9. Verify 0x060085d8 (RuntimeAssembly::get_FullName) live plan_managed,
    //    validate_type_consumers, valid_runtime_type_site, interp::encode, and tamper controls.
    {
        const auto get_full = table.entry({core, 0x060085d8u});
        auto full_plan = prepare::plan_managed(table, get_full);
        check(!full_plan.methods.empty() && full_plan.methods.front().id == get_full,
              "RuntimeAssembly::get_FullName plan missing entry");
        for (const auto& pm : full_plan.methods) {
            prepare::validate_type_consumers(full_plan, pm);
            (void)interp::encode(pm.checked);
        }

        const auto construct_id = table.entry({core, 0x06000749u});
        Id asm_services = 0;
        const auto& sites = full_plan.methods.front().checked.sites;
        for (std::size_t idx = 0; idx < sites.size(); ++idx) {
            const auto& site = sites[idx];
            const auto op = static_cast<Service>(site.binding.service);
            if (op != Service::AssemblyHandleBorrow && op != Service::StringSlotBorrow &&
                op != Service::AssemblyFullName) continue;
            ++asm_services;
            check(prepare::valid_runtime_type_site(table, get_full, site),
                  "valid RuntimeAssembly::get_FullName site rejected");
            // Cross-method isolation: 0x060085d8 sites must not validate under 0x06000749 or 0x06000850.
            check(!prepare::valid_runtime_type_site(table, construct_id, site),
                  "get_FullName site accepted under ConstructName");
            check(!prepare::valid_runtime_type_site(table, get_cache, site),
                  "get_FullName site accepted under get_Cache");
            const auto reject_site = [&](const ir::ManagedSite& bad) {
                check(!prepare::valid_runtime_type_site(table, get_full, bad),
                      "tampered get_FullName site accepted");
                auto altered = full_plan;
                altered.methods.front().checked.sites[idx] = bad;
                rejects([&] { prepare::validate_type_consumers(altered, altered.methods.front()); },
                        Error::Unsupported);
            };
            auto bad = site;
            ++bad.il_offset;
            reject_site(bad);
            bad = site;
            bad.roots.clear();
            reject_site(bad);
            bad = site;
            bad.roots.push_back(bad.roots.front());
            reject_site(bad);
            bad = site;
            bad.roots.back().value.type = table.primitive(0x1c);
            reject_site(bad);
            bad = site;
            bad.binding.writes_receiver = true;
            reject_site(bad);
            bad = site;
            bad.binding.host_callback = true;
            reject_site(bad);
            bad = site;
            bad.binding.service = static_cast<Id>(
                op == Service::AssemblyFullName ? Service::ConstructTypeName : Service::TypeHandleBorrow);
            reject_site(bad);
        }
        check(asm_services == 3, "missing RuntimeAssembly::get_FullName service sites");
        // Deleted service tags, forged StringSlotBorrow in unrelated CoreLib method,
        // mutated Brtrue target, and extra consumer must all be rejected.
        {
            auto stripped = full_plan;
            for (auto& site : stripped.methods.front().checked.sites) site.binding.service = 0;
            rejects([&] { prepare::validate_type_consumers(stripped, stripped.methods.front()); },
                    Error::Unsupported);
            auto bad_branch = full_plan;
            bad_branch.methods.front().checked.instructions[2].z = 19;
            rejects([&] { prepare::validate_type_consumers(bad_branch, bad_branch.methods.front()); },
                    Error::Unsupported);
            auto extra = full_plan;
            auto& b = extra.methods.front().checked;
            b.instructions.insert(b.instructions.begin() + 9, {ir::Op::Move, 4, 3, 0, 0x0eu});
            ++b.blocks[1].count;
            rejects([&] { prepare::validate_type_consumers(extra, extra.methods.front()); },
                    Error::Unsupported);
            auto forged_slot = cache_plan;
            forged_slot.methods.front().checked.sites[1].binding.service =
                static_cast<Id>(Service::StringSlotBorrow);
            rejects([&] { prepare::validate_type_consumers(forged_slot, forged_slot.methods.front()); },
                    Error::Unsupported);
        }
    }

    // 10. Verify AtomicReferenceView NonNull propagation in fold_call (positive + negatives).
    {
        const auto ce = table.bind_method(table.entry({core, 0x060085d8u}), 0x2b00016bu);
        const auto as_method = table.bind_method(ce, 0x2b000a6eu);
        ir::ManagedBinding bind;
        bind.symbol = as_method;
        bind.service = static_cast<Id>(Service::AtomicReferenceView);
        bind.value = {Kind::ByRef, table.primitive(0x1c)};
        bind.parameters.push_back({Kind::ByRef, str});
        const ir::Fact non_null{ir::FactKind::NonNull};
        const ir::Fact unknown{};
        const ir::Fact null_fact{ir::FactKind::Null};
        check(fold_call(table, bind, &non_null, 1) == non_null, "AtomicReferenceView lost NonNull");
        check(fold_call(table, bind, &unknown, 1) == ir::Fact{}, "AtomicReferenceView folded Unknown");
        check(fold_call(table, bind, &null_fact, 1) == ir::Fact{}, "AtomicReferenceView folded Null");
        auto bad = bind;
        bad.writes_receiver = true;
        check(fold_call(table, bad, &non_null, 1) == ir::Fact{}, "AtomicReferenceView folded tampered write");
        bad = bind;
        bad.host_callback = true;
        check(fold_call(table, bad, &non_null, 1) == ir::Fact{}, "AtomicReferenceView folded host_callback");
        bad = bind;
        bad.parameters[0].kind = Kind::Ref;
        check(fold_call(table, bad, &non_null, 1) == ir::Fact{}, "AtomicReferenceView folded non-ByRef");
    }

    // 11. Verify 0x06000615 (GC::<AllocateUninitializedArray>g__AllocateNewArrayWorker|77_0<T>)
    //     live plan_managed, validate_type_consumers, valid_runtime_type_site, interp::encode,
    //     and tamper/negative controls (plus direct ToIntPtr / QCall / ObjectHandleOnStack rejection).
    {
        const auto to_int_ptr = table.entry({core, 0x060006fdu});
        rejects([&] { (void)prepare::plan_managed(table, to_int_ptr); }, Error::Unsupported);
        const auto alloc_qcall = table.entry({core, 0x060005cbu});
        rejects([&] { (void)prepare::plan_managed(table, alloc_qcall); }, Error::Unsupported);

        const auto expand = table.entry({core, 0x06004851u});
        const auto uninit_char = table.bind_method(expand, 0x2b000b24u);
        const auto worker_char = table.bind_method(uninit_char, 0x2b000171u);
        const auto uninit_byte = table.bind_method(expand, 0x2b00025cu);
        const auto worker_byte = table.bind_method(uninit_byte, 0x2b000171u);
        const auto create_char_arr = table.bind_method(worker_char, 0x2b000172u);
        rejects([&] { (void)prepare::plan_managed(table, create_char_arr); }, Error::Unsupported);

        auto uninit_plan = prepare::plan_managed(table, uninit_char);
        std::size_t worker_idx = uninit_plan.methods.size();
        for (std::size_t i = 0; i < uninit_plan.methods.size(); ++i) {
            prepare::validate_type_consumers(uninit_plan, uninit_plan.methods[i]);
            (void)interp::encode(uninit_plan.methods[i].checked);
            if (uninit_plan.methods[i].id == worker_char) worker_idx = i;
        }
        check(worker_idx < uninit_plan.methods.size(), "0x06000615<char> missing from AllocateUninitializedArray plan");

        auto byte_plan = prepare::plan_managed(table, worker_byte);
        check(!byte_plan.methods.empty() && byte_plan.methods.front().id == worker_byte,
              "0x06000615<byte> plan missing entry");
        for (const auto& pm : byte_plan.methods) {
            prepare::validate_type_consumers(byte_plan, pm);
            (void)interp::encode(pm.checked);
        }

        const auto construct_id = table.entry({core, 0x06000749u});
        const auto get_full = table.entry({core, 0x060085d8u});
        const auto& worker_pm = uninit_plan.methods[worker_idx];
        const auto& sites = worker_pm.checked.sites;
        Id alloc_services = 0;
        for (std::size_t idx = 0; idx < sites.size(); ++idx) {
            const auto& site = sites[idx];
            const auto op = static_cast<Service>(site.binding.service);
            if (op != Service::ArrayTypeHandleView && op != Service::ArraySlotBorrow &&
                op != Service::AllocateNewArray) continue;
            ++alloc_services;
            check(prepare::valid_runtime_type_site(table, worker_char, site),
                  "valid 0x06000615 site rejected");
            // Cross-method and cross-instantiation isolation.
            check(!prepare::valid_runtime_type_site(table, worker_byte, site),
                  "0x06000615<char> site accepted under 0x06000615<byte>");
            check(!prepare::valid_runtime_type_site(table, get_cache, site),
                  "0x06000615 site accepted under get_Cache");
            check(!prepare::valid_runtime_type_site(table, construct_id, site),
                  "0x06000615 site accepted under ConstructName");
            check(!prepare::valid_runtime_type_site(table, get_full, site),
                  "0x06000615 site accepted under get_FullName");
            const auto reject_site = [&](const ir::ManagedSite& bad) {
                check(!prepare::valid_runtime_type_site(table, worker_char, bad),
                      "tampered 0x06000615 site accepted");
                auto altered = uninit_plan;
                altered.methods[worker_idx].checked.sites[idx] = bad;
                rejects([&] { prepare::validate_type_consumers(altered, altered.methods[worker_idx]); },
                        Error::Unsupported);
            };
            auto bad = site;
            ++bad.il_offset;
            reject_site(bad);
            bad = site;
            bad.roots.clear();
            reject_site(bad);
            bad = site;
            bad.roots.push_back(bad.roots.front());
            reject_site(bad);
            bad = site;
            bad.roots.back().value.type = table.primitive(0x1c);
            reject_site(bad);
            bad = site;
            bad.binding.writes_receiver = true;
            reject_site(bad);
            bad = site;
            bad.binding.writes_last_argument = true;
            reject_site(bad);
            bad = site;
            bad.binding.host_callback = true;
            reject_site(bad);
            bad = site;
            bad.binding.service = static_cast<Id>(
                op == Service::AllocateNewArray ? Service::AssemblyFullName : Service::AllocateNewArray);
            reject_site(bad);
        }
        check(alloc_services == 3, "missing 0x06000615 service sites");

        // Deleted service tags, tampered scalar prologue, contradictory branch proof,
        // extra consumer, and cross-family tag injection must all be rejected.
        {
            auto stripped = uninit_plan;
            for (auto& s : stripped.methods[worker_idx].checked.sites) s.binding.service = 0;
            rejects([&] { prepare::validate_type_consumers(stripped, stripped.methods[worker_idx]); },
                    Error::Unsupported);

            auto bad_conv = uninit_plan;
            bad_conv.methods[worker_idx].checked.instructions[2].op = ir::Op::Move;
            rejects([&] { prepare::validate_type_consumers(bad_conv, bad_conv.methods[worker_idx]); },
                    Error::Unsupported);

            auto bad_br = uninit_plan;
            bad_br.methods[worker_idx].checked.instructions[3].z = 9;
            rejects([&] { prepare::validate_type_consumers(bad_br, bad_br.methods[worker_idx]); },
                    Error::Unsupported);

            // Valid folded pinned==true (Nop + proof taken=false, left=I32(1)) accepted;
            // contradictory proof (left=I32(0) with taken=false) rejected.
            auto folded_true = uninit_plan;
            auto& ft = folded_true.methods[worker_idx].checked;
            ft.instructions[3] = {ir::Op::Nop, 0, 0, 0, 0x04u};
            ft.proofs.push_back({0x04u, ir::Op::Brfalse, {ir::FactKind::I32, 1u}, {}, false, 0x0bu, 0x06u});
            prepare::validate_type_consumers(folded_true, folded_true.methods[worker_idx]);
            ft.proofs[0].left.bits = 0u;
            rejects([&] { prepare::validate_type_consumers(folded_true, folded_true.methods[worker_idx]); },
                    Error::Unsupported);

            auto extra = uninit_plan;
            auto& eb = extra.methods[worker_idx].checked;
            eb.instructions.push_back({ir::Op::Nop, 0, 0, 0, 0x30u});
            ++eb.blocks.back().count;
            rejects([&] { prepare::validate_type_consumers(extra, extra.methods[worker_idx]); },
                    Error::Unsupported);

            auto forged = cache_plan;
            forged.methods.front().checked.sites[1].binding.service =
                static_cast<Id>(Service::AllocateNewArray);
            rejects([&] { prepare::validate_type_consumers(forged, forged.methods.front()); },
                    Error::Unsupported);
        }
    }

    // 12. Wave 5: 0x060005a4 (Exception::GetMessageFromNativeResources),
    //     0x06000883 (RuntimeType::get_IsActualEnum),
    //     0x06000884 (RuntimeType::get_IsActualInterface),
    //     0x0600026c (Array::GetCorElementTypeOfElementType), and
    //     0x0600026e (Array::IsValueOfElementType) -- positive, parity, and tamper controls.
    {
        const auto u16 = [](std::string_view s) {
            std::vector<std::uint16_t> out;
            out.reserve(s.size());
            for (const char c : s) out.push_back(static_cast<std::uint8_t>(c));
            return out;
        };
        // 12a. Direct QCall / native helper rejection.
        rejects([&] { (void)prepare::plan_managed(table, table.entry({core, 0x060005a5u})); }, Error::Unsupported);
        rejects([&] { (void)prepare::plan_managed(table, table.entry({core, 0x0600084du})); }, Error::Unsupported);
        rejects([&] { (void)prepare::plan_managed(table, table.entry({core, 0x0600816du})); }, Error::Unsupported);
        rejects([&] { (void)prepare::plan_managed(table, table.entry({core, 0x0600816eu})); }, Error::Unsupported);
        rejects([&] { (void)prepare::plan_managed(table, table.entry({core, 0x0600814bu})); }, Error::Unsupported);
        rejects([&] { (void)prepare::plan_managed(table, table.entry({core, 0x0600811bu})); }, Error::Unsupported);

        // 12b. format_exception_native_message exact .NET 10.0.14 oracle strings.
        check(prepare::format_exception_native_message(1u) == u16("Thread was being aborted."),
              "unexpected ThreadAbort native message");
        check(prepare::format_exception_native_message(2u) ==
                  u16("Thread was interrupted from a waiting state."),
              "unexpected ThreadInterrupted native message");
        check(prepare::format_exception_native_message(3u) ==
                  u16("Insufficient memory to continue the execution of the program."),
              "unexpected OutOfMemory native message");
        check(prepare::format_exception_native_message(0u).empty(), "kind=0 should be empty");
        check(prepare::format_exception_native_message(4u).empty(), "kind=4 should be empty");
        check(prepare::format_exception_native_message(0xffffffffu).empty(), "kind=-1 should be empty");

        // 12c. 0x060005a4 plan_managed, validate_type_consumers, valid_runtime_type_site & tampers.
        const auto exc_msg_id = table.entry({core, 0x060005a4u});
        auto exc_plan = prepare::plan_managed(table, exc_msg_id);
        check(!exc_plan.methods.empty() && exc_plan.methods.front().id == exc_msg_id,
              "0x060005a4 plan missing entry");
        for (const auto& pm : exc_plan.methods) {
            prepare::validate_type_consumers(exc_plan, pm);
            (void)interp::encode(pm.checked);
        }
        Id exc_services = 0;
        const auto& exc_sites = exc_plan.methods.front().checked.sites;
        for (std::size_t idx = 0; idx < exc_sites.size(); ++idx) {
            const auto& site = exc_sites[idx];
            const auto op = static_cast<Service>(site.binding.service);
            if (op == Service::Managed) continue;
            ++exc_services;
            check(prepare::is_runtime_type_service(op), "0x060005a4 service not classified");
            check(prepare::valid_runtime_type_site(table, exc_msg_id, site),
                  "valid 0x060005a4 site rejected");
            check(!prepare::valid_runtime_type_site(table, get_cache, site),
                  "0x060005a4 site accepted under get_Cache");
            const auto reject_site = [&](const ir::ManagedSite& bad) {
                check(!prepare::valid_runtime_type_site(table, exc_msg_id, bad),
                      "tampered 0x060005a4 site accepted");
                auto altered = exc_plan;
                altered.methods.front().checked.sites[idx] = bad;
                rejects([&] { prepare::validate_type_consumers(altered, altered.methods.front()); },
                        Error::Unsupported);
            };
            auto bad = site;
            ++bad.il_offset;
            reject_site(bad);
            bad = site;
            bad.roots.clear();
            reject_site(bad);
            bad = site;
            bad.roots.push_back(bad.roots.front());
            reject_site(bad);
            bad = site;
            bad.binding.writes_receiver = true;
            reject_site(bad);
            bad = site;
            bad.binding.service = static_cast<Id>(
                op == Service::ExceptionNativeMessage ? Service::AssemblyFullName : Service::ExceptionNativeMessage);
            reject_site(bad);
        }
        check(exc_services == 2, "missing 0x060005a4 service sites");
        {
            auto stripped = exc_plan;
            for (auto& s : stripped.methods.front().checked.sites) s.binding.service = 0;
            rejects([&] { prepare::validate_type_consumers(stripped, stripped.methods.front()); },
                    Error::Unsupported);
            auto bad_move = exc_plan;
            bad_move.methods.front().checked.instructions[2].op = ir::Op::Nop;
            rejects([&] { prepare::validate_type_consumers(bad_move, bad_move.methods.front()); },
                    Error::Unsupported);
            auto extra = exc_plan;
            extra.methods.front().checked.instructions.push_back({ir::Op::Nop, 0, 0, 0, 0x11u});
            ++extra.methods.front().checked.blocks.back().count;
            rejects([&] { prepare::validate_type_consumers(extra, extra.methods.front()); },
                    Error::Unsupported);
            auto forged = cache_plan;
            forged.methods.front().checked.sites[1].binding.service =
                static_cast<Id>(Service::ExceptionNativeMessage);
            rejects([&] { prepare::validate_type_consumers(forged, forged.methods.front()); },
                    Error::Unsupported);
        }

        // 12d. runtime_type_{is_type_desc,parent_is_enum,is_interface} classification parity.
        const auto day_of_week = table.core_type("DayOfWeek");
        const auto enum_t = table.core_type("Enum");
        const auto val_t = table.core_type("ValueType");
        const auto obj_t = table.primitive(0x1c);
        const auto int_t = table.primitive(0x08);
        const auto idisp_t = table.core_type("IDisposable");
        const auto dt_t = table.core_type("DateTime");
        const auto arr_enum = table.szarray(day_of_week);
        const auto arr_idisp = table.szarray(idisp_t);
        const auto byref_int = table.byref(int_t);
        check(!prepare::runtime_type_is_type_desc(table, day_of_week), "enum is not TypeDesc");
        check(!prepare::runtime_type_is_type_desc(table, arr_enum), "SZArray is not TypeDesc");
        check(prepare::runtime_type_is_type_desc(table, byref_int), "byref must be TypeDesc");
        rejects([&] { (void)prepare::runtime_type_parent_is_enum(table, byref_int); }, Error::InternalError);
        rejects([&] { (void)prepare::runtime_type_is_interface(table, byref_int); }, Error::InternalError);
        check(prepare::runtime_type_parent_is_enum(table, day_of_week), "DayOfWeek must be enum");
        check(!prepare::runtime_type_parent_is_enum(table, enum_t), "System.Enum is not enum");
        check(!prepare::runtime_type_parent_is_enum(table, val_t), "System.ValueType is not enum");
        check(!prepare::runtime_type_parent_is_enum(table, obj_t), "System.Object is not enum");
        check(!prepare::runtime_type_parent_is_enum(table, int_t), "System.Int32 is not enum");
        check(!prepare::runtime_type_parent_is_enum(table, str), "System.String is not enum");
        check(!prepare::runtime_type_parent_is_enum(table, idisp_t), "IDisposable is not enum");
        check(!prepare::runtime_type_parent_is_enum(table, dt_t), "DateTime is not enum");
        check(!prepare::runtime_type_parent_is_enum(table, arr_enum), "DayOfWeek[] is not enum");
        check(prepare::runtime_type_is_interface(table, idisp_t), "IDisposable must be interface");
        check(!prepare::runtime_type_is_interface(table, arr_idisp), "IDisposable[] is not interface");
        check(!prepare::runtime_type_is_interface(table, day_of_week), "DayOfWeek is not interface");
        check(!prepare::runtime_type_is_interface(table, obj_t), "Object is not interface");
        check(!prepare::runtime_type_is_interface(table, int_t), "Int32 is not interface");
        check(!prepare::runtime_type_is_interface(table, str), "String is not interface");

        // 12e. 0x06000883 (get_IsActualEnum) & 0x06000884 (get_IsActualInterface) plans & tampers.
        const auto is_actual_enum_id = table.entry({core, 0x06000883u});
        const auto is_actual_iface_id = table.entry({core, 0x06000884u});
        const auto verify_rt_query = [&](types::MethodId target_id, types::MethodId peer_id,
                                         Id expected_count, Id scalar_idx) {
            auto plan = prepare::plan_managed(table, target_id);
            check(!plan.methods.empty() && plan.methods.front().id == target_id,
                  "runtime type query plan missing entry");
            for (const auto& pm : plan.methods) {
                prepare::validate_type_consumers(plan, pm);
                (void)interp::encode(pm.checked);
            }
            Id found_services = 0;
            const auto& sites = plan.methods.front().checked.sites;
            for (std::size_t idx = 0; idx < sites.size(); ++idx) {
                const auto& site = sites[idx];
                const auto op = static_cast<Service>(site.binding.service);
                if (op == Service::Managed) continue;
                ++found_services;
                check(prepare::is_runtime_type_service(op), "runtime type query service not classified");
                check(prepare::valid_runtime_type_site(table, target_id, site),
                      "valid runtime type query site rejected");
                check(!prepare::valid_runtime_type_site(table, peer_id, site),
                      "runtime type query site accepted under wrong method");
                check(!prepare::valid_runtime_type_site(table, get_cache, site),
                      "runtime type query site accepted under get_Cache");
                const auto reject_site = [&](const ir::ManagedSite& bad) {
                    check(!prepare::valid_runtime_type_site(table, target_id, bad),
                          "tampered runtime type query site accepted");
                    auto altered = plan;
                    altered.methods.front().checked.sites[idx] = bad;
                    rejects([&] { prepare::validate_type_consumers(altered, altered.methods.front()); },
                            Error::Unsupported);
                };
                auto bad = site;
                ++bad.il_offset;
                reject_site(bad);
                bad = site;
                bad.roots.clear();
                reject_site(bad);
                bad = site;
                bad.roots.push_back(bad.roots.front());
                reject_site(bad);
                bad = site;
                bad.binding.writes_receiver = true;
                reject_site(bad);
                bad = site;
                bad.binding.service = static_cast<Id>(Service::RuntimeTypeCachePresent);
                reject_site(bad);
            }
            check(found_services == expected_count, "unexpected runtime type query service count");
            auto stripped = plan;
            for (auto& s : stripped.methods.front().checked.sites) s.binding.service = 0;
            rejects([&] { prepare::validate_type_consumers(stripped, stripped.methods.front()); },
                    Error::Unsupported);
            auto bad_scalar = plan;
            bad_scalar.methods.front().checked.instructions[scalar_idx].op = ir::Op::Nop;
            rejects([&] { prepare::validate_type_consumers(bad_scalar, bad_scalar.methods.front()); },
                    Error::Unsupported);
            auto extra = plan;
            extra.methods.front().checked.instructions.push_back({ir::Op::Nop, 0, 0, 0, 0x40u});
            ++extra.methods.front().checked.blocks.back().count;
            rejects([&] { prepare::validate_type_consumers(extra, extra.methods.front()); },
                    Error::Unsupported);
        };
        verify_rt_query(is_actual_enum_id, is_actual_iface_id, 6u, 13u);
        verify_rt_query(is_actual_iface_id, is_actual_enum_id, 4u, 5u);

        // 12f. array_element_cor_type exact .NET 10.0.14 oracle mapping + 0x0600026c catalog & site guards.
        const std::uint8_t prims[] = {
            0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x18, 0x19
        };
        for (const auto p : prims) {
            check(prepare::array_element_cor_type(table, layouts, table.primitive(p)) == p,
                  "primitive array_element_cor_type mismatch");
        }
        const auto get_cor_id = table.entry({core, 0x0600026cu});
        const auto cor_enum_t = table.method(get_cor_id).result;
        check(prepare::array_element_cor_type(table, layouts, day_of_week) == 0x08u, "DayOfWeek[] -> I4");
        check(prepare::array_element_cor_type(table, layouts, cor_enum_t) == 0x05u, "CorElementType[] -> U1");
        check(prepare::array_element_cor_type(table, layouts, str) == 0x12u, "string[] -> CLASS");
        check(prepare::array_element_cor_type(table, layouts, obj_t) == 0x12u, "object[] -> CLASS");
        check(prepare::array_element_cor_type(table, layouts, idisp_t) == 0x12u, "IDisposable[] -> CLASS");
        check(prepare::array_element_cor_type(table, layouts, val_t) == 0x12u, "ValueType[] -> CLASS");
        check(prepare::array_element_cor_type(table, layouts, enum_t) == 0x12u, "Enum[] -> CLASS");
        check(prepare::array_element_cor_type(table, layouts, dt_t) == 0x11u, "DateTime[] -> VALUETYPE");
        check(prepare::array_element_cor_type(table, layouts, table.szarray(int_t)) == 0x1du, "int[][] -> SZARRAY");
        rejects([&] { (void)prepare::array_element_cor_type(table, layouts, table.primitive(0x01)); },
                Error::Unsupported);
        rejects([&] { (void)prepare::array_element_cor_type(table, layouts, byref_int); },
                Error::Unsupported);

        const types::Definition get_cor_def{core, 0x0600026cu};
        check(classify_service_at(table.scope(), {core, 0x060002ccu}, get_cor_def) ==
                  Service::ArrayElementCorType,
              "Array::IndexOf denied ArrayElementCorType");
        check(classify_service_at(table.scope(), {core, 0x06000364u}, get_cor_def) ==
                  Service::ArrayElementCorType,
              "Buffer::ByteLength denied ArrayElementCorType");
        rejects([&] { (void)classify_service_at(table.scope(), {core, 0x06000850u}, get_cor_def); },
                Error::Unsupported);
        rejects([&] { (void)classify_service(table.scope(), get_cor_def, {Service::ArrayElementCorType}); },
                Error::Unsupported);
        rejects([&] { (void)classify_service_at(table.scope(), {0, 0x06000001u}, get_cor_def); },
                Error::Unsupported);

        const auto byte_len_id = table.entry({core, 0x06000364u});
        ir::ManagedSite cor_site{};
        cor_site.op = ir::ManagedOp::CallVirt;
        cor_site.il_offset = 0x0cu;
        cor_site.source = 1;
        cor_site.destination = 1;
        cor_site.count = 1;
        cor_site.result = {Kind::I32, cor_enum_t};
        cor_site.binding.symbol = get_cor_id;
        cor_site.binding.owner = {Kind::Ref, table.core_type("Array")};
        cor_site.binding.value = cor_site.result;
        cor_site.binding.receiver_type = table.core_type("Array");
        cor_site.binding.service = static_cast<Id>(Service::ArrayElementCorType);
        cor_site.roots = {{0, {Kind::Ref, table.core_type("Array")}}, {1, {Kind::Ref, table.core_type("Array")}}};
        check(prepare::valid_array_element_cor_type_site(table, byte_len_id, cor_site),
              "valid 0x0600026c site rejected");
        check(!prepare::valid_array_element_cor_type_site(table, get_cache, cor_site),
              "0x0600026c site accepted for non-Array/Buffer caller");
        {
            auto bad = cor_site;
            bad.il_offset = 0x0bu;
            check(!prepare::valid_array_element_cor_type_site(table, byte_len_id, bad), "wrong IL offset");
            bad = cor_site;
            bad.il_offset = 0x29u;  // Real callvirt in Buffer::ByteLength targeting get_NativeLength, not 0x0600026c.
            check(!prepare::valid_array_element_cor_type_site(table, byte_len_id, bad), "wrong callvirt operand");
            bad = cor_site;
            bad.roots.pop_back();
            check(!prepare::valid_array_element_cor_type_site(table, byte_len_id, bad), "missing receiver root");
            bad = cor_site;
            bad.roots.push_back(bad.roots.back());
            check(!prepare::valid_array_element_cor_type_site(table, byte_len_id, bad), "duplicate receiver root");
            bad = cor_site;
            bad.roots.back().value = {Kind::ByRef, table.core_type("Array")};
            check(!prepare::valid_array_element_cor_type_site(table, byte_len_id, bad), "non-Ref root");
            bad = cor_site;
            bad.binding.receiver_type = obj_t;
            check(!prepare::valid_array_element_cor_type_site(table, byte_len_id, bad), "non-Array receiver_type");
            bad = cor_site;
            bad.binding.writes_receiver = true;
            check(!prepare::valid_array_element_cor_type_site(table, byte_len_id, bad), "writes_receiver");
            bad = cor_site;
            bad.op = ir::ManagedOp::Call;
            check(!prepare::valid_array_element_cor_type_site(table, byte_len_id, bad), "opcode mismatch");
        }

        // 12g. 0x0600026e (Array::IsValueOfElementType) plan_managed, validate_type_consumers & tampers.
        const auto is_val_elem_id = table.entry({core, 0x0600026eu});
        auto is_val_plan = prepare::plan_managed(table, is_val_elem_id);
        check(!is_val_plan.methods.empty() && is_val_plan.methods.front().id == is_val_elem_id,
              "0x0600026e plan missing entry");
        for (const auto& pm : is_val_plan.methods) {
            prepare::validate_type_consumers(is_val_plan, pm);
            (void)interp::encode(pm.checked);
        }
        Id is_val_services = 0;
        const auto& is_val_sites = is_val_plan.methods.front().checked.sites;
        for (std::size_t idx = 0; idx < is_val_sites.size(); ++idx) {
            const auto& site = is_val_sites[idx];
            const auto op = static_cast<Service>(site.binding.service);
            if (op == Service::Managed) continue;
            ++is_val_services;
            check(prepare::is_runtime_type_service(op), "0x0600026e service not classified");
            check(prepare::valid_runtime_type_site(table, is_val_elem_id, site),
                  "valid 0x0600026e site rejected");
            check(!prepare::valid_runtime_type_site(table, get_cache, site),
                  "0x0600026e site accepted under get_Cache");
            const auto reject_site = [&](const ir::ManagedSite& bad) {
                check(!prepare::valid_runtime_type_site(table, is_val_elem_id, bad),
                      "tampered 0x0600026e site accepted");
                auto altered = is_val_plan;
                altered.methods.front().checked.sites[idx] = bad;
                rejects([&] { prepare::validate_type_consumers(altered, altered.methods.front()); },
                        Error::Unsupported);
            };
            auto bad = site;
            ++bad.il_offset;
            reject_site(bad);
            bad = site;
            bad.roots.clear();
            reject_site(bad);
            bad = site;
            bad.roots.push_back(bad.roots.front());
            reject_site(bad);
            bad = site;
            bad.binding.writes_receiver = true;
            reject_site(bad);
            bad = site;
            bad.binding.service = static_cast<Id>(
                op == Service::ObjectTypeId ? Service::ArrayElementTypeId : Service::ObjectTypeId);
            reject_site(bad);
        }
        check(is_val_services == 3, "missing 0x0600026e service sites");
        {
            auto stripped = is_val_plan;
            for (auto& s : stripped.methods.front().checked.sites) s.binding.service = 0;
            rejects([&] { prepare::validate_type_consumers(stripped, stripped.methods.front()); },
                    Error::Unsupported);
            auto bad_ceq = is_val_plan;
            bad_ceq.methods.front().checked.instructions[5].op = ir::Op::Nop;
            rejects([&] { prepare::validate_type_consumers(bad_ceq, bad_ceq.methods.front()); },
                    Error::Unsupported);
            auto extra = is_val_plan;
            extra.methods.front().checked.instructions.push_back({ir::Op::Nop, 0, 0, 0, 0x20u});
            ++extra.methods.front().checked.blocks.back().count;
            rejects([&] { prepare::validate_type_consumers(extra, extra.methods.front()); },
                    Error::Unsupported);
        }
    }

    // 13. Wave 6 Priority 3D: 0x06000895 (RuntimeType::GetCorElementType),
    //     0x060004cf (Enum::InternalGetCorElementType),
    //     0x060004d1 (Enum::InternalGetUnderlyingType),
    //     0x06000882 (RuntimeType::get_IsEnum) & 0x06000ac7 (Type::get_IsEnum) fold.
    {
        // 13a. Direct QCall / internalcall rejection.
        rejects([&] { (void)prepare::plan_managed(table, table.entry({core, 0x06008172u})); }, Error::Unsupported);
        rejects([&] { (void)prepare::plan_managed(table, table.entry({core, 0x06008178u})); }, Error::Unsupported);
        rejects([&] { (void)prepare::plan_managed(table, table.entry({core, 0x06008159u})); }, Error::Unsupported);

        // 13b. runtime_type_cor_element_type & runtime_type_primitive_cor_element_type parity.
        const auto day_of_week = table.core_type("DayOfWeek");
        const auto enum_t = table.core_type("Enum");
        const auto val_t = table.core_type("ValueType");
        const auto obj_t = table.primitive(0x1c);
        const auto int_t = table.primitive(0x08);
        const auto idisp_t = table.core_type("IDisposable");
        const auto dt_t = table.core_type("DateTime");
        const auto arg_handle_t = table.core_type("RuntimeArgumentHandle");
        const auto arr_t = table.core_type("Array");
        const auto arr_int = table.szarray(int_t);
        const auto byref_int = table.byref(int_t);
        const auto get_cor_id = table.entry({core, 0x0600026cu});
        const auto cor_enum_t = table.method(get_cor_id).result;
        const std::uint8_t prim_codes[] = {
            0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
            0x0a, 0x0b, 0x0c, 0x0d, 0x16, 0x18, 0x19
        };
        for (const auto p : prim_codes) {
            const auto pt = table.primitive(p);
            check(prepare::runtime_type_cor_element_type(table, pt) == p,
                  "primitive runtime_type_cor_element_type mismatch");
            check(prepare::runtime_type_primitive_cor_element_type(table, pt) == p,
                  "primitive runtime_type_primitive_cor_element_type mismatch");
        }
        check(prepare::runtime_type_cor_element_type(table, str) == 0x12u, "string cor_element");
        check(prepare::runtime_type_cor_element_type(table, obj_t) == 0x12u, "object cor_element");
        check(prepare::runtime_type_cor_element_type(table, val_t) == 0x12u, "ValueType cor_element");
        check(prepare::runtime_type_cor_element_type(table, enum_t) == 0x12u, "Enum cor_element");
        check(prepare::runtime_type_cor_element_type(table, idisp_t) == 0x12u, "IDisposable cor_element");
        check(prepare::runtime_type_cor_element_type(table, dt_t) == 0x11u, "DateTime cor_element");
        check(prepare::runtime_type_cor_element_type(table, arg_handle_t) == 0x11u, "RuntimeArgumentHandle cor_element");
        check(prepare::runtime_type_cor_element_type(table, day_of_week) == 0x11u, "DayOfWeek cor_element");
        check(prepare::runtime_type_cor_element_type(table, cor_enum_t) == 0x11u, "CorElementType cor_element");
        check(prepare::runtime_type_cor_element_type(table, arr_int) == 0x1du, "int[] cor_element");
        check(prepare::runtime_type_cor_element_type(table, byref_int) == 0x10u, "int& cor_element");

        check(prepare::runtime_type_primitive_cor_element_type(table, str) == 0x12u, "string prim_cor");
        check(prepare::runtime_type_primitive_cor_element_type(table, obj_t) == 0x12u, "object prim_cor");
        check(prepare::runtime_type_primitive_cor_element_type(table, val_t) == 0x12u, "ValueType prim_cor");
        check(prepare::runtime_type_primitive_cor_element_type(table, enum_t) == 0x12u, "Enum prim_cor");
        check(prepare::runtime_type_primitive_cor_element_type(table, idisp_t) == 0x12u, "IDisposable prim_cor");
        check(prepare::runtime_type_primitive_cor_element_type(table, dt_t) == 0x11u, "DateTime prim_cor");
        check(prepare::runtime_type_primitive_cor_element_type(table, arg_handle_t) == 0x18u,
              "RuntimeArgumentHandle prim_cor must be ELEMENT_TYPE_I");
        check(prepare::runtime_type_primitive_cor_element_type(table, day_of_week) == 0x08u, "DayOfWeek prim_cor");
        check(prepare::runtime_type_primitive_cor_element_type(table, cor_enum_t) == 0x05u, "CorElementType prim_cor");
        check(prepare::runtime_type_primitive_cor_element_type(table, arr_int) == 0x1du, "int[] prim_cor");
        rejects([&] { (void)prepare::runtime_type_primitive_cor_element_type(table, byref_int); },
                Error::InternalError);
        rejects([&] { (void)prepare::runtime_type_cor_element_type(table, 0u); }, Error::InternalError);
        rejects([&] { (void)prepare::runtime_type_primitive_cor_element_type(table, 0u); }, Error::InternalError);

        // 13c. runtime_type_is_subclass_of exact .NET 10.0.14 oracle parity.
        check(!prepare::runtime_type_is_subclass_of(table, obj_t, obj_t), "object <: object");
        check(!prepare::runtime_type_is_subclass_of(table, int_t, int_t), "int <: int");
        check(!prepare::runtime_type_is_subclass_of(table, day_of_week, day_of_week), "DayOfWeek <: DayOfWeek");
        check(!prepare::runtime_type_is_subclass_of(table, enum_t, enum_t), "Enum <: Enum");
        check(!prepare::runtime_type_is_subclass_of(table, idisp_t, idisp_t), "IDisposable <: IDisposable");
        check(!prepare::runtime_type_is_subclass_of(table, byref_int, byref_int), "int& <: int&");
        check(prepare::runtime_type_is_subclass_of(table, day_of_week, enum_t), "DayOfWeek <: Enum");
        check(prepare::runtime_type_is_subclass_of(table, day_of_week, val_t), "DayOfWeek <: ValueType");
        check(prepare::runtime_type_is_subclass_of(table, day_of_week, obj_t), "DayOfWeek <: object");
        check(!prepare::runtime_type_is_subclass_of(table, day_of_week, idisp_t), "DayOfWeek <: IDisposable");
        check(!prepare::runtime_type_is_subclass_of(table, day_of_week, int_t), "DayOfWeek <: int");
        check(prepare::runtime_type_is_subclass_of(table, enum_t, val_t), "Enum <: ValueType");
        check(prepare::runtime_type_is_subclass_of(table, enum_t, obj_t), "Enum <: object");
        check(prepare::runtime_type_is_subclass_of(table, val_t, obj_t), "ValueType <: object");
        check(!prepare::runtime_type_is_subclass_of(table, val_t, enum_t), "ValueType <: Enum");
        check(prepare::runtime_type_is_subclass_of(table, int_t, val_t), "int <: ValueType");
        check(prepare::runtime_type_is_subclass_of(table, int_t, obj_t), "int <: object");
        check(!prepare::runtime_type_is_subclass_of(table, int_t, enum_t), "int <: Enum");
        check(prepare::runtime_type_is_subclass_of(table, str, obj_t), "string <: object");
        check(!prepare::runtime_type_is_subclass_of(table, str, val_t), "string <: ValueType");
        check(prepare::runtime_type_is_subclass_of(table, arr_int, arr_t), "int[] <: Array");
        check(prepare::runtime_type_is_subclass_of(table, arr_int, obj_t), "int[] <: object");
        check(!prepare::runtime_type_is_subclass_of(table, arr_int, enum_t), "int[] <: Enum");
        check(!prepare::runtime_type_is_subclass_of(table, idisp_t, obj_t), "IDisposable <: object must be false");
        check(!prepare::runtime_type_is_subclass_of(table, idisp_t, enum_t), "IDisposable <: Enum");
        check(prepare::runtime_type_is_subclass_of(table, byref_int, obj_t), "int& <: object");
        check(!prepare::runtime_type_is_subclass_of(table, byref_int, enum_t), "int& <: Enum");
        check(!prepare::runtime_type_is_subclass_of(table, day_of_week, byref_int), "DayOfWeek <: int&");
        rejects([&] { (void)prepare::runtime_type_is_subclass_of(table, 0u, obj_t); }, Error::InternalError);
        rejects([&] { (void)prepare::runtime_type_is_subclass_of(table, obj_t, 0u); }, Error::InternalError);

        // 13d. RuntimeTypeView::fold positive & negative controls.
        const auto rt_cor_id = table.entry({core, 0x06000895u});
        const auto enum_cor_id = table.entry({core, 0x060004cfu});
        const auto enum_under_id = table.entry({core, 0x060004d1u});
        const auto rt_is_enum_id = table.entry({core, 0x06000882u});
        const auto type_is_enum_id = table.entry({core, 0x06000ac7u});
        const auto is_actual_enum_id = table.entry({core, 0x06000883u});
        const auto is_actual_iface_id = table.entry({core, 0x06000884u});
        const auto rt_type = table.core_type("RuntimeType");
        const auto type_type = table.core_type("Type");
        const auto make_inst_bind = [&](types::MethodId sym, types::TypeId owner, types::TypeId res) {
            ir::ManagedBinding b;
            b.symbol = sym;
            b.owner = {Kind::Ref, owner};
            b.value = {Kind::I32, res};
            return b;
        };
        const auto make_static_bind = [&](types::MethodId sym, types::TypeId param, types::TypeId res) {
            ir::ManagedBinding b;
            b.symbol = sym;
            b.value = {Kind::I32, res};
            b.parameters = {{Kind::Ref, param}};
            return b;
        };
        const auto fold_type = [&](const ir::ManagedBinding& b, types::TypeId rep) {
            const ir::Fact f{ir::FactKind::Type, rep};
            return prepare::RuntimeTypeView::fold(table, get_cache, b, 1u, &f);
        };
        const auto b_act_enum = make_inst_bind(is_actual_enum_id, rt_type, table.primitive(0x02));
        const auto b_act_iface = make_inst_bind(is_actual_iface_id, rt_type, table.primitive(0x02));
        const auto b_rt_is_enum = make_inst_bind(rt_is_enum_id, rt_type, table.primitive(0x02));
        const auto b_type_is_enum = make_inst_bind(type_is_enum_id, type_type, table.primitive(0x02));
        const auto b_rt_cor = make_inst_bind(rt_cor_id, rt_type, cor_enum_t);
        const auto b_enum_cor = make_static_bind(enum_cor_id, rt_type, cor_enum_t);

        check(fold_type(b_act_enum, day_of_week) == ir::Fact{ir::FactKind::I32, 1u}, "fold IsActualEnum(DayOfWeek)");
        check(fold_type(b_act_enum, int_t) == ir::Fact{ir::FactKind::I32, 0u}, "fold IsActualEnum(int)");
        check(fold_type(b_act_enum, byref_int) == ir::Fact{ir::FactKind::I32, 0u}, "fold IsActualEnum(int&)");
        check(fold_type(b_act_iface, idisp_t) == ir::Fact{ir::FactKind::I32, 1u}, "fold IsActualInterface(IDisposable)");
        check(fold_type(b_act_iface, byref_int) == ir::Fact{ir::FactKind::I32, 0u}, "fold IsActualInterface(int&)");
        check(fold_type(b_rt_is_enum, day_of_week) == ir::Fact{ir::FactKind::I32, 1u}, "fold RT.IsEnum(DayOfWeek)");
        check(fold_type(b_rt_is_enum, enum_t) == ir::Fact{ir::FactKind::I32, 0u}, "fold RT.IsEnum(Enum)");
        check(fold_type(b_rt_is_enum, byref_int) == ir::Fact{}, "RT.IsEnum(TypeDesc) must not fold");
        check(fold_type(b_type_is_enum, day_of_week) == ir::Fact{ir::FactKind::I32, 1u}, "fold Type.IsEnum(DayOfWeek)");
        check(fold_type(b_type_is_enum, int_t) == ir::Fact{ir::FactKind::I32, 0u}, "fold Type.IsEnum(int)");
        check(fold_type(b_type_is_enum, byref_int) == ir::Fact{}, "Type.IsEnum(TypeDesc) must not fold");
        check(fold_type(b_rt_cor, day_of_week) == ir::Fact{ir::FactKind::I32, 0x11u}, "fold GetCorElementType(enum)");
        check(fold_type(b_rt_cor, int_t) == ir::Fact{ir::FactKind::I32, 0x08u}, "fold GetCorElementType(int)");
        check(fold_type(b_rt_cor, byref_int) == ir::Fact{ir::FactKind::I32, 0x10u}, "fold GetCorElementType(int&)");
        check(fold_type(b_enum_cor, day_of_week) == ir::Fact{ir::FactKind::I32, 0x08u}, "fold Enum.Cor(DayOfWeek)");
        check(fold_type(b_enum_cor, cor_enum_t) == ir::Fact{ir::FactKind::I32, 0x05u}, "fold Enum.Cor(CorElementType)");
        check(fold_type(b_enum_cor, arg_handle_t) == ir::Fact{ir::FactKind::I32, 0x18u}, "fold Enum.Cor(ArgHandle)");
        check(fold_type(b_enum_cor, byref_int) == ir::Fact{}, "Enum.Cor(TypeDesc) must not fold");

        // Negative fold controls: null args, non-Type fact, bits==0, non-zero service/constraint, Tail, bad arity.
        const ir::Fact f_day{ir::FactKind::Type, day_of_week};
        const ir::Fact f_nonnull{ir::FactKind::NonNull, day_of_week};
        const ir::Fact f_zero{ir::FactKind::Type, 0u};
        check(prepare::RuntimeTypeView::fold(table, get_cache, b_act_enum, 1u, nullptr) == ir::Fact{}, "null args fold");
        check(prepare::RuntimeTypeView::fold(table, get_cache, b_act_enum, 2u, &f_day) == ir::Fact{}, "count!=1 fold");
        check(prepare::RuntimeTypeView::fold(table, get_cache, b_act_enum, 1u, &f_nonnull) == ir::Fact{}, "NonNull fold");
        check(prepare::RuntimeTypeView::fold(table, get_cache, b_act_enum, 1u, &f_zero) == ir::Fact{}, "zero bits fold");
        {
            auto bad = b_rt_cor;
            bad.service = static_cast<Id>(Service::RuntimeTypeCorElementType);
            check(fold_type(bad, int_t) == ir::Fact{}, "service!=0 fold");
            bad = b_rt_cor;
            bad.constrained_type = rt_type;
            check(fold_type(bad, int_t) == ir::Fact{}, "constrained fold");
            bad = b_rt_cor;
            bad.transfer = ir::CallTransfer::Tail;
            check(fold_type(bad, int_t) == ir::Fact{}, "tail call fold");
            bad = b_rt_cor;
            bad.owner = {};
            bad.parameters = {{Kind::Ref, rt_type}};
            check(fold_type(bad, int_t) == ir::Fact{}, "static shape on instance fold");
            auto bad_st = b_enum_cor;
            bad_st.owner = {Kind::Ref, rt_type};
            bad_st.parameters.clear();
            check(fold_type(bad_st, day_of_week) == ir::Fact{}, "instance shape on static fold");
        }

        // 13e. Full plan_managed, validate_type_consumers, valid_runtime_type_site & tamper matrix
        //      for 0x06000895, 0x060004cf, 0x060004d1, and 0x06000882.
        const auto verify_w6_target = [&](types::MethodId target_id, types::MethodId peer_id,
                                          Id expected_services, std::optional<Id> scalar_idx) {
            auto plan = prepare::plan_managed(table, target_id);
            check(!plan.methods.empty() && plan.methods.front().id == target_id,
                  "w6 runtime type plan missing entry");
            for (const auto& pm : plan.methods) {
                prepare::validate_type_consumers(plan, pm);
                (void)interp::encode(pm.checked);
            }
            Id found_services = 0;
            const auto& sites = plan.methods.front().checked.sites;
            for (std::size_t idx = 0; idx < sites.size(); ++idx) {
                const auto& site = sites[idx];
                const auto op = static_cast<Service>(site.binding.service);
                if (op == Service::Managed) continue;
                ++found_services;
                check(prepare::is_runtime_type_service(op), "w6 runtime type service not classified");
                check(prepare::valid_runtime_type_site(table, target_id, site),
                      "valid w6 runtime type site rejected");
                check(!prepare::valid_runtime_type_site(table, peer_id, site),
                      "w6 runtime type site accepted under wrong peer method");
                check(!prepare::valid_runtime_type_site(table, get_cache, site),
                      "w6 runtime type site accepted under get_Cache");
                const auto reject_site = [&](const ir::ManagedSite& bad) {
                    check(!prepare::valid_runtime_type_site(table, target_id, bad),
                          "tampered w6 runtime type site accepted");
                    auto altered = plan;
                    altered.methods.front().checked.sites[idx] = bad;
                    rejects([&] { prepare::validate_type_consumers(altered, altered.methods.front()); },
                            Error::Unsupported);
                };
                auto bad = site;
                ++bad.il_offset;
                reject_site(bad);
                bad = site;
                if (!bad.roots.empty()) {
                    bad.roots.pop_back();
                    reject_site(bad);
                    bad = site;
                    bad.roots.push_back(bad.roots.back());
                    reject_site(bad);
                }
                bad = site;
                bad.binding.writes_receiver = true;
                reject_site(bad);
                bad = site;
                bad.binding.service = static_cast<Id>(Service::RuntimeTypeCachePresent);
                reject_site(bad);
            }
            check(found_services == expected_services, "unexpected w6 runtime type service count");
            auto stripped = plan;
            for (auto& s : stripped.methods.front().checked.sites) s.binding.service = 0;
            rejects([&] { prepare::validate_type_consumers(stripped, stripped.methods.front()); },
                    Error::Unsupported);
            if (scalar_idx) {
                auto bad_scalar = plan;
                bad_scalar.methods.front().checked.instructions[*scalar_idx].op = ir::Op::Nop;
                rejects([&] { prepare::validate_type_consumers(bad_scalar, bad_scalar.methods.front()); },
                        Error::Unsupported);
            }
            auto extra = plan;
            extra.methods.front().checked.instructions.push_back({ir::Op::Nop, 0, 0, 0, 0x50u});
            ++extra.methods.front().checked.blocks.back().count;
            rejects([&] { prepare::validate_type_consumers(extra, extra.methods.front()); },
                    Error::Unsupported);
            return plan;
        };
        (void)verify_w6_target(rt_cor_id, enum_under_id, 2u, 5u);
        (void)verify_w6_target(enum_cor_id, rt_is_enum_id, 3u, std::nullopt);
        const auto under_plan = verify_w6_target(enum_under_id, enum_cor_id, 3u, std::nullopt);
        check(under_plan.methods.size() >= 2, "Enum::InternalGetUnderlyingType should pull Enum::.cctor");
        auto is_enum_plan = verify_w6_target(rt_is_enum_id, rt_cor_id, 7u, 5u);
        // Verify all 3 scalar ops and TypeToken binding tamper on 0x06000882.
        for (const Id idx : {15u, 18u}) {
            auto bad_sc = is_enum_plan;
            bad_sc.methods.front().checked.instructions[idx].op = ir::Op::Nop;
            rejects([&] { prepare::validate_type_consumers(bad_sc, bad_sc.methods.front()); },
                    Error::Unsupported);
        }
        {
            auto bad_tok = is_enum_plan;
            bad_tok.type_tokens.erase({rt_is_enum_id, 0x11u});
            rejects([&] { prepare::validate_type_consumers(bad_tok, bad_tok.methods.front()); },
                    Error::Unsupported);
            auto forged = cache_plan;
            forged.methods.front().checked.sites[1].binding.service =
                static_cast<Id>(Service::RuntimeTypeCorElementType);
            rejects([&] { prepare::validate_type_consumers(forged, forged.methods.front()); },
                    Error::Unsupported);
        }
    }
}

void run(const types::BindingScope& scope) {
    InstantiationTable table(scope);
    conditional_references(table);
    types::LayoutTable layouts(table);
    runtime_type_boundaries(table, layouts);
    monitor(table, 0x06003e2e, 0x06003e2f, Service::MonitorEnter);
    monitor(table, 0x06003e36, 0x06003e2f, Service::MonitorEnter);
    monitor(table, 0x06003e3b, 0x06003e38, Service::MonitorExit);
    InstantiationTable other(scope);
    bool failed = false;
    try {
        query_layout(other, layouts, other.primitive(8));
    } catch (const Failure& error) {
        failed = error.code == Error::BadArgument;
    }
    check(failed, "layout belonged to another scope");
    constexpr Expected expected[] = {
        {"Integer", true, false, 4}, {"PairOfInt", true, false, 8}, {"PairOfObject", true, true, 16},
        {"Vector", false, true, 8}, {"Text", false, true, 8}, {"Root", false, true, 8}
    };
    const auto& image = scope.image(0);
    Id matches = 0;
    for (Id i = 1; i <= image.tables().rows(6); ++i) {
        const auto method = image.method(0x06000000u | i);
        if (method.name == "CompareOpen") continue;  // Reached via a closed MethodSpec below.
        const auto caller = table.entry({0, method.token});
        if (method.name == "FactoryOrder" || method.name == "FactoryEqual") {
            factory_call(table, layouts, caller, method.name == "FactoryEqual");
            ++matches;
        }
        if (method.name == "FactoryUnsupported") {
            rejects([&] { prepare::plan_managed(table, caller); }, Error::Unsupported);
            ++matches;
        }
        if (method.name == "NullableBox") {
            nullable_box(table, layouts, caller);
            ++matches;
        }
        if (method.name == "OpenValue" || method.name == "OpenInterface") {
            open_definition(table, layouts, caller, method.name == "OpenValue");
            ++matches;
        }
        if (method.name == "GenericIdentity") {
            generic_call(table, layouts, caller);
            ++matches;
        }
        if (method.name == "Traced" || method.name == "Untraced") {
            const auto checked = Input{table, caller}.checked();
            check(checked.sites.size() == 1, "unexpected intrinsic call count");
            auto binding = checked.sites.front().binding;
            const auto target = table.method(binding.symbol).definition;
            binding.service = static_cast<Id>(classify_service(scope, target));
            check(fold_call(table, binding, nullptr, 0) == ir::Fact{}, "missing layout not guarded");
            const auto result = fold_call(table, binding, nullptr, 0, &layouts);
            check(result == ir::Fact{ir::FactKind::I32, method.name == "Traced" ? 1u : 0u},
                  "incorrect reference predicate");
            binding.service = static_cast<Id>(Service::VectorAcceleration);
            check(fold_call(table, binding, nullptr, 0, &layouts) == ir::Fact{}, "cross-service proof");
            ++matches;
        }
        if (method.name == "ByType" || method.name == "ByLayout") {
            const bool by_type = method.name == "ByType";
            const auto planned = prepare::plan_managed(table, caller);
            const auto& checked = planned.methods.front().checked;
            check(checked.proofs.size() == 1 &&
                  checked.proofs[0].left == ir::Fact{ir::FactKind::I32, by_type ? 1u : 0u},
                  "lost branch evidence");
            check(checked.sites.size() == (by_type ? 0u : 1u), "lost an ordinary service call");
            ++matches;
        }
        if (method.name == "Combined") {
            auto mixed = Input{table, caller}.checked();
            check(mixed.sites.size() == 5, "combined method shape");
            const auto after = mixed.sites.back();
            project_type_queries(table, caller, mixed);
            check(mixed.sites.size() == 2 && mixed.sites.back() == after, "adjacent site lost");
            const auto code = interp::encode(mixed);
            check(code.sites.size() == 2 && code.sites.back() == after, "wrong slot side table");
            ++matches;
        }
        if (method.name == "DifferentProperty") {
            auto original = Input{table, caller}.checked();
            project_type_queries(table, caller, original);
            check(original.sites.size() == 3, "unrelated property was projected");
            ++matches;
        }
        for (const auto& entry : expected) {
            if (method.name == entry.name) {
                verify(table, layouts, caller, entry);
                ++matches;
            }
        }
    }
    check(matches == 19, "missing type observations");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 4, "usage: type_queries_test TypeCases.dll System.Private.CoreLib.dll System.Runtime.dll");
        const metadata::CliImage user(view(read_file(argv[1])));
        const loader::FrameworkInput core(view(read_file(argv[2])), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput runtime(view(read_file(argv[3])), "win-x64", loader::FrameworkRole::Runtime);
        run(types::BindingScope({&user, &core.image(), &runtime.image()}, {&core, &runtime}));
        std::puts("Type query projection, metadata identity, layout and budget OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token=%08x IL=%08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
