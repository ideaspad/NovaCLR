#include <novaclr/api.h>

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static NCR_Bytes text(const char *value) {
    NCR_Bytes span = {(const uint8_t *)value, (uint32_t)strlen(value)};
    return span;
}

typedef NCR_Status (NCR_CALL *LoadFile)(NCR_Handle, NCR_Bytes, NCR_Handle *);

static NCR_Status load_input(LoadFile load, NCR_Handle context, const char *name, NCR_Handle *image) {
    FILE *stream = NULL;
    if (fopen_s(&stream, name, "rb") || fseek(stream, 0, SEEK_END)) exit(1);
    long length = ftell(stream);
    if (length <= 0 || fseek(stream, 0, SEEK_SET)) exit(1);
    uint8_t *buffer = malloc((size_t)length);
    if (!buffer || fread(buffer, 1, (size_t)length, stream) != (size_t)length) exit(1);
    fclose(stream);
    NCR_Bytes input = {buffer, (uint32_t)length};
    NCR_Status status = load(context, input, image);
    free(buffer);
    return status;
}

int main(int argc, char **argv) {
    /* Explicit files only. Leave package selection to the caller. */
    if (argc < 4 || argc > 4 + 172) return 1;
    const NCR_Api *base = NULL;
    LoadFile framework = NULL;
    if (argc > 4) {
#ifdef NCR_MANAGED_EXCEPTION
        if (ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) != NCR_OK) return 1;
        framework = ((const NCR_ApiR3 *)base)->load_framework;
        if (!framework) return 1;
#else
        return 1;
#endif
    } else if (ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR1), &base) != NCR_OK) {
        return 1;
    }
    const NCR_ApiR1 *api = (const NCR_ApiR1 *)base;
    NCR_Handle context = 0, image = 0, method = 0;
    if (base->create(&context) != NCR_OK) return 1;
    NCR_Status status = load_input(api->load, context, argv[1], &image);
    for (int i = 4; i < argc && status == NCR_OK; ++i) {
        NCR_Handle extra = 0;
        status = load_input(framework, context, argv[i], &extra);
    }
    if (status == NCR_OK) status = api->seal(context);
    if (status == NCR_OK) {
        status = api->resolve(context, image, text(argv[2]), text(argv[3]), text("i32()"), &method);
    }
    int32_t result = INT32_MIN;
    if (status == NCR_OK) status = api->invoke_i32(context, method, NULL, 0, &result);
    if (status == NCR_OK) {
        printf("%" PRId32 "\n", result);
    } else {
        NCR_FailureInfo info = {0};
        uint32_t needed = 0;
        uint8_t message[2048];
        if (api->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) != NCR_OK ||
            info.status != status || result != INT32_MIN ||
            base->diagnostic(message, sizeof(message), &needed) != NCR_OK) return 1;
        fprintf(stderr, "status=%" PRId32 " stage=%" PRIu32 " token=%08" PRIx32
                " il=%08" PRIx32 " effects=%" PRIu32 " steps=%" PRIu64 " %s\n",
                status, info.stage, info.token, info.il_offset, info.effects, info.steps, (char *)message);
    }
    if (base->close(context) != NCR_OK) return 1;
    if (status == NCR_OK) return 0;
    return status == NCR_UNSUPPORTED ? 8 : 3;
}
