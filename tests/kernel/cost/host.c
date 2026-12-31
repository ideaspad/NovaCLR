/* BM-101 and BM-102. Only the installed C ABI crosses the measurement boundary. */
#include <novaclr/api.h>

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <psapi.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "Failed: %s\n", #test); exit(1); } } while (0)

static NCR_Bytes text(const char *value) {
    NCR_Bytes result = {(const uint8_t *)value, (uint32_t)strlen(value)};
    return result;
}

static int64_t now(void) {
    LARGE_INTEGER t;
    CHECK(QueryPerformanceCounter(&t));
    return t.QuadPart;
}

static __declspec(noinline) int32_t native_clamp(int32_t x, int32_t top) {
    return x < 0 ? 0 : (x > top ? top : x);
}

enum Path { Empty, Native, Interp };
enum { Count = 65536 };
static int32_t results[Count];

static void batch(enum Path path, const NCR_ApiR1 *api, NCR_Handle context, NCR_Handle method) {
    static const int32_t inputs[] = {INT32_MIN, -1, 0, 1, 4, 10, 11, INT32_MAX};
    static const int32_t expected[] = {0, 0, 0, 1, 4, 10, 10, 10};
    int64_t sum = 0;
    int64_t start = now();
    for (int i = 0; i < Count; ++i) {
        int32_t args[] = {inputs[i % 8], 10};
        if (path == Interp) {
            CHECK(api->invoke_i32(context, method, args, 2, &results[i]) == NCR_OK);
        } else {
            results[i] = path == Empty ? args[0] : native_clamp(args[0], args[1]);
        }
        sum += results[i];
    }
    int64_t elapsed = now() - start;
    for (int i = 0; i < Count; ++i) {
        CHECK(results[i] == (path == Empty ? inputs[i % 8] : expected[i % 8]));
    }
    printf("{\"calls\":%d,\"ticks\":%" PRId64 ",\"sum\":%" PRId64 "}", Count, elapsed, sum);
}

int main(int argc, char **argv) {
    const NCR_Api *base = NULL;
    LARGE_INTEGER frequency;
    CHECK(argc == 2 && QueryPerformanceFrequency(&frequency));
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR1), &base) == NCR_OK);
    CHECK(base && base->size >= sizeof(NCR_ApiR1));
    const NCR_ApiR1 *api = (const NCR_ApiR1 *)base;
    int single = strcmp(argv[1], "single") == 0;
    FILE *file = NULL;
    CHECK(fopen_s(&file, single ? "KernelCases.dll" : "Probe.dll", "rb") == 0);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    CHECK(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = malloc((size_t)length);
    CHECK(data && fread(data, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    NCR_Bytes pe = {data, (uint32_t)length};
    NCR_Bytes type = text(single ? "Nova.Tests.KernelCases" : "Probe");
    NCR_Bytes name = text("Clamp");
    NCR_Bytes signature = text(single ? "i32(i32)" : "i32(i32,i32)");
    NCR_Handle context, image, method;
    int32_t first, second;
    int32_t args[] = {4, 10};
    uint32_t arity = single ? 1U : 2U;
    int64_t t0 = now();
    CHECK(base->create(&context) == NCR_OK);
    int64_t t1 = now();
    CHECK(api->load(context, pe, &image) == NCR_OK);
    int64_t t2 = now();
    free(data);
    int64_t t3 = now();
    CHECK(api->seal(context) == NCR_OK);
    int64_t t4 = now();
    CHECK(api->resolve(context, image, type, name, signature, &method) == NCR_OK);
    int64_t t5 = now();
    CHECK(api->invoke_i32(context, method, args, arity, &first) == NCR_OK);
    int64_t t6 = now();
    args[0] = 11;
    CHECK(api->invoke_i32(context, method, args, arity, &second) == NCR_OK);
    int64_t t7 = now();
    CHECK(first == 4 && second == 10);
    PROCESS_MEMORY_COUNTERS counters;
    CHECK(GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)));
    printf("{\"hz\":%" PRId64 ",", frequency.QuadPart);
    if (single || strcmp(argv[1], "pair") == 0) {
        printf("\"results\":[%d,%d],\"peak_working_set_bytes\":%zu,", first, second,
               counters.PeakWorkingSetSize);
        printf("\"ticks\":{\"create\":%" PRId64 ",\"load\":%" PRId64 ",\"release_input\":%" PRId64
               ",\"seal\":%" PRId64 ",\"resolve\":%" PRId64 ",\"first\":%" PRId64
               ",\"second\":%" PRId64 ",\"total\":%" PRId64 "}",
               t1-t0, t2-t1, t3-t2, t4-t3, t5-t4, t6-t5, t7-t6, t7-t0);
    } else {
        enum Path path = strcmp(argv[1], "empty") == 0 ? Empty :
                         strcmp(argv[1], "native") == 0 ? Native : Interp;
        CHECK(path != Interp || strcmp(argv[1], "interp") == 0);
        printf("\"warmup\":");
        batch(path, api, context, method);
        printf(",\"sample\":");
        batch(path, api, context, method);
    }
    CHECK(base->close(context) == NCR_OK);
    puts("}");
    return 0;
}
