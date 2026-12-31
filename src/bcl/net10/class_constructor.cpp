#include "class_constructor.h"

#include "type_query_internal.h"

#include <algorithm>
#include <iterator>
#include <string_view>

namespace novaclr::bcl::net10 {
namespace {

using query_detail::compact_sites;
using query_detail::has_projection;
using query_detail::operand;
using query_detail::single_block;
using query_detail::site_at;
using query_detail::Id;
using ir::Op;
using ir::Kind;
using ir::ManagedOp;
using ir::ValueType;
using types::InstantiationTable;
using types::MethodId;
using types::TypeId;

constexpr auto compiler = "System.Runtime.CompilerServices";

void require(bool condition, Id offset) {
    if (!condition) {
        throw Failure{Error::Unsupported, "Class initializer lacks a closed type-handle proof",
                      unknown_offset, offset};
    }
}

bool nominal(const InstantiationTable& table, TypeId id, std::string_view ns, std::string_view name) {
    const auto& type = table.type(id);
    const auto def = type.definition;
    if (!def.token || def.image != table.scope().core_library() || !type.arguments.empty()) return false;
    const auto& tables = table.scope().image(def.image).tables();
    return tables.string(tables.column(def.token, 1)) == name &&
           tables.string(tables.column(def.token, 2)) == ns &&
           (tables.column(def.token, 0) & 7) <= 1;
}

bool named(const InstantiationTable& table, MethodId method, std::string_view name) {
    const auto& target = table.method(method);
    const auto def = target.definition;
    return def.image == table.scope().core_library() && target.arguments.empty() &&
           table.scope().image(def.image).method(def.token).name == name;
}

bool matches_overload(const InstantiationTable& table, MethodId method, bool qcall) {
    if (!named(table, method, "RunClassConstructor")) return false;
    const auto& target = table.method(method);
    if (target.parameters.size() != 1 || table.type(target.result).element != 1 ||
        !nominal(table, target.owner, compiler, "RuntimeHelpers")) return false;
    const auto& image = table.scope().image(target.definition.image);
    const auto info = image.method(target.definition.token);
    if (!qcall) {
        return info.rva && info.flags == 0x96 && !info.impl_flags &&
               nominal(table, target.parameters[0], "System", "RuntimeTypeHandle");
    }
    if (info.rva || info.flags != 0x2091 || info.impl_flags != 0x80 ||
        !nominal(table, target.parameters[0], compiler, "QCallTypeHandle")) return false;
    const auto& tables = image.tables();
    const Id forwarded = ((info.token & 0xffffff) << 1) | 1;
    for (Id i = 1; i <= tables.rows(28); ++i) {
        const Id map = 0x1c000000 | i;
        if (tables.column(map, 1) != forwarded) continue;
        const Id module = 0x1a000000 | tables.column(map, 3);
        return tables.string(tables.column(map, 2)) == "ReflectionInvocation_RunClassConstructor" &&
               tables.string(tables.column(module, 0)) == "QCall";
    }
    return false;
}

// Handle materialization is unnecessary along this one def-use chain.
// The virtual TypeHandle getter is invoked on the RuntimeType produced by
// ldtoken. A nonvirtual call would enter System.Type's throwing base getter.
TypeId prove_chain(InstantiationTable& table, MethodId caller, const ir::CheckedMethod& method, Id end) {
    const auto last = method.instructions[end].il_offset;
    require(end >= 3 && single_block(method, end - 3, 4), last);
    const auto token = site_at(method, end - 3);
    const auto from = site_at(method, end - 2);
    const auto get = site_at(method, end - 1);
    const auto call = site_at(method, end);
    require(token && from && get && call && token->op == ManagedOp::TypeToken &&
            from->op == ManagedOp::Call && get->op == ManagedOp::CallVirt &&
            call->op == ManagedOp::Call && !token->count && from->count == 1 &&
            get->count == 1 && call->count == 1, last);
    const auto slot = token->destination;
    require(slot >= method.argument_count + method.local_count && slot < method.slot_count &&
            from->source == slot && from->destination == slot && get->source == slot &&
            get->destination == slot && call->source == slot, last);
    for (auto site : {token, from, get, call}) {
        require(!site->binding.service && !site->binding.constrained_type, last);
    }
    const auto def = table.method(caller).definition;
    const auto il = table.scope().image(def.image).body(def.token).il;
    const auto first = token->il_offset;
    require(first < il.size && il.size - first >= 20 && from->il_offset == first + 5 &&
            get->il_offset == first + 10 && last == first + 15, last);
    const auto p = il.data + first;
    require(p[0] == 0xd0 && p[5] == 0x28 && p[10] == 0x6f && p[15] == 0x28, last);
    const auto id = table.bind_type_token(caller, operand(p));
    const auto source = table.bind_method(caller, operand(p + 5));
    const auto getter = table.bind_method(caller, operand(p + 10));
    require(token->binding.symbol == id && from->binding.symbol == source &&
            get->binding.symbol == getter && call->binding.symbol == table.bind_method(caller, operand(p + 15)) &&
            has_projection(table.scope(), table.method(source).definition, Service::TypeFromHandle) &&
            named(table, getter, "get_TypeHandle"), last);
    const auto& type = table.type(id);
    const ValueType handle{Kind::Value, table.core_type("RuntimeTypeHandle")};
    const ValueType reflection{Kind::Ref, table.core_type("Type")};
    const auto& property = table.method(getter);
    require(!type.open_definition && type.definition.token && type.element != 1 &&
            property.owner == reflection.type && (property.flags & 0x40) &&
            property.parameters.empty() && property.result == handle.type &&
            token->result == handle && from->result == reflection &&
            get->binding.owner == reflection && get->result == handle &&
            call->binding.owner.kind == Kind::Void && call->result.kind == Kind::Void &&
            call->binding.parameters.size() == 1 && call->binding.parameters.front() == handle, last);
    return id;
}

// The verified wrapper is retained as a method with its own frame, branch
// proof and original offsets. Only its private representations change. The
// QCallTypeHandle ctor normally obtains void* and a native handle. Here the
// sole consumer can use the same closed TypeId without exposing either.
void lower_wrapper(InstantiationTable& table, MethodId caller, ir::CheckedMethod& method) {
    constexpr Id offsets[]{0, 2, 7, 8, 27, 28, 30, 35, 40};
    const auto def = table.method(caller).definition;
    const auto body = table.scope().image(def.image).body(def.token);
    require(!body.has_eh && body.il.size == 41 && method.argument_count == 1 &&
            method.local_count == 1 && method.locals.size() == 1 && method.slot_count == 4 &&
            !method.returns_value && method.instructions.size() == std::size(offsets) &&
            method.sites.size() == 7 && method.proofs.size() == 1, 0);
    const auto& branch = method.proofs.front();
    require(branch.il_offset == 8 && branch.op == Op::Brtrue && branch.taken &&
            branch.left.kind == ir::FactKind::NonNull && branch.target_il == 27 &&
            method.instructions[3].op == Op::Br && method.instructions[8].op == Op::RetVoid, 8);
    for (Id i = 0; i < std::size(offsets); ++i) {
        require(method.instructions[i].il_offset == offsets[i], offsets[i]);
    }
    const auto get = site_at(method, 1);
    const auto ctor = site_at(method, 6);
    const auto leaf = site_at(method, 7);
    require(get && get->op == ManagedOp::Call && get->count == 1 &&
            fold_class_constructor(table, get->binding).kind == ir::FactKind::NonNull &&
            get->result == method.locals.front(), 2);
    require(ctor && ctor->op == ManagedOp::NewObject && ctor->count == 1 &&
            named(table, ctor->binding.symbol, ".ctor") &&
            nominal(table, ctor->result.type, compiler, "QCallTypeHandle") &&
            ctor->binding.parameters.size() == 1 &&
            ctor->binding.parameters[0] == ValueType{Kind::ByRef, get->result.type}, 30);
    require(leaf && leaf->op == ManagedOp::Call && leaf->count == 1 && leaf->source == 2 &&
            is_class_constructor_qcall_site(table, caller, leaf->binding.symbol, leaf->il_offset) &&
            leaf->binding.parameters.size() == 1 && leaf->binding.parameters[0] == ctor->result, 35);
    for (auto i : {0u, 2u, 4u, 5u}) {
        const auto site = site_at(method, i);
        const bool address = i == 0 || i == 5;
        require(site && site->op == (address ? ManagedOp::Address : ManagedOp::Copy) &&
                site->count == 1, offsets[i]);
        method.instructions[i] = {Op::Move, site->destination, site->source, 0, offsets[i]};
    }
    method.instructions[1] = {Op::Nop, 0, 0, 0, 2};
    method.instructions[6] = {Op::Nop, 0, 0, 0, 30};
    const ValueType scalar{Kind::I32, table.primitive(8)};
    method.locals.front() = scalar;
    auto& target = method.sites[method.instructions[7].y];
    target.binding.parameters[0] = scalar;
    target.binding.service = static_cast<Id>(Service::RunClassConstructor);
    target.input_facts.clear();
    target.roots.clear();
    compact_sites(method);
}

}  // namespace

bool is_class_constructor_wrapper(const InstantiationTable& table, MethodId method) {
    return matches_overload(table, method, false);
}

bool is_class_constructor_qcall_site(const InstantiationTable& table, MethodId caller,
                                     MethodId target, Id offset) {
    if (offset != 35 || !is_class_constructor_wrapper(table, caller) ||
        !matches_overload(table, target, true)) return false;
    const auto def = table.method(caller).definition;
    const auto il = table.scope().image(def.image).body(def.token).il;
    return il.size == 41 && il.data[offset] == 0x28 &&
           operand(il.data + offset) == table.method(target).definition.token;
}

ir::Fact fold_class_constructor(const InstantiationTable& table, const ir::ManagedBinding& binding) {
    if (binding.owner.kind == Kind::Value && binding.parameters.empty() &&
        binding.value.kind == Kind::Ref && named(table, binding.symbol, "GetRuntimeType") &&
        nominal(table, binding.owner.type, "System", "RuntimeTypeHandle") &&
        nominal(table, binding.value.type, "System", "RuntimeType")) {
        return {ir::FactKind::NonNull};
    }
    return {};
}

std::vector<TypeId> project_class_constructors(InstantiationTable& table, MethodId caller,
                                               ir::CheckedMethod& checked) {
    if (is_class_constructor_wrapper(table, caller)) {
        lower_wrapper(table, caller, checked);
        return {};
    }
    std::vector<TypeId> targets;
    for (Id i = 0; i < checked.instructions.size(); ++i) {
        const auto site = site_at(checked, i);
        if (!site || site->op != ManagedOp::Call || site->binding.service ||
            !is_class_constructor_wrapper(table, site->binding.symbol)) continue;
        const auto id = prove_chain(table, caller, checked, i);
        targets.push_back(id);
        auto* chain = &checked.instructions[i - 3];
        auto& call = checked.sites[chain[3].y];
        const auto slot = call.source;
        chain[0] = {Op::ConstI32, slot, id, 0, chain[0].il_offset};
        for (auto j : {1u, 2u}) chain[j] = {Op::Nop, 0, 0, 0, chain[j].il_offset};
        call.binding.parameters[0] = {Kind::I32, table.primitive(8)};
        call.input_facts.clear();
        auto& roots = call.roots;
        roots.erase(std::remove_if(roots.begin(), roots.end(),
                                   [slot](ir::Root root) { return root.slot == slot; }), roots.end());
    }
    if (!targets.empty()) compact_sites(checked);
    return targets;
}

}  // namespace novaclr::bcl::net10
