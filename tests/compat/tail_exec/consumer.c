#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t context;
static const int32_t guard = -12345678;

static void stop_test(int line, const char *expr) {
    char text[1024];
    uint32_t size = 0;
    fprintf(stderr, "tail_exec:%d %s\n", line, expr);
    if (!novaclr_diagnostic(text, sizeof text, &size) && size > 1) {
        fprintf(stderr, "%s\n", text);
    }
    if (context) {
        (void)novaclr_destroy(context);
    }
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) stop_test(__LINE__, #expr); } while (0)

static uint64_t load_image(const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && !fseek(file, 0, SEEK_END));
    const long length = ftell(file);
    CHECK(length > 0 && length <= 64L * 1024 * 1024 && !fseek(file, 0, SEEK_SET));
    const uint32_t size = (uint32_t)length;
    uint8_t *bytes = malloc(size);
    CHECK(bytes && fread(bytes, 1, size, file) == size && !fclose(file));
    uint64_t assembly = 0;
    CHECK(!novaclr_load(context, bytes, size, &assembly) && assembly);
    free(bytes);
    return assembly;
}

static uint64_t resolve(uint64_t image, const char *name) {
    uint64_t method = 0;
    CHECK(!novaclr_resolve(context, image, "TailCases", name, "i32(i32,i32)", &method));
    CHECK(method);
    return method;
}

static void diagnostic(const char *site, const char *reason, const char *owner) {
    char text[1024];
    uint32_t size = 0;
    CHECK(!novaclr_diagnostic(text, sizeof text, &size) && size > 1);
    CHECK(strstr(text, site) && strstr(text, reason) && strstr(text, owner));
}

static void replay(uint64_t image, const char *path) {
    FILE *file = fopen(path, "r");
    CHECK(file);
    char name[64];
    int32_t args[2], expected;
    unsigned count = 0, matched = 0, limited = 0;
    while (fscanf(file, "%63s %" SCNd32 " %" SCNd32 " %" SCNd32,
                  name, &args[0], &args[1], &expected) == 4) {
        const uint64_t method = resolve(image, name);
        int32_t actual = guard;
        const int32_t status = novaclr_invoke_i32(context, method, args, 2, &actual);
        ++count;
        if (!strcmp(name, "Plain") && args[0] == 64) {
            CHECK(status == 7 && actual == guard);
            diagnostic("0x06000002 IL_000D", "call depth limit", "TailCases.Plain");
            ++limited;
        } else if (!strcmp(name, "Countdown") && args[0] == 90909) {
            CHECK(status == 7 && actual == guard);
            diagnostic("0x06000001 IL_0001", "instruction budget", "TailCases.Countdown");
            ++limited;
        } else if (!strcmp(name, "WideDepth") && args[0] == 63) {
            CHECK(status == 7 && actual == guard);
            diagnostic("0x0600000F IL_0015", "call depth limit", "TailCases.WidePlain");
            ++limited;
        } else if (!strcmp(name, "IndirectWide") && args[0] == 83333) {
            CHECK(status == 7 && actual == guard);
            diagnostic("0x06000016 IL_0000", "instruction budget", "TailCases.IndirectWideLoop");
            ++limited;
        } else if (!strcmp(name, "WideDriver") && args[0] >= 90908) {
            CHECK(status == 7 && actual == guard);
            if (args[0] == 90908)
                diagnostic("0x06000010 IL_000B", "instruction budget", "TailCases.WideDriver");
            else
                diagnostic("0x0600000E IL_000B", "instruction budget", "TailCases.WideLoop");
            ++limited;
        } else {
            if (status || actual != expected) {
                fprintf(stderr, "%s(%" PRId32 ",%" PRId32 ") expected %" PRId32
                        ", got status %" PRId32 " value %" PRId32 "\n",
                        name, args[0], args[1], expected, status, actual);
            }
            CHECK(!status && actual == expected);
            ++matched;
        }
    }
    CHECK(feof(file) && !fclose(file));
    CHECK(count == 59 && matched == 53 && limited == 6);
    printf("tail: %u CLR results matched, %u resource limits\n", matched, limited);
}

