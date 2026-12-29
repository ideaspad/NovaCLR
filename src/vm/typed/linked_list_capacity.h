#ifndef NOVACLR_VM_TYPED_LINKED_LIST_CAPACITY_H
#define NOVACLR_VM_TYPED_LINKED_LIST_CAPACITY_H

#include "vm/typed/linked_list_item.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace novaclr::vm::typed {

// Reuse the verified List<Int32> exception graph and array mover. The
// capacity caller supplies the two selector constants from its own IL.
struct ListCapacityBoundary final {
    using Trace = LinkedListItem::Trace;
    void bind_range(const Module& core, const Method& caller, const Instruction& site, const Method& helper,
                    uint32_t argument, uint32_t resource);
    void bind_copy(const Module& core, const Method& caller, const Instruction& site, const Method& copy,
                   bool references = false);
    // Five-argument Array.Copy. Both offsets come from the calling IL.
    void bind_segment(const Module& core, const Method& caller, const Instruction& site, const Method& copy);
    void copy_segment(const Method& caller, const Instruction& site, std::vector<int32_t>& source, uint32_t from,
                      std::vector<int32_t>& destination, uint32_t to, uint32_t count,
                      interp::Result& result, const interp::Options& options, Trace* trace) const;
    size_t bytes() const;
    const LinkedListItem* failure() const { return failure_.get(); }

    void raise(const Method& caller, const Instruction& site, uint32_t argument, uint32_t resource, uint32_t depth,
               interp::Result& result, const interp::Options& options, Trace* trace) const;
    void copy(const Method& caller, const Instruction& site, std::vector<int32_t>& source,
              std::vector<int32_t>& destination, uint32_t count, uint32_t depth,
              interp::Result& result, const interp::Options& options, Trace* trace, uint32_t words,
              bool references = false) const;

private:
    uint32_t argument_ = 0;
    uint32_t resource_ = 0;
    std::shared_ptr<const LinkedListItem> failure_;
    std::shared_ptr<const LinkedListItem::ArrayMove> move_;
};

}  // namespace novaclr::vm::typed

#endif
