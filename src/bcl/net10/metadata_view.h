#ifndef NOVACLR_BCL_NET10_METADATA_VIEW_H
#define NOVACLR_BCL_NET10_METADATA_VIEW_H

#include "ir/checked.h"
#include "types/instantiation.h"

#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace novaclr::il { struct Decoded; }

namespace novaclr::bcl::net10 {
enum class MetadataMember;

namespace detail {
// A structural audit of the local use chains. Only MetadataView::prove
// binds sites and only from the authenticated method body.
struct MetadataCall {
    std::size_t instruction;
    MetadataMember role;
};
std::vector<MetadataCall> inspect_metadata_calls(const types::BindingScope& scope, std::uint32_t image,
                                                 const std::set<std::uint32_t>& locals,
                                                 const std::vector<il::Decoded>& code);
}  // namespace detail

// A view is represented by a rooted source object. Only the actual, pinned
// metadata queries receive that object in place of their private pointer.
class MetadataView {
public:
    using Index = std::uint32_t;

    static MetadataView prove(types::InstantiationTable& table, types::MethodId caller,
                              const std::vector<types::TypeId>& locals, bool entry, Index& remaining);

    std::optional<ir::ValueType> local(Index index) const;
    std::optional<ir::ValueType> parameter(Index index) const;
    std::optional<ir::ManagedBinding> binding(ir::ManagedOp op, Index token, Index offset) const;
    void lower(ir::CheckedMethod& method) const;

private:
    struct Use {
        ir::ManagedOp operation;
        Index token;
        ir::ManagedBinding binding;
    };
    ir::ValueType owner_;
    std::set<Index> locals_;
    Index parameters_ = 0;
    std::map<Index, Use> uses_;
};

}  // namespace novaclr::bcl::net10

#endif
