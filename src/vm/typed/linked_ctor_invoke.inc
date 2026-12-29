#include "vm/typed/linked_ctor_invoke.h"

#include "metadata/field_data.h"
#include "metadata/type_spec.h"
#include "metadata/user_string.h"
#include "vm/typed/linked_resource.h"
#include "vm/typed/member_query.h"
#include "vm/typed/storage.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {
namespace ctor_invoke_detail {
namespace {

constexpr uint32_t rid_mask = 0x00ffffffu;
constexpr uint32_t max_frames = 32;
constexpr uint32_t max_stack = 32;
constexpr uint32_t max_locals = 48;
constexpr uint32_t max_args = 12;
constexpr size_t max_il_bytes = 32768;

void require(bool ok, const char* reason) {
    if (!ok) throw metadata::ParseError{5, 0, reason};
}

std::string full_type_name(const Module& core, uint32_t type_token) {
    const auto& t = core.tables;
    std::vector<std::string> parts;
    uint32_t cur = type_token;
    for (uint32_t depth = 0; depth < 16 && (cur >> 24) == 2; ++depth) {
        const auto row = cur & rid_mask;
        const auto name = std::string(t.string(t.get(2, row, 1)));
        const auto ns = std::string(t.string(t.get(2, row, 2)));
        const auto encl = core.classes.at(cur).enclosing;
        if (encl) {
            parts.push_back(name);
            cur = encl;
        } else {
            parts.push_back(ns.empty() ? name : ns + "." + name);
            break;
        }
    }
    std::reverse(parts.begin(), parts.end());
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) out += '+';
        out += parts[i];
    }
    return out;
}

bool matches_import(const Module& core, const Method& m, std::string_view entry_name) {
    if (m.il_size || !(m.flags & 0x2000u)) return false;
    const auto& t = core.tables;
    const uint32_t key = ((m.token & rid_mask) << 1) | 1u;
    for (uint32_t row = 1; row <= t.count(28); ++row) {
        if (t.get(28, row, 1) != key) continue;
        return t.string(t.get(28, row, 2)) == entry_name;
    }
    return false;
}

bool is_managed_corelib_method(const Method& m) {
    if (!m.il_size) return false;
    const std::string_view type = m.type;
    const std::string_view name = m.name;
    if (type == "System.Activator")
        return name == "CreateInstance" || name == "CreateDefaultInstance";
    if (type == "System.Type")
        return name == "GetConstructor" || name == "GetConstructors" || name == "get_DefaultBinder" ||
               name == "GetTypeFromHandle" || name == "get_IsValueType" || name == "IsValueTypeImpl" ||
               name == "get_IsPrimitive" || name == "get_IsByRef" || name == "get_IsPointer" ||
               name == "get_IsArray" || name == "get_IsInterface" || name == "get_IsAbstract" ||
               name == "get_IsCOMObject" || name == "get_IsEnum" || name == "get_IsByRefLike" ||
               name == "get_IsGenericType" || name == "get_IsGenericParameter" ||
               name == "get_ContainsGenericParameters" || name == "get_HasElementType" ||
               name == "GetRootElementType" || name == "IsSubclassOf" || name == "IsAssignableFrom" ||
               name == "IsAssignableTo" || name == "IsInstanceOfType" || name == "ImplementInterface" ||
               name == "op_Equality" || name == "op_Inequality" || name == "Equals" ||
               name == "GetTypeCode" || name == "GetRuntimeTypeCode" || name == "get_IsFunctionPointer";
    if (type == "System.RuntimeType")
        return name == "GetConstructorImpl" || name == "GetConstructors" || name == "GetConstructorCandidates" ||
               name == "FilterHelper" || name == "FilterApplyConstructorInfo" || name == "FilterApplyMethodBase" ||
               name == "FilterApplyPrefixLookup" || name == "get_Cache" || name == "get_UnderlyingSystemType" ||
               name == "get_TypeHandle" || name == "GetNativeTypeHandle" || name == "GetUnderlyingNativeHandle" ||
               name == "GetCorElementType" || name == "GetUnderlyingCorElementType" ||
               name == "IsValueTypeImpl" || name == "IsPrimitiveImpl" || name == "IsByRefImpl" ||
               name == "IsPointerImpl" || name == "IsArrayImpl" || name == "IsCOMObjectImpl" ||
               name == "HasElementTypeImpl" || name == "GetElementType" || name == "GetAttributeFlagsImpl" ||
               name == "get_IsActualValueType" || name == "get_IsActualInterface" || name == "get_IsActualEnum" ||
               name == "get_IsByRefLike" || name == "get_IsNullableOfT" || name == "get_IsEnum" ||
               name == "get_IsGenericType" || name == "get_IsGenericParameter" ||
               name == "get_ContainsGenericParameters" || name == "get_BaseType" || name == "GetBaseType" ||
               name == "get_FullName" || name == "get_Name" || name == "get_DeclaringType" ||
               name == "IsSubclassOf" || name == "IsAssignableFrom" || name == "IsInstanceOfType" || name == "IsEquivalentTo" ||
               name == "GetTypeCodeImpl" || name == "GetEnumUnderlyingType" || name == "get_IsFunctionPointer" ||
               name == "CreateInstanceDefaultCtor" || name == "CreateInstanceOfT" ||
               name == "CallDefaultStructConstructor" || name == "CreateInstanceCheckThis" ||
               name == "CreateInstanceImpl" || name == "IsGenericCOMObjectImpl" ||
               name == "GetOrCreateCacheEntry" || name == "CheckValue" || name == "TryChangeType" ||
               name == "TryChangeTypeSpecial" || name == "CanValueSpecialCast" ||
               name == "TryGetByRefElementType" || name == "AllocateValueType" ||
               name == "<CreateInstanceImpl>g__CreateInstanceLocal|151_0";
    if (type == "System.RuntimeType+ActivatorCache")
        return name == "Create" || name == ".ctor" || name == "get_CtorIsPublic" ||
               name == "CreateUninitializedObject" || name == "CallRefConstructor" ||
               name == "CallValueConstructor" || name == "InitializeCompositeCache" ||
               name == "GetStorageRef" || name.find("ReturnNull") != std::string_view::npos ||
               name.find("NoopStub") != std::string_view::npos;
    if (type == "System.RuntimeType+IGenericCacheEntry`1")
        return name == "GetOrCreate" || name == "CreateAndCache";
    if (type == "System.RuntimeType+CompositeCacheEntry")
        return name == ".ctor";
    if (type == "System.RuntimeType+RuntimeTypeCache")
        return name == "GetConstructorList" || name == "GetMemberList" || name == "GetMemberCache" ||
               name == "get_GenericCache" || name == "get_TypeCode" || name == "set_TypeCode" ||
               name == "get_IsGlobal" || name == "GetRuntimeType" || name == "GetEnclosingType";
    if (type == "System.RuntimeType+RuntimeTypeCache+MemberInfoCache`1")
        return name == "GetMemberList";
    if (type == "System.RuntimeType+ListBuilder`1")
        return name == ".ctor" || name == "get_Item" || name == "get_Count" || name == "Add" || name == "ToArray";
    if (type == "System.Reflection.ConstructorInfo")
        return name == "Invoke";
    if (type == "System.Reflection.RuntimeConstructorInfo")
        return name == "Invoke" || name == "ComputeAndUpdateInvocationFlags" || name == "ThrowNoInvokeException" ||
               name == "CheckCanCreateInstance" || name == "get_InvocationFlags" || name == "get_Invoker" ||
               name == "get_ArgumentTypes" || name == "get_Signature" ||
               name == "<get_Signature>g__LazyCreateSignature|21_0" || name == "get_BindingFlags" ||
               name == "GetParametersAsSpan" || name == "FetchNonReturnParameters" ||
               name == "get_CallingConvention" || name == "get_Attributes" || name == "get_DeclaringType" ||
               name == "get_Name" || name == "InvokeClassConstructor" ||
               name == "System.IRuntimeMethodInfo.get_Value";
    if (type == "System.Reflection.MethodBase")
        return name == "get_IsStatic" || name == "get_CallingConvention" || name == "GetParametersAsSpan" ||
               name == "HandleTypeMissing" || name == "op_Equality";
    if (type == "System.Reflection.MethodBaseInvoker")
        return name == ".ctor" || name == "ThrowTargetParameterCountException" ||
               name == "InvokeWithNoArgs" || name == "InvokeWithOneArg" || name == "InvokeWithFewArgs" ||
               name == "InvokeDirectByRefWithFewArgs" || name == "InvokeWithManyArgs" ||
               name == "CheckArguments" || name == "TryByRefFastPath" || name == "CopyBack" ||
               name == "InterpretedInvoke_Constructor";
    if (type == "System.Reflection.MethodInvokerCommon")
        return name == "Initialize" || name == "DetermineStrategy_ObjSpanArgs" ||
               name == "DetermineStrategy_RefArgs" || name == "ValidateInvokeTarget";
    if (type == "System.Reflection.InvokeUtils")
        return name == "ConvertOrWiden";
    if (type == "System.Reflection.ParameterInfo" || type == "System.Reflection.RuntimeParameterInfo")
        return name == "get_ParameterType" || name == "get_IsOptional" || name == "get_HasDefaultValue" ||
               name == "get_DefaultValue" || name == "IsDefined";
    if (type == "System.Reflection.SignatureTypeExtensions")
        return name == "MatchesParameterTypeExactly" || name == "MatchesExactly";
    if (type == "System.DefaultBinder")
        return name == ".ctor" || name == "BindToMethod" || name == "SelectMethod" || name == "ExactBinding" ||
               name == "FindMostSpecific" || name == "FindMostSpecificMethod" || name == "FindMostSpecificType" ||
               name == "CompareMethodSig" || name == "FindMostDerivedNewSlotMeth" || name == "GetHierarchyDepth" ||
               name == "CanChangePrimitive" || name == "get_PrimitiveConversions" ||
               name == "CreateParamOrder" || name == "ReorderParams" || name == "ReorderArgumentArray";
    if (type == "System.DefaultBinder+BinderState" || type == "System.Reflection.Binder")
        return name == ".ctor";
    if (type == "System.Signature")
        return name == ".ctor" || name == "Init" || name == "get_Arguments" || name == "get_CallingConvention";
    if (type == "System.RuntimeMethodHandle")
        return name == "InvokeMethod";
    if (type == "System.RuntimeTypeHandle")
        return name == "GetActivationInfo" || name == ".ctor" || name == "get_Value" || name == "ToIntPtr" ||
               name == "CanCastTo" || name == "IsPrimitive" || name == "IsByRef" || name == "IsPointer" ||
               name == "IsFunctionPointer" || name == "HasElementType" || name == "GetElementType" ||
               name == "GetRuntimeType" || name == "GetNativeHandle" || name == "GetRuntimeTypeChecked" ||
               name == "GetRuntimeTypeFromHandle" || name == "IsEquivalentTo" || name == "IsGenericVariable" ||
               name == "IsGenericTypeDefinition";
    if (type == "System.Runtime.CompilerServices.TypeHandle")
        return name == ".ctor" || name == "get_IsTypeDesc" || name == "AsMethodTable" || name == "AsTypeDesc" ||
               name == "CanCastToForReflection" || name == "TryCanCastTo" || name == "CanCastToWorker" ||
               name == "GetCorElementType";
    if (type == "System.Runtime.CompilerServices.MethodTable")
        return name == "get_IsByRefLike" || name == "get_IsNullable" || name == "get_IsPrimitive" || name == "get_IsValueType" ||
               name == "get_IsInterface" || name == "get_HasComponentSize" || name == "get_ContainsGCPointers";
    if (type == "System.Runtime.CompilerServices.RuntimeHelpers")
        return name == "IsPrimitiveType" || name == "CanPrimitiveWiden" || name == "CreateSpan" ||
               name == "GetSpanDataFrom" || name == "GetRawData" || name == "GetUninitializedObject" ||
               name == "RunClassConstructor" || name == "IsKnownConstant";
    if (type == "System.Runtime.CompilerServices.ObjectHandleOnStack" ||
        type == "System.Runtime.CompilerServices.QCallTypeHandle" ||
        type == "System.Runtime.CompilerServices.StringHandleOnStack" ||
        type == "System.RuntimeMethodHandleInternal" ||
        type == "System.RuntimeFieldHandleInternal" ||
        type == "System.Runtime.GCFrameRegistration" ||
        type == "System.ByReference")
        return name == ".ctor" || name == "Create";
    if (type == "System.ReadOnlySpan`1" || type == "System.Span`1")
        return name == ".ctor" || name == "get_Length" || name == "get_IsEmpty" || name == "get_Item" ||
               name == "op_Implicit" || name == "Slice" || name == "CopyTo" || name == "ToArray";
    if (type == "<PrivateImplementationDetails>")
        return name == "InlineArrayAsSpan" || name == "InlineArrayAsReadOnlySpan" ||
               name == "InlineArrayFirstElementRef" || name == "InlineArrayElementRef";
    if (type == "System.Runtime.CompilerServices.CastHelpers")
        return name == "IsInstanceOfAny" || name == "IsInstanceOfAny_NoCacheLookup" ||
               name == "IsInstanceOf_NoCacheLookup";
    if (type == "System.Array")
        return name == "Empty" || name == "Resize" || name == "Clone";
    if (type == "System.Object")
        return name == ".ctor";
    if (type == "System.Runtime.InteropServices.MemoryMarshal")
        return name == "CreateReadOnlySpan" || name == "CreateSpan" || name == "GetReference";
    if (type == "System.Runtime.CompilerServices.Unsafe")
        return name == "IsNullRef";
    if (type == "System.RuntimeFieldHandle")
        return name == "GetRuntimeFieldInfo" || name == "IsNullHandle" || name == "GetRVAFieldInfo";
    if (type == "System.Reflection.RtFieldInfo")
        return name == "System.IRuntimeFieldInfo.get_Value";
    if (type == "System.SR")
        return name.substr(0, 4) == "get_" || name == "Format" || name == "UsingResourceKeys";
    if (type == "System.ThrowHelper")
        return name == "GetAmbiguousMatchException";
    if (type == "System.ArgumentNullException")
        return name == "ThrowIfNull" || name == "Throw" || name == ".ctor";
    if (type == "System.ArgumentException" || type == "System.MissingMethodException" ||
        type == "System.MemberAccessException" || type == "System.MissingMemberException" ||
        type == "System.NotSupportedException" ||
        type == "System.PlatformNotSupportedException" || type == "System.InvalidOperationException" ||
        type == "System.Reflection.TargetInvocationException" ||
        type == "System.Reflection.TargetParameterCountException" ||
        type == "System.Reflection.TargetException" ||
        type == "System.Reflection.AmbiguousMatchException" ||
        type == "System.MethodAccessException" ||
        type == "System.ApplicationException" || type == "System.SystemException" || type == "System.Exception")
        return name == ".ctor" || name == "set_HResult" || name == "get_Message";
    if (type == "System.LocalAppContextSwitches")
        return name == "get_ForceInterpretedInvoke" || name == "get_ForceEmitInvoke" ||
               name == "GetCachedSwitchValue" || name == "GetCachedSwitchValueInternal" ||
               name == "GetSwitchDefaultValue";
    if (type == "System.Runtime.CompilerServices.RuntimeFeature")
        return name == "get_IsDynamicCodeSupported";
    if (type == "System.Runtime.InteropServices.Marshal")
        return name == "get_IsBuiltInComSupported";
    if (type == "System.GC")
        return name == "KeepAlive";
    if (type == "System.Threading.Volatile")
        return name == "Read" || name == "Write";
    return false;
}

}  // namespace
}  // namespace ctor_invoke_detail

struct LinkedCtorInvoke::Graph {
    const Module& core;
    const Method* root = nullptr;
    std::map<std::string, uint32_t> type_by_name;
    std::map<uint32_t, std::string> name_by_type;
    std::map<uint32_t, Function> functions;
    std::map<uint32_t, const Method*> calls;
    std::map<std::pair<uint32_t, uint32_t>, const Method*> site_overrides;
    std::map<uint32_t, uint32_t> method_spec_arg;
    std::map<uint32_t, std::vector<uint8_t>> rva_bytes;
    uint32_t runtime_type_tok = 0;
    uint32_t runtime_ctor_tok = 0;
    uint32_t runtime_param_tok = 0;
    uint32_t default_binder_tok = 0;
    uint32_t activator_cache_tok = 0;
    uint32_t composite_cache_tok = 0;
    uint32_t void_tok = 0;
    uint32_t arg_iterator_tok = 0;
    uint32_t com_object_tok = 0;
    uint32_t value_type_tok = 0;
    uint32_t delegate_tok = 0;
    uint32_t param_array_attr_tok = 0;
    uint32_t type_builder_tok = 0;
    uint32_t object_tok = 0;
    uint32_t string_tok = 0;
    uint32_t enum_tok = 0;
    uint32_t array_tok = 0;
    uint32_t intptr_tok = 0;
    uint32_t exception_tok = 0;
    uint32_t missing_method_tok = 0;
    uint32_t member_access_tok = 0;
    uint32_t method_access_tok = 0;
    uint32_t argument_tok = 0;
    uint32_t not_supported_tok = 0;
    uint32_t platform_not_supported_tok = 0;
    uint32_t target_invocation_tok = 0;
    uint32_t ctor_info_tok = 0;
    uint32_t method_base_tok = 0;
    uint32_t signature_type_tok = 0;
    uint32_t byref_tok = 0;
    uint32_t conversion_enum_tok = 0;
    uint32_t int16_tok = 0;
    std::map<uint32_t, uint32_t> primitive_cor_by_tok;
    std::map<uint32_t, uint32_t> tok_by_primitive_cor;
    size_t bytes = 0;

