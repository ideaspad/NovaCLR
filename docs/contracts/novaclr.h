/* Scalar ABI v1. The caller owns input buffers, including PE bytes, until
 * return. Only successful operations publish handles or invocation results.
 * Use the creating thread for context operations and close before it exits. */
#ifndef NOVACLR_CONTRACT_V1_H
#define NOVACLR_CONTRACT_V1_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NOVACLR_ABI_V1 1u
uint32_t novaclr_abi_version(void);
int32_t novaclr_create(uint32_t abi, uint64_t* context);
int32_t novaclr_load(uint64_t context, const uint8_t* pe, uint32_t size,
                     uint64_t* assembly);
int32_t novaclr_resolve(uint64_t context, uint64_t assembly,
                        const char* type_utf8, const char* name_utf8,
                        const char* signature_utf8, uint64_t* method);
int32_t novaclr_invoke_i32(uint64_t context, uint64_t method,
                           const int32_t* args, uint32_t count, int32_t* result);
/* Invoke one method on 1..65536 rows, each with its own execution budget.
 * args holds batch_count consecutive rows of arg_count i32 values and may
 * be NULL only for zero-argument methods. results must hold batch_count i32
 * values and may overlap args. No result is written unless every row succeeds.
 * Execution diagnostics identify the first failing row, numbered from zero. */
int32_t novaclr_invoke_i32_batch(uint64_t context, uint64_t method,
                                 const int32_t* args, uint32_t arg_count,
                                 uint32_t batch_count, int32_t* results);
int32_t novaclr_diagnostic(char* dest, uint32_t capacity, uint32_t* needed);
int32_t novaclr_destroy(uint64_t context);
#ifdef __cplusplus
}
#endif
#endif
