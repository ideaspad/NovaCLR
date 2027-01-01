#ifndef NOVACLR_BCL_NET10_SERVICE_CATALOG_H
#define NOVACLR_BCL_NET10_SERVICE_CATALOG_H

#include "types/binding.h"

#include <cstdint>

namespace novaclr::ir { struct ManagedSite; struct ManagedBinding; struct CheckedMethod; }
namespace novaclr::types { class InstantiationTable; }

namespace novaclr::bcl::net10 {

// Shared by preparation and execution for this scalar-only target profile.
inline constexpr bool vector_accelerated = false;
// This profile exposes no x86 instruction family to managed code. The host
// CPU's ISA extensions are not a grant to execute a managed intrinsic.
inline constexpr bool x86_intrinsics_supported = false;

// A description for the verifier, never a callable address. Managed means
// continue ordinary IL verification, not permission to enter the method.
enum class Service : std::uint32_t {
    Managed, ArrayData, AddInt32, AddNativeInt, AddNativeUInt, ReinterpretByRef,
    AddBytesNativeInt, AddBytesNativeUInt, SameAddress, ByteDistance,
    ContainsReferences, VectorAcceleration, ContainsGcPointers, BorrowSlot,
    PollGc, Collect, AllocateClone,
    // Facts about a verified ldtoken / GetTypeFromHandle / get_IsValueType
    // chain only. The standalone methods keep their managed bodies.
    TypeFromHandle, TypeIsValue,
    ArrayTypeView, ArraySameType, ArrayIsVector, ArrayContainsReferences, ArrayComponentSize,
    ArrayRawView, ArrayLength, ArrayPayload, ArrayMultiDimensionalRank,
    ReadUnaligned, WriteUnaligned, MoveBytes, MoveReferences, AddressAlignment,
    MonitorEnter, MonitorExit,
    // The first two authorize declarations only. The verified complete
    // comparison consumes one array owner and a closed array TypeId.
    ObjectGetType, TypeInequality, ArrayTypeMismatch,
    RunClassConstructor, FastAllocateString, StringFill, TypeEquality, ArrayDifferentType,
    ArrayAssignmentQuery, InlineElement, InlineBorrow,
    // A non-returning refusal at a reviewed terminal import. Never route
    // an embedded host to a native termination API.
    RefuseFailFast, BitwiseEquatable, ManifestResource, GetAssemblyIfExists,
    // Reachable only from the closed, independently checked locale wrappers.
    WindowsLocaleName, WindowsLocaleInt, WindowsLocaleString, WindowsLanguageSize, WindowsLanguageData,
    MathTanh, MathSqrt, FieldSpanData, FieldSpanCast, InitializeArrayData, RvaFieldAddress,
    ArgIteratorInit, ArgIteratorNext, ArgIteratorNextType,
    AtomicExchange, AtomicCompareExchange, AtomicExchangeAdd, AtomicBarrier,
    ExchangeObject, CompareExchangeObject, IsNullLocation, VolatileBorrow, VolatileView, VolatileResult,
    X86IsSupported,
    // Only the adjacent private-layout operations inside Object.GetType.
    TypeReceiver, ResolveRuntimeType,
    // Authorized only by the complete MemberwiseClone and raw-size bodies.
    CloneHandle, CloneData, CloneDescriptor, CloneBaseSize, CloneArray, CloneLength, CloneStride,
    TryIdentityHash, IdentityHashBorrow, IdentityHash,
    SpanCovariance,
    MakeUnaryType, TypeAssignable, ActivateGeneric,
    ExactArrayIdentity,
    // Declarations only. Activation and opaque targets require a separate proof.
    DelegateMulticastInvoke, DelegateInvokeMethod, InternalAllocNoChecks, InternalAllocFast,
    AtomicReferenceView, StageZeroWindow, RvaFieldData, NullLocation,
    ClearBytes, AtomicIntegerView, WindowsThreadId,
    MetadataView, MetadataFlags, TypeEquivalent, WindowsTickCount64,
    DelegateMulticastSlow, DelegateEqualHandles, DelegateHandle, DelegateTypeView, DelegateCast, PrimitiveElement,
    RawObjectView, RawObjectData, EnumIntegerView, ReadonlyBytes,
    // Authenticated exclusively by prepare::RuntimeTypeView / valid_runtime_type_site.
    RuntimeTypeCachePresent, RuntimeTypeCacheView, RuntimeTypeCacheResolve, RuntimeTypeCacheCast,
    TypeHandleBorrow, StringSlotBorrow, ConstructTypeName,
    AssemblyHandleBorrow, AssemblyFullName,
    ArrayTypeHandleView, ArraySlotBorrow, AllocateNewArray,
    ExceptionNativeMessage,
    RuntimeTypeNativeHandle, RuntimeTypeIsTypeDesc, RuntimeTypeAsTable,
    RuntimeTypeParentEnumTag, RuntimeTypeEnumHandle, RuntimeTypeEnumTable,
    RuntimeTypeIsInterface,
    RuntimeTypeCorElementType, RuntimeTypePrimitiveCorElementType,
    RuntimeTypeIsSubclassOf,
    ArrayElementCorType, ArrayElementTableView, ArrayElementTypeId, ObjectTypeId,
    // Authenticated exclusively by prepare::PinnedStringView / valid_pinned_string_site.
    StringTerminatedView, PinnedArrayView, CopyBlockUnaligned,
    MathIntrinsic, ArrayByteSlice, ReinterpretValue, SkipInit,
    BitCastIdentityView, BitCastIdentity, BoxValue, ProbabilisticCharSearch,
    ReadonlyByteWiden,
    BoxedPrimitiveData, BoxedPrimitiveView, ArrayElementReinterpret, ArrayPrimitiveAssignmentQuery,
    ArrayGetValueQuery, BoxArrayElement, TypeIsPrimitive,
    RuntimeTypeHasInstantiation, RuntimeTypeIsGenericTypeDefinition,
    RuntimeTypeFullNameRoundtripCompatible,
    RuntimeTypeRootView, RuntimeTypeIsFunctionPointer,
    RuntimeTypeNamespaceSkipNested, RuntimeTypeMetadataToken,
    RuntimeTypeNamespace, RuntimeTypeNamespaceString,
    RuntimeTypeHandleChecked,
    // Authenticated exclusively by prepare::StackStructView / valid_stack_struct_view_site.
    StructFieldTailView,
    IdentityByRef,
    // Authenticated exclusively by prepare::RuntimeTypeView / valid_runtime_type_site (W12-2).
    RuntimeTypeAttributes,
    RuntimeTypeIsValueType,
    RuntimeTypeIsGenericVariable,
    RuntimeTypeCanCastTo,
    RuntimeTypeRefBorrow,
    RuntimeTypeIsEquivalentTo,
    RuntimeTypeIsConstructedGenericType,
    RuntimeTypeIsByRefLike,
    RuntimeTypeParentTypeId,
    RuntimeTypeFromParentId,
    RuntimeTypeIsUnmanagedFunctionPointer,
    RuntimeTypeHandleToType,
    RuntimeTypeContainsGenericVariables,
    RuntimeTypeElementTypeId,
    RuntimeTypeFromElementId,
    // W12-3: Unsafe::Subtract<T>(ref T, int/nint/nuint) & Unsafe::IsAddress{Less,Greater}Than<T>.
    SubtractByRefInt32,
    SubtractByRefNativeInt,
    SubtractByRefNativeUInt,
    AddressLessThan,
    AddressGreaterThan,
    // W13 Track A2 (ADR-0033): Core Vector64/Vector128 pure-software leaves.
    SimdLaneGet,
    SimdLaneSet,
    SimdHalfSet,
    SimdBitwise64,
    SimdVectorCast,
    // W13-A3 (ADR-0033): Exact-IL authenticated Matrix3x2/Matrix4x4 <-> Impl ref views.
    MatrixImplView,
    MatrixReadonlyBorrow,
    MatrixReadonlyImplView,
    // W14-1 (Tier-A1): Math/MathF::SinCos and Double/Single::ConvertToIntegerNative<primitive_int>.
    MathSinCos,
    FloatToIntegerNative,
    // W14-2: Exact-IL authenticated Guid::EqualsCore readonly views, same-root
    // Unsafe::ByteOffset, immediate-read MemoryMarshal::GetReference(ROS<T>),
    // and immediate-read MemoryMarshal::GetArrayDataReference(Array).
    GuidReadonlyView,
    GuidReadonlyIntView,
    GuidReadonlyAddInt,
    SameRootByteOffset,
    ReadonlySpanGetReference,
    ArrayRawDataReference,
    // W14-3 (A3-RuntimeType-Helpers): Closed read-only RuntimeType queries + RuntimeHelpers::{GetObjectValue,Equals}.
    RuntimeTypeArraySlotBorrow,
    RuntimeTypeGetInstantiation,
    RuntimeTypeIsVisible,
    RuntimeTypeDeclaringTypeId,
    RuntimeTypeFromDeclaringId,
    RuntimeTypeHandlePointerView,
    RuntimeTypeIsInstanceOf,
    ObjectTableView,
    ObjectIsValueType,
    ObjectIsPrimitive,
    TypeIdIsValueType,
    RuntimeHelpersContentEquals
};

bool matches_bitwise_query(const types::BindingScope& scope, types::Definition method);
bool matches_skip_init(const types::BindingScope& scope, types::Definition method);

enum class MetadataMember { Other, View, Flags, HasEquivalence, Compare, Import, Primitive };
MetadataMember metadata_member(const types::BindingScope& scope, types::Definition member);
bool metadata_site(const types::InstantiationTable& table, std::uint32_t caller,
                   const ir::ManagedSite& site);

// Constructed by prepare from the current use and capability snapshot.
// Granting the same operation at another call site requires a new proof.
struct ServiceGrant {
    Service operation = Service::Managed;
    std::uint32_t consumer = 0;  // Verified consumer MethodDef for fused layout queries.
};

// Resolve to the defining image first. Only the authenticated CoreLib in
// this scope is privileged. Default authorization is limited to collection
// and the checked arithmetic, array, address and type services listed below.
Service classify_service(const types::BindingScope& scope, types::Definition method);
Service classify_service(const types::BindingScope& scope, types::Definition method, ServiceGrant grant);
Service classify_service_at(const types::BindingScope& scope, types::Definition caller,
                            types::Definition method);
Service classify_planned_service(const types::BindingScope& scope, types::Definition caller,
                                 types::Definition method, std::uint32_t offset, std::uint32_t& remaining);
void reserve_restricted_site(const types::InstantiationTable& table, std::uint32_t caller,
                             const ir::ManagedSite& site, std::uint32_t& remaining);

Service object_type_operation(const types::BindingScope& scope, types::Definition caller,
                              types::Definition method, std::uint32_t offset);

namespace detail {
// Structural evidence only. An untrusted image can have the same layout.
// These are FieldDef tokens in the supplied tables, never offsets on a VM object.
struct MethodTableFields {
    std::uint32_t component_size = 0;
    std::uint32_t flags = 0;
    std::uint32_t base_size = 0;
};
MethodTableFields inspect_method_table(const metadata::CliTables& tables, std::uint32_t owner);
}  // namespace detail

// Match a pinned metadata declaration, not its uses. The projection pass
// must prove the entire non-escaping use chain before emitting these services.
bool matches_array_projection(const types::BindingScope& scope, types::Definition member,
                              Service expected);
bool matches_array_identity(const types::BindingScope& scope, types::Definition caller,
                            types::Definition method);
bool atomic_object_wrapper(const types::BindingScope& scope, types::Definition caller, bool compare);
bool atomic_integer_wrapper(const types::BindingScope& scope, types::Definition caller);
bool matches_inline_projection(const types::BindingScope& scope, types::Definition method, Service expected);
bool matches_string_constructor(const types::BindingScope& scope, types::Definition method,
                                bool factory);
bool matches_array_string_constructor(const types::BindingScope& scope, types::Definition method, bool factory);
bool matches_managed_string_constructor(const types::BindingScope& scope, types::Definition method, bool factory);
bool matches_string_allocator(const types::BindingScope& scope, types::Definition method);
bool has_writable_reinterpret_grant(const types::BindingScope& scope, types::Definition caller);
bool volatile_readonly_receiver(const types::BindingScope& scope, types::Definition method);
bool is_volatile_wrapper(const types::BindingScope& scope, types::Definition method);

// Whether the operation has a non-collecting execution handler. The VM
// handles Collect separately after publishing its roots and validating it.
bool supports_service(Service operation) noexcept;

// Certify a null managed address in the signature-only borrow pass.
// Storage, escape and later consumers still require whole-plan validation.
bool null_location_source(const types::InstantiationTable& table, std::uint32_t caller,
                          const ir::ManagedBinding& binding, std::uint32_t offset,
                          std::uint32_t& remaining);

// Recheck the emitted caller, physical declaration and closed projection.
// Other operations retain their respective validators.
void validate_restricted_site(const types::InstantiationTable& table, std::uint32_t caller,
                              const ir::ManagedSite& site,
                              const ir::CheckedMethod* checked = nullptr);
void validate_restricted_method(const types::InstantiationTable& table, std::uint32_t caller,
                                types::Definition caller_definition,
                                const ir::CheckedMethod& checked);

bool valid_boxed_primitive_site(const types::InstantiationTable& table, std::uint32_t caller,
                                const ir::ManagedSite& site,
                                const ir::CheckedMethod* checked = nullptr);
bool valid_array_element_reinterpret_site(const types::InstantiationTable& table, std::uint32_t caller,
                                          const ir::ManagedSite& site,
                                          const ir::CheckedMethod* checked = nullptr);
bool valid_primitive_assignment_site(const types::InstantiationTable& table, std::uint32_t caller,
                                     const ir::ManagedSite& site);
bool valid_array_get_value_site(const types::InstantiationTable& table, std::uint32_t caller,
                                const ir::ManagedSite& site,
                                const ir::CheckedMethod* checked = nullptr);

void validate_collection(std::int32_t generation, std::int32_t mode, std::uint32_t low_memory_pressure);

}  // namespace novaclr::bcl::net10

#endif
