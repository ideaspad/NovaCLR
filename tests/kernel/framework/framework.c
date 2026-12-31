#include <novaclr/api.h>

#include <inttypes.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__cplusplus)
#define CHECK_LAYOUT static_assert
#else
#define CHECK_LAYOUT _Static_assert
#endif

CHECK_LAYOUT(NCR_MANAGED_EXCEPTION == 12, "managed exception status");
CHECK_LAYOUT(offsetof(NCR_ApiR3, base) == 0, "R1 prefix");
CHECK_LAYOUT(offsetof(NCR_ApiR3, load_framework) == 72, "Windows x64 framework extension");
CHECK_LAYOUT(sizeof(NCR_ApiR3) == 80, "Windows x64 R3 table");

static const NCR_Api *base;
static const NCR_ApiR1 *r1;
static const NCR_ApiR3 *api;
static const char *const files[] = {
    "KernelCases.dll", "System.Private.CoreLib.dll", "System.Runtime.dll", "System.Collections.dll"
};

static void report(int line, const char *expression) {
    fprintf(stderr, "framework.c:%d: %s\n", line, expression);
    if (r1 && r1->failure_info && base->diagnostic) {
        NCR_FailureInfo info;
        uint8_t text[512];
        uint32_t needed = 0;
        if (r1->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK) {
            fprintf(stderr, "status=%" PRId32 " stage=%" PRIu32 " token=%08" PRIx32
                    " il=%08" PRIx32 " file=%08" PRIx32 " steps=%" PRIu64 "\n",
                    info.status, info.stage, info.token, info.il_offset, info.file_offset, info.steps);
        }
        if (base->diagnostic(text, sizeof(text), &needed) == NCR_OK) {
            fprintf(stderr, "%s\n", (const char *)text);
        }
    }
    exit(EXIT_FAILURE);
}

#define REQUIRE(x) do { if (!(x)) report(__LINE__, #x); } while (0)

static NCR_Bytes text(const char *s) {
    NCR_Bytes result = {(const uint8_t *)s, (uint32_t)strlen(s)};
    return result;
}

