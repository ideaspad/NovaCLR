#ifndef NOVACLR_PREPARE_RUNTIME_TYPE_H
#define NOVACLR_PREPARE_RUNTIME_TYPE_H

#include "call_plan.h"
#include "bcl/net10/core_bootstrap.h"

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace novaclr::bcl::net10 {
enum class Service : std::uint32_t;
}

namespace novaclr::types {
class LayoutTable;
}

namespace novaclr::prepare {

// Authenticated CoreLib projections for RuntimeType::get_Cache (0x06000850),
// RuntimeTypeHandle::ConstructName (0x06000749), RuntimeAssembly::get_FullName
// (0x060085d8), GC::<AllocateUninitializedArray>g__AllocateNewArrayWorker|77_0
// (0x06000615), GC::AllocateArray (0x06000607),
// Exception::GetMessageFromNativeResources (0x060005a4),
// RuntimeType::get_IsActualEnum (0x06000883),
// RuntimeType::get_IsActualInterface (0x06000884),
// RuntimeType::get_IsEnum (0x06000882),
// RuntimeType::IsValueTypeImpl (0x06000880),
// RuntimeType::GetAttributeFlagsImpl (0x060008c5),
// RuntimeType::get_IsGenericParameter (0x060008b7),
// RuntimeType::get_IsConstructedGenericType (0x06000887),
// RuntimeType::get_IsByRefLike (0x06000885),
// RuntimeType::get_IsUnmanagedFunctionPointer (0x0600089f),
// RuntimeType::GetBaseType (0x060008e0),
// RuntimeType::GetParentType (0x06000837),
// RuntimeTypeHandle::CanCastTo (0x0600074c),
// RuntimeTypeHandle::IsEquivalentTo (0x0600076d),
// RuntimeTypeHandle::ContainsGenericVariables (0x06000766),
// RuntimeTypeHandle::GetElementType (0x06000729),
// RuntimeTypeHandle::GetInstantiationPublic (0x06000754),
// RuntimeTypeHandle::IsVisible (0x06000747),
// RuntimeTypeHandle::GetDeclaringType (0x0600074f),
// RuntimeType::IsInstanceOfType (0x06000877),
// RuntimeHelpers::GetObjectValue (0x060080fb),
// RuntimeHelpers::Equals (0x06008109),
// RuntimeType::GetCorElementType (0x06000895),
// Enum::InternalGetCorElementType (0x060004cf),
// Enum::InternalGetUnderlyingType (0x060004d1), and
// Array::IsValueOfElementType (0x0600026e). Preserves original IL while keeping
// native fields, MethodTable/TypeHandle pointers, and QCall handle pointers opaque.
class RuntimeTypeView {
public:
    using Index = std::uint32_t;

