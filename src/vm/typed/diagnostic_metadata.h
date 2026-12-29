#ifndef NOVACLR_VM_TYPED_DIAGNOSTIC_METADATA_H
#define NOVACLR_VM_TYPED_DIAGNOSTIC_METADATA_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/strings.h"

#include <array>
#include <iterator>

namespace novaclr::vm::typed::diagnostics::attributes {

// Only direct instance access is projected. No debugger, event source or
// contract handler is activated by constructing these metadata objects.
inline constexpr auto tracing =
    "System.Diagnostics.Tracing, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr auto contracts =
    "System.Diagnostics.Contracts, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr Type event_type{Kind::ProcessStartInfo, 5};
inline constexpr Type field_type{Kind::ProcessStartInfo, 6};
inline constexpr Type debug_type{Kind::ProcessStartInfo, 7};
inline constexpr Type display_type{Kind::ProcessStartInfo, 8};
inline constexpr Type proxy_type{Kind::ProcessStartInfo, 9};
inline constexpr Type visual_type{Kind::ProcessStartInfo, 10};
inline constexpr Type option_type{Kind::ProcessStartInfo, 11};
inline constexpr Type dependency_type{Kind::ProcessStartInfo, 12};
inline constexpr Type members_type{Kind::ProcessStartInfo, 13};
inline constexpr Type when_type{Kind::ProcessStartInfo, 14};
inline constexpr Type syntax_type{Kind::ProcessStartInfo, 15};
inline constexpr Type platform_type{Kind::ProcessStartInfo, 16};
inline constexpr Type obsoleted_type{Kind::ProcessStartInfo, 17};
inline constexpr Type supported_type{Kind::ProcessStartInfo, 18};
inline constexpr Type supported_guard_type{Kind::ProcessStartInfo, 19};
inline constexpr Type target_type{Kind::ProcessStartInfo, 20};
inline constexpr Type unsupported_type{Kind::ProcessStartInfo, 21};
inline constexpr Type unsupported_guard_type{Kind::ProcessStartInfo, 22};

inline bool platform_base(Type expected, Type actual) {
    return expected == platform_type && actual.kind == Kind::ProcessStartInfo &&
           actual.token >= obsoleted_type.token && actual.token <= unsupported_guard_type.token;
}

inline Type owner(const Module& module, uint32_t row) {
    if (assembly_type_ref(module, row, "EventAttribute", "System.Diagnostics.Tracing", tracing)) return event_type;
    if (assembly_type_ref(module, row, "EventFieldAttribute", "System.Diagnostics.Tracing", tracing)) return field_type;
    if (assembly_type_ref(module, row, "ContractOptionAttribute", "System.Diagnostics.Contracts", contracts)) return option_type;
    if (runtime_type(module, row, "DebuggableAttribute", "System.Diagnostics")) return debug_type;
    if (runtime_type(module, row, "DebuggerDisplayAttribute", "System.Diagnostics")) return display_type;
    if (runtime_type(module, row, "DebuggerTypeProxyAttribute", "System.Diagnostics")) return proxy_type;
    if (runtime_type(module, row, "DebuggerVisualizerAttribute", "System.Diagnostics")) return visual_type;
    if (runtime_type(module, row, "DynamicDependencyAttribute", "System.Diagnostics.CodeAnalysis")) return dependency_type;
    if (runtime_type(module, row, "MemberNotNullAttribute", "System.Diagnostics.CodeAnalysis")) return members_type;
    if (runtime_type(module, row, "MemberNotNullWhenAttribute", "System.Diagnostics.CodeAnalysis")) return when_type;
    if (runtime_type(module, row, "StringSyntaxAttribute", "System.Diagnostics.CodeAnalysis")) return syntax_type;
    if (runtime_type(module, row, "OSPlatformAttribute", "System.Runtime.Versioning")) return platform_type;
    if (runtime_type(module, row, "ObsoletedOSPlatformAttribute", "System.Runtime.Versioning")) return obsoleted_type;
    if (runtime_type(module, row, "SupportedOSPlatformAttribute", "System.Runtime.Versioning")) return supported_type;
    if (runtime_type(module, row, "SupportedOSPlatformGuardAttribute", "System.Runtime.Versioning")) return supported_guard_type;
    if (runtime_type(module, row, "TargetPlatformAttribute", "System.Runtime.Versioning")) return target_type;
    if (runtime_type(module, row, "UnsupportedOSPlatformAttribute", "System.Runtime.Versioning")) return unsupported_type;
    if (runtime_type(module, row, "UnsupportedOSPlatformGuardAttribute", "System.Runtime.Versioning")) return unsupported_guard_type;
    return {};
}

inline bool modes(const Module& module, Shape& shape) {
    uint32_t token = 0;
    if (!shape.take({0x11}) || !shape.type_ref(token) || !shape.end()) return false;
    const auto row = token & 0xffffffu;
    const auto& t = module.tables;
    const auto scope = t.get(1, row, 0);
    return (scope & 3u) == 3 && t.string(t.get(1, row, 1)) == "DebuggingModes" &&
           t.string(t.get(1, row, 2)).empty() && runtime_type(module, scope >> 2, "DebuggableAttribute", "System.Diagnostics");
}

enum class Format { Integer, Boolean, Text, Byte, Enum, Modes, Names, MemberTypes, RuntimeType };
struct Property {
    Type type;
    std::string_view name;
    uint32_t slot;
    Format format;
    bool writable;
    std::string_view enum_name = {};
};

inline constexpr Property properties[] = {
    {dependency_type, "MemberSignature", 0, Format::Text, false},
    {dependency_type, "TypeName", 1, Format::Text, false},
    {dependency_type, "AssemblyName", 2, Format::Text, false},
    {dependency_type, "Condition", 3, Format::Text, true},
    {dependency_type, "MemberTypes", 4, Format::MemberTypes, false},
    {dependency_type, "Type", 5, Format::RuntimeType, false},
    {members_type, "Members", 0, Format::Names, false},
    {when_type, "Members", 0, Format::Names, false},
    {when_type, "ReturnValue", 1, Format::Boolean, false},
    {syntax_type, "Syntax", 0, Format::Text, false},
    {platform_type, "PlatformName", 0, Format::Text, false},
    {obsoleted_type, "Message", 1, Format::Text, false},
    {obsoleted_type, "Url", 2, Format::Text, true},
    {unsupported_type, "Message", 1, Format::Text, false},
    {event_type, "EventId", 0, Format::Integer, false},
    {event_type, "Level", 1, Format::Enum, true, "EventLevel"},
    {event_type, "Keywords", 2, Format::Enum, true, "EventKeywords"},
    {event_type, "Opcode", 3, Format::Enum, true, "EventOpcode"},
    {event_type, "Task", 4, Format::Enum, true, "EventTask"},
    {event_type, "Channel", 5, Format::Enum, true, "EventChannel"},
    {event_type, "Version", 6, Format::Byte, true},
    {event_type, "Message", 7, Format::Text, true},
    {event_type, "Tags", 8, Format::Enum, true, "EventTags"},
    {event_type, "ActivityOptions", 9, Format::Enum, true, "EventActivityOptions"},
    {field_type, "Format", 0, Format::Enum, true, "EventFieldFormat"},
    {field_type, "Tags", 1, Format::Enum, true, "EventFieldTags"},
    {debug_type, "DebuggingFlags", 0, Format::Modes, false},
    {debug_type, "IsJITTrackingEnabled", 1, Format::Boolean, false},
    {debug_type, "IsJITOptimizerDisabled", 2, Format::Boolean, false},
    {display_type, "Value", 0, Format::Text, false},
    {display_type, "Name", 1, Format::Text, true},
    {display_type, "Type", 2, Format::Text, true},
    {display_type, "TargetTypeName", 3, Format::Text, true},
    {proxy_type, "ProxyTypeName", 0, Format::Text, false},
    {proxy_type, "TargetTypeName", 1, Format::Text, true},
    {visual_type, "VisualizerTypeName", 0, Format::Text, false},
    {visual_type, "VisualizerObjectSourceTypeName", 1, Format::Text, false},
    {visual_type, "Description", 2, Format::Text, true},
    {visual_type, "TargetTypeName", 3, Format::Text, true},
    {option_type, "Category", 0, Format::Text, false},
    {option_type, "Setting", 1, Format::Text, false},
    {option_type, "Enabled", 2, Format::Boolean, false},
    {option_type, "Value", 3, Format::Text, false},
};

inline bool member_types(Shape& shape) {
    return shape.take({0x11}) && shape.runtime("DynamicallyAccessedMemberTypes", "System.Diagnostics.CodeAnalysis");
}

inline bool dependency_ctor(Shape shape, Signature& ctor) {
    constexpr Type text{Kind::String};
    if (shape.end({0x20, 1, 1, 14})) {
        ctor.parameters = {text};
        return true;
    }
    const bool by_name = shape.take({0x20, 3, 1});
    if (!by_name && !shape.take({0x20, 2, 1})) return false;
    const bool flags = !shape.take({14});
    if (flags && !member_types(shape)) return false;
    const auto member = flags ? Type{Kind::I32} : text;
    if (by_name) {
        if (!shape.end({14, 14})) return false;
        ctor.parameters = {member, text, text};
    } else {
        if (!shape.take({0x12}) || !shape.runtime("Type") || !shape.end()) return false;
        ctor.parameters = {member, {Kind::RuntimeType}};
    }
    return true;
}

inline bool bind(const BindingRequest& request, Type type, Call& result) {
    constexpr Type text{Kind::String}, integer{Kind::I32};
    auto shape = request.shape;
    if (request.name == ".ctor") {
        Signature ctor{{}, {}, true};
        if (type == dependency_type) {
            if (!dependency_ctor(shape, ctor)) return false;
        } else if (type == members_type || type == when_type) {
            if (type == when_type) {
                if (!shape.take({0x20, 2, 1, 2})) return false;
                ctor.parameters.push_back(integer);
            } else if (!shape.take({0x20, 1, 1})) return false;
            if (shape.end({14})) ctor.parameters.push_back(text);
            else if (shape.end({0x1d, 14})) ctor.parameters.push_back({Kind::StringArray});
            else return false;
        } else if ((type == syntax_type || platform_base(platform_type, type)) && shape.end({0x20, 1, 1, 14})) {
            ctor.parameters = {text};
        } else if ((type == obsoleted_type || type == unsupported_type) && shape.end({0x20, 2, 1, 14, 14})) {
            ctor.parameters = {text, text};
        } else if (type == field_type && shape.end({0x20, 0, 1})) {
            // Default constructor.
        } else if (type == event_type && shape.end({0x20, 1, 1, 8})) ctor.parameters = {integer};
        else if (type == debug_type && shape.end({0x20, 2, 1, 2, 2})) ctor.parameters = {integer, integer};
        else if (type == debug_type && shape.take({0x20, 1, 1}) && modes(request.module, shape)) ctor.parameters = {integer};
        else if (type == option_type && shape.end({0x20, 3, 1, 14, 14, 2})) ctor.parameters = {text, text, integer};
        else if (type == option_type && shape.end({0x20, 3, 1, 14, 14, 14})) ctor.parameters = {text, text, text};
        else if (type == visual_type && shape.end({0x20, 2, 1, 14, 14})) ctor.parameters = {text, text};
        else if ((type == visual_type || type == proxy_type || type == display_type) &&
                 shape.end({0x20, 1, 1, 14})) ctor.parameters = {text};
        else return false;
        result = {ctor, type, request.token, Builtin::ProcessStart, 0};
        return true;
    }
    const auto setter = request.name.substr(0, 4) == "set_";
    if (!setter && request.name.substr(0, 4) != "get_") return false;
    if (!(setter ? shape.take({0x20, 1, 1}) : shape.take({0x20, 0}))) return false;
    for (uint32_t i = 0; i < std::size(properties); ++i) {
        const auto& prop = properties[i];
        if (prop.type != type || prop.name != request.name.substr(4) || (setter && !prop.writable)) continue;
        Type value = integer;
        switch (prop.format) {
        case Format::Integer: if (!shape.end({8})) return false; break;
        case Format::Boolean: if (!shape.end({2})) return false; break;
        case Format::Byte: if (!shape.end({5})) return false; break;
        case Format::Text:
            if (!shape.end({14})) return false;
            value = text;
            break;
        case Format::Names:
            if (!shape.end({0x1d, 14})) return false;
            value = {Kind::StringArray};
            break;
        case Format::MemberTypes:
            if (!member_types(shape) || !shape.end()) return false;
            break;
        case Format::RuntimeType:
            if (!shape.take({0x12}) || !shape.runtime("Type") || !shape.end()) return false;
            value = {Kind::RuntimeType};
            break;
        case Format::Modes: if (!modes(request.module, shape)) return false; break;
        case Format::Enum: {
            uint32_t token = 0;
            if (!shape.take({0x11}) || !shape.type_ref(token) || !shape.end() ||
                !assembly_type_ref(request.module, token & 0xffffffu, prop.enum_name,
                                   "System.Diagnostics.Tracing", tracing)) return false;
            if (prop.enum_name == "EventKeywords") value = {Kind::I64};
            break;
        }
        }
        result = {setter ? Signature{{}, {value}, true} : Signature{value, {}, true},
                  type, request.token, Builtin::ProcessStart, i + 1};
        return true;
    }
    return false;
}

class Records {
    struct Entry {
        Type owner;
        std::array<uint64_t, 10> slots{};
    };
    std::vector<Entry> entries_;
public:
    uint64_t invoke(const Call& call, uint32_t receiver, uint64_t first, uint32_t second,
                    uint32_t third, StringPool& strings) {
        if (!call.id) {
            if (entries_.size() >= 4096) throw StorageError{7, "diagnostic attribute budget exhausted"};
            Entry entry{};
            entry.owner = call.owner;
            auto& slots = entry.slots;
            slots[0] = first;
            slots[1] = second;
            if (entry.owner == dependency_type) {
                if (call.signature.parameters.front().kind == Kind::I32) {
                    slots[4] = first;
                    slots[0] = 0;
                }
                if (call.signature.parameters.size() == 2) {
                    slots[5] = second;
                    slots[1] = 0;
                } else slots[2] = third;
            } else if (entry.owner == members_type || entry.owner == when_type) {
                // The params overload retains the array, the single-name overload allocates one.
                const bool conditional = entry.owner == when_type;
                const auto names = conditional ? second : static_cast<uint32_t>(first);
                slots[1] = conditional ? first & 0xffu : 0;
                if (call.signature.parameters.back().kind == Kind::StringArray) slots[0] = names;
                else {
                    const auto array = strings.new_array(1);
                    strings.set_element(array, 0, names);
                    slots[0] = array;
                }
            } else if (entry.owner == event_type) {
                slots[1] = 4; // EventLevel.Informational
            } else if (entry.owner == debug_type) {
                if (call.signature.parameters.size() == 2) {
                    slots[0] = ((first & 0xffu) ? 1u : 0u) | ((second & 0xffu) ? 256u : 0u);
                }
                slots[1] = slots[0] & 1u;
                slots[2] = (slots[0] >> 8) & 1u;
            } else if (entry.owner == display_type) {
                const auto empty = strings.create(u"");
                if (!first) slots[0] = empty;
                slots[1] = empty;
                slots[2] = empty;
            } else if (entry.owner == option_type) {
                if (call.signature.parameters.back().kind == Kind::String) slots[3] = third;
                else slots[2] = third & 0xffu;
            }
            entries_.push_back(entry);
            return entries_.size();
        }
        if (!receiver) throw StorageError{6, "System.NullReferenceException"};
        if (receiver > entries_.size() || call.id > std::size(properties))
            throw StorageError{3, "invalid diagnostic attribute slot"};
        auto& entry = entries_[receiver - 1];
        const auto& property = properties[call.id - 1];
        if (property.type != call.owner ||
            (call.owner != entry.owner && !platform_base(call.owner, entry.owner)))
            throw StorageError{3, "invalid diagnostic attribute owner"};
        auto& slot = entry.slots[property.slot];
        if (call.signature.parameters.empty()) return slot;
        if (!property.writable) throw StorageError{3, "read-only diagnostic attribute property"};
        slot = property.format == Format::Byte || property.enum_name == "EventChannel" ? first & 0xffu : first;
        return 0;
    }
};

}  // namespace novaclr::vm::typed::diagnostics::attributes

#endif
