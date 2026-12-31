#ifndef NOVACLR_BCL_NET10_INTRINSIC_CALL_H
#define NOVACLR_BCL_NET10_INTRINSIC_CALL_H

#include "il/decode.h"
#include "ir/checked.h"
#include "types/instantiation.h"

namespace novaclr::bcl::net10::intrinsic_call {

using Id = std::uint32_t;

// Bound the cumulative cost of per-site rescans, including subsequent
// validation of the service and its publication. Variable-width operands
// and switch tables count in the original IL byte budget.
inline void reserve_scans(types::Definition caller, Id offset, Id bytes, Id& remaining) {
    const auto work = std::uint64_t{bytes} * 3;
    if (work > remaining) {
        throw Failure{Error::LimitExceeded, "Intrinsic use analysis work limit exceeded",
                      unknown_offset, offset, caller.token, 0, caller.image};
    }
    remaining -= static_cast<Id>(work);
}

// Only a normal static call may use these projections. Keep the execution
// check allocation-free, including the rejection of unrelated permissions.
inline bool static_call(const ir::ManagedBinding& b) {
    return b.symbol && b.owner == ir::ValueType{} && !b.constrained_type && !b.receiver_type &&
           !b.constructor && !b.delegate && !b.function && b.string_length == UINT32_MAX &&
           !b.writes_last_argument && !b.writes_receiver && b.numeric == ir::Numeric::None &&
           !b.unaligned && !b.readonly_element && b.transfer == ir::CallTransfer::Normal &&
           b.vararg_start == UINT32_MAX && !b.returns_typed_reference && !b.argument_frame &&
           !b.nonzero_result && !b.host_callback && !b.readonly_field && !b.readonly_receiver;
}

// Authentication of the pinned declaration is separate. Neither an
// IntrinsicAttribute nor a throwing body authorizes a VM service on its own.
inline bool throwing_placeholder(const types::BindingScope& scope, types::Definition target) {
    const auto& image = scope.image(target.image);
    const auto body = image.body(target.token);
    if (body.has_eh || body.local_signature) return false;
    const auto code = il::decode(body.il);
    if (code.size() != 2 || code[0].code != il::Code::Newobj || code[1].code != il::Code::Throw ||
        !code[0].prefixes.empty() || !code[1].prefixes.empty() || (code[0].operand >> 24) != 6) {
        return false;
    }
    const auto ctor = image.method(code[0].operand);
    return ctor.name == ".ctor" && !ctor.parameter_count &&
           ctor.owner == scope.find_type(target.image, "System", "PlatformNotSupportedException").token;
}

// Compare an already bound, closed MethodSpec with its original arguments
// without interning new instances during publication. The binder is still
// responsible for all member matching, constraints and access checks.
inline bool argument(const types::InstantiationTable& table, const types::MethodInstance& source,
                     const metadata::TypeSignature& expression, types::TypeId id) {
    if (!id || expression.pinned || !expression.modifiers.empty()) return false;
    const auto& value = table.type(id);
    if (value.open_definition) return false;
    const auto element = expression.element;
    if (element == 0x13 || element == 0x1e) {
        const auto& args = element == 0x13 ? table.type(source.owner).arguments : source.arguments;
        return expression.index < args.size() && args[expression.index] == id;
    }
    if (element == 0x11 || element == 0x12 || element == 0x15) {
        if (value.element || value.definition != table.scope().type(source.definition.image, expression.token)) {
            return false;
        }
    } else if (value.element != element) {
        return false;
    }
    if (value.arguments.size() != expression.children.size()) return false;
    for (std::size_t i = 0; i < value.arguments.size(); ++i) {
        if (!argument(table, source, expression.children[i], value.arguments[i])) return false;
    }
    return true;
}

inline bool method_spec(const types::InstantiationTable& table, types::MethodId caller,
                        const il::Decoded& ins, types::MethodId symbol) {
    if (!symbol || ins.code != il::Code::Call || !ins.prefixes.empty() || (ins.operand >> 24) != 0x2b) {
        return false;
    }
    const auto& source = table.method(caller);
    const auto& target = table.method(symbol);
    const auto image = source.definition.image;
    const auto& tables = table.scope().image(image).tables();
    const auto base = tables.column(ins.operand, 0);
    const auto member = ((base & 1u) ? 0x0a000000u : 0x06000000u) | (base >> 1);
    if (table.scope().method(image, member) != target.definition) return false;
    const auto signature = metadata::parse_signature(tables.blob(tables.column(ins.operand, 1)),
                                                     metadata::SignatureKind::MethodSpec);
    if (target.arguments.size() != signature.type_arguments.size()) return false;
    for (std::size_t i = 0; i < target.arguments.size(); ++i) {
        if (!argument(table, source, signature.type_arguments[i], target.arguments[i])) return false;
    }
    return true;
}

inline Id call_operand(const types::InstantiationTable& table, types::MethodId caller,
                       Id il_offset, types::MethodId symbol) {
    const auto def = table.method(caller).definition;
    const auto body = table.scope().image(def.image).body(def.token).il;
    // Full decoding rejects a call-shaped byte inside another instruction.
    for (const auto& ins : il::decode(body)) {
        if (ins.il_offset == il_offset) return method_spec(table, caller, ins, symbol) ? ins.operand : 0;
    }
    return 0;
}

// Closed non-generic integral/char/bool primitives with exact byte widths.
// Read-only views may keep the same width or narrow to single-byte views,
// never widen across elements or observe GC references, floats or padding.
inline Id readonly_primitive_width(const types::InstantiationTable& table, types::TypeId id) {
    if (!id) return 0;
    const auto& type = table.type(id);
    if (type.open_definition || !type.arguments.empty()) return 0;
    switch (type.element) {
    case 0x02: case 0x04: case 0x05: return 1;
    case 0x03: case 0x06: case 0x07: return 2;
    case 0x08: case 0x09: return 4;
    case 0x0a: case 0x0b: return 8;
    default: return 0;
    }
}

inline bool readonly_byref_view_types(const types::InstantiationTable& table,
                                      types::TypeId source, types::TypeId target) {
    const auto from = readonly_primitive_width(table, source);
    const auto to = readonly_primitive_width(table, target);
    return from != 0 && to != 0 && (to == from || to == 1);
}

// Widening read-only view from System.Byte to a closed fixed-width non-bool
// integral/char primitive (2/4/8 bytes). Authorized only when immediately
// preceded by MemoryMarshal::GetReference<byte>(ReadOnlySpan<byte>) and proven
// read-only and non-escaping across the caller CFG.
inline bool readonly_widen_from_byte_types(const types::InstantiationTable& table,
                                           types::TypeId source, types::TypeId target) {
    if (!source || !target) return false;
    const auto& from = table.type(source);
    if (from.open_definition || !from.arguments.empty() || from.element != 0x05u) return false;
    const auto to = readonly_primitive_width(table, target);
    return to == 2u || to == 4u || to == 8u;
}

}  // namespace novaclr::bcl::net10::intrinsic_call

#endif