    static RuntimeTypeView prove(types::InstantiationTable& table, types::LayoutTable& layouts,
                                 types::MethodId caller);
    std::optional<ir::ValueType> local(Index index) const;
    std::optional<ir::ManagedBinding> binding(ir::ManagedOp op, Index token, Index offset) const;
    std::optional<types::TypeId> constrained(Index token, Index offset) const;
    void lower(ir::CheckedMethod& method) const;
    static ir::Fact fold(const types::InstantiationTable& table, types::MethodId caller,
                         const ir::ManagedBinding& binding, Index count,
                         const ir::Fact* args = nullptr);

private:
    enum class Kind : std::uint8_t {
        None, Cache, ConstructName, AssemblyFullName, AllocateNewArray,
        ExceptionNativeMessage, IsActualEnum, IsActualInterface, ArrayValueOfElementType,
        CorElementType, EnumCorElementType, EnumUnderlyingType, IsEnum,
        IsGenericType, IsGenericTypeDefinition, GetFullName, GetNamespace,
        GetAttributes, IsValueType, IsGenericParameter, CanCastTo, IsEquivalentTo,
        IsConstructedGenericType, IsByRefLike, GetBaseType, GetParentType,
        IsUnmanagedFunctionPointer, ContainsGenericVariables, GetElementType,
        GetInstantiationPublic, IsVisible, GetDeclaringType, IsInstanceOfType,
        GetObjectValue, RuntimeHelpersEquals
    };
    struct Use {
        ir::ManagedOp op;
        Index token;
        ir::ManagedBinding binding;
    };
    Kind kind_ = Kind::None;
    ir::ValueType runtime_type_{};
    ir::ValueType type_val_{};
    ir::ValueType handle_ref_{};
    ir::ValueType string_ref_{};
    ir::ValueType qcall_handle_{};
    ir::ValueType string_handle_{};
    std::map<Index, ir::ValueType> locals_;
    std::map<Index, Use> uses_;
    std::map<Index, std::pair<Index, types::TypeId>> constrained_;
};

types::TypeId prepare_type_handle(types::InstantiationTable& table, types::LayoutTable& layouts,
                                  ir::ValueType result);
void validate_type_consumers(const CallPlan& plan, const PlannedMethod& method);
bool is_runtime_type_service(bcl::net10::Service op) noexcept;
bool valid_runtime_type_site(const types::InstantiationTable& table, types::MethodId caller,
                             const ir::ManagedSite& site);
bool valid_array_element_cor_type_site(const types::InstantiationTable& table, types::MethodId caller,
                                       const ir::ManagedSite& site);
void prepare_type_identity(types::InstantiationTable& table, types::LayoutTable& layouts);
bcl::RuntimeTypeCacheIdentity prepare_type_cache_identity(types::InstantiationTable& table,
                                                          types::LayoutTable& layouts);
// Format represented type according to System.TypeNameFormatFlags (0 = FormatBasic,
// 1 = FormatNamespace, 3 = FormatNamespace | FormatFullInst including closed generics).
std::vector<std::uint16_t> format_runtime_type_name(const types::InstantiationTable& table,
                                                    types::TypeId represented,
                                                    std::uint32_t format_flags);
// Format outermost enclosing TypeDef namespace (UTF-16) for System.Type.Namespace.
// Returns std::nullopt for function pointers, generic parameters, or global/empty namespaces.
std::optional<std::vector<std::uint16_t>> format_runtime_type_namespace(
    const types::InstantiationTable& table, types::TypeId represented);
// Format resident assembly identity matching .NET 10.0.14 RuntimeAssembly.FullName.
std::vector<std::uint16_t> format_runtime_assembly_full_name(const types::InstantiationTable& table,
                                                             std::uint32_t image);
// Format System.Exception.GetMessageFromNativeResources(ExceptionMessageKind) matching .NET 10.0.14.
std::vector<std::uint16_t> format_exception_native_message(std::uint32_t kind);
// RuntimeType TypeHandle / MethodTable read-only classification helpers (zero allocation).
types::TypeId runtime_type_root_element(const types::InstantiationTable& table,
                                        types::TypeId represented);
bool runtime_type_is_function_pointer(const types::InstantiationTable& table,
                                      types::TypeId represented);
bool runtime_type_has_instantiation(const types::InstantiationTable& table,
                                    types::TypeId represented);
bool runtime_type_is_generic_type_definition(const types::InstantiationTable& table,
                                             types::TypeId represented);
bool runtime_type_contains_generic_parameters(const types::InstantiationTable& table,
                                              types::TypeId represented);
bool runtime_type_is_full_name_roundtrip_compatible(const types::InstantiationTable& table,
                                                    types::TypeId represented);
std::uint32_t runtime_type_outer_metadata_token(const types::InstantiationTable& table,
                                                types::TypeId represented);
// Authenticated .NET 10.0.14 CoreLib body matchers for Namespace / FullName / IsGenericType*.
bool matches_runtime_type_get_namespace_body(const types::InstantiationTable& table,
                                             types::MethodId caller);
bool matches_runtime_type_get_full_name_body(const types::InstantiationTable& table,
                                             types::MethodId caller);
bool matches_runtime_type_is_full_name_roundtrip_body(const types::InstantiationTable& table,
                                                      types::MethodId caller);
bool matches_runtime_type_is_generic_type_body(const types::InstantiationTable& table,
                                               types::MethodId caller);
bool matches_runtime_type_is_generic_type_definition_body(const types::InstantiationTable& table,
                                                          types::MethodId caller);
bool runtime_type_is_type_desc(const types::InstantiationTable& table, types::TypeId represented);
bool runtime_type_parent_is_enum(const types::InstantiationTable& table, types::TypeId represented);
bool runtime_type_is_interface(const types::InstantiationTable& table, types::TypeId represented);
std::uint8_t runtime_type_cor_element_type(const types::InstantiationTable& table,
                                           types::TypeId represented);
std::uint8_t runtime_type_primitive_cor_element_type(const types::InstantiationTable& table,
                                                     types::TypeId represented);
bool runtime_type_is_subclass_of(types::InstantiationTable& table,
                                 types::TypeId sub, types::TypeId base);
std::uint32_t runtime_type_attributes(const types::InstantiationTable& table,
                                      types::TypeId represented);
bool runtime_type_is_value_type(const types::InstantiationTable& table,
                                types::TypeId represented);
bool runtime_type_is_generic_variable(const types::InstantiationTable& table,
                                      types::TypeId represented);
bool runtime_type_is_constructed_generic_type(const types::InstantiationTable& table,
                                              types::TypeId represented);
bool runtime_type_is_byref_like(const types::InstantiationTable& table,
                                types::TypeId represented);
bool runtime_type_is_unmanaged_function_pointer(const types::InstantiationTable& table,
                                                types::TypeId represented);
types::TypeId runtime_type_parent_type_id(types::InstantiationTable& table,
                                          types::TypeId represented);
types::TypeId runtime_type_element_type_id(const types::InstantiationTable& table,
                                           types::TypeId represented);
bool runtime_type_can_cast_to(types::InstantiationTable& table,
                              types::TypeId from, types::TypeId to);
bool runtime_type_is_visible(const types::InstantiationTable& table,
                             types::TypeId represented);
types::TypeId runtime_type_declaring_type_id(types::InstantiationTable& table,
                                             types::TypeId represented);
bool runtime_object_is_true_primitive(const types::InstantiationTable& table,
                                      types::TypeId type);
// Map closed SZArray element TypeId to .NET 10.0.14 System.Reflection.CorElementType byte.
std::uint8_t array_element_cor_type(types::InstantiationTable& table, types::LayoutTable& layouts,
                                    types::TypeId element);
void prepare_type_token(types::InstantiationTable& table, types::LayoutTable& layouts,
                        CallPlan& plan, types::MethodId caller, const ir::ManagedSite& site);
void verify_runtime_field(types::InstantiationTable& table, types::FieldId field);
void validate_type_token(const CallPlan& plan, types::MethodId caller, const ir::ManagedSite& site);

}  // namespace novaclr::prepare

#endif
