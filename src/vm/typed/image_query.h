#ifndef NOVACLR_VM_TYPED_IMAGE_QUERY_H
#define NOVACLR_VM_TYPED_IMAGE_QUERY_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/reflection_property.h"

namespace novaclr::vm::typed::image_query {

enum class Op : uint32_t {
    AssemblyOfType, StaticAssemblyOfType, QualifiedName, Qualify, Nested,
    FindInType, FindInAssembly, FindInModule, ResolveType, ResolveString,
    ManifestModule, FindModule, ModuleAssembly, ModuleName, ModuleId,
    ModuleEqual, ModuleNotEqual, ModuleToken, StreamVersion, IsResource,
    FullyTrusted, GlobalCache, ReflectionOnly, HostContext, SecurityRules,
    RuntimeVersion, ResourceNames, GenericPosition, GenericFlags, UnsupportedLegacy,
    CallingAssembly, MakeArray, ArrayRank, ModuleScopeName,
};

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || (request.parent & 7u) != 1) return false;
    constexpr auto reflection = "System.Reflection";
    const bool type = request.runtime_owner("Type");
    const bool assembly = request.runtime_owner("Assembly", reflection);
    const bool module = request.runtime_owner("Module", reflection);
    const auto name = request.name;
    auto sig = request.shape;
    constexpr Type reflected{Kind::RuntimeType}, unit{Kind::RuntimeModule};
    constexpr Type integer{Kind::I32}, text{Kind::String};
    if (!type && !assembly && !module) {
        if (!request.runtime_owner("MemberInfo", reflection)) return false;
        if (name == "HasSameMetadataDefinitionAs") {
            if (!sig.take({0x20, 1, 2, 0x12}) || !sig.runtime("MemberInfo", reflection) || !sig.end()) return false;
            result = {{integer, {reflected}, true}, {Kind::ExceptionMethod}, request.token,
                      Builtin::TypeProperty, static_cast<uint32_t>(properties::Id::SameDefinition)};
            return true;
        }
        if (name == "op_Equality" || name == "op_Inequality") {
            if (!sig.take({0, 2, 2, 0x12}) || !sig.runtime("MemberInfo", reflection) ||
                !sig.take({0x12}) || !sig.runtime("MemberInfo", reflection) || !sig.end()) return false;
            const auto op = name == "op_Equality" ? properties::Id::MemberEqual : properties::Id::MemberNotEqual;
            result = {{integer, {reflected, reflected}, false}, {}, request.token, Builtin::TypeProperty,
                      static_cast<uint32_t>(op)};
            return true;
        }
        if (name != "get_Module" || !sig.take({0x20, 0, 0x12}) ||
            !sig.runtime("Module", reflection) || !sig.end()) return false;
        result = {{unit, {}, true}, {Kind::ExceptionMethod}, request.token, Builtin::TypeProperty,
                  static_cast<uint32_t>(properties::Id::MemberModule)};
        return true;
    }
    const Type owner = type ? reflected : module ? unit :
                       Type{Kind::AssemblyContext, 0x01000000u | (request.parent >> 3)};
    const auto add = [&](Op op, Type output, std::initializer_list<Type> inputs = {}, bool instance = true) {
        result = {{output, inputs, instance}, instance ? owner : Type{}, request.token,
                  Builtin::ImageQuery, static_cast<uint32_t>(op)};
        return true;
    };
    if (name == "GetType") {
        const auto op = type ? Op::FindInType : assembly ? Op::FindInAssembly : Op::FindInModule;
        if (!sig.take({static_cast<uint8_t>(type ? 0 : 0x20)})) return false;
        for (uint8_t arity = 1; arity <= 3; ++arity) {
            auto shape = sig;
            if (!shape.take({arity, 0x12}) || !shape.runtime("Type")) continue;
            if (arity == 1 && shape.end({0x0e})) return add(op, reflected, {text}, !type);
            if (arity == 2 && shape.end({0x0e, 2})) return add(op, reflected, {text, integer}, !type);
            if (arity == 3 && shape.end({0x0e, 2, 2})) return add(op, reflected, {text, integer, integer}, !type);
        }
        return false;
    }
    if (type || module) {
        if (name == "get_Assembly") {
            uint32_t token = 0;
            return sig.take({0x20, 0, 0x12}) && sig.runtime("Assembly", reflection, &token) && sig.end() &&
                   add(type ? Op::AssemblyOfType : Op::ModuleAssembly, {Kind::AssemblyContext, token});
        }
    }
    if (type) {
        if (name == "GetArrayRank" && sig.end({0x20, 0, 8})) return add(Op::ArrayRank, integer);
        if (name == "MakeArrayType" && sig.take({0x20, 0, 0x12}) && sig.runtime("Type") && sig.end())
            return add(Op::MakeArray, reflected);
        if (name == "get_AssemblyQualifiedName" && sig.end({0x20, 0, 0x0e})) return add(Op::QualifiedName, text);
        if (name == "get_GenericParameterPosition" && sig.end({0x20, 0, 8})) return add(Op::GenericPosition, integer);
        if (name == "get_GenericParameterAttributes" && sig.take({0x20, 0, 0x11}) &&
            sig.runtime("GenericParameterAttributes", reflection) && sig.end()) return add(Op::GenericFlags, integer);
        if (name == "GetNestedType") {
            auto one = sig;
            if (one.take({0x20, 1, 0x12}) && one.runtime("Type") && one.end({0x0e}))
                return add(Op::Nested, reflected, {text});
            return sig.take({0x20, 2, 0x12}) && sig.runtime("Type") && sig.take({0x0e, 0x11}) &&
                   sig.runtime("BindingFlags", reflection) && sig.end() && add(Op::Nested, reflected, {text, integer});
        }
        return name == "ReflectionOnlyGetType" && sig.take({0, 3, 0x12}) && sig.runtime("Type") &&
               sig.end({0x0e, 2, 2}) && add(Op::UnsupportedLegacy, reflected, {text, integer, integer}, false);
    }
    if (assembly) {
        if (name == "GetCallingAssembly") {
            uint32_t token = 0;
            return sig.take({0, 0, 0x12}) && sig.runtime("Assembly", reflection, &token) &&
                   token == owner.token && sig.end() && add(Op::CallingAssembly, owner, {}, false);
        }
        if (name == "GetAssembly") {
            uint32_t token = 0;
            return sig.take({0, 1, 0x12}) && sig.runtime("Assembly", reflection, &token) && token == owner.token &&
                   sig.take({0x12}) && sig.runtime("Type") && sig.end() &&
                   add(Op::StaticAssemblyOfType, owner, {reflected}, false);
        }
        if (name == "CreateQualifiedName" && sig.end({0, 2, 0x0e, 0x0e, 0x0e}))
            return add(Op::Qualify, text, {text, text}, false);
        if (name == "get_ManifestModule" && sig.take({0x20, 0, 0x12}) &&
            sig.runtime("Module", reflection) && sig.end()) return add(Op::ManifestModule, unit);
        if (name == "GetModule" && sig.take({0x20, 1, 0x12}) &&
            sig.runtime("Module", reflection) && sig.end({0x0e})) return add(Op::FindModule, unit, {text});
        if (name == "GetManifestResourceNames" && sig.end({0x20, 0, 0x1d, 0x0e}))
            return add(Op::ResourceNames, {Kind::StringArray});
        if (name == "get_ImageRuntimeVersion" && sig.end({0x20, 0, 0x0e})) return add(Op::RuntimeVersion, text);
        if (name == "get_HostContext" && sig.end({0x20, 0, 10})) return add(Op::HostContext, {Kind::I64});
        if (name == "get_SecurityRuleSet" && sig.take({0x20, 0, 0x11}) &&
            sig.runtime("SecurityRuleSet", "System.Security") && sig.end()) return add(Op::SecurityRules, integer);
        if (sig.end({0x20, 0, 2})) {
            if (name == "get_IsFullyTrusted") return add(Op::FullyTrusted, integer);
            if (name == "get_ReflectionOnly") return add(Op::ReflectionOnly, integer);
            if (name == "get_GlobalAssemblyCache") return add(Op::GlobalCache, integer);
        }
        if (name == "ReflectionOnlyLoad" || name == "ReflectionOnlyLoadFrom") {
            uint32_t token = 0;
            if (!sig.take({0, 1, 0x12}) || !sig.runtime("Assembly", reflection, &token) ||
                token != owner.token) return false;
            if (sig.end({0x0e})) return add(Op::UnsupportedLegacy, owner, {text}, false);
            return name == "ReflectionOnlyLoad" && sig.end({0x1d, 5}) &&
                   add(Op::UnsupportedLegacy, owner, {{Kind::ByteArray}}, false);
        }
        return false;
    }
    if (name == "ResolveType") {
        auto one = sig;
        if (one.take({0x20, 1, 0x12}) && one.runtime("Type") && one.end({8}))
            return add(Op::ResolveType, reflected, {integer});
        // Generic type and method contexts are unsupported. Permit null arrays
        // only, matching the independently verified single-token overload.
        return sig.take({0x20, 3, 0x12}) && sig.runtime("Type") &&
               sig.take({8, 0x1d, 0x12}) && sig.runtime("Type") &&
               sig.take({0x1d, 0x12}) && sig.runtime("Type") && sig.end() &&
               add(Op::ResolveType, reflected, {integer, {Kind::Null}, {Kind::Null}});
    }
    if (name == "ResolveString" && sig.end({0x20, 1, 0x0e, 8})) return add(Op::ResolveString, text, {integer});
    if ((name == "get_Name" || name == "get_ScopeName") && sig.end({0x20, 0, 0x0e}))
        return add(name == "get_Name" ? Op::ModuleName : Op::ModuleScopeName, text);
    if (name == "get_ModuleVersionId" && sig.take({0x20, 0, 0x11}) && sig.runtime("Guid") && sig.end())
        return add(Op::ModuleId, {Kind::GuidValue});
    if (name == "get_MetadataToken" && sig.end({0x20, 0, 8})) return add(Op::ModuleToken, integer);
    if (name == "get_MDStreamVersion" && sig.end({0x20, 0, 8})) return add(Op::StreamVersion, integer);
    if (name == "IsResource" && sig.end({0x20, 0, 2})) return add(Op::IsResource, integer);
    if (name == "op_Equality" || name == "op_Inequality") {
        return sig.take({0, 2, 2, 0x12}) && sig.runtime("Module", reflection) &&
               sig.take({0x12}) && sig.runtime("Module", reflection) && sig.end() &&
               add(name == "op_Equality" ? Op::ModuleEqual : Op::ModuleNotEqual, integer, {unit, unit}, false);
    }
    return false;
}

}  // namespace novaclr::vm::typed::image_query

#endif
