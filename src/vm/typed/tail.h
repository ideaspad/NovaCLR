#ifndef NOVACLR_VM_TYPED_TAIL_H
#define NOVACLR_VM_TYPED_TAIL_H

#include "vm/typed/plan.h"

#include <algorithm>

namespace novaclr::vm::typed {

// Only self-contained numeric values may survive destruction of the caller.
// A tagged projection can require a conversion on entry or return.
inline bool tail_scalar(Type type) {
    return !type.token && (type.kind == Kind::I32 || type.kind == Kind::I64 ||
                           type.kind == Kind::F32 || type.kind == Kind::F64);
}

inline bool tail_signature(const Signature& sig) {
    return !sig.instance && (sig.result == Type{} || tail_scalar(sig.result)) &&
           std::all_of(sig.parameters.begin(), sig.parameters.end(), tail_scalar);
}

}  // namespace novaclr::vm::typed

#endif
