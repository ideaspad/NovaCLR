#ifndef NOVACLR_BCL_NET10_STRING_CONSTRUCTOR_H
#define NOVACLR_BCL_NET10_STRING_CONSTRUCTOR_H

#include "ir/checked.h"
#include "types/instantiation.h"

#include <optional>
#include <vector>

namespace novaclr::bcl::net10 {

struct StringMethod {
    types::MethodId id;
    const ir::CheckedMethod* body;
};

// A descriptor of a private field or allocator does not authorize a write.
// Check every consumer in the complete typed closure before execution.
void validate_string_construction(const types::InstantiationTable& table,
                                  const std::vector<StringMethod>& methods);
ir::Fact literal_length(types::InstantiationTable& table, const ir::ManagedBinding& binding,
                        const ir::Fact* args, std::uint32_t count);

bool is_string_copy_source(const types::InstantiationTable& table, types::MethodId caller,
                           types::FieldId field, std::uint32_t offset);

// A verified projection of a rooted, read-only string view. Its caller can
// neither observe a raw address nor acquire permission to mutate the owner.
bool returns_string_view(types::InstantiationTable& table, types::MethodId caller);
// A typed identity service may preserve a byte view into the first element.
// The original owner, read rights and logical byte bounds remain unchanged.
bool is_string_byte_view(const types::InstantiationTable& table, types::MethodId caller,
                         const ir::ManagedBinding& binding, std::uint32_t offset);
bool concat_allocator(const types::InstantiationTable& table, types::MethodId caller,
                      std::uint32_t offset);

// Only newobj on the authenticated ReadOnlySpan<char> constructor can request
// this private factory. Neither operation is a general method alias.
types::MethodId string_factory(types::InstantiationTable& table, types::MethodId constructor);
types::MethodId array_string_factory(types::InstantiationTable& table, types::MethodId constructor);
types::MethodId managed_string_factory(types::InstantiationTable& table, types::MethodId constructor);
bool is_string_fill(const types::InstantiationTable& table, types::MethodId caller,
                    types::FieldId field, std::uint32_t offset);
bool is_string_store(const types::InstantiationTable& table, types::MethodId caller,
                     types::FieldId field, std::uint32_t offset);
std::optional<ir::CheckedMethod> project_string_allocator(types::InstantiationTable& table,
                                                           types::MethodId caller);

}  // namespace novaclr::bcl::net10

#endif
