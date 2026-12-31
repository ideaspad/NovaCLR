#ifndef NOVACLR_API_H
#define NOVACLR_API_H

#include <stdint.h>

#if defined(_WIN32)
#define NCR_CALL __cdecl
#else
#define NCR_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define NCR_API_MAJOR UINT32_C(1)

typedef uint64_t NCR_Handle;
typedef int32_t NCR_Status;

enum {
    NCR_OK = 0,
    NCR_VERSION_MISMATCH = 1,
    NCR_BAD_ARGUMENT = 2,
    NCR_STALE_HANDLE = 3,
    NCR_WRONG_STATE = 4,
    NCR_LIMIT_EXCEEDED = 7,
    NCR_BUFFER_TOO_SMALL = 9,
    NCR_INTERNAL_ERROR = 10
};

/* Read only the negotiated prefix. Pointers and handles belong to this library
 * instance. Do not exchange them between independently linked copies. */
typedef struct NCR_Api {
    uint32_t size;
    uint32_t major;

    /* One live context. Only its creating thread may close it. */
    NCR_Status (NCR_CALL *create)(NCR_Handle *context);

    /* The calling thread's last failure, independent of the context. A zero
     * capacity queries the UTF-8 byte count including NUL. Output ranges must
     * be disjoint. A short buffer receives no text, only *needed is updated. */
    NCR_Status (NCR_CALL *diagnostic)(uint8_t *buffer, uint32_t capacity, uint32_t *needed);

    /* A failed close leaves the current context and its owner unchanged. */
    NCR_Status (NCR_CALL *close)(NCR_Handle context);
} NCR_Api;

/* minimum_size is in bytes. On success *api lives until library unload.
 * All ordinary output parameters retain their values on failure. */
NCR_Status NCR_CALL ncr_query(uint32_t major, uint32_t minimum_size, const NCR_Api **api);

#ifdef __cplusplus
}
#endif

#endif
