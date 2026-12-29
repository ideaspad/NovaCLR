#ifndef NOVACLR_VM_TYPED_LINKED_TEXT_MOVE_H
#define NOVACLR_VM_TYPED_LINKED_TEXT_MOVE_H

#include "vm/typed/linked_list_item.h"

#include <string_view>

namespace novaclr::vm::typed {

// Invoke the same verified SpanHelpers.Memmove used for SZArrays. Source
// and destination are distinct invocation-local UTF-16 buffers. All offsets
// are in bytes, as in the verified callee.
class LinkedTextMove final {
public:
    LinkedTextMove(const Module& core, const Method& caller, const Instruction& site);
    // Array.Copy(Array, Array, int) starts one level above Memmove.
    LinkedTextMove(const Module& core, const Method& caller, const Instruction& site, const Method& copy);
    size_t bytes() const;
    void execute(const Method& caller, const Instruction& site, uint32_t depth,
                 std::u16string_view source, size_t first, std::u16string& target, size_t last,
                 size_t bytes, const interp::Options& options, interp::Result& result,
                 LinkedListItem::Trace* trace) const;

private:
    using Plan = LinkedListItem::ArrayMove;
    std::shared_ptr<const Plan> plan_;
    const Method* caller_;
    const Instruction* site_;
};

}  // namespace novaclr::vm::typed
#endif
