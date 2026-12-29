#ifndef NOVACLR_VM_TYPED_TASK_SPAN_H
#define NOVACLR_VM_TYPED_TASK_SPAN_H

#include "vm/typed/plan.h"

#include <cstdint>

namespace novaclr::vm::typed {

struct Module;
struct BindingRequest;
struct Call;

enum class TaskSpanOp : uint32_t {
    InlineRef = 1, InlineView, Convert, Empty, Slice, Item, Length, IsEmpty
};

enum class InlineArrayOp : uint32_t {
    ElementRef = 1, FirstElementRef, AsReadOnlySpan, AsSpan
};

bool task_inline_type(const Module& module, uint32_t type);
bool bind_task_inline(const Module& module, uint32_t token, Call& result);
bool bind_user_inline_array(const Module& module, uint32_t token, Call& result);
bool bind_task_span(const BindingRequest& request, Call& result);

uint32_t inline_array_capacity(const Module& module, uint32_t type);
bool inline_buffer_valid(uint32_t encoded);
Type inline_buffer_type(const Module& module, uint32_t type, uint8_t element_tag);
Type inline_buffer_element_address(uint8_t element_tag);
Type inline_buffer_span(uint8_t element_tag, bool readonly);
bool bind_inline_array(const Module& module, uint32_t token, Call& result);

}  // namespace novaclr::vm::typed
#endif
