#ifndef NOVACLR_VM_TYPED_STRONG_BOX_H
#define NOVACLR_VM_TYPED_STRONG_BOX_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

bool bind_strong_box(const BindingRequest& request, Call& result);
bool bind_strong_field(const Module& module, uint32_t token, Call& result);

}  // namespace novaclr::vm::typed
#endif