    Graph(const Module& module, uint32_t entry_token, Entry entry) : core(module) {
        using namespace ctor_invoke_detail;
        // Pin to the exact verified .NET 10.0.14 x64 System.Private.CoreLib image.
        constexpr std::string_view digest = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
        constexpr auto hex = "0123456789abcdef";
        for (size_t i = 0; i < core.image.sha256.size(); ++i) {
            const auto v = core.image.sha256[i];
            require(digest[i * 2] == hex[v >> 4] && digest[i * 2 + 1] == hex[v & 15],
                    "unsupported corelib image for constructor invocation");
        }
        const auto& t = core.tables;
        for (uint32_t rid = 1; rid <= t.count(2); ++rid) {
            const uint32_t tok = 0x02000000u | rid;
            auto name = full_type_name(core, tok);
            type_by_name.emplace(name, tok);
            name_by_type.emplace(tok, std::move(name));
        }
        const auto need_type = [&](const char* name) {
            const auto it = type_by_name.find(name);
            require(it != type_by_name.end(), "missing required corelib reflection type");
            return it->second;
        };
        runtime_type_tok = need_type("System.RuntimeType");
        runtime_ctor_tok = need_type("System.Reflection.RuntimeConstructorInfo");
        runtime_param_tok = need_type("System.Reflection.RuntimeParameterInfo");
        default_binder_tok = need_type("System.DefaultBinder");
        activator_cache_tok = need_type("System.RuntimeType+ActivatorCache");
        composite_cache_tok = need_type("System.RuntimeType+CompositeCacheEntry");
        void_tok = need_type("System.Void");
        arg_iterator_tok = need_type("System.ArgIterator");
        com_object_tok = need_type("System.__ComObject");
        value_type_tok = need_type("System.ValueType");
        delegate_tok = need_type("System.Delegate");
        param_array_attr_tok = need_type("System.ParamArrayAttribute");
        type_builder_tok = need_type("System.Reflection.Emit.TypeBuilder");
        object_tok = need_type("System.Object");
        string_tok = need_type("System.String");
        enum_tok = need_type("System.Enum");
        array_tok = need_type("System.Array");
        intptr_tok = need_type("System.IntPtr");
        exception_tok = need_type("System.Exception");
        missing_method_tok = need_type("System.MissingMethodException");
        member_access_tok = need_type("System.MemberAccessException");
        method_access_tok = need_type("System.MethodAccessException");
        argument_tok = need_type("System.ArgumentException");
        not_supported_tok = need_type("System.NotSupportedException");
        platform_not_supported_tok = need_type("System.PlatformNotSupportedException");
        target_invocation_tok = need_type("System.Reflection.TargetInvocationException");
        ctor_info_tok = need_type("System.Reflection.ConstructorInfo");
        method_base_tok = need_type("System.Reflection.MethodBase");
        signature_type_tok = need_type("System.Reflection.SignatureType");
        byref_tok = need_type("System.ByReference");
        conversion_enum_tok = need_type("System.DefaultBinder+Primitives");
        int16_tok = need_type("System.Int16");

        struct PrimMap { const char* name; uint32_t cor; };
        constexpr PrimMap prims[] = {
            {"System.Boolean", 2}, {"System.Char", 3}, {"System.SByte", 4}, {"System.Byte", 5},
            {"System.Int16", 6}, {"System.UInt16", 7}, {"System.Int32", 8}, {"System.UInt32", 9},
            {"System.Int64", 10}, {"System.UInt64", 11}, {"System.Single", 12}, {"System.Double", 13},
            {"System.String", 14}, {"System.IntPtr", 24}, {"System.UIntPtr", 25}, {"System.Object", 28},
            {"System.Void", 1}, {"System.DBNull", 0x101}, {"System.Decimal", 0x102}, {"System.DateTime", 0x103},
        };
        for (const auto& pm : prims) {
            const auto tok = need_type(pm.name);
            primitive_cor_by_tok.emplace(tok, pm.cor);
            tok_by_primitive_cor.emplace(pm.cor, tok);
        }

        const auto& declared = definition(entry_token);
        // Abstract entries resolve to their concrete sealed RuntimeType / RuntimeConstructorInfo override.
        const Method* initial = &declared;
        if ((declared.flags & 0x0400u) != 0) {
            if (declared.type == "System.Type") {
                initial = try_override(runtime_type_tok, declared);
            } else if (declared.type == "System.Reflection.ConstructorInfo") {
                initial = try_override(runtime_ctor_tok, declared);
            }
            require(initial && initial != &declared, "missing concrete reflection override");
        }
        (void)entry;
        // Attribute execution and audit events to the IL body that actually executes.
        root = initial;
        bind(*root);

        // Verify key QCall imports whenever they appear in the reachable graph.
        for (const auto& edge : calls) {
            const auto& m = *edge.second;
            if (m.il_size) continue;
            if (m.type == "System.RuntimeMethodHandle" && m.name == "InvokeMethod")
                require(matches_import(core, m, "RuntimeMethodHandle_InvokeMethod"), "invalid InvokeMethod QCall");
            if (m.type == "System.RuntimeTypeHandle" && m.name == "GetActivationInfo")
                require(matches_import(core, m, "RuntimeTypeHandle_GetActivationInfo"), "invalid GetActivationInfo QCall");
            if (m.type == "System.RuntimeFieldHandle" && m.name == "<GetRVAFieldInfo>g____PInvoke|24_0")
                require(matches_import(core, m, "RuntimeFieldHandle_GetRVAFieldInfo"), "invalid GetRVAFieldInfo QCall");
            if (m.type == "System.Runtime.CompilerServices.TypeHandle" && m.name == "CanCastTo_NoCacheLookup")
                require(matches_import(core, m, "TypeHandle_CanCastTo_NoCacheLookup"), "invalid CanCastTo QCall");
            if (m.type == "System.Runtime.CompilerServices.TypeHandle" && m.name == "GetCorElementType")
                require(matches_import(core, m, "TypeHandle_GetCorElementType"), "invalid GetCorElementType QCall");
        }
    }

    const Method& definition(uint32_t token) const {
        const auto row = token & ctor_invoke_detail::rid_mask;
        ctor_invoke_detail::require((token >> 24) == 6 && row && row <= core.image.methods.size(),
                                    "expected CoreLib MethodDef");
        const auto& m = core.image.methods[row - 1];
        ctor_invoke_detail::require(m.token == token, "mismatched CoreLib MethodDef");
        return m;
    }

    const Method* find_method(uint32_t owner_type, std::string_view name,
                              size_t sig_offset, size_t sig_size) const {
        const auto& t = core.tables;
        const auto rid = owner_type & ctor_invoke_detail::rid_mask;
        const auto begin = t.get(2, rid, 5);
        const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
        const auto* sig = core.image.bytes.data() + sig_offset;
        const Method* found = nullptr;
        for (auto r = begin; r < end; ++r) {
            const auto& m = definition(0x06000000u | r);
            if (m.name != name || m.signature_size != sig_size) continue;
            if (!std::equal(sig, sig + sig_size, core.image.bytes.data() + m.signature_offset)) continue;
            ctor_invoke_detail::require(!found, "ambiguous CoreLib method lookup");
            found = &m;
        }
        return found;
    }

    const Method* try_override(uint32_t concrete_owner, const Method& base) const {
        if (const auto* m = find_method(concrete_owner, base.name, base.signature_offset, base.signature_size))
            return m;
        return &base;
    }

    const Method& resolve_member(uint32_t token, uint32_t constraint = 0) const {
        using namespace ctor_invoke_detail;
        const auto& t = core.tables;
        if ((token >> 24) == 43) {
            const auto coded = t.get(43, token & rid_mask, 0);
            token = ((coded & 1u) ? 0x0a000000u : 0x06000000u) | (coded >> 1);
        }
        if ((token >> 24) == 10) {
            const auto row = token & rid_mask;
            const auto parent = t.get(10, row, 0);
            require((parent & 7u) == 4u, "unsupported CoreLib MemberRef parent");
            const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {4, 2});
            require(spec.type.kind == metadata::ElementType::GenericInst && !spec.type.children.empty(),
                    "invalid CoreLib MemberRef TypeSpec");
            const auto owner = spec.type.children[0].type_token;
            const auto name = t.string(t.get(10, row, 1));
            const auto sig = t.blob(t.get(10, row, 2));
            const auto* target = find_method(owner, name, sig.offset, sig.size);
            require(target != nullptr, "missing CoreLib generic member");
            if (constraint && target->type == "System.RuntimeType+IGenericCacheEntry`1" &&
                (target->name == "Create" || target->name == "GetStorageRef")) {
                // Constrained static abstract interface call on ActivatorCache.
                const auto* impl = find_method(activator_cache_tok, target->name,
                                               target->signature_offset, target->signature_size);
                if (!impl) {
                    // Find by name + parameter count (generic !0 substituted by ActivatorCache).
                    const auto rid = activator_cache_tok & rid_mask;
                    const auto begin = t.get(2, rid, 5);
                    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
                    for (auto r = begin; r < end; ++r) {
                        const auto& cand = definition(0x06000000u | r);
                        if (cand.name == target->name && cand.parameter_count == target->parameter_count) {
                            impl = &cand;
                            break;
                        }
                    }
                }
                require(impl != nullptr, "missing ActivatorCache interface method");
                return *impl;
            }
            return *target;
        }
        const auto& m = definition(token);
        if (m.type == "System.Type" && (m.flags & 0x40u))
            return *try_override(runtime_type_tok, m);
        if (m.type == "System.Reflection.Binder" && (m.flags & 0x40u))
            return *try_override(default_binder_tok, m);
        if (m.type == "System.Reflection.ConstructorInfo" && (m.flags & 0x40u))
            return *try_override(runtime_ctor_tok, m);
        if (m.type == "System.Reflection.MethodBase" && (m.flags & 0x40u))
            return *try_override(runtime_ctor_tok, m);
        if (m.type == "System.Reflection.ParameterInfo" && (m.flags & 0x40u))
            return *try_override(runtime_param_tok, m);
        if (m.type == "System.RuntimeType+IGenericCacheEntry" && m.name == "InitializeCompositeCache")
            return *try_override(activator_cache_tok, m);
        if (m.type == "System.IRuntimeMethodInfo" && m.name == "get_Value") {
            const auto* impl = find_method(runtime_ctor_tok, "System.IRuntimeMethodInfo.get_Value",
                                           m.signature_offset, m.signature_size);
            require(impl != nullptr, "missing IRuntimeMethodInfo.get_Value");
            return *impl;
        }
        if (m.type == "System.IRuntimeFieldInfo" && m.name == "get_Value") {
            const auto rt_field = type_by_name.at("System.Reflection.RtFieldInfo");
            const auto* impl = find_method(rt_field, "System.IRuntimeFieldInfo.get_Value",
                                           m.signature_offset, m.signature_size);
            require(impl != nullptr, "missing IRuntimeFieldInfo.get_Value");
            return *impl;
        }
        return m;
    }

    const Method& call_target(const Method& caller, const Instruction& ins) const {
        const auto it = site_overrides.find({caller.token, ins.il});
        if (it != site_overrides.end()) return *it->second;
        return *calls.at(ins.operand);
    }

    void bind(const Method& m) {
        using namespace ctor_invoke_detail;
        if (!is_managed_corelib_method(m) || functions.count(m.token)) return;
        require(m.il_size && m.il_size <= 3072 && m.max_stack <= max_stack &&
                m.local_count <= max_locals && m.parameter_count + ((m.flags & 0x10u) ? 0u : 1u) <= max_args,
                "unsupported CoreLib reflection method body");
        auto& fn = functions[m.token];
        fn.origin = &core.image;
        fn.method = &m;
        fn.owner = core.owners.at(m.token);
        decode(core, fn);
        if (m.has_sections) decode_handlers(core, fn);
        bytes += m.il_size;
        require(bytes <= max_il_bytes, "CoreLib constructor graph budget exceeded");

        for (const auto& ins : fn.code) {
            if (ins.op == 0xfe06 && (ins.operand >> 24) == 6) {
                // ldftn (e.g. InterpretedInvoke_Constructor, ReturnNull, RefCtorNoopStub, ValueRefCtorNoopStub).
                const auto& target = definition(ins.operand);
                if (is_managed_corelib_method(target)) bind(target);
                continue;
            }
            if (ins.op != 0x28 && ins.op != 0x6f && ins.op != 0x73) continue;
            // Disambiguate MemberInfo.get_DeclaringType / get_Name when called on RuntimeType vs MethodBase.
            if (ins.op == 0x6f && (ins.operand >> 24) == 6) {
                const auto& slot = definition(ins.operand);
                if (slot.type == "System.Reflection.MemberInfo" &&
                    (slot.name == "get_DeclaringType" || slot.name == "get_Name")) {
                    const uint32_t target_owner = (m.type == "System.Type" || m.type == "System.RuntimeType")
                        ? runtime_type_tok : runtime_ctor_tok;
                    const auto* impl = try_override(target_owner, slot);
                    site_overrides.emplace(std::make_pair(m.token, ins.il), impl);
                    bind(*impl);
                    continue;
                }
            }
            if (ins.constraint) {
                const auto& target = resolve_member(ins.operand, ins.constraint);
                site_overrides.emplace(std::make_pair(m.token, ins.il), &target);
                bind(target);
                continue;
            }
            if (calls.count(ins.operand)) continue;
            const auto& target = resolve_member(ins.operand);
            // Skip DynamicMethod emit paths (never taken since RuntimeFeature.IsDynamicCodeSupported == false).
            if (target.type == "System.Reflection.InvokerEmitUtil") {
                calls.emplace(ins.operand, &target);
                continue;
            }
            if ((ins.operand >> 24) == 43) {
                const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand, {4, 2});
                if (spec.arguments.size() == 1) {
                    const auto& arg = spec.arguments.front();
                    if (arg.kind == metadata::ElementType::Class || arg.kind == metadata::ElementType::ValueType)
                        method_spec_arg.emplace(ins.operand, arg.type_token);
                    else if (arg.kind == metadata::ElementType::I2)
                        method_spec_arg.emplace(ins.operand, int16_tok);
                    else if (arg.kind == metadata::ElementType::Object)
                        method_spec_arg.emplace(ins.operand, object_tok);
                }
            }
            calls.emplace(ins.operand, &target);
            bind(target);
        }
    }

    bool has_return(const Method& m) const {
        const uint32_t offset = (m.calling_convention & 0x10u) ? 3u : 2u;
        ctor_invoke_detail::require(offset < m.signature_size, "bad CoreLib method signature");
        return core.image.bytes.at(m.signature_offset + offset) != 1u;
    }

    bool is_exception_assignable(const std::string& actual_type, uint32_t catch_tok) const {
        const auto it = name_by_type.find(catch_tok);
        if (it == name_by_type.end()) return false;
        const std::string_view expected = it->second;
        if (expected == "System.Object" || expected == "System.Exception" || expected == actual_type)
            return true;
        // Walk CoreLib class hierarchy if actual_type is a known CoreLib exception type.
        const auto found = type_by_name.find(actual_type);
        if (found == type_by_name.end()) return false;
        uint32_t cur = found->second;
        for (uint32_t depth = 0; depth < 32 && (cur >> 24) == 2; ++depth) {
            if (cur == catch_tok) return true;
            const auto cls = core.classes.find(cur);
            if (cls == core.classes.end()) break;
            cur = cls->second.base;
        }
        return false;
    }
};

