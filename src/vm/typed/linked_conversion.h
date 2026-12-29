#ifndef NOVACLR_VM_TYPED_LINKED_CONVERSION_H
#define NOVACLR_VM_TYPED_LINKED_CONVERSION_H

#include "interp/execute.h"
#include "metadata/type_spec.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/static_interface_target.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>

namespace novaclr::vm::typed {

// Delegate verified managed calls of up to three operands to the same Execution.
// The graph owns each argument's exact signature. Results here are a
// scalar payload or a handle in that Execution's Decimal pool.
using BindOperator = std::function<std::shared_ptr<const LinkedGraph>(const Method&)>;
using OperatorArguments = std::array<uint64_t, 3>;
using RunOperator = std::function<uint64_t(const LinkedFunction&, const Instruction&, const LinkedFunction&,
                                           const OperatorArguments&, uint32_t, uint64_t&)>;

// The dependency registry supplies a previously resolved, closed physical
// target. Its immutable CoreLib image must outlive this plan and its results.
// The caller charges its own call instruction, passes the remaining depth and
// budget and records the outer edge. Nested calls are charged and traced here.
class LinkedConversion final {
public:
    LinkedConversion(const Module& core, const LinkedTarget& target);
    [[nodiscard]] interp::Result execute(int32_t value, const interp::Options& options = {}) const;
    size_t bytes() const noexcept {
        size_t total = 0;
        for (const auto& fn : bodies_) total += fn.method->il_size;
        return total;
    }

    // Read the low storage bits of the exact closed CLI argument. Publish
    // evaluation-stack bits only on success (small signed values extend to
    // I4, not I8). The legacy execute() entry accepts Int32 only. Here the
    // Result carries status, steps and provenance. The value is in output.
    [[nodiscard]] interp::Result execute_bits(metadata::ElementType element, uint64_t value, uint64_t& output,
                                              const interp::Options& options = {}) const;

private:
    friend class LinkedScalarConversion;
    friend class LinkedHalfConversion;
    struct Helpers;
    struct Execution;
    enum Body : uint32_t {
        Entry, FromHandle, Equality, Count, ConvertFrom = Count, ConvertTo, LimitGetter,
        ForwardTo, Unary, IntegerWrapper
    };
    LinkedConversion(const Module&, const LinkedTarget&, const Helpers*);
    void probe(const Helpers*, uint8_t argument) const;
    interp::Result invoke(metadata::ElementType, uint64_t, uint64_t&, const interp::Options&, const Helpers*,
                          const RunOperator* = nullptr, uint64_t* upper = nullptr, uint64_t second = 0,
                          uint64_t third = 0) const;

    std::array<Function, Count> bodies_;
    uint32_t scalar_ = 0;
    uint32_t variable_ = 0;
    uint32_t field_ = 0;
};

// Integer, Single and Double values are always carried as CLI storage bits.
// The selected numeric opcode determines the interpretation of those bits.
// The immutable CoreLib supplied by the binding registry must outlive the plan.
// The output and budget contracts are identical to LinkedConversion above.
class LinkedScalarConversion final {
public:
    LinkedScalarConversion(const Module& core, metadata::ElementType source, metadata::ElementType destination);
    LinkedScalarConversion(const Module& core, metadata::ElementType source, metadata::ElementType destination,
                            IntegerConversionMode mode);
    [[nodiscard]] interp::Result execute_bits(metadata::ElementType source, uint64_t value, uint64_t& output,
                                              const interp::Options& options = {}) const;
    LinkedScalarConversion(const Module& core, metadata::ElementType source, const metadata::TypeNode& destination,
                           IntegerConversionMode mode, const BindOperator& bind);
    LinkedScalarConversion(const Module& core, const LinkedTarget& op, const LinkedSignature& slots,
                           const BindOperator& bind);
    [[nodiscard]] interp::Result execute_wide(metadata::ElementType source, uint64_t value, uint64_t& lower,
                                              uint64_t& upper, const interp::Options& options) const;
    [[nodiscard]] interp::Result execute_named(metadata::ElementType source, uint64_t value, uint64_t& output,
                                               const interp::Options& options, const RunOperator& run,
                                               uint64_t second = 0, uint64_t third = 0) const;
    const Method& method() const noexcept;
    size_t bytes() const noexcept;

private:
    friend class LinkedGraph;
    friend class LinkedHalfConversion;
    LinkedScalarConversion(const Module& core, const metadata::TypeNode& source,
                           metadata::ElementType destination, IntegerConversionMode mode,
                           const Method* integer_wrapper = nullptr, const BindOperator& bind = {});
    explicit LinkedScalarConversion(const Module& core, const LinkedTarget& self) : entry_(core, self) {}
    std::shared_ptr<const LinkedConversion::Helpers> helpers_;
    LinkedConversion entry_;
};

// The source is the exact System.Half TypeDef of this CoreLib. Its single
// field is passed by value as two storage bytes. The CLI primitive UInt16
// remains a distinct type in both dispatch and managed code.
class LinkedHalfConversion final {
public:
    LinkedHalfConversion(const Module& core, const metadata::TypeNode& source, metadata::ElementType destination,
                         IntegerConversionMode mode);
    LinkedHalfConversion(const Module& core, metadata::ElementType destination, const Method& integer_wrapper,
                         const BindOperator& bind);
    [[nodiscard]] interp::Result execute_bits(uint16_t storage, uint64_t& output,
                                              const interp::Options& options = {}) const;
    const Method& method() const noexcept { return plan_.method(); }
    size_t bytes() const noexcept { return plan_.bytes(); }

private:
    friend class novaclr::vm::ManagedCalls;
    // The registry aliases the already bound plan. Only this facade may
    // construct it from a named TypeDef, keeping the scalar API unchanged.
    LinkedSignature slots() const;
    LinkedScalarConversion plan_;
};

// Preserve the stricter integer-only API including its cross-type rule for
// CreateChecked. Floating-point bindings must use the scalar interface.
class LinkedIntegerConversion final {
public:
    LinkedIntegerConversion(const Module& core, metadata::ElementType source, metadata::ElementType destination,
                            IntegerConversionMode mode = IntegerConversionMode::Checked);
    [[nodiscard]] interp::Result execute_bits(metadata::ElementType source, uint64_t value, uint64_t& output,
                                              const interp::Options& options = {}) const {
        return plan_.execute_bits(source, value, output, options);
    }
    const Method& method() const noexcept { return plan_.method(); }
    size_t bytes() const noexcept { return plan_.bytes(); }

private:
    LinkedScalarConversion plan_;
};

}  // namespace novaclr::vm::typed

#endif
