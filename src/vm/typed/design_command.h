#ifndef NOVACLR_VM_TYPED_DESIGN_COMMAND_H
#define NOVACLR_VM_TYPED_DESIGN_COMMAND_H

#include "vm/typed/guid_value.h"

#include <iterator>

namespace novaclr::vm::typed::design {

struct Command {
    std::string_view name;
    int32_t id;
    GuidValues::Guid::Bytes guid;
};

inline constexpr Command standard[] = {
#include "vm/typed/command_data.inc"
};

inline const Command& lookup(const std::vector<Command>& local, uint32_t handle) {
    constexpr auto count = static_cast<uint32_t>(std::size(standard));
    return handle && handle <= count ? standard[handle - 1] : local.at(handle - count - 1);
}

inline GuidValues::Guid group(const Command& command) {
    GuidValues::Guid value;
    GuidValues::Guid::from_bytes(command.guid.data(), command.guid.size(), true, value);
    return value;
}

inline uint32_t hash(const Command& command) {
    const auto bytes = group(command).to_byte_array();
    uint32_t result = 0;
    for (size_t i = 0; i < bytes.size(); ++i) result ^= uint32_t{bytes[i]} << ((i % 4) * 8);
    return (result << 2) | static_cast<uint32_t>(command.id);
}

inline std::u16string text(const Command& command) {
    char16_t buffer[36]{};
    size_t written = 0;
    group(command).try_format({}, buffer, std::size(buffer), written);
    std::u16string result(buffer, written);
    result += u" : ";
    for (char c : std::to_string(command.id)) result.push_back(static_cast<char16_t>(c));
    return result;
}

inline bool reference(const Module& module, uint32_t row, std::string_view name) {
    return assembly_type_ref(module, row, name, "System.ComponentModel.Design",
        "System.ComponentModel.TypeConverter, Version=10.0.0.0, Culture=neutral, "
        "PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
}

// Each static readonly field owns a single identity. Constructor-created
// commands have separate, invocation-local identities even for the same pair.
inline bool field(const Module& module, uint32_t token, Call& result) {
    const auto row = token & 0xffffff;
    const auto& t = module.tables;
    if (token >> 24 != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1 || !reference(module, parent >> 3, "StandardCommands")) return false;
    Shape signature(module, t.blob(t.get(10, row, 2)));
    uint32_t type = 0;
    if (!signature.take({6, 0x12}) || !signature.type_ref(type) || !signature.end() ||
        !reference(module, type & 0xffffff, "CommandID")) return false;
    const auto name = t.string(t.get(10, row, 1));
    for (uint32_t i = 0; i < std::size(standard); ++i) {
        if (name != standard[i].name) continue;
        result = {{{Kind::DesignCommand}, {}, false}, {}, token, Builtin::CommandField, i + 1};
        return true;
    }
    return false;
}

enum Operation : uint32_t { Create, Identifier, Group };

inline bool bind(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 1 || request.instantiated || request.int_comparer ||
        request.forwarding_exception || !reference(request.module, request.parent >> 3, "CommandID")) {
        return false;
    }
    auto shape = request.shape;
    const auto bind_call = [&](Operation op, Type returns, std::initializer_list<Type> parameters) {
        result = {{returns, parameters, true}, {Kind::DesignCommand}, request.token, Builtin::Command, op};
        return true;
    };
    if (request.name == "get_ID" && shape.end({0x20, 0, 8})) {
        return bind_call(Identifier, {Kind::I32}, {});
    }
    if (request.name == "get_Guid" && shape.take({0x20, 0, 0x11}) && shape.runtime("Guid") && shape.end()) {
        return bind_call(Group, {Kind::GuidValue}, {});
    }
    if (request.name == ".ctor" && shape.take({0x20, 2, 1, 0x11}) && shape.runtime("Guid") && shape.end({8})) {
        return bind_call(Create, {}, {{Kind::GuidValue}, {Kind::I32}});
    }
    return false;
}

}  // namespace novaclr::vm::typed::design
#endif
