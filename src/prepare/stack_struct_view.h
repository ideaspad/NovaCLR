#ifndef NOVACLR_PREPARE_STACK_STRUCT_VIEW_H
#define NOVACLR_PREPARE_STACK_STRUCT_VIEW_H

#include "base/kernel.h"
#include "ir/checked.h"
#include "types/instantiation.h"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace novaclr::types {
class LayoutTable;
}

namespace novaclr::prepare {

// Generic CFG proof for bounded, non-escaping unmanaged stack-struct views
// (Mode A: ordinary-signature callers forming views from plain unmanaged stack
// struct locals; Mode B: downward static helpers accepting plain unmanaged T*
// parameters). Every view and derived cursor stays a frame-scoped, bounds-
// checked ManagedAddress (Kind::ByRef); never exposes raw pointer bits, admits
// GC-reference/function-pointer/byref-like layouts, or allows upward/heap/
// return escape.
class StackStructView {
public:
    using Index = std::uint32_t;

    static StackStructView prove(types::InstantiationTable& table,
                                 types::LayoutTable& layouts,
                                 types::MethodId caller,
                                 bool entry,
                                 Index& remaining);

    bool active() const noexcept { return active_; }
    bool allows_pointer_arithmetic(Index il_offset, bool scale) const;
    bool has_locals() const noexcept { return active_ && !projected_locals_.empty(); }

    // Projected ByRef parameter types for Mode B downward T* helpers.
    std::optional<ir::ValueType> parameter(Index index) const;

    // Complete local list when has_locals(). Ordinary locals carry their closed
    // TypeId in ordinary_locals(); projected T* locals have 0 there and supply
    // their projected ByRef ValueType via projected_local(i).
    const std::vector<types::TypeId>& ordinary_locals() const noexcept { return ordinary_locals_; }
    std::optional<ir::ValueType> projected_local(Index index) const;

    // Authorized ByRef -> ByRef conversions at conv.u, stloc, or ldarg/ldloc.
    // Returns Kind::Void when il_offset is not an authorized conversion site.
    ir::ValueType convert(Index il_offset, ir::ValueType source) const;

    // Projected bindings for Mode B helper calls (0x0f params -> ByRef) and
    // monotonic tail-window field advances (FieldAddress + StructFieldTailView).
    std::optional<ir::ManagedBinding> binding(ir::ManagedOp op, Index token, Index offset) const;

private:
    friend struct StackStructProver;
    struct ConvSite {
        ir::ValueType source{};
        ir::ValueType target{};
    };
    struct BoundSite {
        ir::ManagedOp op = ir::ManagedOp::Call;
        Index token = 0;
        ir::ManagedBinding binding{};
    };

    bool active_ = false;
    std::map<Index, ir::ValueType> parameters_;
    std::vector<types::TypeId> ordinary_locals_;
    std::map<Index, ir::ValueType> projected_locals_;
    std::map<Index, ConvSite> conversions_;
    std::map<Index, BoundSite> bindings_;
    std::set<Index> pointer_arith_offsets_;
    std::set<Index> scale_offsets_;
};

// Active field byte span for a closed plain unmanaged primitive or value type
// (contiguous [0..active) coverage from non-Auto, non-generic, reference/
// function/borrow-free fields, <= storage size). Returns 0 if type is not a
// closed plain unmanaged primitive/value type or has interior padding or Auto.
std::uint32_t plain_unmanaged_active_span(types::InstantiationTable& table,
                                          types::LayoutTable& layouts,
                                          types::TypeId type);

// Const publication-time validator for call_driver.cpp::service_available
// on Service::StructFieldTailView. Re-verifies caller definition identity,
// recursive plain-unmanaged layout (no refs/fnptrs/borrows/Auto/generics/
// interior padding), exact field value kind, raw unprefixed IL ldflda chain
// from a local/pointer origin to a checked conv.u AddressCast consumer, and
// readonly propagation without mutating InstantiationTable.
bool valid_stack_struct_view_site(const types::InstantiationTable& table,
                                  types::MethodId caller,
                                  types::Definition caller_definition,
                                  const ir::CheckedMethod& checked,
                                  const ir::ManagedSite& site);

// Const publication-time validator for call_driver.cpp::validate_edges on
// ManagedOp::AddressCast. Re-verifies caller definition identity, recursive
// plain-unmanaged source and target layouts, readonly propagation, and exact
// raw IL opcode/slot-form provenance (ConvU stack-form, or Stloc/Ldarg/Ldloc
// targeting an authentic 0x0f pointer slot) without mutating InstantiationTable.
bool valid_address_cast_site(const types::InstantiationTable& table,
                             types::MethodId caller,
                             types::Definition caller_definition,
                             const ir::CheckedMethod& checked,
                             const ir::ManagedSite& site,
                             bool entry = false);

}  // namespace novaclr::prepare

#endif
