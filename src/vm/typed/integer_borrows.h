#ifndef NOVACLR_VM_TYPED_INTEGER_BORROWS_H
#define NOVACLR_VM_TYPED_INTEGER_BORROWS_H

#include "metadata/type_spec.h"
#include "vm/typed/plan.h"

#include <algorithm>

namespace novaclr::vm::typed {

// Native integers share a carrier with I4 or I8 but retain distinct tags.
inline bool tagged_reference(Type type) {
    using Element = metadata::ElementType;
    if (type.token == static_cast<uint8_t>(Element::NativeInt) ||
        type.token == static_cast<uint8_t>(Element::NativeUInt))
        return type.kind == (sizeof(void*) == 4 ? Kind::ByRef : Kind::NativeAddress);
    return type.kind == Kind::NativeAddress &&
           (type.token == static_cast<uint8_t>(Element::I8) || type.token == static_cast<uint8_t>(Element::U8));
}

inline bool floating_reference(Type type) {
    return type.kind == Kind::NativeAddress && (type.token == 12 || type.token == 13);
}

inline bool tagged_integer_parameters(const Signature& sig) {
    return std::any_of(sig.parameters.begin(), sig.parameters.end(),
        [](Type type) { return narrow_integer_reference(type) || tagged_reference(type) || type == Type{Kind::ByRef, 9}; });
}

// Local non-virtual instance methods and delegates may carry checked
// wide integer, floating-point or reference-slot managed borrows.
inline bool delegate_borrow_parameters(const Signature& sig) {
    return std::any_of(sig.parameters.begin(), sig.parameters.end(), [](Type type) {
        return narrow_integer_reference(type) || tagged_reference(type) ||
               type == Type{Kind::ByRef, 2} || type == Type{Kind::ByRef, 9} ||
               floating_reference(type) || type.kind == Kind::StructReferenceAddress;
    });
}

// A local reference-type body and a delegate Invoke each have an implicit
// receiver. Neither may change how the explicit address slots are numbered.
inline bool integer_instance_method(const Module& module, const Method& method) {
    if (method.calling_convention != 0x20 || (method.flags & 0x2410u)) return false;
    const auto owner = module.owners.find(method.token);
    if (owner == module.owners.end()) return false;
    const auto info = module.classes.find(owner->second);
    if (info == module.classes.end() || info->second.generic || info->second.is_interface ||
        info->second.value_type) return false;
    if (info->second.delegate) {
        return method.name == "Invoke" && !method.il_size && method.impl_flags == 3 &&
               (method.flags & 0x47u) == 0x46u;
    }
    // Keep virtual slots separate until their dispatch checks directions.
    return method.il_size && !(method.flags & 0x1840u);
}

}  // namespace novaclr::vm::typed

#endif
