// Included by linked_type_test.cpp to share the exact CoreLib identity,
// architecture, type-name, signature, layout, intrinsic and import checks.
namespace {
namespace generic_query {

using Query = LinkedTypeQuery;
using Entry = Query::Entry;
constexpr auto runtime_cache = names[CacheClass - MethodTable];
constexpr auto member_info = "System.Reflection.MemberInfo";
constexpr auto method_base = "System.Reflection.MethodBase";
constexpr auto public_method_handle = "System.RuntimeMethodHandle";
constexpr auto method_cache = names[MethodCache - MethodTable];
// RuntimeType.GetMethodBase and MemberInfoCache.AddMethod have a wider
// verified frame than the cast helper. The limits remain local to this graph.
constexpr uint32_t query_arguments = 7, query_locals = 14, query_stack = 9;
constexpr auto type_class = names[TypeClass - MethodTable];
constexpr auto type_handle = names[HandleType - MethodTable];
constexpr auto native_type = names[NativeType - MethodTable];
constexpr auto runtime_module = names[RuntimeModule - MethodTable];
constexpr auto qmodule = names[QCallModule - MethodTable];
constexpr auto qtype = names[QCallType - MethodTable];
constexpr auto auxiliary = names[AuxiliaryData - MethodTable];
constexpr auto description = names[TypeDescription - MethodTable];
constexpr auto method_info = names[MethodInfoType - MethodTable];
constexpr auto runtime_method = names[RuntimeMethodInfoType - MethodTable];
constexpr auto method_interface = names[MethodInterface - MethodTable];
constexpr auto method_handle = names[MethodHandleType - MethodTable];
constexpr auto delegate_type = names[DelegateType - MethodTable];
constexpr uint32_t multicast_definition_id = 0x7002u;
constexpr auto metadata_import = names[MetaImport - MethodTable];
constexpr auto md_utf8 = names[MdUtf8 - MethodTable];
constexpr auto byte_span = names[ByteSpan - MethodTable];
constexpr auto string_handle = names[StringHandle - MethodTable];
constexpr auto encoding_class = names[EncodingClass - MethodTable];

enum class Action {
    Managed, Virtual, Unsupported, Resource, AsCache, Allocate, Release, AsLong, Interlocked,
    Exchange, Module, ModuleSlow, ModuleType, Address, Definition, Element, Instantiation, Instantiate,
    ElementHandle, PublishType, Variable, VariableIndex, Contains, ParameterOwner, Enclosing, Token, Constraints,
    AllocateDelegate, BindDelegate, MethodInstantiation,
    Import, ReadNamespace, ContainsByte, Acceleration, Decode,
    DeclaringMethod, MethodTableOf, Constructor, DynamicMethod,
    MethodDefinition, HasMethodArguments, Stub, Satisfies, ConstructName, Diagnostic, MethodStub, StripMethod, CacheIL,
    BoxTable, FieldBytes, CanCompareBits, EqualBytes
};

enum class Member {
    None, CacheAddress, Handle, Owner, TypeCode, Empty, Zero, Flags, Pointer, Wrapper, RuntimeType, Native,
    Global, Definition, Enclosing, ModuleType, Module, Parameter, Result, Code, Message, Auxiliary, Exposed,
    Parent, Declaring, MethodPointer, Inner, Display,
    Namespace, Import, ByteLength, HeapName, SpanLength, SpanData, StringLength, Utf8,
    MethodReference, MethodCacheSlot, AllMembers, ReflectedCache, MethodCacheOwner, CompareFlags, RawByte
};

struct Declaration {
    const char* owner;
    const char* name;
    uint16_t flags;
    uint16_t impl;
    Pattern signature;
    Pattern locals{};
    Action action = Action::Managed;
    const char* import = nullptr;
};

struct FieldSpec {
    const char* owner;
    const char* name;
    uint16_t flags;
    Pattern signature;
    Member member;
};

// Entire CLI signatures, resolved against named definitions. No release-specific
// MethodDef or TypeDef row numbers are accepted in place of these contracts.
const std::vector<Declaration>& declarations() {
    static const std::vector<Declaration> list{
        {type_class, "MakeGenericType", 0x1c6, 0, {0x20,1,0x12,TypeClass,0x1d,0x12,TypeClass}, {}, Action::Virtual},
        {runtime_type, "MakeGenericType", 0xc6, 0, {0x20,1,0x12,TypeClass,0x1d,0x12,TypeClass},
         {7,14,0x1d,0x12,RuntimeClass,0x12,RuntimeClass,0x1d,0x12,RuntimeClass,2,2,0x12,TypeClass,0x11,HandleType,
          0x12,TypeClass,0x12,TypeLoadClass,8,0x12,TypeClass,0x12,RuntimeClass,0x1d,0x12,TypeClass,0x12,TypeLoadClass}},
        {runtime_type, "GetGenericArgumentsInternal", 0x83, 0, {0x20,0,0x1d,0x12,RuntimeClass}, {7,1,0x11,HandleType}},
        {runtime_type, "ThrowIfTypeNeverValidGenericArgument", 0x91, 0, {0,1,1,0x12,RuntimeClass}},
        {runtime_type, "SanityCheckGenericArguments", 0x93, 0, {0,2,1,0x1d,0x12,RuntimeClass,0x1d,0x12,RuntimeClass},
         {7,1,8}},
        {runtime_type, "ValidateGenericArguments", 0x93, 0,
         {0,3,1,0x12,MemberClass,0x1d,0x12,RuntimeClass,0x12,ExceptionClass},
         {7,7,0x12,RuntimeClass,0x12,RuntimeMethodInfoType,0x1d,0x12,RuntimeClass,8,0x12,TypeClass,
          0x12,TypeClass,0x11,HandleType}},
        {runtime_method, "GetGenericArgumentsInternal", 0x83, 0, {0x20,0,0x1d,0x12,RuntimeClass}},
        {public_method_handle, "GetMethodInstantiationInternal", 0x93, 0,
         {0,1,0x1d,0x12,RuntimeClass,0x12,MethodInterface}, {7,1,0x1d,0x12,RuntimeClass}},
        {method_info, "MakeGenericMethod", 0x1c6, 0,
         {0x20,1,0x12,MethodInfoType,0x1d,0x12,TypeClass}, {}, Action::Virtual},
        {runtime_method, "MakeGenericMethod", 0xc6, 0,
         {0x20,1,0x12,MethodInfoType,0x1d,0x12,TypeClass},
         {7,8,0x1d,0x12,RuntimeClass,0x1d,0x12,RuntimeClass,0x12,MethodInfoType,8,
          0x12,RuntimeClass,0x1d,0x12,TypeClass,8,0x12,VerificationClass}},
        {method_info, "GetGenericMethodDefinition", 0x1c6, 0, {0x20,0,0x12,MethodInfoType}, {}, Action::Virtual},
        {runtime_method, "GetGenericMethodDefinition", 0xc6, 0, {0x20,0,0x12,MethodInfoType}},
        {method_base, "get_IsGenericMethodDefinition", 0x9c6, 0, {0x20,0,2}, {}, Action::Virtual},
        {method_base, "get_IsGenericMethod", 0x9c6, 0, {0x20,0,2}, {}, Action::Virtual},
        {method_base, "get_IsConstructedGenericMethod", 0x9c6, 0, {0x20,0,2}},
        {runtime_method, "get_IsGenericMethodDefinition", 0x8c6, 0, {0x20,0,2}},
        {runtime_method, "get_IsGenericMethod", 0x8c6, 0, {0x20,0,2}},
        {public_method_handle, "IsGenericMethodDefinition", 0x93, 0, {0,1,2,0x12,MethodInterface}},
        {public_method_handle, "HasMethodInstantiation", 0x93, 0, {0,1,2,0x12,MethodInterface}},
        {runtime_method, "get_ReflectedTypeInternal", 0x881, 0, {0x20,0,0x12,RuntimeClass}},
        {runtime_method, "get_DeclaringType", 0x8c6, 0, {0x20,0,0x12,TypeClass}},
        {runtime_cache, "get_IsGlobal", 0x883, 0, {0x20,0,2}},
        {public_method_handle, "StripMethodInstantiation", 0x93, 0, {0,1,0x12,MethodInterface,0x12,MethodInterface},
         {7,1,0x12,MethodInterface}},
        {public_method_handle, "StripMethodInstantiation", 0x2091, 0x80,
         {0,2,1,0x11,MethodHandleType,0x11,ObjectHandle}, {}, Action::StripMethod,
         "RuntimeMethodHandle_StripMethodInstantiation"},
        {public_method_handle, "GetStubIfNeededSlow", 0x2091, 0x80,
         {0,3,0x11,MethodHandleType,0x11,MethodHandleType,0x11,QCallType,0x11,ObjectHandle},
         {}, Action::MethodStub, "RuntimeMethodHandle_GetStubIfNeededSlow"},
        {"System.Reflection.Emit.MethodBuilderInstantiation", "MakeGenericMethod", 0x93, 0,
         {0,2,0x12,MethodInfoType,0x12,MethodInfoType,0x1d,0x12,TypeClass}, {}, Action::Unsupported},
        {"System.SR", "get_Arg_NotGenericMethodDefinition", 0x893, 0, {0,0,14}},
        {"System.InvalidOperationException", ".ctor", 0x1886, 0, {0x20,0,1}},
        {type_handle, "SatisfiesConstraints", 0x93, 0,
         {0,4,2,0x12,RuntimeClass,0x12,RuntimeClass,0x12,RuntimeMethodInfoType,0x12,RuntimeClass},
         {7,1,0x11,MethodHandleType}},
        {type_handle, "SatisfiesConstraints", 0x2091, 0x80,
         {0,4,0x11,InteropBool,0x11,QCallType,0x11,QCallType,0x11,MethodHandleType,0x11,QCallType}, {},
         Action::Satisfies, "RuntimeTypeHandle_SatisfiesConstraints"},
        {method_handle, "get_EmptyHandle", 0x893, 0, {0,0,0x11,MethodHandleType}, {7,1,0x11,MethodHandleType}},
        {"System.SR", "get_Argument_GenConstraintViolation", 0x893, 0, {0,0,14}},
        {"System.SR", "Format", 0x93, 0, {0,2,14,14,0x1d,0x1c}, {}, Action::Diagnostic},
        {"System.Int32", "ToString", 0xc6, 0, {0x20,0,14}, {}, Action::Diagnostic},
        {"System.ArgumentException", ".ctor", 0x1886, 0, {0x20,2,1,14,0x12,ExceptionClass}},
        {"System.SystemException", ".ctor", 0x1886, 0, {0x20,2,1,14,0x12,ExceptionClass}},
        {"System.Exception", ".ctor", 0x1886, 0, {0x20,2,1,14,0x12,ExceptionClass}},
        {"System.ValueType", "ToString", 0xc6, 0, {0x20,0,14}},
        {"System.ValueType", "GetHashCode", 0xc6, 0, {0x20,0,8}, {}, Action::CacheIL},
        {"System.ValueType", "Equals", 0xc6, 0, {0x20,1,2,0x1c}, {7,4,0x1d,0x12,EqualityField,8,0x1c,0x1c}},
        {"System.ValueType", "CanCompareBitsOrUseFastGetHashCode", 0x91, 0,
         {0,1,2,0xf,0x11,MethodTable}, {7,1,0xf,0x11,AuxiliaryData}},
        {"System.ValueType", "CanCompareBitsOrUseFastGetHashCodeHelper", 0x91, 0, {0,1,2,0xf,0x11,MethodTable}},
        {"System.ValueType", "<CanCompareBitsOrUseFastGetHashCodeHelper>g____PInvoke|2_0", 0x2093, 0x80,
         {0,1,8,0xf,0x11,MethodTable}, {}, Action::CanCompareBits, "MethodTable_CanCompareBitsOrUseFastGetHashCode"},
        {auxiliary, "get_HasCheckedCanCompareBitsOrUseFastGetHashCode", 0x886, 0, {0x20,0,2}},
        {auxiliary, "get_CanCompareBitsOrUseFastGetHashCode", 0x886, 0, {0x20,0,2}},
        {runtime, "GetRawData", 0x93, 0, {0,1,0x10,5,0x1c}},
        {"System.Runtime.CompilerServices.MethodTable", "GetNumInstanceFieldBytes", 0x86, 0x1000,
         {0x20,0,9}, {}, Action::FieldBytes},
        {"System.SpanHelpers", "SequenceEqual", 0x96, 0, {0,3,2,0x10,5,0x10,5,0x19}, {}, Action::EqualBytes},
        // Check the complete reflection block even though a certified,
        // tightly packed primitive layout never executes that branch.
        {type_class, "GetFields", 0x5c6, 0, {0x20,1,0x1d,0x12,EqualityField,0x11,BindFlags}, {}, Action::Unsupported},
        {"System.Reflection.FieldInfo", "GetValue", 0x5c6, 0, {0x20,1,0x1c,0x1c}, {}, Action::Unsupported},
        {type_class, "GetType", 0x86, 0, {0x20,0,0x12,TypeClass}},
        {"System.Object", "GetType", 0x86, 0, {0x20,0,0x12,TypeClass}},
        {runtime, "GetMethodTable", 0x93, 0, {0,1,0xf,0x11,MethodTable,0x1c}, {}, Action::BoxTable},
        {type_class, "ToString", 0xc6, 0, {0x20,0,14}, {}, Action::Virtual},
        {runtime_type, "ToString", 0xc6, 0, {0x20,0,14}},
        {runtime_cache, "GetToString", 0x83, 0, {0x20,0,14}},
        {runtime_cache, "ConstructName", 0x81, 8, {0x20,2,14,0x10,14,0x11,TypeNameFlags},
         {7,2,0x11,HandleType,14}},
        {type_handle, "ConstructName", 0x83, 0, {0x20,1,14,0x11,TypeNameFlags}, {7,2,14,0x11,HandleType}},
        {type_handle, "ConstructName", 0x2091, 0x80, {0,3,1,0x11,QCallType,0x11,TypeNameFlags,0x11,StringHandle},
         {}, Action::ConstructName, "RuntimeTypeHandle_ConstructName"},
        {string_handle, ".ctor", 0x1883, 0, {0x20,1,1,0x10,14}},
        {type_handle, "GetInstantiationInternal", 0x83, 0, {0x20,0,0x1d,0x12,RuntimeClass},
         {7,2,0x1d,0x12,RuntimeClass,0x11,HandleType}},
        {type_handle, "Instantiate", 0x83, 0, {0x20,1,0x12,RuntimeClass,0x12,RuntimeClass},
         {7,4,0x18,0x12,RuntimeClass,0x11,HandleType,0x11,HandleType}},
        {type_handle, "Instantiate", 0x83, 0, {0x20,1,0x12,RuntimeClass,0x1d,0x12,TypeClass},
         {7,5,8,0xf,0x18,0x45,0x1d,0x18,0x12,RuntimeClass,0x11,HandleType}},
        {type_handle, "CopyRuntimeTypeHandles", 0x93, 0, {0,2,0x1d,0x18,0x1d,0x12,TypeClass,0x10,8},
         {7,3,0x1d,0x18,8,0x11,HandleType}},
        {type_handle, "Instantiate", 0x2091, 0x80, {0,4,1,0x11,QCallType,0xf,0x18,8,0x11,ObjectHandle}, {},
         Action::Instantiate, "RuntimeTypeHandle_Instantiate"},
        {type_class, "get_IsPointer", 0x886, 0, {0x20,0,2}},
        {type_class, "IsPointerImpl", 0x5c4, 0, {0x20,0,2}, {}, Action::Virtual},
        {runtime_type, "IsPointerImpl", 0xc4, 0, {0x20,0,2}},
        {type_handle, "IsPointer", 0x93, 0, {0,1,2,0x12,RuntimeClass}},
        {type_class, "get_IsByRef", 0x886, 0, {0x20,0,2}},
        {type_class, "IsByRefImpl", 0x5c4, 0, {0x20,0,2}, {}, Action::Virtual},
        {runtime_type, "IsByRefImpl", 0xc4, 0, {0x20,0,2}},
        {type_handle, "IsByRef", 0x93, 0, {0,1,2,0x12,RuntimeClass}},
        {type_class, "get_IsSignatureType", 0x9c6, 0, {0x20,0,2}, {}, Action::Unsupported},
        {"System.Array", "Clone", 0x1e6, 0, {0x20,0,0x1c}, {}, Action::Unsupported},
        {"System.Reflection.SignatureConstructedGenericType", ".ctor", 0x1883, 0,
         {0x20,2,1,0x12,TypeClass,0x1d,0x12,TypeClass}, {}, Action::Unsupported},
        {"System.Reflection.Emit.TypeBuilderInstantiation", "MakeGenericType", 0x93, 0,
         {0,2,0x12,TypeClass,0x12,TypeClass,0x1d,0x12,TypeClass}, {}, Action::Unsupported},
        {"System.ArgumentNullException", ".ctor", 0x1886, 0, {0x20,0,1}},
        {"System.SR", "get_Arg_NotGenericTypeDefinition", 0x893, 0, {0,0,14}, {}, Action::Unsupported},
        {"System.SR", "get_Argument_GenericArgsCount", 0x893, 0, {0,0,14}},
        {"System.SR", "get_Argument_NotEnoughGenArguments", 0x893, 0, {0,0,14}},
        {"System.SR", "get_Argument_NeverValidGenericArgument", 0x893, 0, {0,0,14}},
        {"System.SR", "Format", 0x93, 0, {0,2,14,14,0x1c}, {}, Action::Diagnostic},
        {type_class, "get_Namespace", 0xdc6, 0, {0x20,0,14}, {}, Action::Virtual},
        {runtime_type, "get_Namespace", 0x8c6, 0, {0x20,0,14}, {7,1,14}},
        {runtime_cache, "GetNamespace", 0x83, 0, {0x20,0,14},
         {7,4,0x12,TypeClass,0x12,RuntimeModule,0x11,MetaImport,0x11,MdUtf8}},
        {type_class, "get_IsFunctionPointer", 0x9c6, 0, {0x20,0,2}, {}, Action::Virtual},
        {runtime_type, "get_IsFunctionPointer", 0x8c6, 0, {0x20,0,2}},
        {type_handle, "IsFunctionPointer", 0x93, 0, {0,1,2,0x12,RuntimeClass}},
        {type_class, "get_IsNested", 0x886, 0, {0x20,0,2}},
        {type_class, "op_Inequality", 0x896, 0, {0,2,2,0x12,TypeClass,0x12,TypeClass}},
        {runtime_type, "GetRuntimeModule", 0x83, 0, {0x20,0,0x12,RuntimeModule}},
        {runtime_module, "get_MetadataImport", 0x883, 0, {0x20,0,0x11,MetaImport}},
        {metadata_import, ".ctor", 0x1883, 0, {0x20,1,1,0x12,RuntimeModule}},
        {metadata_import, "GetMetadataImport", 0x91, 0x1000, {0,1,0x18,0x12,RuntimeModule}, {}, Action::Import},
        {metadata_import, "GetNamespace", 0x86, 0, {0x20,1,0x11,MdUtf8,8}, {7,1,0xf,5}},
        {metadata_import, "GetNamespace", 0x91, 0x1000, {0,3,8,0x18,8,0x10,0xf,5}, {}, Action::ReadNamespace},
        {metadata_import, "ThrowBadImageExceptionForHR", 0x91, 0, {0,1,1,8}},
        {"System.BadImageFormatException", ".ctor", 0x1886, 0, {0x20,0,1}, {}, Action::Unsupported},
        {md_utf8, ".ctor", 0x1883, 0, {0x20,1,1,0xf,1}, {7,1,0xf,5}},
        {md_utf8, "ToString", 0xc6, 0, {0x20,0,14}},
        {"System.String", "IsNullOrEmpty", 0x96, 0, {0,1,2,14}},
        {"System.String", "get_Length", 0x886, 0, {0x20,0,8}},
        {"System.String", "strlen", 0x93, 0, {0,1,8,0xf,5}},
        {"System.SpanHelpers", "IndexOfNullByte", 0x93, 0, {0,1,8,0xf,5},
         {7,0x15,0x19,0x19,
          0x15,0x11,Vector128Type,1,5,9,
          0x15,0x11,Vector256Type,1,5,9,
          0x15,0x11,Vector512Type,1,5,0xb,
          0x15,0x11,Vector256Type,1,5,9,
          0x15,0x11,Vector128Type,1,5,9,
          0x15,0x11,Vector128Type,1,5,9,
          0x15,0x11,Vector256Type,1,5,9,
          0x15,0x11,Vector128Type,1,5,9,
          0x15,0x11,Vector128Type,1,5,
          0x15,0x11,Vector128Type,1,5,9}},
        {"System.SpanHelpers", "ThrowMustBeNullTerminatedString", 0x91, 0, {0,0,1}, {}, Action::Unsupported},
        {"System.Runtime.Intrinsics.Vector128", "get_IsHardwareAccelerated", 0x896, 0, {0,0,2}, {},
         Action::Acceleration},
        {"System.Runtime.Intrinsics.Vector256", "get_IsHardwareAccelerated", 0x896, 0, {0,0,2}, {},
         Action::Acceleration},
        {"System.Runtime.Intrinsics.Vector512", "get_IsHardwareAccelerated", 0x896, 0, {0,0,2}, {},
         Action::Acceleration},
        {encoding_class, "get_UTF8", 0x896, 0, {0,0,0x12,EncodingClass}},
        {encoding_class, "GetString", 0x86, 0, {0x20,1,14,0x15,0x11,ByteSpan,1,5}, {}, Action::Decode},
        {byte_span, ".ctor", 0x1886, 0x100, {0x20,2,1,0xf,1,8}},
        {"System.Runtime.CompilerServices.RuntimeHelpers", "IsReferenceOrContainsReferences", 0x96, 0,
         {0x10,1,0,2}, {}, Action::ContainsByte},
        {"System.ThrowHelper", "ThrowInvalidTypeWithPointersNotSupported", 0x93, 0,
         {0,1,1,0x12,TypeClass}, {}, Action::Unsupported},
        {"System.ThrowHelper", "ThrowArgumentOutOfRangeException", 0x93, 0, {0,0,1}, {}, Action::Unsupported},
        {"System.Nullable", "GetUnderlyingType", 0x96, 0x0, {0,1,0x12,TypeClass,0x12,TypeClass}},
        {"System.ArgumentNullException", "ThrowIfNull", 0x96, 0x0, {0,2,1,0x1c,0xe}},
        {"System.ArgumentNullException", "Throw", 0x93, 0x0, {0,1,1,0xe}},
        {"System.ArgumentNullException", ".ctor", 0x1886, 0x0, {0x20,1,1,0xe}},
        {"System.ArgumentException", ".ctor", 0x1886, 0x0, {0x20,2,1,0xe,0xe}},
        {"System.SystemException", ".ctor", 0x1886, 0x0, {0x20,1,1,0xe}},
        {"System.Exception", ".ctor", 0x1886, 0x0, {0x20,1,1,0xe}},
        {"System.Exception", ".ctor", 0x1886, 0x0, {0x20,0,1}},
        {"System.Exception", "set_HResult", 0x886, 0x0, {0x20,1,1,8}},
        {"System.Object", ".ctor", 0x1886, 0x0, {0x20,0,1}},
        {"System.SR", "get_ArgumentNull_Generic", 0x893, 0x0, {0,0,0xe}},
        {"System.SR", "GetResourceString", 0x93, 0x0, {0,1,0xe,0xe}, {7,1,0xe}, Action::Resource},
        {type_class, "get_IsGenericParameter", 0x9c6, 0x0, {0x20,0,2}, {}, Action::Virtual},
        {runtime_type, "get_IsGenericParameter", 0x8c6, 0x0, {0x20,0,2}},
        {type_handle, "IsGenericVariable", 0x93, 0x1000, {0,1,2,0x12,RuntimeClass}, {}, Action::Variable},
        {type_class, "get_GenericParameterPosition", 0x9c6, 0x0, {0x20,0,8}, {}, Action::Virtual},
        {runtime_type, "get_GenericParameterPosition", 0x8c6, 0x0, {0x20,0,8}, {7,1,0x11,HandleType}},
        {type_handle, "GetGenericVariableIndex", 0x83, 0x0, {0x20,0,8}},
        {type_handle, "GetGenericVariableIndex", 0x91, 0x1000, {0,1,8,0x12,RuntimeClass}, {}, Action::VariableIndex},
        {"System.SR", "get_Arg_NotGenericParameter", 0x893, 0x0, {0,0,0xe}},
        {type_class, "get_ContainsGenericParameters", 0x9c6, 0x0, {0x20,0,2}, {}, Action::Virtual},
        {runtime_type, "get_ContainsGenericParameters", 0x8c6, 0x0, {0x20,0,2}, {7,1,0x11,HandleType}},
        {type_handle, "ContainsGenericVariables", 0x83, 0x0, {0x20,0,2}},
        {type_handle, "ContainsGenericVariables", 0x93, 0x1000, {0,1,2,0x12,RuntimeClass}, {}, Action::Contains},
        {member_info, "get_MetadataToken", 0x9c6, 0x0, {0x20,0,8}, {}, Action::Virtual},
        {runtime_type, "get_MetadataToken", 0x8c6, 0x0, {0x20,0,8}},
        {type_handle, "GetToken", 0x93, 0x1000, {0,1,8,0x12,RuntimeClass}, {}, Action::Token},
        {member_info, "get_DeclaringType", 0xdc6, 0x0, {0x20,0,0x12,TypeClass}, {}, Action::Virtual},
        {type_class, "get_DeclaringType", 0x8c6, 0x0, {0x20,0,0x12,TypeClass}, {}, Action::Virtual},
        {runtime_type, "get_DeclaringType", 0x8c6, 0x0, {0x20,0,0x12,TypeClass}},
        {runtime_cache, "GetEnclosingType", 0x83, 0x0, {0x20,0,0x12,RuntimeClass}, {7,1,0x12,RuntimeClass}},
        {runtime_cache, "GetRuntimeType", 0x83, 0x0, {0x20,0,0x12,RuntimeClass}},
        {type_handle, "GetDeclaringType", 0x93, 0x0, {0,1,0x12,RuntimeClass,0x12,RuntimeClass},
         {7,4,0x18,0x11,NativeType,0x11,CorElement,2}},
        {type_handle, "GetDeclaringTypeHandleForGenericVariable", 0x2091, 0x80, {0,1,0x18,0x18}, {},
         Action::ParameterOwner, "RuntimeTypeHandle_GetDeclaringTypeHandleForGenericVariable"},
        {type_handle, "GetDeclaringTypeHandle", 0x2091, 0x80, {0,1,0x18,0x18}, {},
         Action::Enclosing, "RuntimeTypeHandle_GetDeclaringTypeHandle"},
        {type_class, "get_IsGenericType", 0x9c6, 0x0, {0x20,0,2}, {}, Action::Virtual},
        {runtime_type, "get_IsGenericType", 0x8c6, 0x0, {0x20,0,2}, {7,1,0x11,NativeType}},
        {type_class, "get_IsGenericTypeDefinition", 0x9c6, 0x0, {0x20,0,2}, {}, Action::Virtual},
        {runtime_type, "get_IsGenericTypeDefinition", 0x8c6, 0x0, {0x20,0,2}, {7,1,0x11,NativeType}},
        {type_class, "GetGenericTypeDefinition", 0x1c6, 0x0, {0x20,0,0x12,TypeClass}, {}, Action::Virtual},
        {runtime_type, "GetGenericTypeDefinition", 0xc6, 0x0, {0x20,0,0x12,TypeClass}},
        {type_class, "get_GenericTypeArguments", 0x9c6, 0x0, {0x20,0,0x1d,0x12,TypeClass}},
        {type_class, "GetGenericParameterConstraints", 0x1c6, 0x0,
         {0x20,0,0x1d,0x12,TypeClass}, {}, Action::Virtual},
        {runtime_type, "GetGenericParameterConstraints", 0xc6, 0x0,
         {0x20,0,0x1d,0x12,TypeClass}, {7,1,0x11,HandleType}},
        {type_class, "get_DeclaringMethod", 0x9c6, 0x0, {0x20,0,0x12,MethodBaseClass}, {}, Action::Virtual},
        {runtime_type, "get_DeclaringMethod", 0x8c6, 0x0, {0x20,0,0x12,MethodBaseClass},
         {7,1,0x12,MethodInterface}},
        {type_class, "get_IsGenericTypeParameter", 0x9c6, 0x0, {0x20,0,2}},
        {type_class, "get_IsGenericMethodParameter", 0x9c6, 0x0, {0x20,0,2}},
        {method_base, "op_Equality", 0x896, 0x100, {0,2,2,0x12,MethodBaseClass,0x12,MethodBaseClass}},
        {method_base, "op_Inequality", 0x896, 0x0, {0,2,2,0x12,MethodBaseClass,0x12,MethodBaseClass}},
        {"System.Object", "Equals", 0x1c6, 0x0, {0x20,1,2,0x1c}, {}, Action::Unsupported},
        {"System.Object", "GetHashCode", 0x1c6, 0, {0x20,0,8}, {}, Action::Unsupported},
        {type_handle, "GetDeclaringMethodForGenericParameter", 0x93, 0x0,
         {0,1,0x12,MethodInterface,0x12,RuntimeClass}, {7,1,0x12,MethodInterface}},
        {type_handle, "GetDeclaringMethodForGenericParameter", 0x2091, 0x80,
         {0,2,1,0x11,QCallType,0x11,ObjectHandle}, {}, Action::DeclaringMethod,
         "RuntimeTypeHandle_GetDeclaringMethodForGenericParameter"},
        {public_method_handle, "GetDeclaringType", 0x93, 0x0, {0,1,0x12,RuntimeClass,0x12,MethodInterface}},
        {public_method_handle, "GetDeclaringType", 0x93, 0x0, {0,1,0x12,RuntimeClass,0x11,MethodHandleType}},
        {public_method_handle, "GetMethodTable", 0x91, 0x1000,
         {0,1,0xf,0x11,MethodTable,0x11,MethodHandleType}, {}, Action::MethodTableOf},
        {type_handle, "GetRuntimeType", 0x93, 0x100, {0,1,0x12,RuntimeClass,0xf,0x11,MethodTable}},
        {runtime_type, "GetMethodBase", 0x93, 0x0,
         {0,2,0x12,MethodBaseClass,0x12,RuntimeClass,0x12,MethodInterface}},
        {runtime_type, "GetMethodBase", 0x93, 0x0,
         {0,2,0x12,MethodBaseClass,0x12,RuntimeClass,0x11,MethodHandleType},
         {7,11,0x12,RuntimeClass,0x1d,0x12,RuntimeClass,0x12,MethodBaseClass,0x12,ResolverClass,
          0x1d,0x12,MethodBaseClass,2,8,0x11,MethodHandleType,0x12,RuntimeClass,0x12,RuntimeClass,
          0x12,RuntimeClass}},
        {public_method_handle, "IsDynamicMethod", 0x93, 0x1000, {0,1,2,0x11,MethodHandleType}, {}, Action::DynamicMethod},
        {public_method_handle, "IsConstructor", 0x93, 0x1000, {0,1,2,0x11,MethodHandleType}, {}, Action::Constructor},
        {public_method_handle, "IsGenericMethodDefinition", 0x93, 0x1000,
         {0,1,2,0x11,MethodHandleType}, {}, Action::MethodDefinition},
        {public_method_handle, "HasMethodInstantiation", 0x93, 0x1000,
         {0,1,2,0x11,MethodHandleType}, {}, Action::HasMethodArguments},
        {public_method_handle, "GetStubIfNeeded", 0x93, 0x0,
         {0,3,0x11,MethodHandleType,0x11,MethodHandleType,0x12,RuntimeClass,0x1d,0x12,RuntimeClass},
         {7,1,0x11,MethodHandleType}},
        {public_method_handle, "GetStubIfNeededInternal", 0x91, 0x1000,
         {0,2,0x11,MethodHandleType,0x11,MethodHandleType,0x12,RuntimeClass}, {}, Action::Stub},
        {method_handle, "IsNullHandle", 0x83, 0x0, {0x20,0,2}},
        {method_handle, "get_Value", 0x883, 0x0, {0x20,0,0x18}},
        {public_method_handle, "get_Value", 0x886, 0x0, {0x20,0,0x18}, {7,1,0x11,MethodHandleType}},
        {public_method_handle, ".ctor", 0x1883, 0x0, {0x20,1,1,0x12,MethodInterface}},
        {method_base, "get_MethodHandle", 0xdc6, 0x0, {0x20,0,0x11,MethodHandleClass}, {}, Action::Virtual},
        {runtime_method, "get_MethodHandle", 0x8c6, 0x0, {0x20,0,0x11,MethodHandleClass}},
        {runtime_cache, "GetMethod", 0x83, 0x0,
         {0x20,2,0x12,MethodBaseClass,0x12,RuntimeClass,0x11,MethodHandleType}},
        {runtime_cache, "GetMemberCache", 0x81, 0x0,
         {0x30,1,1,0x15,0x12,MethodCache,1,0x1e,0,0x10,0x15,0x12,MethodCache,1,0x1e,0},
         {7,2,0x15,0x12,MethodCache,1,0x1e,0,0x15,0x12,MethodCache,1,0x1e,0}},
        {method_cache, "AddMethod", 0x83, 0x0,
         {0x20,3,0x12,MethodBaseClass,0x12,RuntimeClass,0x11,MethodHandleType,0x11,CacheKind},
         {7,13,0x1d,0x13,0,0x1d,0x13,0,0x11,MethodFlags,2,2,0x11,BindFlags,0x1d,0x13,0,8,
          0x13,0,0x12,RuntimeMethodInfoType,0x11,MethodHandleClass,0x13,0,0x12,RuntimeCtor}},

        // Validate the other paths in GetMethodBase and MemberInfoCache but do
        // not execute them for a reflected, already-interned MethodDef.
        {public_method_handle, "GetResolver", 0x93, 0x1000,
         {0,1,0x12,ResolverClass,0x11,MethodHandleType}, {}, Action::Unsupported},
        {"System.Resolver", "GetDynamicMethod", 0x7c3, 0x0,
         {0x20,0,0x12,MethodInfoType}, {}, Action::Unsupported},
        {type_class, "IsSubclassOf", 0x1c6, 0x0, {0x20,1,2,0x12,TypeClass}, {}, Action::Unsupported},
        {type_class, "get_IsArray", 0x886, 0x0, {0x20,0,2}, {}, Action::Unsupported},
        {public_method_handle, "GetName", 0x93, 0x0, {0,1,0xe,0x11,MethodHandleType}, {}, Action::Unsupported},
        {type_class, "GetMember", 0x1c6, 0x0,
         {0x20,3,0x1d,0x12,MemberClass,0xe,0x11,MemberKinds,0x11,BindFlags}, {}, Action::Unsupported},
        {"System.SR", "get_Argument_ResolveMethodHandle", 0x893, 0x0, {0,0,0xe}, {}, Action::Unsupported},
        {"System.SR", "Format", 0x93, 0x0, {0,3,0xe,0xe,0x1c,0x1c}, {}, Action::Diagnostic},
        {runtime_type, "GetBaseType", 0x81, 0x0, {0x20,0,0x12,RuntimeClass}, {}, Action::Unsupported},
        {public_method_handle, "GetMethodInstantiationInternal", 0x93, 0x0,
         {0,1,0x1d,0x12,RuntimeClass,0x11,MethodHandleType}, {}, Action::Unsupported},
        {public_method_handle, "GetMethodFromCanonical", 0x93, 0x1000,
         {0,2,0x11,MethodHandleType,0x11,MethodHandleType,0x12,RuntimeClass}, {}, Action::Unsupported},
        {"System.Reflection.TypeInfo", "IsAssignableFrom", 0x1c6, 0x0,
         {0x20,1,2,0x12,TypeInfoClass}, {}, Action::Unsupported},
        {"System.Object", "ToString", 0x1c6, 0x0, {0x20,0,0xe}, {}, Action::Unsupported},
        {runtime_cache, "GetConstructor", 0x83, 0x0,
         {0x20,2,0x12,MethodBaseClass,0x12,RuntimeClass,0x11,MethodHandleType}, {}, Action::Unsupported},
        {runtime_cache, "GetGenericMethodInfo", 0x83, 0x0,
         {0x20,1,0x12,MethodInfoType,0x11,MethodHandleType}, {}, Action::CacheIL},
        {public_method_handle, "<GetStubIfNeeded>g__GetStubIfNeededWorker|47_0", 0x93, 0x8,
         {0,3,0x11,MethodHandleType,0x11,MethodHandleType,0x12,RuntimeClass,0x1d,0x12,RuntimeClass}},
        {method_cache, ".ctor", 0x1883, 0x0, {0x20,1,1,0x12,CacheClass}, {}, Action::Unsupported},
        {"System.Threading.Interlocked", "CompareExchange", 0x96, 0x100,
         {0x10,1,3,0x1e,0,0x10,0x1e,0,0x1e,0,0x1e,0}, {}, Action::Unsupported},
        {public_method_handle, "GetAttributes", 0x93, 0x1000,
         {0,1,0x11,MethodFlags,0x11,MethodHandleType}, {}, Action::Unsupported},
        {method_cache, "get_ReflectedType", 0x883, 0x0, {0x20,0,0x12,RuntimeClass}, {}, Action::Unsupported},
        {runtime_type, "FilterPreCalculate", 0x93, 0x0, {0,3,0x11,BindFlags,2,2,2}, {}, Action::Unsupported},
        {runtime_method, ".ctor", 0x1883, 0x0,
         {0x20,6,1,0x11,MethodHandleType,0x12,RuntimeClass,0x12,CacheClass,0x11,MethodFlags,
          0x11,BindFlags,0x1c}, {}, Action::Unsupported},
        {"System.Reflection.RuntimeConstructorInfo", ".ctor", 0x1883, 0x0,
         {0x20,5,1,0x11,MethodHandleType,0x12,RuntimeClass,0x12,CacheClass,0x11,MethodFlags,
          0x11,BindFlags}, {}, Action::Unsupported},
        {method_cache, "Insert", 0x83, 0x0, {0x20,3,1,0x10,0x1d,0x13,0,0xe,0x11,ListKind}, {}, Action::Unsupported},
        {method_base, "GetGenericArguments", 0x1c6, 0x0, {0x20,0,0x1d,0x12,TypeClass}, {}, Action::Virtual},
        {method_info, "GetGenericArguments", 0xc6, 0x0, {0x20,0,0x1d,0x12,TypeClass}, {}, Action::Virtual},
        {runtime_method, "GetGenericArguments", 0xc6, 0x0, {0x20,0,0x1d,0x12,TypeClass}},
        {public_method_handle, "GetMethodInstantiationPublic", 0x93, 0x0,
         {0,1,0x1d,0x12,TypeClass,0x12,MethodInterface}, {7,2,0x1d,0x12,RuntimeClass,0x1d,0x12,TypeClass}},
        {public_method_handle, "EnsureNonNullMethodInfo", 0x93, 0x0, {0,1,0x12,MethodInterface,0x12,MethodInterface}},
        {public_method_handle, "GetMethodInstantiation", 0x2091, 0x80,
         {0,3,1,0x11,MethodHandleType,0x11,ObjectHandle,0x11,InteropBool}, {},
         Action::MethodInstantiation, "RuntimeMethodHandle_GetMethodInstantiation"},
        {type_class, "GetGenericArguments", 0x1c6, 0x0, {0x20,0,0x1d,0x12,TypeClass}, {}, Action::Virtual},
        {runtime_type, "GetGenericArguments", 0xc6, 0x0, {0x20,0,0x1d,0x12,TypeClass}, {7,1,0x11,HandleType}},
        {runtime_type, "GetNativeTypeHandle", 0x83, 0x0, {0x20,0,0x11,NativeType}},
        {native_type, ".ctor", 0x1886, 0x100, {0x20,1,1,0xf,1}},
        {native_type, "get_IsTypeDesc", 0x886, 0x100, {0x20,0,2}},
        {native_type, "AsMethodTable", 0x86, 0x100, {0x20,0,0xf,0x11,MethodTable}},
        {"System.Runtime.CompilerServices.MethodTable", "get_HasInstantiation", 0x886, 0x0, {0x20,0,2}},
        {"System.Runtime.CompilerServices.MethodTable", "get_IsGenericTypeDefinition", 0x886, 0x0, {0x20,0,2}},
        {"System.GC", "KeepAlive", 0x96, 0x8, {0,1,1,0x1c}},
        {"System.SR", "get_InvalidOperation_NotGenericType", 0x893, 0x0, {0,0,0xe}},
        {"System.InvalidOperationException", ".ctor", 0x1886, 0x0, {0x20,1,1,0xe}},
        {"System.SR", "get_Arg_InvalidOperationException", 0x893, 0x0, {0,0,0xe}},
        {runtime_type, "get_Cache", 0x881, 0x100, {0x20,0,0x12,CacheClass}, {7,1,0x1c}},
        {"System.Runtime.InteropServices.GCHandle", "InternalGet", 0x93, 0x0, {0,1,0x1c,0x18}},
        {unsafe_type, "As", 0x96, 0x100, {0x10,1,1,0x1e,0,0x1c}, {}, Action::AsCache},
        {runtime_type, "InitializeCache",
         0x81, 0x8, {0x20,0,0x12,CacheClass}, {7,4,0x12,CacheClass,0x11,HandleType,0x18,0x12,CacheClass}},
        {type_handle, ".ctor", 0x1883, 0x0, {0x20,1,1,0x12,RuntimeClass}},
        {type_handle, "GetGCHandle", 0x83, 0x0, {0x20,1,0x18,0x11,GCHandleType}, {7,1,0x11,HandleType}},
        {type_handle, "GetGCHandle",
         0x2091, 0x80, {0,2,0x18,0x11,QCallType,0x11,GCHandleType}, {},
         Action::Allocate, "QCall_GetGCHandleForTypeHandle"},
        {type_handle, "FreeGCHandle", 0x83, 0x0, {0x20,1,0x18,0x18}, {7,1,0x11,HandleType}},
        {type_handle, "FreeGCHandle",
         0x2091, 0x80, {0,2,0x18,0x11,QCallType,0x18}, {}, Action::Release, "QCall_FreeGCHandleForTypeHandle"},
        {"System.Threading.Interlocked", "CompareExchange", 0x96, 0x100, {0,3,0x18,0x10,0x18,0x18,0x18}},
        {unsafe_type, "As", 0x96, 0x100, {0x10,2,1,0x10,0x1e,1,0x10,0x1e,0}, {}, Action::AsLong},
        {"System.Threading.Interlocked", "CompareExchange",
         0x96, 0x100, {0,3,0xa,0x10,0xa,0xa,0xa}, {}, Action::Interlocked},
        {"System.Runtime.InteropServices.GCHandle", "InternalCompareExchange",
         0x93, 0x1000, {0,3,0x1c,0x18,0x1c,0x1c}, {}, Action::Exchange},
        {runtime_cache, ".ctor", 0x1883, 0x0, {0x20,1,1,0x12,RuntimeClass}},
        {type_handle, "GetModule", 0x93, 0x0, {0,1,0x12,RuntimeModule,0x12,RuntimeClass}},
        {type_handle, "GetModuleIfExists",
         0x91, 0x1000, {0,1,0x12,RuntimeModule,0x12,RuntimeClass}, {}, Action::Module},
        {type_handle, "<GetModule>g__GetModuleWorker|48_0",
         0x93, 0x8, {0,1,0x12,RuntimeModule,0x12,RuntimeClass}, {7,1,0x12,RuntimeModule}},
        {type_handle, "GetModuleSlow",
         0x2091, 0x80, {0,2,1,0x11,ObjectHandle,0x11,ObjectHandle}, {},
         Action::ModuleSlow, "RuntimeTypeHandle_GetModuleSlow"},
        {runtime_module, "get_RuntimeType", 0x883, 0x0, {0x20,0,0x12,RuntimeClass}, {7,1,0x12,RuntimeClass}},
        {"System.ModuleHandle", "GetModuleType",
         0x93, 0x0, {0,1,0x12,RuntimeClass,0x12,RuntimeModule}, {7,1,0x12,RuntimeClass}},
        {"System.ModuleHandle", "GetModuleType",
         0x2093, 0x80, {0,2,1,0x11,QCallModule,0x11,ObjectHandle}, {},
         Action::ModuleType, "ModuleHandle_GetModuleType"},
        {qmodule, ".ctor", 0x1883, 0x0, {0x20,1,1,0x10,0x12,RuntimeModule}},
        {runtime_module, "GetUnderlyingNativeHandle", 0x83, 0x0, {0x20,0,0x18}},
        {type_class, "op_Equality", 0x896, 0x0, {0,2,2,0x12,TypeClass,0x12,TypeClass}},
        {type_class, "Equals", 0x1c6, 0x0, {0x20,1,2,0x12,TypeClass}, {}, Action::Unsupported},
        {runtime_cache, "GetGenericTypeDefinition", 0x83, 0x0, {0x20,0,0x12,RuntimeClass}},
        {runtime_cache, "<GetGenericTypeDefinition>g__CacheGenericDefinition|50_0",
         0x81, 0x8, {0x20,0,0x12,RuntimeClass}, {7,3,0x12,RuntimeClass,0x12,RuntimeClass,0x12,RuntimeClass}},
        {qtype, ".ctor", 0x1883, 0x0, {0x20,1,1,0x10,0x12,RuntimeClass}},
        {runtime_type, "GetUnderlyingNativeHandle", 0x83, 0x0, {0x20,0,0x18}},
        {qtype, ".ctor", 0x1883, 0x0, {0x20,1,1,0x10,0x11,HandleType}},
        {handle, "Create", 0x93, 0x0, {0x10,1,1,0x11,ObjectHandle,0x10,0x1e,0}},
        {unsafe_type, "AsPointer", 0x96, 0x100, {0x10,1,1,0xf,1,0x10,0x1e,0}, {}, Action::Address},
        {handle, ".ctor", 0x1881, 0x0, {0x20,1,1,0xf,1}},
        {type_handle, "GetGenericTypeDefinition",
         0x2093, 0x80, {0,2,1,0x11,QCallType,0x11,ObjectHandle}, {},
         Action::Definition, "RuntimeTypeHandle_GetGenericTypeDefinition"},
        {type_class, "GetTypeFromHandle", 0x96, 0x0, {0,1,0x12,TypeClass,0x11,HandleType}},
        {type_class, "GetRootElementType", 0x83, 0x0, {0x20,0,0x12,TypeClass}, {7,1,0x12,TypeClass}},
        {type_class, "get_HasElementType", 0x886, 0x0, {0x20,0,2}},
        {type_class, "HasElementTypeImpl", 0x5c4, 0x0, {0x20,0,2}, {}, Action::Virtual},
        {runtime_type, "HasElementTypeImpl", 0xc4, 0x0, {0x20,0,2}},
        {type_handle, "HasElementType", 0x93, 0x0, {0,1,2,0x12,RuntimeClass}, {7,1,0x11,CorElement}},
        {runtime_type, "GetCorElementType", 0x83, 0x0, {0x20,0,0x11,CorElement}, {7,1,0x11,NativeType}},
        {native_type, "GetCorElementType", 0x86, 0x0, {0x20,0,8}},
        {native_type, "GetCorElementType",
         0x2091, 0x80, {0,1,8,0xf,1}, {}, Action::Element, "TypeHandle_GetCorElementType"},
        {type_class, "GetElementType", 0x5c6, 0x0, {0x20,0,0x12,TypeClass}, {}, Action::Virtual},
        {runtime_type, "GetElementType", 0xc6, 0x0, {0x20,0,0x12,TypeClass}},
        {type_handle, "GetElementType", 0x93, 0x0, {0,1,0x12,RuntimeClass,0x12,RuntimeClass}, {7,1,0x18}},
        {type_handle, "GetElementTypeHandle", 0x91, 0x1000, {0,1,0x18,0x18}, {}, Action::ElementHandle},
        {type_handle, "GetRuntimeTypeFromHandle", 0x93, 0x0, {0,1,0x12,RuntimeClass,0x18}, {7,1,0x11,NativeType}},
        {type_handle, "GetRuntimeTypeFromHandleSlow", 0x91, 0x8, {0,1,0x12,RuntimeClass,0x18}, {7,1,0x12,RuntimeClass}},
        {type_handle, "GetRuntimeTypeFromHandleSlow", 0x2091, 0x80, {0,2,1,0x18,0x11,ObjectHandle}, {},
         Action::PublishType, "RuntimeTypeHandle_GetRuntimeTypeFromHandleSlow"},
        {auxiliary, "get_ExposedClassObject", 0x886, 0x0, {0x20,0,0x12,RuntimeClass}},
        {native_type, "AsTypeDesc", 0x86, 0x100, {0x20,0,0xf,0x11,TypeDescription}, {}, Action::Unsupported},
        {description, "get_ExposedClassObject", 0x886, 0x0, {0x20,0,0x12,RuntimeClass}, {}, Action::Unsupported},
        {type_class, "get_TypeHandle", 0x9c6, 0x0, {0x20,0,0x11,HandleType}, {7,1,0x11,HandleType}, Action::Virtual},
        {runtime_type, "get_TypeHandle", 0x8c6, 0x0, {0x20,0,0x11,HandleType}},
        {type_handle, "GetConstraints",
         0x83, 0x0, {0x20,0,0x1d,0x12,TypeClass}, {7,2,0x1d,0x12,TypeClass,0x11,HandleType}},
        {type_handle, "GetConstraints", 0x2091, 0x80, {0,2,1,0x11,QCallType,0x11,ObjectHandle}, {},
         Action::Constraints, "RuntimeTypeHandle_GetConstraints"},
        {type_handle, "GetInstantiationPublic",
         0x83, 0x0, {0x20,0,0x1d,0x12,TypeClass}, {7,2,0x1d,0x12,TypeClass,0x11,HandleType}},
        {type_handle, "GetNativeHandle", 0x83, 0x0, {0x20,0,0x11,HandleType}},
        {type_handle, "GetRuntimeTypeChecked", 0x83, 0x0, {0x20,0,0x12,RuntimeClass}},
        {type_handle, "get_Value", 0x886, 0x0, {0x20,0,0x18}},
        {"System.SR", "get_Arg_InvalidHandle", 0x893, 0x0, {0,0,0xe}},
        {"System.ArgumentNullException", ".ctor", 0x1886, 0x0, {0x20,2,1,0xe,0xe}},
        {type_handle, "GetInstantiation",
         0x2093, 0x80, {0,3,1,0x11,QCallType,0x11,ObjectHandle,0x11,InteropBool}, {},
         Action::Instantiation, "RuntimeTypeHandle_GetInstantiation"},
        {method_info, "CreateDelegate", 0x86, 0, {0x30,1,0,0x1e,0}},
        {method_info, "CreateDelegate", 0x86, 0, {0x30,1,1,0x1e,0,0x1c}},
        {method_info, "CreateDelegate", 0x1c6, 0, {0x20,1,0x12,DelegateType,0x12,TypeClass}, {}, Action::Virtual},
        {method_info, "CreateDelegate", 0x1c6, 0, {0x20,2,0x12,DelegateType,0x12,TypeClass,0x1c}, {}, Action::Virtual},
        {runtime_method, "CreateDelegate", 0xc6, 0, {0x20,1,0x12,DelegateType,0x12,TypeClass}},
        {runtime_method, "CreateDelegate", 0xc6, 0, {0x20,2,0x12,DelegateType,0x12,TypeClass,0x1c}},
        {runtime_method, "CreateDelegateInternal", 0x81, 0,
         {0x20,3,0x12,DelegateType,0x12,TypeClass,0x1c,0x11,BindingFlagsType}},
        {runtime_method, "GetDeclaringTypeInternal", 0x83, 0, {0x20,0,0x12,RuntimeClass}},
        {runtime_method, "System.IRuntimeMethodInfo.get_Value", 0x9e1, 0, {0x20,0,0x11,MethodHandleType}},
        {method_interface, "get_Value", 0xdc6, 0, {0x20,0,0x11,MethodHandleType}, {}, Action::Virtual},
        {method_handle, ".ctor", 0x1883, 0, {0x20,1,1,0x18}},
        {runtime_type, "IsDelegate", 0x83, 0, {0x20,0,2}, {7,2,0x11,NativeType,0x11,NativeType}},
        {native_type, "TypeHandleOf", 0x96, 0x100, {0x10,1,0,0x11,NativeType}},
        {type_handle, "ToIntPtr", 0x96, 0, {0,1,0x18,0x11,HandleType}},
        {delegate_type, "CreateDelegateInternal", 0x93, 0,
         {0,4,0x12,DelegateType,0x12,RuntimeClass,0x12,RuntimeMethodInfoType,0x1c,0x11,BindingFlagsType},
         {7,1,0x12,DelegateType}},
        {delegate_type, "InternalAlloc", 0x91, 0, {0,1,0x12,MulticastType,0x12,RuntimeClass}},
        {type_handle, "InternalAlloc", 0x93, 0, {0,1,0x1c,0x12,RuntimeClass}, {7,1,0x11,NativeType}},
        {type_handle, "InternalAlloc", 0x93, 0, {0,1,0x1c,0x0f,0x11,MethodTable}, {7,1,0x1c}},
        {type_handle, "InternalAlloc", 0x2091, 0x80,
         {0,2,1,0x0f,0x11,MethodTable,0x11,ObjectHandle}, {},
         Action::AllocateDelegate, "RuntimeTypeHandle_InternalAlloc"},
        {delegate_type, "BindToMethodInfo", 0x81, 0,
         {0x20,4,2,0x1c,0x12,MethodInterface,0x12,RuntimeClass,0x11,BindingFlagsType},
         {7,1,0x12,DelegateType}},
        {delegate_type, "BindToMethodInfo", 0x91, 0,
         {0,5,2,0x11,ObjectHandle,0x11,ObjectHandle,0x11,MethodHandleType,0x11,QCallType,0x11,BindingFlagsType}},
        {delegate_type, "<BindToMethodInfo>g____PInvoke|21_0", 0x2093, 0x80,
         {0,5,8,0x11,ObjectHandle,0x11,ObjectHandle,0x11,MethodHandleType,0x11,QCallType,0x11,BindingFlagsType},
         {}, Action::BindDelegate, "Delegate_BindToMethodInfo"},
        {"System.ArgumentException", ".ctor", 0x1886, 0, {0x20,1,1,0xe}},
        {"System.SR", "get_Argument_MustBeRuntimeType", 0x893, 0, {0,0,0xe}},
        {"System.SR", "get_Arg_MustBeDelegate", 0x893, 0, {0,0,0xe}},
        {"System.SR", "get_Arg_DlgtTargMeth", 0x893, 0, {0,0,0xe}},
    };
    return list;
}

const std::vector<FieldSpec>& fields() {
    static const std::vector<FieldSpec> list{
        {runtime_cache, "m_namespace", 1, {6,14}, Member::Namespace},
        {metadata_import, "m_metadataImport2", 0x21, {6,0x18}, Member::Import},
        {md_utf8, "m_StringHeapByteLength", 0x21, {6,8}, Member::ByteLength},
        {md_utf8, "m_pStringHeap", 0x21, {6,0xf,5}, Member::HeapName},
        {byte_span, "_reference", 0x23, {6,0x10,0x13,0}, Member::SpanData},
        {byte_span, "_length", 0x21, {6,8}, Member::SpanLength},
        {"System.String", "_stringLength", 0xa1, {6,8}, Member::StringLength},
        {"System.Text.UTF8Encoding", "s_default", 0x33, {6,0x12,Utf8Default}, Member::Utf8},
        {public_method_handle, "m_value", 0x21, {6,0x12,MethodInterface}, Member::MethodReference},
        {runtime_cache, "m_methodInfoCache", 0x1, {6,0x15,0x12,MethodCache,1,0x12,RuntimeMethodInfoType},
         Member::MethodCacheSlot},
        {method_cache, "m_allMembers", 0x1, {6,0x1d,0x13,0}, Member::AllMembers},
        {method_cache, "m_runtimeTypeCache", 0x21, {6,0x12,CacheClass}, Member::ReflectedCache},
        {runtime_type, "m_cache", 0x1, {6,0x18}, Member::CacheAddress},
        {runtime_type, "m_handle", 0x3, {6,0x18}, Member::Handle},
        {runtime_cache, "m_runtimeType", 0x21, {6,0x12,RuntimeClass}, Member::Owner},
        {runtime_cache, "m_enclosingType", 0x1, {6,0x12,RuntimeClass}, Member::Enclosing},
        {runtime_cache, "m_typeCode", 0x1, {6,0x11,TypeCode}, Member::TypeCode},
        {type_class, "EmptyTypes", 0x36, {6,0x1d,0x12,TypeClass}, Member::Empty},
        {"System.IntPtr", "Zero", 0x36, {6,0x18}, Member::Zero},
        {"System.Runtime.CompilerServices.MethodTable", "Flags", 0x1, {6,9}, Member::Flags},
        {"System.Runtime.CompilerServices.MethodTable", "AuxiliaryData", 0x6,
         {6,0xf,0x11,AuxiliaryData}, Member::Auxiliary},
        {auxiliary, "ExposedClassObjectRaw", 0x1, {6,0x18}, Member::Exposed},
        {auxiliary, "Flags", 1, {6,9}, Member::CompareFlags},
        {"System.Runtime.CompilerServices.RawData", "Data", 6, {6,5}, Member::RawByte},
        {runtime_cache, "m_toString", 1, {6,14}, Member::Display},
        {string_handle, "_ptr", 1, {6,0xf,1}, Member::Pointer},
        {"System.Exception", "_innerException", 0x21, {6,0x12,ExceptionClass}, Member::Inner},
        {handle, "_ptr", 0x1, {6,0xf,1}, Member::Pointer},
        {qmodule, "_ptr", 0x1, {6,0xf,1}, Member::Pointer},
        {qmodule, "_module", 0x1, {6,0x18}, Member::Wrapper},
        {qtype, "_ptr", 0x1, {6,0xf,1}, Member::Pointer},
        {qtype, "_handle", 0x1, {6,0x18}, Member::Wrapper},
        {type_handle, "m_type", 0x3, {6,0x12,RuntimeClass}, Member::RuntimeType},
        {native_type, "m_asTAddr", 0x21, {6,0xf,1}, Member::Native},
        {runtime_cache, "m_isGlobal", 0x21, {6,2}, Member::Global},
        {runtime_cache, "_genericTypeDefinition", 0x1, {6,0x12,RuntimeClass}, Member::Definition},
        {runtime_module, "m_runtimeType", 0x1, {6,0x12,RuntimeClass}, Member::ModuleType},
        {runtime_module, "m_pData", 0x21, {6,0x18}, Member::Module},
        {"System.ArgumentException", "_paramName", 0x21, {6,0xe}, Member::Parameter},
        {"System.Exception", "_HResult", 0x1, {6,8}, Member::Result},
        {"System.Exception", "_xcode", 0x21, {6,8}, Member::Code},
        {"System.Exception", "_message", 0x3, {6,0xe}, Member::Message},
        {"System.Runtime.CompilerServices.MethodTable", "ParentMethodTable", 6,
         {6,0x0f,0x11,MethodTable}, Member::Parent},
        {runtime_method, "m_declaringType", 0x21, {6,0x12,RuntimeClass}, Member::Declaring},
        {runtime_method, "m_reflectedTypeCache", 0x21, {6,0x12,CacheClass}, Member::MethodCacheOwner},
        {runtime_method, "m_handle", 0x21, {6,0x18}, Member::MethodPointer},
        {method_handle, "m_handle", 1, {6,0x18}, Member::Native},
    };
    return list;
}

enum class Group : uint8_t { Void, Number, Object, Value, Address, Disabled, Pending = 16 };

Group group(const Pattern& sig, size_t& pos) {
    const auto item = sig.at(pos++);
    switch (item) {
    case 1: return Group::Void;
    case 0x0e: case 0x1c: return Group::Object;
    case 0x0f: group(sig, pos); return Group::Number;
    case 0x10: group(sig, pos); return Group::Address;
    case 0x11: {
        const auto token = sig.at(pos++);
        return token == TypeNameFlags || token == TypeCode || token == GCHandleType || token == CorElement || token == InteropBool ||
               token == CacheKind || token == MethodFlags || token == BindFlags || token == ListKind ||
               token == MemberKinds || token == BindingFlagsType ? Group::Number : Group::Value;
    }
    case 0x12: case 0x13: case 0x1e: ++pos; return Group::Object;
    case 0x15: {
        if (sig.at(pos) == 0x12) {
            ++pos;
            require(sig.at(pos++) == MethodCache && sig.at(pos++) == 1 &&
                    group(sig, pos) == Group::Object, "invalid query member cache");
            return Group::Object;
        }
        require(sig.at(pos++) == 0x11, "invalid query generic value");
        const auto owner = sig.at(pos++);
        require(owner >= ByteSpan && owner <= Vector512Type && sig.at(pos++) == 1 && sig.at(pos++) == 5,
                "invalid query generic specialization");
        return Group::Value;
    }
    case 0x45: // Pinned local holding the result of CopyRuntimeTypeHandles.
        require(sig.at(pos) == 0x1d && sig.at(pos + 1) == 0x18, "invalid pinned type query local");
        return group(sig, pos);
    case 0x1d: group(sig, pos); return Group::Object;
    case 2: case 5: case 8: case 9: case 0x0a: case 0x0b: case 0x18: case 0x19: return Group::Number;
    default: throw metadata::ParseError{5, 0, "invalid type query slot"};
    }
}

bool value_owner(std::string_view owner) {
    return owner == string_handle || owner == "System.Int32" || owner == native_type || owner == type_handle || owner == method_handle ||
           owner == handle || owner == qtype || owner == qmodule || owner == public_method_handle ||
           owner == md_utf8 || owner == metadata_import || owner == byte_span;
}

Group receiver(std::string_view owner) {
    if (owner == "System.Runtime.CompilerServices.MethodTable" || owner == auxiliary || owner == description)
        return Group::Number;
    return value_owner(owner) ? Group::Address : Group::Object;
}

struct Body;
struct Step {
    const Body* call = nullptr;
    const FieldSpec* field = nullptr;
    std::u16string text;
    uint32_t literal = 0;
    enum class Cast { Cache, Runtime, Method, Ctor, Other } cast = Cast::Cache;
};
struct Body {
    const Declaration* declaration = nullptr;
    Function fn;
    std::vector<Step> steps;
    std::vector<Group> arguments, locals;
    std::vector<uint32_t> local_types;
    std::shared_ptr<const LinkedSpanOrder> equality;
    Group result = Group::Void;
    bool ready = false;

