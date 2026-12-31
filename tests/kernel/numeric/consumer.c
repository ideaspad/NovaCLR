#include <novaclr/api.h>

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const NCR_ApiR3 *api;
static NCR_Handle context;

static void fail(int line, const char *expr) {
    fprintf(stderr, "consumer.c:%d %s\n", line, expr);
    exit(EXIT_FAILURE);
}
#define CHECK(x) do { if (!(x)) fail(__LINE__, #x); } while (0)

static NCR_Bytes text(const char *s) {
    NCR_Bytes result = {(const uint8_t *)s, (uint32_t)strlen(s)};
    return result;
}

static NCR_Handle load(const char *path, int framework) {
    FILE *stream = NULL;
    CHECK(fopen_s(&stream, path, "rb") == 0 && stream);
    CHECK(fseek(stream, 0, SEEK_END) == 0);
    long length = ftell(stream);
    CHECK(length > 0 && fseek(stream, 0, SEEK_SET) == 0);
    uint8_t *data = (uint8_t *)malloc((size_t)length);
    CHECK(data && fread(data, 1, (size_t)length, stream) == (size_t)length);
    CHECK(fclose(stream) == 0);
    NCR_Handle image = 0;
    const NCR_Bytes view = {data, (uint32_t)length};
    NCR_Status status = framework ? api->load_framework(context, view, &image)
                                  : api->base.load(context, view, &image);
    free(data);
    CHECK(status == NCR_OK && image != 0);
    return image;
}

int main(int argc, char **argv) {
    CHECK(argc == 3);
    const NCR_Api *base = NULL;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) == NCR_OK);
    CHECK(base && base->size >= sizeof(NCR_ApiR3) && base->major == NCR_API_MAJOR);
    api = (const NCR_ApiR3 *)base;
    CHECK(base->create(&context) == NCR_OK);
    NCR_Handle image = load(argv[1], 0);
    load("System.Private.CoreLib.dll", 1);
    load("System.Runtime.dll", 1);
    load("System.Collections.dll", 1);
    CHECK(api->base.seal(context) == NCR_OK);
    FILE *requests = NULL;
    CHECK(fopen_s(&requests, "requests.txt", "r") == 0 && requests);
    char name[96], input[32];
    unsigned count = 0, rejected = 0;
    char first[96] = "";
    while (fscanf_s(requests, "%95s %31s", name, (unsigned)sizeof(name),
                    input, (unsigned)sizeof(input)) == 2) {
        const int no_args = strcmp(input, "-") == 0;
        const int32_t value = no_args ? 0 : (int32_t)strtoll(input, NULL, 10);
        NCR_Handle method = 0;
        NCR_Status status = api->base.resolve(context, image, text(argv[2]), text(name),
            text(no_args ? "i32()" : "i32(i32)"), &method);
        const int32_t sentinel = INT32_C(0x3271FE19);
        int32_t result = sentinel;
        if (status == NCR_OK)
            status = api->base.invoke_i32(context, method, no_args ? NULL : &value, no_args ? 0U : 1U, &result);
        ++count;
        if (status == NCR_OK) {
            printf("%s,%s,%" PRId32 "\n", name, input, result);
            continue;
        }
        CHECK(result == sentinel);
        NCR_FailureInfo info;
        uint8_t reason[512];
        uint32_t needed = 0;
        CHECK(api->base.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
        CHECK(info.status == status && !(info.effects & NCR_EFFECT_RESULT_COMMITTED));
        CHECK(base->diagnostic(reason, sizeof(reason), &needed) == NCR_OK);
        printf("%s,%s,rejected\n", name, input);
        if (strcmp(first, name) != 0) {
            CHECK(strcpy_s(first, sizeof(first), name) == 0);
            fprintf(stderr, "%s(%s) status=%" PRId32 " stage=%" PRIu32 " effects=%" PRIu32
                    " steps=%" PRIu64 " token=%08" PRIx32 " il=%08" PRIx32 " %s\n",
                    name, input, status, info.stage, info.effects, info.steps, info.token,
                    info.il_offset, (const char *)reason);
        }
        ++rejected;
        if (info.disposition != NCR_DISPOSITION_CONTINUE) break;
    }
    CHECK(count && !ferror(requests) && fclose(requests) == 0);
    CHECK(base->close(context) == NCR_OK);
    return rejected ? 1 : 0;
}
