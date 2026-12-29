/* Execute the same closed-operand IL used by CoreCLR through the public C ABI. */
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "constrained check line %d failed: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static FILE* open_file(const char* path) {
    FILE* file = NULL;
#ifdef _MSC_VER
    CHECK(fopen_s(&file, path, "rb") == 0);
#else
    file = fopen(path, "rb");
#endif
    CHECK(file != NULL);
    return file;
}

static uint64_t load(uint64_t context, const char* path) {
    FILE* file = open_file(path);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && (uint64_t)length <= UINT32_MAX);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    uint8_t* bytes = malloc((size_t)length);
    CHECK(bytes != NULL && fread(bytes, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, bytes, (uint32_t)length, &assembly) == 0 && assembly != 0);
    free(bytes);
    return assembly;
}

static void compare(uint64_t context, uint64_t method, const char* name,
                    int32_t input, int32_t expected, const char* exception, const char* location) {
    const int32_t sentinel = expected == INT32_MAX ? INT32_MIN : INT32_MAX;
    int32_t actual = sentinel;
    const int32_t status = novaclr_invoke_i32(context, method, &input, 1, &actual);
    if (!exception && status == 0 && actual == expected) {
        return;
    }
    char message[2048] = "";
    if (status) {
        uint32_t needed = 0;
        CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
        CHECK(needed > 1 && needed <= sizeof message && !message[needed - 1]);
    }
    if (exception && status == 6 && actual == sentinel && strstr(message, exception) &&
        strstr(message, name) && strstr(message, location)) {
        return;
    }
    fprintf(stderr, "%s(%" PRId32 ") CoreCLR=%" PRId32 " status=%" PRId32
                    " result=%" PRId32 " %s\n", name, input, expected, status, actual, message);
    exit(EXIT_FAILURE);
}

static void conflicts(uint64_t context, const char* image, const char* changed, const char* data) {
    const uint64_t images[] = {load(context, image), changed ? load(context, changed) : 0};
    const char* type = changed ? "GenericCases" : "ConflictCases";
    FILE* rows = open_file(data);
    size_t returned = 0, faults = 0;
    char line[192];
    while (fgets(line, sizeof line, rows)) {
        const char* record = line;
        size_t index = 0;
        if (changed) {
            CHECK((line[0] == '0' || line[0] == '1') && line[1] == ' ');
            index = (size_t)(line[0] - '0');
            record += 2;
        }
        char name[32], outcome[80];
        int32_t input, expected;
        const char* format = "%31s %" SCNd32 " %" SCNd32 " %79s";
#ifdef _MSC_VER
        CHECK(sscanf_s(record, format, name, (unsigned)sizeof name, &input, &expected,
                       outcome, (unsigned)sizeof outcome) == 4);
#else
        CHECK(sscanf(record, format, name, &input, &expected, outcome) == 4);
#endif
        uint64_t method = 0;
        CHECK(novaclr_resolve(context, images[index], type, name, "i32(i32)", &method) == 0);
        CHECK(method != 0);
        if (!strcmp(outcome, "ok")) {
            compare(context, method, name, input, expected, NULL, NULL);
            ++returned;
        } else {
            compare(context, method, changed ? "Read" : name, input, expected, outcome,
                    changed ? "IL_0003" : "IL_0012");
            ++faults;
        }
    }
    CHECK(feof(rows));
    CHECK(fclose(rows) == 0);
    if (changed) {
        CHECK(returned == 458 && faults == 6);
        printf("generic=%zu propagated=%zu\n", returned, faults);
    } else {
        CHECK(returned == 11 && faults == 4);
        printf("returns=%zu faults=%zu ", returned, faults);
    }
}

