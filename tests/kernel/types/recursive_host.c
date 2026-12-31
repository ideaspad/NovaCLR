/* Use the installed C ABI. Both assembly orders must report the same owner. */
#include <novaclr/api.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const NCR_ApiR3* api;

static void require(int ok, const char* why) {
    if (!ok) {
        fprintf(stderr, "unexpected outcome: %s\n", why);
        exit(EXIT_FAILURE);
    }
}

static NCR_Bytes text(const char* value) {
    const NCR_Bytes span = {(const uint8_t*)value, (uint32_t)strlen(value)};
    return span;
}

static NCR_Handle load(NCR_Handle context, const char* name, int framework) {
    FILE* input = NULL;
    require(!fopen_s(&input, name, "rb") && !fseek(input, 0, SEEK_END), name);
    const long size = ftell(input);
    require(size > 0 && size <= 64 * 1024 * 1024, name);
    rewind(input);
    uint8_t* data = malloc((size_t)size);
    require(data && fread(data, 1, (size_t)size, input) == (size_t)size && !fclose(input), name);
    const NCR_Bytes image = {data, (uint32_t)size};
    NCR_Handle handle = 0;
    const NCR_Status status = framework ? api->load_framework(context, image, &handle)
                                        : api->base.load(context, image, &handle);
    free(data);
    require(status == NCR_OK && handle, name);
    return handle;
}

int main(int argc, char** argv) {
    const NCR_Api* table = NULL;
    require(argc == 2 && ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &table) == NCR_OK && table, "R3");
    api = (const NCR_ApiR3*)table;
    const int reverse = !strcmp(argv[1], "reverse");
    NCR_Handle context = 0;
    require(table->create(&context) == NCR_OK, "create");
    const NCR_Handle first = load(context, reverse ? "Contracts.dll" : "Cases.dll", 0);
    const NCR_Handle next = load(context, reverse ? "Cases.dll" : "Contracts.dll", 0);
    const NCR_Handle app = reverse ? next : first;
    const NCR_Handle contract = reverse ? first : next;
    load(context, "System.Private.CoreLib.dll", 1);
    load(context, "System.Runtime.dll", 1);
    load(context, "System.Collections.dll", 1);
    require(first != next && api->base.seal(context) == NCR_OK, "seal");

    static const char* const methods[] = {
        "Identity", "Permutation", "ConstantReset", "RecursiveBound",
        "TypeGrowth", "MutualGrowth", "BaseGrowth", "MethodReset",
        "MethodGrowth", "Separate", "MissingEdge", "MissingFlag", "Complete"
    };
    static const int32_t values[] = {0, 3, 4};
    for (size_t i = 0; i < sizeof(methods) / sizeof(*methods); ++i) {
        const char* name = methods[i];
        NCR_Handle method = 0;
        require(api->base.resolve(context, app, text("Boundary.Cases"), text(name),
                                  text("i32(i32)"), &method) == NCR_OK && method, name);
        for (size_t j = 0; j < sizeof(values) / sizeof(*values); ++j) {
            const int32_t x = values[j];
            int32_t result = INT32_MIN;
            const NCR_Status status = api->base.invoke_i32(context, method, &x, 1, &result);
            if (status == NCR_OK) {
                printf("%s,%" PRId32 ",%" PRId32 "\n", name, x, result);
                continue;
            }
            NCR_FailureInfo info = {0};
            uint32_t needed = 0;
            uint8_t reason[512] = {0};
            require(api->base.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK,
                    "failure_info");
            require(table->diagnostic(reason, sizeof(reason), &needed) == NCR_OK, "diagnostic");
            fprintf(stderr, "%s input=%" PRId32 " status=%" PRId32 " stage=%" PRIu32 " token=%08" PRIX32
                    " il=%" PRIu32 " image=%" PRIu64 " steps=%" PRIu64 " effects=%" PRIu32 " %s\n",
                    name, x, status, info.stage, info.token, info.il_offset, info.image, info.steps,
                    info.effects, (const char*)reason);
            require(info.status == status && info.stage == NCR_STAGE_PREPARE &&
                    info.context == context && info.method == method && info.request_id &&
                    !info.steps && !info.effects && info.disposition == NCR_DISPOSITION_CONTINUE &&
                    info.health == NCR_HEALTH_HEALTHY && result == INT32_MIN, name);
            if (!strcmp(name, "MissingFlag") || !strcmp(name, "MissingEdge")) {
                const uint32_t tag = !strcmp(name, "MissingFlag") ? 0x2a : 0x2c;
                require(info.image == contract && info.token >> 24 == tag && info.il_offset == UINT32_MAX, name);
            } else {
                require(info.image == app && info.token >> 24 == 6 && info.il_offset != UINT32_MAX, name);
            }
            printf("%s,%" PRId32 ",status=%" PRId32 "\n", name, x, status);
        }
    }
    require(table->close(context) == NCR_OK, "close");
    return 0;
}