    bool make_method() const { return fn.method->type == runtime_method && fn.method->name == "MakeGenericMethod"; }
    bool construct() const {
        return make_method() || (fn.method->type == runtime_type && fn.method->name == "MakeGenericType");
    }
    bool validate_arguments() const {
        return fn.method->type == runtime_type && fn.method->name == "ValidateGenericArguments";
    }
    bool byte_scan() const { return fn.method->name == "IndexOfNullByte"; }

    void describe() {
        const auto& d = *declaration;
        const auto& sig = d.signature;
        size_t pos = sig[0] & 0x10 ? 2 : 1;
        const auto count = sig.at(pos++);
        result = group(sig, pos);
        if (sig[0] & 0x20) arguments.push_back(receiver(d.owner));
        for (uint32_t i = 0; i < count; ++i) arguments.push_back(group(sig, pos));
        require(pos == sig.size() && arguments.size() <= query_arguments && count == fn.method->parameter_count,
                "invalid type query parameters");
        if (d.action != Action::Managed || d.locals.empty()) return;
        pos = 2;
        for (uint32_t i = 0; i < d.locals.at(1); ++i) {
            const auto kind = group(d.locals, pos);
            locals.push_back(kind);
            local_types.push_back(kind == Group::Value ? d.locals.at(pos - 1) : 0);
        }
        require(pos == d.locals.size() && locals.size() <= (byte_scan() ? 21u : query_locals),
                "invalid type query locals");
    }

