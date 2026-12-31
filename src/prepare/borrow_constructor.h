#ifndef NOVACLR_PREPARE_BORROW_CONSTRUCTOR_H
#define NOVACLR_PREPARE_BORROW_CONSTRUCTOR_H

#include "bcl/net10/service_catalog.h"
#include "il/borrow.h"
#include "types/assignability.h"

namespace novaclr::prepare::detail {

// Verify a source bound against this closed instance and the actual managed
// implementation. Ordinary plan construction still checks and executes it.
inline bool constructor_sources(types::InstantiationTable& table, types::MethodId caller,
                                const ir::ManagedBinding& binding, std::uint32_t offset,
                                std::uint32_t& remaining) {
    const auto& target = table.method(binding.symbol);
    const auto& scope = table.scope();
    const auto method = target.definition;
    const auto& image = scope.image(method.image);
    const auto info = image.method(method.token);
    if (!info.rva || (info.flags & 0x2450u) || (info.impl_flags & 0x1027u) || target.vararg ||
        !target.arguments.empty() || table.type(target.result).element != 0x01 ||
        target.owner != binding.owner.type || target.parameters.size() != binding.parameters.size() ||
        !table.is_value_type(target.owner) || !types::is_byref_like(table, target.owner) ||
        bcl::net10::classify_service_at(scope, table.method(caller).definition, method) !=
            bcl::net10::Service::Managed) return false;
    // An authorized service can expose a checked view instead of its
    // declaration's native pointer. That is never a managed borrow proof.
    for (std::size_t i = 0; i < target.parameters.size(); ++i) {
        const auto& type = table.type(target.parameters[i]);
        const auto parameter = binding.parameters[i];
        if ((type.element == 0x10) != (parameter.kind == ir::Kind::ByRef)) return false;
        if (type.element == 0x10 &&
            (type.arguments.size() != 1 || type.arguments.front() != parameter.type)) return false;
    }
    try {
        const auto body = image.body(method.token);
        if (body.has_eh || body.local_signature) return false;
        if (body.il.size > remaining) {
            throw Failure{Error::LimitExceeded, "Borrow constructor analysis limit exceeded",
                          unknown_offset, offset, table.method(caller).definition.token, 0,
                          table.method(caller).definition.image};
        }
        remaining -= body.il.size;
        return il::copies_constructor_inputs(il::decode(body.il),
                                             static_cast<std::uint32_t>(target.parameters.size()), remaining);
    } catch (Failure& failure) {
        if (failure.image_index == unknown_offset) {
            failure.image_index = method.image;
            failure.token = method.token;
        }
        throw;
    }
}

}  // namespace novaclr::prepare::detail

#endif
