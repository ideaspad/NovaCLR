#ifndef NOVACLR_TESTS_NATIVE_MESSAGES_REFERENCE_SLOT_H
#define NOVACLR_TESTS_NATIVE_MESSAGES_REFERENCE_SLOT_H

#include "types/assignability.h"

#include <algorithm>
#include <optional>

namespace novaclr::types {

// Declaration evidence only. A caller must separately establish the body,
// all consumers, the permitted import and the lifetime of the stack root.
// This object holds no address and is scoped to one InstantiationTable.
struct ReferenceSlot {
    TypeId result;
    TypeId borrow;
    TypeId carrier;
    FieldId pointer_field;
};

inline std::optional<ReferenceSlot> inspect_reference_slot(
        InstantiationTable& table, MethodId source, MethodId producer, MethodId consumer) {
    const auto& method = table.method(source);
    const auto& ctor = table.method(producer);
    const auto& call = table.method(consumer);
    const auto& scope = table.scope();
    const auto image = method.definition.image;
    if (scope.core_library() != image || !scope.is_framework(image) ||
        ctor.definition.image != image || call.definition.image != image ||
        (method.flags & 0x2010) != 0x10 || (ctor.flags & 0x1810) != 0x1800 ||
        (call.flags & 0x2010) != 0x2010 || !method.arguments.empty() ||
        !ctor.arguments.empty() || !call.arguments.empty() ||
        method.vararg || ctor.vararg || call.vararg || ctor.parameters.size() != 1 ||
        call.parameters.size() != method.parameters.size() + 1 || call.parameters.back() != ctor.owner ||
        !std::equal(method.parameters.begin(), method.parameters.end(), call.parameters.begin())) {
        return {};
    }
    const auto& result = table.type(method.result);
    if ((result.element != 0x0e && result.element != 0x1c && result.element != 0) ||
        table.is_value_type(method.result) || table.type(ctor.result).element != 1 ||
        call.result != ctor.result || scope.image(image).method(ctor.definition.token).name != ".ctor" ||
        !is_byref_like(table,ctor.owner)) {
        return {};
    }
    const auto& parameter = table.type(ctor.parameters.front());
    const auto fields = table.instance_fields(ctor.owner);
    if (parameter.element != 0x10 || parameter.arguments.size() != 1 ||
        parameter.arguments.front() != method.result || fields.size() != 1) {
        return {};
    }
    const auto& raw = table.type(table.field(fields.front()).value);
    if (raw.element != 0x0f || raw.arguments.size() != 1 ||
        table.type(raw.arguments.front()).element != 1) {
        return {};
    }
    return ReferenceSlot{method.result,ctor.parameters.front(),ctor.owner,fields.front()};
}

}  // namespace novaclr::types

#endif
