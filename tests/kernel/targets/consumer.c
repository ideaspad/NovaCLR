/* R1/R2 Wasm32 experiment. This C11 consumer uses only the relocated SDK. */
#include <novaclr/api.h>

#include <inttypes.h>
#include <stddef.h>
#include <stdio.h>

_Static_assert(sizeof(void *) == 4 && sizeof(NCR_Handle) == 8, "wasm32 handles");
_Static_assert(sizeof(NCR_Bytes) == 8 && sizeof(NCR_Api) == 20, "wasm32 prefix");
_Static_assert(offsetof(NCR_ApiR1, load) == 20 && sizeof(NCR_ApiR1) == 40, "R1 extension");
_Static_assert(sizeof(NCR_FailureInfo) == 80, "failure snapshot");

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)
#define TEXT(str) ((NCR_Bytes){(const uint8_t *)(str), sizeof(str) - 1})
#define CASES TEXT("Nova.Tests.KernelCases")
#define UNARY TEXT("i32(i32)")
#define BINARY TEXT("i32(i32,i32)")

static const NCR_ApiR1 *api;
static NCR_Handle context, cases, probe;

#ifdef NCR_TEST_STATIC
_Static_assert(offsetof(NCR_ApiR6, seal_static) == 44 && sizeof(NCR_ApiR6) == 48, "R6 extension");
_Static_assert(offsetof(NCR_ApiR8, resolve_values) == 64 && sizeof(NCR_ApiR8) == 76, "R8 extension");
void static_fault(uint32_t kind);
uint32_t static_entries(void);
uint32_t static_resumes(void);

static int seal_package(void) {
    const NCR_Api *base = NULL;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR8), &base) == NCR_OK);
    CHECK(base && base->size >= sizeof(NCR_ApiR8));
    const NCR_ApiR8 *r8 = (const NCR_ApiR8 *)base;
    CHECK(r8->resolve_values && r8->invoke_values && r8->release_ref);
    const NCR_ApiR6 *r6 = &r8->base.base;
    const uint32_t before = static_entries();
    const NCR_Status status[] = {NCR_OK, NCR_UNSUPPORTED, NCR_BAD_IMAGE, NCR_RESOLUTION_FAILED};
    for (uint32_t i = 1; i <= 3; ++i) {
        static_fault(i);
        const NCR_Status actual = r6->seal_static(context, 81);
        if (actual != status[i]) {
            fprintf(stderr, "Static fault %" PRIu32 " returned %" PRId32 "\n", i, actual);
            return __LINE__;
        }
        NCR_FailureInfo info;
        uint32_t needed = 0;
        CHECK(api->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
        CHECK(info.status == status[i] && info.stage == NCR_STAGE_SEAL);
        CHECK(info.effects == 0 && info.steps == 0 && static_entries() == before);
    }
    static_fault(0);
    CHECK(r6->seal_static(context, 81) == NCR_OK);
    CHECK(static_entries() == before);
    return 0;
}
#endif

/* Both platform-specific inputs have the same name as the valid AnyCPU
 * input. Neither is allowed to become a runnable Wasm catalog. */
int reject_platform(const uint8_t *data, uint32_t length) {
    const NCR_Api *base = NULL;
    CHECK(ncr_query(NCR_API_MAJOR, UINT32_MAX, &base) == NCR_VERSION_MISMATCH);
    CHECK(base == NULL);
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR1), &base) == NCR_OK);
    CHECK(base && base->size >= sizeof(NCR_ApiR1));
    api = (const NCR_ApiR1 *)base;
    CHECK(base->create(&context) == NCR_OK);
    NCR_Handle image = 0;
    CHECK(api->load(context, (NCR_Bytes){data, length}, &image) == NCR_OK);
    CHECK(api->seal(context) == NCR_UNSUPPORTED);
    NCR_FailureInfo info;
    uint32_t needed = 0;
    CHECK(api->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
    CHECK(needed == sizeof(info) && info.context == context);
    CHECK(info.stage == NCR_STAGE_SEAL && info.status == NCR_UNSUPPORTED);
    CHECK(info.effects == 0 && info.steps == 0);
    CHECK(base->close(context) == NCR_OK);
    return 0;
}

