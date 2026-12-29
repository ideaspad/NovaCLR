#ifndef NOVACLR_VM_TYPED_LINKED_MATH_HELPERS_H
#define NOVACLR_VM_TYPED_LINKED_MATH_HELPERS_H

#include "vm/typed/linked_manifest.h"
#include "vm/typed/plan.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace novaclr::vm::typed {

// Executes unmigrated System.Math, System.MathF, and primitive numeric helper
// overloads (DivRem out & tuple across sbyte..ulong/nint/nuint,
// Math.BigMul(long, long, out long), and FusedMultiplyAdd across Math/MathF/
// Single/Double) directly from verified .NET 10 System.Private.CoreLib.dll IL
// (and verified CoreLib InternalCall services for Math/MathF.FusedMultiplyAdd).
class LinkedMathHelpers final {
public:
    enum class ResultKind : uint8_t {
        I32,
        I64,
        F32,
        F64,
        PairI32,
        PairI64,
        TupleI32,
    };

    struct Outcome {
        ResultKind kind = ResultKind::I32;
        uint64_t first = 0;
        uint64_t second = 0;
        bool wrote_out = false;
        uint64_t out_value = 0;
        bool out_wide = false;
    };

    struct Program;

    static bool candidate(const Call& call) noexcept;
    static std::shared_ptr<const Program> compile_program(const Module& core);

    LinkedMathHelpers(std::shared_ptr<const Program> program, uint32_t target_token);

    const Method& target() const;
    const Image& image() const;
    size_t program_bytes() const;
    bool is_internal_call() const;
    uint8_t element_tag() const;

    Outcome execute(const uint64_t* args, size_t arg_count, uint64_t& budget,
                    uint32_t depth, const LinkedManifest::Trace& trace) const;

private:
    std::shared_ptr<const Program> program_;
    uint32_t entry_index_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
