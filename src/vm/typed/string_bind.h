#ifndef NOVACLR_VM_TYPED_STRING_BIND_H
#define NOVACLR_VM_TYPED_STRING_BIND_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

// Preserve the precise MemberRef shape. Only string/null values can fill
// object arguments here, and only a null IFormatProvider is accepted.
bool bind_strings(const BindingRequest& request, Call& result);
bool bind_string_empty(const Module& module, uint32_t token, Call& result);

}  // namespace novaclr::vm::typed

#endif
