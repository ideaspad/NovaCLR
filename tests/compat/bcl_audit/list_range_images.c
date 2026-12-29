/* The same DLL identity is reused across context generations with different
 * MVIDs. Compare all values with the matching, separately executed caller. */
#define _CRT_SECURE_NO_WARNINGS
#include <novaclr.h>

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { count = 5, message_size = 4096 };
static int iteration;
static const int32_t inputs[count] = {0, 1, -1, INT32_MIN, INT32_MAX};

static void fail(const char *check, int line) {
    char buffer[message_size] = {0};
    uint32_t needed = 0;
    (void)novaclr_diagnostic(buffer, sizeof(buffer), &needed);
    fprintf(stderr, "generation=%d line=%d check=%s diagnostic=%s\n", iteration, line, check, buffer);
    exit(1);
}

#define REQUIRE(condition) do { if (!(condition)) fail(#condition, __LINE__); } while (0)

static uint64_t load(uint64_t context, const char *path) {
    FILE *stream = fopen(path, "rb");
    REQUIRE(stream && !fseek(stream, 0, SEEK_END));
    const long size = ftell(stream);
    REQUIRE(size > 0 && size < (64 << 20) && !fseek(stream, 0, SEEK_SET));
    uint8_t *data = malloc((size_t)size);
    REQUIRE(data && fread(data, 1, (size_t)size, stream) == (size_t)size);
    REQUIRE(!fclose(stream));
    uint64_t handle = 0;
    REQUIRE(!novaclr_load(context, data, (uint32_t)size, &handle) && handle);
    free(data);
    return handle;
}

static uint64_t resolve(uint64_t context, uint64_t image, const char *name) {
    uint64_t method = 0;
    REQUIRE(!novaclr_resolve(context, image, "Entry", name, "i32(i32)", &method) && method);
    return method;
}

static void reject(uint64_t context, uint64_t method, int32_t status) {
    int32_t answer = 0x67452301;
    REQUIRE(novaclr_invoke_i32(context, method, inputs, 1, &answer) == status);
    REQUIRE(answer == 0x67452301);
    int32_t batch[count];
    memcpy(batch, inputs, sizeof(inputs));
    REQUIRE(novaclr_invoke_i32_batch(context, method, batch, 1, count, batch) == status);
    REQUIRE(!memcmp(batch, inputs, sizeof(inputs)));
    if (status != 2) {
        uint32_t needed = 0;
        char buffer[message_size] = {0};
        REQUIRE(!novaclr_diagnostic(buffer, sizeof(buffer), &needed));
        REQUIRE(needed && needed <= sizeof(buffer) && !buffer[needed - 1] && strstr(buffer, "row=0 "));
        fprintf(stderr, "generation=%d status=%" PRId32 " %s\n", iteration, status, buffer);
    }
}

static void evaluate(uint64_t context, uint64_t image, const char *name) {
    uint64_t method = resolve(context, image, name);
    int32_t single[count], batch[count];
    for (size_t i = 0; i < count; ++i)
        REQUIRE(!novaclr_invoke_i32(context, method, &inputs[i], 1, &single[i]));
    memcpy(batch, inputs, sizeof(inputs));
    REQUIRE(!novaclr_invoke_i32_batch(context, method, batch, 1, count, batch));
    REQUIRE(!memcmp(batch, single, sizeof(batch)));
    printf("%d\t%s", iteration, name);
    for (size_t i = 0; i < count; ++i) printf("\t%" PRId32, batch[i]);
    putchar('\n');
}

int main(int argc, char **argv) {
    REQUIRE(argc >= 8 && novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t old_context = 0, old_caller = 0, old_method = 0;
    for (iteration = 0; iteration < 3; ++iteration) {
        uint64_t context = 0;
        REQUIRE(!novaclr_create(NOVACLR_ABI_V1, &context) && context);
        const uint64_t caller = load(context, argv[1]);
        for (int i = 5; i < argc; ++i) (void)load(context, argv[i]);
        const uint64_t both = resolve(context, caller, "Both");
        if (iteration) {
            REQUIRE(context != old_context && caller != old_caller && both != old_method);
            REQUIRE(novaclr_destroy(old_context) == 2);
            uint64_t token = UINT64_MAX;
            REQUIRE(novaclr_resolve(context, old_caller, "Entry", "Both", "i32(i32)", &token) == 2);
            REQUIRE(token == UINT64_MAX);
            reject(context, old_method, 2);
            reject(old_context, both, 2);
        }
        reject(context, both, 5);
        const int left = iteration == 1 ? 3 : 2;
        const int first = iteration == 1 ? 4 : left;
        (void)load(context, argv[first]);
        reject(context, both, 5);
        evaluate(context, caller, first == 4 ? "RightCollect" : "LeftCollect");
        const uint64_t second = load(context, argv[first == 4 ? left : 4]);
        REQUIRE(resolve(context, caller, "Both") == both);
        evaluate(context, caller, "Both");
        evaluate(context, caller, "LeftNew");
        evaluate(context, caller, "RightReclaim");
        reject(context, resolve(context, caller, "UnhandledRead"), 6);
        reject(context, resolve(context, caller, "UnhandledClose"), 6);
        evaluate(context, caller, "Filtered");
        evaluate(context, caller, "Both");
        const uint64_t duplicate = load(context, argv[left == 2 ? 3 : 2]);
        REQUIRE(duplicate != second);
        reject(context, both, 5);
        evaluate(context, caller, "RightCollect");
        REQUIRE(!novaclr_destroy(context));
        reject(context, both, 2);
        old_context = context;
        old_caller = caller;
        old_method = both;
    }
    return 0;
}
