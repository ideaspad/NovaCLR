#include <novaclr/api.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "failure %d\n", __LINE__); exit(1); } } while (0)
static const NCR_ApiR3 *api;
static NCR_Handle context;

static NCR_Bytes text(const char *s) {
    NCR_Bytes bytes = {(const uint8_t *)s, (uint32_t)strlen(s)};
    return bytes;
}

static NCR_Handle load(const char *path, int framework) {
    FILE *file = NULL;
    CHECK(fopen_s(&file, path, "rb") == 0 && file);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    CHECK(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *bytes = (uint8_t *)malloc((size_t)length);
    CHECK(bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    NCR_Handle image = 0;
    NCR_Bytes input = {bytes, (uint32_t)length};
    CHECK((framework ? api->load_framework : api->base.load)(context, input, &image) == NCR_OK);
    free(bytes);
    return image;
}

static void call_arg(NCR_Handle image, const char *name, int32_t input, NCR_Status expected, int32_t value) {
    NCR_Handle method = 0;
    CHECK(api->base.resolve(context, image, text("Nova.Calli.Cases"), text(name), text("i32(i32)"), &method) == NCR_OK);
    int32_t result = INT32_MAX;
    NCR_Status status = api->base.invoke_i32(context, method, &input, 1, &result);
    printf("%s(%d) status=%d result=%d\n", name, (int)input, (int)status, (int)result);
    if (status != NCR_OK) {
        NCR_FailureInfo info;
        uint32_t needed;
        uint8_t message[512];
        CHECK(api->base.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
        CHECK(api->base.base.diagnostic(message, sizeof(message), &needed) == NCR_OK);
        printf("  %s stage=%u il=%u steps=%llu effects=%u\n", (char *)message,
               (unsigned)info.stage, (unsigned)info.il_offset, (unsigned long long)info.steps, (unsigned)info.effects);
        if (expected == NCR_MANAGED_EXCEPTION) {
            CHECK(info.stage == NCR_STAGE_EXECUTE && info.steps > 0);
        } else {
            CHECK(info.stage == NCR_STAGE_PREPARE && !info.steps && !info.effects);
        }
        CHECK(result == INT32_MAX && info.health == NCR_HEALTH_HEALTHY);
    }
    CHECK(status == expected && (status != NCR_OK || result == value));
}

static void call(NCR_Handle image, const char *name, NCR_Status expected, int32_t value) {
    call_arg(image, name, 21, expected, value);
}

int main(int argc, char **argv) {
    const NCR_Api *base;
    CHECK(argc == 5 && ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) == NCR_OK);
    api = (const NCR_ApiR3 *)base;
    CHECK(base->create(&context) == NCR_OK);
    NCR_Handle image = load(argv[1], 0);
    for (int i = 2; i < argc; ++i) load(argv[i], 1);
    CHECK(api->base.seal(context) == NCR_OK);
    call(image, "Managed", NCR_OK, 42);
    call(image, "Closed", NCR_OK, 21);
    call(image, "Empty", NCR_OK, 38);
    call(image, "Local", NCR_OK, 86);
    call(image, "UseGeneric", NCR_OK, 21);
    call(image, "Raw", NCR_BAD_IMAGE, 0);
    call(image, "Erased", NCR_BAD_IMAGE, 0);
    call(image, "Native", NCR_UNSUPPORTED, 0);
    call(image, "Naked", NCR_UNSUPPORTED, 0);
    call(image, "Branch", NCR_OK, 42);
    call_arg(image, "Branch", -5, NCR_OK, -10);
    call(image, "PassParam", NCR_OK, 42);
    call_arg(image, "PassParam", -5, NCR_OK, -15);
    call(image, "ReturnPick", NCR_OK, 42);
    call_arg(image, "ReturnPick", -5, NCR_OK, -15);
    call(image, "FieldUse", NCR_OK, 42);
    call_arg(image, "FieldUse", -5, NCR_OK, -15);
    call(image, "StaticUse", NCR_OK, 42);
    call_arg(image, "StaticUse", -5, NCR_OK, -15);
    call(image, "StructUse", NCR_OK, 42);
    call_arg(image, "StructUse", -5, NCR_OK, -15);
    call(image, "ArrUse", NCR_OK, 63);
    call_arg(image, "ArrUse", 20, NCR_OK, 40);
    call(image, "Compare", NCR_OK, 7);
    call_arg(image, "Compare", -5, NCR_OK, 6);
    call(image, "HigherOrder", NCR_OK, 63);
    call(image, "NullDefault", NCR_MANAGED_EXCEPTION, 0);
    call(image, "NullField", NCR_MANAGED_EXCEPTION, 0);
    call(image, "NullArray", NCR_MANAGED_EXCEPTION, 0);
    call(image, "Managed", NCR_OK, 42);
    CHECK(base->close(context) == NCR_OK);
    return 0;
}