static NCR_Handle load_file(NCR_Handle context, const char *path, int framework, int mutate,
                            NCR_Status expected) {
    FILE *file = NULL;
    REQUIRE(fopen_s(&file, path, "rb") == 0 && file);
    REQUIRE(fseek(file, 0, SEEK_END) == 0);
    long size = ftell(file);
    REQUIRE(size > 0 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = (uint8_t *)malloc((size_t)size);
    REQUIRE(data && fread(data, 1, (size_t)size, file) == (size_t)size);
    REQUIRE(fclose(file) == 0);
    if (mutate) data[size - 1] ^= 1;
    NCR_Bytes pe = {data, (uint32_t)size};
    NCR_Handle image = UINT64_MAX;
    NCR_Status status = framework ? api->load_framework(context, pe, &image)
                                  : r1->load(context, pe, &image);
    /* Ensure no source span survives until seal, binding, execution or GC. */
    for (long i = 0; i < size; ++i) ((volatile uint8_t *)data)[i] = 0xA5;
    free(data);
    fprintf(stderr, "%s %s mutated=%d status=%" PRId32 "\n",
            framework ? "framework" : "user", path, mutate, status);
    REQUIRE(status == expected);
    if (status == NCR_OK) {
        REQUIRE(image && image != UINT64_MAX);
    } else {
        NCR_FailureInfo info;
        uint32_t needed = 0;
        REQUIRE(image == UINT64_MAX);
        REQUIRE(r1->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
        REQUIRE(needed == sizeof(info) && info.context == context && info.status == expected);
        REQUIRE(info.stage == NCR_STAGE_LOAD && info.effects == 0 && info.steps == 0);
        REQUIRE(info.health == NCR_HEALTH_HEALTHY && info.disposition == NCR_DISPOSITION_CONTINUE);
    }
    return image;
}

static int32_t call(NCR_Handle context, NCR_Handle image, const char *name, int32_t input) {
    NCR_Handle method = 0;
    int32_t result = INT32_C(0x61626364);
    fprintf(stderr, "invoke %s(%" PRId32 ")\n", name, input);
    REQUIRE(r1->resolve(context, image, text("Nova.Tests.KernelCases"), text(name),
                        text("i32(i32)"), &method) == NCR_OK && method);
    REQUIRE(r1->invoke_i32(context, method, &input, 1, &result) == NCR_OK);
    return result;
}

/* Keep the sequence numbers from docs/examples/kernel/Reference.cs, including
 * when running only the object or exception subset of the full transcript. */
static void observe(unsigned sequence, NCR_Handle context, NCR_Handle image, const char *name,
                    int32_t input, int32_t expected) {
    int32_t result = call(context, image, name, input);
    printf("%u,%s,%" PRId32 ",%" PRId32 "\n", sequence, name, input, result);
    REQUIRE(result == expected);
}

int main(int argc, char **argv) {
    REQUIRE(argc == 3 || argc == 4);
    int reverse = strcmp(argv[2], "reverse") == 0;
    REQUIRE(reverse || strcmp(argv[2], "forward") == 0);
    int full = strcmp(argv[1], "R5") == 0;
    int exceptions = full || strcmp(argv[1], "R4") == 0;
    REQUIRE(exceptions || strcmp(argv[1], "R3") == 0);
    NCR_Status negotiated = ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base);
    fprintf(stderr, "R3 query status=%" PRId32 "\n", negotiated);
    REQUIRE(negotiated == NCR_OK);
    REQUIRE(base && base->major == NCR_API_MAJOR && base->size >= sizeof(NCR_ApiR3));
    api = (const NCR_ApiR3 *)base;
    r1 = &api->base;
    REQUIRE(&r1->base == base && api->load_framework && r1->load && r1->seal &&
            r1->resolve && r1->invoke_i32 && r1->failure_info &&
            base->create && base->close && base->diagnostic);
    NCR_Handle context = 0;
    REQUIRE(base->create(&context) == NCR_OK && context);

    /* A rejected input must not reserve a role or poison later loads. The
     * script also supplies the matching reference assembly, not an implementation. */
    load_file(context, files[0], 1, 0, NCR_UNSUPPORTED);
    load_file(context, files[1], 0, 0, NCR_UNSUPPORTED);
    if (argc == 4) load_file(context, argv[3], 1, 0, NCR_UNSUPPORTED);
    load_file(context, files[2], 1, 1, NCR_UNSUPPORTED);
    NCR_Handle images[4] = {0};
    for (unsigned i = 0; i < 4; ++i) {
        unsigned index = reverse ? 3 - i : i;
        images[index] = load_file(context, files[index], index != 0, 0, NCR_OK);
        for (unsigned j = 0; j < 4; ++j) {
            REQUIRE(j == index || images[j] != images[index]);
        }
    }
    load_file(context, files[2], 1, 0, NCR_RESOLUTION_FAILED);
    REQUIRE(r1->seal(context) == NCR_OK);
    NCR_Handle image = images[0];
    puts("sequence,method,input,result");
    if (full) {
        observe(1, context, image, "Clamp", -1, 0);
        observe(2, context, image, "Clamp", 4, 4);
        observe(3, context, image, "Clamp", 11, 10);
        observe(4, context, image, "Wrap", INT32_MAX, INT32_MIN);
        observe(5, context, image, "Statics", 0, 112);
        observe(6, context, image, "Statics", 0, 324);
    }
    observe(7, context, image, "Interior", 37, 37);
    if (full) {
        observe(8, context, image, "Fill", 41, 42);
        observe(9, context, image, "Dispatch", 7, 8);
    }
    if (exceptions) {
        observe(10, context, image, "Unwind", 1, 13);
        observe(11, context, image, "Unwind", INT32_MAX, 51);
    }
    /* Independent variation, outside the reference CSV. */
    REQUIRE(call(context, image, "Interior", INT32_MIN) == INT32_MIN);
    REQUIRE(base->close(context) == NCR_OK);
    return 0;
}
