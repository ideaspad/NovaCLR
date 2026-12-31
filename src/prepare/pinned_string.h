#ifndef NOVACLR_PREPARE_PINNED_STRING_H
#define NOVACLR_PREPARE_PINNED_STRING_H

#include "base/kernel.h"
#include "ir/checked.h"
#include "types/instantiation.h"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace novaclr::prepare {

// Generic CFG proof for bounded, non-escaping PINNED(BYREF(char)) string views
// and authenticated CoreLib checked-pointer helpers. Keeps every pinned local
// and derived cursor as a rooted, bounds-checked ManagedAddress borrow; never
// exposes raw pointer bits, grants writes to immutable strings, or bypasses
// fresh-string construction coverage.
class PinnedStringView {
public:
    using Index = std::uint32_t;

    static PinnedStringView prove(types::InstantiationTable& table,
                                  types::MethodId caller,
                                  bool entry,
                                  Index& remaining);

    bool active() const noexcept { return active_; }
    bool allows_pointer_arithmetic(Index il_offset, bool scale) const;
    bool has_locals() const noexcept { return active_ && !projected_locals_.empty(); }
    // True in Mode C (authenticated CoreLib T* helper) when every returned
    // pointer is proven to derive strictly from an incoming T* parameter.
    bool returns_pointer_argument() const noexcept { return active_ && result_.has_value(); }

    // Projected parameter/result types for authenticated CoreLib T* helpers.
    std::optional<ir::ValueType> parameter(Index index) const;
    std::optional<ir::ValueType> result() const;

    // Complete local list when active(). Ordinary locals have a non-zero TypeId
    // in ordinary_locals() so the planner can describe and validate constraints;
    // pinned/pointer locals have ordinary_locals()[i] == 0 and supply their
    // projected ByRef ValueType via projected_local(i).
    const std::vector<types::TypeId>& ordinary_locals() const noexcept { return ordinary_locals_; }
    std::optional<ir::ValueType> projected_local(Index index) const;

    // Authorized conv.u sites (ByRef -> ByRef retype or zero-const -> AddressNull).
    // Returns Kind::Void when il_offset is not an authorized conversion site.
    ir::ValueType convert(Index il_offset, ir::ValueType source) const;

    // Authorized read-only primitive reinterpreting indirect loads (ldind.i1..i8
    // when access width differs from the projected readonly ByRef element width).
    // Returns Kind::Void when il_offset is not an authorized reinterpret load site.
    ir::ValueType load(Index il_offset, ir::ValueType source, std::uint8_t element) const;

    // Projected bindings for string pinning sites, CoreLib pointer helpers,
    // and Unsafe::CopyBlockUnaligned inside checked pointer helpers.
    std::optional<ir::ManagedBinding> binding(ir::ManagedOp op, Index token, Index offset) const;

    // True when offset is a direct call to an authenticated CoreLib T* helper.
    bool is_pointer_helper_call(Index offset) const;

private:
    friend struct PinnedStringProver;
    struct ConvSite {
        ir::ValueType target{};
        bool null_const = false;
    };
    struct LoadSite {
        types::TypeId source_element = 0;
        std::uint8_t access_element = 0;
        ir::ValueType result{};
    };
    struct BoundSite {
        ir::ManagedOp op = ir::ManagedOp::Call;
        Index token = 0;
        ir::ManagedBinding binding{};
        bool helper_call = false;
    };

    bool active_ = false;
    std::map<Index, ir::ValueType> parameters_;
    std::optional<ir::ValueType> result_;
    std::vector<types::TypeId> ordinary_locals_;
    std::map<Index, ir::ValueType> projected_locals_;
    std::map<Index, ConvSite> conversions_;
    std::map<Index, LoadSite> loads_;
    std::map<Index, BoundSite> bindings_;
    std::set<Index> pointer_arith_offsets_;
    std::set<Index> scale_offsets_;
};

// Const publication-time validator for call_driver.cpp::service_available.
// Re-verifies caller authentication, site shape, and exact raw IL opcode/token
// without mutating InstantiationTable.
bool valid_pinned_string_site(const types::InstantiationTable& table,
                              types::MethodId caller,
                              const ir::ManagedSite& site);

}  // namespace novaclr::prepare

#endif
