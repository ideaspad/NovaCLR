#ifndef NOVACLR_VM_TYPED_CUSTOM_EXCEPTION_H
#define NOVACLR_VM_TYPED_CUSTOM_EXCEPTION_H

#include <cstdint>
#include <string_view>

namespace novaclr::vm::typed {

struct Module;
struct Plan;

struct Call;

// The import resolver supplies a public base class and one constructor
// definition in its own image. The binder checks the actual call in the
// child, then validates both forwarding chains with a shared layout budget.
struct ExceptionBaseConstructor {
    const Module& module;
    uint32_t reference;
    uint32_t definition;
    uint32_t method;
};

Call bind_derived_exception(const Module& source, uint32_t token, uint32_t caller,
                            const ExceptionBaseConstructor& parent);

// Only framework TypeRefs with a verified assembly identity resolve here.
const char* framework_exception_name(const Module& module, uint32_t token);
// C# untyped catch clauses carry a System.Object TypeRef. This does not
// make Object an exception base or permit arbitrary objects to be thrown.
bool catch_all(const Module& module, uint32_t token);
// arity 0 = (), 1 = (String message), 2 = (String message, Exception inner).
// The binding layer must still check the MemberRef signature and its scope.
bool supports_exception_ctor(const Module& module, uint32_t token, unsigned arity);
// Use the fully qualified framework name. A null message pointer means
// the text cannot be supplied by the catalog, e.g. a loader error localized
// by the OS. Arity > 0 is for an explicit null String, never an empty String.
const char* default_exception_message(std::string_view name, unsigned arity = 0) noexcept;
// Return the unsigned 32-bit pattern, or zero for an unknown type.
uint32_t exception_hresult(std::string_view name) noexcept;

// Resolve an exception TypeDef chain to its verified framework TypeRef.
// A framework TypeRef resolves to itself. Unknown and unrelated types return 0.
uint32_t exception_base(const Module& module, uint32_t token);
bool exception_assignable(const Module& module, uint32_t expected, uint32_t actual);

// actual is the original local TypeDef, or 0 for a framework fault.
// For local exceptions Plan::exceptions must contain their framework base.
bool catches(const Plan& plan, uint32_t catch_type, uint32_t actual, const char* reason) noexcept;

}  // namespace novaclr::vm::typed

#endif
