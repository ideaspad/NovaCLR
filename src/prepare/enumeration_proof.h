#ifndef NOVACLR_PREPARE_ENUMERATION_PROOF_H
#define NOVACLR_PREPARE_ENUMERATION_PROOF_H

#include "call_plan.h"
#include "field_facts.h"
#include "il/verify.h"

namespace novaclr::prepare {

// A certificate belongs to one entry and one private collection.
// It is invalid outside the final, independently checked call graph.
class EnumerationProof {
public:
    void observe(types::InstantiationTable& table, types::MethodId entry, ir::CheckedMethod& body,
                 FieldFacts& facts, bool exclusive);
    bool awaits(types::MethodId method) const { return pending_ == method; }
    bool refine_empty(types::MethodId method) const {
        return method && method == consumer_ && empty_ && !refined_;
    }
    void configure(types::MethodId method, il::ManagedInput& input);
    void transfer(types::MethodId method, ir::CheckedMethod& body) const;
    [[nodiscard]] bool validate(const CallPlan& plan) const;
    void disable() noexcept { enabled_ = false; }

private:
    using Id = std::uint32_t;
    Id entry_ = 0, size_ = 0;
    Id producer_ = 0, collection_ = 0, pending_ = 0, consumer_ = 0, advance_ = 0;
    bool refined_ = false;
    bool empty_ = false;
    bool prefix_ = false;
    bool invalidated_ = false;
    ir::Fact terminal_{};
    bool enabled_ = true;
    Id enumerate_ = 0, move_ = 0, count_ = 0;
    Id version_field_ = 0, snapshot_field_ = 0;
    Id ctor_ = 0, version_ = 0;
    ObjectSequence sequence_;
    std::vector<Id> operations_;
    std::set<std::pair<Id, Id>> steps_;
    std::set<Id> observed_;
    Id active_ = 0;
    void* context_ = nullptr;
    decltype(il::ManagedInput::field_step) fallback_ = nullptr;
};

}  // namespace novaclr::prepare

#endif
