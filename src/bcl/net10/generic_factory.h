#ifndef NOVACLR_BCL_NET10_GENERIC_FACTORY_H
#define NOVACLR_BCL_NET10_GENERIC_FACTORY_H

#include "service_catalog.h"
#include "ir/checked.h"
#include "types/assignability.h"

namespace novaclr::bcl::net10 {

// These original CoreLib bodies test generic interface assignability (optionally
// constructing the interface Type from one RuntimeType) and invoke the unary
// activation bridge. Their other branches and all general reflection remain ordinary IL.
struct GenericFactory {
    struct Activation {
        types::TypeId argument;
        types::TypeId interface_type;
        types::MethodId constructor;
    };
    types::MethodId caller = 0;
    types::TypeId definition = 0;
    types::TypeId prototype = 0;
    bool reverse = false; // IsAssignableTo instead of IsAssignableFrom.
    bool sort_helper = false; // ArraySortHelper<T>::CreateArraySortHelper (no MakeGenericType).
    std::vector<Activation> targets;

    Service service(const types::InstantiationTable& table, types::MethodId target,
                    ir::ManagedOp op, std::uint32_t offset) const {
        const auto method = table.method(target).definition;
        if (method.image != table.scope().core_library()) {
            return Service::Managed;
        }
        if (sort_helper) {
            if (op == ir::ManagedOp::CallVirt && offset == 0x14u && method.token == 0x06000b47u) {
                return Service::TypeAssignable;
            }
            return op == ir::ManagedOp::Call && offset == 0x39u && method.token == 0x06000712u
                ? Service::ActivateGeneric : Service::Managed;
        }
        if (op == ir::ManagedOp::CallVirt) {
            if (offset == (reverse ? 0x36u : 0x1du) && method.token == 0x06000b2c) {
                return Service::MakeUnaryType;
            }
            if (offset == (reverse ? 0x3bu : 0x23u) &&
                method.token == (reverse ? 0x06000aceu : 0x06000b47u)) {
                return Service::TypeAssignable;
            }
        }
        return op == ir::ManagedOp::Call && offset == (reverse ? 0x52u : 0x3au) &&
               method.token == 0x06000712 ? Service::ActivateGeneric : Service::Managed;
    }
};

inline bool factory_service(Service service) noexcept {
    return service == Service::MakeUnaryType || service == Service::TypeAssignable ||
           service == Service::ActivateGeneric;
}

inline GenericFactory prove_factory(types::InstantiationTable& table, types::MethodId caller,
                                     const std::vector<ir::Fact>& inputs) {
    const auto& caller_method = table.method(caller);
    const auto method = caller_method.definition;
    if (method.image != table.scope().core_library() || !table.scope().is_framework(method.image)) {
        return {};
    }
    if (method.token == 0x0600a27bu) {
        const auto& owner = table.type(caller_method.owner);
        if (!inputs.empty() || !caller_method.parameters.empty() || !caller_method.arguments.empty() ||
            owner.open_definition || owner.arguments.size() != 1) {
            throw Failure{Error::Unsupported, "Generic sort helper factory requires one closed type argument"};
        }
        const auto arg = owner.arguments.front();
        if (table.type(arg).open_definition || types::is_byref_like(table, arg)) {
            throw Failure{Error::Unsupported, "No proven generic activation for argument"};
        }
        const auto definition = table.bind_type_token(caller, 0x0200015fu);
        const auto prototype = table.bind_type_token(caller, 0x1b000890u);
        const auto interface_type = table.construct_unary(definition, arg);
        types::validate_constraints(table, interface_type);
        if (!types::can_cast(table, arg, interface_type)) {
            return {caller, definition, prototype, false, true, {{arg, interface_type, 0}}};
        }
        const auto instance = table.construct_unary(prototype, arg);
        types::validate_constraints(table, instance);
        const auto ctor = table.declared_method(instance, 0x0600a296u);
        const auto& target = table.method(ctor);
        if (target.owner != instance || target.flags != 0x1886u || !target.parameters.empty() ||
            table.type(target.result).element != 1 || !target.arguments.empty() ||
            table.scope().image(method.image).method(target.definition.token).name != ".ctor") {
            throw Failure{Error::Unsupported, "Generic activation requires a public default constructor"};
        }
        return {caller, definition, prototype, false, true, {{arg, interface_type, ctor}}};
    }
    const bool reverse = method.token == 0x0600a2bd;
    if (!reverse && method.token != 0x0600a2bc) {
        return {};
    }
    if (inputs.size() != 1 || inputs.front().kind != ir::FactKind::Type || !inputs.front().bits) {
        throw Failure{Error::Unsupported, "Generic factory needs one exact RuntimeType"};
    }
    const auto arg = inputs.front().bits;
    if (table.type(arg).open_definition || types::is_byref_like(table, arg)) {
        throw Failure{Error::Unsupported, "No proven generic activation for argument"};
    }
    const auto definition = table.bind_type_token(caller, reverse ? 0x02000163 : 0x0200015f);
    const auto prototype = table.bind_type_token(caller, reverse ? 0x1b0002f1 : 0x1b000899);
    // CreateDefaultEqualityComparer handles System.String before MakeGenericType
    // via Type::op_Equality -> newobj StringEqualityComparer::.ctor().
    // Record the factory proof with no generic activation target so Type::op_Equality
    // can fold when only string enters, while never admitting GenericEqualityComparer<string>.
    if (reverse && arg == table.primitive(0x0e)) {
        return {caller, definition, prototype, true, false, {}};
    }
    const auto interface_type = table.construct_unary(definition, arg);
    types::validate_constraints(table, interface_type);
    if (!types::can_cast(table, arg, interface_type)) {
        throw Failure{Error::Unsupported, "No proven assignable generic interface"};
    }
    const auto instance = table.construct_unary(prototype, arg);
    types::validate_constraints(table, instance);
    const auto ctor = table.declared_method(instance, reverse ? 0x0600a2d1 : 0x0600a306);
    const auto& target = table.method(ctor);
    if (target.owner != instance || target.flags != 0x1886 || !target.parameters.empty() ||
        table.type(target.result).element != 1 || !target.arguments.empty() ||
        table.scope().image(method.image).method(target.definition.token).name != ".ctor") {
        throw Failure{Error::Unsupported, "Generic activation requires a public default constructor"};
    }
    return {caller, definition, prototype, reverse, false, {{arg, interface_type, ctor}}};
}

}  // namespace novaclr::bcl::net10

#endif
