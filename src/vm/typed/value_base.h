#ifndef NOVACLR_VM_TYPED_VALUE_BASE_H
#define NOVACLR_VM_TYPED_VALUE_BASE_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

bool bind_value_base(const BindingRequest& request, Call& result);

// A zero receiver token checks only the caller's declaring/enclosing types.
bool value_base_access(const Module& module, uint32_t caller_method, uint32_t boxed_typedef, bool enum_owner);

}  // namespace novaclr::vm::typed

#endif
