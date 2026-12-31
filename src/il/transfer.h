#ifndef NOVACLR_IL_TRANSFER_H
#define NOVACLR_IL_TRANSFER_H

#include "il/decode.h"
#include "il/verify.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace novaclr::il {

// Op::Nop retains the ordinary scalar lowering selected by the verifier.
// Consume pop, optionally clear the stack, then push output unless Void.
// Dup leaves the original on the stack and adds one new copy.
struct Transition {
    ir::Op op = ir::Op::Nop;
    ir::ManagedOp managed = ir::ManagedOp::Copy;
    std::uint32_t pop = 0;
    ir::ValueType output;
    bool clear_stack = false;
    ir::Numeric numeric = ir::Numeric::None;
    // Tokenless array and indirect operations retain the actual referent.
    // An unsigned load can have a different result type from its storage.
    ir::ValueType storage{};
};

std::optional<ir::ManagedOp> binding_for(const Decoded& ins);

// Stack entries are in bottom-to-top order. The caller caches bindings per
// instruction and owns stack merging, root maps and the assignment state.
// The optional immediate successor selects the precision of conv.r.un.
Transition transfer(const ManagedInput& input, const Decoded& ins,
                    const std::vector<ir::ValueType>& stack,
                    const ir::ManagedBinding* binding, void* context, const Decoded* next = nullptr);

}  // namespace novaclr::il

#endif
