#ifndef NOVACLR_VM_TYPED_VARARGS_H
#define NOVACLR_VM_TYPED_VARARGS_H

#include <cstdint>

namespace novaclr::vm::typed {

struct BindingRequest;
struct Call;

enum class VarArgOp : uint32_t {
    Constructor, PointerConstructor, End, Remaining, Next, NextWithType, Equals, Hash, NextType
};

bool bind_varargs(const BindingRequest& request, Call& result);

}  // namespace novaclr::vm::typed
#endif
