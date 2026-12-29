#ifndef NOVACLR_VM_TYPED_MEMBER_REGISTRY_H
#define NOVACLR_VM_TYPED_MEMBER_REGISTRY_H

#include "metadata/generic_constraints.h"
#include "vm/managed_calls.h"
#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::member_query {

// Recognize only class edges into explicitly referenced application images.
// The catalog performs identity, accessibility and module checks. A TypeRef
// spelling alone never authorizes use of another image.
inline uint32_t application_class(const Module& module, uint32_t token) {
    const auto& t = module.tables;
    if ((token >> 24) == 27) {
        Shape shape(module, t.blob(t.get(27, token & 0xffffffu, 0)));
        if (!shape.take({0x15, 0x12}) || !shape.type_ref(token)) return 0;
    }
    if ((token >> 24) != 1) return 0;
    const auto scope = t.get(1, token & 0xffffffu, 0);
    const auto rid = scope >> 2;
    if ((scope & 3u) != 2 || !rid || t.get(35, rid, 4) || t.blob(t.get(35, rid, 5)).size) return 0;
    return token;
}

inline uint32_t application_base(const Module& module, uint32_t token) {
    for (uint32_t i = 0; i < 512 && (token >> 24) == 2; ++i) {
        const auto& cls = module.classes.at(token);
        if (cls.is_interface || cls.extends_object || cls.value_type) break;
        token = cls.base;
        if (application_class(module, token)) return token;
        if ((token >> 24) == 27) {
            const auto& t = module.tables;
            Shape shape(module, t.blob(t.get(27, token & 0xffffffu, 0)));
            if (!shape.take({0x15, 0x12}) || !shape.type_def(token)) break;
        }
    }
    return 0;
}

// The ordinary local constraint walker cannot resolve a base in another
// assembly. Use the same linked checker as constructed MemberRef lookup.
// Nodes and resolver keys stay in the module that supplied each edge.
inline void validate_linked_owner(const Module& module, ManagedCalls& calls, const metadata::TypeNode& head,
                                  const std::vector<metadata::TypeNode>& arguments) {
    namespace detail = metadata::generic_detail;
    std::map<const metadata::PeView*, const Module*> modules{{&module.pe, &module}};
    detail::LinkedModules linked{module.pe, module.tables,
        [&](const metadata::PeView& pe, const metadata::Tables& tables, uint32_t token, size_t at) {
            const auto found = modules.find(&pe);
            if (found == modules.end() || &found->second->tables != &tables)
                throw metadata::ParseError{3, at, "invalid reflected constraint origin"};
            uint32_t definition = 0;
            const auto* target = calls.instance_class(*found->second, token, definition);
            if (!target) throw metadata::ParseError{5, at, "unregistered reflected constraint type"};
            modules.emplace(&target->pe, target);
            return detail::GenericDefinition{target->pe, target->tables, definition & 0xffffffu};
        }, {}};
    detail::PendingCall pending{};
    pending.head = head;
    pending.call.declaring_arguments = arguments;
    detail::validate_reference(module.pe, module.tables, pending, linked);
}

inline void validate_owner(const Module& module, ManagedCalls* calls, const metadata::TypeNode& head,
                           const std::vector<metadata::TypeNode>& arguments) {
    if (!calls || !application_base(module, head.type_token)) {
        metadata::validate_generic_constraints(module.pe, module.tables, head.type_token, arguments);
        return;
    }
    validate_linked_owner(module, *calls, head, arguments);
}

// Direct imported ldtoken and a concrete subclass with an imported base.
// Closed arguments are checked in the actual target definition's scope.
// Only primitive substitutions can be reused without a named-type remap.
inline bool registered_handle(const Module& module, const Plan& plan, uint32_t token) {
    if (!plan.dependencies) return false;
    const bool inherited = (token >> 24) == 2;
    if (inherited) {
        const auto& cls = module.classes.at(token);
        if (cls.generic || cls.instance_supported) return false;
        token = application_base(module, token);
    }
    const auto ref = application_class(module, token);
    if (!ref) return false;
    uint32_t definition = 0;
    const auto* target = plan.dependencies->instance_class(module, ref, definition);
    if (!target) return false;
    const auto& cls = target->classes.at(definition);
    if (cls.delegate || (inherited && (cls.is_interface || cls.value_type || cls.sealed))) return false;
    if ((token >> 24) == 1) return !cls.generic;
    if (cls.is_interface || cls.value_type || !cls.generic) return false;
    const auto spec = metadata::read_type_spec(module.pe, module.tables, token, {});
    const auto& nodes = spec.type.children;
    if (nodes.size() < 2 || nodes.front().type_token != ref) return false;
    for (size_t i = 1; i < nodes.size(); ++i) {
        const auto tag = static_cast<uint32_t>(nodes[i].kind);
        if (!((tag >= 2 && tag <= 14) || tag == 28) || !nodes[i].children.empty()) return false;
    }
    auto head = nodes.front();
    head.type_token = definition;
    validate_owner(*target, plan.dependencies.get(), head, {nodes.begin() + 1, nodes.end()});
    return true;
}

}  // namespace novaclr::vm::typed::member_query
#endif
