#ifndef NOVACLR_TESTS_DISPATCH_ALLOCATION_PROBE_H
#define NOVACLR_TESTS_DISPATCH_ALLOCATION_PROBE_H

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>

// Definition in the single allocation-probe translation unit only. The test
// runner is single threaded. Count C++ requested bytes, not allocator sizes.
// Neither the ordinary CTest executable nor the timed build uses replacements.
static thread_local uint64_t requested_bytes = 0;

void* operator new(std::size_t bytes) {
    void* ptr = std::malloc(bytes ? bytes : 1);
    if (!ptr) {
        throw std::bad_alloc();
    }
    requested_bytes += bytes;
    return ptr;
}

void* operator new[](std::size_t bytes) {
    return ::operator new(bytes);
}

void operator delete(void* ptr) noexcept {
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t) noexcept {
    std::free(ptr);
}

void operator delete[](void* ptr) noexcept {
    std::free(ptr);
}

void operator delete[](void* ptr, std::size_t) noexcept {
    std::free(ptr);
}

#endif
