/* External R1 consumer. Only the installed public API is visible. run.ps1
 * verifies the original inputs before creating each single-change variant. */
#include <novaclr/api.h>

#include <inttypes.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
#define CHECK_LAYOUT static_assert
#else
#define CHECK_LAYOUT _Static_assert
#endif
CHECK_LAYOUT(offsetof(NCR_ApiR1, base) == 0, "R0 prefix");
CHECK_LAYOUT(offsetof(NCR_ApiR1, load) == sizeof(NCR_Api), "first appended field");
#if UINTPTR_MAX == UINT64_MAX
CHECK_LAYOUT(offsetof(NCR_ApiR1, failure_info) == 64, "R1 query offset");
CHECK_LAYOUT(sizeof(NCR_ApiR1) == 72, "R1 length");
CHECK_LAYOUT(sizeof(NCR_FailureInfo) == 80, "failure record length");
CHECK_LAYOUT(offsetof(NCR_FailureInfo, steps) == 40, "step count offset");
CHECK_LAYOUT(offsetof(NCR_FailureInfo, il_offset) == 72, "IL offset field");
#endif

#define REQUIRE(expr) do { if (!(expr)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #expr); exit(EXIT_FAILURE); \
} } while (0)

static const NCR_ApiR1 *api;
static const NCR_Handle untouched = UINT64_MAX;
static const int32_t sentinel = INT32_C(0x47516ACD);
static const char cases_type[] = "Nova.Tests.KernelCases";
static const char choices_type[] = "Nova.Scalar.Choices";
static const char zero[] = "i32()";
static const char unary[] = "i32(i32)";
static const char binary[] = "i32(i32,i32)";

static NCR_Bytes text(const char *name) {
    NCR_Bytes bytes = {(const uint8_t *)name, (uint32_t)strlen(name)};
    return bytes;
}

