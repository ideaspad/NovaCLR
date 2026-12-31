#ifndef NOVACLR_BCL_NET10_TYPE_QUERIES_H
#define NOVACLR_BCL_NET10_TYPE_QUERIES_H

#include "ir/checked.h"
#include "types/instantiation.h"

#include <optional>
#include <vector>

namespace novaclr::types {
class LayoutTable;
}

namespace novaclr::bcl::net10 {

// A fact for an exact, verified use only. Not a general runtime type handle.
// Keep this evidence associated with the caller and all three IL locations.
struct TypeQuery {
    types::TypeId type;
    types::MethodId from_handle;
    types::MethodId is_value_type;
    bool result;
    std::uint32_t token_il, from_handle_il, is_value_il;
};

struct LayoutQuery {
    std::uint32_t size_bytes;
    bool contains_references;
};

// index is the instruction index of ldtoken. The checked graph must still
// have its original block boundaries and symbols from this table. Failure
// to prove the use grants neither call an independent native entry.
std::optional<TypeQuery> prove_type_query(types::InstantiationTable& table, types::MethodId caller,
                                          const ir::CheckedMethod& method, std::uint32_t index);

// No standalone entry is installed. The three original instructions remain
// independently chargeable and traceable. An unproven use stays managed.
void project_type_queries(types::InstantiationTable& table, types::MethodId caller, ir::CheckedMethod& method,
                          std::vector<TypeQuery>* evidence = nullptr);

// Nullable vector field. Exact element identity applies only after a successful dereference.
ir::Fact maybe_array(types::InstantiationTable& table, ir::ValueType value);

// A return-value fact alone is never authority to remove a call or issue
// an executable service. A missing proof returns Unknown.
ir::Fact fold_call(types::InstantiationTable& table, const ir::ManagedBinding& binding,
                   const ir::Fact* args, std::uint32_t count, types::LayoutTable* layouts = nullptr,
                   types::MethodId caller = 0, std::uint32_t* remaining = nullptr);

LayoutQuery query_layout(types::InstantiationTable& table, types::LayoutTable& layouts, types::TypeId type);

// True only for CoreLib Buffer.Memmove<T> and Span<T>.Clear, which branch on
// IsReferenceOrContainsReferences<T> to select barrier/zero-word vs raw-byte paths.
bool contains_function_guarded_caller(const types::BindingScope& scope, types::Definition caller);

// Closed, authorized RuntimeHelpers query only. Unreviewed value types
// cannot inherit either result from layout size or absence of GC fields.
bool bitwise_equatable(types::InstantiationTable& table, types::MethodId method);

}  // namespace novaclr::bcl::net10

#endif
