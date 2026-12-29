/* Replay a stateful CoreCLR trace. Never re-run a failed initialization. */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t context;

static void fail(const char *expr, int line) {
    char message[1024];
    uint32_t needed = 0;
    fprintf(stderr, "generic static line %d: %s\n", line, expr);
    if (novaclr_diagnostic(message, sizeof message, &needed) == 0 && needed > 1) {
        fprintf(stderr, "%s\n", message);
    }
    if (context) (void)novaclr_destroy(context);
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) fail(#expr, __LINE__); } while (0)

static uint64_t load_image(const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && length <= 64L * 1024 * 1024);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    const uint32_t size = (uint32_t)length;
    uint8_t *bytes = malloc(size);
    CHECK(bytes && fread(bytes, 1, size, file) == size && fclose(file) == 0);
    uint64_t assembly = UINT64_MAX;
    const int32_t status = novaclr_load(context, bytes, size, &assembly);
    free(bytes);
    CHECK(status == 0 || assembly == UINT64_MAX);
    CHECK(status == 0 && assembly && assembly != UINT64_MAX);
    return assembly;
}

static const char *const methods[] = {
    "SeedBytes", "ByteOrder", "SavedBytes", "CurrentBytes", "FailedStamp", "WordStamp",
    "SavedWord", "SmallState", "StoreSmall", "SmallBits",
    "Starts", "Word", "AddWord", "Text", "TextProperty", "WordProperty", "Both",
    "Reverse", "ReadCell", "WriteCell", "CellProperty", "RecWord", "RecText",
    "Reentries", "Attempts", "SetDivisor", "Fail", "Good", "Retry",
    "WideWord", "WideText", "SetWideWord", "SetWideText", "WideBoth", "WideReverse",
    "ReadWideCell", "WriteWideCell", "ReadWideGood", "ReadWideFail", "BumpWideWord",
    "ReadUnsigned", "SetUnsigned", "BumpUnsigned", "DistinctUnsigned",
    "HighNativeOwner", "HighUnsignedOwner", "HighSignedOwner",
    "SignedBalance", "TaggedBalance", "UnsignedBalance", "Transfer", "Accumulate",
    "SingleSign", "DoubleSign", "SetZeros", "StorePrecision", "ReadSingle",
    "ReadDouble", "OtherPrecision", "BumpSingle", "BumpDouble",
    "TextLength", "FirstItem", "ReplaceRoots", "KeepAliases", "AddItem", "AddAlias",
    "ReadOriginal", "ReadLabels", "ReadItems", "ClearRoots",
    "CurrentCounter", "CurrentPeer", "ReplaceCounter", "SaveCounters", "SavedPair", "AddNext", "OriginalPair",
    "BindCounters", "UpdateOriginal", "UpdateNext", "UpdatePrivate", "DropCounters", "DropActions",
    "EmptyActions", "LocalScale", "ThreadRoot", "ThreadCounter", "ThreadCheck",
    "FloatStarts", "SeedSingle", "SeedDouble", "SeedPair", "SeedReverse",
    "GetLocal", "PutLocal", "ExportLocal", "ImportLocal", "LocalKinds"
};
enum { MethodCount = sizeof methods / sizeof methods[0], MaxRows = 3 };

/* Refuse the complete method before writing the ordinary field. The first
   TextLength and CurrentCounter in the trace must still observe null. */
static void reject_thread_root(uint64_t assembly, const char *name, int32_t status) {
    uint64_t method = UINT64_MAX;
    CHECK(novaclr_resolve(context, assembly, "StaticCases", name, "i32(i32)", &method) == 0);
    CHECK(method && method != UINT64_MAX);
    const int32_t inputs[] = {0, 1};
    const int32_t sentinel = 0x34567812;
    int32_t outputs[] = {sentinel, sentinel, sentinel};
    CHECK(novaclr_invoke_i32(context, method, inputs, 1, outputs) == status);
    CHECK(outputs[0] == sentinel && outputs[1] == sentinel && outputs[2] == sentinel);
    CHECK(novaclr_invoke_i32_batch(context, method, inputs, 1, 2, outputs) == status);
    CHECK(outputs[0] == sentinel && outputs[1] == sentinel && outputs[2] == sentinel);
}

