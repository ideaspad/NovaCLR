#ifndef NOVACLR_BCL_NET10_SPAN_ADDRESS_OPS_H
#define NOVACLR_BCL_NET10_SPAN_ADDRESS_OPS_H

#include "bcl/net10/service_catalog.h"

#include <cstdint>

namespace novaclr::ir {
struct CheckedMethod;
struct ManagedBinding;
struct ManagedSite;
}

namespace novaclr::types {
class InstantiationTable;
class LayoutTable;
}

namespace novaclr::bcl::net10 {

constexpr bool is_guid_view_service(Service service) noexcept {
    return service == Service::GuidReadonlyView ||
           service == Service::GuidReadonlyIntView ||
           service == Service::GuidReadonlyAddInt;
}

// True iff def / method_id is the exact-IL-authenticated .NET 10.0.14 CoreLib
// System.Guid::EqualsCore(in Guid, in Guid) helper (11 plain SequentialLayout
// fields totaling 16 bytes, zero refs/fnptrs/borrows, no ClassLayout).
bool is_guid_equals_core(const types::BindingScope& scope, types::Definition def);
bool is_guid_equals_core(const types::InstantiationTable& table, std::uint32_t method_id);

// Verify System.Guid plain 16-byte SequentialLayout across Win-x64 {8,8} and Wasm32 {4,8}.
bool valid_guid_layout(types::InstantiationTable& table, types::LayoutTable& layouts,
                       std::uint32_t guid_type);

// Bind Guid::_a FieldAddress (IL_0024, IL_0030) inside Guid::EqualsCore to
// Service::GuidReadonlyView (producing a 16-byte read-only int32 view).
Service bind_guid_view_field(types::InstantiationTable& table, types::LayoutTable& layouts,
                             std::uint32_t caller, ir::ManagedBinding& binding,
                             std::uint32_t offset, std::uint32_t* remaining = nullptr);

// Bind Unsafe::AsRef<int> (IL_0029, IL_0035) and Unsafe::Add<int> (IL_0043..006f)
// inside Guid::EqualsCore while preserving readonly_byref = true throughout.
Service bind_guid_view_call(types::InstantiationTable& table, types::LayoutTable& layouts,
                            std::uint32_t caller, ir::ManagedBinding& binding,
                            std::uint32_t offset, std::uint32_t* remaining = nullptr);

// Pure-const complete CheckedMethod body verification for System.Guid::EqualsCore.
// Rejects instruction substitution, injected writes, stripped readonly_byref,
// altered service bindings, or unreferenced tampered sites.
bool valid_guid_equals_body(const types::InstantiationTable& table, std::uint32_t caller,
                            types::Definition caller_definition,
                            const ir::CheckedMethod& checked);

// Pure-const publication & driver-compilation authenticator for all three
// Guid::EqualsCore services. When `checked` is supplied, also enforces
// valid_guid_equals_body and exact site identity within `checked->sites`.
bool valid_guid_equals_site(const types::InstantiationTable& table, std::uint32_t caller,
                            types::Definition caller_definition, const ir::ManagedSite& site,
                            const ir::CheckedMethod* checked = nullptr);

// Bind Unsafe::ByteOffset<T>(ref T, ref T) for non-legacy callers (preserving
// Service::ByteDistance sentinel semantics for the four existing CoreLib callers)
// to Service::SameRootByteOffset, which enforces same-root/same-owner provenance.
bool bind_same_root_byte_offset(types::InstantiationTable& table, std::uint32_t caller,
                                ir::ManagedBinding& binding, std::uint32_t offset,
                                std::uint32_t* remaining = nullptr);

// Pure-const publication & driver-compilation authenticator for Service::SameRootByteOffset.
bool valid_same_root_byte_offset_site(const types::InstantiationTable& table, std::uint32_t caller,
                                      const ir::ManagedSite& site);

// True iff def is the exact-IL-authenticated .NET 10.0.14 CoreLib
// MemoryMarshal::GetReference<T>(ReadOnlySpan<T>) declaration.
bool is_readonly_span_get_reference(const types::BindingScope& scope, types::Definition def);

// Bind MemoryMarshal::GetReference<T>(ReadOnlySpan<T>) for direct callers outside
// the existing framework readonly_bytes/string_factory paths to
// Service::ReadonlySpanGetReference with readonly_byref = true.
bool bind_readonly_span_get_reference(types::InstantiationTable& table, types::LayoutTable& layouts,
                                      std::uint32_t caller, ir::ManagedBinding& binding,
                                      std::uint32_t offset, std::uint32_t* remaining = nullptr);

// Pure-const publication & driver-compilation authenticator for
// Service::ReadonlySpanGetReference. When `checked` is supplied, requires an
// immediate same-block non-escaping ManagedOp::LoadIndirect consumer.
bool valid_readonly_span_ref_site(const types::InstantiationTable& table, std::uint32_t caller,
                                  const ir::ManagedSite& site,
                                  const ir::CheckedMethod* checked = nullptr);

// True iff def is the exact-IL-authenticated .NET 10.0.14 CoreLib
// MemoryMarshal::GetArrayDataReference(Array) declaration.
bool is_array_raw_data_reference(const types::BindingScope& scope, types::Definition def);

// Bind direct calls to MemoryMarshal::GetArrayDataReference(Array) (outside the
// existing CoreLib ArrayView projection) to Service::ArrayRawDataReference with
// readonly_byref = true and runtime plain-unmanaged SZ-array checks.
bool bind_array_raw_data_reference(types::InstantiationTable& table, std::uint32_t caller,
                                   ir::ManagedBinding& binding, std::uint32_t offset,
                                   std::uint32_t* remaining = nullptr);

// Pure-const publication & driver-compilation authenticator for
// Service::ArrayRawDataReference. When `checked` is supplied, requires an
// immediate same-block non-escaping ManagedOp::LoadIndirect consumer.
bool valid_array_raw_data_ref_site(const types::InstantiationTable& table, std::uint32_t caller,
                                   const ir::ManagedSite& site,
                                   const ir::CheckedMethod* checked = nullptr);

}  // namespace novaclr::bcl::net10

#endif
