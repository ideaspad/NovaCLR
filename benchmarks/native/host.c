/* BM-101/102. This translation unit sees only the public API. */
#include <novaclr.h>

#include <windows.h>
#include <psapi.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int64_t ticks(void) {
    LARGE_INTEGER t;
    if (!QueryPerformanceCounter(&t)) {
        exit(1);
    }
    return t.QuadPart;
}

static void check(const char* stage, int32_t status, uint32_t index) {
    if (status != 0) {
        char reason[8192] = {0};
        uint32_t needed = 0;
        novaclr_diagnostic(reason, sizeof reason, &needed);
        fprintf(stderr, "%s[%" PRIu32 "] status=%" PRId32 " %s\n", stage, index, status, reason);
        exit(1);
    }
}

static uint8_t* read_probe(uint32_t* length) {
    FILE* file = NULL;
    if (fopen_s(&file, "Probe.dll", "rb") || fseek(file, 0, SEEK_END)) {
        exit(1);
    }
    long size = ftell(file);
    if (size <= 0 || size > 1048576 || fseek(file, 0, SEEK_SET)) {
        exit(1);
    }
    *length = (uint32_t)size;
    uint8_t* bytes = malloc(*length);
    if (!bytes || fread(bytes, 1, *length, file) != *length || fclose(file)) {
        exit(1);
    }
    return bytes;
}

enum { ops = 65536 };
static int32_t inputs[ops][2];
static int32_t outputs[ops];

__declspec(noinline) static int32_t clamp(int32_t x, int32_t top) {
    return x < 0 ? 0 : x > top ? top : x;
}

static int64_t run_batch(const char* path, uint64_t context, uint64_t method, int64_t* sum) {
    const int native = strcmp(path, "c") == 0;
    const int empty = strcmp(path, "empty") == 0;
    /* Force a fresh result, including in the second pass. */
    memset(outputs, 0x55, sizeof outputs);
    int64_t total = 0;
    int64_t start = ticks();
    for (uint32_t i = 0; i < ops; ++i) {
        if (empty) {
            outputs[i] = inputs[i][0];
        } else if (native) {
            outputs[i] = clamp(inputs[i][0], inputs[i][1]);
        } else {
            int32_t status = novaclr_invoke_i32(context, method, inputs[i], 2, &outputs[i]);
            if (status != 0) {
                check("invoke", status, i);
            }
        }
        total += outputs[i];
    }
    int64_t elapsed = ticks() - start;
    /* Independently tabulated. Do not let checksum collisions mask errors. */
    const int32_t expected[] = {0, 0, 0, 1, 4, 10, 10, 10};
    for (uint32_t i = 0; i < ops; ++i) {
        int32_t value = empty ? inputs[i][0] : expected[i % 8];
        if (outputs[i] != value) {
            fprintf(stderr, "%s[%" PRIu32 "] expected %" PRId32 " got %" PRId32 "\n",
                    path, i, value, outputs[i]);
            exit(1);
        }
    }
    *sum = total;
    return elapsed;
}

static void throughput(const char* path, uint64_t context, uint64_t method) {
    const int32_t xs[] = {INT32_MIN, -1, 0, 1, 4, 10, 11, INT32_MAX};
    for (uint32_t i = 0; i < ops; ++i) {
        inputs[i][0] = xs[i % 8];
        inputs[i][1] = 10;
    }
    int64_t preflight, sum;
    run_batch(path, context, method, &preflight);
    int64_t elapsed = run_batch(path, context, method, &sum);
    printf("\"path\":\"%s\",\"ops\":%d,\"ticks\":%" PRId64
           ",\"preflight\":%" PRId64 ",\"checksum\":%" PRId64, path, ops, elapsed, preflight, sum);
}

static void startup(uint64_t context, uint64_t method, const int64_t phases[3]) {
    const int32_t args[2][2] = {{4, 10}, {11, 10}};
    int32_t results[2] = {-1, -1};
    int64_t calls[2];
    for (uint32_t i = 0; i < 2; ++i) {
        int64_t start = ticks();
        int32_t status = novaclr_invoke_i32(context, method, args[i], 2, &results[i]);
        calls[i] = ticks() - start;
        check("invoke", status, i);
    }
    PROCESS_MEMORY_COUNTERS memory;
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof memory)) {
        exit(1);
    }
    printf("\"path\":\"startup\",\"ticks\":[%" PRId64 ",%" PRId64 ",%" PRId64
           ",%" PRId64 ",%" PRId64 "],\"results\":[%" PRId32 ",%" PRId32
           "],\"peak_bytes\":%zu", phases[0], phases[1], phases[2], calls[0], calls[1],
           results[0], results[1], (size_t)memory.PeakWorkingSetSize);
}

int main(int argc, char** argv) {
    LARGE_INTEGER frequency;
    if (argc != 2 || !QueryPerformanceFrequency(&frequency) ||
        novaclr_abi_version() != NOVACLR_ABI_V1) {
        return 1;
    }
    printf("{\"frequency\":%" PRId64 ",", frequency.QuadPart);
    if (!strcmp(argv[1], "empty") || !strcmp(argv[1], "c")) {
        throughput(argv[1], 0, 0);
    } else {
        uint64_t context = 0, assembly = 0, method = 0;
        int64_t phases[3];
        uint32_t length;
        uint8_t* bytes = read_probe(&length);
        int64_t start = ticks();
        int32_t status = novaclr_create(NOVACLR_ABI_V1, &context);
        phases[0] = ticks() - start;
        check("create", status, 0);
        start = ticks();
        status = novaclr_load(context, bytes, length, &assembly);
        phases[1] = ticks() - start;
        free(bytes);
        check("load", status, 0);
        start = ticks();
        status = novaclr_resolve(context, assembly, "Probe", "Clamp", "i32(i32,i32)", &method);
        phases[2] = ticks() - start;
        check("resolve", status, 0);
        if (!strcmp(argv[1], "startup")) {
            startup(context, method, phases);
        } else if (!strcmp(argv[1], "interp")) {
            throughput("interp", context, method);
        } else {
            return 1;
        }
        uint64_t sentinel = UINT64_MAX;
        status = novaclr_resolve(context, assembly, "Probe", "Clamp", "i32(i32)", &sentinel);
        if (status != 4 || sentinel != UINT64_MAX) {
            fprintf(stderr, "wrong-signature control failed: %" PRId32 "\n", status);
            return 1;
        }
        check("destroy", novaclr_destroy(context), 0);
    }
    puts("}");
    return 0;
}