static void invalid_address(const char *image, const char *position) {
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    const uint64_t assembly = load_image(image);
    reject_thread_root(assembly, "PutLocal", 3);
    char message[1024];
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(message, sizeof message, &needed) == 0 && needed > 1);
    CHECK(strstr(message, "PutLocal") && strstr(message, position));
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "StaticCases", "GetLocal", "i32(i32)", &method) == 0);
    const int32_t inputs[] = {0, 1};
    int32_t outputs[] = {0, 0};
    CHECK(novaclr_invoke_i32_batch(context, method, inputs, 1, 2, outputs) == 0);
    CHECK(outputs[0] == -1 && outputs[1] == -1);
    CHECK(novaclr_destroy(context) == 0);
    context = 0;
}

static void replay(const char *image, const char *path, int report) {
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    const uint64_t assembly = load_image(image);
    reject_thread_root(assembly, "ThreadUnsupported", 5);
    FILE *trace = fopen(path, "rb");
    CHECK(trace);
    uint64_t seen[MethodCount] = {0};
    unsigned single = 0, batch = 0, rows = 0, failures = 0;
    char line[128];
    while (fgets(line, sizeof line, trace)) {
        char name[64];
        unsigned count = 0;
        CHECK(sscanf(line, "%63s %u", name, &count) == 2 && count > 0 && count <= MaxRows);
        unsigned index = 0;
        while (index < MethodCount && strcmp(name, methods[index]) != 0) ++index;
        CHECK(index < MethodCount);
        uint64_t method = UINT64_MAX;
        const int32_t rc = novaclr_resolve(context, assembly, "StaticCases", name, "i32(i32)", &method);
        CHECK(rc == 0 || method == UINT64_MAX);
        CHECK(rc == 0 && method && method != UINT64_MAX);
        CHECK(!seen[index] || seen[index] == method);
        seen[index] = method;

        int32_t inputs[MaxRows], expected[MaxRows], results[MaxRows + 1];
        int32_t expected_status = 0;
        const int32_t sentinel = 0x23456789;
        for (unsigned i = 0; i <= MaxRows; ++i) results[i] = sentinel;
        for (unsigned i = 0; i < count; ++i) {
            CHECK(fgets(line, sizeof line, trace));
            CHECK(sscanf(line, "%" SCNd32 " %" SCNd32 " %" SCNd32,
                         &inputs[i], &expected[i], &expected_status) == 3);
            CHECK(expected_status == 0 || (expected_status == 6 && count == 1));
            if (expected_status) expected[i] = sentinel;
        }
        const int32_t actual = count == 1
            ? novaclr_invoke_i32(context, method, inputs, 1, results)
            : novaclr_invoke_i32_batch(context, method, inputs, 1, count, results);
        for (unsigned i = count; i <= MaxRows; ++i) CHECK(results[i] == sentinel);
        for (unsigned i = 0; i < count; ++i) {
            if (actual != expected_status || results[i] != expected[i]) {
                fprintf(stderr, "%s step=%u row=%u input=%" PRId32 " expected=%" PRId32
                        " actual=%" PRId32 " status=%" PRId32 " expected_status=%" PRId32 "\n",
                        name, single + batch, i, inputs[i], expected[i], results[i], actual, expected_status);
                fail("mismatched call", __LINE__);
            }
        }
        if (actual == 6) {
            char message[1024];
            uint32_t needed = 0;
            CHECK(novaclr_diagnostic(message, sizeof message, &needed) == 0 && needed > 1);
            CHECK(strstr(message, "System.TypeInitializationException") &&
                  strstr(message, ".cctor") && strstr(message, "IL_0013"));
            ++failures;
        }
        single += count == 1;
        batch += count > 1;
        rows += count;
    }
    CHECK(feof(trace) && !ferror(trace) && fclose(trace) == 0);
    for (unsigned i = 0; i < MethodCount; ++i) CHECK(seen[i] != 0);
    CHECK(single == 176 && batch == 33 && rows == 256 && failures == 4);
    CHECK(novaclr_destroy(context) == 0);
    context = 0;
    if (report) {
        printf("StaticCases methods=%u single=%u batch=%u rows=%u failures=%u\n",
               (unsigned)MethodCount, single, batch, rows, failures);
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 5 && novaclr_abi_version() == NOVACLR_ABI_V1);
    /* A fresh context must start with clean fields and no cached initializer failures. */
    replay(argv[1], argv[2], 0);
    replay(argv[1], argv[2], 1);
    invalid_address(argv[3], "IL_0017");
    invalid_address(argv[4], "IL_0011");
    return 0;
}
