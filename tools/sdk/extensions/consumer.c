#define _CRT_SECURE_NO_WARNINGS
#include "novaclr.h"
#include "novaclr_extensions.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check(int ok, int line) {
    if (!ok) {
        char reason[1024] = {0};
        uint32_t needed = 0;
        novaclr_diagnostic(reason, sizeof(reason), &needed);
        fprintf(stderr, "consumer.c:%d failed, last diagnostic: %s\n", line, reason);
        exit(1);
    }
}

#define CHECK(expr) check((expr), __LINE__)

static uint8_t* read_file(const char* path, uint32_t* size) {
    FILE* file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 1 && length <= 64 * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t* bytes = (uint8_t*)malloc((size_t)length);
    CHECK(bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    *size = (uint32_t)length;
    return bytes;
}

#ifndef NOVACLR_BCL_ONLY
static uint64_t load(uint64_t context, const char* path) {
    uint32_t size;
    uint8_t* bytes = read_file(path, &size);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, bytes, size, &assembly) == 0 && assembly != 0);
    free(bytes);
    return assembly;
}

static uint64_t resolve(uint64_t context, uint64_t assembly, const char* type,
                        const char* name, const char* signature) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, type, name, signature, &method) == 0);
    CHECK(method != 0);
    return method;
}

static uint64_t exercise_bcl(uint64_t context, const char* path) {
    const uint64_t assembly = load(context, path);
    const uint64_t scalar = resolve(context, assembly, "Probe", "Clamp", "i32(i32,i32)");
    const int32_t args[] = {-2, 10, 4, 10, 12, 10};
    int32_t values[3] = {-1, -1, -1};
    CHECK(novaclr_invoke_i32(context, scalar, args, 2, values) == 0 && values[0] == 0);
    CHECK(novaclr_invoke_i32_batch(context, scalar, args, 2, 3, values) == 0);
    CHECK(values[0] == 0 && values[1] == 4 && values[2] == 10);
    const uint64_t object = resolve(context, assembly, "Probe", "ViaField", "i32(i32)");
    int32_t value = 123;
    CHECK(novaclr_invoke_object_i32_v1(context, scalar, 1, &value) == 2 && value == 123);
    for (int i = 0; i < 3; ++i) {
        CHECK(novaclr_invoke_object_i32_v1(context, object, args[2 * i], &value) == 0);
        CHECK(value == values[i]);
    }
    return scalar;
}
#endif

#if defined(NOVACLR_WITH_AOT) && NOVACLR_WITH_AOT
static void exercise_aot(uint64_t context, uint64_t mismatch, const char* path) {
    const uint64_t assembly = load(context, path);
    const uint64_t top = resolve(context, assembly, "Scalar", "Top", "i32(i32,i32)");
    int32_t args[] = {10, 2};
    int32_t value = 123;
    uint32_t entries = 456;
    CHECK(novaclr_invoke_aot_i32_v1(context, mismatch, args, 2, &value, &entries) == 5);
    CHECK(value == 123 && entries == 456);
    args[1] = 0;
    CHECK(novaclr_invoke_aot_i32_v1(context, top, args, 2, &value, &entries) == 6);
    CHECK(value == 123 && entries == 456);
    args[1] = 2;
    CHECK(novaclr_invoke_aot_i32_v1(context, top, args, 2, &value, &entries) == 0);
    CHECK(value == 16 && entries == 3);
}
#endif

int main(int argc, char** argv) {
#if defined(NOVACLR_WITH_AOT) && NOVACLR_WITH_AOT
    CHECK(argc == 4);
#elif defined(NOVACLR_BCL_ONLY)
    CHECK(argc == 2);
#else
    CHECK(argc == 3);
#endif
    uint64_t context = 0;
    CHECK(novaclr_abi_version() == NOVACLR_ABI_V1);
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    uint32_t size;
    uint8_t* bytes = read_file(argv[1], &size);
    CHECK(novaclr_activate_corelib_v1(context, bytes, size - 1) == 5);
    CHECK(novaclr_activate_corelib_v1(context, bytes, size) == 0);
    CHECK(novaclr_activate_corelib_v1(context, bytes, size) == 8);
    free(bytes);
    puts("NOVACLR CORELIB PASS");
#ifndef NOVACLR_BCL_ONLY
    const uint64_t scalar = exercise_bcl(context, argv[2]);
    CHECK(scalar != 0);
    puts("NOVACLR BCL PASS");
#if defined(NOVACLR_WITH_AOT) && NOVACLR_WITH_AOT
    exercise_aot(context, scalar, argv[3]);
    puts("NOVACLR AOT PASS");
#endif
#endif
    CHECK(novaclr_destroy(context) == 0);
#ifndef NOVACLR_BCL_ONLY
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const uint64_t probe = load(context, argv[2]);
    const uint64_t object = resolve(context, probe, "Probe", "ViaField", "i32(i32)");
    int32_t value = 123;
    CHECK(novaclr_invoke_object_i32_v1(context, object, 7, &value) == 5 && value == 123);
    CHECK(novaclr_destroy(context) == 0);
#endif
    return 0;
}
