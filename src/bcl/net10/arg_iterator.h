#ifndef NOVACLR_BCL_NET10_ARG_ITERATOR_H
#define NOVACLR_BCL_NET10_ARG_ITERATOR_H

#include "ir/checked.h"
#include "types/instantiation.h"

#include <optional>
#include <vector>

namespace novaclr::bcl::net10 {

struct ArgIteratorFields {
    types::FieldId cookie;
    types::FieldId remaining;
    types::FieldId pointer;
};

ArgIteratorFields arg_iterator_fields(types::InstantiationTable& table);
bool returns_typed_reference(const types::BindingScope& scope, types::Definition method);

class ArgIteratorProof {
public:
    Bytes il() const noexcept {
        return {code_.data(), static_cast<std::uint32_t>(code_.size())};
    }
    std::optional<ir::ManagedBinding> binding(ir::ManagedOp op, std::uint32_t token,
                                               std::uint32_t offset) const;

private:
    friend ArgIteratorProof prove_arg_iterator(types::InstantiationTable&, types::MethodId);
    std::vector<std::uint8_t> code_;
    std::uint32_t token_ = 0;
    std::uint32_t offset_ = unknown_offset;
    ir::ManagedBinding binding_{};
};

// Valid only for the verified caller and table. No public method is itself a
// service. Only the private QCall at the fixed use site obtains a binding.
ArgIteratorProof prove_arg_iterator(types::InstantiationTable& table, types::MethodId method);
bool valid_arg_iterator_site(const types::InstantiationTable& table, types::MethodId caller,
                             const ir::ManagedSite& site);

}  // namespace novaclr::bcl::net10

#endif
