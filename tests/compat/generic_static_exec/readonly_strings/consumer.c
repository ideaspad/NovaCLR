#define _CRT_SECURE_NO_WARNINGS
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t context;

static void check(int ok, int line) {
    if (ok) return;
    char message[1024] = {0};
    uint32_t size = 0;
    (void)novaclr_diagnostic(message, sizeof message, &size);
    fprintf(stderr, "line %d %s\n", line, message);
    if (context) (void)novaclr_destroy(context);
    exit(1);
}
#define CHECK(expr) check((expr), __LINE__)

static uint64_t load(const char *path) {
    FILE *input = fopen(path, "rb");
    CHECK(input != NULL && fseek(input, 0, SEEK_END) == 0);
    const long size = ftell(input);
    CHECK(size > 0 && fseek(input, 0, SEEK_SET) == 0);
    uint8_t *bytes = malloc((size_t)size);
    CHECK(bytes != NULL && fread(bytes, 1, (size_t)size, input) == (size_t)size);
    CHECK(fclose(input) == 0);
    uint64_t image = 0;
    CHECK(novaclr_load(context, bytes, (uint32_t)size, &image) == 0);
    free(bytes);
    return image;
}

static uint64_t resolve(uint64_t image, const char *type, const char *name) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, image, type, name, "i32(i32)", &method) == 0);
    return method;
}

static uint64_t unresolved(uint64_t image, const char *name, const char *owner, const char *site) {
    const uint64_t method = resolve(image, "Guest", name);
    int32_t x = 7, result = 88444;
    CHECK(novaclr_invoke_i32(context, method, &x, 1, &result) == 5);
    CHECK(result == 88444);
    char message[1024] = {0};
    uint32_t size = 0;
    CHECK(novaclr_diagnostic(message, sizeof message, &size) == 0);
    if (!strstr(message, owner) || !strstr(message, site) || !strstr(message, "unavailable imported static owner")) {
        fprintf(stderr, "wrong missing dependency diagnostic for %s: %s\n", name, message);
        CHECK(0);
    }
    return method;
}

int main(int argc, char **argv) {
    CHECK(argc == 6);
    unsigned collections = 0;
    for (unsigned order = 0; order < 2; ++order) {
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
        uint64_t images[4] = {0};
        uint64_t first = 0, snapshot = 0;
        for (unsigned i = 0; i < 4; ++i) {
            const unsigned slot = order ? 3 - i : i;
            if (order && slot == 0) {
                first = unresolved(images[3], "FirstRead", "Peer.dll!Second.Holder..cctor", "0x06000001 IL_000A");
                snapshot = unresolved(images[3], "Snapshot", "Store.dll!First.Vault..cctor", "0x06000003 IL_0000");
            }
            images[slot] = load(argv[1 + slot]);
        }
        FILE *trace = fopen(argv[5], "r");
        CHECK(trace != NULL);
        char name[32];
        unsigned slot, count = 0;
        int32_t x, expected;
        while (fscanf(trace, "%u %31s %" SCNd32 " %" SCNd32, &slot, name, &x, &expected) == 4) {
            CHECK(slot == 1 || slot == 3);
            uint64_t method;
            if (first && strcmp(name, "FirstRead") == 0) method = first;
            else if (snapshot && strcmp(name, "Snapshot") == 0) method = snapshot;
            else method = resolve(images[slot], slot == 1 ? "First.Vault" : "Guest", name);
            int32_t result = 11223344;
            const int32_t code = novaclr_invoke_i32(context, method, &x, 1, &result);
            if (code || result != expected) {
                fprintf(stderr, "row %u %s(%d) expected=%d, actual=%d status=%d\n",
                        count + 1, name, x, expected, result, code);
                CHECK(0);
            }
            if (strcmp(name, "Collect") == 0 || strcmp(name, "CollectStore") == 0) ++collections;
            ++count;
        }
        CHECK(feof(trace) && fclose(trace) == 0 && count == 40);
        CHECK(novaclr_destroy(context) == 0);
        context = 0;
    }
    printf("ReadonlyStrings contexts=2 rows=80 collections=%u late=2\n", collections);
    return 0;
}