static void failures(uint64_t image, uint64_t invalid) {
    const int32_t zero[2] = {0, 42};
    int32_t result = guard;
    CHECK(novaclr_invoke_i32(context, resolve(image, "Forward"), zero, 2, &result) == 6);
    CHECK(result == guard);
    diagnostic("0x06000005 IL_0002", "System.DivideByZeroException", "TailCases.Divide");
    CHECK(novaclr_invoke_i32(context, resolve(image, "IndirectDivide"), zero, 2, &result) == 6);
    CHECK(result == guard);
    diagnostic("0x06000005 IL_0002", "System.DivideByZeroException", "TailCases.Divide");
    const int32_t deep[2] = {256, 0};
    CHECK(novaclr_invoke_i32(context, resolve(image, "VoidDriver"), deep, 2, &result) == 6);
    CHECK(result == guard);
    diagnostic("0x06000007 IL_0005", "System.DivideByZeroException", "TailCases.VoidLoop");

    static const struct { const char *name, *site; } bad[] = {
        {"ExtraStack", "0x0600001A IL_0003"},
        {"Interrupted", "0x0600001B IL_0002"},
        {"JumpInside", "0x0600001C IL_0002"},
        {"WrongReturn", "0x0600001D IL_0002"},
        {"IndirectMismatch", "0x0600001E IL_0008"},
        {"WrongWideArg", "0x0600001F IL_0002"},
        {"WrongWideReturn", "0x06000020 IL_0003"},
        {"WrongWidePointer", "0x06000021 IL_0008"}
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        CHECK(novaclr_invoke_i32(context, resolve(invalid, bad[i].name), zero, 2, &result) == 3);
        CHECK(result == guard);
        diagnostic(bad[i].site, "TailInvalid.dll", bad[i].name);
    }
    puts("tail: 3 target faults, 8 malformed methods rejected");
}

static void batches(uint64_t image) {
    const uint64_t method = resolve(image, "Countdown");
    // Each row has an independent instruction budget. On failure, there is
    // no partial publication, including rows before the first failing one.
    int32_t args[6] = {90908, 1, 90909, 2, 90909, 3};
    int32_t output[3] = {guard, guard, guard};
    CHECK(novaclr_invoke_i32_batch(context, method, args, 2, 3, output) == 7);
    CHECK(output[0] == guard && output[1] == guard && output[2] == guard);
    diagnostic("row=1 0x06000001 IL_0001", "instruction budget", "TailCases.Countdown");
    args[2] = 90908;
    args[4] = 64;
    CHECK(!novaclr_invoke_i32_batch(context, method, args, 2, 3, output));
    CHECK(output[0] == 90909 && output[1] == 90910 && output[2] == 67);
    const uint64_t wide = resolve(image, "WideDriver");
    int32_t wide_args[6] = {90907, 1, 90908, 2, 90909, 3};
    int32_t high[3] = {guard, guard, guard};
    CHECK(novaclr_invoke_i32_batch(context, wide, wide_args, 2, 3, high) == 7);
    CHECK(high[0] == guard && high[1] == guard && high[2] == guard);
    diagnostic("row=1 0x06000010 IL_000B", "instruction budget", "TailCases.WideDriver");
    wide_args[2] = 90907;
    wide_args[4] = 64;
    CHECK(!novaclr_invoke_i32_batch(context, wide, wide_args, 2, 3, high));
    CHECK(high[0] == 90907 && high[1] == 90907 && high[2] == 64);
    puts("tail: batch first error, output protection and recovery OK");
}

int main(int argc, char **argv) {
    CHECK(argc == 4 && novaclr_abi_version() == NOVACLR_ABI_V1);
    CHECK(!novaclr_create(NOVACLR_ABI_V1, &context) && context);
    const uint64_t image = load_image(argv[1]);
    const uint64_t invalid = load_image(argv[3]);
    replay(image, argv[2]);
    failures(image, invalid);
    batches(image);
    CHECK(!novaclr_destroy(context));
    context = 0;
    return EXIT_SUCCESS;
}