namespace ctor_invoke_detail {
namespace {

enum class Tag : uint8_t {
    Integer,
    Type,
    Ctor,
    Param,
    HostObj,
    Text,
    Array,
    Address,
    ElemRef,
    Span,
    ListBuilder,
    Cache,
    MemberCache,
    ActivatorCache,
    CompositeCache,
    Binder,
    BinderState,
    Signature,
    Invoker,
    Delegate,
    Exception,
    Field,
    MethodHandle,
    TypeHandle,
    MethodTable,
    TypeDesc,
    RawPtr,
    ByRefSlot,
    ByRefBuf,
    CopyBackBuf,
    FuncPtr,
    GcFrameReg,
    ObjectHandle,
    ValueSlot,
};

struct Val {
    uint32_t bits = 0;
    Tag tag = Tag::Integer;
    uint32_t extra = 0;  // span length / byte offset / element index / delegate target
};

using Args = std::array<Val, max_args>;

struct Thrown {
    Val ex;
    const Method* method = nullptr;
    uint32_t il = 0;
};

struct ActivatorCacheObj {
    uint32_t type_id = 0;
    Val pfn_allocator{};
    Val allocator_arg{};
    Val pfn_ref_ctor{};
    Val pfn_val_ctor{};
    uint32_t ctor_is_public = 0;
};

struct InvokerObj {
    uint32_t ctor_id = 0;
    Val signature{};
    Val invoke_obj_span{};
    Val invoke_ref_args{};
    uint32_t strategy = 0;
    uint32_t invocation_flags = 0;
    Val arg_flags_arr{};
    Val arg_types_arr{};
    Val method{};
    uint32_t arg_count = 0;
    uint32_t needs_byref = 0;
};

struct SpanObj {
    Val base{};
    uint32_t length = 0;
    uint32_t elem_stride = 8; // 8 for ref/object/ByReference, 1 for bool, 2 for int16, 4 for Primitives
};

struct ExceptionObj {
    LinkedCtorInvoke::HostException data;
    uint32_t hresult = 0;
};

struct BinderStateObj {
    Val args_map{};
    uint32_t orig_size = 0;
    uint32_t is_param_array = 0;
};

struct Engine {
    const LinkedCtorInvoke::Graph& graph;
    const LinkedCtorInvoke::Request& req;
    const LinkedCtorInvoke::Host& host;
    const interp::Options& options;
    LinkedCtorInvoke::Trace* trace;
    LinkedCtorInvoke::Result outcome{};

    // Helper calls can allocate while holding a reference to an earlier slot or array.
    std::deque<Val> slots{{}, {}, {}, {}, {}, {}, {}, {}}; // 0=null, 1=defaultBinder, 2=Missing, 3=DBNull, 4=EmptyTypes, 5=EmptyObjArr
    std::deque<std::vector<Val>> arrays{{}};
    std::deque<std::u16string> strings{{}};
    std::deque<LinkedCtorInvoke::HostValue> host_objs{{}}; // index 0 unused (null)
    std::vector<ActivatorCacheObj> act_caches{{}};
    std::vector<InvokerObj> invokers{{}};
    std::vector<SpanObj> spans{{}};
    std::vector<ExceptionObj> exceptions{{}};
    std::vector<BinderStateObj> binder_states{{}};
    std::vector<std::vector<Val>> raw_buffers{{}};
    std::vector<std::array<Val, 4>> byref_bufs{{}};
    std::vector<std::pair<std::array<Val, 4>, std::array<Val, 4>>> copyback_bufs{{}};

    std::map<uint32_t, LinkedCtorInvoke::CtorCandidate> ctor_map;
    std::map<uint32_t, std::vector<uint32_t>> ctor_lists;
    std::map<uint32_t, Val> param_arrays;
    std::map<uint32_t, Val> invoker_by_ctor;
    std::map<uint32_t, Val> sig_by_ctor;
    std::map<uint32_t, Val> generic_cache_by_type;
    std::map<uint32_t, Val> composite_cache_by_type;
    std::map<uint32_t, uint32_t> type_codes;
    std::map<uint32_t, uint32_t> switch_slots;
    std::map<uint32_t, Val> literals;
    std::map<uint32_t, Val> rva_arrays;
    std::map<uint32_t, uint32_t> delegate_fn; // delegate_id -> method_token
    std::map<uint32_t, Val> delegate_target;  // delegate_id -> receiver Val
    uint32_t next_delegate_id = 1;
    uint32_t gc_reg_balance = 0;

    // Input/output tracking for Activator.CreateInstance<T>() value slot.
    uint32_t generic_t_type = 0;
    Val input_args_arr{};

    // Special function-pointer encodings for ActivatorCache calli:
    //   extra == 0: CoreLib MethodDef token in bits (e.g. ReturnNull / NoopStub)
    //   extra == 1: AllocatorStub(bits = type_id)
    //   extra == 2: RefCtorStub(bits = ctor_id)
    //   extra == 3: ValueCtorStub(bits = ctor_id)
    static constexpr uint32_t fn_corelib = 0;
    static constexpr uint32_t fn_alloc = 1;
    static constexpr uint32_t fn_ref_ctor = 2;
    static constexpr uint32_t fn_val_ctor = 3;

    Engine(const LinkedCtorInvoke::Graph& g, const LinkedCtorInvoke::Request& r,
           const LinkedCtorInvoke::Host& h, const interp::Options& opt, LinkedCtorInvoke::Trace* tr,
           uint32_t gen_t)
        : graph(g), req(r), host(h), options(opt), trace(tr), generic_t_type(gen_t) {
        slots[2] = {1, Tag::HostObj};
        host_objs.push_back({host.missing_sentinel ? host.missing_sentinel() : 0u, Kind::Object, 0});
        slots[3] = {2, Tag::HostObj};
        host_objs.push_back({host.db_null_sentinel ? host.db_null_sentinel() : 0u, Kind::Object, 0});
        slots[4] = alloc_array(0); // Type.EmptyTypes
        slots[5] = alloc_array(0); // Array.Empty<object>()
    }

    void step(const Method& m, uint32_t il) {
        if (outcome.execution.steps >= options.budget || !host.charge_instruction())
            throw ir::Error{7, m.token, il, "instruction limit", &graph.core.image};
        ++outcome.execution.steps;
    }

    void emit(const Method& caller, const Instruction& site, const Method& callee, const char* kind) {
        if (trace) trace->push_back({&caller, &site, &callee, kind});
    }

    Val add_string(std::u16string text) {
        if (strings.size() >= 65536) throw metadata::ParseError{7, 0, "reflection string budget"};
        strings.push_back(std::move(text));
        return {static_cast<uint32_t>(strings.size() - 1), Tag::Text};
    }

    const std::u16string& get_string(Val v) const {
        if (!v.bits) {
            static const std::u16string empty;
            return empty;
        }
        require(v.tag == Tag::Text && v.bits < strings.size(), "invalid reflection string handle");
        return strings[v.bits];
    }

    Val add_host_obj(LinkedCtorInvoke::HostValue hv) {
        if (hv.kind == Kind::Null && !hv.bits) return {};
        if (host_objs.size() >= 65536) throw metadata::ParseError{7, 0, "reflection object budget"};
        host_objs.push_back(hv);
        return {static_cast<uint32_t>(host_objs.size() - 1), Tag::HostObj};
    }

    LinkedCtorInvoke::HostValue& get_host_obj(Val v) {
        if (!v.bits) {
            host_objs.front() = {};
            return host_objs.front();
        }
        require(v.tag == Tag::HostObj && v.bits < host_objs.size(), "invalid reflection host object");
        return host_objs[v.bits];
    }

    Val alloc_array(uint32_t len) {
        if (len > 4096 || arrays.size() >= 8192) throw metadata::ParseError{7, 0, "reflection array budget"};
        arrays.emplace_back(len);
        return {static_cast<uint32_t>(arrays.size() - 1), Tag::Array};
    }

    std::vector<Val>& array_items(Val a) {
        require(a.tag == Tag::Array && a.bits && a.bits < arrays.size(), "invalid reflection array");
        return arrays[a.bits];
    }

    Val& deref(Val loc) {
        if (loc.tag == Tag::Address) {
            require(loc.bits < slots.size(), "invalid reflection slot address");
            return slots[loc.bits];
        }
        if (loc.tag == Tag::ElemRef) {
            auto& arr = array_items({loc.bits, Tag::Array});
            require(loc.extra < arr.size(), "reflection array index out of range");
            return arr[loc.extra];
        }
        if (loc.tag == Tag::RawPtr) {
            require(loc.bits && loc.bits < raw_buffers.size(), "invalid raw buffer address");
            auto& buf = raw_buffers[loc.bits];
            const uint32_t idx = loc.extra / 8u;
            require(idx < buf.size(), "raw buffer offset out of range");
            return buf[idx];
        }
        if (loc.tag == Tag::ByRefSlot) {
            require(loc.bits && loc.bits < byref_bufs.size() && loc.extra < 4, "invalid StackAllocatedByRefs slot");
            return byref_bufs[loc.bits][loc.extra];
        }
        if (loc.tag == Tag::CopyBackBuf) {
            require(loc.bits && loc.bits < copyback_bufs.size(), "invalid CopyBack buffer slot");
            const bool is_bools = (loc.extra & 0x100u) != 0;
            const uint32_t idx = loc.extra & 0xffu;
            require(idx < 4, "CopyBack buffer index out of range");
            return is_bools ? copyback_bufs[loc.bits].second[idx] : copyback_bufs[loc.bits].first[idx];
        }
        throw metadata::ParseError{5, 0, "unsupported reflection indirect address"};
    }

    Val make_span(Val base, uint32_t len, uint32_t stride = 8) {
        if (spans.size() >= 8192) throw metadata::ParseError{7, 0, "reflection span budget"};
        spans.push_back({base, len, stride});
        return {static_cast<uint32_t>(spans.size() - 1), Tag::Span};
    }

    SpanObj& get_span(Val v) {
        if (v.tag == Tag::Address) v = deref(v);
        require(v.tag == Tag::Span && v.bits && v.bits < spans.size(), "invalid reflection span");
        return spans[v.bits];
    }

    Val span_elem_ref(const SpanObj& sp, uint32_t idx) {
        require(idx < sp.length, "reflection span index out of range");
        if (sp.base.tag == Tag::Address) {
            require(idx == 0, "single-slot span index out of range");
            return sp.base;
        }
        if (sp.base.tag == Tag::ElemRef) {
            return {sp.base.bits, Tag::ElemRef, sp.base.extra + idx};
        }
        if (sp.base.tag == Tag::Array) {
            return {sp.base.bits, Tag::ElemRef, idx};
        }
        if (sp.base.tag == Tag::RawPtr) {
            // In MethodBaseInvoker, Object spans advance by 8 and Boolean spans advance by 8 or 1.
            // Our RawPtr stores 1 Val per 8-byte word for objects/ByReference and bools at offset + idx*8.
            return {sp.base.bits, Tag::RawPtr, sp.base.extra + idx * 8u};
        }
        if (sp.base.tag == Tag::CopyBackBuf) {
            return {sp.base.bits, Tag::CopyBackBuf, sp.base.extra + idx};
        }
        throw metadata::ParseError{5, 0, "unsupported reflection span backing"};
    }

    Val new_exception(std::string type_name) {
        if (exceptions.size() >= 1024) throw metadata::ParseError{7, 0, "reflection exception budget"};
        ExceptionObj obj{};
        obj.data.type_name = std::move(type_name);
        exceptions.push_back(std::move(obj));
        return {static_cast<uint32_t>(exceptions.size() - 1), Tag::Exception};
    }

    Val wrap_host_exception(const LinkedCtorInvoke::HostException& hx) {
        if (exceptions.size() >= 1024) throw metadata::ParseError{7, 0, "reflection exception budget"};
        ExceptionObj obj{};
        obj.data = hx;
        exceptions.push_back(std::move(obj));
        return {static_cast<uint32_t>(exceptions.size() - 1), Tag::Exception};
    }

    ExceptionObj& get_exception(Val v) {
        require(v.tag == Tag::Exception && v.bits && v.bits < exceptions.size(), "invalid reflection exception");
        return exceptions[v.bits];
    }

    const LinkedCtorInvoke::CtorCandidate& load_ctor(uint32_t ctor_id) {
        auto it = ctor_map.find(ctor_id);
        if (it != ctor_map.end()) return it->second;
        auto cand = host.constructor_info(ctor_id);
        require(cand.id == ctor_id && cand.owner_type != 0, "invalid constructor metadata");
        return ctor_map.emplace(ctor_id, std::move(cand)).first->second;
    }

    Val load_ctor_list(uint32_t type_id) {
        auto it = ctor_lists.find(type_id);
        if (it == ctor_lists.end()) {
            auto cands = host.constructors(type_id);
            std::vector<uint32_t> ids;
            ids.reserve(cands.size());
            for (auto& c : cands) {
                ids.push_back(c.id);
                ctor_map.emplace(c.id, std::move(c));
            }
            it = ctor_lists.emplace(type_id, std::move(ids)).first;
        }
        const auto& ids = it->second;
        const auto arr = alloc_array(static_cast<uint32_t>(ids.size()));
        auto& items = array_items(arr);
        for (size_t i = 0; i < ids.size(); ++i) items[i] = {ids[i], Tag::Ctor};
        return arr;
    }

    Val load_param_array(uint32_t ctor_id) {
        auto it = param_arrays.find(ctor_id);
        if (it != param_arrays.end()) return it->second;
        const auto& c = load_ctor(ctor_id);
        const auto arr = alloc_array(static_cast<uint32_t>(c.param_types.size()));
        auto& items = array_items(arr);
        for (size_t i = 0; i < c.param_types.size(); ++i) {
            items[i] = {ctor_id, Tag::Param, static_cast<uint32_t>(i)};
        }
        param_arrays.emplace(ctor_id, arr);
        return arr;
    }

    uint32_t resolve_core_literal_type(uint32_t core_type_tok) const {
        const auto it = graph.primitive_cor_by_tok.find(core_type_tok);
        if (it != graph.primitive_cor_by_tok.end()) {
            // Map well-known CoreLib tokens to our canonical RuntimeType ids for primitives/Object/String/Void.
            switch (it->second) {
            case 1: return static_cast<uint32_t>(Kind::VoidType);
            case 2: return static_cast<uint32_t>(Kind::Boolean);
            case 3: return static_cast<uint32_t>(Kind::Character);
            case 4: return static_cast<uint32_t>(Kind::I8);
            case 5: return static_cast<uint32_t>(Kind::U8);
            case 6: return static_cast<uint32_t>(Kind::I16);
            case 7: return static_cast<uint32_t>(Kind::U16);
            case 8: return static_cast<uint32_t>(Kind::I32);
            case 9: return static_cast<uint32_t>(Kind::U32);
            case 10: return static_cast<uint32_t>(Kind::I64);
            case 11: return static_cast<uint32_t>(Kind::U64);
            case 12: return static_cast<uint32_t>(Kind::F32);
            case 13: return static_cast<uint32_t>(Kind::F64);
            case 14: return static_cast<uint32_t>(Kind::String);
            case 24: return static_cast<uint32_t>(Kind::BoxIntPtr);
            case 25: return static_cast<uint32_t>(Kind::BoxUIntPtr);
            case 28: return static_cast<uint32_t>(Kind::Object);
            case 0x102: return static_cast<uint32_t>(Kind::Decimal);
            case 0x103: return static_cast<uint32_t>(Kind::DateTime);
            default: break;
            }
        }
        // Distinguish CoreLib sentinel tokens (ValueType, ArgIterator, __ComObject, Delegate, ParamArrayAttribute, etc.)
        return 0xf9000000u | (core_type_tok & rid_mask);
    }

    static bool is_core_sentinel(uint32_t type_id) {
        return (type_id >> 24) == 0xf9u;
    }

    uint32_t cor_element_of(uint32_t type_id) const {
        if (!type_id) return 0;
        if (is_core_sentinel(type_id)) {
            const uint32_t tok = 0x02000000u | (type_id & rid_mask);
            if (tok == graph.value_type_tok || tok == graph.enum_tok || tok == graph.arg_iterator_tok) return 0x11u;
            return 0x12u;
        }
        return host.cor_element_type(type_id);
    }

    uint32_t type_code_of(uint32_t type_id) const {
        if (!type_id) return 0;
        if (is_core_sentinel(type_id)) {
            const uint32_t tok = 0x02000000u | (type_id & rid_mask);
            if (tok == graph.object_tok) return 1;
            return 1;
        }
        const uint32_t cor = host.cor_element_type(type_id);
        switch (cor) {
        case 2: return 3;   // Boolean
        case 3: return 4;   // Char
        case 4: return 5;   // SByte
        case 5: return 6;   // Byte
        case 6: return 7;   // Int16
        case 7: return 8;   // UInt16
        case 8: return 9;   // Int32
        case 9: return 10;  // UInt32
        case 10: return 11; // Int64
        case 11: return 12; // UInt64
        case 12: return 13; // Single
        case 13: return 14; // Double
        case 14: return 18; // String
        default: break;
        }
        if (type_id == static_cast<uint32_t>(Kind::Decimal)) return 15;
        if (type_id == static_cast<uint32_t>(Kind::DateTime)) return 16;
        if (host.is_enum(type_id)) {
            const uint32_t under = host.enum_underlying_type(type_id);
            if (under && under != type_id) return type_code_of(under);
        }
        return 1; // Object
    }

