#ifndef NOVACLR_VM_TYPED_LINKED_CONVERSION_CALLSITE_H
#define NOVACLR_VM_TYPED_LINKED_CONVERSION_CALLSITE_H

#include "vm/typed/linked_conversion.h"
#include "vm/typed/linked_method_spec.h"

namespace novaclr::vm::typed {

// Authenticate the constrained receiver in the caller's namespace before
// resolving its CoreLib TypeDef and the physical INumberBase implementation.
std::shared_ptr<const LinkedScalarConversion> constrained_value_result(
    const Module& source, const Method& caller, const Instruction& call, const LinkedArguments& arguments,
    const metadata::AssemblyCatalog& catalog, const Module& core, const metadata::TypeNode& receiver,
    metadata::ElementType input, const BindOperator& bind_operator);

// Bind a constrained. call to a static generic conversion in an external
// module. The source caller and CoreLib must be registered in one catalog.
// Keep both images alive. The caller owns outer argument evaluation, the
// call instruction charge and any EH or tracing at that instruction.
class LinkedConversionCallsite final {
public:
    LinkedConversionCallsite(const Module& source, const Method& caller, uint32_t il,
                             const LinkedArguments& arguments, const metadata::AssemblyCatalog& catalog,
                             const Module& core);

    const metadata::ClosedMethodSpec& declaration() const noexcept { return declaration_; }
    const LinkedScalarConversion& conversion() const noexcept { return plan_; }
    const Method& method() const noexcept { return plan_.method(); }
    metadata::ElementType input() const noexcept { return declaration_.arguments.front().kind; }
    metadata::ElementType output() const noexcept { return declaration_.declaring_arguments.front().kind; }
    size_t bytes() const noexcept { return plan_.bytes(); }

    [[nodiscard]] interp::Result execute_bits(metadata::ElementType type, uint64_t value, uint64_t& result,
                                              const interp::Options& options = {}) const {
        return plan_.execute_bits(type, value, result, options);
    }

private:
    metadata::ClosedMethodSpec declaration_;
    LinkedScalarConversion plan_;
};

// The method argument in the caller's MethodSpec is a real value TypeRef.
// Resolve it through the same catalog as the constrained interface, retain
// the origin token, and expose its normalized CoreLib TypeDef to the plan.
class LinkedHalfConversionCallsite final {
public:
    LinkedHalfConversionCallsite(const Module& source, const Method& caller, uint32_t il,
                                 const LinkedArguments& arguments, const metadata::AssemblyCatalog& catalog,
                                 const Module& core);

    const metadata::ClosedMethodSpec& declaration() const noexcept { return declaration_; }
    const LinkedHalfConversion& conversion() const noexcept { return plan_; }

private:
    metadata::ClosedMethodSpec declaration_;
    LinkedHalfConversion plan_;
};

}  // namespace novaclr::vm::typed

#endif
