/* Compile-only consumer of the proposed scalar ABI. */
#include "novaclr.h"

int32_t run_clamp(const uint8_t *image, uint32_t length, int32_t *out) {
    uint64_t ctx = 0, assembly = 0, method = 0;
    const int32_t args[] = {11, 10};
    int32_t value = 0;
    if (!out) return 2;
    int32_t rc = novaclr_create(NOVACLR_ABI_V1, &ctx);
    if (rc != 0) return rc;
    rc = novaclr_load(ctx, image, length, &assembly);
    if (rc == 0)
        rc = novaclr_resolve(ctx, assembly, "Probe", "Clamp", "i32(i32,i32)", &method);
    if (rc == 0)
        rc = novaclr_invoke_i32(ctx, method, args, 2, &value);
    const int32_t closed = novaclr_destroy(ctx);
    if (rc == 0) rc = closed;
    if (rc == 0) *out = value;
    return rc;
}
