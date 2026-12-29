/* One active ABI v1 context per process. The coordinator releases the two
 * consumers only after they both hold their dependency graphs. */
#define _CRT_SECURE_NO_WARNINGS
#include <novaclr.h>

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { rows = 5, diagnostic_bytes = 1024 };
static const int32_t inputs[rows] = {-42, 0, -1, 1, 7001};
static int generation;
static const char *stage = "start";

struct handles {
    uint64_t context, root, method, leaf, direct;
};

struct result {
    int32_t root[rows], leaf[rows], peer[rows];
    char single[diagnostic_bytes], batch[diagnostic_bytes];
};

static void failed(const char *expression, int line) {
    char message[diagnostic_bytes] = {0};
    uint32_t needed = 0;
    (void)novaclr_diagnostic(message, sizeof(message), &needed);
    fprintf(stderr, "generation=%d stage=%s line=%d failed=%s diagnostic=%s\n",
            generation, stage, line, expression, message);
    exit(1);
}

#define CHECK(expr) do { if (!(expr)) failed(#expr, __LINE__); } while (0)

static uint64_t load(uint64_t context, const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    const long size = ftell(file);
    CHECK(size > 0 && size <= 64 * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = malloc((size_t)size);
    CHECK(data && fread(data, 1, (size_t)size, file) == (size_t)size);
    CHECK(fclose(file) == 0);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, data, (uint32_t)size, &assembly) == 0 && assembly);
    free(data);
    return assembly;
}

static uint64_t resolve(uint64_t context, uint64_t assembly, const char *type) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, type, "Evaluate", "i32(i32)", &method) == 0 && method);
    return method;
}

static void diagnostic(char *message) {
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(message, diagnostic_bytes, &needed) == 0);
    CHECK(needed > 1 && needed <= diagnostic_bytes && message[needed - 1] == '\0');
}

static void reject(uint64_t context, uint64_t method, int32_t status) {
    int32_t value = 123456789;
    CHECK(novaclr_invoke_i32(context, method, inputs, 1, &value) == status && value == 123456789);
    int32_t batch[rows];
    memcpy(batch, inputs, sizeof(inputs));
    CHECK(novaclr_invoke_i32_batch(context, method, batch, 1, rows, batch) == status);
    CHECK(memcmp(batch, inputs, sizeof(inputs)) == 0);
    char message[diagnostic_bytes];
    diagnostic(message);
    fprintf(stderr, "generation=%d stage=%s rejection=%" PRId32 " %s\n",
            generation, stage, status, message);
    if (status == 5) {
        CHECK(strstr(message, "row=0 ") && strstr(message, "IL_"));
    } else {
        CHECK(status == 2 && !strstr(message, "row="));
    }
}

static void stale(const struct handles *now, const struct handles *old) {
    stage = "stale";
    CHECK(now->context != old->context && now->method != old->method && now->root != old->root);
    CHECK(novaclr_destroy(old->context) == 2);
    uint64_t out = UINT64_MAX;
    CHECK(novaclr_resolve(now->context, old->root, "Linked.Root", "Evaluate", "i32(i32)", &out) == 2);
    CHECK(out == UINT64_MAX);
    CHECK(novaclr_resolve(now->context, old->leaf, "Linked.Leaf", "Evaluate", "i32(i32)", &out) == 2);
    CHECK(out == UINT64_MAX);
    reject(now->context, old->method, 2);
    reject(now->context, old->direct, 2);
    reject(old->context, now->method, 2);
}

static void overflow(const struct handles *now, struct result *result) {
    stage = "checked-multiply";
    const int32_t args[] = {1, 0, INT32_MAX, -1};
    int32_t value = 123456789;
    CHECK(novaclr_invoke_i32(now->context, now->method, args + 2, 1, &value) == 6 && value == 123456789);
    diagnostic(result->single);
    int32_t batch[4];
    memcpy(batch, args, sizeof(args));
    CHECK(novaclr_invoke_i32_batch(now->context, now->method, batch, 1, 4, batch) == 6);
    CHECK(memcmp(batch, args, sizeof(args)) == 0);
    diagnostic(result->batch);
}

static void evaluate(uint64_t context, uint64_t method, int32_t *values) {
    for (int i = 0; i < rows; i++) {
        values[i] = 123456789;
        CHECK(novaclr_invoke_i32(context, method, inputs + i, 1, values + i) == 0);
    }
    int32_t batch[rows];
    memcpy(batch, inputs, sizeof(inputs));
    CHECK(novaclr_invoke_i32_batch(context, method, batch, 1, rows, batch) == 0);
    CHECK(memcmp(batch, values, sizeof(inputs)) == 0);
}

static void emit(const char *label, const int32_t *values) {
    printf("%d\t%s", generation, label);
    for (int i = 0; i < rows; ++i) {
        printf("\t%" PRId32, values[i]);
    }
    putchar('\n');
}

int main(int argc, char **argv) {
    CHECK(argc == 6 && novaclr_abi_version() == NOVACLR_ABI_V1);
    struct handles old = {0};
    struct result results[2] = {0};
    for (generation = 0; generation < 2; ++generation) {
        struct handles now = {0};
        stage = "create";
        CHECK(novaclr_create(NOVACLR_ABI_V1, &now.context) == 0 && now.context);
        uint64_t second = UINT64_MAX;
        CHECK(novaclr_create(NOVACLR_ABI_V1, &second) == 8 && second == UINT64_MAX);
        now.root = load(now.context, argv[1]);
        now.method = resolve(now.context, now.root, "Linked.Root");
        stage = "missing-middle";
        reject(now.context, now.method, 5);
        (void)load(now.context, argv[2]);
        stage = "missing-leaf";
        reject(now.context, now.method, 5);
        stage = "lower-version";
        (void)load(now.context, argv[5]);
        reject(now.context, now.method, 5);
        stage = "exact-version";
        now.leaf = load(now.context, argv[3 + generation]);
        now.direct = resolve(now.context, now.leaf, "Linked.Leaf");
        CHECK(resolve(now.context, now.root, "Linked.Root") == now.method);
        if (generation) {
            stale(&now, &old);
        }
        stage = "barrier";
        printf("ready %d\n", generation);
        CHECK(fflush(stdout) == 0 && getchar() == 'G');

        struct result *result = &results[generation];
        overflow(&now, result);
        stage = "recover";
        evaluate(now.context, now.method, result->root);

        /* Revalidation must invalidate the old caller plan while explicit
         * definition handles still select the two individual implementations. */
        stage = "ambiguous";
        const uint64_t peer = load(now.context, argv[4 - generation]);
        CHECK(peer != now.leaf);
        reject(now.context, now.method, 5);
        CHECK(resolve(now.context, now.leaf, "Linked.Leaf") == now.direct);
        evaluate(now.context, now.direct, result->leaf);
        evaluate(now.context, resolve(now.context, peer, "Linked.Leaf"), result->peer);
        stage = "retire";
        CHECK(novaclr_destroy(now.context) == 0);
        reject(now.context, now.method, 2);
        old = now;
    }
    for (generation = 0; generation < 2; ++generation) {
        const struct result *result = &results[generation];
        emit("root", result->root);
        emit("leaf", result->leaf);
        emit("peer", result->peer);
        printf("%d\tsingle\t%s\n%d\tbatch\t%s\n",
               generation, result->single, generation, result->batch);
    }
    return 0;
}
