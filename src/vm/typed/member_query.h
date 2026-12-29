#ifndef NOVACLR_VM_TYPED_MEMBER_QUERY_H
#define NOVACLR_VM_TYPED_MEMBER_QUERY_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::member_query {

constexpr Type field{Kind::FieldInfo}, method{Kind::MethodInfo}, property{Kind::ReflectedProperty};
constexpr Type event{Kind::ReflectedEvent}, ctor{Kind::ReflectedCtor}, type{Kind::RuntimeType};
constexpr Type parameter_info{Kind::ReflectedParameter};
constexpr Type integer{Kind::I32}, text{Kind::String};
constexpr std::string_view reflection = "System.Reflection";
constexpr Type array(Type item) {
    return item.kind == Kind::FieldInfo ? Type{Kind::FieldInfoArray} :
        Type{Kind::MemberArray, static_cast<uint32_t>(item.kind)};
}
inline Type element(Type value) {
    for (auto t : {type, method, ctor, event, property, parameter_info, Type{Kind::RuntimeModule}})
        if (array(t) == value) return t;
    return {};
}
inline bool member(Type t) {
    return t == field || t == method || t == ctor || t == property || t == event;
}
inline bool local(Type t) {
    return t == property || t == event || t == ctor || t == parameter_info || element(t).kind != Kind::Void;
}
struct Category {
    Type item;
    std::string_view name, one, many, runtime;
};
inline constexpr Category categories[] = {
    {field, "FieldInfo", "GetField", "GetFields", "GetRuntimeField"},
    {method, "MethodInfo", "GetMethod", "GetMethods", ""},
    {ctor, "ConstructorInfo", "", "GetConstructors", ""},
    {property, "PropertyInfo", "GetProperty", "GetProperties", "GetRuntimeProperty"},
    {event, "EventInfo", "GetEvent", "GetEvents", "GetRuntimeEvent"},
    {type, "Type", "GetNestedType", "GetNestedTypes", ""},
};

