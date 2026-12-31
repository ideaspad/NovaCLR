/* Stock .NET reference only. The candidate must never load this library. */
#include <stdint.h>

__declspec(dllexport) int32_t __cdecl invoke_i32(int32_t value) {
    return (int32_t)((uint32_t)value * 3u + 5u);
}