static NCR_FailureInfo snapshot(void) {
    NCR_FailureInfo info;
    uint32_t needed = 0;
    REQUIRE(api->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
    REQUIRE(needed == sizeof(info) && info.size == needed && info.version == NCR_FAILURE_VERSION);
    return info;
}

static NCR_FailureInfo failure(NCR_Handle context, NCR_Status status, uint32_t stage) {
    NCR_FailureInfo info = snapshot();
    uint32_t needed = 0;
    REQUIRE(api->base.diagnostic(NULL, 0, &needed) == NCR_OK && needed > 1);
    fprintf(stderr, "request=%" PRIu64 " status=%" PRId32 " stage=%" PRIu32
            " effects=%" PRIu32 " steps=%" PRIu64 " token=%08" PRIx32
            " il=%08" PRIx32 " file=%08" PRIx32 "\n",
            info.request_id, info.status, info.stage, info.effects, info.steps,
            info.token, info.il_offset, info.file_offset);
    REQUIRE(info.request_id != 0 && info.context == context);
    REQUIRE(info.status == status && info.stage == stage);
    REQUIRE(info.health == NCR_HEALTH_HEALTHY && info.disposition == NCR_DISPOSITION_CONTINUE);
    REQUIRE(info.effects == (stage == NCR_STAGE_EXECUTE ? NCR_EFFECT_ENTERED : 0));
    if (stage != NCR_STAGE_EXECUTE) REQUIRE(info.steps == 0);
    REQUIRE(snapshot().request_id == info.request_id);
    return info;
}

static NCR_Handle create_context(void) {
    NCR_Handle context = 0;
    REQUIRE(api->base.create(&context) == NCR_OK && context != 0);
    return context;
}

static NCR_Handle load_file(NCR_Handle context, const char *path, NCR_Status expected) {
    FILE *file = NULL;
    REQUIRE(fopen_s(&file, path, "rb") == 0 && file != NULL);
    REQUIRE(fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    REQUIRE(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = (uint8_t *)malloc((size_t)length);
    REQUIRE(data != NULL && fread(data, 1, (size_t)length, file) == (size_t)length);
    REQUIRE(fclose(file) == 0);
    NCR_Bytes pe = {data, (uint32_t)length};
    NCR_Handle image = untouched;
    NCR_Status status = api->load(context, pe, &image);
    /* Ensure an optimizing compiler cannot elide the overwrite before free. */
    for (long i = 0; i < length; ++i) ((volatile uint8_t *)data)[i] = 0xA5;
    free(data);
    fprintf(stderr, "load %s status=%" PRId32 "\n", path, status);
    REQUIRE(status == expected);
    if (expected == NCR_OK) {
        REQUIRE(image != 0 && image != untouched);
    } else {
        REQUIRE(image == untouched);
        NCR_FailureInfo info = failure(context, expected, NCR_STAGE_LOAD);
        if (expected == NCR_BAD_IMAGE) REQUIRE(info.file_offset != UINT32_MAX);
    }
    return image;
}

static NCR_Handle resolve(NCR_Handle context, NCR_Handle image, const char *type,
                          const char *name, const char *signature, NCR_Status expected) {
    NCR_Handle method = untouched;
    NCR_Status status = api->resolve(context, image, text(type), text(name), text(signature), &method);
    REQUIRE(status == expected);
    if (expected == NCR_OK) {
        REQUIRE(method != 0 && method != untouched);
    } else {
        REQUIRE(method == untouched);
        failure(context, expected, NCR_STAGE_RESOLVE);
    }
    return method;
}

static int32_t invoke(NCR_Handle context, NCR_Handle method, uint32_t count, int32_t x, int32_t y) {
    const int32_t args[] = {x, y};
    int32_t value = sentinel;
    NCR_Status status = api->invoke_i32(context, method, count ? args : NULL, count, &value);
    if (status != NCR_OK) {
        uint8_t reason[512];
        uint32_t needed = 0;
        if (api->base.diagnostic(reason, sizeof(reason), &needed) == NCR_OK)
            fprintf(stderr, "invoke status=%" PRId32 " reason=%s\n", status, (const char *)reason);
    }
    REQUIRE(status == NCR_OK && snapshot().status == NCR_OK);
    return value;
}

static void check_value(const char *name, int32_t actual, int32_t expected) {
    printf("%s,%" PRId32 "\n", name, actual);
    REQUIRE(actual == expected);
}

static void check_budget(NCR_Handle context, NCR_Handle method, const int32_t *arg,
                         uint32_t next_il) {
    int32_t result = sentinel;
    REQUIRE(api->invoke_i32(context, method, arg, arg ? 1U : 0U, &result) == NCR_LIMIT_EXCEEDED);
    REQUIRE(result == sentinel);
    NCR_FailureInfo info = failure(context, NCR_LIMIT_EXCEEDED, NCR_STAGE_EXECUTE);
    REQUIRE(info.method == method && info.steps == 1000000 && info.il_offset == next_il);
}

static void check_choices(NCR_Handle context, NCR_Handle image) {
    NCR_Handle constant = resolve(context, image, choices_type, "Map", zero, NCR_OK);
    NCR_Handle signed_map = resolve(context, image, choices_type, "Map", unary, NCR_OK);
    NCR_Handle pair = resolve(context, image, choices_type, "Map", binary, NCR_OK);
    NCR_Handle merge = resolve(context, image, choices_type, "Merge", unary, NCR_OK);
    NCR_Handle swap = resolve(context, image, choices_type, "Swap", unary, NCR_OK);
    NCR_Handle loop = resolve(context, image, choices_type, "Forever", zero, NCR_OK);
    check_value("zero", invoke(context, constant, 0, 0, 0), 91);
    check_value("signed", invoke(context, signed_map, 1, 8, 0), 5);
    check_value("pair", invoke(context, pair, 2, 8, 4), 84);
    check_value("merge-a", invoke(context, merge, 1, -4, 0), 1004);
    check_value("merge-b", invoke(context, merge, 1, 4, 0), 1005);
    check_value("swap-even", invoke(context, swap, 1, 4, 0), 37);
    check_value("swap-odd", invoke(context, swap, 1, 5, 0), 73);
    /* Swap executes 5 setup + 3*(n+1) checks + 8*n body + 6 result instructions.
     * At n=90908 the first uncharged operation is the add at IL_0018. */
    check_value("swap-near-limit", invoke(context, swap, 1, 90907, 0), 73);
    const int32_t too_many = 90908;
    check_budget(context, swap, &too_many, 0x18);
    REQUIRE(invoke(context, swap, 1, 3, 0) == 73);
    check_budget(context, loop, NULL, 0);
    REQUIRE(invoke(context, constant, 0, 0, 0) == 91);
}

static void check_originals(int reverse) {
    NCR_Handle context = create_context();
    load_file(context, "truncated.dll", NCR_BAD_IMAGE);
    load_file(context, "bad-name.dll", NCR_BAD_IMAGE);
    NCR_Handle first = load_file(context, reverse ? "Probe.dll" : "KernelCases.dll", NCR_OK);
    NCR_Handle second = load_file(context, reverse ? "KernelCases.dll" : "Probe.dll", NCR_OK);
    REQUIRE(first != second);
    NCR_Handle cases = reverse ? second : first;
    NCR_Handle probe = reverse ? first : second;
    load_file(context, "KernelCases.dll", NCR_RESOLUTION_FAILED);
    NCR_Handle choices = load_file(context, "Choices.dll", NCR_OK);
    REQUIRE(api->seal(context) == NCR_OK);
    NCR_Handle one = resolve(context, cases, cases_type, "Clamp", unary, NCR_OK);
    NCR_Handle two = resolve(context, probe, "Probe", "Clamp", binary, NCR_OK);
    REQUIRE(one != two);
    resolve(context, cases, cases_type, "Clamp", binary, NCR_RESOLUTION_FAILED);
    resolve(context, probe, "Probe", "Clamp", unary, NCR_RESOLUTION_FAILED);
    resolve(context, probe, cases_type, "Clamp", unary, NCR_RESOLUTION_FAILED);
    NCR_Handle wrap = resolve(context, cases, cases_type, "Wrap", unary, NCR_OK);
    puts("case,result");
    check_value("one-negative", invoke(context, one, 1, -1, 0), 0);
    check_value("two-negative", invoke(context, two, 2, -1, 6), 0);
    check_value("one-middle", invoke(context, one, 1, 4, 0), 4);
    check_value("two-middle", invoke(context, two, 2, 5, 6), 5);
    check_value("one-high", invoke(context, one, 1, 11, 0), 10);
    check_value("two-high", invoke(context, two, 2, 11, 6), 6);
    check_value("wrap", invoke(context, wrap, 1, INT32_MAX, 0), INT32_MIN);
    check_choices(context, choices);
    REQUIRE(api->base.close(context) == NCR_OK);
}

static void check_bad_edge(const char *file, uint32_t expected_il) {
    NCR_Handle context = create_context();
    NCR_Handle image = load_file(context, file, NCR_OK);
    REQUIRE(api->seal(context) == NCR_OK);
    NCR_Handle method = resolve(context, image, cases_type, "Clamp", unary, NCR_OK);
    const int32_t x = 4; /* Does not take the changed edge. */
    for (int attempt = 0; attempt < 2; ++attempt) {
        int32_t result = sentinel;
        REQUIRE(api->invoke_i32(context, method, &x, 1, &result) == NCR_BAD_IMAGE);
        REQUIRE(result == sentinel);
        NCR_FailureInfo info = failure(context, NCR_BAD_IMAGE, NCR_STAGE_PREPARE);
        REQUIRE(info.method == method && info.image == image && info.token == 0x06000001);
        REQUIRE(info.il_offset == expected_il);
    }
    NCR_Handle wrap = resolve(context, image, cases_type, "Wrap", unary, NCR_OK);
    REQUIRE(invoke(context, wrap, 1, INT32_MAX, 0) == INT32_MIN);
    REQUIRE(api->base.close(context) == NCR_OK);
}

int main(int argc, char **argv) {
    REQUIRE(argc == 2 && (!strcmp(argv[1], "forward") || !strcmp(argv[1], "reverse")));
    const NCR_Api *base = NULL;
    REQUIRE(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR1), &base) == NCR_OK);
    REQUIRE(base != NULL && base->size >= sizeof(NCR_ApiR1) && base->major == NCR_API_MAJOR);
    api = (const NCR_ApiR1 *)base;
    check_bad_edge("bad-target.dll", 2);
    check_bad_edge("bad-merge.dll", 7);
    check_originals(!strcmp(argv[1], "reverse"));
    return EXIT_SUCCESS;
}
