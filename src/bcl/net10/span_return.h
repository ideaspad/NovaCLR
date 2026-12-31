#ifndef NOVACLR_BCL_NET10_SPAN_RETURN_H
#define NOVACLR_BCL_NET10_SPAN_RETURN_H

#include "ir/checked.h"
#include "types/instantiation.h"

namespace novaclr::types { class LayoutTable; }

namespace novaclr::bcl::net10 {

enum class SpanReturnKind : std::uint8_t {
    None,
    FromArgument,
    FromReadonlyArgument,
    FromObject,
    FromReadonlyObject,
    FromEmbedded,
    FromInstance
};

// Recognize only authenticated original IL whose returned borrow comes from
// the caller or an array. The VM still checks every actual borrow on return.
SpanReturnKind borrowed_span_return_kind(types::InstantiationTable& table, types::MethodId caller);
bool borrowed_span_return(types::InstantiationTable& table, types::MethodId caller);
bool read_only_span(const types::InstantiationTable& table, types::TypeId type);
// Both span indexers return a checked offset of the receiver's borrow.
// ReadOnlySpan retains its separate read-only consumer restriction.
bool indexed_span_return(types::InstantiationTable& table, types::MethodId caller);
bool span_covariance_site(const types::InstantiationTable& table, types::MethodId caller,
                          const ir::ManagedBinding& binding, std::uint32_t offset);

// Authenticate MemoryMarshal.Cast<TFrom, TTo> on Span (06007bb2) and
// ReadOnlySpan (06007bb3) for closed, non-byref-like, unmanaged, fully-covered,
// non-Auto-layout value types without references or function pointers.
bool span_cast_caller(const types::InstantiationTable& table, types::MethodId caller, bool read_only);
bool span_cast_site(const types::InstantiationTable& table, types::MethodId caller,
                    const ir::ManagedBinding& binding, std::uint32_t offset);
bool valid_span_cast_layouts(types::InstantiationTable& table, types::LayoutTable& layouts,
                             types::TypeId from, types::TypeId to);
bool valid_span_cast_site(const types::InstantiationTable& table, types::MethodId caller,
                          const ir::ManagedSite& site,
                          const ir::CheckedMethod* checked = nullptr);

// No unverified use may turn the readonly result into a mutable alias.
void validate_read_only_indices(const types::InstantiationTable& table, const ir::CheckedMethod& method);

}  // namespace novaclr::bcl::net10

#endif
