#ifndef NOVACLR_BCL_NET10_OBJECT_HASH_H
#define NOVACLR_BCL_NET10_OBJECT_HASH_H

#include "service_catalog.h"
#include "ir/checked.h"
#include "types/instantiation.h"

#include <algorithm>
#include <initializer_list>

namespace novaclr::bcl::net10 {

// GetHashCode and its worker keep their original IL, including the zero
// test, the null branch and both returns. Only the worker can carry the
// managed reference slot through the pinned Create<object> to QCall pair.
inline bool hash_body(const types::BindingScope& scope, types::Definition caller) {
    if (caller.image != scope.core_library() || !scope.is_framework(caller.image) ||
        (caller.token != 0x06008108 && caller.token != 0x06008135)) {
        return false;
    }
    const auto& image = scope.image(caller.image);
    const auto matches = [&](std::uint32_t token, std::initializer_list<std::uint8_t> bytes) {
        const auto body = image.body(token);
        return !body.has_eh && body.il.size == bytes.size() &&
               std::equal(bytes.begin(), bytes.end(), body.il.data);
    };
    if (caller.token == 0x06008108) {
        return matches(caller.token, {2, 0x28, 6, 0x81, 0, 6, 0x0a, 6, 0x2d, 7, 2, 0x28,
                                      0x35, 0x81, 0, 6, 0x2a, 6, 0x2a});
    }
    return matches(caller.token, {2, 0x2d, 2, 0x16, 0x2a, 0x0f, 0, 0x28, 0x95, 0, 0, 0x2b,
                                  0x28, 7, 0x81, 0, 6, 0x2a}) &&
           matches(0x060083b6, {2, 0x28, 0x7d, 0x11, 0, 0x2b, 0x73, 0xb5, 0x83, 0, 6, 0x2a}) &&
           matches(0x060083b5, {2, 3, 0x7d, 0, 0x17, 0, 4, 0x2a});
}

inline ir::ManagedBinding hash_worker_call(types::InstantiationTable& table, types::MethodId caller,
                                            std::uint32_t token, std::uint32_t offset) {
    const auto definition = table.method(caller).definition;
    const bool borrow = offset == 7 && token == 0x2b000095;
    if (definition.token != 0x06008135 || !hash_body(table.scope(), definition) ||
        (!borrow && (offset != 12 || token != 0x06008107))) {
        throw Failure{Error::Unsupported, "Unverified identity hash wrapper"};
    }
    const auto target = table.bind_method(caller, token);
    const auto& method = table.method(target);
    const auto operation = borrow ? Service::IdentityHashBorrow : Service::IdentityHash;
    const auto object = table.primitive(0x1c);
    if (classify_service_at(table.scope(), definition, method.definition) != operation ||
        (borrow && (method.definition.token != 0x060083b6 || method.arguments.size() != 1 ||
                    method.arguments.front() != object))) {
        throw Failure{Error::Unsupported, "Unverified identity hash operation"};
    }
    const ir::ValueType slot{ir::Kind::ByRef, object};
    const ir::ValueType result{ir::Kind::I32, table.primitive(8)};
    return {target, {}, borrow ? slot : result, {slot}, static_cast<std::uint32_t>(operation)};
}

inline bool valid_hash_site(const types::InstantiationTable& table, types::MethodId caller,
                            const ir::ManagedSite& site) {
    const auto source = table.method(caller).definition;
    const auto& binding = site.binding;
    if (site.op != ir::ManagedOp::Call || site.count != 1 || site.source != site.destination ||
        !binding.symbol || binding.owner.kind != ir::Kind::Void || binding.parameters.size() != 1 ||
        !(site.result == binding.value) || !hash_body(table.scope(), source)) {
        return false;
    }
    const auto& method = table.method(binding.symbol);
    const auto op = static_cast<Service>(binding.service);
    const auto parameter = binding.parameters[0];
    if (table.type(parameter.type).element != 0x1c ||
        !(parameter == ir::ValueType{parameter.kind, parameter.type}) ||
        classify_service_at(table.scope(), source, method.definition) != op) {
        return false;
    }
    if (op == Service::IdentityHashBorrow) {
        return site.il_offset == 7 && site.source == 1 && method.definition.token == 0x060083b6 &&
               method.arguments.size() == 1 && method.arguments[0] == parameter.type &&
               parameter.kind == ir::Kind::ByRef && parameter == site.result;
    }
    if (site.result.kind != ir::Kind::I32 || table.type(site.result.type).element != 8) return false;
    return (op == Service::TryIdentityHash && method.definition.token == 0x06008106 &&
            site.il_offset == 1 && site.source == 2 && parameter.kind == ir::Kind::Ref) ||
           (op == Service::IdentityHash && method.definition.token == 0x06008107 &&
            site.il_offset == 12 && site.source == 1 && parameter.kind == ir::Kind::ByRef);
}

}  // namespace novaclr::bcl::net10

#endif
