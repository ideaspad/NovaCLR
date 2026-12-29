#include "novaclr.h"
#include "vm/typed/linked_type_test.h"
#include "vm/typed/linked_type_query.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/module_index.h"
#include "vm/typed/registered_matrix.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace md = novaclr::metadata;
namespace typed = novaclr::vm::typed;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

std::string diagnostic() {
    char message[2048]{};
    uint32_t size = 0;
    CHECK(novaclr_diagnostic(message, sizeof message, &size) == 0);
    CHECK(size && size <= sizeof message && message[size - 1] == 0);
    return message;
}

md::Image image(const char* path) {
    std::ifstream input(path, std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
    CHECK(!bytes.empty());
    return md::parse_image(bytes.data(), bytes.size());
}

const md::Method& method(const md::Image& core, std::string_view type, std::string_view name) {
    for (const auto& entry : core.methods) {
        if (entry.type == type && entry.name == name) return entry;
    }
    throw std::runtime_error("missing CoreLib method");
}

void check_registry(const md::Image& source, const md::Image& left, const md::Image& right,
                    const md::Image& core, const md::Image& facade) {
    typed::ModuleIndex index;
    const typed::Module module(source);
    const std::vector<const md::Image*> images{&source, &left, &right, &core, &facade};
    auto plan = index.compile(source, method(source, "InstanceCases", "Cross"), images);
    const auto& entry = plan.methods.at(plan.entry);
    std::vector<uint32_t> handles;
    const typed::LinkedTypeTest* test = nullptr;
    for (const auto& ins : entry.code) {
        if (ins.op == 0xd0) {
            const auto type = plan.types.at(ins.operand);
            if (type.kind == typed::Kind::TypeHandle && typed::registered_rank(type.token) == 2)
                handles.push_back(type.token);
        }
        if (ins.op == 0x6f && plan.calls.at(ins.operand).builtin == typed::Builtin::LinkedTypeTest)
            test = plan.dependencies->type_test(source, ins.operand);
    }
    CHECK(test && handles.size() == 2 && handles.front() != handles.back());
    CHECK(plan.literal_type_names.at(handles[0]) == plan.literal_type_names.at(handles[1]));
    typed::LinkedTypeTest::Cache cache;
    for (auto to : handles) {
        for (auto from : handles) {
            const auto output = test->execute(plan, cache, to, from, {});
            CHECK(!output.status && output.value == (to == from));
        }
    }
    const auto& cross = method(source, "InstanceCases", "CrossArguments");
    for (const auto* present : {&left, &right}) {
        typed::ModuleIndex partial;
        try {
            partial.compile(source, cross, {&source, present, &core, &facade});
            throw std::runtime_error("same-name peer substituted for missing argument");
        } catch (const novaclr::ir::Error& error) {
            CHECK(error.status == 5 && error.token == cross.token && error.il_offset == 0);
            CHECK(std::string_view(error.reason) == "missing registered generic argument");
            std::cout << "Partial typed closure " << present->assembly_name << " status=5 IL_0000 "
                      << error.reason << '\n';
        }
    }
    auto generic = index.compile(source, cross, images);
    auto& code = generic.methods.at(generic.entry);
    std::vector<std::pair<uint32_t, uint32_t>> sites;
    for (const auto& ins : code.code) {
        if (ins.op != 0xd0) continue;
        const auto* shape = generic.dependencies->reflected_generic(source, ins.operand);
        if (!shape || shape->arguments.size() != 3) continue;
        CHECK(!shape->framework && typed::registered_type(shape->arguments[0]) &&
              typed::registered_type(shape->arguments[1]) && shape->arguments[0] != shape->arguments[1]);
        sites.emplace_back(ins.operand, ins.il);
    }
    CHECK(sites.size() == 2);
    const auto* a = generic.dependencies->reflected_generic(source, sites.front().first);
    const auto* b = generic.dependencies->reflected_generic(source, sites.back().first);
    CHECK(a->definition == b->definition && a->handle != b->handle &&
          a->arguments[0] == b->arguments[1] && a->arguments[1] == b->arguments[0]);
    auto& original = generic.types.at(sites.front().first);
    const auto saved_token = original.token;
    original.token = b->handle;
    try {
        typed::verify(module, generic, code);
        throw std::runtime_error("cross-assembly generic substitution accepted");
    } catch (const novaclr::ir::Error& error) {
        CHECK(error.status == 3 && error.token == code.method->token && error.il_offset == sites.front().second);
    }
    original.token = saved_token;
    typed::verify(module, generic, code);
    std::cout << "Checked generic argument scopes, order, forged TypeSpec handle and restored verification\n";
    auto nullable = index.compile(source, method(source, "InstanceCases", "NullableScalars"), images);
    const auto& body = nullable.methods.at(nullable.entry);
    for (const auto& ins : body.code) {
        if (ins.op != 0xd0 || nullable.types.at(ins.operand) != typed::Type{typed::Kind::NullableNumeric, 11})
            continue;
        auto& shape = nullable.types.at(ins.operand);
        const auto saved = shape;
        shape = {typed::Kind::NullableNumeric, 10};
        try {
            typed::verify(module, nullable, body);
            throw std::runtime_error("forged nullable argument accepted");
        } catch (const novaclr::ir::Error& error) {
            std::cout << "Forged nullable status=" << error.status << " offset=" << error.il_offset
                      << " expected=" << ins.il << ' ' << error.reason << '\n';
            CHECK(error.status == 3 && error.token == body.method->token && error.il_offset == ins.il);
        }
        shape = saved;
        typed::verify(module, nullable, body);
        std::cout << "Checked both registered TypeSpec identities in both directions and forged nullable argument\n";
        return;
    }
    throw std::runtime_error("missing nullable UInt64 token");
}

void check_queries(const md::Image& source, const md::Image& core, const md::Image& facade) {
    using Query = typed::LinkedTypeQuery;
    using namespace std::string_view_literals;
    typed::ModuleIndex index;
    const auto plan = index.compile(source, method(source, "InstanceCases", "Underlying"), {&source, &core, &facade});
    const auto& body = plan.methods.at(plan.entry);
    uint32_t wide = 0;
    const Query* query = nullptr;
    for (const auto& ins : body.code) {
        if (ins.op == 0xd0 && plan.types.at(ins.operand) == typed::Type{typed::Kind::NullableNumeric, 10})
            wide = ins.operand;
        if (ins.op == 0x28) {
            const auto* maybe = plan.dependencies->type_query(source, ins.operand);
            if (maybe && maybe->entry() == Query::Entry::Underlying) query = maybe;
        }
    }
    CHECK(wide && query && &query->image() == &core);
    const auto& root = method(core, "System.Nullable", "GetUnderlyingType");
    CHECK(&query->target() == &root && query->bytes() > root.il_size);
    Query::Trace trace;
    Query::Runtime state;
    novaclr::interp::Options options;
    const auto one = [&](bool cold) {
        const auto result = query->execute(plan, state, wide, options, &trace);
        CHECK(!result.execution.status && result.value == static_cast<uint32_t>(typed::Kind::I64));
        unsigned initializers = 0, definitions = 0, instantiations = 0, tokens = 0;
        int depth = 0;
        for (const auto& e : trace) {
            CHECK(e.caller && e.site && e.callee);
            if ("service"sv == e.kind) {
                if (e.callee->name == "GetGenericTypeDefinition") ++definitions;
                if (e.callee->name == "GetInstantiation") ++instantiations;
            } else if ("enter"sv == e.kind) {
                ++depth;
                if (e.callee->name == "InitializeCache") ++initializers;
                if (e.callee->name == "GetTypeFromHandle") ++tokens;
            } else {
                CHECK("return"sv == e.kind && depth > 0);
                --depth;
            }
        }
        CHECK(!depth && initializers == unsigned(cold) && definitions == unsigned(cold));
        CHECK(instantiations == 1 && tokens == 1);
        return result.execution.steps;
    };
    const auto cold = one(true);
    const auto warm = one(false);
    CHECK(cold > warm);
    for (const auto other : {static_cast<uint32_t>(typed::Kind::I32), typed::nullable_definition_id}) {
        const auto result = query->execute(plan, state, other, options, &trace);
        CHECK(!result.execution.status && !result.value);
        for (const auto& e : trace)
            CHECK(e.callee->name != "GetGenericTypeDefinition" && e.callee->name != "GetInstantiation");
    }
    const auto error = query->execute(plan, state, 0, options, &trace);
    CHECK(error.execution.status == 6 && error.parameter == u"nullableType" && !error.message.empty());
    CHECK(error.execution.method && error.execution.method->type == "System.ArgumentNullException" &&
          error.execution.method->name == "Throw" && error.execution.il_offset == 6);
    CHECK(!trace.empty() && "unwind"sv == trace.back().kind && trace.back().caller == &root);
    options.budget = 1;
    const auto limited = query->execute(plan, state, wide, options).execution;
    CHECK(limited.status == 7 && limited.method == &root && limited.il_offset == 1);
    options = {};
    options.max_depth = 1;
    const auto shallow = query->execute(plan, state, wide, options).execution;
    CHECK(shallow.status == 7 && shallow.method == &root && shallow.il_offset == 6 && shallow.steps == 3);

    const auto local = index.compile(source, method(source, "InstanceCases", "QueryFlags"), {&source, &core, &facade});
    uint32_t instance = 0;
    for (const auto& ins : local.methods.at(local.entry).code) {
        if (ins.op == 0xd0 && typed::closed_identity(ins.target)) instance = ins.target;
    }
    CHECK(instance && !typed::closed_rank(instance));
    const typed::Module module(core);
    Query definition(module, method(core, "System.Type", "GetGenericTypeDefinition").token, Query::Entry::Definition);
    Query::Runtime cache;
    const auto original = definition.execute(local, cache, instance, {});
    CHECK(!original.execution.status && original.value == typed::closed_definition(instance));
    const auto repeated = definition.execute(local, cache, original.value, {});
    CHECK(!repeated.execution.status && repeated.value == original.value);
    const auto non_nullable = query->execute(local, cache, instance, {});
    CHECK(!non_nullable.execution.status && !non_nullable.value);
    std::cout << "Checked original Nullable.GetUnderlyingType IL, cache cold=" << cold << " warm=" << warm
              << ", local generic definition, short circuits, ArgumentNullException, step and depth limits\n";
}

void check_parameter_graph(md::Image source, md::Image& core, const md::Image& facade) {
    using Query = typed::LinkedTypeQuery;
    using namespace std::string_view_literals;
    typed::ModuleIndex index;
    auto plan = index.compile(source, method(source, "InstanceCases", "OpenLocal"), {&source, &core, &facade});
    const Query* list = nullptr;
    const Query* position = nullptr;
    const Query* declaring = nullptr;
    const Query* variable = nullptr;
    uint32_t owner = 0;
    for (const auto& ins : plan.methods.at(plan.entry).code) {
        if (ins.op == 0xd0 && (ins.operand >> 24) == 2) owner = ins.operand;
        if (ins.op != 0x6f) continue;
        const auto* graph = plan.dependencies->type_query(source, ins.operand);
        if (!graph) continue;
        if (graph->entry() == Query::Entry::Arguments) list = graph;
        if (graph->entry() == Query::Entry::Position) position = graph;
        if (graph->entry() == Query::Entry::MemberDeclaring) declaring = graph;
        if (graph->entry() == Query::Entry::Parameter) variable = graph;
    }
    CHECK(owner && list && position && declaring && variable);
    CHECK(&position->target() == &method(core, "System.RuntimeType", "get_GenericParameterPosition"));
    CHECK(&declaring->target() == &method(core, "System.RuntimeType", "get_DeclaringType"));
    Query::Runtime runtime;
    const typed::Module module(source);
    const auto& code = plan.methods.at(plan.entry);
    auto& open = plan.types.at(owner);
    const auto saved = open;
    open.token = typed::nullable_definition_id;
    try {
        typed::verify(module, plan, code);
        throw std::runtime_error("forged open TypeDef accepted");
    } catch (const novaclr::ir::Error& error) {
        CHECK(error.status == 3 && error.token == code.method->token && !error.il_offset);
    }
    open = saved;
    typed::verify(module, plan, code);
    const auto& tables = module.tables;
    size_t second = 0;
    uint32_t third = 0;
    for (uint32_t row = 1; row <= tables.count(42); ++row) {
        if (tables.get(42, row, 2) != ((owner & 0xffffffu) << 1)) continue;
        if (tables.get(42, row, 0) == 1) second = tables.offset(42, row, 0);
        if (tables.get(42, row, 0) == 2) third = 0x2a000000u | row;
    }
    CHECK(second && source.bytes.at(second) == 1);
    source.bytes[second] = 0;
    const auto duplicate = list->execute(plan, runtime, owner, {});
    CHECK(duplicate.execution.status == 3 && duplicate.arguments.empty());
    CHECK(runtime.parameter_lists.empty() && runtime.parameters.empty());
    source.bytes[second] = 1;
    const auto args = list->execute(plan, runtime, owner, {});
    CHECK(!args.execution.status && args.arguments.size() == 3 && runtime.parameters.size() == 3);
    const auto parameter = args.arguments[2];
    Query::Trace trace;
    const auto count = [&](std::string_view kind, std::string_view name) {
        unsigned matches = 0;
        for (const auto& edge : trace)
            if (kind == edge.kind && edge.callee->name == name) ++matches;
        return matches;
    };
    const typed::Module system(core);
    const Query token(system, method(core, "System.Reflection.MemberInfo", "get_MetadataToken").token,
                      Query::Entry::MetadataToken);
    const auto row = token.execute(plan, runtime, parameter, {}, &trace);
    CHECK(third && !row.execution.status && row.value == third && count("service", "GetToken") == 1);
    CHECK(token.execute(plan, runtime, owner, {}).value == owner);
    const auto found = position->execute(plan, runtime, parameter, {}, &trace);
    CHECK(!found.execution.status && found.value == 2 && count("enter", "get_IsGenericParameter") == 1);
    CHECK(count("service", "IsGenericVariable") == 2 && count("service", "GetGenericVariableIndex") == 1);
    const auto ordinary = position->execute(plan, runtime, owner, {}, &trace);
    CHECK(ordinary.execution.status == 6 && "System.InvalidOperationException"sv == ordinary.execution.reason);
    CHECK(count("enter", "get_Arg_NotGenericParameter") == 1 && !count("service", "GetGenericVariableIndex"));
    const auto cached = [&](bool cold) {
        const auto value = declaring->execute(plan, runtime, parameter, {}, &trace);
        CHECK(!value.execution.status && value.value == owner && count("enter", "GetEnclosingType") == 1);
        CHECK(count("enter", "GetDeclaringType") == unsigned(cold));
        CHECK(count("service", "GetDeclaringTypeHandleForGenericVariable") == unsigned(cold));
        CHECK(!count("service", "GetDeclaringTypeHandle"));
        return value.execution.steps;
    };
    const auto cold = cached(true);
    const auto warm = cached(false);
    CHECK(cold > warm);
    const auto top = declaring->execute(plan, runtime, owner, {}, &trace);
    CHECK(!top.execution.status && !top.value && count("service", "GetDeclaringTypeHandle") == 1);
    for (const auto invalid : {third, parameter | 0x00ffffffu}) {
        const auto forged = variable->execute(plan, runtime, invalid, {});
        CHECK(forged.execution.status == 5 && !forged.value);
    }
    novaclr::interp::Options options;
    options.budget = 1;
    const auto limited = declaring->execute(plan, runtime, parameter, options);
    CHECK(limited.execution.status == 7 && limited.execution.steps == 1 && !limited.value);
    options = {};
    options.max_depth = 1;
    CHECK(position->execute(plan, runtime, parameter, options).execution.status == 7);
    CHECK(cached(false) == warm);
    CHECK(variable->execute(plan, runtime, parameter, {}).value == 1);

    // In the physical RuntimeType getter the parameter branch bypasses the throw.
    // Reversing that branch must turn the same genuine variable into an exception.
    const auto branch = position->target().il_offset + 6;
    CHECK(core.bytes.at(branch) == 0x2d);
    const auto declaration = method(core, "System.Type", "get_GenericParameterPosition").token;
    core.bytes[branch] = 0x2c;
    const Query modified(system, declaration, Query::Entry::Position);
    core.bytes[branch] = 0x2d;
    const auto changed = modified.execute(plan, runtime, parameter, {});
    CHECK(changed.execution.status == 6 && "System.InvalidOperationException"sv == changed.execution.reason);
    CHECK(position->execute(plan, runtime, parameter, {}).value == 2);
    std::cout << "Checked parameter IL and reversed branch, tokens, duplicate row, forged owner/handle, cache cold="
              << cold << " warm=" << warm << ", depth, budget and recovery\n";
}

void check_argument_graph(const md::Image& source, const md::Image& core, const md::Image& facade) {
    using Query = typed::LinkedTypeQuery;
    using namespace std::string_view_literals;
    typed::ModuleIndex index;
    auto plan = index.compile(source, method(source, "InstanceCases", "ArrayArguments"), {&source, &core, &facade});
    const Query* get = nullptr;
    const Query* property = nullptr;
    uint32_t array = 0;
    for (const auto& ins : plan.methods.at(plan.entry).code) {
        if (ins.op == 0xd0 && typed::closed_rank(ins.target) == 2) array = ins.target;
        if (ins.op != 0x6f) continue;
        const auto* linked = plan.dependencies->type_query(source, ins.operand);
        if (linked && linked->entry() == Query::Entry::Arguments) get = linked;
        if (linked && linked->entry() == Query::Entry::ArgumentProperty) property = linked;
    }
    CHECK(array && get && property && get->array() && property->array());
    CHECK(&get->target() == &method(core, "System.RuntimeType", "GetGenericArguments"));
    CHECK(&property->target() == &method(core, "System.Type", "get_GenericTypeArguments"));
    Query::Trace trace;
    Query::Runtime runtime;
    const auto element = typed::closed_element(array);
    const auto lookup = [&](bool cold) {
        const auto r = get->execute(plan, runtime, array, {}, &trace);
        CHECK(!r.execution.status && r.arguments.size() == 1);
        CHECK(r.arguments[0] == static_cast<uint32_t>(typed::Kind::I64));
        unsigned root = 0, probe = 0, slow = 0, reads = 0, arguments = 0;
        int depth = 0;
        for (const auto& edge : trace) {
            CHECK(edge.callee && edge.site && edge.caller);
            const auto& name = edge.callee->name;
            if ("service"sv == edge.kind) {
                if (name == "GetElementTypeHandle") ++probe;
                if (name == "GetRuntimeTypeFromHandleSlow") ++slow;
                if (name == "GetInstantiation") ++arguments;
            } else if ("enter"sv == edge.kind) {
                ++depth;
                if (name == "GetRootElementType") ++root;
                if (name == "get_ExposedClassObject") ++reads;
            } else {
                CHECK("return"sv == edge.kind && depth > 0);
                --depth;
            }
        }
        CHECK(!depth && root == 1 && probe == 1 && reads == 1 && arguments == 1 && slow == unsigned(cold));
        return r.execution.steps;
    };
    const auto cold = lookup(true);
    const auto warm = lookup(false);
    CHECK(cold > warm);
    for (const auto id : {array, typed::nullable_definition_id}) {
        const auto r = property->execute(plan, runtime, id, {}, &trace);
        CHECK(!r.execution.status && r.arguments.empty());
        for (const auto& e : trace) CHECK(e.callee->name != "GetGenericArguments");
    }
    const auto ordinary = property->execute(plan, runtime, element, {}, &trace);
    CHECK(!ordinary.execution.status && ordinary.arguments.size() == 1);
    unsigned dispatches = 0;
    for (const auto& e : trace)
        if ("enter"sv == e.kind && e.callee == &get->target() && e.caller == &property->target()) ++dispatches;
    CHECK(dispatches == 1);
    const auto open = get->execute(plan, runtime, typed::nullable_definition_id, {});
    CHECK(!open.execution.status && open.arguments.size() == 1);
    CHECK(open.arguments.front() && open.arguments.front() != typed::nullable_definition_id);
    CHECK(get->execute(plan, runtime, typed::nullable_definition_id, {}).arguments == open.arguments);
    auto& key = plan.closed_owners.at(plan.types.at(element).token).identity;
    const auto original = key.at(1);
    key[1] = static_cast<uint64_t>(typed::Kind::I32) << 32;
    const auto changed = get->execute(plan, runtime, element, {});
    CHECK(changed.execution.status == 5 && changed.arguments.empty());
    key[1] = original;
    CHECK(lookup(false) == warm);
    novaclr::interp::Options options;
    options.budget = 1;
    const auto limited = get->execute(plan, runtime, array, options);
    CHECK(limited.execution.status == 7 && limited.execution.steps == 1 && limited.arguments.empty());
    options = {};
    options.max_depth = 1;
    const auto shallow = get->execute(plan, runtime, array, options);
    CHECK(shallow.execution.status == 7 && shallow.execution.method == &get->target() &&
          shallow.execution.il_offset == 1 && shallow.arguments.empty());
    std::cout << "Checked Type[] graph, cold=" << cold << " warm=" << warm
              << ", property dispatch, empty, forged identity, open parameter, budget, depth and recovery\n";
}

void check_argument_integrity(md::Image& core) {
    using Query = typed::LinkedTypeQuery;
    const auto& getter = method(core, "System.Type", "get_GenericTypeArguments");
    const auto& arguments = method(core, "System.Type", "GetGenericArguments");
    const auto& get_element = method(core, "System.RuntimeTypeHandle", "GetElementTypeHandle");
    const typed::Module module(core);
    const auto reject = [&](size_t offset, uint8_t value, std::string_view reason) {
        const auto original = core.bytes.at(offset);
        CHECK(original != value);
        core.bytes[offset] = value;
        bool rejected = false;
        try {
            Query graph(module, arguments.token, Query::Entry::Arguments);
        } catch (const md::ParseError& error) {
            rejected = error.status == 5 && std::string_view(error.reason).find(reason) != std::string_view::npos;
        }
        core.bytes[offset] = original;
        CHECK(rejected);
    };
    const auto& t = module.tables;
    size_t offset = 0;
    for (uint32_t row = 1; row <= t.count(16); ++row) {
        const auto field = t.get(16, row, 1);
        if (t.string(t.get(4, field, 1)) != "AuxiliaryData") continue;
        const auto owner = module.owners.at(0x04000000u | field);
        if (t.string(t.get(2, owner & 0xffffffu, 1)) == "MethodTable") offset = t.offset(16, row, 0);
    }
    CHECK(offset && core.bytes.at(offset) == 32);
    reject(offset, 16, "MethodTable field offset");
    CHECK(core.bytes.at(get_element.signature_offset + 2) == 0x18);
    reject(get_element.signature_offset + 2, 8, "generic query signature");

    // The property branches to Type.EmptyTypes for non-constructed receivers.
    // Inverting brfalse.s changes a positive result without changing metadata.
    const auto branch = getter.il_offset + 6;
    CHECK(core.bytes.at(branch) == 0x2c);
    typed::Plan plan;
    plan.types[0x1b000001] = {typed::Kind::NullableNumeric, 10};
    Query::Runtime runtime;
    Query normal(module, getter.token, Query::Entry::ArgumentProperty);
    const auto before = normal.execute(plan, runtime, 0x1b000001, {});
    CHECK(!before.execution.status && before.arguments.size() == 1);
    core.bytes[branch] = 0x2d;
    Query changed(module, getter.token, Query::Entry::ArgumentProperty);
    const auto after = changed.execute(plan, runtime, 0x1b000001, {});
    core.bytes[branch] = 0x2c;
    CHECK(!after.execution.status && after.arguments.empty());
    std::cout << "Checked generic argument signature, MethodTable auxiliary offset and changed property IL\n";
}

void check_query_integrity(md::Image& core) {
    using Query = typed::LinkedTypeQuery;
    const auto& root = method(core, "System.Nullable", "GetUnderlyingType");
    const auto& entry = method(core, "System.Type", "IsInstanceOfType");
    const auto& qcall = method(core, "System.RuntimeTypeHandle", "GetInstantiation");
    size_t map = 0, parameter = 0;
    {
        typed::Module module(core);
        uint32_t owner = 0;
        for (uint32_t row = 1; row <= module.tables.count(2); ++row) {
            if (module.tables.string(module.tables.get(2, row, 1)) == "Nullable`1" &&
                module.tables.string(module.tables.get(2, row, 2)) == "System") owner = row;
        }
        CHECK(owner);
        for (uint32_t row = 1; row <= module.tables.count(42); ++row) {
            if (module.tables.get(42, row, 2) == (owner << 1)) parameter = module.tables.offset(42, row, 1);
        }
        for (uint32_t row = 1; row <= module.tables.count(28); ++row) {
            const auto member = module.tables.get(28, row, 1);
            if (member == (((qcall.token & 0xffffffu) << 1) | 1u)) map = module.tables.offset(28, row, 0);
        }
    }
    CHECK(map && core.bytes.at(map) == 1);
    // Keep the parsed module intact to exercise the VM's independent PE guard.
    const typed::Module processed(core);
    const auto reject = [&](size_t offset, uint8_t value, std::string_view expected) {
        const auto old = core.bytes.at(offset);
        CHECK(old != value);
        core.bytes[offset] = value;
        for (int i = 0; i < (expected == "x64" ? 2 : 1); ++i) {
            bool failed = false;
            try {
                if (!i) {
                    Query graph(processed, root.token, Query::Entry::Underlying);
                } else {
                    typed::LinkedTypeTest graph(processed, entry.token);
                }
            } catch (const md::ParseError& error) {
                failed = error.status == 5 && std::string_view(error.reason).find(expected) != std::string_view::npos;
                if (!failed) std::cerr << "Unexpected query rejection " << error.status << ' ' << error.reason << '\n';
            }
            CHECK(failed);
        }
        core.bytes[offset] = old;
    };
    uint32_t pe = 0;
    for (unsigned i = 0; i < 4; ++i)
        pe |= static_cast<uint32_t>(core.bytes.at(0x3c + i)) << (i * 8);
    reject(pe + 25, 1, "x64");  // PE32
    CHECK(core.bytes.at(pe + 5) == 0x86);
    core.bytes[pe + 5] = 0x01;
    reject(pe + 4, 0x4c, "x64");  // IMAGE_FILE_MACHINE_I386
    core.bytes[pe + 5] = 0x86;
    reject(map, 0, "QCall");
    CHECK(parameter && core.bytes.at(parameter) == 0x18);
    reject(parameter, 0, "Nullable generic parameter");
    const auto& init = method(core, "System.RuntimeType", "InitializeCache");
    CHECK(core.bytes.at(init.il_offset + 0x0d) == 0x12);
    reject(init.il_offset + 0x0d, 0x11, "unassigned query local");
    const auto branch = root.il_offset + 0x11;
    CHECK(core.bytes.at(branch) == 0x2c);
    core.bytes[branch] = 0x2d;  // brfalse.s -> brtrue.s bypasses the non-null path
    typed::Module modified(core);
    Query graph(modified, root.token, Query::Entry::Underlying);
    Query::Runtime state;
    typed::Plan plan;
    plan.types[0x1b000001] = {typed::Kind::NullableNumeric, 10};
    const auto changed = graph.execute(plan, state, 0x1b000001, {});
    CHECK(!changed.execution.status && !changed.value && state.types.empty());
    core.bytes[branch] = 0x2c;
    std::cout << "Checked PE32, x86, QCall import, generic constraint, unassigned local and changed Nullable.GetUnderlyingType IL\n";
}

void check_graph(md::Image core) {
    check_argument_integrity(core);
    check_query_integrity(core);
    using Test = typed::LinkedTypeTest;
    using namespace std::string_view_literals;
    const auto slot = method(core, "System.Type", "IsInstanceOfType").token;
    const auto& entry = method(core, "System.RuntimeType", "IsInstanceOfType");
    const auto& qcall = method(core, "System.Runtime.CompilerServices.CastHelpers",
                              "<IsInstanceOf_NoCacheLookup>g____PInvoke|4_0");
    constexpr auto matrix = typed::matrix_id(8, 2);
    constexpr auto reduced = typed::matrix_id(9, 2);
    constexpr auto cube = typed::matrix_id(8, 3);
    typed::Plan plan;
    novaclr::interp::Options options;
    size_t map = 0;
    {
        typed::Module module(core);
        Test graph(module, slot);
        CHECK(&graph.target() == &entry && &graph.image() == &core && graph.bytes() > entry.il_size);
        Test::Cache cache;
        Test::Trace trace;
        const auto query = [&](uint32_t to, uint32_t from, int expected, bool lookup, bool miss) {
            const auto output = graph.execute(plan, cache, to, from, options, &trace);
            CHECK(output.status == 0 && output.value == expected && output.steps > 1);
            unsigned reads = 0, calls = 0, keeps = 0, probes = 0, wrappers = 0, ctors = 0;
            int depth = 0;
            for (const auto& e : trace) {
                CHECK(e.caller && e.site && e.callee);
                if ("service"sv == e.kind) {
                    if (e.callee == &qcall) ++calls;
                    else if (e.callee->name == "GetMethodTable") ++probes;
                    else CHECK(e.callee->type == "System.Runtime.CompilerServices.Unsafe");
                } else if ("enter"sv == e.kind) {
                    ++depth;
                    if (e.callee->name == "KeepAlive") ++keeps;
                    if (e.callee->name == "TryGet") ++reads;
                    if (e.callee->name == "IsInstanceOf_NoCacheLookup") ++wrappers;
                    if (e.callee->name == ".ctor") ++ctors;
                } else {
                    CHECK("return"sv == e.kind && depth > 0);
                    --depth;
                }
            }
            CHECK(!depth && keeps == 1 && probes == unsigned(from != 0) && reads == unsigned(lookup));
            CHECK(calls == unsigned(miss) && wrappers == calls && ctors == calls);
            return output.steps;
        };
        const auto null_steps = query(matrix, 0, 0, false, false);
        const auto exact_steps = query(matrix, matrix, 1, false, false);
        const auto miss_steps = query(reduced, matrix, 1, true, true);
        const auto hit_steps = query(reduced, matrix, 1, true, false);
        query(cube, matrix, 0, true, true);
        query(cube, matrix, 0, true, false);
        query(cube, cube, 1, false, false);
        // More distinct keys than buckets exercise collision probing and eviction.
        for (uint32_t rank = 4; rank <= 32; ++rank)
            query(typed::matrix_id(8, rank), matrix, 0, true, true);
        query(typed::matrix_id(8, 32), matrix, 0, true, false);
        Test::Cache empty;
        options.budget = 1;
        const auto exhausted = graph.execute(plan, empty, reduced, matrix, options);
        CHECK(exhausted.status == 7 && exhausted.steps == 1 && exhausted.il_offset == 1 &&
              exhausted.method == &entry && exhausted.image == &core);
        options.budget = 10'000;
        options.max_depth = 1;
        const auto limited = graph.execute(plan, empty, reduced, matrix, options);
        CHECK(limited.status == 7 && limited.method == &entry && limited.il_offset == 1 && limited.steps == 2);
        options.max_depth = 64;
        std::cout << "RuntimeType linked IL bytes=" << graph.bytes() << " steps null=" << null_steps
                  << " exact=" << exact_steps << " miss=" << miss_steps << " hit=" << hit_steps << '\n';
        for (uint32_t row = 1; row <= module.tables.count(28); ++row) {
            const auto member = module.tables.get(28, row, 1);
            if (member == (((qcall.token & 0xffffffu) << 1) | 1u)) map = module.tables.offset(28, row, 0);
        }
    }
    CHECK(map && core.bytes.at(map) == 1);
    // Each substitution affects only this in-memory test copy.
    const auto reject = [&](size_t offset, uint8_t byte) {
        const auto original = core.bytes.at(offset);
        CHECK(original != byte);
        core.bytes[offset] = byte;
        bool rejected = false;
        try {
            typed::Module modified(core);
            Test graph(modified, slot);
        } catch (const md::ParseError& error) {
            rejected = error.status == 3 || error.status == 5;
        } catch (const novaclr::ir::Error& error) {
            rejected = error.status == 3 || error.status == 5;
        }
        core.bytes[offset] = original;
        CHECK(rejected);
    };
    reject(map, 0);  // invalid QCall mapping flags
    reject(qcall.signature_offset + 2, 2);
    reject(entry.il_offset + 0x17, 0x14);  // ldnull where ceq expects an integer
    CHECK(core.bytes.at(entry.il_offset + 0x17) == 0x16);
    core.bytes[entry.il_offset + 0x17] = 0x17;  // ldc.i4.0 -> ldc.i4.1 in the comparison
    typed::Module changed(core);
    Test graph(changed, slot);
    Test::Cache cache;
    const auto inverted = graph.execute(plan, cache, matrix, matrix, options);
    CHECK(!inverted.status && inverted.value == 0);
    std::cout << "Checked exact/null, positive/negative cache hits, collision chain, depth, budget, "
                 "import, signature, stack and changed IL\n";
}

uint64_t load(uint64_t context, const char* dll) {
    uint64_t assembly = 0;
    std::ifstream input(dll, std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
    CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
    CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0);
    return assembly;
}

void missing_dependency(const char* dll, const char* dependency, const char* reason, bool core_loaded = false) {
    uint64_t context = 0, target = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    if (dependency) load(context, dependency);
    const auto root = load(context, dll);
    CHECK(novaclr_resolve(context, root, "InstanceCases", "Instance", "i32(i32)", &target) == 0);
    constexpr int32_t sentinel = 0x46211531;
    int32_t arg = 1, output = sentinel;
    const auto status = novaclr_invoke_i32(context, target, &arg, 1, &output);
    const auto detail = diagnostic();
    for (const auto* name : {"DirectArguments", "NarrowArguments"}) {
        CHECK(novaclr_resolve(context, root, "InstanceCases", name, "i32(i32)", &target) == 0);
        CHECK(novaclr_invoke_i32(context, target, &arg, 1, &output) == 5 && output == sentinel);
        const auto info = diagnostic();
        CHECK(info.find(name) != std::string::npos && info.find(reason) != std::string::npos);
    }
    uint64_t wide = 0, existing = 0;
    CHECK(novaclr_resolve(context, root, "UnderlyingCases", "Wide", "i32(i32)", &wide) == 0);
    CHECK(novaclr_resolve(context, root, "UnderlyingCases", "Existing", "i32(i32)", &existing) == 0);
    int32_t result = sentinel;
    CHECK(novaclr_invoke_i32(context, wide, &arg, 1, &result) == 5 && result == sentinel);
    const auto failure = diagnostic();
    CHECK(failure.find("IL_000A") != std::string::npos);
    CHECK(failure.find(core_loaded ? "missing identity" : "unsupported nullable underlying type") !=
          std::string::npos);
    const auto next = novaclr_invoke_i32(context, existing, &arg, 1, &result);
    if (core_loaded) {
        CHECK(next == 5 && result == sentinel && diagnostic().find("missing identity") != std::string::npos);
    } else {
        CHECK(!next && result == arg);
    }
    CHECK(novaclr_destroy(context) == 0);
    CHECK(status == 5 && output == sentinel && detail.find("InstanceCases.Instance") != std::string::npos);
    CHECK(detail.find("IL_0015") != std::string::npos && detail.find(reason) != std::string::npos);
}

void missing_generic_argument(const char* dll, const char* core, const char* facade,
                              const char* present, const char* absent) {
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    load(context, core);
    load(context, facade);
    load(context, present);
    const auto root = load(context, dll);
    constexpr int32_t sentinel = 0x46211531;
    int32_t arg = 37, result = sentinel;
    const auto invoke = [&](const char* name) {
        uint64_t target = 0;
        CHECK(novaclr_resolve(context, root, "InstanceCases", name, "i32(i32)", &target) == 0);
        return novaclr_invoke_i32(context, target, &arg, 1, &result);
    };
    for (const auto* name : {"CrossArguments", "CrossArgumentArrays", "CrossArgumentCopies", "FrameworkOrder",
                             "CrossTokenOwners"}) {
        result = sentinel;
        const auto status = invoke(name);
        const auto detail = diagnostic();
        std::cout << "Missing registered argument " << name << " status=" << status << ' ' << detail << '\n';
        CHECK(status == 5 && result == sentinel && detail.find(name) != std::string::npos);
        if (std::string_view(name) == "FrameworkOrder") {
            CHECK(detail.find("IL_0054") != std::string::npos &&
                  detail.find("missing registered generic argument") != std::string::npos);
        } else CHECK(detail.find("IL_0000") != std::string::npos);
    }
    CHECK(invoke("DirectArguments") == 0 && result == (arg ^ 101));
    load(context, absent);
    CHECK(invoke("CrossArguments") == 0 && result == (arg ^ 173));
    CHECK(invoke("CrossArgumentArrays") == 0 && result == (arg ^ 179));
    CHECK(invoke("FrameworkOrder") == 0 && result == (arg ^ 193));
    CHECK(invoke("CrossTokenOwners") == 0 && result == (arg ^ 263));
    CHECK(novaclr_destroy(context) == 0);
    std::cout << "Checked missing peer, same-name isolation and recovery after registering that peer\n";
}

void run(uint64_t context, const char* dll, const char* reference) {
    const auto assembly = load(context, dll);
    uint64_t wide = 0, existing = 0;
    CHECK(novaclr_resolve(context, assembly, "UnderlyingCases", "Wide", "i32(i32)", &wide) == 0);
    CHECK(novaclr_resolve(context, assembly, "UnderlyingCases", "Existing", "i32(i32)", &existing) == 0);
    int32_t arg = 37, result = 0x46211531;
    uint64_t open = 0;
    CHECK(novaclr_resolve(context, assembly, "UnderlyingCases", "OpenArguments", "i32(i32)", &open) == 0);
    const auto open_status = novaclr_invoke_i32(context, open, &arg, 1, &result);
    if (open_status) std::cerr << "OpenArguments " << open_status << ' ' << diagnostic() << '\n';
    CHECK(!open_status && result == arg + 1);
    const auto wide_status = novaclr_invoke_i32(context, wide, &arg, 1, &result);
    if (wide_status) std::cerr << "Wide " << wide_status << ' ' << diagnostic() << '\n';
    CHECK(!wide_status && result == arg);
    CHECK(novaclr_invoke_i32(context, existing, &arg, 1, &result) == 0 && result == arg);
    std::cout << "Checked original Nullable.GetUnderlyingType for Int64 and Int32\n";
    std::set<std::string> pending{"Instance", "Shapes", "Local", "Cross", "Boxes", "Nullable", "Covariant", "Repeated",
                                  "NullableScalars", "NullableNarrow", "NullReceiver", "Generic", "Underlying",
                                  "UnderlyingNarrow", "UnderlyingOther", "UnderlyingNull", "QueryFlags",
                                  "Definition", "InvalidDefinition", "RepeatedUnderlying", "DirectArguments",
                                  "OrderedArguments", "NarrowArguments", "LocalArguments", "VectorArguments",
                                  "NestedArguments", "EmptyArguments", "ArrayArguments", "CopyArguments",
                                  "ArgumentBounds", "ArgumentNullReceiver", "ScopedArguments",
                                  "CrossArguments", "CrossArgumentArrays", "CrossArgumentCopies",
                                  "FrameworkArguments", "FrameworkOrder", "OpenNullable", "OpenLocal",
                                  "OpenFramework", "ParameterIdentity", "OpenCopies", "ParameterPositionError",
                                  "ParameterScope", "ParameterFlags", "ParameterEnclosing", "ParameterRepeat",
                                  "ParameterTokens", "CrossTokenOwners"};
    std::ifstream rows(reference);
    std::string name;
    unsigned failed = 0;
    while (rows >> name) {
        CHECK(pending.erase(name) == 1);
        std::array<int32_t, 7> inputs{}, expected{}, values{};
        for (size_t i = 0; i < inputs.size(); ++i) CHECK(rows >> inputs[i] >> expected[i]);
        uint64_t method = 0;
        CHECK(novaclr_resolve(context, assembly, "InstanceCases", name.c_str(), "i32(i32)", &method) == 0);
        constexpr int32_t sentinel = 0x46211531;
        bool ok = true;
        for (size_t i = 0; i < inputs.size(); ++i) {
            int32_t output = sentinel;
            const auto status = novaclr_invoke_i32(context, method, &inputs[i], 1, &output);
            if (status || output != expected[i]) {
                std::cerr << name << " input=" << inputs[i] << " status=" << status
                          << " actual=" << output << " expected=" << expected[i];
                if (status) std::cerr << ' ' << diagnostic();
                std::cerr << '\n';
                CHECK(!status || output == sentinel);
                ok = false;
                break;
            }
        }
        if (!ok) {
            ++failed;
            continue;
        }
        values.fill(sentinel);
        CHECK(novaclr_invoke_i32_batch(context, method, inputs.data(), 1,
                                       static_cast<uint32_t>(inputs.size()), values.data()) == 0);
        CHECK(values == expected);
        std::cout << name << " OK\n";
    }
    CHECK(rows.eof() && pending.empty() && !failed);
    std::cout << "49 methods, 343 scalar and 49 batch calls OK\n";
}

}  // namespace

