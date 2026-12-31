#ifndef NOVACLR_BCL_NET10_ARRAY_IDENTITY_H
#define NOVACLR_BCL_NET10_ARRAY_IDENTITY_H

#include "service_catalog.h"
#include "intrinsic_call.h"
#include "ir/checked.h"
#include "metadata/cli_image.h"
#include "types/assignability.h"
#include "types/layout_table.h"

namespace novaclr::bcl::net10 {
namespace array_identity_detail {

inline bool shape(const types::InstantiationTable& table, const ir::ManagedBinding& binding) {
    if (!intrinsic_call::static_call(binding) || binding.parameters.size() != 1) return false;
    const auto& target = table.method(binding.symbol);
    if (target.arguments.size() != 1 || target.result != target.arguments.front() || target.vararg ||
        target.parameters.size() != 1 || table.type(target.parameters.front()).element != 0x1c ||
        !(binding.parameters.front() == ir::ValueType{ir::Kind::Ref, target.parameters.front()}) ||
        !(binding.value == ir::ValueType{ir::Kind::Ref, target.result})) {
        return false;
    }
    const auto& array = table.type(target.result);
    return array.element == 0x1d && array.arguments.size() == 1 && !array.open_definition &&
           !table.type(array.arguments.front()).open_definition;
}

inline bool is_szarray_helper_caller(const types::InstantiationTable& table, types::MethodId caller) {
    if (!caller) return false;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) return false;
    const auto& method = table.method(caller);
    if (method.definition.image != *core) return false;
    const auto& owner = table.type(method.owner);
    return !owner.open_definition && owner.arguments.empty() &&
           owner.definition == scope.find_type(*core, "System", "SZArrayHelper");
}

// Consumers see only an ordinary E[] reference. A statically known mismatch
// is rejected even when both elements have equal width and GC offsets.
inline bool source(const types::InstantiationTable& table, const ir::ManagedSite& site,
                   types::MethodId caller = 0) {
    if (site.op != ir::ManagedOp::Call || site.count != 1 || site.source != site.destination ||
        site.input_facts.size() != 1 || !(site.result == site.binding.value) ||
        site.binding.service != static_cast<std::uint32_t>(Service::ExactArrayIdentity) ||
        !shape(table, site.binding)) {
        return false;
    }
    const auto element = table.type(site.result.type).arguments.front();
    const bool sz_helper = site.il_offset == 1 && is_szarray_helper_caller(table, caller);
    const auto fact = site.input_facts.front();
    if (fact.element_type && fact.element_type != element) {
        if (!sz_helper || table.is_value_type(fact.element_type) ||
            table.is_value_type(element)) {
            return false;
        }
    }
    // The root map records the evaluation-stack type before assignment to
    // the erased object parameter.
    const ir::Root* input = nullptr;
    for (const auto& root : site.roots) {
        if (root.slot != site.source) continue;
        if (input || root.value.kind != ir::Kind::Ref || root.value.readonly_byref) return false;
        input = &root;
    }
    if (!input) return false;
    if (fact.kind == ir::FactKind::Null) return true;
    if (!input->value.type) return false;
    const auto& origin = table.type(input->value.type);
    if (origin.element == 0x1d) {
        if (input->value.type == site.result.type) return true;
        if (!sz_helper || origin.arguments.size() != 1) return false;
        const auto actual_elem = origin.arguments.front();
        return !table.is_value_type(actual_elem) && !table.is_value_type(element);
    }
    if (origin.element == 0x1c) {
        return fact.element_type == element &&
               (fact.kind == ir::FactKind::Array || fact.kind == ir::FactKind::MaybeArray ||
                fact.kind == ir::FactKind::NonNull);
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (core && origin.definition == scope.find_type(*core, "System", "Array")) return true;
    return sz_helper && core && origin.definition == scope.find_type(*core, "System", "SZArrayHelper");
}

}  // namespace array_identity_detail

// The caller has resolved the actual MethodSpec and validated accessibility
// and constraints. Defer source verification until typed roots are available.
inline bool bind_array_identity(types::InstantiationTable& table, types::LayoutTable& layouts,
                                types::MethodId caller, ir::ManagedBinding& binding) {
    using namespace array_identity_detail;
    if (binding.value.kind != ir::Kind::Ref || !binding.value.type ||
        table.type(binding.value.type).element != 0x1d || !shape(table, binding)) {
        return false;
    }
    const auto def = table.method(binding.symbol).definition;
    if (!matches_array_identity(table.scope(), table.method(caller).definition, def)) return false;
    const auto element = table.type(binding.value.type).arguments.front();
    if (!layouts.belongs_to(table) || !intrinsic_call::throwing_placeholder(table.scope(), def) ||
        types::is_byref_like(table, element) || !layouts.stack(element).borrow_offsets.empty()) {
        throw Failure{Error::Unsupported, "Unverified array identity or non-heap element"};
    }
    const auto& layout = layouts.storage(element);
    if (layout.target().pointer_bytes != 8 || !layout.size_bytes()) {
        throw Failure{Error::Unsupported, "Unverified target for array identity"};
    }
    binding.service = static_cast<std::uint32_t>(Service::ExactArrayIdentity);
    return true;
}

inline std::uint32_t array_identity_operand(const types::InstantiationTable& table, types::MethodId caller,
                                            const ir::ManagedSite& site) {
    if (!array_identity_detail::source(table, site, caller)) return 0;
    const auto def = table.method(site.binding.symbol).definition;
    if (!matches_array_identity(table.scope(), table.method(caller).definition, def) ||
        !intrinsic_call::throwing_placeholder(table.scope(), def)) return 0;
    return intrinsic_call::call_operand(table, caller, site.il_offset, site.binding.symbol);
}

inline bool valid_array_identity_site(const types::InstantiationTable& table, types::MethodId caller,
                                      const ir::ManagedSite& site) {
    return array_identity_operand(table, caller, site) != 0;
}

inline void require_array_identity_site(types::InstantiationTable& table, types::MethodId caller,
                                        const ir::ManagedSite& site, std::uint32_t& remaining) {
    if (site.binding.service != static_cast<std::uint32_t>(Service::ExactArrayIdentity)) return;
    const auto def = table.method(caller).definition;
    const auto bytes = table.scope().image(def.image).body(def.token).il.size;
    intrinsic_call::reserve_scans(def, site.il_offset, bytes, remaining);
    const auto operand = array_identity_operand(table, caller, site);
    if (!operand || table.bind_method(caller, operand) != site.binding.symbol) {
        throw Failure{Error::Unsupported, "Unproven array identity source or closed call",
                      unknown_offset, site.il_offset, def.token, 0, def.image};
    }
    const auto element = table.type(site.result.type).arguments.front();
    const auto fact = site.input_facts.front();
    if (fact.element_type && fact.element_type != element &&
        !types::can_cast(table, fact.element_type, element)) {
        throw Failure{Error::Unsupported, "Unproven covariant array identity fact",
                      unknown_offset, site.il_offset, def.token, 0, def.image};
    }
    for (const auto& root : site.roots) {
        if (root.slot != site.source || !root.value.type) continue;
        const auto& origin = table.type(root.value.type);
        if (origin.element == 0x1d && root.value.type != site.result.type &&
            (origin.arguments.size() != 1 || !types::can_cast(table, origin.arguments.front(), element))) {
            throw Failure{Error::Unsupported, "Unproven covariant array identity root",
                          unknown_offset, site.il_offset, def.token, 0, def.image};
        }
    }
}

}  // namespace novaclr::bcl::net10

#endif
