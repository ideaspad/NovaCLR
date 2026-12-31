#include <novaclr/api.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQUIRE(test) do { if (!(test)) { fprintf(stderr, "host.c:%d\n", __LINE__); exit(2); } } while (0)

static const NCR_ApiR1 *api;

static NCR_Bytes span(const char *s) {
    NCR_Bytes bytes = {(const uint8_t *)s, (uint32_t)strlen(s)};
    return bytes;
}

static NCR_Status load(NCR_Handle context, const char *path, int framework, NCR_Handle *image) {
    FILE *file = NULL;
    REQUIRE(fopen_s(&file, path, "rb") == 0 && file);
    REQUIRE(fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    REQUIRE(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = malloc((size_t)length);
    REQUIRE(data && fread(data, 1, (size_t)length, file) == (size_t)length);
    REQUIRE(fclose(file) == 0);
    NCR_Bytes pe = {data, (uint32_t)length};
    *image = UINT64_MAX;
    NCR_Status status;
#if defined(FRAMEWORK)
    if (framework) {
        status = ((const NCR_ApiR3 *)api)->load_framework(context, pe, image);
    } else
#else
    REQUIRE(!framework);
#endif
    {
        status = api->load(context, pe, image);
    }
    free(data);
    REQUIRE(status == NCR_OK ? (*image && *image != UINT64_MAX) : *image == UINT64_MAX);
    return status;
}

/* No expectation or reference value ever crosses this protocol. */
static int record(const char *operation, NCR_Status status, int32_t result,
                  int argc, char **argv, const NCR_Handle *loaded) {
    if (status == NCR_OK) {
        printf("invoke\t0\t%" PRId32 "\t0\t0\t0\t0\t0\t0\t0\t0\t\t\n", result);
        return 1;
    }
    NCR_FailureInfo info;
    uint32_t needed = 0;
    REQUIRE(api->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
    REQUIRE(needed == sizeof(info) && info.status == status && info.stage != NCR_STAGE_NONE);
    REQUIRE(api->base.diagnostic(NULL, 0, &needed) == NCR_OK && needed > 1);
    uint32_t size = needed;
    uint8_t *message = malloc(size);
    REQUIRE(message && api->base.diagnostic(message, size, &needed) == NCR_OK);
    REQUIRE(needed == size && message[size - 1] == 0);
    for (uint32_t i = 0; i + 1 < size; ++i) {
        if (message[i] < 32) message[i] = ' ';
    }
    const char *origin = "";
    if (info.image) {
        for (int i = 1; i < argc; ++i) {
            if (loaded[i] == info.image) origin = argv[i];
        }
        REQUIRE(*origin);
    }
    printf("%s\t%" PRId32 "\t-\t%" PRIu32 "\t%" PRIu32 "\t%" PRIu32 "\t%" PRIu32
           "\t%" PRIu64 "\t%" PRIu32 "\t%" PRIu32 "\t%" PRIu32 "\t%s\t%s\n",
           operation, status, info.stage, info.token, info.il_offset, info.file_offset,
           info.steps, info.effects, info.health, info.disposition, (const char *)message, origin);
    free(message);
    return info.disposition == NCR_DISPOSITION_CONTINUE;
}

int main(int argc, char **argv) {
    const NCR_Api *base = NULL;
#if defined(FRAMEWORK)
    REQUIRE(argc > 2 && ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) == NCR_OK);
#else
    REQUIRE(argc == 2 && ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR1), &base) == NCR_OK);
#endif
    api = (const NCR_ApiR1 *)base;
    NCR_Handle context = 0, loaded[256] = {0};
    REQUIRE(argc <= 256);
    char line[512], owner[128], method[128], input[32];
    while (fgets(line, sizeof(line), stdin)) {
        REQUIRE(sscanf_s(line, "%127s %127s %31s", owner, (unsigned)sizeof(owner),
                         method, (unsigned)sizeof(method), input, (unsigned)sizeof(input)) == 3);
        NCR_Status status = NCR_OK;
        const char *operation = "create";
        if (!context) {
            memset(loaded, 0, sizeof(loaded));
            status = base->create(&context);
            if (status == NCR_OK) {
                operation = "load";
                status = load(context, argv[1], 0, &loaded[1]);
            }
            for (int i = 2; i < argc && status == NCR_OK; ++i) {

                operation = argv[i];
                status = load(context, argv[i], 1, &loaded[i]);
            }
            if (status == NCR_OK) {
                operation = "seal";
                status = api->seal(context);
            }
        }
        int ready = status == NCR_OK;
        int32_t result = INT32_C(0x67543210);
        if (ready) {
            uint32_t count = strcmp(input, "-") != 0;
            NCR_Handle target = UINT64_MAX;
            operation = "resolve";
            status = api->resolve(context, loaded[1], span(owner), span(method),
                                  span(count ? "i32(i32)" : "i32()"), &target);
            if (status == NCR_OK) {
                REQUIRE(target && target != UINT64_MAX);
                int32_t arg = count ? (int32_t)strtol(input, NULL, 10) : 0;
                operation = "invoke";
                status = api->invoke_i32(context, target, count ? &arg : NULL, count, &result);
                REQUIRE(status == NCR_OK || result == INT32_C(0x67543210));
            } else {
                REQUIRE(target == UINT64_MAX);
            }
        }
        printf("%s::%s\t%s\t", owner, method, input);
        int reusable = record(operation, status, result, argc, argv, loaded);
        REQUIRE(fflush(stdout) == 0);
        if (context && (!ready || !reusable)) {
            REQUIRE(base->close(context) == NCR_OK);
            context = 0;
        }
    }
    REQUIRE(feof(stdin) && !ferror(stdin));
    if (context) REQUIRE(base->close(context) == NCR_OK);
    return 0;
}
