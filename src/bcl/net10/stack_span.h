#ifndef NOVACLR_BCL_NET10_STACK_SPAN_H
#define NOVACLR_BCL_NET10_STACK_SPAN_H

#include "ir/checked.h"
#include "types/instantiation.h"

namespace novaclr::bcl::net10 {

// A fixed frame block can be queried for length or accessed by a
// non-escaping constant index. Uninitialized contents require per-element
// coverage. Only the matched constructor gets the address projection.
struct StackWindow {
    std::uint32_t offset = unknown_offset;
    std::uint32_t creation = unknown_offset;
    types::MethodId constructor = 0;
    types::TypeId element = 0;
    std::uint32_t count = 0;
    std::vector<std::uint32_t> indices;
    std::vector<std::uint32_t> calls;
};

void project_span_argument(const types::InstantiationTable& table, types::MethodId method,
                           ir::CheckedMethod& checked, const std::vector<ir::Fact>& inputs);
void project_stack_window(const StackWindow& proof, ir::CheckedMethod& method);

StackWindow prove_stack_window(types::InstantiationTable& table, types::MethodId caller,
                               const std::vector<types::TypeId>& locals);
bool valid_stack_window(const types::InstantiationTable& table, types::MethodId caller,
                        const ir::CheckedMethod& checked, const ir::ManagedSite& allocation);

// The two checks must agree on one immediate producer/constructor pair.
// Only the matching invocation and its verified callee may see a char& or byte&
// in place of the private pointer. No ordinary signature rule is changed.
ir::ValueType stack_span_allocation(types::InstantiationTable& table, types::MethodId caller,
                                    std::uint32_t offset);
bool stack_span_call(types::InstantiationTable& table, types::MethodId caller,
                     types::MethodId target, std::uint32_t offset);
// Read-only validation by the driver on an already sealed method plan.
bool is_stack_span_site(const types::InstantiationTable& table, types::MethodId caller,
                         std::uint32_t offset, std::uint8_t element = 3);

}  // namespace novaclr::bcl::net10

#endif
