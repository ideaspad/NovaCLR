/* C17 consumer. The C++ fixture supplies only the actual PE spans and the
 * original fault location checked against method metadata. */
#include <novaclr/api.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQUIRE(x) do { if (!(x)) { \
    fprintf(stderr, "exception_public.c:%d: %s\n", __LINE__, #x); \
    exit(EXIT_FAILURE); \
} } while (0)

static NCR_Bytes text(const char *value) {
    NCR_Bytes span = {(const uint8_t *)value, (uint32_t)strlen(value)};
    return span;
}

static NCR_Handle resolve(const NCR_ApiR1 *api, NCR_Handle ctx, NCR_Handle image,
                          const char *type, const char *name) {
    NCR_Handle method = 0;
    REQUIRE(api->resolve(ctx, image, text(type), text(name), text("i32(i32)"), &method) == NCR_OK);
    REQUIRE(method);
    return method;
}

/* Each mutated input gets its own catalog. Only the unmodified CrossFrame
 * is expected to enter managed execution and write its static trace. */
void check_exception_abi(NCR_Bytes file, const NCR_Bytes *framework, uint32_t token,
                         uint32_t offset, int invalid) {
    const NCR_Api *base = NULL;
    REQUIRE(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) == NCR_OK);
    REQUIRE(base && base->major == NCR_API_MAJOR && base->size >= sizeof(NCR_ApiR3));
    const NCR_ApiR3 *r3 = (const NCR_ApiR3 *)base;
    const NCR_ApiR1 *api = &r3->base;
    NCR_Handle ctx = 0, image = 0;
    REQUIRE(base->create(&ctx) == NCR_OK && ctx);
    REQUIRE(api->load(ctx, file, &image) == NCR_OK && image);
    for (unsigned i = 0; i < 3; ++i) {
        NCR_Handle loaded = 0;
        REQUIRE(r3->load_framework(ctx, framework[i], &loaded) == NCR_OK && loaded);
    }
    REQUIRE(api->seal(ctx) == NCR_OK);
    const char *type = invalid ? "Nova.Tests.KernelCases" : "Nova.Tests.CrossFrame";
    NCR_Handle method = resolve(api, ctx, image, type, invalid ? "Unwind" : "Unhandled");
    const int32_t sentinel = INT32_C(0x61626364);
    int32_t result = sentinel, arg = INT32_MAX;
    NCR_Status status = api->invoke_i32(ctx, method, &arg, 1, &result);
    NCR_FailureInfo info = {0};
    uint32_t needed = 0;
    REQUIRE(api->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
    printf("boundary,public status=%d stage=%u token=%08X IL=%u effects=%u steps=%llu result=%08X\n",
            status, info.stage, info.token, info.il_offset, info.effects, info.steps, (uint32_t)result);
    REQUIRE(status == (invalid ? NCR_BAD_IMAGE : NCR_MANAGED_EXCEPTION) && result == sentinel);
    REQUIRE(needed == sizeof(info) && info.size == needed && info.version == NCR_FAILURE_VERSION);
    REQUIRE(info.status == status && info.request_id && info.context == ctx && info.image == image);
    REQUIRE(info.method == method && info.token == token && info.il_offset == offset);
    REQUIRE(info.health == NCR_HEALTH_HEALTHY && info.disposition == NCR_DISPOSITION_CONTINUE);
    REQUIRE(!(info.effects & NCR_EFFECT_RESULT_COMMITTED));
    if (invalid) {
        REQUIRE(info.stage == NCR_STAGE_PREPARE && !info.effects && !info.steps);
        NCR_Handle clamp = resolve(api, ctx, image, type, "Clamp");
        arg = 4;
        REQUIRE(api->invoke_i32(ctx, clamp, &arg, 1, &result) == NCR_OK && result == 4);
    } else {
        REQUIRE(info.stage == NCR_STAGE_EXECUTE && info.steps);
        REQUIRE(info.effects == (NCR_EFFECT_ENTERED | NCR_EFFECT_MAY_HAVE_WRITTEN));
        NCR_Handle trace = resolve(api, ctx, image, type, "LastTrace");
        arg = 0;
        REQUIRE(api->invoke_i32(ctx, trace, &arg, 1, &result) == NCR_OK && result == 13);
        arg = 41;
        REQUIRE(api->invoke_i32(ctx, method, &arg, 1, &result) == NCR_OK && result == 42);
    }
    REQUIRE(base->close(ctx) == NCR_OK);
}
