/* Windows x64 development extensions v1. Include novaclr.h for the base
 * context, loader, method handles, diagnostics and destruction functions.
 * Link exactly one extension library together with the matching base SDK. */
#ifndef NOVACLR_EXTENSIONS_V1_H
#define NOVACLR_EXTENSIONS_V1_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Borrow a complete System.Private.CoreLib implementation until return.
 * Verify the pinned target, layout and bindings before enabling execution.
 * Activation belongs to this owner thread and context generation only. */
int32_t novaclr_activate_corelib_v1(uint64_t context, const uint8_t* bytes, uint32_t size);

/* A resolved static i32(i32) method in the supported object subset.
 * Uses the active CoreLib. Writes result only on success. */
int32_t novaclr_invoke_object_i32_v1(uint64_t context, uint64_t method,
                                    int32_t argument, int32_t* result);

#if defined(NOVACLR_WITH_AOT) && NOVACLR_WITH_AOT
/* Only in novaclr_bcl_aot. Requires activation and an exact linked package
 * match for every reachable scalar method. Unsupported bindings return 5.
 * Outputs must be distinct; both commit only on success. compiled_entries
 * counts actual generated entries for this invocation, including callees. */
int32_t novaclr_invoke_aot_i32_v1(uint64_t context, uint64_t method,
                                 const int32_t* args, uint32_t count,
                                 int32_t* result, uint32_t* compiled_entries);
#endif

#ifdef __cplusplus
}
#endif
#endif
