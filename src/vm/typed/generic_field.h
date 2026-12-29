#ifndef NOVACLR_VM_TYPED_GENERIC_FIELD_H
#define NOVACLR_VM_TYPED_GENERIC_FIELD_H

#include "metadata/type_spec.h"
#include "vm/typed/plan.h"

#include <cstdint>
#include <vector>

namespace novaclr::vm::typed {

// definition and field.owner are real FieldDef and TypeDef tokens. Static
// identity also includes the complete ordered set of declaring arguments.
struct ClosedField {
    uint32_t definition;
    Field field;
    std::vector<Type> declaring_arguments;
    const Module* source = nullptr;
    uint32_t reference = 0; // TypeRef in the calling image, zero for local owners.
};

// Ordinary classes can store the same constructed references without an
// enclosing type-argument scope. Other signatures keep their original binder.
Type declared_reference_field(const Module& module, uint32_t owner, const metadata::TypeNode& shape);

// A MemberRef compiled against storage may now resolve to a literal or a
// field removed from its referenced declaring class. Such a reference has
// a nominal stack type but no address or initialization.
bool bind_imported_literal_access(const Module& module, const Instruction& ins,
                                  ManagedCalls* dependencies, Call& binding);

// Verify that a non-generic imported static owner derives from System.Object
// through accessible, non-sealed, non-generic class bases. Throws ir::Error
// attributed to the defining image when a base dependency is unavailable or invalid.
void validate_imported_static_base(const Image& source, uint32_t owner, ManagedCalls& images,
                                   uint32_t fallback_token, const Image* fallback_image);

// caller is a MethodDef in module. Arguments are from its validated closure.
// A MemberRef binds on its open signature before any field type substitution.
// The caller must check initonly writes against the closed initializer identity.
ClosedField close_static_field(const Module& module, uint32_t token,
                               const std::vector<Type>& method_arguments,
                               const std::vector<Type>& declaring_arguments,
                               uint32_t caller, ManagedCalls* dependencies = nullptr);

// Uses the same exact MemberRef matching and caller access checks. The
// receiver and physical field key must additionally agree with the owner.
ClosedField close_instance_field(const Module& module, uint32_t token,
                                 const std::vector<Type>& method_arguments,
                                 const std::vector<Type>& declaring_arguments,
                                 uint32_t caller);
ClosedField close_instance_field(const Module& module, uint32_t token,
                                 const std::vector<Type>& method_arguments,
                                 const std::vector<Type>& declaring_arguments,
                                 uint32_t caller, ManagedCalls* dependencies);

// Struct values use the same closed type in the frame, field receiver and
// value pool. A reference type keeps its existing closed object projection.
Type closed_value_receiver(const Module& module, const ClosedField& field);
void validate_value_owner(const Module& module, Type value, ManagedCalls* dependencies);

}  // namespace novaclr::vm::typed
#endif
