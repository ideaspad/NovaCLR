#include "windows_thread_id.h"

#include "base/kernel.h"

#if defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__)) && !defined(__EMSCRIPTEN__)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace novaclr::pal {

std::uint32_t windows_thread_id() {
#if defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__)) && !defined(__EMSCRIPTEN__)
    static_assert(sizeof(DWORD) == sizeof(std::uint32_t));
    return ::GetCurrentThreadId();
#else
    throw Failure{Error::Unsupported, "Windows thread IDs are unavailable on this target"};
#endif
}

std::uint64_t windows_tick_count64() {
#if defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__)) && !defined(__EMSCRIPTEN__)
    static_assert(sizeof(ULONGLONG) == sizeof(std::uint64_t));
    return ::GetTickCount64();
#else
    throw Failure{Error::Unsupported, "Windows tick count is unavailable on this target"};
#endif
}

}  // namespace novaclr::pal
