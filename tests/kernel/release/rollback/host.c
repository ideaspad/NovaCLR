/* Single-owner C11 host for the local package exercise. Every process is
 * linked again from its own extracted archive. Never exchange VM handles
 * between separately linked copies, even when their numbers coincide. */
#include <novaclr/api.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "host assertion at %d: %s\n", __LINE__, #test); exit(1); \
} } while (0)
#define EXPAND_TEXT(value) #value
#define GENERATION_TEXT(value) EXPAND_TEXT(value)

static const NCR_Api *api;
#if STAGE >= 1
static const NCR_ApiR1 *r1;
#endif

typedef struct Session {
    NCR_Handle context;
#if STAGE >= 1
    NCR_Handle image;
    NCR_Handle clamp;
#endif
} Session;

#if STAGE >= 1
static NCR_Bytes text(const char *value) {
    NCR_Bytes bytes = {(const uint8_t *)value, (uint32_t)strlen(value)};
    return bytes;
}

static NCR_Handle load(NCR_Handle context, const char *file, int framework) {
    FILE *stream = NULL;
    CHECK(fopen_s(&stream, file, "rb") == 0 && stream);
    CHECK(fseek(stream, 0, SEEK_END) == 0);
    long size = ftell(stream);
    CHECK(size > 0 && fseek(stream, 0, SEEK_SET) == 0);
    uint8_t *buffer = malloc((size_t)size);
    CHECK(buffer && fread(buffer, 1, (size_t)size, stream) == (size_t)size);
    CHECK(fclose(stream) == 0);
    NCR_Bytes input = {buffer, (uint32_t)size};
    NCR_Handle image = 0;
    NCR_Status status;
#if STAGE >= 3
    if (framework) {
        status = ((const NCR_ApiR3 *)api)->load_framework(context, input, &image);
    } else
#else
    CHECK(!framework);
#endif
    {
        status = r1->load(context, input, &image);
    }
    free(buffer);
    CHECK(status == NCR_OK && image);
    return image;
}

static NCR_Handle resolve(Session s, const char *name) {
    NCR_Handle method = 0;
    CHECK(r1->resolve(s.context, s.image, text("Nova.Tests.KernelCases"), text(name),
                      text("i32(i32)"), &method) == NCR_OK && method);
    return method;
}

static void invoke(Session s, NCR_Handle method, int32_t arg, int32_t expected) {
    int32_t result = -12345;
    CHECK(r1->invoke_i32(s.context, method, &arg, 1, &result) == NCR_OK);
    CHECK(result == expected);
}
#endif

static Session create(void) {
    Session s = {0};
    CHECK(api->create(&s.context) == NCR_OK && s.context);
#if STAGE >= 1
    s.image = load(s.context, "KernelCases.dll", 0);
#if STAGE >= 3
    load(s.context, "System.Private.CoreLib.dll", 1);
    load(s.context, "System.Runtime.dll", 1);
    load(s.context, "System.Collections.dll", 1);
#endif
    CHECK(r1->seal(s.context) == NCR_OK);
    s.clamp = resolve(s, "Clamp");
#endif
    return s;
}

static void reject_old(Session old, Session fresh) {
    CHECK(fresh.context != old.context && api->close(old.context) == NCR_STALE_HANDLE);
#if STAGE >= 1
    int32_t value = -12345, x = 4;
    NCR_Handle output = UINT64_MAX;
    CHECK(fresh.image != old.image && fresh.clamp != old.clamp);
    CHECK(r1->resolve(fresh.context, old.image, text("Nova.Tests.KernelCases"), text("Clamp"),
                      text("i32(i32)"), &output) == NCR_STALE_HANDLE && output == UINT64_MAX);
    CHECK(r1->invoke_i32(fresh.context, old.clamp, &x, 1, &value) == NCR_STALE_HANDLE && value == -12345);
    CHECK(r1->invoke_i32(old.context, fresh.clamp, &x, 1, &value) == NCR_STALE_HANDLE && value == -12345);
    puts("stale context image method rejected");
#else
    puts("stale context rejected");
#endif
}

