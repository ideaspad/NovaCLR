#ifndef NOVACLR_VM_TYPED_PATH_VALUE_H
#define NOVACLR_VM_TYPED_PATH_VALUE_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/strings.h"

namespace novaclr::vm::typed {

bool bind_path_value(const BindingRequest& request, Call& result);
bool bind_path_field(const Module& module, uint32_t token, Call& result);

// A span result is a slice of the caller's original buffer, never a view
// into temporary normalized text.
struct PathPart {
    std::u16string_view text;
    uint32_t id;
};
struct PathResult {
    uint32_t value = 0;
    uint32_t offset = 0;
    uint32_t count = 0;
};
struct NullPathArgument {
    std::u16string_view parameter;
    bool invalid = false;
};
PathResult path_value(const Call& call, const std::vector<PathPart>& parts, StringPool& strings);

}  // namespace novaclr::vm::typed

#endif
