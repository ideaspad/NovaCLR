#ifndef NOVACLR_VM_TYPED_LINKED_LIST_SPAN_H
#define NOVACLR_VM_TYPED_LINKED_LIST_SPAN_H

#include "vm/typed/linked_scalar.h"
#include "vm/typed/span_bind.h"

#include <cstdint>
#include <vector>

namespace novaclr::vm::typed {

class IntLists;

// The dependency registry owns the immutable CoreLib image and supplies
// its closed static MethodDef. The caller retains the list invocation.
class LinkedListSpan final {
public:
    LinkedListSpan(const Module& core, const LinkedTarget& closed);
    const Method& target() const { return *body_.method; }
    const Image& image() const { return *body_.origin; }
    const Function& function() const { return body_; }
    SpanView execute(IntLists& lists, uint32_t id, uint64_t& fuel) const;

private:
    enum class Edge { None, Size, Items, DataReference, Constructor, Throw };
    Function body_;
    std::vector<Edge> edges_;
    SpanView run(IntLists* lists, uint32_t id, uint64_t& fuel, std::vector<bool>* visited,
                 bool inconsistent) const;
};

}  // namespace novaclr::vm::typed

#endif