static void invalid_constraint(uint64_t context, const char* image) {
    const uint64_t assembly = load(context, image);
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "Independent", "i32(i32)", &method) == 0);
    const int32_t input = 42;
    int32_t output = INT32_MAX;
    CHECK(novaclr_invoke_i32(context, method, &input, 1, &output) == 5 && output == INT32_MAX);
    char message[2048] = "";
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
    CHECK(strstr(message, "generic type constraint failed"));
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "StaticConcrete", "i32(i32)", &method) == 0);
    CHECK(novaclr_invoke_i32(context, method, &input, 1, &output) == 5 && output == INT32_MAX);
    CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
    CHECK(strstr(message, "generic type constraint failed"));
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "StaticDeep", "i32(i32)", &method) == 0);
    CHECK(novaclr_invoke_i32(context, method, &input, 1, &output) == 5 && output == INT32_MAX);
    CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
    CHECK(strstr(message, "generic type constraint failed"));
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "TwoSlots", "i32(i32)", &method) == 0);
    compare(context, method, "TwoSlots", input, -1, NULL, NULL);

    CHECK(novaclr_resolve(context, assembly, "GenericCases", "StaticPair", "i32(i32)", &method) == 0);
    CHECK(novaclr_invoke_i32(context, method, &input, 1, &output) == 3 && output == INT32_MAX);
    CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
    CHECK(strstr(message, "invalid static MethodImpl"));
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "InheritedBox", "i32(i32)", &method) == 0);
    CHECK(novaclr_invoke_i32(context, method, &input, 1, &output) == 3 && output == INT32_MAX);
    CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
    CHECK(strstr(message, "invalid generic MethodImpl"));
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "StaticExplicit", "i32(i32)", &method) == 0);
    compare(context, method, "StaticExplicit", input, 53, NULL, NULL);

    CHECK(novaclr_resolve(context, assembly, "GenericCases", "StaticBoth", "i32(i32)", &method) == 0);
    CHECK(novaclr_invoke_i32(context, method, &input, 1, &output) == 3 && output == INT32_MAX);
    CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
    CHECK(strstr(message, "invalid generic MethodImpl"));
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "StaticSelf", "i32(i32)", &method) == 0);
    compare(context, method, "StaticSelf", input, 35, NULL, NULL);

    CHECK(novaclr_resolve(context, assembly, "GenericCases", "StaticDefaults", "i32(i32)", &method) == 0);
    CHECK(novaclr_invoke_i32(context, method, &input, 1, &output) == 3 && output == INT32_MAX);
    CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
    CHECK(strstr(message, "unimplemented static interface instance"));

    // A catch-all cannot turn this invalid slot into a managed dispatch fault.
    // Its caller's leading static write must not run before rejection.
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "StaticFilter", "i32(i32)", &method) == 0);
    CHECK(novaclr_invoke_i32(context, method, &input, 1, &output) == 3 && output == INT32_MAX);
    CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
    CHECK(strstr(message, "unimplemented static interface instance"));
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "LastFilter", "i32(i32)", &method) == 0);
    compare(context, method, "LastFilter", input, input, NULL, NULL);
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "BlendTyped", "i32(i32)", &method) == 0);
    CHECK(novaclr_invoke_i32(context, method, &input, 1, &output) == 3 && output == INT32_MAX);
    CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
    CHECK(strstr(message, "invalid generic MethodImpl"));
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "BlendFork", "i32(i32)", &method) == 0);
    compare(context, method, "BlendFork", input, 223, NULL, NULL);
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "StaticThird", "i32(i32)", &method) == 0);
    compare(context, method, "StaticThird", input, 55, NULL, NULL);
}

static void invalid_slot(uint64_t context, const char* image, int32_t status, const char* reason) {
    const uint64_t assembly = load(context, image);
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "Coexisting", "i32(i32)", &method) == 0);
    const int32_t input = 42;
    int32_t output = INT32_MAX;
    CHECK(novaclr_invoke_i32(context, method, &input, 1, &output) == status && output == INT32_MAX);
    char message[2048] = "";
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
    CHECK(strstr(message, reason));
    // A different constrained slot on the same receiver must not bypass
    // validation of a malformed generic MethodImpl.
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "StaticComparable", "i32(i32)", &method) == 0);
    CHECK(novaclr_invoke_i32(context, method, &input, 1, &output) == status && output == INT32_MAX);
    CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
    CHECK(strstr(message, reason));
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "StaticRedirect", "i32(i32)", &method) == 0);
    CHECK(novaclr_invoke_i32(context, method, &input, 1, &output) == 3 && output == INT32_MAX);
    CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
    CHECK(strstr(message, "invalid static default body"));
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "StaticScale", "i32(i32)", &method) == 0);
    CHECK(novaclr_invoke_i32(context, method, &input, 1, &output) == 5 && output == INT32_MAX);
    CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
    CHECK(strstr(message, "missing local static MethodImpl"));
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "StaticScaleTop", "i32(i32)", &method) == 0);
    CHECK(novaclr_invoke_i32(context, method, &input, 1, &output) == 3 && output == INT32_MAX);
    CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
    CHECK(strstr(message, "recursive generic comparison"));
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "StaticExplicit", "i32(i32)", &method) == 0);
    compare(context, method, "StaticExplicit", input, 53, NULL, NULL);
    CHECK(novaclr_resolve(context, assembly, "GenericCases", "TwoSlots", "i32(i32)", &method) == 0);
    compare(context, method, "TwoSlots", input, -1, NULL, NULL);
}

