/* A foreign TypeSpec token must travel with its defining assembly. */
#include <novaclr/api.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const NCR_ApiR3* api;

static void check(int ok, const char* why) {
    if (!ok) {
        fprintf(stderr, "%s\n", why);
        exit(1);
    }
}

static NCR_Bytes text(const char* value) {
    const NCR_Bytes span = {(const uint8_t*)value, (uint32_t)strlen(value)};
    return span;
}

static NCR_Handle load(NCR_Handle context, const char* name, int framework) {
    FILE* input = NULL;
    check(!fopen_s(&input, name, "rb") && !fseek(input, 0, SEEK_END), name);
    const long size = ftell(input);
    check(size > 0 && size <= 64 * 1024 * 1024, "size");
    rewind(input);
    uint8_t* data = malloc((size_t)size);
    check(data && fread(data, 1, (size_t)size, input) == (size_t)size && !fclose(input), "read");
    const NCR_Bytes image = {data, (uint32_t)size};
    NCR_Handle handle = 0;
    const NCR_Status status = framework ? api->load_framework(context, image, &handle)
                                        : api->base.load(context, image, &handle);
    free(data);
    check(status == NCR_OK && handle, "load");
    return handle;
}

static NCR_Handle resolve(NCR_Handle context, NCR_Handle app, const char* name) {
    NCR_Handle method = 0;
    check(api->base.resolve(context, app, text("ConstraintImage"), text(name),
                            text("i32(i32)"), &method) == NCR_OK && method, "resolve");
    return method;
}

static void probe(NCR_Handle context, NCR_Handle app, const char* name, NCR_Handle origin) {
    const NCR_Handle method = resolve(context, app, name);
    const int32_t x = 4;
    int32_t result = INT32_MIN;
    const NCR_Status status = api->base.invoke_i32(context, method, &x, 1, &result);
    NCR_FailureInfo info = {0};
    uint32_t needed = 0;
    uint8_t diagnostic[512] = {0};
    check(api->base.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK,
          "failure_info");
    check(api->base.base.diagnostic(diagnostic, sizeof(diagnostic), &needed) == NCR_OK, "diagnostic");
    printf("%s status=%" PRId32 " stage=%" PRIu32 " token=%08" PRIX32 " il=%" PRIu32
           " file=%" PRIu32 " image=%" PRIu64 " expected=%" PRIu64 " %s\n",
           name, status, info.stage, info.token, info.il_offset, info.file_offset,
           info.image, origin, (const char*)diagnostic);
    check(status == NCR_UNSUPPORTED && info.status == status && info.stage == NCR_STAGE_PREPARE &&
          info.context == context && info.method == method && info.request_id &&
          info.token == 0x1b000001 && info.file_offset == UINT32_MAX && info.il_offset == UINT32_MAX &&
          !info.steps && !info.effects && info.disposition == NCR_DISPOSITION_CONTINUE &&
          info.health == NCR_HEALTH_HEALTHY && result == INT32_MIN, "changed rejection");
    check(info.image == origin, "wrong TypeSpec image");
}

static void run(int reverse) {
    NCR_Handle context = 0;
    check(api->base.base.create(&context) == NCR_OK, "create");
    const NCR_Handle first = load(context, reverse ? "Remote.dll" : "Entry.dll", 0);
    const NCR_Handle next = load(context, reverse ? "Entry.dll" : "Remote.dll", 0);
    const NCR_Handle app = reverse ? next : first;
    const NCR_Handle provider = reverse ? first : next;
    load(context, "System.Private.CoreLib.dll", 1);
    load(context, "System.Runtime.dll", 1);
    load(context, "System.Collections.dll", 1);
    check(first != next && api->base.seal(context) == NCR_OK, "seal");
    probe(context, app, "ViaLocal", app);
    probe(context, app, "ViaRemote", provider);
    const int32_t x = 4;
    int32_t result = INT32_MIN;
    check(api->base.invoke_i32(context, resolve(context, app, "Plain"), &x, 1, &result) == NCR_OK &&
          result == 7, "subsequent request");
    check(api->base.base.close(context) == NCR_OK, "close");
}

int main(void) {
    const NCR_Api* table = NULL;
    check(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &table) == NCR_OK && table, "R3");
    api = (const NCR_ApiR3*)table;
    run(0);
    run(1);
    return 0;
}