    std::u16string format_arg_text(Val v) {
        if (!v.bits) return u"";
        if (v.tag == Tag::Text) return get_string(v);
        if (v.tag == Tag::Type) {
            if (is_core_sentinel(v.bits)) {
                const auto it = graph.name_by_type.find(0x02000000u | (v.bits & rid_mask));
                if (it != graph.name_by_type.end())
                    return std::u16string(it->second.begin(), it->second.end());
            }
            return host.type_name(v.bits, true);
        }
        if (v.tag == Tag::Exception) return get_exception(v).data.message;
        return u"";
    }

    std::u16string format_sr(const std::u16string& fmt, const std::vector<std::u16string>& args) {
        std::u16string out;
        out.reserve(fmt.size() + 32);
        for (size_t i = 0; i < fmt.size(); ++i) {
            if (fmt[i] == u'{' && i + 2 < fmt.size() && fmt[i + 2] == u'}' &&
                fmt[i + 1] >= u'0' && fmt[i + 1] <= u'9') {
                const size_t idx = static_cast<size_t>(fmt[i + 1] - u'0');
                if (idx < args.size()) out += args[idx];
                i += 2;
            } else {
                out.push_back(fmt[i]);
            }
        }
        return out;
    }

    Val read_field(Val owner, uint32_t field_tok, bool byref, const Val* store) {
        const auto& t = graph.core.tables;
        uint32_t tok = field_tok;
        if ((tok >> 24) == 10) {
            // MemberRef on a generic type (e.g. ListBuilder<T>._items, Span<T>._reference)
            const auto row = tok & rid_mask;
            const auto name = t.string(t.get(10, row, 1));
            return field_by_name(owner, name, byref, store);
        }
        require((tok >> 24) == 4, "expected CoreLib FieldDef");
        const auto name = t.string(t.get(4, tok & rid_mask, 1));
        return field_by_name(owner, name, byref, store);
    }

    Val field_by_name(Val owner, std::string_view name, bool byref, const Val* store) {
        // Structs passed by reference to their own methods (Span, ListBuilder, RuntimeTypeHandle, etc.)
        if (owner.tag == Tag::Address) {
            auto& slot = deref(owner);
            // Volatile.Read/Write reinterpret the address as a one-field wrapper.
            if (name == "Value") {
                if (store) slot = *store;
                return byref ? owner : slot;
            }
            if (slot.tag == Tag::Type || slot.tag == Tag::TypeHandle) {
                if (name == "m_type" || name == "m_asTAddr" || name == "m_handle") {
                    if (store) { slot = *store; return {}; }
                    return byref ? owner : slot;
                }
            }
            if (slot.tag == Tag::ObjectHandle || (slot.tag == Tag::Integer && name == "_ptr")) {
                if (store) { slot = *store; return {}; }
                return byref ? owner : slot;
            }
            if (slot.tag == Tag::MethodHandle && name == "m_handle") {
                if (store) { slot = *store; return {}; }
                return byref ? owner : slot;
            }
            if (slot.tag == Tag::Field && (name == "m_handle" || name == "m_ptr")) {
                if (store) { slot = *store; return {}; }
                return byref ? owner : slot;
            }
            if (slot.tag == Tag::Span) {
                auto& sp = get_span(slot);
                if (name == "_reference") {
                    if (store) {
                        sp.base = *store;
                        return {};
                    }
                    return sp.base;
                }
                if (name == "_length") {
                    if (store) { sp.length = store->bits; return {}; }
                    return {sp.length, Tag::Integer};
                }
            }
            if (slot.tag == Tag::ListBuilder) {
                const uint32_t off = name == "_items" ? 0u : name == "_item" ? 1u :
                                     name == "_capacity" ? 2u : 3u;
                require(off != 3u || name == "_count", "unknown ListBuilder field");
                const Val loc{slot.bits + off, Tag::Address};
                if (store) deref(loc) = *store;
                return byref ? loc : deref(loc);
            }
            if (slot.tag == Tag::CopyBackBuf) {
                if (name == "_args") return {slot.bits, Tag::CopyBackBuf, 0};
                if (name == "_shouldCopyBack") return {slot.bits, Tag::CopyBackBuf, 0x100u};
            }
            if (slot.tag == Tag::GcFrameReg) {
                // GCFrameRegistration fields (_rootAddress, _numRoots, _interior) — tracked via Register/Unregister.
                return {};
            }
            if (slot.tag == Tag::ByRefSlot || slot.tag == Tag::Integer) {
                if (name == "_value") {
                    if (store) { slot = *store; return {}; }
                    return byref ? owner : slot;
                }
            }
            if (store && !slot.bits && name == "_reference") {
                // First field write in Span<T>::.ctor on uninitialized struct slot.
                slot = make_span(*store, 0, 8);
                return {};
            }
            if (store && !slot.bits && name == "_ptr") {
                slot = *store;
                return {};
            }
            if (store && !slot.bits && (name == "m_type" || name == "m_asTAddr" || name == "m_handle")) {
                slot = *store;
                return {};
            }
            if (store && !slot.bits && name == "_value") {
                slot = *store;
                return {};
            }
            // Unwrap object reference stored in address (e.g. ldarg.0 on a struct or ref param).
            owner = slot;
        }
        if (owner.tag == Tag::ListBuilder) {
            const uint32_t off = name == "_items" ? 0u : name == "_item" ? 1u :
                                 name == "_capacity" ? 2u : 3u;
            require(off != 3u || name == "_count", "unknown ListBuilder field");
            const Val loc{owner.bits + off, Tag::Address};
            if (store) deref(loc) = *store;
            return byref ? loc : deref(loc);
        }
        if (owner.tag == Tag::Span) {
            auto& sp = get_span(owner);
            if (name == "_reference") return sp.base;
            if (name == "_length") return {sp.length, Tag::Integer};
        }
        if (owner.tag == Tag::Type) {
            if (name == "m_cache") return {owner.bits, Tag::Cache};
            if (name == "m_handle" || name == "m_type") return owner;
            if (name == "m_asTAddr") return {owner.bits, Tag::MethodTable};
        }
        if (owner.tag == Tag::Cache) {
            if (name == "m_constructorInfoCache") {
                const uint32_t s = static_cast<uint32_t>(slots.size());
                slots.push_back({owner.bits, Tag::MemberCache});
                return {s, Tag::Address};
            }
            if (name == "m_genericCache") {
                auto& entry = generic_cache_by_type[owner.bits];
                const uint32_t s = static_cast<uint32_t>(slots.size());
                // Store back-pointer to owner type_id in extra so CompareExchange updates generic_cache_by_type!
                slots.push_back(entry);
                return {s, Tag::Address, owner.bits};
            }
            if (name == "m_typeCode") {
                if (store) type_codes[owner.bits] = store->bits;
                return {type_codes[owner.bits], Tag::Integer};
            }
            if (name == "m_isGlobal") return {0, Tag::Integer};
            if (name == "m_runtimeType") return {owner.bits, Tag::Type};
        }
        if (owner.tag == Tag::CompositeCache) {
            if (name == "_activatorCache") {
                auto& entry = composite_cache_by_type[owner.bits];
                const uint32_t s = static_cast<uint32_t>(slots.size());
                slots.push_back(entry);
                return {s, Tag::Address, owner.bits};
            }
        }
        if (owner.tag == Tag::MemberCache) {
            if (name == "m_cacheComplete") {
                const uint32_t s = static_cast<uint32_t>(slots.size());
                slots.push_back({1, Tag::Integer});
                return {s, Tag::Address};
            }
            if (name == "m_allMembers") return load_ctor_list(owner.bits);
        }
        if (owner.tag == Tag::ActivatorCache) {
            // ActivatorCache has 5 consecutive slots starting at owner.extra:
            // 0=_pfnAllocator, 1=_allocatorFirstArg, 2=_pfnRefCtor, 3=_pfnValueCtor, 4=_ctorIsPublic.
            const uint32_t off = name == "_pfnAllocator" ? 0u : name == "_allocatorFirstArg" ? 1u :
                                 name == "_pfnRefCtor" ? 2u : name == "_pfnValueCtor" ? 3u :
                                 name == "_ctorIsPublic" ? 4u : 99u;
            require(off < 5u, "unknown ActivatorCache field");
            const Val loc{owner.extra + off, Tag::Address};
            if (store) deref(loc) = *store;
            return byref ? loc : deref(loc);
        }
        if (owner.tag == Tag::HostObj && name == "Data" && byref && !store) {
            // GetRawData exposes a byref into a box, represented by the rooted box handle.
            return owner;
        }
        if (owner.tag == Tag::Ctor) {
            const auto& c = load_ctor(owner.bits);
            if (name == "m_methodAttributes") return {c.attributes, Tag::Integer};
            if (name == "m_bindingFlags") return {c.binding_flags, Tag::Integer};
            if (name == "m_declaringType") return {c.owner_type, Tag::Type};
            if (name == "m_reflectedTypeCache") return {c.owner_type, Tag::Cache};
            if (name == "m_handle") return {c.id, Tag::MethodHandle};
            if (name == "m_parameters") return load_param_array(c.id);
            if (name == "m_signature") {
                auto& sig = sig_by_ctor[c.id];
                if (store) sig = *store;
                if (byref) {
                    const uint32_t s = static_cast<uint32_t>(slots.size());
                    slots.push_back(sig);
                    return {s, Tag::Address, 0x80000000u | c.id};
                }
                return sig;
            }
            if (name == "m_invoker") {
                auto& inv = invoker_by_ctor[c.id];
                if (store) inv = *store;
                return inv;
            }
        }
        if (owner.tag == Tag::Signature) {
            const auto& c = load_ctor(owner.bits);
            if (name == "_declaringType") {
                if (store) return {};
                return {c.owner_type, Tag::Type};
            }
            if (name == "_managedCallingConventionAndArgIteratorFlags")
                return {c.calling_conv, Tag::Integer};
            if (name == "_arguments") {
                const auto arr = alloc_array(static_cast<uint32_t>(c.param_types.size()));
                auto& items = array_items(arr);
                for (size_t i = 0; i < c.param_types.size(); ++i) items[i] = {c.param_types[i], Tag::Type};
                return arr;
            }
        }
        if (owner.tag == Tag::Invoker) {
            // Invoker has 10 consecutive slots starting at owner.extra!
            const uint32_t off =
                name == "_signature" ? 0u : name == "_invokeFunc_ObjSpanArgs" ? 1u :
                name == "_invokeFunc_RefArgs" ? 2u : name == "_strategy" ? 3u :
                name == "_invocationFlags" ? 4u : name == "_invokerArgFlags" ? 5u :
                name == "_argTypes" ? 6u : name == "_method" ? 7u :
                name == "_argCount" ? 8u : name == "_needsByRefStrategy" ? 9u : 99u;
            require(off < 10u, "unknown MethodBaseInvoker field");
            const Val loc{owner.extra + off, Tag::Address};
            if (store) deref(loc) = *store;
            return byref ? loc : deref(loc);
        }
        if (owner.tag == Tag::Param) {
            const auto& c = load_ctor(owner.bits);
            require(owner.extra < c.param_types.size(), "parameter index out of range");
            if (name == "ClassImpl") return {c.param_types[owner.extra], Tag::Type};
            if (name == "AttrsImpl") {
                uint32_t a = 0;
                if (owner.extra < c.param_optional.size() && c.param_optional[owner.extra]) a |= 0x10u;
                if (owner.extra < c.param_has_default.size() && c.param_has_default[owner.extra]) a |= 0x1000u;
                return {a, Tag::Integer};
            }
        }
        if (owner.tag == Tag::BinderState) {
            auto& bs = binder_states.at(owner.bits);
            if (name == "_argsMap") { if (store) bs.args_map = *store; return bs.args_map; }
            if (name == "_originalSize") { if (store) bs.orig_size = store->bits; return {bs.orig_size, Tag::Integer}; }
            if (name == "_isParamArray") { if (store) bs.is_param_array = store->bits; return {bs.is_param_array, Tag::Integer}; }
        }
        if (owner.tag == Tag::Exception) {
            auto& ex = get_exception(owner);
            if (store) {
                if (name == "_message") ex.data.message = get_string(*store);
                else if (name == "_paramName") ex.data.parameter = get_string(*store);
                else if (name == "_HResult") { ex.hresult = store->bits; ex.data.hresult = store->bits; }
                else if (name == "_innerException" && store->bits) {
                    const auto& inner = get_exception(*store);
                    ex.data.inner_id = inner.data.id;
                    ex.data.inner_type_name = inner.data.type_name;
                    ex.data.inner_message = inner.data.message;
                }
                return {};
            }
            if (name == "_message") return add_string(ex.data.message);
            if (name == "_HResult") return {ex.hresult, Tag::Integer};
            return {};
        }
        if (name == "ParentMethodTable" && (owner.tag == Tag::Type || owner.tag == Tag::MethodTable)) {
            uint32_t parent = 0;
            if (is_core_sentinel(owner.bits)) {
                const auto core_type = 0x02000000u | (owner.bits & rid_mask);
                const auto token = graph.core.classes.at(core_type).base;
                if (token) parent = resolve_core_literal_type(token);
            } else if (host.is_enum(owner.bits)) {
                parent = resolve_core_literal_type(graph.enum_tok);
            } else if (host.is_value_type(owner.bits)) {
                parent = resolve_core_literal_type(graph.value_type_tok);
            } else {
                parent = host.base_type(owner.bits);
            }
            return {parent, Tag::MethodTable};
        }
        if (owner.tag == Tag::MethodTable || (owner.tag == Tag::Type && name == "Flags")) {
            const uint32_t tid = owner.bits;
            if (name == "Flags") {
                uint32_t f = 0;
                if (!is_core_sentinel(tid)) {
                    if (host.is_interface(tid)) f |= 0x000c0000u;
                    else if (host.is_primitive(tid)) f |= 0x00060000u;
                    else if (host.is_value_type(tid)) f |= 0x00040000u;
                    if (host.is_nullable_of_t(tid)) f |= 0x00050000u;
                } else {
                    const uint32_t tok = 0x02000000u | (tid & rid_mask);
                    if (tok == graph.conversion_enum_tok || tok == graph.int16_tok) f |= 0x00060000u;
                    else if (tok == graph.value_type_tok || tok == graph.arg_iterator_tok) f |= 0x00040000u;
                }
                return {f, Tag::Integer};
            }
        }
        if (owner.tag == Tag::Field && (name == "m_ptr" || name == "m_fieldHandle")) return owner;
        if (owner.tag == Tag::Array && name == "Length")
            return {static_cast<uint32_t>(array_items(owner).size()), Tag::Integer};
        if (name == "Value" && (owner.tag == Tag::Address || owner.tag == Tag::ElemRef))
            return deref(owner);
        throw metadata::ParseError{5, 0, "unsupported reflection field access"};
    }

    Val load_rva_array(uint32_t field_tok, uint32_t elem_size) {
        auto it = rva_arrays.find(field_tok);
        if (it != rva_arrays.end()) return it->second;
        if (elem_size == 4) {
            const auto data = metadata::read_core_u32_data(graph.core.pe, graph.core.tables, field_tok);
            const auto arr = alloc_array(static_cast<uint32_t>(data.size()));
            auto& items = array_items(arr);
            for (size_t i = 0; i < data.size(); ++i) items[i] = {data[i], Tag::Integer};
            rva_arrays.emplace(field_tok, arr);
            return arr;
        }
        if (elem_size == 2) {
            const auto data = metadata::read_core_u16_data(graph.core.pe, graph.core.tables, field_tok);
            const auto arr = alloc_array(static_cast<uint32_t>(data.size()));
            auto& items = array_items(arr);
            for (size_t i = 0; i < data.size(); ++i) {
                const uint32_t bits = data[i];
                items[i] = {bits & 0x8000u ? bits | 0xffff0000u : bits, Tag::Integer};
            }
            rva_arrays.emplace(field_tok, arr);
            return arr;
        }
        throw metadata::ParseError{5, 0, "unsupported RVA table element size"};
    }

