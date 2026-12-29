/* TASK-027. Replay independent .NET traces through the installed C ABI. */
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "statics ABI failure at line %d: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

typedef struct {
    uint64_t context, assembly, add;
    int32_t final_value;
} Loaded;

typedef struct {
    char type[32], name[32], exception[64], location[16];
    int count, failure;
    int32_t args[4], expected[4];
} Call;

static unsigned replays, calls, rows, errors;

static FILE *open_input(const char *path) {
    FILE *file = NULL;
#ifdef _MSC_VER
    CHECK(fopen_s(&file, path, "rb") == 0);
#else
    file = fopen(path, "rb");
#endif
    CHECK(file != NULL);
    return file;
}

static uint64_t create_context(void) {
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context != 0);
    return context;
}

static Loaded load(uint64_t context, const char *path, uint64_t expired) {
    FILE *file = open_input(path);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && (uint64_t)length <= UINT32_MAX);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    const uint32_t size = (uint32_t)length;
    uint8_t *bytes = malloc(size);
    CHECK(bytes != NULL && fread(bytes, 1, size, file) == size);
    CHECK(fclose(file) == 0);
    if (expired) {
        uint64_t assembly = UINT64_MAX;
        CHECK(novaclr_load(expired, bytes, size, &assembly) == 2 && assembly == UINT64_MAX);
    }
    Loaded image = {context, 0, 0, 0};
    CHECK(novaclr_load(context, bytes, size, &image.assembly) == 0 && image.assembly != 0);
    free(bytes);
    return image;
}

static int read_call(FILE *file, Call *call) {
    char line[192];
    if (!fgets(line, sizeof line, file)) {
        CHECK(feof(file) && !ferror(file));
        return 0;
    }
    const char *format = "%31s %31s %d %d %63s %15s";
#ifdef _MSC_VER
    const int fields = sscanf_s(line, format, call->type, (unsigned)sizeof call->type,
        call->name, (unsigned)sizeof call->name, &call->count, &call->failure,
        call->exception, (unsigned)sizeof call->exception, call->location, (unsigned)sizeof call->location);
#else
    const int fields = sscanf(line, format, call->type, call->name, &call->count,
                              &call->failure, call->exception, call->location);
#endif
    CHECK(fields == 6 && call->count >= 1 && call->count <= 4);
    CHECK(call->failure >= -1 && call->failure < call->count);
    for (int i = 0; i < call->count; ++i) {
        CHECK(fgets(line, sizeof line, file) != NULL);
#ifdef _MSC_VER
        CHECK(sscanf_s(line, "%" SCNd32 " %" SCNd32, &call->args[i], &call->expected[i]) == 2);
#else
        CHECK(sscanf(line, "%" SCNd32 " %" SCNd32, &call->args[i], &call->expected[i]) == 2);
#endif
    }
    return 1;
}

static uint64_t resolve(const Loaded *image, const char *type, const char *name) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(image->context, image->assembly, type, name, "i32(i32)", &method) == 0);
    CHECK(method != 0);
    return method;
}

static void compare(const Loaded *image, const Call *call) {
    const uint64_t method = resolve(image, call->type, call->name);
    int32_t result[4], expected[4];
    for (int i = 0; i < call->count; ++i) {
        result[i] = call->expected[i] == INT32_MIN + i ? INT32_MAX : INT32_MIN + i;
        expected[i] = call->failure < 0 ? call->expected[i] : result[i];
    }
    const int32_t status = call->count == 1
        ? novaclr_invoke_i32(image->context, method, call->args, 1, result)
        : novaclr_invoke_i32_batch(image->context, method, call->args, 1, (uint32_t)call->count, result);
    int match = status == (call->failure < 0 ? 0 : 6);
    char message[2048] = "";
    if (status != 0) {
        uint32_t needed = 0;
        CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
        CHECK(needed > 1 && needed <= sizeof message && message[needed - 1] == '\0');
        const char *site = strcmp(call->exception, "System.TypeInitializationException") == 0
            ? (strcmp(call->type, "Broken") == 0 ? "Broken..cctor" : "Deferred..cctor") : call->name;
        match = match && strstr(message, call->exception) && strstr(message, call->location)
            && strstr(message, site);
        if (call->count > 1) {
            char row[32];
            CHECK(snprintf(row, sizeof row, "row=%d ", call->failure) > 0);
            match = match && strstr(message, row);
        }
    }
    for (int i = 0; i < call->count; ++i) {
        if (!match || result[i] != expected[i]) {
            fprintf(stderr, "replay=%u call=%u %s.%s row=%d x=%" PRId32
                    " expected=%" PRId32 " actual=%" PRId32 " error=%s %s first=%d status=%" PRId32 " %s\n",
                    replays, calls, call->type, call->name, i, call->args[i], expected[i], result[i],
                    call->exception, call->location, call->failure, status, message);
            exit(EXIT_FAILURE);
        }
    }
}

