#ifndef NOVACLR_VM_TYPED_LINKED_STREAM_ARRAY_H
#define NOVACLR_VM_TYPED_LINKED_STREAM_ARRAY_H

#include "vm/typed/linked_array_empty.h"
#include "vm/typed/linked_builder_append.h"

#include <functional>

namespace novaclr::vm::typed {

// Two static byte[] factories used by CoreLib stream IL. Both reuse the same
// verified bodies as other callers. Only the issuing frame owns the result.
class LinkedStreamArray final {
public:
    using Allocate = std::function<uint32_t(uint32_t)>;
    using Trace = LinkedBuilderAppend::Trace;
    LinkedStreamArray(const Module& core, const Method& method);
    const Method& target() const { return method_; }
    const LinkedArrayEmpty* empty() const { return empty_.get(); }
    size_t bytes() const;
    uint32_t run(uint32_t length, const Allocate& issue, uint64_t& remaining, uint32_t depth, Trace* trace) const;

private:
    const Method& method_;
    std::unique_ptr<const LinkedArrayEmpty> empty_;
    std::shared_ptr<const LinkedBuilderAppend::Program> allocation_;
};

}  // namespace novaclr::vm::typed
#endif