int load_inputs(const uint8_t *a, uint32_t na, const uint8_t *b, uint32_t nb) {
    CHECK(api && api->base.create(&context) == NCR_OK);
    NCR_Handle sentinel = UINT64_MAX;
    CHECK(api->load(context, (NCR_Bytes){a, 1}, &sentinel) == NCR_BAD_IMAGE);
    CHECK(sentinel == UINT64_MAX);
    CHECK(api->load(context, (NCR_Bytes){a, na}, &cases) == NCR_OK);
    CHECK(api->load(context, (NCR_Bytes){b, nb}, &probe) == NCR_OK);
    CHECK(cases != probe);
    return 0;
}

/* Called only after JS destroys both input copies and grows linear memory. */
int run_inputs(int32_t *values) {
    NCR_Handle one, two, wrap, sentinel = UINT64_MAX;
    CHECK(api->seal(context) == NCR_OK);
    CHECK(api->resolve(context, cases, CASES, TEXT("Clamp"), BINARY, &sentinel) == NCR_RESOLUTION_FAILED);
    CHECK(sentinel == UINT64_MAX);
    CHECK(api->resolve(context, cases, CASES, TEXT("Clamp"), UNARY, &one) == NCR_OK);
    CHECK(api->resolve(context, probe, TEXT("Probe"), TEXT("Clamp"), BINARY, &two) == NCR_OK);
    CHECK(api->resolve(context, cases, CASES, TEXT("Wrap"), UNARY, &wrap) == NCR_OK);
    CHECK(one != two && one != wrap && two != wrap);
    const int32_t xs[] = {-1, 4, 11, -1, 5, 11, INT32_MAX};
    for (unsigned i = 0; i < 7; ++i) {
        const int32_t args[] = {xs[i], 6};
        NCR_Handle method = i < 3 ? one : i < 6 ? two : wrap;
        CHECK(api->invoke_i32(context, method, args, method == two ? 2 : 1, &values[i]) == NCR_OK);
    }
    CHECK(api->base.close(context) == NCR_OK);
    CHECK(api->base.close(context) == NCR_STALE_HANDLE);
    return 0;
}

/* The host retains the retired method only for the negative assertion.
 * Run twice in the first catalog and once after closing and reloading. */
int run_statics(int32_t *values) {
    static NCR_Handle retired;
    const int32_t zero = 0;
#ifdef NCR_TEST_STATIC
    const int line = seal_package();
    if (line) return line;
    const uint32_t before = static_entries();
    const uint32_t continuations = static_resumes();
#else
    CHECK(api->seal(context) == NCR_OK);
#endif
    NCR_Handle method;
    CHECK(api->resolve(context, cases, CASES, TEXT("Statics"), UNARY, &method) == NCR_OK);
    if (retired) {
        int32_t sentinel = INT32_MAX;
        CHECK(api->invoke_i32(context, retired, &zero, 1, &sentinel) == NCR_STALE_HANDLE);
        CHECK(sentinel == INT32_MAX);
    }
    const unsigned count = retired ? 1 : 2;
    for (unsigned i = 0; i < count; ++i) {
        values[i] = INT32_MAX;
        NCR_Status status = api->invoke_i32(context, method, &zero, 1, &values[i]);
        if (status != NCR_OK) {
            NCR_FailureInfo info;
            uint32_t needed = 0;
            CHECK(api->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
            CHECK(needed == sizeof(info) && info.status == status && info.method == method);
            fprintf(stderr, "Statics status=%" PRId32 " stage=%" PRIu32 " token=%08" PRIx32
                    " il=%08" PRIx32 " steps=%" PRIu64 " effects=%" PRIu32 " result=%" PRId32 "\n",
                    status, info.stage, info.token, info.il_offset, info.steps, info.effects, values[i]);
            return __LINE__;
        }
    }
    CHECK(api->base.close(context) == NCR_OK);
#ifdef NCR_TEST_STATIC
    CHECK(static_entries() == before + count && static_resumes() > continuations);
#endif
    retired = method;
    return 0;
}