    void verify() const {
        struct State {
            std::vector<Group> stack;
            uint32_t assigned = 0;
        };
        const auto& code = fn.code;
        std::map<uint32_t, State> states;
        std::vector<uint32_t> pending;
        State state;
        const auto schedule = [&](uint32_t pc) {
            require(pc < code.size(), "type query falls off end");
            auto [it, fresh] = states.emplace(pc, state);
            auto& previous = it->second;
            require(previous.stack == state.stack, "type query stack join mismatch");
            const auto common = previous.assigned & state.assigned;
            if (fresh || common != previous.assigned) {
                previous.assigned = common;
                pending.push_back(pc);
            }
        };
        const auto push = [&](Group kind) {
            require(kind != Group::Void && state.stack.size() < fn.method->max_stack, "type query stack limit");
            state.stack.push_back(kind);
        };
        const auto pop = [&](Group expected = Group::Void) {
            require(!state.stack.empty(), "empty type query stack");
            const auto item = state.stack.back();
            state.stack.pop_back();
            require(expected == Group::Void || item == expected, "invalid type query stack type");
            return item;
        };
        if (fn.method->init_locals) state.assigned = (1u << locals.size()) - 1;
        schedule(0);
        while (!pending.empty()) {
            const auto pc = pending.back();
            pending.pop_back();
            state = states.at(pc);
            for (const auto& clause : fn.handlers) {
                if (pc < clause.begin || pc >= clause.end) continue;
                // The catch may observe only locals assigned at every throwing
                // point. CoreLib does not require initlocals on this body.
                const auto saved = state.stack;
                state.stack.clear();
                push(Group::Object);
                schedule(clause.handler);
                state.stack = saved;
            }
            const auto& ins = code.at(pc);
            const auto id = ins.operand;
            const auto& op = steps.at(pc);
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: push(arguments.at(id)); break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0x12:
                if (state.assigned & (1u << id)) {
                    push(ins.op == 0x12 ? Group::Address : locals.at(id));
                } else {
                    // ldloca may supply an uninitialized value as a constructor receiver.
                    require(ins.op == 0x12 && (locals.at(id) == Group::Value ||
                            (fn.method->type == metadata_import && fn.method->name == "GetNamespace" && id == 0) ||
                            (fn.method->type == type_handle && fn.method->name == "Instantiate" &&
                             id == 0 && locals.at(id) == Group::Number)),
                            "unassigned query local");
                    push(static_cast<Group>(static_cast<uint32_t>(Group::Pending) + id));
                }
                break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                pop(locals.at(id));
                state.assigned |= 1u << id;
                break;
            case 0x0f: push(Group::Address); break;
            case 0x10: pop(arguments.at(id)); break;
            case 0x14: case 0x72: push(Group::Object); break;
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c:
            case 0x1d: case 0x1e: case 0x1f: case 0x20: push(Group::Number); break;
            case 0x25: { const auto item = pop(); push(item); push(item); break; }
            case 0x26: pop(); break;
            case 0x28: case 0x6f: case 0x73: {
                require(op.call, "unsupported scalar scan call");
                const auto& child = *op.call;
                const auto ctor = ins.op == 0x73;
                for (size_t n = child.arguments.size(); n > (ctor ? 1u : 0u); --n) {
                    if (n == 2 && child.fn.method->type == type_handle &&
                        child.fn.method->name == "CopyRuntimeTypeHandles") {
                        require(fn.method->type == type_handle && fn.method->name == "Instantiate" &&
                                pop() == Group::Pending, "invalid type handle count slot");
                        state.assigned |= 1;
                    } else if (n == 3 && child.declaration->action == Action::ReadNamespace) {
                        require(fn.method->type == metadata_import && fn.method->name == "GetNamespace" &&
                                pop() == Group::Pending, "invalid metadata output slot");
                        state.assigned |= 1;
                    } else if (n == 1 && ins.op == 0x28 && child.fn.method->name == ".ctor" &&
                        value_owner(child.fn.method->type) && !state.stack.empty() &&
                        state.stack.back() >= Group::Pending) {
                        const auto slot = static_cast<uint32_t>(pop()) - static_cast<uint32_t>(Group::Pending);
                        const auto owner = local_types.at(slot);
                        require(owner >= MethodTable && owner - MethodTable < std::size(names) &&
                                child.fn.method->type == names[owner - MethodTable], "incorrect local initializer");
                        state.assigned |= 1u << slot;
                    } else {
                        pop(child.arguments[n - 1]);
                    }
                }
                if (ctor) push(value_owner(child.declaration->owner) ? Group::Value : Group::Object);
                else if (child.declaration->action == Action::Acceleration) push(Group::Disabled);
                else if (child.result != Group::Void) push(child.result);
                break;
            }
            case 0x2a:
                if (result != Group::Void) pop(result);
                require(state.stack.empty(), "invalid query return");
                continue;
            case 0xdd: case 0xde:
                require(construct() && state.stack.empty() &&
                        std::any_of(fn.handlers.begin(), fn.handlers.end(), [&](const Handler& clause) {
                            return pc >= clause.begin && pc < clause.end && ins.target >= clause.handler_end;
                        }), "invalid generic construction leave");
                schedule(ins.target);
                continue;
            case 0xfe1a:
                require(construct() && state.stack.empty() &&
                        std::any_of(fn.handlers.begin(), fn.handlers.end(), [&](const Handler& clause) {
                            return pc >= clause.handler && pc < clause.handler_end;
                        }), "invalid generic construction rethrow");
                continue;
            case 0x2b: case 0x38: schedule(ins.target); continue;
            case 0x2c: case 0x2d: case 0x39: case 0x3a: {
                const auto test = pop();
                // The interpreter has no SIMD registers. Only eliminate the
                // vector branch immediately guarded by the exact intrinsic.
                if (test == Group::Disabled) {
                    require(byte_scan() && (ins.op == 0x2c || ins.op == 0x39) && pc && steps[pc - 1].call &&
                            steps[pc - 1].call->declaration->action == Action::Acceleration,
                            "invalid vector feature branch");
                    schedule(ins.target);
                    continue;
                }
                require(test == Group::Object || test == Group::Number, "invalid query condition");
                schedule(ins.target);
                break;
            }
            case 0x2e: case 0x33: case 0xfe01: case 0xfe03: {
                const auto right = pop();
                require(right == Group::Object || right == Group::Number, "invalid query comparison");
                pop(right);
                if (ins.op == 0x2e || ins.op == 0x33) schedule(ins.target);
                else push(Group::Number);
                break;
            }
            case 0x2f: case 0x32: case 0x34: case 0x35: case 0x37:
                pop(Group::Number); pop(Group::Number); schedule(ins.target);
                break;
            case 0xe0: {
                const auto item = pop();
                require(item == Group::Number || (item == Group::Address && fn.method->type == type_handle &&
                        fn.method->name == "Instantiate"), "invalid generic handle conversion");
                push(Group::Number);
                break;
            }
            case 0xfe15: {
                const auto slot = pop();
                require(fn.method->type == method_handle && fn.method->name == "get_EmptyHandle" &&
                        (slot == Group::Pending || slot == Group::Address), "invalid empty method handle");
                state.assigned |= 1;
                break;
            }
            case 0x51:
                require(fn.method->type == runtime_cache && fn.method->name == "ConstructName",
                        "invalid name cache write");
                pop(Group::Object); pop(Group::Address);
                break;
            case 0x54:
                require(fn.method->type == type_handle && fn.method->name == "CopyRuntimeTypeHandles",
                        "invalid generic array length output");
                pop(Group::Number); pop(Group::Address);
                break;
            case 0x47: case 0x69: case 0x6a: case 0x6e: case 0xd2: case 0xd3:
                pop(Group::Number); push(Group::Number);
                break;
            case 0x58: case 0x59: case 0x5f:
                pop(Group::Number); pop(Group::Number); push(Group::Number);
                break;
            case 0x50: {
                const auto ptr = pop();
                require(ptr == Group::Address || ptr == Group::Number, "invalid managed indirection");
                push(Group::Object);
                break;
            }
            case 0x74: case 0x75: case 0xa5: pop(Group::Object); push(Group::Object); break;
            case 0x7a:
                // throw consumes the exception and discards the rest of this
                // evaluation stack, including values retained across a test.
                pop(Group::Object);
                require(std::none_of(state.stack.begin(), state.stack.end(),
                                     [](Group item) { return item >= Group::Pending; }),
                        "uninitialized query throw stack");
                continue;
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: {
                require(op.field, "unbound generic field");
                const auto& field = *op.field;
                size_t pos = 1;
                const auto kind = field.member == Member::SpanData ? Group::Number : group(field.signature, pos);
                require(((field.flags & 0x10) != 0) == (ins.op == 0x7e), "invalid query field access");
                if (ins.op == 0x7d) pop(kind);
                if (ins.op != 0x7e) pop(receiver(field.owner));
                if (ins.op != 0x7d) push(ins.op == 0x7c ? Group::Address : kind);
                break;
            }
            case 0x8c: pop(op.literal ? Group::Number : Group::Object); push(Group::Object); break;
            case 0x8f: pop(Group::Number); pop(Group::Object); push(Group::Address); break;
            case 0x9b:
                require(fn.method->type == type_handle && fn.method->name == "CopyRuntimeTypeHandles",
                        "invalid generic handle store");
                pop(Group::Number); pop(Group::Number); pop(Group::Object);
                break;
            case 0x8d: pop(Group::Number); push(Group::Object); break;
            case 0x8e: pop(Group::Object); push(Group::Number); break;
            case 0xa2: pop(Group::Object); pop(Group::Number); pop(Group::Object); break;
            case 0x9a: case 0xa3: pop(Group::Number); pop(Group::Object); push(Group::Object); break;
            case 0xd0: push(Group::Value); break;
            default: throw metadata::ParseError{5, 0, "unsupported generic query opcode"};
            }
            schedule(pc + 1);
        }
        require(byte_scan() || states.size() == code.size(), "unreachable type query instruction");
    }
};

struct Binding : CoreIndex {
    std::map<const Declaration*, Body>& bodies;
    size_t total = 0;

    const Declaration& contract(const Method& method) const {
        const auto& t = core.tables;
        const auto sig = t.blob(t.get(6, method.token & mask, 4));
        for (const auto& d : declarations()) {
            if (method.type != d.owner || method.name != d.name || !matches(sig, d.signature)) continue;
            require(method.flags == d.flags && method.impl_flags == d.impl, "invalid type query attributes");
            if (d.import) check_import(method, d.import);
            if (d.action == Action::AsCache || d.action == Action::AsLong || d.action == Action::Interlocked ||
                d.action == Action::Address || d.action == Action::Acceleration || d.action == Action::ContainsByte ||
                d.action == Action::BoxTable)
                require(intrinsics.count(method.token) != 0, "missing type query intrinsic");
            if (d.action == Action::BoxTable) require(linked_static_body(method), "invalid table intrinsic");
            if (d.impl == 0x1000) require(!method.rva && !method.il_size, "invalid type query internal call");
            return d;
        }
        throw metadata::ParseError{5, method.signature_offset, "unsupported generic query signature"};
    }

    // Resolve MemberRefs on constructed ReadOnlySpan<byte>. MemberRefs in
    // the constructor itself use the open self type, specialized by the caller.
    void span_reference(uint32_t token, bool open) const {
        const auto& t = core.tables;
        const auto row = token & mask;
        require(token >> 24 == 10 && row && row <= t.count(10), "invalid span MemberRef");
        const auto parent = t.get(10, row, 0);
        const auto owner = open ? Pattern{0x15,0x11,ByteSpan,1,0x13,0} : Pattern{0x15,0x11,ByteSpan,1,5};
        require((parent & 7) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27) &&
                matches(t.blob(t.get(27, parent >> 3, 0)), owner), "invalid namespace span owner");
    }

    uint32_t method_named(std::string_view owner, std::string_view name, const Pattern& signature) const {
        const auto& t = core.tables;
        uint32_t result = 0;
        for (const auto& m : core.image.methods) {
            if (m.type != owner || m.name != name || !matches(t.blob(t.get(6, m.token & mask, 4)), signature))
                continue;
            require(!result, "ambiguous namespace helper");
            result = m.token;
        }
        require(result, "missing namespace helper");
        return result;
    }

    uint32_t query_target(const Method& caller, const Instruction& ins) const {
        const auto& t = core.tables;
        if (ins.constraint) {
            const auto& base = definition(ins.operand);
            require(caller.type == runtime_cache && caller.name == "GetNamespace" && ins.op == 0x6f &&
                    ins.constraint == type(md_utf8) && base.type == "System.Object" && base.name == "ToString" &&
                    base.flags == 0x1c6 && !base.impl_flags &&
                    matches(t.blob(t.get(6, ins.operand & mask, 4)), {0x20,0,14}), "invalid MdUtf8String slot");
            return method_named(md_utf8, "ToString", {0x20,0,14});
        }
        // GetType produces a sealed RuntimeType. Follow the Object slot
        // through Type's reuse-slot override before resolving RuntimeType.
        if (caller.type == "System.ValueType" && caller.name == "ToString" && ins.op == 0x6f) {
            const auto& slot = definition(ins.operand);
            require(slot.type == "System.Object" && slot.name == "ToString", "invalid value display slot");
            return method_named(type_class, slot.name, contract(slot).signature);
        }
        // Other MemberRefs must pass the separate member-cache checks in bind().
        if (ins.operand >> 24 != 10 || caller.type != md_utf8) return ins.operand;
        const auto row = ins.operand & mask;
        span_reference(ins.operand, false);
        const Pattern ctor{0x20,2,1,0xf,1,8};
        require(caller.name == "ToString" && ins.op == 0x73 &&
                t.string(t.get(10, row, 1)) == ".ctor" && matches(t.blob(t.get(10, row, 2)), ctor),
                "invalid namespace span constructor");
        return method_named(byte_span, ".ctor", ctor);
    }

    // The sole admitted MemberInfoCache<T> instance has T = RuntimeMethodInfo.
    // Validate the TypeSpec at each use, including the two distinct contexts
    // (GetMemberCache's MVAR and AddMethod's VAR), before looking up a member.
    uint32_t cache_member(uint32_t token, const Declaration& caller, bool is_field) const {
        const auto& t = core.tables;
        const auto row = token & mask;
        require(token >> 24 == 10 && row && row <= t.count(10), "invalid cache member reference");
        const auto parent = t.get(10, row, 0);
        require((parent & 7u) == 4u && (parent >> 3) && (parent >> 3) <= t.count(27),
                "cache member requires TypeSpec");
        const auto owner = std::string_view(caller.owner);
        const auto name = std::string_view(caller.name);
        const auto spec = t.blob(t.get(27, parent >> 3, 0));
        const bool direct = owner == runtime_cache && name == "GetMethod";
        const bool generic = owner == runtime_cache && name == "GetMemberCache";
        const bool local = owner == method_cache && name == "AddMethod";
        const auto member = t.string(t.get(10, row, 1));
        require((direct && !is_field && member == "AddMethod" &&
                 matches(spec, {0x15,0x12,MethodCache,1,0x12,RuntimeMethodInfoType})) ||
                (generic && !is_field && member == ".ctor" && matches(spec, {0x15,0x12,MethodCache,1,0x1e,0})) ||
                (local && matches(spec, {0x15,0x12,MethodCache,1,0x13,0})), "invalid cache member owner");
        const auto source = t.blob(t.get(10, row, 2));
        const auto table = is_field ? 4u : 6u;
        const auto first = type(method_cache) & mask;
        const auto column = is_field ? 4u : 5u;
        const auto end = first < t.count(2) ? t.get(2, first + 1, column) : t.count(table) + 1;
        uint32_t result = 0;
        for (auto i = t.get(2, first, column); i < end; ++i) {
            if (t.string(t.get(table, i, is_field ? 1 : 3)) != member) continue;
            const auto sig = t.blob(t.get(table, i, is_field ? 2 : 4));
            const auto* bytes = core.image.bytes.data();
            if (source.size != sig.size ||
                !std::equal(bytes + source.offset, bytes + source.offset + source.size, bytes + sig.offset)) continue;
            require(!result, "ambiguous cache member");
            result = (table << 24) | i;
        }
        require(result, "missing cache member");
        return result;
    }

