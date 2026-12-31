#ifndef NOVACLR_VM_THREAD_IDENTITY_H
#define NOVACLR_VM_THREAD_IDENTITY_H

#include "base/kernel.h"

#include <atomic>
#include <cstdint>

namespace novaclr::vm {

// External inline linkage gives all VM translation units one counter and
// one token per native thread. Neither OS ids nor TLS addresses are unique
// across retirement. No pointer into a domain survives on the native thread.
inline std::uint64_t current_thread_identity() {
    thread_local const auto token = [] {
        static std::atomic<std::uint64_t> next{1};
        auto value = next.load(std::memory_order_relaxed);
        while (value != UINT64_MAX) {
            if (next.compare_exchange_weak(value, value + 1, std::memory_order_relaxed)) {
                return value;
            }
        }
        throw Failure{Error::LimitExceeded, "VM thread identity exhausted"};
    }();
    return token;
}

}  // namespace novaclr::vm

#endif
