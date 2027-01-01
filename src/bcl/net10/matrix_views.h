#ifndef NOVACLR_BCL_NET10_MATRIX_VIEWS_H
#define NOVACLR_BCL_NET10_MATRIX_VIEWS_H

#include "bcl/net10/service_catalog.h"

#include <cstdint>

namespace novaclr::ir {
struct ManagedBinding;
struct ManagedSite;
}

namespace novaclr::types {
class InstantiationTable;
class LayoutTable;
}

namespace novaclr::bcl::net10 {

constexpr bool is_matrix_view_service(Service service) noexcept {
    return service == Service::MatrixImplView ||
           service == Service::MatrixReadonlyBorrow ||
           service == Service::MatrixReadonlyImplView;
}

// True iff caller is one of the six exact-IL-authenticated .NET 10.0.14
// CoreLib System.Numerics Matrix3x2/Matrix4x4 <-> Impl view helpers:
//   Matrix3x2::AsImpl, Matrix3x2::AsROImpl, Matrix3x2+Impl::AsM3x2,
//   Matrix4x4::AsImpl, Matrix4x4::AsROImpl, Matrix4x4+Impl::AsM4x4.
bool is_matrix_view_caller(const types::InstantiationTable& table, std::uint32_t caller);

// Verify identical plain Sequential ValueType layouts (24B or 64B, align 4,
// fully covered, zero reference/function/borrow offsets) across Win-x64 {8,8}
// and Wasm32 {4,8}.
bool valid_matrix_view_layouts(types::InstantiationTable& table, types::LayoutTable& layouts,
                               std::uint32_t from, std::uint32_t to, std::uint32_t expected_size);

// Bind an internal Unsafe.As / Unsafe.AsRef call exclusively inside one of the
// six authenticated Matrix3x2/Matrix4x4 view helpers. For AsROImpl, promotes
// both binding.parameters[0].readonly_byref and binding.value.readonly_byref
// to true so readonly provenance is never stripped even transiently.
Service bind_matrix_view(types::InstantiationTable& table, types::LayoutTable& layouts,
                         std::uint32_t caller, ir::ManagedBinding& binding,
                         std::uint32_t offset, std::uint32_t* remaining = nullptr);

// Borrow provenance hook for ManagedInput::returns_borrowed_view (post-bind).
bool is_matrix_view_call(types::InstantiationTable& table, types::LayoutTable& layouts,
                         std::uint32_t caller, const ir::ManagedBinding& binding,
                         std::uint32_t offset, std::uint32_t* remaining = nullptr);

// Pure-const complete CheckedMethod body verification for all six CoreLib
// Matrix3x2/Matrix4x4 <-> Impl helpers. Rejects instruction substitution,
// injected stores/loads, service deletion, and return-slot redirection.
bool valid_matrix_view_body(const types::InstantiationTable& table, std::uint32_t caller,
                            types::Definition caller_definition,
                            const ir::CheckedMethod& checked);

// Pure-const publication & driver-compilation authenticator. Verifies caller
// identity, exact Matrix/Impl/Vector2/Vector4 metadata, exact IL, MethodSpec
// call operand, readonly_byref preservation, and exact slot root map. When
// `checked` is supplied, also enforces valid_matrix_view_body and exact site
// identity within `checked->sites`.
bool valid_matrix_view_site(const types::InstantiationTable& table, std::uint32_t caller,
                            types::Definition caller_definition, const ir::ManagedSite& site,
                            const ir::CheckedMethod* checked = nullptr);

// For write summarization: returns the closed Matrix{3x2,4x4}+Impl target
// TypeId iff `callee` is an authenticated readonly AsROImpl helper whose
// receiver matches `source_referent` and whose layouts pass
// valid_matrix_view_layouts. Returns 0 for mutable helpers (AsImpl/AsM3x2/
// AsM4x4) and all other methods.
std::uint32_t matrix_readonly_view_target(types::InstantiationTable& table,
                                          types::LayoutTable& layouts,
                                          std::uint32_t callee,
                                          std::uint32_t source_referent);

struct MatrixViewRuntimeInfo {
    std::uint32_t expected_size = 0;
    bool readonly = false;
    bool valid = false;
};

// Runtime defense-in-depth validator invoked by execute_service before slicing.
MatrixViewRuntimeInfo validate_matrix_view_runtime(types::InstantiationTable& table,
                                                   types::LayoutTable& layouts,
                                                   Service service,
                                                   const ir::ManagedSite& site);

}  // namespace novaclr::bcl::net10

#endif