    const FieldSpec& field(const Instruction& ins, const Declaration& caller) const {
        const auto& t = core.tables;
        if (ins.operand >> 24 == 10 && std::string_view(caller.owner) == byte_span) {
            const auto rid = ins.operand & mask;
            span_reference(ins.operand, true);
            require(std::string_view(caller.name) == ".ctor" && ins.op == 0x7d,
                    "invalid namespace span field access");
            const auto owner = type(byte_span) & mask;
            const auto first = t.get(2, owner, 4);
            for (const auto& f : fields()) {
                if (std::string_view(f.owner) != byte_span || t.string(t.get(10, rid, 1)) != f.name) continue;
                const auto row = first + (f.member == Member::SpanData ? 0u : 1u);
                require(matches(t.blob(t.get(10, rid, 2)), f.signature) &&
                        t.get(4, row, 0) == f.flags && t.string(t.get(4, row, 1)) == f.name &&
                        matches(t.blob(t.get(4, row, 2)), f.signature), "invalid namespace span field");
                return f;
            }
            throw metadata::ParseError{5, 0, "unknown namespace span field"};
        }
        const auto token = ins.operand >> 24 == 10 ? cache_member(ins.operand, caller, true) : ins.operand;
        const auto rid = token & mask;
        require(token >> 24 == 4 && rid && rid <= t.count(4), "invalid type query field");
        const auto owner = core.owners.at(token);
        for (const auto& f : fields()) {
            if (std::string_view(f.owner) == byte_span || owner != type(f.owner) ||
                t.string(t.get(4, rid, 1)) != f.name) continue;
            require(t.get(4, rid, 0) == f.flags && matches(t.blob(t.get(4, rid, 2)), f.signature),
                    "invalid generic query field signature");
            require(ins.op != 0x7c || f.member == Member::CacheAddress || f.member == Member::Exposed ||
                    f.member == Member::MethodCacheSlot || f.member == Member::Display || f.member == Member::RawByte,
                    "unbound type query field address");
            if (f.member == Member::Flags || f.member == Member::Auxiliary || f.member == Member::Parent) {
                const uint32_t offset = f.member == Member::Flags ? 0u : f.member == Member::Parent ? 16u : 32u;
                bool checked = false;
                for (uint32_t i = 1; i <= t.count(16); ++i) {
                    if (t.get(16, i, 1) != rid) continue;
                    require(!checked && t.get(16, i, 0) == offset, "invalid MethodTable field offset");
                    checked = true;
                }
                require(checked && (t.get(2, owner & mask, 0) & 0x18) == 0x10, "missing MethodTable layout");
            }
            return f;
        }
        throw metadata::ParseError{5, 0, "unsupported generic query field"};
    }

    void check_nullable_definition(uint32_t token) const {
        const auto found = types.find("System.Nullable`1");
        require(found != types.end() && found->second && found->second == token &&
                core.classes.at(token).generic && core.classes.at(token).sealed, "invalid generic definition handle");
        const auto& t = core.tables;
        const auto parent = (type("System.ValueType") & mask) << 2;
        require(t.get(2, token & mask, 3) == parent, "invalid Nullable base");
        uint32_t parameter = 0;
        for (uint32_t row = 1; row <= t.count(42); ++row) {
            if (t.get(42, row, 2) != ((token & mask) << 1)) continue;
            require(!parameter && !t.get(42, row, 0) && t.get(42, row, 1) == 0x18,
                    "invalid Nullable generic parameter");
            parameter = row;
        }
        require(parameter, "missing Nullable generic parameter");
        bool constrained = false;
        for (uint32_t row = 1; row <= t.count(44); ++row) {
            if (t.get(44, row, 0) != parameter) continue;
            require(!constrained && t.get(44, row, 1) == parent, "invalid Nullable generic constraint");
            constrained = true;
        }
        require(constrained, "missing Nullable generic constraint");
    }

    const Method& method_dispatch(const Method& base, const Declaration& slot) const {
        const auto& t = core.tables;
        const auto concrete = type(runtime_method);
        const auto rid = concrete & mask;
        const auto intermediate = type(method_info) & mask;
        require(core.classes.at(concrete).sealed && t.get(2, rid, 3) == (intermediate << 2) &&
                t.get(2, intermediate, 3) == ((type(method_base) & mask) << 2) &&
                t.get(2, type(method_base) & mask, 3) == ((type(member_info) & mask) << 2),
                "invalid method query receiver");
        const Method* target = nullptr;
        bool inherited = base.name == "get_MethodHandle" || base.type == member_info ||
                         base.name == "get_IsGenericMethod" || base.name == "get_IsGenericMethodDefinition";
        for (const auto& candidate : core.image.methods) {
            if (candidate.name != base.name || (candidate.type != runtime_method && candidate.type != method_info) ||
                !matches(t.blob(t.get(6, candidate.token & mask, 4)), slot.signature)) continue;
            if (candidate.type == method_info) {
                require(!inherited && contract(candidate).action == Action::Virtual, "invalid method query slot");
                inherited = true;
            } else {
                require(!target && (candidate.flags & 0x140) == 0x40, "invalid method query override");
                target = &candidate;
            }
        }
        require(inherited && target, "missing method query override");
        return definition(target->token);
    }

    const Method& dispatch(const Method& base, const Declaration& slot) const {
        require(slot.action == Action::Virtual, "expected reflection virtual slot");
        if (base.type == method_base || (base.type == method_info &&
            (base.name == "GetGenericArguments" || base.name == "MakeGenericMethod" ||
             base.name == "GetGenericMethodDefinition")))
            return method_dispatch(base, slot);
        const auto& t = core.tables;
        if (base.type == method_interface) {
            const auto owner = type(runtime_method) & mask;
            bool implemented = false;
            for (uint32_t i = 1; i <= t.count(9); ++i) {
                if (t.get(9, i, 0) != owner || t.get(9, i, 1) != ((type(method_interface) & mask) << 2)) continue;
                require(!implemented, "duplicate method handle interface");
                implemented = true;
            }
            uint32_t body = 0;
            for (uint32_t i = 1; i <= t.count(25); ++i) {
                if (t.get(25, i, 0) != owner || t.get(25, i, 2) != ((base.token & mask) << 1)) continue;
                const auto value = t.get(25, i, 1);
                require(!body && !(value & 1u), "invalid method handle implementation");
                body = 0x06000000u | (value >> 1);
            }
            require(implemented && body && (t.get(2, type(method_interface) & mask, 0) & 0x20),
                    "missing method handle implementation");
            const auto& target = definition(body);
            require(target.type == runtime_method && target.name == "System.IRuntimeMethodInfo.get_Value" &&
                    contract(target).signature == slot.signature &&
                    matches(t.blob(t.get(6, body & mask, 4)), slot.signature), "wrong method handle implementation");
            return target;
        }
        require(base.type == type_class || base.type == member_info || base.type == method_info,
                "unknown reflection virtual slot");
        const auto owner = base.type == method_info ? runtime_method : runtime_type;
        const Method* result = nullptr;
        bool type_slot = base.type != member_info || base.name == "get_MetadataToken";
        if (base.type == member_info)
            require(t.get(2, type(type_class) & mask, 3) == ((type(member_info) & mask) << 2),
                    "invalid MemberInfo receiver ancestry");
        for (const auto& candidate : core.image.methods) {
            if (base.type == member_info && candidate.type == type_class && candidate.name == base.name &&
                matches(t.blob(t.get(6, candidate.token & mask, 4)), slot.signature)) {
                require(!type_slot && contract(candidate).action == Action::Virtual, "invalid Type member slot");
                type_slot = true;
            }
            if (candidate.name != base.name ||
                (candidate.type != owner && !(base.type != method_info && candidate.type == "System.Reflection.TypeInfo")) ||
                !matches(t.blob(t.get(6, candidate.token & mask, 4)), slot.signature)) continue;
            require(!result && candidate.type == owner && (candidate.flags & 0x140) == 0x40,
                    "invalid reflection override");
            result = &candidate;
        }
        require(type_slot && result, "missing RuntimeType generic query override");
        return definition(result->token);
    }

    void check_arguments(const Declaration& callee, const Declaration* caller, metadata::FileRange blob) const {
        // The delegate factory's root MethodSpec has already been closed by
        // delegate_argument. Nested generic calls still require their own blob.
        const bool factory_root = !caller && callee.signature[0] == 0x30 &&
            std::string_view(callee.owner) == method_info && std::string_view(callee.name) == "CreateDelegate";
        if (!(callee.signature[0] & 0x10) || factory_root) {
            require(!blob.size, "unexpected generic query MethodSpec");
            return;
        }
        require(caller && blob.size, "missing query method arguments");
        const std::string_view owner = caller->owner;
        const std::string_view name = caller->name;
        bool accepted = false;
        if (callee.action == Action::ContainsByte)
            accepted = owner == byte_span && name == ".ctor" && matches(blob, {0x0a,1,0x13,0});
        else if (std::string_view(callee.owner) == runtime_cache && std::string_view(callee.name) == "GetMemberCache")
            accepted = owner == runtime_cache && name == "GetMethod" && matches(blob, {0x0a,1,0x12,RuntimeMethodInfoType});
        else if (std::string_view(callee.owner) == "System.Threading.Interlocked")
            accepted = owner == runtime_cache && name == "GetMemberCache" &&
                       matches(blob, {0x0a,1,0x15,0x12,MethodCache,1,0x1e,0});
        else if (callee.action == Action::AsCache)
            accepted = (owner == runtime_type && matches(blob, {0x0a,1,0x12,CacheClass})) ||
                       (owner == runtime && name == "GetRawData" && matches(blob, {0x0a,1,0x12,RawData})) ||
                       (owner == delegate_type && name == "InternalAlloc" && matches(blob, {0x0a,1,0x12,MulticastType}));
        else if (std::string_view(callee.owner) == native_type && std::string_view(callee.name) == "TypeHandleOf")
            accepted = owner == runtime_type && name == "IsDelegate" && matches(blob, {0x0a,1,0x12,MulticastType});
        else if (callee.action == Action::AsLong)
            accepted = owner == "System.Threading.Interlocked" && matches(blob, {0x0a,2,0x18,0x0a});
        else if (callee.action == Action::Address) {
            if (owner == string_handle) accepted = matches(blob, {0x0a,1,14});
            if (owner == handle) accepted = matches(blob, {0x0a,1,0x1e,0});
            if (owner == auxiliary && name == "get_ExposedClassObject") accepted = matches(blob, {0x0a,1,0x18});
            if (owner == qmodule) accepted = matches(blob, {0x0a,1,0x12,RuntimeModule});
            if (owner == qtype && caller->signature.back() == HandleType)
                accepted = matches(blob, {0x0a,1,0x11,HandleType});
            if (owner == qtype && caller->signature.back() == RuntimeClass)
                accepted = matches(blob, {0x0a,1,0x12,RuntimeClass});
        } else if (std::string_view(callee.owner) == handle) {
            if (owner == type_handle && name == "InternalAlloc") accepted = matches(blob, {0x0a,1,0x1c});
            if (owner == delegate_type && name == "BindToMethodInfo")
                accepted = matches(blob, {0x0a,1,0x1c}) || matches(blob, {0x0a,1,0x12,DelegateType});
            if (owner == type_handle && name == "GetDeclaringMethodForGenericParameter")
                accepted = matches(blob, {0x0a,1,0x12,MethodInterface});
            if (owner == public_method_handle && name == "StripMethodInstantiation")
                accepted = matches(blob, {0x0a,1,0x12,MethodInterface});
            if (owner == public_method_handle && (name == "GetMethodInstantiationPublic" ||
                name == "GetMethodInstantiationInternal" || name == "<GetStubIfNeeded>g__GetStubIfNeededWorker|47_0"))
                accepted = matches(blob, {0x0a,1,0x1d,0x12,RuntimeClass});
            if (owner == type_handle && name == "GetInstantiationInternal")
                accepted = matches(blob, {0x0a,1,0x1d,0x12,RuntimeClass});
            if (owner == type_handle && name == "Instantiate") accepted = matches(blob, {0x0a,1,0x12,RuntimeClass});
            if (owner == type_handle && (name == "GetInstantiationPublic" || name == "GetConstraints"))
                accepted = matches(blob, {0x0a,1,0x1d,0x12,TypeClass});
            if (owner == runtime_cache || owner == "System.ModuleHandle" ||
                (owner == type_handle && name == "GetRuntimeTypeFromHandleSlow"))
                accepted = matches(blob, {0x0a,1,0x12,RuntimeClass});
            if (owner == type_handle && name == "<GetModule>g__GetModuleWorker|48_0")
                accepted = matches(blob, {0x0a,1,0x12,RuntimeClass}) || matches(blob, {0x0a,1,0x12,RuntimeModule});
        }
        require(accepted, "invalid type query MethodSpec");
    }

    const Body& bind(uint32_t token, uint32_t opcode, const Declaration* caller, uint32_t depth) {
        require(depth <= max_frames, "type query graph depth");
        const auto& t = core.tables;
        metadata::FileRange spec{};
        if (token >> 24 == 43) {
            const auto coded = t.get(43, token & mask, 0);
            require(!(coded & 1), "external generic query MethodSpec");
            spec = t.blob(t.get(43, token & mask, 1));
            require(spec.size != 0, "empty type query MethodSpec");
            token = 0x06000000u | (coded >> 1);
        }
        if (token >> 24 == 10 && caller) token = cache_member(token, *caller, false);
        const auto& base = definition(token);
        const auto& declared = contract(base);
        check_arguments(declared, caller, spec);
        require(opcode != 0x6f || !(base.flags & 0x10), "invalid query callvirt");
        require(opcode != 0x73 || base.name == ".ctor", "invalid query newobj");
        if (declared.action == Action::Virtual) require(opcode == 0x6f, "bypassed virtual type query");
        const bool on_method = caller && std::string_view(caller->name) == "ValidateGenericArguments" &&
                               base.type == member_info && base.name == "get_DeclaringType";
        const auto& method = on_method ? method_dispatch(base, declared) :
                             declared.action == Action::Virtual ? dispatch(base, declared) : base;
        const auto& d = contract(method);
        auto [it, fresh] = bodies.try_emplace(&d);
        auto& body = it->second;
        if (!fresh) {
            require(body.ready && body.fn.method == &method, "recursive or ambiguous type query");
            return body;
        }
        body.declaration = &d;
        auto& fn = body.fn;
        fn.method = &method;
        fn.origin = &core.image;
        fn.owner = core.owners.at(method.token);
        body.describe();
        if (d.action == Action::EqualBytes) {
            require(caller && std::string_view(caller->owner) == "System.ValueType" &&
                    std::string_view(caller->name) == "Equals" && opcode == 0x28, "invalid value byte comparison");
            body.equality = std::make_shared<LinkedSpanOrder>(core, method, LinkedSpanOrder::ByteEquality{});
            total += body.equality->bytes() + body.equality->frame_bytes();
        }
        if (d.action == Action::Managed) {
            const bool lookup = (method.type == runtime_type && method.name == "GetMethodBase") ||
                                (method.type == method_cache && method.name == "AddMethod");
            const auto header = core.pe.method_body(method.rva, t.offset(6, method.token & mask, 0),
                                                    {t.count(1), t.count(2), t.count(27)});
            require(header.has_sections == body.construct() && header.has_sections == method.has_sections &&
                    header.il.offset == method.il_offset &&
                    header.il.size == method.il_size && method.il_size &&
                    method.il_size <= (body.byte_scan() ? 2048u : (lookup || body.construct() ? 512u : 256u)) &&
                    header.max_stack == method.max_stack && method.max_stack <= (lookup ? query_stack : stack_limit) &&
                    header.local_signature == method.local_signature && header.init_locals == method.init_locals &&
                    body.locals.size() == method.local_count, "invalid type query frame");
            if (method.local_signature) {
                require(method.local_signature >> 24 == 17 &&
                        matches(t.blob(t.get(17, method.local_signature & mask, 0)), d.locals),
                        "invalid type query local signature");
            } else require(d.locals.empty(), "missing type query locals");
            total += method.il_size;
            decode(core, fn);
            if (body.construct()) {
                // These catches refer directly to CoreLib TypeDefs. Decode the
                // checked PE body and match their identity in that same module.
                const auto start = (header.il.offset + header.il.size + 3) & ~size_t{3};
                const auto end = header.body.offset + header.body.size;
                semantics::Regions regions;
                require(start < end && end <= core.image.bytes.size() &&
                        regions.decode(core.image.bytes.data() + start, end - start,
                                       static_cast<uint32_t>(header.il.size)) == semantics::RegionStatus::Ok,
                        "invalid generic construction exception table");
                const auto boundary = [&](uint32_t offset) {
                    const auto point = std::lower_bound(fn.code.begin(), fn.code.end(), offset,
                        [](const Instruction& instruction, uint32_t il) { return instruction.il < il; });
                    require(point != fn.code.end() && point->il == offset, "invalid generic catch boundary");
                    return static_cast<uint32_t>(point - fn.code.begin());
                };
                for (const auto& region : regions.clauses())
                    fn.handlers.push_back({boundary(region.guarded.begin), boundary(region.guarded.end),
                        boundary(region.handler.begin), boundary(region.handler.end), region.catch_token});
                require(fn.handlers.size() == (body.make_method() ? 1u : 2u), "invalid generic construction handlers");
                for (const auto& clause : fn.handlers) {
                    require(clause.catch_type == type(body.make_method() ? "System.Security.VerificationException" :
                                                       "System.TypeLoadException") &&
                            clause.filter == UINT32_MAX && !clause.fault &&
                            clause.end == clause.handler && clause.handler < clause.handler_end &&
                            clause.handler_end <= fn.code.size() &&
                            fn.code[clause.handler_end - 1].op == 0xfe1a,
                            "invalid generic construction catch");
                }
            }
            for (const auto& ins : fn.code) {
                require(!ins.is_volatile && !ins.alignment && !ins.tail &&
                        (!ins.constraint || ins.op == 0x6f) && !ins.read_only,
                        "invalid type query prefix");
                Step step;
                switch (ins.op) {
                case 0x28: case 0x6f: case 0x73:
                    if (body.byte_scan()) {
                        // Leave SIMD-only calls unbound. Verification rejects
                        // any reachable path into an unbound instruction.
                        if (ins.operand >> 24 != 6) break;
                        const auto& target = definition(ins.operand);
                        if (target.name != "get_IsHardwareAccelerated" &&
                            target.name != "ThrowMustBeNullTerminatedString") break;
                    }
                    step.call = &bind(query_target(method, ins), ins.op, &d, depth + 1);
                    break;
                case 0x72:
                    step.text = metadata::UserStringHeap(core.pe).read(ins.operand, method.il_offset + ins.il + 1, 1024);
                    break;
                case 0x8c: case 0xa3:
                    if (ins.op == 0x8c && method.type == runtime_type &&
                        method.name == "SanityCheckGenericArguments" && ins.operand == type("System.Int32")) {
                        step.literal = 1;
                        break;
                    }
                    require(method.type == method_cache && ins.operand >> 24 == 27 &&
                            matches(t.blob(t.get(27, ins.operand & mask, 0)), {0x13,0}),
                            "invalid method cache element");
                    break;
                case 0x8f:
                    require(method.type == type_handle && method.name == "Instantiate" &&
                            ins.operand == type("System.IntPtr"), "invalid pinned array address");
                    break;
                case 0xfe15:
                    require(method.type == method_handle && method.name == "get_EmptyHandle" &&
                            ins.operand == type(method_handle), "invalid handle initialization");
                    break;
                case 0x8d:
                    if (body.validate_arguments() && ins.operand == type("System.Object")) {
                        step.literal = 3;
                        break;
                    }
                    if (body.make_method() && ins.operand == type(type_class)) break;
                    if (body.construct() && ins.operand == type(runtime_type)) {
                        step.literal = 1;
                        break;
                    }
                    if (method.type == type_handle && method.name == "CopyRuntimeTypeHandles" &&
                        ins.operand == type("System.IntPtr")) {
                        step.literal = 2;
                        break;
                    }
                    require(method.type == method_cache && (ins.operand == type(runtime_method) ||
                            ins.operand == type(names[RuntimeCtor - MethodTable])), "invalid cache allocation");
                    break;
                case 0x74: case 0x75:
                    if (ins.op == 0x75 && method.type == runtime_method &&
                        (body.make_method() || method.name == "GetGenericMethodDefinition") &&
                        ins.operand == type(method_info)) {
                        step.cast = Step::Cast::Method;
                        break;
                    }
                    if (body.validate_arguments()) {
                        if (ins.op == 0x75 && ins.operand == type(type_class)) step.cast = Step::Cast::Runtime;
                        else if (ins.op == 0x74 && ins.operand == type(runtime_type)) step.cast = Step::Cast::Runtime;
                        else {
                            require(ins.op == 0x74 && ins.operand == type(runtime_method), "invalid method cast");
                            step.cast = Step::Cast::Method;
                        }
                        break;
                    }
                    if (body.construct() && ins.op == 0x74) {
                        require(ins.operand >> 24 == 27 && matches(t.blob(t.get(27, ins.operand & mask, 0)),
                                {0x1d,0x12,TypeClass}), "invalid generic input array cast");
                        step.cast = Step::Cast::Other;
                        break;
                    }
                    if (!lookup) {
                        const bool runtime_cast = ins.op == 0x75 ||
                            (method.type == runtime_cache &&
                             (method.name == "GetEnclosingType" || method.name == "GetNamespace"));
                        require(ins.operand == type(runtime_cast ? runtime_type : runtime_cache), "invalid query cast");
                        step.cast = runtime_cast ? Step::Cast::Runtime : Step::Cast::Cache;
                    } else if (ins.op == 0x74 && ins.operand == type(runtime_type)) step.cast = Step::Cast::Runtime;
                    else if (ins.op == 0x75 && method.type == method_cache && ins.operand == type(runtime_method))
                        step.cast = Step::Cast::Method;
                    else if (ins.op == 0x75 && method.type == method_cache &&
                             ins.operand == type(names[RuntimeCtor - MethodTable]))
                        step.cast = Step::Cast::Ctor;
                    else {
                        const auto cast_spec = ins.operand >> 24 == 27 ? t.blob(t.get(27, ins.operand & mask, 0)) :
                            metadata::FileRange{};
                        require((method.type == method_cache && (ins.operand == type(method_base) ||
                                 matches(cast_spec, {0x1d,0x13,0}))) ||
                                (method.type == runtime_type && method.name == "GetMethodBase" &&
                                 (ins.operand == type(method_interface) ||
                                  matches(cast_spec, {0x1d,0x12,MethodBaseClass}))),
                                "invalid generic query cast");
                        step.cast = Step::Cast::Other;
                    }
                    break;
                case 0x7b: case 0x7c: case 0x7d: case 0x7e: step.field = &field(ins, d); break;
                case 0xd0: case 0xa5:
                    if (ins.op == 0xd0 && method.type == byte_span) {
                        require(ins.operand >> 24 == 27 && matches(t.blob(t.get(27, ins.operand & mask, 0)), {0x13,0}),
                                "invalid byte span type parameter");
                        step.literal = static_cast<uint32_t>(Kind::U8);
                    } else if ((method.type == method_info && d.signature[0] == 0x30) ||
                        (method.type == native_type && method.name == "TypeHandleOf" && ins.op == 0xd0)) {
                        require(ins.operand >> 24 == 27 &&
                                matches(t.blob(t.get(27, ins.operand & mask, 0)), {0x1e,0}),
                                "wrong reflection generic argument");
                        step.literal = method.type == native_type ? multicast_definition_id : 0u;
                    } else if (ins.op == 0xd0 && ((method.type == runtime_cache && method.name == "GetEnclosingType") ||
                               (method.type == runtime_type && method.name == "ThrowIfTypeNeverValidGenericArgument"))) {
                        require(ins.operand == type("System.Void"), "invalid enclosing type sentinel");
                        step.literal = static_cast<uint32_t>(Kind::VoidType);
                    } else {
                        require(ins.op == 0xd0, "unbound query conversion");
                        check_nullable_definition(ins.operand);
                        step.literal = nullable_definition_id;
                    }
                    break;
                default: break;
                }
                body.steps.push_back(std::move(step));
            }
            body.verify();
        }
        body.ready = true;
        return body;
    }

