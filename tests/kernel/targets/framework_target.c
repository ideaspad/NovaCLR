/* Wasm32 R3 negative test using only the installed C11 API. */
#include <novaclr/api.h>

#include <stddef.h>

_Static_assert(sizeof(void *) == 4 && offsetof(NCR_ApiR3, load_framework) == 40, "R3 extension");
_Static_assert(sizeof(NCR_ApiR3) == 44, "R3 length");

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)
#define TEXT(str) ((NCR_Bytes){(const uint8_t *)(str), sizeof(str) - 1})

int reject_framework(const uint8_t *foreign, uint32_t size, const uint8_t *control, uint32_t length) {
    const NCR_Api *base = NULL;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) == NCR_OK);
    CHECK(base && base->size >= sizeof(NCR_ApiR3));
    const NCR_ApiR3 *api = (const NCR_ApiR3 *)base;
    NCR_Handle context;
    CHECK(base->create(&context) == NCR_OK);
    NCR_Handle image = UINT64_MAX;
    CHECK(api->load_framework(context, (NCR_Bytes){foreign, size}, &image) == NCR_UNSUPPORTED);
    CHECK(image == UINT64_MAX);
    NCR_FailureInfo info;
    uint32_t needed = 0;
    CHECK(api->base.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
    CHECK(needed == sizeof(info) && info.context == context && info.status == NCR_UNSUPPORTED);
    CHECK(info.stage == NCR_STAGE_LOAD && !info.effects && !info.steps);
    CHECK(info.health == NCR_HEALTH_HEALTHY && info.disposition == NCR_DISPOSITION_CONTINUE);
    CHECK(api->base.load(context, (NCR_Bytes){control, length}, &image) == NCR_OK);
    CHECK(api->base.seal(context) == NCR_OK);
    NCR_Handle method;
    CHECK(api->base.resolve(context, image, TEXT("Nova.Tests.KernelCases"), TEXT("Clamp"),
                            TEXT("i32(i32)"), &method) == NCR_OK);
    int32_t result = -1;
    const int32_t x = 19;
    CHECK(api->base.invoke_i32(context, method, &x, 1, &result) == NCR_OK && result == 10);
    CHECK(base->close(context) == NCR_OK);
    return 0;
}
