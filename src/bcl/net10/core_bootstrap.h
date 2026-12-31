#ifndef NOVACLR_BCL_NET10_CORE_BOOTSTRAP_H
#define NOVACLR_BCL_NET10_CORE_BOOTSTRAP_H

#include "types/instantiation.h"

#include <array>
#include <cstdint>
#include <string_view>

namespace novaclr::bcl {

// Read-only prefix fields. Caller authorization, lifetime, and write
// restrictions are independently checked by preparation and the VM.
enum class StringField : std::uint8_t { None, Length, FirstChar };

enum class CoreType : std::uint8_t {
    Object, ValueType, Enum, Array, Int32, IntPtr, String, Exception,
    SystemException, ArithmeticException, OverflowException, DivideByZeroException,
    NullReferenceException, IndexOutOfRangeException, ArrayTypeMismatchException,
    InvalidCastException, TypeInitializationException, SynchronizationLockException, Count
};

// Nominal identity only. The caller validates physical layout against
// the same instantiation scope before materializing a handle or a mirror.
struct RuntimeTypeIdentity {
    types::TypeId runtime;
    types::TypeId handle;
    types::TypeId assembly;
    types::FieldId referent;
    types::FieldId keepalive;
    types::FieldId cache;
    types::FieldId native_type;
    types::FieldId native_assembly;
};

// Nominal identity for the private RuntimeTypeCache mirror and IntPtr::Zero.
// The caller validates physical layouts before allocating or reading fields.
struct RuntimeTypeCacheIdentity {
    types::TypeId cache;
    types::FieldId runtime_type;
    types::FieldId name;
    types::FieldId full_name;
    types::FieldId to_string;
    types::FieldId name_space;
    types::FieldId is_global;
    types::FieldId intptr_zero;
};

// Applies only to implicit VM throws. No permission to replace managed .ctors.
struct ExceptionSeed {
    types::FieldId hresult_field;
    types::FieldId xcode_field;
    std::uint32_t hresult;
    std::uint32_t xcode;
};

// Only for the VM transition that wraps a failed type initializer. This
// token set does not authorize replacing newobj, constructors, or getters.
struct InitializationFailureSeed {
    types::TypeId type;
    ExceptionSeed exception;
    types::FieldId type_name_field;
    types::FieldId inner_exception_field;
};

// Immutable declaration facts. IDs are meaningful only in the instantiation
// table used for construction. No allocation of managed objects or .cctor calls.
class CoreBootstrap {
public:
    explicit CoreBootstrap(types::InstantiationTable& instances);
    types::TypeId type(CoreType kind) const;
    types::MethodId object_constructor() const noexcept { return constructor_; }
    types::FieldId empty_string_field() const noexcept { return empty_string_; }
    static RuntimeTypeIdentity runtime_identity(types::InstantiationTable& instances);
    static RuntimeTypeCacheIdentity runtime_type_cache_identity(types::InstantiationTable& instances);
    static StringField string_field(const types::InstantiationTable& instances, types::FieldId field);
    // Authorizes only the closed, non-escaping read in the verified getter.
    static bool is_string_index(const types::InstantiationTable& instances,
                                types::MethodId caller, types::FieldId field, std::uint32_t offset);
    static bool is_empty_string_field(const types::InstantiationTable& instances, types::FieldId field);
    // VM fault names are relative to System, including nested namespaces.
    types::TypeId implicit_exception_type(std::string_view name) const;
    ExceptionSeed exception(types::TypeId type) const;
    InitializationFailureSeed initialization_failure() const;

private:
    std::array<types::TypeId, static_cast<unsigned>(CoreType::Count)> types_{};
    types::MethodId constructor_{};
    types::FieldId empty_string_{};
    types::FieldId hresult_{};
    types::FieldId xcode_{};
    types::FieldId type_name_{};
    types::FieldId inner_exception_{};
};

}  // namespace novaclr::bcl

#endif
