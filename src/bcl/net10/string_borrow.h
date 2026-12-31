#ifndef NOVACLR_BCL_NET10_STRING_BORROW_H
#define NOVACLR_BCL_NET10_STRING_BORROW_H

#include "intrinsic_call.h"
#include "service_catalog.h"
#include "span_return.h"
#include "string_constructor.h"

namespace novaclr::bcl::net10 {

// An origin classification, not a new service permission. The caller must
// still check the normal constructor source proof, all actual uses, and the
// managed identity and bounds at every read or write.
enum class StringBorrow { Unknown, ReadonlyInterior, Offset, ReadonlyAggregate };

inline StringBorrow string_borrow_operation(types::InstantiationTable& table, types::MethodId caller,
                                           const ir::ManagedBinding& binding, std::uint32_t offset,
                                           std::uint32_t& remaining) {
    using ir::Kind;
    constexpr auto unknown = StringBorrow::Unknown;
    if (!binding.symbol || binding.delegate || binding.host_callback || binding.function ||
        binding.constrained_type || binding.transfer != ir::CallTransfer::Normal ||
        binding.vararg_start != UINT32_MAX || binding.writes_last_argument) return unknown;
    const auto& method = table.method(binding.symbol);
    const auto& scope = table.scope();
    if (method.definition.image != scope.core_library() || !scope.is_framework(method.definition.image) ||
        method.vararg || method.parameters.size() != binding.parameters.size()) return unknown;
    const auto character = table.primitive(3);
    const auto address = table.byref(character);
    StringBorrow shape = unknown;
    if (binding.constructor && !binding.service && binding.owner.kind == Kind::Value &&
        binding.owner.type == method.owner && binding.value == binding.owner &&
        read_only_span(table, method.owner) && table.type(method.owner).arguments.front() == character &&
        !(method.flags & 0x50) && method.parameters.size() == 2 && method.parameters[0] == address &&
        method.parameters[1] == table.primitive(8) && method.result == table.primitive(1) &&
        binding.parameters[0].kind == Kind::ByRef && binding.parameters[0].type == character &&
        binding.parameters[1] == ir::ValueType{Kind::I32, method.parameters[1]}) {
        shape = StringBorrow::ReadonlyAggregate;
    } else if (!binding.constructor && !binding.service && binding.owner.kind == Kind::Ref &&
               binding.owner.type == method.owner && table.type(method.owner).element == 14 &&
               !(method.flags & 0x50) && method.parameters.empty() && method.result == address &&
               binding.value.kind == Kind::ByRef && binding.value.type == character &&
               returns_string_view(table, binding.symbol)) {
        shape = StringBorrow::ReadonlyInterior;
    } else if (intrinsic_call::static_call(binding) && method.parameters.size() == 2 &&
               (method.flags & 0x10) && method.arguments.size() == 1 && method.arguments[0] == character &&
               method.parameters[0] == address && method.result == address &&
               method.parameters[1] == table.primitive(0x18) &&
               binding.parameters[0] == ir::ValueType{Kind::ByRef, character} &&
               binding.value == binding.parameters[0] &&
               binding.parameters[1] == ir::ValueType{Kind::NativeInt, method.parameters[1]} &&
               (!binding.service || binding.service == static_cast<std::uint32_t>(Service::AddNativeInt)) &&
               classify_service(scope, method.definition) == Service::AddNativeInt) {
        shape = StringBorrow::Offset;
    } else {
        return unknown;
    }
    const auto source = table.method(caller).definition;
    const auto body = scope.image(source.image).body(source.token);
    intrinsic_call::reserve_scans(source, offset, body.il.size, remaining);
    for (const auto& ins : il::decode(body.il)) {
        if (ins.il_offset != offset) continue;
        if (!ins.prefixes.empty()) return unknown;
        if (shape == StringBorrow::Offset) {
            return intrinsic_call::method_spec(table, caller, ins, binding.symbol) ? shape : unknown;
        }
        if (shape == StringBorrow::ReadonlyAggregate ? ins.code != il::Code::Newobj
            : ins.code != il::Code::Call && ins.code != il::Code::Callvirt) return unknown;
        return table.bind_method(caller, ins.operand) == binding.symbol ? shape : unknown;
    }
    return unknown;
}

}  // namespace novaclr::bcl::net10

#endif
