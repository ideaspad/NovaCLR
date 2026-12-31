#ifndef NOVACLR_RUNTIME_HOST_VALUES_H
#define NOVACLR_RUNTIME_HOST_VALUES_H

#include "gc/precise_heap.h"

#include <cstdint>

namespace novaclr::runtime {

// The catalog validates all tags and replaces public handles with rooted
// references before entering the managed driver. No public ABI pointers
// belong in a prepared method or in the GC root set.
struct HostValue {
    std::uint32_t kind = 0;
    std::uint64_t bits = 0;
    gc::ObjectRef object{};
};

struct HostCall {
    const HostValue* args = nullptr;
    std::uint32_t count = 0;
    HostValue result{};
    gc::ObjectRef exception{};
    bool (*callback)(void*, std::int32_t, std::int32_t*) = nullptr;
    void* user = nullptr;
};

}  // namespace novaclr::runtime

#endif