int main(int argc, char** argv) {
    uint64_t context = 0;
    try {
        CHECK(argc == 7 && novaclr_abi_version() == NOVACLR_ABI_V1);
        missing_dependency(argv[1], nullptr, "unbound external method");
        missing_dependency(argv[1], argv[6], "unbound external method");
        missing_dependency(argv[1], argv[5], "missing identity", true);
        missing_generic_argument(argv[1], argv[5], argv[6], argv[3], argv[4]);
        std::cout << "Checked missing CoreLib, facade and both with unchanged output\n";
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
        load(context, argv[5]);
        load(context, argv[6]);
        load(context, argv[3]);
        load(context, argv[4]);
        run(context, argv[1], argv[2]);
        auto core = image(argv[5]);
        check_registry(image(argv[1]), image(argv[3]), image(argv[4]), core, image(argv[6]));
        check_queries(image(argv[1]), core, image(argv[6]));
        check_argument_graph(image(argv[1]), core, image(argv[6]));
        check_parameter_graph(image(argv[1]), core, image(argv[6]));
        check_graph(std::move(core));
        CHECK(novaclr_destroy(context) == 0);
        return 0;
    } catch (const md::ParseError& error) {
        std::cerr << error.status << " at byte " << error.offset << ' ' << error.reason << '\n';
    } catch (const novaclr::ir::Error& error) {
        std::cerr << error.status << " at IL " << error.il_offset << ' ' << error.reason << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    if (context) novaclr_destroy(context);
    return 1;
}
