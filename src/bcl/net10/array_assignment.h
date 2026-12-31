#ifndef NOVACLR_BCL_NET10_ARRAY_ASSIGNMENT_H
#define NOVACLR_BCL_NET10_ARRAY_ASSIGNMENT_H

#include "ir/checked.h"
#include "types/instantiation.h"

#include <map>
#include <optional>
#include <vector>

namespace novaclr::types { class LayoutTable; }
namespace novaclr::vm { class ManagedValues; class ManagedHeap; }

namespace novaclr::bcl::net10 {

// Only the three audited CoreLib bodies may use an array root in place of
// their private MethodTable* or TypeHandle. Never publish this as a handle.
class ArrayAssignmentProof {
public:
    std::optional<ir::ValueType> local(std::uint32_t index) const;
    std::optional<ir::ManagedBinding> binding(ir::ManagedOp op, std::uint32_t token,
                                              std::uint32_t offset) const;
    std::optional<ir::Fact> fold(types::InstantiationTable& table, const ir::ManagedBinding& binding,
                                 const ir::Fact* args, std::uint32_t count) const;
    void lower(ir::CheckedMethod& method) const;
private:
    friend ArrayAssignmentProof prove_assignment(types::InstantiationTable&, types::MethodId,
                                                 const std::vector<types::TypeId>&,
                                                 const std::vector<ir::Fact>&);
    struct Use {
        ir::ManagedOp op;
        std::uint32_t token;
        ir::ManagedBinding binding;
    };
    std::map<std::uint32_t, Use> uses_;
    std::uint32_t view_mask_ = 0;
    ir::ValueType array_;
    std::uint8_t reduced_ = 0;
    types::MethodId norm_ = 0;
    std::optional<bool> value_element_;
};

std::uint8_t reduced_integral_element(const types::InstantiationTable& table, types::TypeId element);

ArrayAssignmentProof prove_assignment(types::InstantiationTable& table, types::MethodId caller,
                                       const std::vector<types::TypeId>& locals,
                                       const std::vector<ir::Fact>& inputs);

std::optional<ir::Fact> fold_assignment(types::InstantiationTable& table,
                                         const ir::ManagedBinding& binding,
                                         const ir::Fact* args, std::uint32_t count);

void execute_assignment_query(const ir::ManagedSite& site, vm::ManagedValues& values,
                              vm::ManagedHeap& heap, types::LayoutTable& layouts);

}  // namespace novaclr::bcl::net10

#endif
