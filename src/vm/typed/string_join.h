#ifndef NOVACLR_VM_TYPED_STRING_JOIN_H
#define NOVACLR_VM_TYPED_STRING_JOIN_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

// String.Join, String.Concat and StringBuilder.AppendJoin over read-only
// reference spans. Separator and element identities survive stack projection.
bool bind_string_join(const BindingRequest& request, Call& result);

}  // namespace novaclr::vm::typed

#endif
