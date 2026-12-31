#include <novaclr/api.h>

#include <stddef.h>

/* Compile the same public declaration for two real targets. No emulated
 * pointer widths, pack pragmas, host-specific runtime headers or private VM. */
#ifdef __wasm32__
#define P 4
#elif defined(_WIN64) && defined(_M_X64)
#define P 8
#else
#error Unverified target
#endif

#define FIELD(type, member, offset) _Static_assert(offsetof(type, member) == offset, #member)
_Static_assert(sizeof(void *) == P && sizeof(NCR_Handle) == 8 && sizeof(NCR_Status) == 4,
               "ABI scalar widths");
FIELD(NCR_Api, size, 0);
FIELD(NCR_Api, major, 4);
FIELD(NCR_Api, create, 8);
FIELD(NCR_Api, diagnostic, 8 + P);
FIELD(NCR_Api, close, 8 + 2 * P);
_Static_assert(sizeof(NCR_Api) == 8 + 3 * P, "R0 size");
FIELD(NCR_ApiR1, base, 0);
FIELD(NCR_ApiR1, load, 8 + 3 * P);
FIELD(NCR_ApiR1, seal, 8 + 4 * P);
FIELD(NCR_ApiR1, resolve, 8 + 5 * P);
FIELD(NCR_ApiR1, invoke_i32, 8 + 6 * P);
FIELD(NCR_ApiR1, failure_info, 8 + 7 * P);
_Static_assert(sizeof(NCR_ApiR1) == 8 + 8 * P, "R1/R2 size");
FIELD(NCR_ApiR3, base, 0);
FIELD(NCR_ApiR3, load_framework, 8 + 8 * P);
_Static_assert(sizeof(NCR_ApiR3) == 8 + 9 * P, "R3 size");
FIELD(NCR_Bytes, ptr, 0);
FIELD(NCR_Bytes, size, P);
_Static_assert(sizeof(NCR_Bytes) == 2 * P, "input view");
FIELD(NCR_FailureInfo, version, 0);
FIELD(NCR_FailureInfo, size, 4);
FIELD(NCR_FailureInfo, request_id, 8);
FIELD(NCR_FailureInfo, context, 16);
FIELD(NCR_FailureInfo, image, 24);
FIELD(NCR_FailureInfo, method, 32);
FIELD(NCR_FailureInfo, steps, 40);
FIELD(NCR_FailureInfo, status, 48);
FIELD(NCR_FailureInfo, stage, 52);
FIELD(NCR_FailureInfo, effects, 56);
FIELD(NCR_FailureInfo, health, 60);
FIELD(NCR_FailureInfo, disposition, 64);
FIELD(NCR_FailureInfo, token, 68);
FIELD(NCR_FailureInfo, il_offset, 72);
FIELD(NCR_FailureInfo, file_offset, 76);
_Static_assert(sizeof(NCR_FailureInfo) == 80 && NCR_MANAGED_EXCEPTION == 12, "record and status");

#ifdef __wasm32__
/* Layout only. This tiny module contains no NovaCLR implementation. */
uint32_t layout(uint32_t index) {
    const uint32_t sizes[] = {sizeof(NCR_Api), sizeof(NCR_ApiR1), sizeof(NCR_ApiR3),
                              sizeof(NCR_Bytes), sizeof(NCR_FailureInfo)};
    return index < 5 ? sizes[index] : 0;
}
#else
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
    const NCR_Api sentinel = {0, 0, NULL, NULL, NULL};
    const NCR_Api *base = &sentinel;
    if (argc != 2) return 1;
    printf("win-x64 sizes %zu %zu %zu %zu %zu\n", sizeof(NCR_Api), sizeof(NCR_ApiR1),
           sizeof(NCR_ApiR3), sizeof(NCR_Bytes), sizeof(NCR_FailureInfo));
    NCR_Status status = ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base);
    if (strcmp(argv[1], "R3") != 0) {
        const uint32_t required = strcmp(argv[1], "R0") == 0 ? sizeof(NCR_Api) : sizeof(NCR_ApiR1);
        if (status != NCR_VERSION_MISMATCH || base != &sentinel) return 2;
        if (ncr_query(NCR_API_MAJOR, required, &base) != NCR_OK || !base ||
            base->size != required || base->major != NCR_API_MAJOR) return 3;
        puts("R3 request rejected, prefix verified");
        return 0;
    }
    if (status != NCR_OK || !base || base->size < sizeof(NCR_ApiR3) ||
        base->major != NCR_API_MAJOR) return 4;
    const NCR_ApiR3 *r3 = (const NCR_ApiR3 *)base;
    NCR_Handle context = 0;
    NCR_Handle image = UINT64_MAX;
    NCR_Bytes empty = {NULL, 0};
    if (!r3->load_framework || base->create(&context) != NCR_OK || !context) return 5;
    status = r3->load_framework(context, empty, &image);
    if (base->close(context) != NCR_OK) return 6;
    if (status != NCR_BAD_ARGUMENT || image != UINT64_MAX) return 7;
    puts("R3 extension negotiated and empty framework input rejected");
    return 0;
}
#endif
