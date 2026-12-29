#ifndef NOVACLR_VM_SEMANTICS_EXCEPTIONS_H
#define NOVACLR_VM_SEMANTICS_EXCEPTIONS_H

#include "gc/heap.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace novaclr::vm::semantics {

struct Range {
    std::uint32_t begin;
    std::uint32_t end;  // exclusive IL offset
    bool contains(std::uint32_t offset) const { return begin <= offset && offset < end; }
};

struct Clause {
    Range guarded;
    Range handler;
    std::uint32_t catch_token;  // zero for finally, fault and filter
    std::uint32_t filter = UINT32_MAX;  // [filter, handler.begin)
    bool fault = false;

    bool catches() const { return catch_token != 0 || filter != UINT32_MAX; }
    Range block() const {
        return {filter == UINT32_MAX ? handler.begin : filter, handler.end};
    }
};

enum class RegionStatus { Ok, Malformed, Unsupported };

class Regions final {
public:
    // Accept one small or fat CLI EH section, without trailing padding. An
    // empty section means no clauses. The verifier still checks instruction
    // boundaries, branch legality, stacks and catch tokens against the module.
    RegionStatus decode(const std::uint8_t* section, std::size_t size_bytes,
                        std::uint32_t il_size);
    // Typed execution implements filter search and exceptional-only cleanup.
    // Legacy consumers must never interpret either as a finally.
    RegionStatus decode_typed(const std::uint8_t* section, std::size_t size_bytes,
                              std::uint32_t il_size);
    const std::vector<Clause>& clauses() const { return clauses_; }
    std::uint32_t il_size() const { return il_size_; }

private:
    RegionStatus read(const std::uint8_t* section, std::size_t size_bytes,
                      std::uint32_t il_size, bool extended);
    std::uint32_t il_size_ = 0;
    std::vector<Clause> clauses_;
};

struct Site {
    const Regions* regions;
    std::uint32_t il_offset;
};

enum class Action { Finally, Catch, Propagate, Resume };

struct Step {
    Action action;
    std::size_t frame;  // 0 is innermost, frame count means uncaught
    std::uint32_t il_offset;
};

// No managed execution or collection in the predicate. Use the frame's
// module and resolved exception type to check assignment compatibility.
using Matches = bool (*)(std::size_t frame, std::uint32_t token, void* state);

class Unwind final {
public:
    explicit Unwind(gc::Heap& heap) : heap_(heap) {}
    ~Unwind();
    Unwind(const Unwind&) = delete;
    Unwind& operator=(const Unwind&) = delete;

    // One plan per transfer. Search sees all original frames before any
    // finally executes. The plan roots the exception until teardown, even
    // across handler execution. Transfer the root before releasing the plan.
    bool raise(gc::Ref exception, const std::vector<Site>& stack, Matches matches, void* state);
    bool leave(Site source, std::uint32_t target);
    bool next(Step& out);
    bool exception(gc::Ref& out) const;

private:
    gc::Heap& heap_;
    gc::Handle root_{};
    std::vector<Step> steps_;
    std::size_t cursor_ = 0;
};

}  // namespace novaclr::vm::semantics
#endif