    const Body& root(uint32_t token, Entry entry) {
        index();
        check_layout(QCallType, {"_ptr", "_handle"});
        check_layout(QCallModule, {"_ptr", "_module"});
        check_layout(NativeType, {"m_asTAddr"});
        check_layout(AuxiliaryData, {"Flags", "LoaderModule", "ExposedClassObjectRaw"});
        check_layout(HandleType, {"m_type"});
        if (entry == Entry::Construct || entry == Entry::ConstructMethod) {
            check_layout(MethodHandleType, {"m_handle"});
            check_layout(StringHandle, {"_ptr"});
        }
        if (entry == Entry::Namespace) {
            check_layout(MetaImport, {"m_metadataImport2"});
            check_layout(MdUtf8, {"m_pStringHeap", "m_StringHeapByteLength"});
            check_layout(ByteSpan, {"_reference", "_length"});
        }
        const auto& t = core.tables;
        const auto receiver_type = type(runtime_type);
        const auto middle = type("System.Reflection.TypeInfo");
        require(core.classes.at(receiver_type).sealed &&
                t.get(2, receiver_type & mask, 3) == ((middle & mask) << 2) &&
                t.get(2, middle & mask, 3) == ((type(type_class) & mask) << 2), "invalid type query receiver");
        const auto& base = definition(token);
        if (entry == Entry::ValueHash) {
            const Pattern signature{0x20,0,8};
            require(span_order::inspected(core.image), "invalid value hash image");
            require(token == method_named("System.Object", "GetHashCode", signature) &&
                    contract(base).action == Action::Unsupported, "invalid value hash declaration");
            check_layout(ByteSpan, {"_reference", "_length"});
            return bind(method_named("System.ValueType", "GetHashCode", signature), 0x6f, nullptr, 1);
        }
        if (entry == Entry::TypeGetType) {
            const Pattern self_type{0x20,0,0x12,TypeClass};
            require(base.name == "GetType" && base.type == type_class &&
                    t.get(2, type(type_class) & mask, 3) == ((type(member_info) & mask) << 2) &&
                    t.get(2, type(member_info) & mask, 3) == ((type("System.Object") & mask) << 2),
                    "invalid type GetType declaration");
            const auto& body = bind(token, 0x28, nullptr, 1);
            const auto& code = body.fn.code;
            require(code.size() == 3 && code[0].op == 2 && code[1].op == 0x28 &&
                    code[1].operand == method_named("System.Object", "GetType", self_type) &&
                    code[2].op == 0x2a,
                    "invalid type GetType dispatch");
            return body;
        }
        if (entry == Entry::ValueEquals) {
            const Pattern equality{0x20,1,2,0x1c};
            require(token == method_named("System.Object", "Equals", equality) &&
                    contract(base).action == Action::Unsupported, "invalid value equality declaration");
            return bind(method_named("System.ValueType", "Equals", equality), 0x6f, nullptr, 1);
        }
        if (entry == Entry::ValueDisplay) {
            check_layout(StringHandle, {"_ptr"});
            const Pattern display{0x20,0,14};
            require(token == method_named("System.Object", "ToString", display) &&
                    t.get(2, type(type_class) & mask, 3) == ((type(member_info) & mask) << 2) &&
                    t.get(2, type(member_info) & mask, 3) == ((type("System.Object") & mask) << 2),
                    "invalid value display hierarchy");
            const auto& body = bind(method_named("System.ValueType", "ToString", display), 0x6f, nullptr, 1);
            const auto& code = body.fn.code;
            require(code.size() == 4 && code[0].op == 2 && code[1].op == 0x28 &&
                    code[1].operand == method_named("System.Object", "GetType", {0x20,0,0x12,TypeClass}) &&
                    code[2].op == 0x6f && code[2].operand == token && code[3].op == 0x2a,
                    "invalid value display dispatch");
            return body;
        }
        if (entry >= Entry::Method && entry <= Entry::BoundGenericMethod) {
            const bool generic = entry == Entry::GenericMethod || entry == Entry::BoundGenericMethod;
            const bool target = entry == Entry::BoundMethod || entry == Entry::BoundGenericMethod;
            const auto method_receiver = type(runtime_method);
            require(core.classes.at(method_receiver).sealed &&
                    t.get(2, method_receiver & mask, 3) == ((type(method_info) & mask) << 2) &&
                    t.get(2, type("System.MulticastDelegate") & mask, 3) == ((type(delegate_type) & mask) << 2),
                    "invalid reflection delegate hierarchy");
            check_layout(MethodHandleType, {"m_handle"});
            require(base.name == "CreateDelegate" && base.type == method_info &&
                    contract(base).signature[0] == (generic ? 0x30u : 0x20u) &&
                    base.parameter_count == (generic ? 0u : 1u) + (target ? 1u : 0u), "invalid delegate entry");
            if (generic) {
                uint32_t parameter = 0;
                for (uint32_t i = 1; i <= t.count(42); ++i) {
                    if (t.get(42, i, 2) != (((token & mask) << 1) | 1)) continue;
                    require(!parameter && !t.get(42, i, 0) && !t.get(42, i, 1), "invalid delegate parameter");
                    parameter = i;
                }
                bool constrained = false;
                for (uint32_t i = 1; i <= t.count(44); ++i) {
                    if (t.get(44, i, 0) != parameter) continue;
                    require(!constrained && t.get(44, i, 1) == ((type(delegate_type) & mask) << 2),
                            "invalid delegate constraint");
                    constrained = true;
                }
                require(parameter && constrained, "missing delegate constraint");
            }
            return bind(token, 0x6f, nullptr, 1);
        }
        if (entry == Entry::DeclaringMethod || entry == Entry::MethodParameter || entry == Entry::TypeParameter) {
            check_layout(MethodHandleType, {"m_handle"});
            check_layout(MethodHandleClass, {"m_value"});
            const auto cache = type(method_cache);
            require(core.classes.at(cache).sealed && core.classes.at(cache).enclosing == type(runtime_cache) &&
                    metadata::MethodSignatureReader(core.pe, t).type_arity(cache) == 1, "invalid method cache owner");
        }
        if (entry >= Entry::ConstructMethod && entry <= Entry::MethodConstructed) {
            check_layout(MethodHandleType, {"m_handle"});
            const auto expected = entry == Entry::ConstructMethod ? "MakeGenericMethod" :
                                  entry == Entry::MethodDefinition ? "GetGenericMethodDefinition" :
                                  entry == Entry::MethodGeneric ? "get_IsGenericMethod" :
                                  entry == Entry::MethodGenericDefinition ? "get_IsGenericMethodDefinition" :
                                  "get_IsConstructedGenericMethod";
            if (entry == Entry::MethodConstructed) {
                // MethodBase implements this virtual getter in terms of the
                // two RuntimeMethodInfo overrides. Check the inherited slot
                // before binding its own IL as the concrete implementation.
                for (const auto& candidate : core.image.methods) {
                    if (candidate.name != expected ||
                        (candidate.type != runtime_method && candidate.type != method_info)) continue;
                    require(!matches(t.blob(t.get(6, candidate.token & mask, 4)), {0x20,0,2}),
                            "unexpected constructed method override");
                }
            }
            require(base.name == expected && base.type == (entry == Entry::ConstructMethod ||
                    entry == Entry::MethodDefinition ? method_info : method_base), "invalid generic method slot");
            return bind(token, 0x6f, nullptr, 1);
        }
        if (entry == Entry::MethodArguments || entry == Entry::InfoArguments) {
            check_layout(MethodHandleType, {"m_handle"});
            require(base.name == "GetGenericArguments" &&
                    base.type == (entry == Entry::MethodArguments ? method_base : method_info),
                    "invalid method arguments entry");
            return bind(token, 0x6f, nullptr, 1);
        }
        const auto name = entry == Entry::DeclaringMethod ? "get_DeclaringMethod" :
                          entry == Entry::TypeParameter ? "get_IsGenericTypeParameter" :
                          entry == Entry::MethodParameter ? "get_IsGenericMethodParameter" :
                          entry == Entry::Construct ? "MakeGenericType" :
                          entry == Entry::Arguments ? "GetGenericArguments" :
                          entry == Entry::ArgumentProperty ? "get_GenericTypeArguments" :
                          entry == Entry::Constraints ? "GetGenericParameterConstraints" :
                          entry == Entry::Underlying ? "GetUnderlyingType" :
                          entry == Entry::Parameter ? "get_IsGenericParameter" :
                          entry == Entry::Position ? "get_GenericParameterPosition" :
                          entry == Entry::Contains ? "get_ContainsGenericParameters" :
                          entry == Entry::Namespace ? "get_Namespace" :
                          entry == Entry::MetadataToken ? "get_MetadataToken" :
                          entry == Entry::Declaring || entry == Entry::MemberDeclaring ? "get_DeclaringType" :
                          entry == Entry::IsGeneric ? "get_IsGenericType" :
                          entry == Entry::IsDefinition ? "get_IsGenericTypeDefinition" : "GetGenericTypeDefinition";
        const auto owner = entry == Entry::Underlying ? "System.Nullable" :
                           entry == Entry::MemberDeclaring || entry == Entry::MetadataToken ? member_info : type_class;
        require(base.name == name && base.type == owner, "invalid type query entry");
        if (entry == Entry::ArgumentProperty || entry == Entry::MethodParameter || entry == Entry::TypeParameter) {
            // This property retains Type's managed getter on the sealed receiver.
            for (const auto& m : core.image.methods) {
                if (m.name == name && (m.type == runtime_type || m.type == "System.Reflection.TypeInfo"))
                    throw metadata::ParseError{5, m.signature_offset, "unexpected generic arguments override"};
            }
        }
        return bind(token, entry == Entry::Underlying ? 0x28 : 0x6f, nullptr, 1);
    }
};

// Only VM objects and stack indices inhabit these slots. A value-type wrapper
// may carry an index into a still-live caller frame. It cannot escape the graph.
#include "vm/typed/linked_type_format_bind.inc"
#include "vm/typed/linked_method_cache_bind.inc"

enum class Tag {
    Number, Type, Text, Cache, Module, Exception, Array, Record, Address, CacheSlot, GCHandle, ExposedSlot,
    MethodInfo, Target, Delegate, Method, Import, Utf8, Encoding, MethodsAddress, Methods, MethodList,
    HandleArray, PinnedHandles, Objects, DisplaySlot, LoadFailure,
    Buffer, TextRef, ByteText, ObjectRef, DataRef, Span, NumberCache, Builder, Wide,
    CacheTable, CacheSlotAddress, CacheKey, CacheKeys, CacheValues, CacheStorage,
    MethodAddress, Lock, LockAddress, PrimeSpan, PrimeData, BoxedScalar, BoxedCount, Box, BoxBytes,
    HashAccumulator, HashSpan
};
struct Item {
    uint64_t bits = 0;
    Tag tag = Tag::Number;
    uint32_t address = 0;
    uint32_t word() const { return static_cast<uint32_t>(bits); }
};
using Inputs = std::array<Item, query_arguments>;

struct Runner {
    const Plan& plan;
    const Image& image;
    Query::Runtime& runtime;
    Query::MethodStore& catalog;
    std::vector<Query::MethodInstance>& methods;
    const interp::Options& options;
    Query::Trace* trace = nullptr;
    uint32_t nullable_owner = 0;
    const DiagnosticProgram* diagnostics = nullptr;
    const MethodCacheProgram* cache_program = nullptr;
    const Image* method_origin = nullptr;
    Query::Comparison* comparison = nullptr;
    Query::Result outcome{};
    std::vector<Item> slots{{}};
    // The first array is Type.EmptyTypes. Other arrays are owned by this query.
    std::vector<std::vector<uint32_t>> arrays{{}};
    std::vector<uint64_t> handles;
    uint32_t mutable_array = 0;
    std::vector<std::u16string> strings{{}};
    // Immutable #Strings slices never escape this query. A pointer on the
    // managed stack is a slice ID and a checked byte offset.
    std::vector<std::string_view> heap_names{{}};
    // RuntimeMethodInfo objects already reflected in this invocation, grouped
    // by declaring type. AddMethod's own IL scans this list and compares handles.
    std::map<uint32_t, std::vector<uint32_t>> method_lists;
    // A method lookup may publish the declaring type's cache before
    // AddMethod finishes. A failed frame must not warm the next lookup.
    struct Lookup {
        uint32_t owner = 0, module = 0, module_type = 0;
        Query::Runtime::Cache cache{};
        bool cached = false, known_module = false, exposed = false;

        void begin(const Query::Runtime& state, const Query::Runtime::Parameter& p) {
            require(!owner, "duplicate declaring method lookup");
            owner = p.declaring_type;
            module = p.module;
            if (auto it = state.types.find(owner); it != state.types.end()) {
                cache = it->second;
                cached = true;
            }
            if (auto it = state.module_types.find(module); it != state.module_types.end()) {
                module_type = it->second;
                known_module = true;
            }
            exposed = state.exposed_types.count(owner) != 0;
        }

        void rollback(Query::Runtime& state) const {
            if (!owner) return;
            if (cached) state.types.at(owner) = cache;
            else state.types.erase(owner);
            if (known_module) state.module_types.at(module) = module_type;
            else state.module_types.erase(module);
            if (!exposed) state.exposed_types.erase(owner);
        }
    } lookup{};
    std::string_view exception;
    uint32_t hresult = 0;
    const Query::Factory* factory = nullptr;
    const Function* imported_method = nullptr;
    bool implicit_null_fault = false;
    // Only proven loader constraint failures reach the managed handler
    // (TypeLoadException for a type, VerificationException for a method).
    // Metadata and budget failures propagate unchanged.
    struct LoadFailure {};
    struct Rejected {
        uint32_t owner = 0;
        std::vector<uint32_t> arguments;
        std::vector<uint8_t> satisfied;
        std::u16string message;
    } rejected{};
    std::vector<Item> objects;
    std::map<uint32_t, Item> displays;
    uint32_t requested = 0;
    uint32_t delegate_id = 0;
    bool allocated = false;
    bool attempted = false;
    uint32_t runtime_type_id = 0;

    Item text(std::u16string value) {
        if (strings.size() > 64) throw metadata::ParseError{7, 0, "type query string limit"};
        strings.push_back(std::move(value));
        return {strings.size() - 1, Tag::Text};
    }

    const std::u16string& string(Item value) const {
        require(value.tag == Tag::Text && value.bits && value.bits < strings.size(), "invalid query string");
        return strings[value.word()];
    }

    static Item type(uint32_t id) { return {id, Tag::Type}; }
    static uint32_t concrete(Item value, Tag expected) {
        require(value.tag == expected && value.bits && value.bits <= UINT32_MAX, "invalid type query identity");
        return value.word();
    }

    const ClosedOwner* bound_owner(uint32_t id) const {
        const auto local = (id & 0xff000000u) == closed_handle_tag;
        if (!local && (!closed_identity(id) || closed_rank(id))) return nullptr;
        const auto item = plan.types.find(id);
        // A nested compact argument need not have its own ldtoken in this plan.
        if (!local && item == plan.types.end()) return nullptr;
        require(item != plan.types.end() && item->second.kind == Kind::TypeHandle,
                "missing generic owner binding");
        const auto slot = item->second.token;
        const auto found = plan.closed_owners.find(slot);
        require(found != plan.closed_owners.end() && (!local || id == (closed_handle_tag | slot)),
                "invalid generic owner binding");
        const auto& identity = found->second.identity;
        require(identity.size() > 1 && identity.size() <= 65 && identity[0] <= UINT32_MAX &&
                (local || (identity.size() == 2 && identity[0] == closed_definition(id))),
                "invalid generic argument count or owner");
        return &found->second;
    }

    const ManagedCalls::ReflectedGeneric* registered(uint32_t id) const {
        if (const auto it = runtime.instances.find(id); it != runtime.instances.end()) return &it->second;
        const auto open = runtime.open_constraints.find(id);
        if (open != runtime.open_constraints.end()) return &open->second;
        const auto projected = runtime.projections.find(id);
        if (projected != runtime.projections.end()) return &projected->second;
        return plan.dependencies && plan.image ? plan.dependencies->reflected_generic(*plan.image, id) : nullptr;
    }

    uint32_t definition(uint32_t id) const {
        if (properties::nullable_element(plan, id)) return nullable_definition_id;
        if (const auto* info = registered(id)) return info->definition;
        const auto* owner = bound_owner(id);
        if (owner || (closed_identity(id) && !closed_rank(id))) {
            const auto head = owner ? static_cast<uint32_t>(owner->identity[0]) : closed_definition(id);
            const auto it = plan.classes.find(head);
            require(it != plan.classes.end() && it->second.generic, "unknown generic definition");
            return head;
        }
        if (id == nullable_definition_id) return id;
        if (const auto it = plan.classes.find(id); it != plan.classes.end() && it->second.generic) return id;
        return 0;
    }

    static uint32_t primitive(uint32_t tag) {
        for (const auto& item : array_identities)
            if (item.element == tag) return static_cast<uint32_t>(item.element_kind);
        throw metadata::ParseError{5, 0, "unsupported generic scalar argument"};
    }

    uint32_t argument(Type value) const {
        // CLI narrows and unsigned widths retain their original element tag in
        // the closed owner even when method execution shares an integer slot.
        if ((value.kind == Kind::I32 || value.kind == Kind::I64) && value.token) {
            require((value.kind == Kind::I32 && ((value.token >= 2 && value.token <= 7) || value.token == 9)) ||
                    (value.kind == Kind::I64 && value.token == 11), "unsupported generic integer tag");
            return primitive(value.token);
        }
        if (!value.token) {
            for (const auto& item : array_identities) {
                if (value.kind == item.element_kind) return static_cast<uint32_t>(value.kind);
                if (value.kind == item.kind && item.kind != Kind::TypeHandle) return array_vector_id(item);
            }
        }
        if (value.kind == Kind::Object && closed_identity(value.token) && !closed_rank(value.token)) {
            require(definition(value.token), "missing nested generic definition");
            return value.token;
        }
        if (value.kind == Kind::Object || value.kind == Kind::Struct) {
            const auto it = plan.classes.find(value.token);
            require(it != plan.classes.end() && !it->second.generic &&
                    it->second.value_type == (value.kind == Kind::Struct), "invalid local type argument");
            return value.token;
        }
        if (const auto projected = matrix_handle(value)) return projected;
        if (const auto projected = struct_array_handle(value)) {
            require(struct_array_element(plan, projected), "invalid value array argument");
            return projected;
        }
        throw metadata::ParseError{5, 0, "unsupported generic type argument"};
    }

    uint32_t compact_argument(uint32_t id) const {
        if (nested_projection(id)) {
            const auto inner = nested_argument(id);
            require(inner && definition(inner), "missing nested generic argument");
            return inner;
        }
        if (class_pair(id)) {
            const auto token = 0x02000000u | ((id >> 11) & class_pair_mask);
            return argument({Kind::Object, token});
        }
        const auto tag = (id >> 19) & 31u;
        if (tag == 29) return static_cast<uint32_t>(Kind::Array);
        if (tag == 30) return static_cast<uint32_t>(Kind::StringArray);
        if (tag == 31) return static_cast<uint32_t>(Kind::ObjectArray);
        return primitive(tag);
    }

    // A TypeVar is identified by a GenericParam row in its declaring module.
    // The exposed slot is an invocation-local identity, never a native address.
    static constexpr uint32_t parameter_tag = 0xf9000000u;
    static constexpr uint32_t generic_param = 0x2a000000u;
    const Image* module_image(uint32_t id) const {
        if (id == 1) return &image;
        if (id == 2) return plan.image;
        return plan.dependencies ? plan.dependencies->reflected_image(id) : nullptr;
    }

    const Query::Runtime::Parameter* parameter(uint32_t id) const {
        require((id & ~mask) != generic_param, "raw GenericParam token is not a runtime type");
        if ((id & ~mask) != parameter_tag) return nullptr;
        const auto slot = id & mask;
        require(slot && slot <= runtime.parameters.size(), "unbound generic parameter handle");
        const auto& item = runtime.parameters[slot - 1];
        const auto list = runtime.parameter_lists.find(item.owner);
        require(list != runtime.parameter_lists.end() && item.position < list->second.size() &&
                list->second[item.position] == id && (item.token & ~mask) == generic_param &&
                (item.token & mask) && module_image(item.module), "invalid generic parameter identity");
        return &item;
    }

    // Type handles and local MethodDef tokens are disjoint. Never remap a
    // MethodDef from another image using just its row or its name.
    std::vector<uint32_t> open_parameters(uint32_t id, bool method = false) {
        require((id >> 24 == 6) == method, "invalid parameter owner kind");
        auto found = runtime.parameter_lists.find(id);
        if (found != runtime.parameter_lists.end()) return found->second;
        const auto source = method ? 2u : module(id);
        const auto* declaring = module_image(source);
        require(declaring, "missing generic parameter module");
        const auto* ref = method ? nullptr : registered(id);
        const auto owner = id == nullable_definition_id ? nullable_owner : ref ? ref->metadata_owner : id;
        const metadata::PeView pe(declaring->bytes);
        const metadata::Tables tables(pe);
        const auto rid = owner & mask;
        uint32_t host = 0, arity = 0;
        if (method) {
            require(rid && rid <= tables.count(6) && rid <= declaring->methods.size() &&
                    declaring->methods[rid - 1].token == id, "invalid local method handle");
            const auto& name = declaring->methods[rid - 1].name;
            require(name != ".ctor" && name != ".cctor", "constructor is not MethodInfo");
            arity = metadata::read_method_signature(pe, tables, id).generic_arity;
            for (uint32_t i = 1; i <= tables.count(2) && tables.get(2, i, 5) <= rid; ++i)
                host = 0x02000000u | i;
            require(host && plan.classes.count(host), "missing method declaring type");
        } else {
            require(owner >> 24 == 2 && rid && rid <= tables.count(2), "invalid generic parameter owner");
        }
        const auto coded = (rid << 1) | (method ? 1u : 0u);
        std::vector<Query::Runtime::Parameter> rows;
        for (uint32_t row = 1; row <= tables.count(42); ++row) {
            if (tables.get(42, row, 2) != coded) continue;
            const auto number = tables.get(42, row, 0);
            if (number != rows.size()) throw metadata::ParseError{3, 0, "invalid generic parameter sequence"};
            if (rows.size() >= 64 || rows.size() + runtime.parameters.size() >= 4096)
                throw metadata::ParseError{7, 0, "generic parameter projection limit"};
            rows.push_back({id, number, generic_param | row, source, host});
        }
        if (method ? arity != rows.size() : rows.empty())
            throw metadata::ParseError{3, 0, "incorrect generic parameter count"};
        if (rows.empty()) return {};
        // Publish only after validating all rows. Array callers receive copies.
        std::vector<uint32_t> result;
        for (const auto& row : rows) {
            runtime.parameters.push_back(row);
            result.push_back(parameter_tag | static_cast<uint32_t>(runtime.parameters.size()));
        }
        runtime.parameter_lists.emplace(id, result);
        return result;
    }

    // GenericParamConstraint.Type is relative to the GenericParam's module.
    // VAR indexes the declaring type, including any captured outer parameters.
    // MVAR independently indexes the declaring method, even at the same position.
    std::vector<uint32_t> constraints(uint32_t id) {
        using E = metadata::ElementType;
        const auto* parameter_info = parameter(id);
        require(parameter_info && plan.dependencies && plan.image, "constraint query needs a type variable");
        // Projecting the enclosing type can append to runtime.parameters.
        const auto variable = *parameter_info;
        const auto parameter_rid = variable.token & mask;
        const auto* declaring = module_image(variable.module);
        const auto& variables = runtime.parameter_lists.at(variable.owner);
        const auto host = variable.declaring_type;
        const std::vector<uint32_t> empty;
        if (host && definition(host)) open_parameters(host);
        const auto& method_vars = host ? variables : empty;
        const auto enclosing = runtime.parameter_lists.find(host);
        const auto& type_vars = !host ? variables :
            enclosing == runtime.parameter_lists.end() ? empty : enclosing->second;
        require(declaring, "missing constraint module");
        const metadata::PeView pe(declaring->bytes);
        const metadata::Tables tables(pe);
        const auto named = [&](uint32_t token) {
            return plan.dependencies->reflected_declaration(*plan.image, *declaring, token);
        };
        const auto project = [&](const auto& self, const metadata::TypeNode& term) -> uint32_t {
            if (term.kind == E::Var || term.kind == E::MethodVar) {
                const auto& scope = term.kind == E::Var ? type_vars : method_vars;
                require(term.variable < scope.size(), "invalid constraint variable");
                return scope[term.variable];
            }
            if (term.kind == E::Class || term.kind == E::ValueType) return named(term.type_token);
            if (term.kind != E::GenericInst) return primitive(static_cast<uint32_t>(term.kind));
            const auto& parts = term.children;
            if (parts.size() < 2 || parts.size() > 65)
                throw metadata::ParseError{5, term.file_offset, "unsupported constraint arity"};
            const auto head = named(parts.front().type_token);
            require(definition(head) == head && open_parameters(head).size() + 1 == parts.size(),
                    "invalid constraint definition");
            const auto* ref = registered(head);
            const auto value = ref ? ref->value_type : plan.classes.at(head).value_type;
            require(parts.front().kind == (value ? E::ValueType : E::Class), "invalid constraint head");
            std::vector<uint32_t> args;
            bool open = false;
            for (size_t i = 1; i < parts.size(); ++i) {
                const auto item = self(self, parts[i]);
                open |= parameter(item) || runtime.open_constraints.count(item);
                args.push_back(item);
            }
            // Closed forms need the ordinary construction binder to validate
            // their arguments. Do not give one a separate open identity here.
            require(open, "closed constraint requires a constructed type binding");
            for (const auto& pair : runtime.open_constraints)
                if (pair.second.definition == head && pair.second.arguments == args) return pair.first;
            if (runtime.open_constraints.size() >= 1024)
                throw metadata::ParseError{7, term.file_offset, "open constraint projection limit"};
            const auto projection = 0xf7600001u + static_cast<uint32_t>(runtime.open_constraints.size());
            runtime.open_constraints.emplace(projection, ManagedCalls::ReflectedGeneric{projection, head,
                ref && ref->framework, value, std::move(args), ref ? ref->metadata_owner : head, ref ? ref->module : 0u});
            return projection;
        };

        std::vector<uint32_t> result;
        for (uint32_t row = 1; row <= tables.count(44); ++row) {
            if (tables.get(44, row, 0) != parameter_rid) continue;
            if (result.size() >= 64) throw metadata::ParseError{7, 0, "generic constraint count limit"};
            const auto coded = tables.get(44, row, 1);
            const auto rid = coded >> 2;
            if (!rid || (coded & 3u) == 3u) throw metadata::ParseError{3, 0, "invalid constraint type"};
            if ((coded & 3u) == 2u) {
                const auto spec = metadata::read_type_spec(pe, tables, 0x1b000000u | rid,
                    {static_cast<uint32_t>(type_vars.size()), static_cast<uint32_t>(method_vars.size())});
                require(spec.type.kind == E::Var || spec.type.kind == E::MethodVar || spec.type.kind == E::GenericInst,
                        "unsupported constraint specification");
                result.push_back(project(project, spec.type));
            } else {
                result.push_back(named(((coded & 1u) ? 0x01000000u : 0x02000000u) | rid));
            }
        }
        return result;
    }

    std::vector<uint32_t> instantiation(uint32_t id) {
        if (const auto scalar = properties::nullable_element(plan, id)) return {scalar};
        const auto head = definition(id);
        if (!head) return {};
        if (head == id) return open_parameters(id);
        if (const auto* info = registered(id)) return info->arguments;
        const auto* bound = bound_owner(id);
        if (!bound) return {compact_argument(id)};
        const auto& key = bound->identity;
        std::vector<uint32_t> items;
        items.reserve(key.size() - 1);
        for (size_t i = 1; i < key.size(); ++i) {
            require((key[i] >> 32) <= UINT16_MAX, "invalid closed argument kind");
            items.push_back(argument({static_cast<Kind>(key[i] >> 32), static_cast<uint32_t>(key[i])}));
        }
        if (closed_identity(id))
            require(items.front() == compact_argument(id), "mismatched closed argument identity");
        return items;
    }

    uint32_t array_element(uint32_t id) const {
        if (const auto* info = registered(id)) return info->element;
        if (const auto* item = array_identity(id)) return static_cast<uint32_t>(item->element_kind);
        if (id == static_cast<uint32_t>(Kind::DecimalArray)) return static_cast<uint32_t>(Kind::Decimal);
        if (id == static_cast<uint32_t>(Kind::TimeSpanArray)) return static_cast<uint32_t>(Kind::TimeSpan);
        if (id == static_cast<uint32_t>(Kind::RangeArray)) return static_cast<uint32_t>(Kind::RangeValue);
        if (const auto element = struct_array_element(plan, id)) return element;
        if (const auto element = closed_element(id)) return element;
        if (const auto element = local_vector_element(id)) return element;
        return registered_element(id);
    }

