#ifndef NOVACLR_BASE_KERNEL_H
#define NOVACLR_BASE_KERNEL_H

#include <cstdint>

namespace novaclr {

constexpr std::uint32_t unknown_offset = UINT32_MAX;
// Maximum payload copied by one non-suspending managed transfer.
constexpr std::uint32_t max_transfer_bytes = 16 * 1024;
// .NET 10 System.String.MaxLength, in UTF-16 code units. All heap
// publication paths enforce this before a length fact may be reused.
constexpr std::uint32_t max_string_units = 0x3fffffdf;

enum class Error {
    BadArgument, StaleHandle, WrongState, BadImage, ResolutionFailed, Unsupported,
    LimitExceeded, OutOfMemory, InternalError, ManagedException, CallbackFailed
};

// Thrown only on cold rejection paths. Never borrow input, a stack buffer or
// a managed reference. The API copies the location before releasing the lease.
struct Failure {
    Error code;
    const char* reason;
    std::uint32_t file_offset = unknown_offset;
    std::uint32_t il_offset = unknown_offset;
    std::uint32_t token = 0;
    std::uint64_t steps = 0;
    std::uint32_t image_index = unknown_offset;
};

struct Bytes {
    const std::uint8_t* data;
    std::uint32_t size;
};

}  // namespace novaclr

#endif