static void replay(Session s) {
#if STAGE >= 1
    invoke(s, s.clamp, -1, 0);
    invoke(s, s.clamp, 4, 4);
    invoke(s, s.clamp, 11, 10);
    puts("Clamp 0 4 10");
#else
    CHECK(s.context != 0);
    puts("lifecycle only");
#endif
#if STAGE >= 2
    NCR_Handle statics = resolve(s, "Statics");
    invoke(s, statics, 0, 112);
    invoke(s, statics, 0, 324);
    puts("Statics 112 324");
#endif
#if STAGE >= 3
    NCR_Handle interior = resolve(s, "Interior");
    invoke(s, interior, 37, 37);
    invoke(s, interior, INT32_MIN, INT32_MIN);
    puts("Interior 37 INT32_MIN");
#endif
}

static void invalid_request(Session s) {
#if STAGE >= 1
    int32_t value = -12345;
    CHECK(r1->invoke_i32(s.context, s.clamp, NULL, 0, &value) == NCR_BAD_ARGUMENT && value == -12345);
    NCR_FailureInfo info;
    uint32_t needed = 0;
    CHECK(r1->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
    CHECK(info.status == NCR_BAD_ARGUMENT && info.stage == NCR_STAGE_INVOKE && !info.steps && !info.effects);
    puts("bad argument before execution");
#else
    NCR_Handle unused = UINT64_MAX;
    CHECK(s.context && api->create(&unused) == NCR_WRONG_STATE && unused == UINT64_MAX);
    puts("second create refused");
#endif
}

/* The generation belongs to the host, outside the library's handle space. */
typedef struct Queue {
    const char *generation;
    int open;
    int pending;
} Queue;

static int submit(Queue *queue, const char *generation) {
    if (!queue->open || strcmp(queue->generation, generation) != 0) {
        return 0;
    }
    ++queue->pending;
    return 1;
}

int main(int argc, char **argv) {
    CHECK(argc == 4 && sizeof(void *) == 8);
    /* Refuse a process launched for another deployment before touching the
     * API. This local host generation is not a runtime handle or a secret. */
    if (strcmp(argv[1], GENERATION_TEXT(GENERATION)) != 0) {
        puts("host generation mismatch");
        return 22;
    }
#if STAGE >= 3
    const uint32_t size = sizeof(NCR_ApiR3);
#elif STAGE >= 1
    const uint32_t size = sizeof(NCR_ApiR1);
#else
    const uint32_t size = sizeof(NCR_Api);
#endif
    CHECK(ncr_query(NCR_API_MAJOR, size, &api) == NCR_OK && api && api->size >= size);
#if STAGE >= 1
    r1 = (const NCR_ApiR1 *)api;
#endif
    Session old = create();
#if STAGE >= 1
    invoke(old, old.clamp, 4, 4); /* Ensure there is a prepared entry to retire. */
#endif
    CHECK(api->close(old.context) == NCR_OK);
    Session active = create();
    reject_old(old, active);
    Queue queue = {argv[1], 1, 0};
    CHECK(!submit(&queue, argv[2]) && queue.pending == 0);
    puts("prior generation refused by host");
    replay(active);
    invalid_request(active);
    CHECK(submit(&queue, argv[1]) && queue.pending == 1);
    const int rollback = strcmp(argv[3], "rollback") == 0;
    if (rollback) {
        puts("simulated downstream failure");
    }
    queue.open = 0;
    CHECK(!submit(&queue, argv[1]) && queue.pending == 1);
#if STAGE >= 1
    invoke(active, active.clamp, 4, 4);
#else
    uint32_t needed = 0;
    CHECK(api->diagnostic(NULL, 0, &needed) == NCR_OK && needed > 1);
#endif
    --queue.pending;
    CHECK(queue.pending == 0 && api->close(active.context) == NCR_OK);
    puts("drained 1 closed");
    return rollback ? 23 : 0;
}
