/* Installed SDK only. Each process tests a single method with repeated inputs. */
#include <novaclr/api.h>

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef NOVA_FIXTURE_DLL
#define NOVA_FIXTURE_DLL "Novel.dll"
#endif
#ifndef NOVA_FIXTURE_TYPE
#define NOVA_FIXTURE_TYPE "Unrelated.Exercises"
#endif

static const NCR_Api *base;
static const NCR_ApiR3 *api;

static void failed(int line, const char *expression) {
    fprintf(stderr, "novel.c:%d: %s\n", line, expression);
    if (api) {
        NCR_FailureInfo info;
        uint8_t reason[512];
        uint32_t needed = 0;
        if (api->base.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK) {
            fprintf(stderr, "status=%" PRId32 " stage=%" PRIu32 " effects=%" PRIu32
                    " token=%08" PRIx32 " il=%08" PRIx32 " file=%08" PRIx32 " steps=%" PRIu64 "\n",
                    info.status, info.stage, info.effects, info.token, info.il_offset, info.file_offset, info.steps);
        }
        if (base->diagnostic(reason, sizeof(reason), &needed) == NCR_OK)
            fprintf(stderr, "%s\n", (const char *)reason);
    }
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) failed(__LINE__, #expr); } while (0)

static NCR_Bytes text(const char *s) {
    NCR_Bytes view = {(const uint8_t *)s, (uint32_t)strlen(s)};
    return view;
}

static NCR_Handle load(NCR_Handle context, const char *file, int framework) {
    FILE *stream = NULL;
    CHECK(fopen_s(&stream, file, "rb") == 0 && stream);
    CHECK(fseek(stream, 0, SEEK_END) == 0);
    long size = ftell(stream);
    CHECK(size > 0 && fseek(stream, 0, SEEK_SET) == 0);
    uint8_t *data = (uint8_t *)malloc((size_t)size);
    CHECK(data && fread(data, 1, (size_t)size, stream) == (size_t)size);
    CHECK(fclose(stream) == 0);
    const NCR_Bytes pe = {data, (uint32_t)size};
    NCR_Handle image = 0;
    NCR_Status status = framework ? api->load_framework(context, pe, &image)
                                  : api->base.load(context, pe, &image);
    free(data);
    fprintf(stderr, "load %s framework=%d status=%" PRId32 "\n", file, framework, status);
    CHECK(status == NCR_OK && image != 0);
    return image;
}

int main(int argc, char **argv) {
    CHECK(argc >= 3);
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) == NCR_OK);
    CHECK(base && base->major == NCR_API_MAJOR && base->size >= sizeof(NCR_ApiR3));
    api = (const NCR_ApiR3 *)base;
    NCR_Handle context = 0;
    CHECK(base->create(&context) == NCR_OK && context);
    NCR_Handle image = load(context, NOVA_FIXTURE_DLL, 0);
    load(context, "System.Private.CoreLib.dll", 1);
    load(context, "System.Runtime.dll", 1);
    load(context, "System.Collections.dll", 1);
    CHECK(api->base.seal(context) == NCR_OK);
    NCR_Handle method = 0;
    CHECK(api->base.resolve(context, image, text(NOVA_FIXTURE_TYPE), text(argv[1]),
                            text("i32(i32)"), &method) == NCR_OK && method);
    puts("method,input,result");
    for (int i = 2; i < argc; ++i) {
        char *end = NULL;
        errno = 0;
        long long parsed = strtoll(argv[i], &end, 10);
        CHECK(!errno && end != argv[i] && !*end && parsed >= INT32_MIN && parsed <= INT32_MAX);
        int32_t input = (int32_t)parsed;
        int32_t result = INT32_C(0x5781F514);
        fprintf(stderr, "invoke %s(%" PRId32 ")\n", argv[1], input);
        CHECK(api->base.invoke_i32(context, method, &input, 1, &result) == NCR_OK);
        printf("%s,%" PRId32 ",%" PRId32 "\n", argv[1], input, result);
    }
    CHECK(base->close(context) == NCR_OK);
    return EXIT_SUCCESS;
}
