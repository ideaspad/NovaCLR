#ifndef NOVACLR_VM_TYPED_ACTIVITY_TAGS_H
#define NOVACLR_VM_TYPED_ACTIVITY_TAGS_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::activity_tags {

inline constexpr auto identity =
    "System.Diagnostics.DiagnosticSource, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
inline constexpr Type activity{Kind::ProcessStartInfo, 2};
inline constexpr Type collection{Kind::ProcessStartInfo, 38};

enum class Operation : uint32_t {
    Create, Add = 0x10000, Set, Get, Contains, Remove, Count, ReadOnly, Clear, TryGet,
    AddTag, SetTag, GetTag, SetProperty, GetProperty
};

inline bool is_collection(const Module& module, uint32_t row) {
    return assembly_type_ref(module, row, "ActivityTagsCollection", "System.Diagnostics", identity);
}

inline bool handles(const Call& call) {
    return call.builtin == Builtin::ProcessStart && (call.owner == collection ||
           (call.owner == activity && call.id >= static_cast<uint32_t>(Operation::AddTag) &&
            call.id <= static_cast<uint32_t>(Operation::GetProperty)));
}

inline bool lookup(const Call& call) {
    return call.builtin == Builtin::ProcessStart && call.owner == collection &&
           call.id == static_cast<uint32_t>(Operation::TryGet);
}

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.forwarding_exception || request.int_comparer ||
        (request.parent & 7u) != 1) return false;
    const auto row = request.parent >> 3;
    const auto& module = request.module;
    const bool tags = is_collection(module, row);
    if (!tags && !assembly_type_ref(module, row, "Activity", "System.Diagnostics", identity)) return false;
    constexpr Type text{Kind::String}, object{Kind::Object}, integer{Kind::I32};
    const auto project = [&](Operation op, Type returned, std::initializer_list<Type> args = {}) {
        result = {{returned, args, true}, tags ? collection : activity, request.token,
                  Builtin::ProcessStart, static_cast<uint32_t>(op)};
        return true;
    };
    using Op = Operation;
    const auto name = request.name;
    auto shape = request.shape;
    if (!tags) {
        if (name == "GetTagItem" && shape.end({0x20, 1, 0x1c, 14})) return project(Op::GetTag, object, {text});
        if (name == "GetCustomProperty" && shape.end({0x20, 1, 0x1c, 14}))
            return project(Op::GetProperty, object, {text});
        if (name == "SetCustomProperty" && shape.end({0x20, 2, 1, 14, 0x1c}))
            return project(Op::SetProperty, {}, {text, object});
        uint32_t token = 0;
        if ((name == "AddTag" || name == "SetTag") && shape.take({0x20, 2, 0x12}) &&
            shape.type_ref(token) && token == (0x01000000u | row)) {
            if (shape.end({14, 0x1c})) return project(name == "AddTag" ? Op::AddTag : Op::SetTag,
                                                   activity, {text, object});
            if (name == "AddTag" && shape.end({14, 14})) return project(Op::AddTag, activity, {text, text});
        }
        return false;
    }
    if (name == ".ctor") {
        if (shape.end({0x20, 0, 1})) return project(Op::Create, {});
        // Only an exact ActivityTagsCollection (or null) can act as the
        // IEnumerable<KeyValuePair<string, object>> input of this projection.
        constexpr auto ns = "System.Collections.Generic";
        if (shape.take({0x20, 1, 1, 0x15, 0x12}) && shape.runtime("IEnumerable`1", ns) &&
            shape.take({1, 0x15, 0x11}) && shape.runtime("KeyValuePair`2", ns) &&
            shape.end({2, 14, 0x1c})) return project(Op::Create, {}, {collection});
    }
    if (name == "get_Count" && shape.end({0x20, 0, 8})) return project(Op::Count, integer);
    if (name == "get_IsReadOnly" && shape.end({0x20, 0, 2})) return project(Op::ReadOnly, integer);
    if (name == "Clear" && shape.end({0x20, 0, 1})) return project(Op::Clear, {});
    if (name == "Add" && shape.end({0x20, 2, 1, 14, 0x1c})) return project(Op::Add, {}, {text, object});
    if (name == "set_Item" && shape.end({0x20, 2, 1, 14, 0x1c})) return project(Op::Set, {}, {text, object});
    if (name == "get_Item" && shape.end({0x20, 1, 0x1c, 14})) return project(Op::Get, object, {text});
    if (name == "Remove" && shape.end({0x20, 1, 2, 14})) return project(Op::Remove, integer, {text});
    if (name == "ContainsKey" && shape.end({0x20, 1, 2, 14})) return project(Op::Contains, integer, {text});
    if (name == "TryGetValue" && shape.end({0x20, 2, 2, 14, 0x10, 0x1c}))
        return project(Op::TryGet, integer, {text, {Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Object)}});
    return false;
}

} // namespace novaclr::vm::typed::activity_tags

#endif
