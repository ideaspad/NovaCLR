#ifndef NOVACLR_BCL_NET10_FIELD_SPAN_H
#define NOVACLR_BCL_NET10_FIELD_SPAN_H

#include "ir/checked.h"
#include "types/instantiation.h"

#include <vector>

namespace novaclr::bcl::net10 {

struct FieldSpanData {
    Bytes bytes;
    std::uint32_t count;
};

struct RvaSpanSite {
    std::uint32_t address_offset = unknown_offset;
    std::uint32_t constructor_offset = unknown_offset;
    types::FieldId field = 0;
    types::MethodId constructor = 0;
    types::TypeId element = 0;
    std::uint32_t count = 0;
    bool in_place = false;
    std::uint32_t local_index = 0;
};

struct RvaSpanPlan {
    std::vector<RvaSpanSite> sites;

    const RvaSpanSite* at_address(std::uint32_t offset) const noexcept;
    const RvaSpanSite* at_constructor(types::MethodId target, std::uint32_t offset) const noexcept;
    bool matches_constructor(types::MethodId target, std::uint32_t offset) const noexcept;
};

Bytes field_rva_bytes(types::InstantiationTable& table, types::FieldId field);
FieldSpanData field_span_data(types::InstantiationTable& table, types::FieldId field,
                              types::TypeId element);
bool is_field_span(const types::InstantiationTable& table, types::MethodId method);
bool is_initialize_array(const types::InstantiationTable& table, types::MethodId method);
bool is_rva_span_constructor(const types::InstantiationTable& table, types::MethodId method);
ir::CheckedMethod project_initialize_array(types::InstantiationTable& table, types::MethodId caller,
                                           types::MethodId& next);
RvaSpanPlan prove_rva_spans(types::InstantiationTable& table, types::MethodId caller);
RvaSpanPlan prove_rva_spans(types::InstantiationTable& table, types::MethodId caller,
                            const std::vector<types::TypeId>& locals);
bool field_span_service(const types::InstantiationTable& table, types::MethodId caller,
                        const ir::ManagedSite& site);
bool valid_rva_span_site(const types::InstantiationTable& table, types::MethodId caller,
                         const ir::CheckedMethod& checked, const ir::ManagedSite& site);
bool span_data_call(const types::InstantiationTable& table, types::MethodId caller,
                    types::MethodId callee, std::uint32_t offset);
void project_field_spans(types::InstantiationTable& table, types::MethodId caller,
                         ir::CheckedMethod& method, const std::vector<ir::Fact>& inputs,
                         const RvaSpanPlan* rva_spans = nullptr);

}  // namespace novaclr::bcl::net10

#endif
