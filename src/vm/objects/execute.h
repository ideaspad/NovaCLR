#ifndef NOVACLR_VM_OBJECTS_EXECUTE_H
#define NOVACLR_VM_OBJECTS_EXECUTE_H

#include "bcl/net10/corelib.h"
#include "gc/heap.h"
#include "metadata/image.h"

#include <cstdint>

namespace novaclr::vm::objects {

struct Result {
    int32_t status = 0;
    int32_t value = 0;  // Only valid on success.
    uint32_t token = 0;
    uint32_t il_offset = 0;
    const char* reason = nullptr;
    uint64_t steps = 0;
    uint64_t allocations = 0;
    uint64_t base_calls = 0;
    uint64_t scalar_calls = 0;
    uint64_t stores = 0;
    uint64_t loads = 0;
};

// Internal straight-line object subset. Borrow the activated implementation,
// immutable module and exclusive heap for the duration of this call.
Result execute(const bcl::net10::CoreLib& core, gc::Heap& heap, const metadata::Image& image,
               uint32_t entry_token, int32_t argument, uint64_t budget = 1'000'000,
               bool collect_at_calls = false);

}  // namespace novaclr::vm::objects

#endif
