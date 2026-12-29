#ifndef NOVACLR_VM_TYPED_EXPRESSION_PROGRAM_H
#define NOVACLR_VM_TYPED_EXPRESSION_PROGRAM_H

#include <cstdint>
#include <vector>

namespace novaclr::vm::typed {

// Scalar expression programs belong to the image heap alongside delegates.
// No transient tree, boxed object or frame address is retained by a program.
struct ExpressionProgram {
    enum : uint32_t { Literal = 9, Copy = 46, SkipFalse = 100, SkipTrue, Jump };
    struct Instruction {
        uint32_t op; // ExpressionType for arithmetic, or a control operation above
        uint32_t dst;
        uint32_t left;
        uint32_t right;
        uint32_t pending; // live operands preceding this subexpression
    };

    std::vector<Instruction> code;
    uint32_t inputs = 0;
    uint32_t slots = 0;
    uint32_t result = 0;
    uint32_t max_stack = 0;
    bool prefer_interpretation = false;

    int32_t run(const std::vector<int32_t>& arguments, uint64_t& budget, uint32_t method, uint32_t il) const;
};

}  // namespace novaclr::vm::typed
#endif