int main(int argc, char** argv) {
    CHECK(argc == 11);
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const uint64_t assembly = load(context, argv[1]);
    const char* names[] = {"Implicit", "Callback", "Fallback", "Explicit", "CallbackExplicit"};
    uint64_t methods[5] = {0};
    for (size_t i = 0; i < 5; ++i) {
        CHECK(novaclr_resolve(context, assembly, "CounterCases", names[i], "i32(i32)", &methods[i]) == 0);
        CHECK(methods[i] != 0);
    }
    FILE* rows = open_file(argv[2]);
    char line[128];
    size_t count = 0;
    while (fgets(line, sizeof line, rows)) {
        char name[32];
        int32_t input, expected;
        const char* format = "%31s %" SCNd32 " %" SCNd32;
#ifdef _MSC_VER
        CHECK(sscanf_s(line, format, name, (unsigned)sizeof name, &input, &expected) == 3);
#else
        CHECK(sscanf(line, format, name, &input, &expected) == 3);
#endif
        const size_t i = count % 5;
        CHECK(strcmp(name, names[i]) == 0);
        compare(context, methods[i], name, input, expected, NULL, NULL);
        ++count;
    }
    CHECK(feof(rows) && count == 35);
    CHECK(fclose(rows) == 0);
    printf("direct=%zu boxed=%zu ", 2 * count / 5, 3 * count / 5);
    conflicts(context, argv[3], NULL, argv[7]);
    conflicts(context, argv[4], argv[5], argv[8]);
    const uint64_t generic = load(context, argv[4]);
    const uint64_t branches = load(context, argv[5]);
    uint64_t target = 0;
    int32_t input = 42;
    CHECK(novaclr_resolve(context, generic, "GenericCases", "StaticFork", "i32(i32)", &target) == 0);
    compare(context, target, "StaticFork", input, 89, NULL, NULL);
    CHECK(novaclr_resolve(context, generic, "GenericCases", "BlendFork", "i32(i32)", &target) == 0);
    compare(context, target, "BlendFork", input, 223, NULL, NULL);
    CHECK(novaclr_resolve(context, generic, "GenericCases", "StaticJoin", "i32(i32)", &target) == 0);
    compare(context, target, "StaticJoin", input, 48, NULL, NULL);

    // A valid conflict faults at the actual constrained call in the callee.
    const char* forks[] = {"StaticFork", "BlendFork"};
    const char* helpers[] = {"ShiftSigned", "ScaleValue"};
    for (size_t i = 0; i < sizeof forks / sizeof forks[0]; ++i) {
        CHECK(novaclr_resolve(context, branches, "GenericCases", forks[i], "i32(i32)", &target) == 0);
        compare(context, target, helpers[i], input, 0, "System.Runtime.AmbiguousImplementationException", "IL_0001");
        CHECK(novaclr_resolve(context, branches, "GenericCases", "StaticJoin", "i32(i32)", &target) == 0);
        compare(context, target, "StaticJoin", input, 48, NULL, NULL);
    }
    // The conflicting static slot cannot prevent the ordinary boxed callback.
    CHECK(novaclr_resolve(context, branches, "GenericCases", "BlendRelay", "i32(i32)", &target) == 0);
    compare(context, target, "BlendRelay", input, 98, NULL, NULL);
    CHECK(novaclr_resolve(context, generic, "GenericCases", "StaticParent", "i32(i32)", &target) == 0);
    compare(context, target, "StaticParent", input, 101, NULL, NULL);
    invalid_constraint(context, argv[6]);
    invalid_slot(context, argv[9], 5, "unresolved MethodImpl declaration");
    invalid_slot(context, argv[10], 3, "invalid generic MethodImpl");
    CHECK(novaclr_destroy(context) == 0);
    return 0;
}
