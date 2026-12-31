#ifndef NOVACLR_TYPES_DISPATCH_MAP_H
#define NOVACLR_TYPES_DISPATCH_MAP_H

#include "instantiation.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace novaclr::types {

enum class DispatchKind {
    Virtual, BoxedValue, ConstrainedReference, ConstrainedValue, StaticInterface
};

enum class ReceiverAction { Object, Dereference, BorrowValue, Unbox, Box, None };

struct DispatchTarget {
    MethodId method;
    ReceiverAction receiver;
    bool explicit_implementation;
};

// Return the same interface MethodDef closed over a compatible implemented
// interface, or zero. Only queried after exact slot lookup at this level.
MethodId variant_interface_slot(InstantiationTable& instances, MethodId requested, TypeId implemented);

// Cold lookup in one table. The caller supplies a validated concrete runtime
// type and its storage kind, or the constrained implementor for a static slot.
// Never infers value-type status from a name. Does not grant access, publish
// code, initialize a type, materialize a delegate or perform a null check.
DispatchTarget resolve_dispatch(InstantiationTable& instances, MethodId declaration,
                                TypeId receiver, DispatchKind kind,
                                std::uint32_t work_limit = 65536);

// Return the declaration's formal index for each target owner argument
// after a closed generic instance dispatch. Distinct VAR positions remain
// distinct even when their actual arguments happen to compare equal.
// The caller must separately match method arguments and the call token.
std::optional<std::vector<std::uint32_t>> virtual_owner_map(InstantiationTable& table,
    MethodId declaration, MethodId target, std::uint32_t& remaining_work);

// Verify a generic static slot with distinct formal method variables.
// Only a closed invocation can acquire the actual target and run its body.
void verify_static_witness(InstantiationTable& instances, TypeId contract, std::uint32_t token,
                           TypeId receiver, std::uint32_t& remaining);

// As above, with a shared budget for all static slots in one constraint proof.
MethodId resolve_static_slot(InstantiationTable& instances, MethodId declaration,
                             TypeId receiver, std::uint32_t& remaining);

// Runtime callvirt after the VM null check. A constrained value passes its
// precise unboxed TypeId. A constrained reference passes the runtime TypeId
// after dereferencing the source address (possibly a boxed value).
DispatchTarget resolve_virtual(InstantiationTable& instances, MethodId declaration,
                               TypeId actual_receiver, TypeId constraint = 0,
                               std::uint32_t work_limit = 65536);

// True when target is an authenticated CoreLib System.SZArrayHelper<T> body
// mapped from one of the five closed synthetic SZ-array generic interfaces.
bool is_szarray_helper_dispatch(const InstantiationTable& table,
                                MethodId declaration, MethodId target);

}  // namespace novaclr::types

#endif