    const std::vector<uint32_t>& arguments(Item array) const {
        const auto id = concrete(array, Tag::Array);
        require(id <= arrays.size(), "invalid generic argument array");
        return arrays[id - 1];
    }

    // RuntimeTypeHandle and MethodTable describe the same checked type. The
    // managed getters themselves apply the instantiation and component masks.
    uint32_t flags(uint32_t id) const {
        if (const auto parent = definition(id)) return id == parent ? 0x30u : 0x10u;
        if (id == static_cast<uint32_t>(Kind::IntList) ||
            id == static_cast<uint32_t>(Kind::SingleList) ||
            id == static_cast<uint32_t>(Kind::DoubleList))
            return 0x10u;
        if (array_element(id) || id == static_cast<uint32_t>(Kind::String))
            return 0x80000000u;
        if (const auto* ref = registered(id); ref && ref->metadata_owner && !ref->definition) return 0;
        require(projected_kind_id(id) || plan.classes.count(id) || registered_type(id) ||
                !framework_exception_qualified(id).empty() ||
                plan.literal_type_names.count(id), "unsupported method table projection");
        return 0;
    }

    uint32_t element(uint32_t id) const {
        if (id == static_cast<uint32_t>(Kind::VoidType)) return 1; // ELEMENT_TYPE_VOID
        if (const auto* p = parameter(id)) return p->declaring_type ? 0x1eu : 0x13u; // MVAR or VAR
        if (array_element(id)) {
            if (const auto* info = registered(id)) return info->rank ? 0x14u : 0x1du;
            return variable_rank(id) || (closed_rank(id) > 1) || struct_array_rank(id) > 1 ||
                   registered_rank(id) ? 0x14u : 0x1du;
        }
        if (properties::nullable_element(plan, id) || id == nullable_definition_id) return 0x11;
        if (id == static_cast<uint32_t>(Kind::IntList) || id == static_cast<uint32_t>(Kind::SingleList) ||
            id == static_cast<uint32_t>(Kind::DoubleList) || id == static_cast<uint32_t>(Kind::Builder))
            return 0x12u;
        if (id == static_cast<uint32_t>(Kind::Decimal) || id == static_cast<uint32_t>(Kind::DateTime) ||
            id == static_cast<uint32_t>(Kind::DateTimeOffset) || id == static_cast<uint32_t>(Kind::DateOnly) ||
            id == static_cast<uint32_t>(Kind::TimeOnly) || id == static_cast<uint32_t>(Kind::TimeSpan) ||
            id == static_cast<uint32_t>(Kind::GuidValue) || id == static_cast<uint32_t>(Kind::RangeValue))
            return 0x11u;
        if (id == static_cast<uint32_t>(Kind::BoxIntPtr)) return 0x18u;
        if (id == static_cast<uint32_t>(Kind::BoxUIntPtr)) return 0x19u;
        const auto head = definition(id);
        if (const auto* info = registered(id)) return info->value_type ? 0x11u : 0x12u;
        if (const auto it = plan.classes.find(head ? head : id); it != plan.classes.end())
            return (it->second.value_type || (it->second.generic && !it->second.extends_object)) ? 0x11u : 0x12u;
        for (const auto& item : array_identities)
            if (static_cast<uint32_t>(item.element_kind) == id) return item.element;
        if (registered_type(id)) return 0x11u;
        if (plan.literal_type_names.count(id) || id == static_cast<uint32_t>(Kind::SystemArray) ||
            !framework_exception_qualified(id).empty()) return 0x12u;
        throw metadata::ParseError{5, 0, "unsupported generic argument owner"};
    }

    uint32_t exception_definition(uint32_t id) const {
        const auto name = framework_exception_qualified(id);
        if (name.empty()) return 0;
        require(plan.dependencies && plan.image, "missing exception metadata dependency");
        uint32_t token = 0;
        const auto& owner = plan.dependencies->core_definition(name, token);
        require(&owner.image == &image && token, "unsupported exception metadata owner");
        return token;
    }

    uint32_t module(uint32_t id) const {
        if (id == static_cast<uint32_t>(Kind::VoidType)) return 1;
        if (const auto* p = parameter(id)) return p->module;
        if (const auto inner = array_element(id)) return module(inner);
        if (properties::nullable_element(plan, id) || id == nullable_definition_id) return 1;
        if (const auto* info = registered(id)) return info->module ? info->module : info->framework ? 1u : 2u;
        if (definition(id) || plan.classes.count(id)) return 2;
        if (id >> 24 == 1 && plan.literal_type_names.count(id)) {
            require(plan.dependencies && plan.image, "missing literal metadata provider");
            uint32_t scope = 0;
            plan.dependencies->framework_type(*plan.image, id, image, &scope);
            return scope;
        }
        if (projected_kind_id(id) || plan.literal_type_names.count(id) || exception_definition(id)) return 1;
        throw metadata::ParseError{5, 0, "unsupported runtime module"};
    }

    uint64_t native_handle(uint32_t id) const {
        // The managed TypeHandle tests bit 1 before consulting a TypeDesc.
        return table_id(id) | (parameter(id) ? 2u : 0u);
    }

    uint32_t native_id(Item value) const {
        const auto id = static_cast<uint32_t>(value.bits >> 3);
        require(id && value.bits == native_handle(id), "invalid native type handle");
        return id;
    }

    Item& at(uint32_t slot) {
        require(slot && slot < slots.size(), "expired type query frame address");
        return slots[slot];
    }

    Item& reference(Item addr) { return at(concrete(addr, Tag::Address)); }

    Item& output(Item handle_value) {
        require(handle_value.tag == Tag::Record && !handle_value.bits, "invalid query output handle");
        auto& result = at(handle_value.address);
        require(!result.bits, "nonempty query output slot");
        return result;
    }

    uint32_t wrapped(Item wrapper, bool is_module = false) {
        require(wrapper.tag == Tag::Record, "missing query wrapper");
        const auto id = native_id(wrapper);
        const auto source = at(wrapper.address);
        require(source.bits == id && (is_module ? source.tag == Tag::Module :
                source.tag == Tag::Type || source.tag == Tag::Record), "mismatched query wrapper");
        return id;
    }

    static constexpr uint32_t instance_tag = Query::MethodStore::tag;
    const Query::MethodInstance* method_instance(uint32_t id) const {
        if (!Query::MethodStore::local(id)) return nullptr;
        const auto slot = id & 0xfffffu;
        require(slot && slot <= methods.size(), "stale generic method handle");
        return &methods[slot - 1];
    }

    const Image& method_image() const {
        require(method_origin || plan.image, "missing reflected method image");
        return method_origin ? *method_origin : *plan.image;
    }

    uint32_t method_definition(uint32_t id) const {
        if (!method_origin) {
            if (const auto* instance = method_instance(id)) id = instance->definition;
        }
        const auto& source = method_image();
        const auto rid = id & mask;
        require(id >> 24 == 6 && rid && rid <= source.methods.size() &&
                source.methods[rid - 1].token == id, "invalid reflected MethodDef");
        return id;
    }

    uint32_t intern_method(uint32_t token, std::vector<uint32_t> arguments) {
        for (size_t k = 0; k < methods.size(); ++k) {
            const auto& entry = methods[k];
            if (entry.definition == token && entry.arguments == arguments)
                return instance_tag | static_cast<uint32_t>(k + 1);
        }
        if (methods.size() >= 1024) throw metadata::ParseError{7, 0, "generic method cache limit"};
        methods.push_back({token, std::move(arguments)});
        return instance_tag | static_cast<uint32_t>(methods.size());
    }

    uint32_t method_handle_id(Item wrapper) const {
        const auto id = static_cast<uint32_t>(wrapper.bits >> 3);
        require(wrapper.tag == Tag::Record && !wrapper.address && wrapper.bits == table_id(id),
                "invalid reflected method handle");
        method_definition(id);
        return id;
    }

    const Query::Runtime::Parameter& method_owner(Item wrapper) const {
        const auto method = method_definition(method_handle_id(wrapper));
        const auto group = runtime.parameter_lists.find(method);
        require(group != runtime.parameter_lists.end() && !group->second.empty(), "unbound method handle");
        const auto* first = parameter(group->second.front());
        require(first && first->owner == method && !first->position && first->module == 2 &&
                first->declaring_type && plan.classes.count(first->declaring_type),
                "invalid method parameter owner");
        return *first;
    }

    Item method_members(uint32_t owner) {
        auto [it, fresh] = method_lists.try_emplace(owner);
        if (fresh) {
            // The parameter table is append-only in reflection order. Its
            // first parameter identifies each distinct declaring method.
            for (const auto& item : runtime.parameters) {
                if (item.position || item.declaring_type != owner) continue;
                require(item.owner >> 24 == 6 && item.module == 2, "invalid cached method");
                it->second.push_back(item.owner);
            }
        }
        return it->second.empty() ? Item{} : Item{owner, Tag::Methods};
    }

    Item read(Member member, Item object) {
        switch (member) {
        case Member::Namespace: {
            const auto& cache = runtime.types.at(concrete(object, Tag::Cache));
            return cache.has_namespace ? text(cache.namespace_text) : Item{};
        }
        case Member::Import: return {reference(object).bits, Tag::Import};
        case Member::HeapName: return {reference(object).bits, Tag::Utf8};
        case Member::ByteLength: return {reference(object).address};
        case Member::Display: return displays[concrete(object, Tag::Cache)];
        case Member::StringLength: return {string(object).size()};
        case Member::Utf8: return {shared_utf8_encoding(), Tag::Encoding};
        case Member::MethodReference: return {reference(object).bits, Tag::Method};
        case Member::MethodCacheSlot: return method_members(concrete(object, Tag::Cache));
        case Member::AllMembers: return {concrete(object, Tag::Methods), Tag::MethodList};
        case Member::ReflectedCache: return {concrete(object, Tag::Methods), Tag::Cache};
        case Member::Handle: return {native_handle(concrete(object, Tag::Type))};
        case Member::Native: return {reference(object).bits};
        case Member::RuntimeType: return type(reference(object).word());
        case Member::CacheAddress: {
            const auto id = concrete(object, Tag::Type);
            if (runtime.types.size() >= 1024 && !runtime.types.count(id))
                throw metadata::ParseError{7, 0, "type query cache limit"};
            return {runtime.types[id].gc_handle, Tag::GCHandle};
        }
        case Member::Flags: return {flags(native_id(object))};
        case Member::Auxiliary: return {table_id(native_id(object))};
        case Member::CompareFlags:
            require(comparison && native_id(object) == comparison->type, "invalid bitwise type flags");
            // The two managed getters test checked (2) and comparable (4).
            return {comparison->checked ? 6u : 0u};
        case Member::Parent: {
            const auto id = native_id(object);
            require(factory && requested == id, "invalid delegate method table");
            // Only the exact MulticastDelegate parent can satisfy RuntimeType.IsDelegate.
            return {plan.delegate_signatures.count(id) ? table_id(multicast_definition_id) : 0};
        }
        case Member::Declaring: case Member::MethodPointer: case Member::MethodCacheOwner:
            if (!factory) {
                const auto pointer = table_id(concrete(object, Tag::Method));
                if (member == Member::MethodPointer) return {pointer};
                const auto owner = method_owner({pointer, Tag::Record}).declaring_type;
                if (member == Member::Declaring) return type(owner);
                // RuntimeMethodInfo already holds its reflected owner's cache.
                if (runtime.types.size() >= 1024 && !runtime.types.count(owner))
                    throw metadata::ParseError{7, 0, "type query cache limit"};
                auto& cache = runtime.types[owner];
                require(!cache.owner || cache.owner == owner, "mismatched reflected method cache");
                cache.owner = owner;
                return {owner, Tag::Cache};
            }
            require(factory && concrete(object, Tag::MethodInfo) == factory->method, "invalid method receiver");
            return member == Member::Declaring ? type(factory->declaring_type) : Item{factory->method};
        case Member::Definition: return type(runtime.types.at(concrete(object, Tag::Cache)).definition);
        case Member::Enclosing: return type(runtime.types.at(concrete(object, Tag::Cache)).enclosing);
        case Member::Global: return {runtime.types.at(concrete(object, Tag::Cache)).global};
        case Member::Owner: return type(runtime.types.at(concrete(object, Tag::Cache)).owner);
        case Member::Module: return {table_id(concrete(object, Tag::Module))};
        case Member::ModuleType: return type(runtime.module_types[concrete(object, Tag::Module)]);
        case Member::Empty: return {1, Tag::Array};
        case Member::Zero: return {};
        default: throw metadata::ParseError{5, 0, "invalid query field read"};
        }
    }

    void store(Member member, Item object, Item value) {
        switch (member) {
        case Member::Namespace: {
            auto& cache = runtime.types.at(concrete(object, Tag::Cache));
            cache.namespace_text = string(value);
            cache.has_namespace = true;
            break;
        }
        case Member::Import:
            reference(object).bits = concrete(value, Tag::Import);
            break;
        case Member::HeapName: case Member::SpanData:
            require(!value.address && value.bits < heap_names.size(), "invalid metadata pointer");
            reference(object).bits = concrete(value, Tag::Utf8);
            break;
        case Member::ByteLength: case Member::SpanLength:
            require(value.tag == Tag::Number && value.bits <= INT32_MAX, "invalid metadata byte length");
            reference(object).address = value.word();
            break;
        case Member::Pointer:
            reference(object).address = concrete(value, Tag::Address);
            break;
        case Member::Native: case Member::Wrapper:
            reference(object).bits = value.bits;
            break;
        case Member::MethodReference:
            reference(object).bits = concrete(value, Tag::Method);
            break;
        case Member::RuntimeType:
            reference(object).bits = concrete(value, Tag::Type);
            break;
        case Member::Owner:
            require(object.bits == value.bits, "invalid cache owner");
            runtime.types.at(concrete(object, Tag::Cache)).owner = concrete(value, Tag::Type);
            break;
        case Member::Enclosing:
            runtime.types.at(concrete(object, Tag::Cache)).enclosing = concrete(value, Tag::Type);
            break;
        case Member::Definition:
            runtime.types.at(concrete(object, Tag::Cache)).definition = concrete(value, Tag::Type);
            break;
        case Member::TypeCode:
            runtime.types.at(concrete(object, Tag::Cache)).type_code = value.word();
            break;
        case Member::Global:
            runtime.types.at(concrete(object, Tag::Cache)).global = value.word();
            break;
        case Member::ModuleType:
            runtime.module_types[concrete(object, Tag::Module)] = concrete(value, Tag::Type);
            break;
        case Member::Inner:
            require(object.tag == Tag::Exception && value.tag == Tag::LoadFailure &&
                    value.bits == rejected.owner && rejected.owner && !rejected.message.empty() &&
                    outcome.load_message.empty(), "invalid load exception cause");
            outcome.load_message = std::move(rejected.message);
            break;
        case Member::Result: case Member::Code: case Member::Parameter: case Member::Message:
            require(object.tag == Tag::Exception, "invalid query exception store");
            if (member == Member::Result) hresult = value.word();
            if (member == Member::Parameter) {
                // ArgumentNullException.ThrowIfNull also accepts an unnamed array element.
                if (value.bits) outcome.parameter = string(value);
                else require(value.tag == Tag::Number && !value.address, "invalid null parameter name");
            }
            if (member == Member::Message) outcome.message = string(value);
            break;
        default: throw metadata::ParseError{5, 0, "invalid query field store"};
        }
    }

    // The VM receives native handles after RuntimeType has checked the caller's
    // Type[] and emitted a separate RuntimeType[] for the general case.
    bool value_argument(uint32_t id) const {
        if (array_element(id)) return false;
        if (const auto* record = registered(id)) return record->value_type;
        const auto head = definition(id);
        if (const auto it = plan.classes.find(head ? head : id); it != plan.classes.end())
            return it->second.value_type;
        if (properties::nullable_element(plan, id)) return true;
        for (const auto& scalar : array_identities)
            if (id == static_cast<uint32_t>(scalar.element_kind))
                return scalar.element_kind != Kind::String && scalar.element_kind != Kind::Object;
        throw metadata::ParseError{5, 0, "unsupported generic constraint argument"};
    }

    bool public_default(uint32_t id) const {
        if (value_argument(id) || id == static_cast<uint32_t>(Kind::Object)) return true;
        if (id == static_cast<uint32_t>(Kind::String) || array_element(id)) return false;
        const auto base = definition(id);
        const auto owner = base ? base : id;
        const auto* projection = registered(owner);
        const auto token = projection ? projection->metadata_owner : owner;
        const auto* source = module_image(module(owner));
        require(source && (token >> 24) == 2, "unavailable generic constructor declaration");
        const metadata::PeView pe(source->bytes);
        const metadata::Tables t(pe);
        const auto row = token & mask;
        require(row && row <= t.count(2), "invalid generic constructor owner");
        if (t.get(2, row, 0) & 0xa0u) return false; // abstract or interface
        const auto end = row < t.count(2) ? t.get(2, row + 1, 5) : t.count(6) + 1;
        bool present = false;
        for (auto method = t.get(2, row, 5); method < end; ++method) {
            const auto& candidate = source->methods.at(method - 1);
            if (candidate.name != ".ctor" || (candidate.flags & 0x1817u) != 0x1806u) continue;
            const auto sig = t.blob(t.get(6, method, 4));
            const auto* bytes = source->bytes.data() + sig.offset;
            if (sig.size == 3 && bytes[0] == 0x20 && !bytes[1] && bytes[2] == 1) {
                require(!present, "ambiguous default constructor");
                present = true;
            }
        }
        return present;
    }

    bool value_type_constraint(uint32_t target) const {
        const auto* record = registered(target);
        if (!record || !record->framework || record->definition || record->module > 1) return false;
        const metadata::PeView pe(image.bytes);
        const metadata::Tables t(pe);
        const auto row = record->metadata_owner & mask;
        return t.string(t.get(2, row, 2)) == "System" && t.string(t.get(2, row, 1)) == "ValueType";
    }

    bool satisfies(uint32_t target, uint32_t actual) const {
        if (target == actual || target == static_cast<uint32_t>(Kind::Object)) return true;
        if (const auto* shape = registered(target);
            shape && shape->framework && !shape->definition && module(target) == 1) {
            const metadata::PeView pe(image.bytes);
            const metadata::Tables t(pe);
            const auto row = shape->metadata_owner & mask;
            if (t.string(t.get(2, row, 2)) == "System") {
                const auto name = t.string(t.get(2, row, 1));
                if (name == "ValueType") return value_argument(actual);
                if (name == "Object") return true;
            }
        }
        if (!plan.classes.count(target)) return false;
        for (uint32_t depth = 0; depth < 64; ++depth) {
            if (actual == target) return true;
            const auto found = plan.classes.find(actual);
            if (found == plan.classes.end()) return false;
            const auto& interfaces = found->second.interfaces;
            if (std::binary_search(interfaces.begin(), interfaces.end(), target)) return true;
            actual = found->second.base;
        }
        throw metadata::ParseError{7, 0, "generic constraint ancestry limit"};
    }

    struct ParameterSet {
        uint32_t owner = 0;
        std::vector<uint32_t> formals;
        std::vector<std::vector<uint32_t>> bounds;
        std::vector<uint32_t> attributes;
    } declaration{};

    // Bind the declaration before executing CoreLib. Invalid metadata must
    // never be observable as a TypeLoadException in a managed catch.
    void prepare_definition(uint32_t head) {
        const bool method = head >> 24 == 6;
        require(head && (method || definition(head) == head) && plan.image && plan.dependencies,
                "unsupported generic definition");
        declaration.owner = head;
        declaration.formals = open_parameters(head, method);
        const auto& formals = declaration.formals;
        const auto* source = module_image(method ? 2u : module(head));
        require(source, "missing generic declaration image");
        const metadata::PeView pe(source->bytes);
        const metadata::Tables tables(pe);
        // Validate the entire declaration first. A cycle of direct VAR
        // bounds, a self bound or a duplicate is not a load-time mismatch.
        // Recursion inside a TypeSpec (e.g. IComparable<T>) is distinct.
        std::vector<uint64_t> depends(formals.size());
        for (size_t i = 0; i < formals.size(); ++i) {
            const auto formal = *parameter(formals[i]);
            const auto flags = tables.get(42, formal.token & mask, 1);
            if ((method && (flags & 3u)) || (flags & 3u) == 3u || (flags & 12u) == 12u)
                throw metadata::ParseError{3, 0, "invalid generic parameter attributes"};
            require(!(flags & ~31u), "unsupported generic parameter attributes");
            declaration.attributes.push_back(flags);
            declaration.bounds.push_back(constraints(formals[i]));
            std::set<uint32_t> seen;
            for (auto target : declaration.bounds.back()) {
                require(seen.insert(target).second, "duplicate generic constraint");
                if (const auto* p = parameter(target)) {
                    require(p->owner == head && p->position < formals.size(), "invalid constraint dependency");
                    depends[i] |= uint64_t{1} << p->position;
                }
            }
        }
        for (size_t via = 0; via < formals.size(); ++via) {
            for (auto& group : depends)
                if (group & (uint64_t{1} << via)) group |= depends[via];
            if (depends[via] & (uint64_t{1} << via))
                throw metadata::ParseError{3, 0, "cyclic generic constraint"};
        }
    }

    uint32_t construct(uint32_t head, std::vector<uint32_t> items) {
        const auto& formals = declaration.formals;
        require(declaration.owner == head && formals.size() == items.size() && !items.empty(),
                "invalid generic load context");
        const bool method = head >> 24 == 6;
        const auto* ref = method ? nullptr : registered(head);
        const bool nullable = head == nullable_definition_id;
        if (items == formals) return head;
        bool open = false;
        // Check *all* metadata and handles before publishing a catchable
        // failure. A bad second argument must not hide behind the first one.
        std::vector<uint8_t> satisfied(formals.size(), 1);
        for (size_t i = 0; i < formals.size(); ++i) {
            const auto id = items[i];
            require(id && id != static_cast<uint32_t>(Kind::VoidType), "invalid generic type argument");
            const bool variable = parameter(id) != nullptr;
            if (!variable) {
                element(id);
                if (plan.classes.count(id)) {
                    const metadata::PeView local(plan.image->bytes);
                    const metadata::Tables local_tables(local);
                    require(!byref_like_attribute(*plan.image, local_tables, id, [](uint32_t) {}),
                            "unsupported byref-like generic argument");
                }
            }
            const bool partial = variable || runtime.open_constraints.count(id) || definition(id) == id;
            open |= partial;
            const auto flags = declaration.attributes[i];
            const auto& conditions = declaration.bounds[i];
            if (variable) {
                // A VAR/MVAR can prove a requirement without being closed. Its
                // declaring module, not the receiver's, owns its special flags.
                const auto evidence = *parameter(id);
                const metadata::PeView origin(module_image(evidence.module)->bytes);
                const metadata::Tables declared(origin);
                auto proof = declared.get(42, evidence.token & mask, 1);
                if (proof & 8u) proof |= 16u;
                require(!(proof & ~31u) && (proof & 3u) != 3u && (proof & 12u) != 12u,
                        "invalid argument generic parameter attributes");
                if (!conditions.empty() || (flags & 28u & ~proof)) {
                    const auto actual = constraints(id);
                    if (flags & 28u & ~proof) {
                        require(actual.empty() || ((flags & 4u) && (proof & 8u)) ||
                                ((flags & 8u) && (proof & 4u)), "unproven parameter inheritance");
                        satisfied[i] = 0;
                    }
                    for (auto target : conditions) {
                        if ((flags & 8u) && value_type_constraint(target)) continue;
                        if (const auto* p = parameter(target)) {
                            require(p->owner == head && p->position < items.size(), "invalid constraint scope");
                            target = items[p->position];
                        }
                        require(target == id || std::find(actual.begin(), actual.end(), target) != actual.end(),
                                "unproven generic parameter bound");
                    }
                }
                continue;
            }
            require(!partial || (!(flags & 28u) && conditions.empty()), "unproven open generic constraints");
            if ((flags & 4u) && value_argument(id)) satisfied[i] = 0;
            if ((flags & 8u) && (!value_argument(id) || definition(id) == nullable_definition_id))
                satisfied[i] = 0;
            if ((flags & 16u) && !public_default(id)) satisfied[i] = 0;
            for (auto target : conditions) {
                if (const auto* p = parameter(target)) {
                    require(p->owner == head && p->position < items.size() && p->position != i,
                            "invalid generic constraint scope");
                    target = items[p->position];
                }
                if (satisfies(target, id)) continue;
                require(!parameter(target) && !runtime.open_constraints.count(target) &&
                        (plan.classes.count(target) || array_element(target) ||
                         (!registered(target) && projected_kind_id(target)) || value_type_constraint(target)),
                        "unavailable generic constraint proof");
                satisfied[i] = 0;
            }
        }
        const auto failed = std::find(satisfied.begin(), satisfied.end(), 0);
        if (failed != satisfied.end()) {
            if (method) {
                // The loader owns only the inner VerificationException. The outer
                // ArgumentException still requires the managed formatter to return.
                const auto position = static_cast<size_t>(failed - satisfied.begin());
                const auto& entry = plan.image->methods.at((head & mask) - 1);
                const auto full = entry.type + "." + entry.name;
                const auto name = decode_io_text(shared_utf8_encoding(),
                                                 std::vector<uint8_t>(full.begin(), full.end()), true);
                auto message = u"Method " + name + u": type argument '" + display_name(items[position]) +
                               u"' violates the constraint of type parameter '" +
                               display_name(formals[position]) + u"'.";
                rejected = {head, std::move(items), std::move(satisfied), std::move(message)};
                throw LoadFailure{};
            }
            // The loader's VM diagnostic belongs to the inner exception.
            // Only the Win-x64 neutral English loader resource is projected
            // (10.0.14, mscorrc RT_STRING 0x2076, language 0x0409).
            // ValidateGenericArguments obtains its *own* localized format
            // string and calls the original managed formatter for the outer.
            const auto position = static_cast<size_t>(failed - satisfied.begin());
            const auto digits = std::to_string(position);
            auto message = u"GenericArguments[" + std::u16string(digits.begin(), digits.end()) + u"], '" +
                           display_name(items[position]) + u"', on '" + display_name(head) +
                           u"' violates the constraint of type parameter '" + display_name(formals[position]) + u"'.";
            rejected = {head, std::move(items), std::move(satisfied), std::move(message)};
            throw LoadFailure{};
        }

        if (method) return intern_method(head, std::move(items));

        // Prefer an existing ldtoken projection. Compact local identities and
        // reflected framework TypeSpecs must round trip without creating aliases.
        if (nullable && !open && items.front() == static_cast<uint32_t>(Kind::I32))
            return static_cast<uint32_t>(Kind::NullableInt);
        for (const auto& pair : plan.types) {
            const auto token = pair.first;
            if (nullable && properties::nullable_element(plan, token) == items.front())
                return properties::identity(plan, token);
            if (pair.second.kind != Kind::TypeHandle) continue;
            if ((token & ~mask) == closed_handle_tag || (closed_identity(token) && !closed_rank(token))) {
                const auto* bound = bound_owner(token);
                if (bound && bound->identity.front() == head && bound->identity.size() == items.size() + 1 &&
                    instantiation(token) == items) return token;
            } else if (const auto* r = registered(pair.second.token);
                       r && r->definition == head && r->arguments == items) return r->handle;
        }
        auto& cache = open ? runtime.open_constraints : runtime.instances;
        for (const auto& pair : cache)
            if (pair.second.definition == head && pair.second.arguments == items) return pair.first;
        if (cache.size() >= 1024) throw metadata::ParseError{7, 0, "constructed type projection limit"};
        const auto id = (open ? 0xf7600001u : 0xf7500001u) + static_cast<uint32_t>(cache.size());
        const auto value = nullable || (ref ? ref->value_type : plan.classes.at(head).value_type);
        const auto owner = nullable ? nullable_owner : ref ? ref->metadata_owner : head;
        cache.emplace(id, ManagedCalls::ReflectedGeneric{id, head, nullable || (ref && ref->framework), value,
            std::move(items), owner, ref ? ref->module : 0u});
        return id;
    }

#include "vm/typed/linked_type_format_run.inc"
#include "vm/typed/linked_method_cache_run.inc"

