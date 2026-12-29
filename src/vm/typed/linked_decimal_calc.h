#ifndef NOVACLR_VM_TYPED_LINKED_DECIMAL_CALC_H
#define NOVACLR_VM_TYPED_LINKED_DECIMAL_CALC_H

#include "interp/execute.h"
#include "vm/typed/decimal_value.h"
#include "vm/typed/linked_type_test.h"
#include "vm/typed/plan.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

class ArrayStatics;

struct DecimalCalcRequest {
    enum class Op : uint8_t {
        UnaryPlus, Add, Subtract, Multiply, Divide, Remainder, Increment, Decrement,
        Truncate, Floor, Ceiling,
        Round1, RoundDigits, RoundMode, RoundDigitsMode
    };
    Op op = Op::Add;
    bool math_owner = false;
    bool invalid_signature = false;
    uint32_t owner_assembly = 0; // AssemblyRef RID of System.Decimal / System.Math
    std::vector<uint32_t> decimal_refs; // every VALUETYPE token occupying a Decimal slot
    uint32_t mode_ref = 0;              // VALUETYPE token occupying MidpointRounding slot, if any

    static bool parse(const Module& module, uint32_t token, DecimalCalcRequest& out);
    Signature signature() const;
};

// Executes original .NET 10.0.14 System.Private.CoreLib IL for System.Decimal
// and System.Math decimal arithmetic and rounding declarations.
class LinkedDecimalCalc final {
public:
    struct Result {
        interp::Result execution;
        DecimalValues::Bits bits{};
        std::u16string message;
        std::u16string parameter;
    };
    using Trace = LinkedTypeTest::Trace;
    struct Program;

    static std::shared_ptr<const Program> bind_program(const Module& core);

    LinkedDecimalCalc(std::shared_ptr<const Program> program, uint32_t entry_token,
                      DecimalCalcRequest::Op op, bool math_owner);

    const Image& image() const;
    const Method& target() const;
    size_t bytes() const;
    DecimalCalcRequest::Op operation() const noexcept { return op_; }
    bool math_owner() const noexcept { return math_owner_; }
    Signature signature() const;
    bool matches(const Call& call, uint32_t token) const;

    [[nodiscard]] Result execute(ArrayStatics& statics, const DecimalValues::Bits* decimals,
                                 uint32_t decimal_count, const int32_t* scalars, uint32_t scalar_count,
                                 const interp::Options& options, Trace* trace = nullptr) const;

private:
    std::shared_ptr<const Program> program_;
    uint32_t entry_ = 0;
    DecimalCalcRequest::Op op_ = DecimalCalcRequest::Op::Add;
    bool math_owner_ = false;
};

}  // namespace novaclr::vm::typed

#endif
