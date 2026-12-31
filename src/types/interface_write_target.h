#ifndef NOVACLR_TYPES_INTERFACE_WRITE_TARGET_H
#define NOVACLR_TYPES_INTERFACE_WRITE_TARGET_H

#include "assignability.h"
#include "dispatch_map.h"
#include "signature_modifiers.h"

namespace novaclr::types {

enum class WriterSlot { None, Interface, Class };

inline WriterSlot writer_slot(const InstantiationTable& table, MethodId declaration) {
    if (!declaration) return WriterSlot::None;
    const auto& slot = table.method(declaration);
    const auto& type = table.type(slot.owner);
    if (!type.definition.token || type.open_definition || slot.vararg || !slot.arguments.empty() ||
        (slot.flags & 0x50u) != 0x40u) return WriterSlot::None;
    const auto& rows = table.scope().image(type.definition.image).tables();
    if (rows.column(type.definition.token, 0) & 0x20u) return WriterSlot::Interface;
    // Non-virtual and final class methods stay on the fixed-target path.
    if ((slot.flags & 0x20u) || table.is_value_type(slot.owner)) return WriterSlot::None;
    return WriterSlot::Class;
}

// Secondary check on one already resolved ordinary callvirt edge, after
// dispatch has converged. The target must come from this plan's exact
// (caller, offset, declaration, receiver) key. This does not discover
// targets, establish completeness, or prove that a method writes anything.
inline bool matches_write_target(InstantiationTable& table, MethodId declaration,
                                 TypeId receiver, const DispatchTarget& target) {
    if (!declaration || !receiver || !target.method ||
        (target.receiver != ReceiverAction::Object && target.receiver != ReceiverAction::Unbox)) {
        return false;
    }
    const auto& slot = table.method(declaration);
    const auto& body = table.method(target.method);
    const auto& scope = table.scope();
    const auto& contract = table.type(slot.owner);
    const auto info = scope.image(body.definition.image).method(body.definition.token);
    if (!contract.definition.token || contract.open_definition || table.type(receiver).open_definition ||
        table.type(body.owner).open_definition ||
        (slot.flags & 0x50u) != 0x40u || (body.flags & 0x2410u) || !info.rva ||
        (info.impl_flags & 0x1027u) || body.vararg || slot.vararg ||
        !slot.arguments.empty() || !body.arguments.empty() ||
        slot.result != body.result || slot.parameters != body.parameters ||
        !same_modifiers(scope, slot.definition, body.definition)) {
        return false;
    }
    // A boxed value implementation receives the payload by address. A
    // default interface body or an inherited reference method consumes
    // the object itself, even when that object happens to be a box.
    if (!can_cast(table, receiver, slot.owner)) return false;
    if (target.receiver == ReceiverAction::Unbox) {
        return body.owner == receiver && table.is_value_type(receiver);
    }
    return !table.is_value_type(body.owner) && can_cast(table, receiver, body.owner);
}

inline bool exact_interface_write_target(InstantiationTable& table, MethodId declaration,
                                         TypeId receiver, const DispatchTarget& target) {
    return writer_slot(table, declaration) == WriterSlot::Interface &&
           matches_write_target(table, declaration, receiver, target);
}

// An ordinary class virtual must consume a reference. An interface may
// also unbox its receiver, or use a default implementation on the box.
inline bool exact_virtual_write_target(InstantiationTable& table, MethodId declaration,
                                       TypeId receiver, const DispatchTarget& target) {
    switch (writer_slot(table, declaration)) {
    case WriterSlot::Class:
        return target.receiver == ReceiverAction::Object && receiver && !table.is_value_type(receiver) &&
               matches_write_target(table, declaration, receiver, target);
    case WriterSlot::Interface:
        return exact_interface_write_target(table, declaration, receiver, target);
    case WriterSlot::None:
        break;
    }
    return false;
}

}  // namespace novaclr::types

#endif
