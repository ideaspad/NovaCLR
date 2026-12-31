#ifndef NOVACLR_RUNTIME_CATALOG_H
#define NOVACLR_RUNTIME_CATALOG_H

#include <cstdint>

namespace novaclr::runtime {

struct Operation;

// Internal observations and maintenance, only between owner operations.
struct CacheState {
    std::uint64_t attempts = 0;
    std::uint64_t publications = 0;
    std::uint64_t entries = 0;
    std::uint64_t hits = 0;
    std::uint64_t retained_bytes = 0;
};

CacheState cache_state() noexcept;
void evict_programs() noexcept;

// The registry grants exclusive access to one catalog generation.
void run_operation(Operation& operation);
bool needs_drain() noexcept;
void retire_catalog() noexcept;

}  // namespace novaclr::runtime

#endif
