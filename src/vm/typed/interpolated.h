#ifndef NOVACLR_VM_TYPED_INTERPOLATED_H
#define NOVACLR_VM_TYPED_INTERPOLATED_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"

#include <string>

namespace novaclr::vm::typed {

enum class Interpolation : uint32_t {
    Create, AppendLiteral, AppendText, AppendSpan, Clear, Snapshot, Finish,
    StringCreate, EndAppend, EndLine, TryWrite, Text,
    // Add the ECMA-335 primitive tag to retain the exact MethodSpec type.
    Scalar = 32
};

bool bind_interpolated(const BindingRequest& request, Call& result);
bool bind_constrained_interpolated(const Module& module, uint32_t token, uint32_t constraint, Call& result);
std::u16string interpolation_scalar(uint32_t id, Number number, std::u16string_view format);

}  // namespace novaclr::vm::typed
#endif
