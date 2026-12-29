#ifndef NOVACLR_VM_TYPED_LINKED_METHOD_SPEC_H
#define NOVACLR_VM_TYPED_LINKED_METHOD_SPEC_H

#include "metadata/generic_constraints.h"
#include "vm/typed/linked_scalar.h"

namespace novaclr::vm::typed {

// Bind a public static declaration from an external MethodSpec or a
// MemberRef on a constructed TypeSpec. The caller supplies its original
// token and CLI arguments in the scope of the calling method. A named
// Half argument requires both the original TypeRef and its caller image.
// The separate local_scalar_spec projection below remains scalar-only.
// Register the source and any forwarders in catalog. The target and any
// further definitions must have readable views (AssemblyCatalog::add_view).
//
// Module keys in the result belong to this catalog. Retain the full
// ClosedMethodSpec, including argument origins, when projecting a call.
// This does not verify a constrained. receiver, select an implementation,
// or authorize execution. Throws metadata::ParseError on failure.
metadata::ClosedMethodSpec linked_method_spec(const Module& source, const Method& caller,
                                              uint32_t token, const LinkedArguments& arguments,
                                              const metadata::AssemblyCatalog& catalog);

// A typed caller can have non-scalar arguments outside the selected slot.
// Check the full source types and constraints without erasing those arguments.
// The returned trees still require the caller's normal projection and checks.
metadata::ClosedMethodSpec linked_method_spec(const Module& source, const Function& caller,
                                              uint32_t token, const metadata::AssemblyCatalog& catalog);

// Project a local static MethodSpec (or a MemberRef on a local generic
// type) into the next frame's two scalar scopes. The caller supplies the
// actual call operand from verified IL. This resolution neither checks
// stack compatibility nor permits invoking an arbitrary method body.
LinkedTarget local_scalar_spec(const Module& source, const Method& caller, uint32_t token,
                               const LinkedArguments& arguments = {});

}  // namespace novaclr::vm::typed

#endif