    Item service(Action action, const Inputs& args) {
        const auto first = args[0];
        const auto second = args[1];
        switch (action) {
        case Action::Import:
            return {concrete(first, Tag::Module), Tag::Import};
        case Action::ReadNamespace: {
            const auto source = concrete(first, Tag::Import);
            const auto* declaring = module_image(source);
            require(declaring, "invalid namespace module");
            const metadata::PeView pe(declaring->bytes);
            const metadata::Tables rows(pe);
            const auto row = second.word() & mask;
            require(second.bits >> 24 == 2 && row && row <= rows.count(2), "invalid namespace TypeDef");
            const auto name = rows.string(rows.get(2, row, 2));
            if (name.size() > INT32_MAX || heap_names.size() > 64)
                throw metadata::ParseError{7, 0, "metadata name limit"};
            heap_names.push_back(name);
            reference(args[2]) = {heap_names.size() - 1, Tag::Utf8};
            return {};
        }
        case Action::Acceleration: case Action::ContainsByte:
            return {};
        case Action::Decode: {
            // Retain the existing Encoding.GetString(ReadOnlySpan<byte>)
            // service. Decoding is never reported as an entered IL body.
            require(first.tag == Tag::Encoding && first.bits == shared_utf8_encoding() &&
                    second.tag == Tag::Record && second.bits && second.bits < heap_names.size(),
                    "invalid metadata decode");
            const auto raw = heap_names[second.word()];
            require(second.address == raw.size(), "incorrect metadata byte count");
            std::vector<uint8_t> bytes;
            if (!raw.empty()) bytes.assign(raw.begin(), raw.end());
            return text(decode_io_text(first.word(), bytes, true));
        }
        case Action::Address:
            if (first.tag == Tag::ExposedSlot) return first;
            reference(first);
            return first;
        case Action::AsCache:
            if (comparison && first.tag == Tag::Box && first.address && first.address <= 2) return first;
            if (factory && allocated && first.tag == Tag::Delegate && first.bits == requested) return first;
            require(first.tag == Tag::Cache && first.bits, "invalid cache object");
            return first;
        case Action::AsLong:
            require(first.tag == Tag::CacheSlot, "invalid compare-exchange address");
            return first;
        case Action::Interlocked: {
            const auto id = concrete(first, Tag::CacheSlot);
            require(concrete(second, Tag::GCHandle) == id, "cache handle owner mismatch");
            auto& handle_id = runtime.types.at(id).gc_handle;
            const auto previous = handle_id;
            if (previous == args[2].bits) handle_id = second.word();
            return {previous, Tag::GCHandle};
        }
        case Action::Exchange: {
            const auto id = concrete(first, Tag::GCHandle);
            auto& entry = runtime.types.at(id);
            require(entry.gc_handle == id && concrete(second, Tag::Cache) == id, "cache slot mismatch");
            const auto previous = entry.target;
            if (previous == args[2].bits) entry.target = second.word();
            return {previous, Tag::Cache};
        }
        case Action::Allocate: {
            const auto id = wrapped(first);
            require(second.bits == 1 && !runtime.types.at(id).gc_handle, "unsupported reflection cache handle");
            return {id, Tag::GCHandle};
        }
        case Action::Release:
            // No other publisher can win a race in invocation-private state.
            throw metadata::ParseError{5, 0, "unexpected concurrent handle release"};
        case Action::Module:
            return {module(concrete(first, Tag::Type)), Tag::Module};
        case Action::ModuleSlow: {
            const auto value = at(first.address);
            output(second) = {module(concrete(value, Tag::Type)), Tag::Module};
            return {};
        }
        case Action::ModuleType: {
            const auto id = wrapped(first, true);
            require(module_image(id) && id < 0x800000u, "unknown reflection module");
            // <Module> has the first TypeDef in each image. Keep the CoreLib
            // module type in its own private domain, separate from local types.
            output(second) = type(id == 1 ? 0x7001u : id == 2 ? 0x02000001u : 0xf7800000u | id);
            return {};
        }
        case Action::Token: {
            const auto id = concrete(first, Tag::Type);
            if (const auto* p = parameter(id)) return {p->token};
            if (const auto token = exception_definition(id)) return {token};
            if (const auto* ref = registered(id)) {
                require(ref->metadata_owner, "unsupported reflected array token");
                return {ref->metadata_owner};
            }
            const auto head = definition(id);
            if (head == nullable_definition_id) return {nullable_owner};
            if (const auto local = head ? head : id; plan.classes.count(local)) return {local};
            if (registered_type(id) && !registered_rank(id) && plan.dependencies) {
                const auto token = plan.dependencies->registered_definition(id & mask);
                require(token, "unbound registered type token");
                return {token};
            }
            if (plan.dependencies && plan.image) {
                if (id >> 24 == 1 && plan.literal_type_names.count(id)) {
                    uint32_t scope = 0;
                    return {plan.dependencies->framework_type(*plan.image, id, image, &scope)};
                }
                std::string_view name;
                if (id == static_cast<uint32_t>(Kind::SystemArray)) name = "System.Array";
                else if (id == static_cast<uint32_t>(Kind::IntList) ||
                         id == static_cast<uint32_t>(Kind::SingleList) ||
                         id == static_cast<uint32_t>(Kind::DoubleList)) name = "System.Collections.Generic.List`1";
                else if (id == static_cast<uint32_t>(Kind::Builder)) name = "System.Text.StringBuilder";
                else if (id == static_cast<uint32_t>(Kind::Decimal)) name = "System.Decimal";
                else if (id == static_cast<uint32_t>(Kind::DateTime)) name = "System.DateTime";
                else if (id == static_cast<uint32_t>(Kind::DateTimeOffset)) name = "System.DateTimeOffset";
                else if (id == static_cast<uint32_t>(Kind::DateOnly)) name = "System.DateOnly";
                else if (id == static_cast<uint32_t>(Kind::TimeOnly)) name = "System.TimeOnly";
                else if (id == static_cast<uint32_t>(Kind::TimeSpan)) name = "System.TimeSpan";
                else if (id == static_cast<uint32_t>(Kind::GuidValue)) name = "System.Guid";
                else if (id == static_cast<uint32_t>(Kind::RangeValue)) name = "System.Range";
                else if (id == static_cast<uint32_t>(Kind::BoxIntPtr)) name = "System.IntPtr";
                else if (id == static_cast<uint32_t>(Kind::BoxUIntPtr)) name = "System.UIntPtr";
                for (const auto& part : array_identities)
                    if (static_cast<uint32_t>(part.element_kind) == id)
                        name = part.name.substr(0, part.name.size() - 2);
                if (!name.empty()) {
                    uint32_t token = 0;
                    const auto& owner = plan.dependencies->core_definition(name, token);
                    require(&owner.image == &image && token, "incorrect core type token");
                    return {token};
                }
            }
            throw metadata::ParseError{5, 0, "unsupported reflected type token"};
        }
        case Action::Variable:
            return {parameter(concrete(first, Tag::Type)) != nullptr};
        case Action::VariableIndex: {
            const auto* p = parameter(concrete(first, Tag::Type));
            require(p, "generic variable index requires a type parameter");
            return {p->position};
        }
        case Action::Contains: {
            const auto id = concrete(first, Tag::Type);
            return {parameter(id) || definition(id) == id || runtime.open_constraints.count(id)};
        }
        case Action::DeclaringMethod: {
            const auto* p = parameter(wrapped(first));
            require(p, "declaring method requires a generic variable");
            auto& slot = output(second);
            if (p->declaring_type) {
                require(p->module == 2 && p->owner >> 24 == 6, "invalid declaring MethodDef");
                lookup.begin(runtime, *p);
                slot = {p->owner, Tag::Method};
            }
            return {};
        }
        case Action::BoxTable:
            if (runtime_type_id && first.tag == Tag::Type) {
                if (!first.bits) throw metadata::ParseError{6, 0, "System.NullReferenceException"};
                return {table_id(runtime_type_id)};
            }
            return {table_id(concrete(first, Tag::Box))};
        case Action::CanCompareBits:
        case Action::FieldBytes:
            require(comparison && comparison->size && comparison->read &&
                    (comparison->type == comparison->other || (cache_program && cache_program->value_hash)) &&
                    native_id(first) == comparison->type,
                    "unbound bitwise layout");
            if (action == Action::FieldBytes) return {comparison->size};
            // The binder has certified the complete primitive field layout.
            comparison->checked = true;
            return {1};
        case Action::MethodTableOf: return {table_id(method_owner(first).declaring_type)};
        case Action::DynamicMethod: case Action::Constructor:
        case Action::MethodDefinition: case Action::HasMethodArguments: {
            const auto id = method_handle_id(first);
            const auto token = method_definition(id);
            const auto& m = method_image().methods.at((token & mask) - 1);
            // The same MethodDef backs both the definition and its instantiations.
            if (action == Action::Constructor) return {m.name == ".ctor" || m.name == ".cctor"};
            if (action == Action::DynamicMethod) return {};
            if (action == Action::MethodDefinition)
                return {(m.calling_convention & 0x10) != 0 && !imported_method && !method_instance(id)};
            return {(m.calling_convention & 0x10) != 0};
        }
        case Action::StripMethod: {
            const auto id = method_handle_id(first);
            require(second.tag == Tag::Record && !second.bits, "invalid method definition output");
            auto& slot = at(second.address);
            require(concrete(slot, Tag::Method) == id, "mismatched method definition source");
            slot = {method_definition(id), Tag::Method};
            return {};
        }
        case Action::MethodStub: {
            const auto id = method_handle_id(first);
            require(id == declaration.owner && method_owner(first).declaring_type == wrapped(second) &&
                    args[2].tag == Tag::Record && !args[2].bits, "invalid method instantiation request");
            const auto array = at(args[2].address);
            require(concrete(array, Tag::Array) == mutable_array, "incorrect method argument array");
            return {table_id(construct(id, arguments(array))), Tag::Record};
        }
        case Action::Stub:
            require(concrete(second, Tag::Type) == method_owner(first).declaring_type,
                    "unbound method instantiation stub");
            return first;
        case Action::ParameterOwner: {
            const auto* p = parameter(native_id(first));
            require(p, "generic variable parent requires a type parameter");
            return {native_handle(p->declaring_type ? p->declaring_type : p->owner)};
        }
        case Action::Enclosing: {
            const auto id = native_id(first);
            require(!parameter(id), "type parameter requires its variable owner");
            const auto base = definition(id);
            // A literal nested TypeRef has no local Class record. Resolve
            // its actual TypeDef and read NestedClass from that same module.
            uint32_t scope = 0;
            uint32_t token = 0;
            if (const auto* ref = registered(id); ref && (ref->module || ref->framework)) {
                scope = ref->module ? ref->module : 1u;
                token = ref->metadata_owner;
            } else if (const auto name = plan.literal_type_names.find(id);
                       name != plan.literal_type_names.end() && std::get<0>(name->second).find('+') != std::string::npos) {
                require(plan.dependencies && plan.image, "missing nested type provider");
                token = plan.dependencies->framework_type(*plan.image, id, image, &scope);
            }
            if (scope) {
                const auto* declaring = module_image(scope);
                require(declaring && plan.image && plan.dependencies, "missing enclosing module");
                const metadata::PeView pe(declaring->bytes);
                const metadata::Tables tables(pe);
                const auto child = token & mask;
                require(token >> 24 == 2 && child && child <= tables.count(2), "invalid nested TypeDef");
                uint32_t parent = 0;
                for (uint32_t row = 1; row <= tables.count(41); ++row) {
                    if (tables.get(41, row, 0) != child) continue;
                    require(!parent, "ambiguous enclosing type");
                    parent = tables.get(41, row, 1);
                    require(parent && parent != child && parent <= tables.count(2), "invalid enclosing type");
                }
                if (!parent) {
                    require(!plan.literal_type_names.count(id), "missing external nested type");
                    return {};
                }
                const auto owner = 0x02000000u | parent;
                return {table_id(plan.dependencies->reflected_declaration(*plan.image, *declaring, owner))};
            }
            const auto item = plan.classes.find(base ? base : id);
            if (item != plan.classes.end()) return {table_id(item->second.enclosing)};
            return {};
        }
        case Action::Element:
            return {element(native_id(first))};
        case Action::Definition: {
            const auto id = definition(wrapped(first));
            require(id, "missing reflection generic definition");
            output(second) = type(id);
            return {};
        }
        case Action::ElementHandle: {
            const auto element_id = array_element(native_id(first));
            return {element_id ? table_id(element_id) : 0};
        }
        case Action::PublishType: {
            const auto id = native_id(first);
            if (runtime.exposed_types.size() >= 1024 && !runtime.exposed_types.count(id))
                throw metadata::ParseError{7, 0, "exposed type cache limit"};
            auto& slot = output(second);
            runtime.exposed_types.insert(id);
            slot = type(id);
            return {};
        }
        case Action::ConstructName: {
            require(second.bits == 1 && second.tag == Tag::Number, "unsupported type name flags");
            output(args[2]) = text(display_name(wrapped(first)));
            return {};
        }
        case Action::Satisfies: {
            const auto* p = parameter(wrapped(first));
            require(p && p->owner == rejected.owner && args[2].tag == Tag::Record && !args[2].address &&
                    (p->declaring_type ? wrapped(second) == p->declaring_type && method_handle_id(args[2]) == p->owner
                                       : wrapped(second) == p->owner && !args[2].bits) &&
                    p->position < rejected.arguments.size() && rejected.arguments[p->position] == wrapped(args[3]),
                    "unbound generic constraint check");
            // Use the validated declaration context of the failed load.
            // This also preserves substitution of dependent parameters.
            return {rejected.satisfied.at(p->position)};
        }
        case Action::Instantiate: {
            auto& result = output(args[3]);
            const auto head = wrapped(first);
            require(args[2].tag == Tag::Number && args[2].bits && args[2].bits <= 64,
                    "invalid generic handle count");
            std::vector<uint32_t> items;
            if (second.tag == Tag::Address) {
                require(args[2].bits == 1, "invalid single generic handle");
                items.push_back(native_id(reference(second)));
            } else {
                require(second.tag == Tag::PinnedHandles && second.bits == 1 &&
                        args[2].bits == handles.size(), "invalid pinned generic handle array");
                for (auto handle_bits : handles) items.push_back(native_id({handle_bits}));
            }
            result = type(construct(head, std::move(items)));
            return {};
        }
        case Action::Constraints:
        case Action::MethodInstantiation:
        case Action::Instantiation: {
            if (action != Action::Constraints)
                require(args[2].bits <= 1,
                        "invalid generic instantiation mode");
            auto& slot = output(second);
            std::vector<uint32_t> items;
            if (action == Action::MethodInstantiation) {
                const auto id = method_handle_id(first);
                if (imported_method) {
                    require(imported_method->origin == method_origin && id == imported_method->method->token,
                            "unexpected imported method handle");
                    for (const auto type : imported_method->method_arguments)
                        items.push_back(static_cast<uint32_t>(type.kind));
                } else if (method_origin) {
                    require(!(method_image().methods.at((id & mask) - 1).calling_convention & 0x10),
                            "foreign method definition parameters");
                } else {
                    const auto* instance = method_instance(id);
                    items = instance ? instance->arguments : open_parameters(id, true);
                }
            } else {
                const auto id = wrapped(first);
                items = action == Action::Constraints ? constraints(id) : instantiation(id);
            }
            if (!items.empty()) {
                if (arrays.size() >= 64) throw metadata::ParseError{7, 0, "generic argument array limit"};
                arrays.push_back(std::move(items));
                slot = {arrays.size(), Tag::Array};
            }
            return {};
        }
        case Action::Resource:
            return text(linked_resource(image, string(first)));
        case Action::AllocateDelegate:
            // InternalAlloc writes one pending object to a live caller slot.
            // It becomes a public heap delegate only after a successful QCall.
            require(factory && !allocated && native_id(first) == requested && plan.delegate_signatures.count(requested),
                    "invalid delegate allocation");
            output(second) = {requested, Tag::Delegate};
            allocated = true;
            return {};
        case Action::BindDelegate: {
            require(factory && allocated && !attempted && first.tag == Tag::Record && !first.bits &&
                    second.tag == Tag::Record && !second.bits && first.address != second.address &&
                    concrete(at(first.address), Tag::Delegate) == requested && args[2].tag == Tag::Record &&
                    args[2].bits == factory->method && wrapped(args[3]) == factory->declaring_type,
                    "invalid delegate binding handles");
            const auto target = at(second.address);
            const auto flags = args[4].bits;
            require((flags == 0x40 || flags == 0x44) && (!target.bits || target.tag == Tag::Target) &&
                    target.bits == factory->first, "invalid delegate binding flags or target");
            attempted = true;
            delegate_id = factory->bind(flags == 0x40);
            return {delegate_id != 0};
        }
        default: throw metadata::ParseError{5, 0, "unbound generic type service"};
        }
    }

    void event(const Method& method, const Instruction& ins, const Method& target, const char* kind) const {
        if (!trace) return;
        if (trace->size() >= (diagnostics ? 8192u : 2048u)) throw metadata::ParseError{7, 0, "generic query trace limit"};
        trace->push_back({&method, &ins, &target, kind});
    }

    Item equal_bytes(const Body& body, const Inputs& args, uint32_t depth) {
        require(comparison && comparison->checked && comparison->read && body.equality &&
                comparison->type == comparison->other && args[0].tag == Tag::BoxBytes &&
                args[1].tag == Tag::BoxBytes && args[0].bits == 1 && args[1].bits == 2 &&
                args[2].tag == Tag::Number && args[2].bits == comparison->size, "invalid boxed byte views");
        std::array<SpanOrderRegion, 2> regions{};
        for (uint32_t i = 0; i < regions.size(); ++i) {
            // The constrained receiver is a fresh box, distinct from the
            // existing argument. Neither address may escape this invocation.
            regions[i].storage = i + 1;
            regions[i].count = comparison->size;
            regions[i].read = [this, i](uint32_t index) { return comparison->read(i, index); };
        }
        auto& result = outcome.execution;
        uint64_t budget = options.budget - result.steps;
        const auto audit = [&](const Method& caller, const Instruction& site, const Method& callee, const char* kind) {
            event(caller, site, callee, kind);
        };
        try {
            const auto value = body.equality->equal_bytes(regions, budget, options.max_depth - depth, audit);
            result.steps = options.budget - budget;
            return {static_cast<uint32_t>(value)};
        } catch (...) {
            result.steps = options.budget - budget;
            throw;
        }
    }