static void replay(Loaded *image, const char *path) {
    FILE *file = open_input(path);
    Call call = {0};
    while (read_call(file, &call)) {
        compare(image, &call);
        ++calls;
        rows += (unsigned)call.count;
        errors += call.failure >= 0;
    }
    CHECK(fclose(file) == 0);
    CHECK(strcmp(call.type, "Counter") == 0 && strcmp(call.name, "Read") == 0);
    image->final_value = call.expected[0];
    ++replays;
}

/* Read the old image again after a second image reaches a different final value. */
static void check_isolation(const Loaded *image) {
    const uint64_t method = resolve(image, "Counter", "Read");
    const int32_t arg = 0;
    int32_t result = 0;
    CHECK(novaclr_invoke_i32(image->context, method, &arg, 1, &result) == 0);
    CHECK(result == image->final_value);
    /* A previously issued handle must survive loading another copy and
     * rejecting stale handles. Add(0) must return the same traced value. */
    CHECK(resolve(image, "Counter", "Add") == image->add);
    result = image->final_value == INT32_MIN ? INT32_MAX : INT32_MIN;
    CHECK(novaclr_invoke_i32(image->context, image->add, &arg, 1, &result) == 0);
    CHECK(result == image->final_value);
}

/* TASK-052. Test invalid pairings with a mutating method. Even a rejected
 * call that silently changes a static field must fail the isolation check. */
static void reject_handles(uint64_t context, const Loaded *image) {
    uint64_t method = UINT64_MAX;
    CHECK(novaclr_resolve(context, image->assembly, "Counter", "Add", "i32(i32)", &method) == 2);
    CHECK(method == UINT64_MAX);
    const int32_t args[] = {7, 11};
    int32_t value = INT32_MIN;
    CHECK(novaclr_invoke_i32(context, image->add, args, 1, &value) == 2 && value == INT32_MIN);
    int32_t batch[] = {INT32_MIN, INT32_MAX};
    CHECK(novaclr_invoke_i32_batch(context, image->add, args, 1, 2, batch) == 2);
    CHECK(batch[0] == INT32_MIN && batch[1] == INT32_MAX);
}

static void run_pair(const char *dll, const char *one, const char *two,
                     Loaded current[2], const Loaded *previous) {
    const uint64_t context = create_context();
    const uint64_t expired = previous ? previous[0].context : 0;
    CHECK(context != expired);
    for (int i = 0; i < 2; ++i) {
        current[i] = load(context, dll, expired);
        replay(&current[i], i == 0 ? one : two);
        current[i].add = resolve(&current[i], "Counter", "Add");
    }
    CHECK(current[0].assembly != current[1].assembly);
    CHECK(current[0].final_value != current[1].final_value);

    uint64_t other = UINT64_MAX;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &other) == 8 && other == UINT64_MAX);
    if (previous) {
        CHECK(novaclr_destroy(expired) == 2);
        for (int i = 0; i < 2; ++i) {
            reject_handles(expired, &previous[i]);
            reject_handles(context, &previous[i]);
            reject_handles(expired, &current[i]);
        }
    }
    check_isolation(&current[0]);
    check_isolation(&current[1]);
    CHECK(novaclr_destroy(context) == 0);
    CHECK(novaclr_destroy(context) == 2);
    reject_handles(context, &current[0]);
    reject_handles(context, &current[1]);
}

int main(int argc, char **argv) {
    CHECK(argc == 4 && novaclr_abi_version() == NOVACLR_ABI_V1);
    Loaded first[2], second[2];
    run_pair(argv[1], argv[2], argv[3], first, NULL);
    run_pair(argv[1], argv[3], argv[2], second, first);
    CHECK(replays == 4 && calls == 824 && rows == 1540 && errors == 48);
    printf("replays=%u calls=%u rows=%u errors=%u\n", replays, calls, rows, errors);
    return 0;
}