    Val service(const Method& caller, const Instruction& ins, const Method& m, Args& args, uint32_t spec_arg) {
        const std::string_view type = m.type;
        const std::string_view name = m.name;
        const Val a = type == "System.RuntimeTypeHandle" && (m.flags & 0x10u) == 0 && args[0].tag == Tag::Address
            ? deref(args[0]) : args[0];
        const Val b = args[1], c = args[2], d = args[3], e = args[4], f = args[5];

        if (type == "System.AppContext" && name == "TryGetSwitch") {
            // No switch provider is configured for this isolated invocation.
            require(a.tag == Tag::Text && b.tag == Tag::Address, "invalid AppContext switch");
            deref(b) = {};
            return {};
        }
        if (type == "System.SR" && name == "GetResourceString") {
            const auto& key = get_string(a);
            return add_string(linked_resource(graph.core.image, key));
        }
        if (type == "System.String" && name == "op_Equality") {
            return {(!a.bits || !b.bits ? a.bits == b.bits : get_string(a) == get_string(b)) ? 1u : 0u, Tag::Integer};
        }
        if (type == "System.String" && name == "Format") {
            const auto& fmt = get_string(a);
            std::vector<std::u16string> fargs;
            for (uint32_t i = 1; i < m.parameter_count; ++i) fargs.push_back(format_arg_text(args[i]));
            return add_string(format_sr(fmt, fargs));
        }
        if (type == "System.Object" && name == "GetType") {
            require(a.bits != 0, "null GetType receiver");
            if (a.tag == Tag::HostObj) return {get_host_obj(a).type_id, Tag::Type};
            if (a.tag == Tag::Type) return {resolve_core_literal_type(graph.runtime_type_tok), Tag::Type};
            if (a.tag == Tag::Text) return {static_cast<uint32_t>(Kind::String), Tag::Type};
            throw metadata::ParseError{5, 0, "unsupported Object.GetType receiver in CoreLib"};
        }
        if (type == "System.Object" && name == "ToString") {
            return add_string(format_arg_text(a));
        }
        if (type == "System.Runtime.InteropServices.GCHandle" && name == "InternalGet") {
            return a;
        }
        if (type == "System.Threading.Interlocked" && (name == "CompareExchange" || name == "CompareExchangeObject")) {
            auto& cell = deref(a);
            const Val prev = cell;
            if (prev.bits == c.bits && (prev.bits == 0 || prev.tag == c.tag)) {
                cell = b;
                // Sync persistent maps for m_genericCache / _activatorCache!
                if (a.tag == Tag::Address && a.extra != 0) {
                    if (b.tag == Tag::ActivatorCache || b.tag == Tag::CompositeCache) {
                        if (generic_cache_by_type.count(a.extra) &&
                            generic_cache_by_type[a.extra].tag == Tag::CompositeCache)
                            composite_cache_by_type[a.extra] = b;
                        else
                            generic_cache_by_type[a.extra] = b;
                    }
                }
            }
            return prev;
        }
        if (type == "System.Threading.Volatile" && name == "Write") {
            deref(a) = b;
            if (a.tag == Tag::Address && (a.extra & 0x80000000u)) {
                sig_by_ctor[a.extra & 0x7fffffffu] = b;
            }
            return {};
        }
        if (type == "System.Threading.Volatile" && name == "Read") {
            return deref(a);
        }
        if (type == "System.Runtime.CompilerServices.Unsafe" &&
            (name == "As" || name == "AsRef" || name == "AsPointer")) {
            return a;
        }
        if (type == "System.Runtime.CompilerServices.Unsafe" && name == "Add") {
            if (a.tag == Tag::ElemRef) return {a.bits, Tag::ElemRef, a.extra + b.bits};
            if (a.tag == Tag::RawPtr) return {a.bits, Tag::RawPtr, a.extra + b.bits * 8u};
            if (a.tag == Tag::CopyBackBuf) return {a.bits, Tag::CopyBackBuf, a.extra + b.bits};
            throw metadata::ParseError{5, 0, "unsupported Unsafe.Add base"};
        }
        if (type == "System.Runtime.InteropServices.MemoryMarshal" && name == "GetArrayDataReference") {
            (void)array_items(a);
            return {a.bits, Tag::ElemRef, 0};
        }
        if (type == "System.Runtime.CompilerServices.RuntimeHelpers" && name == "GetRawData") {
            // Keeps the HostObj reference intact so InvokeMethod can unbox/read the value cleanly.
            return a;
        }
        if (type == "System.RuntimeType+RuntimeTypeCache" && name == "GetFullName" && a.tag == Tag::Cache)
            return add_string(host.type_name(a.bits, true));
        if ((type == "System.Runtime.CompilerServices.RuntimeHelpers" || type == "System.RuntimeType") &&
            name == "GetUninitializedObject") {
            require(a.tag == Tag::Type && a.bits, "missing type for GetUninitializedObject");
            return add_host_obj(host.allocate_uninitialized(a.bits));
        }
        if (type == "System.Runtime.CompilerServices.RuntimeHelpers" && name == "Box") {
            require(b.tag == Tag::Type && b.bits, "missing type for RuntimeHelpers.Box");
            const auto* src = a.bits ? &get_host_obj(a) : nullptr;
            return add_host_obj(host.allocate_value_type(b.bits, src));
        }
        if (type == "System.Runtime.CompilerServices.RuntimeHelpers" && name == "RunClassConstructor") {
            require(a.tag == Tag::Type && a.bits, "missing type for RunClassConstructor");
            LinkedCtorInvoke::HostException hx;
            host.run_cctor(a.bits, hx);
            if (!hx.type_name.empty()) throw Thrown{wrap_host_exception(hx), &caller, ins.il};
            return {};
        }
        if (type == "System.Runtime.CompilerServices.RuntimeHelpers" && name == "IsReferenceOrContainsReferences") {
            return {spec_arg != graph.int16_tok && spec_arg != graph.conversion_enum_tok ? 1u : 0u, Tag::Integer};
        }
        if (type == "System.Runtime.CompilerServices.RuntimeHelpers" && name == "GetMethodTable") {
            return {a.tag == Tag::HostObj ? get_host_obj(a).type_id : a.bits, Tag::MethodTable};
        }
        if (type == "System.Runtime.CompilerServices.MethodTable" && name == "GetNumInstanceFieldBytes") {
            if (a.bits == graph.conversion_enum_tok || a.bits == resolve_core_literal_type(graph.conversion_enum_tok))
                return {4u, Tag::Integer};
            if (a.bits == graph.int16_tok || a.bits == static_cast<uint32_t>(Kind::I16))
                return {2u, Tag::Integer};
            return {8u, Tag::Integer};
        }
        if (type == "System.RuntimeFieldHandle" && name == "<GetRVAFieldInfo>g____PInvoke|24_0") {
            require(a.tag == Tag::Field && a.bits, "missing RVA field token");
            const uint32_t elem_size = (caller.type == "System.Runtime.CompilerServices.RuntimeHelpers" ||
                                        spec_arg == graph.int16_tok) ? 2u : 4u;
            const auto arr = load_rva_array(a.bits, elem_size);
            deref(b) = {arr.bits, Tag::ElemRef, 0};
            deref(c) = {static_cast<uint32_t>(array_items(arr).size()) * elem_size, Tag::Integer};
            return {1, Tag::Integer};
        }
        if (type == "System.Runtime.InteropServices.NativeMemory" && name == "Clear") {
            require(a.tag == Tag::RawPtr && a.bits && a.bits < raw_buffers.size(), "invalid NativeMemory.Clear");
            auto& buf = raw_buffers[a.bits];
            const uint32_t start = a.extra / 8u;
            const uint32_t count = (b.bits + 7u) / 8u;
            for (uint32_t i = start; i < start + count && i < buf.size(); ++i) buf[i] = {};
            return {};
        }
        if (type == "System.Runtime.GCFrameRegistration" && name == "RegisterForGCReporting") {
            ++gc_reg_balance;
            return {};
        }
        if (type == "System.Runtime.GCFrameRegistration" && name == "UnregisterForGCReporting") {
            require(gc_reg_balance > 0, "unbalanced GCFrameRegistration");
            --gc_reg_balance;
            return {};
        }
        if (type == "System.Diagnostics.Debugger" && name == "get_IsAttached") {
            return {0, Tag::Integer};
        }
        if (type == "System.Runtime.CompilerServices.RuntimeFeature" && name == "get_IsDynamicCodeSupported") {
            return {0, Tag::Integer};
        }
        if (type == "System.Runtime.InteropServices.Marshal" && name == "get_IsBuiltInComSupported") {
            return {0, Tag::Integer};
        }
        if (type == "System.Array" && name == "Copy") {
            auto& src = array_items(a);
            if (m.parameter_count == 3) {
                auto& dst = array_items(b);
                const uint32_t n = c.bits;
                require(n <= src.size() && n <= dst.size(), "Array.Copy bounds");
                if (&src != &dst) std::copy_n(src.begin(), n, dst.begin());
            } else if (m.parameter_count == 5) {
                auto& dst = array_items(c);
                const uint32_t sidx = b.bits, didx = d.bits, n = e.bits;
                require(sidx <= src.size() && n <= src.size() - sidx &&
                        didx <= dst.size() && n <= dst.size() - didx, "Array.Copy5 bounds");
                if (n) std::memmove(dst.data() + didx, src.data() + sidx, n * sizeof(Val));
            }
            return {};
        }
        if (type == "System.Object" && name == "MemberwiseClone" && a.tag == Tag::Array) {
            const auto& src = array_items(a);
            const auto dst = alloc_array(static_cast<uint32_t>(src.size()));
            array_items(dst) = src;
            return dst;
        }
        if (type == "System.Buffer" && (name == "Memmove" || name == "BulkMoveWithWriteBarrier" ||
                                         name == "BulkMoveWithWriteBarrierInternal")) {
            require(a.tag == Tag::ElemRef && b.tag == Tag::ElemRef, "invalid Buffer copy");
            const uint32_t count = name == "BulkMoveWithWriteBarrierInternal" ? (c.bits / 8u) : c.bits;
            auto& dst = array_items({a.bits, Tag::Array});
            const auto& src = array_items({b.bits, Tag::Array});
            require(a.extra <= dst.size() && count <= dst.size() - a.extra &&
                    b.extra <= src.size() && count <= src.size() - b.extra, "Buffer copy bounds");
            if (count) std::memmove(dst.data() + a.extra, src.data() + b.extra, count * sizeof(Val));
            return {};
        }
        // Signature.Init QCall — initializes _arguments / calling convention on Signature.
        if (type == "System.Signature" && name == "Init") {
            return {};
        }
        // RuntimeTypeHandle QCalls and internalcalls.
        if (type == "System.RuntimeTypeHandle") {
            if (name == "GetActivationInfo") {
                // Args: ObjectHandleOnStack(rt), pfnAlloc*, allocArg*, pfnRef*, pfnVal*, ctorIsPublic*
                const Val rt = a.tag == Tag::Address ? deref(a) : a;
                require(rt.tag == Tag::Type && rt.bits, "missing type in GetActivationInfo");
                const auto spec = host.activation_info(rt.bits);
                if (!spec.supported || (!spec.has_default_ctor && !spec.is_value_type)) {
                    auto ex = new_exception(spec.error_type.empty() ? "System.MissingMethodException" : spec.error_type);
                    get_exception(ex).data.message = spec.error_message;
                    throw Thrown{ex, &caller, ins.il};
                }
                deref(b) = {rt.bits, Tag::FuncPtr, fn_alloc};
                deref(c) = {rt.bits, Tag::Type};
                deref(d) = spec.has_default_ctor ? Val{spec.default_ctor_id, Tag::FuncPtr, fn_ref_ctor} : Val{};
                deref(e) = (spec.is_value_type && spec.has_default_ctor)
                    ? Val{spec.default_ctor_id, Tag::FuncPtr, fn_val_ctor} : Val{};
                deref(f) = {spec.ctor_is_public ? 1u : 0u, Tag::Integer};
                return {};
            }
            if (name == "GetAttributes") {
                if (is_core_sentinel(a.bits)) {
                    const uint32_t tok = 0x02000000u | (a.bits & rid_mask);
                    return {graph.core.classes.at(tok).attributes, Tag::Integer};
                }
                return {host.type_attributes(a.bits), Tag::Integer};
            }
            if (name == "GetCorElementType" || name == "GetCorElementTypeImpl")
                return {cor_element_of(a.bits), Tag::Integer};
            if (name == "IsByRefLike") return {!is_core_sentinel(a.bits) && host.is_byref_like(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "IsGenericTypeDefinition") return {!is_core_sentinel(a.bits) && host.is_generic_type(a.bits) && host.contains_generic_parameters(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "HasInstantiation") return {!is_core_sentinel(a.bits) && host.is_generic_type(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "ContainsGenericVariables")
                return {!is_core_sentinel(a.bits) && host.contains_generic_parameters(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "IsGenericVariable")
                return {!is_core_sentinel(a.bits) && host.is_generic_parameter(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "HasElementType") {
                if (is_core_sentinel(a.bits)) return {0u, Tag::Integer};
                return {(host.is_array(a.bits) || host.is_byref(a.bits)) ? 1u : 0u, Tag::Integer};
            }
            if (name == "GetElementType" || name == "GetElementTypeHandle") {
                if (is_core_sentinel(a.bits)) return {};
                const uint32_t elem = host.element_type(a.bits);
                return elem ? Val{elem, Tag::Type} : Val{};
            }
            if (name == "GetBaseType") {
                if (is_core_sentinel(a.bits)) return {};
                const uint32_t base = host.base_type(a.bits);
                return base ? Val{base, Tag::Type} : Val{};
            }
            if (name == "IsComObject") return {0u, Tag::Integer};
            if (name == "IsByRef") return {!is_core_sentinel(a.bits) && host.is_byref(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "IsPointer") return {0u, Tag::Integer};
            if (name == "IsFunctionPointer") return {0u, Tag::Integer};
            if (name == "IsPrimitive") return {!is_core_sentinel(a.bits) && host.is_primitive(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "IsArray") return {!is_core_sentinel(a.bits) && host.is_array(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "IsValueType") return {!is_core_sentinel(a.bits) && host.is_value_type(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "IsInterface") return {!is_core_sentinel(a.bits) && host.is_interface(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "IsEquivalentTo") return {a.bits == b.bits ? 1u : 0u, Tag::Integer};
            if (name == "CanCastTo") {
                if (a.bits == b.bits) return {1u, Tag::Integer};
                if (is_core_sentinel(b.bits)) {
                    const uint32_t tok = 0x02000000u | (b.bits & rid_mask);
                    if (tok == graph.value_type_tok) return {!is_core_sentinel(a.bits) && host.is_value_type(a.bits) ? 1u : 0u, Tag::Integer};
                    if (tok == graph.object_tok) return {1u, Tag::Integer};
                    return {0u, Tag::Integer};
                }
                if (is_core_sentinel(a.bits)) return {0u, Tag::Integer};
                return {host.is_assignable_from(b.bits, a.bits) ? 1u : 0u, Tag::Integer};
            }
            if (name == "IsInstanceOfType") {
                if (!b.bits) return {0u, Tag::Integer};
                const uint32_t obj_type = b.tag == Tag::HostObj ? get_host_obj(b).type_id :
                                          b.tag == Tag::Text ? static_cast<uint32_t>(Kind::String) : 0u;
                if (!obj_type || is_core_sentinel(a.bits)) return {0u, Tag::Integer};
                return {host.is_assignable_from(a.bits, obj_type) ? 1u : 0u, Tag::Integer};
            }
        }
        if (type == "System.Runtime.CompilerServices.CastHelpers" &&
            name == "<IsInstanceOf_NoCacheLookup>g____PInvoke|4_0") {
            const auto value = deref(c);
            if (!value.bits || is_core_sentinel(a.bits)) return {};
            const auto source_type = value.tag == Tag::HostObj ? get_host_obj(value).type_id :
                                     value.tag == Tag::Text ? static_cast<uint32_t>(Kind::String) : 0u;
            return {source_type && host.is_assignable_from(a.bits, source_type) ? 1u : 0u, Tag::Integer};
        }
        if (type == "System.Runtime.CompilerServices.CastHelpers" && name == "IsNullableForType") {
            return {!is_core_sentinel(a.bits) && host.is_nullable_of_t(a.bits) &&
                    host.element_type(a.bits) == b.bits ? 1u : 0u, Tag::Integer};
        }
        if (type == "System.Runtime.CompilerServices.CastCache" && name == "TryGet") {
            // No process-wide cast cache is shared with the reference VM.
            return {2, Tag::Integer}; // MaybeCast, which dispatches the normal slow path.
        }
        if (type == "System.IntPtr" && name == "ToPointer") return deref(a);
        if (type == "System.Runtime.CompilerServices.TypeHandle") {
            if (name == "TypeHandleOf") {
                require(spec_arg != 0, "missing TypeHandleOf type argument");
                return {resolve_core_literal_type(spec_arg), Tag::Type};
            }
            if (name == "CanCastTo_NoCacheLookup") {
                if (a.bits == b.bits) return {1u, Tag::Integer};
                if (is_core_sentinel(b.bits)) {
                    const uint32_t tok = 0x02000000u | (b.bits & rid_mask);
                    if (tok == graph.value_type_tok) return {!is_core_sentinel(a.bits) && host.is_value_type(a.bits) ? 1u : 0u, Tag::Integer};
                    if (tok == graph.object_tok) return {1u, Tag::Integer};
                    return {0u, Tag::Integer};
                }
                if (is_core_sentinel(a.bits)) return {0u, Tag::Integer};
                return {host.is_assignable_from(b.bits, a.bits) ? 1u : 0u, Tag::Integer};
            }
            if (name == "GetCorElementType") return {cor_element_of(a.bits), Tag::Integer};
        }
        if (type == "System.RuntimeType") {
            if (name == "GetParentType") {
                if (is_core_sentinel(a.bits)) {
                    const auto tok = 0x02000000u | (a.bits & rid_mask);
                    const auto parent = graph.core.classes.at(tok).base;
                    return parent ? Val{resolve_core_literal_type(parent), Tag::Type} : Val{};
                }
                if (host.is_value_type(a.bits)) return {resolve_core_literal_type(graph.value_type_tok), Tag::Type};
                const auto parent = host.base_type(a.bits);
                return parent ? Val{parent, Tag::Type} : Val{};
            }
            if (name == "get_FullName") return add_string(format_arg_text(a));
            if (name == "get_Name") {
                if (is_core_sentinel(a.bits)) return add_string(format_arg_text(a));
                return add_string(host.type_name(a.bits, false));
            }
            if (name == "get_IsEnum") return {!is_core_sentinel(a.bits) && host.is_enum(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "get_IsActualEnum") return {!is_core_sentinel(a.bits) && host.is_enum(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "get_IsActualValueType") return {!is_core_sentinel(a.bits) && host.is_value_type(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "get_IsActualInterface") return {!is_core_sentinel(a.bits) && host.is_interface(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "get_IsByRefLike") return {!is_core_sentinel(a.bits) && host.is_byref_like(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "get_IsGenericType") return {!is_core_sentinel(a.bits) && host.is_generic_type(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "get_IsGenericParameter") return {!is_core_sentinel(a.bits) && host.is_generic_parameter(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "get_ContainsGenericParameters") return {!is_core_sentinel(a.bits) && host.contains_generic_parameters(a.bits) ? 1u : 0u, Tag::Integer};
            if (name == "get_IsFunctionPointer") return {0u, Tag::Integer};
            if (name == "GetEnumUnderlyingType") {
                const uint32_t u = host.enum_underlying_type(a.bits);
                return {u ? u : a.bits, Tag::Type};
            }
            if (name == "GetTypeCodeImpl") return {type_code_of(a.bits), Tag::Integer};
            if (name == "IsInstanceOfType") {
                if (!b.bits) return {0u, Tag::Integer};
                const uint32_t obj_type = b.tag == Tag::HostObj ? get_host_obj(b).type_id :
                                          b.tag == Tag::Text ? static_cast<uint32_t>(Kind::String) : 0u;
                if (!obj_type || is_core_sentinel(a.bits)) return {0u, Tag::Integer};
                return {host.is_assignable_from(a.bits, obj_type) ? 1u : 0u, Tag::Integer};
            }
            if (name == "IsAssignableFrom") {
                if (!b.bits) return {0u, Tag::Integer};
                if (a.bits == b.bits) return {1u, Tag::Integer};
                if (is_core_sentinel(a.bits)) {
                    const uint32_t tok = 0x02000000u | (a.bits & rid_mask);
                    if (tok == graph.value_type_tok) return {!is_core_sentinel(b.bits) && host.is_value_type(b.bits) ? 1u : 0u, Tag::Integer};
                    if (tok == graph.object_tok) return {1u, Tag::Integer};
                    return {0u, Tag::Integer};
                }
                if (is_core_sentinel(b.bits)) return {0u, Tag::Integer};
                return {host.is_assignable_from(a.bits, b.bits) ? 1u : 0u, Tag::Integer};
            }
        }
        if (type == "System.Reflection.RuntimeConstructorInfo") {
            const auto& cand = load_ctor(a.bits);
            if (name == "get_Attributes") return {cand.attributes, Tag::Integer};
            if (name == "get_CallingConvention") return {cand.calling_conv, Tag::Integer};
            if (name == "get_DeclaringType") return {cand.owner_type, Tag::Type};
            if (name == "get_Name") return add_string(cand.is_static ? u".cctor" : u".ctor");
        }
        if (type == "System.Reflection.RuntimeParameterInfo" || type == "System.Reflection.ParameterInfo") {
            require(a.tag == Tag::Param, "expected RuntimeParameterInfo");
            const auto& cand = load_ctor(a.bits);
            require(a.extra < cand.param_types.size(), "parameter index out of range");
            if (name == "get_ParameterType") return {cand.param_types[a.extra], Tag::Type};
            if (name == "get_IsOptional")
                return {a.extra < cand.param_optional.size() && cand.param_optional[a.extra] ? 1u : 0u, Tag::Integer};
            if (name == "get_HasDefaultValue")
                return {a.extra < cand.param_has_default.size() && cand.param_has_default[a.extra] ? 1u : 0u, Tag::Integer};
            if (name == "get_DefaultValue") {
                if (a.extra < cand.param_has_default.size() && cand.param_has_default[a.extra] &&
                    a.extra < cand.param_defaults.size())
                    return add_host_obj(cand.param_defaults[a.extra]);
                return slots[3]; // DBNull.Value
            }
            if (name == "IsDefined") {
                if (b.tag == Tag::Type && b.bits == resolve_core_literal_type(graph.param_array_attr_tok))
                    return {a.extra < cand.param_is_param_array.size() && cand.param_is_param_array[a.extra] ? 1u : 0u, Tag::Integer};
                return {0u, Tag::Integer};
            }
        }
        // System.Convert primitive widening inside InvokeUtils.ConvertOrWiden!
        if (type == "System.Convert") {
            uint32_t cor = 0;
            if (name == "ToBoolean") cor = 2;
            else if (name == "ToChar") cor = 3;
            else if (name == "ToSByte") cor = 4;
            else if (name == "ToByte") cor = 5;
            else if (name == "ToInt16") cor = 6;
            else if (name == "ToUInt16") cor = 7;
            else if (name == "ToInt32") cor = 8;
            else if (name == "ToUInt32") cor = 9;
            else if (name == "ToInt64") cor = 10;
            else if (name == "ToUInt64") cor = 11;
            else if (name == "ToSingle") cor = 12;
            else if (name == "ToDouble") cor = 13;
            if (cor) {
                LinkedCtorInvoke::HostException hx;
                const auto converted = host.convert_primitive(get_host_obj(a), cor, hx);
                if (!hx.type_name.empty()) throw Thrown{wrap_host_exception(hx), &caller, ins.il};
                return add_host_obj(converted);
            }
        }
        // Core QCall boundary: RuntimeMethodHandle.InvokeMethod(targetHandle, void** args, sigHandle, isConstructor, resultHandle)
        if (type == "System.RuntimeMethodHandle" && name == "InvokeMethod") {
            const Val sig = deref(c);
            require(sig.tag == Tag::Signature && sig.bits, "missing Signature in InvokeMethod");
            const auto& cand = load_ctor(sig.bits);
            std::vector<LinkedCtorInvoke::HostValue> invoke_args;
            invoke_args.reserve(cand.param_types.size());
            if (!cand.param_types.empty()) {
                require(b.tag == Tag::ByRefSlot || b.tag == Tag::RawPtr, "invalid args buffer in InvokeMethod");
                for (uint32_t i = 0; i < cand.param_types.size(); ++i) {
                    const Val loc = b.tag == Tag::ByRefSlot
                        ? Val{b.bits, Tag::ByRefSlot, b.extra + i}
                        : Val{b.bits, Tag::RawPtr, b.extra + i * 8u};
                    Val item = deref(loc);
                    // Unwrap ByReference created over an Address/ElemRef/RawPtr/CopyBackBuf or HostObj.
                    if (item.tag == Tag::Address || item.tag == Tag::ElemRef ||
                        item.tag == Tag::RawPtr || item.tag == Tag::CopyBackBuf)
                        item = deref(item);
                    invoke_args.push_back(item.bits ? get_host_obj(item) : LinkedCtorInvoke::HostValue{});
                }
            }
            LinkedCtorInvoke::HostException hx;
            const auto constructed = host.invoke_ctor(cand.id, invoke_args, hx);
            if (!hx.type_name.empty()) throw Thrown{wrap_host_exception(hx), &caller, ins.il};
            deref(e) = add_host_obj(constructed);
            return {};
        }
        // InvokeFunc_RefArgs::Invoke(Object, IntPtr*) — invokes stored InterpretedInvoke_Constructor delegate!
        if (type == "System.Reflection.InvokerEmitUtil+InvokeFunc_RefArgs" && name == "Invoke") {
            require(a.tag == Tag::Delegate && delegate_fn.count(a.bits), "invalid InvokeFunc_RefArgs delegate");
            const uint32_t fn_tok = delegate_fn.at(a.bits);
            const auto& target_fn = graph.functions.at(fn_tok);
            Args dargs{};
            dargs[0] = delegate_target.at(a.bits);
            dargs[1] = b;
            dargs[2] = c;
            emit(caller, ins, *target_fn.method, "enter");
            try {
                const Val res = run(target_fn, dargs, 1, 0);
                emit(caller, ins, *target_fn.method, "return");
                return res;
            } catch (...) {
                emit(caller, ins, *target_fn.method, "unwind");
                throw;
            }
        }
        if (type == "System.Reflection.InvokerEmitUtil+InvokeFunc_RefArgs" && name == ".ctor") {
            // Handled in invoke() constructor path.
            return a;
        }
        throw metadata::ParseError{5, m.signature_offset, "unbound CoreLib reflection service"};
    }

    Val call_method(const Method& caller, const Instruction& ins, const Method& target,
                    Args& args, uint32_t depth, uint32_t caller_spec) {
        const bool is_new = ins.op == 0x73;
        const auto record_slot = static_cast<uint32_t>(slots.size());
        const bool is_struct_ctor = is_new && (
            target.type == "System.ReadOnlySpan`1" || target.type == "System.Span`1" ||
            target.type == "System.RuntimeTypeHandle" || target.type == "System.RuntimeMethodHandleInternal" ||
            target.type == "System.RuntimeFieldHandleInternal" ||
            target.type == "System.Runtime.CompilerServices.TypeHandle" ||
            target.type == "System.Runtime.CompilerServices.ObjectHandleOnStack" ||
            target.type == "System.Runtime.CompilerServices.QCallTypeHandle" ||
            target.type == "System.Runtime.CompilerServices.StringHandleOnStack" ||
            target.type == "System.Runtime.GCFrameRegistration");

        if (is_struct_ctor) {
            slots.emplace_back();
            args[0] = {record_slot, Tag::Address};
        } else if (is_new) {
            if (target.type == "System.DefaultBinder") {
                args[0] = {1, Tag::Binder};
            } else if (target.type == "System.DefaultBinder+BinderState") {
                binder_states.emplace_back();
                args[0] = {static_cast<uint32_t>(binder_states.size() - 1), Tag::BinderState};
            } else if (target.type == "System.RuntimeType+CompositeCacheEntry") {
                args[0] = {1, Tag::CompositeCache};
            } else if (target.type == "System.RuntimeType+ActivatorCache") {
                const uint32_t base = static_cast<uint32_t>(slots.size());
                slots.resize(base + 5);
                act_caches.emplace_back();
                args[0] = {static_cast<uint32_t>(act_caches.size() - 1), Tag::ActivatorCache, base};
            } else if (target.type == "System.Reflection.MethodBaseInvoker") {
                const uint32_t base = static_cast<uint32_t>(slots.size());
                slots.resize(base + 10);
                invokers.emplace_back();
                args[0] = {static_cast<uint32_t>(invokers.size() - 1), Tag::Invoker, base};
            } else if (target.type == "System.Signature") {
                require(args[1].tag == Tag::Ctor && args[1].bits, "Signature.ctor requires RuntimeConstructorInfo");
                args[0] = {args[1].bits, Tag::Signature};
            } else if (target.type == "System.Reflection.InvokerEmitUtil+InvokeFunc_RefArgs") {
                const uint32_t id = next_delegate_id++;
                delegate_target[id] = args[1];
                delegate_fn[id] = args[2].bits;
                return {id, Tag::Delegate};
            } else {
                // Exception constructor!
                args[0] = new_exception(target.type);
            }
        }
        if (target.type == "System.RuntimeType+ListBuilder`1" && target.name == ".ctor") {
            const uint32_t base = static_cast<uint32_t>(slots.size());
            slots.resize(base + 4);
            deref(args[0]) = {base, Tag::ListBuilder};
        }
        if (target.type == "System.Span`1" && target.name == ".ctor") {
            // Normalize Span<T> constructors: (ref T), (ref T, int), (void*, int).
            const uint32_t len = target.parameter_count == 1 ? 1u : args[2].bits;
            const Val sp = make_span(args[1], len, 8);
            deref(args[0]) = sp;
            if (is_struct_ctor) {
                slots.resize(record_slot);
                return sp;
            }
            return {};
        }
        if (target.type == "System.ReadOnlySpan`1" && target.name == ".ctor") {
            const uint32_t len = target.parameter_count == 1 ? 1u : args[2].bits;
            const Val sp = make_span(args[1], len, 8);
            deref(args[0]) = sp;
            if (is_struct_ctor) {
                slots.resize(record_slot);
                return sp;
            }
            return {};
        }
        if ((target.type == "System.ReadOnlySpan`1" || target.type == "System.Span`1") &&
            target.name == "op_Implicit") {
            if (args[0].tag == Tag::Span) return args[0];
            if (!args[0].bits) return make_span({}, 0, 8);
            const auto& arr = array_items(args[0]);
            return make_span({args[0].bits, Tag::ElemRef, 0}, static_cast<uint32_t>(arr.size()), 8);
        }
        if ((target.type == "System.ReadOnlySpan`1" || target.type == "System.Span`1") &&
            target.name == "get_Item") {
            return span_elem_ref(get_span(args[0]), args[1].bits);
        }
        if ((target.type == "System.ReadOnlySpan`1" || target.type == "System.Span`1") &&
            target.name == "get_Length") {
            return {get_span(args[0]).length, Tag::Integer};
        }
        if ((target.type == "System.ReadOnlySpan`1" || target.type == "System.Span`1") &&
            target.name == "get_IsEmpty") {
            return {get_span(args[0]).length == 0 ? 1u : 0u, Tag::Integer};
        }
        if ((target.type == "System.ReadOnlySpan`1" || target.type == "System.Span`1") &&
            target.name == "Slice") {
            const auto& sp = get_span(args[0]);
            const uint32_t start = args[1].bits;
            const uint32_t len = target.parameter_count == 2 ? args[2].bits : (sp.length - start);
            require(start <= sp.length && len <= sp.length - start, "Span.Slice bounds");
            const Val new_base = start == 0 ? sp.base : span_elem_ref(sp, start);
            return make_span(new_base, len, sp.elem_stride);
        }
        if (target.type == "<PrivateImplementationDetails>" &&
            (target.name == "InlineArrayAsSpan" || target.name == "InlineArrayAsReadOnlySpan")) {
            return make_span(args[0], args[1].bits, 8);
        }
        if (target.type == "System.ByReference" && target.name == "Create") {
            return args[0];
        }
        if (target.type == "System.Runtime.CompilerServices.ObjectHandleOnStack" && target.name == "Create") {
            return args[0];
        }
        if (target.type == "System.Array" && target.name == "Empty") {
            return alloc_array(0);
        }
        if (target.type == "System.Array" && target.name == "Resize") {
            auto& arr_slot = deref(args[0]);
            const uint32_t new_len = args[1].bits;
            const Val next = alloc_array(new_len);
            if (arr_slot.bits) {
                const auto& old_items = array_items(arr_slot);
                auto& new_items = array_items(next);
                const size_t copy_n = std::min(old_items.size(), new_items.size());
                std::copy_n(old_items.begin(), copy_n, new_items.begin());
            }
            arr_slot = next;
            return {};
        }

        if (target.type == "System.Runtime.GCFrameRegistration" && target.name == ".ctor") {
            require(args[0].tag == Tag::Address, "invalid GC frame initialization");
            deref(args[0]) = {1, Tag::GcFrameReg};
        }
        const auto spec_it = graph.method_spec_arg.find(ins.operand);
        const uint32_t next_spec = spec_it != graph.method_spec_arg.end() ? spec_it->second : caller_spec;

        const auto fn_it = graph.functions.find(target.token);
        if (fn_it == graph.functions.end()) {
            emit(caller, ins, target, "service");
            return service(caller, ins, target, args, next_spec);
        }

        emit(caller, ins, target, "enter");
        Val res{};
        try {
            res = run(fn_it->second, args, depth + 1, next_spec);
        } catch (...) {
            emit(caller, ins, target, "unwind");
            throw;
        }
        emit(caller, ins, target, "return");
        if (is_struct_ctor) {
            res = slots.at(record_slot);
            slots.resize(record_slot);
            return res;
        }
        return is_new ? args[0] : res;
    }

    static bool compare_i32(uint32_t op, uint32_t a, uint32_t b) {
        const auto sa = static_cast<int32_t>(a);
        const auto sb = static_cast<int32_t>(b);
        switch (op) {
        case 0x2e: case 0xfe01: return a == b;
        case 0x2f: return sa >= sb;
        case 0x30: case 0xfe02: return sa > sb;
        case 0x31: return sa <= sb;
        case 0x32: case 0xfe04: return sa < sb;
        case 0x33: return a != b;
        case 0x34: return a >= b;
        case 0x35: case 0xfe03: return a > b;
        case 0x36: return a <= b;
        case 0x37: case 0xfe05: return a < b;
        default: throw metadata::ParseError{5, 0, "unsupported reflection comparison"};
        }
    }

    // Run a range of instructions inside `fn` (used for main body, EH filter, and EH finally).
    enum class LoopMode { Normal, Filter, Finally };

    Val run_region(const Function& fn, uint32_t start_pc, uint32_t base, uint32_t locals_base,
                   uint32_t depth, uint32_t spec_arg, LoopMode mode, Val initial_ex = {},
                   Thrown* active_ex = nullptr) {
        const auto& method = *fn.method;
        std::array<Val, max_stack> stack{};
        uint32_t top = 0;
        const auto push = [&](Val v) {
            require(top < stack.size(), "reflection eval stack overflow");
            stack[top++] = v;
        };
        const auto pop = [&]() {
            require(top > 0, "reflection eval stack underflow");
            return stack[--top];
        };
        if (mode == LoopMode::Filter) push(initial_ex);

        uint32_t pc = start_pc;
        std::optional<Thrown> caught;
        if (active_ex) caught = *active_ex;

        for (;;) {
            try {
                for (;;) {
                    require(pc < fn.code.size(), "reflection PC out of bounds");
                    const auto& ins = fn.code[pc];
                    step(method, ins.il);
                    const uint32_t op = ins.op;
                    const uint32_t id = ins.operand;
                    bool jump = false;

                    switch (op) {
                    case 0x00: break; // nop
                    case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0xfe09:
                        push(slots.at(base + id)); break;
                    case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0xfe0c:
                        push(slots.at(locals_base + id)); break;
                    case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: case 0xfe0e:
                        slots.at(locals_base + id) = pop(); break;
                    case 0x0f: case 0xfe0a:
                        push({base + id, Tag::Address}); break;
                    case 0x10: case 0xfe0b:
                        slots.at(base + id) = pop(); break;
                    case 0x12: case 0xfe0d:
                        push({locals_base + id, Tag::Address}); break;
                    case 0x14: push({}); break;
                    case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
                    case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                        push({id, Tag::Integer}); break;
                    case 0x25: { const Val v = pop(); push(v); push(v); break; }
                    case 0x26: pop(); break;
                    case 0x28: case 0x6f: case 0x73: {
                        const auto& target = graph.call_target(method, ins);
                        const uint32_t count = target.parameter_count + ((target.flags & 0x10u) == 0 ? 1u : 0u);
                        Args inputs{};
                        require(count <= inputs.size(), "reflection call argument limit");
                        for (uint32_t i = count; i > static_cast<uint32_t>(op == 0x73); --i) inputs[i - 1] = pop();
                        if (op == 0x6f && !inputs[0].bits) {
                            auto ex = new_exception("System.NullReferenceException");
                            throw Thrown{ex, &method, ins.il};
                        }
                        const Val res = call_method(method, ins, target, inputs, depth, spec_arg);
                        if (op == 0x73 || graph.has_return(target)) push(res);
                        break;
                    }
                    case 0x29: {
                        // calli inside ActivatorCache (CreateUninitializedObject / CallRefConstructor / CallValueConstructor)
                        const Val fn_ptr = pop();
                        const Val arg0 = pop();
                        require(fn_ptr.tag == Tag::FuncPtr, "invalid calli function pointer");
                        if (fn_ptr.extra == fn_corelib) {
                            const auto& stub = graph.functions.at(fn_ptr.bits);
                            Args sargs{};
                            sargs[0] = arg0;
                            emit(method, ins, *stub.method, "enter");
                            try {
                                const Val res = run(stub, sargs, depth + 1, 0);
                                emit(method, ins, *stub.method, "return");
                                if (graph.has_return(*stub.method)) push(res);
                            } catch (...) {
                                emit(method, ins, *stub.method, "unwind");
                                throw;
                            }
                        } else if (fn_ptr.extra == fn_alloc) {
                            const auto hv = host.allocate_uninitialized(fn_ptr.bits);
                            push(add_host_obj(hv));
                        } else if (fn_ptr.extra == fn_ref_ctor) {
                            LinkedCtorInvoke::HostException hx;
                            auto& hv = get_host_obj(arg0);
                            if (hv.kind == Kind::BoxedStruct)
                                host.call_default_val_ctor(fn_ptr.bits, hv, hx);
                            else
                                host.call_default_ref_ctor(fn_ptr.bits, hv, hx);
                            if (!hx.type_name.empty()) throw Thrown{wrap_host_exception(hx), &method, ins.il};
                        } else if (fn_ptr.extra == fn_val_ctor) {
                            LinkedCtorInvoke::HostException hx;
                            auto& cell = deref(arg0);
                            auto& hv = get_host_obj(cell);
                            host.call_default_val_ctor(fn_ptr.bits, hv, hx);
                            if (!hx.type_name.empty()) throw Thrown{wrap_host_exception(hx), &method, ins.il};
                        } else {
                            require(false, "unknown calli function pointer kind");
                        }
                        break;
                    }
                    case 0x2a: {
                        require(mode == LoopMode::Normal, "ret inside filter or finally");
                        const Val v = graph.has_return(method) ? pop() : Val{};
                        require(top == 0, "unbalanced stack on reflection ret");
                        return v;
                    }
                    case 0x2b: case 0x38: jump = true; break;
                    case 0x2c: case 0x39: jump = !pop().bits; break;
                    case 0x2d: case 0x3a: jump = pop().bits != 0; break;
                    case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x33: case 0x34:
                    case 0x35: case 0x36: case 0x37: case 0x3b: case 0x3c: case 0x3d: case 0x3e:
                    case 0x3f: case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: {
                        const Val b = pop(), a = pop();
                        jump = compare_i32(op > 0x37 ? op - 13u : op, a.bits, b.bits);
                        break;
                    }
                    case 0x45: {
                        const uint32_t idx = pop().bits;
                        pc = idx < ins.targets.size() ? ins.targets[idx] : pc + 1;
                        continue;
                    }
                    case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4d: case 0x50: {
                        const Val v = deref(pop());
                        if (op == 0x47) push({v.bits & 0xffu, Tag::Integer});
                        else if (op == 0x48) push({static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v.bits))), Tag::Integer});
                        else if (op == 0x49) push({v.bits & 0xffffu, Tag::Integer});
                        else push(v);
                        break;
                    }
                    case 0x51: case 0x52: case 0x53: case 0x54: case 0xdf: {
                        const Val v = pop();
                        const Val loc = pop();
                        deref(loc) = v;
                        break;
                    }
                    case 0x58: case 0x59: case 0x5a: case 0x5c: case 0x5d: case 0x5f: case 0x60:
                    case 0x61: case 0x62: case 0x63: case 0x64: case 0xd8: case 0xd9: case 0xda: case 0xdb: {
                        const Val b = pop(), a = pop();
                        if ((a.tag == Tag::Type || a.tag == Tag::MethodTable) && op == 0x5f && b.bits == 2u) {
                            // CLR runtime handles encode type descriptors in bit 1 of aligned pointers.
                            // Local metadata RIDs and projected handles have no such alignment.
                            push({!is_core_sentinel(a.bits) && host.is_byref(a.bits) ? 2u : 0u, Tag::Integer});
                            break;
                        }
                        if (a.tag == Tag::ElemRef && op == 0x5f && b.bits < 8u) {
                            // RVA pointers are represented by array handles. Test the aligned
                            // offset, never the unrelated low bits of an invocation-local ID.
                            push({a.extra & b.bits, Tag::Integer});
                            break;
                        }
                        if (a.tag == Tag::RawPtr && op == 0x58) {
                            push({a.bits, Tag::RawPtr, a.extra + b.bits});
                            break;
                        }
                        if (a.tag == Tag::ByRefSlot && op == 0x58) {
                            require((b.bits % 8u) == 0, "unaligned StackAllocatedByRefs offset");
                            push({a.bits, Tag::ByRefSlot, a.extra + (b.bits / 8u)});
                            break;
                        }
                        uint32_t res = 0;
                        switch (op) {
                        case 0x58: res = a.bits + b.bits; break;
                        case 0x59: res = a.bits - b.bits; break;
                        case 0x5a: case 0xd8: case 0xd9: res = a.bits * b.bits; break;
                        case 0x5c: require(b.bits != 0, "div zero"); res = a.bits / b.bits; break;
                        case 0x5d: require(b.bits != 0, "rem zero"); res = a.bits % b.bits; break;
                        case 0x5f: res = a.bits & b.bits; break;
                        case 0x60: res = a.bits | b.bits; break;
                        case 0x61: res = a.bits ^ b.bits; break;
                        case 0x62: res = a.bits << (b.bits & 31u); break;
                        case 0x63: res = static_cast<uint32_t>(static_cast<int32_t>(a.bits) >> (b.bits & 31u)); break;
                        case 0x64: res = a.bits >> (b.bits & 31u); break;
                        default: require(false, "unsupported arithmetic");
                        }
                        push({res, Tag::Integer});
                        break;
                    }
                    case 0x66: push({~pop().bits, Tag::Integer}); break;
                    case 0x67: push({static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(pop().bits))), Tag::Integer}); break;
                    case 0x68: push({static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(pop().bits))), Tag::Integer}); break;
                    case 0xe0: case 0xd3: {
                        // A pointer to an inline byref buffer addresses its first element.
                        const auto loc = pop();
                        if (loc.tag == Tag::Address && deref(loc).tag == Tag::ByRefSlot)
                            push(deref(loc));
                        else push(loc);
                        break;
                    }
                    case 0x69: case 0x6a: case 0x6d: case 0x6e: break;
                    case 0xd1: push({pop().bits & 0xffffu, Tag::Integer}); break;
                    case 0xd2: push({pop().bits & 0xffu, Tag::Integer}); break;
                    case 0x71: {
                        // ldobj (e.g. ldobj ActivatorCache or ldobj !!0 in Activator.CreateInstance<T>)
                        const Val loc = pop();
                        push(deref(loc));
                        break;
                    }
                    case 0x81: {
                        // stobj (e.g. stobj ByReference)
                        const Val v = pop();
                        const Val loc = pop();
                        deref(loc) = v;
                        break;
                    }
                    case 0x72: {
                        auto& lit = literals[id];
                        if (!lit.bits) {
                            auto text = metadata::UserStringHeap(graph.core.pe).read(id, method.il_offset + ins.il + 1, 2048);
                            lit = add_string(std::move(text));
                        }
                        push(lit);
                        break;
                    }
                    case 0x74: {
                        // castclass
                        const Val v = pop();
                        if (v.bits) {
                            if (id == graph.runtime_type_tok) require(v.tag == Tag::Type, "castclass RuntimeType failed");
                            else if (id == graph.runtime_ctor_tok || id == graph.ctor_info_tok)
                                require(v.tag == Tag::Ctor, "castclass ConstructorInfo failed");
                            else if (id == graph.activator_cache_tok)
                                require(v.tag == Tag::ActivatorCache, "castclass ActivatorCache failed");
                        }
                        push(v);
                        break;
                    }
                    case 0x75: {
                        // isinst
                        const Val v = pop();
                        if (!v.bits) { push({}); break; }
                        bool match = false;
                        if (id == graph.runtime_type_tok) match = (v.tag == Tag::Type);
                        else if (id == graph.runtime_ctor_tok || id == graph.ctor_info_tok || id == graph.method_base_tok)
                            match = (v.tag == Tag::Ctor);
                        else if (id == graph.composite_cache_tok) match = (v.tag == Tag::CompositeCache);
                        else if (id == graph.type_builder_tok || id == graph.signature_type_tok) match = false;
                        else if (id == graph.activator_cache_tok || (id >> 24) == 27)
                            match = (v.tag == Tag::ActivatorCache);
                        else if (v.tag == Tag::Exception)
                            match = graph.is_exception_assignable(get_exception(v).data.type_name, id);
                        else if (id == graph.string_tok) match = (v.tag == Tag::Text);
                        push(match ? v : Val{});
                        break;
                    }
                    case 0x7a: {
                        const Val ex = pop();
                        require(ex.tag == Tag::Exception && ex.bits, "throw requires Exception");
                        emit(method, ins, method, "throw");
                        throw Thrown{ex, &method, ins.il};
                    }
                    case 0xfe1a: {
                        require(caught.has_value(), "rethrow outside catch");
                        emit(method, ins, method, "throw");
                        throw *caught;
                    }
                    case 0xfe11: {
                        require(mode == LoopMode::Filter, "endfilter outside filter");
                        return pop();
                    }
                    case 0xdc: {
                        require(mode == LoopMode::Finally, "endfinally outside finally");
                        return {};
                    }
                    case 0xdd: case 0xde: {
                        // leave / leave.s: run enclosing finally blocks before transferring to target.
                        top = 0;
                        const uint32_t dest = ins.target;
                        for (const auto& h : fn.handlers) {
                            if (h.catch_type == 0 && h.filter == UINT32_MAX && !h.fault &&
                                pc >= h.begin && pc < h.end && (dest < h.begin || dest >= h.end)) {
                                run_region(fn, h.handler, base, locals_base, depth, spec_arg, LoopMode::Finally);
                            }
                        }
                        pc = dest;
                        continue;
                    }
                    case 0x7b: case 0x7c: push(read_field(pop(), id, op == 0x7c, nullptr)); break;
                    case 0x7d: { const Val v = pop(); read_field(pop(), id, false, &v); break; }
                    case 0x7e: case 0x7f: {
                        const auto& t = graph.core.tables;
                        require((id >> 24) == 4, "expected CoreLib static FieldDef");
                        const auto fname = t.string(t.get(4, id & rid_mask, 1));
                        const auto fowner = graph.core.owners.at(id);
                        const auto& oname = graph.name_by_type.at(fowner);
                        if (oname == "System.Type" && fname == "EmptyTypes") push(slots[4]);
                        else if (oname == "System.Type" && fname == "Missing") push(slots[2]);
                        else if (oname == "System.DBNull" && fname == "Value") push(slots[3]);
                        else if (oname == "System.Type" && fname == "<DefaultBinder>k__BackingField")
                            push(op == 0x7e ? slots[1] : Val{1, Tag::Address});
                        else if (oname == "System.IntPtr" && fname == "Zero") push({0, Tag::Integer});
                        else if (oname == "System.String" && fname == "Empty") push(add_string(u""));
                        else if (oname == "System.SR" && fname == "s_usingResourceKeys") push({0, Tag::Integer});
                        else if (oname == "System.BitConverter" && fname == "IsLittleEndian") push({1, Tag::Integer});
                        else if (oname == "System.LocalAppContextSwitches") {
                            auto& slot = switch_slots[id];
                            if (!slot) {
                                slot = static_cast<uint32_t>(slots.size());
                                slots.emplace_back();
                            }
                            push(op == 0x7e ? slots[slot] : Val{slot, Tag::Address});
                        }
                        else push({0, Tag::Integer});
                        break;
                    }
                    case 0x80: pop(); break;
                    case 0x8c: {
                        // box: no-op for ActivatorCache/Object; box IntPtr if needed
                        const Val v = pop();
                        if (v.tag == Tag::ActivatorCache || v.tag == Tag::HostObj || v.tag == Tag::Text) push(v);
                        else push(v);
                        break;
                    }
                    case 0xa5: {
                        // unbox.any: pass through ActivatorCache
                        push(pop());
                        break;
                    }
                    case 0x8d: push(alloc_array(pop().bits)); break;
                    case 0x8e: push({static_cast<uint32_t>(array_items(pop()).size()), Tag::Integer}); break;
                    case 0x8f: {
                        const uint32_t idx = pop().bits;
                        const Val arr = pop();
                        require(idx < array_items(arr).size(), "ldelema bounds");
                        push({arr.bits, Tag::ElemRef, idx});
                        break;
                    }
                    case 0x90: case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x9a: case 0xa3: {
                        const uint32_t idx = pop().bits;
                        const Val arr = pop();
                        auto& items = array_items(arr);
                        require(idx < items.size(), "ldelem bounds");
                        push(items[idx]);
                        break;
                    }
                    case 0x9c: case 0x9d: case 0x9e: case 0xa2: case 0xa4: {
                        const Val val = pop();
                        const uint32_t idx = pop().bits;
                        const Val arr = pop();
                        auto& items = array_items(arr);
                        require(idx < items.size(), "stelem bounds");
                        items[idx] = val;
                        break;
                    }
                    case 0xd0: {
                        if ((id >> 24) == 4) push({id, Tag::Field});
                        else if ((id >> 24) == 27) {
                            if (spec_arg) {
                                push({resolve_core_literal_type(spec_arg), Tag::Type});
                                break;
                            }
                            require(generic_t_type != 0, "missing generic T for Activator.CreateInstance<T>");
                            push({generic_t_type, Tag::Type});
                        } else {
                            require((id >> 24) == 2, "unsupported ldtoken operand");
                            push({resolve_core_literal_type(id), Tag::Type});
                        }
                        break;
                    }
                    case 0xfe06: {
                        // ldftn
                        push({id, Tag::FuncPtr, fn_corelib});
                        break;
                    }
                    case 0xfe0f: {
                        // localloc
                        const uint32_t byte_count = pop().bits;
                        const uint32_t word_count = std::max(1u, (byte_count + 7u) / 8u);
                        require(word_count <= 4096 && raw_buffers.size() < 2048, "reflection localloc budget");
                        raw_buffers.emplace_back(word_count);
                        push({static_cast<uint32_t>(raw_buffers.size() - 1), Tag::RawPtr, 0});
                        break;
                    }
                    case 0xfe15: {
                        // initobj
                        const Val loc = pop();
                        if ((id >> 24) == 2) {
                            const auto& tname = graph.name_by_type.at(id);
                            if (tname == "System.Reflection.MethodBase+StackAllocatedByRefs") {
                                byref_bufs.emplace_back();
                                deref(loc) = {static_cast<uint32_t>(byref_bufs.size() - 1), Tag::ByRefSlot, 0};
                                break;
                            }
                            if (tname == "System.Reflection.MethodBase+StackAllocatedArgumentsWithCopyBack") {
                                copyback_bufs.emplace_back();
                                deref(loc) = {static_cast<uint32_t>(copyback_bufs.size() - 1), Tag::CopyBackBuf, 0};
                                break;
                            }
                            if (tname == "System.RuntimeType+ActivatorCache") {
                                const uint32_t cache_base = static_cast<uint32_t>(slots.size());
                                slots.resize(cache_base + 5);
                                act_caches.emplace_back();
                                deref(loc) = {static_cast<uint32_t>(act_caches.size() - 1), Tag::ActivatorCache, cache_base};
                                break;
                            }
                        }
                        if ((id >> 24) == 27 && method.type == "System.Activator" &&
                            method.name == "CreateInstance" && generic_t_type != 0) {
                            // initobj !!0 for value type T in Activator.CreateInstance<T>()!
                            deref(loc) = add_host_obj(host.init_default_value(generic_t_type));
                            break;
                        }
                        deref(loc) = {};
                        break;
                    }
                    case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: {
                        const Val b = pop(), a = pop();
                        push({compare_i32(op, a.bits, b.bits) ? 1u : 0u, Tag::Integer});
                        break;
                    }
                    case 0xfe1c: push({8u, Tag::Integer}); break; // sizeof
                    default:
                        throw metadata::ParseError{5, 0, "unsupported CoreLib reflection opcode"};
                    }
                    pc = jump ? ins.target : pc + 1;
                }
            } catch (const Thrown& ex) {
                if (mode != LoopMode::Normal) throw;
                bool handled = false;
                uint32_t catch_pc = 0;
                const auto& ex_type = get_exception(ex.ex).data.type_name;
                for (size_t hi = 0; hi < fn.handlers.size(); ++hi) {
                    const auto& h = fn.handlers[hi];
                    if (pc < h.begin || pc >= h.end) continue;
                    if (h.catch_type == 0 && h.filter == UINT32_MAX && !h.fault) {
                        // Finally during unwind — run it now before looking at outer handlers.
                        run_region(fn, h.handler, base, locals_base, depth, spec_arg, LoopMode::Finally);
                        continue;
                    }
                    bool match = false;
                    if (h.filter != UINT32_MAX) {
                        const Val verdict = run_region(fn, h.filter, base, locals_base, depth, spec_arg,
                                                       LoopMode::Filter, ex.ex);
                        match = (verdict.bits != 0);
                    } else if (h.catch_type != 0) {
                        match = graph.is_exception_assignable(ex_type, h.catch_type);
                    }
                    if (match) {
                        handled = true;
                        catch_pc = h.handler;
                        caught = ex;
                        break;
                    }
                }
                if (!handled) throw;
                top = 0;
                push(ex.ex);
                pc = catch_pc;
            }
        }
    }

    Val run(const Function& fn, const Args& args, uint32_t depth, uint32_t spec_arg) {
        const auto& method = *fn.method;
        if (depth > max_frames || depth > options.max_depth)
            throw ir::Error{7, method.token, 0, "reflection call depth limit", &graph.core.image};
        const uint32_t argc = method.parameter_count + ((method.flags & 0x10u) == 0 ? 1u : 0u);
        require(argc <= args.size(), "reflection frame argument limit");
        const uint32_t base = static_cast<uint32_t>(slots.size());
        const uint32_t locals_base = base + argc;
        if (slots.size() + argc + method.local_count > 65536)
            throw ir::Error{7, method.token, 0, "reflection stack frame limit", &graph.core.image};
        slots.resize(locals_base + method.local_count);
        for (uint32_t i = 0; i < argc; ++i) slots[base + i] = args[i];
        Val res{};
        try {
            res = run_region(fn, 0, base, locals_base, depth, spec_arg, LoopMode::Normal);
        } catch (...) {
            slots.resize(base);
            throw;
        }
        // Slot-backed caches and builders can still be referenced by caller frames.
        return res;
    }

    void execute_entry(LinkedCtorInvoke::Entry entry) {
        using E = LinkedCtorInvoke::Entry;
        Args args{};
        const Method* target = graph.root;

        const auto make_type_arr = [&]() -> Val {
            if (!req.has_type_args) return {};
            const Val arr = alloc_array(static_cast<uint32_t>(req.type_args.size()));
            auto& items = array_items(arr);
            for (size_t i = 0; i < req.type_args.size(); ++i)
                items[i] = req.type_args[i] ? Val{req.type_args[i], Tag::Type} : Val{};
            return arr;
        };
        const auto make_obj_arr = [&]() -> Val {
            if (!req.has_obj_args) return {};
            const Val arr = alloc_array(static_cast<uint32_t>(req.obj_args.size()));
            auto& items = array_items(arr);
            for (size_t i = 0; i < req.obj_args.size(); ++i)
                items[i] = add_host_obj(req.obj_args[i]);
            input_args_arr = arr;
            return arr;
        };

        switch (entry) {
        case E::GetConstructor1:
            args[0] = {req.receiver_id, Tag::Type};
            args[1] = make_type_arr();
            break;
        case E::GetConstructor2:
            args[0] = {req.receiver_id, Tag::Type};
            args[1] = {req.binding_flags, Tag::Integer};
            args[2] = make_type_arr();
            break;
        case E::GetConstructor4:
            args[0] = {req.receiver_id, Tag::Type};
            args[1] = {req.binding_flags, Tag::Integer};
            args[2] = {}; // binder == null
            args[3] = make_type_arr();
            args[4] = {}; // modifiers == null
            break;
        case E::GetConstructor5:
            args[0] = {req.receiver_id, Tag::Type};
            args[1] = {req.binding_flags, Tag::Integer};
            args[2] = {}; // binder == null
            args[3] = {req.calling_convention, Tag::Integer};
            args[4] = make_type_arr();
            args[5] = {}; // modifiers == null
            break;
        case E::GetConstructors0:
            args[0] = {req.receiver_id, Tag::Type};
            break;
        case E::GetConstructors1:
            args[0] = {req.receiver_id, Tag::Type};
            args[1] = {req.binding_flags, Tag::Integer};
            break;
        case E::CtorInvoke1:
            args[0] = {req.receiver_id, Tag::Ctor};
            args[1] = make_obj_arr();
            break;
        case E::CtorInvoke4:
            args[0] = {req.receiver_id, Tag::Ctor};
            args[1] = {req.binding_flags, Tag::Integer};
            args[2] = {}; // binder
            args[3] = make_obj_arr();
            args[4] = {}; // culture
            break;
        case E::ActivatorType:
            args[0] = req.target_type ? Val{req.target_type, Tag::Type} : Val{};
            break;
        case E::ActivatorTypeBool:
            args[0] = req.target_type ? Val{req.target_type, Tag::Type} : Val{};
            args[1] = {req.non_public ? 1u : 0u, Tag::Integer};
            break;
        case E::ActivatorTypeArgs:
            args[0] = req.target_type ? Val{req.target_type, Tag::Type} : Val{};
            args[1] = make_obj_arr();
            break;
        case E::ActivatorType5:
            args[0] = req.target_type ? Val{req.target_type, Tag::Type} : Val{};
            args[1] = {req.binding_flags, Tag::Integer};
            args[2] = {}; // binder
            args[3] = make_obj_arr();
            args[4] = {}; // culture
            break;
        case E::ActivatorType6:
            args[0] = req.target_type ? Val{req.target_type, Tag::Type} : Val{};
            args[1] = {req.binding_flags, Tag::Integer};
            args[2] = {}; // binder
            args[3] = make_obj_arr();
            args[4] = {}; // culture
            args[5] = req.has_activation_attrs ? alloc_array(req.activation_attrs_len) : Val{};
            break;
        case E::ActivatorGenericT:
            break;
        }

        const Val out = run(graph.functions.at(target->token), args, 1, 0);
        require(gc_reg_balance == 0, "unbalanced GCFrameRegistration on exit");

        if (entry >= E::GetConstructor1 && entry <= E::GetConstructor5) {
            if (out.bits) {
                require(out.tag == Tag::Ctor, "expected ConstructorInfo result");
                outcome.ctor_id = host.publish_ctor(req.receiver_id, out.bits);
            }
        } else if (entry == E::GetConstructors0 || entry == E::GetConstructors1) {
            require(out.tag == Tag::Array, "expected ConstructorInfo[] result");
            const auto& items = array_items(out);
            outcome.ctors.reserve(items.size());
            for (const auto& item : items) {
                require(item.tag == Tag::Ctor && item.bits, "invalid ConstructorInfo[] element");
                outcome.ctors.push_back(host.publish_ctor(req.receiver_id, item.bits));
            }
        } else {
            outcome.value = out.bits ? get_host_obj(out) : LinkedCtorInvoke::HostValue{};
            if (input_args_arr.bits) {
                const auto& items = array_items(input_args_arr);
                outcome.modified_args.reserve(items.size());
                for (const auto& it : items)
                    outcome.modified_args.push_back(it.bits ? get_host_obj(it) : LinkedCtorInvoke::HostValue{});
                outcome.has_modified_args = true;
            }
        }
    }
};

}  // namespace
}  // namespace ctor_invoke_detail

LinkedCtorInvoke::LinkedCtorInvoke(const Module& core, uint32_t declaration, Entry entry,
                                   Type generic_result, uint32_t generic_type_id)
    : graph_(std::make_shared<Graph>(core, declaration, entry)), entry_(entry),
      generic_result_(generic_result), generic_type_id_(generic_type_id) {}

LinkedCtorInvoke::Entry LinkedCtorInvoke::entry() const noexcept { return entry_; }
const Image& LinkedCtorInvoke::image() const noexcept { return graph_->core.image; }
const Method& LinkedCtorInvoke::target() const noexcept { return *graph_->root; }
size_t LinkedCtorInvoke::bytes() const noexcept { return graph_->bytes; }

Call LinkedCtorInvoke::call(uint32_t token) const {
    constexpr Type object{Kind::Object}, obj_arr{Kind::ObjectArray}, type_t{Kind::RuntimeType};
    constexpr Type ctor_t{Kind::ReflectedCtor}, i32{Kind::I32}, nil{Kind::Null};
    const Type type_arr = member_query::array(member_query::type);
    const Type ctor_arr = member_query::array(member_query::ctor);
    switch (entry_) {
    case Entry::GetConstructor1:
        return {{ctor_t, {type_arr}, true}, type_t, token, Builtin::LinkedCtorInvoke};
    case Entry::GetConstructor2:
        return {{ctor_t, {i32, type_arr}, true}, type_t, token, Builtin::LinkedCtorInvoke};
    case Entry::GetConstructor4:
        return {{ctor_t, {i32, object, type_arr, object}, true}, type_t, token, Builtin::LinkedCtorInvoke};
    case Entry::GetConstructor5:
        return {{ctor_t, {i32, object, i32, type_arr, object}, true}, type_t, token, Builtin::LinkedCtorInvoke};
    case Entry::GetConstructors0:
        return {{ctor_arr, {}, true}, type_t, token, Builtin::LinkedCtorInvoke};
    case Entry::GetConstructors1:
        return {{ctor_arr, {i32}, true}, type_t, token, Builtin::LinkedCtorInvoke};
    case Entry::CtorInvoke1:
        return {{object, {obj_arr}, true}, ctor_t, token, Builtin::LinkedCtorInvoke};
    case Entry::CtorInvoke4:
        return {{object, {i32, object, obj_arr, object}, true}, ctor_t, token, Builtin::LinkedCtorInvoke};
    case Entry::ActivatorType:
        return {{object, {type_t}, false}, {}, token, Builtin::LinkedCtorInvoke};
    case Entry::ActivatorTypeBool:
        return {{object, {type_t, i32}, false}, {}, token, Builtin::LinkedCtorInvoke};
    case Entry::ActivatorTypeArgs:
        return {{object, {type_t, obj_arr}, false}, {}, token, Builtin::LinkedCtorInvoke};
    case Entry::ActivatorType5:
        return {{object, {type_t, i32, object, obj_arr, object}, false}, {}, token, Builtin::LinkedCtorInvoke};
    case Entry::ActivatorType6:
        return {{object, {type_t, i32, object, obj_arr, object, obj_arr}, false}, {}, token, Builtin::LinkedCtorInvoke};
    case Entry::ActivatorGenericT:
        return {{generic_result_, {}, false}, {}, token, Builtin::LinkedCtorInvoke, generic_type_id_};
    }
    throw metadata::ParseError{3, 0, "invalid LinkedCtorInvoke entry"};
}

LinkedCtorInvoke::Result LinkedCtorInvoke::execute(const Request& request, const Host& host,
                                                   const interp::Options& options, Trace* trace) const {
    using namespace ctor_invoke_detail;
    if (trace) trace->clear();
    Engine engine(*graph_, request, host, options, trace,
                  entry_ == Entry::ActivatorGenericT ? request.target_type : 0u);
    engine.outcome.execution.method = &target();
    try {
        engine.execute_entry(entry_);
        engine.outcome.execution.method = nullptr;
        engine.outcome.execution.il_offset = 0;
    } catch (const Thrown& ex) {
        engine.outcome.execution.status = 6;
        engine.outcome.execution.method = ex.method ? ex.method : &target();
        engine.outcome.execution.il_offset = ex.il;
        engine.outcome.execution.image = &image();
        engine.outcome.thrown = engine.get_exception(ex.ex).data;
        // The moved result owns the exception name. Never expose a pointer to its temporary string.
        engine.outcome.execution.reason = "constructor reflection exception";
    } catch (const ir::Error& err) {
        engine.outcome.execution.status = err.status;
        engine.outcome.execution.method = &target();
        engine.outcome.execution.il_offset = err.il_offset;
        engine.outcome.execution.image = err.image ? err.image : &image();
        engine.outcome.execution.reason = err.reason;
    } catch (const metadata::ParseError& err) {
        engine.outcome.execution.status = err.status;
        engine.outcome.execution.method = &target();
        engine.outcome.execution.image = &image();
        engine.outcome.execution.reason = err.reason;
    } catch (const StorageError& err) {
        engine.outcome.execution.status = err.status;
        engine.outcome.execution.method = &target();
        engine.outcome.execution.image = &image();
        engine.outcome.execution.reason = err.reason;
    }
    return std::move(engine.outcome);
}

}  // namespace novaclr::vm::typed
