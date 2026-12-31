#ifndef NOVACLR_TYPES_STATIC_DISPATCH_H
#define NOVACLR_TYPES_STATIC_DISPATCH_H

#include "instantiation.h"

namespace novaclr::types {

// Bind constrained. call against one exact, closed static interface slot.
// The caller checks accessibility on the declaration and prepares the
// selected implementation as an ordinary static call, without a receiver.
MethodId resolve_static_interface(InstantiationTable& table, TypeId receiver, MethodId declaration);

}  // namespace novaclr::types

#endif