    Item run(const Body& body, const Inputs& args, uint32_t depth) {
        if (depth > (display_receiver ? 24u : max_frames) || depth > options.max_depth)
            throw metadata::ParseError{7, 0, "generic query call depth"};
        auto& result = outcome.execution;
        const auto& method = *body.fn.method;
        if (options.on_enter) options.on_enter(options.user, method, depth);
        const auto base = static_cast<uint32_t>(slots.size());
        const auto locals = base + static_cast<uint32_t>(body.arguments.size());
        slots.insert(slots.end(), args.begin(), args.begin() + body.arguments.size());
        slots.resize(locals + body.locals.size());
        for (size_t i = 0; i < body.locals.size(); ++i)
            if (body.locals[i] == Group::Value) slots[locals + i].tag = Tag::Record;
        std::array<Item, query_stack> stack{};
        uint32_t top = 0;
        const auto push = [&](Item item) {
            require(top < method.max_stack, "generic query stack overflow");
            stack[top++] = item;
        };
        const auto pop = [&]() {
            require(top, "generic query stack underflow");
            return stack[--top];
        };
        for (uint32_t pc = 0;;) {
            const auto& ins = body.fn.code.at(pc);
            const auto& step = body.steps.at(pc);
            result.method = &method;
            result.il_offset = ins.il;
            if (result.steps >= options.budget) throw metadata::ParseError{7, 0, "generic query step limit"};
            ++result.steps;
            const auto id = ins.operand;
            bool jump = false;
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: push(at(base + id)); break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: push(at(locals + id)); break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: at(locals + id) = pop(); break;
            case 0x0f: push({base + id, Tag::Address}); break;
            case 0x10: at(base + id) = pop(); break;
            case 0x12: push({locals + id, Tag::Address}); break;
            case 0x14: push({}); break;
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c:
            case 0x1d: case 0x1e: case 0x1f: case 0x20: push({id}); break;
            case 0x25: { const auto value = pop(); push(value); push(value); break; }
            case 0x26: pop(); break;
            case 0x28: case 0x6f: case 0x73: {
                const auto& child = *step.call;
                const auto& target = *child.fn.method;
                const auto action = child.declaration->action;
                const auto ctor = ins.op == 0x73;
                Inputs inputs{};
                for (size_t n = child.arguments.size(); n > (ctor ? 1u : 0u); --n) inputs[n - 1] = pop();
                const auto storage = static_cast<uint32_t>(slots.size());
                if (ctor) {
                    if (value_owner(target.type)) {
                        slots.push_back({0, Tag::Record});
                        inputs[0] = {storage, Tag::Address};
                    } else if (target.type == runtime_cache) {
                        inputs[0] = {concrete(inputs[1], Tag::Type), Tag::Cache};
                    } else {
                        require(target.type == "System.ArgumentNullException" || target.type == "System.ArgumentException" ||
                                target.type == "System.InvalidOperationException", "unknown generic query constructor");
                        exception = target.type;
                        inputs[0] = {1, Tag::Exception};
                    }
                }
                if (ins.op == 0x6f) require(inputs[0].bits, "null internal type query receiver");
                Item returned;
                if (action == Action::Managed || action == Action::Diagnostic || action == Action::CacheIL ||
                    action == Action::EqualBytes) {
                    event(method, ins, target, "enter");
                    try {
                        if (action == Action::Diagnostic) {
                            require(diagnostics, "missing diagnostic graph");
                            returned = format_il(diagnostics->methods.at(target.token), inputs, depth + 1);
                        } else if (action == Action::EqualBytes) {
                            returned = equal_bytes(child, inputs, depth);
                        } else if (action == Action::CacheIL) {
                            require(cache_program, "missing generic method cache program");
                            returned = cache_call(target, inputs, depth + 1);
                        } else returned = run(child, inputs, depth + 1);
                    } catch (const LoadFailure&) {
                        slots.resize(storage);
                        event(method, ins, target, "unwind");
                        const auto& clauses = body.fn.handlers;
                        const auto handler = std::find_if(clauses.begin(), clauses.end(), [&](const Handler& clause) {
                            return clause.begin <= pc && pc < clause.end;
                        });
                        if (handler == clauses.end()) throw;
                        require(body.construct() && rejected.owner && (body.make_method() ?
                                (inputs[0].tag == Tag::Record && target.type == public_method_handle &&
                                 target.name == "GetStubIfNeeded") :
                                (inputs[0].tag == Tag::Address && target.type == type_handle &&
                                 target.name == "Instantiate")),
                                "invalid generic load exception edge");
                        top = 0;
                        push({rejected.owner, Tag::LoadFailure});
                        pc = handler->handler;
                        continue;
                    } catch (const metadata::ParseError&) {
                        event(method, ins, target, "unwind");
                        throw;
                    }
                    event(method, ins, target, "return");
                } else {
                    // The owner returned by the declaring QCall is a method
                    // table. Unprojected TypeDesc storage remains unsupported.
                    require(action != Action::Unsupported, "unsupported generic query branch");
                    if (action == Action::Instantiation || action == Action::MethodInstantiation)
                        require(inputs[2].bits == ((method.name == "GetInstantiationInternal" ||
                                method.name == "GetMethodInstantiationInternal") ? 1u : 0u),
                                "invalid generic instantiation mode");
                    event(method, ins, target, "service");
                    returned = service(action, inputs);
                }
                if (ctor) {
                    push(value_owner(target.type) ? at(storage) : inputs[0]);
                    slots.resize(storage);
                } else if (child.result != Group::Void) push(returned);
                break;
            }
            case 0x2a: {
                const auto returned = body.result == Group::Void ? Item{} : pop();
                require(!top, "unbalanced generic query return");
                slots.resize(base);
                return returned;
            }
            case 0xdd: case 0xde:
            case 0x2b: case 0x38: jump = true; break;
            case 0x2c: case 0x2d: case 0x39: case 0x3a:
                jump = (pop().bits != 0) == (ins.op == 0x2d || ins.op == 0x3a);
                break;
            case 0x32: {
                const auto right = pop().word();
                jump = (pop().word() ^ 0x80000000u) < (right ^ 0x80000000u);
                break;
            }
            case 0x2f: case 0x34: case 0x35: case 0x37: {
                const auto right = pop();
                const auto left = pop();
                if (ins.op == 0x2f) jump = static_cast<int32_t>(left.word()) >= static_cast<int32_t>(right.word());
                else if (ins.op == 0x34) jump = left.bits >= right.bits;
                else if (ins.op == 0x35) jump = left.bits > right.bits;
                else jump = left.bits < right.bits;
                break;
            }
            case 0x47: {
                const auto pointer = pop();
                const auto index = concrete(pointer, Tag::Utf8);
                require(index < heap_names.size(), "invalid metadata string ID");
                const auto raw = heap_names[index];
                require(pointer.address <= raw.size(), "out of bounds metadata byte");
                push({pointer.address == raw.size() ? 0u : static_cast<uint8_t>(raw[pointer.address])});
                break;
            }
            case 0x58: case 0x59: {
                const auto right = pop();
                auto left = pop();
                require(right.tag == Tag::Number, "invalid metadata displacement");
                if (left.tag == Tag::Utf8) {
                    require(ins.op == 0x58 && right.bits <= UINT32_MAX - left.address,
                            "invalid metadata address");
                    left.address += right.word();
                } else {
                    require(left.tag == Tag::Number, "invalid query arithmetic");
                    // Cache indices use Int32 addition. The byte scan uses native offsets.
                    if (ins.op == 0x58 && !body.byte_scan()) left.bits = left.word() + right.word();
                    else left.bits = ins.op == 0x58 ? left.bits + right.bits : left.bits - right.bits;
                }
                push(left);
                break;
            }
            case 0x69: push({pop().word()}); break;
            case 0xfe1a:
                require(body.construct() && rejected.owner, "invalid load rethrow");
                throw LoadFailure{};
            case 0xfe15: {
                const auto slot = pop();
                require(slot.bits == locals, "invalid method handle initializer");
                reference(slot) = {0, Tag::Record};
                break;
            }
            case 0x51: {
                const auto value = pop();
                string(value);
                displays.at(concrete(pop(), Tag::DisplaySlot)) = value;
                break;
            }
            case 0x54: {
                const auto size = pop();
                require(size.tag == Tag::Number && size.bits == handles.size(), "invalid generic handle count");
                reference(pop()) = size;
                break;
            }
            case 0x6e: case 0xe0: break;
            case 0x2e: case 0x33: case 0xfe01: case 0xfe03: {
                const auto right = pop().bits;
                const auto left = pop().bits;
                if (ins.op == 0x2e || ins.op == 0x33) jump = (left == right) == (ins.op == 0x2e);
                else push({ins.op == 0xfe01 ? left == right : left > right});
                break;
            }
            case 0x50: {
                const auto pointer = pop();
                if (pointer.tag == Tag::MethodsAddress)
                    push(method_members(concrete(pointer, Tag::MethodsAddress)));
                else if (pointer.tag == Tag::GCHandle)
                    push({runtime.types.at(concrete(pointer, Tag::GCHandle)).target, Tag::Cache});
                else if (pointer.tag == Tag::ExposedSlot) {
                    const auto exposed_id = concrete(pointer, Tag::ExposedSlot);
                    push(runtime.exposed_types.count(exposed_id) ? type(exposed_id) : Item{});
                } else push(reference(pointer));
                break;
            }
            case 0x5f: { const auto right = pop().bits; push({pop().bits & right}); break; }
            case 0x6a: case 0xd3: break; // the checked IntPtr and Int64 slots are both 64-bit
            case 0xd2: push({pop().bits & 255u}); break;
            case 0x72: push(text(step.text)); break;
            case 0x74: case 0x75: {
                const auto object = pop();
                require(step.cast != Step::Cast::Other, "unavailable method query cast");
                const bool matches = !object.bits || (step.cast == Step::Cast::Runtime && object.tag == Tag::Type) ||
                    (step.cast == Step::Cast::Cache && object.tag == Tag::Cache) ||
                    (step.cast == Step::Cast::Method && object.tag == Tag::Method);
                require(matches || ins.op == 0x75, "invalid generic query cast");
                push(matches ? object : Item{});
                break;
            }
            case 0x7a:
                require(pop().tag == Tag::Exception, "invalid generic query exception");
                if (!implicit_null_fault) event(method, ins, method, "throw");
                if (exception == "System.ArgumentException" && hresult == 0x80070057u)
                    throw metadata::ParseError{6, 0, "System.ArgumentException"};
                if (exception == "System.ArgumentNullException" && hresult == 0x80004003u)
                    throw metadata::ParseError{6, 0, "System.ArgumentNullException"};
                if (exception == "System.InvalidOperationException" && hresult == 0x80131509u)
                    throw metadata::ParseError{6, 0, "System.InvalidOperationException"};
                throw metadata::ParseError{5, 0, "unsupported query exception state"};
            case 0x7b: push(read(step.field->member, pop())); break;
            case 0x7c:
                if (step.field->member == Member::RawByte) {
                    const auto box = pop();
                    require(comparison && concrete(box, Tag::Box) == comparison->type &&
                            box.address && box.address <= 2, "invalid raw box address");
                    push({box.address, Tag::BoxBytes});
                } else if (step.field->member == Member::Display)
                    push({concrete(pop(), Tag::Cache), Tag::DisplaySlot});
                else if (step.field->member == Member::MethodCacheSlot)
                    push({concrete(pop(), Tag::Cache), Tag::MethodsAddress});
                else if (step.field->member == Member::Exposed) push({native_id(pop()), Tag::ExposedSlot});
                else push({concrete(pop(), Tag::Type), Tag::CacheSlot});
                break;
            case 0x7d: { const auto value = pop(); store(step.field->member, pop(), value); break; }
            case 0x7e: push(read(step.field->member, {})); break;
            case 0x8c:
                if (step.literal) {
                    const auto value = pop();
                    require(value.tag == Tag::Number && value.bits <= 64, "invalid generic argument count");
                    push({value.bits + 1, Tag::BoxedCount});
                    break;
                }
                // T is a validated reference type (RuntimeMethodInfo).
                require(top && (!stack[top - 1].bits || stack[top - 1].tag == Tag::Method),
                        "invalid method cache boxing");
                break;
            case 0x8d: {
                const auto size = pop();
                require(size.tag == Tag::Number && size.bits <= 64, "invalid generic vector length");
                if (step.literal == 3) {
                    require(objects.empty() && size.word() && body.validate_arguments(), "invalid diagnostic array");
                    objects.resize(size.word());
                    push({1, Tag::Objects});
                } else if (step.literal == 1) {
                    require(!mutable_array && arrays.size() < 64, "duplicate generic vector");
                    arrays.emplace_back(size.word());
                    mutable_array = static_cast<uint32_t>(arrays.size());
                    push({mutable_array, Tag::Array});
                } else {
                    require(step.literal == 2 && handles.empty(), "unsupported query vector");
                    handles.resize(size.word());
                    push({1, Tag::HandleArray});
                }
                break;
            }
            case 0x8e: {
                const auto array = pop();
                if (array.tag == Tag::Array) push({arguments(array).size()});
                else if (array.tag == Tag::HandleArray) push({handles.size()});
                else push({method_lists.at(concrete(array, Tag::MethodList)).size()});
                break;
            }
            case 0x8f: {
                const auto index = pop();
                require(index.bits == 0 && !handles.empty() && concrete(pop(), Tag::HandleArray) == 1,
                        "invalid pinned handle base");
                push({1, Tag::PinnedHandles});
                break;
            }
            case 0x9b: {
                const auto value = pop();
                const auto index = pop();
                require(concrete(pop(), Tag::HandleArray) == 1 && index.bits < handles.size() &&
                        !handles[index.word()], "invalid generic handle array write");
                native_id(value);
                handles[index.word()] = value.bits;
                break;
            }
            case 0xa2: {
                const auto value = pop();
                const auto index = pop();
                const auto array = pop();
                if (array.tag == Tag::Objects) {
                    require(body.validate_arguments() && index.bits < objects.size() &&
                            (value.tag == Tag::Text || value.tag == Tag::Type ||
                              (value.tag == Tag::Method && value.bits == rejected.owner)),
                            "invalid diagnostic argument");
                    objects[index.word()] = value.tag == Tag::Method ? Item{value.bits, Tag::MethodInfo} : value;
                    break;
                }
                require(concrete(array, Tag::Array) == mutable_array && mutable_array &&
                        index.bits < arrays[mutable_array - 1].size(), "invalid generic type array write");
                arrays[mutable_array - 1][index.word()] = concrete(value, Tag::Type);
                break;
            }
            case 0xa3: {
                const auto index = pop().word();
                const auto& list = method_lists.at(concrete(pop(), Tag::MethodList));
                require(index < list.size(), "invalid cached method index");
                push({list[index], Tag::Method});
                break;
            }
            case 0x9a: {
                const auto index = pop();
                const auto& items = arguments(pop());
                require(index.bits < items.size(), "invalid type argument index");
                push(type(items[index.word()]));
                break;
            }
            case 0xa5: {
                const auto object = pop();
                require(factory && (!object.bits || (object.tag == Tag::Delegate && object.bits == requested)),
                        "invalid generic delegate conversion");
                push(object);
                break;
            }
            case 0xd0: push({method.type == method_info ? requested : step.literal, Tag::Record}); break;
            default: throw metadata::ParseError{5, 0, "unsupported generic query execution"};
            }
            pc = jump ? ins.target : pc + 1;
        }
    }
};

}  // namespace generic_query
}  // namespace

#include "vm/typed/linked_member_search.inc"

struct LinkedTypeQuery::Graph {
    std::map<const generic_query::Declaration*, generic_query::Body> bodies;
    std::unique_ptr<member_search::Graph> search;
    generic_query::Body member_root;
    const generic_query::Body* root = nullptr;
    Entry entry;
    uint32_t nullable_owner = 0;
    uint32_t runtime_type_id = 0;
    size_t bytes = 0;

    std::unique_ptr<generic_query::DiagnosticProgram> diagnostics;
    std::unique_ptr<generic_query::MethodCacheProgram> cache;

    Graph(const Module& core, uint32_t declaration, Entry which) : entry(which) {
        if (LinkedTypeQuery::searches(which)) {
            search = std::make_unique<member_search::Graph>(core, declaration, bodies);
            member_root.fn.method = search->entry_method;
            member_root.fn.origin = &core.image;
            root = &member_root;
            bytes = search->bytes;
            return;
        }
        generic_query::Binding linker{{core, {}, {}}, bodies};
        root = &linker.root(declaration, which);
        if (which == Entry::TypeGetType)
            runtime_type_id = 0xf5000000u | (linker.type("System.RuntimeType") & mask);
        if (which == Entry::Arguments || which == Entry::ArgumentProperty || which == Entry::MetadataToken ||
            which == Entry::Namespace || which == Entry::Construct || which == Entry::ConstructMethod) {
            const auto found = linker.types.find("System.Nullable`1");
            require(found != linker.types.end(), "missing generic nullable owner");
            nullable_owner = found->second;
            linker.check_nullable_definition(nullable_owner);
        }
        if (which == Entry::Construct)
            diagnostics = std::make_unique<generic_query::DiagnosticProgram>(linker);
        if (which == Entry::ConstructMethod || which == Entry::ValueHash)
            cache = std::make_unique<generic_query::MethodCacheProgram>(linker, which == Entry::ValueHash);
        if (which == Entry::ConstructMethod)
            search = std::make_unique<member_search::Graph>(core, declaration, bodies);
        bytes = linker.total + (search ? search->bytes : 0);
    }
};

LinkedTypeQuery::LinkedTypeQuery(const Module& core, uint32_t declaration, Entry which)
    : graph_(std::make_shared<Graph>(core, declaration, which)) {}

LinkedTypeQuery::Entry LinkedTypeQuery::entry() const { return graph_->entry; }
const Image& LinkedTypeQuery::image() const { return *graph_->root->fn.origin; }
const Method& LinkedTypeQuery::target() const { return *graph_->root->fn.method; }
size_t LinkedTypeQuery::bytes() const { return graph_->bytes; }

LinkedTypeQuery::Result LinkedTypeQuery::boxed(const Plan& plan, Runtime& state, uint32_t type,
                                               Comparison* comparison, const std::u16string* cached,
                                               const interp::Options& options, Trace* trace) const {
    MethodStore scratch;
    generic_query::Runner runner{plan, image(), state, scratch, scratch.handles, options, trace, 0};
    if (trace) trace->clear();
    auto& result = runner.outcome.execution;
    result.method = &target();
    try {
        const bool hash = entry() == Entry::ValueHash;
        require(type && (comparison ? hash || entry() == Entry::ValueEquals : entry() == Entry::ValueDisplay),
                "invalid boxed value receiver");
        // The parent owns both roots. The address discriminator only selects
        // a checked byte view, it is never interpreted as a native pointer.
        generic_query::Inputs args{};
        args[0] = {type, generic_query::Tag::Box, 1};
        if (comparison) {
            require(!cached && comparison->type == type, "invalid comparison receiver");
            runner.comparison = comparison;
            generic_query::Item output;
            if (hash) {
                runner.cache_program = graph_->cache.get();
                output = runner.cache_il(graph_->cache->methods.at(target().token), args, 1);
                require(comparison->checked && output.tag == generic_query::Tag::Number && output.bits <= UINT32_MAX,
                        "invalid value hash result");
            } else {
                args[1] = {comparison->other, generic_query::Tag::Box, 2};
                output = runner.run(*graph_->root, args, 1);
                require(output.tag == generic_query::Tag::Number && output.bits < 2, "invalid equality result");
            }
            runner.outcome.value = output.word();
        } else {
            const auto saved = cached ? runner.text(*cached) : generic_query::Item{};
            if (cached) runner.displays.emplace(type, saved);
            const auto output = runner.run(*graph_->root, args, 1);
            const auto slot = runner.displays.find(type);
            require(slot != runner.displays.end() && slot->second.tag == generic_query::Tag::Text &&
                    slot->second.bits == output.bits && (!cached || output.bits == saved.bits),
                    "invalid RuntimeType display cache");
            runner.outcome.message = runner.string(output);
        }
        result.method = nullptr;
        result.il_offset = 0;
    } catch (const ir::Error& error) {
        result.status = error.status;
        result.image = &image();
        result.method = &image().methods.at((error.token & 0xffffffu) - 1);
        result.il_offset = error.il_offset;
        result.reason = error.reason;
    } catch (const metadata::ParseError& error) {
        result.status = error.status;
        result.image = &image();
        result.reason = error.reason;
    } catch (const StorageError& error) {
        result.status = error.status;
        result.image = &image();
        result.reason = error.reason;
    }
    return std::move(runner.outcome);
}

Type LinkedTypeQuery::result_type() const {
    if (field_single()) return {Kind::FieldInfo};
    if (field_list()) return {Kind::FieldInfoArray};
    if (property_search()) return member_query::property;
    if (searches()) return constructor() ? member_query::ctor : member_query::method;
    if (factory()) return {Kind::Delegate};
    if (constructs_method() || entry() == Entry::MethodDefinition) return {Kind::MethodInfo};
    if (entry() == Entry::Namespace || entry() == Entry::ValueDisplay) return {Kind::String};
    if (entry() == Entry::DeclaringMethod) return {Kind::ExceptionMethod};
    if (array()) return member_query::array(member_query::type);
    return {number() ? Kind::I32 : Kind::RuntimeType};
}

LinkedTypeQuery::Result LinkedTypeQuery::search(const Plan& plan, Runtime& state, const Search& request,
                                                const interp::Options& options, Trace* trace) const {
    // Search handles belong to the private loader. Its cache and method
    // identities cannot alias this invocation's constructed methods.
    MethodStore scratch;
    generic_query::Runner common{plan, image(), state, scratch, scratch.handles, options, trace, 0};
    auto& result = common.outcome.execution;
    result.method = &target();
    try {
        require(searches() && graph_->search, "unbound member search");
        member_search::Engine engine{*graph_->search, common, request, constructor()};
        if (field_list()) common.outcome.arguments = engine.execute_list(target(), search_flags());
        else common.outcome.value = engine.execute(target(), entry());
        result.method = nullptr;
        result.il_offset = 0;
    } catch (const metadata::ParseError& error) {
        result.status = error.status;
        result.image = &image();
        result.reason = error.reason;
    } catch (const StorageError& error) {
        result.status = error.status;
        result.image = &image();
        result.reason = error.reason;
    }
    return std::move(common.outcome);
}

uint32_t LinkedTypeQuery::delegate_argument(const Module& module, uint32_t spec) {
    const auto& tables = module.tables;
    require(spec >> 24 == 43 && (spec & mask) && (spec & mask) <= tables.count(43), "invalid delegate MethodSpec");
    const auto blob = tables.blob(tables.get(43, spec & mask, 1));
    Shape argument(module, blob);
    require(argument.take({0x0a,1}), "invalid delegate method arity");
    uint32_t token = 0;
    Signature signature;
    if (argument.take({0x12})) {
        if (argument.type_def(token) && argument.end() && module.classes.at(token).delegate) return token;
        if (!token && argument.type_ref(token) && argument.end() &&
            nongeneric_delegate_invocation(module, token, signature)) return token;
    } else if (argument.take({0x15,0x12})) {
        // Prefer the exact TypeSpec used by Invoke, casts and GC metadata.
        // A closed factory call may carry the only encoding of the type.
        const auto* bytes = module.image.bytes.data();
        for (uint32_t i = 1; i <= tables.count(27); ++i) {
            const auto candidate = tables.blob(tables.get(27, i, 0));
            if (candidate.size != blob.size - 2 ||
                !std::equal(bytes + candidate.offset, bytes + candidate.offset + candidate.size,
                            bytes + blob.offset + 2)) continue;
            require(!token, "ambiguous delegate TypeSpec");
            token = 0x1b000000u | i;
        }
        if (!token) token = embedded_delegate_key(module, blob.offset + 2, blob.offset + blob.size);
        if (token && declared_delegate_invocation(module, token, signature)) return token;
    }
    throw metadata::ParseError{5, 0, "unsupported delegate method argument"};
}

LinkedTypeQuery::Result LinkedTypeQuery::execute(const Plan& plan, Runtime& state, uint32_t argument,
                                                const interp::Options& options, Trace* trace,
                                                const Factory* binding,
                                                const std::vector<uint32_t>* type_arguments) const {
    MethodStore methods;
    return execute(plan, state, methods, argument, options, trace, binding, type_arguments);
}

LinkedTypeQuery::Result LinkedTypeQuery::execute(const Plan& plan, Runtime& state,
                                                MethodStore& catalog, uint32_t argument,
                                                const interp::Options& options, Trace* trace, const Factory* binding,
                                                const std::vector<uint32_t>* type_arguments,
                                                const MethodSource* source) const {
    auto& methods = catalog.handles;
    generic_query::Runner runner{plan, image(), state, catalog, methods, options, trace, graph_->nullable_owner,
                                 graph_->diagnostics.get(), graph_->cache.get(), source ? source->image : nullptr};
    runner.runtime_type_id = graph_->runtime_type_id;
    if (constructs_method()) {
        runner.diagnostics = graph_->search->diagnostics.get();
        runner.display_receiver = [&](const Method& caller, const Instruction& site, generic_query::Item value,
                                      uint32_t level) {
            return member_search::display_definition(*graph_->search, runner, caller, site, value, level);
        };
    }
    // Nullable.GetUnderlyingType has a historical implicit ArgumentNullException
    // edge. Other graphs record the physical throw before unwinding the frame.
    runner.implicit_null_fault = entry() == Entry::Underlying;
    if (trace) trace->clear();
    auto& result = runner.outcome.execution;
    const auto parameter_count = state.parameters.size();
    const auto open_count = state.open_constraints.size();
    const auto instance_count = state.instances.size();
    const auto method_count = methods.size();
    result.method = &target();
    try {
        if (type_arguments) {
            require(takes_types(), "unexpected generic type arguments");
            if (type_arguments->size() > 64) throw metadata::ParseError{7, 0, "generic argument limit"};
            // Validate incoming identities before GetGenericArgumentsInternal
            // can create unrelated slots with the same numeric index.
            for (const auto id : *type_arguments) {
                runner.parameter(id);
                if ((id & 0xfff00000u) == 0xf7500000u || (id & 0xfff00000u) == 0xf7600000u)
                    require(runner.registered(id), "stale constructed type argument");
            }
        }
        require(!source || (source->image && source->image != plan.image && method_receiver() &&
                (method_flag() || array()) && !binding && !type_arguments),
                "invalid external method query");
        generic_query::Inputs args{};
        if (factory()) {
            require(binding && binding->method && binding->declaring_type && binding->bind &&
                    (!generic_factory() || plan.delegate_signatures.count(argument)), "invalid method factory");
            runner.factory = binding;
            runner.requested = argument;
            args[0] = {binding->method, generic_query::Tag::MethodInfo};
            if (!generic_factory()) args[1] = generic_query::Runner::type(argument);
            if (takes_target()) args[generic_factory() ? 1 : 2] = {binding->first, generic_query::Tag::Target};
        } else {
            require(!binding && (!instance() || argument || entry() == Entry::TypeGetType),
                    "missing generic query receiver");
            if (entry() == Entry::TypeGetType) {
                args[0] = generic_query::Runner::type(argument);
            } else if (method_receiver()) {
                const auto token = runner.method_definition(argument);
                if (source) {
                    // Do not infer the namespace of a method from the high byte
                    // of a planner key. Only a verified external reference can
                    // select an imported MethodSpec, never a private handle or a
                    // local closed MethodInfo with the same RID.
                    const auto& method = source->image->methods.at((token & mask) - 1);
                    const metadata::PeView pe(source->image->bytes);
                    const metadata::Tables tables(pe);
                    const auto signature = metadata::read_method_signature(pe, tables, token);
                    require(method.name != ".ctor" && method.name != ".cctor" &&
                            !!signature.generic_arity == !!(method.calling_convention & 0x10),
                            "invalid foreign RuntimeMethodInfo");
                    if (source->key) {
                        const auto target = plan.methods.find(source->key);
                        require(target != plan.methods.end(), "missing imported MethodSpec");
                        const auto& fn = target->second;
                        require(fn.origin == source->image && fn.method == &method && fn.frame_map &&
                                (method.calling_convention == 0x30 || method.calling_convention == 0x10) &&
                                !fn.method_arguments.empty() && fn.method_arguments.size() <= 64 &&
                                fn.method_arguments.size() == signature.generic_arity, "invalid imported MethodSpec");
                        for (const auto type : fn.method_arguments)
                            require(type == Type{Kind::I32} || type == Type{Kind::String},
                                    "unsupported imported method argument");
                        runner.imported_method = &fn;
                    }
                } else if (constructs_method() || method_flag() || entry() == Entry::MethodDefinition) {
                    const auto formals = runner.open_parameters(token, true);
                    if (!formals.empty()) {
                        runner.lookup.begin(state, *runner.parameter(formals.front()));
                        if (constructs_method() && token == argument) {
                            const auto host = runner.parameter(formals.front())->declaring_type;
                            require(!plan.classes.at(host).generic, "generic method requires declaring type context");
                            runner.prepare_definition(token);
                        }
                    }
                }
                args[0] = {argument, generic_query::Tag::Method};
            } else {
                runner.parameter(argument);
                args[0] = generic_query::Runner::type(properties::identity(plan, argument));
            }
        }
        if (type_arguments) {
            runner.arrays.push_back(*type_arguments);
            for (auto& id : runner.arrays.back()) id = properties::identity(plan, id);
            args[1] = {runner.arrays.size(), generic_query::Tag::Array};
            if (constructs_type() && runner.definition(args[0].word()) == args[0].word())
                runner.prepare_definition(args[0].word());
        }
        const auto output = runner.run(*graph_->root, args, 1);
        if (factory()) {
            require(runner.delegate_id && output.tag == generic_query::Tag::Delegate && output.bits == argument,
                    "invalid public delegate result");
            runner.outcome.value = runner.delegate_id;
        } else if (entry() == Entry::Namespace) {
            if (output.bits) {
                runner.outcome.value = 1;
                runner.outcome.message = runner.string(output);
            }
        } else if (array()) {
            runner.outcome.arguments = runner.arguments(output);
        } else if (constructs_method() || entry() == Entry::MethodDefinition) {
            require(output.tag == generic_query::Tag::Method &&
                    runner.method_definition(output.word()) == runner.method_definition(argument) &&
                    (constructs_method() || output.word() == runner.method_definition(argument)),
                    "invalid reflected generic method result");
            runner.outcome.value = output.word();
        } else if (entry() == Entry::DeclaringMethod) {
            const auto* parameter = runner.parameter(argument);
            require(parameter && (parameter->declaring_type ?
                    output.tag == generic_query::Tag::Method && output.bits == parameter->owner : !output.bits),
                    "unexpected declaring method result");
            runner.outcome.value = output.word();
        } else if (entry() == Entry::MetadataToken) {
            require(output.tag == generic_query::Tag::Number && (output.bits & mask) &&
                    (output.bits >> 24 == 2 || output.bits >> 24 == 42), "invalid reflected type token");
            runner.outcome.value = output.word();
        } else {
            require(number() ? output.tag == generic_query::Tag::Number && output.bits < (boolean() ? 2u : 64u)
                             : (!output.bits || output.tag == generic_query::Tag::Type),
                    "invalid public query result");
            runner.outcome.value = output.word();
        }
        if (constructs_method()) runner.publish_cache();
        result.method = nullptr;
        result.il_offset = 0;
    } catch (const generic_query::Runner::LoadFailure&) {
        result.status = 6;
        runner.outcome.message = std::move(runner.rejected.message);
        result.image = &image();
        result.reason = constructs_method() ? "System.Security.VerificationException" : "System.TypeLoadException";
    } catch (const metadata::ParseError& error) {
        result.status = error.status;
        result.image = &image();
        result.reason = error.reason;
    } catch (const StorageError& error) {
        result.status = error.status;
        result.image = &image();
        result.reason = error.reason;
    }
    if (result.status) runner.lookup.rollback(state);
    // A successful QCall may still be followed by a failed managed return.
    // Remove only the newly appended group, never a prior MethodDef's slots.
    if (result.status && takes_types()) {
        methods.resize(method_count);
        while (state.open_constraints.size() > open_count) {
            const auto last = std::prev(state.open_constraints.end());
            state.types.erase(last->first);
            state.exposed_types.erase(last->first);
            state.open_constraints.erase(last);
        }
        while (state.instances.size() > instance_count)
            state.instances.erase(std::prev(state.instances.end()));
        while (state.parameters.size() > parameter_count) {
            const auto slot = generic_query::Runner::parameter_tag | static_cast<uint32_t>(state.parameters.size());
            state.types.erase(slot);
            state.exposed_types.erase(slot);
            state.parameter_lists.erase(state.parameters.back().owner);
            state.parameters.pop_back();
        }
    }
    if (result.status && method_receiver() && state.parameters.size() > parameter_count) {
        state.parameter_lists.erase(argument);
        state.parameters.resize(parameter_count);
    }
    return std::move(runner.outcome);
}
