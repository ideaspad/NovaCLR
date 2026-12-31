#ifndef NOVACLR_BCL_NET10_RESOURCE_READER_H
#define NOVACLR_BCL_NET10_RESOURCE_READER_H

#include "types/instantiation.h"

#include <optional>
#include <vector>

namespace novaclr::bcl::net10 {

// Only the resource window flows through the verified arithmetic. Its
// representation never becomes a native integer. The reader, the span
// constructor and BinaryPrimitives still execute their original bodies.
class ResourceIndex {
public:
    static std::optional<ResourceIndex> prove(types::InstantiationTable& table, types::MethodId caller);
    bool load(types::FieldId field, std::uint32_t offset) const noexcept;
    bool read(types::MethodId target, std::uint32_t offset) const noexcept;
    Bytes il() const noexcept { return {code_.data(), static_cast<std::uint32_t>(code_.size())}; }

private:
    ResourceIndex() = default;
    types::FieldId field_ = 0;
    types::MethodId read_ = 0;
    std::uint32_t load_offset_ = 0;
    std::vector<std::uint8_t> code_;
};

bool resource_span_call(types::InstantiationTable& table, types::MethodId caller,
                        types::MethodId target, std::uint32_t offset);
bool resource_reader_field(types::InstantiationTable& table, types::MethodId caller,
                           types::FieldId field, std::uint32_t offset);
bool resource_reader_call(types::InstantiationTable& table, types::MethodId caller,
                          types::MethodId target, std::uint32_t offset);

}  // namespace novaclr::bcl::net10

#endif