enum class Op : uint32_t {
    One = 0x400, Many, Types, ExportedTypes, Interfaces, Interface, Equal, NotEqual,
    MemberType, Attributes, Special, ValueType, Read, Write, Public, Private, Family, Assembly,
    FamilyAssembly, FamilyOrAssembly, NonSerialized, Pinvoke, Critical, SafeCritical, Transparent,
    Getter, Setter, Adder, Remover, Raiser, Accessors, RuntimeOne, Initializer, ResolveField, ResolveMethod,
    TypeInfo, AsType, Assignable, Declared, Multicast, OtherMethods, BaseDefinition, Modules, References, CurrentMethod
};
inline bool accepts(uint32_t id) { return id >= static_cast<uint32_t>(Op::One) && id <= static_cast<uint32_t>(Op::CurrentMethod) + 64; }

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || (request.parent & 7u) != 1 ||
        request.forwarding_exception || request.int_comparer) return false;
    constexpr std::string_view facade =
        "System.Reflection.TypeExtensions, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    const auto rid = request.parent >> 3;
    const bool runtime = request.runtime_owner("RuntimeReflectionExtensions", reflection);
    const bool extension = runtime || assembly_type_ref(request.module, rid, "TypeExtensions", reflection, facade);
    const bool is_type = request.runtime_owner("Type");
    const bool module = request.runtime_owner("Module", reflection);
    const bool assembly = request.runtime_owner("Assembly", reflection);
    const auto name = request.name;
    auto sig = request.shape;
    const auto add = [&](Op op, Type owner, Type output, std::initializer_list<Type> inputs = {}) {
        result = {{output, inputs, owner.kind != Kind::Void}, owner, request.token,
                  Builtin::ImageQuery, static_cast<uint32_t>(op)};
        return true;
    };
    if (request.runtime_owner("MethodBase", reflection) && name == "GetCurrentMethod")
        return sig.take({0, 0, 0x12}) && sig.runtime("MethodBase", reflection) && sig.end() &&
               add(Op::CurrentMethod, {}, {Kind::ExceptionMethod});
    if (request.runtime_owner("IntrospectionExtensions", reflection) && name == "GetTypeInfo")
        return sig.take({0, 1, 0x12}) && sig.runtime("TypeInfo", reflection) && sig.take({0x12}) &&
               sig.runtime("Type") && sig.end() && add(Op::TypeInfo, {}, type, {type});
    if (request.runtime_owner("TypeInfo", reflection)) {
        if (name == "AsType") return sig.take({0x20, 0, 0x12}) && sig.runtime("Type") && sig.end() &&
               add(Op::AsType, type, type);
        if (name == "IsAssignableFrom")
            return sig.take({0x20, 1, 2, 0x12}) && sig.runtime("TypeInfo", reflection) && sig.end() &&
                   add(Op::Assignable, type, integer, {type});
        if (!sig.take({0x20, 1, 0x12})) return false;
        if (name == "GetDeclaredNestedType")
            return sig.runtime("TypeInfo", reflection) && sig.end({14}) && add(Op::Declared, type, type, {text});
        for (const auto& c : categories) {
            if (c.item == type || c.item == ctor || name.substr(0, 11) != "GetDeclared" ||
                name.substr(11) != c.one.substr(3)) continue;
            return sig.runtime(c.name, reflection) && sig.end({14}) && add(Op::Declared, type, c.item, {text});
        }
        return false;
    }
    if (extension && !runtime && name == "IsAssignableFrom")
        return sig.take({0, 2, 2, 0x12}) && sig.runtime("Type") && sig.take({0x12}) && sig.runtime("Type") &&
               sig.end() && add(Op::Assignable, {}, integer, {type, type});
    if (runtime && name == "GetRuntimeBaseDefinition")
        return sig.take({0, 1, 0x12}) && sig.runtime("MethodInfo", reflection) && sig.take({0x12}) &&
               sig.runtime("MethodInfo", reflection) && sig.end() && add(Op::BaseDefinition, {}, method, {method});
    if (module || assembly) {
        const Type owner = module ? Type{Kind::RuntimeModule} : Type{Kind::AssemblyContext, 0x01000000u | rid};
        if (assembly && name == "GetReferencedAssemblies") {
            uint32_t element_token = 0;
            return sig.take({0x20, 0, 0x1d, 0x12}) && sig.runtime("AssemblyName", reflection, &element_token) &&
                   sig.end() && add(Op::References, owner, {Kind::AssemblyArray, element_token});
        }
        if (assembly && (name == "GetModules" || name == "GetLoadedModules")) {
            for (uint8_t argc = 0; argc < 2; ++argc) {
                auto shape = sig;
                if (!shape.take({0x20, argc, 0x1d, 0x12}) || !shape.runtime("Module", reflection) ||
                    (argc && !shape.take({2})) || !shape.end()) continue;
                const auto output = array({Kind::RuntimeModule});
                return argc ? add(Op::Modules, owner, output, {integer}) : add(Op::Modules, owner, output);
            }
            return false;
        }
        if (name == "GetTypes" || (assembly && name == "GetExportedTypes")) {
            return sig.take({0x20, 0, 0x1d, 0x12}) && sig.runtime("Type") && sig.end() &&
                add(name == "GetTypes" ? Op::Types : Op::ExportedTypes, owner, array(type));
        }
        if (module && (name == "ResolveField" || name == "ResolveMethod")) {
            const bool f = name == "ResolveField";
            return sig.take({0x20, 1, 0x12}) && sig.runtime(f ? "FieldInfo" : "MethodBase", reflection) &&
                sig.end({8}) && add(f ? Op::ResolveField : Op::ResolveMethod, owner,
                                    f ? field : Type{Kind::ExceptionMethod}, {integer});
        }
        if (!module) return false;
    }
    if (is_type || extension || module) {
        if (is_type && name == "get_TypeInitializer")
            return sig.take({0x20, 0, 0x12}) && sig.runtime("ConstructorInfo", reflection) && sig.end() &&
                   add(Op::Initializer, type, ctor);
        if (is_type && name == "GetInterface") {
            auto simple = sig;
            if (simple.take({0x20, 1, 0x12}) && simple.runtime("Type") && simple.end({14}))
                return add(Op::Interface, type, type, {text});
            return sig.take({0x20, 2, 0x12}) && sig.runtime("Type") && sig.end({14, 2}) &&
                   add(Op::Interface, type, type, {text, integer});
        }
        const Type owner = extension ? Type{} : module ? Type{Kind::RuntimeModule} : type;
        const auto first = static_cast<uint8_t>(extension ? 0 : 0x20);
        if (name == "GetInterfaces" && !module && !runtime) {
            return sig.take({first, static_cast<uint8_t>(extension), 0x1d, 0x12}) && sig.runtime("Type") &&
                   (!extension || (sig.take({0x12}) && sig.runtime("Type"))) && sig.end() &&
                   (extension ? add(Op::Interfaces, {}, array(type), {type}) : add(Op::Interfaces, owner, array(type)));
        }
        for (const auto& c : categories) {
            if (module && c.item != field && c.item != method) continue;
            const bool many = name == c.many && !runtime;
            if (name.empty() || (!many && name != (runtime ? c.runtime : c.one))) continue;
            if (is_type && c.item == type && !many) return false; // already bound by image_query
            for (uint8_t flags = 0; flags <= 1; ++flags) {
                if (runtime && flags) continue;
                if (is_type && c.item == field && !many && !flags) continue; // existing literal catalog path
                auto shape = sig;
                const auto arity = static_cast<uint8_t>(extension + !many + flags);
                if (!shape.take({first, arity}) || (many && !shape.take({0x1d})) || !shape.take({0x12}) ||
                    !shape.runtime(c.name, c.item == type ? "System" : reflection) ||
                    (extension && (!shape.take({0x12}) || !shape.runtime("Type"))) ||
                    (!many && !shape.take({14})) ||
                    (flags && (!shape.take({0x11}) || !shape.runtime("BindingFlags", reflection))) || !shape.end()) continue;
                const auto output = many ? array(c.item) : c.item;
                const auto op = many ? Op::Many : runtime ? Op::RuntimeOne : Op::One;
                if (extension) {
                    if (many) return flags ? add(op, {}, output, {type, integer}) : add(op, {}, output, {type});
                    return flags ? add(op, {}, output, {type, text, integer}) : add(op, {}, output, {type, text});
                }
                if (many) return flags ? add(op, owner, output, {integer}) : add(op, owner, output);
                return flags ? add(op, owner, output, {text, integer}) : add(op, owner, output, {text});
            }
            return false;
        }
        return false;
    }
    for (const auto& c : categories) {
        const auto owner = c.item;
        if (owner == type || !request.runtime_owner(c.name, reflection)) continue;
        if (name == "op_Equality" || name == "op_Inequality") {
            return sig.take({0, 2, 2, 0x12}) && sig.runtime(c.name, reflection) && sig.take({0x12}) &&
                sig.runtime(c.name, reflection) && sig.end() &&
                add(name == "op_Equality" ? Op::Equal : Op::NotEqual, {}, integer, {owner, owner});
        }
        const auto flag = [&](Op op) { return sig.end({0x20, 0, 2}) && add(op, owner, integer); };
        if (name == "get_MemberType")
            return sig.take({0x20, 0, 0x11}) && sig.runtime("MemberTypes", reflection) && sig.end() &&
                   add(Op::MemberType, owner, integer);
        if (owner == ctor) return false;
        if ((owner == method && name == "get_ReturnType") || (owner == field && name == "get_FieldType") ||
            (owner == property && name == "get_PropertyType") || (owner == event && name == "get_EventHandlerType"))
            return sig.take({0x20, 0, 0x12}) && sig.runtime("Type") && sig.end() && add(Op::ValueType, owner, type);
        if (owner == method) {
            return name == "GetBaseDefinition" && sig.take({0x20, 0, 0x12}) &&
                   sig.runtime("MethodInfo", reflection) && sig.end() && add(Op::BaseDefinition, owner, method);
        }
        if (owner == event && name == "get_IsMulticast") return flag(Op::Multicast);
        if (owner == event && name == "GetOtherMethods") {
            for (uint8_t argc = 0; argc < 2; ++argc) {
                auto shape = sig;
                if (!shape.take({0x20, argc, 0x1d, 0x12}) || !shape.runtime("MethodInfo", reflection) ||
                    (argc && !shape.take({2})) || !shape.end()) continue;
                return argc ? add(Op::OtherMethods, owner, array(method), {integer}) :
                              add(Op::OtherMethods, owner, array(method));
            }
            return false;
        }
        if (name == "get_IsSpecialName") return flag(Op::Special);
        if (owner == field) {
            if (name == "get_IsPublic") return flag(Op::Public);
            if (name == "get_IsPrivate") return flag(Op::Private);
            if (name == "get_IsFamily") return flag(Op::Family);
            if (name == "get_IsAssembly") return flag(Op::Assembly);
            if (name == "get_IsFamilyAndAssembly") return flag(Op::FamilyAssembly);
            if (name == "get_IsFamilyOrAssembly") return flag(Op::FamilyOrAssembly);
            if (name == "get_IsNotSerialized") return flag(Op::NonSerialized);
            if (name == "get_IsPinvokeImpl") return flag(Op::Pinvoke);
            if (name == "get_IsSecurityCritical") return flag(Op::Critical);
            if (name == "get_IsSecuritySafeCritical") return flag(Op::SafeCritical);
            if (name == "get_IsSecurityTransparent") return flag(Op::Transparent);
            return false;
        }
        if (name == "get_Attributes")
            return sig.take({0x20, 0, 0x11}) && sig.runtime(owner == property ? "PropertyAttributes" :
                "EventAttributes", reflection) && sig.end() && add(Op::Attributes, owner, integer);
        if (owner == property && name == "get_CanRead") return flag(Op::Read);
        if (owner == property && name == "get_CanWrite") return flag(Op::Write);
        const bool accessors = name == "GetAccessors" && owner == property;
        const bool getter = name == "get_GetMethod" || name == "GetGetMethod";
        const bool setter = name == "get_SetMethod" || name == "GetSetMethod";
        const bool adder = name == "get_AddMethod" || name == "GetAddMethod";
        const bool remover = name == "get_RemoveMethod" || name == "GetRemoveMethod";
        const bool raiser = name == "get_RaiseMethod" || name == "GetRaiseMethod";
        if (owner == property ? !(accessors || getter || setter) : !(adder || remover || raiser)) return false;
        const auto op = accessors ? Op::Accessors : getter ? Op::Getter : setter ? Op::Setter :
                        adder ? Op::Adder : remover ? Op::Remover : Op::Raiser;
        const auto output = accessors ? array(method) : method;
        const bool non_public = name.substr(0, 4) == "get_";
        for (uint8_t argc = 0; argc <= (non_public ? 0 : 1); ++argc) {
            auto shape = sig;
            if (!shape.take({0x20, argc}) || (accessors && !shape.take({0x1d})) ||
                !shape.take({0x12}) || !shape.runtime("MethodInfo", reflection) ||
                (argc && !shape.take({2})) || !shape.end()) continue;
            if (argc) return add(op, owner, output, {integer});
            const auto selected = non_public ? static_cast<Op>(static_cast<uint32_t>(op) + 64) : op;
            return add(selected, owner, output);
        }
        return false;
    }
    return false;
}

}  // namespace novaclr::vm::typed::member_query
#endif
