#ifndef NOVACLR_VM_SEMANTICS_EXECUTE_H
#define NOVACLR_VM_SEMANTICS_EXECUTE_H

#include "bcl/net10/corelib.h"
#include "gc/heap.h"
#include "metadata/image.h"

#include <cstdint>
#include <map>
#include <vector>

namespace novaclr::vm::semantics {

// One caller-owned store per context and immutable module. Keep the image
// alive until the store is discarded. Only validated static i32 fields.
struct StaticFields {
    explicit StaticFields(const metadata::Image& module) : image(module) {}
    const metadata::Image& image;
    std::map<std::uint32_t, std::int32_t> values;
};

struct Result {
    std::int32_t status = 0;
    std::int32_t value = 0;  // Valid only on success
    std::uint32_t token = 0;
    std::uint32_t il_offset = 0;
    const char* reason = nullptr;
    std::uint64_t steps = 0;
    std::uint64_t allocations = 0;
    std::uint64_t calls = 0;
    std::uint64_t conversions = 0;
    std::uint64_t indexers = 0;
    std::uint64_t indirect_loads = 0;
    std::uint64_t finally_entries = 0;
    std::uint64_t catch_entries = 0;
    std::uint64_t static_stores = 0;
};

// Borrows one immutable, parsed image, activated CoreLib and exclusive heap.
// Only scalar arguments may enter. No external calls or fallback on failure.
Result execute(const bcl::net10::CoreLib& core, gc::Heap& heap, const metadata::Image& image,
               std::uint32_t entry, const std::vector<std::int32_t>& arguments,
               std::uint64_t budget = 1'000'000, bool stress = false,
               StaticFields* fields = nullptr);

}  // namespace novaclr::vm::semantics
#endif
