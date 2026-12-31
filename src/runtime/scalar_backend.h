#ifndef NOVACLR_RUNTIME_SCALAR_BACKEND_H
#define NOVACLR_RUNTIME_SCALAR_BACKEND_H

#include "interp/slot_code.h"

#include <cstdint>

namespace novaclr::metadata {
class CliImage;
}

namespace novaclr::runtime {

// Only the owning image's cache can interpret token. A program contains
// immutable code, never frame storage or borrowed pointers to checked IR.
struct ScalarProgram {
    std::uint32_t token;
    std::uint32_t argument_count;
    interp::SlotCode code;
};

// Per-caller, optional observation. Times and counts accumulate over attempts.
// Sizes and block count describe the most recent successful preparation.
struct ScalarMetrics {
    std::uint64_t preparations = 0;
    std::uint64_t invocations = 0;
    std::uint64_t instructions = 0;
    std::uint64_t verify_ns = 0;
    std::uint64_t encode_ns = 0;
    std::uint64_t execute_ns = 0;
    std::uint64_t code_bytes = 0;
    std::uint64_t side_table_bytes = 0;
    std::uint64_t ir_bytes = 0;
    std::uint64_t blocks = 0;
    bool measure_time = false;
    // Internal observer, valid for this call only. It cannot reenter the VM.
    void (*trace)(void*, std::uint32_t pc, std::uint32_t il_offset) noexcept = nullptr;
    void* user = nullptr;
};

ScalarProgram prepare_scalar(const metadata::CliImage& image, std::uint32_t token,
                             ScalarMetrics* metrics = nullptr);

// Dynamic array capacity only. The cache accounts for its own fixed records.
std::uint64_t retained_bytes(const ScalarProgram& program) noexcept;

std::int32_t invoke_scalar(const ScalarProgram& program, const std::int32_t* args,
                           std::uint32_t count, std::uint64_t budget,
                           ScalarMetrics* metrics = nullptr);

}  // namespace novaclr::runtime

#endif
