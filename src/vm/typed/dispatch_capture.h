#ifndef NOVACLR_VM_TYPED_DISPATCH_CAPTURE_H
#define NOVACLR_VM_TYPED_DISPATCH_CAPTURE_H

#include "vm/typed/plan.h"

#include <array>
#include <string>

namespace novaclr::vm::typed {

// This closed call graph only passes execution-local handles. The two
// ObjectHandleOnStack arguments designate locals of CaptureDispatchState.
struct DispatchCapture {
    enum Body { Capture, Guard, Reject, Constructor, Base, Freeze, State, Count };
    struct Code {
        const Method* method = nullptr;
        std::vector<Instruction> instructions;
    };
    const Image* image = nullptr;
    std::array<Code, Count> code{};
    std::u16string parameter;

    static DispatchCapture bind(const Module& core, uint32_t capture, uint32_t reject);
};

}  // namespace novaclr::vm::typed

#endif
