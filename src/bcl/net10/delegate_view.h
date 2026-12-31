#ifndef NOVACLR_BCL_NET10_DELEGATE_VIEW_H
#define NOVACLR_BCL_NET10_DELEGATE_VIEW_H

#include "ir/checked.h"
#include "types/instantiation.h"

#include <map>
#include <optional>

namespace novaclr::bcl::net10 {

// Private carriers keep the owner rooted. An opaque entry may flow to its
// matching slot, or through a pairwise comparison, but never to a user.
class DelegateView {
public:
    using Id = std::uint32_t;

    static DelegateView prove(types::InstantiationTable& table, Id method, bool entry, Id& remaining);
    static bool available(const types::InstantiationTable& table, Id caller, const ir::ManagedSite& site);

    std::optional<ir::ValueType> local(Id index) const;
    std::optional<ir::ValueType> parameter(Id index) const;
    std::optional<ir::ManagedBinding> binding(ir::ManagedOp op, Id token, Id offset) const;
    bool field(ir::ManagedOp op, Id token, Id offset) const;
    void check_consumer(const types::BindingScope& scope, types::Definition target, Id offset) const;

private:
    struct Call {
        Id token;
        ir::ManagedBinding binding;
    };
    struct Field {
        Id token;
        ir::ManagedOp op;
    };
    std::map<Id, Call> calls_;
    std::map<Id, Field> fields_;
    std::map<Id, Id> consumers_;
    std::map<Id, ir::ValueType> locals_;
    std::map<Id, ir::ValueType> parameters_;
};

void validate_delegate_views(const types::InstantiationTable& table, types::MethodId caller,
                             const ir::CheckedMethod& checked);

}  // namespace novaclr::bcl::net10

#endif
