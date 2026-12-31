#ifndef NOVACLR_IL_FACTS_H
#define NOVACLR_IL_FACTS_H

#include "decode.h"
#include "ir/checked.h"

#include <climits>
#include <cstdint>
#include <optional>
#include <vector>

namespace novaclr::il {

// Describes an integer length read (either an array length or an instance
// field / fixed field-getter call). field == 0 denotes array length.
struct LengthSource {
    std::uint32_t field = 0;
    bool immutable = false;
    bool nonnegative = false;
    std::uint32_t max_value = INT32_MAX;

    LengthSource() = default;
    LengthSource(std::uint32_t field_id, bool is_immutable, bool is_nonnegative,
                 std::uint32_t upper_bound = INT32_MAX) noexcept
        : field(field_id), immutable(is_immutable), nonnegative(is_nonnegative), max_value(upper_bound) {}
};

using LengthQuery = std::optional<LengthSource> (*)(void* context, const ir::ManagedSite& site);

// Proofs describe values on normal completion only. They never authorize
// dropping an operation, its incoming effects or its exceptional successors.
ir::Fact fold(ir::Op op, ir::Fact left, ir::Fact right = {}) noexcept;
ir::Fact fold_length(ir::Fact array) noexcept;

// A normal fallthrough or dominated branch may retain bounds for subsequent
// loads or calls on the same unexposed slots. No such inference across
// concurrent mutation, rebinding, aliasing or unobserved incoming edges.
void refine_field_arguments(const std::vector<Decoded>& code, ir::CheckedMethod& checked,
                            bool exclusive, void* query_context = nullptr,
                            LengthQuery length_query = nullptr,
                            const std::vector<ir::Fact>* entry_facts = nullptr);

// true means the target edge, false means fallthrough. Unknown leaves both
// live. Only apply after all incoming proofs and their dependencies agree.
std::optional<bool> branch_taken(ir::Op op, ir::Fact left, ir::Fact right = {}) noexcept;

}  // namespace novaclr::il

#endif
