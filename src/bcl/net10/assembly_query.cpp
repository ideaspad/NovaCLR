#include "assembly_query.h"

#include "service_catalog.h"

#include <algorithm>

namespace novaclr::bcl::net10 {
namespace {

bool approved(const types::InstantiationTable& table, types::MethodId caller,
              const ir::ManagedBinding& binding, std::uint32_t count) {
    if (binding.service != static_cast<std::uint32_t>(Service::GetAssemblyIfExists) ||
        !binding.symbol || count != 1 || binding.parameters.size() != 1) {
        return false;
    }
    const auto& scope = table.scope();
    const auto source = table.method(caller).definition;
    const auto& target = table.method(binding.symbol);
    const auto core = scope.core_library();
    if (!core || source.image != *core || source.token != 0x06000720 ||
        target.definition.image != *core || target.definition.token != 0x06000721 ||
        target.parameters.size() != 1 || !target.arguments.empty() ||
        classify_service_at(scope, source, target.definition) != Service::GetAssemblyIfExists) {
        return false;
    }
    ir::ManagedBinding expected;
    expected.symbol = binding.symbol;
    expected.service = static_cast<std::uint32_t>(Service::GetAssemblyIfExists);
    expected.value = {ir::Kind::Ref, target.result};
    expected.parameters.push_back({ir::Kind::Ref, target.parameters.front()});
    if (!(binding == expected)) {
        return false;
    }
    // The managed GetAssembly wrapper and its slow-path branch remain in IL.
    // The service is valid only for this authenticated InternalCall site.
    constexpr std::uint8_t body[] = {2, 0x28, 0x21, 7, 0, 6, 0x25, 0x2d, 7, 0x26, 2,
                                     0x28, 0x6f, 7, 0, 6, 0x2a};
    const auto il = scope.image(*core).body(source.token).il;
    return il.size == sizeof(body) && std::equal(body, body + sizeof(body), il.data);
}

}  // namespace

ir::Fact fold_assembly(const types::InstantiationTable& table, types::MethodId caller,
                       const ir::ManagedBinding& binding, std::uint32_t count) {
    if (!approved(table, caller, binding, count)) {
        return {};
    }
    // Every materialized RuntimeType owns a resident assembly identity.
    // A foreign or forged receiver fails without returning a value.
    return {ir::FactKind::NonNull, 0, 0, binding.value.type};
}

bool assembly_site(const types::InstantiationTable& table, types::MethodId caller,
                   const ir::ManagedSite& site) {
    if (site.op != ir::ManagedOp::Call || site.il_offset != 1 || site.source != 1 ||
        site.destination != 1 || !(site.result == site.binding.value) ||
        !approved(table, caller, site.binding, site.count)) {
        return false;
    }
    // The pinned wrapper has one RuntimeType argument and no locals: both
    // slot 0 (arg) and slot 1 (pushed call operand) must carry exact roots.
    const auto receiver = site.binding.parameters.front();
    return site.roots.size() == 2 && site.roots[0] == ir::Root{0, receiver} &&
           site.roots[1] == ir::Root{1, receiver};
}

}  // namespace novaclr::bcl::net10
