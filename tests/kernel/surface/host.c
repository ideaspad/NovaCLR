/* Each shard runs in its own process. Every catalog belongs to this thread.
 * Only public installed declarations are visible to this consumer. */
#include <novaclr/api.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_IMAGES 12
static const NCR_ApiR3* api;
static NCR_Handle context, app;
static const char* image_paths[MAX_IMAGES] = {
    "Surface.dll", "System.Private.CoreLib.dll", "System.Runtime.dll", "System.Collections.dll"
};
static unsigned image_count = 4;

static void check(int ok, const char* detail) {
    if (!ok) {
        fprintf(stderr, "%s\n", detail);
        exit(1);
    }
}

static uint64_t now(void) {
    LARGE_INTEGER value;
    check(QueryPerformanceCounter(&value), "missing counter");
    return (uint64_t)value.QuadPart;
}

static NCR_Bytes text(const char* value) {
    const NCR_Bytes span = {(const uint8_t*)value, (uint32_t)strlen(value)};
    return span;
}

static void open_catalog(void) {
    const uint64_t start = now();
    check(api->base.base.create(&context) == NCR_OK, "create");
    const uint64_t created = now();
    NCR_Handle images[MAX_IMAGES] = {0};
    for (unsigned i = 0; i < image_count; ++i) {
        FILE* file = NULL;
        check(fopen_s(&file, image_paths[i], "rb") == 0, "open");
        check(fseek(file, 0, SEEK_END) == 0, "seek");
        const long length = ftell(file);
        check(length > 0 && length <= 64 * 1024 * 1024, "image size");
        rewind(file);
        uint8_t* bytes = malloc((size_t)length);
        check(bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length, "read");
        check(fclose(file) == 0, "file close");
        const NCR_Bytes image = {bytes, (uint32_t)length};
        const NCR_Status status = i ? api->load_framework(context, image, &images[i])
                                    : api->base.load(context, image, &images[i]);
        free(bytes);
        check(status == NCR_OK && images[i], image_paths[i]);
    }
    app = images[0];
    const uint64_t loaded = now();
    check(api->base.seal(context) == NCR_OK, "seal");
    printf("open\t%" PRIu64, context);
    for (unsigned i = 0; i < image_count; ++i) printf("\t%" PRIu64, images[i]);
    printf("\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64 "\n",
           created - start, loaded - created, now() - loaded);
}

static void retire(void) {
    const uint64_t start = now();
    check(api->base.base.close(context) == NCR_OK, "close");
    printf("close\t%" PRIu64 "\t%" PRIu64 "\n", context, now() - start);
    context = 0;
}

static void exercise(const char* name, int32_t argument) {
    if (!context) open_catalog();
    NCR_Handle method = 0;
    int32_t result = INT32_MIN;
    const uint64_t start = now();
    NCR_Status status = api->base.resolve(context, app, text("Surface.Batch"), text(name),
                                          text("i32(i32)"), &method);
    const uint64_t resolved = now();
    if (status == NCR_OK) {
        status = api->base.invoke_i32(context, method, &argument, 1, &result);
    }
    const uint64_t ended = now();
    NCR_FailureInfo info = {0};
    uint8_t message[1024] = {0};
    if (status != NCR_OK) {
        uint32_t needed = 0;
        check(result == INT32_MIN, "rejected call changed result");
        check(api->base.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK &&
              needed == sizeof(info) && info.status == status && info.context == context, "failure snapshot");
        check(api->base.base.diagnostic(message, sizeof(message), &needed) == NCR_OK, "diagnostic");
        for (uint8_t* c = message; *c; ++c) {
            if (*c == '\t' || *c == '\r' || *c == '\n') *c = ' ';
        }
    }
    printf("row\t%s\t%" PRId32 "\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64
           "\t%" PRId32 "\t%" PRId32 "\t%u\t%u\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64
           "\t%" PRIu64 "\t%" PRIu64 "\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%s\n",
           name, argument, context, method, resolved - start, ended - resolved, status, result,
           info.version, info.size, info.request_id, info.context, info.image, info.method, info.steps,
           info.stage, info.effects, info.health, info.disposition, info.token, info.il_offset,
           info.file_offset, (const char*)message);
    if (status && info.disposition != NCR_DISPOSITION_CONTINUE) retire();
    check(fflush(stdout) == 0, "write log");
}

int main(int argc, char** argv) {
    const uint64_t start = now();
    const NCR_Api* table = NULL;
    LARGE_INTEGER freq = {0};
    check(argc >= 2 && (unsigned)(argc - 2) <= MAX_IMAGES - 4 && QueryPerformanceFrequency(&freq),
          "supply request file");
    for (int i = 2; i < argc; ++i) image_paths[image_count++] = argv[i];
    check(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &table) == NCR_OK && table &&
          table->size >= sizeof(NCR_ApiR3), "R3 query");
    api = (const NCR_ApiR3*)table;
    printf("query\t%" PRIu64 "\t%" PRIu64 "\n", (uint64_t)freq.QuadPart, now() - start);
    FILE* requests = NULL;
    check(fopen_s(&requests, argv[1], "r") == 0, "request file");
    char line[256], name[96], extra;
    int32_t argument;
    while (fgets(line, sizeof(line), requests)) {
        check(sscanf_s(line, "%95s\t%" SCNd32 " %c", name, (unsigned)sizeof(name),
                       &argument, &extra, 1u) == 2, "malformed request");
        exercise(name, argument);
    }
    check(!ferror(requests) && fclose(requests) == 0, "request close");
    if (context) retire();
    return 0;
}
