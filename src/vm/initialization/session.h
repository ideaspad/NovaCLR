#ifndef NOVACLR_VM_INITIALIZATION_SESSION_H
#define NOVACLR_VM_INITIALIZATION_SESSION_H

#include "gc/heap.h"
#include "interp/execute.h"

#include <cstdint>
#include <vector>

namespace novaclr::vm::initialization {

// Internal single-owner experiment: one static readonly int[] field and one
// accessor per isolated session. The image and heap must outlive the session.
// Construction verifies both bodies and the entire scalar dependency graph
// before the first allocation. Throws ir::Error or metadata::ParseError.
class Session final {
public:
    Session(const metadata::Image& image, const metadata::Method& reader, gc::Heap& heap);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    const ir::Program& scalar() const noexcept { return scalar_; }
    const metadata::Method& initializer() const noexcept { return *initializer_; }
    uint32_t attempts() const noexcept { return attempts_; }
    // On failed initialization, return the cached wrapper and retain the
    // inner method, IL offset and cause separately. Never re-enter the body.
    const interp::Result& cause() const noexcept { return cause_; }
    interp::Result read(const interp::Options& options);

private:
    enum class State { Cold, Running, Ready, Failed };
    enum class Op { Constant, NewArray, Copy, Call, Set, Publish, Load, Get, Return };
    struct Instruction {
        Op op;
        uint32_t offset;
        uint32_t slot;
        uint32_t operand;
    };
    class Verifier;
    using Code = std::vector<Instruction>;
    interp::Result run(const Code& code, const metadata::Method& method,
                       const interp::Options& options);
    interp::Result ensure(const interp::Options& options);

    gc::Heap& heap_;
    const metadata::Method& reader_;
    const metadata::Method* initializer_ = nullptr;
    Code access_;
    Code body_;
    ir::Program scalar_;
    gc::Handle root_;
    State state_ = State::Cold;
    uint32_t attempts_ = 0;
    interp::Result cause_{};
};

}  // namespace novaclr::vm::initialization

#endif
