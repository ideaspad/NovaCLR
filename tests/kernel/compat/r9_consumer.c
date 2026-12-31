#include <novaclr/api.h>

#include <stddef.h>

#ifdef __cplusplus
#define CHECK_LAYOUT static_assert
#else
#define CHECK_LAYOUT _Static_assert
#endif

CHECK_LAYOUT(offsetof(NCR_ApiR9, base) == 0, "R8 prefix");
CHECK_LAYOUT(offsetof(NCR_ApiR9, seal_profile) == sizeof(NCR_ApiR8), "R9 tail");
CHECK_LAYOUT(sizeof(NCR_ApiR9) == 8 + 18 * sizeof(void *), "R9 table length");
CHECK_LAYOUT(sizeof(NCR_Profile) == 32 && offsetof(NCR_Profile, max_worker_steps) == 16 &&
             offsetof(NCR_Profile, reserved) == 28, "profile layout");
CHECK_LAYOUT(sizeof(NCR_TraceEvent) == 96 && offsetof(NCR_TraceEvent, scalar_args) == 24 &&
             offsetof(NCR_TraceEvent, arg_kinds) == 88, "trace event layout");
CHECK_LAYOUT(sizeof(NCR_TracingHostGate) == 8 + 5 * sizeof(void *), "tracing gate layout");
CHECK_LAYOUT(sizeof(NCR_TracingProvider) == 24 + 7 * sizeof(void *), "tracing provider layout");

#ifdef __wasm32__
uint32_t layout(uint32_t index) {
    const uint32_t sizes[] = {sizeof(NCR_Api), sizeof(NCR_ApiR1), sizeof(NCR_ApiR3),
                              sizeof(NCR_ApiR6), sizeof(NCR_ApiR7), sizeof(NCR_ApiR8),
                              sizeof(NCR_ApiR9), sizeof(NCR_Profile), sizeof(NCR_TraceEvent),
                              sizeof(NCR_TracingHostGate), sizeof(NCR_TracingProvider)};
    return index < 11 ? sizes[index] : 0;
}
#elif defined(_WIN64) && defined(_M_X64)
#include <stdio.h>
#include <string.h>

CHECK_LAYOUT(sizeof(NCR_ApiR9) == 152, "Win64 R9 size");
CHECK_LAYOUT(sizeof(NCR_TracingHostGate) == 48, "Win64 tracing gate size");
CHECK_LAYOUT(sizeof(NCR_TracingProvider) == 80, "Win64 tracing provider size");

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "r9_consumer.c:%d: %s\n", __LINE__, #test); return 1; } } while (0)

static int reject_profile(const NCR_ApiR9 *api, NCR_Handle context, const NCR_Profile *profile,
                          const NCR_TracingProvider *tracing, NCR_Status expected) {
    NCR_FailureInfo info;
    uint32_t needed = 0;
    CHECK(api->seal_profile(context, profile, tracing) == expected);
    CHECK(api->base.base.base.base.base.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
    CHECK(needed == sizeof(info) && info.status == expected && info.stage == NCR_STAGE_SEAL);
    CHECK(info.context == context && info.steps == 0 && info.effects == 0);
    return 0;
}

int main(int argc, char **argv) {
    const NCR_Api sentinel = {0, 0, NULL, NULL, NULL};
    const NCR_Api *table = &sentinel;
    CHECK(argc == 2);
    const NCR_Status status = ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9), &table);
    if (strcmp(argv[1], "R9") != 0) {
        CHECK(status == NCR_VERSION_MISMATCH && table == &sentinel);
        const uint32_t size = strcmp(argv[1], "R8") == 0 ? sizeof(NCR_ApiR8) :
                              strcmp(argv[1], "R6") == 0 ? sizeof(NCR_ApiR6) :
                              strcmp(argv[1], "R3") == 0 ? sizeof(NCR_ApiR3) :
                              strcmp(argv[1], "R0") == 0 ? sizeof(NCR_Api) : sizeof(NCR_ApiR1);
        CHECK(ncr_query(NCR_API_MAJOR, size, &table) == NCR_OK && table && table->size >= size);
        if (strcmp(argv[1], "R8") == 0) {
            CHECK(table->size == sizeof(NCR_ApiR8));
            CHECK(ncr_query(NCR_API_MAJOR, size + 1, &table) == NCR_VERSION_MISMATCH);
        }
        CHECK(table->major == NCR_API_MAJOR);
        puts("R9 request rejected without reading the missing tail");
        return 0;
    }

    CHECK(status == NCR_OK && table && table->size >= sizeof(NCR_ApiR9) && table->major == NCR_API_MAJOR);
    const NCR_Api *extra = &sentinel;
    CHECK(table->size < UINT32_MAX && ncr_query(NCR_API_MAJOR, table->size + 1, &extra) == NCR_VERSION_MISMATCH);
    CHECK(extra == &sentinel);
    const NCR_ApiR9 *api = (const NCR_ApiR9 *)table;
    const NCR_ApiR1 *r1 = &api->base.base.base.base.base;
    CHECK(api->seal_profile && api->base.resolve_values && r1->failure_info);

    NCR_Handle context = 0;
    CHECK(table->create(&context) == NCR_OK && context);
    CHECK(!reject_profile(api, context, NULL, NULL, NCR_BAD_ARGUMENT));
    NCR_Profile bad_version = {NCR_PROFILE_VERSION + 1, sizeof(NCR_Profile), NCR_CAP_RUNTIME_LIFETIME, 0, 0, 0, 0};
    CHECK(!reject_profile(api, context, &bad_version, NULL, NCR_VERSION_MISMATCH));
    NCR_Profile valid_c1 = {NCR_PROFILE_VERSION, sizeof(NCR_Profile), NCR_CAP_RUNTIME_LIFETIME, 0, 0, 0, 0};
    CHECK(!reject_profile(api, context, &valid_c1, NULL, NCR_WRONG_STATE));

    FILE *file = NULL;
    uint8_t bytes[4608];
    CHECK(fopen_s(&file, "KernelCases.dll", "rb") == 0 && file);
    CHECK(fread(bytes, 1, sizeof(bytes), file) == sizeof(bytes));
    CHECK(fgetc(file) == EOF && !ferror(file) && fclose(file) == 0);
    const NCR_Bytes input = {bytes, sizeof(bytes)};
    NCR_Handle image = 0;
    CHECK(r1->load(context, input, &image) == NCR_OK && image);
    memset(bytes, 0, sizeof(bytes));

    NCR_Profile unknown_cap = {NCR_PROFILE_VERSION, sizeof(NCR_Profile), UINT32_C(4), 0, 0, 0, 0};
    CHECK(!reject_profile(api, context, &unknown_cap, NULL, NCR_UNSUPPORTED));
    CHECK(!reject_profile(api, context, &valid_c1, NULL, NCR_UNSUPPORTED));
    CHECK(r1->seal(context) == NCR_OK);
    CHECK(!reject_profile(api, context, &valid_c1, NULL, NCR_WRONG_STATE));
    CHECK(table->close(context) == NCR_OK);
    CHECK(!reject_profile(api, context, &valid_c1, NULL, NCR_STALE_HANDLE));
    puts("R9 negotiated, profile validation preserved ordinary seal");
    return 0;
}
#else
#error Unverified target
#endif
