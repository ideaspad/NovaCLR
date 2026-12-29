#ifndef NOVACLR_VM_SEMANTICS_BINDING_H
#define NOVACLR_VM_SEMANTICS_BINDING_H

#include "metadata/image.h"
#include "metadata/tables.h"

#include <cstdint>
#include <vector>

namespace novaclr::vm::semantics {

enum class Parameter { I32, I32Array, ReadOnlyI32Span };
enum class Intrinsic { ArrayToSpan, SpanItem };

// Borrow one parsed, immutable image for plan construction. Tokens are valid
// only in this module. The caller also checks the activated CoreLib profile.
class Bindings {
public:
    explicit Bindings(const metadata::Image& image);
    const metadata::Tables& tables() const { return tables_; }
    bool bind_method(const metadata::Method& method, std::vector<Parameter>& parameters) const;
    bool bind_intrinsic(uint32_t member_ref_token, Intrinsic& out) const;
    bool is_i32(uint32_t type_token) const;

private:
    const metadata::Image& image_;
    metadata::Tables tables_;
    std::vector<bool> excluded_types_;
};

}  // namespace novaclr::vm::semantics

#endif
