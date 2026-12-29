#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void require(int condition, int line) {
    if (!condition) {
        char message[1024] = {0};
        uint32_t needed = 0;
        (void)novaclr_diagnostic(message, sizeof(message), &needed);
        fprintf(stderr, "typed_frames_host check failed at line %d %s\n", line, message);
        exit(EXIT_FAILURE);
    }
}

#define CHECK(condition) require((condition), __LINE__)

static uint64_t load(uint64_t context, const char* path) {
    FILE* file = NULL;
#ifdef _MSC_VER
    CHECK(fopen_s(&file, path, "rb") == 0);
#else
    file = fopen(path, "rb");
#endif
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    const long size = ftell(file);
    CHECK(size > 0 && size <= 64L * 1024 * 1024);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    uint8_t* bytes = malloc((size_t)size);
    CHECK(bytes && fread(bytes, 1, (size_t)size, file) == (size_t)size);
    CHECK(fclose(file) == 0);
    uint64_t assembly = 0;
    const int32_t status = novaclr_load(context, bytes, (uint32_t)size, &assembly);
    free(bytes);
    CHECK(status == 0 && assembly);
    return assembly;
}

static void verify_overflow(uint64_t context, uint64_t method) {
    const int32_t inputs[] = {0, INT32_MAX - 1, 7};
    int32_t outputs[] = {41, 42, 43};
    char message[1024] = {0};
    uint32_t needed = 0;
    CHECK(novaclr_invoke_i32(context, method, inputs + 1, 1, outputs + 1) == 6);
    CHECK(outputs[1] == 42);
    CHECK(novaclr_diagnostic(message, sizeof(message), &needed) == 0);
    CHECK(strstr(message, "System.OverflowException [TypedFrames.dll!TypedFrames.Read]") != NULL);
    CHECK(strstr(message, "row=") == NULL);
    CHECK(novaclr_invoke_i32_batch(context, method, inputs, 1, 3, outputs) == 6);
    CHECK(outputs[0] == 41 && outputs[1] == 42 && outputs[2] == 43);
    CHECK(novaclr_diagnostic(message, sizeof(message), &needed) == 0);
    CHECK(strstr(message, "System.OverflowException [TypedFrames.dll!TypedFrames.Read]") != NULL);
    CHECK(strstr(message, "row=1 ") != NULL);
    fputs("System.OverflowException\n", stderr);
}

int main(int argc, char** argv) {
    CHECK(argc == 2 && novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    const uint64_t assembly = load(context, argv[1]);
    const char* methods[] = {
        "Run", "Native", "Cleanup", "Instance", "Aggregate", "Suspended", "Interior",
        "WideJoin", "UnsignedJoin", "SingleJoin", "DoubleJoin",
        "Sequences", "Adapt", "ContextViews", "SuspendedViews",
#ifdef _WIN32
        "Varargs",
#endif
    };
    const int32_t inputs[] = {INT32_MIN, -19, -1, 0, 1, 2, 7, INT32_MAX};
    enum { count = sizeof(inputs) / sizeof(inputs[0]) };
    for (size_t i = 0; i < sizeof(methods) / sizeof(methods[0]); ++i) {
        uint64_t method = 0;
        CHECK(novaclr_resolve(context, assembly, "TypedFrames", methods[i], "i32(i32)", &method) == 0);
        if (strcmp(methods[i], "Suspended") == 0) {
            verify_overflow(context, method);
        }
        int32_t batch[count] = {0};
        CHECK(novaclr_invoke_i32_batch(context, method, inputs, 1, count, batch) == 0);
        for (int j = 0; j < count; ++j) {
            int32_t single = INT32_MIN;
            CHECK(novaclr_invoke_i32(context, method, inputs + j, 1, &single) == 0);
            printf("%s\t%" PRId32 "\t%" PRId32 "\t%" PRId32 "\n",
                   methods[i], inputs[j], single, batch[j]);
        }
    }
    CHECK(novaclr_destroy(context) == 0);
    return EXIT_SUCCESS;
}
