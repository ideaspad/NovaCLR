/* Proposed NovaCLR scalar ABI. No linked implementation yet. */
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
int32_t novaclr_diagnostic(char* dest, uint32_t capacity, uint32_t* needed);
int32_t novaclr_destroy(uint64_t context);
#ifdef __cplusplus
}
#endif
#endif
