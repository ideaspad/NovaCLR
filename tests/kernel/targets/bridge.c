/* A separate Wasm module imports a real, typed function. The argument is an
 * opaque offset into the tested module's memory. Never dereference it here. */
#include <stdint.h>

extern int bridge(uint32_t offset);

int dispatch(uint32_t offset) {
    return bridge(offset);
}
