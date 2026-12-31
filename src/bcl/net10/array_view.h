#ifndef NOVACLR_BCL_NET10_ARRAY_VIEW_H
#define NOVACLR_BCL_NET10_ARRAY_VIEW_H

#include "ir/checked.h"
#include "types/instantiation.h"

#include <map>
#include <optional>
#include <vector>

namespace novaclr::bcl::net10 {

ir::Fact fold_array_dimension(types::InstantiationTable& table, const ir::ManagedBinding& binding,
                              const ir::Fact* args, std::uint32_t count);
bool reads_native_length(types::InstantiationTable& table, const ir::ManagedBinding& binding);
ir::Fact fold_array_length(types::InstantiationTable& table, const ir::ManagedBinding& binding,
                          const ir::Fact& input);

// Scoped to a single verified CoreLib caller. A view carries the array root,
// never a native metadata pointer. No general pointer type is enabled.
class ArrayViewProof {
public:
    std::optional<ir::ValueType> local(std::uint32_t index) const;
    std::optional<ir::ManagedBinding> binding(ir::ManagedOp op, std::uint32_t token,
                                               std::uint32_t offset) const;
    void lower(ir::CheckedMethod& method) const;

private:
    friend ArrayViewProof prove_array_views(types::InstantiationTable&, types::MethodId,
                                            const std::vector<types::TypeId>&);
    friend ArrayViewProof prove_copy_impl(types::InstantiationTable&, types::MethodId);
    struct Use {
        ir::ManagedOp op;
        std::uint32_t token;
        ir::ManagedBinding binding;
    };
    std::map<std::uint32_t, Use> uses_;
    std::optional<std::uint32_t> local_;
    ir::ValueType array_;
    ir::Kind length_result_ = ir::Kind::Void;
};

ArrayViewProof prove_array_views(types::InstantiationTable& table, types::MethodId caller,
                                 const std::vector<types::TypeId>& locals);

}  // namespace novaclr::bcl::net10

#endif
