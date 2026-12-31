#ifndef NOVACLR_BCL_NET10_STORAGE_VIEWS_H
#define NOVACLR_BCL_NET10_STORAGE_VIEWS_H

#include "array_assignment.h"
#include "array_view.h"
#include "delegate_view.h"
#include "metadata_view.h"
#include "raw_data.h"

namespace novaclr::bcl::net10 {

// Each representation change must have one owner. Managed methods remain
// ordinary plan edges with their original identity.
class StorageViews {
public:
    using Index = std::uint32_t;

    void begin(types::InstantiationTable& table, types::MethodId method, bool entry, Index& remaining) {
        entry_ = entry;
        assignment_ = {};
        array_ = {};
        raw_ = raw_data::Proof::prove(table, method, entry, remaining);
        delegate_ = DelegateView::prove(table, method, entry, remaining);
        metadata_ = MetadataView::prove(table, method, {}, entry, remaining);
    }

    std::optional<ir::ValueType> parameter(Index index) const {
        return unique(metadata_.parameter(index), delegate_.parameter(index), {});
    }

    void complete(types::InstantiationTable& table, types::MethodId method,
                  const std::vector<types::TypeId>& locals, const std::vector<ir::Fact>& inputs,
                  bool alternate_layout, Index& remaining) {
        if (!locals.empty()) {
            metadata_ = MetadataView::prove(table, method, locals, entry_, remaining);
        }
        assignment_ = prove_assignment(table, method, locals, inputs);
        array_ = alternate_layout ? ArrayViewProof{} : prove_array_views(table, method, locals);
    }

    std::optional<ir::ValueType> local(Index index) const {
        const auto pair = unique(metadata_.local(index), delegate_.local(index), {});
        return unique(pair, assignment_.local(index), array_.local(index));
    }

    std::optional<ir::ManagedBinding> binding(ir::ManagedOp op, Index token, Index offset) const {
        const auto pair = unique(metadata_.binding(op, token, offset), delegate_.binding(op, token, offset),
                                 raw_.binding(op, token, offset), offset);
        return unique(pair, assignment_.binding(op, token, offset),
                      array_.binding(op, token, offset), offset);
    }

    bool preserves_root(const ir::ManagedBinding& binding, Index offset) const {
        return raw_.preserves(binding, offset);
    }

    void check_consumer(const types::BindingScope& scope, types::Definition target, Index offset) const {
        delegate_.check_consumer(scope, target, offset);
    }

    bool delegate_field(ir::ManagedOp op, Index token, Index offset) const {
        return delegate_.field(op, token, offset);
    }

    std::optional<ir::Fact> fold(types::InstantiationTable& table, const ir::ManagedBinding& binding,
                                 const ir::Fact* args, Index count) const {
        return assignment_.fold(table, binding, args, count);
    }

    void lower(ir::CheckedMethod& method) const {
        array_.lower(method);
        metadata_.lower(method);
        raw_.lower(method);
        assignment_.lower(method);
    }

private:
    template<class T>
    static std::optional<T> unique(std::optional<T> first, std::optional<T> second,
                                   std::optional<T> third, Index offset = unknown_offset) {
        if ((first && second) || (second && third) || (first && third)) {
            throw Failure{Error::Unsupported, "Overlapping storage projections", unknown_offset, offset};
        }
        if (first) return first;
        if (second) return second;
        return third;
    }

    bool entry_ = false;
    MetadataView metadata_;
    raw_data::Proof raw_;
    DelegateView delegate_;
    ArrayAssignmentProof assignment_;
    ArrayViewProof array_;
};

}  // namespace novaclr::bcl::net10

#endif
