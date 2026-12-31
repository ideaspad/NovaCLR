#include <novaclr/api.h>

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static NCR_Bytes text(const char *s) {
    NCR_Bytes result = {(const uint8_t *)s, (uint32_t)strlen(s)};
    return result;
}

typedef NCR_Status (NCR_CALL *Load)(NCR_Handle, NCR_Bytes, NCR_Handle *);

static NCR_Handle load_file(Load load, NCR_Handle context, const char *path) {
    FILE *stream = NULL;
    if (fopen_s(&stream, path, "rb") || fseek(stream, 0, SEEK_END)) exit(1);
    const long length = ftell(stream);
    if (length <= 0 || fseek(stream, 0, SEEK_SET)) exit(1);
    uint8_t *data = malloc((size_t)length);
    if (!data || fread(data, 1, (size_t)length, stream) != (size_t)length) exit(1);
    fclose(stream);
    NCR_Handle image = 0;
    NCR_Bytes input = {data, (uint32_t)length};
    const NCR_Status status = load(context, input, &image);
    free(data);
    if (status != NCR_OK) exit(1);
    return image;
}

static NCR_Status invoke(const NCR_ApiR1 *api, NCR_Handle context, NCR_Handle image,
                         const char *name, int32_t input, int32_t *output) {
    NCR_Handle method = 0;
    if (api->resolve(context, image, text("Kernel.Typed.Entry"), text(name), text("i32(i32)"), &method) != NCR_OK) {
        exit(1);
    }
    return api->invoke_i32(context, method, &input, 1, output);
}

static void check_failure(const NCR_ApiR1 *api, NCR_Status status, int32_t output) {
    NCR_FailureInfo info = {0};
    uint32_t needed = 0;
    if (api->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) != NCR_OK ||
        info.status != status || output != INT32_MIN) exit(1);
    if (status == NCR_UNSUPPORTED) {
        if (info.stage != NCR_STAGE_PREPARE || info.effects || info.steps) exit(1);
    } else if (status != NCR_MANAGED_EXCEPTION || info.stage != NCR_STAGE_EXECUTE || !info.steps) {
        exit(1);
    }
}

int main(int argc, char **argv) {
    if (argc != 6 && argc != 7) return 1;
    const NCR_Api *base = NULL;
    if (ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) != NCR_OK) return 1;
    const NCR_ApiR1 *api = (const NCR_ApiR1 *)base;
    const Load framework = ((const NCR_ApiR3 *)base)->load_framework;
    NCR_Handle context = 0;
    if (!framework || base->create(&context) != NCR_OK) return 1;
    const NCR_Handle image = load_file(api->load, context, argv[1]);
    const NCR_Handle floor = argc == 7 ? load_file(api->load, context, argv[6]) : 0;
    for (int i = 3; i < 6; ++i) load_file(framework, context, argv[i]);
    if (api->seal(context) != NCR_OK) return 1;
    FILE *expected = NULL;
    if (fopen_s(&expected, argv[2], "r")) return 1;
    char name[64];
    int32_t input, reference;
    int rows = 0;
    while (fscanf_s(expected, "%63s %" SCNd32 " %" SCNd32, name, (unsigned)sizeof(name),
                    &input, &reference) == 3) {
        int32_t result = INT32_MIN;
        const NCR_Status status = invoke(api, context, image, name, input, &result);
        if (status != NCR_OK || result != reference) {
            fprintf(stderr, "%s(%" PRId32 ") status=%" PRId32 " value=%" PRId32 " expected=%" PRId32 "\n",
                    name, input, status, result, reference);
            return 1;
        }
        ++rows;
    }
    if (!feof(expected) || rows != 60) return 1;
    fclose(expected);
    const char *negative[] = {"WrongType", "DefaultIterator", "EmptyHandle"};
    int refused = 0;
    for (int i = 0; i < 3; ++i) {
        int32_t result = INT32_MIN;
        const NCR_Status status = invoke(api, context, image, negative[i], 7, &result);
        check_failure(api, status, result);
        if (i == 0 && status != NCR_MANAGED_EXCEPTION) return 1;
        if (status == NCR_UNSUPPORTED) ++refused;
        if (invoke(api, context, image, "Argument", 7, &result) != NCR_OK || result != 10) return 1;
    }
    if (floor) {
        // A later call edge weakens the optional-argument bound for Pair
        // after the first use has already been verified. Its exhaustion
        // branch must remain live. A refusal is distinct from an exception.
        int32_t result = INT32_MIN;
        if (invoke(api, context, floor, "Complete", 7, &result) != NCR_OK || result != 47) return 1;
        result = INT32_MIN;
        const NCR_Status status = invoke(api, context, floor, "Weakened", 7, &result);
        check_failure(api, status, result);
        if (invoke(api, context, floor, "Complete", 7, &result) != NCR_OK || result != 47) return 1;
        printf("Argument floor: complete=47 weakened status=%" PRId32 " retry=47\n", status);
    }
    if (base->close(context) != NCR_OK) return 1;
    printf("Typed C ABI: %d matched, %d managed failures, %d preparation refusals, 3 healthy retries\n",
           rows, 3 - refused, refused);
    return 0;
}
