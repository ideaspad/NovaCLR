#include "array_type_query.h"

#include "type_query_internal.h"

namespace novaclr::bcl::net10 {
namespace {

using query_detail::Id;
using ir::Kind;
using ir::ManagedOp;
using ir::Op;
using ir::ValueType;

types::TypeId prove(types::InstantiationTable& table, types::MethodId caller,
                    const ir::CheckedMethod& method, Id index) {
    using query_detail::has_projection;
    using query_detail::operand;
    using query_detail::site_at;
    const auto length = method.instructions.size();
    if (index >= length || length - index < 4 || !query_detail::single_block(method, index, 4)) {
        return 0;
    }
    const auto* get = site_at(method, index);
    const auto* token = site_at(method, index + 1);
    const auto* from = site_at(method, index + 2);
    const auto* compare = site_at(method, index + 3);
    if (!get || get->op != ManagedOp::CallVirt || get->count != 1 ||
        !token || token->op != ManagedOp::TypeToken || token->count != 0 ||
        !from || from->op != ManagedOp::Call || from->count != 1 ||
        !compare || compare->op != ManagedOp::Call || compare->count != 2) {
        return 0;
    }
    for (const auto* use : {get, token, from, compare}) {
        if (use->binding.service || use->binding.constrained_type || use->binding.constructor) {
            return 0;
        }
    }
    const auto slot = get->source;
    if (slot < method.argument_count + method.local_count || slot >= method.slot_count ||
        method.slot_count - slot < 2 || get->destination != slot || token->destination != slot + 1 ||
        from->source != slot + 1 || from->destination != slot + 1 || compare->source != slot ||
        compare->destination != slot) {
        return 0;
    }
    const auto& scope = table.scope();
    const auto source = table.method(caller).definition;
    const auto body = scope.image(source.image).body(source.token);
    const auto offset = get->il_offset;
    if (offset > body.il.size || body.il.size - offset < 20 || token->il_offset != offset + 5 ||
        from->il_offset != offset + 10 || compare->il_offset != offset + 15) {
        return 0;
    }
    const auto* p = body.il.data + offset;
    if (p[0] != 0x6f || p[5] != 0xd0 || p[10] != 0x28 || p[15] != 0x28) {
        return 0;
    }
    const auto expected = table.bind_type_token(caller, operand(p + 5));
    if (expected != token->binding.symbol || table.type(expected).element != 0x1d) {
        return 0;
    }
    const auto match = [&](Id position, const ir::ManagedSite& use, Service service) {
        const auto id = table.bind_method(caller, operand(p + position));
        return id == use.binding.symbol && has_projection(scope, table.method(id).definition, service);
    };
    if (!match(0, *get, Service::ObjectGetType) || !match(10, *from, Service::TypeFromHandle) ||
        !match(15, *compare, Service::TypeInequality)) {
        return 0;
    }
    const auto vector = std::find_if(get->roots.begin(), get->roots.end(),
        [slot](const ir::Root& root) { return root.slot == slot; });
    const ValueType handle{Kind::Value, table.core_type("RuntimeTypeHandle")};
    const ValueType type{Kind::Ref, table.core_type("Type")};
    const ValueType boolean{Kind::I32, table.primitive(2)};
    if (vector == get->roots.end() || vector->value.kind != Kind::Ref || !vector->value.type ||
        table.type(vector->value.type).element != 0x1d || get->binding.owner.kind != Kind::Ref ||
        !get->binding.parameters.empty() || !(get->binding.value == type) || !(get->result == type) ||
        !(token->binding.value == handle) || !(token->result == handle) ||
        from->binding.owner.kind != Kind::Void || from->binding.parameters.size() != 1 ||
        !(from->binding.parameters.front() == handle) || !(from->binding.value == type) ||
        !(from->result == type) || compare->binding.owner.kind != Kind::Void ||
        compare->binding.parameters.size() != 2 || !(compare->binding.parameters[0] == type) ||
        !(compare->binding.parameters[1] == type) || !(compare->binding.value == boolean) ||
        !(compare->result == boolean)) {
        return 0;
    }
    // The receiver's static vector type controls admissibility only. Object.GetType
    // and the token both yield sealed RuntimeType instances. Type.op_Inequality
    // therefore compares exact identities, not assignability or element layout.
    return expected;
}

}  // namespace

void project_array_type_queries(types::InstantiationTable& table, types::MethodId caller,
                                ir::CheckedMethod& method) {
    std::vector<std::pair<Id, ir::ManagedBinding>> approved;
    Id site = 0;
    for (Id i = 0; i < method.instructions.size(); ++i) {
        const auto& ins = method.instructions[i];
        if (ins.op != Op::Managed) {
            continue;
        }
        if (ins.y != site || site >= method.sites.size()) {
            throw Failure{Error::InternalError, "Invalid array query site order", unknown_offset, ins.il_offset};
        }
        if (method.sites[site].op == ManagedOp::CallVirt) {
            if (const auto id = prove(table, caller, method, i)) {
                ir::ManagedBinding binding;
                binding.symbol = id;
                binding.parameters = {{Kind::Ref, table.core_type("Array")}};
                binding.value = {Kind::I32, table.primitive(2)};
                binding.service = static_cast<Id>(Service::ArrayTypeMismatch);
                approved.emplace_back(i, std::move(binding));
            }
        }
        ++site;
    }
    if (site != method.sites.size()) {
        throw Failure{Error::InternalError, "Unreferenced array query site"};
    }
    if (approved.empty()) {
        return;
    }
    for (auto& item : approved) {
        auto* chain = method.instructions.data() + item.first;
        auto& first = method.sites[chain->y];
        // Keep the original receiver root and callvirt null fault location.
        // The boolean cannot be observed until all four steps are charged.
        first.op = ManagedOp::Call;
        first.result = item.second.value;
        first.binding = std::move(item.second);
        for (Id i = 1; i < 4; ++i) {
            chain[i] = {Op::Nop, 0, 0, 0, chain[i].il_offset};
        }
    }
    query_detail::compact_sites(method);
}

}  // namespace novaclr::bcl::net10
