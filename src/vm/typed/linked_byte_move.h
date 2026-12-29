#ifndef NOVACLR_VM_TYPED_LINKED_BYTE_MOVE_H
#define NOVACLR_VM_TYPED_LINKED_BYTE_MOVE_H

#include "vm/typed/plan.h"

#include <functional>
#include <memory>

namespace novaclr::vm::typed {

// Regions are borrowed for one synchronous invocation. No pointer crosses an
// IL boundary. Only the existing checked intrinsics can access their bytes.
class LinkedByteMove final {
public:
    LinkedByteMove(const Module& core, const Method& target);
    using Trace = std::function<void(const Method&, const Instruction&, const Method&, const char*)>;
    size_t bytes() const;
    // A single writable region retains both relative offsets. SpanHelpers
    // decides whether the extents overlap and whether pinning is necessary.
    struct Region {
        unsigned char* data;
        size_t size;
        size_t first;
        size_t last;
    };
    void run(Region region, size_t count, uint64_t& budget, uint32_t depth, const Trace& trace) const;
    void run(const unsigned char* source, unsigned char* destination, size_t count,
             uint64_t& budget, uint32_t depth, const Trace& trace) const;

private:
    void transfer(const unsigned char* source, Region region, size_t count, uint64_t& budget,
                  uint32_t depth, const Trace& trace) const;
    struct Graph;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
