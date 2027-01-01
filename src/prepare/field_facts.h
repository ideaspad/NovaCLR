#ifndef NOVACLR_PREPARE_FIELD_FACTS_H
#define NOVACLR_PREPARE_FIELD_FACTS_H

#include "il/verify.h"
#include "types/instantiation.h"

#include <cstdint>
#include <map>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace novaclr::il {
struct Decoded;
}

namespace novaclr::prepare {

// Restricted to a single proven allocation followed by the supplied
// ordered calls. The consumer must exclude all other incoming edges.
struct ObjectSequence {
    std::set<types::MethodId> bodies;
    std::set<std::tuple<types::MethodId, std::uint32_t, types::MethodId>> edges;
    std::map<std::tuple<types::MethodId, std::uint32_t, types::MethodId>, std::vector<ir::Fact>> arguments;
    std::map<types::FieldId, std::uint32_t> fields;
    std::map<std::pair<types::MethodId, types::FieldId>, ir::Fact> loads;
    std::map<std::pair<types::MethodId, types::MethodId>, ir::Fact> results;
    std::map<types::MethodId, std::vector<ir::Fact>> arguments_by_method;
};

// Owned by one preparation request. A Fresh fact indexes a set of unchanged
// fields, never a runtime identity. IDs must not escape into another planner.
class FieldFacts {
public:
    explicit FieldFacts(types::InstantiationTable& table, std::uint32_t pointer_bytes = 8u,
                        bool allow_platform_sync = false)
        : table_(table), pointer_bytes_(pointer_bytes),
          allow_platform_sync_(allow_platform_sync) {
        if (pointer_bytes_ != 4u && pointer_bytes_ != 8u) {
            throw Failure{Error::Unsupported, "Field facts require a supported 32-bit or 64-bit target"};
        }
    }
    void configure(il::ManagedInput& input);
    struct Budget {
        std::uint32_t work;
        std::uint32_t transfer;
        std::uint32_t casts;
        std::uint32_t results;
    };
    Budget remaining() const noexcept { return {work_, transfer_work_, cast_work_, result_work_}; }
    void restrict_budget(Budget prior) noexcept {
        if (prior.work < work_) work_ = prior.work;
        if (prior.transfer < transfer_work_) transfer_work_ = prior.transfer;
        if (prior.casts < cast_work_) cast_work_ = prior.casts;
        if (prior.results < result_work_) result_work_ = prior.results;
    }
    ir::Fact normal_result(types::MethodId method, const ir::Fact* arguments = nullptr,
                           std::uint32_t count = 0);
    // Generic normal-return folding for pure static, constrained static,
    // constrained value-type, and direct value-type scalar methods.
    ir::Fact fold_call(types::MethodId caller, const std::vector<ir::Fact>& caller_inputs,
                       const ir::ManagedBinding& binding, const ir::Fact* arguments,
                       std::uint32_t count);
    // CFG relational length/bounds refinement using closed field/getter metadata.
    void refine_bounds(types::MethodId caller, const std::vector<ir::Fact>& caller_inputs,
                       ir::CheckedMethod& checked, bool exclusive);
    ObjectSequence refine(types::MethodId caller, ir::CheckedMethod& checked,
                          std::uint32_t handoff = UINT32_MAX);
    ObjectSequence sequence(types::MethodId ctor, const std::vector<types::MethodId>& calls);

private:
    using Index = std::uint32_t;
    using Fields = std::vector<std::pair<types::FieldId, Index>>;
    struct Getter {
        bool valid = false;
        Index field = 0; // 0 = array length, >0 = FieldId
        bool immutable = false;
        bool nonnegative = false;
        Index max_value = INT32_MAX;
    };
    struct UpperPredicate {
        Index limit = 0; // >0 (1..INT32_MAX): normal return != 0 implies (uint32_t)arg0 < limit
        std::uint8_t param_element = 0;
    };
    types::InstantiationTable& table_;
    Index pointer_bytes_ = 8u;
    bool allow_platform_sync_ = false;
    std::map<types::MethodId, ir::Fact> constructors_;
    std::map<types::MethodId, bool> readers_;
    std::map<types::MethodId, Index> lower_bounds_;
    std::map<types::MethodId, Getter> getters_;
    std::map<types::MethodId, Index> span_getters_;
    std::map<types::MethodId, UpperPredicate> upper_predicates_;
    std::map<Fields, Index> ids_;
    std::vector<Fields> states_;
    Index work_ = 1u << 22;
    Index transfer_work_ = 1u << 20;
    Index result_work_ = 1u << 19;
    // Each can_cast search is independently capped at 65536 relation visits.
    Index cast_work_ = 64;
    std::map<std::pair<types::TypeId, types::TypeId>, bool> casts_;

    ir::Fact intern(Fields fields);
    ir::Fact construction(types::MethodId id);
    bool reader(types::MethodId id);
    Getter getter(types::MethodId id);
    Index rva_span_getter(types::MethodId id);
    UpperPredicate unsigned_upper_predicate(types::MethodId id);
    void refine_span_lengths(types::MethodId caller, const std::vector<ir::Fact>& caller_inputs,
                             ir::CheckedMethod& checked);
    void refine_predicates(types::MethodId caller, const std::vector<il::Decoded>& code,
                           ir::CheckedMethod& checked);
    ir::Fact step(ir::ManagedOp op, const ir::ManagedBinding& binding,
                  ir::Fact* slots, Index size, Index count);
};

}  // namespace novaclr::prepare

#endif
