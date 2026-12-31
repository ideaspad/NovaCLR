#ifndef NOVACLR_PAL_WINDOWS_THREAD_ID_H
#define NOVACLR_PAL_WINDOWS_THREAD_ID_H

#include <cstdint>

namespace novaclr::pal {

#if defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__)) && !defined(__EMSCRIPTEN__)
inline constexpr bool windows_thread_id_available = true;
#else
inline constexpr bool windows_thread_id_available = false;
#endif

// The OS may reuse this number after exit. It is neither a VM lifetime
// token nor an execution lease and must never grant access to the heap.
std::uint32_t windows_thread_id();

// Windows uptime in milliseconds. The resolution of this counter is not
// a promise that successive samples or a short wait will differ.
inline constexpr bool windows_tick_count64_available = windows_thread_id_available;
std::uint64_t windows_tick_count64();

}  // namespace novaclr::pal

#endif
