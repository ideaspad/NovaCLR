#ifndef NOVACLR_VM_TYPED_REFLECTION_PROPERTY_H
#define NOVACLR_VM_TYPED_REFLECTION_PROPERTY_H

#include "metadata/image.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/dynamic_variance.h"
#include "vm/typed/numeric_query.h"
#include "vm/typed/linked_type_query.h"
#include "vm/typed/plan.h"
#include "vm/typed/type_identity.h"
#include "vm/typed/registered_matrix.h"

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace novaclr::vm::typed::properties {

enum class Id : uint32_t {
    Invalid,
    Name,
    FullName,
    Namespace,
    IsEnum,
    IsValueType,
    IsPrimitive,
    IsClass,
    IsInterface,
    IsAbstract,
    IsSealed,
    IsVisible,
    IsPublic,
    IsNested,
    IsNestedPublic,
    IsNestedPrivate,
    IsNestedAssembly,
    IsNestedFamily,
    IsNotPublic,
    IsNestedFamANDAssem,
    IsNestedFamORAssem,
    IsArray,
    IsSZArray,
    IsVariableBoundArray,
    HasElementType,
    IsByRef,
    IsPointer,
    IsByRefLike,
    IsFunctionPointer,
    IsUnmanagedFunctionPointer,
    IsTypeDefinition,
    IsGenericType,
    IsGenericTypeDefinition,
    IsConstructedGenericType,
    IsGenericParameter,
    IsGenericMethodParameter,
    IsGenericTypeParameter,
    ContainsGenericParameters,
    IsSignatureType,
    TypeAttributes,
    IsAutoLayout,
    IsLayoutSequential,
    IsExplicitLayout,
    IsAnsiClass,
    IsUnicodeClass,
    IsAutoClass,
    IsSpecialName,
    IsImport,
    UnderlyingSystemType,
    BaseType,
    ElementType,
    EnumUnderlyingType,
    TypeCode,
    Equals,
    Equivalent,
    AssignableFrom,
    AssignableTo,
    Subclass,
    MethodIsStatic,
    MethodIsPublic,
    MethodIsFamily,
    MethodIsFamilyAndAssembly,
    MethodIsFamilyOrAssembly,
    MethodIsAssembly,
    MethodIsPrivate,
    MethodIsAbstract,
    MethodIsVirtual,
    MethodIsConstructor,
    MethodIsSpecialName,
    MethodIsFinal,
    MethodIsHideBySig,
    MethodIsGenericMethod,
    MethodIsGenericMethodDefinition,
    MethodContainsGenericParameters,
    MethodIsConstructedGenericMethod,
    MethodAttributes,
    MethodCallingConvention,
    MethodGetMethodImplementationFlags,
    MethodMethodImplementationFlags,
    IsCOMObject,
    IsContextful,
    IsMarshalByRef,
    IsSerializable,
    IsSecurityCritical,
    IsSecuritySafeCritical,
    IsSecurityTransparent,
    MemberType,
    MetadataToken,
    IsCollectible,
    DeclaringType,
    ReflectedType,
    MemberModule,
    SameDefinition,
    MemberEqual,
    MemberNotEqual,
};

inline bool member_property(uint32_t id) {
    return id >= static_cast<uint32_t>(Id::MemberType) && id <= static_cast<uint32_t>(Id::SameDefinition);
}

inline bool member_comparison(uint32_t id) {
    return id >= static_cast<uint32_t>(Id::SameDefinition) && id <= static_cast<uint32_t>(Id::MemberNotEqual);
}

// TargetSite uses the MethodDef even for a specialized call. Project the
// declaring definition, never a plan-local key for a closed generic owner.
inline uint32_t method_owner(const Plan& plan, uint32_t token) {
    for (const auto& item : plan.methods) {
        const auto& fn = item.second;
        if (fn.method && fn.method->token == token && plan.classes.count(fn.owner)) return fn.owner;
    }
    return 0;
}

struct Entry {
    std::string_view name;
    Id id;
    std::string_view result_enum{};
};

inline constexpr Entry type_entries[] = {
    {"get_Name", Id::Name},
    {"get_FullName", Id::FullName},
    {"get_Namespace", Id::Namespace},
    {"get_IsEnum", Id::IsEnum},
    {"get_IsValueType", Id::IsValueType},
    {"get_IsPrimitive", Id::IsPrimitive},
    {"get_IsClass", Id::IsClass},
    {"get_IsInterface", Id::IsInterface},
    {"get_IsAbstract", Id::IsAbstract},
    {"get_IsSealed", Id::IsSealed},
    {"get_IsVisible", Id::IsVisible},
    {"get_IsPublic", Id::IsPublic},
    {"get_IsNested", Id::IsNested},
    {"get_IsNestedPublic", Id::IsNestedPublic},
    {"get_IsNestedPrivate", Id::IsNestedPrivate},
    {"get_IsNestedAssembly", Id::IsNestedAssembly},
    {"get_IsNestedFamily", Id::IsNestedFamily},
    {"get_IsNotPublic", Id::IsNotPublic},
    {"get_IsNestedFamANDAssem", Id::IsNestedFamANDAssem},
    {"get_IsNestedFamORAssem", Id::IsNestedFamORAssem},
    {"get_IsArray", Id::IsArray},
    {"get_IsSZArray", Id::IsSZArray},
    {"get_IsVariableBoundArray", Id::IsVariableBoundArray},
    {"get_HasElementType", Id::HasElementType},
    {"get_IsByRef", Id::IsByRef},
    {"get_IsPointer", Id::IsPointer},
    {"get_IsByRefLike", Id::IsByRefLike},
    {"get_IsFunctionPointer", Id::IsFunctionPointer},
    {"get_IsUnmanagedFunctionPointer", Id::IsUnmanagedFunctionPointer},
    {"get_IsTypeDefinition", Id::IsTypeDefinition},
    {"get_IsGenericType", Id::IsGenericType},
    {"get_IsGenericTypeDefinition", Id::IsGenericTypeDefinition},
    {"get_IsConstructedGenericType", Id::IsConstructedGenericType},
    {"get_IsGenericParameter", Id::IsGenericParameter},
    {"get_IsGenericMethodParameter", Id::IsGenericMethodParameter},
    {"get_IsGenericTypeParameter", Id::IsGenericTypeParameter},
    {"get_ContainsGenericParameters", Id::ContainsGenericParameters},
    {"get_IsSignatureType", Id::IsSignatureType},
    {"get_Attributes", Id::TypeAttributes, "TypeAttributes"},
    {"get_IsAutoLayout", Id::IsAutoLayout},
    {"get_IsLayoutSequential", Id::IsLayoutSequential},
    {"get_IsExplicitLayout", Id::IsExplicitLayout},
    {"get_IsAnsiClass", Id::IsAnsiClass},
    {"get_IsUnicodeClass", Id::IsUnicodeClass},
    {"get_IsAutoClass", Id::IsAutoClass},
    {"get_IsSpecialName", Id::IsSpecialName},
    {"get_IsImport", Id::IsImport},
    {"get_IsCOMObject", Id::IsCOMObject},
    {"get_IsContextful", Id::IsContextful},
    {"get_IsMarshalByRef", Id::IsMarshalByRef},
    {"get_IsSerializable", Id::IsSerializable},
    {"get_IsSecurityCritical", Id::IsSecurityCritical},
    {"get_IsSecuritySafeCritical", Id::IsSecuritySafeCritical},
    {"get_IsSecurityTransparent", Id::IsSecurityTransparent},
};
inline constexpr Entry method_entries[] = {
    {"get_IsStatic", Id::MethodIsStatic},
    {"get_IsPublic", Id::MethodIsPublic},
    {"get_IsFamily", Id::MethodIsFamily},
    {"get_IsFamilyAndAssembly", Id::MethodIsFamilyAndAssembly},
    {"get_IsFamilyOrAssembly", Id::MethodIsFamilyOrAssembly},
    {"get_IsAssembly", Id::MethodIsAssembly},
    {"get_IsPrivate", Id::MethodIsPrivate},
    {"get_IsAbstract", Id::MethodIsAbstract},
    {"get_IsVirtual", Id::MethodIsVirtual},
    {"get_IsConstructor", Id::MethodIsConstructor},
    {"get_IsSpecialName", Id::MethodIsSpecialName},
    {"get_IsFinal", Id::MethodIsFinal},
    {"get_IsHideBySig", Id::MethodIsHideBySig},
    {"get_IsGenericMethod", Id::MethodIsGenericMethod},
    {"get_IsGenericMethodDefinition", Id::MethodIsGenericMethodDefinition},
    {"get_ContainsGenericParameters", Id::MethodContainsGenericParameters},
    {"get_IsConstructedGenericMethod", Id::MethodIsConstructedGenericMethod},
    {"get_Attributes", Id::MethodAttributes, "MethodAttributes"},
    {"get_CallingConvention", Id::MethodCallingConvention, "CallingConventions"},
    {"GetMethodImplementationFlags", Id::MethodGetMethodImplementationFlags, "MethodImplAttributes"},
    {"get_MethodImplementationFlags", Id::MethodMethodImplementationFlags, "MethodImplAttributes"},
    {"get_IsSecurityCritical", Id::IsSecurityCritical},
    {"get_IsSecuritySafeCritical", Id::IsSecuritySafeCritical},
    {"get_IsSecurityTransparent", Id::IsSecurityTransparent},
};

inline constexpr Entry relations[] = {
    {"Equals", Id::Equals},
    {"IsEquivalentTo", Id::Equivalent},
    {"IsAssignableFrom", Id::AssignableFrom},
    {"IsAssignableTo", Id::AssignableTo},
    {"IsSubclassOf", Id::Subclass},
};

inline constexpr Entry type_results[] = {
    {"get_UnderlyingSystemType", Id::UnderlyingSystemType},
    {"GetEnumUnderlyingType", Id::EnumUnderlyingType},
    {"get_BaseType", Id::BaseType},
    {"GetElementType", Id::ElementType},
};

// The image reader has checked the parent links and rejected cycles.
inline bool visible(const Plan& plan, uint32_t token) {
    for (;;) {
        const auto& type = plan.classes.at(token);
        if ((type.attributes & 7u) != 2) return (type.attributes & 7u) == 1;
        token = type.enclosing;
    }
}

// Nullable<T> boxes as T (or null). Preserve the actual TypeSpec, including
// T's narrow storage tag, rather than collapsing all numeric instantiations.
inline uint32_t nullable_element(const Plan& plan, uint32_t token) {
    if (token == static_cast<uint32_t>(Kind::NullableInt)) return static_cast<uint32_t>(Kind::I32);
    if (token >> 24 != 0x1b) {
        const auto* nested = plan.dependencies && plan.image
            ? plan.dependencies->reflected_generic(*plan.image, token) : nullptr;
        return nested && nested->definition == nullable_definition_id && nested->arguments.size() == 1
            ? nested->arguments.front() : 0;
    }
    const auto item = plan.types.find(token);
    if (item == plan.types.end()) return 0;
    const auto scalar = numeric_query::nullable_box(item->second);
    return scalar == Type{} ? 0u : static_cast<uint32_t>(scalar.kind);
}

// A primitive represented by ldtoken and one returned by GetType share an
// identity. A non-scalar TypeRef or a local TypeDef must retain its token.
inline uint32_t identity(const Plan& plan, uint32_t token) {
    if (registered_type(token)) return token;
    if (const auto scalar = nullable_element(plan, token)) {
        // A nested Nullable<T> may have no TypeSpec row. If there is a
        // standalone row, compare both handles using its exact boxed kind.
        if (scalar == static_cast<uint32_t>(Kind::I32)) return static_cast<uint32_t>(Kind::NullableInt);
        for (const auto& item : plan.types) {
            if (item.first >> 24 == 0x1b &&
                static_cast<uint32_t>(numeric_query::nullable_box(item.second).kind) == scalar) return item.first;
        }
    }
    if (const auto it = plan.literal_type_names.find(token); it != plan.literal_type_names.end()) {
        if (literal_scalar_owner(std::get<0>(it->second))) {
            return static_cast<uint32_t>(plan.types.at(token).kind);
        }
    }
    return token;
}

inline Kind enum_base(const Plan& plan, uint32_t token) {
    // read_enum validates the local value__ field as int32.
    if (plan.enums.count(token)) return Kind::I32;
    const auto found = plan.enum_underlying.find(token);
    return found == plan.enum_underlying.end() ? Kind::Void : found->second;
}

inline int type_code(const Plan& plan, uint32_t token) {
    if (!token) return 0;
    const auto base = enum_base(plan, token);
    const auto id = identity(plan, token);
    if (base == Kind::Void && !projected_kind_id(id)) return 1;
    switch (base == Kind::Void ? static_cast<Kind>(id) : base) {
    case Kind::Boolean: return 3;
    case Kind::Character: return 4;
    case Kind::I8: return 5;
    case Kind::U8: return 6;
    case Kind::I16: return 7;
    case Kind::U16: return 8;
    case Kind::I32: return 9;
    case Kind::U32: return 10;
    case Kind::I64: return 11;
    case Kind::U64: return 12;
    case Kind::F32: return 13;
    case Kind::F64: return 14;
    case Kind::Decimal: return 15;
    case Kind::DateTime: return 16;
    case Kind::String: return 18;
    default: return 1;
    }
}

inline int relation(const Plan& plan, Id op, uint32_t left, uint32_t right) {
    auto target = identity(plan, left);
    auto source = identity(plan, right);
    if (op == Id::AssignableTo || op == Id::Subclass) std::swap(source, target);
    if (target == source) return op != Id::Subclass;
    if (!source || !target) return 0;
    // Closed generic TypeSpecs may carry aliases or variance. Token inequality
    // alone is insufficient to decide unprojected cases.
    if (((source >> 24) == 0x1b && !plan.classes.count(source)) ||
        ((target >> 24) == 0x1b && !plan.classes.count(target))) return -1;
    if (op == Id::Equals || op == Id::Equivalent) {
        if ((target >> 24) == 0x1b && (source >> 24) == 0x1b) {
            return dynamic_variance::class_assignable(plan.classes, target, source) &&
                   dynamic_variance::class_assignable(plan.classes, source, target) ? 1 : 0;
        }
        return 0;
    }
    if (target == static_cast<uint32_t>(Kind::Object)) return 1;
    if ((target >> 24) == 0x1b && plan.classes.count(target) && plan.classes.at(target).is_interface) {
        if (op == Id::Subclass) return 0;
        if (dynamic_variance::array_handle_implements(plan, target, source)) return 1;
        if (plan.classes.count(source))
            return dynamic_variance::class_assignable(plan.classes, target, source) ? 1 : 0;
        return 0;
    }
    if (registered_type(source) || registered_type(target)) {
        if (target == static_cast<uint32_t>(Kind::SystemArray)) return registered_rank(source) != 0;
        // A value type cannot inherit from another concrete value type.
        // Interface maps for external definitions are not retained here.
        if ((target >> 24) == 2 && plan.classes.at(target).is_interface) return -1;
        return 0;
    }
    if (reference_matrix_rank(source) || reference_matrix_rank(target)) {
        const auto rank = reference_matrix_rank(source);
        if (target == static_cast<uint32_t>(Kind::SystemArray)) return rank != 0;
        if (op == Id::Subclass) return 0;
        if (rank && target == matrix_id(0x1c, rank)) return 1;
        const auto from = reference_matrix_element(source);
        const auto to = reference_matrix_element(target);
        if (!to || !from || rank != reference_matrix_rank(target)) return 0;
        return vector_element_match(to, from, [&](uint32_t key) -> const Class* {
            const auto found = plan.classes.find(key);
            return found == plan.classes.end() ? nullptr : &found->second;
        });
    }
    if (named_vector_element(source) || named_vector_element(target)) {
        if (target == static_cast<uint32_t>(Kind::SystemArray)) return named_vector_element(source) != 0;
        if (op == Id::Subclass) return 0;
        if (target == static_cast<uint32_t>(Kind::ObjectArray)) return named_vector_element(source) != 0;
        const auto face = named_vector_element(target);
        const auto element = reference_element(source);
        if (!face || !element) return 0;
        // Generic value-type arrays do not box their elements on conversion.
        if (closed_identity(element) && !plan.classes.at(closed_definition(element)).extends_object) return 0;
        return vector_element_match(face, element, [&](uint32_t key) -> const Class* {
            const auto found = plan.classes.find(key);
            return found == plan.classes.end() ? nullptr : &found->second;
        }) ? 1 : 0;
    }
    if (closed_identity(source) || closed_identity(target)) {
        const auto rank = closed_rank(source);
        if (target == static_cast<uint32_t>(Kind::SystemArray)) return rank != 0;
        if (rank) {
            // Local reference elements here are sealed classes deriving from Object.
            // The constructed class itself is invariant. Structs never box on assignment.
            const auto* to = array_identity(target);
            const auto target_rank = variable_rank(target);
            return op != Id::Subclass && to && to->element_kind == Kind::Object &&
                   (target_rank ? target_rank == rank : rank == 1) &&
                   plan.classes.at(closed_definition(source)).extends_object;
        }
        if (closed_identity(source) && (target >> 24) == 2 && plan.classes.at(target).is_interface)
            return op != Id::Subclass && local_interface_match(plan.classes, target, source);
        return 0;
    }
    const auto local_source = struct_array_element(plan, source);
    const auto extra_array = [](uint32_t id) {
        return id == static_cast<uint32_t>(Kind::DecimalArray) ||
               id == static_cast<uint32_t>(Kind::TimeSpanArray) ||
               id == static_cast<uint32_t>(Kind::RangeArray);
    };
    if (target == static_cast<uint32_t>(Kind::SystemArray))
        return local_source || extra_array(source) || array_identity(source);
    // Equal closed array identities were handled above. Struct arrays do
    // not acquire covariance or signed/unsigned conversions from field layout.
    if (local_source || struct_array_element(plan, target) || extra_array(source) || extra_array(target)) return 0;
    // Only matching ranks can use element assignment. A vector can be viewed
    // as a rank-one variable-bound array, but not the other way around.
    const auto target_rank = variable_rank(target);
    const auto source_rank = variable_rank(source);
    if (target_rank || source_rank) {
        const auto* to = array_identity(target);
        const auto* from = array_identity(source);
        if (!to || !from || op == Id::Subclass) return 0;
        if (target_rank != source_rank && !(target_rank == 1 && !source_rank)) return 0;
        target = array_vector_id(*to);
        source = array_vector_id(*from);
        if (target == source) return 1;
    }
    // ECMA-335 I.8.7.1 compares reduced element types for array assignment.
    // Each projected signed/unsigned pair retains distinct runtime identities.
    if (op == Id::AssignableFrom || op == Id::AssignableTo) {
        const auto pair = [target, source](Kind a, Kind b) {
            const auto first = static_cast<uint32_t>(a);
            const auto second = static_cast<uint32_t>(b);
            return (target == first && source == second) || (target == second && source == first);
        };
        if (pair(Kind::I8Array, Kind::ByteArray) || pair(Kind::I16Array, Kind::U16Array) ||
            pair(Kind::Array, Kind::U32Array) || pair(Kind::LongArray, Kind::ULongArray)) {
            return 1;
        }
    }
    // Among the exact SZARRAY projections only String[] is covariant to Object[].
    if (target == static_cast<uint32_t>(Kind::ObjectArray) && source == static_cast<uint32_t>(Kind::StringArray))
        return op != Id::Subclass;
    if (target == static_cast<uint32_t>(Kind::NullableInt)) {
        return op != Id::Subclass && source == static_cast<uint32_t>(Kind::I32);
    }
    if (plan.classes.count(target) && ((target >> 24) == 2 || (target >> 24) == 1 || (target >> 24) == 0xe1)) {
        if (!plan.classes.count(source)) return 0;
        if (plan.classes.at(target).is_interface) {
            return op != Id::Subclass && dynamic_variance::class_assignable(plan.classes, target, source);
        }
        for (size_t depth = 0; depth < plan.classes.size() && source && plan.classes.count(source); ++depth) {
            source = plan.classes.at(source).base;
            if (target == source) return 1;
        }
        return 0;
    }
    if (projected_kind_id(target)) return 0;
    const auto found = plan.literal_type_names.find(target);
    return found != plan.literal_type_names.end() && std::get<2>(found->second) ? 0 : -1;
}

// ECMA-335 II.23.1.15. Visibility is the declaration's access level.
inline int local_flag(Id id, const Class& type, bool enumeration) {
    const auto flags = type.attributes;
    const auto access = flags & 7u;
    const bool value = enumeration || type.value_type;
    switch (id) {
    case Id::MemberType: return access >= 2 ? 128 : 32;  // NestedType or TypeInfo
    case Id::IsNotPublic: return access == 0;
    case Id::IsPublic: return access == 1;
    case Id::IsNested: return access >= 2;
    case Id::IsNestedPublic: return access == 2;
    case Id::IsNestedPrivate: return access == 3;
    case Id::IsNestedFamily: return access == 4;
    case Id::IsNestedAssembly: return access == 5;
    case Id::IsNestedFamANDAssem: return access == 6;
    case Id::IsNestedFamORAssem: return access == 7;
    case Id::IsAutoLayout: return (flags & 0x18u) == 0;
    case Id::IsLayoutSequential: return (flags & 0x18u) == 8;
    case Id::IsExplicitLayout: return (flags & 0x18u) == 16;
    case Id::IsAnsiClass: return (flags & 0x30000u) == 0;
    case Id::IsUnicodeClass: return (flags & 0x30000u) == 0x10000u;
    case Id::IsAutoClass: return (flags & 0x30000u) == 0x20000u;
    case Id::IsSpecialName: return (flags & 0x400u) != 0;
    case Id::IsImport: return (flags & 0x1000u) != 0;
    case Id::IsSerializable: return enumeration || type.delegate || (flags & 0x2000u) != 0;
    case Id::IsCOMObject:
        if ((flags & 0x1000u) != 0) return -1;
        [[fallthrough]];
    case Id::IsContextful: case Id::IsMarshalByRef:
        // An unprojected external base can change the answer.
        return type.extends_object || type.is_interface || value || type.delegate ? 0 : -1;
    // .NET 10 has no partial-trust transparency levels for these definitions.
    case Id::IsSecurityCritical: return 1;
    case Id::IsSecuritySafeCritical: case Id::IsSecurityTransparent: return 0;
    case Id::IsAbstract: return type.abstract;
    case Id::IsSealed: return type.sealed;
    case Id::IsInterface: return type.is_interface;
    case Id::IsEnum: return enumeration;
    case Id::IsClass: return !type.is_interface && !value;
    case Id::IsValueType: return value;
    case Id::IsTypeDefinition: return 1;
    case Id::IsGenericType: case Id::IsGenericTypeDefinition: case Id::ContainsGenericParameters:
        return type.generic;
    case Id::IsPrimitive: case Id::IsArray: case Id::IsSZArray: case Id::IsVariableBoundArray:
    case Id::HasElementType: case Id::IsByRef: case Id::IsPointer: case Id::IsFunctionPointer:
    case Id::IsUnmanagedFunctionPointer: case Id::IsConstructedGenericType: case Id::IsGenericParameter:
    case Id::IsGenericMethodParameter: case Id::IsGenericTypeParameter: case Id::IsSignatureType:
        return 0;
    default: return -1;
    }
}

// The external Type projections available here are closed catalog entries and primitive
// runtime types. Do not guess layout or security flags for arbitrary TypeRefs.
inline int type_flag(Id id, std::string_view full, bool enumeration, bool value, bool array, bool variable) {
    const bool nested = full.find('+') != full.npos;
    const bool array_base = full == "System.Array";
    const bool basic = array || array_base || full == "System.Object" || full == "System.String" ||
                       full == "System.Text.StringBuilder";
    switch (id) {
    case Id::IsEnum: return enumeration;
    case Id::MemberType: return nested ? 128 : 32;
    case Id::IsValueType: return value;
    case Id::IsPrimitive:
        return full == "System.Boolean" || full == "System.IntPtr" || full == "System.UIntPtr" ||
               (literal_scalar_owner(full) && full != "System.TimeSpan");
    case Id::IsSerializable:
        return basic || enumeration || literal_scalar_owner(full) || full == "System.Boolean" ||
               full == "System.Guid" ? 1 : -1;
    case Id::IsCOMObject: case Id::IsContextful: case Id::IsMarshalByRef:
        return value || basic ? 0 : -1;
    case Id::IsSecurityCritical: return 1;
    case Id::IsSecuritySafeCritical: case Id::IsSecurityTransparent: return 0;
    case Id::IsSealed: return value || basic ? !array_base && full != "System.Object" : -1;
    case Id::IsAbstract: return value || basic ? array_base : -1;
    case Id::IsInterface: return value || basic ? 0 : -1;
    case Id::IsClass: return value || basic ? !value : -1;
    // Catalog entries are visible types from the pinned public surface.
    case Id::IsVisible: return 1;
    case Id::IsPublic: return !nested;
    case Id::IsNested: case Id::IsNestedPublic: return nested;
    case Id::IsNestedPrivate: case Id::IsNestedAssembly: case Id::IsNestedFamily:
    case Id::IsNestedFamANDAssem: case Id::IsNestedFamORAssem: case Id::IsNotPublic:
        return 0;
    case Id::IsArray: case Id::HasElementType: return array;
    case Id::IsSZArray: return array && !variable;
    case Id::IsVariableBoundArray: return variable;
    case Id::IsTypeDefinition: return !array;
    case Id::IsGenericType: case Id::IsGenericTypeDefinition: case Id::ContainsGenericParameters:
        return full.find('`') == full.npos ? 0 : -1;
    case Id::IsByRef: case Id::IsPointer: case Id::IsByRefLike:
    case Id::IsFunctionPointer: case Id::IsUnmanagedFunctionPointer: case Id::IsConstructedGenericType:
    case Id::IsGenericParameter: case Id::IsGenericMethodParameter: case Id::IsGenericTypeParameter:
    case Id::IsSignatureType:
        return 0;
    default: return -1;
    }
}

// TargetSite identifies a MethodDef, not the actual constructed call site.
inline int method_flag(Id id, const metadata::Method& method, const Plan& plan) {
    const auto flags = method.flags;
    const auto access = flags & 7;
    const auto convention = method.calling_convention;
    switch (id) {
    case Id::MemberType:
        return method.name == ".ctor" || method.name == ".cctor" ? 1 : 8;  // Constructor or Method
    case Id::MethodIsPrivate: return access == 1;
    case Id::MethodIsFamilyAndAssembly: return access == 2;
    case Id::MethodIsAssembly: return access == 3;
    case Id::MethodIsFamily: return access == 4;
    case Id::MethodIsFamilyOrAssembly: return access == 5;
    case Id::MethodIsPublic: return access == 6;
    case Id::MethodIsStatic: return (flags & 0x10) != 0;
    case Id::MethodIsFinal: return (flags & 0x20) != 0;
    case Id::MethodIsVirtual: return (flags & 0x40) != 0;
    case Id::MethodIsHideBySig: return (flags & 0x80) != 0;
    case Id::MethodIsAbstract: return (flags & 0x400) != 0;
    case Id::MethodIsSpecialName: return (flags & 0x800) != 0;
    case Id::MethodIsConstructor: return method.name == ".ctor" && (flags & 0x1010) == 0x1000;
    case Id::MethodIsGenericMethod: case Id::MethodIsGenericMethodDefinition:
        return (convention & 0x10) != 0;
    case Id::MethodContainsGenericParameters:
        if (convention & 0x10) return 1;
        // GenericParam rows set Class::generic. The metadata name can
        // contain an arity suffix even for a non-generic type. A closed
        // owner can also cause a plan-local key instead of a MethodDef.
        for (const auto& item : plan.methods) {
            if (item.second.method != &method) continue;
            const auto owner = plan.classes.find(item.second.owner);
            if (owner != plan.classes.end()) return owner->second.generic;
        }
        return -1;
    case Id::MethodIsConstructedGenericMethod: return 0;
    case Id::IsSecurityCritical: return 1;
    case Id::IsSecuritySafeCritical: case Id::IsSecurityTransparent: return 0;
    case Id::MethodAttributes: return flags;
    case Id::MethodCallingConvention:
        return ((convention & 15) == 5 ? 2 : 1) | (convention & 0x60);
    case Id::MethodGetMethodImplementationFlags: case Id::MethodMethodImplementationFlags:
        return method.impl_flags;
    default: return -1;
    }
}

}  // namespace novaclr::vm::typed::properties
#endif
