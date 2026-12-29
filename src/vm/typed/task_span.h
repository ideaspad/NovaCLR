#ifndef NOVACLR_VM_TYPED_TASK_SPAN_H
#define NOVACLR_VM_TYPED_TASK_SPAN_H

#include <cstdint>

namespace novaclr::vm::typed {

struct Module;
struct BindingRequest;
struct Call;

enum class TaskSpanOp : uint32_t {
    InlineRef = 1, InlineView, Convert, Empty, Slice, Item, Length, IsEmpty
};

bool task_inline_type(const Module& module, uint32_t type);
bool bind_task_inline(const Module& module, uint32_t token, Call& result);
bool bind_task_span(const BindingRequest& request, Call& result);

}  // namespace novaclr::vm::typed
#endif
