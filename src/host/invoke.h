#ifndef NOVACLR_HOST_INVOKE_H
#define NOVACLR_HOST_INVOKE_H

#include "interp/execute.h"

#include <cstddef>

namespace novaclr::host {

// Count retained capacities, including the nested switch table allocations.
// Saturate just above the configured cache budget on narrow targets.
inline size_t program_size(const ir::Program& program, size_t limit) noexcept {
    size_t bytes = sizeof(program);
    const auto charge = [&](const auto& items) {
        constexpr size_t stride = sizeof(items[0]);
        if (bytes > limit || items.capacity() > (limit - bytes) / stride) {
            return false;
        }
        bytes += items.capacity() * stride;
        return true;
    };
    if (!charge(program.functions)) {
        return limit + 1;
    }
    for (const auto& function : program.functions) {
        if (!charge(function.code) || !charge(function.blocks) || !charge(function.switches)) {
            return limit + 1;
        }
        for (const auto& table : function.switches) {
            if (!charge(table)) {
                return limit + 1;
            }
        }
    }
    return bytes;
}

// Owner thread only. A borrowed program expires on the next load or close.
const ir::Program* cached_program(uint64_t method) noexcept;
// Drop per-image statics and borrowed programs before the registry releases images.
void close_invocations() noexcept;
// A new image may complete or make a previously unique binding ambiguous.
void invalidate_programs() noexcept;

// The host and internal integration tests use the same execution boundary.
int32_t invoke(uint64_t context, uint64_t method, const int32_t* args,
               uint32_t count, int32_t* result, const interp::Options& options) noexcept;
int32_t invoke_batch(uint64_t context, uint64_t method, const int32_t* args,
                     uint32_t arg_count, uint32_t batch_count, int32_t* results,
                     const interp::Options& options) noexcept;

}  // namespace novaclr::host

#endif
